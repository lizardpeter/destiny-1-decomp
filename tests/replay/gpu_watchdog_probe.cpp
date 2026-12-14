// The probe for verify_gpu_watchdog.py: the reconstruction (engine/gfx/gpu_watchdog.cpp) and a recorder for
// every callee of gpu_watchdog_start (008061a0). Recorders log their calls (pointers relative to the image)
// and return what the case chose; the queue creation writes a queue handle, as the original does.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/gpu_watchdog.h"

namespace {
uint64_t g_log[256];
uint32_t g_log_n;
uint64_t g_seed, g_image;
int32_t g_create_result, g_add_result;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 256) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) { return p ? uint64_t(p) - g_image : 0; }

#define R D1_GAME_ABI
R void rf8530(uint32_t a, uint32_t* out) { log({1, a}); *out = uint32_t(g_seed >> 8) & 0xFF; }
R void rf86e0(void* t, const void* body, uint64_t arg, uint32_t affinity) { log({2, rel(t), rel(body), arg, affinity}); }
R void rf84f0(void* t, const char* name) { log({3, rel(t), rel(name)}); }
R int32_t r12abaa0(void** q, const char* name) {
    log({4, rel(q), rel(name)});
    *q = reinterpret_cast<void*>(0x5150 + (g_seed & 0xF0));
    return g_create_result;
}
R int32_t r12abb30(void* q, void* udata) { log({5, uint64_t(q), uint64_t(udata)}); return g_add_result; }
R void rf8220(void* t, const uint32_t* params) { log({6, rel(t), params[0], params[1], params[2], params[3]}); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&rf8530, (const void*)&rf86e0, (const void*)&rf84f0, (const void*)&r12abaa0,
                       (const void*)&r12abb30, (const void*)&rf8220};
    return uint64_t(f[i]);
}
void probe_case(uint64_t seed, uint64_t image, int32_t create, int32_t add) {
    g_seed = seed, g_image = image, g_log_n = 0, g_create_result = create, g_add_result = add;
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
bool recon_start() { return d1::engine::gfx::gpu_watchdog_start(); }
}
