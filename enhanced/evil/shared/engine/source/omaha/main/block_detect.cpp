// P0092: a stalled main loop doesn't end the game. The console's watch stops the game when the loop hasn't ticked for
// its limit, so that a hang leaves a crash report; on a PC the loop stalls for reasons that pass (the driver
// building pipelines, a slow disk, the machine waking from sleep), and a game that hangs for good is closed by its
// player. The watch looks as before and logs a stall when it passes the limit, with the jobs running then, and how
// long it was when it ends.
#include "omaha/main/block_detect.h"

#include <cstdio>
#include <string>

#include "port.h"

namespace d1::omaha {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }

// The jobs that have run for more than 100 ms: name and time. From the job system's fixed tables and the job types'
// definitions only: a job may end while this looks, so nothing of its own is followed (what the console's report
// does, in a game that won't go on).
std::string running_jobs() {
    std::string out;
    const uint8_t* const jobs = image_global<const uint8_t*>(0x025d1288);
    const int64_t per_ms = call<D1_GAME_ABI int64_t()>(0x00068ea0)();
    if (!jobs || per_ms <= 0) return out;
    const uint64_t now = call<D1_GAME_ABI uint64_t()>(0x00069780)();  // (clock_ticks)
    for (int thread = 0; thread < 16; ++thread) {
        const uint16_t index = *reinterpret_cast<const volatile uint16_t*>(jobs + 0x19c9c + thread * 0x30);
        if (index == 0 || index == 0xffff) continue;
        const uint8_t* const job = jobs + size_t(index) * 0x80;
        const int64_t ms = int64_t(now - *reinterpret_cast<const volatile uint64_t*>(job + 0x40)) / per_ms;
        uint32_t type = *reinterpret_cast<const volatile uint32_t*>(job + 0x68);
        if (ms < 100) continue;
        const char* const definition = call<D1_GAME_ABI const char*(uint32_t*)>(0x01079c10)(&type);
        char text[128];
        std::snprintf(text, sizeof text, "%s%.64s %lld ms", out.empty() ? "" : ", ", definition + 0x10, static_cast<long long>(ms));
        out += text;
    }
    return out;
}
}  // namespace

D1_GAME_ABI uint64_t block_detect_thread_enhanced(void*) {
    int64_t stalled_since[kWatches] = {};  // the last tick before the stall that was logged; 0: none
    while (!block_detect_stopping()) {
        bool look = true;
        block_detect_wait_armed();
        while (look && !block_detect_stopping()) {
            call<D1_GAME_ABI void(int32_t)>(0x000f7690)(5);
            uint64_t lock;
            call<D1_GAME_ABI void(uint64_t*)>(0x0092bda0)(&lock);
            BlockDetect& b = image_global<BlockDetect>(kBlockDetect);
            look = b.keep_looking & 1;
            for (int i = 0; i < kWatches; ++i) {
                LoopWatch* w = &b.watch[i];
                if (w->limit_ms > 0) look = look || (w->report & 1) || (w->fatal & 1) || (w->armed & 1);
                if (stalled_since[i] && w->last_tick != stalled_since[i]) {
                    log("stall: %s goes on after %lld ms", watch_name(i), static_cast<long long>(w->last_tick - stalled_since[i]));
                    stalled_since[i] = 0;
                }
                const int64_t spent = block_detect_now() - w->last_tick;
                if (w->limit_ms <= 0 || (b.off & 1) || spent < w->limit_ms + w->paused_ms || w->paused != 0) continue;
                if (w->stall_number == 0) w->stall_number = ++b.stalls;
                if (!((w->fatal | w->report) & 1) || (w->reported & 1)) continue;
                w->reported = 1;
                stalled_since[i] = w->last_tick;
                const int32_t state = call<D1_GAME_ABI int32_t()>(0x007850a0)();
                const std::string jobs = running_jobs();
                log("stall: %s hasn't moved for %lld ms (limit %d; world state %s; running: %s)", watch_name(i),
                    static_cast<long long>(spent), w->limit_ms, world_state_name(state), jobs.empty() ? "no long job" : jobs.c_str());
            }
            call<D1_GAME_ABI void(uint64_t*)>(0x0092bdd0)(&lock);
            call<D1_GAME_ABI void()>(0x008dd4e0)();
        }
    }
    return 0;
}
D1_ENHANCED(0092a3d0, block_detect_thread_enhanced);

}  // namespace d1::omaha
