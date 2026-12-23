// The native backend's samplers. The engine's sampler tags hold a console sampler descriptor (the asset's format). When
// one loads, its samplers are made in the bindless table and the descriptor's place in the tag names them; what the
// engine hands its sampler setters is that name. Nothing is converted at a setter or a draw.
#pragma once
#include <cstdint>
#include <mutex>
#include <unordered_map>

#include "descriptors.h"
#include "vk/vk.h"

namespace d1::nb {

// Where a tag kept its descriptor: word 0 names the native samplers (bindless ids: linear | nearest << 16; nearest: the
// same sampler without filtering, for textures that cannot be filtered), word 3 says so.
constexpr uint32_t kNativeSampler = 0x504D5344;  // ("DSMP")

class Samplers {
public:
    void init(const vk::Context& ctx, Bindless& bindless) { ctx_ = &ctx, bindless_ = &bindless; }
    void load(void* descriptor);
    uint32_t anisotropic() { std::lock_guard l(mu_); return anisotropic_; }

private:
    uint32_t make(const VkSamplerCreateInfo& sci);
    const vk::Context* ctx_ = nullptr;
    Bindless* bindless_ = nullptr;
    std::unordered_map<uint64_t, uint16_t> made_;
    std::mutex mu_;
    uint32_t anisotropic_ = 0;
};

}  // namespace d1::nb
