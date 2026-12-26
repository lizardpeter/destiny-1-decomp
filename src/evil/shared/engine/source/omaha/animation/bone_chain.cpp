// 0031d650. Names and source path are proposals. tests/replay/verify_bone_chain.py.
#include "bone_math.h"

namespace d1::omaha {

__attribute__((target("avx"))) D1_GAME_ABI void fill_bone_chain(const SkeletonRef* ref, const BoneRange* range, Transform* out) {
    const BoneChain chain(*ref);
    const int end = range->first + range->count;
    for (int i = range->first; i < end; ++i) {
        const int parent = chain.links[i].parent;
        const Pose relative = compose<false>(load(chain.inverse[parent]), load(chain.reference[i]));
        const Pose result = compose<true>(load(out[parent]), relative);
        std::memcpy(out + i, &result, sizeof result);
    }
}
D1_FAITHFUL(0031d650, fill_bone_chain);

}  // namespace d1::omaha
