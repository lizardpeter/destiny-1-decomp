# Animation blend selection (P0212 and P0213)

The animation callers use three different searches. They have distinct
tie rules, so a single sorted-table search would change some results.

| Entry | Original selection | Enhanced path |
|---|---|---|
| `004b5650`, `004b5750` | First threshold at or above the input, falling back to the last entry | Compare eight thresholds and take the lowest set bit. Finish a partial group in order. |
| `004b5850` | Last range whose upper or lower bound is strictly below the input, falling back to entry zero | Compare both sides of four ranges, selecting the highest set bit. Short tables use direct comparisons. |
| `004b5b50` | Earliest smallest absolute angle after at most one adjustment in each direction | Compare eight distances together and reduce ties by original index. Duplicate only valid lanes for short tables. |

The two consumers at `004b4b50` and `004b4c40` save the previous layer
before changing its type and interpolated value. Both inline the new
threshold search. The original direction accessor `004b5b30` resolves a
72-byte record using the displacement at +8. The angle sits at +0x38,
after the range list. Six call sites reach the angle search, including
`004b31c9` and `004b34bd`.

## Checks

```sh
python3 tests/replay/verify_blend_selection.py "$EBOOT" --bench
python3 tests/replay/run_geometry.py "$EBOOT" --only blend_selection --stress --o3 --cxx clang++ --denormals gradual
```

The default test compares 20,000 tables, all bytes of the two layer
updates, and 93 layouts ending at inaccessible pages. It also compares
512 three-slot updates through the executable at `004b66f0` with zero
time step, isolating selection from playback. Stress runs use 100,000
tables per compiler and denormal mode. Deliberate changes to the
two-direction winner, first threshold and reverse range index failed
at cases 524, 11 and 7 respectively.

## Timings

Paired thread CPU time on Linux, AMD EPYC 9V74, Clang 19 and GCC 14
at `-O3 -ffp-contract=off`. Each of 31 paired trials uses 64 batches
of 256 inputs. The table reports the median of ratios, alternating
which version runs first. All timed inputs use ordered data.

| Operation | Entries | Clang | GCC |
|---|---:|---:|---:|
| Direction | 2 | 1.35× | 1.09× |
| Direction | 8 | 2.38× | 2.42× |
| Direction | 64 | 5.17× | 4.56× |
| Direction | 128 | 4.66× | 4.68× |
| Primary layer update | 8 | 0.99× | 1.51× |
| Primary layer update | 64 | 1.76× | 2.40× |
| Primary layer update | 128 | 2.53× | 2.90× |
| Reverse range | 2 | 1.00× | 1.14× |
| Reverse range | 16 | 1.43× | 1.44× |
| Reverse range | 128 | 3.32× | 2.81× |

A masked gather initially slowed two-direction searches. Direct loads
and a dedicated two-entry comparison removed that cost. The smallest
range and layer updates can be flat or slightly slower. Gameplay table
sizes and their contribution to frame time remain unmeasured.
