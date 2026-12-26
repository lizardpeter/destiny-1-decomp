# Havok transform composition (P0192)

The PS4 01.33 call graph has 37 direct calls from 30 functions to
`00c32d80`. One appears at `00c82009` in the hkpConvexTransformShape
bounds query. It passes the same scratch transform for the right operand
and output after constructing it from the shape's quaternion and position.
The related post-multiply method at `00c32e60` has three direct sites
at `00225148`, `0085a61e` and `0085a66d`. Both names are proposals.
These static counts do not measure call frequency.

## Arithmetic and aliasing

Both methods multiply the left basis by each right column. For each lane
the original sums the x and y products before adding that sum to the z
product. Even the fourth component of each basis column is computed.
The last column adds the left position. The two instructions at
`00c32e48` and `00c32efe` have opposite operand orders, which changes the
selected payload when both operands are NaNs. Both builds keep that order.

The original snapshots the left basis and right position, writes the z
column and then walks backward through y and x. The enhanced functions
process x and y together in AVX2 except when the output begins one column
before the right input. There each store changes the next input column.
The replay sweeps all input shifts relative to the destination in 16-byte
steps, including both inputs equal to the output. A draft using separate
structure fields instead of array columns let GCC hoist a y component
read past the z store and failed case 6.

In the general product, keeping z and position separate allows the next
call to read those two stores independently when it reuses the result
as the right operand. An early prototype loaded both with one 256-bit
read and ran at 0.59–0.63× the executable's throughput in that chain.
In the in-place post-multiply the left side accumulates, so the enhanced
method also rotates z and position together.

## Verification and CPU timings

Run `python3 tests/replay/verify_havok_product.py /path/to/ps4-0133.elf --bench`.
Both methods passed 500,000 cases each at `-O3 -ffp-contract=off` for
each combination of GCC 14 or Clang 19 and gradual, FTZ, DAZ or combined
denormal handling. The probe compares every byte in the test arena.
Forcing the general position operand order on the in-place method failed
case 2. Eliminating the shifted-overlap path failed case 6.

On an AMD EPYC 9V74 Linux VM each cell is the median of three runs of
81 paired timing rounds. Each round alternates execution order and
measures 30,000 products. Ratios divide executable time by enhanced
time. The first three workloads cycle through 64 warm destinations.
The last two repeatedly feed the same result into the next call.

| Workload | GCC -O2 | GCC -O3 | Clang -O2 | Clang -O3 |
|---|---:|---:|---:|---:|
| Separate destination | 1.054× | 1.175× | 1.097× | 1.183× |
| Right operand as output | 1.137× | 1.227× | 1.063× | 1.229× |
| In-place post-multiply | 1.450× | 1.246× | 1.194× | 1.077× |
| Right-operand chain | 1.005× | 0.992× | 1.077× | 1.078× |
| Post-multiply chain | 1.047× | 1.038× | 1.053× | 1.035× |

The right-operand chain was essentially unchanged on GCC. These CPU
tests do not include gameplay, rendering or frame-time measurements.
