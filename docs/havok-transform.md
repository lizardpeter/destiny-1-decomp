# Havok collision transforms

The leaf at `00c975c0` follows a chain of transform shapes. Each link writes a child body
and its motion, then uses that motion as the parent for the next link. The names of the
function and fields are ours.

The type byte at shape offset `0x0c` must be 14. In the 01.33 image, the enum entry at
`019f61e0` has value 14 and its name points to `016a3754` (TRANSFORM). Entry 14 of the
table at `019f5188` points to `016a1e70` (hkcdShapeType::TRANSFORM). The static call graph
has 17 direct calls from eight functions, including two in `00cb6d80`, one per body.

Callers supply a separate scratch body (32 bytes) and motion (176 bytes) for every
transform in the chain. For example, `00cb6d80` supplies four slots per side and sets
ECX to 4. The leaf never reads ECX. Both implementations preserve this caller precondition.
On an empty chain the result is the input body and the flag stays untouched.

## Paired calculations (P0157)

The original already uses 128-bit vectors. The AVX2 implementation packs two columns
into each 256-bit vector and computes both quaternion products together. It keeps
the dot products for the local center and the link order unchanged. When both inputs
are NaNs, swapping a multiply or add's operands can change the payload. The arithmetic
helpers preserve the original instruction operand order even with optimizers enabled.

Run `python3 tests/replay/verify_havok_transform.py /path/to/ps4-0133.elf --bench`.
The test runs 100,000 chains of depth 0 through 4 against the pinned executable and
checks the returned pointer and every byte of the output, including padding, the flag
and an unused slot. The inputs cover finite values, random float bit patterns and
special values, with denormals flushed or preserved. Both implementations passed on
Linux with GCC 14 and Clang 19. Changing a quaternion blend mask or dropping the
motion's last float caused the corresponding test to fail.

## Offline timing

The benchmark alternates the order of the original and paired functions, calling each
25,000 times on 16 prebuilt chains at each depth. It reports median process CPU time
and the median of 151 paired original/enhanced ratios. The table shows the ratios
from three runs on an AMD EPYC 9V74 with Clang 19.1.7, `-O2 -ffp-contract=off`, using
the replay harness on base `fb576c2`.

| Chain depth | Run 1 | Run 2 | Run 3 |
|---|---:|---:|---:|
| 0 | 1.00× | 1.00× | 1.03× |
| 1 | 1.25× | 1.23× | 1.22× |
| 2 | 1.22× | 1.27× | 1.26× |
| 3 | 1.29× | 1.28× | 1.30× |
| 4 | 1.26× | 1.31× | 1.31× |

Absolute timings varied considerably on this shared host. An earlier measurement using
longer batches and separate medians even showed a 0.90× result for two links in one run.
The tighter pairing reduces the time between measurements. The distribution of chain
lengths and the cost of this function during gameplay remain unmeasured.
