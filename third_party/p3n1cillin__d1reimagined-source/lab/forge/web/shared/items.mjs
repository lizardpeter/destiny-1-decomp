// SPDX-License-Identifier: GPL-2.0-or-later
// Things from all over the game that lie in a level until somebody takes them. `from` is the area of the game that
// brings one along (its load list says what else it needs), `carry` whether a player holds it like a relic, `short` what stands under its picture.
export const ITEMS = {
    sword: { name: "Sword of Crota", about: "The great Hive sword of Crota's End. Whoever takes it fights with it", template: 0x81097876, from: ["moon_raid_1", 32], carry: true, short: "Crota's End" },
    axe: { name: "Iron Lord's axe", about: "The burning axe of Wrath of the Machine", template: 0x817c2ddd, from: ["raid_promise", 0], carry: true, short: "Wrath of the Machine" },
    aegis: { name: "Aegis", about: "The shield of the Vault of Glass", template: 0x80fe73d2, from: ["venus_raid_1", 128], carry: true, short: "Vault of Glass" },
    turret: { name: "Heavy turret", about: "The gun of the large Crucible maps, to stand at", template: 0x80f0814f, from: ["pvp_moonbase", 0], carry: false, short: "to stand at" },
    pike: { name: "Pike", about: "The Fallen bike of the large Crucible maps", template: 0x80f08142, from: ["pvp_moonbase", 0], carry: false, short: "to ride" },
    interceptor: { name: "Interceptor", about: "The Cabal hover tank of the large Crucible maps", template: 0x80f0813d, from: ["pvp_moonbase", 0], carry: false, short: "to ride" },
};
