# The hash of a package block (P0223)

The [file async device](file-async.md) checks each compressed block it reads: its `file async hash block` job
(`00080e20`) compares the block's SHA-1 with the package's [block table](tiger-package-format.md). The hash is
`00084fb0`, over the 64-byte block function `00085180`. Neither has another caller. Names are made up.

Both originals are plain scalar code. The digest lies behind the data pointer (`BlockHash`), as five words with the most
significant byte first. A null pointer leaves it alone. The size is 32 bits.

## The override

`00084fb0` hashes all whole blocks in one call, then the padded end. There are two ways through the blocks:

- **SHA instructions**, where the CPU has them (CPUID leaf 7, EBX bit 29).
- **AVX2** elsewhere. The message schedules of two blocks are computed side by side, one to each half of a vector.
  From word 32 on the recurrence is taken twice, `w[i] = rol(w[i-6] ^ w[i-16] ^ w[i-28] ^ w[i-32], 2)`, so four words
  of a block no longer depend on each other. The rounds are scalar, since each needs the one before.

The project's baseline (Haswell, Zen) has AVX2 but not always the SHA instructions, so both are needed.
The choice is made once, at the first hash.

The override does not call `00085180`, which stays as it is with no caller left.

## Verification

`python3 tests/replay/verify_block_hash.py EBOOT --bench` compares 20,000 cases with the executable:

- 0 to 8 whole blocks from an arbitrary state, for the faithful block function and each of the two ways by name
- `00084fb0` for every size from 0 to 1,023 and others up to a whole 256 KiB read buffer, with the bytes around the
  digest, null data, and data that ends at a protected page

It also checks the executable's digest against Python's SHA-1. GCC 13 and Clang 18 pass at `-O2` and `-O3`. A wrong
rotation in the schedule, a wrong round constant and a wrong limit for the second padding block each fail. On a CPU
without the SHA instructions the test says that way was not tested.

## CPU timings

Thread CPU time on an Intel Xeon VM at 2.1 GHz, Clang 18 `-O2`: medians of 31 rounds in rotating order.

| Bytes | Original | AVX2 | SHA instructions |
|---:|---:|---:|---:|
| 64 | 173 ns | 106 ns, 1.64× | 41 ns, 4.23× |
| 4,096 | 11,448 ns | 5,771 ns, 1.98× | 2,595 ns, 4.42× |
| 262,144 | 726,525 ns | 369,814 ns, 1.96× | 165,842 ns, 4.39× |

With GCC 13 at `-O2` AVX2 came to 1.66× at 256 KiB, the SHA instructions to 4.33×.

This work happens while the game loads and streams. In a patrol profile of 2026-12-25 (12 ticks to a frame) the
block function was 1.0% of all CPU samples. Loading has not been timed with the override.
