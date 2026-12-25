# Visibility

What is in view is found by Umbra, a library linked into the executable (`debug_umbra_occl_buf` is among the renderer's
strings), about 00f52000 to 00f66000 and 01220000 to 01224000. The visibility job (00838d50 -> 0083c0e0) asks it for the
objects a view sees. All names here are ours.

## The queries

- **00f530c0**, through portals and cells, with occlusion: 00f5f9f0 -> 00f5e470 (the walk), 00f5cfc0 (a tile's cells), 00f615f0
  (a portal drawn into a small coverage buffer), 00f60740 (its corners).
- **00f52c30** (`query_frustum`), every object of the scene against the camera's planes and its range of distances. Used
  for a view that needs no occlusion, and when the first one gives an error. 01220cc0 (`box_visible`) is its test of
  a box; a profile that follows frame pointers shows it under 0083c0e0, since it has no frame of its own.

The game gives no distance parameters, so the distances are from the camera, unscaled.

## Eight objects at a time (P0149)

The original's loop puts each object's box together float by float and calls 01220cc0 for it. The enhanced one
(`enhanced/external_libraries/umbra/frustum_query.cpp`) turns eight boxes around into one vector per coordinate and
tests them at once. Which corner of a box is the farthest along a plane is the same for every box, so it is looked up
once a query instead of selected once a box. The distance test is left to the objects that pass. AVX2 is on every
processor the game runs on.

The result is the original's to the bit, not only on the safe side of it: a distance is added up in the same order, (x + y) + (z + w), and a
NaN makes the least distance forget the planes before it in the same cases. `tests/replay/verify_frustum_query.py` runs the whole
query, 40,000 cases with 0 to 400 objects, up to 22 planes, planes that touch a box's corner, NaN and infinities; adding up in
another order, forgetting the NaN rule or an error in the last group fails it.

Measured outside the game, on a 2.8 GHz core, the least of many runs, made-up scenes with 6 planes:

| Objects | Original | Enhanced |
|---|---|---|
| 0 | 0.27 µs | 0.29 µs |
| 500 | 7.8 µs | 1.8 µs |
| 4,000 | 57.6 µs | 12.9 µs |

In a profile of the game the loop and its box test were 0.52 ms of the job's 1.4 ms a frame, so about 0.4 ms a frame should go. Not
measured in the running game.

## Left alone

- 01220cc0 by itself: with AVX2 a box took what it took before (12 ns). The gain is in the loop around it. Its
  faithful version runs in place of the original for 00f636c0, the query's other kind (flag 4).
- 00f5e470, 00f5cfc0, 00f5aed0, 01222c20, 01222990: lists, bit fields and hash slots, with the vectors in a few short loops
  in the middle (a box against the planes, two depth buffers' minimum), which can't be replaced on their own.
- 00f615f0, 00f60740: 4-wide throughout, but for 4 edges by 4 rows of a 4x4 tile, at positions made by adding up from the tile
  before. Eight lanes would only do two rows at once, for 8 KB of code to reconstruct and about 0.2 ms a frame in both.
