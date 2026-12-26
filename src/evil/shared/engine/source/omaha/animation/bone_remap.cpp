// 00319f90. Proposed names and path. tests/replay/verify_bone_remap.py.
#include "omaha/animation/bone_remap.h"
#include "bone_math.h"

namespace d1::omaha {
namespace {
__attribute__((target("avx"))) Pose inverse(Pose t) {
    const V xyz = image_global<V>(0x0162a710), one = image_global<V>(0x0162a720);
    const V half = image_global<V>(0x01ac63c0), w = image_global<V>(0x01ac62b0);
    const V zero = _mm_setzero_ps(), q = select(w, _mm_sub_ps(zero, t.rotation), t.rotation);
    const V p = _mm_and_ps(t.position_scale, xyz), products = mul(p, q);
    const V dot = add(shuffle<0xaa>(products), add(shuffle<0>(products), shuffle<0x55>(products)));
    const V cross = _mm_sub_ps(mul(shuffle<0xd2>(p), shuffle<0xc9>(q)),
                               mul(shuffle<0xc9>(p), shuffle<0xd2>(q)));
    const V qw = shuffle<0xff>(q);
    const V along = mul(p, _mm_sub_ps(mul(qw, qw), half));
    const V turn = add(mul(qw, cross), add(along, mul(q, dot)));
    const V scale = _mm_div_ps(one, shuffle<0xff>(t.position_scale));
    const V moved = mul(_mm_sub_ps(zero, scale), _mm_and_ps(add(turn, turn), xyz));
    return {q, select(w, scale, _mm_and_ps(moved, xyz))};
}
}  // namespace

__attribute__((target("avx"))) D1_GAME_ABI bool remap_bones(
        const MappedPose* pose, const BoneRange* range, uint32_t, Transform* out) {
    if (!range->count) return true;
    const BoneMap map(*pose);
    for (int j = 0; j < range->count; ++j) {
        const int i = range->first + j;
        const int slot = map.slots[i];
        if (slot == -1) {
            out[j] = map.poses[0];
        } else if (const int source = map.sources[slot]; source == i) {
            out[j] = map.poses[slot];
        } else {
            const Transform* bind = BoneMap::reference(pose->skeleton);
            const Pose relative = compose<true, true>(load(bind[source]), inverse(load(bind[i])));
            const Pose result = compose<true>(load(map.poses[slot]), relative);
            std::memcpy(out + j, &result, sizeof result);
        }
    }
    return true;
}
D1_FAITHFUL(00319f90, remap_bones);

}  // namespace d1::omaha
