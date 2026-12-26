# Umbra portal coverage (P0197 and P0198)

The [visibility](visibility.md) walk at 00f5e470 can draw a portal at
00f5f4f6 or merge an existing coverage mask at 00f5f507. Both return whether
the destination gained any pixels. This change covers the merge and the
depth and coverage operations below. [Portal rasterization](portal-raster.md)
covers 00f615f0 (P0205). The walk still runs from the image.

## Mask and depth layout

An 8 × 4 coverage block uses one 32-bit word. Its low 16 bits describe the
left 4 × 4 pixels, in row order, and its high bits describe the right four
columns. The mask stores a cropped rectangle in these blocks. Depth uses
a fixed row of sixteen 4 × 4 tiles, each with sixteen floats. The tile row
stride is 0x400 bytes. A cropped mask moves the start of the bit array,
while the depth index stays relative to the whole screen.

- **00f602c0** merges rows in forward order and accumulates newly set bits.
  P0197 joins equal-stride rows into one span. It uses AVX2 for eight words
  at a time and narrower operations on short rows. A repeated word on a
  partial tail is harmless because OR is idempotent. Intersecting spans
  retain the original forward loop, where an earlier write can become a
  later input.
- **00f60370** checks a nonempty clipped rectangle at 00f5dd5f. Left,
  right, top and bottom masks come from 01606db0, 01606dd0, 016b6db0 and
  016b6dc0. Both masks apply on a single row or column. For five to eight
  words P0198 combines the first and last four in a single vector. Any
  overlap is confined to interior words.
- **00f604d0** checks the same rectangle with depth at 00f5d525. It uses
  masks at 016b6dd0 through 016b6e00 and ordered `threshold <= depth`
  comparisons. Two AVX comparisons and two sign masks give the 16 bits
  for each tile. Every tile in the row is compared before returning a
  hit, including tiles with no coverage. This preserves floating-point
  exception flags.
- **00f60740** updates the depth grid from 00f5def0, and at 00f5f7b5 with
  depth 1. The running maximum is at grid +0x10. Its quiet comparison
  retains the old value on ties. The writer groups four consecutive
  coverage words, even across rows. Empty groups skip all writes. Full
  groups either overwrite at or above the previous maximum or compute
  `MAXPS(new, old)`. Mixed groups and all tails of one to three words
  compute `MAXPS(old, covered ? new : +0)`. The operand order matters
  for NaNs and signed zero. P0198 expands eight bits per vector and can
  skip eight depth tiles at once when groups fit in a row.

## Replay

Run from the repository root with the pinned PS4 01.33 image.

```sh
python3 tests/replay/verify_portal_coverage.py /path/to/eboot.bin --bench
python3 tests/replay/run_geometry.py /path/to/eboot.bin --only portal_coverage --stress --o3 --cxx clang++ --denormals both
```

The default probe compares 30,000 merges, 30,000 pairs of rectangle tests
and 30,000 depth updates with the original. It checks complete destination
buffers, the grid maximum, floating-point status and all 4,096 single
pixels at equality, below threshold and beside the selected pixel.
Additional chains end the allocations at inaccessible pages for all 128
block sizes. Only the original writer needs a padded mask for its
lookahead load. The mapped walk also runs 512 exits per implementation
with its final coverage slot populated, checking every pixel after
00f5f7b5. This exercises the end of the walk, without traversing a scene.

Deliberate changes to merge OR, the right edge mask, threshold equality
and depth bit order each failed replay. Checking MXCSR also caught a quiet
NaN setting the invalid flag with a compiler-generated signaling compare.
The grid maximum now uses the original UCOMISS comparison explicitly.

## Timings

Linux, AMD EPYC 9V74, Clang 19.1.7 at `-O2 -ffp-contract=off`. Times
are median nanoseconds per call from 51 rounds of 16 batches of 256
synthetic inputs, rotating the three implementations. Speedup is the
median paired original-to-enhanced ratio. Destination reset is outside
the merge timer. Mixed queries use sparse masks and varying rectangles,
with 58 hits per batch. The write tests reuse a grid with maximum 1
and input depth 0.5.

| Workload | Original | Faithful | Enhanced | Speedup |
|---|---:|---:|---:|---:|
| Merge 8 × 16 words | 140.29 | 85.50 | 24.73 | 5.64× |
| Merge 4 × 14 into wider rows | 75.32 | 78.01 | 34.30 | 2.21× |
| Merge varying crops | 23.56 | 27.81 | 16.10 | 1.46× |
| Coverage, full screen miss | 96.28 | 153.83 | 36.83 | 2.60× |
| Coverage, first row hit | 18.80 | 18.84 | 10.75 | 1.75× |
| Coverage, mixed | 18.80 | 27.91 | 16.67 | 1.12× |
| Depth test, full screen miss | 896.69 | 1290.19 | 369.94 | 2.40× |
| Depth test, first row hit | 62.26 | 87.64 | 33.58 | 1.84× |
| Depth test, mixed | 82.68 | 103.85 | 44.91 | 1.83× |
| Depth update, mixed | 922.34 | 1540.18 | 438.14 | 2.16× |
| Depth update, full | 373.45 | 661.52 | 224.50 | 1.66× |
| Depth update, empty | 152.82 | 67.90 | 67.23 | 2.29× |
| Depth update, varying crops | 88.72 | 143.58 | 61.11 | 1.44× |

Frame times and the distribution of these workloads in gameplay remain
unmeasured.
