# Third-party copies

Snapshots of other people's Destiny 1 projects, kept here so they can't disappear the way Blam Network's
`tiger` did (private since 2026-11-22). Taken 2026-12-09, `p3n1cillin__d1reimagined-source` again on 2026-12-27. `MANIFEST.tsv` gives each source commit.
What each project is and what we use it for: [docs/related-projects.md](../docs/related-projects.md).

- These are references. Nothing here is built. The one part in use is D1 Reimagined's mission scripts, which the backend reads as data.
- Nothing here is evidence about the original binary by itself.
- Never edit a copy. Replace it with a newer snapshot in its own commit and update `MANIFEST.tsv`.
- Each copy keeps its own licence. Code from a GPL copy is re-derived in our own code, never pasted
  into `src/`, `native/` or `backend/`.

| Folder | Licence |
|---|---|
| `p3n1cillin__d1reimagined-source` | GPL-2.0-only (own code) |
| `p3n1cillin__d1reimagined-source__4c6d3229` | GPL-2.0-only: its three raids' scripts as of 2026-12-23, which the backend still runs |
| `aknumbers__d1preservation` | GPL-2.0-or-later |
| `lemonadeafk__d1-shadps4-windows` | none stated |
| `MuptezelSamet636__tiger_test_harness` | `UNLICENSED` (Blam Network); fork of `Blam-Network/tiger_test_harness` |
| `craftycodie__cstruct` | MIT |
| `craftycodie__Datamine-Explorer` | none |
| `v4nguard__tiger-pkg` | MIT |
| `MontagueM__DestinyDataminingDocs` | GPL-3.0 |
| `npm/` | `@blamnetwork/rsat` 1.0.0 and `@blamnetwork/datamine` 1.1.1, MIT, as published tarballs |

Copies are the tracked files of each repository at its commit, without `.git`. One change was made:
`tiger_test_harness/.gitmodules` was removed. It points at the private `tiger` repo, and the submodule
it names was never fetched.
`p3n1cillin__d1reimagined-source` is without `emulator/` (their shadPS4 fork), `website/` and `.gitmodules`.

Not here because no copy could be found: BullShcript, Fukugen Daihon, Gibbon, the name dictionary and
the BullShcript debugger (all in `Blam-Network/tiger`). The Wayback Machine holds only that repo's front
page (2026-10-13), and Software Heritage never archived it.
