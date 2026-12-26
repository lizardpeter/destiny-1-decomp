# Havok tree broad phase on PS4 01.33

The relocated pointer immediately before vtable `019f0240` identifies RTTI
`019f0340`. Its type string at `015e9570` is `17hkpTreeBroadPhase`. Slot
`+c0` also references the filename `hkpTreeBroadPhase.cpp` at `0169d83a`.
Method and field names below are proposals.

| Slot | Entry | Evidence |
| --- | --- | --- |
| +88 | 00c4b920 | Read the handle's AABB or forward a nonnegative ID to the delegate. |
| +98 | 00c4e590 | Tail call the query at 00c4e598 with a null source. |
| +a0 | 00c4b140 | Read bounds via +88, call the query at 00c4b1a8 with the source handle. |
| +a8 | 00c4b6c0 | Query at 00c4b747, then send each second handle to the collector's +10 method. |
| +b0 | 00c4b9a0 | Test a pair, forwarding to the delegate when both IDs are nonnegative. |

The three query slots reach `query_tree_pairs` at `00c4b1d0` on the local
path. It walks tree indices **1 through 4** at object offset +30, stride 40.
A zero root skips the tree. Tree 4 uses the table at +130, the others use +120.
Each 32-byte node holds two xyz corners. The lower w's low 16 bits give the
parent. The upper w holds two 16-bit indices. A zero first index makes the
second a leaf-table index. Otherwise the two are children.

## Preserving results

P0195 compares siblings together with 256-bit vectors. Bits 0–2 and 4–6 of
the rejection mask are independent. Unordered comparisons reject the affected
child, touching bounds pass, and neither w contributes. Both upper w values
are cleared before comparing. A selected left leaf can be emitted immediately
before proceeding to its right sibling. Other two-hit branches defer the right
child on a stack. With 63 pending siblings the code follows the parent links
as at `00c4b460`. A hit skips the source by pointer identity. Appending a
16-byte pair masks both capacity flags, calls the original grow routine on
equality and reads the possibly relocated output buffer.

P0196 packs both comparison directions for `test_handle_overlap`. Local lookup
is inlined only for the concrete +88 entry `00c4b920` without a delegate.
The ID sign selects the table. Bits 21–24 of the location select the tree,
and its low 16 bits select the node. Alternate +88 implementations and mixed
delegated calls keep both virtual lookups in order. Changes to the concrete
+88 implementation should also be checked against this specialization.

## Replay

Run `python3 tests/replay/verify_havok_broadphase.py /path/to/eboot.bin --bench`.
The 12,000 deterministic cases compare both registered implementations to the
mapped game functions. Inputs include balanced trees and deep left chains,
empty roots, leaf index 65535, null and self handles, raw float bits, NaNs and
touching boxes. The probe compares both output buffers including untouched bytes,
prefix, array metadata, growth and callback order. Reserve and growth use probe
storage. For each query entry (original, faithful, enhanced), another 512 calls
exercise all three mapped parents including the original +88 and a collector.
Removing one z bit from the sibling test failed case 65. Removing it from the
pair mask failed case 220.

50,000 cases per configuration passed with Clang 19.1.7 (-O2 gradual, -O3 FTZ)
and GCC 14.2 (-O2 DAZ, -O3 FTZ+DAZ). All builds used `-ffp-contract=off`.

## Synthetic timings

AMD EPYC 9V74 VM, -O3. Each cell is the median of 31 paired original/enhanced
time ratios, alternating order. The original caller stays mapped while its
callee entry switches between original bytes and a jump to the override.
Queries use four balanced trees, preallocated output and a checksum. Narrow
queries use a moving leaf, full queries enclose all four trees, and mixed boxes
vary in width and include root misses. Timings exclude fixture setup.

| Workload | Leaves per tree | Clang | GCC |
| --- | ---: | ---: | ---: |
| +b0 handle pair | 128 | 1.41× | 1.42× |
| +a0 narrow | 1 | 1.16× | 1.20× |
| +a0 narrow | 4 | 1.32× | 1.35× |
| +a0 narrow | 16 | 1.52× | 1.41× |
| +a0 narrow | 64 | 1.46× | 1.50× |
| +a0 narrow | 128 | 1.45× | 1.42× |
| +a0 full | 1 | 1.13× | 1.11× |
| +a0 full | 4 | 1.45× | 1.46× |
| +a0 full | 16 | 1.35× | 1.50× |
| +a0 full | 64 | 1.45× | 1.50× |
| +a0 full | 128 | 1.49× | 1.52× |
| +98 mixed | 128 | 1.35× | 1.43× |

These are isolated CPU measurements. Actual query frequency, game allocator
behavior and rendered frame times remain unmeasured.
