// Voice chat (native_voice.h): the codec and playing (voice_chat.h) between the engine and the system's microphone and
// headset (voice_device.h).
#include "native_voice.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "port.h"
#include "settings.h"
#include "voice_chat.h"
#include "voice_device.h"

namespace d1 {
namespace {
using namespace voice;
static_assert(kVoiceFrameBytes == kFrameBytes && kVoiceRate == uint32_t(kRate));

enum class Mode { off, key, open };
Mode mode() {
    static const Mode m = [] {
        const std::string& s = settings().voice_chat;
        if (s == "off") return Mode::off;
        if (s == "open") return Mode::open;
        if (s != "push_to_talk") log("settings: voice_chat '%s' is not push_to_talk, open or off; using push_to_talk", s.c_str());
        return Mode::key;
    }();
    return m;
}
double now_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Talker {
    Listening codec;  // under Chat::decoding
    Playout headset, mix;
    float gain = 1, played = 1;  // played: the headset's, following gain
};
struct Chat {
    std::mutex decoding;  // taken before the other: decoding never holds the devices' threads up
    std::mutex mutex;
    Speaking speaking;
    Rate rate;
    Talker talkers[kVoiceTalkers];
    std::atomic<bool> allowed{false}, key{false};
    double key_until = 0;
    bool said = false;     // the last samples were sent
    uint32_t sent = 0, heard = 0;
    double last_log = 0;
    int where = -1;        // the game's setting, as last logged
};
// (never destroyed: the devices' threads run at exit)
Chat& chat() {
    static Chat& c = *new Chat;
    return c;
}

// The device's thread: the microphone's samples.
void said(const float* samples, uint32_t n) {
    Chat& c = chat();
    std::lock_guard lock(c.mutex);
    constexpr double kTailMs = 150;  // a word's end after the key is let go
    const double now = now_ms();
    if (c.key) c.key_until = now + kTailMs;
    const bool send = c.allowed && (mode() == Mode::open || now < c.key_until);
    if (send) c.speaking.add(samples, n);
    else if (c.said) c.speaking.stop();
    c.said = send;
}
// The device's thread: what the headset plays, all talkers together.
void wanted(float* out, uint32_t n) {
    Chat& c = chat();
    std::fill(out, out + n, 0.f);
    std::lock_guard lock(c.mutex);
    const double now = now_ms();
    float some[kRate / 50];
    for (uint32_t at = 0; at < n;) {
        const uint32_t now_n = std::min<uint32_t>(n - at, std::size(some));
        for (Talker& t : c.talkers) {
            if (!t.headset.take(some, now_n, now)) continue;
            for (uint32_t i = 0; i < now_n; ++i) out[at + i] += some[i] * (t.played += (t.gain - t.played) * 0.01f);
        }
        at += now_n;
    }
    for (uint32_t i = 0; i < n; ++i) out[i] = std::clamp(out[i], -1.f, 1.f);
}

// Tests without devices. D1_VOICE_MIC=<file>: the microphone is this file (raw 32-bit float, 48 kHz, mono), over and
// over, with the key held. D1_VOICE_DUMP=<file>: what the headset would play, as such a file.
struct TestLines {
    const char* mic = std::getenv("D1_VOICE_MIC");
    const char* dump = std::getenv("D1_VOICE_DUMP");
    std::atomic<bool> on{false};
};
TestLines& test_lines() {
    static TestLines& t = *new TestLines;
    return t;
}
void run_test_lines() {
    TestLines& t = test_lines();
    std::vector<float> mic;
    if (FILE* f = t.mic ? std::fopen(t.mic, "rb") : nullptr) {
        float b[1024];
        while (const size_t n = std::fread(b, sizeof *b, std::size(b), f)) mic.insert(mic.end(), b, b + n);
        std::fclose(f);
    }
    FILE* const out = t.dump ? std::fopen(t.dump, "wb") : nullptr;
    auto due = std::chrono::steady_clock::now();
    for (size_t at = 0;; at += kFrameSamples) {
        std::this_thread::sleep_until(due += std::chrono::milliseconds(10));
        if (!t.on) continue;
        float b[kFrameSamples];
        if (!mic.empty()) {
            for (int i = 0; i < kFrameSamples; ++i) b[i] = mic[(at + size_t(i)) % mic.size()];
            said(b, kFrameSamples);
        }
        if (out) wanted(b, kFrameSamples), std::fwrite(b, sizeof *b, kFrameSamples, out), std::fflush(out);
    }
}
bool talker_ok(int t) { return t >= 0 && t < kVoiceTalkers; }
}  // namespace

void voice_start() {
    static constexpr const char* kNames[] = {"off", "push to talk", "open microphone"};
    log("voice: %s; %s", kNames[int(mode())], voice_has_microphone() ? "a microphone" : "no microphone");
    TestLines& t = test_lines();
    if (t.mic) voice_talk_key(true);
    static std::once_flag once;
    if (t.mic || t.dump) std::call_once(once, [] { std::thread(run_test_lines).detach(); });
}
void voice_stop() {
    voice_tick(false);
    voice_send(false);
    voice_silence(-1);
}
void voice_tick(bool company) {
    if (mode() == Mode::off) return;
    TestLines& t = test_lines();
    t.on = company;
    if (!t.mic) microphone(company, said);
    if (!t.dump) headset(company, wanted);
    Chat& c = chat();
    std::lock_guard lock(c.mutex);
    const double now = now_ms();
    if ((c.sent || c.heard) && now - c.last_log > 60000) {
        log("voice: %u frames sent, %u heard", c.sent, c.heard);
        c.sent = c.heard = 0, c.last_log = now;
    }
}
bool voice_has_microphone() { return mode() != Mode::off && (test_lines().mic || microphone_present()); }
void voice_send(bool on) { chat().allowed = on; }
void voice_talk_key(bool down) { chat().key = down || test_lines().mic; }
bool voice_frame_waiting() {
    Chat& c = chat();
    std::lock_guard lock(c.mutex);
    return c.speaking.waiting();
}
uint32_t voice_next_frame(uint8_t* out) {
    Chat& c = chat();
    std::lock_guard lock(c.mutex);
    const uint32_t size = c.speaking.next(out);
    return c.sent += size != 0, size;
}
void voice_link(double waited_ms) {
    Chat& c = chat();
    std::lock_guard lock(c.mutex);
    if (!c.rate.tick(waited_ms, now_ms())) return;
    c.speaking.set_rate(c.rate.bits());
    log("voice: %d kbit/s", c.rate.bits() / 1000);
}

void voice_hear(int talker, const uint8_t* frame, uint32_t size, uint32_t lost, float gain, bool to_headset, bool to_mix) {
    if (!talker_ok(talker) || mode() == Mode::off) return;
    Chat& c = chat();
    Talker& t = c.talkers[talker];
    std::lock_guard decoding(c.decoding);
    const std::vector<float>& s = t.codec.decode(frame, size, lost);
    if (s.empty()) return;
    std::lock_guard lock(c.mutex);
    const double now = now_ms();
    if (!c.heard++ && !c.sent) c.last_log = now - 55000;  // (a line in the log soon after the first)
    if (to_headset && to_mix && !headset_apart()) to_headset = false;  // "both", on one device: once is enough
    if (const int now_heard = to_headset + 2 * to_mix; now_heard != c.where) {
        static constexpr const char* kWhere[] = {"nowhere", "on the headset", "in the game's sound", "on the headset and in the game's sound"};
        log("voice: others are heard %s", kWhere[c.where = now_heard]);
    }
    t.gain = gain;
    if (to_headset) t.headset.add(s.data(), uint32_t(s.size()), now);
    if (to_mix) t.mix.add(s.data(), uint32_t(s.size()), now);
}
void voice_gain(int talker, float gain) {
    if (!talker_ok(talker)) return;
    Chat& c = chat();
    std::lock_guard lock(c.mutex);
    c.talkers[talker].gain = gain;
}
void voice_silence(int talker) {
    Chat& c = chat();
    std::lock_guard decoding(c.decoding);
    std::lock_guard lock(c.mutex);
    for (int i = 0; i < kVoiceTalkers; ++i) {
        if (talker != -1 && talker != i) continue;
        c.talkers[i].headset.clear(), c.talkers[i].mix.clear();
        c.talkers[i].codec.reset();
    }
}
uint32_t voice_mix(int talker, int16_t* out, uint32_t frames) {
    if (!talker_ok(talker)) return 0;
    Chat& c = chat();
    float some[2048];
    frames = std::min<uint32_t>(frames, std::size(some));
    std::lock_guard lock(c.mutex);
    const uint32_t n = c.talkers[talker].mix.take(some, frames, now_ms());
    for (uint32_t i = 0; i < n; ++i) out[i] = int16_t(std::lround(std::clamp(some[i], -1.f, 1.f) * 32767));
    return n;
}

}  // namespace d1
