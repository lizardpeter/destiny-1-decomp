# Related projects

Other people's work on running Destiny 1 on PC, what each has that we can use, and whether we have a copy.
Checked 2026-12-09. For the protocol findings taken from them, see
[activity-host-sensors.md](activity-host-sensors.md).

**Licences decide what may enter this repo.** Code under a permissive licence (MIT and similar) may be
used with credit. GPL code is a reference: read it and re-derive in our own code, don't copy it in.
Anything with no licence, or marked `UNLICENSED`, is all rights reserved, and nothing from it enters the
repo. None of these projects is evidence about the original binary on its own; every finding still gets
its own trace here.

## Destiny 1 on PC

| Project | Where | Licence | Approach | Copy |
|---|---|---|---|---|
| **D1 Reimagined** | `github.com/p3n1cillin/d1reimagined-source` | GPL-2.0-only (own code) | Our exact build (CUSA00219 01.33, build 56578, same eboot SHA-256) under shadPS4. Rust services forked from d1preservation: `ps4/d1-server`, with crate `d1-activity-host`. Node sidecar `tools/script-host` runs Fukugen Daihon on BullShcript. The most useful reference: its `notes/` hold static analysis of our executable and findings from live-server captures | yes, `4c6d322` (2026-12-23) |
| **Destiny 1 Preservation Project / Project Golden Age** (aknumbers) | `gitlab.com/aknumbers/d1preservation`; site `operationorbit.net` | GPL-2.0-or-later | Rust server (`d1-server`), capture rig, trace and observe tools, Ghidra work, for shadPS4. The public launcher ("Golden Age") is announced as PS4 via shadPS4 and Xbox One on Linux, sharing one world | yes, `59ffd07` (GitLab `main`, last commit 2026-08-11; archived: its author stopped in December 2026) |
| lemonadeafk/d1-shadps4-windows | `github.com/lemonadeafk/d1-shadps4-windows` | none stated | Windows launcher and patches for d1preservation and shadPS4 (patch 01.29). Tower, Moon and the first mission served from the activity host | yes, `149d6af` |
| V4NGUARD (cohae) | Discord; `github.com/cohaereo` | — | Earlier custom-server effort on the PS3 version under RPCS3, reached the Tower | no code public |

None of them is a native port: all run the console executable in shadPS4 (or RPCS3). Their server-side
findings carry over to us, because the game only sees network traffic.

## Blam Network (Codie / craftycodie)

Codie also wrote the Xbox 360 plugin that recorded the live-server captures D1 Reimagined uses.

| Package | Licence | What it is | Copy |
|---|---|---|---|
| `tiger` / `bullshcript` | MIT | BungieScript and EncounterScript (Destiny's mission-script languages): compiler, decompiler and runtime VM | **no** |
| `tiger` / `fukugen-daihon` | none | About 1,190 restored mission scripts, 2013 alpha to release. 380 files for our build 56578: A Guardian Rises, the reveal and Tower cinematics, The Speaker, The Awoken, Restoration, the Tower and more. Its README says the alpha scripts were decompiled from a leaked Bungie `release_internal` build; the later builds' scripts are reconstructions | **no** |
| `tiger` / `gibbon` | MIT | Tag reader with definitions for build 56578; names every activity bundle row | **no** |
| `tiger` / `dictionary`, `bullshcript-debugger` | none | Bundle hash → name dictionary (e.g. `0xFC0E45A3` = `enc_breach_m0`); script debugger | **no** |
| `tiger` / `poodle` | MIT | Oodle LZH for early packages (not needed for 01.33) | **no** |
| `@blamnetwork/rsat` (npm) | MIT | RSAT bitstream codec, schema first | yes, 1.0.0 |
| `@blamnetwork/datamine` (npm) | MIT | Bungie event and datamine log format | yes, 1.1.1 |
| `tiger_test_harness` | `UNLICENSED` | Test server for launch-era builds (2013 alpha to 41375): sign-on, BAP, Demonware lobby, and an activity host that runs BullShcript scripts. Not 56578 | fork `MuptezelSamet636/tiger_test_harness` at `cc03c31` (2026-11-01), without its `vendor/tiger` submodule |
| `craftycodie/cstruct` | MIT (package) | Declarative packed binary readers and writers (TypeScript) | yes, `726400b` |
| `craftycodie/Datamine-Explorer` | none | Viewer for Bungie event logs and datamine files | yes, `4858e54` |

**`Blam-Network/tiger` and `Blam-Network/rsat` have not been public since 2026-11-22**, and
`tiger_test_harness` is gone too. `tiger` had no forks, and BullShcript was never published to npm
(only `rsat`, `datamine`, `blf*`), so **no public copy of BullShcript or Fukugen Daihon was found**. The
way to get them is to ask Codie (Blam Network), or someone who checked tiger out before it closed:
D1 Reimagined's owner and aknumbers both did.

Fukugen Daihon's 56578 set is a reconstruction, partly built on material decompiled from leaked Bungie
code. If we use it, it stays a local input outside this repo, like D1 Reimagined treats it. The faithful
route is our own decoder for the compiled scripts in the retail packages: see "The mission scripts" in
[activity-host-sensors.md](activity-host-sensors.md).

## Tools and data

| Project | Licence | Use | Copy |
|---|---|---|---|
| `v4nguard/tiger-pkg` (cohae) | MIT | Rust D1/D2 package library; reads 01.33 packages as `d1_roi` (needs `oo2core_3_win64.dll`) | yes, `657f41c` |
| `v4nguard/quicktag` | GPL-3.0 | Package and tag explorer | public, not copied |
| `MontagueM/Charm` | GPL-3.0 | Tiger datamining tool (mostly D2); reads 56578 after a one-line fix (see D1 Reimagined `patches/`) | public, not copied |
| `MontagueM/DestinyDataminingDocs` | GPL-3.0 | Engine and tag format write-ups | yes, `140c085` |
| `nruble/cryptarch-guide` | GPL-3.0 | Archived D1 manifest; raid loot tables | public (367 MB), not copied |
| `isinternets/Dawn` | GPL-3.0 | Destiny 2 server emulator; its New Light mission mirrors A Guardian Rises | public, not copied |
| `DestinyItemManager/d1-manifest-build` | none | Fetches the D1 manifest from Bungie's API | public, not copied |

## Where the copies are

The copies marked "yes" are in [`third_party/`](../third_party/README.md), taken on 2026-12-09, with
`MANIFEST.tsv` giving each one's commit. They are references only: nothing in them is built or tested,
and GPL code is re-derived, not pasted.

Searched and not found: the Wayback Machine has only `Blam-Network/tiger`'s front page (2026-10-13).
It has no package pages, no source archive and no release pages. Software Heritage never archived it.

## Live-server captures

D1 Reimagined uses 52 plaintext captures of Bungie's live servers: Xbox 360, title `415608F8`, build
`51539.16.07.26.1808`, recorded 2026-10-27 to 11-05, one per mission plus strikes, patrols and Crota's End.
They are private because each one contains the player's Xbox Live token. Only the findings are public, in
that repo's `notes/d1-live-captures-*.md` and `notes/ps4-56578-wire-catalog-2026-11-05.md`. Bungie's Destiny
1 servers are still up, so capturing our own traffic is possible in principle. It needs a console that
can log messages before encryption, which the owner doesn't have.
