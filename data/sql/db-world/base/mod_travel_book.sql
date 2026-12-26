-- Travel Permit starting-zone gossip menu
-- Based on mod-travel-book by ShaneBair (MIT).
-- Rebinds the existing Travel Permit item (977028) to the gossip item script
-- and seeds exactly six starting-zone destinations.
-- Gossip text uses npc_text ID 977028; verify it is unused before importing.
-- Faction Free only: never apply this to the main Descension world database.

USE `acore_world_factionfree`;

CREATE TABLE IF NOT EXISTS `mod_travel_book_destinations` (
  `id` int unsigned NOT NULL,
  `category` varchar(16) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL,
  `subcategory` varchar(16) CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT '',
  `name` varchar(100) CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci NOT NULL,
  `map_id` smallint unsigned NOT NULL,
  `position_x` float NOT NULL,
  `position_y` float NOT NULL,
  `position_z` float NOT NULL,
  `orientation` float NOT NULL DEFAULT '0',
  `sort_order` smallint unsigned NOT NULL DEFAULT '0',
  `random_weight` smallint unsigned NOT NULL DEFAULT '0',
  `enabled` tinyint unsigned NOT NULL DEFAULT '1',
  PRIMARY KEY (`id`),
  KEY `idx_mod_travel_book_menu` (`enabled`, `category`, `subcategory`, `sort_order`),
  KEY `idx_mod_travel_book_random` (`enabled`, `random_weight`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci
  COMMENT='Travel Permit starting-zone destinations';

INSERT IGNORE INTO `npc_text` (`ID`, `text0_0`, `text0_1`, `Probability0`, `VerifiedBuild`)
VALUES (
  977028,
  'Where would you like to travel?',
  'Where would you like to travel?',
  1,
  NULL
);

-- Landing coordinates are the race spawn points from playercreateinfo
-- on the Descension/Faction Free world databases (checked 2026-12-25).
INSERT INTO `mod_travel_book_destinations`
  (`id`, `category`, `subcategory`, `name`, `map_id`, `position_x`, `position_y`, `position_z`, `orientation`, `sort_order`, `random_weight`, `enabled`)
VALUES
(1, 'POI', '', 'Northshire Valley', 0, -8949.95, -132.493, 83.5312, 0, 10, 0, 1),
(2, 'POI', '', 'Coldridge Valley', 0, -6240.32, 331.033, 382.758, 6.17716, 20, 0, 1),
(3, 'POI', '', 'Shadowglen', 1, 10311.3, 832.463, 1326.41, 5.69632, 30, 0, 1),
(4, 'POI', '', 'Valley of Trials', 1, -618.518, -4251.67, 38.718, 0, 40, 0, 1),
(5, 'POI', '', 'Camp Narache', 1, -2917.58, -257.98, 52.9968, 0, 50, 0, 1),
(6, 'POI', '', 'Deathknell', 0, 1676.71, 1678.31, 121.67, 2.70526, 60, 0, 1)
ON DUPLICATE KEY UPDATE
  `category` = VALUES(`category`),
  `subcategory` = VALUES(`subcategory`),
  `name` = VALUES(`name`),
  `map_id` = VALUES(`map_id`),
  `position_x` = VALUES(`position_x`),
  `position_y` = VALUES(`position_y`),
  `position_z` = VALUES(`position_z`),
  `orientation` = VALUES(`orientation`),
  `sort_order` = VALUES(`sort_order`),
  `random_weight` = VALUES(`random_weight`),
  `enabled` = VALUES(`enabled`);

-- Back up the original Travel Permit row before rebinding it.
CREATE TABLE IF NOT EXISTS `item_template_backup_20261225_travel_permit`
  LIKE `item_template`;
INSERT IGNORE INTO `item_template_backup_20261225_travel_permit`
  SELECT * FROM `item_template` WHERE `entry` = 977028;

-- Right-clicking the Travel Permit now opens the gossip menu.
-- Spell 483 is the dummy use spell used by mod-travel-book so the stock
-- client sends the item-use request to the item script.
UPDATE `item_template`
SET `spellid_1` = 483,
    `spelltrigger_1` = 0,
    `ScriptName` = 'item_arcane_tome_of_displacement'
WHERE `entry` = 977028;
