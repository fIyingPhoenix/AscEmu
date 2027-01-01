-- Razorfen Kraul: Willix the Importer
-- his lines and the way out of the kraul, for every expansion

DELETE FROM `npc_script_text` WHERE `entry` BETWEEN 450800 AND 450812;
INSERT INTO `npc_script_text` (`entry`, `text`, `creature_entry`, `id`, `type`, `language`, `probability`, `emote`, `duration`, `sound`, `broadcast_id`) VALUES
(450800, 'Woo hoo! Finally getting out of here. It\'s going to be rough though. Keep your eyes peeled for trouble.', 4508, 100, 12, 0, 100, 0, 0, 0, 1482),
(450801, 'Up there is where Charlga Razorflank resides. Blasted old crone.', 4508, 101, 12, 0, 100, 25, 0, 0, 1483),
(450802, 'There\'s blueleaf tuber in this trench! It\'s like gold waiting to be mined I tell you!', 4508, 102, 12, 0, 100, 0, 0, 0, 1484),
(450803, 'There could be danger around every corner here.', 4508, 103, 12, 0, 100, 0, 0, 0, 1485),
(450804, 'I don\'t see how these foul animals live in this place... sheesh it smells!', 4508, 104, 12, 0, 100, 0, 0, 0, 1486),
(450805, 'I think I see a way for us to get out of this big twisted mess of a bramble.', 4508, 105, 12, 0, 100, 0, 0, 0, 1487),
(450806, 'Glad to be out of that wretched trench. Not much nicer up here though!', 4508, 106, 12, 0, 100, 0, 0, 0, 1488),
(450807, 'Finally! I\'ll be glad to get out of this place.', 4508, 107, 12, 0, 100, 0, 0, 0, 1490),
(450808, 'I think I\'ll rest a moment and catch my breath before heading back to Ratchet. Thanks for all the help!', 4508, 108, 12, 0, 100, 0, 0, 0, 1493),
(450809, '$n heading this way fast! To arms!', 4508, 109, 12, 0, 100, 0, 0, 0, 1546),
(450810, 'Eek! $n coming right at us!', 4508, 110, 12, 0, 100, 0, 0, 0, 1544),
(450811, 'Egads! $n on me!', 4508, 111, 12, 0, 100, 0, 0, 0, 1545),
(450812, 'Help! Get this $n off of me!', 4508, 112, 12, 0, 100, 0, 0, 0, 1547);

DELETE FROM `creature_script_waypoints` WHERE `id` = 450800;
INSERT INTO `creature_script_waypoints` (`id`, `point`, `position_x`, `position_y`, `position_z`, `orientation`, `move_type`, `delay`, `action`, `action_chance`) VALUES
(450800, 1, 2194.38, 1791.65, 65.48, 0, 0, 5000, 0, 100),
(450800, 2, 2188.56, 1805.87, 64.45, 0, 0, 0, 0, 100),
(450800, 3, 2186.2, 1836.28, 59.859, 0, 0, 5000, 0, 100),
(450800, 4, 2163.27, 1851.67, 56.73, 0, 0, 0, 0, 100),
(450800, 5, 2140.22, 1845.02, 48.32, 0, 0, 0, 0, 100),
(450800, 6, 2131.5, 1804.29, 46.85, 0, 0, 0, 0, 100),
(450800, 7, 2096.18, 1789.03, 51.13, 0, 0, 3000, 0, 100),
(450800, 8, 2074.46, 1780.09, 55.64, 0, 0, 0, 0, 100),
(450800, 9, 2055.12, 1768.67, 58.46, 0, 0, 0, 0, 100),
(450800, 10, 2037.83, 1748.62, 60.27, 0, 0, 5000, 0, 100),
(450800, 11, 2037.51, 1728.94, 60.85, 0, 0, 0, 0, 100),
(450800, 12, 2044.7, 1711.71, 59.71, 0, 0, 0, 0, 100),
(450800, 13, 2067.66, 1701.84, 57.77, 0, 0, 0, 0, 100),
(450800, 14, 2078.91, 1704.54, 56.77, 0, 0, 0, 0, 100),
(450800, 15, 2097.65, 1715.24, 54.74, 0, 0, 3000, 0, 100),
(450800, 16, 2106.44, 1720.98, 54.41, 0, 0, 0, 0, 100),
(450800, 17, 2123.96, 1732.56, 52.27, 0, 0, 0, 0, 100),
(450800, 18, 2153.82, 1728.73, 51.92, 0, 0, 0, 0, 100),
(450800, 19, 2163.49, 1706.33, 54.42, 0, 0, 0, 0, 100),
(450800, 20, 2158.75, 1695.98, 55.7, 0, 0, 0, 0, 100),
(450800, 21, 2142.6, 1680.72, 58.24, 0, 0, 0, 0, 100),
(450800, 22, 2118.31, 1671.54, 59.21, 0, 0, 0, 0, 100),
(450800, 23, 2086.02, 1672.04, 61.24, 0, 0, 0, 0, 100),
(450800, 24, 2068.81, 1658.93, 61.24, 0, 0, 0, 0, 100),
(450800, 25, 2062.82, 1633.31, 64.35, 0, 0, 0, 0, 100),
(450800, 26, 2060.92, 1600.11, 62.41, 0, 0, 3000, 0, 100),
(450800, 27, 2063.05, 1589.16, 63.26, 0, 0, 0, 0, 100),
(450800, 28, 2063.67, 1577.22, 65.89, 0, 0, 0, 0, 100),
(450800, 29, 2057.94, 1560.68, 68.4, 0, 0, 0, 0, 100),
(450800, 30, 2052.56, 1548.05, 73.35, 0, 0, 0, 0, 100),
(450800, 31, 2045.22, 1543.4, 76.65, 0, 0, 0, 0, 100),
(450800, 32, 2034.35, 1543.01, 79.7, 0, 0, 0, 0, 100),
(450800, 33, 2029.95, 1542.94, 80.79, 0, 0, 0, 0, 100),
(450800, 34, 2021.34, 1538.67, 80.8, 0, 0, 0, 0, 100),
(450800, 35, 2012.45, 1549.48, 79.93, 0, 0, 0, 0, 100),
(450800, 36, 2008.05, 1554.92, 80.44, 0, 0, 0, 0, 100),
(450800, 37, 2006.54, 1562.72, 81.11, 0, 0, 0, 0, 100),
(450800, 38, 2003.8, 1576.43, 81.57, 0, 0, 0, 0, 100),
(450800, 39, 2000.57, 1590.06, 80.62, 0, 0, 0, 0, 100),
(450800, 40, 1998.96, 1596.87, 80.22, 0, 0, 0, 0, 100),
(450800, 41, 1991.19, 1600.82, 79.39, 0, 0, 0, 0, 100),
(450800, 42, 1980.71, 1601.44, 79.77, 0, 0, 0, 0, 100),
(450800, 43, 1967.22, 1600.18, 80.62, 0, 0, 0, 0, 100),
(450800, 44, 1956.43, 1596.97, 81.75, 0, 0, 0, 0, 100),
(450800, 45, 1954.87, 1592.02, 82.18, 0, 0, 3000, 0, 100),
(450800, 46, 1948.35, 1571.35, 80.96, 0, 0, 30000, 0, 100);

-- the script completes the quest, accepting it is not enough
UPDATE `quest_properties` SET `iscompletedbyspelleffect` = 1 WHERE `entry` = 1144;

-- the objects are there in Vanilla, TBC and WotLK alike
UPDATE `gameobject_spawns` SET `min_expansion` = 1 WHERE `map` = 47 AND `entry` IN (20920) AND `min_expansion` IN (2, 3);
UPDATE `gameobject_spawns` SET `max_expansion` = 3 WHERE `map` = 47 AND `entry` IN (20920) AND `max_expansion` IN (1, 2);

INSERT INTO `world_db_version` (`id`, `LastUpdate`) VALUES ('322', '20270101-10_razorfen_kraul');
