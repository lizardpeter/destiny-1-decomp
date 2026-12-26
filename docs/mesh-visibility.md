# Mesh visibility and occlusion flags (P0161)

Two helpers run before the instance selection in [mesh draw](mesh-draw.md). Each state entry
occupies four bytes. The first two select a byte in a table and the third selects bits in that byte.
A miss means none of the selected bits are set. Both helpers mask the previous instance flag first.

- `00844d00` sets bit 7 on a miss. Mesh draw supplies `0xffffff7f`, so a hit clears the old bit.
  The other caller, `00844f90`, passes `0xffffffff` to preserve old flags.
- `00844e40` raises the masked flag to at least 8 on a miss. Mesh draw calls this helper when
  occlusion data is present on pass 0 or 12.

The enhanced loop loads individual table bytes, tests the masks in eight lanes and packs four
groups into 32 flags. The final group loads the state one byte earlier and shifts away the previous
entry's padding. This avoids reading the unused fourth byte of the last entry. Fewer than 32 flags
at the end use scalar operations. If the output could overlap the state or the table, the faithful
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
| 8 | 0.98–1.03× | 0.88–1.20× |
| 32 | 2.30–2.58× | 2.61–2.72× |
| 64 | 2.61–2.84× | 2.97–3.04× |
| 230 | 2.68–3.02× | 3.09–3.40× |
| 2,048 | 2.58–3.39× | 2.87–3.79× |

At 230 flags, explicit byte loads were 1.05–1.52× faster than a prototype that used
32-bit AVX2 gathers ending at the selected byte and handled low indices separately.
The smaller scalar-only cases can slow down by a few nanoseconds.

## Draw integration

The second pass of `tests/replay/verify_mesh_draw.py` keeps the original
visibility and occlusion functions installed, records the device calls for
64 meshes, then repeats them with both registered enhanced filters. It
compares the full traces in each of 32 batches, covering 2,048 meshes.
Each pass also checks the faithful and enhanced draw implementations
against the original draw routine. Only the device calls and surrounding
services are recorded in this pass. The normal isolated draw test still
records calls to the filters as well.
