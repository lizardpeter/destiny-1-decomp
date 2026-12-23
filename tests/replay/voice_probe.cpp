// The probe for verify_voice.py: engine/platform/voice.cpp and the enhanced overrides (P0098). The console's voice
// library, the engine's lock and its memory are stand-ins that log each call; the engine's own small helpers run as they
// are in the image. The voice engine's data is made up anew for every case and compared after it.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/voice.h"
#include "native_voice.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
alignas(16) VoiceData g_data;
alignas(16) uint8_t g_out[0x400];
int16_t g_heard[2][0x1000];
uint8_t g_record[0x20];
int32_t g_ports;
uint32_t bits(float f) { uint32_t u; return std::memcpy(&u, &f, 4), u; }
// A place in what the case is about, by name: the stack's are only "own".
const char* at(const void* p) {
    static char b[8][32];
    static int i;
    char* const s = b[i++ & 7];
    const auto in = [&](const void* base, size_t n, const char* name) {
        const size_t d = size_t(static_cast<const uint8_t*>(p) - static_cast<const uint8_t*>(base));
        return d < n && (std::snprintf(s, sizeof b[0], "%s+%zx", name, d), true);
    };
    if (in(&g_data, sizeof g_data, "data") || in(&image_global<uint8_t>(kVoiceRemotes), kVoiceRemoteGroups * sizeof(RemoteVoice), "remotes") ||
        in(g_out, sizeof g_out, "out") || in(g_heard, sizeof g_heard, "heard") || in(g_record, sizeof g_record, "record") ||
        in(&image_global<uint8_t>(0), 0x3000000, "image"))
        return s;
    return "own";
}

ABI void s_arena(VoiceData** out, const char* name, uint64_t size, uint32_t align, int32_t heap, uint32_t a, uint32_t b, uint32_t c, const void* f) {
    put("arena %s '%s' %llx %x %x %x %x %x %s", at(out), name, (unsigned long long)size, align, heap, a, b, c, at(f)), *out = &g_data;
}
ABI void s_arena_end(VoiceData** p) { put("arena end %s", at(p)), *p = nullptr; }
ABI void* s_set(void* p, int v, uint64_t n) { return put("set %s %x %llx", at(p), v, (unsigned long long)n), std::memset(p, v, n); }
ABI void* s_copy(void* a, const void* b, uint64_t n) { return put("copy %s %s %llx", at(a), at(b), (unsigned long long)n), std::memcpy(a, b, n); }
ABI void s_lock(uint32_t id, int32_t w) { put("lock %x %x", id, w); }
ABI void s_unlock(uint32_t id, int32_t w) { put("unlock %x %x", id, w); }
ABI void s_begin(void* p) { put("begin %s", at(p)), image_global<int32_t>(kVoiceThreadRuns) = 1; }
ABI int64_t s_now() { return put("now"), int64_t(next()); }
ABI void s_join(void* p) { put("thread join %s %d", at(p), image_global<int32_t>(kVoiceThreadRuns)); }
ABI void s_thread_end(void* p) { put("thread end %s", at(p)); }
ABI int32_t s_pad_user() { return put("pad user"), 100; }
ABI int32_t s_create(int32_t* port, const uint64_t* p) {
    put("SCE create %s %llx %llx %llx", at(port), (unsigned long long)p[0], (unsigned long long)p[1], (unsigned long long)(uint32_t(p[0]) == 4 ? p[2] : 0));
    return *port = ++g_ports, 0;
}
ABI int32_t s_delete(int32_t p) { return put("SCE delete %x", p), 0; }
ABI int32_t s_mute(int32_t p, uint32_t on) { return put("SCE mute %x %x", p, on & 0xff), 0; }
ABI int32_t s_connect(int32_t a, int32_t b) { return put("SCE connect %x %x", a, b), 0; }
ABI int32_t s_disconnect(int32_t a, int32_t b) { return put("SCE disconnect %x %x", a, b), 0; }
ABI int32_t s_info(int32_t p, uint32_t* i) {
    put("SCE info %x", p);
    for (int k = 0; k < 8; ++k) i[k] = uint32_t(next());
    static const uint32_t frames[] = {19, 19, 19, 1, 2, 5};
    i[5] = frames[below(6)], i[4] = below(4) ? uint32_t(below(300)) : below(2) ? i[5] : 0;
    return 0;
}
ABI int32_t s_read(int32_t p, uint8_t* to, uint32_t* n) {
    put("SCE read %x %s %x", p, at(to), *n);
    *n = below(9) ? uint32_t(1 + below(*n)) : 0;
    for (uint32_t i = 0; i < *n; ++i) to[i] = uint8_t(next());
    return 0;
}
ABI int32_t s_write(int32_t p, const uint8_t* from, uint32_t* n, int32_t lost) {
    put("SCE write %x %s %x %x", p, at(from), *n, lost);
    if (!below(4)) *n /= 2;
    return 0;
}
ABI int32_t s_attribute(int32_t p, uint32_t what, uint8_t* to, uint32_t n) { return put("SCE attribute %x %x %x", p, what, n), *to = uint8_t(below(2)), 0; }
ABI int32_t s_reset(int32_t p) { return put("SCE reset %x", p), 0; }
ABI int32_t s_volume(int32_t p, float v) { return put("SCE volume %x %x", p, bits(v)), 0; }
ABI int32_t s_init(const uint64_t* p, uint32_t version) {
    return put("SCE init %x %llx %llx %llx %llx %x", uint32_t(p[0]), (unsigned long long)p[1], (unsigned long long)p[2], (unsigned long long)p[3],
               (unsigned long long)p[4], version), 0;
}
ABI int32_t s_resources(uint64_t* p) { return put("SCE resources"), *p = 1, 0; }
ABI int32_t s_start(const uint64_t* p) { return put("SCE start %s %x", at(reinterpret_cast<void*>(p[0])), uint32_t(p[1])), 0; }
ABI int32_t s_users(int32_t* u) {
    put("SCE users");
    for (int i = 0; i < 4; ++i) u[i] = below(2) ? 100 + i : -1;
    return 0;
}
ABI int32_t s_stop() { return put("SCE stop"), 0; }
ABI int32_t s_end() { return put("SCE end"), 0; }
ABI int32_t s_party_end() { return put("SCE party end"), 0; }
ABI int32_t s_party() { return put("SCE party"), 0; }

struct Case {
    int32_t user;
    uint64_t id;
    int32_t frames;
    float quiet;
    uint8_t open;
    uint32_t packets;  // the room for them
} g_case;
int32_t port() { return ++g_ports; }
void make(int which, uint64_t seed) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which) + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear(), g_ports = 0x100;
    const auto fill = [](void* p, size_t n) { while (n--) static_cast<uint8_t*>(p)[n] = uint8_t(next()); };
    fill(&g_data, sizeof g_data), fill(g_out, sizeof g_out), fill(g_record, sizeof g_record), std::memset(g_heard, 0x11, sizeof g_heard);
    image_global<uint32_t>(kVoiceLock) = 0x77;
    image_global<int32_t>(kVoiceThreadRuns) = 1;
    image_global<uint8_t>(kVoiceInMix) = uint8_t(below(2)), image_global<uint8_t>(kVoiceNotOnHeadset) = uint8_t(below(2));
    static const int32_t heap = 0x31;
    image_global<const int32_t*>(0x0196c478) = below(3) ? &heap : nullptr;
    image_global<VoiceData*>(kVoiceData) = which == 0 ? nullptr : &g_data;
    for (int i = 0; i < kVoiceRemoteTalkers; ++i) {
        VoiceTalker& t = g_data.talkers[i];
        t.id = i, t.quiet = float(below(5)) / 4, t.flags = below(3) ? 2 : uint8_t(below(4)), t.pad_03 = 0;
        t.next = below(4) ? uint16_t(below(0x800)) : 0xffff;
    }
    if (!below(6))
        for (VoiceTalker& t : g_data.talkers) t.flags = below(20) ? uint8_t(below(2) * 3) : t.flags;  // hardly anyone
    LocalTalker& l = g_data.local;
    l.id = int32_t(below(3)), l.user = int32_t(below(5)) - 1, l.next = uint16_t(below(0x800)), l.flags = uint8_t(below(4));
    if (!below(8)) l.next = 0x7ff;
    const int mine = int(below(4));  // the group that is the player's
    const bool joined = which != 3;
    for (int i = 0; i < kVoiceLocalGroups; ++i) {
        LocalVoice& g = g_data.locals[i];
        for (VoicePort* p : {&g.microphone, &g.encoded, &g.headset}) *p = below(5) ? VoicePort{port(), 1} : VoicePort{kNoPort, -1};
        g.user = below(3) ? i : -1;
        g.talker = joined && i == mine ? l.id : below(3) ? -1 : 50 + i;
        g.has_microphone = uint8_t(below(2));
    }
    const int crowd = int(below(4));
    for (int i = 0; i < kVoiceRemoteGroups; ++i) {
        RemoteVoice& r = image_global<RemoteVoice[kVoiceRemoteGroups]>(kVoiceRemotes)[i];
        fill(&r, sizeof r);
        for (VoicePort* p : {&r.encoded, &r.sound, &r.headset}) *p = {port(), 0};
        r.quiet = float(below(5)) / 4;
        r.state = crowd == 3 ? 1 : int32_t(below(3)), r.talker = r.state == 1 ? int32_t(below(6)) + 6 * (i % 3) : below(9) ? -1 : 40;
    }
    g_case.open = below(8) != 0;
    g_case.user = below(4) ? l.user : int32_t(below(4));
    g_case.id = below(kVoiceRemoteTalkers) | 0xbeefcafe00000000;
    g_case.frames = int32_t(below(4) ? below(400) : below(0x900));
    g_case.quiet = float(below(5)) / 4;
    g_case.packets = below(3) ? 0xe0 : uint32_t(below(0x300));
    if (which == 13) {
        VoiceRing& r = image_global<VoiceRing>(kVoiceRings + (g_case.id & 0xff) * sizeof(VoiceRing));
        for (int i = 0; i < 0x800; ++i) r.samples[i] = int16_t(next());
        r.written = int32_t(below(0x800)), r.read = below(3) ? int32_t(below(0x800)) : r.written;
        if (!below(6)) g_case.frames = 0x800 - r.read;  // just to the ring's end
    }
    if (which == 11) {  // a packet near the number that is due
        const uint32_t due = g_data.talkers[g_case.id & 0xff].next;
        static const int near[] = {0, 0, 0, 1, 2, 9, -1, -2, -16, -17, -700, 700, 1023, 1024, 1025, -1024, -1025};
        const uint32_t number = (below(6) ? due + uint32_t(near[below(17)]) : uint32_t(next())) & 0x7ff;
        const uint16_t h = uint16_t(number << 5 | (below(3) ? 19 : below(32)));
        std::memcpy(g_record, &h, 2);
    }
}
void run(int which, uint64_t seed, void* f) {
    make(which, seed);
    uint8_t* const self = &g_case.open;
    const int32_t user = g_case.user;
    const uint64_t id = g_case.id;
    int32_t bytes = 0x1234, count = 0x2345;
    uint64_t r = 0;
    using Plain = ABI void (*)(uint8_t*);
    using Local = ABI uint8_t (*)(uint8_t*, int32_t);
    using Remote = ABI uint8_t (*)(uint8_t*, uint64_t);
    switch (which) {
    case 0: case 1: case 2: reinterpret_cast<Plain>(f)(self); break;
    case 8: r = reinterpret_cast<decltype(&voice_packets)>(f)(self, user, g_out, g_case.packets, &bytes, &count); break;
    case 9: case 10: r = reinterpret_cast<Remote>(f)(self, id); break;
    case 11: r = reinterpret_cast<ABI uint8_t (*)(uint8_t*, uint64_t, const uint8_t*, int32_t, int32_t)>(f)(self, id, g_record, 0x15, 0); break;
    case 13: {
        VoiceBuffers b{};
        b.channels = int32_t(below(8) ? 1 : below(3)), b.channel[0] = g_heard[0], b.channel[1] = g_heard[1];
        r = reinterpret_cast<decltype(&voice_ring_read)>(f)(&image_global<VoiceRing>(kVoiceRings + (id & 0xff) * sizeof(VoiceRing)), &b, g_case.frames, &count);
        break;
    }
    case 14: reinterpret_cast<decltype(&voice_talker_quiet)>(f)(g_case.quiet, self, id); break;
    default: r = reinterpret_cast<Local>(f)(self, user);
    }
    if (which == 4 || which == 9) g_data.local.pad_03 = g_data.talkers[id & 0xff].pad_03 = 0;  // (padding: the original writes it)
    uint64_t h = 1;
    const auto mix = [&](const void* p, size_t n) { for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull; };
    mix(&g_data, sizeof g_data), mix(&image_global<uint8_t>(kVoiceRemotes), kVoiceRemoteGroups * sizeof(RemoteVoice)), mix(g_out, sizeof g_out);
    mix(g_heard, sizeof g_heard);
    if (which == 13) mix(&image_global<uint8_t>(kVoiceRings + (id & 0xff) * sizeof(VoiceRing)), sizeof(VoiceRing));
    put("= %d open %d bytes %x count %x globals %d runs %d", int(r & 0xff), *self, bytes, count, image_global<VoiceData*>(kVoiceData) != nullptr,
        image_global<int32_t>(kVoiceThreadRuns));
    put("memory %llx", (unsigned long long)h);
}
}  // namespace

// The PC's side.
namespace d1 {
void voice_start() { put("PC start"); }
void voice_stop() { put("PC stop %d", image_global<VoiceData*>(kVoiceData) != nullptr); }
void voice_tick(bool company) { put("PC tick %d", company); }
bool voice_has_microphone() { return g_case.id & 1; }
void voice_send(bool on) { put("PC send %d", on); }
bool voice_frame_waiting() { return g_case.id & 1; }
uint32_t voice_next_frame(uint8_t* out) {
    const uint32_t n = below(12) ? uint32_t(1 + below(kVoiceFrameBytes)) : 0;
    for (uint32_t i = 0; i < n; ++i) out[i] = uint8_t(0x40 + n);
    return put("PC frame %x", n), n;
}
void voice_hear(int talker, const uint8_t* f, uint32_t size, uint32_t lost, float gain, bool headset, bool mix) {
    put("PC hear %d %s %x lost %d gain %.2f %d %d", talker, at(f), size, int(lost), gain, headset, mix);
}
void voice_gain(int talker, float gain) { put("PC gain %d %.2f", talker, gain); }
void voice_silence(int talker) { put("PC silence %d", talker); }
uint32_t voice_mix(int talker, int16_t* out, uint32_t n) {
    put("PC mix %d %s %x", talker, at(out), n);
    if (g_case.id & 1) return 0;
    for (uint32_t i = 0; i < n; ++i) out[i] = int16_t(i);
    return n;
}
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {
        (void*)&s_arena, (void*)&s_set, (void*)&s_copy, (void*)&s_arena_end, (void*)&s_lock, (void*)&s_unlock, (void*)&s_begin, (void*)&s_now,
        (void*)&s_join, (void*)&s_thread_end, (void*)&s_pad_user, (void*)&s_create, (void*)&s_delete, (void*)&s_mute, (void*)&s_connect,
        (void*)&s_disconnect, (void*)&s_info, (void*)&s_read, (void*)&s_write, (void*)&s_attribute, (void*)&s_reset, (void*)&s_volume,
        (void*)&s_init, (void*)&s_resources, (void*)&s_start, (void*)&s_users, (void*)&s_stop, (void*)&s_end, (void*)&s_party_end, (void*)&s_party};
    return uint64_t(f[i]);
}
void* find(uint64_t va, bool enhanced) {
    for (auto* f = reconstructed_functions(); f; f = f->next)
        if (f->va == va && f->enhanced == enhanced) return const_cast<void*>(f->fn);
    return nullptr;
}
int probe_faithful(uint64_t va, int which, uint64_t seed) {
    run(which, seed, &image_global<uint8_t>(va)), g_first = g_log;
    run(which, seed, find(va, false));
    return g_log != g_first;
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
const char* probe_enhanced(uint64_t va, int which, uint64_t seed) {
    make(which, seed);
    static VoiceData before;
    before = g_data;
    const uint8_t open = g_case.open, in_mix = image_global<uint8_t>(kVoiceInMix), no_headset = image_global<uint8_t>(kVoiceNotOnHeadset);
    run(which, seed, find(va, true));
    // the case, for the test: open, asked user, local user and flags and number, slot, its flags, number, quiet; the packet; the settings
    const VoiceTalker &a = before.talkers[g_case.id & 0xff], &b = g_data.talkers[g_case.id & 0xff];
    uint16_t h;
    std::memcpy(&h, g_record, 2);
    int others = 0;
    for (const VoiceTalker& t : before.talkers) others += (t.flags & 3) == 2;
    put("%d %d %d %d %d %d %d %d %g %d %d %d %d %d %g %u", open, g_case.user, before.local.user, before.local.flags, before.local.next, int(g_case.id & 0xff),
        a.flags, a.next, a.quiet, h >> 5, h & 31, in_mix, no_headset, others, g_case.quiet, g_case.packets);
    put("%d %d %d %d %d %d %g %d %d %d %d", g_data.local.user, g_data.local.flags, g_data.local.next, g_data.locals[0].user, g_data.locals[0].talker,
        g_data.locals[0].has_microphone, b.quiet, b.flags, b.next, g_data.local.id, g_case.frames);
    return g_log.c_str();
}
const uint8_t* probe_out() { return g_out; }
}
