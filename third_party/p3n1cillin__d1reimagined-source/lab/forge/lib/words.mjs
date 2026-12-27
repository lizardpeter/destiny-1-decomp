// SPDX-License-Identifier: GPL-2.0-or-later
// Names the game keeps only as hashes (FNV-1), found by hashing words: what an enemy carries and whom it fights for.
import { fnv1 } from "./pkg.mjs";

export const PROPERTY = { faction: 0x6eecd523, weapon: 0xeafbb478, unit: 0x26170c92, rank: 0x7acbe02f };
const words = list => new Map(list.map(w => [fnv1(w), w.replace(/_/g, " ").replace(/^./, c => c.toUpperCase())]));
export const WEAPONS = words(["shock_blade", "shock_pistol", "shock_rifle", "wire_rifle", "shrapnel_launcher", "arc_rifle", "slug_rifle", "line_rifle", "torch_hammer", "projection_rifle", "slap_rifle", "spear_launcher", "boomer", "cleaver"]);
export const FACTIONS = words(["taken", "spawn_of_crota", "house_of_wolves", "house_of_devils", "house_of_kings", "house_of_winter", "house_of_steel", "sol_divisive", "dust_giants", "blood_of_oryx", "siege_dancers", "ice_reapers", "bone_crushers", "blind_legion", "virgo_prohibition"]);
const RACE = { taken: "Taken", spawn_of_crota: "Hive", blood_of_oryx: "Hive", house_of_wolves: "Fallen", house_of_devils: "Fallen", house_of_kings: "Fallen", house_of_winter: "Fallen", house_of_steel: "Fallen",
    sol_divisive: "Vex", virgo_prohibition: "Vex", dust_giants: "Cabal", siege_dancers: "Cabal", ice_reapers: "Cabal", bone_crushers: "Cabal", blind_legion: "Cabal" };
export const FACTION_RACE = new Map(Object.entries(RACE).map(([w, r]) => [fnv1(w), r]));
// What a member of a squad is called in its definition, for enemies the game shows no name for.
export const UNITS = words(["vandal", "dreg", "captain", "knight", "trooper", "goblin", "hobgoblin", "phalanx", "thrall", "psion", "centurion", "shank", "minotaur", "wizard", "servitor", "ogre", "hydra", "harpy", "cyclops", "legionary", "gladiator", "shrieker", "colossus", "goliath", "walker",
    "thrall_exploder", "ultra_shank", "ultra_servitor", "tank", "pilot", "dropship", "cloud", "turret"]);

// The bosses of raids, strikes and the Prison of Elders. The game keeps their names with their fights and not with their
// bodies; which body is whose is told by the squad that brings it in (sq_crota, sq_skolas, sq_ultra_hydra of the
// Templar's Well, the last sq_boss of a strike). Template -> [name, race]; build 56578.
export const BOSSES = new Map([
    [0x8108e484, "Crota, Son of Oryx", "Hive"], [0x8127b2ba, "Oryx, the Taken King", "Hive"], [0x812716a4, "Oryx, the Taken King", "Hive"], [0x8127b2bc, "Shade of Oryx", "Hive"], [0x8127ad71, "Visage of Oryx", "Hive"],
    [0x80d55b97, "Echo of Oryx", "Hive"], [0x8108effc, "Echo of Oryx", "Hive"], [0x81276262, "Echo of Oryx", "Hive"], [0x8127a63a, "Warpriest", "Hive"], [0x81277c96, "Golgoroth", "Hive"],
    [0x812765de, "Alak-Hul, the Darkblade", "Hive"], [0x80d580e8, "Malok, Pride of Oryx", "Taken"], [0x80d4d672, "Phogoth, the Untamed", "Hive"], [0x80d59196, "Phogoth, the Untamed", "Hive"], [0x8119454f, "Gulrot, Unclean", "Hive"],
    [0x81194550, "Urrox, Flame Prince", "Hive"], [0x80cc072e, "Spawn of Crota", "Hive"], [0x80cc3283, "Hand of Crota", "Hive"], [0x80cc3304, "Eyes of Crota", "Hive"], [0x80cc34f6, "Heart of Crota", "Hive"], [0x817a51b5, "The Wretched Eye", "Hive"],
    [0x80fe65c7, "The Templar", "Vex"], [0x80fe6f20, "Atheon, Time's Conflux", "Vex"], [0x80fede88, "Sekrion, Nexus Mind", "Vex"], [0x80fe1d7f, "Sekrion, Nexus Mind", "Vex"], [0x80feac59, "Theosyion, the Restorative Mind", "Vex"],
    [0x80fe198d, "Zydron, Gate Lord", "Vex"], [0x81194514, "Qodron, Gate Lord", "Vex"], [0x80d0857c, "The Undying Mind", "Vex"],
    [0x8179e423, "Aksis, Archon Prime", "Fallen"], [0x817a4ac2, "Vosik, the Archpriest", "Fallen"], [0x817a51b4, "Kovik, Splicer Priest", "Fallen"], [0x817a820d, "Sepiks Perfected", "Fallen"], [0x80cb9a24, "Sepiks Prime", "Fallen"],
    [0x80fe60c9, "Aksor, Archon Priest", "Fallen"], [0x80d5483b, "Taniks, the Scarred", "Fallen"], [0x80d547f2, "Taniks, the Scarred", "Fallen"], [0x80d5ac68, "Taniks, the Scarred", "Fallen"], [0x80fe79ea, "Skolas, Kell of Kells", "Fallen"], [0x8119456d, "Skolas, Kell of Kells", "Fallen"],
    [0x8119455e, "Valus Trau'ug", "Cabal"], [0x81276be9, "Shield Brother with mortars", "Cabal"], [0x81276bea, "Shield Brother with his shield", "Cabal"],
].map(([t, ...who]) => [t, who]));
