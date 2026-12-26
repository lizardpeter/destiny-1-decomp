# Remapping a pose for extraction

The function table at `01919b00` is registered at `00357793`–`003577fd`
with 31 entries. The relocation at `01919c08` points to `00319f90`. Its
record carries the same key (`3785594c`) as the neighboring [world pose provider](world-bones.md)
`003197a0` and the other bone provider `0031dad0`. The proposed name
`remap_bones` describes what the code at `00319f90` does. The exact set of
components that select this provider in gameplay is unknown.

The component dispatcher `00354d60` passes a range, a selector (ignored
here) and the address of the first requested output. The callers at
`004f063a` and `0089652b` add the range start times 32 to their own buffer
before dispatch. The latter feeds skinned extraction. The provider returns
true even for an empty range.

## Mapping and operation order

For destination bone i, the signed table at +0x40 gives a slot. A slot of
−1 selects transform zero in the array at +0x60. Otherwise, the second
signed table at +0x50 gives the source bone for that slot. If it equals i,
the slot's transform is copied unchanged. For a different source, use the
reference pose at +0xa0 of the linked skeleton.

1. Invert reference[i]. The original negates the quaternion's w by subtracting it from zero.
2. Compose reference[source] with that inverse.
3. Compose the slot transform with the result.

The composition routines are shared with [bone chains](bone-chain.md).
The first composition reverses the operands of the product with the left
quaternion's w. This matters for two NaN payloads.

P0168 starts with a loop for plain copies. Only the first mismatch needs
the skeleton lookup. The next loop pairs mismatches in AVX2 even when
plain copies occur between them. This requires the input pose and maps
to be separate from the output, as in extraction. An unpaired final
remap duplicates its input in both halves and writes one transform.
If the engine's w mask has a different layout the faithful bitwise
calculation handles the range.

## Replay

Run `python3 tests/replay/verify_bone_remap.py EBOOT --bench`.
The verifier compares the full destination array, including untouched
slots, and the return value against the original for 20,000 ranges plus
500 with the w mask cleared. Every fifth case calls both reconstructions
through the executable's component dispatcher with a synthetic type and
slot +0x120. Cases include signed indices, ranges extending past bone
255, sparse and dense maps, zero scales, infinities and distinct NaNs.
Reversing the first composition's w product fails case 3.

The table gives median paired speedups over the executable for Clang
19.1.7 / GCC 14.2 on a Linux AMD EPYC 9V74 VM, -O2, -ffp-contract=off.
Each measurement uses 51 warm pairs with alternating order. Direct
copies use matching slots. Mixed lists randomly choose the default,
a direct copy or a source index. The sparse case remaps every fifth bone.

| Bones | Direct copies | Every fifth | All remapped | Mixed |
|---:|---:|---:|---:|---:|
| 1 | 1.63× / 1.67× | — | 0.98× / 1.08× | 1.48× / 1.55× |
| 2 | 1.73× / 1.73× | — | 1.73× / 1.79× | 1.60× / 1.57× |
| 4 | 1.81× / 2.00× | — | 1.90× / 1.86× | 1.72× / 1.72× |
| 8 | 1.89× / 1.89× | 1.20× / 1.23× | 2.21× / 2.06× | 1.76× / 1.79× |
| 25 | 1.85× / 2.27× | 1.61× / 1.71× | 2.16× / 2.22× | 2.09× / 2.09× |
| 40 | 1.94× / 2.31× | 2.01× / 1.82× | 2.31× / 2.33× | 2.20× / 2.21× |
| 128 | 1.71× / 2.37× | 2.19× / 1.80× | 2.41× / 2.42× | 2.31× / 2.26× |

A single remapped bone was close to even on Clang (0.984× paired,
33.7 ns for both medians). These timings cover only the callback.
Actual mapping frequencies and the effect on frame time are unmeasured.
