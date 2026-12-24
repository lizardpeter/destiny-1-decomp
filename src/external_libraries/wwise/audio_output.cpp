// Wwise's output end: starting and stopping its lower engine, the sinks and the audio frame (include/
// external_libraries/wwise/audio_output.h). Verified by tests/replay/verify_audio_output.py. The names are made up
// (records/names.tsv).
#include "external_libraries/wwise/audio_output.h"

#include <xmmintrin.h>

namespace d1::wwise {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
constexpr uint64_t kAudioOutInit = 0x012abfc0, kAudioOutOpen = 0x012abfd0, kAudioOutSetVolume = 0x012abfe0,
                   kAudioOutOutput = 0x012abff0, kAudioOutOutputs = 0x012abfb0, kAudioOutClose = 0x012ac000,
                   kMemset = 0x012aa980, kMutexLock = 0x012ab110, kMutexUnlock = 0x012ab120;
constexpr uint64_t kAllocate = 0x00e965e0, kFree = 0x00e96720, kAtrac9Voices = 0x0294d620;
int32_t memory_pool() { return image_global<int32_t>(0x018fb910); }
template <class R, class... A>
R virtual_call(AudioSink* s, size_t offset, A... args) {
    return reinterpret_cast<D1_GAME_ABI R (*)(AudioSink*, A...)>(s->vtable[offset / 8])(s, args...);
}
// A sink's buffer for this frame (SceAudioOutOutputParam).
struct SinkBuffer {
    int32_t port;
    uint8_t unknown_04[4];
    const void* samples;
};
static_assert(sizeof(SinkBuffer) == 0x10);
}  // namespace

D1_GAME_ABI uint32_t sound_engine_start() {
    constexpr uint32_t kAudiokinetic = 0, kAtrac9 = 12;
    // The ATRAC9 codec: no streamed sounds (00001df0 answers none), banks' ones by at9 voices (00f03c50).
    call<D1_GAME_ABI uint8_t(uint32_t, uint32_t, void*, void*)>(0x00eb9420)(
        kAudiokinetic, kAtrac9, &image_global<uint8_t>(0x00001df0), &image_global<uint8_t>(0x00f03c50));
    const uint32_t r = call<D1_GAME_ABI uint32_t()>(0x00ef5630)();
    call<D1_GAME_ABI void(void*)>(0x00f1bdb0)(&image_global<uint8_t>(kAtrac9Voices));  // the hardware decoder
    return r;
}
D1_FAITHFUL(00f034a0, sound_engine_start);

D1_GAME_ABI void sound_engine_stop() {
    call<D1_GAME_ABI void(void*)>(0x00f1bde0)(&image_global<uint8_t>(kAtrac9Voices));
    call<D1_GAME_ABI void()>(0x00ef5700)();
}
D1_FAITHFUL(00f034e0, sound_engine_stop);

// kind: 0 main, 1 main without recording, 2 voice, 3 personal, 4 controller speaker, 5 music, 6 music without
// recording.
AudioSink* sink_create_for(SinkSettings* settings, uint32_t kind, int32_t user, uint32_t frame) {
    int32_t type = 0;
    bool recordable = true;
    switch (kind) {
    case 0:
    case 1:
    case 5:
    case 6:
        recordable = kind == 0 || kind == 5;
        type = kind >= 5 ? 1 : 0;
        user = 0xff;
        if (settings->channel_mask == 0) settings->channel_mask = kSurround71;
        break;
    case 2: settings->channel_mask = kStereo, type = 2; break;
    case 3: settings->channel_mask = kStereo, type = 3; break;
    case 4: settings->channel_mask = kMono, type = 4; break;
    case 7: return nullptr;
    default: break;
    }
    auto* s = call<D1_GAME_ABI AudioSink*(int32_t, uint32_t)>(kAllocate)(memory_pool(), sizeof(AudioSink));
    if (!s) return nullptr;
    const uint32_t mask = settings->channel_mask;
    s->channel_mask = mask;
    s->channels = uint32_t(__builtin_popcount(mask));
    s->samples = s->channels == 6 ? 8 * frame : s->channels * frame;
    s->capture = nullptr;
    s->current = nullptr;
    s->mixed_samples = 0;
    s->valid_samples = 0;
    s->state = 0x2b;
    s->mix_mask = mask;
    s->buffer_bytes = s->samples * 4;
    s->vtable = &image_global<void*>(0x01a0b070);
    s->port = 0;
    s->type = type;
    s->user = user;
    s->buffers = nullptr;
    s->next_buffer = 0;
    s->wanted = 0;
    s->own_library = 1;
    s->buffer[1] = nullptr;
    s->buffer[0] = nullptr;
    if (virtual_call<uint32_t>(s, 0x10, uint32_t(recordable)) == 1) return s;
    virtual_call<void>(s, 0x18);
    const int32_t pool = memory_pool();
    virtual_call<void>(s, 0x00);
    call<D1_GAME_ABI void(int32_t, void*)>(kFree)(pool, s);
    return nullptr;
}
D1_GAME_ABI AudioSink* sink_create(SinkSettings* settings, uint32_t kind, int32_t user) {
    return sink_create_for(settings, kind, user, kFrameSamples);
}
D1_FAITHFUL(00f036f0, sink_create);

D1_GAME_ABI uint32_t sink_open(AudioSink* s, bool recordable) {
    constexpr uint32_t kFail = 2, kSuccess = 1;
    const int32_t r = call<D1_GAME_ABI int32_t()>(kAudioOutInit)();
    if (r != 0) {
        if (r != int32_t(0x8026000e)) return kFail;  // (started already)
        s->own_library = 0;
    }
    int32_t volume[8] = {0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000};
    uint32_t format;
    switch (s->channels) {
    case 1: format = 3; break;
    case 2: format = 4; break;
    case 6: format = 5, volume[6] = volume[7] = 0; break;
    case 8: format = 7; break;
    default: return kFail;
    }
    s->port = call<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t, uint32_t, uint32_t, uint32_t)>(kAudioOutOpen)(
        s->user, s->type, 0, kFrameSamples, 48000, uint32_t(!recordable) << 16 | format);
    if (s->port <= 0) return kFail;
    call<D1_GAME_ABI int32_t(int32_t, uint32_t, const int32_t*)>(kAudioOutSetVolume)(s->port, 0xff, volume);
    s->buffers = call<D1_GAME_ABI uint8_t*(int32_t, uint32_t)>(kAllocate)(memory_pool(), s->buffer_bytes * 2);
    if (!s->buffers) return kFail;
    call<D1_GAME_ABI void*(void*, int32_t, uint64_t)>(kMemset)(s->buffers, 0, uint32_t(s->buffer_bytes * 2));
    s->buffer[0] = s->buffers;
    s->buffer[1] = s->buffers + s->buffer_bytes;
    return kSuccess;
}
D1_FAITHFUL(00f03960, sink_open);

D1_GAME_ABI void sink_close(AudioSink* s) {
    if (s->capture) {
        call<D1_GAME_ABI void(void*)>(0x00f0c8f0)(s->capture);
        s->capture = nullptr;
    }
    if (s->port > 0) {
        call<D1_GAME_ABI int32_t(int32_t, const void*)>(kAudioOutOutput)(s->port, nullptr);  // (what is queued plays out)
        call<D1_GAME_ABI int32_t(int32_t)>(kAudioOutClose)(s->port);
        s->port = 0;
    }
    s->buffer[1] = nullptr;
    s->buffer[0] = nullptr;
    if (s->buffers) {
        call<D1_GAME_ABI void(int32_t, void*)>(kFree)(memory_pool(), s->buffers);
        s->buffers = nullptr;
    }
}
D1_FAITHFUL(00f03af0, sink_close);

D1_GAME_ABI void audio_frame() {
    constexpr uint32_t kFlushToZero = 0x8000;
    const uint32_t before = _mm_getcsr() & kFlushToZero;
    _mm_setcsr(_mm_getcsr() | kFlushToZero);
    call<D1_GAME_ABI uint32_t(void*)>(0x00f1beb0)(&image_global<uint8_t>(kAtrac9Voices));  // the hardware decoder's jobs
    call<D1_GAME_ABI void()>(0x00ef8c00)();  // the mixer
    OutputDevices& devices = image_global<OutputDevices>(kOutputDevices);
    auto* buffers = static_cast<SinkBuffer*>(__builtin_alloca(uint64_t(devices.count) * sizeof(SinkBuffer)));
    uint32_t n = 0;
    if (devices.count) {
        OutputDevice* d = devices.entries;
        do {
            n += virtual_call<uint32_t>(d->sink, 0x50, &buffers[n]) == 1;
            ++d;
        } while (d != devices.entries + devices.count);
    }
    void* lock = &image_global<uint8_t>(0x0294cfe0);  // Wwise's global lock, let go while the output blocks
    call<D1_GAME_ABI int32_t(void*)>(kMutexUnlock)(lock);
    call<D1_GAME_ABI int32_t(const SinkBuffer*, uint32_t)>(kAudioOutOutputs)(buffers, n);
    call<D1_GAME_ABI int32_t(void*)>(kMutexLock)(lock);
    _mm_setcsr((_mm_getcsr() & ~kFlushToZero) | before);
}
D1_FAITHFUL(00f03550, audio_frame);

}  // namespace d1::wwise
