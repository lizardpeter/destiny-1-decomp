# Havok convex hull ray casts (P0208, P0209)

The [convex hull](havok-convex-vertices.md) vtable at `019f2cb0` has
`00c69610` at +30. The collector at +38 (`00c5dab0`) calls that slot at
`00c5daf7`, rotates the returned normal and reports a hit. Monitor labels
`0169fd5b` and `0169fd44` distinguish the plane equation and GSK paths.
The method names in this reconstruction are proposals.

## Plane equations

`cast_hull_ray` takes the plane pointer from +58 and count from +60.
With planes present, the original tests the last four first, then all
complete groups from the beginning. A short nonzero count assumes a readable
prefix. The endpoints are the ray origin and the point at the input
fraction, both with w set to one. A plane with both distances nonnegative
rejects the ray, including a ray lying on the plane.

P0208 transposes four plane equations and puts the two endpoints in the
halves of a 256-bit vector. Pairwise sums retain the DPPS grouping
`(x + y) + (z + w)` of the four products. The clip interval uses RCPPS with
one refinement and strict updates in each lane. A complete last group can
skip its second visit because an equal value cannot update a lane. Partial
overlap between the first and later groups must stay because the same plane
can occupy different lanes. The final reduction chooses the second on ties
within (0,1), within (2,3) and between the two winners. Successful queries
copy the winning plane including w, scale the fraction and set the current
shape key to -1. Monitor labels and timestamp writes surround both paths.

## GSK fallback

With zero planes, `00c69a25` calls the original wrapper at `00c9cbe0`.
It expands the grouped vertices through `00fdaf70`, then invokes the solver
at `011dfef0`. The solver calls +10 at `011e012f`. Vtable `019f5d80` has
`011e1a40` in this slot. Its RTTI `019f5da0` names
`hkcdGskBase::RayCastShapeInterface<hkcdGsk_Vector4Shape>` at `016a3010`.

P0209 clears both auxiliary outputs before reading the points. It projects
eight xyz triples together, feeding each group of four into the running
selection in order. A single group has a separate four-point reduction.
The solver supplies positions padded to a multiple of four, including a
readable first group. Within a lane, strict comparison keeps the earliest
winner and an initial NaN blocks replacements. The reduction prefers lanes
0 and 2 on ties within each pair, then the latter pair on a tie. The selected
point retains its original w bits. The expansion and iterative solver remain
the original executable code.

## Replay and measurements

Run `python3 tests/replay/verify_havok_hull_ray.py /path/to/eboot.bin --bench`.
The test uses the mapped Havok constants initializer at `00c30ad0` with a
fixture supplying float epsilon and maximum. It supplies a TLS monitor,
scratch allocator storage, simple transform and collector. The actual GSK
wrapper and solver execute using the selected support entry in their vtable.

Each regular run compares 20,000 direct casts, 20,000 collector calls and
20,000 direct support cases against the executable for each build. Cases
include non-multiple counts, short prefixed lists, tied planes, touching
rays, raw float bits, degenerate segments, varying hit limits and key levels,
empty or full monitors, randomized GSK hulls and aliased support outputs.
Only the changing timestamp words are normalized. Deliberately starting
the scan at zero failed case 2 even with matching hit and fraction. Reversing
the support finalist comparison failed case 1.

100,000 cases per suite passed with Clang 19.1.7 (-O2 gradual, -O3 FTZ)
and GCC 14.2 (-O2 DAZ, -O3 FTZ+DAZ). The regular GCC UBSan run passed.
All used `-ffp-contract=off`.

The table gives **Clang / GCC** median speedups at -O3 on an AMD EPYC 9V74
VM. Each ratio compares original and enhanced thread CPU time in 31 paired
trials with alternating order and a result checksum. The collector columns
include the mapped +38 method. Plane timings use repeated axis-aligned
planes. GSK timings use repeated cube corners, with just one flat face at
four points. The four-point GSK caller was effectively unchanged.

| Planes or vertices | Direct planes | Plane collector | Direct GSK support | GSK collector |
| ---: | ---: | ---: | ---: | ---: |
| 4 | 2.61× / 2.19× | 1.70× / 1.93× | 1.68× / 1.57× | 1.02× / 0.99× |
| 8 | 1.78× / 2.33× | 1.75× / 2.10× | 2.27× / 1.63× | 1.12× / 1.07× |
| 12 | 1.94× / 2.48× | 1.92× / 2.09× | 2.41× / 1.70× | 1.13× / 1.13× |
| 16 | 2.26× / 2.40× | 2.13× / 2.13× | 2.50× / 2.03× | 1.31× / 1.25× |
| 31 | 2.19× / 2.21× | 1.83× / 2.11× | 3.78× / 2.65× | 1.57× / 1.49× |
| 64 | 2.49× / 2.48× | 2.09× / 2.42× | 3.43× / 2.94× | 1.95× / 1.86× |
| 128 | 2.60× / 2.53× | 2.06× / 2.46× | 3.79× / 3.36× | 2.50× / 2.28× |
| 256 | 2.93× / 2.51× | 2.91× / 2.64× | 3.92× / 3.65× | 2.29× / 2.63× |

These synthetic queries measure CPU time for the selected paths. Their
frequency in gameplay and the effect on rendered frame time are unknown.
