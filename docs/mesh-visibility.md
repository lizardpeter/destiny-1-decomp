# Mesh visibility and occlusion flags (P0161, P0174)

Two helpers run before the instance selection in [mesh draw](mesh-draw.md). Each state entry
occupies four bytes. The first two select a byte in a table and the third selects bits in that byte.
A miss means none of the selected bits are set. Both helpers mask the previous instance flag first.

- `00844d00` sets bit 7 on a miss. Mesh draw supplies `0xffffff7f`, so a hit clears the old bit.
  The other caller, `00844f90` ([instance flags](instance-flags.md)), passes `0xffffffff` to preserve old flags.
- `00844e40` raises the masked flag to at least 8 on a miss. Mesh draw calls this helper when
  occlusion data is present on pass 0 or 12.

The enhanced loop loads individual table bytes, tests the masks in eight lanes and packs four
groups into 32 flags. The final group loads the state one byte earlier and shifts away the previous
entry's padding. This avoids reading the unused fourth byte of the last entry. After each group of 32,
P0174 also processes groups of 16 and 8. The eight-entry load starts at offsets
0 and 15 and shifts the second half by one byte, touching exactly bytes 0 through
30. Fewer than eight remaining flags use scalar operations. If the output could overlap the state or the table, the faithful
implementation preserves the original order of four reads before each group of writes. The table
has no length argument, so the overlap check conservatively covers the entire 16-bit index range.

## Verification

Run `python3 tests/replay/verify_mesh_visibility.py /path/to/ps4-0133.elf --bench` on Linux.
Both methods passed 20,000 cases each against the pinned original with GCC 14 and Clang 19,
including every count from −3 through 2,048 with separate buffers, overlapping state and
overlapping table. A further 864 cases per method place guard pages after the last flag, the
last state mask and the table, for counts 1 through 96 and table sizes 1 through 65,536.
Changing the miss values in either the faithful or enhanced source failed the comparison.

## CPU timings

On AMD EPYC 9V74 at `-O2`, the benchmark alternates the original and enhanced helpers on
51 pairs of warm inputs with 1,000 calls per sample. The ranges below span the median paired
speedups for both compilers and three patterns of table indices. The patterns select consecutive
bits, three table bytes, or arbitrary 16-bit indices. The comparison counts only time in the
helpers. It does not measure scene visibility, frame time or FPS.

| Flags | Visibility | Occlusion |
|---:|---:|---:|
| 4 | 0.76–0.87× | 0.82–0.90× |
| 8 | 1.33–1.50× | 1.49–1.56× |
| 16 | 1.92–2.03× | 2.01–2.07× |
| 24 | 1.99–2.13× | 2.10–2.22× |
| 32 | 2.04–2.40× | 2.53–2.61× |
| 64 | 2.62–2.75× | 2.85–2.99× |
| 230 | 2.81–2.99× | 3.07–3.29× |
| 2,048 | 2.82–3.30× | 3.06–3.59× |

At 230 flags, explicit byte loads were 1.05–1.52× faster than a prototype that used
32-bit AVX2 gathers ending at the selected byte and handled low indices separately.
The smaller scalar-only cases can slow down by a few nanoseconds.

## Short batches against the previous enhanced version

Run `python3 tests/replay/bench_mesh_visibility.py defce64` without a game image.
This measures just the change from P0161 to P0174 at `-O3`. Both implementations
first run on buffers ending at inaccessible pages. For each size, take the median
paired speedup of three runs for each compiler and index pattern, then report
the range across the six combinations.

| Flags | Visibility | Occlusion |
|---:|---:|---:|
| 4 | 1.00–1.05× | 0.90–1.05× |
| 8 | 1.40–1.47× | 1.39–1.55× |
| 16 | 1.81–1.87× | 1.56–2.19× |
| 24 | 1.76–1.94× | 1.51–2.23× |
| 32 | 0.97–1.02× | 0.97–1.02× |
| 63 | 1.30–1.45× | 1.19–1.51× |
| 230 | 1.00–1.01× | 1.00–1.01× |

## Draw integration

The second pass of `tests/replay/verify_mesh_draw.py` keeps the original
visibility and occlusion functions installed, records the device calls for
64 meshes, then repeats them with both registered enhanced filters. It
compares the full traces in each of 32 batches, covering 2,048 meshes.
Each pass also checks the faithful and enhanced draw implementations
against the original draw routine. Only the device calls and surrounding
services are recorded in this pass. The normal isolated draw test still
records calls to the filters as well.
