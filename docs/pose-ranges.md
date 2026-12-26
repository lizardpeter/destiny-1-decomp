# Mapping a complete animation pose

In PS4 01.33 the two callback records at `01919c50` and `01919c68` point to
`0031a410` and `0031aca0`. They belong to the same table as the individual
[world](world-bones.md) and [local](bone-remap.md) range providers. The
names are proposals. The records establish that the engine registers both
callbacks. The frequency with which gameplay selects them is unknown.

Both callbacks read a signed range count at component offset 0x78 and
a relative array at 0x70. They copy four-byte descriptors before mapping
bones. Each descriptor supplies a starting bone and count. The list ID
and flags have no effect here. The original frame has room for five
descriptors between the first entry and its stack guard. Tests cover
negative and zero counts and up to five entries. Longer lists are outside
the tested contract. The reconstruction uses blocks of at most five.

* `0031a410` writes the skeleton's count from +0x88 to output +0xd80,
  immediately after the 108 transforms. It maps bones with the component
  or object root selected by bit 3. Empty lists still write the count.
* `0031aca0` calls the existing auxiliary initializer at `001d3770`, even
  for empty lists. The output transforms are local to the component.
  That initializer still runs in the executable.

P0189 merges adjacent descriptors when their combined count fits in one
byte. This lets AVX2 pair the last bone of an odd range with the first
bone of the next one. Gaps, overlaps and reversed ranges retain their
order. Both kernels expect the component's maps and reference poses to
be separate from the output.

## Verification and timing

Run `python3 tests/replay/verify_pose_ranges.py EBOOT --bench`.
The probe compares both implementations with the executable over the
entire guarded output and auxiliary record. The normal run checks 20,000
poses per callback plus 500 with the fourth-lane mask cleared. GCC 14 and
Clang 19 each matched 100,000 poses per callback per denormal mode at
`-O3` (gradual, DAZ, FTZ and both). Removing the local output offset
failed zero-mask sample 1. Zeroing the skeleton count failed sample 0.

Each cell below is the median paired speedup over the executable, Clang
19.1.7 / GCC 14.2, on an AMD EPYC 9V74 Linux VM at `-O2 -ffp-contract=off`.
The probe alternates call order over 51 samples of 200 warm calls. Each
call includes all three ranges (11/11/18 or 28/28/52), the count or
auxiliary write and all mapping. Sparse maps adjust every fifth bone.
Mixed maps choose among a default, matching and indexed source.

| Callback | Bones | Direct | Sparse | Adjusted | Mixed |
|---|---:|---:|---:|---:|---:|
| Local | 40 | 1.91× / 1.74× | 2.27× / 1.80× | 2.32× / 2.33× | 2.25× / 2.08× |
| Local | 108 | 1.98× / 2.08× | 2.35× / 1.73× | 2.44× / 2.52× | 2.35× / 2.28× |
| World | 40 | 1.83× / 1.66× | 1.50× / 1.84× | 1.52× / 2.18× | 1.40× / 1.93× |
| World | 108 | 1.95× / 1.82× | 1.69× / 2.80× | 1.52× / 3.03× | 1.44× / 2.06× |

A direct eight-bone local pose was close to even on Clang (1.05×).
These are CPU measurements on synthetic poses. Frame time is unmeasured.
