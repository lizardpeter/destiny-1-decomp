// Render states: interned once per distinct one. Ids index a table that only grows, without a lock.
#include "renderer.h"

namespace d1::ng {
// Interned once per distinct state: a table that only grows (ids index it without a lock) and a
// map from the engine words, behind a shared mutex; each thread remembers its last few answers.
namespace {
constexpr uint32_t kMaxRenderStates = 1u << 14;
RenderState* const g_states = new RenderState[kMaxRenderStates];  // (heap: not 600 KB of initialised image data)
std::atomic<uint32_t> g_state_count{0};
std::shared_mutex g_states_m;
std::unordered_map<uint64_t, uint32_t> g_state_by_value;  // (hash of the RenderState)

uint32_t intern_state(const RenderState& r) {
    const uint64_t vk = hash_bytes(&r, sizeof r);
    std::unique_lock lk(g_states_m);
    uint32_t id;
    if (auto it = g_state_by_value.find(vk); it != g_state_by_value.end() &&
        std::memcmp(&g_states[it->second], &r, sizeof r) == 0)
        id = it->second;
    else {
        id = g_state_count.load(std::memory_order_relaxed);
        if (id >= kMaxRenderStates) return 0;  // (never reached: the game has a few hundred)
        g_states[id] = r;
        g_state_count.store(id + 1, std::memory_order_release);
        g_state_by_value[vk] = id;
    }
    return id;
}
}  // namespace

uint32_t render_state(const RenderState& s) {
    {
        const uint64_t vk = hash_bytes(&s, sizeof s);
        std::shared_lock lk(g_states_m);
        if (auto it = g_state_by_value.find(vk); it != g_state_by_value.end() && std::memcmp(&g_states[it->second], &s, sizeof s) == 0)
            return it->second;
    }
    return intern_state(s);
}

const RenderState& render_state_of(uint32_t id) { return g_states[id < g_state_count.load(std::memory_order_acquire) ? id : 0]; }

uint32_t render_state_count() { return g_state_count.load(std::memory_order_relaxed); }

}  // namespace d1::ng
