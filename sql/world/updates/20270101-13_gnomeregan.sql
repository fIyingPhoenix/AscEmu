-- Gnomeregan: Blastmaster Emi Shortfuse, Grubbis, Mekgineer Thermaplugg and Kernobee
-- their lines and paths, for every expansion

DELETE FROM `npc_script_text` WHERE `entry` BETWEEN 799800 AND 799823 OR `entry` = 736100 OR `entry` BETWEEN 780000 AND 780003;
INSERT INTO `npc_script_text` (`entry`, `text`, `creature_entry`, `id`, `type`, `language`, `probability`, `emote`, `duration`, `sound`, `broadcast_id`) VALUES
(799800, 'With your help, I can evaluate these tunnels.', 7998, 100, 12, 0, 100, 1, 0, 0, 4050),
(799801, 'Let\'s see if we can find out where these Troggs are coming from.... and put a stop to the invasion!', 7998, 101, 12, 0, 100, 1, 0, 0, 4051),
(799802, 'Such devastation... what a horrible mess...', 7998, 102, 12, 0, 100, 5, 0, 0, 4052),
(799803, 'It\'s quiet here....', 7998, 103, 12, 0, 100, 1, 0, 0, 4129),
(799804, '...too quiet.', 7998, 104, 12, 0, 100, 1, 0, 0, 4130),
(799805, 'Look! Over there at the tunnel wall!', 7998, 105, 12, 0, 100, 25, 0, 0, 4131),
(799806, 'Trogg incursion! Defend me while I blast the hole closed!', 7998, 106, 12, 0, 100, 5, 0, 0, 4132),
(799807, 'Get this, $n off of me!', 7998, 107, 12, 0, 100, 0, 0, 0, 5161),
(799808, 'I don\'t think one charge is going to cut it. Keep fending them off!', 7998, 108, 12, 0, 100, 0, 0, 0, 4133),
(799809, 'The charges are set. Get back before they blow!', 7998, 109, 12, 0, 100, 5, 0, 0, 4134),
(799810, 'Incoming blast in 10 seconds!', 7998, 110, 14, 0, 100, 5, 0, 0, 4135),
(799811, 'Incoming blast in 5 seconds. Clear the tunnel! Stay back!', 7998, 111, 14, 0, 100, 5, 0, 0, 4136),
(799812, 'FIRE IN THE HOLE!', 7998, 112, 14, 0, 100, 25, 0, 0, 0),
(799813, 'Well done! Without your help I would have never been able to thwart that wave of troggs.', 7998, 113, 12, 0, 100, 4, 0, 0, 4206),
(799814, 'Did you hear something?', 7998, 114, 12, 0, 100, 6, 0, 0, 492),
(799815, 'I heard something over there.', 7998, 115, 12, 0, 100, 25, 0, 0, 4208),
(799816, 'More troggs! Ward them off as I prepare the explosives!', 7998, 116, 12, 0, 100, 0, 0, 0, 4209),
(799817, 'The final charge is set. Stand back!', 7998, 117, 12, 0, 100, 1, 0, 0, 4325),
(799818, '10 seconds to blast! Stand back!!!', 7998, 118, 14, 0, 100, 5, 0, 0, 4326),
(799819, '5 seconds until detonation!!!!!', 7998, 119, 14, 0, 100, 5, 0, 0, 4327),
(799820, 'Nice work! I\'ll set off the charges to prevent any more troggs from making it to the surface.', 7998, 120, 12, 0, 100, 1, 0, 0, 4329),
(799821, 'FIRE IN THE HOLE!', 7998, 121, 14, 0, 100, 0, 0, 0, 4137),
(799822, 'Superb! Because of your help, my people stand a chance of re-taking our beloved city. Three cheers to you!', 7998, 122, 12, 0, 100, 0, 0, 0, 4446),
(799823, '$n attacking! Help!', 7998, 123, 12, 0, 100, 0, 0, 0, 5164),
(736100, 'We come from below! You can never stop us!', 7361, 100, 14, 0, 100, 1, 0, 0, 4328),
(780000, 'Usurpers! Gnomeregan is mine!', 7800, 100, 14, 0, 100, 0, 0, 5807, 6173),
(780001, 'My machines are the future! They\'ll destroy you all!', 7800, 101, 14, 0, 100, 0, 0, 5808, 6174),
(780002, 'Explosions! MORE explosions! I\'ve got to have more explosions!', 7800, 102, 14, 0, 100, 0, 0, 5809, 0),
(780003, '...and stay dead!', 7800, 103, 14, 0, 100, 0, 0, 5810, 0);

DELETE FROM `creature_script_waypoints` WHERE `id` IN (799800, 799801, 736100, 621500);
INSERT INTO `creature_script_waypoints` (`id`, `point`, `position_x`, `position_y`, `position_z`, `orientation`, `move_type`, `delay`, `action`, `action_chance`) VALUES
(799800, 1, -510.13, -132.69, -152.5, 0, 0, 0, 0, 100),
(799800, 2, -511.099, -129.74, -153.845, 0, 0, 0, 0, 100),
(799800, 3, -511.79, -127.476, -155.551, 0, 0, 0, 0, 100),
(799800, 4, -512.969, -124.926, -156.115, 0, 0, 5000, 0, 100),
(799800, 5, -513.972, -120.236, -156.116, 0, 0, 0, 0, 100),
(799800, 6, -514.388, -115.19, -156.117, 0, 0, 0, 0, 100),
(799800, 7, -514.304, -111.478, -155.52, 0, 0, 0, 0, 100),
(799800, 8, -514.84, -107.663, -154.893, 0, 0, 0, 0, 100),
(799800, 9, -518.994, -101.416, -154.648, 0, 0, 27000, 0, 100),
(799800, 10, -526.998, -98.1488, -155.625, 0, 0, 0, 0, 100),
(799800, 11, -534.569, -105.41, -155.989, 0, 0, 30000, 0, 100),
(799800, 12, -535.534, -104.695, -155.971, 0, 0, 0, 0, 100),
(799800, 13, -541.63, -98.6583, -155.858, 0, 0, 25000, 0, 100),
(799800, 14, -535.092, -99.9175, -155.974, 0, 0, 0, 0, 100),
(799800, 15, -519.01, -101.51, -154.677, 0, 0, 0, 0, 100),
(799801, 16, -504.466, -97.848, -150.955, 0, 0, 30000, 0, 100),
(799801, 17, -506.907, -89.1474, -151.083, 0, 0, 23000, 0, 100),
(799801, 18, -512.758, -101.902, -153.198, 0, 0, 0, 0, 100),
(799801, 19, -519.988, -124.848, -156.128, 0, 0, 0, 0, 100),
(736100, 1, -489.406, -87.6199, -147.779, 0, 0, 0, 0, 100),
(736100, 2, -516.172, -98.4207, -153.697, 0, 0, 0, 0, 100),
(736100, 3, -520.077, -124.682, -156.128, 0, 0, 0, 0, 100),
(621500, 1, -489.849, -92.7458, -147.941, 0, 0, 0, 0, 100),
(621500, 2, -504.682, -92.7483, -151.001, 0, 0, 0, 0, 100),
(621500, 3, -512.724, -100.751, -153.089, 0, 0, 0, 0, 100),
(621500, 4, -519.948, -124.595, -156.128, 0, 0, 0, 0, 100);

-- the script completes the quest, accepting it is not enough
UPDATE `quest_properties` SET `iscompletedbyspelleffect` = 1 WHERE `entry` = 2904;

-- the objects are there in Vanilla, TBC and WotLK alike
UPDATE `gameobject_spawns` SET `min_expansion` = 1 WHERE `map` = 90 AND `entry` IN (103820) AND `min_expansion` IN (2, 3);
UPDATE `gameobject_spawns` SET `max_expansion` = 3 WHERE `map` = 90 AND `entry` IN (103820) AND `max_expansion` IN (1, 2);

-- the script calls these, they do not wait in the dungeon
DELETE FROM `creature_spawns` WHERE `map` = 90 AND `entry` IN (7361, 7915) AND `max_expansion` <= 3;
UPDATE `creature_spawns` SET `min_expansion` = 4 WHERE `map` = 90 AND `entry` IN (7361, 7915) AND `min_expansion` <= 3;

INSERT INTO `world_db_version` (`id`, `LastUpdate`) VALUES ('325', '20270101-13_gnomeregan');
