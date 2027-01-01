-- Razorfen Downs: Belnistrasz
-- his lines and the way to the idol, for every expansion

DELETE FROM `npc_script_text` WHERE `entry` BETWEEN 851600 AND 851609;
INSERT INTO `npc_script_text` (`entry`, `text`, `creature_entry`, `id`, `type`, `language`, `probability`, `emote`, `duration`, `sound`, `broadcast_id`) VALUES
(851600, 'All right, stay close. These fiends will jump right out of the shadows at you if you let your guard down.', 8516, 100, 12, 0, 100, 0, 0, 0, 4493),
(851601, 'Okay, here we go. It\'s going to take about five minutes to shut this thing down through the ritual. Once I start, keep the vermin off of me or it will be the end of us all!', 8516, 101, 12, 0, 100, 0, 0, 0, 4501),
(851602, 'Three minutes left -- I can feel the energy starting to build! Keep up the solid defense!', 8516, 102, 14, 0, 100, 0, 0, 0, 4504),
(851603, 'Just two minutes to go! We\'re half way there, but don\'t let your guard down!', 8516, 103, 14, 0, 100, 0, 0, 0, 4505),
(851604, 'One more minute! Hold on now, the ritual is about to take hold!', 8516, 104, 14, 0, 100, 0, 0, 0, 4506),
(851605, 'That\'s it -- we made it! The ritual is set in motion, and idol fires are about to go out for good! You truly are the heroes I thought you would be!', 8516, 105, 14, 0, 100, 4, 0, 0, 4507),
(851606, 'Argh, I need help here!', 8516, 106, 12, 0, 100, 0, 0, 0, 9005),
(851607, 'Watch out for the $N!', 8516, 107, 12, 0, 100, 0, 0, 0, 9006),
(851608, 'Incoming $N - look sharp, friends!', 8516, 108, 12, 0, 100, 0, 0, 0, 9007),
(851609, 'You\'ll rue the day you crossed me, $N.', 8516, 109, 12, 0, 100, 0, 0, 0, 9008);

DELETE FROM `creature_script_waypoints` WHERE `id` = 851600;
INSERT INTO `creature_script_waypoints` (`id`, `point`, `position_x`, `position_y`, `position_z`, `orientation`, `move_type`, `delay`, `action`, `action_chance`) VALUES
(851600, 1, 2603.18, 725.259, 54.6927, 0, 0, 0, 0, 100),
(851600, 2, 2587.13, 734.392, 55.231, 0, 0, 0, 0, 100),
(851600, 3, 2570.69, 753.572, 54.5855, 0, 0, 0, 0, 100),
(851600, 4, 2558.51, 747.66, 54.4482, 0, 0, 0, 0, 100),
(851600, 5, 2544.23, 772.924, 47.9255, 0, 0, 0, 0, 100),
(851600, 6, 2530.08, 797.475, 45.97, 0, 0, 0, 0, 100),
(851600, 7, 2521.83, 799.127, 44.3061, 0, 0, 0, 0, 100),
(851600, 8, 2502.61, 789.222, 39.5074, 0, 0, 0, 0, 100),
(851600, 9, 2495.25, 789.406, 39.499, 0, 0, 0, 0, 100),
(851600, 10, 2488.07, 802.455, 42.9834, 0, 0, 0, 0, 100),
(851600, 11, 2486.64, 826.649, 43.6363, 0, 0, 0, 0, 100),
(851600, 12, 2492.64, 835.166, 45.1427, 0, 0, 0, 0, 100),
(851600, 13, 2505.02, 847.564, 47.6487, 0, 0, 0, 0, 100),
(851600, 14, 2538.96, 877.362, 47.6781, 0, 0, 0, 0, 100),
(851600, 15, 2546.07, 885.672, 47.6789, 0, 0, 0, 0, 100),
(851600, 16, 2548.02, 897.584, 47.7277, 0, 0, 0, 0, 100),
(851600, 17, 2544.29, 909.116, 46.2506, 0, 0, 0, 0, 100),
(851600, 18, 2523.6, 920.306, 45.8717, 0, 0, 0, 0, 100),
(851600, 19, 2522.69, 933.546, 47.5769, 0, 0, 0, 0, 100),
(851600, 20, 2531.63, 959.893, 49.4111, 0, 0, 0, 0, 100),
(851600, 21, 2540.23, 973.338, 50.1241, 0, 0, 0, 0, 100),
(851600, 22, 2547.21, 977.489, 49.9759, 0, 0, 0, 0, 100),
(851600, 23, 2558.75, 969.243, 50.7353, 0, 0, 0, 0, 100),
(851600, 24, 2575.6, 950.138, 52.846, 0, 0, 0, 0, 100);

-- the script completes the quest, accepting it is not enough
UPDATE `quest_properties` SET `iscompletedbyspelleffect` = 1 WHERE `entry` = 3525;

-- the script calls these, they do not wait in the dungeon
DELETE FROM `creature_spawns` WHERE `map` = 129 AND `entry` IN (7349, 7351, 7355) AND `max_expansion` <= 3;
UPDATE `creature_spawns` SET `min_expansion` = 4 WHERE `map` = 129 AND `entry` IN (7349, 7351, 7355) AND `min_expansion` <= 3;

INSERT INTO `world_db_version` (`id`, `LastUpdate`) VALUES ('323', '20270101-11_razorfen_downs');
