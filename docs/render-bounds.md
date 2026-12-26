# Renderer bounds visibility (P0169, P0182)

`00832a00` tests one object's bounds against six planes. This runs in the
visibility job `0083c0e0`, which calls `0083b8b0` at `0083c30f`. That function
passes the volume at view offset `0x3b0` and an object's bounds to the test
at `0083baba`. The six other direct calls in PS4 01.33 are `0083c066`,
`008ae062`, `008b3e1e`, `008b3fa6`, `008b4656` and `008b4691`. In particular
`008b3980` loops over records at a stride of `0x60` and stores one result
byte per entry. These are static caller observations. The live distribution
of rejections has not been measured.

## Arithmetic

The renderer projects the box extents onto each plane normal, caps that
distance at the sphere radius and rejects only when the result is strictly
less than the negative distance of the center to the plane. The enhanced
function transposes three pairs of planes into vectors with lanes
`0,2,4,4,1,3,5,5`. Duplicating the last pair keeps all loads within the six
planes. The center uses the original `(x+z)+(w+y)` grouping and the extents
use `z+(x+y)`. P0182 adds positive zero to the plane offset before
adding the Y term. This applies the same denormal handling as multiplying
by the center's pinned W value of 1, without a global load. A zero can
change sign, which cannot affect the final strict comparison. GCC 14
also avoids a stack spill of a 256-bit register in the `-O2` build.

## Verification

Run `python3 tests/replay/verify_render_bounds.py /path/to/ps4-0133.elf --bench`.
The probe checks the original, faithful and enhanced results and confirms
that the inputs are unchanged. Cases include contacts, one-ULP offsets,
both choices of cap, arbitrary float bit patterns, infinities, NaNs, signed
zeros and subnormals. It repeats each case with all four combinations of
flush-to-zero and denormals-are-zero. Changing the strict comparison to
inclusive in either implementation fails the seventh case. In case 181,
the box is exactly on a plane at the smallest normal distance. A negative
subnormal offset moves it one ULP outside unless flushed. Using W directly
fails this case with flush-to-zero on and denormals-are-zero off.

GCC 14 and Clang 19 each passed 100,000 cases per mode at `-O2` and
500,000 per mode at `-O3`, with contraction disabled. The P0169 source files
also cross-compiled for Windows x64. The visible result is checked. The
AVX2 path evaluates all planes and may set floating-point status flags
that the early return in the original avoided.

## Timings

Linux, AMD EPYC 9V74. Each sample times 100 sweeps of 512 bounds against
a cube. Execution order alternates across 101 samples. Each speedup is
the median paired ratio of original time to enhanced time. Mixed batches
contain approximately half visible objects and distribute rejections
across all six planes.

| Distribution | GCC -O2 | Clang -O2 | GCC -O3 | Clang -O3 |
|---|---:|---:|---:|---:|
| All visible | 3.64× | 3.48× | 3.31× | 3.45× |
| Rejected at plane 1 | 0.80× | 0.86× | 0.77× | 0.82× |
| Rejected at plane 6 | 3.58× | 3.56× | 3.28× | 4.30× |
| Mixed | 2.90× | 2.90× | 2.99× | 2.78× |

To isolate P0182, the same harness timed the enhanced implementation at
`91ea77b` in the original's slot. Over three runs the mixed speedup was
1.17–1.19× at `-O2` and 1.11–1.12× at `-O3` with GCC 14, and 1.04–1.06×
at `-O2` and 1.07–1.08× at `-O3` with Clang 19.

The first-plane-only workload slowed down. A prototype retaining a branch
after each pair of planes improved that case but reduced mixed speedup to
1.85–1.89× at `-O2`. These figures describe the individual function.
Frame time and gameplay FPS require a live profile.
