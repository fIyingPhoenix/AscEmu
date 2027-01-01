-- Sunken Temple: the lines of the events, for every expansion

DELETE FROM `npc_script_text` WHERE `entry` IN (571000, 844000, 844001, 844002, 844003, 844004, 844300, 849700, 849701, 849702, 849703, 1536200, 1536201, 1536202, 1536203, 1536204);
INSERT INTO `npc_script_text` (`entry`, `text`, `creature_entry`, `id`, `type`, `language`, `probability`, `emote`, `duration`, `sound`, `broadcast_id`) VALUES
(571000, 'The shield be down! Rise up Atal\'ai! Rise up!', 5710, 100, 14, 0, 100, 0, 0, 5861, 4490),
(844000, 'HAKKAR LIVES!', 8440, 100, 14, 0, 100, 0, 0, 5870, 6254),
(844001, 'I TASTE THE BLOOD OF LIFE!', 8440, 101, 14, 0, 100, 0, 0, 5868, 6252),
(844002, 'I DRAW CLOSER TO THIS WORLD!', 8440, 102, 14, 0, 100, 0, 0, 5867, 4543),
(844003, 'I AM NEAR!', 8440, 103, 14, 0, 100, 0, 0, 5869, 6253),
(844004, 'NOOOO!!', 8440, 104, 14, 0, 100, 0, 0, 0, 4544),
(844300, 'I AM HERE!', 8443, 100, 14, 0, 100, 0, 0, 0, 4545),
(849700, 'You must not summon our god!', 8497, 100, 12, 0, 100, 0, 0, 0, 4530),
(849701, 'Stop!  Infidels!', 8497, 101, 12, 0, 100, 0, 0, 0, 4532),
(849702, 'No!  We cannot allow you to summon Hakkar!', 8497, 102, 12, 0, 100, 0, 0, 0, 4529),
(849703, 'No!  You must not do this!', 8497, 103, 12, 0, 100, 0, 0, 0, 4531),
(1536200, 'The walls of the chamber tremble. Something is happening...', 15362, 100, 16, 0, 100, 0, 0, 0, 11191),
(1536201, 'Be steadfast, champion. I know why it is that you are here and I know what it is that you seek. Eranikus will not give up the shard freely. He has been twisted... twisted by the same force that you seek to destroy.', 15362, 101, 12, 0, 100, 0, 0, 0, 11193),
(1536202, 'Are you really surprised? Is it hard to believe that the power of an Old God could reach even inside the Dream? It is true - Eranikus, Tyrant of the Dream, wages a battle against us all. The Nightmare follows in his wake of destruction.', 15362, 102, 12, 0, 100, 0, 0, 0, 11194),
(1536203, 'Understand this, Eranikus wants nothing more than to be brought to Azeroth from the Dream. Once he is out, he will stop at nothing to destroy my physical manifestation. This, however, is the only way in which you could recover the scepter shard.', 15362, 103, 12, 0, 100, 0, 0, 0, 11195),
(1536204, 'You will bring him back into this world, champion. ', 15362, 104, 12, 0, 100, 0, 0, 0, 11196);

-- objects of the events, only where they are missing

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148418, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -435.975 AS `x`, 249.375 AS `y`, -90.8275 AS `z`, 1.22173 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.573576 AS `r2`, 0.819152 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148418 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148419, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -498.729 AS `x`, 250.433 AS `y`, -90.8275 AS `z`, -3.10665 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.999847 AS `r2`, 0.0174693 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148419 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148420, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -498.091 AS `x`, 302.458 AS `y`, -90.8275 AS `z`, 3.07177 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.999391 AS `r2`, 0.0349061 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148420 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148421, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -435.404 AS `x`, 302.006 AS `y`, -90.8275 AS `z`, 2.79252 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.984807 AS `r2`, 0.173652 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148421 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148830, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -515.553 AS `x`, 95.2582 AS `y`, -148.74 AS `z`, -1.50098 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.681998 AS `r2`, 0.731354 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148830 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148831, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -419.849 AS `x`, 94.4837 AS `y`, -148.74 AS `z`, 1.53589 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.694658 AS `r2`, 0.71934 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148831 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148832, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -491.4 AS `x`, 135.97 AS `y`, -148.74 AS `z`, -2.68781 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.97437 AS `r2`, 0.224951 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148832 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148833, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -491.491 AS `x`, 53.4818 AS `y`, -148.74 AS `z`, -0.610864 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.300705 AS `r2`, 0.953717 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148833 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148834, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -443.855 AS `x`, 136.101 AS `y`, -148.74 AS `z`, 2.53072 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.953716 AS `r2`, 0.300708 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148834 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148835, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -443.417 AS `x`, 53.8312 AS `y`, -148.74 AS `z`, 0.471238 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.233445 AS `r2`, 0.97237 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148835 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148838, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -476.269 AS `x`, 94.412 AS `y`, -189.73 AS `z`, 1.58825 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.71325 AS `r2`, 0.70091 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148838 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148883, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -515.68 AS `x`, 95.1875 AS `y`, -148.74 AS `z`, -0.139624 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.0697556 AS `r2`, 0.997564 AS `r3`, 180 AS `t`
UNION ALL SELECT -419.627 AS `x`, 94.2566 AS `y`, -148.74 AS `z`, 2.04204 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.85264 AS `r2`, 0.522499 AS `r3`, 180 AS `t`
UNION ALL SELECT -491.417 AS `x`, 136.021 AS `y`, -148.74 AS `z`, 0.872664 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.422618 AS `r2`, 0.906308 AS `r3`, 180 AS `t`
UNION ALL SELECT -491.569 AS `x`, 53.2322 AS `y`, -148.74 AS `z`, -2.33874 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.920505 AS `r2`, 0.390732 AS `r3`, 180 AS `t`
UNION ALL SELECT -443.952 AS `x`, 136.128 AS `y`, -148.74 AS `z`, 0.209439 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.104528 AS `r2`, 0.994522 AS `r3`, 180 AS `t`
UNION ALL SELECT -443.355 AS `x`, 53.7631 AS `y`, -148.74 AS `z`, 2.37364 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.927183 AS `r2`, 0.374608 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148883 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148937, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -491.682 AS `x`, 52.1352 AS `y`, -173.66 AS `z`, -2.426 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.936671 AS `r2`, 0.35021 AS `r3`, 180 AS `t`
UNION ALL SELECT -414.995 AS `x`, 94.9034 AS `y`, -172.939 AS `z`, -0.139624 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.0697556 AS `r2`, 0.997564 AS `r3`, 180 AS `t`
UNION ALL SELECT -443.315 AS `x`, 137.201 AS `y`, -173.656 AS `z`, 0.209439 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.104528 AS `r2`, 0.994522 AS `r3`, 180 AS `t`
UNION ALL SELECT -492.192 AS `x`, 137.129 AS `y`, -173.643 AS `z`, -2.33874 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.920505 AS `r2`, 0.390732 AS `r3`, 180 AS `t`
UNION ALL SELECT -516.554 AS `x`, 94.296 AS `y`, -173.651 AS `z`, -2.426 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.936671 AS `r2`, 0.35021 AS `r3`, 180 AS `t`
UNION ALL SELECT -442.858 AS `x`, 52.5523 AS `y`, -173.662 AS `z`, 2.04204 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.85264 AS `r2`, 0.522499 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148937 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 148998, 109, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT -451.389 AS `x`, 272.707 AS `y`, -90.8275 AS `z`, 2.49582 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`
UNION ALL SELECT -467.622 AS `x`, 290.573 AS `y`, -90.8275 AS `z`, 0.523598 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`
UNION ALL SELECT -477.915 AS `x`, 285.49 AS `y`, -90.8275 AS `z`, -1.97222 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`
UNION ALL SELECT -456.843 AS `x`, 261.305 AS `y`, -90.8275 AS `z`, 0.715585 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`
UNION ALL SELECT -467.861 AS `x`, 257.761 AS `y`, -90.8275 AS `z`, -3.12412 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`
UNION ALL SELECT -456.914 AS `x`, 286.912 AS `y`, -90.8275 AS `z`, 1.09956 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`
UNION ALL SELECT -482.814 AS `x`, 271.267 AS `y`, -90.8275 AS `z`, -0.017452 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`
UNION ALL SELECT -476.698 AS `x`, 260.68 AS `y`, -90.8275 AS `z`, -1.23918 AS `o`, 0 AS `r0`, 0 AS `r1`, 0 AS `r2`, 1 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 109 AND `entry` = 148998 AND `min_expansion` <= 3);

-- the objects are there in Vanilla, TBC and WotLK alike
UPDATE `gameobject_spawns` SET `min_expansion` = 1 WHERE `map` = 109 AND `entry` IN (148838, 148883, 148937, 149431, 149432, 149433) AND `min_expansion` IN (2, 3);
UPDATE `gameobject_spawns` SET `max_expansion` = 3 WHERE `map` = 109 AND `entry` IN (148838, 148883, 148937, 149431, 149432, 149433) AND `max_expansion` IN (1, 2);

-- the script calls these, they do not wait in the dungeon
DELETE FROM `creature_spawns` WHERE `map` = 109 AND `entry` IN (8437, 8443, 8497) AND `max_expansion` <= 3;
UPDATE `creature_spawns` SET `min_expansion` = 4 WHERE `map` = 109 AND `entry` IN (8437, 8443, 8497) AND `min_expansion` <= 3;

INSERT INTO `world_db_version` (`id`, `LastUpdate`) VALUES ('327', '20270101-15_sunken_temple');
