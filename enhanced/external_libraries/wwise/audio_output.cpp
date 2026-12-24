// P0085: Wwise's output on the PC audio device (native/src/pc_audio.h). A sink is a stream of the device in the
// device's own speaker layout (stereo, 5.1 or 7.1; the console always mixed 7.1 for the system to fold down), an
// audio frame's buffers are written to their streams, and the audio thread waits until the device needs the next
// frame. The console's hardware decoder is not started and its codec not registered, as in Wwise for Windows: no
// sound in the game uses it, and a bank that named it would get Wwise's own answer for a codec it doesn't have.
#include "external_libraries/wwise/audio_output.h"
#include "external_libraries/wwise/frame_size.h"

#include <xmmintrin.h>

#include <cstring>

#include "host_sync.h"
#include "pc_audio.h"

namespace d1::wwise {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
int32_t memory_pool() { return image_global<int32_t>(0x018fb910); }
// The channels in one of a sink's frames.
uint32_t frame_channels(const AudioSink* s) { return s->channels == 6 ? 8 : s->channels; }
uint32_t device_mask() {
    switch (audio::device_channels()) {
    case 8: return kSurround71;
    case 6: return kSurround51;
    default: return kStereo;
    }
}
}  // namespace

D1_GAME_ABI uint32_t sound_engine_start_enhanced() {
    set_look_ahead();
    return call<D1_GAME_ABI uint32_t()>(0x00ef5630)();
}
D1_ENHANCED(00f034a0, sound_engine_start_enhanced);

D1_GAME_ABI void sound_engine_stop_enhanced() { call<D1_GAME_ABI void()>(0x00ef5700)(); }
D1_ENHANCED(00f034e0, sound_engine_stop_enhanced);

D1_GAME_ABI AudioSink* sink_create_enhanced(SinkSettings* settings, uint32_t kind, int32_t user) {
    const bool main = kind <= 1 || kind == 5 || kind == 6;
    if (main && settings->channel_mask == 0) settings->channel_mask = device_mask();
    return sink_create_for(settings, kind, user, kPcFrameSamples);
}
D1_ENHANCED(00f036f0, sink_create_enhanced);

D1_GAME_ABI uint32_t sink_open_enhanced(AudioSink* s, bool) {
    constexpr uint32_t kFail = 2, kSuccess = 1;
    s->port = audio::open_stream(frame_channels(s));
    if (s->port <= 0) return kFail;
    s->buffers = call<D1_GAME_ABI uint8_t*(int32_t, uint32_t)>(0x00e965e0)(memory_pool(), s->buffer_bytes * 2);
    if (!s->buffers) return kFail;
    std::memset(s->buffers, 0, size_t(s->buffer_bytes) * 2);
    s->buffer[0] = s->buffers;
    s->buffer[1] = s->buffers + s->buffer_bytes;
    return kSuccess;
}
D1_ENHANCED(00f03960, sink_open_enhanced);

D1_GAME_ABI void sink_close_enhanced(AudioSink* s) {
    if (s->capture) {
        call<D1_GAME_ABI void(void*)>(0x00f0c8f0)(s->capture);
        s->capture = nullptr;
    }
    if (s->port > 0) {
        audio::close_stream(s->port);
        s->port = 0;
    }
    s->buffer[0] = s->buffer[1] = nullptr;
    if (s->buffers) {
        call<D1_GAME_ABI void(int32_t, void*)>(0x00e96720)(memory_pool(), s->buffers);
        s->buffers = nullptr;
    }
}
D1_ENHANCED(00f03af0, sink_close_enhanced);

D1_GAME_ABI void audio_frame_enhanced() {
    constexpr uint32_t kFlushToZero = 0x8000;
    const uint32_t before = _mm_getcsr() & kFlushToZero;
    _mm_setcsr(_mm_getcsr() | kFlushToZero);
    call<D1_GAME_ABI void()>(0x00ef8c00)();  // the mixer
    const OutputDevices& devices = image_global<OutputDevices>(kOutputDevices);
    for (uint32_t i = 0; i < devices.count; ++i) {
        const AudioSink* s = devices.entries[i].sink;
        if (s->current) audio::write(s->port, reinterpret_cast<const float*>(s->current), kPcFrameSamples);
    }
    // Wwise's global lock, let go until the device needs more
    HostMutex* lock = host_mutex_at(&image_global<HostMutex*>(0x0294cfe0));
    host_mutex_unlock(lock);
    audio::wait();
    host_mutex_lock(lock);
    _mm_setcsr((_mm_getcsr() & ~kFlushToZero) | before);
}
D1_ENHANCED(00f03550, audio_frame_enhanced);

}  // namespace d1::wwise
