# Visibility list insertion (P0177, P0183, P0187)

In the PS4 01.33 visibility job `0083c0e0`, the loop at `0083cc90` traverses
the objects linked to each query result. After view-mask checks it calls
`00837530` at `0083cd49`. The alternate path through `0083b8b0` also calls
`00837530` at `0083bb95`. There are 18 more call sites in `0083d2c0`.
These are static sites. The number of calls per frame is unknown.

`00837530` selects one of two lists. `00837360` always uses the second.
Both tail-call `00837380`, which handles capacity, invalid IDs, distance
and radius thresholds, item insertion and 19 wrapping counter additions.
P0183 reconstructs the item writer `0083eb90`. P0187 reconstructs both
list selectors and `00813000`, the camera distance stored at item offset
`0x14` even when there is no distance threshold.

## Eye selection and distance (P0187)

The optional view at camera offset `0x4e8` supplies its own eye at
`0xd0`. Otherwise the current eye is used. Squared distance adds X and Y
first, then adds that sum to Z. The executable corrects a reciprocal
square-root estimate, falls back to the estimate when the correction
is unordered, and masks the positive-infinity case to zero. Replacing
this with a square root can change stored float bits. Inlining this work
also allows the object lookup to overlap the arithmetic.

The differential test compares the distance bits and both list selectors
directly. It varies the high bits and the low byte of the stack argument.
Using all 32 bits for list selection failed case 7 and changing the distance
by one failed case 0. Each compiler passed 200,000 insertion and writer
cases per denormal mode at `-O3`. GCC UBSan also passed in isolated workers.

Relative to enhanced `f49f904` on the same EPYC host, three runs of the
whole insertion benchmark below gave these median paired ratios.

| Workload | GCC -O2 | GCC -O3 | Clang -O2 | Clang -O3 |
|---|---:|---:|---:|---:|
| No threshold | 1.22× | 1.23× | 1.11× | 1.11× |
| Distance threshold | 1.17× | 1.18× | 1.11× | 1.11× |
| Rejected by distance | 1.36× | 1.36× | 1.25× | 1.25× |
| Mixed | 1.19× | 1.24× | 1.13× | 1.13× |

See [visibility records](visibility-records.md) for the caller with
eight-object distance batches.

## Reusing the counts

At `0083ebad` through `0083ebc7`, the helper copies 19 bytes from object
offset 5 into the last 19 bytes of a 48-byte item. The original loop at
`008374f0` reads them back one by one. P0183 takes the 16 bytes
already in a register for the copy and widens them into 16 AVX2 lanes.
The writer preserves source read order, including the final two qwords
read before either is stored. This works even when the object overlaps
the item. Counter additions wrap. The last three increments are read in
order after the vector store. If the first 16 counter writes could change
a later vector input, all 19 additions run sequentially.

## Verification

Run `python3 tests/replay/verify_visibility_append.py /path/to/ps4-0133.elf --bench`.
The original callers supply the reference output. Both reconstructions
receive the corresponding arguments directly. The test compares the entire
destination, including both list headers, items, counters and surrounding
bytes. It covers both choices of list, full lists, invalid handles, signed
type indices, radius equality and one-ULP offsets, random float bits,
camera indirection and overlapping buffers.

For P0177, GCC 14 and Clang 19 each passed 200,000 cases at both `-O2` and `-O3`,
including 104,096 insertions. Both source files also cross-compiled for
Windows x64. Saturating the counter addition failed case 0. Removing the
counter overlap check failed case 20 and removing the source overwrite
check failed case 285.

For P0183 the probe also calls the item writer directly, varying overlaps
among the sphere, ID, source object and output within 160 guarded bytes.
Changing the last increment source from byte 23 to 22 failed case 0.
GCC 14 and Clang 19 each passed 200,000 writer and 200,000 insertion
cases at `-O3` in each of gradual, FTZ, DAZ and combined modes.

## P0183 compared with P0177

In the same whole-function benchmark below, substituting the enhanced
implementation from `91ea77b` for the original gives these median speedups
across three runs on an EPYC 9V74 VM. Rejected items skip the writer.

| Workload | GCC -O2 | GCC -O3 | Clang -O2 | Clang -O3 |
|---|---:|---:|---:|---:|
| No threshold | 1.12× | 1.11× | 1.14× | 1.14× |
| Distance threshold | 1.08× | 1.10× | 1.12× | 1.12× |
| Rejected by distance | 1.00× | 1.02× | 1.00× | 1.02× |
| Mixed | 1.07× | 1.09× | 1.10× | 1.11× |

## P0177 whole-function timings

On an AMD EPYC 9V74 Linux host, 81 samples rotated the order of the
executable, faithful and enhanced functions. Each measurement covers 80
passes over 128 synthetic objects with warm data. The table reports
median paired original-to-enhanced ratios for the whole function.

| Workload | Accepted | GCC -O2 | GCC -O3 | Clang -O2 | Clang -O3 |
|---|---:|---:|---:|---:|---:|
| No threshold | 128 | 2.21× | 2.11× | 1.99× | 1.89× |
| Distance threshold | 128 | 1.89× | 1.99× | 1.99× | 1.83× |
| Rejected by distance | 0 | 1.03× | 1.06× | 1.10× | 1.10× |
| Mixed | 88 | 1.69× | 1.80× | 1.81× | 1.77× |

With GCC at `-O3`, the mixed case took 26.23 ns per call in the original,
16.44 ns in the faithful reconstruction and 14.52 ns in the enhanced
function. An earlier AVX2 version reading the item directly took 16.00 ns.
The shared host introduces timing noise. An in-game profile is still
needed to measure the frame-time contribution.
