# mod-travel-permit

A starting-zone Travel Permit for AzerothCore / Conquest of Azeroth, based on
[mod-travel-book](https://github.com/ShaneBair/mod-travel-book) by ShaneBair (MIT).

Right-clicking the existing Travel Permit item (977028) opens a flat gossip
menu with exactly six destinations:

- Northshire Valley
- Coldridge Valley
- Shadowglen
- Valley of Trials
- Camp Narache
- Deathknell

No other destinations, no categories, no random travel. The permit only works
up to level 8 by default (`TravelBook.MaxLevel`), checked both when the menu
opens and when a destination is selected.

## Installation

Build through the CoA Server Manager Plugin SDK from this repository, but do
not install it or apply its SQL on the main Descension realm. Install the built
plugin only on the Faction Free realm, apply
`data/sql/db-world/base/mod_travel_book.sql` only to
`acore_world_factionfree`, and restart only the Faction Free worldserver. The SQL:

- creates `mod_travel_book_destinations` with the six starting zones,
- adds gossip text at `npc_text` ID 977028 (verify unused first),
- backs up the original Travel Permit item row to
  `item_template_backup_20261225_travel_permit`,
- rebinds item 977028 to the gossip item script.

## Configuration

`conf/mod_travel_book.conf.dist`:

- `TravelBook.Enable` (default 1)
- `TravelBook.AllowInCombat` (default 0)
- `TravelBook.MaxLevel` (default 8)
