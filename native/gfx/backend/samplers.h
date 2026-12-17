// The native backend's samplers: each engine sampler descriptor (S#, game data the engine hands its
// sampler setters) is converted once into Vulkan samplers in the bindless table, at the first setter
// that names it; the descriptor is then marked with the pair it is, so later setters read it back.
#pragma once
#include <cstdint>
#include <shared_mutex>
#include <unordered_map>

#include "descriptors.h"
#include "vk/vk.h"

namespace d1::nb {

class Samplers {
public:
    void init(const vk::Context& ctx, Bindless& bindless) { ctx_ = &ctx, bindless_ = &bindless; }
    // The native samplers an engine sampler descriptor is: lin | near << 16 (bindless ids; near: forced
    // nearest, for textures that cannot be filtered; 0: none). Converted at the first call for a
    // descriptor, which marks it (word 3 bits 12-27: 0xD << 12 | index; bits no console S# uses, 0 in
    // every one the game data holds).
    uint32_t engine(uint32_t* ssharp);
    uint32_t anisotropic() { std::shared_lock l(mu_); return anisotropic_; }
    uint64_t create_failed = 0, unmarked = 0;  // (statistics)

private:
    uint16_t sampler_id(const uint32_t* s, bool nearest);
    struct Entry { VkSampler smp = VK_NULL_HANDLE; uint16_t id = 0; };
    const vk::Context* ctx_ = nullptr;
    Bindless* bindless_ = nullptr;
    std::unordered_map<uint64_t, Entry> map_;
    std::shared_mutex mu_;  // (read by every setter's thread; written when a new sampler is made)
    uint32_t anisotropic_ = 0;
};

}  // namespace d1::nb
