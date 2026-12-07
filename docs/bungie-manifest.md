# Bungie's Destiny 1 manifest

The Bungie.net API serves a content database for Destiny 1 (the "mobile world content"): an SQLite file whose
tables hold one JSON definition per row. It is Bungie's data, not the game's packages, and it is the final live
Destiny 1 (manifest version `88857.20.11.05.1145-2`), not a snapshot of patch 01.33. The English database's zip
archive is committed exactly as served, in `analysis/research/bungie-manifest/en/`, with its URL and sha256 in
`target.toml`; the rest of what the API still served is beside it (see "Everything else the API serves"). `tools/manifest/manifest.py` unpacks that copy (`unpack`; `fetch` downloads it again instead,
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

## Everything else the API serves

Downloaded on 7 Dec 2026 in case the D1 API is taken down, kept as served in `analysis/research/bungie-manifest/`
(sha256 of each file in its `SHA256SUMS`, checked by `test_manifest.py`):

- The content database in the six other languages (`fr`, `es`, `de`, `it`, `ja`, `pt-br`): the same
  definitions with translated names and descriptions.
- The gear asset databases (`asset/`): `asset_sql_content_6fe4d7d9…` (versions 1 and 2 of the manifest's
  list) gives, for 4,646 items, the gear file and the mobile geometry and textures, with dye, gender and region
  index sets; `asset_sql_content_fd24e5f9…` (version 0) has the same 4,646 rows, all empty.
- `api/manifest.json`: the manifest response, with every path above and the mobile gear CDN folders.
- `api/advisors-v1.json`, `api/advisors-v2.json`: the daily and weekly rotation, which the D1 servers still
  reset every week (this copy: the week of 1 to 8 Dec 2026): Nightfall, weekly heroic strike, story and
  Crucible playlists, featured raid and every raid, Prison of Elders and Challenge of the Elders, Trials of
  Osiris, Iron Banner, Arms Day and Xûr, each with its activity tiers (recommended Light, displayed rewards),
  modifiers (skulls), bounties and quests where it has them. One week only: other weeks' rotations are not here.
- `api/grimoire-definition.json` (grimoire themes, pages and cards with their text), `api/stats-definition.json`
  (the historical stat definitions) and `api/events.json` (empty: no special event was running).

The files the gear and world databases name are 1.66 GB, too large for git: `tools/manifest/cdn.py` lists
them (25,328 paths: 17,298 gear, geometry and texture files, 1,109 grimoire images, 6,541 icons and 380 other
images) and mirrors them. It checks every file whose name is an MD5 against its content (Bungie names gear,
geometry, texture and most image files that way; 23,684 files pass); 19 vendor images are named by a random
UUID instead and are kept unchecked. `analysis/bungie-manifest/cdn_index.tsv` is the mirror's index: path, size,
sha256 and whether the MD5 was checked, for the 25,327 files Bungie.net still served; the one it did not,
`/img/destiny_content/sources/801000_sm.png`, answered 404. The test requires the index to list exactly the paths
`cdn.py` derives from the committed databases. The files themselves are not in git.

One player's account, Dattowatto (chosen by the project owner; a public PlayStation account), is kept from both
games' APIs in `analysis/research/bungie-accounts/`: real level-40 characters with their inventories, item
detail, progression, grimoire and full activity histories (the research README lists what each archive holds).
They show what a late-game account looked like to the servers, which the backend's persistence can be checked
against. Of the 114 progression entries of the three characters, the 111 the manifest defines all have the level their
step table gives for the total progress, counting the last step again for each level past the table's end where
the manifest marks it repeating (`faction_cryptarch` reaches level 274 on a 50-step table, `character_prestige`
level 1732 on a 1-step table); the other 3 are not in the manifest. The backend's level arithmetic must
reproduce that. A character's `Complete` view needs the player signed in and was refused.

Not kept: post-game carnage reports (they still answer, but carry kills, deaths and scores of the other players
and no rewards), and the vendor endpoint (no longer served).

## Still to download: the full archive of both games

Bungie may stop serving any of this, so the project owner wants a full copy of everything both games' APIs still
serve. It is not done yet: it needs ~30 GB and a machine with room for it, and will be run from the owner's PC.

What is already safe: the D1 content databases (seven languages), the D1 asset databases, the D1 API data and
the Dattowatto account (all in `analysis/research/`), and the index of the D1 CDN files (`cdn_index.tsv`;
the 1.66 GB of files themselves were mirrored once but are not kept anywhere yet).

What the full run adds:

| Game | What | Size |
|---|---|---|
| D1 | The CDN files: gear, geometry, textures, icons and images (25,328 paths, listed in `cdn_index.tsv`) | 1.66 GB |
| D2 | The content database in every language (SQLite and JSON), every definition component, the asset and clan banner databases | ~0.85 GB per language, about 13 languages |
| D2 | The gear, geometry, texture, plate-region and shader files the gear asset databases name | ~79,000 files, ~16 GB (estimated from a sample of 40) |
| D2 | Every image the English definitions name | ~81,000 files, ~4 GB (estimated from a sample of 40) |
| D2 | Milestones, settings and stat definitions from the API | small |

How: `tools/archive/` holds the downloader. On Windows, double-click `tools/archive/Download Destiny Archive.bat`:
it finds Python 3, asks for the Bungie API key (hidden, kept in that window only), and runs everything for both
games and the Dattowatto account into `\DestinyArchive` on the same drive (edit `OUT` in the .bat to move it).
Elsewhere: `python3 -I tools/archive/bungie_archive.py <out> [--games d1,d2] [--langs all] [--account NAME]`
with `BUNGIE_API_KEY` set for the session. It resumes when run again, checks every file named by its MD5 (and
keeps the few images named by a random UUID unchecked), and writes `index.tsv` (path, size, sha256, checked or
not) and `failed.tsv` per game. It was run here for both games' content and API data, the Dattowatto account and
the D1 CDN; the .bat itself has not been run on Windows. `tools/archive/test_archive.py` (CI) checks its rules
offline against a local server.

When it is done: keep the files where they cannot be lost (the R2 bucket), commit each game's `index.tsv` (D1's
should equal `cdn_index.tsv` plus the content files), and record the D2 manifest version it was taken from
(`245114.26.10.13.2000-1-bnet.66137` when the downloader was tested).
