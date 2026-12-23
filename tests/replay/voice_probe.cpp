// The probe for verify_voice.py: engine/platform/voice.cpp and the enhanced overrides (P0098). The console's voice
// library, the engine's lock and its memory are stand-ins that log each call; the engine's own small helpers run as they
// are in the image. The voice engine's data is made up anew for every case and compared after it.
#include <csetjmp>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "engine/platform/voice.h"
#include "native_voice.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
template <class F>
F* image_function(uint64_t va) { return reinterpret_cast<F*>(&image_global<uint8_t>(va)); }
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
alignas(16) uint8_t g_globals[0xb800];  // voice_globals
VoiceQueues& queues() { return *reinterpret_cast<VoiceQueues*>(g_globals + kVoiceQueues); }
alignas(16) uint8_t g_packet[0x240], g_sender[0x3200];
BitStream g_stream;
template <class T> T& field(uint8_t* p, uint64_t at) { return *reinterpret_cast<T*>(p + at); }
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
        in(g_globals, sizeof g_globals, "globals") || in(&g_stream, sizeof g_stream, "stream") ||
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

ABI int32_t s_user() { return put("user"), field<int32_t>(g_globals, 0xb700); }
ABI int32_t s_own(int32_t user) { return put("own %x", user), field<int32_t>(g_globals, 0xb704); }
ABI uint8_t s_connecting(uint32_t m) { return put("connecting %x", m), field<int32_t>(g_sender, 0x3180) & 1; }
ABI void s_link(uint32_t m, int32_t* most, int32_t* now) { put("link %x", m), *most = field<int32_t>(g_sender, 0x3184), *now = field<int32_t>(g_sender, 0x3188); }
ABI void s_mark(void* self, int32_t slot, uint8_t flag) { put("mark %s %x %x", at(self), slot, flag); }

// The original's own reader (00b4ce20) writes 39 bytes into 30 on its stack for a record that says it is not whole; its
// stack guard then ends the game.
std::jmp_buf g_out_of;
ABI void s_smashed() { put("stack smashed"), std::longjmp(g_out_of, 1); }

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
    fill(g_globals, sizeof g_globals), std::memset(&g_stream, 0, sizeof g_stream), g_stream.unit = 1, std::memset(g_packet, 0, sizeof g_packet);
    image_global<uint8_t*>(kVoiceGlobals) = g_globals;
    image_global<uint8_t*>(0x02802130) = below(9) ? g_sender : nullptr;
    field<int32_t>(g_sender, 0x3158) = 1000;
    image_global<uint8_t>(0x026553a8) = uint8_t(below(2)), image_global<int64_t>(0x026553b0) = 0x4444;
    if (which == 20) {
        static float tuning[0x40];
        tuning[0x58 / 4] = float(below(3)) / 2, tuning[0x5c / 4] = float(1 + below(20)), tuning[0x60 / 4] = float(1 + below(20));
        for (int i = 0; i < 38; ++i) {
            field<int32_t>(g_globals, 0x20 + i * 4) = below(9) ? int32_t(below(20)) : -1;
            Machine& m = field<Machine>(g_sender, uint64_t(i) * kMachineBytes);
            m.in_game = below(3) == 0, m.in_world = uint8_t(below(2)), m.interval = below(5) ? float(below(40)) / 100 : 4.f;
            if (!below(4)) tuning[0x60 / 4] = tuning[0x5c / 4], m.interval = 1 / tuning[0x5c / 4];  // just the link's own
            m.voice_next = 0x4444 + int64_t(below(3)) - 1;
        }
        field<uint64_t>(g_sender, kSenderPaced) = below(4) ? next() | next() << 40 : 0;
        field<float*>(g_sender, kSenderTuning) = tuning;
        field<int32_t>(g_sender, 0x3180) = int32_t(below(2));
        field<int32_t>(g_sender, 0x3184) = int32_t(below(10)), field<int32_t>(g_sender, 0x3188) = int32_t(below(10));
    }
    if (which >= 15) {
        g_globals[0x1761] = below(9) != 0, g_globals[kVoiceEngine] = below(9) != 0;
        field<int32_t>(g_globals, 8) = below(9) != 0, field<int32_t>(g_globals, 0x14) = 0;
        field<int32_t>(g_globals, 0xb700) = below(9) ? 1 : -1, field<int32_t>(g_globals, 0xb704) = below(9) ? int32_t(below(3)) : -1;
        for (int i = 0; i < kVoiceRemoteTalkers; ++i) {
            g_globals[0xd8 + i * 0x48] = below(5) ? 0x11 : uint8_t(next());
            field<int32_t>(g_globals, 0xd4 + i * 0x48) = int32_t(below(3)), field<int32_t>(g_globals, 0x1764 + i * 4) = int32_t(below(2));
            VoiceQueue& q = queues().of[i];
            field<int32_t>(g_globals, 0x20 + i * 4) = below(9) ? int32_t(below(20)) : -1;
            fill(&q, sizeof q);
            q.slot = i, q.open = below(7) != 0, q.count = below(3) ? int32_t(below(6)) : int32_t(below(20)), q.left = 0;
            const bool in_order = below(2), late = below(2);
            uint32_t number = uint32_t(below(0x800));
            for (int k = 0; k < 19; ++k) {
                VoiceRecord& r = q.records[k];
                r.left = below(3) ? uint32_t(below(0x100000)) : late ? 0xfffff : 0, r.flag = uint8_t(in_order ? 1 : below(2));
                const uint16_t h = uint16_t((in_order ? number++ & 0x7ff : uint32_t(below(0x800))) << 5 | (in_order || below(2) ? 19 : below(20)));
                std::memcpy(r.record, &h, 2);
                if (k < q.count) q.left |= r.left;
            }
        }
        VoiceQueues& all = queues();
        all.open = below(9) != 0;
        for (int32_t& n : all.next) n = int32_t(below(20));
        g_case.frames = int32_t(below(kVoiceRemoteTalkers));  // the slot asked about
        const int32_t size = below(3) ? 0x200 : int32_t(below(40));
        const auto start = [&](int32_t n) { image_function<ABI void(BitStream*, void*, int32_t)>(0x00072240)(&g_stream, g_packet, n); };
        start(size);
        if (which == 18) {  // what is read: a packet the original wrote, or anything
            const uint8_t open = all.open;
            all.open = 1;
            image_function<ABI void(VoiceQueues*, int32_t, BitStream*)>(0x00b4bfb0)(&all, g_case.frames, &g_stream);
            image_function<ABI void(BitStream*, uint32_t)>(0x00072560)(&g_stream, 0);
            all.open = open;
            if (!below(3)) for (int i = 0; i < 6; ++i) g_packet[below(0x60)] ^= uint8_t(next());
            start(below(4) ? 0x200 : int32_t(below(60)));
            image_function<ABI void(BitStream*)>(0x00072400)(&g_stream);
            g_log.clear();
        }
    }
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
    case 15: {
        const uint32_t to[2] = {uint32_t(id >> 32) & uint32_t(seed * 0x9E3779B1u), 0x99};
        const uint8_t flag = seed & 1;
        reinterpret_cast<decltype(&voice_queue_add)>(f)(&queues(), int32_t(id & 0xff), g_record, seed % 11 ? 0x15 : seed & 2 ? 0x14 : 0x16, &to, &flag);
        break;
    }
    case 16: r = reinterpret_cast<decltype(&voice_queue_waits)>(f)(&queues(), g_case.frames); break;
    case 17: reinterpret_cast<decltype(&voice_queue_write)>(f)(&queues(), g_case.frames, &g_stream); break;
    case 18:
        if (!setjmp(g_out_of)) reinterpret_cast<decltype(&voice_queue_read)>(f)(&queues(), &g_stream);
        break;
    case 19: reinterpret_cast<decltype(&voice_queue_clear)>(f)(&queues()); break;
    case 20: {
        g_case.frames = int32_t(seed * 7 % 38);
        uint8_t voice = 9, limited = 7;
        int64_t late = 0x77;
        const uint32_t bits_ = uint32_t(seed * 0x9E3779B1u) >> 20;
        const float due = reinterpret_cast<decltype(&packet_due)>(f)(g_sender, uint32_t(g_case.frames), (bits_ & 7) == 0, bits_ >> 3 & 1, bits_ >> 4 & 1, &voice,
                                                                     &late, &limited);
        put("due %x voice %d late %lld limited %d", bits(due), voice, (long long)late, limited);
        put("machine paced %d world %d game %d interval %x urgent %d wanted %d closing %d", int(field<uint64_t>(g_sender, kSenderPaced) >> g_case.frames & 1),
            field<Machine>(g_sender, uint64_t(g_case.frames) * kMachineBytes).in_world, field<Machine>(g_sender, uint64_t(g_case.frames) * kMachineBytes).in_game,
            bits(field<Machine>(g_sender, uint64_t(g_case.frames) * kMachineBytes).interval), bits_ >> 3 & 1, bits_ >> 4 & 1, (bits_ & 7) == 0);
        if (!(field<uint64_t>(g_sender, kSenderPaced) >> g_case.frames & 1) && field<Machine>(g_sender, uint64_t(g_case.frames) * kMachineBytes).voice_next == 0)
            put("wrote outside the table");
        break;
    }
    default: r = reinterpret_cast<Local>(f)(self, user);
    }
    if (which == 4 || which == 9) g_data.local.pad_03 = g_data.talkers[id & 0xff].pad_03 = 0;  // (padding: the original writes it)
    uint64_t h = 1;
    const auto mix = [&](const void* p, size_t n) { for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull; };
    mix(&g_data, sizeof g_data), mix(&image_global<uint8_t>(kVoiceRemotes), kVoiceRemoteGroups * sizeof(RemoteVoice)), mix(g_out, sizeof g_out);
    mix(g_heard, sizeof g_heard);
    if (which >= 15) mix(g_globals, sizeof g_globals), mix(g_packet, sizeof g_packet), mix(&g_stream.now, sizeof g_stream.now), mix(&g_stream.kept, 4);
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
int g_say = -1;  // frames the microphone still has; -1: any number
uint32_t voice_next_frame(uint8_t* out) {
    const uint32_t n = (g_say < 0 ? below(12) != 0 : g_say-- > 0) ? uint32_t(1 + below(kVoiceFrameBytes)) : 0;
    for (uint32_t i = 0; i < n; ++i) out[i] = uint8_t(0x40 + n);
    return put("PC frame %x", n), n;
}
void voice_hear(int talker, const uint8_t* f, uint32_t size, uint32_t lost, float gain, bool headset, bool mix) {
    for (uint32_t i = 0; i < size; ++i)
        if (f[i] != uint8_t(0x40 + size)) return put("PC hears something else");
    put("PC hear %d %s %x lost %d gain %.2f %d %d", talker, at(f), size, int(lost), gain, headset, mix);
}
void voice_link(double waited) { put("PC link %d", int(waited)); }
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
        (void*)&s_init, (void*)&s_resources, (void*)&s_start, (void*)&s_users, (void*)&s_stop, (void*)&s_end, (void*)&s_party_end, (void*)&s_party,
        (void*)&s_user, (void*)&s_own, (void*)&s_mark, (void*)&s_smashed, (void*)&s_connecting, (void*)&s_link};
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
    put("%d %d %d %d %d %d %g %d %d %d %d %u", g_data.local.user, g_data.local.flags, g_data.local.next, g_data.locals[0].user, g_data.locals[0].talker,
        g_data.locals[0].has_microphone, b.quiet, b.flags, b.next, g_data.local.id, g_case.frames, image_global<uint32_t>(kVoiceSourceRate));
    return g_log.c_str();
}
// The PC's frames from one machine to another, through the engine's own bit stream: what is said, what a packet to each
// of two players holds and what comes out of it. `rooms`: the bytes of the packets.
const char* probe_trip(uint64_t seed, int frames, const int32_t* rooms, int packets, uint8_t* first, int cut) {
    make(15, seed);
    const auto fn = [](uint64_t va) { return find(va, true); };
    VoiceQueues& q = queues();
    q.open = 1;
    reinterpret_cast<decltype(&voice_queue_clear)>(fn(0x00b4bde0))(&q);
    q.of[3].open = 1, q.of[4].open = 0;
    g_globals[0x1761] = g_globals[kVoiceEngine] = 1, field<int32_t>(g_globals, 8) = 1;
    uint8_t* const player = g_globals + kVoicePlayers + 3 * kVoicePlayerBytes;
    player[0x18] = 0x10, field<int32_t>(player, 0x14) = 1;
    g_data.talkers[3].flags = 2, g_data.talkers[3].next = 0xffff, g_data.talkers[3].quiet = 0;
    g_data.local.user = 0, g_data.local.flags = 2, g_data.local.next = 0x7fe;
    image_global<uint8_t*>(0x02802130) = g_sender;
    field<int32_t>(g_sender, 0x3158) = 0;
    uint8_t self = 1, flag = 1;
    int32_t bytes = 0, count = 0;
    g_say = frames;
    const auto say = reinterpret_cast<decltype(&voice_packets)>(fn(0x00b49310));
    const auto add = reinterpret_cast<decltype(&voice_queue_add)>(fn(0x00b4be30));
    const uint32_t to[2] = {0b1100000, 0};
    say(&self, 0, g_out, 0xd2, &bytes, &count);
    for (int i = 0; i < count; ++i) add(&q, 3, g_out + i * 0x15, 0x15, &to, &flag);
    g_say = 1, say(&self, 0, g_out, 0xd2, &bytes, &count), add(&q, 4, g_out, 0x15, &to, &flag);  // (a queue that isn't open)
    g_say = -1;
    put("said, %d bytes %d count", bytes, count);
    const auto waits = reinterpret_cast<decltype(&voice_queue_waits)>(fn(0x00b4bf40));
    for (int k = 0; k < packets; ++k) {
        const int slot = 5 + (k & 1);
        std::memset(g_packet, 0, sizeof g_packet);
        BitStream s{};
    s.unit = 1;
        image_function<ABI void(BitStream*, void*, int32_t)>(0x00072240)(&s, g_packet, rooms[k]);
        const int had = waits(&q, slot);
        const int32_t allowed = field<int32_t>(g_sender, 0x3158);
        reinterpret_cast<decltype(&voice_queue_write)>(fn(0x00b4bfb0))(&q, slot, &s);
        const int32_t used = s.now.stored + s.now.held;
        image_function<ABI void(BitStream*, uint32_t)>(0x00072560)(&s, 0);
        put("packet %d waited %d used %d allowed %d waits %d %d %d", slot, had, used, field<int32_t>(g_sender, 0x3158) - allowed, waits(&q, 5), waits(&q, 6),
            waits(&q, 7));
        if (k == 0) std::memcpy(first, g_packet, 0x200);
        if (g_packet[rooms[k]]) put("wrote past the end");
        const int32_t size = k == 0 && cut >= 0 ? cut : rooms[k];
        BitStream r{};
    r.unit = 1;
        image_function<ABI void(BitStream*, void*, int32_t)>(0x00072240)(&r, g_packet, size);
        image_function<ABI void(BitStream*)>(0x00072400)(&r);
        g_data.talkers[3].next = 0xffff;
        reinterpret_cast<decltype(&voice_queue_read)>(fn(0x00b4c260))(&q, &r);
        if (r.now.moved > size * 8) put("read past the end");
    }
    return g_log.c_str();
}
// One frame of slot 3's, 19 bytes, as `change` of the state; what comes of it.
const char* probe_gate(int change, int due) {
    make(18, 5);
    g_log.clear();
    VoiceQueues& q = queues();
    q.open = change != 0;
    g_globals[0x1761] = change != 1, field<int32_t>(g_globals, 8) = change != 2, g_globals[kVoiceEngine] = change != 3;
    uint8_t* const player = g_globals + kVoicePlayers + 3 * kVoicePlayerBytes;
    player[0x18] = change == 4 ? 0x01 : change == 5 ? 0x12 : 0x10;
    field<int32_t>(player, 0x14) = change != 6 && change != 7, field<int32_t>(g_globals, 0x1764 + 12) = change == 7;
    field<int64_t>(player, 0x38) = 0;
    image_global<uint8_t>(0x026553a8) = 1;
    g_data.talkers[3].flags = change == 8 ? 3 : change == 9 ? 0 : 2, g_data.talkers[3].next = uint16_t(due), g_data.talkers[3].quiet = 0.25f;
    image_global<uint8_t>(kVoiceNotOnHeadset) = change == 10, image_global<uint8_t>(kVoiceInMix) = change == 10;
    std::memset(g_packet, 0, sizeof g_packet);
    BitStream s{};
    s.unit = 1;
    image_function<ABI void(BitStream*, void*, int32_t)>(0x00072240)(&s, g_packet, 0x200);
    const auto put_bits = image_function<ABI void(BitStream*, const void*, int32_t)>(0x00072e30);
    const uint8_t size = change == 11 ? 0 : change == 12 ? 201 : 19, slot = change == 13 ? 20 : 3;
    const uint32_t head = uint32_t(change != 14) << 31 | 1u << 30 | 1u << 29 | uint32_t(slot) << 24 | 100u << 13 | uint32_t(size) << 5;
    const uint8_t h[4] = {uint8_t(head >> 24), uint8_t(head >> 16), uint8_t(head >> 8), uint8_t(head)};
    uint8_t sound[19];
    std::memset(sound, 0x40 + 19, sizeof sound);
    put_bits(&s, h, 27), put_bits(&s, sound, 19 * 8);
    image_function<ABI void(BitStream*, uint32_t)>(0x00072560)(&s, 0);
    BitStream r{};
    r.unit = 1;
    image_function<ABI void(BitStream*, void*, int32_t)>(0x00072240)(&r, g_packet, 0x200);
    image_function<ABI void(BitStream*)>(0x00072400)(&r);
    reinterpret_cast<decltype(&voice_queue_read)>(find(0x00b4c260, true))(&q, &r);
    put("when %llx next %d", (unsigned long long)field<int64_t>(player, 0x38), g_data.talkers[3].next);
    return g_log.c_str();
}
}
