# World object bounds

`00334770` and `00334c40` each save the current sphere count, append the object's
position with radius zero, call component handlers and visit child objects.
The calls at `003349a2` and `00334e38` pass the saved index to `00334a40` and
write the resulting sphere at object +0x60. A child may rewind the count after
its own bounds are written. Both top-level callers (`00333d30`, `00333890`)
reserve 0x810 bytes for a header and 128 spheres. A leaf with no additional
bounds contributes just one. The distribution of counts in play is unknown.

## Two passes

The first pass finds the extremes along each axis. The center is the upper
corner plus half the difference from upper to lower. The original writes
a provisional sphere with half the diagonal as its radius. The second pass
finds the largest distance from that center to an input center plus the
input radius. It replaces the provisional radius.

P0162 keeps the first pass ordered. The provisional radius can be skipped
when no bit of it contributes to the final sphere or the center used for
distances. If the destination is in the list, the second pass can see the
provisional sphere, so that case still performs the original steps.

The second pass transposes eight spheres into coordinate vectors. Each
lane computes one distance with the same reciprocal square root and
refinement as the original. The reduction picks the later entry on a tie.
An unordered value resets the running maximum, so from the first block
containing a NaN the loop takes pairs in the original order. The same pair
loop covers short lists, with one final sphere for odd counts.

## Replay

Run `python3 tests/replay/verify_object_bounds.py EBOOT --bench`.
The verifier compares the list and result byte for byte to the executable
for 50,000 ranges and 500 cases with a low bit shared between the masks.
It includes aliases, duplicates, empty ranges, signed zeros, denormals,
infinities and NaNs. Removing the ordered path for NaNs fails case 35.

Synthetic warm inputs on Linux, AMD EPYC 9V74 VM, -O2, -ffp-contract=off.
The first sphere has radius zero as in the callers. The starts vary, and
each sample alternates which version runs first. The table shows the
median ratio of original to enhanced CPU time over 101 pairs.

| Spheres | Clang 19.1.7 | GCC 14.2 |
|---:|---:|---:|
| 1 | 2.04× | 1.35× |
| 2 | 1.78× | 1.50× |
| 3 | 1.85× | 1.61× |
| 4 | 2.27× | 1.84× |
| 8 | 2.79× | 2.35× |
| 16 | 2.74× | 2.65× |
| 32 | 2.71× | 2.61× |
| 64 | 2.83× | 2.62× |
| 128 | 2.75× | 2.63× |

The measurements cover the bounds routine alone. They exclude the tree
walk, component work, rendering and GPU time.
