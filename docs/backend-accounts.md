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
| account | `active` (not saved) | the character being played: chosen on the character screen or just created |
| character | `creation` | the creation request (0x1F5, type 0x80801860), hex: race, gender, class, appearance |
| character | `items` | item instances the character carries, equipped or not |
| character | `records` | character-scope progression records (scope 1), e.g. the level |
| character | `flags` | unlock flag states kept for the character |
| character | `client_state` | the character client state the client last reported |
| character | `stats` | the character's stats as the server last computed them: (stat hash, value), e.g. Light |
| character | `lost_items` | items at the postmaster's Lost Items: drops whose section was full |

An item instance is `{id, hash, quantity, equipped, primary, record, reported}`: the item by its hash (Bungie's
`itemHash`; the row of the item table, `analysis/ps4-0133/investment/items.tsv`), its instance id, stack size,
equipped state, primary stat value (attack or defense; which stat is the definition's first) and its own
progression record (scope 2); `reported` keeps what Bungie.net gave for an imported instance besides those
(item level, quality, the level needed to equip it, damage type, talent grid hash and node states, stat values,
perks with their active state). A progression record is the client's 0x8080176B `{i32 total, i32, i32, i16
progression index}` (`progression::Record`).

Instance ids are allocated from `0x4D31_0000_1000_0000` (plus the player's slot << 32), after the account
(`..._0001`) and character (`..._0100`) ids.

## Players and connections

The native client sends its online id in the field 2 JSON at sign-on (`native/src/native_identity.cpp`).
The primary BAP connection and its activity host carry the same name in their hello. Each binds to one
account for its lifetime. The current activity and pending profile update belong to that account in memory.
A different player's tick cannot take the update, even if both players imported the same character ids.
A friend's family subscription uses the requested player's account just for the duration of that call.

`players.json` lists names in slot order. The first name takes the original `account.json`, including
a character made before any player signed in. Slot `n` adds `n << 32` to locally allocated ids. The
order must stay fixed. Names use ASCII letters, digits, `-` and `_` (1–16 characters in the backend,
3–16 in the native settings). Use the same capitalization each time. Two names differing only in case
would share a file on Windows. The backend rejects such collisions and Windows device names, including
`CON`, `NUL`, `PRN`, `AUX`, `COM1`–`COM9` and `LPT1`–`LPT9`.
The first account is the player's at this PC: the game starts the backend with `--owner <name>`, and a new name there renames
slot 0 unless another player of the backend has it (B0381).

BAP messages 23 and 24 translate between platform names and account ids. The request (`0055b220`) starts
with a big-endian count and the source and destination types. The reply (`0055b620`, `0055b9a0`) echoes
that request and adds a second list in the same order. Type 7 uses the first 36 bytes of the 48-byte
player identity (`002b8550`, `002b8480`), with the name in the first 20. Type 255 uses an eight-byte
big-endian account id. The backend returns a zero entry for an unknown player and never registers a name
from a lookup. Both decoded lists must fit the client's response buffer (`00568800`, `00569370`).

## Saving and recovery

Only one backend process may use a data directory at once. The operating system releases the lock on
`.account.lock` when the process exits, even if the game stops it abruptly. Leave the file in place.

- The server writes a sibling `.new` file and renames it over the primary. It refreshes a second copy
  (`.bak`) on the first change and about once a minute while changes are pending. A timer retries failed
  writes and makes outstanding copies even when players are idle. A backup can lag behind live progress.
- After a missing or damaged primary, the backend checks the backup before restoring it. A damaged primary
  is kept as `.damaged1`, `.damaged2` and so on. If neither copy can be used, or a file is inaccessible,
  the affected account stays closed. Check the logged path, stop the server and keep a copy of the whole
  directory before repairing it. For a deliberate reset, move both the primary and its backup aside.
- If a secondary save has no matching slot, restore the corresponding `players.json` before starting.
  Rebuilding it in directory order can assign the same ids to different players.
- Account commands stage all changes and sync the primary and backup on success. A validation failure
  discards the staged changes. If only the backup fails, the primary has already changed. Check the
  warning before repeating a command. The registry and account are separate files. A new name is saved
  first, so interruption between the two writes can reserve a slot without creating a character.

## Families built from it

| Family / object | Built from |
|---|---|
| 3: character summary 0x80801954, member 4 loadout | the character's equipped items |
| 3: summary member 4 loadout, member 0 | the character's level: the number in the character screen's list |
| 3: summary member 4 loadout, member 12 | the character's stats by stat table row; row 0 (Light) is the list's Light |
| 3: summary member 4 loadout, members 9 to 11 | the active perks of the primary, special and heavy weapon (16 each), by perk table row |
| 3: summary member 4 loadout, member 8 | the active perks of everything else worn (32), by perk table row |
| 3: summary member 5 0x80801923 | progress to the next level (level record), grimoire score |
| 0: peer character 0x808017FD, member 3 loadout | the character's equipped items |
| 4: active character member 3 (inventory) | every item the character carries (at most 340) |
| 4: inventory item member 2 `{level, required level, quality}` | the instance's reported level and quality (0 for an item the backend made) |
| 4: inventory item member 5 (instance data) | the item's own record, its talent grid row, node bytes from the reported node states, roll bytes that give the reported variants and stats ([investment.md](investment.md), "An item's other stats, and its rolls") |
| 4: active character member 5 (equipment) | equipped item ids in equipment slot order |
| 2: activity status 0x80801810 | the character's id (the player cards look the character up by it), level, Light, emblem |
| 4: active character member 8 (progressions) | the character's records (at most 127) |
| 4: active character member 17 | level (the level record walked, `00274af0`), Light (the stored stat) |
| 4: inventory item objects 0x80801732 | every item instance of the active character; instance data member 0 is the item's own record |
| 4: profile member 9 (127 x 0x8080176B) | the account's records, each at its definition's account slot (`+0x30`) |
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

`d1-backend --data-dir <dir> new-character --race R --gender G --class C` (headless tests, which cannot drive
the creation screens) adds one through the same path, with the first of every appearance option of that race
and gender (race 0 Human, 1 Awoken, 2 Exo; gender 0 male, 1 female; class 0 Titan, 1 Hunter, 2 Warlock).

## Choosing a character

After sign-in (0x1F7) no character is active: the profile names none (`+0x68`) and carries no active character
object, so the client shows the character screen. Choosing one sends **0x1F8 {character id}**; the backend
makes it the active character and pushes the profile (with the active character and its items) and the peer
view. Creating a character (0x1F5) makes the new one active. Seen in the game: with three characters the
client sent 0x1F8 with the id under the cursor and loaded into the patrol as that character. 0x1F6 {character
id} (delete, by its place next to create), 0x1F9 {} and 0x1FA {i8, i8, appearance} are not handled yet.

## Importing an account from Bungie.net

`d1-backend --data-dir <dir> import-bungie <membership folder> [--player <online id>]` replaces a player's
account with one saved from Bungie.net's Destiny 1 API (`backend/src/bungie.rs`). The folder is one
membership of `analysis/research/bungie-accounts` (`summary.json`, `character-<id>/inventory.json`,
`progression.json`, `activities.json` and, where saved, the item pages `items/<item id>.json`). Run it while
the server is stopped.

The import requires a nonempty character list, distinct character and item instance ids, and a readable
inventory with equipped gear and a level progression for each character. Stacks can have instance id zero.
Activity histories and individual item pages are optional. An invalid required response stops the import
before it changes the account. A successful replacement keeps the family versions already sent to clients.

Without running anything: `account = Dattowatto` in `d1-native.cfg` (or `D1_ACCOUNT`) plays the saved account
in `accounts/Dattowatto` next to d1-native, which the Windows build's download carries (the summary and each character's files the import reads, item pages included, taken from the archive by the
build workflow). d1-native then starts the backend
with `--data-dir data/backend-Dattowatto --starter-account accounts/Dattowatto`, and the backend imports the
folder when that data folder has no characters yet. The player's own account in `data/backend` is not touched;
clearing the setting goes back to it.

| Bungie.net | Stored as | How it is checked |
|---|---|---|
| race, gender, class hash | positions in the client's lists (investment root `+0xd8`, `+0xc8`, `+0xb8`) | the character screen names the three imported characters Exo male Titan, Awoken female Warlock, Human female Hunter |
| customization | the appearance of the creation request (`backend/src/appearance.rs`) | below |
| characterId, itemInstanceId | ids, unchanged | |
| progressions | records by the hash's row in the client's progression table; scope 1 on the character, scope 0 on the account | every rank Bungie.net reports is the rank `00274af0`'s walk gives the same total (102 progressions on three characters) |
| equipped items | item instances; all 51 are in the client's item table | in the game the Warlock holds her hand cannon, with special and heavy in the HUD |
| characterBase.stats | the character's stats | the character screen shows Light 400 |
| grimoireScore | the account's grimoire score | |
| activities marked `isCompleted` | the activity's completion flag, true on the character: Bungie's manifest names it by hash (`completion_flag`), the client's flag storage gives its index; all 564 activities that have one name a character flag | 89, 68 and 71 flags for the Titan, Warlock and Hunter; in the game the Director's node states follow them (below) |
| equipped items | the unlock flags their slot's and their own requirement expressions name ([investment.md](investment.md), "Equipment slots") | all 17 items pass the can-equip check, and the client's own Intellect, Discipline and Strength equal Bungie.net's |
| item pages: `talentNodes[].materialsToUpgrade` | the instance's material choice (instance data member 5, `+0x4E`): the choice whose requirement sets cost what Bungie.net lists (`gear::material_choice`; [investment.md](investment.md), "Talent grids"). With nothing left to pay for, or a step with one set, the choice cannot be seen and 0 is sent | 7 items list materials; the two ghost shells want Relic Iron, choice 1 of 4; the five ornament nodes have one set |

**Items upgraded before The Taken King.** Bungie.net reports them with the quality they dropped with, but with the
attack or defense and the Intellect, Discipline and Strength of their upgrades. The grids of 01.33 have no node for that
bonus any more, so the client showed a defense of 170 as 150, and for ten armour pieces of one Year 1 account no roll gave
the other stats. `settle_quality` raises the quality to the lowest (up to 100, the curve's end) that gives the
reported primary, preferring one that also gives the other stats. With it, all 21 weapons and armour pieces of that
account that were too low have their reported attack or defense, and all ten their other stats; no item of Dattowatto's
changes. Calculated with the client's formula, not yet seen in the game. That the lost bonus was in the old grids' nodes is
inferred.

**Appearance.** The client names a face and the colours by position in two hash lists (root `+0x488`, `+0x4b8`)
and hair, feature and decal by option number; Bungie.net gives the same choices as those lists' hashes. The
customization option table (root `+0xf8`: per race and gender, ten arrays in the appearance's member order)
says which values a race and gender can take. A request made on the creation screens has every member inside
its array, and rebuilding it from its values' hashes gives the same bits (`appearance.rs` test). All three
imported characters have every hash inside the array of the same name. Inferred, not traced: the feature
colour is the triple at the hair colour's position (the screens offer no feature colour). `wearHelmet` is not
mapped. The request's last 17 bytes are the name the screens send, "Guardian".

**Derived, because Bungie.net gives no unlock flags.** A character above level 1 has finished the prologue:
flag 2838 false, the account's 836 true and the flags of a character past the opening story
(`invest::VETERAN_FLAGS`: 98 and 3916, which no imported record sets: 98 un-hides the story missions and
destinations, 3916 is tested both ways by event nodes. 2539, 2549 and 2566 were in the list too; the client derives
them from the imported progression records (unlock scope 8, a completed progression step), so they are gone. 3850, The Dreadnaught's completion flag, and the weapon slot flags were in the list and now come from the
data; so were 2090, 2075 and 2544, the requirements of the default ship, emblem and shader of the kit the
backend used to invent, which the imported items do not have: the shader's 2544 has no stored slot, and the
client passes it without the backend's help). The account's client state starts with every one-time screen
seen.

**The signed-in account's own.** Bungie.net gives the vault (`MyAccount/Vault/`, saved as `vault.json`), what is not worn and
the amounts of the currencies only to the account that signs in. With `vault.json` in the folder the import has them all:

| Bungie.net | Stored as |
|---|---|
| the character's inventory, every bucket | its items; stacks of one item, which Bungie.net lists per entry, are one item. `locked` is mark 1 |
| bucket 215593132 (`BUCKET_RECOVERY`) | Lost Items |
| `objectives[].progress` | the item's goals, in the item's order |
| a quest's step | also its line's counter, at the step's value: without it the vendor would offer the quest again |
| `vault.json` | the account's vault |
| `currencies` | Glimmer, Legendary Marks and Silver, as entries of the account's list |

An item that Bungie.net says can be equipped (`canEquip`) sets the unlock flags of its slot and its requirements like a worn one.
Checked on one account with 427 items: every attack, defense, Intellect, Discipline and Strength is the client's own formula's, the amount of
each of 346 kinds of item is Bungie.net's, and every item has a place in the client's lists.
Seen in the game with it (headless, the Hunter of that account): the character screen has every weapon and all three subclasses, with
Bungie.net's Light, Intellect, Discipline and Strength; the inventory screen the stacks, Glimmer and Silver; the Tower's
vault 53 weapons, 43 pieces of armour and 40 other items, Bungie.net's counts. A weapon taken out of the vault went to the character.

**Not imported.** Grimoire cards have no known place in the families. Quest lines that are finished, and the unlock counters the
Director's expressions also test (e.g. counter 951 for the Dreadnaught patrol, 1473 for the Iron Temple) are
in no response, but for the lines whose step is carried.

**The Director with the imported completions** (Warlock, headless, `D1_TRACE_DIRECTOR=1`, no
`D1B_ALL_ACTIVITIES`): of 252 nodes 94 are hidden (state 0), 4 locked (2), 27 in state 3 and 127 in state 4;
without the completions it was 106, 17, 60 and 69. Most nodes whose activities Bungie.net reports completed
are in state 4. Still different from Bungie.net: 8 nodes it lists are hidden and 1 is locked, all behind
quest counters, release-schedule flags (433 to 435, 5998) or quest flags (6036 to 6038) the data does not
carry. The Cosmodrome patrol launches and reaches the world without `D1B_ALL_ACTIVITIES` (its permission check
passes); other activities were not tried.

## Perks

A loadout perk list holds rows of the investment perk table (root `+0x4d8`: 1058 rows `{u32 hash, i16, u16
simulated}`), `-1` for an unused entry. The client resolves a row with `0x54C9B0` in a table of the sandbox
definitions root (tag `80a5ffaa`, root `80a58000` `+0x360`): one row per perk table row, holding a sandbox perk
hash or none. The 641 rows with a sandbox perk are the 641 rows the perk table flags, so only those are sent; a
perk without one (most armour perks that only change a number the server computed) has nothing to simulate.
`0x910C60` reads the weapon lists (character data `+0x1400`, `+0x1420`, `+0x1440`) into each weapon's
configuration and `0x912240` reads the list at `+0x13C0` into the player's. `D1_TRACE_GEAR=1` logs what they
resolved (`D1_TRACE_GEAR=<n>`: n seconds after entering the world instead of 20). Seen in the game with the
imported Warlock: 13 perks resolved for the player and 1, 2 and 2 for her weapons, one for every row sent. Only imported items have perks: an item made by the backend has none until talent grids are built.

## Talent grid requests

The item screens send `0x321` (activate a node) and `0x322` (make a node the active one of its exclusive set),
each `{item id, node}` ([investment.md](investment.md), "Talent grids"). The backend changes the node states of
the item (the active character's or the vault's), keeps the rolls it had (`Reported.rolls`: Bungie.net's stats
no longer describe the item once it changed), swaps the simulated perks of the variants turned off and on,
saves the account and pushes the profile. It checks what the client checks before it sends, except a step's
level and cost: the backend keeps no currencies or materials, so it takes no Glimmer or materials either. A
refused request is answered like any other (no failure status is known) and changes nothing. `0x324` (a node
activated with another item) is not handled.

Seen in the game (headless, the imported Hunter, `D1_TRACE_LEVEL=1
D1_TEST_GRID=0x322:6917529113886628371:1`, which sends the request through the client's own sender 20 s into
orbit): node 1 of her Nanomania Boots swapped from Strength to Discipline, and the client's own totals over the
equipment went from Intellect 213, Discipline 314, Strength 198 to 213, 337, 175, the 23 points the backend's
stat computation gives. Not tried in the game: activation, a weapon perk swap (the perk lists), the item screens
themselves.

## Ability slots

Instance data member 1 is a subclass's five ability slots, each a place `{node, step, entry}` in its talent grid
([investment.md](investment.md), "Talent grids"). The backend computes them as the client does (`00284290`, ported
in `grid_slots.rs` and checked against the original by `tests/replay/verify_backend_slots.py`) from the node and
roll bytes it serves, and sends them for the nine subclass grids. After a talent grid request the slots computed
before it are kept with the item (`Reported.slots`), so a slot keeps its place across the change, as in the
client. The imported subclasses name the abilities `[28, 15, 7, 9, 13]` (grid 133), `[22, 10, 16, 6, 13]` (135)
and `[37, 2, 8, 3, 13]` (888). An empty slot is `{-1, -1, -1}`.

Seen in the game (headless, Dattowatto, `D1_TRACE_LEVEL=1`): in orbit the trace runs the character build of the
profile's own equipment once, as the item screens do for a comparison (`0054fcc0` mode 2, which runs `00288500`),
and the build read the ability ids `37 2 8 3 13` from the active character's subclass (grid 888), the ones the
backend computed; the client's empty slot (`0295b53c`) holds `{-1, -1, -1}`. With the slots served the client
also spawns into the Earth patrol (`D1_LAUNCH_ACTIVITY=93`). The build does not run in orbit or in the patrol on
its own (its callers are the item comparison `005539f0` and `00a98fe0`): **a spawned Guardian's abilities are the
loadout's**, which the server fills ("The loadout's abilities", below).

### The loadout's abilities

The build that `00288500` writes is a loadout (`0x80801855`), so it is also the rule for the one the server sends in
the peer character. Two of its members used to be left out:

- member 4 (`+0x10`, 5 x `{i8 ability id, 16 x u32 option}`, 0x44 bytes each): the ids of the equipped subclass's
  five slots, each with the options of all worn items' active steps that are for that ability;
- member 5 (`+0x164`, 32 x u32): the options for no ability (-1), the character's own.

An option is a slot entry's u32 at `+0` (`811c9dc5` none), the ability it is for the i8 at `+4` (`talent_grids.tsv`,
`options`; 234 of 1,405 grids have some, so an exotic can change an ability). The items go in equipment slot order and
their steps as in the slots' walk (iterator `0190fef0`, filter `00282f70`). `gear::abilities` does this.

Without them every Guardian on this backend had no grenade, melee or super, in every activity: the screen showed no
icons, and a press on R1 or L1 asked for no action at all (seen by breaking on the start of each `c_action_impl_*`).
A relic in the hands did not strike either. **Seen in the game** with them (activity 15): Crota's sword swung
([mission-scripts.md](mission-scripts.md), "Crota's End"), and the grenade, melee and super of all nine subclasses, each put
on a test character. Their jumps too, but for the Stormcaller's, which was not measured.
An exotic's option works too: a Hunter jumps 1.9, 3.7 and 5.5 m high with one, two and three presses, and with the Bones of
Eao (option `a24c3bcc` for ability 3, "an additional jump") a fourth press takes her to 7.3 m.

For such tests `d1-backend dress --character <n> --item <hash> [--node <n>]` puts an item the backend makes on a character,
with every step active that can be. A super charges in minutes; the test program sets the energy to just under full (the
ability object's `+0x1FC`, `005b2400`) and lets the game do the rest.

Still left out: member 7 (`+0x6E8`, 8 x `{i8 progression, i64}`: records that run out at a time) and members 1 to 3.

## Items the backend makes

An item the backend makes itself (so far a new character's starting subclass) gets a new talent grid instance
as the client's grid instance init makes one (`00283b20`, [investment.md](investment.md), "A new instance";
ported in `grid_init.rs`, `gear::make_instance`): its own record on the grid's progression at 0, the material
choice, the roll bytes, the nodes that activate by themselves at rank 0 and by the character's unlock state,
and the ability slots. It is stored like an imported item's instance (node states, rolls, slots, and the
choice), so talent grid requests work on it the same way. The generator is seeded from the instance id. A new
Warlock's Voidwalker grid comes out with nodes 10, 13 and 22 active and abilities in slots 2 and 4.

Seen in the game (headless, a copy of Dattowatto's account whose active character's subclass, grid 888, was
given a new instance this way): in orbit the character build read the ability ids `31 2 8 3 13`, the ones the
new instance's slots name (the imported instance gives `37 2 8 3 13`), and the client's template for a new
instance (`00283b20` with no grid) is the one the replay test assumes: record progression `-1` at `+0xc`, five
empty slots `{-1, -1, -1}` at `+0x10`, grid row `-1` at `+0x20`, everything else 0. A new character made with
`new-character` was not taken into orbit headless: with one character the character screen does not take the
scripted presses (its first step waits at 5.5), so that path is untested in the game.

## Not known yet

- **The level and quality of a new character's subclass**: 0 (a drop takes its source's), and the seed Bungie's
  servers gave grid instance init (the backend seeds it from the instance id, drops from the time).
- Summary loadout members 1 to 3 (three floats).

- The owner scope of an item (inventory item member 1.1, `0x80801920 {i64 owner, i2 scope}`): 1 with the
  character's id is what the client accepts for equipped and carried items. The values are taken to be the
  progression scopes (0 account, 1 character, 2 item), so a vault item is sent as the account's (0); no client
  code that reads the scope is traced (the vault screen shows them).
- The middle i32 of an inventory list entry (`0x808016E0`) and the meaning of the flags word after it (the
  first is the stack's quantity; docs/investment.md, "Inventory lists").
- What the servers did with a drop when Lost Items was full too, and a transfer request's failure statuses
  (docs/investment.md, "Inventory lists": the backend answers every `0x195` alike). Neither the vault transfer
  nor claiming from Lost Items has been tried from the game's screens.
- What the original servers granted at creation beyond the subclass, if anything.

## What this replaced

Every character used to be dressed in an invented kit (an exotic set per class, ten exotic weapons in the
backpack), at level 40 and Light 400, with item instance ids derived from the character id, chosen per
connection by switches: `D1B_LOADOUT`, `D1B_BACKPACK`, `D1B_NO_SPARROW`, `D1B_NO_INVENTORY`,
`D1B_ITEM_LOCATION`, `D1B_ITEM_LIGHT`, `D1B_LEVEL`, `D1B_LIGHT`, `D1B_LEVEL_VALUE`, `D1B_GRIMOIRE`. They are
gone; an account holds what it has earned or imported.

Gone since the import exists: `D1B_TEST_CHARACTER` (a character made up when the account had none; use
`new-character` or an imported account), `D1B_PROLOGUE_DONE` (flags forced per connection; an imported
character has them stored), "the last character is the active one" (the client chooses), and the item's primary
stat sent in place of its record.
