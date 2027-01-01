-- Uldaman: the lines of Archaedas, for every expansion

DELETE FROM `npc_script_text` WHERE `entry` BETWEEN 274800 AND 274804;
INSERT INTO `npc_script_text` (`entry`, `text`, `creature_entry`, `id`, `type`, `language`, `probability`, `emote`, `duration`, `sound`, `broadcast_id`) VALUES
(274800, 'Who dares awaken Archaedas? Who dares the wrath of the Makers?', 2748, 100, 14, 0, 100, 0, 0, 5855, 3400),
(274801, 'Awake ye servants, defend the discs!', 2748, 101, 14, 0, 100, 0, 0, 5856, 0),
(274802, 'To my side, brothers! For the Makers!', 2748, 102, 14, 0, 100, 0, 0, 5857, 6537),
(274803, 'Reckless mortal!', 2748, 103, 14, 0, 100, 0, 0, 5858, 6215),
(274804, '%s breaks free from his stone slumber!', 2748, 104, 16, 0, 100, 0, 0, 0, 3399);

INSERT INTO `world_db_version` (`id`, `LastUpdate`) VALUES ('324', '20270101-12_uldaman');
