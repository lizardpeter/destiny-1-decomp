# Portal rasterization (P0205)

The [Umbra walk](visibility.md) calls 00f615f0 at 00f5f4f6. It supplies the
destination, a clipped pixel rectangle, four projected corners, three
vectors of direction coefficients and the incoming [coverage](portal-coverage.md).
For each visited tile the rasterizer intersects the portal with incoming
coverage, ORs those bits into the destination and returns whether any bit
changed. The walk tests the result at 00f5f50c.

## Projection and traversal

00f626a0 initializes seven vectors at 0294e4c0. The projection uses a scale
of 1/32 and an offset of −31.5 pixels. The other vectors supply the tile
and group sizes, a −0.5 bias, the epsilon from libc's `_Flt` at +0x20 and
the column offsets 0 through 3.

The corners are stored as four x, four y and four w coordinates followed
by a displacement. For each positive direction dot product, the displacement
is added to both ends of that edge. The cross product of each successive
pair gives its equation. The rasterizer subtracts half the sum of the
absolute x and y increments, with the sum floored at epsilon. A pixel is
inside when all four results have their sign bit set.

The clipped rectangle is rounded out to 4 × 4 tiles. The thresholds at
00f61726 and 00f61adc select three paths.

| Tile rectangle | Work |
|---|---|
| Up to 10 tiles, or one row or column | Evaluate all 16 pixels of every tile. |
| 11 to 40 tiles, both dimensions greater than one | Test the low and high bounds of each edge over the tile. Evaluate pixels only for partial tiles with incoming bits. |
| Over 40 tiles | Test 16 × 16 pixel groups first, then visit the clipped tiles of partial groups. Fully accepted groups merge complete 32-bit words, even at an odd tile boundary. |

The original advances by repeated additions. For a partial group the
initial clipped tile offset is added to that group's origin. Stepping
from the preceding group or multiplying a pixel increment by the row
number can change signs. The classified paths also evaluate the next
row's bounds before checking for completion. The last evaluation can
still set the floating-point overflow flag. At the right edge the walk
advances vertically only. An extra horizontal step can overflow on large
finite projections. Source reads in those paths
precede the previous tile's store. The enhanced implementation retains
the faithful loop for overlapping classified masks.

## AVX2 implementation

For each partial tile one vector evaluates edges 0 and 1 over four
columns, another evaluates 2 and 3. Each row intersects those vectors.
Signed saturation from 32 to 16 to 8 bits preserves each sign. One
byte movemask gives two 16-bit planes, whose intersection is the tile.
A separate eight-lane addition computes the low and high bounds together.
The single-tile case writes one half-word directly. Fully covered groups
merge one or two words per row.

Two NaNs with opposite signs exposed a compiler issue. Swapping operands
of an addition or multiplication can change which sign reaches coverage.
Clang 19's assembler also exchanged operands to shorten some AVX encodings
when one register was numbered 8 or higher. The affected operations fix
the operand order and specify the three-byte VEX encoding. Arithmetic
remains uncontracted.

## Verification

```sh
python3 tests/replay/verify_portal_raster.py /path/to/eboot.bin --bench
python3 tests/replay/run_geometry.py /path/to/eboot.bin --only portal_raster --stress --o3 --cxx clang++ --denormals both
```

The probe compares the entire initialized block and both adjacent guards
for 256 imported limit tables. It then runs the original initializer
with the normal epsilon. The default 30,000 cases compare return values,
complete word buffers, coverage headers and MXCSR. Cases include partial
and fully accepted groups, clipped rectangles, displacements, shifted
aliases, sparse masks, signed zeros, infinities, denormals and NaNs.
The 100,000-case stress run passed with GCC 14 and Clang 19 at `-O3`
under gradual, DAZ, FTZ and combined modes. Separate million-case runs
with both compilers also matched the original, including 337,165 changed
masks in each run.

Two independent checks exercise the layout. All 256 tile sizes run
against both ends of guarded allocations with a known full-screen mask.
Each of the 4,096 pixels is also rasterized as a one-pixel portal through
all three paths and checked through the original depth writer and both
original rectangle queries. Deliberate changes to the initialization
table, whole-word rounding, sign packing and edge intersection all failed
replay.

## Isolated timings

Linux on an AMD EPYC 9V74 with Clang 19.1.7 at `-O2 -ffp-contract=off`.
Each round rotates the three implementations and times 12 batches of 128
calls. Each batch starts with cleared destinations, outside the timer.
Times are median ns per call over 41 rounds. Ratios are medians of paired
original and enhanced times. Dimensions count 4 × 4 tiles.

| Input | Original | Faithful | Enhanced | Speedup |
|---|---:|---:|---:|---:|
| 1 × 1 | 14.78 | 15.99 | 13.93 | 1.06× |
| 16 × 1 | 72.28 | 96.74 | 51.98 | 1.39× |
| 5 × 2 | 51.58 | 106.69 | 37.71 | 1.36× |
| 4 × 5 | 104.48 | 156.75 | 99.42 | 1.04× |
| 4 × 5 sparse | 90.88 | 149.12 | 94.01 | 0.96× |
| 7 × 6 | 208.56 | 242.51 | 139.10 | 1.51× |
| 16 × 16 accepted | 339.23 | 439.09 | 301.05 | 1.13× |
| 16 × 16 rejected | 119.51 | 73.87 | 61.75 | 1.94× |
| 16 × 16 partial | 1075.10 | 1351.65 | 647.19 | 1.66× |
| Varying projections and bounds | 132.73 | 170.15 | 97.85 | 1.35× |

The mixed batch changed 48 of 128 masks. The small sparse case was
slightly slower in this run. Its paired ratio varied from 0.96× to
1.11× across two measurements on the shared host. Gameplay frequencies and the
effect on frame times remain unmeasured. The enclosing cell traversal
and walk still run from the original image.

## Combined raster, depth and visibility test

The same replay command also builds 64 deterministic passes. Each
rasterizes four projected rectangles against full or random source
masks, applies changed masks to a shared depth grid and classifies
32 boxes. It compares the four change flags, all coverage words,
every depth sample, the maximum depth and all visibility results.
The three paths agreed on 298 visible boxes out of 2,048.

`--bench` times 41 rounds, rotating which path runs first. Each round
repeats all 64 passes four times. The middle configuration holds the
earlier depth writer and box classifier fixed while running the
original rasterizer. The last column isolates the change in P0205.
Times are median thread CPU nanoseconds per pass on the same Linux
host at `-O3 -ffp-contract=off`. Speedups are paired medians.

| Compiler | Original | Prior enhanced | With P0205 | Relative to original | Relative to prior enhanced |
|---|---:|---:|---:|---:|---:|
| Clang 19 | 4,668 | 3,443 | 2,951 | 1.54× | 1.17× |
| GCC 14 | 4,460 | 3,402 | 3,123 | 1.41× | 1.14× |

The fixture supplies its own projected rectangles, camera and boxes.
It excludes the cell traversal, GPU rendering and presentation.
