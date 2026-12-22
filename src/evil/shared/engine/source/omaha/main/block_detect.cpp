// The stall watch's thread (block_detect_thread 0092a3d0), include/omaha/main/block_detect.h. Verified by
// tests/replay/verify_block_detect.py. The file path is a proposal (docs/source-tree.md).
#include "omaha/main/block_detect.h"

namespace d1::omaha {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }

void describe(StallReport* r, int32_t limit_ms) {
    auto* const p = reinterpret_cast<uint8_t*>(r);
    const auto text = [&](uint32_t offset) { call<D1_GAME_ABI void(void*)>(0x010799f0)(p + offset); };
    const auto clear = [&](uint32_t offset, uint64_t n) { call<D1_GAME_ABI void*(void*, int32_t, uint64_t)>(0x012aa980)(p + offset, 0, n); };
    __builtin_memset(p, 0, 0x1c);
    __builtin_memset(p + 0x20, 0, 0x20);
    text(0x40), text(0x440), text(0x840), text(0xc40);
    __builtin_memset(p + 0x1040, 0, 9);
    __builtin_memset(p + 0x104c, 0, 4);
    clear(0x1080, 0x3200);
    call<D1_GAME_ABI void(void*)>(0x01079a10)(p + 0x1080);
    clear(0x4280, 0x22a8);
    text(0x6528);
    clear(0x6928, 8);
    r->job_record = nullptr;
    call<D1_GAME_ABI void(StallReport*, int32_t)>(0x0092aea0)(r, limit_ms);
}
void described(StallReport* r) { call<D1_GAME_ABI void(StallReport*)>(0x01079a40)(r); }

void stop_game(int watch, StallReport* r) {
    constexpr const char* kText = "hitch detected: %s world controller state %s {{!%d!}} %s %s";
    using Handler = D1_GAME_ABI void(int32_t, const char*, ...);
    Handler* const handler = image_global<Handler*>(0x01a231f0);  // (009489d0)
    const char* const name = watch_name(watch);
    const char* const state = world_state_name(r->world_state);
    const char* const job = call<D1_GAME_ABI const char*(char*)>(0x01079a30)(r->job);
    const char* const cleanup = r->since_cleanup > 5000 ? "resourcerer_cleanup" : "";
    if (handler) {
        handler(0, kText, name, state, r->world_state, job, cleanup);
    } else {
        call<D1_GAME_ABI void(const char*, ...)>(0x0005c750)(kText, name, state, r->world_state, job, cleanup);
        *reinterpret_cast<volatile int32_t*>(1) = 42;
    }
}
}  // namespace

D1_GAME_ABI uint64_t block_detect_thread(void*) {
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
                const int64_t limit = w->limit_ms + w->paused_ms;
                const int64_t spent = block_detect_now() - w->last_tick;
                if (w->limit_ms <= 0 || (b.off & 1) || spent < limit || w->paused != 0) continue;
                if (w->stall_number == 0) w->stall_number = ++b.stalls;
                if ((w->fatal & 1) && !(w->survived & 1)) {
                    StallReport r;
                    describe(&r, w->limit_ms);
                    stop_game(i, &r);
                    described(&r);
                }
                if ((w->report & 1) && !(w->reported & 1)) {
                    StallReport r;
                    describe(&r, w->limit_ms);
                    w->reported = 1;
                    described(&r);
                }
            }
            call<D1_GAME_ABI void(uint64_t*)>(0x0092bdd0)(&lock);
            call<D1_GAME_ABI void()>(0x008dd4e0)();
        }
    }
    return 0;
}
D1_FAITHFUL(0092a3d0, block_detect_thread);

}  // namespace d1::omaha
