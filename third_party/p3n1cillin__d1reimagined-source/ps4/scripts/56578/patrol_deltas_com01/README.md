# patrol_deltas_com01

Patrol the Cosmodrome: the patrol's own host. It puts the 15 terminals of the patrol beacons out, where the public areas'
instances (ambient_cosmo) have the beacons' posts, lets every player use them, and runs the missions they give: kill, collect, VIP, race,
Taken and scan missions and surveys.

| What | Basis |
| --- | --- |
| The terminals (`patrol_terminal*._terminal`), their bundles and slice sets | row |
| There from the start, usable by every player | ours |
| No beacon can be used while a mission runs | how the game was (a player's account) |
| Nor has it a marker on the screen then | ours, so that it does not look usable |
| Lifetime 3 from the first list (`lifetime=3` in `ps4/fixtures/56578/scripts/patrol-activities.txt`) | as the patrols were served before |
| Which terminal a use names | the identifier in the object's own content (`lab/script-runner/tools/objectids.py`) |
| The missions' objectives, nav points and player monitors | row |
| The answer 2 seconds after the use, with an incident for the kind of mission; an objective record for each; a counter | capture (a patrol of the Cosmodrome, build 51539) |
| The survey of `patrol_sighting_graveyard` from slice set 56 | capture |
| The survey of `patrol_sighting_rocketyard` from slice set 96 | capture |
| The VIP mission of `patrol_kill_vip_dreg0` from slice set 48 | capture (the objective's record) |
| The VIP mission of `patrol_kill_vip_vandal0` from slice set 56 | capture (the objective's record) |
| The VIP mission of `patrol_kill_vip_knight` from slice set 160 | capture (the objective's record) |
| Which other terminal gives which mission, and that a beacon goes from one to the next | ours: an area's collect missions are for the enemies it has, its VIP missions the nearest, its scans the ones whose object stands in it |
| A mission a member drops is over for the fireteam | the client's own incident `0x099bdf0c`; for all of them: ours |
| The voices, `cosmo_patrol_controller.patrol_audio.announcer_*` of the class of who took the mission | row; the client's lines name the speaker `patrol_announcer` and take the last one made (seen with all three there), so one is there at a time |
| In a fireteam, everybody hears that one | ours |
| The mission shown as complete for 5 seconds | the HUD's own mode 4 and how long it keeps it (56578) |
| 20 kills; a survey of 100 steps, ten a second; 5 pieces to collect | ours |
| What a collect mission's enemies drop, which of them and how often | the loot row's content; the client drops it and says who took up which row's (`0x4064c0`, `0x3f6970`) |
| A VIP mission's target: one, and its guards, in a private area, from when the mission is taken; its single order | row; that one squad row is the target and how many bodies it has: ours |
| It is dead when its squad is reported down with its area still loaded and a kill of the fireteam's within 2 seconds; one whose area streamed out stays pending and is placed again when a member is near | ours |
| A scan mission's object, usable by every player; one use | row; one use: ours |
| A race's spikes, the gold ones and their triggers, and its twelve texts | row; which text is which: the order of their names' hashes |
| How a race goes: charge that drains, gold spikes when it was fast, five Overcharges, over at 0%, paid for the last one done | its maker's own account (jonsova.com) |
| 10% a spike and 1% a second, 2% and 0.8% more for each Overcharge, which starts at 25%; 90 seconds to be offered it and 30 to take it, by any spike still there; a spike back after 8 | ours |
| 10 Vanguard reputation more for each Overcharge | a faction's 5 (destiny.fandom.com), twice as everywhere; 100 Glimmer and 50 XP more: ours |
| A Taken hunt's areas, blights, squads and boss | row; the way from one area to the next: the order of their music volumes and which has the boss's place |
| How a hunt goes, and its boss when it was quick | its maker's own account (jonsova.com) |
| 75 seconds for each group, two bodies a squad, one boss, 50 reputation and 25 more with the boss, 250 or 450 Glimmer | ours; at least 430 Glimmer: capture |
| Which lines are the Overcharge offer's | a guess from their places in the client's list; heard in the game |
| That nobody says anything when a hunt's boss comes | capture (one hunt, which may not have had one): no incident with a line there |
| The hidden mission: that it starts by itself 18 seconds after another, three steps in a row, its lines and `bounty_complete`'s companion | capture (one: orbs, precision kills, an emote) |
| Its steps: kills, orbs made and emotes, in any order; how many, that a sixth mission brings it at the latest, 100 reputation, 500 Glimmer, 750 XP | ours |
| Its text gets readable with progress, and by itself after some minutes | destiny.fandom.com ("Patrol"); the twelve texts are the row's, their order is read from their names' hashes; three minutes: ours |
| Who speaks for a scan mission: `announcer_` of the faction or shop in the mission's name | an inference from the names |
| 40 Vanguard reputation for a kill or collect mission, 50 for the others but a race, 40 | the update of April 2016 (Game Informer, 3 April 2016); half as much for a faction is not written |
| 50 Glimmer, 250 XP | ours; no amount was found |
| The incidents of a mission done: `bounty_complete` and one for its kind, in one message | capture (kill, VIP, collect, race and survey; the scan's from its place in the client's list); what their body says of the mission is open (`d1-activity-host/src/completion.rs`) |
| A beacon has the icon of the mission it gives next: 1 VIP, 2 kill, 4 collect, 5 scan, 6 survey, 8 race, 10 Taken (`TAG_MARKER_COMMAND` in `row_encoders.rs`) | the pictures (seen) and a guide of the time (stevivor.com, September 2016); 1 for VIP and 10 for the Taken are inferences |
| The same number in the objective's record, for the picture beside its text | an inference |
| The hidden mission's chests and materials (no public area has material nodes yet), precision kills, deaths and loot (no report of the first is known), `_seq_full_decrypt`, collect missions for one type of enemy, the other version of the targets (`comet`), sightings in private areas, `interacting_player_filter` | not written |

| Slice set | Terminal | Missions, in turn |
| --- | --- | --- |
| 0 | `patrol_terminal` | `patrol_loot_fallen_all_weapon`, `patrol_kill_vip_shank`, `patrol_scan_do_1`, `patrol_kill_enemy`, `patrol_sighting_array` |
| 0 | `patrol_terminal_1` | `patrol_kill_vip_vandal1`, `patrol_scan_weap_1`, `patrol_kill_enemy`, `patrol_sighting_array`, `patrol_loot_hive_all_armor_a` |
| 48 | `patrol_terminal` | `com_patrol_race_delta_n`, `patrol_loot_fallen_all_armor_a`, `patrol_kill_vip_dreg0`, `patrol_scan_nm`, `patrol_kill_enemy`, `patrol_sighting_delta_n` |
| 48 | `patrol_terminal_1` | `patrol_loot_fallen_all_weapon`, `patrol_kill_vip_shank`, `patrol_scan_nm`, `patrol_kill_enemy`, `patrol_sighting_delta_n`, `com_patrol_race_delta_n` |
| 48 | `patrol_terminal_2` | `patrol_kill_vip_dreg0`, `patrol_scan_nm`, `patrol_kill_enemy_1`, `patrol_sighting_delta_n`, `com_patrol_race_delta_n`, `patrol_loot_fallen_all_armor_a` |
| 56 | `patrol_terminal` | `com_patrol_taken_hunt_riksis`, `patrol_loot_fallen_all_armor_b`, `patrol_kill_vip_vandal0`, `patrol_scan_ship`, `patrol_kill_enemy`, `patrol_sighting_graveyard` |
| 56 | `patrol_terminal_1` | `patrol_loot_fallen_all_weapon`, `patrol_kill_vip_dreg0`, `patrol_scan_nm_1`, `patrol_kill_enemy`, `patrol_sighting_delta_s`, `com_patrol_taken_hunt_riksis` |
| 56 | `patrol_terminal_2` | `patrol_kill_vip_vandal0`, `patrol_scan_ship`, `patrol_kill_enemy_1`, `patrol_sighting_delta_s`, `com_patrol_taken_hunt_riksis`, `patrol_loot_fallen_all_armor_b` |
| 88 | `patrol_terminal` | `com_patrol_race_dry_sea`, `patrol_loot_fallen_all_weapon`, `patrol_kill_vip_servitor2`, `patrol_scan_weap`, `patrol_kill_enemy`, `patrol_sighting_dry_sea` |
| 88 | `patrol_terminal_1` | `patrol_loot_fallen_all_armor_a`, `patrol_kill_vip_knight`, `patrol_scan_ship_1`, `patrol_kill_enemy`, `patrol_sighting_dry_sea`, `com_patrol_race_dry_sea` |
| 96 | `patrol_terminal` | `com_patrol_taken_hunt_riksis`, `patrol_loot_fallen_all_armor_a`, `patrol_kill_vip_servitor1`, `patrol_scan_fwc`, `patrol_kill_enemy`, `patrol_sighting_rocketyard` |
| 96 | `patrol_terminal_1` | `patrol_loot_fallen_all_armor_b`, `patrol_kill_vip_vandal0`, `patrol_scan_fwc`, `patrol_kill_enemy`, `patrol_sighting_graveyard`, `com_patrol_taken_hunt_riksis` |
| 160 | `patrol_terminal` | `patrol_loot_hive_all_armor_b`, `patrol_kill_vip_knight`, `patrol_scan_shader_1`, `patrol_kill_enemy`, `patrol_sighting_rocketyard` |
| 160 | `patrol_terminal_1` | `patrol_kill_vip_wizard`, `patrol_scan_shader_1`, `patrol_kill_enemy`, `patrol_sighting_rocketyard`, `patrol_loot_fallen_all_weapon` |
| 160 | `patrol_terminal_2` | `patrol_scan_shader_1`, `patrol_kill_enemy_1`, `patrol_sighting_rocketyard`, `patrol_loot_hive_all_armor_b`, `patrol_kill_vip_knight` |
