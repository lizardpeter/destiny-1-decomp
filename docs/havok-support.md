# Havok convex shape transforms (P0159)

The vtables at `019f45f0` and `01908e00` share two methods. The preceding RTTI
pointers identify hkpConvexTransformShape (`019f4690`) and c_havok_transform_shape
(`01908ea0`). The function and field names here are proposals.

- Slot `+0x50`, `00c826a0`, asks the child for the vertices selected by ID and
  transforms them in place. Each vertex keeps its original fourth lane.
- Slot `+0x68`, `00c829b0`, requests the child's sphere array, asks slot
  `+0x60` for its count and processes it backwards. The parent radius replaces
  the fourth lane. The returned pointer is the caller's output buffer.

Both loops reuse one set of quaternion and scale terms and process two points
in a 256-bit vector. For an odd vertex count the first point goes through both
halves of the register and only one point is written. This order matters for the
small batches tested here. Handling the single point last measured 0.88× for
three vertices. Processing it first measured 1.48–1.76×. The sphere loop
keeps its descending order, including when the source starts one point above
the output and each write feeds the very next read. That case runs one point
at a time.

## Verification

Run `python3 tests/replay/verify_havok_support.py /path/to/ps4-0133.elf --bench`.
Each method passed 30,000 cases against the original in both the faithful and
enhanced builds with Clang 19 and GCC 14. Cases cover counts from −2 through
64, child calls and their arguments, full output buffers with canaries, the
sphere return pointer, both overlap directions, denormal handling and NaN
payloads. An incorrect blend mask and a missing radius each failed the test.

For NaNs, the assembler's choice of encoding matters too. Clang 19 swapped
operands to use a shorter VEX prefix on some register combinations, even for
inline assembly. The ordered add and multiply helpers shared with
[collision transforms](havok-transform.md) force VEX3. A case with two
distinct NaNs reproduced the mismatch before this change.

## Offline benchmark

Linux, AMD EPYC 9V74, Clang 19.1.7, `-O2 -ffp-contract=off`, harness on base
`b4f21e0`. Each cell is the median of three runs, each using 61 interleaved
pairs of original and enhanced CPU timings. Child calls use the same stand-ins
on both sides. Vertices are copied into the output by the child. The sphere
source and destination are separate. Actual child work and point counts vary
by shape, and no gameplay timing was taken.

| Count | Vertex speedup | Sphere speedup |
|---:|---:|---:|
| 0 | 1.19× | 1.50× |
| 1 | 1.08× | 1.09× |
| 2 | 1.46× | 1.45× |
| 3 | 1.59× | 1.48× |
| 4 | 2.02× | 1.94× |
| 8 | 2.33× | 2.32× |
| 16 | 2.49× | 2.61× |
| 64 | 2.86× | 2.99× |
