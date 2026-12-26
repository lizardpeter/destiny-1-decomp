# Stored and attached animation ranges

The PS4 01.33 component stores arrays of consecutive transforms alongside
ranges that need [skeleton composition](bone-chain.md). The names here
are proposals. Two complete pose builders show how the data fits together.

| Address | Role | Evidence |
|---|---|---|
| `0031d520` | Build world pose | Calls `0031cb10` at `0031d604` and `0031d650` at `0031d616` |
| `0031d9a0` | Build local pose | Calls `0031dad0` at `0031da84` and `0031d650` at `0031da96` |
| `0031d290` | Transform a stored range | Called by `0031cb10` at `0031cb5e` |
| `0031cb10` | Resolve a linked world range | Record `01919908` shares key `ac9440c2` with [world mapping](world-bones.md) at `01919bf0` |
| `0031dad0` | Resolve a linked local range | Copy at `0031db80`, attachment at `0031dce4`, forward at `0031deb3` |

The builders snapshot up to five four-byte descriptors. Even list IDs
select a 24-byte descriptor in the array relative to component +0x38.
Odd list IDs take their start and length from the array relative to +0x48.
When a provider returns false, the builder passes the entire destination
pose to the chain filler. Earlier bones then supply the parents. Only the
low two flags are set in the executable. The providers and chain filler
ignore the others. Longer lists are outside the tested contract.

## Root selection and ordering

`0031d290` uses the supplied start minus the stored start as a signed
index. An odd list or null final address returns false. A valid empty
range succeeds. The root depends on the selector.

| First-person bit 0 | Additional bit | Root |
|---|---|---|
| Clear | Bit 3 clear | Component +0xc0 |
| Clear | Bit 3 set | Object +0xd0 using the low 13 handle bits |
| Set | Bit 1 clear | Component +0xe0 |
| Set | Bit 1 set | Transform pointed to by `02689940` |

Both linked providers follow a tag and offset when the first-person
selector and link are present. They add the list and bone offsets modulo
256 before continuing. When component flag 2 is set, they instead use
the current component's stored transforms with a root computed by the
executable at `0031ce30` (world) or `0031df30` (local). These two helpers
remain unreconstructed. On the local linked path, `0031dbc0` assembles a
temporary range list that is never subsequently read. The reconstruction
omits that temporary and follows the links iteratively.

P0185 and P0190 apply a common root to two bones per AVX2 operation.
The composition keeps the order of products in the original, including
the local position multiplied by the rotation coefficient. A single
last bone is replicated and only the low result is written. A forward
overlap with the source needs sequential updates. An unusual fourth-lane
mask also uses the faithful bitwise calculation.

Plain local copies have the disjoint-buffer contract of the original
`memcpy`. Four unaligned vectors move four transforms. Long copies with
a destination at 16 modulo 32 move both 16-byte ends separately so the
middle's 32-byte stores cannot straddle cache lines. A prototype without
this step measured as low as 0.80× at 108 bones on Clang. The full pose
builders use ordinary engine dispatch to reach the registered providers
and chain filler.

## Verification

Run `python3 tests/replay/verify_stored_bones.py EBOOT --bench`.
The test binds the image's memcpy import to the host implementation.
It checks all 256 copy counts for all four source/destination alignment
pairs, then 20,000 ranges plus 500 zero-mask cases **per provider**.
The inputs cover all four roots, two-level links, attachments, missing
ranges, signed offsets, extreme floats, NaN payloads, odd tails and
overlapping world output. The entire output allocation is compared.
GCC 14 and Clang 19 also matched 100,000 ranges per provider in each
of the four denormal modes at `-O3`. The standard suite passed GCC
undefined-behavior sanitization.

* The executable's `00325650` builds 1,000 pose records. A synthetic
  component supplies its range and count functions. Original, faithful
  and enhanced callbacks alternate at slot +0x108.
* Another 1,000 world and 1,000 local jobs compare `0031d520` and
  `0031d9a0` against their reconstructions with original callees and
  against the same loop with AVX2 providers and chain filler. Inputs
  use zero to five ranges and a mix of short chains and siblings.
* Duplicating the low input in a pair failed `0031d290` case 1.
  Swapping the quaternion-w product failed zero-mask case 6. Dropping
  the first-person bit failed `0031cb10` zero-mask case 2. A one-byte
  short final copy failed the alignment sweep. Skipping the first
  skeleton range failed world job 0.

## CPU timings

Each cell gives paired median speedups over the original with Clang
19.1.7 / GCC 14.2 on an AMD EPYC 9V74 Linux VM, `-O2 -ffp-contract=off`.
The probe alternates execution order over 51 samples of 200 warm calls.
The local copy comparisons use identical alignment in each timed pair.
The first column of timings includes the executable's complete
`00325650` job with three stored ranges. The remaining columns time
`0031dad0` alone, varying alignment independently of call order.

| Bones | Full world job | Local copy | Local two links | Local attachment |
|---:|---:|---:|---:|---:|
| 8 | 1.37× / 1.31× | 0.95× / 1.08× | 1.37× / 1.64× | 1.50× / 1.58× |
| 25 | 1.68× / 1.66× | 1.28× / 1.42× | 1.29× / 1.42× | 1.84× / 1.88× |
| 40 | 1.85× / 1.89× | 1.14× / 1.17× | 1.29× / 1.31× | 1.99× / 2.07× |
| 108 | 2.10× / 2.19× | 1.06× / 1.17× | 1.20× / 1.28× | 2.16× / 2.28× |

These full builder timings include two stored ranges separated by a
skeleton range. The optimized loop receives resolved AVX2 function
pointers, so the timing excludes runtime entry patch overhead.

| Callback | Bones | Plain | Two links | Attached |
|---|---:|---:|---:|---:|
| World | 40 | 1.52× / 1.79× | 1.60× / 1.74× | 1.52× / 1.54× |
| World | 108 | 1.73× / 1.81× | 1.74× / 1.83× | 1.63× / 1.83× |
| Local | 40 | 1.49× / 1.53× | 1.72× / 1.77× | 1.63× / 1.82× |
| Local | 108 | 1.49× / 1.53× | 1.60× / 1.65× | 1.73× / 1.78× |

A plain eight-bone copy on Clang was slightly slower. Live range sizes,
the fraction of attached poses and the effect on frame time are unknown.
