-- Dire Maul: the lines and the ways of the events, for every expansion

DELETE FROM `npc_script_text` WHERE `entry` IN (1146600, 1148600, 1424100, 1424101, 1432300, 1432400, 1432500, 1435300, 1435301, 1450000, 1450001, 1450002, 1450003, 1450004);
INSERT INTO `npc_script_text` (`entry`, `text`, `creature_entry`, `id`, `type`, `language`, `probability`, `emote`, `duration`, `sound`, `broadcast_id`) VALUES
(1146600, 'The demon is loose!  Quickly we must restrain him!', 11466, 100, 14, 0, 100, 0, 0, 0, 9364),
(1148600, 'Who dares disrupt the sanctity of Eldre\'Thalas? Face me, cowards!', 11486, 100, 14, 0, 100, 0, 0, 0, 9407),
(1424100, 'At last... Freed from his cursed grasp!', 14241, 100, 14, 0, 100, 0, 0, 0, 9104),
(1424101, 'As you wish...', 14241, 101, 12, 0, 100, 0, 0, 0, 9099),
(1432300, 'Doh!', 14323, 100, 12, 0, 100, 0, 0, 0, 9482),
(1432400, 'The king is dead - OH NOES!  Summon Mizzle da Crafty!  He knows what to do next!', 14324, 100, 14, 0, 100, 0, 0, 0, 9472),
(1432500, 'Hey, who Fengus callin\' a gnoll lover?!  Take da prisoners to da king; you smart to bring them with their weapons and show da king that they a threat.  I\'ll go see if Fengus talk smack when I give him da beatdown!  HAR!', 14325, 100, 14, 0, 100, 0, 0, 0, 9416),
(1435300, 'OH NOES!  Da king is dead!  Uh... hail to da new king!  Yeah!', 14353, 100, 14, 0, 100, 0, 0, 0, 9348),
(1435301, 'Yar, he\'s dead all right.  That makes you da new king... well, all of you!  Gordok is yours now, boss!  You should talk to me so you can learn everything there is about being da king!  I was... is his assistant!  Yeah, that\'s why I\'m called da crafty one!', 14353, 101, 12, 0, 100, 0, 0, 0, 9411),
(1450000, 'Ah, freedom!  Although brief, so sweet it is...', 14500, 100, 14, 0, 100, 0, 0, 0, 9705),
(1450001, 'Well duties call, yes?  First, the bell... to give you vigor!', 14500, 101, 12, 0, 100, 0, 0, 0, 9702),
(1450002, 'Next, I\'ll place the wheel... to protect you from harm.', 14500, 102, 12, 0, 100, 0, 0, 0, 9703),
(1450003, 'And finally the candle... to burn those who would thwart you!', 14500, 103, 12, 0, 100, 0, 0, 0, 9704),
(1450004, '$n, my duties are complete and I shall now take my leave.  Luck to you my $gfellow:lady;, and remember to keep the Bell, Wheel and Candle working!', 14500, 104, 12, 0, 100, 0, 0, 0, 9706);

DELETE FROM `creature_script_waypoints` WHERE `id` IN (1424100, 1432500, 1435300, 1450000);
INSERT INTO `creature_script_waypoints` (`id`, `point`, `position_x`, `position_y`, `position_z`, `orientation`, `move_type`, `delay`, `action`, `action_chance`) VALUES
(1424100, 1, -46.5029, -268.536, -57.4978, 0, 0, 0, 0, 100),
(1424100, 2, -10.6115, -281.676, -53.7415, 0, 0, 0, 0, 100),
(1424100, 3, 17.2824, -286.947, -52.2818, 0, 0, 0, 0, 100),
(1424100, 4, 74.1724, -272.765, -54.8267, 0, 0, 0, 0, 100),
(1424100, 5, 117.401, -277.83, -55.8552, 0, 0, 0, 0, 100),
(1432500, 1, 537.614, 481.984, 29.4634, 0, 0, 0, 0, 100),
(1432500, 2, 492.961, 482.695, 29.4626, 0, 0, 0, 0, 100),
(1432500, 3, 491.612, 531.3, 27.9143, 0, 0, 0, 0, 100),
(1432500, 4, 540.209, 535.683, 27.9186, 0, 0, 0, 0, 100),
(1432500, 5, 585.913, 535.829, 6.77017, 0, 0, 0, 0, 100),
(1432500, 6, 586.855, 563.096, -4.75541, 0, 0, 0, 0, 100),
(1432500, 7, 587.005, 593.865, -4.7554, 0, 0, 0, 0, 100),
(1432500, 8, 538.365, 591.855, -4.75477, 0, 0, 0, 0, 100),
(1432500, 9, 491.177, 591.806, -21.8241, 0, 0, 0, 0, 100),
(1432500, 10, 478.263, 591.427, -25.4061, 0, 0, 0, 0, 100),
(1432500, 11, 478.058, 579.173, -25.4021, 0, 0, 0, 0, 100),
(1432500, 12, 527.757, 579.964, -25.4026, 0, 0, 0, 0, 100),
(1432500, 13, 558.312, 582.136, -25.4027, 0, 0, 0, 0, 100),
(1432500, 14, 558.167, 541.215, -25.4, 0, 0, 0, 0, 100),
(1432500, 15, 512.609, 542.44, -25.3957, 0, 0, 0, 0, 100),
(1432500, 16, 467.379, 542.869, -24.5404, 0, 0, 0, 0, 100),
(1432500, 17, 431.992, 543.88, -18.3306, 0, 0, 0, 0, 100),
(1432500, 18, 409.537, 536.034, -17.201, 0, 0, 0, 0, 100),
(1432500, 19, 390.534, 511.588, -12.7705, 0, 0, 0, 0, 100),
(1432500, 20, 385.664, 462.626, -7.21953, 0, 0, 0, 0, 100),
(1432500, 21, 385.275, 413.142, -1.67213, 0, 0, 0, 0, 100),
(1432500, 22, 384.235, 365.147, 0.719257, 0, 0, 0, 0, 100),
(1432500, 23, 385.737, 335.804, 2.8716, 0, 0, 0, 0, 100),
(1432500, 24, 385.667, 297.633, 11.2037, 0, 0, 0, 0, 100),
(1432500, 25, 384.43, 255.936, 11.4396, 0, 0, 0, 0, 100),
(1435300, 1, 683.297, 484.384, 29.5445, 0, 1, 0, 0, 100),
(1435300, 2, 728.943, 483.297, 28.1818, 0, 1, 0, 0, 100),
(1435300, 3, 757.399, 482.508, 28.1779, 0, 1, 0, 0, 100),
(1435300, 4, 768.05, 482.501, 29.5416, 0, 1, 0, 0, 100),
(1435300, 5, 778.071, 482.738, 34.932, 0, 1, 0, 0, 100),
(1435300, 6, 784.581, 481.701, 37.198, 0, 1, 0, 0, 100),
(1435300, 7, 816.53, 482.302, 37.3182, 0, 1, 1000, 0, 100),
(1450000, 1, -37.9392, 812.805, -29.4525, 0, 0, 8000, 0, 100),
(1450000, 2, -27.001, 813.741, -29.5358, 0, 0, 7000, 0, 100),
(1450000, 3, -45.8222, 821.969, -29.5358, 0, 0, 7000, 0, 100),
(1450000, 4, -43.6275, 802.103, -29.5358, 0, 0, 7000, 0, 100),
(1450000, 5, -38.7195, 812.015, -29.5358, 0, 0, 30000, 0, 100);

-- objects of the events, only where they are missing

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 177257, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -92.3458 AS `x`, 442.67 AS `y`, 28.547 AS `z`, 0.418879 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.207911 AS `r2`, 0.978148 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 177257 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 177258, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 121.222 AS `x`, 429.092 AS `y`, 28.4548 AS `z`, 0.418879 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.207911 AS `r2`, 0.978148 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 177258 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 177259, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 12.9412 AS `x`, 277.931 AS `y`, -8.93289 AS `z`, 0 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 177259 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179504, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 78.1384 AS `x`, 737.402 AS `y`, -24.6216 AS `z`, 0 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179504 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179505, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -155.434 AS `x`, 734.166 AS `y`, -24.6216 AS `z`, 0 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179505 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179502, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 277.695 AS `x`, -423.25 AS `y`, -120.04 AS `z`, -2.92342 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.994056 AS `r2`, 0.108872 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179502 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179503, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -38.9654 AS `x`, 813.709 AS `y`, -27.3178 AS `z`, 0 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179503 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179512, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 558.652 AS `x`, 550.057 AS `y`, -25.4008 AS `z`, 0 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.771625 AS `r2`, 0.636078 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179512 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179559, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 275.82 AS `x`, -424.098 AS `y`, -119.962 AS `z`, -1.93732 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.824126 AS `r2`, 0.566406 AS `r3`, 180 AS `t`
UNION ALL SELECT 274.34 AS `x`, -424.026 AS `y`, -119.962 AS `z`, 0.628317 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.309016 AS `r2`, 0.951057 AS `r3`, 180 AS `t`
UNION ALL SELECT 275.153 AS `x`, -424.891 AS `y`, -119.962 AS `z`, -1.41372 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.649447 AS `r2`, 0.760406 AS `r3`, 180 AS `t`
UNION ALL SELECT 275.296 AS `x`, -423.466 AS `y`, -119.962 AS `z`, -2.75761 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.981627 AS `r2`, 0.190812 AS `r3`, 180 AS `t`
UNION ALL SELECT 275.341 AS `x`, -422.537 AS `y`, -119.962 AS `z`, 2.77507 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.983254 AS `r2`, 0.182238 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179559 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179563, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 116.105 AS `x`, 638.89 AS `y`, -48.467 AS `z`, -1.76278 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.771625 AS `r2`, 0.636078 AS `r3`, 7200 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179563 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179564, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 808.37 AS `x`, 482.128 AS `y`, 37.3182 AS `z`, -3.08918 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.999657 AS `r2`, 0.0262016 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179564 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179668, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -38.5911 AS `x`, 812.632 AS `y`, -29.5358 AS `z`, 0.401425 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179668 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179669, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -25.8848 AS `x`, 798.921 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -28.8647 AS `x`, 828.021 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -57.1792 AS `x`, 812.96 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179669 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179670, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -37.3899 AS `x`, 793.225 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -21.8534 AS `x`, 820.043 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -50.8857 AS `x`, 826.376 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179670 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179671, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -53.5593 AS `x`, 801.216 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -20.693 AS `x`, 807.962 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -38.9241 AS `x`, 831.486 AS `y`, -29.5358 AS `z`, -2.00713 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179671 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179672, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -46.7888 AS `x`, 822.351 AS `y`, -29.5358 AS `z`, -0.855211 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.414693 AS `r2`, 0.909961 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179672 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179673, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -43.4643 AS `x`, 800.206 AS `y`, -29.5358 AS `z`, 0.698132 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.34202 AS `r2`, 0.939693 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179673 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179674, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -26.4932 AS `x`, 814.841 AS `y`, -29.5358 AS `z`, 0.59341 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.292371 AS `r2`, 0.956305 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179674 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 179681, 429, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -39.3283 AS `x`, 812.609 AS `y`, -29.5358 AS `z`, -2.87979 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -82.9582 AS `x`, 866.112 AS `y`, -28.6244 AS `z`, -0.872664 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -15.0206 AS `x`, 878.409 AS `y`, -28.5044 AS `z`, -1.91986 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -97.5622 AS `x`, 848.091 AS `y`, -28.6988 AS `z`, -0.523598 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -98.1468 AS `x`, 778.083 AS `y`, -28.3443 AS `z`, 0.541051 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -105.782 AS `x`, 826.821 AS `y`, -28.5458 AS `z`, -0.191985 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT 20.9339 AS `x`, 848.326 AS `y`, -28.517 AS `z`, -2.61799 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -14.4863 AS `x`, 747.953 AS `y`, -28.8277 AS `z`, 1.91986 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT 5.8428 AS `x`, 865.497 AS `y`, -28.7417 AS `z`, -2.28638 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -62.4677 AS `x`, 878.058 AS `y`, -28.8368 AS `z`, -1.20428 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT 29.2777 AS `x`, 824.413 AS `y`, -28.4003 AS `z`, -2.9845 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -37.7177 AS `x`, 743.281 AS `y`, -28.7158 AS `z`, 1.5708 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -61.2501 AS `x`, 747.296 AS `y`, -28.4663 AS `z`, 1.23918 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT 21.162 AS `x`, 778.232 AS `y`, -28.4788 AS `z`, 2.60054 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT 29.5943 AS `x`, 801.049 AS `y`, -28.4482 AS `z`, 2.96704 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT 5.62079 AS `x`, 759.756 AS `y`, -28.3198 AS `z`, 2.25147 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -106.235 AS `x`, 800.934 AS `y`, -28.6321 AS `z`, 0.174532 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -39.7076 AS `x`, 882.205 AS `y`, -28.8242 AS `z`, -1.53589 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`
UNION ALL SELECT -82.6964 AS `x`, 759.662 AS `y`, -28.6398 AS `z`, 0.890117 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 0 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 429 AND `entry` = 179681 AND `min_expansion` <= 3);

-- the objects are there in Vanilla, TBC and WotLK alike
UPDATE `gameobject_spawns` SET `min_expansion` = 1 WHERE `map` = 429 AND `entry` IN (176907, 177220, 179502, 179550, 179559, 179668, 179669, 179670, 179671, 179672, 179673, 179674, 179681) AND `min_expansion` IN (2, 3);
UPDATE `gameobject_spawns` SET `max_expansion` = 3 WHERE `map` = 429 AND `entry` IN (176907, 177220, 179502, 179550, 179559, 179668, 179669, 179670, 179671, 179672, 179673, 179674, 179681) AND `max_expansion` IN (1, 2);

-- the script calls these, they do not wait in the dungeon
DELETE FROM `creature_spawns` WHERE `map` = 429 AND `entry` IN (14241, 14482, 14483, 14504, 14353) AND `max_expansion` <= 3;
UPDATE `creature_spawns` SET `min_expansion` = 4 WHERE `map` = 429 AND `entry` IN (14241, 14482, 14483, 14504, 14353) AND `min_expansion` <= 3;

INSERT INTO `world_db_version` (`id`, `LastUpdate`) VALUES ('329', '20270101-17_dire_maul');
