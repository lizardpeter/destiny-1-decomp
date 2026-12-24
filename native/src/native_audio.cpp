// The PC audio output (pc_audio.h): the streams' mix (pc_audio_mix.h) on the system's sound device (audio_device.h).
#include "pc_audio.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

#include "audio_device.h"
#include "audio_schedule.h"
#include "external_libraries/wwise/frame_size.h"
#include "port.h"
#include "os.h"
#include "pc_audio_mix.h"

namespace d1::audio {
namespace {
using Clock = std::chrono::steady_clock;
double ms(Clock::time_point t) { return std::chrono::duration<double, std::milli>(t.time_since_epoch()).count(); }

struct Output {
    std::mutex mutex;
    Mix mix;
    Schedule schedule{wwise::kPcFrameSamples};
    uint32_t channels = 0;  // the open device's; 0: none
    Clock::time_point last_taken{}, last_silent{}, next_try{};
    bool open = false;
    std::string why;  // it couldn't be opened, as last logged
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

// The device's thread takes the mix.
void device_takes(float* out, uint32_t frames, uint32_t channels) {
    Output& o = output();
    std::lock_guard lock(o.mutex);
    const uint32_t dry = o.mix.dry_runs();
    o.mix.take(out, frames, channels);
    o.last_taken = Clock::now();
    o.schedule.taken(ms(o.last_taken), frames);
    if (o.mix.dry_runs() == dry) return;
    o.schedule.ran_dry(ms(o.last_taken));
    if (dry < 20) log("audio: the output ran dry (%u); a mix begins %.1f ms ahead now", dry + 1, o.schedule.budget());
}

// Opens the default device when none is open (at most one try a second), again when it is gone or another is the
// default.
void open_device() {
    Output& o = output();
    if (o.open && device_running()) return;
    if (o.open) {
        log("audio: the output device is gone or no longer the default");
        device_close();
        o.open = false, o.next_try = {};
        std::lock_guard lock(o.mutex);
        o.channels = 0;
    }
    if (Clock::now() < o.next_try) return;
    o.next_try = Clock::now() + std::chrono::seconds(1);
    static const char* env = std::getenv("D1_AUDIO");  // D1_AUDIO=0: no sound (test runs)
    if (env && env[0] == '0') return;
    Device d;
    std::string why;
    const Clock::time_point opening = Clock::now();
    if (!(o.open = device_open(device_takes, d, why))) {
        if (why != o.why) log("audio: no sound: %s", why.c_str());
        o.why = why;
        return;
    }
    o.why.clear();
    std::lock_guard lock(o.mutex);
    o.channels = d.channels;
    const bool taken = o.last_taken >= opening;  // (the device's thread may have been quicker)
    if (!taken) o.last_taken = Clock::now();
    o.schedule.set_device(ms(o.last_taken), d.period, kRate);
    if (taken) o.schedule.taken(ms(o.last_taken), 0);
    log("audio: %s (%s), %u channels, %.1f ms period; %.1f ms in the device, a mix begins %.1f ms ahead", d.name.c_str(),
        d.driver.c_str(), d.channels, d.period * 1000.0 / kRate, device_buffered() * 1000.0 / kRate, o.schedule.budget());
}
}  // namespace

uint32_t device_channels() {
    open_device();
    Output& o = output();
    std::lock_guard lock(o.mutex);
    return o.channels ? o.channels : 8;
}
double output_delay_ms() {
    Output& o = output();
    std::lock_guard lock(o.mutex);
    return o.channels ? device_buffered() * 1000.0 / kRate + o.schedule.budget() : -1;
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
    static thread_local const bool first = (mixer_thread_priority(), true);
    (void)first;
    open_device();
    Output& o = output();
    std::unique_lock lock(o.mutex);
    o.schedule.done(ms(Clock::now()));
    // A device that takes nothing for a quarter second (or none) is played by the clock.
    for (;;) {
        const Clock::time_point now = Clock::now();
        const uint32_t queued = o.mix.queued();
        if (queued == UINT32_MAX) {  // no stream
            lock.unlock();
            std::this_thread::sleep_for(20ms);
            return;
        }
        if (o.channels && now - o.last_taken < 250ms) {
            const double wait_ms = o.schedule.begin_at(queued) - ms(now);
            if (wait_ms <= 0) return o.schedule.begun(ms(now), queued);
            lock.unlock();
            os::sleep_us(uint64_t(std::min(wait_ms, 25.) * 1000) + 1);
            lock.lock();
            continue;
        }
        constexpr uint32_t kTick = 240;  // 5 ms
        if (queued < 2 * kTick) return;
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
