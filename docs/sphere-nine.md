# Renderer bounding spheres (P0171)

The two direct calls to `000a5eb0` in PS4 01.33 use fixed counts.
At `00863586`, the renderer calls `007c5060` for the center and eight
corners of a cube at `018dcb90`. It transforms the nine points, divides
by W and calls the sphere fitter at `0086363c`. The call at `0086c008`
submits one point. These call sites establish input shapes. Their frequency
during gameplay remains unknown.

## Search and expansion

The nine-point path transposes points 1 through 8 into XYZ vectors and
computes a row of squared distances for each starting point from 0 through
7. Masking columns at or below the diagonal leaves 36 valid pairs. The
maximum reduction drops unordered candidates. Searching the rows again
for the first equal lane preserves the original strict comparison and
first-pair tie rule. The initial best distance still comes from the image.

The expansion loop checks each point in order and skips square root and
division when the point is inside or the comparison is unordered. It stores
the initial sphere and each expanded result immediately because the output
can alias a point. Floating-point status flags may differ due to masked
lanes and skipped operations. The one-point path applies the original
mask. Other counts, including negatives, go to the faithful function.

## Replay

Run `python3 tests/replay/verify_sphere_nine.py /path/to/ps4-0133.elf --bench`.
The probe compares all bytes in each cloud, including guard vectors, after
running the executable, faithful and enhanced functions. It rotates the
output across all nine input slots and a separate vector. Inputs include
transformed boxes, perspective division, ties, coincident points, arbitrary
float bits, infinities, signed zeros and NaNs. A subset checks counts
from -1 to 8.

The first table set uses the untouched image with no static constructors.
The second supplies a synthetic W mask, initial best of -1 and factor of
0.5. The third varies the factors and padding by lane. GCC 14 and Clang
19 each passed 30,000 cases per set at `-O2` and 300,000 per set at
`-O3`, with contraction disabled. The existing sphere fitting replay also
matched on 39,016 calls per compiler. Both source files cross-compiled
for Windows x64.

Case 1 targets an existing GCC faithful mismatch. With the original
zero mask and two NaN W lanes, the executable gives W bits `7fc12345`
but the prior source gave `ffc12345`. The compiler could swap the
operands of a commutative add. The shared ordered helper now preserves
the first source of VADDPS for the midpoint at `000a6208` and `000a6109`
and the expanded center at `000a62c9`. Restoring the old code or forcing
the enhanced search to take point zero as the second endpoint fails case 1.

## Local timings

On Linux with an AMD EPYC 9V74, the benchmark alternated the original and
enhanced functions across 51 paired samples of 20 warm passes over 128
clouds using the second table set. Each entry is the median of the paired
original-to-enhanced time ratios. Both builds used `-O2`.

| Input | GCC 14 | Clang 19 |
|---|---:|---:|
| Transformed box | 5.22× | 5.65× |
| Perspective division | 3.58× | 3.79× |
| Unit cube | 4.74× | 4.93× |
| Coincident | 4.78× | 5.88× |
| Random finite | 3.31× | 3.47× |
| One point | 1.35× | 1.38× |

These ratios describe an isolated function on synthetic inputs. Measuring
FPS or total renderer time requires a live profile.
