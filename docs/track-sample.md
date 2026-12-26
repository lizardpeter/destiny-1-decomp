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
| 1, dense and cubic | 001ca0e0 | 001ca210 | 001c9aa0 | 001c9c90 |
| 2, per-component coefficients | 001cc370 | 001cc550 | 001cbeb0 | 001cc100 |
| 3, clip-wide coefficients | 001cb6d0 | 001cb870 | 001cb270 | 001cb450 |

Format 1 uses a scale helper at `001c9e60`. Its three channel helpers also
have direct callers at `001c6227`, `001c6237` and `001c6247`.
The helpers for format 2 also have direct callers at `001c78a2` and `001c78b2`.

## Key layout and arithmetic

Format 0 stores scalars and two four-float arrays separately. Formats 2
and 3 put unsigned 16-bit words in one array. For S scales and R rotations,
the starting component of rotation i is S + 4i. Position j starts at
S + 4R + 3j. Multiply the starting component by the clip stride and add
the frame index times the track width to address the key.

Format 2 reads spans and minima from parallel float arrays. Format 3 holds
a single scale span and minimum and three position spans and minima directly
in the header. These values decode as `minimum + (span * word) / 65535`.
Format 3 rotations use `(word + word) / 65535 + (-1)`. All divisions retain
the original rounding. The relative offsets point to 16-byte array headers.

For dense tracks the two supplied weights are independent vectors. Scales combine both
weighted keys. Positions use a weighted difference added to the first key.
Rotation interpolation flips the second endpoint on a negative dot product
by subtracting from zero. It normalizes the result using the reciprocal
square root estimate, one refinement and a fallback to the estimate for
unordered refinements. Positive infinite reciprocals clear the result.
The packed formats multiply the difference by the weight in the reverse
operand order from format 0. This can select a different NaN payload.

## Format 1

Each source has a signed 16-bit reference. A negative reference selects
a dense run and a positive one selects a curve header. Its magnitude minus
one gives a word index into the appropriate array. Both paths use signed
keys scaled by the float reciprocal of 32767. Scales and positions then
apply a span and offset. Positions use one coefficient pair per triple.
Rotations store W, X and Y. The low bit of X gives the sign of Z. Clear it
before converting X, then reconstruct the magnitude as
`sqrt(max(0, ((1 - w*w) - x*x) - y*y))`.

Dense format-1 scales interpolate with the X lane of the supplied weights,
then broadcast the result. Cubic tracks ignore those weights. Each header
contains two byte offsets and a segment count followed by the packed keys.
The search at `001ca960` selects the first cumulative duration covering the
second frame, including equality. It derives the local parameter from the
fractional frame at descriptor offset zero. For each component the high
and low nibbles of one byte bias the two endpoint slopes. With
`x = (nibble - 7) / 7`, the bias is `(x * 0.3) * abs(x)`. Both slopes start
with the difference between endpoints. The cubic basis and summation
order follow `001ca4f0`. A cubic rotation normalizes the interpolated
components directly, without the dense path's sign flip.

For exhausted tables the segment finder writes index -1 and a zero
fraction. It leaves both outputs untouched for a nonpositive count or
negative second frame. The original evaluators at `01010430`, `01010810`
and `01010a50` return false without writing a result. Their callers ignore
the return and read undefined stack contents (B0362).
Both faithful and enhanced C++ leave the destination untouched on failure. Replay
checks the original evaluator outputs against sentinel bytes for each
failure, then verifies the native skip and a valid adjacent track. It
does not compare undefined stack bytes from the original callers.
Channel equivalence covers valid clips and sample times. The search itself
is replayed on both success and failure.

## Native overrides

P0199 processes two float rotations per YMM register. P0200 and P0204
extend this to format 2 and 3 by widening eight words and dividing eight
components together. For position tracks, the two halves hold two frames
of the same track. Loads touch exactly three words per frame. Coefficient
loads mask off the fourth element. The scatter keeps input order, so the
last write wins even when two adjacent tracks target one bone. An odd
rotation duplicates its own input in the high half and stores only once.

P0206 pairs format-1 tracks across the two halves of a YMM register.
It widens signed words, recovers quaternion signs and unpacks the tangent
nibbles in parallel. A mixed pair evaluates both interpolation rules
and selects the correct half for each track. Only the cubic track supplies
tangent bytes.

P0207 handles a single float rotation in 128 bits. When the three maps
also target the same single bone, it merges the scale and position in one
row store. The original caller at `004bf7a9` passes the same one-entry list
three times. Replay also covers separate maps, separate source indices
and different destination bones.

As in the executable's callers, the pose buffer is separate from the
read-only clip, frame descriptor and maps. The scale and position stores
use the normal W and XYZ masks. With different startup masks the batch
overrides call their faithful C++ counterparts. The singleton path
applies both original bitwise masks directly.

## Replay and measurements

Run `python3 tests/replay/verify_track_sample.py EBOOT --bench`.
The default differential check compares the entire output with sentinels
for 20,000 cases and 1,000 alternate-mask cases per entry. It exercises empty
and odd maps, duplicate destinations, nonuniform weights, repeated frames,
unaligned coefficient groups, arbitrary float bits, signed zeros, denormals,
infinities and distinct NaN payloads. The format 2 and 3 helpers read the
last three words before a protected page. Format 2 coefficient arrays
independently end at guard pages. Format 1 also checks the exact ends
of the signed words, duration bytes and tangent bytes on protected pages.

The benchmark runs the executable's format switches with their original
leaves, then redirects the leaf entries in the isolated replay image.
It verifies all outputs and restores the original bytes. Eleven samples
alternate order. The following are medians of paired original-to-AVX2
thread CPU time ratios with all three channels present, Clang 19.1.7
at `-O2 -ffp-contract=off` on an AMD EPYC 9V74 pinned to one logical CPU. Indexed lists permute the
source tracks. Ranges use identity maps.

| Tracks per channel | Float ranges | Float lists | Format 2 ranges | Format 2 lists | Format 3 ranges | Format 3 lists |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 1.08× | 1.16× | 1.49× | 1.57× | 1.19× | 1.56× |
| 40 | 2.03× | 1.55× | 3.81× | 3.34× | 3.64× | 3.70× |
| 108 | 1.50× | 1.53× | 3.80× | 3.35× | 4.61× | 4.25× |

| Format 1 tracks per channel | Dense ranges | Dense lists | Mixed ranges | Mixed lists | Cubic ranges | Cubic lists |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 1.34× | 1.33× | 1.50× | 1.46× | 2.10× | 2.05× |
| 40 | 1.95× | 2.28× | 2.61× | 2.43× | 3.25× | 3.25× |
| 108 | 1.95× | 2.04× | 2.62× | 1.79× | 3.24× | 3.23× |

In a separate 21-sample rotation of the executable, the previous override
at `d07c80e` and P0207, single-bone float ranges with all channels took
21.99, 23.71 and 19.65 ns respectively. Rotation alone took 12.84, 16.61
and 13.60 ns. That last path still trails the original with the replay
redirect included. At 108 tracks the all-channel ratio between the previous
and new float overrides was 0.985× for ranges and 0.992× for lists.
The shared machine introduces timing variance. These synthetic jobs do
not establish the frequency of each format, the distribution of track
counts or a gameplay FPS change.

Deliberate mutations were rejected. Shifting tangent bytes by three bits
instead of four failed at `001c9aa0`. Changing the neutral nibble code
failed at `001ca0e0`. Inverting the segment search return also failed.
Reusing the first float frame failed
at `001ccb50` case 1. Changing the packed divisor to 65534 failed at
`001cbeb0` case 0 in the override and `001cc370` case 3 in the faithful
path. Changing the fixed quaternion offset to +1 failed at `001cb270`
case 0.

Clang 19 and GCC 14 matched at `-O2`. Both also matched at `-O3` with
100,000 cases per entry in each of gradual, DAZ, FTZ and combined modes.
GCC's undefined-behavior sanitizer passed the same stress count with
gradual underflow. To repeat one mode, run
`python3 tests/replay/run_geometry.py EBOOT --only track_sample --stress --cxx clang++ --o3 --denormals both`.
