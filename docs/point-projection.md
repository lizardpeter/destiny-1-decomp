# Projecting individual points (P0193 and P0194)

The PS4 01.33 renderer uses two paths to project a world position. The
names below describe the functions' behavior. The build has no symbols.

| Address | Proposed name | Evidence |
|---|---|---|
| `008d3870` | `point_to_camera` | Reads four rows at offsets 0 through 0x30, transforms the input and sets W to 1. |
| `008d38c0` | `project_camera_point` | Reads the next four rows, projects the point and returns signed depth. Direct calls at `008a0dee`, `00a68cbb`, `00a68e7a` and `00a6af82`. |
| `01077d80` | `project_world_point` | Performs both operations in one call at `008d4044`. |

At `008d35a0` the context receives a pointer to the matrices. In the
two-call path at `00a68ca4`, the caller stores the camera result on
the stack and passes it to `008d38c0` at `00a68cbb`. The second such pair
is at `00a68e68` and `00a68e7a`. The replay checks that the combined
function returns the same 16 bytes as the original pair.

## Depth and projection

For finite camera Z within every lane of the tolerance at `01ac6320`,
the function replaces depth with the tolerance times the negative of
the vector at `01ac63d0`. Otherwise a positive depth is reflected.
Both operations use the runtime write mask at `01ac62a0`. The sign of
the projected depth is reversed for these two cases.

P0193 replaces the repeated infinity and NaN tests with an ordered
threshold test followed by a finite check on the near path. The original
computes magnitude as the maximum of zero minus Z and Z. Under FTZ
without DAZ, a negative subnormal can therefore produce zero. Clearing
the sign bit would miss that boundary.

The AVX2 projection computes the X and Y row contributions in one half
and Z and W in the other. The final addition preserves the original
grouping and NaN operand priority. A lane with sufficiently small
homogeneous W clears the divided result. The function restores the depth
sign and returns W equal to 1. P0194 uses this same projection after the
first transform. Keeping that first multiply four lanes wide reduced the
delay before testing depth. A prototype widening both transforms ran
slower than the original on Clang with negative Z.

## Verification

Run `python3 tests/replay/verify_point_projection.py /path/to/ps4-0133.elf --bench`.
The tests compare all result bytes, preserve the input and matrices, and
exercise signed zeros, infinities, NaNs, subnormals, threshold contacts,
nonuniform tolerances and arbitrary runtime masks. Removing the first
transform's W replacement failed case 0. Excluding equality from the
near test failed case 5. Removing the same W replacement from the combined
enhancement failed case 49. Case 48 targets negative subnormal depth
under FTZ. Floating-point status flags are outside this comparison.

GCC 14 and Clang 19 each passed 250,000 cases per mode for all four
combinations of FTZ and DAZ at both `-O2` and `-O3` with contraction off.
GCC also passed 50,000 per mode at `-O3` with undefined-behavior checks.
The source files cross-compiled for Windows x64 with LLVM-MinGW.

## Whole-call timings

The Linux benchmark rotates the order of original, faithful and enhanced
implementations across 51 samples. A sample contains 64 passes over 512
points using a fixed synthetic projection and warm data. The mixed batch
uses negative, positive and zero camera depths in proportions 8:7:1.
The table reports median paired original-to-enhanced ratios on a shared
AMD EPYC 9V74 VM. The two-call rows include the camera transform and the
dependent projection. Scheduling noise affects the measurements. Live
call rates and frame-time impact remain unknown.

| Path | GCC -O2 | GCC -O3 | Clang -O2 | Clang -O3 |
|---|---:|---:|---:|---:|
| Camera, −Z | 1.46× | 1.54× | 1.33× | 1.25× |
| Camera, +Z | 1.53× | 1.43× | 1.41× | 1.35× |
| Camera, mixed | 1.45× | 1.38× | 1.28× | 1.32× |
| World, −Z | 1.15× | 1.35× | 1.10× | 1.08× |
| World, +Z | 1.18× | 1.36× | 1.14× | 1.14× |
| World, mixed | 1.18× | 1.29× | 1.24× | 1.15× |
| Two calls, −Z | 1.12× | 1.18× | 1.23× | 1.15× |
| Two calls, +Z | 1.21× | 1.33× | 1.11× | 1.43× |
| Two calls, mixed | 1.18× | 1.27× | 1.13× | 1.10× |
