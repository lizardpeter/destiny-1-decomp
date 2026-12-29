#include "own_programs.h"

#include <algorithm>

#include "content_hash.h"

namespace d1::gcn {
namespace {
constexpr uint32_t kAmbientOcclusion[] = {
#include "own/ambient_occlusion.inc"
};
constexpr uint32_t kEdgeSmoothing[] = {
#include "own/edge_smoothing.inc"
};
struct Own {
    uint64_t code;                    // hash_bytes of the game's
    uint16_t textures;                // the slots it reads, each a 2D float texture
    std::span<const uint32_t> spirv;
};
constexpr Own kOwn[] = {
    {0x0d4d135dfd2c8028, 0x3, kAmbientOcclusion},
    {0x1c3cab35e68ccbe1, 0x1, kEdgeSmoothing},
};
}  // namespace

std::span<const uint32_t> own_program(const ShaderDesc& d) {
    if (d.stage != Stage::Pixel || !d.code) return {};
    const uint64_t code = hash_bytes(d.code, d.code_size);
    const auto own = std::find_if(std::begin(kOwn), std::end(kOwn), [&](const Own& o) { return o.code == code; });
    if (own == std::end(kOwn)) return {};
    for (int i = 0; i < 16; ++i)
        if (own->textures >> i & 1 && (d.tex_dims[i] != TexDim::Tex2D || d.tex_kind[i] != 0)) return {};
    return own->spirv;
}
}  // namespace d1::gcn
