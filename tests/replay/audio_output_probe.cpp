// The probe for verify_audio_output.py: external_libraries/wwise/audio_output.cpp (sound_engine_start 00f034a0,
// sound_engine_stop 00f034e0, sink_create 00f036f0, sink_open 00f03960, sink_close 00f03af0, audio_frame 00f03550)
// and the enhanced overrides (P0085), against the original.
//
// Stand-ins for libSceAudioOut, the memory pool, the mixer, the engine calls around them and the PC audio output
// log every call. Faithful side: the same calls with the same arguments in the same order, the same results, sinks
// and settings. Enhanced side: the original's calls as what they mean (a port's layout, the frames that reach it,
// its end) must be the PC output's: the same streams with the same samples, unlocked while waiting, and the same
// sinks and memory; an unset layout becomes the device's. The PC's frame is a quarter of the console's (P0144): sinks a quarter as
// large, a quarter of the samples, a look ahead of as long.
#include <xmmintrin.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "external_libraries/wwise/audio_output.h"
#include "external_libraries/wwise/frame_size.h"
#include "host_sync.h"
#include "pc_audio.h"

using namespace d1::wwise;
using d1::image_global;

namespace d1::wwise {
D1_GAME_ABI uint32_t sound_engine_start_enhanced();
D1_GAME_ABI void sound_engine_stop_enhanced();
D1_GAME_ABI AudioSink* sink_create_enhanced(SinkSettings*, uint32_t, int32_t);
D1_GAME_ABI uint32_t sink_open_enhanced(AudioSink*, bool);
D1_GAME_ABI void sink_close_enhanced(AudioSink*);
D1_GAME_ABI void audio_frame_enhanced();
}  // namespace d1::wwise

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return n ? next() % n : 0; }
// The calls, as text (console: C, meaning: S).
bool g_semantic;
std::string g_log, g_report;
template <class... A>
void put(const char* f, A... a) {
    char b[256];
    if constexpr (sizeof...(a) != 0) std::snprintf(b, sizeof b, f, a...);
    else std::snprintf(b, sizeof b, "%s", f);
    g_log += b, g_log += '\n';
}
#define C(...) (g_semantic ? void() : put(__VA_ARGS__))
#define S(...) (g_semantic ? put(__VA_ARGS__) : void())
uint64_t hash(const void* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}

// --- the case's choices ---
int32_t g_init_result, g_open_result;
int g_allocations_left;
uint32_t g_device;  // the PC device's channels

// --- memory: blocks in fixed places, so pointers compare ---
alignas(64) uint8_t g_memory[2][0x20000];
int g_blocks;
D1_GAME_ABI void* pool_allocate(int32_t pool, uint32_t size) {
    C("allocate %d %u", pool, size), S("allocate %d %u", pool, size);
    if (size > sizeof g_memory[0]) std::abort();
    if (g_allocations_left-- <= 0) return nullptr;
    uint8_t* p = g_memory[g_blocks++ % 2];
    std::memset(p, 0xa5, sizeof g_memory[0]);
    return p;
}
D1_GAME_ABI void pool_free(int32_t pool, void* p) { C("free %d %p", pool, p), S("free %d %p", pool, p); }
D1_GAME_ABI void* stub_memset(void* p, int32_t v, uint64_t n) { return C("memset %p %d %llu", p, v, (unsigned long long)n), std::memset(p, v, n); }

// --- libSceAudioOut ---
const char* layout(uint32_t format) {
    switch (format) {
    case 3: return "1";
    case 4: return "2";
    case 5: case 7: return "8";
    default: return "?";
    }
}
D1_GAME_ABI int32_t out_init() { return C("init"), g_init_result; }
D1_GAME_ABI int32_t out_open(int32_t user, int32_t type, int32_t index, uint32_t n, uint32_t rate, uint32_t param) {
    C("open %d %d %d %u %u %x", user, type, index, n, rate, param);
    if (n != 1024 || rate != 48000) S("not a 48 kHz frame");
    S("open %s", layout(param & 0xff));
    return g_open_result;
}
D1_GAME_ABI int32_t out_volume(int32_t port, uint32_t flags, const int32_t* v) {
    C("volume %d %x %d %d %d %d %d %d %d %d", port, flags, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
    return int32_t(below(2)) * -5;
}
D1_GAME_ABI int32_t out_output(int32_t port, const void* p) { return C("output %d %p", port, p), int32_t(below(2)) * -5; }
D1_GAME_ABI int32_t out_close(int32_t port) { return C("close %d", port), S("close %d", port), 0; }
struct OutParam { int32_t port; int32_t pad; const uint8_t* p; };
AudioSink g_sinks[3];
void S_frame(int32_t port, const void* p, uint32_t channels) {
    S("write %d %llx", port, (unsigned long long)hash(p, size_t(channels) * 4 * (g_semantic ? kPcFrameSamples : kFrameSamples)));
}
uint32_t channels_of(int32_t port) {
    for (AudioSink& s : g_sinks)
        if (s.port == port) return s.channels == 6 ? 8 : s.channels;
    return 0;
}
D1_GAME_ABI int32_t out_outputs(const OutParam* p, uint32_t n) {
    C("outputs %u", n);
    for (uint32_t i = 0; i < n; ++i) {
        C("  %d %p", p[i].port, p[i].p);
    }
    return S("wait"), 0;
}
D1_GAME_ABI int32_t lock(void* m) { return C("lock %p", m), S("lock"), 0; }
D1_GAME_ABI int32_t unlock(void* m) { return C("unlock %p", m), S("unlock"), 0; }

// --- the engine ---
D1_GAME_ABI uint8_t register_codec(uint32_t company, uint32_t codec, void* file, void* bank) {
    return C("codec %u %u %p %p", company, codec, file, bank), uint8_t(below(3));
}
uint32_t g_start_result;
D1_GAME_ABI uint32_t engine_start() { return C("start"), S("start"), g_start_result; }
D1_GAME_ABI void engine_stop() { C("stop"), S("stop"); }
D1_GAME_ABI void decoder_start(void* v) { C("decoder start %p", v); }
D1_GAME_ABI void decoder_stop(void* v) { C("decoder stop %p", v); }
D1_GAME_ABI uint32_t decoder_run(void* v) { return C("decoder run %p %x", v, _mm_getcsr() & 0x8000), 1; }
D1_GAME_ABI void capture_end(void* c) { C("capture end %p", c), S("capture end %p", c); }
alignas(16) uint8_t g_mix[3][0x8000];
bool g_null_buffer;
D1_GAME_ABI void mixer() {
    C("mix %x", _mm_getcsr() & 0x8000), S("mix %x", _mm_getcsr() & 0x8000);
    OutputDevices& d = image_global<OutputDevices>(kOutputDevices);
    for (uint32_t i = 0; i < d.count; ++i) d.entries[i].sink->current = g_null_buffer && i == 1 ? nullptr : g_mix[i];
}

// --- the sinks' virtuals for sink_create (the real ones are other cases) and audio_frame ---
uint32_t g_open_virtual;
D1_GAME_ABI void v_destroy(AudioSink* s) { C("destroy %p", (void*)s), S("destroy %p", (void*)s); }
D1_GAME_ABI uint32_t v_open(AudioSink* s, uint32_t recordable) {
    // (recording is the console's: it has no meaning for a stream)
    C("open sink %p %u", (void*)s, recordable & 0xff), S("open sink %p", (void*)s);
    return g_open_virtual;
}
D1_GAME_ABI void v_close(AudioSink* s) { C("close sink %p", (void*)s), S("close sink %p", (void*)s); }
uint32_t g_buffer_answers;
D1_GAME_ABI uint32_t v_buffer(AudioSink* s, OutParam* out) {
    const uint32_t i = uint32_t(s - g_sinks);
    if (!g_semantic && (g_buffer_answers >> i & 1)) return C("no buffer %u", i), 2;
    out->port = s->port, out->p = s->current;
    // (the PC takes the samples here, still under the lock: nothing can free them; the original after it)
    if (out->p) S_frame(out->port, out->p, channels_of(out->port));
    return C("buffer %u", i), 1;
}
OutputDevice g_devices[3];
SinkSettings g_settings;
void* g_vtable[16];

uint64_t g_original[8];
template <class F>
F* original(int which) { return reinterpret_cast<F*>(g_original[which]); }

// One run; what it leaves goes to the log.
void run(int which, int side) {  // side: 0 original, 1 faithful, 2 enhanced
#define PICK(name) (side == 0 ? original<decltype(name)>(which) : side == 1 ? &name : &name##_enhanced)
    AudioSink& s = g_sinks[0];
    switch (which) {
    case 0: {
        g_start_result = uint32_t(below(4));
        uint32_t& ahead = image_global<uint32_t>(0x018fb8ec);
        ahead = uint32_t(below(6));
        const uint32_t r = PICK(sound_engine_start)();
        C("= %u, ahead %u", r, ahead), S("= %u, ahead %u samples", r, (ahead + 1) * (side == 2 ? kPcFrameSamples : kFrameSamples));
        break;
    }
    case 1: PICK(sound_engine_stop)(); break;
    case 2: {
        const uint32_t kind = uint32_t(below(9));
        static const uint32_t kMasks[] = {0, 0, 3, 4, 0x3f, 0x63f, 0xf};
        g_settings = {uint32_t(next()), kMasks[below(7)]};
        const int32_t user = int32_t(below(4) ? below(100) : next());
        g_open_virtual = uint32_t(below(4) ? 1 : below(3));
        // The console always mixes 7.1 when no layout is set; the PC, the device's. (Compared as that.)
        const bool unset = g_settings.channel_mask == 0 && (kind < 2 || kind == 5 || kind == 6);
        const uint32_t device_mask = g_device == 8 ? 0x63f : g_device == 6 ? 0x3f : 3;
        if (g_semantic && side == 0 && unset) g_settings.channel_mask = device_mask;
        AudioSink* r = PICK(sink_create)(&g_settings, kind, user);
        if (auto* made = reinterpret_cast<AudioSink*>(g_memory[0]); side == 2 && g_blocks) made->samples *= 4, made->buffer_bytes *= 4;  // (also one that failed)
        C("= %p, settings %x %x", (void*)r, g_settings.unknown_00, g_settings.channel_mask);
        S("= %p, settings %x %x", (void*)r, g_settings.unknown_00, g_settings.channel_mask);
        break;
    }
    case 3: {
        static const uint32_t kChannels[] = {1, 2, 6, 8, 8, 2, 3, 0, 9, 7};
        s.channels = kChannels[below(g_semantic ? 6 : 10)];
        s.buffer_bytes = uint32_t(below(0x8000)) & ~3u;
        const uint32_t r = PICK(sink_open)(&s, below(2));
        C("= %u", r), S("= %u", r);
        // (own_library is the console library's; a failed open leaves its error in port there, 0 here)
        if (g_semantic) s.own_library = 1, s.port = s.port < 0 ? 0 : s.port;
        break;
    }
    case 4:
        s.port = int32_t(below(5)) - 1;
        s.capture = below(2) ? reinterpret_cast<void*>(0x1230) : nullptr;
        s.buffers = below(3) ? g_memory[0] : nullptr;
        PICK(sink_close)(&s);
        break;
    default: {
        static const uint32_t kChannels[] = {1, 2, 6, 8};
        const uint32_t count = uint32_t(below(4));
        for (uint32_t i = 0; i < 3; ++i) {
            g_sinks[i].channels = kChannels[below(4)];
            g_sinks[i].port = int32_t(10 + i);
            g_devices[i].sink = &g_sinks[i];
            for (size_t k = 0; k < sizeof g_mix[i]; k += 8) { const uint64_t v = next(); std::memcpy(g_mix[i] + k, &v, 8); }
        }
        g_buffer_answers = uint32_t(below(8));
        g_null_buffer = below(4) == 0;
        image_global<OutputDevices>(kOutputDevices) = {g_devices, count};
        const uint32_t csr = _mm_getcsr();
        const uint32_t set = (csr & ~0x8000u) | (below(2) ? 0x8000u : 0);
        _mm_setcsr(set);
        PICK(audio_frame)();
        const uint32_t after = _mm_getcsr();
        _mm_setcsr(csr);
        C("csr %x", (after ^ set) & 0x8000), S("csr %x", (after ^ set) & 0x8000);
        break;
    }
    }
#undef PICK
    for (AudioSink& k : g_sinks) C("sink %llx", (unsigned long long)hash(&k, sizeof k)), S("sink %llx", (unsigned long long)hash(&k, sizeof k));
    for (auto& m : g_memory) C("memory %llx", (unsigned long long)hash(m, sizeof m)), S("memory %llx", (unsigned long long)hash(m, sizeof m));
}
}  // namespace

// --- the PC's side ---
namespace d1 {
HostMutex* host_mutex_at(HostMutex** slot) {
    if (slot != &image_global<HostMutex*>(0x0294cfe0)) S("another mutex");
    return reinterpret_cast<HostMutex*>(slot);
}
int host_mutex_lock(HostMutex*) { return S("lock"), 0; }
int host_mutex_unlock(HostMutex*) { return S("unlock"), 0; }
}  // namespace d1
namespace d1::audio {
uint32_t device_channels() { return g_device; }
int open_stream(uint32_t channels) { return S("open %u", channels), g_open_result > 0 ? g_open_result : 0; }
void close_stream(int stream) { S("close %d", stream); }
void write(int stream, const float* samples, uint32_t frames) {
    if (frames != kPcFrameSamples) S("another length");
    S_frame(stream, samples, channels_of(stream));
}
void wait() { S("wait"); }
}  // namespace d1::audio

extern "C" {
uint64_t probe_fn(int i) {
    static const void* const kFns[] = {
        reinterpret_cast<const void*>(&out_init), reinterpret_cast<const void*>(&out_open),
        reinterpret_cast<const void*>(&out_volume), reinterpret_cast<const void*>(&out_output),
        reinterpret_cast<const void*>(&out_outputs), reinterpret_cast<const void*>(&out_close),
        reinterpret_cast<const void*>(&stub_memset), reinterpret_cast<const void*>(&lock),
        reinterpret_cast<const void*>(&unlock), reinterpret_cast<const void*>(&pool_allocate),
        reinterpret_cast<const void*>(&pool_free), reinterpret_cast<const void*>(&register_codec),
        reinterpret_cast<const void*>(&engine_start), reinterpret_cast<const void*>(&engine_stop),
        reinterpret_cast<const void*>(&decoder_start), reinterpret_cast<const void*>(&decoder_stop),
        reinterpret_cast<const void*>(&decoder_run), reinterpret_cast<const void*>(&capture_end),
        reinterpret_cast<const void*>(&mixer)};
    return reinterpret_cast<uint64_t>(kFns[i]);
}
void probe_set_original(int which, uint64_t addr) { g_original[which] = addr; }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_run(int which, uint64_t seed, uint64_t cases, uint64_t* checked) {
    // the sinks' vtable in the image: its virtuals are the probe's while sink_create runs
    void** const vtable = &image_global<void*>(0x01a0b070);
    g_vtable[0] = vtable[0] = reinterpret_cast<void*>(&v_destroy);
    g_vtable[2] = vtable[2] = reinterpret_cast<void*>(&v_open);
    g_vtable[3] = vtable[3] = reinterpret_cast<void*>(&v_close);
    g_vtable[10] = reinterpret_cast<void*>(&v_buffer);
    for (uint64_t c = 0; c < cases; ++c) {
        for (int pass = 0; pass < 2; ++pass) {
            g_semantic = pass == 1;
            std::string logs[2];
            for (int s = 0; s < 2; ++s) {
                g_seed = seed * 0x9E3779B97F4A7C15ull + c * 2 + uint64_t(pass) + 1;
                for (int i = 0; i < 8; ++i) next();
                static const uint32_t kDevices[] = {1, 2, 4, 6, 8};
                g_device = kDevices[below(5)];
                g_init_result = g_semantic || below(3) ? 0 : below(3) ? int32_t(0x8026000e) : int32_t(0x80260001);
                g_open_result = int32_t(below(4) ? 1 + below(50) : below(3) - 1 - below(2));
                g_allocations_left = below(5) ? 2 : 0;
                image_global<int32_t>(0x018fb910) = int32_t(next());
                g_blocks = 0;
                std::memset(g_memory, 0x5a, sizeof g_memory);
                for (AudioSink& k : g_sinks) {
                    for (size_t i = 0; i < sizeof k; ++i) reinterpret_cast<uint8_t*>(&k)[i] = uint8_t(next());
                    k.vtable = g_vtable;
                    k.own_library = 1;
                }
                g_log.clear();
                run(which, g_semantic ? (s ? 2 : 0) : s);
                logs[s] = g_log;
            }
            if (logs[0] != logs[1]) {
                g_report = std::string(g_semantic ? "enhanced" : "faithful") + "\n--- original\n" + logs[0] + "--- ours\n" + logs[1];
                return c + 1;
            }
            ++checked[pass];
        }
    }
    return 0;
}
}
