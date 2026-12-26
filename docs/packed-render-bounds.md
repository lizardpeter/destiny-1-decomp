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
