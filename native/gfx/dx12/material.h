#pragma once
#include "library.h"
#include "../content_hash.h"
#include "../../src/native_fixed_state.h"
#include <algorithm>

namespace d1::dx12 {
// Only immutable state keys a pipeline. Stencil reference is a command.
struct PipelineKey {
    uint64_t vertex, pixel, layout;
    std::array<uint8_t, sizeof(NativeFixedState)> state;
    PipelineKey(uint64_t v, uint64_t p, uint64_t l, NativeFixedState s) : vertex(v), pixel(p), layout(l) {
        s.stencil_ref = s.stencil_writes = 0;
        std::fill_n(s.pad, sizeof s.pad, 0);
        s.write_mask &= 15; // one color target
        state = std::bit_cast<decltype(state)>(s);
    }
    bool operator==(const PipelineKey&) const = default;
    struct Hash {
        size_t operator()(const PipelineKey& k) const {
            return hash_bytes(k.state.data(), k.state.size(), mix(mix(k.vertex, k.pixel), k.layout));
        }
    };
};

struct Requirements {
    uint32_t textures, samplers, constants;
    Requirements(const ProgramHeader& vs, const ProgramHeader& ps)
        : textures(vs.textures | (uint32_t(ps.textures) << 16)),
          samplers(vs.samplers | (uint32_t(ps.samplers) << 16)),
          constants(vs.constants | (uint32_t(ps.constants) << 16)) {
        if (!vs.vertex || ps.vertex || (ps.outputs & ~1u)) throw std::invalid_argument("unsupported DX12 pipeline stages or MRT");
    }
};
inline unsigned slot_index(unsigned stage, unsigned slot) {
    if (slot >= 16 || (stage != 1 && stage != 2)) throw std::invalid_argument("bad DX12 stage or slot");
    return slot + (stage == 1 ? 16 : 0);
}

struct Bindings {
    std::array<uint32_t, 32> words{};
    uint32_t images = 0, samplers = 0, dirty = 0;
    void set(unsigned stage, unsigned slot, bool sampler, unsigned id, bool present) {
        const unsigned i = slot_index(stage, slot);
        if (id >= (sampler ? 1024u : 16384u)) throw std::out_of_range("DX12 descriptor index");
        const uint32_t bit = 1u << i;
        auto& mask = sampler ? samplers : images;
        const unsigned shift = sampler ? 16 : 0;
        const auto word = (words[i] & ~(0xffffu << shift)) | (id << shift);
        if (words[i] != word || bool(mask & bit) != present) dirty |= bit;
        words[i] = word;
        mask = present ? mask | bit : mask & ~bit;
    }
    void require(const Requirements& r, uint32_t constants) const {
        if ((r.textures & ~images) || (r.samplers & ~samplers) || (r.constants & ~constants))
            throw std::logic_error("DX12 draw missing shader resources");
    }
};
}
