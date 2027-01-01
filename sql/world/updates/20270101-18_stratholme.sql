-- Stratholme: the lines of the events, for every expansion

DELETE FROM `npc_script_text` WHERE `entry` IN (1039900, 1039901, 1039902, 1041800, 1041801, 1041802, 1041803, 1041804, 1041805, 1043500, 1044000, 1044001, 1044002, 1044003, 1044004, 1044005, 1044006, 1081200, 1081300, 1081301, 1091700, 1091701, 1113600, 1113601, 1113602, 1113603, 1603100, 1603101, 1603102);
INSERT INTO `npc_script_text` (`entry`, `text`, `creature_entry`, `id`, `type`, `language`, `probability`, `emote`, `duration`, `sound`, `broadcast_id`) VALUES
(1039900, 'An Ash\'ari Crystal has fallen! Stay true to the Lich King, my brethren, and attempt to resummon it.', 10399, 100, 14, 0, 100, 0, 0, 0, 6526),
(1039901, 'One of the Ash\'ari Crystals has been destroyed!  Slay the intruders!', 10399, 101, 14, 0, 100, 0, 0, 0, 6492),
(1039902, 'An Ash\'ari Crystal has been toppled! Restore the ziggurat before the Necropolis is vulnerable!', 10399, 102, 14, 0, 100, 0, 0, 0, 6527),
(1041800, 'Move back and hold the line!  We cannot fail or all will be lost!', 10418, 100, 14, 0, 100, 0, 0, 0, 6377),
(1041801, 'Move to the stairs and defend!', 10418, 101, 14, 0, 100, 0, 0, 0, 6378),
(1041802, 'The Scourge have broken into the Bastion!  Redouble your efforts!  We must not fail!', 10418, 102, 14, 0, 100, 0, 0, 0, 6436),
(1041803, 'They have broken into the Hall of Lights!  We must stop the intruders!', 10418, 103, 14, 0, 100, 0, 0, 0, 6379),
(1041804, 'The Scourge have broken through in all wings!  May the light defeat these foul creatures!  We shall fight to the last!', 10418, 104, 14, 0, 100, 0, 0, 0, 6439),
(1041805, 'This will not be the end of the Scarlet Crusade!  You will not break our line!', 10418, 105, 14, 0, 100, 0, 0, 0, 6380),
(1043500, 'Intruders at the Service Gate! Lord Rivendare must be warned!', 10435, 100, 14, 0, 100, 0, 0, 0, 0),
(1044000, 'The Ash\'ari Crystals have been destroyed! The Slaughterhouse is vulnerable!', 10440, 100, 14, 0, 100, 0, 0, 0, 6289),
(1044001, 'Intruders!  More pawns of the Argent Dawn, no doubt.  I already count one of their number among my prisoners.  Withdraw from my domain before she is executed!', 10440, 101, 14, 0, 100, 0, 0, 0, 11812),
(1044002, 'You\'re still here?  Your foolishness is amusing!  The Argent Dawn wench needn\'t suffer in vain.  Leave at once and she shall be spared!', 10440, 102, 14, 0, 100, 0, 0, 0, 11813),
(1044003, 'I shall take great pleasure in taking this poor wretch\'s life!  It\'s not too late, she needn\'t suffer in vain.  Turn back and her death shall be merciful!', 10440, 103, 14, 0, 100, 0, 0, 0, 11815),
(1044004, 'May this prisoner\'s death serve as a warning.  None shall defy the scourge and live!', 10440, 104, 14, 0, 100, 0, 0, 0, 11814),
(1044005, 'So you see fit to toy with the Lich King\'s creations? Ramstein, be sure to give the intruders a proper greeting.', 10440, 105, 14, 0, 100, 0, 0, 0, 6398),
(1044006, 'Time to take matters into my own hands. Come. Enter my domain and challenge the might of the Scourge!', 10440, 106, 14, 0, 100, 0, 0, 0, 6401),
(1081200, 'Today you have unmade what took me years to create! For this you shall all die by my hand!', 10812, 100, 14, 0, 100, 0, 0, 0, 6441),
(1081300, 'You fools think you can defeat me so easily? Face the true might of the Nathrezim!', 10813, 100, 14, 0, 100, 0, 0, 0, 6447),
(1081301, 'Damn you mortals! All my plans of revenge, all my hate... all burned to ash...', 10813, 101, 12, 0, 100, 0, 0, 0, 6442),
(1091700, 'Rivendare!  I come for you!', 10917, 100, 14, 0, 100, 0, 0, 0, 6236),
(1091701, 'Argh!', 10917, 101, 12, 0, 100, 0, 0, 0, 6237),
(1113600, 'Thanks to Egan', 11136, 100, 12, 0, 100, 0, 0, 0, 0),
(1113601, 'Rivendare must die', 11136, 101, 12, 0, 100, 0, 0, 0, 0),
(1113602, 'Who you gonna call?', 11136, 102, 12, 0, 100, 0, 0, 0, 0),
(1113603, 'Don\'t cross those beams!', 11136, 103, 12, 0, 100, 0, 0, 0, 0),
(1603100, 'You did it... you\'ve slain Baron Rivendare!  The Argent Dawn shall hear of your valiant deeds!', 16031, 100, 12, 0, 100, 0, 0, 0, 11931),
(1603101, 'Don\'t worry about me!  Slay this dreadful beast and cleanse this world of his foul taint!', 16031, 101, 14, 0, 100, 0, 0, 0, 11816),
(1603102, 'My death means nothing.... light... will... prevail!', 16031, 102, 14, 0, 100, 0, 0, 0, 11817);

-- objects of the events, only where they are missing

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 176346, 329, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 3682.24 AS `x`, -3401.63 AS `y`, 132.84 AS `z`, 3.87243 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.933973 AS `r2`, -0.357343 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 329 AND `entry` = 176346 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 176349, 329, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 3651.64 AS `x`, -3165.24 AS `y`, 128.157 AS `z`, 2.17619 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.885745 AS `r2`, 0.464173 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 329 AND `entry` = 176349 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 176350, 329, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 3660.31 AS `x`, -3476.31 AS `y`, 138.379 AS `z`, 1.49442 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.679596 AS `r2`, 0.733586 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 329 AND `entry` = 176350 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 176351, 329, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 3662.84 AS `x`, -3629.71 AS `y`, 138.513 AS `z`, 5.47596 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.392744 AS `r2`, -0.919648 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 329 AND `entry` = 176351 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 176352, 329, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 3567.3 AS `x`, -3351.87 AS `y`, 130.696 AS `z`, 5.47596 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.392744 AS `r2`, -0.919648 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 329 AND `entry` = 176352 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 176353, 329, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 3500.43 AS `x`, -3295.64 AS `y`, 131.034 AS `z`, 1.57623 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.709027 AS `r2`, 0.705182 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 329 AND `entry` = 176353 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 181071, 329, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 4044.34 AS `x`, -3334.22 AS `y`, 115.06 AS `z`, 2.74016 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.979924 AS `r2`, 0.199371 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 329 AND `entry` = 181071 AND `min_expansion` <= 3);

-- the objects are there in Vanilla, TBC and WotLK alike
UPDATE `gameobject_spawns` SET `min_expansion` = 1 WHERE `map` = 329 AND `entry` IN (181071) AND `min_expansion` IN (2, 3);
UPDATE `gameobject_spawns` SET `max_expansion` = 3 WHERE `map` = 329 AND `entry` IN (181071) AND `max_expansion` IN (1, 2);

-- the script calls these, they do not wait in the dungeon
DELETE FROM `creature_spawns` WHERE `map` = 329 AND `entry` IN (10439, 11030, 16031, 10808, 10813, 11054, 11136, 11142) AND `max_expansion` <= 3;
UPDATE `creature_spawns` SET `min_expansion` = 4 WHERE `map` = 329 AND `entry` IN (10439, 11030, 16031, 10808, 10813, 11054, 11136, 11142) AND `min_expansion` <= 3;

-- nobody could enter: the map of Vanilla and TBC had room for no player and sent the dead back into itself
UPDATE `worldmap_info` SET `maxplayers` = 5, `minlevel` = 45, `repopx` = 3392.32, `repopy` = -3378.48, `repopz` = 112.01, `repopentry` = 0, `flags` = 1 WHERE `entry` = 329 AND `expansion` = 1;

INSERT INTO `world_db_version` (`id`, `LastUpdate`) VALUES ('330', '20270101-18_stratholme');
