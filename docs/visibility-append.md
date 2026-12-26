# Visibility list insertion (P0177)

In the PS4 01.33 visibility job `0083c0e0`, the loop at `0083cc90` traverses
the objects linked to each query result. After view-mask checks it calls
`00837530` at `0083cd49`. The alternate path through `0083b8b0` also calls
`00837530` at `0083bb95`. There are 18 more call sites in `0083d2c0`.
These are static sites. The number of calls per frame is unknown.

`00837530` selects one of two lists. `00837360` always uses the second.
Both tail-call `00837380`, which handles capacity, invalid IDs, distance
and radius thresholds, item insertion and 19 wrapping counter additions.
Both reconstructions retain the original engine helpers for camera distance
(`00813000`) and item construction (`0083eb90`). Even when there is no
distance threshold, the distance is stored at item offset `0x14`.

## Reusing the counts

At `0083ebad` through `0083ebc7`, the helper copies 19 bytes from object
offset 5 into the last 19 bytes of a 48-byte item. The original loop at
`008374f0` reads them back one by one. The enhanced function loads the first
16 bytes from the object, avoiding a wide read across two recent stores.
It zero-extends them to 16-bit lanes, adds with wraparound and finishes
the last three counters in order. If the item could have overwritten that
source, or counters could overwrite a later input in the vector, it uses
the original sequential order for all 19. No read extends past the item.

## Verification

Run `python3 tests/replay/verify_visibility_append.py /path/to/ps4-0133.elf --bench`.
The original callers supply the reference output. Both reconstructions
receive the corresponding arguments directly. The test compares the entire
destination, including both list headers, items, counters and surrounding
bytes. It covers both choices of list, full lists, invalid handles, signed
type indices, radius equality and one-ULP offsets, random float bits,
camera indirection and overlapping buffers.

GCC 14 and Clang 19 each passed 200,000 cases at both `-O2` and `-O3`,
including 104,096 insertions. Both source files also cross-compiled for
Windows x64. Saturating the counter addition failed case 0. Removing the
counter overlap check failed case 20 and removing the source overwrite
check failed case 285.

## Whole-function timings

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
