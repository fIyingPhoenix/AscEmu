-- Blackrock Depths: the lines and the ways of the events, for every expansion

DELETE FROM `npc_script_text` WHERE `entry` IN (889100, 889500, 889501, 901900, 901901, 901902, 901903, 901904, 901905, 901906, 901907, 902200, 902300, 902301, 902302, 902303, 902304, 902305, 902306, 902307, 902308, 902309, 902310, 902311, 902312, 902313, 902314, 902315, 902316, 902317, 902318, 902319, 902320, 903300, 903900, 949900, 949901, 949902, 949903, 949904, 949905, 949906, 949907, 949908, 949909, 950000, 950001, 950002, 950200, 950300, 950301, 950302, 950303, 950304, 950305, 950306, 953700, 953701, 954500, 954501, 954502, 967700, 967800, 967900, 967901, 968000, 993800, 1009600, 1009601, 1009602, 1009603, 1009604, 1009605);
INSERT INTO `npc_script_text` (`entry`, `text`, `creature_entry`, `id`, `type`, `language`, `probability`, `emote`, `duration`, `sound`, `broadcast_id`) VALUES
(889100, 'You can\'t hide from us.  Prepare to burn!', 8891, 100, 14, 0, 100, 0, 0, 0, 5271),
(889500, 'HALT!  There were...reports...of a...disturbance.', 8895, 100, 14, 0, 100, 0, 0, 0, 5389),
(889501, 'We...are...investigating.', 8895, 101, 14, 0, 100, 0, 0, 0, 5390),
(901900, 'Come to aid the Throne!', 9019, 100, 14, 0, 100, 0, 0, 0, 0),
(901901, 'I will crush you into little tiny pieces!', 9019, 101, 14, 0, 100, 0, 0, 0, 0),
(901902, 'Prepare to meet your doom at the hands of Ragnaros\' most powerful servant!', 9019, 102, 14, 0, 100, 0, 0, 0, 0),
(901903, 'Hail to the king, baby!', 9019, 103, 14, 0, 100, 0, 0, 0, 5431),
(901904, 'Ha! You can\'t even begin to imagine the futility of your efforts.', 9019, 104, 14, 0, 100, 0, 0, 0, 5314),
(901905, 'Is that the best you can do?  Do you really expect that you could defeat someone as awe inspiring as me?', 9019, 105, 14, 0, 100, 0, 0, 0, 5315),
(901906, 'They were just getting in the way anyways.', 9019, 106, 14, 0, 100, 0, 0, 0, 5313),
(901907, 'Your efforts are utterly pointless, fools!  You will never be able to defeat me!', 9019, 107, 14, 0, 100, 0, 0, 0, 5312),
(902200, 'Thank you, $n! I\'m free!!!', 9022, 100, 12, 0, 100, 0, 0, 0, 5210),
(902300, 'You locked up the wrong Marshal, $n. Prepare to be destroyed!', 9023, 100, 12, 0, 100, 0, 0, 0, 5253),
(902301, 'I bet you\'re sorry now, aren\'t you?', 9023, 101, 12, 0, 100, 0, 0, 0, 0),
(902302, 'You better hold me back or $n is going to feel some prison house beatings.', 9023, 102, 12, 0, 100, 0, 0, 0, 5250),
(902303, 'Let\'s get a move on. My gear should be in the storage area up this way...', 9023, 103, 12, 0, 100, 0, 0, 0, 5205),
(902304, 'Check that cell, $n. If someone is alive in there, we need to get them out.', 9023, 104, 12, 0, 100, 25, 0, 0, 5207),
(902305, 'Good work! We\'re almost there, $n. This way.', 9023, 105, 12, 0, 100, 0, 0, 0, 5213),
(902306, 'This is it, $n. My stuff should be in that room. Cover me, I\'m going in!', 9023, 106, 12, 0, 100, 0, 0, 0, 5214),
(902307, 'Ah, there it is!', 9023, 107, 12, 0, 100, 0, 0, 0, 5215),
(902308, 'Can you feel the power, $n??? It\'s time to ROCK!', 9023, 108, 12, 0, 100, 0, 0, 0, 5216),
(902309, 'Now we just have to free Tobias and we can get out of here. This way!', 9023, 109, 12, 0, 100, 0, 0, 0, 5217),
(902310, 'Open it.', 9023, 110, 12, 0, 100, 25, 0, 0, 5222),
(902311, 'I never did like those two. Let\'s get moving.', 9023, 111, 12, 0, 100, 0, 0, 0, 5223),
(902312, 'Open it and be careful this time!', 9023, 112, 12, 0, 100, 25, 0, 0, 5224),
(902313, 'That intolerant dirtbag finally got what was coming to him. Good riddance!', 9023, 113, 12, 0, 100, 66, 0, 0, 5225),
(902314, 'Alright, let\'s go.', 9023, 114, 12, 0, 100, 0, 0, 0, 5227),
(902315, 'Open it. We need to hurry up. I can smell those Dark Irons coming a mile away and I can tell you one thing, they\'re COMING!', 9023, 115, 12, 0, 100, 25, 0, 0, 5228),
(902316, 'He has to be in the last cell. Unless... they killed him.', 9023, 116, 12, 0, 100, 0, 0, 0, 5229),
(902317, 'Get him out of there!', 9023, 117, 12, 0, 100, 25, 0, 0, 5230),
(902318, 'Excellent work, $n. Let\'s find the exit. I think I know the way. Follow me!', 9023, 118, 12, 0, 100, 0, 0, 0, 5221),
(902319, 'We made it!', 9023, 119, 12, 0, 100, 4, 0, 0, 5231),
(902320, 'Meet me at Maxwell\'s encampment. We\'ll go over the next stages of the plan there and figure out a way to decode my tablets without the decryption ring.', 9023, 120, 12, 0, 100, 1, 0, 0, 5232),
(903300, '%s cries out an alarm!', 9033, 100, 16, 0, 100, 0, 0, 0, 5286),
(903900, 'You have challenged the Seven, and now you will die!', 9039, 100, 12, 0, 100, 0, 0, 0, 4894),
(949900, 'Try the boar!  It\'s my new recipe!', 9499, 100, 12, 0, 100, 0, 0, 0, 5310),
(949901, 'Enjoy!  You won\'t find better ale anywhere!', 9499, 101, 12, 0, 100, 0, 0, 0, 5308),
(949902, 'Drink up!  There\'s more where that came from!', 9499, 102, 12, 0, 100, 0, 0, 0, 5307),
(949903, 'Have you tried the Dark Iron Ale?  It\'s the best!', 9499, 103, 12, 0, 100, 0, 0, 0, 5309),
(949904, 'What are you doing over there?', 9499, 104, 14, 0, 100, 0, 0, 0, 5054),
(949905, 'Hey!  Get away from that!', 9499, 105, 14, 0, 100, 0, 0, 0, 5053),
(949906, 'No stealing the goods!', 9499, 106, 14, 0, 100, 0, 0, 0, 5055),
(949907, 'That\'s it!  You\'re going down!', 9499, 107, 14, 0, 100, 0, 0, 0, 5060),
(949908, 'That\'s it!  No more beer until this mess is sorted out!', 9499, 108, 14, 0, 100, 0, 0, 0, 5267),
(949909, 'Hey, my pockets were picked!', 9499, 109, 14, 0, 100, 0, 0, 0, 5266),
(950000, 'Hey, Rocknot!', 9500, 100, 12, 0, 100, 0, 0, 0, 5000),
(950001, 'Let\'s go, honey.', 9500, 101, 12, 0, 100, 0, 0, 0, 5001),
(950002, '%s kisses her lover.', 9500, 102, 16, 0, 100, 0, 0, 0, 5002),
(950200, 'Violence!  Property damage!  None shall pass!!', 9502, 100, 14, 0, 100, 0, 0, 0, 5300),
(950300, 'Ah, hits the spot!', 9503, 100, 12, 0, 100, 5, 0, 0, 5172),
(950301, 'I want more ale!  Give me more ale!', 9503, 101, 12, 0, 100, 0, 0, 0, 5166),
(950302, 'That one\'s empty!!', 9503, 102, 12, 0, 100, 60, 0, 0, 5167),
(950303, 'Ah, empty again!', 9503, 103, 12, 0, 100, 35, 0, 0, 5168),
(950304, 'ALE!', 9503, 104, 12, 0, 100, 60, 0, 0, 5169),
(950305, 'I\'m out of here!', 9503, 105, 12, 0, 100, 0, 0, 0, 0),
(950306, '%s kisses Mistress Nagmara', 9503, 106, 16, 0, 100, 17, 0, 0, 5003),
(953700, 'Get away from those kegs!', 9537, 100, 14, 0, 100, 0, 0, 0, 4934),
(953701, 'You\'ll pay for that!', 9537, 101, 12, 0, 100, 0, 0, 0, 4936),
(954500, 'You\'ll pay for that!', 9545, 100, 12, 0, 100, 0, 0, 0, 4936),
(954501, 'No!', 9545, 101, 12, 0, 100, 0, 0, 0, 5265),
(954502, 'Oh, now I\'m pissed!', 9545, 102, 12, 0, 100, 0, 0, 0, 5264),
(967700, 'Ograbisi needs new hat!', 9677, 100, 12, 0, 100, 0, 0, 0, 5199),
(967800, 'Perhaps Ograbisi will use your head as a tiny little hat when I\'m through with you.', 9678, 100, 12, 0, 100, 0, 0, 0, 5203),
(967900, 'Thank you! I will run for safety immediately!', 9679, 100, 12, 0, 100, 0, 0, 0, 0),
(967901, 'Finally!! I can leave this dump.', 9679, 101, 12, 0, 100, 0, 0, 0, 5218),
(968000, 'Where I come from, you get shanked for opening another inmate\'s cell door!', 9680, 100, 12, 0, 100, 0, 0, 0, 5258),
(993800, 'Emperor Thaurissan does not wish to be disturbed! Turn back now or face your doom, weak mortals!', 9938, 100, 14, 0, 100, 0, 0, 0, 5430),
(1009600, 'You have been sentenced to death for crimes against the Dark Iron nation!', 10096, 100, 14, 0, 100, 25, 0, 0, 5441),
(1009601, 'The Sons of Thaurissan shall watch you perish in the Ring of the Law!', 10096, 101, 14, 0, 100, 5, 0, 0, 5442),
(1009602, 'Unleash the fury and let it be done!', 10096, 102, 14, 0, 100, 15, 0, 0, 5443),
(1009603, 'Haha! I bet you thought you were done!', 10096, 103, 14, 0, 100, 153, 0, 0, 5444),
(1009604, 'But your real punishment lies ahead.', 10096, 104, 14, 0, 100, 1, 0, 0, 5445),
(1009605, 'Good riddance!', 10096, 105, 14, 0, 100, 5, 0, 0, 5446);

DELETE FROM `creature_script_waypoints` WHERE `id` IN (902300, 950300, 950301, 953700);
INSERT INTO `creature_script_waypoints` (`id`, `point`, `position_x`, `position_y`, `position_z`, `orientation`, `move_type`, `delay`, `action`, `action_chance`) VALUES
(902300, 1, 316.336, -225.528, -77.7258, 0, 0, 2000, 0, 100),
(902300, 2, 322.96, -207.13, -77.87, 0, 0, 0, 0, 100),
(902300, 3, 281.05, -172.16, -75.12, 0, 0, 0, 0, 100),
(902300, 4, 272.19, -139.14, -70.61, 0, 0, 0, 0, 100),
(902300, 5, 283.62, -116.09, -70.21, 0, 0, 0, 0, 100),
(902300, 6, 296.18, -94.3, -74.08, 0, 0, 0, 0, 100),
(902300, 7, 294.57, -93.11, -74.08, 0, 0, 0, 0, 100),
(902300, 8, 294.57, -93.11, -74.08, 0, 0, 10000, 0, 100),
(902300, 9, 294.57, -93.11, -74.08, 0, 0, 3000, 0, 100),
(902300, 10, 314.31, -74.31, -76.09, 0, 0, 0, 0, 100),
(902300, 11, 360.22, -62.93, -66.77, 0, 0, 0, 0, 100),
(902300, 12, 383.38, -69.4, -63.25, 0, 0, 0, 0, 100),
(902300, 13, 389.99, -67.86, -62.57, 0, 0, 0, 0, 100),
(902300, 14, 400.98, -72.01, -62.31, 0, 0, 0, 0, 100),
(902300, 15, 404.22, -62.3, -63.5, 0, 0, 2000, 0, 100),
(902300, 16, 404.22, -62.3, -63.5, 0, 0, 1500, 0, 100),
(902300, 17, 407.65, -51.86, -63.96, 0, 0, 0, 0, 100),
(902300, 18, 403.61, -51.71, -63.92, 0, 0, 1000, 0, 100),
(902300, 19, 403.61, -51.71, -63.92, 0, 0, 2000, 0, 100),
(902300, 20, 403.61, -51.71, -63.92, 0, 0, 1000, 0, 100),
(902300, 21, 403.61, -51.71, -63.92, 0, 0, 1000, 0, 100),
(902300, 22, 403.61, -52.71, -63.92, 0, 0, 4000, 0, 100),
(902300, 23, 403.61, -52.71, -63.92, 0, 0, 4000, 0, 100),
(902300, 24, 406.33, -54.87, -63.95, 0, 0, 0, 0, 100),
(902300, 25, 403.86, -73.88, -62.02, 0, 0, 0, 0, 100),
(902300, 26, 428.8, -81.34, -64.91, 0, 0, 0, 0, 100),
(902300, 27, 557.03, -119.71, -61.83, 0, 0, 0, 0, 100),
(902300, 28, 573.4, -124.39, -65.07, 0, 0, 0, 0, 100),
(902300, 29, 593.91, -130.29, -69.25, 0, 0, 0, 0, 100),
(902300, 30, 593.21, -132.16, -69.25, 0, 0, 0, 0, 100),
(902300, 31, 593.21, -132.16, -69.25, 0, 0, 1000, 0, 100),
(902300, 32, 593.21, -132.16, -69.25, 0, 0, 3000, 0, 100),
(902300, 33, 622.81, -135.55, -71.92, 0, 0, 0, 0, 100),
(902300, 34, 634.68, -151.29, -70.32, 0, 0, 0, 0, 100),
(902300, 35, 635.06, -153.25, -70.32, 0, 0, 0, 0, 100),
(902300, 36, 635.06, -153.25, -70.32, 0, 0, 3000, 0, 100),
(902300, 37, 635.06, -153.25, -70.32, 0, 0, 5000, 0, 100),
(902300, 38, 635.06, -153.25, -70.32, 0, 0, 2000, 0, 100),
(902300, 39, 655.25, -172.39, -73.72, 0, 0, 0, 0, 100),
(902300, 40, 654.79, -226.3, -83.06, 0, 0, 0, 0, 100),
(902300, 41, 622.85, -268.85, -83.96, 0, 0, 0, 0, 100),
(902300, 42, 579.45, -275.56, -80.44, 0, 0, 0, 0, 100),
(902300, 43, 561.19, -266.85, -75.59, 0, 0, 0, 0, 100),
(902300, 44, 547.91, -253.92, -70.34, 0, 0, 0, 0, 100),
(902300, 45, 549.2, -252.4, -70.34, 0, 0, 0, 0, 100),
(902300, 46, 549.2, -252.4, -70.34, 0, 0, 1000, 0, 100),
(902300, 47, 549.2, -252.4, -70.34, 0, 0, 4000, 0, 100),
(902300, 48, 555.33, -269.16, -74.4, 0, 0, 0, 0, 100),
(902300, 49, 554.31, -270.88, -74.4, 0, 0, 0, 0, 100),
(902300, 50, 554.31, -270.88, -74.4, 0, 0, 10000, 0, 100),
(902300, 51, 554.31, -270.88, -74.4, 0, 0, 4000, 0, 100),
(902300, 52, 536.1, -249.6, -67.47, 0, 0, 0, 0, 100),
(902300, 53, 520.94, -216.65, -59.28, 0, 0, 0, 0, 100),
(902300, 54, 505.99, -148.74, -62.17, 0, 0, 0, 0, 100),
(902300, 55, 484.21, -56.24, -62.43, 0, 0, 0, 0, 100),
(902300, 56, 470.39, -6.01, -70.1, 0, 0, 0, 0, 100),
(902300, 57, 452.45, 29.85, -70.37, 0, 0, 1500, 0, 100),
(902300, 58, 452.45, 29.85, -70.37, 0, 0, 15000, 0, 100),
(950300, 1, 885.185, -194.007, -43.4584, 0, 0, 0, 0, 100),
(950300, 2, 885.185, -194.007, -43.4584, 0, 0, 0, 0, 100),
(950300, 3, 872.764, -185.606, -43.7037, 0, 0, 5000, 0, 100),
(950300, 4, 867.923, -188.006, -43.7037, 0, 0, 5000, 0, 100),
(950300, 5, 863.296, -190.795, -43.7037, 0, 0, 5000, 0, 100),
(950300, 6, 856.14, -194.653, -43.7037, 0, 0, 5000, 0, 100),
(950300, 7, 851.879, -196.928, -43.7037, 0, 0, 15000, 0, 100),
(950300, 8, 877.035, -187.048, -43.7037, 0, 0, 0, 0, 100),
(950300, 9, 891.198, -197.924, -43.6204, 0, 0, 0, 0, 100),
(950301, 1, 876.935, -189.007, -43.4584, 0, 0, 0, 0, 100),
(950301, 2, 885.185, -194.007, -43.4584, 0, 0, 0, 0, 100),
(950301, 3, 869.124, -202.852, -43.7088, 0, 0, 0, 0, 100),
(950301, 4, 869.465, -202.878, -43.4588, 0, 0, 0, 0, 100),
(950301, 5, 864.244, -210.826, -43.459, 0, 0, 0, 0, 100),
(950301, 6, 866.824, -220.959, -43.4472, 0, 0, 0, 0, 100),
(950301, 7, 867.074, -221.959, -43.4472, 0, 0, 0, 0, 100),
(950301, 8, 870.419, -225.675, -43.5566, 0, 0, 0, 0, 100),
(950301, 9, 872.169, -227.425, -43.5566, 0, 0, 0, 0, 100),
(950301, 10, 872.919, -228.175, -43.5566, 0, 0, 0, 0, 100),
(950301, 11, 875.919, -230.925, -43.5566, 0, 0, 0, 0, 100),
(950301, 12, 876.919, -230.175, -43.5566, 0, 0, 0, 0, 100),
(950301, 13, 877.919, -229.425, -43.5566, 0, 0, 0, 0, 100),
(950301, 14, 882.395, -225.949, -46.7405, 0, 0, 0, 0, 100),
(950301, 15, 885.895, -223.699, -49.2405, 0, 0, 0, 0, 100),
(950301, 16, 887.645, -222.449, -49.2405, 0, 0, 0, 0, 100),
(950301, 17, 885.937, -223.351, -49.2954, 0, 0, 0, 0, 100),
(950301, 18, 887.437, -222.351, -49.2954, 0, 0, 0, 0, 100),
(950301, 19, 888.937, -221.601, -49.5454, 0, 0, 0, 0, 100),
(950301, 20, 887.687, -220.101, -49.5454, 0, 0, 0, 0, 100),
(950301, 21, 886.687, -218.851, -49.5454, 0, 0, 0, 0, 100),
(950301, 22, 887.567, -220.04, -49.7059, 0, 0, 0, 0, 100),
(950301, 23, 886.567, -218.79, -49.7059, 0, 0, 0, 0, 100),
(950301, 24, 886.067, -218.29, -49.7059, 0, 0, 0, 0, 100),
(950301, 25, 880.825, -221.389, -49.9562, 0, 0, 0, 0, 100),
(953700, 1, 854.977, -150.308, -49.671, 0, 1, 0, 0, 100),
(953700, 2, 855.816, -149.763, -49.671, 0, 1, 0, 0, 100),
(953700, 3, 882.63, -148.166, -49.7597, 0, 1, 0, 0, 100),
(953700, 4, 883.96, -148.087, -49.76, 0, 1, 0, 0, 100),
(953700, 5, 896.846, -147.319, -49.7575, 0, 1, 0, 0, 100),
(953700, 6, 896.846, -147.319, -49.7575, 0, 1, 0, 0, 100);

-- Windsor completes the quest when he is out
UPDATE `quest_properties` SET `iscompletedbyspelleffect` = 1 WHERE `entry` = 4322;

-- objects of the events, only where they are missing

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 161495, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 803.48 AS `x`, -357.449 AS `y`, -48.9414 AS `z`, 0.733038 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.358368 AS `r2`, 0.93358 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 161495 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 164869, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1224.6 AS `x`, -244.543 AS `y`, -85.0765 AS `z`, 2.26893 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.906307 AS `r2`, 0.422619 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 164869 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 164911, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 914.375 AS `x`, -146.991 AS `y`, -49.7565 AS `z`, -2.60054 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.96363 AS `r2`, -0.267238 AS `r3`, 10800 AS `t`
UNION ALL SELECT 915.714 AS `x`, -149.289 AS `y`, -49.7571 AS `z`, -2.63544 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.968147 AS `r2`, 0.250381 AS `r3`, 10800 AS `t`
UNION ALL SELECT 917.027 AS `x`, -151.583 AS `y`, -49.7576 AS `z`, -2.63544 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.968147 AS `r2`, 0.250381 AS `r3`, 10800 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 164911 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 169243, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1265.85 AS `x`, -285.098 AS `y`, -78.2193 AS `z`, 3.90954 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.927183 AS `r2`, 0.374608 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 169243 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 170607, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 848.268 AS `x`, -197.164 AS `y`, -43.6743 AS `z`, -1.03847 AS `o`, 0 AS `r0`, 0 AS `r1`, -0.496216 AS `r2`, 0.868199 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 170607 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 171941, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 848.112 AS `x`, -194.884 AS `y`, -43.7037 AS `z`, -1.22173 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.573576 AS `r2`, -0.819152 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 171941 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 174744, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1330.14 AS `x`, -508.858 AS `y`, -88.8709 AS `z`, 3.14159 AS `o`, 0 AS `r0`, 0 AS `r1`, 1 AS `r2`, -4.37114e-08 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 174744 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 174745, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1431.13 AS `x`, -508.938 AS `y`, -88.8709 AS `z`, 3.14159 AS `o`, 0 AS `r0`, 0 AS `r1`, 1 AS `r2`, -4.37114e-08 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 174745 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 181074, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 595.293 AS `x`, -188.853 AS `y`, -54.1381 AS `z`, 0.191985 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.0958452 AS `r2`, 0.995396 AS `r3`, 180 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 181074 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 170578, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1029.22 AS `x`, -257.987 AS `y`, -61.9462 AS `z`, -2.3562 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.92388 AS `r2`, -0.382683 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 170578 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 170579, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1046.23 AS `x`, -241.007 AS `y`, -61.9462 AS `z`, -2.3562 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.92388 AS `r2`, -0.382683 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 170579 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 170580, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1012.28 AS `x`, -274.911 AS `y`, -61.9462 AS `z`, -2.3562 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.92388 AS `r2`, -0.382683 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 170580 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 170581, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1029.29 AS `x`, -224.058 AS `y`, -61.9462 AS `z`, -2.3562 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.92388 AS `r2`, -0.382683 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 170581 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 170582, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 995.262 AS `x`, -257.966 AS `y`, -61.9462 AS `z`, -2.3562 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.92388 AS `r2`, -0.382683 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 170582 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 170583, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 1012.31 AS `x`, -207.095 AS `y`, -61.9462 AS `z`, -2.3562 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.92388 AS `r2`, -0.382683 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 170583 AND `min_expansion` <= 3);

INSERT INTO `gameobject_spawns` (`min_expansion`, `max_expansion`, `entry`, `map`, `phase`, `position_x`, `position_y`, `position_z`, `orientation`, `rotation0`, `rotation1`, `rotation2`, `rotation3`, `spawntimesecs`, `state`, `event_entry`)
SELECT 1, 3, 170584, 230, 1, `x`, `y`, `z`, `o`, `r0`, `r1`, `r2`, `r3`, `t`, 1, 0 FROM (SELECT 978.344 AS `x`, -240.967 AS `y`, -61.9462 AS `z`, -2.3562 AS `o`, 0 AS `r0`, 0 AS `r1`, 0.92388 AS `r2`, -0.382683 AS `r3`, 600 AS `t`) `places`
WHERE NOT EXISTS (SELECT 1 FROM `gameobject_spawns` WHERE `map` = 230 AND `entry` = 170584 AND `min_expansion` <= 3);

-- the objects are there in Vanilla, TBC and WotLK alike
UPDATE `gameobject_spawns` SET `min_expansion` = 1 WHERE `map` = 230 AND `entry` IN (164869, 169243) AND `min_expansion` IN (2, 3);
UPDATE `gameobject_spawns` SET `max_expansion` = 3 WHERE `map` = 230 AND `entry` IN (164869, 169243) AND `max_expansion` IN (1, 2);

-- the script calls these, they do not wait in the dungeon
DELETE FROM `creature_spawns` WHERE `map` = 230 AND `entry` IN (10096, 16059, 9476, 9537, 10076) AND `max_expansion` <= 3;
UPDATE `creature_spawns` SET `min_expansion` = 4 WHERE `map` = 230 AND `entry` IN (10096, 16059, 9476, 9537, 10076) AND `min_expansion` <= 3;

INSERT INTO `world_db_version` (`id`, `LastUpdate`) VALUES ('328', '20270101-16_blackrock_depths');
