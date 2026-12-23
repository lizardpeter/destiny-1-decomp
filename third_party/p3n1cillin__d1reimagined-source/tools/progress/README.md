# Progress charts

`d1-progress.py` turns the whole-game coverage register (`ps4/status/coverage.tsv`) and its count history
(`ps4/status/progress-history.tsv`) into [docs/PROGRESS.md](../../docs/PROGRESS.md) and five SVGs in
`docs/progress/`:

| File | Shows |
|---|---|
| `overall.svg` | Activities and systems as two stacked bars, by state |
| `by-kind.svg` | One stacked bar per activity kind |
| `block-map.svg` | One square per activity (rows grouped by kind and name), grouped by kind, ordered by activity index |
| `systems.svg` | One tile per system row |
| `history.svg` | Activities by state over the history rows in the current `unit` |

Python standard library only. The output is byte-deterministic (no clock), so a test can compare it with the
committed files.

```sh
python tools/progress/d1-progress.py            # regenerate every output
python tools/progress/d1-progress.py --check    # write nothing; exit 1 and list stale files
python tools/progress/d1-progress.py --record --source '#PR' [--date YYYY-MM-DD]
```

`--record` appends a history row when the register's counts differ from the last row. If the last row has the
same date it is replaced. Activities are counted once each (register rows grouped by kind and name); history rows carry a `unit` column, `rows` for the older per-row counts.

## Workflow

After editing `ps4/status/coverage.tsv`:

1. `python tools/progress/d1-progress.py --record --source '#PR'`
2. `python tools/progress/d1-progress.py`
3. Commit the register, `progress-history.tsv`, `docs/PROGRESS.md` and `docs/progress/` together.

`tests/test_progress_charts.py` fails when the outputs or the last history row drift from the register.

## Daily update from Our servers

`.github/workflows/progress-update.yml` runs every day. It reads the hosted completions table (counts per activity,
no player data) from the repository variable `COMPLETIONS_URL`. `d1-coverage-hosted.py` then moves every activity
that testers played to its script's completion on Our servers to "works in game", and never demotes one. The job
regenerates the charts and opens an `auto/progress-<date>` PR, which merges itself once the required checks pass.
Run it by hand with `python tools/progress/d1-coverage-hosted.py <file or URL>`, then the two `d1-progress.py`
steps above.
It also reads the testers' mission notes table (the notes behind #mission-status: per mission, the build, the
date and how many checks passed and failed) from `MISSION_NOTES_URL`. All checks passing makes an activity
"works in game"; some passing makes it at least "partial".
