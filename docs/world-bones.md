# World-space bone ranges

`003197a0` is the world-space counterpart to the [local pose map](bone-remap.md).
The adjacent function records at `01919bf0` and `01919c08` have the same key.
Names are proposals.

The two calls at `008499dc` and `0084ae7c` go to `00325650`. That function
gets the range list and count from the component, then calls `00324fa0` to
write a pose. For each enabled range, `00325003` dispatches through
`00354d20`, slot +0x108. Another path from `002302eb` goes through
`00325530` and `00324f10` to the same slot. Both loops pass the address
of the first output for that range and mark success in bit 1 of its flags.
The offset to the count in the output record is 0xd80, room for 108
transforms of 32 bytes each.

## Transform order

The root comes from component +0x80, or from object +0xd0 when selector
bit 3 is set. Both range loops above pass selector zero. A slot of −1
uses pose zero. Otherwise the first map selects a pose, and the second
identifies its source bone.

1. Compose the root with the selected pose.
2. When the source differs from the requested bone, compose the source's
   reference transform with the inverse of the requested bone's reference.
3. Apply that adjustment to the result of step 1.

Changing how these products are grouped can change rounding. The
adjusted path also reverses the multiplication of a position by a
rotation coefficient and the four products in the last quaternion
calculation. These differences affect NaN payloads.

P0176 pairs two plain transforms or two adjusted ones in AVX2. Each
group can hold one pending bone across intervening entries in the other
group. This works because the output record is separate from the input
maps and poses. An odd tail duplicates one input and writes only one
bone. The optimized blends require the game's fourth-lane mask. Other
masks use the faithful bitwise operations.

## Replay and batch timing

Run `python3 tests/replay/verify_world_bones.py EBOOT --bench`.
The test compares the entire destination, including canaries, and the
return value for 20,000 ranges plus 500 with the mask cleared. It covers
both roots, signed indices, sparse and dense remaps, counts extending
past bone 255, zero scales and exceptional floating-point values. One
fifth of cases call through the original dispatcher, another fifth
through the original range loop at `00324f10`.

A second comparison runs 1,000 jobs through the executable's `00325650`.
A synthetic component supplies three ranges and a count of 40 or 108.
The test alternates the callback in slot +0x108 and compares the entire
result record, including the range completion flags, with the original.
Changing the operand order of the last rotation's three shuffled products
fails case 8. In the larger -O3 replay, GCC and Clang each matched 100,500
ranges and the same 1,000 jobs.

The job timings include the original record builder and dispatcher.
Each cell gives the median paired speedup over the original callback
with Clang 19.1.7 / GCC 14.2. The run used Linux on an AMD EPYC 9V74 VM,
-O2, -ffp-contract=off, 51 paired samples of 200 warm calls, alternating
which implementation ran first. The sparse case adjusts every fifth
bone. Mixed maps randomly select a default, direct or indexed source.

| Bones | Ranges | Direct | Every fifth | All adjusted | Mixed |
|---:|---|---:|---:|---:|---:|
| 40 | 11, 11, 18 | 1.73× / 1.62× | 1.42× / 1.61× | 1.39× / 2.03× | 1.33× / 1.81× |
| 108 | 28, 28, 52 | 1.94× / 1.76× | 1.53× / 1.86× | 1.47× / 2.25× | 1.39× / 2.00× |

A single bone timed separately at 1.09× / 1.08× with a matching slot
and 1.02× / 1.10× with an adjustment. The default slot on Clang was
essentially even (12.8 ns before and after). The live distribution of
components and mappings and the effect on frame time remain unknown.
