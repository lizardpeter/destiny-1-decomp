# Backend accounts

What the backend (`backend/`, the stand-in for Bungie's servers) keeps for a player, and how the client's
families are built from it. Code: `backend/src/account.rs` (storage), `invest.rs` (families), `gear.rs`
(items).

## What is stored

One JSON file per player under the data directory (`account.json` for the first player,
`accounts/<online id>.json` for the others; slots and id offsets in `account.rs`). The model follows the
game's own records, so imported Bungie data and the client's messages map onto it directly.

| Where | Field | What |
|---|---|---|
| account | `characters` | the characters, in creation order (at most 3 are shown) |
| account | `records` | account-scope progression records (scope 0), by account slot |
| account | `vault` | item instances in the vault |
| account | `flags` | unlock flag states kept for the account: master flag index -> 1 false / 2 true |
| account | `grimoire` | grimoire score (summary 0x80801923 member 1) |
| account | `items_created` | instance ids allocated so far |
| account | `versions`, `client_state` | family versions sent; the account client state the client last reported |
| character | `creation` | the creation request (0x1F5, type 0x80801860), hex: race, gender, class, appearance |
| character | `items` | item instances the character carries, equipped or not |
| character | `records` | character-scope progression records (scope 1), e.g. the level |
| character | `flags` | unlock flag states kept for the character |
| character | `client_state` | the character client state the client last reported |

An item instance is `{id, hash, quantity, equipped, primary, record}`: the item by its hash (Bungie's
`itemHash`; the row of the item table, `analysis/ps4-0133/investment/items.tsv`), its instance id, stack size,
equipped state, primary stat value (attack or defense; which stat is the definition's first) and its own
progression record (scope 2). A progression record is the client's 0x8080176B `{i32 total, i32, i32, i16
progression index}` (`progression::Record`).

Instance ids are allocated from `0x4D31_0000_1000_0000` (plus the player's slot << 32), after the account
(`..._0001`) and character (`..._0100`) ids.

## Families built from it

| Family / object | Built from |
|---|---|
| 3: character summary 0x80801954, member 4 loadout | the character's equipped items |
| 3: summary member 5 0x80801923 | progress to the next level (level record), grimoire score |
| 0: peer character 0x808017FD, member 3 loadout | the character's equipped items |
| 4: active character member 3 (inventory) | every item the character carries (at most 340) |
| 4: active character member 5 (equipment) | equipped item ids in equipment slot order |
| 4: active character member 8 (progressions) | the character's records (at most 127) |
| 4: active character member 17 | level (the level record walked, `00274af0`), Light (mean of the equipped primary stats, as `00265c50` computes it) |
| 4: inventory item objects 0x80801732 | every item instance of the active character |
| 4: profile and character flag lists | the fixed overrides, then the account's and the character's stored flags |

The loadout's per-entry pattern, base gear and gear parts come from the item table; nothing is chosen per
connection.

## A new character

What the original servers granted at creation is server data the client does not hold. The backend gives a
new character:

- its class's starting subclass, equipped: Striker, Gunslinger or Voidwalker. The item data cannot single
  these out (the Taken King subclasses also require only the class flag, 2493 / 2515 / 2522; the second
  subclasses add 2480), so they are named in `gear::STARTING_SUBCLASSES`: each class began Destiny in this
  subclass.
- a level record at 0: level 1, since the level progression's first step costs nothing.
- flag 2838 true: a character that has not finished the prologue (the prologue needs it; it also gates
  joining, `00546f20`).

Everything else comes from play: weapons, armour, ship, sparrow and ghost from the missions' and activities'
rewards (the next steps of the backend plan). A character saved before the backend kept items, records and
flags (all three empty) is given the same start when it is next loaded.

`D1B_TEST_CHARACTER=1` (headless tests, which cannot drive the creation screens) creates one character
through the same path.

## Not known yet

- The item location values (inventory item member 1.1): 1 is what the client accepts for equipped and
  carried items; the vault's and the postmaster's are not traced.
- The three i32 of an inventory list entry (0x808016E0).
- What the original servers granted at creation beyond the subclass, if anything.

## What this replaced

Every character used to be dressed in an invented kit (an exotic set per class, ten exotic weapons in the
backpack), at level 40 and Light 400, with item instance ids derived from the character id, chosen per
connection by switches: `D1B_LOADOUT`, `D1B_BACKPACK`, `D1B_NO_SPARROW`, `D1B_NO_INVENTORY`,
`D1B_ITEM_LOCATION`, `D1B_ITEM_LIGHT`, `D1B_LEVEL`, `D1B_LIGHT`, `D1B_LEVEL_VALUE`, `D1B_GRIMOIRE`. They are
gone; an account holds what it has earned or imported.
