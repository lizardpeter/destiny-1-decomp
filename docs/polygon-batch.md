# Polygon queries (P0165)

Four reconstructed entry points perform horizontal crossing tests in world geometry.
The addresses below are from the pinned PS4 01.33 image. They establish actual callers,
but do not tell us how much CPU time those callers take in a frame.

| Query | Call-site evidence |
|---|---|
| `00093220` strided containment | `00093406` calls it first from the polygon radius query with a 16-byte stride. Callers of the radius query include `0020034f` and `0020a82f`. |
| `000a3cc0` winding | `002001f4` tests a polygon collected in a six-vector local buffer. `0020a0be` and `0020a0d4` test two endpoints against the same polygon. |
| `000a3e40` winding with margins | `00235d32` submits three vertices at a time inside a triangle loop. |
| `000a4020` box against an extruded polygon | `0023616f` passes the vertex array, count and replicated height. |

Each half of an AVX2 vector handles one edge, preserving all four tolerance lanes.
A pair with no possible crossing skips the expensive side and distance tests.
The floating-point sum still adds and subtracts contributions in edge order.
The signed integer winding advances the closing edge to the front and retains
the original 32-bit offset multiplication for negative and zero strides.

The prism query's four attempts use the same corner (B0326). The enhanced
query reuses the first result. A box with only a different corner inside can
still miss, as it does in the original. There is no geometry correction here.

## Replay

Run `python3 tests/replay/verify_polygon_batch.py /path/to/ps4-0133.elf --bench`.

The enhanced implementations matched all 555,465 comparisons per compiler
with GCC 14 and Clang 19. The harness reuses the packed-mask and prism fixtures,
then adds 20,000 polygons per set of constants with arbitrary float bit patterns,
repeated vertices, counts from −2 through 128 and strides of 0, ±16 and ±32.
It tests the mapped constants, synthetic nonzero length and winding thresholds
and per-lane constants. Separate mutations of each returned result were detected.
The checks cover returned masks and booleans. Skipping non-crossing edges may
change floating-point exception flags, which are outside the comparison.

## CPU benchmark

AMD EPYC 9V74, Linux, `-O2 -ffp-contract=off`. Each entry is the range across
GCC 14 and Clang 19 of the median paired speedup over the original function.
The test alternates the order of 101 pairs of 1,000 warm calls with regular polygons
on the unit circle. Nearby points are sampled in the enclosing square. The
outside point is (10, 10). The synthetic sign, winding and squared-distance
constants are −1, 0.00001 and 1e−10 respectively. The prism overlaps in Z.

| Query | Vertices | Nearby | Outside |
|---|---:|---:|---:|
| Winding | 3 | 1.22–1.27× | 1.92–2.46× |
| Winding | 6 | 1.50–2.00× | 2.80–3.66× |
| Winding with margins | 3 | 1.54–1.58× | 2.33× |
| Box/prism | 3 | 2.94–3.57× | 5.35–5.93× |
| Box/prism | 6 | 1.56–1.79× | 7.45–7.64× |
| Strided containment | 3 | 0.98× | 1.22–1.35× |
| Strided containment | 6 | 1.17–1.19× | 1.59–1.92× |

Strided containment was about 2% slower for nearby triangle queries. It reached
1.51–1.53× on nearby 16-vertex polygons. The large prism miss gain includes
eliminating the redundant retries. No gameplay FPS measurement is implied.

## Subnormal crossing boundary (P0180)

The instruction at `000a3ce2` adds a zero margin to the point's Y coordinate
for the upper crossing bound. The lower bound uses the input directly.
With flush-to-zero enabled and denormals-are-zero disabled, a subnormal input
survives the load but the addition produces zero. Clang 19 could fold the
addition into a direct comparison in both reconstructions. Both now use the
ordered add helper.

The focused three-vertex fixture checks all four floating-point modes against
the original and restores MXCSR afterward. To repeat the larger case that
exposed the difference, run the following command from the repository root.

```sh
python3 tests/replay/run_geometry.py "$EBOOT" --only polygon_batch --o3 --stress --cxx clang++ --denormals ftz
```
