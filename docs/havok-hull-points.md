# Havok convex hull points

The RTTI and shape layout are shared with [support queries](havok-convex-vertices.md).
The method names are proposals. In the 01.33 executable the
hkpConvexVerticesShape vtable at `019f2cb0` supplies both methods to
[hkpConvexTransformShape](havok-support.md).

| Slot | Child method | Call site | Output w |
|---|---|---|---|
| +0x50 | `00c69520` | `00c826ba` | Bit pattern `0x3f000000 OR id` |
| +0x68 | `00c69220` | `00c829c7` | Radius at +0x18 |

## Indexed vertices (P0184)

For each unsigned 16-bit ID, the original transposes a four-vertex
group onto the stack, reloads one point and overwrites its last lane.
The enhanced method loads the selected x, y and z directly and inserts
the tagged ID before the store. Odd lengths begin with one point so the
following AVX2 stores match the two-point loads in P0159. When the output
overlaps either the ID stream or coordinate groups the code advances
one point at a time. As in the caller, IDs must index allocated groups.
The projection query at `00c693e0` uses an untagged ID instead.

## Collision spheres (P0191)

The loop at `00c69260` expands four points per group. The enhanced
method pairs x with z and y with the radius. Two unpacks and two
64-bit lane permutations form the two output pairs. All three columns
are loaded before the first store, preserving the original order when
a store overlaps the next input group. The tail writes exactly the
remaining points. The count at +0x50 excludes padding, as confirmed by
the parent's virtual call at `00c829d4` to slot +0x60 (`0021a1e0`).
The +0x48 group count includes the final partial group.

## Replay

Run `python3 tests/replay/verify_havok_hull_points.py /path/to/ps4-0133.elf --bench`.
The probe compares both methods directly and through the transform
parent, checking complete buffers, guards and the returned sphere pointer.
One permutation visits every possible ID. Additional cases cover output
aliases with ID words and coordinate storage, signed counts from −2
through 256 and arbitrary floating-point bits. The parent calls use
the real count virtual in all builds.

GCC 14 and Clang 19 each passed 100,000 cases per method and parent
at `-O3` in each of the four FTZ and DAZ combinations. Removing the ID
tag or bypassing overlap handling failed the ID test. An incorrect lane
permutation failed sphere case 3.

## CPU timings

AMD EPYC 9V74 VM on Linux, `-O2 -ffp-contract=off`, warm synthetic data.
Each value is the median of three runs of 51 paired timings, alternating
which implementation goes first. Direct comparisons divide executable
time by enhanced time. Parent comparisons use the P0159 enhanced transform
in both runs, changing only its child from the executable to the new
override. Values below 1 indicate slower cases.

| Method and count | Direct GCC | Direct Clang | Parent GCC | Parent Clang |
|---|---:|---:|---:|---:|
| vertices 1 | 1.49× | 1.74× | 1.99× | 2.02× |
| vertices 2 | 1.11× | 1.36× | 1.55× | 1.08× |
| vertices 3 | 1.29× | 1.50× | 1.28× | 1.14× |
| vertices 4 | 1.39× | 1.58× | 1.41× | 1.13× |
| vertices 8 | 1.52× | 1.74× | 1.27× | 1.32× |
| vertices 32 | 1.73× | 1.91× | 1.34× | 1.39× |
| vertices 64 | 1.81× | 1.95× | 1.37× | 1.41× |
| vertices 256 | 1.95× | 2.04× | 1.42× | 1.44× |
| spheres 1 | 0.89× | 0.96× | 0.97× | 1.01× |
| spheres 2 | 0.83× | 0.96× | 1.51× | 2.46× |
| spheres 3 | 0.83× | 1.05× | 0.99× | 0.99× |
| spheres 4 | 1.22× | 1.54× | 1.28× | 1.53× |
| spheres 8 | 1.11× | 1.51× | 1.11× | 1.20× |
| spheres 32 | 1.24× | 1.30× | 1.08× | 1.07× |
| spheres 64 | 1.25× | 1.22× | 1.07× | 1.05× |
| spheres 256 | 1.31× | 1.20× | 1.06× | 1.03× |

The one-to-three sphere cases can slow down in isolation, particularly
with GCC. The two-sphere parent benefit was noisy on Clang (1.60–2.67×).
The live mix of hull sizes, cache behavior and frame-time effect are unknown.
