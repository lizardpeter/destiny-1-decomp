// P0116: Wwise's clock and its two events on the PC's own (os.h, host_sync.h). The functions are the original's
// (timing_body.h) with the PC's Os.
// - The time is the CPU's time-stamp counter, as for the engine (P0076), in microseconds: no call into the system.
//   It stamps the positions of the sounds and music and picks the stream that is served next.
// - A sound's position is looked up under the list's lock (B0250).
// - The bank manager with a thread of its own is not in the PC version: the game's settings never ask for it, and if
//   they did, banks would be loaded by the thread that asks, as they are.
#include "external_libraries/wwise/frame_size.h"
#include "external_libraries/wwise/timing_body.h"

#include "host_sync.h"
#include "os.h"

namespace d1::wwise {
namespace {
struct Pc {
    static constexpr bool kLooksUpLocked = true;
    static constexpr uint16_t kFrame = kPcFrameSamples;
    static int64_t now_us() {
        const uint64_t t = os::clock_ticks(), f = os::clock_frequency();
        return int64_t(t / f * 1000000 + t % f * 1000000 / f);
    }
    static HostMutex* mutex(uint64_t* m) { return host_mutex_at(reinterpret_cast<HostMutex**>(m)); }
    static void lock(uint64_t* m) { host_mutex_lock(mutex(m)); }
    static void unlock(uint64_t* m) { host_mutex_unlock(mutex(m)); }
    static HostEventFlag* flag(uint64_t e) { return reinterpret_cast<HostEventFlag*>(e); }
    static void event_create(uint64_t* e) { *e = reinterpret_cast<uint64_t>(host_event_create(0, "AkEvent")); }
    static void event_destroy(uint64_t e) { host_event_destroy(flag(e)); }
    static void event_wait(uint64_t e) { host_event_wait(flag(e), 1, kEventAny | kEventClearAll, nullptr, nullptr); }
    static void event_set(uint64_t e) { host_event_set(flag(e), 1); }
};
}  // namespace

D1_GAME_ABI uint32_t music_position_add_enhanced(MusicPositions* l, uint32_t playing_id) {
    return music_position_add_body<Pc>(l, playing_id);
}
D1_ENHANCED(00e9a3a0, music_position_add_enhanced);
D1_GAME_ABI void music_position_set_enhanced(MusicPositions* l, uint32_t playing_id, const SegmentInfo* info) {
    music_position_set_body<Pc>(l, playing_id, info);
}
D1_ENHANCED(00e9a570, music_position_set_enhanced);
D1_GAME_ABI void source_position_set_enhanced(SourcePositions* l, uint32_t playing_id, const SourceInfo* info,
                                              uint64_t source) {
    source_position_set_body<Pc>(l, playing_id, info, source);
}
D1_ENHANCED(00ee0f90, source_position_set_enhanced);
D1_GAME_ABI uint32_t source_position_get_enhanced(SourcePositions* l, uint32_t playing_id, uint32_t* ms,
                                                  uint8_t extrapolate) {
    return source_position_get_body<Pc>(l, playing_id, ms, extrapolate);
}
D1_ENHANCED(00ee11d0, source_position_get_enhanced);
D1_GAME_ABI void mix_frame_enhanced() {
    mix_frame_body<Pc>();
}
D1_ENHANCED(00ef8cd0, mix_frame_enhanced);
D1_GAME_ABI void stream_device_starts_enhanced(StreamDevice* d) {
    stream_device_starts_body<Pc>(d);
}
D1_ENHANCED(00f20f30, stream_device_starts_enhanced);
D1_GAME_ABI Stream* stream_schedule_enhanced(StreamDevice* d, float* deadline) {
    return stream_schedule_body<Pc>(d, deadline);
}
D1_ENHANCED(00f21280, stream_schedule_enhanced);
D1_GAME_ABI uint32_t stream_transfer_enhanced(Stream* s, uint8_t writes, void* buffer, uint32_t size,
                                              uint8_t blocking, uint8_t priority, float deadline, uint32_t* accepted) {
    return stream_transfer_body<Pc>(s, writes, buffer, size, blocking, priority, deadline, accepted);
}
D1_ENHANCED(00f221a0, stream_transfer_enhanced);
D1_GAME_ABI uint32_t music_start_enhanced(const float* settings) {
    return music_start_body<Pc>(settings);
}
D1_ENHANCED(00e981a0, music_start_enhanced);
D1_GAME_ABI void music_stop_enhanced(void* engine) {
    music_stop_body<Pc>(engine);
}
D1_ENHANCED(00e985d0, music_stop_enhanced);
D1_GAME_ABI void music_context_remove_enhanced(void* unused, void** context) {
    music_context_remove_body<Pc>(unused, context);
}
D1_ENHANCED(00e99100, music_context_remove_enhanced);

D1_GAME_ABI void bank_thread_done_enhanced(uint32_t, const void*, uint32_t result, uint32_t pool, uint32_t* cookie) {
    cookie[0] = result;
    cookie[4] = pool;
    Pc::event_set(*reinterpret_cast<uint64_t*>(cookie + 2));
}
D1_ENHANCED(00eba830, bank_thread_done_enhanced);

D1_GAME_ABI void bank_manager_with_thread_create_enhanced(void* p) {
    call<D1_GAME_ABI void(void*)>(0x00ec1410)(p);  // the one without
}
D1_ENHANCED(00ef2c50, bank_manager_with_thread_create_enhanced);

}  // namespace d1::wwise
