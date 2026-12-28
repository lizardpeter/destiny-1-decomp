# A view's flags for a mesh's instances (P0224)

`00844f90` decides what a view shows of the instances of a static mesh, one byte each. Its one caller,
`00847040`, takes the mesh, the view and the direction shadows fall in from the renderer. [Mesh draw](mesh-draw.md)
reads the flags. Names are made up.

The mesh has its instances' spheres in entries of four (`MeshBounds`, 0x70 bytes): centers and radii, then three
distances for the level of detail. Each byte is the sum of:

| Bits | Set when |
|---|---|
| 0x03 | the level of detail past the nearest: three fades from the distance to the eye, added and rounded (2^23 is added, the low byte kept) |
| 0x20 | the sphere, moved along the direction, never enters the view |
| 0x40 | the radius is less than `018deeb8` times the distance, or a level bit is set |
| 0x80 | the sphere is outside one of the six planes, the instance's visibility bit is clear, or no part draws it (`00845d50`) |

- The planes come from `010726c0`, still the original's.
- For the move along the direction, each plane gives the time it is crossed, and the greatest and least are kept.
  The second plane's distance is replaced by the first plane turned round at the caller's far distance, less the
  view's near distance. The view then ends there, not at its own far plane.
- The first of the level distances is scaled by one of two values of the view. Its lowest bit says which.

## The override

The original has four instances to a vector and all its constants on the stack. P0224 takes two entries at a time.

- A plane the direction does not enter (or leave) through makes its time all ones, which is not a number. One
  `VMAXPS` and one `VMINPS` then replace a comparison and three logical operations each. Both return the second
  operand when either is not a number, which is what the original's comparisons come to.
- The six tests for a direction along a plane are left out unless a plane is so. That holds for a whole call.
- The original adds 0x40 for the level bits in a loop over the bytes, after `mesh_visibility` (`00844d00`).
  That function changes only 0x80 here, so the override adds it with the rest.
- A last single entry is computed as a pair with itself. Nothing past it is read.

The flags are the caller's own memory. The override reads two entries before it writes, so they must not overlap
the mesh.

## Verification

`python3 tests/replay/verify_instance_flags.py EBOOT --bench` runs 20,000 meshes of 0 to 96 entries through the
executable, the faithful code and the override, and compares every flag, the bytes around them and the call to
`00845d50` (a stand-in). A fifth of the cases each has a camera among its instances, the same with a direction
along two axes, small whole numbers (so that values meet exactly), arbitrary bits, and the edges of the format.
Some directions put a plane's product exactly on the threshold 1e-7. The entries end at a protected page. The test
fails if a flag never occurs with a camera.

GCC 13 and Clang 18 at `-O3` also passed 200,000 meshes in each of gradual, DAZ, FTZ and combined modes
(`run_geometry.py --only instance_flags --stress --o3`). Eleven deliberate changes failed: the replaced
distance, the operand order of the maximum, the left-out plane tests, the two scales, the order of a fade, and each
comparison at equality.

## CPU timings

Thread CPU time on an Intel Xeon VM at 2.1 GHz, Clang 18 `-O2`: medians of 51 pairs in alternating order, with
a camera among the instances. Both sides call the installed `mesh_visibility` (P0161).

| Instances | Original | P0224 | Paired ratio |
|---:|---:|---:|---:|
| 4 | 75 ns | 61 ns | 1.21× |
| 8 | 112 ns | 67 ns | 1.67× |
| 12 | 153 ns | 87 ns | 1.75× |
| 16 | 183 ns | 89 ns | 2.07× |
| 32 | 324 ns | 138 ns | 2.36× |
| 64 | 601 ns | 235 ns | 2.54× |
| 232 | 2047 ns | 745 ns | 2.78× |
| 384 | 3473 ns | 1235 ns | 2.82× |

GCC 13 gave between 2.66× and 2.88× at 232 instances. A mesh has some 230 instances looked at
([names](../records/names.tsv), `00845f10`). In an Earth patrol profile of 2026-12-27 the original was 0.5% of all CPU
samples. The game has not been run with the override, and no frame time is claimed.
