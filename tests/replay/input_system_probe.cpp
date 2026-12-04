// The probe for verify_input_system.py: the reconstruction (engine/input/input_system.cpp) and recorders for
// the callees of 000acf80 and 000ad160. The test hooks the original callees to these recorders (and points
// memset's import slot at the host's), so both sides call the same ones: each call is logged with its
// arguments, pointers as image-relative addresses, and the test compares the logs.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI void input_update();
D1_GAME_ABI void input_reset();
}  // namespace d1::engine

namespace {
uint64_t g_log[256];
uint32_t g_log_n;
uint64_t g_tsc, g_freq, g_thread;
uint32_t g_clock;

void log(uint64_t tag, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0, uint64_t e = 0) {
    for (uint64_t v : {tag, a, b, c, d, e})
        if (g_log_n < 256) g_log[g_log_n++] = v;
}
uint64_t rel(const void* p) { return uint64_t(p) - d1::kImageBase; }

D1_GAME_ABI uint64_t read_tsc() { log(1); return g_tsc; }
D1_GAME_ABI uint64_t tsc_frequency() { log(2); return g_freq; }
D1_GAME_ABI uint32_t clock_ms() { log(3); return g_clock; }
D1_GAME_ABI uint64_t thread_id() { log(4); return g_thread; }
D1_GAME_ABI void pad_poll(int32_t ms, int32_t count, void* buffer, void* pads, uint64_t zero) {
    log(5, uint32_t(ms), uint32_t(count), rel(buffer), rel(pads), zero);
}
D1_GAME_ABI void pad_update(int32_t suppressed, int32_t count, void* buffer, void* state) {
    log(6, uint32_t(suppressed), uint32_t(count), rel(buffer), rel(state));
}
D1_GAME_ABI void pad_finish(int32_t count, void* state) { log(7, uint32_t(count), rel(state)); }
D1_GAME_ABI void* host_memset(void* p, int v, size_t n) { return std::memset(p, v, n); }
}  // namespace

extern "C" {
// Addresses of the recorders, in the order the test hooks them.
uint64_t probe_hook(int i) {
    const void* fns[] = {reinterpret_cast<const void*>(&read_tsc),  reinterpret_cast<const void*>(&tsc_frequency),
                         reinterpret_cast<const void*>(&clock_ms),  reinterpret_cast<const void*>(&thread_id),
                         reinterpret_cast<const void*>(&pad_poll),  reinterpret_cast<const void*>(&pad_update),
                         reinterpret_cast<const void*>(&pad_finish), reinterpret_cast<const void*>(&host_memset)};
    return uint64_t(fns[i]);
}
void probe_set(uint64_t tsc, uint64_t freq, uint32_t clock, uint64_t thread) {
    g_tsc = tsc, g_freq = freq, g_clock = clock, g_thread = thread, g_log_n = 0;
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon_update() { d1::engine::input_update(); }
void recon_reset() { d1::engine::input_reset(); }
}
