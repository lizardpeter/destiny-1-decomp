// Where Wwise reads the clock, and the interactive music's event (include/external_libraries/wwise/timing.h; the
// functions themselves are in timing_body.h). Verified by tests/replay/verify_wwise_timing.py. The names are made up
// (records/names.tsv).
#include "external_libraries/wwise/audio_output.h"
#include "external_libraries/wwise/timing_body.h"

namespace d1::wwise {
namespace {
struct Console {
    static constexpr bool kLooksUpLocked = false;
    static constexpr uint16_t kFrame = kFrameSamples;
    static int64_t now_us() {
        struct {
            int64_t seconds, nanoseconds;
        } t;
        call<D1_GAME_ABI int32_t(int32_t, void*)>(0x012abf20)(4, &t);  // clock_gettime(CLOCK_MONOTONIC)
        return t.seconds * 1000000 + t.nanoseconds / 1000;
    }
    static void lock(uint64_t* m) { call<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab110)(m); }
    static void unlock(uint64_t* m) { call<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab120)(m); }
    static void event_create(uint64_t* e) {
        call<D1_GAME_ABI int32_t(uint64_t*, const char*, uint32_t, uint64_t, void*)>(0x012ab350)(
            e, &image_global<const char>(0x016b0ba8), 0x20, 0, nullptr);
    }
    static void event_destroy(uint64_t e) { call<D1_GAME_ABI int32_t(uint64_t)>(0x012ab360)(e); }
    static void event_wait(uint64_t e) {
        call<D1_GAME_ABI int32_t(uint64_t, uint64_t, uint32_t, uint64_t*, uint32_t*)>(0x012ab370)(e, 1, 0x12, nullptr, nullptr);
    }
    static void event_set(uint64_t e) { call<D1_GAME_ABI int32_t(uint64_t, uint64_t)>(0x012ab380)(e, 1); }
};
}  // namespace

D1_GAME_ABI uint32_t music_position_add(MusicPositions* l, uint32_t playing_id) {
    return music_position_add_body<Console>(l, playing_id);
}
D1_FAITHFUL(00e9a3a0, music_position_add);
D1_GAME_ABI void music_position_set(MusicPositions* l, uint32_t playing_id, const SegmentInfo* info) {
    music_position_set_body<Console>(l, playing_id, info);
}
D1_FAITHFUL(00e9a570, music_position_set);
D1_GAME_ABI void source_position_set(SourcePositions* l, uint32_t playing_id, const SourceInfo* info, uint64_t source) {
    source_position_set_body<Console>(l, playing_id, info, source);
}
D1_FAITHFUL(00ee0f90, source_position_set);
D1_GAME_ABI uint32_t source_position_get(SourcePositions* l, uint32_t playing_id, uint32_t* ms, uint8_t extrapolate) {
    return source_position_get_body<Console>(l, playing_id, ms, extrapolate);
}
D1_FAITHFUL(00ee11d0, source_position_get);
D1_GAME_ABI void mix_frame() {
    mix_frame_body<Console>();
}
D1_FAITHFUL(00ef8cd0, mix_frame);
D1_GAME_ABI void stream_device_starts(StreamDevice* d) {
    stream_device_starts_body<Console>(d);
}
D1_FAITHFUL(00f20f30, stream_device_starts);
D1_GAME_ABI Stream* stream_schedule(StreamDevice* d, float* deadline) {
    return stream_schedule_body<Console>(d, deadline);
}
D1_FAITHFUL(00f21280, stream_schedule);
D1_GAME_ABI uint32_t stream_transfer(Stream* s, uint8_t writes, void* buffer, uint32_t size, uint8_t blocking,
                                     uint8_t priority, float deadline, uint32_t* accepted) {
    return stream_transfer_body<Console>(s, writes, buffer, size, blocking, priority, deadline, accepted);
}
D1_FAITHFUL(00f221a0, stream_transfer);
D1_GAME_ABI uint32_t music_start(const float* settings) {
    return music_start_body<Console>(settings);
}
D1_FAITHFUL(00e981a0, music_start);
D1_GAME_ABI void music_stop(void* engine) {
    music_stop_body<Console>(engine);
}
D1_FAITHFUL(00e985d0, music_stop);
D1_GAME_ABI void music_context_remove(void* unused, void** context) {
    music_context_remove_body<Console>(unused, context);
}
D1_FAITHFUL(00e99100, music_context_remove);

// ---- the bank manager with a thread of its own
// A bank's load has ended: its waiter's (the thread's callers only; the manager without one calls nobody).
D1_GAME_ABI void bank_thread_done(uint32_t, const void*, uint32_t result, uint32_t pool, uint32_t* cookie) {
    cookie[0] = result;
    cookie[4] = pool;
    Console::event_set(*reinterpret_cast<uint64_t*>(cookie + 2));
}
D1_FAITHFUL(00eba830, bank_thread_done);

// Made when the sound engine's settings ask for it (+0x3c, 018fb904). The game's don't: 00eb8ef0 sets 0 and 007c3de0
// leaves it, so its banks are loaded by the thread that asks.
D1_GAME_ABI void bank_manager_with_thread_create(void* p) {
    auto* b = static_cast<uint8_t*>(p);
    call<D1_GAME_ABI void(void*)>(0x00ec1410)(p);
    *reinterpret_cast<void**>(b) = &image_global<void*>(0x01a0a5b0);
    b[0x8a0] = 0;
    void* a;
    call<D1_GAME_ABI int32_t(void**)>(0x012ab2c0)(&a);
    call<D1_GAME_ABI int32_t(void**, int32_t)>(0x012ab2d0)(&a, 2);
    call<D1_GAME_ABI int32_t(void*, void**, const char*)>(0x012ab130)(b + 0x8a8, &a, nullptr);
    call<D1_GAME_ABI int32_t(void**)>(0x012ab2e0)(&a);
    *reinterpret_cast<uint64_t*>(b + 0x8c8) = 0;
    *reinterpret_cast<uint32_t*>(b + 0x8d0) = 0;
    call<D1_GAME_ABI void(void*)>(0x00f0bd10)(b + 0x8e8);
    *reinterpret_cast<uint64_t*>(b + 0x898) = 0;
    image_global<uint64_t>(0x0294d3c0) = 0;
}
D1_FAITHFUL(00ef2c50, bank_manager_with_thread_create);

}  // namespace d1::wwise
