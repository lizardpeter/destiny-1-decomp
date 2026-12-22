// The PC audio output (pc_audio.h) on SDL's audio (WASAPI on Windows): the device's thread takes the streams' mix
// (pc_audio_mix.h) and wakes the game's audio thread when it needs more.
#include "pc_audio.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "hle.h"
#include "pc_audio_mix.h"
#if D1_FRONTEND_SDL
#include <SDL.h>
#endif

namespace d1::audio {
namespace {
using Clock = std::chrono::steady_clock;

struct Output {
    std::mutex mutex;
    std::condition_variable taken;
    Mix mix;
    uint32_t channels = 0;  // the open device's; 0: none
    Clock::time_point last_taken{}, last_silent{}, next_try{};
#if D1_FRONTEND_SDL
    SDL_AudioDeviceID device = 0;
#endif
};
// (never destroyed: the device's thread may still run at exit)
Output& output() {
    static Output& o = *new Output;
    return o;
}

// D1_AUDIO_DUMP=<file>: what the game plays, as raw 32-bit float frames (tests).
void dump(const float* samples, size_t n) {
    static FILE* f = [] {
        const char* path = std::getenv("D1_AUDIO_DUMP");
        return path ? std::fopen(path, "wb") : nullptr;
    }();
    if (f) std::fwrite(samples, sizeof *samples, n, f), std::fflush(f);
}

#if D1_FRONTEND_SDL
void SDLCALL device_takes(void*, Uint8* out, int bytes) {
    Output& o = output();
    {
        std::lock_guard lock(o.mutex);
        const uint32_t channels = o.channels ? o.channels : 2;
        const uint32_t frames = uint32_t(bytes) / (channels * sizeof(float)), dry = o.mix.dry_runs();
        o.mix.take(reinterpret_cast<float*>(out), frames, channels);
        o.last_taken = Clock::now();
        if (o.mix.dry_runs() != dry && dry < 20)
            log("audio: the output ran dry (%u); %u samples kept ahead now", dry + 1, o.mix.lead());
    }
    o.taken.notify_all();
}

// Opens the default device when none is open (at most one try a second), again when the one that was is gone.
void open_device() {
    Output& o = output();
    if (o.device && SDL_GetAudioDeviceStatus(o.device) == SDL_AUDIO_STOPPED) {
        log("audio: the output device is gone");
        SDL_CloseAudioDevice(o.device);
        o.device = 0;
        std::lock_guard lock(o.mutex);
        o.channels = 0;
    }
    if (o.device || Clock::now() < o.next_try) return;
    const bool first = o.next_try == Clock::time_point{};
    o.next_try = Clock::now() + std::chrono::seconds(1);
    static const char* env = std::getenv("D1_AUDIO");  // D1_AUDIO=0: no sound (test runs)
    if (env && env[0] == '0') return;
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        if (first) log("audio: no audio system: %s", SDL_GetError());
        return;
    }
    SDL_AudioSpec want{}, have{};
    want.freq = int(kRate), want.format = AUDIO_F32SYS, want.channels = 2, want.samples = 256;
    want.callback = device_takes;
#if SDL_VERSION_ATLEAST(2, 24, 0)
    SDL_AudioSpec own{};
    char* name = nullptr;
    if (SDL_GetDefaultAudioInfo(&name, &own, 0) == 0 && own.channels) want.channels = own.channels;
#endif
    if (want.channels != 1 && want.channels != 2 && want.channels != 4 && want.channels != 6 && want.channels != 8) want.channels = 2;
    // (paused until started below, so the callback sees the layout)
    o.device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (!o.device) {
        if (first) log("audio: no output device: %s", SDL_GetError());
        return;
    }
    {
        std::lock_guard lock(o.mutex);
        o.channels = have.channels;
        o.mix.set_period(have.samples);
        o.last_taken = Clock::now();
    }
#if SDL_VERSION_ATLEAST(2, 24, 0)
    log("audio: %s (%s), %d channels, %d-sample period, %u samples kept ahead", name ? name : "default device",
        SDL_GetCurrentAudioDriver(), have.channels, have.samples, o.mix.lead());
    SDL_free(name);
#endif
    SDL_PauseAudioDevice(o.device, 0);
}
#else
void open_device() {}
#endif
}  // namespace

uint32_t device_channels() {
    open_device();
    Output& o = output();
    std::lock_guard lock(o.mutex);
    return o.channels ? o.channels : 8;
}
int open_stream(uint32_t channels) {
    Output& o = output();
    std::lock_guard lock(o.mutex);
    const int id = o.mix.open(channels);
    log("audio: stream %d, %u channels", id, channels);
    return id;
}
void close_stream(int stream) {
    Output& o = output();
    std::lock_guard lock(o.mutex);
    o.mix.close(stream);
}
void write(int stream, const float* samples, uint32_t frames) {
    Output& o = output();
    std::lock_guard lock(o.mutex);
    if (stream == 1) dump(samples, size_t(frames) * o.mix.stream_channels(stream));
    o.mix.write(stream, samples, frames);
}
void wait() {
    using namespace std::chrono_literals;
    open_device();
    Output& o = output();
    std::unique_lock lock(o.mutex);
    // A device that takes nothing for a quarter second (or none) is played by the clock.
    while (!o.mix.wants_more()) {
        const Clock::time_point now = Clock::now();
        if (o.mix.queued() == UINT32_MAX) {  // no stream
            lock.unlock();
            std::this_thread::sleep_for(20ms);
            return;
        }
        if (o.channels && now - o.last_taken < 250ms) {
            o.taken.wait_for(lock, 50ms);
            continue;
        }
        constexpr uint32_t kTick = 240;  // 5 ms
        static float silent[kTick * 8];
        const Clock::time_point due = std::max(o.last_silent + 5ms, now - 100ms);
        if (due > now) {
            lock.unlock();
            std::this_thread::sleep_until(due);
            lock.lock();
        }
        o.last_silent = due;
        o.mix.take(silent, kTick, 8);
    }
}

}  // namespace d1::audio
