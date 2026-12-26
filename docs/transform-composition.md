# Camera transform composition (P0166)

The 01.33 call graph has five direct call sites for `000a7d00`. Two are in
`008efab0`, which builds the view, and one is in player control at `0091b500`.
The number of calls per frame is unknown.

The 52-byte record holds a uniform scale, three basis columns and a translation.
Each 128-bit half of a register operates on one column. Loading one float before
each triple keeps the last load inside the record even when it ends at a page
boundary. The unused lane duplicates X during arithmetic. Results are stored
backwards because the stores overlap by four bytes.

The original reads both scales for the final product after writing the basis and
translation. That order matters when input and output partly overlap. The first
column also reverses two rows' multiply operands, which matters when both inputs
carry distinct NaNs. The implementation preserves both details.

## Checking the result

From the repository root, with the pinned 01.33 executable on Linux, run

```sh
python3 tests/replay/verify_affine_transforms.py "$EBOOT"
python3 tests/replay/verify_compose.py "$EBOOT" --bench
python3 tests/replay/run_geometry.py "$EBOOT" --only compose --stress --o3
```

The first command checks the faithful matrix routines. The other two check
the enhanced composition against the executable. They compare every byte
in a 256-byte arena, with random offsets for both inputs, exact and partial
output aliases, finite numbers, signed zeros, subnormals and NaN payloads.
One million cases matched under each compiler at -O3.

The benchmark uses 128 warm records and 81 pairs of 50,000 calls, alternating
which implementation runs first. Median original/enhanced process CPU time
ratios on an AMD EPYC 9V74 VM with -O2 and -ffp-contract=off were

| Compiler | Separate result | In place |
|---|---:|---:|
| GCC 14.2 | 2.24× | 2.24× |
| Clang 19.1.7 | 2.11× | 2.09× |

These are nanosecond-scale operations. A faster composition alone is unlikely
to change a frame appreciably unless a workload calls it many times.
