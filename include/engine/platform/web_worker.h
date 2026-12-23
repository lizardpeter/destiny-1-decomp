// The engine's web requests: one object, a DemonWare HTTP wrapper (external_libraries/demonware/http_wrapper.h) with a queue of
// four jobs and a thread of its own, "_DW HTTP Processor" (0009ee20), which does them in turn: the sign-on, the content manifest,
// downloads and uploads. Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "external_libraries/demonware/http_wrapper.h"

namespace d1::engine::platform {

struct WebStream {  // an HttpBytes: a job's own reader or writer behind it
    const void* calls;
};
struct WebJob {
    uint8_t bytes[0x230];
};
struct WebWorker {
    demonware::HttpWrapper http;  // its class is derived from this one
    WebStream upload, download;   // +0x508, +0x510
    void* reader;                 // +0x518: the current job's
    void* writer;                 // +0x520
    int32_t room;                 // +0x528: how many jobs the queue holds
    int32_t first, count;         // +0x52c, +0x530
    uint32_t unknown_534;
    WebJob jobs[4];               // +0x538
    int32_t queue_lock;           // +0xdf8
    uint32_t unknown_dfc;
    int32_t wake;                 // +0xe00: a job wakes its thread with it; -1: it looks every 30 ms
    int32_t running;              // +0xe04: 1; 2 asks its thread to end; 0 once it has
    void* current;                // +0xe08: the job at work
    int32_t current_lock;         // +0xe10
    uint32_t unknown_e14;
};
static_assert(offsetof(WebWorker, room) == 0x528 && offsetof(WebWorker, queue_lock) == 0xdf8 && offsetof(WebWorker, running) == 0xe04 &&
              offsetof(WebWorker, current_lock) == 0xe10);

// 0009ea30. `alone`: without the engine's own wake-up and lock, which it does not have at some times anyway.
D1_GAME_ABI void web_worker_create(WebWorker* w, uint8_t alone);

// web_worker_create, with what it tells the web library about certificates (trust).
template <class Trust>
inline void web_worker_make(WebWorker* w, bool alone, Trust trust) {
    game_function<D1_GAME_ABI void(WebWorker*)>(0x0122cd50)(w);
    w->http.calls = &image_global<void* const>(0x01904e90);
    game_function<D1_GAME_ABI void(WebStream*)>(0x0122f4a0)(&w->upload);
    game_function<D1_GAME_ABI void(WebStream*)>(0x01232800)(&w->download);
    w->upload.calls = &image_global<const uint8_t>(0x01904f00);
    w->download.calls = &image_global<const uint8_t>(0x01904f30);
    w->writer = w->reader = nullptr;
    w->room = 4;
    w->first = w->count = 0;
    w->queue_lock = 0;
    w->running = 0;
    trust();
    if (game_function<D1_GAME_ABI uint8_t()>(0x000f6530)() == 1 && !alone) {
        w->wake = game_function<D1_GAME_ABI int32_t(const void*)>(0x000f5720)(&image_global<const uint8_t>(0x01904f88));
        w->current_lock = game_function<D1_GAME_ABI int32_t(const void*)>(0x000f2bb0)(&image_global<const uint8_t>(0x01904f98));
        game_function<D1_GAME_ABI void()>(0x000f6550)();
    } else {
        w->wake = image_global<const int32_t>(0x015b4dcc);           // -1
        w->current_lock = image_global<const int32_t>(0x025d11b0);  // no lock
    }
    __atomic_store_n(&w->running, 1, __ATOMIC_SEQ_CST);
    if (!game_function<D1_GAME_ABI uint8_t(WebWorker*)>(0x0009ec20)(w)) game_function<D1_GAME_ABI void(uint8_t)>(0x000c22b0)(1);  // its thread
    w->http.state = demonware::kHttpIdle;
}

}  // namespace d1::engine::platform
