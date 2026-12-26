# Havok convex hull support queries (P0167, P0181)

At `00c693e0`, the game returns the vertex farthest along a direction, with
its integer ID bits in the fourth lane. The name `supporting_vertex` is a
proposal. The class comes from RTTI at `019f2d50`, whose name at `015e9b80`
is hkpConvexVerticesShape. Vtable `019f2cb0` has this function at offset
`+0x48`. The adjacent method at `00c69520` reads vertices by ID.

The virtual call at `00c825cd` uses this slot on the child at `+0x28`
of a [transformed shape](havok-support.md). Its enclosing function,
`00c82520`, occupies the same slot in both `019f45f0` and `01908e00`.
It transforms the direction before calling the child and transforms the
result back. Which children actually use this hull implementation and how
often remain unmeasured.

## What the scan preserves

The shape stores a pointer at `+0x40` and a signed count at `+0x48`. Each
group contains four x, four y and four z coordinates, all 16-byte aligned.
Even a zero or negative count requires one readable group. Direction and
output are also 16-byte aligned. The first four IDs come from `0160adc0`
and the increment of four comes from `0169fcf0`.

The AVX2 scan projects eight vertices at once and tracks scores and IDs.
It reads the winning coordinates only after reducing the scores, saving
three blends in the loop. Both halves start with the first group so that a
NaN there blocks later replacements in that lane. With an even group count
the first group is visited twice, avoiding a tail load beyond the last group.

A tie between the two streams goes to the earlier group within a lane. The
last comparison tree selects between lanes 0 and 1, then 2 and 3, then
between those winners, always keeping the left side on a tie or unordered
comparison. This can favor a larger ID. For example, vertex 12 beats vertex
9 when both tie for the largest finite projection.

Up to nine groups keep all four winning vertices in registers. P0181
tracks just four scores and IDs for 10 to 12 groups and reads the winning
vertex after reduction. This saves three coordinate blends per iteration
and avoids merging two streams. Smaller shapes can lose time waiting for
that last load through the transformed-shape caller. Above 12 groups the
eight-lane scan takes over. Counts above 2^29 groups use four lanes
to keep the signed ID comparison in the merge valid. This preserves the
original wrapping ID arithmetic without adding a count limit.

## Verification

Run `python3 tests/replay/verify_havok_convex.py /path/to/ps4-0133.elf --bench`.
Both builds matched the original over 60,000 cases with GCC 14 and Clang 19
at `-O2` and `-O3 -march=x86-64-v3` with contraction off. The probe compares
the entire vertex buffer, direction, result and guards. It exercises output
aliasing, counts from −2 through 66 and 256 groups, repeated scores,
arbitrary float bits, signed zeros, NaNs and both denormal modes. Changing
the strict comparison to allow equal scores failed case 0. Disabling the
tie correction between streams failed case 2.

## Offline benchmark

Linux, AMD EPYC 9V74, Clang 19.1.7, `-O2 -ffp-contract=off`, base
`a60fbec`. Each row reports the median of three runs. Each run takes the
median ratio over 61 interleaved timing rounds, rotating through 64
directions against one resident hull. Counts include any padding. Values
below 1 indicate a slowdown. The small-hull overhead was under a nanosecond
in the median measurements. These numbers describe the query alone and
do not predict frame time.

| Vertices | Original / enhanced | Faithful / enhanced |
|---:|---:|---:|
| 4 | 1.01× | 0.97× |
| 8 | 0.97× | 0.93× |
| 12 | 0.96× | 0.95× |
| 16 | 1.00× | 0.98× |
| 20 | 0.97× | 0.97× |
| 24 | 0.98× | 0.98× |
| 28 | 1.00× | 0.96× |
| 32 | 1.00× | 0.96× |
| 36 | 0.98× | 0.98× |
| 48 | 0.98× | 0.98× |
| 52 | 1.10× | 1.10× |
| 56 | 1.10× | 1.07× |
| 60 | 1.14× | 1.14× |
| 64 | 1.14× | 1.11× |
| 128 | 1.39× | 1.38× |
| 256 | 1.59× | 1.59× |
| 512 | 1.73× | 1.73× |
| 1024 | 1.85× | 1.83× |

## Through the transformed-shape caller

Run `python3 tests/replay/verify_havok_transformed_hull.py /path/to/ps4-0133.elf --bench`.
The probe calls the original `00c82520`, which transforms the direction,
dispatches through the child's `+0x48` slot and transforms the returned
vertex. These two transforms depend on the child query between them, so
this test leaves the parent unchanged. Replay supplies the missing vtable
relocations and switches the hull entry among the executable, faithful
and enhanced versions. It checks the complete 16-byte results for 4,096
hulls with 64 directions each. Half the cases nest a second transformed
shape. A separate in-place half-turn test expects vertex 63 at x = −121.
Zeroing the enhanced vertex ID failed this check.

The following ratios include a single transformed parent and its hull
child. Timings use the same CPU, Clang version and flags as above, with
51 interleaved rounds per run on synthetic inputs. Each row reports the
median of three runs and their range. The small differences at 52 and
64 vertices were inconsistent across runs.

| Vertices | Original / enhanced | Range |
|---:|---:|---:|
| 4 | 1.02× | 1.02× |
| 8 | 1.01× | 1.01–1.02× |
| 16 | 1.03× | 1.02–1.03× |
| 32 | 1.02× | 1.02–1.03× |
| 48 | 1.01× | 1.01× |
| 52 | 1.05× | 0.89–1.06× |
| 64 | 1.04× | 0.89–1.04× |
| 128 | 1.19× | 1.05–1.19× |
| 256 | 1.32× | 1.26–1.35× |
| 512 | 1.48× | 1.42–1.50× |
| 1024 | 1.61× | 1.53–1.67× |


## Mid-size hulls (P0181)

The tables above describe P0167. The measurements below compare the two
enhanced versions directly, using the same probe timing functions with
the old source from `91ea77b` and the new source compiled separately.
On an AMD EPYC 9V74 VM at `-O2 -ffp-contract=off`, each cell spans two
runs of paired median speedups (old time / new time). Each run randomized
the order over 41 rounds for the direct query and 51 for the transformed
caller. GCC 14 used `-fno-gnu-unique` in the parent benchmark to isolate
the two libraries' function registries.

| Vertices | Direct GCC 14 | Direct Clang 19 | Parent GCC 14 | Parent Clang 19 |
|---:|---:|---:|---:|---:|
| 40 | 1.250–1.294× | 1.119–1.122× | 1.013–1.015× | 0.988–1.002× |
| 44 | 1.243–1.278× | 1.132–1.146× | 1.025–1.027× | 0.991–1.000× |
| 48 | 1.257× | 0.976–1.048× | 1.040× | 1.005–1.031× |

The dependent parent call shows much smaller gains and some slowdowns.
Live hull sizes and query frequency remain unknown. Both compilers passed
the `run_geometry.py --stress --o3` checks for `havok_convex` (500,000
cases) and `havok_transformed_hull` (4,194,304 queries) against the original.
