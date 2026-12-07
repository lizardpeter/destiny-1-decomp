# Bungie's Destiny 1 manifest

The Bungie.net API serves a content database for Destiny 1 (the "mobile world content"): an SQLite file whose
tables hold one JSON definition per row. It is Bungie's data, not the game's packages, and it is the final live
Destiny 1 (manifest version `88857.20.11.05.1145-2`), not a snapshot of patch 01.33. The English database's zip
archive is committed exactly as served, in `analysis/research/bungie-manifest/`, with its URL and sha256 in
`target.toml`. `tools/manifest/manifest.py` unpacks that copy (`unpack`; `fetch` downloads it again instead,
which needs a Bungie.net API key: `BUNGIE_API_KEY`, sent as `X-API-Key`), writes the generated tables in
`analysis/bungie-manifest/` (`extract`) and compares the database with the 01.33 packages (`crosscheck`).
`tools/manifest/test_manifest.py` (CI: tools.yml) checks the extractor on a synthetic database, re-extracts the
committed archive and requires every committed table to be the same, and refuses an archive with one byte
changed. The crosscheck needs the 01.33 packages, which CI does not fetch; its results are below.

## It describes the 01.33 content

`crosscheck.tsv`: every hash in six of the manifest's definition tables is among the words of the matching
01.33 investment table, and the counts are equal:

| manifest table | 01.33 root | tag | rows |
|---|---|---|---|
| DestinyInventoryItemDefinition | +0x288 | `80a5ffbe` | 8609 |
| DestinyObjectiveDefinition | +0x2c8 | `80a5ffbf` | 1388 |
| DestinyProgressionDefinition | +0x338 | `80a5ffc4` | 252 |
| DestinyTalentGridDefinition | +0x468 | `80a5e227` | 1405 |
| DestinySandboxPerkDefinition | +0x4d8 | `80a5e36a` | 1058 |
| DestinyUnlockFlagDefinition | +0x538 | `80a5ffcd` | 7731 |

`crosscheck_progression_steps.tsv`: the step costs of all 252 progressions in the packages against the
manifest's `progressTotal` values. 249 are the same; the other three (`368697857`, named "Classified", and two
without a name) have no steps in the manifest at all, which redacts them. The character level (`1716568313`,
package row 117) is 0, 900, 4100, 5000, 6000, 7000, 8000, 30 × 9000, 10000, 15000, 20000 in both.

So the manifest's hashes, names, item types, tiers, buckets and the like can be joined to the 01.33 tables. It
is still the final live data: a value that only the manifest gives (a name, a vendor's stock) is the final
live game's, which matched 01.33 where the two can be compared but is not proof for anything else.

## What it says about rewards

What it has:

- `activity_rewards.tsv`: per activity, the reward items its screen shows. These are a display, not a payout:
  "A Guardian Rises" (`1846390409`, level 1, the prologue) shows XP Bonus (`1315532320`) with value 1; most
  story activities show "XP Bonus" with value 0 or "Legendary Marks" 15. 373 of the 653 activities list any.
- `vendor_sales.tsv` and `vendor_categories.tsv`: what each vendor sells, with its costs (item:quantity) and
  required level, and the reward packages (19 vendors named "... Package") with a guaranteed category and a
  possible-items category. The `weight` of all 8,382 sale rows is 0.
- `item_sources.tsv`: for 6,799 items, the level, quality and level-required ranges and computed stats each
  source gives them. `items.tsv` lists reward source hashes for 5,667 items (16,641 references, 15,877 of them
  to one of the 64 rows of `reward_sources.tsv`, e.g. "Xûr, Agent of the Nine"). `item_sets.tsv`: the contents of 130 set items (642 members).
- `progression_steps.tsv`: no step of any progression lists a reward item.

What it does not have: drop chances, pick weights, loot tables, reward bundle contents, XP amounts per
activity or kill, or count policies. It says *which* items can come from a source and what a vendor charges,
never *how likely* or *how many*. That is the same gap as the client packages ("What the client packages
lack" in [investment.md](investment.md)); the manifest narrows it to pools but does not close it.

## How the backend may use it

- Names, types, tiers, buckets, class restrictions and stats of items, and the activity list: as data.
- Vendor stock and prices: as data (they are Bungie's own sale rows).
- Reward pools (a package's guaranteed and possible items, an item's sources): as the set of items a reward may
  contain. Choosing from a pool needs a weight the manifest does not give; any weight the backend uses is ours,
  recorded as such where it is set, never presented as Bungie's.
