# Projected box occlusion (P0201–P0203)

Four call sites in [visibility record filtering](visibility-records.md) reach
`00f52740` with flags zero. The filter asks whether **any** pixel of the
projected box passes. When a caller also sets bit 0, the same entry can
return 3 for a box fully inside the planes that passes at its far depth.
The ordinary positive result is 1. Rejection returns 0.

| Address | Operation | Enhanced implementation |
|---|---|---|
| `00f52740` | Align storage and protect the caller's floating-point controls | Call both tests directly as needed. Avoid MXCSR writes when exceptions are already masked. |
| `00f543c0` | Test the near corner, accepting an inactive buffer or a near-plane crossing | Project the eight corners on two faces in parallel. |
| `00f54670` | Check plane containment, then the far corner | Share the projection and use the full-rectangle test. |
| `00f587b0` | Check containment against the camera's plane order or a supplied list | Compute four dots with paired AVX2 multiplies and horizontal sums. Preserve the original minimum order. |
| `01220eb0` | Find a sample at least as deep as the threshold | Compare eight samples at once and test the covered bits. |
| `012210e0` | Reject if any sample is below the threshold | Use the opposite comparison, preserving unordered results. |

## Representation and edge cases

The camera occupies the first 0x590 bytes. Its expansion at +0x4c0
applies to both corners. The projection uses the columns at +0x40, an
approximate reciprocal with zero W replaced by one, and a 32-pixel
scale. The upper edge uses the image's floating-point epsilon before
truncation. The screen bounds at +0x570 constrain the rectangle.

The active field at +0x590 gates a 64×64 grid at +0x5a0. The
[portal writer](portal-coverage.md) and the scans share the 4×4 tile
layout. Each tile has 16 floats in row order. The two AVX2 comparisons
produce a 16-bit mask. Only the edge tiles need column masks. Both scans
reject empty clipped rectangles. An unordered sample satisfies neither
ordered comparison, so it cannot witness a hit or a failure.

The executable checks for a decision **before** the final tile of each
row, then carries that tile's result into the next check. Checking after
the entire row produced identical booleans but changed floating-point
status for some exceptional samples. Replay compares the MXCSR bits too.
Even rows excluded by an edge mask are compared in the original.

## Replay

Run from the repository root on Linux with the pinned 01.33 image.

```sh
python3 tests/replay/verify_occlusion.py "$EBOOT" --bench
python3 tests/replay/verify_visibility_records.py "$EBOOT" --bench
python3 tests/replay/run_geometry.py "$EBOOT" --only occlusion --o3 --stress --cxx clang++ --denormals both
```

The standard probe compares each entry with the executable on 25,000
randomized cases. It varies clipping, alignment, plane lists, inactive
buffers, exceptional floats, rounding and exception masks. A sweep of
all 4,096 pixel positions includes subpixel boxes, neighbouring samples,
equality and one float below the threshold. Another 128 sequences each
perform four overlapping portal writes, compare all 16 KiB after every
write and run 64 box queries per step. A deliberate error in the left
edge mask failed the comparison.

## Measurements

Linux on an AMD EPYC 9V74, synthetic data, Clang 19 and GCC 14 with
`-O3 -ffp-contract=off`. Ratios are medians of paired CPU times with
alternating order. Absolute timings vary on the shared host. The direct
probe compares the executable with the enhanced entries over 31 timed
pairs of batches of 256 boxes. The large scans cover pixels [1,63) on
both axes with no early decision.

| Direct test | Clang | GCC |
|---|---:|---:|
| Small box | 1.37× | 1.30× |
| Medium box | 1.35× | 1.34× |
| Large box | 1.80× | 1.77× |
| Large hidden box | 2.25× | 2.07× |
| Full classification requested | 1.70× | 1.61× |
| All-samples scan | 2.69× | 2.73× |
| Any-sample scan | 2.25× | 2.34× |
| Six containment planes | 1.33× | 1.25× |

For active depth, each job has 768 records. The first two spans account
for 512 depth queries. The third still submits objects without depth
tests. Both timed paths use the same enhanced record filter and list
insertion. Only the query changes. Each of 41 seeds is first compared
against the original job, including output list storage and group bits.
The benchmark runs 80 jobs per timed sample.

| Whole job | Clang | GCC |
|---|---:|---:|
| All 512 pass | 1.16× | 1.16× |
| All 512 hidden | 1.26× | 1.22× |
| Mixed | 1.22× | 1.15× |

These timings cover CPU work in synthetic jobs. The distribution of
live depth queries and their contribution to gameplay frame time are
unknown.
