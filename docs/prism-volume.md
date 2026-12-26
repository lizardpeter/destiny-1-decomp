# Extruded world volumes (P0210 and P0211)

Twelve calls reach `00235bc0`, including the nearest-point query at
`00236238`. A volume has an outer box, two relative lists and a height.
Each triangle contains three signed byte indices. The two list offsets are
relative to their own addresses and point at 16-byte array headers.

## Containment

The box test uses strict comparisons after adding the padding at
`01ac6300`. For each candidate the original calls the
[margin winding test](polygon-batch.md) with three vertices and a
tolerance of 0.01. A winding hit leads to two plane tests. Each plane
requires the normalized cross product of two normalized edges. Raising
the vertices before taking differences matters for rounding.

P0210 puts the three edges of one triangle in each 128-bit half of a
256-bit vector. If all edges have different start and end predicates,
none can contribute to winding. An odd tail repeats the last triangle
without reading another index. For each winding hit the two vector
halves now hold the base and raised planes. The output keeps the last
tested mask until a full hit ends the loop.

## Distance and contact point

`00236120` forwards box overlap to `000a4020`. The distance-only entry
`00236770` calls `002361f0` with a full initial bound. An interior point
has distance zero. For exterior points, P0211 compares two cells'
bounding boxes together. A closer point in the first cell changes the
bound used to admit the second. The implementation refreshes the second
box distance if the input point aliases either output.

The surface adapter `00090b20` packs XYZ and assigns W one. The actual
distance calculation at `000a9ca0` still runs in the original image.
The order of the two caps and six side faces determines ties. In B0361
both triangles on each side share the lower edge. With a unit right
triangle extruded by one, a point at (0.5, −0.2, 0.875) selects
(0.5, 0, 1). Changing the diagonal gives a different answer. Both
reconstructions preserve the executable's choice.

## Replay and timing

```sh
python3 tests/replay/verify_prism_volume.py "$EBOOT" --bench
python3 tests/replay/run_geometry.py "$EBOOT" --only prism_volume --stress --o3 --cxx g++ --denormals both
```

The default comparison runs 10,000 volumes plus 1,000 cases with varied
tolerances. It includes degenerate cells, signed indices, odd counts,
nonfinite input, equality at the margins and aliased outputs. A forced
zero on the first successful plane test failed case 2. The stress runs
used 50,000 volumes per compiler and denormal mode.

The timed runs kept the earlier enhanced winding helper installed in
the mapped image. The distance tests used the original distance-only
caller on both sides. Each entry is the median of 31 paired CPU time
ratios over 128 points per batch, four batches per sample, Linux AMD
EPYC 9V74, Clang 19 and GCC 14 at `-O3 -ffp-contract=off`.

| Query | Triangles | Clang | GCC |
|---|---:|---:|---:|
| First hit | 1 | 1.33× | 1.39× |
| Winding miss | 1 | 1.48× | 1.50× |
| Last hit | 16 | 2.83× | 2.86× |
| Last hit | 40 | 3.27× | 3.29× |
| All triangles outside the crossing band | 40 | 6.40× | 6.57× |
| Distance near a side | 40 | 1.39× | 1.28× |
| Distance outside | 40 | 1.38× | 1.19× |
| Distance inside | 40 | 3.04× | 2.65× |

The 40-triangle miss is a favorable synthetic workload. The number and
distribution of triangles queried per frame are unknown.
