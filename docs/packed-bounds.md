# Enclosing an oriented box

The static call graph for 01.33 contains one direct call to `000a4520`, at `001f7a68`
in `001f6fb0`. It is in a loop over 80-byte records, in case 4. The caller builds
one oriented box with `000a44c0`, encloses it, then unions the low and high corners
with its running bounds. Its center has w set to one. The frequency of case 4 has
not been measured in a gameplay trace.

Two AVX2 experiments were compared with the original and the faithful reconstruction
on an AMD EPYC 9V74. Computing corner pairs but preserving the eight dependent min
and max updates was slower than the original. The second experiment computed
extrema by selecting the smaller or larger signed offset at each of the three
successive, rounded steps, in x, y, z order. An AVX2 check routed zeros, subnormals
and nonfinite endpoints through the original ordered eight-corner calculation.
Computing the sum of the three absolute offsets first failed replay on the first
test case.

The second experiment matched 300,000 synthetic cases against the executable on
Clang 19 and GCC 14, including mixed mask and initial bounds, arbitrary float bits,
denormal modes and outputs overlapping the input. CPU timings below simulate the
call plus the union, over 64 warm boxes and 121 interleaved measurements of 30,000
calls each. Ratios compare paired timings against the executable.

| Compiler | Flags | Regular boxes | All centers and axes have w = 0 |
|---|---|---:|---:|
| Clang 19 | -O2 | 1.10× | 0.76× |
| GCC 14 | -O2 | 1.01× | 0.71× |
| Clang 19 | -O3 -fno-omit-frame-pointer | 1.25× | 0.74× |
| GCC 14 | -O3 -fno-omit-frame-pointer | 1.47× | 0.82× |

These timings exclude constructing the boxes and all other work in the caller.
On this host the ordinary case saved at most a few nanoseconds per call. Measure
case 4's call volume and the share of exceptional endpoint values before changing
the production path. If this work is significant, batch boxes at the caller.
