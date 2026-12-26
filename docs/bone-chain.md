# Filling a pose from a skeleton

The animated component can leave a range of bones to be worked out from its skeleton.
For example, `0031d9a0` asks `0031dad0` for a range. If the answer is false, it calls
`0031d650` with the skeleton, range and start of the complete output pose.
Other calls are at `0031d616`, `0031e976`, `0031ea25` and `0031ee56`.
This step constructs a pose. The later [interpolation between ticks](frame-scheduler.md)
works on a copy for drawing.

Names are proposals. The tag fields at +0x90, +0xa0 and +0xb0 are relative offsets to
16-byte links, reference transforms and inverse transforms. In each link the signed word
at +4 indexes the parent. For bone i with parent p, the two products, in order, are

1. Combine inverse[p] and reference[i] to get the pose relative to the parent.
2. Combine output[p] and that relative pose to get output[i].

P0160 does the first product on a pair of bones in a 256-bit register. It does the second
product in parallel too if the second bone does not depend on the first. Otherwise it
feeds the first result into the second calculation. An odd last bone is duplicated
inside the register and only one transform is written. The output pose is separate
from the skeleton's read-only tag data, as it is in the callers.

Both implementations keep the original operand order, including the reversed product
at `0031d953` compared with `0031d7be`. Which NaN survives depends on that order.
The PC path uses fixed blends when `01ac62b0` selects the fourth lane. Other masks use
the faithful bitwise calculation.

## Replay and timing

`python3 tests/replay/verify_bone_chain.py EBOOT` compares the full pose buffer of each
implementation to the executable for 20,000 synthetic ranges with the fourth-lane mask
and 500 with the mask zero. Cases include wrap past bone 255, signed indices, zero or
odd counts, earlier, later and self references, infinities and distinct NaN payloads.
Disabling forwarding in the PC implementation fails case 3 at bone 44.

`python3 tests/replay/bench_bone_chain.py EBOOT` runs 51 pairs of timed samples on warm
data, alternating order. The table gives the median of the paired ratios of original
to enhanced time on Linux, AMD EPYC 9V74 VM, Clang 19.1.7, -O2, -ffp-contract=off.
The fixture sets the fourth-lane mask and 0.5 for the rotation coefficient.

| Bones | Siblings | Binary tree | Chains of four | One chain |
|---:|---:|---:|---:|---:|
| 4 | 1.82× | 1.59× | 1.50× | 1.47× |
| 8 | 1.84× | 1.74× | 1.53× | 1.52× |
| 25 | 1.90× | 1.85× | 1.51× | 1.48× |
| 40 | 1.99× | 1.97× | 1.54× | 1.50× |
| 128 | 2.01× | 1.99× | 1.53× | 1.53× |

One bone measured 1.02×. These numbers describe this function alone. How frequently
the component asks for missing ranges, their shapes and the effect on frame time
have not been measured in play.
