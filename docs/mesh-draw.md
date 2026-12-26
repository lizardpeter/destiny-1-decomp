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
