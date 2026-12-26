# Animation track sampling

The dispatchers at `004bea00` and `004bea40` read a format byte from a clip.
The first, called at `004c07ba` and `004c0bfb`, takes three inclusive ranges
of source indices, each with a byte map to destination bones. The second,
called at `004bf7a9`, takes three counted lists of destination/source byte pairs.
Both write scales, then rotations, then positions to 32-byte transforms.
Names and source paths are proposals.

| Format | Range entry | List entry | Rotation helper | Position helper |
| --- | --- | --- | --- | --- |
| 0, float | 001ccb50 | 001ccdc0 | inline | inline |
| 2, per-component coefficients | 001cc370 | 001cc550 | 001cbeb0 | 001cc100 |
| 3, clip-wide coefficients | 001cb6d0 | 001cb870 | 001cb270 | 001cb450 |

Format 1 dispatches to `001ca0e0` and `001ca210` and remains separate.
The helpers for format 2 also have direct callers at `001c78a2` and `001c78b2`.

## Key layout and arithmetic

Format 0 stores scalars and two four-float arrays separately. The packed
formats put unsigned 16-bit words in one array. For S scales and R rotations,
the starting component of rotation i is S + 4i. Position j starts at
S + 4R + 3j. Multiply the starting component by the clip stride and add
the frame index times the track width to address the key.

Format 2 reads spans and minima from parallel float arrays. Format 3 holds
a single scale span and minimum and three position spans and minima directly
in the header. These values decode as `minimum + (span * word) / 65535`.
Format 3 rotations use `(word + word) / 65535 + (-1)`. All divisions retain
the original rounding. The relative offsets point to 16-byte array headers.

The two supplied weights are independent vectors. Scales combine both
weighted keys. Positions use a weighted difference added to the first key.
Rotation interpolation flips the second endpoint on a negative dot product
by subtracting from zero. It normalizes the result using the reciprocal
square root estimate, one refinement and a fallback to the estimate for
unordered refinements. Positive infinite reciprocals clear the result.
The packed formats multiply the difference by the weight in the reverse
operand order from format 0. This can select a different NaN payload.

## Native overrides

P0199 processes two float rotations per YMM register. P0200 and P0204
extend this to format 2 and 3 by widening eight words and dividing eight
components together. For position tracks, the two halves hold two frames
of the same track. Loads touch exactly three words per frame. Coefficient
loads mask off the fourth element. The scatter keeps input order, so the
last write wins even when two adjacent tracks target one bone. An odd
rotation duplicates its own input in the high half and stores only once.

As in the executable's callers, the pose buffer is separate from the
read-only clip, frame descriptor and maps. The scale and position stores
use the normal W and XYZ masks. With different startup masks the overrides
call their faithful C++ counterparts to retain bitwise merging.

## Replay and measurements

Run `python3 tests/replay/verify_track_sample.py EBOOT --bench`.
The default differential check compares the entire output with sentinels
for 20,000 cases and 1,000 alternate-mask cases per entry. It exercises empty
and odd maps, duplicate destinations, nonuniform weights, repeated frames,
unaligned coefficient groups, arbitrary float bits, signed zeros, denormals,
infinities and distinct NaN payloads. Both position helpers also read the
last three words before a protected page. Format 2 coefficient arrays
independently end at guard pages.

The benchmark runs the executable's format switches with their original
leaves, then redirects the leaf entries in the isolated replay image.
It verifies all outputs and restores the original bytes. Eleven samples
alternate order. The following are medians of paired original-to-AVX2
thread CPU time ratios with all three channels present, Clang 19.1.7
at `-O2 -ffp-contract=off` on an AMD EPYC 9V74. Indexed lists permute the
source tracks. Ranges use identity maps.

| Tracks per channel | Float ranges | Float lists | Format 2 ranges | Format 2 lists | Format 3 ranges | Format 3 lists |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 0.90× | 1.00× | 1.48× | 1.61× | 1.47× | 1.90× |
| 40 | 1.50× | 1.52× | 3.60× | 3.34× | 3.76× | 4.94× |
| 108 | 1.52× | 1.52× | 3.69× | 3.83× | 3.89× | 4.27× |

A single float rotation in the range dispatcher slowed from 13.0 to
17.2 ns with the redirect and mask checks. The shared machine introduces
timing variance. These synthetic jobs do not establish the frequency of
each format, the distribution of track counts or a gameplay FPS change.

Deliberate mutations were rejected. Reusing the first float frame failed
at `001ccb50` case 1. Changing the packed divisor to 65534 failed at
`001cbeb0` case 0 in the override and `001cc370` case 3 in the faithful
path. Changing the fixed quaternion offset to +1 failed at `001cb270`
case 0.

Clang 19 and GCC 14 matched at `-O2`. Both also matched at `-O3` with
100,000 cases per entry in each of gradual, DAZ, FTZ and combined modes.
GCC's undefined-behavior sanitizer passed the same stress count with
gradual underflow. To repeat one mode, run
`python3 tests/replay/run_geometry.py EBOOT --only track_sample --stress --cxx clang++ --o3 --denormals both`.
