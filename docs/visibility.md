# Visibility

What is in view is found by Umbra, a library linked into the executable (`debug_umbra_occl_buf` is among the renderer's
strings), about 00f52000 to 00f66000 and 01220000 to 01224000. The visibility job (00838d50 -> 0083c0e0) asks it for the
objects a view sees. All names here are ours.

## The queries

- **00f530c0**, through portals and cells, with occlusion: 00f5f9f0 -> 00f5e470 (the walk), 00f5cfc0 (a tile's cells), 00f615f0
  (a portal drawn into a small coverage buffer), 00f60740 (update depth from that coverage). See
  [portal coverage](portal-coverage.md) for the mask merge, object rectangle tests and depth writer (P0197 and P0198),
  and [portal rasterization](portal-raster.md) for the projected edges and tile masks (P0205).
- **00f52c30** (`query_frustum`), every object of the scene against the camera's planes and its range of distances. Used
  for a view that needs no occlusion, and when the first one gives an error. 01220cc0 (`box_visible`) is its test of
  a box; a profile that follows frame pointers shows it under 0083c0e0, since it has no frame of its own.

The game gives no distance parameters, so the distances are from the camera, unscaled.

## Eight objects at a time (P0149)

The original's loop puts each object's box together float by float and calls 01220cc0 for it. The enhanced one
(`enhanced/external_libraries/umbra/frustum_query.cpp`) turns eight boxes around into one vector per coordinate and
tests them at once. Which corner of a box is the farthest along a plane is the same for every box, so it is looked up
once a query instead of selected once a box. The distance test is left to the objects that pass. AVX2 is on every
processor the game runs on.

The result is the original's to the bit, not only on the safe side of it: a distance is added up in the same order, (x + y) + (z + w), and a
NaN makes the least distance forget the planes before it in the same cases. `tests/replay/verify_frustum_query.py` runs the whole
query, 40,000 cases with 0 to 400 objects, up to 22 planes, planes that touch a box's corner, NaN and infinities; adding up in
another order, forgetting the NaN rule or an error in the last group fails it.

Measured outside the game, on a 2.8 GHz core, the least of many runs, made-up scenes with 6 planes:

| Objects | Original | Enhanced |
|---|---|---|
| 0 | 0.27 µs | 0.29 µs |
| 500 | 7.8 µs | 1.8 µs |
| 4,000 | 57.6 µs | 12.9 µs |

In a profile of the game the loop and its box test were 0.52 ms of the job's 1.4 ms a frame, so about 0.4 ms a frame should go. Not
measured in the running game.

## Left alone

- 01220cc0 by itself: with AVX2 a box took what it took before (12 ns). The gain is in the loop around it. Its
  faithful version runs in place of the original for 00f636c0, the query's other kind (flag 4).
- 00f5e470, 00f5cfc0, 00f5aed0, 01222c20, 01222990: lists, bit fields and hash slots, with the vectors in a few short loops
  in the middle (a box against the planes, two depth buffers' minimum), which can't be replaced on their own.

## Portal rasterization (P0205)

00f615f0 now evaluates two edges over four pixel columns per vector and packs their signs into
a 16-bit tile mask. An earlier estimate of about 0.2 ms per frame combined this rasterizer with
the depth writer 00f60740. The [isolated timings](portal-raster.md) measure the rasterizer alone.

## Distance limits for eight objects (P0155)

After the plane test, a complete group with three or more candidates now checks
all eight distance ranges at once. The loop transposes each half of the eight
32-byte ranges into X, Y, Z and a squared limit. A point on the near boundary
passes and a point on the far boundary fails. Ordered comparisons preserve the
original handling of NaNs. Skipped lanes mask the range fields and the camera point before arithmetic (P0172).
Regression tests cover a signaling NaN and a large point whose squared
distance from zero would overflow in disabled lanes. The output loop still emits set bits in order and
counts past capacity without writing there.

Sparse groups and short tails retain the single-object calculation. A scene
without per-object ranges keeps its one shared distance test. Testing cutoffs
from two to five candidates favored three as a compromise between sparse and
dense cases. Masked stores through an index table slowed sparse scenes and
were dropped.

From the repository root on Linux with AVX2, run the standalone comparison and
the separate original-image replay with these commands.

```sh
python3 tests/replay/bench_frustum.py fb576c2
python3 tests/replay/verify_frustum_query.py "$EBOOT"
```

The standalone test compares 40,000 randomized loops and every combination of
eight skip bits and output capacities zero through eight against the faithful
implementation. Replay compares 40,000 box tests and 40,000 queries against
the original. GCC 14 and Clang 19 both passed replay.

On an AMD EPYC 9V74 virtual host with GCC 14.2, the synthetic six-plane scene
has 4,096 boxes. The percentage is the probability that a box enters the plane
test. Each cell gives the median across three runs. Each run uses 51 paired
candidate/baseline CPU time ratios over 80 queries each, alternating
execution order, and takes the median. Baseline is P0149 at
`fb576c2`. Timing varies on the shared host.

| Entering plane test | With ranges | Without ranges |
|---|---:|---:|
| 10% | 1.016 | 1.007 |
| 50% | 0.822 | 1.030 |
| 100% | 0.644 | 0.996 |

Sparse and unrestricted runs varied from 0.955 to 1.134, including small
regressions. The improvement depends on how many objects have ranges and survive the plane
test. Frame time and the distribution of real queries remain unmeasured.

## Rejecting outside groups before the planes (P0170)

The camera setup at `00f579b0` writes a box at offsets 0x530 and 0x540.
Some cameras use the full float range. For cameras with tighter bounds,
the enhanced query intersects the eight camera-box results with the active
object mask before evaluating planes. When the intersection is empty, a
NaN in a later plane cannot bring a box back into view. With no planes,
the original bypasses both tests and the loop still does so. Skipping
plane arithmetic can change floating-point status flags.

The standalone test now checks all 256 skip masks with each of eight
boxes touching each of six faces while the other seven sit beyond the face.
The 12,288 new cases passed under AddressSanitizer and UBSan. The randomized
replay now draws camera parameters in a fixed order across compilers.
With five million box tests and five million complete queries per compiler,
GCC 14 and Clang 19 both matched the original, including 12,089,597 returned
objects per compiler.

### Whole query measurements

```sh
python3 tests/replay/bench_frustum_camera.py "$EBOOT" fb576c2
python3 tests/replay/bench_frustum_camera.py "$EBOOT" a60fbec
```

These measurements use the original camera setup, query bookkeeping and output
handling. Each of 51 synthetic views includes 4,096 objects and runs 80 times
per implementation in alternating order. Before timing, both revisions must
return the same ordered list as the original. Layout 0 distributes objects
within 100 units of the origin on each axis. Layout 1 moves alternate
clusters of 32 objects by 1,000 units in X. Layout 2 moves all objects.
The separate loop benchmark also tests interleaved individual boxes (layout 3).

The table shows candidate CPU time divided by baseline CPU time on an AMD EPYC
9V74 VM at `-O3 -ffp-contract=off`. Each entry spans the medians for perspective
and orthographic views, with and without ranges, on GCC 14 and Clang 19.
Each combination takes the median of three runs of paired medians.
A value below one is faster.

| Baseline | Near origin | Half displaced | All displaced |
|---|---:|---:|---:|
| Before this branch (`fb576c2`) | 0.903–1.019 | 0.658–0.767 | 0.385–0.425 |
| Before early rejection (`a60fbec`) | 0.925–1.014 | 0.639–0.776 | 0.351–0.421 |

The all-near workload can be slightly slower. The proportion and clustering
of objects outside the camera bounds in gameplay remain unknown. These are
whole-query measurements, not frame times.
