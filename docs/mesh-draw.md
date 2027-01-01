# Mesh instance filtering (P0158)

The enhanced mesh draw at `00845f10` tests flags in 32-byte AVX2 vectors. Adding 116 with unsigned
saturation sets the sign bit for every masked flag at least 12. A movemask and an inversion give a bit
for each potential draw. A reduction over these words tells the caller when it can skip every part tag.
The original scope, stencil restoration and transform block calls still run in this case.

A part with one instance can reject it directly from its flag byte. The original treats an instance
count of zero as one. The same rule applies here. Parts with longer runs still use the P0148 bit scan
and prefetch list. The device call sequence and matrix contents are checked against the original.

## Checks

Run from the repository root on an AVX2 host. The last two commands need the pinned PS4 01.33 image.
The benchmark also needs the baseline commit locally.

```sh
g++ -std=c++20 -O2 -Iinclude -Inative/gfx -Inative/src tests/replay/mesh_flags_test.cpp -o /tmp/mesh-flags
/tmp/mesh-flags
python tests/replay/verify_mesh_draw.py "$EBOOT"
python tests/replay/bench_mesh_draw.py "$EBOOT" fb576c2
```

The standalone test checked both pass masks at every size from zero through 2,048, including partial
words, all-hidden and all-eligible flags, and a single eligible last byte. All 32,784 cases passed. The
original, faithful and enhanced draw calls agreed for 20,000 replay meshes with 855,824 draws. The
fixture now reserves the context bytes at 0x15d1 and 0x15d4 and limits visibility edits to copied flags.

## CPU measurements

Linux, AMD EPYC 9V74, GCC 14.2, replay build at `-O2`. Each case uses 230 instances, one shared
material and stream, and the original stencil table. The percentage is the probability of passing the
flag mask, before stencil or material checks. Mixed parts have one instance half the time and one to
eight instances otherwise. Each revision draws the same warm mesh 1,000 times, alternating which
revision runs first across 101 meshes. The table shows the range of the median paired speedup across
three runs against the previous enhanced implementation at `fb576c2`.

| Instances per part | Flag probability | Speedup |
|---|---:|---:|
| 1 | 0% | 11.40–12.60× |
| 5 | 0% | 3.14–3.40× |
| 1 | 12% | 1.43–1.53× |
| Mixed | 12% | 1.13–1.17× |
| 5 | 12% | 0.99–1.01× |
| 23 | 12% | 0.99–1.02× |
| Mixed | 65% | 0.99–1.00× |
| 23 | 100% | 1.00–1.03× |

Longer and denser groups changed little. Some runs slowed by about 1%. The replay
recorders skip logging and hashing during timing. These measurements exclude real driver work and
do not establish the distribution of mesh types, overall frame time or FPS in gameplay.

## Filters and drawing together

The two additional modes below keep the device recorders silent as above and
exercise the complete mesh loop. They compare the previous enhanced draw
with the original filter against the new enhanced draw and filter together.
Pass 1 uses visibility. Pass 0 uses occlusion. Each mode uses a 65,536-byte
table, a random index and a single bit per instance. The benchmark sets
the filter entry before warming up and starting the timer.

```sh
python3 tests/replay/bench_mesh_draw.py "$EBOOT" fb576c2 visibility
python3 tests/replay/bench_mesh_draw.py "$EBOOT" fb576c2 occlusion
```

The following speedups span GCC 14 and Clang 19, each taking the median of
three runs of 101 paired samples at `-O2` on the same AMD EPYC 9V74 VM.
Each sample uses 1,000 calls. Eligibility is the flag probability before filtering.

| Instances per part | Eligible | Visibility | Occlusion |
|---|---:|---:|---:|
| 1 | 0% | 6.07–6.37× | 6.55–7.32× |
| 1 | 12% | 1.55–2.14× | 1.58–1.97× |
| Mixed | 12% | 1.50–1.70× | 1.52–1.64× |
| Mixed | 65% | 1.31–1.33× | 1.17× |
| 23 | 100% | 1.22–1.23× | 1.12–1.13× |

The replay independently checks draw traces with both live filters over 2,048
meshes and 102,236 draws. These measurements exclude device and GPU work.

P0173 rejects a negative or over-2,048 flag count before touching the device.
Limiting only the copy left both filters reading the original count from the
mesh (B0360). No such mesh has been observed in gameplay. The standalone
test checks both affected passes and all valid flag counts.

## Repeated meshes in one draw (P0236)

The game draws each object of a repeated mesh by itself: the same buffers, material and state, and 64 bytes of constants with its
matrix. In a patrol's frame 8,800 of 13,100 draws are of that kind, in rows of up to 41. The enhanced mesh draw hands such a row over
in one call (`native_draw_indexed_matrices`), the matrices in a row. Mostly each object is a part of its own, so what the parts say is
compared (stream, material, stencil, no stream of the object's own), not which part it is.

The renderer makes it one draw of n instances if the vertex program allows it (`gcn::Result::reads_matrices`): it reads the matrix at
known places within its 64 bytes, and its output depends on the instance's number in no other way, neither through v3 nor through a
vertex input that goes by it. Such a program is converted to read instance i's matrix at i * 64. 400 of the vertex programs qualify,
the busiest ones of a patrol among them. Any other program gets the draws one by one, as before.

Earth patrol, one place, switched while running (an Intel VM with two cores, the GPU's work left out):

| | One by one | Together |
|---|---:|---:|
| draws of a frame | 13,107 | 8,986 |
| of them into the sun's shadow maps | 7,861 | 4,614 |
| million triangles | 7.0 | 7.1 |
| recording on the engine's threads | 11.3 ms | 9.7 ms |
| frames a second | 82 | 89 |

The picture is the same but for what moves. Not measured: a real driver, where a draw costs more. Direct3D 12 has the same path; its
shader package must be made again for it (version 3), and it was not run.
