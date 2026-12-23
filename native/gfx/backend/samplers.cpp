// The native backend's samplers (samplers.h).
#include "samplers.h"

#include <algorithm>

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {
using namespace d1::vk;

namespace {
VkSamplerAddressMode address_mode(uint32_t c) {
    switch (c) {
    case 0: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case 1: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case 2: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case 3: case 5: case 7: return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
    default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    }
}
// The sampler a console sampler descriptor (the asset's format) describes.
VkSamplerCreateInfo from_asset(const uint32_t* s, float max_anisotropy) {
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.addressModeU = address_mode(s[0] & 7);
    sci.addressModeV = address_mode(s[0] >> 3 & 7);
    sci.addressModeW = address_mode(s[0] >> 6 & 7);
    sci.minLod = float(s[1] & 0xFFF) / 256.0f;
    sci.maxLod = float(s[1] >> 12 & 0xFFF) / 256.0f;
    int32_t bias = int32_t(s[2] & 0x3FFF);
    if (bias & 0x2000) bias -= 0x4000;
    sci.mipLodBias = std::clamp(float(bias) / 256.0f, -15.99f, 15.99f);
    // XY filter modes: 0 point, 1 bilinear, 2 anisotropic point, 3 anisotropic bilinear. The anisotropy
    // ratio (word 0 bits 9-11: 1, 2, 4, 8, 16) applies when either filter is anisotropic.
    const uint32_t aniso = s[0] >> 9 & 7, mag = s[2] >> 20 & 3, min = s[2] >> 22 & 3, mip = s[2] >> 26 & 3;
    sci.magFilter = (mag & 1) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.minFilter = (min & 1) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.mipmapMode = mip == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    if ((mag >= 2 || min >= 2) && aniso && max_anisotropy > 1.0f) {
        sci.anisotropyEnable = VK_TRUE;
        sci.maxAnisotropy = std::min(float(1u << std::min(aniso, 4u)), max_anisotropy);
    }
    if (mip == 0) sci.maxLod = sci.minLod;
    sci.maxLod = std::max(sci.maxLod, sci.minLod);
    // (the depth compare, word 0 bits 12-14: the converted shaders compare themselves)
    const uint32_t border = s[3] >> 30;
    sci.borderColor = border == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK
                    : border == 2 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE
                                  : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    return sci;
}
}  // namespace

void Samplers::load(void* descriptor) {
    auto* const s = static_cast<uint32_t*>(descriptor);
    if (!ctx_ || s[3] == kNativeSampler) return;
    VkSamplerCreateInfo sci = from_asset(s, ctx_->max_anisotropy);
    const uint32_t linear = make(sci);
    sci.magFilter = sci.minFilter = VK_FILTER_NEAREST, sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.anisotropyEnable = VK_FALSE, sci.maxAnisotropy = 0;
    s[0] = linear | make(sci) << 16, s[1] = s[2] = 0, s[3] = kNativeSampler;
}

uint32_t Samplers::make(const VkSamplerCreateInfo& sci) {
    // (one sampler per distinct state, whatever descriptors give it)
    const uint64_t key = uint64_t(sci.addressModeU) | uint64_t(sci.addressModeV) << 3 | uint64_t(sci.addressModeW) << 6 |
        uint64_t(sci.minLod * 256) << 9 | uint64_t(sci.maxLod * 256) << 21 | uint64_t(uint32_t(int32_t(sci.mipLodBias * 256)) & 0x3FFF) << 33 |
        uint64_t(sci.magFilter) << 47 | uint64_t(sci.minFilter) << 48 | uint64_t(sci.mipmapMode) << 49 | uint64_t(sci.borderColor) << 50 |
        uint64_t(sci.maxAnisotropy) << 53;
    std::lock_guard lk(mu_);
    if (const auto it = made_.find(key); it != made_.end()) return it->second;
    VkSampler sampler = VK_NULL_HANDLE;
    uint16_t id = 0;
    if (vkCreateSampler(ctx_->device, &sci, nullptr, &sampler) == VK_SUCCESS && !(id = bindless_->add_sampler(sampler)))
        vkDestroySampler(ctx_->device, sampler, nullptr);
    if (!id) {
        log("native renderer: BLOCKER: no native sampler for a sampler tag (%zu made)", made_.size());
        return 0;
    }
    if (sci.anisotropyEnable) ++anisotropic_;
    return made_[key] = id;
}

}  // namespace d1::nb
