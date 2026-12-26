# d1-backend — replacement online services for Destiny 1 (d1-native)

Runs the services the game talks to, so d1-native can sign in without Bungie's or
Sony's servers. Same machine for now; to serve another machine, bind to `0.0.0.0`
and set `--public-ip` to the address clients use.

```bash
cargo run --release -- --packages /path/packages.txt --packages-dir /path/app0/packages
# game side
D1_BACKEND=127.0.0.1 D1_BYPASS=prereq,transport d1-native --eboot ... --app0 /path/app0 ...
```

| service | how the game reaches it | module |
|---|---|---|
| PSN OAuth token | `POST https://auth.api.sp-int.ac.playstation.net/2.0/oauth/token` | `psn.rs` |
| Bungie sign-on | `POST https://www*.signon.{deadorbit,gravityshavings}.net/SignOn` (protobuf) | `signon.rs` |
| content manifest | URL from the sign-on client config (id 100) | `content.rs` |
| BAP | TCP address from the sign-on response (stub: logs traffic) | `bap.rs` |

Status: the game signs on, passes `content_check` and `package_registration`, and
reaches `bootflow:bap_signin`. The protocol notes live in each module and in
`docs/findings-log.md`.

## Progression (`progression.rs`)

XP, ranks and the policies that scale and cap them, as the client computes them, on the original
definitions extracted from the game's packages (`build.rs` embeds `analysis/ps4-0133/investment/`). Every
function is the Rust form of a matched reconstruction in `src/` (named at each function), and
`tests/replay/verify_backend_progression.py` checks the whole grant against the original client code on the
real definitions (docs/investment.md). `cargo test` checks the level table (row 117: 40 steps) and the
evaluator's edges; the replay comparison runs in the replay workflow, which needs `cargo`.
`rewards.rs` applies a grant category to the active character, its equipped items and the account on those
definitions, with the unlock state the policies test (the backend's flags and the release schedule at the server
time), and the profile push carries the result to the client (docs/investment.md, "Incidents to the world server,
and what the backend pays"). `rewards::activity_event` is what the activity host calls when the player kills
something or an activity completes: it pays combat experience with **placeholder amounts** (50 a kill, 2,500 a
completion; Bungie's amounts are server data neither the packages nor the manifest carry, and the owner chose
substitutes for testing), and on a completion drops one piece of gear at the activity's level (`drops.rs`; the
pick is a placeholder, the levels and quality ranges are Bungie's) pays 250 Glimmer (placeholder) and sets the activity's completion flag (the prologue's also takes the character
past the opening story), which opens the next missions on the Director. The
activity host (`ah.rs`) calls it on a completion (`D1B_COMPLETE_AFTER`, research). `inventory.rs` lays out the
character's and the account's inventory lists by the game's bucket table: each item in its bucket's section,
currencies and materials as stacks, the vault's items in the vault sections the vault vendor's transfer rows give
(`analysis/ps4-0133/investment/vendors.tsv`; docs/investment.md, "Inventory lists"); a transfer request
(`0x195`) moves an item between the active character and the vault, or claims one from Lost Items, where a drop
goes when its section is full. `D1B_TEST_XP=<amount>` (research)
grants combat experience at every character state report.

## Accounts

Each player's characters, item instances, progression records, unlock flags and grimoire score are stored in
the data directory, and every family the backend serves is built from them (docs/backend-accounts.md). A new
character starts with its class's starting subclass and level 1; the rest comes from play.

Two commands change the stored account and exit (run them while the server is stopped):

- `d1-backend --data-dir <dir> import-bungie <membership folder>`: replace the account with one saved from
  Bungie.net's Destiny 1 API (the layout of `analysis/research/bungie-accounts`): characters with their
  appearance, progressions, equipped items and stats.
- `d1-backend --data-dir <dir> new-character --race R --gender G --class C`: add a new character without the
  creation screens (headless tests).

`--starter-account <folder>` does the import by itself when the data directory has no characters yet;
d1-native passes it for `account = <name>` in `d1-native.cfg` (docs/backend-accounts.md).

The client chooses the character to play on the character screen (0x1F8).

## Data

`gear.rs` reads the item table generated from the 01.33 packages (`analysis/ps4-0133/investment/items.tsv`,
tools/packages/item_table.py; docs/investment.md, "Item definitions"), with names from Bungie's manifest
(`analysis/bungie-manifest/items.tsv`). It reads the talent grids the same way
(`analysis/ps4-0133/investment/talent_grids.tsv`, tools/packages/talent_grids.py; docs/investment.md, "Talent
grids"); `item_stats.rs` is the client's own computation of an instance's stats on them, used to find the
roll bytes that give the stats Bungie.net reports. `gear::grid_request` applies the item screens' talent grid
requests (0x321 activate, 0x322 swap within a set; docs/backend-accounts.md, "Talent grid requests"). `grid_slots.rs` computes a subclass's five ability slots (instance member 1) as the client's 00284290 does
(docs/investment.md, "Talent grids"; checked against the original by tests/replay/verify_backend_slots.py). `grid_init.rs` makes a new grid instance as the client's 00283b20 does (material choice, rolls, auto-activated nodes, ability slots; checked by tests/replay/verify_backend_grid_init.py); `gear::make_instance` gives one to the items the backend makes (a new character's subclass). `invest.rs` reads the wire schema generated from the executable and the
investment message table (`analysis/ps4-0133/investment/wire_schema.json`, tools/packages/wire_schema.py;
docs/investment.md, "The wire schema"). Where each unlock flag is stored comes from the investment tags
(docs/investment.md, "Unlock flag storage"). `ah.rs` reads each activity's scenario (name, checksums, bubble
count, public regions, the first phase's start region and the live host's start) from `analysis/ps4-0133/activities/activities.tsv` (tools/packages/activity_table.py; docs/investment.md,
"Activities"). Nothing hand-made is left in `data/`.

`squads.rs` reads the squad and AI objective tables (`analysis/ps4-0133/worlds/squads.tsv`, `objectives.tsv`,
tools/packages/squads.py) and writes a placed squad's row from them: a body per member cell, its objective and task
(docs/mission-scripts.md, "Squads"); which task, where a script does not say, also from `stations.tsv` and `spawns.tsv`
(tools/packages/stations.py; "Stations" there). The mission's scripts place them, and tower.rs the Tower's people; `D1B_START_SLICE=<slice
set>` starts a mission further on (A Guardian Rises: 24 the Breach, 96 the graveyard, 104 the hangar). `audit.rs` (tests
only) runs every mission's scripts against a simulated client (docs/mission-scripts.md, "Audit"). `sensor.rs` reads how
long sequences last and which objects say they were used from `sequences.tsv` and `objects.tsv`
(tools/packages/sensor_hosts.py).
