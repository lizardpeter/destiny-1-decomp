# Packed renderer bounds (P0179)

The visibility work in `0083ceb0` calls `0083d2c0` at `0083d163`,
`0083d1c3` and `0083d222`. That function tests bounds via `00832ab0` at
`0083d927`, `0083d9fb`, `0083db57`, `0083dc2b`, `0083de0b`, `0083df52`,
`0083e12b` and `0083e272`. For example, the loop starting at `0083d8f0`
checks two visibility masks, tests the current bounds, submits a passing
item via `00837530` and advances 64 bytes at `0083d976`. These static
sites establish the data layout. Their frequency per frame is unknown.

## Arithmetic

This function receives eight planes already packed into two groups of four.
The AVX2 function joins corresponding X, Y, Z and offset columns, then tests
all eight planes together. It preserves the original grouping
`z + (y + (x + offset))` for center distance and `(x + y) + z` for projected
extent. The six-plane function at `00832a00` uses different groupings.
Each axis uses `max(0 - n, n)` before multiplication by its extent. The
radius remains the second argument to the minimum, including for unordered
inputs. A lane rejects only if this capped projection is strictly less
than zero minus the distance. A single movemask detects any such lane.
This avoids the original horizontal mask reduction. The function returns
the same boolean result. Floating-point status flags may differ.

## Replay

Run `python3 tests/replay/verify_packed_render_bounds.py /path/to/ps4-0133.elf --bench`.
The probe checks both versions against the executable and verifies that the
inputs stay unchanged. It exercises every lane individually, both choices
of projection cap, exact contacts and one-ULP offsets, cancellation, signed
zeros, subnormals, infinities, NaNs and arbitrary float bits. Changing
rejection to include equality fails case 8. Adding the offset last fails
case 48.

GCC 14 and Clang 19 each passed 500,000 cases in each of the four
combinations of flush-to-zero and denormals-are-zero at both `-O2` and
`-O3`. Both sources also cross-compiled for Windows x64.

## Timings

Linux on AMD EPYC 9V74. Each sample times 100 sweeps of 512 records at
64-byte stride, testing a cube with two extra passing planes. The order
of original, faithful and enhanced functions rotates across 101 samples.
The table reports the median paired ratio of original to enhanced time.

| Distribution | GCC -O2 | GCC -O3 | Clang -O2 | Clang -O3 |
|---|---:|---:|---:|---:|
| Visible | 1.95× | 1.94× | 1.72× | 1.61× |
| Reject first | 1.93× | 1.92× | 1.88× | 1.92× |
| Reject last | 1.94× | 1.96× | 1.60× | 1.78× |
| Mixed | 1.98× | 1.96× | 1.68× | 1.70× |

On GCC at `-O3`, a mixed test took 8.73 ns in the executable, 7.50 ns
in faithful code and 4.49 ns in the enhanced function. These isolated
measurements do not establish a frame-time improvement.

## Bounds followed by interval clipping (P0186)

The related `00832c10` receives a 256-byte volume. It appears in three
calls in 01.33. At `008adf32` the result controls a bit in a visibility
mask. In `008b3980` the masked loop calls it at `008b3f65`, and the
unmasked loop at `008b421a`. Both advance the bounds by 96 bytes and
write one result byte. The volume comes from the shadow view's index at
`008b3a44` and starts at offset `0xc0` in a record of stride `0x1c0`.

The setup at `008926b0` transposes twelve planes into three groups of
four at `00892fe9` through `00893124`. The last six normals also supply
their dot products with the direction at `+0x188e0`. The first of these
six products appears three times in the first group. At `00892f1f` and
`00892fc4` the writer generates parallel masks where the absolute dot
product is less than `1e-7`. It also stores reciprocals, including for
parallel lanes.

1. Test the first six planes as in `00832ab0`. Reject on a strict
   separation. Preserve the two remaining distances for clipping.
2. Add the sphere radius to all six clip distances. A parallel plane
   rejects a nonpositive result. Negative reciprocals give lower limits
   and positive reciprocals give upper limits. Exclude parallel lanes
   from these limits. Reject an empty interval, including contact, or a
   nonpositive upper limit.

The enhanced path keeps the first eight distances in one AVX2 register
and uses two of them again in the second stage. The interval reduction
retains the original min/max operand order and checks every lane, since
unordered inputs can produce different endpoints across lanes. The
producer writes complete masks. Partial masks in stress tests can expose
individual NaN payload bits and a subnormal complement in the final
comparison. Keeping the packed arithmetic ordered and the last comparison
floating-point preserves the result even in these cases. As with P0179
the test verifies the output and input storage, excluding status flags.

### Checks and measurements

The same replay command above tests both functions. GCC 14 and Clang 19
each passed 500,000 cases per function for each of four FTZ/DAZ settings
at both `-O2` and `-O3` with contraction off. Applying all eight first-stage
mask bits failed case 84. Accepting equal interval endpoints failed case
78 and accepting a touching parallel plane failed case 42. Relaxing the
order of the first distance operations failed case 9471 on GCC 14.

Synthetic records use the observed 96-byte stride with a cube of half
width 32 and a clipping cube of half width 10. The direction is +X. The
mixed workload includes about half visible records with the rest split
across the three rejection types. On a shared AMD EPYC 9V74 Linux VM,
101 rotating samples each timed 100 sweeps of 512 objects. Values are
median paired ratios of original to enhanced CPU time.

| Distribution | GCC -O2 | GCC -O3 | Clang -O2 | Clang -O3 |
|---|---:|---:|---:|---:|
| Visible | 1.60× | 1.52× | 1.24× | 1.19× |
| Rejected by bounds | 2.21× | 2.50× | 1.32× | 1.55× |
| Rejected by parallel plane | 1.43× | 1.65× | 1.19× | 1.21× |
| Interval behind origin | 1.44× | 1.65× | 1.19× | 1.22× |
| Mixed | 1.55× | 1.57× | 1.26× | 1.23× |

The distribution and total frame cost in gameplay remain unmeasured.
