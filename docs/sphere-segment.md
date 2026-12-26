# Sphere exits along a segment

The calls at `0065b858`, `0065c7f6` and `0065cec7` pass a start point, an
object handle and a list to `0064e890`. The segment ends at the object's
bounding center, read from +0x60 (see [object bounds](object-bounds.md)).
`0064e680` appends spheres to the list. The capacity at `0065b826` is 64.
The function reads the current count through a pointer.

## Which root counts

With direction squared length a, twice the projection of start minus
sphere center onto direction b, and squared start distance minus squared
radius c, the discriminant is d = b² − 4ac. The executable requires a > 0
and d at least as large as each of the four negated tolerance values at
`01ac6320`. Small negative discriminants that pass are clamped to zero
before taking the square root.

The farther root must be in [0, 1]. A segment that enters a sphere
and ends inside it can therefore fail. The second test at `0064ea50`
also uses the farther root, checking far ≤ 0 together with near ≥ 0.
Since the reciprocal of 2a is nonnegative, ordered roots satisfying
this test have far equal to zero, already covered. Unordered comparisons
fail. P0163 skips the redundant root.

The first four tests stay scalar so early hits return immediately.
Lists shorter than twelve use this loop throughout. Longer lists start
with four through eleven scalar tests, leaving complete groups of eight
for AVX2. Each group transposes eight spheres, rejects discriminants
below the largest lower bound and skips the square root if none pass.
Any NaN tolerance rejects all candidates. The group can read past the
first hit within the declared list, so the list must be readable and
stable for the call. Replay checks the returned boolean only.

## Replay and timing

Run `python3 tests/replay/verify_sphere_segment.py EBOOT --bench`.
Both registrations matched the executable on 100,000 cases and 1,000
with mixed tolerances. These include invalid handles, empty lists,
zero-length segments, tangents, endpoints, signed zeros, infinities
and NaNs. Substituting the nearer root in the eight-wide test fails case 4.

Synthetic warm lists on a Linux AMD EPYC 9V74 VM, -O2, -ffp-contract=off.
Each cell gives Clang 19.1.7 / GCC 14.2 median speedup over the executable
across 61 paired samples with alternating order.

| Spheres | All miss | First hit | Last hit |
|---:|---:|---:|---:|
| 0 | 1.20× / 1.17× | — | — |
| 1 | 1.07× / 1.00× | 1.29× / 1.25× | 1.29× / 1.25× |
| 2 | 1.14× / 1.16× | 1.30× / 1.28× | 1.32× / 1.33× |
| 4 | 1.33× / 1.41× | 1.30× / 1.28× | 1.52× / 1.55× |
| 8 | 1.29× / 1.38× | 1.33× / 1.31× | 1.38× / 1.46× |
| 12 | 2.17× / 2.32× | 1.30× / 1.21× | 2.05× / 2.18× |
| 16 | 1.94× / 2.12× | 1.30× / 1.19× | 1.96× / 2.05× |
| 32 | 3.01× / 3.25× | 1.31× / 1.20× | 2.93× / 3.10× |
| 64 | 4.23× / 4.66× | 1.30× / 1.20× | 4.16× / 4.43× |

The benchmark also checks fourth and fifth hits where possible. The
fifth hit in a twelve-sphere list pays for the first vector group and
measured 1.10× / 1.16×. List lengths and hit positions in gameplay
are unknown. These timings measure a single query and cannot predict FPS.
