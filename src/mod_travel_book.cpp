#include "Chat.h"
#include "ConfigValueCache.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "ItemScript.h"
#include "Log.h"
#include "MapMgr.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "ScriptedGossip.h"
#include "WorldSession.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace TravelBook
{
constexpr uint32 GossipTextId = 977028;
constexpr uint32 DestinationsPerPage = 13;
constexpr uint32 PageActionBase = 1000;
constexpr uint32 PageActionStride = 100;
constexpr uint32 DestinationActionBase = 1000000;

enum class Config : uint8
{
    Enabled,
    AllowInCombat,
    MaxLevel,
    Count
};

class ConfigData : public ConfigValueCache<Config>
{
public:
    ConfigData() : ConfigValueCache(Config::Count) { }

    void BuildConfigCache() override
    {
        SetConfigValue<bool>(Config::Enabled, "TravelBook.Enable", true);
        SetConfigValue<bool>(Config::AllowInCombat, "TravelBook.AllowInCombat", false);
        SetConfigValue<uint32>(Config::MaxLevel, "TravelBook.MaxLevel", 8);
    }
};

ConfigData gConfig;

enum class Category : uint8
{
    City,
    Dungeon,
    Raid,
    Battleground,
    PointOfInterest
};

enum class View : uint8
{
    Cities = 1,
    ClassicDungeons,
    OutlandDungeons,
    NorthrendDungeons,
    Battlegrounds,
    PointsOfInterest,
    ClassicRaids,
    OutlandRaids,
    NorthrendRaids
};

enum MenuAction : uint32
{
    ActionCities = 1,
    ActionDungeons,
    ActionBattlegrounds,
    ActionPointsOfInterest,
    ActionSurprise,
    ActionClassicDungeons,
    ActionOutlandDungeons,
    ActionNorthrendDungeons,
    ActionBackToMain,
    ActionBackToDungeons,
    ActionNoop,
    ActionRaids,
    ActionClassicRaids,
    ActionOutlandRaids,
    ActionNorthrendRaids,
    ActionBackToRaids
};

struct Destination
{
    uint32 Id;
    Category DestinationCategory;
    std::string Subcategory;
    std::string Name;
    uint32 MapId;
    float PositionX;
    float PositionY;
    float PositionZ;
    float Orientation;
    uint16 RandomWeight;
};

std::vector<Destination> gDestinations;
std::unordered_map<uint32, std::size_t> gDestinationIndex;

std::optional<Category> ParseCategory(std::string_view value)
{
    if (value == "CITY")
        return Category::City;
    if (value == "DUNGEON")
        return Category::Dungeon;
    if (value == "RAID")
        return Category::Raid;
    if (value == "BATTLEGROUND")
        return Category::Battleground;
    if (value == "POI")
        return Category::PointOfInterest;

    return std::nullopt;
}

bool HasValidSubcategory(Category category, std::string_view subcategory)
{
    if (category != Category::Dungeon && category != Category::Raid)
        return subcategory.empty();

    return subcategory == "CLASSIC" || subcategory == "OUTLAND" || subcategory == "NORTHREND";
}

bool DestinationMatchesView(Destination const& destination, View view)
{
    switch (view)
    {
        case View::Cities:
            return destination.DestinationCategory == Category::City;
        case View::ClassicDungeons:
            return destination.DestinationCategory == Category::Dungeon && destination.Subcategory == "CLASSIC";
        case View::OutlandDungeons:
            return destination.DestinationCategory == Category::Dungeon && destination.Subcategory == "OUTLAND";
        case View::NorthrendDungeons:
            return destination.DestinationCategory == Category::Dungeon && destination.Subcategory == "NORTHREND";
        case View::ClassicRaids:
            return destination.DestinationCategory == Category::Raid && destination.Subcategory == "CLASSIC";
        case View::OutlandRaids:
            return destination.DestinationCategory == Category::Raid && destination.Subcategory == "OUTLAND";
        case View::NorthrendRaids:
            return destination.DestinationCategory == Category::Raid && destination.Subcategory == "NORTHREND";
        case View::Battlegrounds:
            return destination.DestinationCategory == Category::Battleground;
        case View::PointsOfInterest:
            return destination.DestinationCategory == Category::PointOfInterest;
    }

    return false;
}

bool IsValidView(uint32 value)
{
    return value >= static_cast<uint32>(View::Cities) && value <= static_cast<uint32>(View::NorthrendRaids);
}

uint32 MakePageAction(View view, uint32 page)
{
    return PageActionBase + static_cast<uint32>(view) * PageActionStride + page;
}

bool DecodePageAction(uint32 action, View& view, uint32& page)
{
    if (action < PageActionBase || action >= DestinationActionBase)
        return false;

    uint32 const encoded = action - PageActionBase;
    uint32 const viewValue = encoded / PageActionStride;
    uint32 const pageValue = encoded % PageActionStride;

    if (!IsValidView(viewValue))
        return false;

    view = static_cast<View>(viewValue);
    page = pageValue;
    return true;
}

void SendMessage(Player* player, char const* message)
{
    ChatHandler(player->GetSession()).SendSysMessage(message);
}

bool CanUseTome(Player* player, bool notify)
{
    auto reject = [player, notify](char const* message)
    {
        if (notify)
            SendMessage(player, message);
        return false;
    };

    if (!gConfig.GetConfigValue<bool>(Config::Enabled))
        return reject("The Travel Permit is not currently valid.");
    if (!player->IsInWorld())
        return reject("The Travel Permit cannot find your place in the world.");
    if (!player->IsAlive())
        return reject("The dead cannot use a Travel Permit.");
    if (player->IsBeingTeleported())
        return reject("You are already travelling.");
    if (player->IsInFlight())
        return reject("The Travel Permit cannot be used during a taxi flight.");
    if (player->GetVehicle())
        return reject("Leave your vehicle before using the Travel Permit.");
    if (player->GetTransport())
        return reject("Step off the transport before using the Travel Permit.");
    if (player->InBattleground() || player->InArena())
        return reject("The Travel Permit cannot be used in a battleground or arena.");
    if (player->IsInCombat() && !gConfig.GetConfigValue<bool>(Config::AllowInCombat))
        return reject("The Travel Permit cannot be used in combat.");
    if (player->GetLevel() > gConfig.GetConfigValue<uint32>(Config::MaxLevel))
        return reject("The Travel Permit only works up to level 8.");

    return true;
}

void SendMenu(Player* player, Item* item)
{
    SendGossipMenuFor(player, GossipTextId, item->GetGUID());
}

void ShowMainMenu(Player* player, Item* item)
{
    ClearGossipMenuFor(player);

    for (Destination const& destination : gDestinations)
    {
        AddGossipItemFor(
            player,
            GOSSIP_ICON_TAXI,
            destination.Name,
            GOSSIP_SENDER_MAIN,
            DestinationActionBase + destination.Id);
    }

    if (gDestinations.empty())
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "No starting zones are currently available.", GOSSIP_SENDER_MAIN, ActionNoop);

    SendMenu(player, item);
}

void ShowDungeonMenu(Player* player, Item* item)
{
    ClearGossipMenuFor(player);
    AddGossipItemFor(player, GOSSIP_ICON_TRAINER, "Classic", GOSSIP_SENDER_MAIN, ActionClassicDungeons);
    AddGossipItemFor(player, GOSSIP_ICON_TRAINER, "Outland", GOSSIP_SENDER_MAIN, ActionOutlandDungeons);
    AddGossipItemFor(player, GOSSIP_ICON_TRAINER, "Northrend", GOSSIP_SENDER_MAIN, ActionNorthrendDungeons);
    AddGossipItemFor(player, GOSSIP_ICON_CHAT, "< Back", GOSSIP_SENDER_MAIN, ActionBackToMain);
    SendMenu(player, item);
}

void ShowRaidMenu(Player* player, Item* item)
{
    ClearGossipMenuFor(player);
    AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Classic", GOSSIP_SENDER_MAIN, ActionClassicRaids);
    AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Outland", GOSSIP_SENDER_MAIN, ActionOutlandRaids);
    AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Northrend", GOSSIP_SENDER_MAIN, ActionNorthrendRaids);
    AddGossipItemFor(player, GOSSIP_ICON_CHAT, "< Back", GOSSIP_SENDER_MAIN, ActionBackToMain);
    SendMenu(player, item);
}

std::vector<Destination const*> FindDestinations(View view)
{
    std::vector<Destination const*> matches;
    matches.reserve(gDestinations.size());

    for (Destination const& destination : gDestinations)
    {
        if (DestinationMatchesView(destination, view))
            matches.push_back(&destination);
    }

    return matches;
}

void ShowDestinationPage(Player* player, Item* item, View view, uint32 page)
{
    std::vector<Destination const*> const matches = FindDestinations(view);
    uint32 const pageCount = std::max<uint32>(1, (matches.size() + DestinationsPerPage - 1) / DestinationsPerPage);
    if (page >= pageCount)
        page = pageCount - 1;

    ClearGossipMenuFor(player);

    std::size_t const first = static_cast<std::size_t>(page) * DestinationsPerPage;
    std::size_t const last = std::min(matches.size(), first + DestinationsPerPage);

    for (std::size_t index = first; index < last; ++index)
    {
        Destination const& destination = *matches[index];
        AddGossipItemFor(
            player,
            GOSSIP_ICON_TAXI,
            destination.Name,
            GOSSIP_SENDER_MAIN,
            DestinationActionBase + destination.Id);
    }

    if (matches.empty())
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "No destinations are currently inscribed.", GOSSIP_SENDER_MAIN, ActionNoop);

    uint32 backAction = ActionBackToMain;
    if (view == View::ClassicDungeons || view == View::OutlandDungeons || view == View::NorthrendDungeons)
        backAction = ActionBackToDungeons;
    else if (view == View::ClassicRaids || view == View::OutlandRaids || view == View::NorthrendRaids)
        backAction = ActionBackToRaids;
    AddGossipItemFor(player, GOSSIP_ICON_CHAT, "< Back", GOSSIP_SENDER_MAIN, backAction);

    if (page > 0)
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "< Previous Page", GOSSIP_SENDER_MAIN, MakePageAction(view, page - 1));
    if (page + 1 < pageCount)
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Next Page >", GOSSIP_SENDER_MAIN, MakePageAction(view, page + 1));

    SendMenu(player, item);
}

Destination const* FindDestination(uint32 id)
{
    auto const found = gDestinationIndex.find(id);
    if (found == gDestinationIndex.end())
        return nullptr;

    return &gDestinations[found->second];
}

void TeleportToDestination(Player* player, Destination const& destination)
{
    CloseGossipMenuFor(player);

    if (!player->TeleportTo(
            destination.MapId,
            destination.PositionX,
            destination.PositionY,
            destination.PositionZ,
            destination.Orientation))
    {
        SendMessage(player, "The Travel Permit fails to take you there.");
    }
}

void TeleportToRandomDestination(Player* player)
{
    std::vector<Destination const*> eligible;
    uint32 totalWeight = 0;

    for (Destination const& destination : gDestinations)
    {
        if (!destination.RandomWeight)
            continue;

        if (totalWeight > std::numeric_limits<uint32>::max() - destination.RandomWeight)
        {
            LOG_ERROR("module", "mod-travel-book: random-weight total overflow; destination {} was ignored", destination.Id);
            continue;
        }

        eligible.push_back(&destination);
        totalWeight += destination.RandomWeight;
    }

    if (eligible.empty() || !totalWeight)
    {
        CloseGossipMenuFor(player);
        SendMessage(player, "The Travel Permit cannot decide where to send you.");
        return;
    }

    uint32 roll = urand(1, totalWeight);
    for (Destination const* destination : eligible)
    {
        if (roll <= destination->RandomWeight)
        {
            TeleportToDestination(player, *destination);
            return;
        }

        roll -= destination->RandomWeight;
    }
}

void LoadDestinations()
{
    gDestinations.clear();
    gDestinationIndex.clear();

    QueryResult result = WorldDatabase.Query(
        "SELECT id, category, subcategory, name, map_id, position_x, position_y, position_z, orientation, random_weight "
        "FROM mod_travel_book_destinations WHERE enabled = 1 ORDER BY category, subcategory, sort_order, id");

    if (!result)
    {
        LOG_ERROR("module", "mod-travel-book: no enabled destinations were loaded; verify the world database schema and seed data");
        return;
    }

    do
    {
        Field* fields = result->Fetch();
        uint32 const id = fields[0].Get<uint32>();
        std::string const categoryName = fields[1].Get<std::string>();
        std::string const subcategory = fields[2].Get<std::string>();
        std::string const name = fields[3].Get<std::string>();
        uint32 const mapId = fields[4].Get<uint32>();
        float const positionX = fields[5].Get<float>();
        float const positionY = fields[6].Get<float>();
        float const positionZ = fields[7].Get<float>();
        float const orientation = fields[8].Get<float>();
        uint16 const randomWeight = fields[9].Get<uint16>();

        std::optional<Category> const category = ParseCategory(categoryName);
        if (!category)
        {
            LOG_ERROR("module", "mod-travel-book: destination {} has unsupported category '{}' and was skipped", id, categoryName);
            continue;
        }
        if (!HasValidSubcategory(*category, subcategory))
        {
            LOG_ERROR("module", "mod-travel-book: destination {} has invalid subcategory '{}' and was skipped", id, subcategory);
            continue;
        }
        if (name.empty())
        {
            LOG_ERROR("module", "mod-travel-book: destination {} has an empty name and was skipped", id);
            continue;
        }
        if (id > std::numeric_limits<uint32>::max() - DestinationActionBase)
        {
            LOG_ERROR("module", "mod-travel-book: destination {} cannot fit in the gossip action range and was skipped", id);
            continue;
        }
        if (!MapMgr::IsValidMapCoord(mapId, positionX, positionY, positionZ, orientation))
        {
            LOG_ERROR("module", "mod-travel-book: destination {} has an invalid map or coordinate and was skipped", id);
            continue;
        }
        if (gDestinationIndex.find(id) != gDestinationIndex.end())
        {
            LOG_ERROR("module", "mod-travel-book: duplicate destination ID {} was skipped", id);
            continue;
        }

        gDestinationIndex.emplace(id, gDestinations.size());
        gDestinations.push_back({
            id,
            *category,
            subcategory,
            name,
            mapId,
            positionX,
            positionY,
            positionZ,
            orientation,
            randomWeight
        });
    } while (result->NextRow());

    LOG_INFO("module", "mod-travel-book: loaded {} enabled destinations", gDestinations.size());
}

class TravelBookWorldScript : public WorldScript
{
public:
    TravelBookWorldScript() : WorldScript("TravelBookWorldScript", {
        WORLDHOOK_ON_BEFORE_CONFIG_LOAD,
        WORLDHOOK_ON_BEFORE_WORLD_INITIALIZED
    }) { }

    void OnBeforeConfigLoad(bool reload) override
    {
        gConfig.Initialize(reload);
    }

    void OnBeforeWorldInitialized() override
    {
        LoadDestinations();
    }
};

class item_arcane_tome_of_displacement : public ItemScript
{
public:
    item_arcane_tome_of_displacement() : ItemScript("item_arcane_tome_of_displacement") { }

    bool OnUse(Player* player, Item* item, SpellCastTargets const& /*targets*/) override
    {
        if (CanUseTome(player, true))
            ShowMainMenu(player, item);

        return true;
    }

    void OnGossipSelect(Player* player, Item* item, uint32 sender, uint32 action) override
    {
        if (sender != GOSSIP_SENDER_MAIN || !CanUseTome(player, true))
        {
            CloseGossipMenuFor(player);
            return;
        }

        switch (action)
        {
            case ActionCities:
                ShowDestinationPage(player, item, View::Cities, 0);
                return;
            case ActionDungeons:
                ShowDungeonMenu(player, item);
                return;
            case ActionRaids:
                ShowRaidMenu(player, item);
                return;
            case ActionBattlegrounds:
                ShowDestinationPage(player, item, View::Battlegrounds, 0);
                return;
            case ActionPointsOfInterest:
                ShowDestinationPage(player, item, View::PointsOfInterest, 0);
                return;
            case ActionSurprise:
                TeleportToRandomDestination(player);
                return;
            case ActionClassicDungeons:
                ShowDestinationPage(player, item, View::ClassicDungeons, 0);
                return;
            case ActionOutlandDungeons:
                ShowDestinationPage(player, item, View::OutlandDungeons, 0);
                return;
            case ActionNorthrendDungeons:
                ShowDestinationPage(player, item, View::NorthrendDungeons, 0);
                return;
            case ActionClassicRaids:
                ShowDestinationPage(player, item, View::ClassicRaids, 0);
                return;
            case ActionOutlandRaids:
                ShowDestinationPage(player, item, View::OutlandRaids, 0);
                return;
            case ActionNorthrendRaids:
                ShowDestinationPage(player, item, View::NorthrendRaids, 0);
                return;
            case ActionBackToMain:
            case ActionNoop:
                ShowMainMenu(player, item);
                return;
            case ActionBackToDungeons:
                ShowDungeonMenu(player, item);
                return;
            case ActionBackToRaids:
                ShowRaidMenu(player, item);
                return;
            default:
                break;
        }

        View view;
        uint32 page;
        if (DecodePageAction(action, view, page))
        {
            ShowDestinationPage(player, item, view, page);
            return;
        }

        if (action >= DestinationActionBase)
        {
            if (Destination const* destination = FindDestination(action - DestinationActionBase))
            {
                TeleportToDestination(player, *destination);
                return;
            }
        }

        CloseGossipMenuFor(player);
        SendMessage(player, "That destination is no longer available.");
    }
};
}

void AddSC_mod_travel_book()
{
    new TravelBook::TravelBookWorldScript();
    new TravelBook::item_arcane_tome_of_displacement();
}
