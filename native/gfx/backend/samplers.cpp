// The native backend's samplers (samplers.h).
#include "samplers.h"

#include <algorithm>
#include <atomic>
#include <mutex>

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
constexpr uint32_t kPairs = 4096;
std::atomic<uint32_t> g_pairs[kPairs], g_next{1};
}  // namespace

uint32_t Samplers::engine(uint32_t* S) {
    if (!S || !ctx_) return 0;
    const uint32_t w3 = S[3];
    if ((w3 >> 24 & 0xF) == 0xD)
        if (const uint32_t i = w3 >> 12 & 0xFFF; i && i < kPairs)
            if (const uint32_t p = g_pairs[i].load(std::memory_order_acquire)) return p;
    const uint32_t pair = uint32_t(sampler_id(S, false)) | uint32_t(sampler_id(S, true)) << 16;
    if (w3 & 0x3FFFF000u) {
        // (bits a console S# leaves 0 are in use: not marked, converted at each setter)
        if (++unmarked <= 8) log("native renderer: sampler %08x %08x %08x %08x has bits 12-29 of word 3 set: not marked", S[0], S[1], S[2], S[3]);
        return pair;
    }
    const uint32_t i = g_next.fetch_add(1, std::memory_order_relaxed);
    if (i >= kPairs) { ++unmarked; return pair; }
    g_pairs[i].store(pair, std::memory_order_release);
    S[3] = w3 | 0xD000000u | i << 12;
    return pair;
}

uint16_t Samplers::sampler_id(const uint32_t* s, bool nearest) {
    if (!s) return 0;
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.addressModeU = address_mode(s[0] & 7);
    sci.addressModeV = address_mode(s[0] >> 3 & 7);
    sci.addressModeW = address_mode(s[0] >> 6 & 7);
    const uint32_t aniso = s[0] >> 9 & 7, cmp = s[0] >> 12 & 7;
    sci.unnormalizedCoordinates = VK_FALSE;
    sci.minLod = float(s[1] & 0xFFF) / 256.0f;
    sci.maxLod = float(s[1] >> 12 & 0xFFF) / 256.0f;
    int32_t bias = int32_t(s[2] & 0x3FFF);
    if (bias & 0x2000) bias -= 0x4000;
    sci.mipLodBias = std::clamp(float(bias) / 256.0f, -15.99f, 15.99f);
    // XY filter modes: 0 point, 1 bilinear, 2 anisotropic point, 3 anisotropic bilinear. The anisotropy
    // ratio (word 0 bits 9-11: 1, 2, 4, 8, 16) applies when either filter is anisotropic.
    const uint32_t mag = s[2] >> 20 & 3, min = s[2] >> 22 & 3, mip = s[2] >> 26 & 3;
    sci.magFilter = (mag & 1) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.minFilter = (min & 1) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.mipmapMode = mip == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    if ((mag >= 2 || min >= 2) && aniso && ctx_->max_anisotropy > 1.0f) {
        sci.anisotropyEnable = VK_TRUE;
        sci.maxAnisotropy = std::min(float(1u << std::min(aniso, 4u)), ctx_->max_anisotropy);
    }
    if (nearest) {
        sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
        sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sci.anisotropyEnable = VK_FALSE;
        sci.maxAnisotropy = 0;
    }
    if (mip == 0) sci.maxLod = sci.minLod;
    if (sci.maxLod < sci.minLod) sci.maxLod = sci.minLod;
    (void)cmp;  // (the recompiled shaders compare themselves)
    const uint32_t border = s[3] >> 30;
    sci.borderColor = border == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK
                    : border == 2 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE
                                  : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    // Canonicalize precisely the effective Vulkan sampler state. Retail
    // padding, ignored compare bits and equivalent filter encodings
    // must not each consume another permanent descriptor.
    const uint64_t key=uint64_t(sci.addressModeU)|(uint64_t(sci.addressModeV)<<3)|
        (uint64_t(sci.addressModeW)<<6)|(uint64_t(uint32_t(sci.minLod*256))<<9)|
        (uint64_t(uint32_t(sci.maxLod*256))<<21)|(uint64_t(s[2]&0x3fff)<<33)|
        (uint64_t(sci.magFilter)<<47)|(uint64_t(sci.minFilter)<<48)|
        (uint64_t(sci.mipmapMode)<<49)|(uint64_t(sci.borderColor)<<50)|
        (uint64_t(sci.anisotropyEnable ? uint32_t(sci.maxAnisotropy) : 0)<<53);
    {
        std::shared_lock rd(mu_);
        auto it=map_.find(key);
        if(it!=map_.end())return it->second.id;
    }
    std::unique_lock wr(mu_);
    if(auto it=map_.find(key);it!=map_.end())return it->second.id;
    VkSampler smp = VK_NULL_HANDLE;
    if(vkCreateSampler(ctx_->device,&sci,nullptr,&smp)!=VK_SUCCESS||!smp){
        ++create_failed;return 0;
    }
    const uint16_t id = bindless_->add_sampler(smp);
    if(!id){vkDestroySampler(ctx_->device,smp,nullptr);return 0;}
    map_[key] = {smp, id};
    if (sci.anisotropyEnable) ++anisotropic_;
    return id;
}

}  // namespace d1::nb
