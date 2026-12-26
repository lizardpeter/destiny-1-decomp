# Visibility record filtering (P0188)

The job at `0083ceb0` packs its six view planes into two groups of four,
repeating plane 5 in the final two slots. It dispatches three spans of
64-byte records to `0083d2c0` at `0083d163`, `0083d1c3` and `0083d222`.

| Span in scene | Input to selection | Counted in job total |
|---|---|---|
| +0xa8 | Original centers | Yes |
| +0xc0 | Centers shifted along the view direction when plane tests are active | Yes |
| +0xd8 | Channel and layer tests only | No |

Each passing record attempts insertion into the second list and sets
bits in the output at `+0x5c0 + group`. The returned count includes
objects that pass the filters even when the list is full, the ID is
invalid or the distance check fails. The third span updates the list
and group bits, even though its return value is discarded.

## Dispatch and AVX2

The jump table at `0083e468` uses four bits. Bit 3 enables the packed
bounds test. Below 8, all other options are ignored. With bit 3 set,
bit 2 shifts the center using a per-record scale, bit 1 adds the
channel query at `007c9830` and bit 0 adds the occlusion query at
`00f52740`. The filter checks the channel byte and low 19 layer bits
before touching the bounds data.

The enhanced loop prepares the eight plane coefficients and their
extent factors once, after the first qualifying record. It shares the
AVX2 test with [the single-object path](packed-render-bounds.md).
The unshifted and shifted loops keep list insertion, occlusion and
group updates in input order.

Without plane or channel filtering, eight consecutive layer matches
with valid IDs and room for eight items can share one eye lookup.
The loop transposes eight centers and evaluates the camera distance
in eight lanes. Each lane keeps the original sum and reciprocal-root
correction. The loop uses the same [distance thresholds and counter
updates](visibility-append.md) as ordinary insertion. On the first
partial batch, it processes the rest of the span one record at a time.
Scanning repeatedly for full batches or gathering every layer word
cost more in sparse scenes.

## Differential checks

Run `python3 tests/replay/verify_visibility_records.py "$EBOOT" --bench`
on Linux. The standard replay runs three sets of 10,000 spans and
10,000 jobs each.

1. Compare with the unmodified executable using an empty occlusion buffer.
2. Bind the same enhanced packed test and insertion functions into the
   executable. Compare both loops, then compare 205 three-span jobs with
   the original and enhanced filter entry points. Check the entire job
   output and guarded item allocation before timing. Another 123 jobs
   hold the filter constant and switch the [active depth query](occlusion.md).
   The original entry lookup resolves a valid handle through a small pool.
3. Supply deterministic entry liveness and extra-count results, record
   every occlusion box and channel call, and exercise both outcomes of
   occlusion. Verify event order, box coordinate bits, list headers,
   items, counters, group bits and reported totals.

At `-O3`, GCC 14 and Clang 19 each passed 50,000 spans and 50,000 jobs
per phase in each of gradual, FTZ, DAZ and combined modes. A GCC UBSan
run passed at the same case count. Dropping the second span's return
count, using Y in place of Z in the squared distance, checking only
plane 0 and counting occlusion failures each failed a differential test.

## Whole job timings

AMD EPYC 9V74 Linux VM, synthetic jobs with 256 records per span,
41 paired samples of 80 calls each. Each cell is the median of three
runs, alternating call order and measuring process CPU time. The
baseline runs the executable job and loop with P0179 and P0187 active.
The comparison runs the reconstructed job with P0188, retaining the
same insertion implementation. These jobs have no active occlusion
buffer. The game distribution of passes, layers and record counts is unknown.

| Job layout | GCC -O2 | GCC -O3 | Clang -O2 | Clang -O3 |
|---|---:|---:|---:|---:|
| Centers inside | 1.12× | 1.19× | 1.09× | 1.11× |
| Centers outside, third span still submits | 1.46× | 1.60× | 1.74× | 1.77× |
| Mixed | 1.32× | 1.33× | 1.38× | 1.43× |
| One in eight matches the channel | 1.32× | 1.30× | 1.35× | 1.40× |
| One in eight matches the layer | 1.13× | 1.09× | 1.27× | 1.17× |

For the isolated 1,024-record span with no plane tests, dense batches
ran 1.43–1.77× faster. The sparse-layer span alone ranged from 0.86×
to 1.10×. The job measurements include all three spans. Neither test
measures in-game FPS.
