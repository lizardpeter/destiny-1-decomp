// The probe for verify_wwise_timing.py: external_libraries/wwise/timing.cpp and the enhanced overrides (P0116) against
// the original.
//
// Stand-ins for the clock, locks, events, the memory pool and the engine's functions log every call; the PC's clock,
// locks and events log the same words, so the three runs' logs, results and memory compare directly. The clock's time is
// the case's choice, told to the console as seconds and nanoseconds and to the PC as ticks. The one deliberate
// difference (B0250): in the enhanced run another thread moves the sounds' position list as long as it isn't locked.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "external_libraries/wwise/timing.h"
#include "host_sync.h"
#include "os.h"

using namespace d1::wwise;
using d1::image_global;

namespace d1::wwise {
#define E(f) decltype(f) f##_enhanced;
E(music_position_add) E(music_position_set) E(source_position_set) E(source_position_get) E(mix_frame)
E(stream_device_starts) E(stream_schedule) E(stream_transfer) E(music_start) E(music_stop) E(music_context_remove)
E(bank_thread_done) E(bank_manager_with_thread_create)
#undef E
}  // namespace d1::wwise

namespace {
using ull = unsigned long long;
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return n ? next() % n : 0; }
int g_which, g_side;
std::string g_log, g_report;
template <class... A>
void put(const char* f, A... a) {
    char b[256];
    if constexpr (sizeof...(a) != 0) std::snprintf(b, sizeof b, f, a...);
    else std::snprintf(b, sizeof b, "%s", f);
    g_log += b, g_log += '\n';
}

// --- the state ---
struct State {
    union {
        MusicPositions music;
        SourcePositions source;
    } list;
    alignas(16) uint8_t entries[2][9 * 0x28];
    Voice voices[6];
    uint8_t* settings[6][4];
    uint8_t sounds[6][0x1a0];
    uint8_t busses[4][0x588];
    uint8_t* bus_list[4];
    uint8_t outputs[4][0x50];
    StreamDevice device;
    uint8_t device_after[0x40];
    Stream streams[6];
    uint64_t file_bytes[6];
    void* contexts[5][0x18];
    uint8_t sequences[5][0x40];
    uint8_t memory[0x100];
    uint8_t bank[0x920];
    uint32_t cookie[8];
    float value;
    uint32_t number;
} g;
uint8_t g_moved[9 * 0x28];
template <class T>
void fill(T& o) {
    for (size_t i = 0; i < sizeof o; ++i) reinterpret_cast<uint8_t*>(&o)[i] = uint8_t(next());
}

// --- the clock ---
int64_t g_now;  // us
uint32_t g_rest;
int64_t time_now() {
    put("now");
    return g_now += int64_t(below(3000));
}
D1_GAME_ABI int32_t stub_clock(int32_t id, int64_t* t) {
    if (id != 4) put("another clock %d", id);
    const int64_t n = time_now();
    t[0] = n / 1000000, t[1] = n % 1000000 * 1000 + g_rest % 1000;
    return 0;
}

// --- locks and events ---
std::string place(const void* p) {
    char b[32];
    const int64_t a = reinterpret_cast<int64_t>(p) - reinterpret_cast<int64_t>(&g);
    if (a >= 0 && a < int64_t(sizeof g)) std::snprintf(b, sizeof b, "g+%llx", ull(a));
    else std::snprintf(b, sizeof b, "%p", p);
    return b;
}
int g_locked;
void locks(const void* m) {
    put("lock %s", place(m).c_str());
    if (++g_locked == 1 && g_side == 2 && g_which == 2 && (g_rest & 1)) {  // (the list has just been moved)
        SourcePositions& l = g.list.source;
        if (l.entries == reinterpret_cast<SourcePosition*>(g.entries[0])) {
            std::memcpy(g_moved, g.entries[0], sizeof g_moved);
            std::memset(g.entries[0], 0xdd, sizeof g.entries[0]);
            l.entries = reinterpret_cast<SourcePosition*>(g_moved);
        }
    }
}
void unlocks(const void* m) { --g_locked, put("unlock %s", place(m).c_str()); }
D1_GAME_ABI int32_t stub_lock(void* m) { return locks(m), 0; }
D1_GAME_ABI int32_t stub_unlock(void* m) { return unlocks(m), 0; }
D1_GAME_ABI int32_t event_create(uint64_t* e, const char* name, uint32_t attributes, uint64_t bits, void* o) {
    if (e != &image_global<uint64_t>(kMusicEnded) || attributes != 0x20 || o) put("another event");
    put("event %s %llx", name, ull(bits));
    *e = 0x7770;
    return 0;
}
D1_GAME_ABI int32_t event_delete(uint64_t e) { return put("event delete %llx", ull(e)), 0; }
int g_waits;
void waits() {
    if (++g_waits > 3 || below(3) == 0) image_global<uint64_t>(kMusicContexts) = 0;
}
D1_GAME_ABI int32_t event_wait(uint64_t e, uint64_t want, uint32_t mode, uint64_t* result, uint32_t* us) {
    put("event wait %llx %llx %x %d %d", ull(e), ull(want), mode, result != nullptr, us != nullptr);
    return waits(), 0;
}
D1_GAME_ABI int32_t event_set(uint64_t e, uint64_t bits) { return put("event set %llx %llx", ull(e), ull(bits)), 0; }

// --- memory ---
bool g_no_memory;
D1_GAME_ABI void* pool_allocate(int32_t pool, uint64_t size) {
    put("allocate %d %llx", pool, ull(size));
    if (g_no_memory) return nullptr;
    if (size > sizeof g.entries[1]) __builtin_trap();
    return g.entries[1];
}
D1_GAME_ABI void pool_free(int32_t pool, void* p) {
    // (the moved list is the same list)
    put("free %d %s", pool, place(p == g_moved ? g.entries[0] : p).c_str());
}

// --- the mixer ---
// (the PC's frame is a quarter as long: P0144)
uint32_t samples(uint32_t n) { return g_side == 2 ? n * 4 : n; }
D1_GAME_ABI void busses_begin(uint32_t n) { put("busses begin %x", samples(n)); }
D1_GAME_ABI void busses_update() { put("busses update"); }
void mix_state(const char* what, const Voice* v, const MixState* m, bool all) {
    put("%s %s data %llx max %x offset %x markers %llx result %x zero %x %x %llx low %x", what, place(v).c_str(), ull(m->data),
        samples(m->max_samples), m->offset, ull(m->markers), m->result, m->zero_34, m->zero_35, ull(m->zero_40), m->low_latency);
    if (all) put("  valid %x position %x voice %s", m->valid, m->position, place(m->voice).c_str());
}
D1_GAME_ABI uint32_t voice_ready(Voice* v, MixState* m) {
    mix_state("ready?", v, m, false);
    m->markers = next(), m->offset = uint16_t(next()), m->position = uint32_t(next());
    return uint32_t(next()) << 8 | (below(3) ? 1 : 0);
}
Voice* voice_of(void* p) { return static_cast<Voice*>(p); }
D1_GAME_ABI void voice_source(MixState* m) {
    mix_state("source", nullptr, m, true);
    m->result = below(2) ? 0x2e : int32_t(below(0x40));
    m->valid = uint16_t(next());
    if (below(8) == 0) m->voice = &g.voices[below(6)];
}
void over(Voice* v) { if (below(3) == 0) v->state = 2; }
D1_GAME_ABI void voice_none(void* v, MixState* m) { mix_state("no more", voice_of(v), m, true), over(voice_of(v)); }
D1_GAME_ABI void voice_mix(void* v) { put("mix %s", place(v).c_str()), over(voice_of(v)); }
D1_GAME_ABI void voice_release(Voice* v, MixState* m) { mix_state("release", v, m, false); }
D1_GAME_ABI void voice_stop(Voice* v) { put("stop %s", place(v).c_str()); }
D1_GAME_ABI void voice_destroy(Voice* v, int32_t x) { put("destroy %s %d", place(v).c_str(), x), v->next = nullptr; }
D1_GAME_ABI void bus_effects(void* b) { put("effects %s", place(b).c_str()); }
D1_GAME_ABI void bus_mix(void* b) { put("bus %s", place(b).c_str()); }
struct Array {
    void* entries;
    uint32_t count;
};
D1_GAME_ABI void output_first(void* o) {
    put("output %s", place(o).c_str());
    Array& a = image_global<Array>(kFrameDevices);
    if (o == g.outputs[0] && a.count > 1 && below(6) == 0) --a.count;
}
D1_GAME_ABI void output_second(void* o) { put("output end %s", place(o).c_str()); }

// --- streams ---
D1_GAME_ABI Stream* by_buffer(StreamDevice* d) { return put("by buffer %s", place(d).c_str()), &g.streams[5]; }
D1_GAME_ABI Stream* manual_only(StreamDevice* d, float* in) { return put("manual only %s", place(d).c_str()), *in = 7.5f, &g.streams[4]; }
D1_GAME_ABI void manual_add(void* d) { put("manual add %s", place(d).c_str()); }
D1_GAME_ABI void manual_remove(void* d) { put("manual remove %s", place(d).c_str()); }
D1_GAME_ABI void waiter(Stream* s) { put("waiter %s", place(s).c_str()), s->waiting = 0x99; }
D1_GAME_ABI void wait_for(void* d, Stream* s) {
    put("wait for %s %s locked %d", place(d).c_str(), place(s).c_str(), g_locked);
    s->status = uint8_t((s->status & 0xf0) | (below(2) ? 1 : below(16)));
}
D1_GAME_ABI void v_destroy(Stream* s) { put("destroys %s", place(s).c_str()), image_global<int32_t>(0x018fb9e0) += 1; }
D1_GAME_ABI uint32_t v_can_destroy(Stream* s) {
    put("can destroy? %s locked %d", place(s).c_str(), g_locked);
    if (below(4) == 0) s->flags ^= uint8_t(1 << below(8)) & ~8;
    return uint32_t(next()) << 8 | (below(2) ? 1 : 0);
}
D1_GAME_ABI float v_deadline(Stream* s) {
    put("deadline %s", place(s).c_str());
    if (below(4) == 0) s->flags ^= kStreamCounted;
    static const float kIn[] = {0, 0, 0, -0.0f, 1, 2, 2, 380, -1, __builtin_nanf("")};
    return kIn[below(10)];
}
uint32_t g_most;
D1_GAME_ABI uint32_t v_most(Stream* s) { return put("most %s", place(s).c_str()), g_most; }
void* g_stream_vtable[12];

// --- interactive music ---
D1_GAME_ABI void positions_begin(void* p) { put("positions %p", p); }
D1_GAME_ABI void hook_a(void* f) { put("hook a %p", f); }
D1_GAME_ABI void hook_b(void* f) { put("hook b %p", f); }
D1_GAME_ABI void hook_c(void* f) { put("hook c %p", f); }
D1_GAME_ABI void stop_all(int64_t o) { put("stop all %lld", (long long)o); }
D1_GAME_ABI uint32_t end_batch() { return put("end batch"), 1; }
D1_GAME_ABI void contexts_end() { put("contexts end %llx", ull(image_global<uint64_t>(kMusicEnded))); }
D1_GAME_ABI void positions_end(void* p) { put("positions end %p %llx %llx", p, ull(image_global<uint64_t>(kMusicContexts)), ull(image_global<uint64_t>(kMusicContexts + 8))); }
D1_GAME_ABI void state_end(void* p) { put("state end %p", p); }
D1_GAME_ABI void position_remove(void* p, uint32_t id) {
    put("position remove %p %x", p, id);
    if (below(2)) g.sequences[g.number % 5][0x30] = 0x21;  // (read again after it)
}
D1_GAME_ABI void playing_remove(void* p, uint32_t id, void* c) { put("playing remove %p %x %s", p, id, place(c).c_str()); }
D1_GAME_ABI void sequence_end(void* s) { put("sequence end %s", place(s).c_str()), image_global<int32_t>(0x018fb8c0) += 1; }
void* g_node_vtable[0x30];
void* g_node[2] = {g_node_vtable, nullptr};
D1_GAME_ABI void node_event(void* n, int32_t e) { put("node %d %d", n == g_node, e); }
D1_GAME_ABI void* context_node(void* c) { return put("node of %s", place(c).c_str()), g_rest & 6 ? g_node : nullptr; }

// --- banks ---
D1_GAME_ABI void bank_base(void* p) { put("bank manager %s", place(p).c_str()); }
#define CONSOLE(...) (g_bank_enhanced ? void() : put(__VA_ARGS__))
bool g_bank_enhanced;  // the threaded manager's own parts are left out of the enhanced comparison
D1_GAME_ABI void bank_callbacks(void* p) { CONSOLE("callbacks %s", place(p).c_str()); }
D1_GAME_ABI int32_t attr_init(void** a) { return *a = reinterpret_cast<void*>(0x55), 0; }
D1_GAME_ABI int32_t attr_type(void** a, int32_t t) { return CONSOLE("attr %p type %d", *a, t), 0; }
D1_GAME_ABI int32_t attr_destroy(void** a) { return CONSOLE("attr %p destroy", *a), 0; }
D1_GAME_ABI int32_t mutex_init(uint64_t* m, void** a, const char* n) { return CONSOLE("mutex %s %p %d", place(m).c_str(), *a, n != nullptr), *m = 0x66, 0; }

uint64_t g_original[16];
template <class F>
F* original(int which) { return reinterpret_cast<F*>(g_original[which]); }
std::string g_bytes, g_names;  // the memory left, compared as it is
void bytes(const char* name, const void* p, size_t n) {
    char b[64];
    std::snprintf(b, sizeof b, "%s at %zx, ", name, g_bytes.size());
    g_names += b;
    g_bytes.append(static_cast<const char*>(p), n);
}

void set_up() {
    std::memset(g_moved, 0, sizeof g_moved);
    fill(g);
    g_locked = g_waits = 0;
    g_now = int64_t(1000000 + below(1ull << 44));
    g_rest = uint32_t(next());
    g_no_memory = below(6) == 0;
    image_global<int32_t>(0x018fb8c0) = int32_t(below(100));
    image_global<int32_t>(0x018fb9e0) = int32_t(below(100));
    image_global<float>(kTicksPerMs) = below(8) ? 1000.0f : float(1 + below(5000));
    // positions
    auto& l = g.list.source;
    l.entries = below(6) ? reinterpret_cast<SourcePosition*>(g.entries[0]) : nullptr;
    l.capacity = l.entries ? uint32_t(below(8)) : 0;
    l.count = l.capacity ? uint32_t(below(3) ? below(l.capacity + 1) : l.capacity) : 0;
    for (uint32_t i = 0; i < 8; ++i) {
        SourcePosition& e = reinterpret_cast<SourcePosition*>(g.entries[0])[i];
        e.playing_id = 100 + i;
        e.source = below(3);
        if (g_which == 3) {
            e.info = {uint32_t(below(1u << 20)), float(below(4)) * 0.5f, uint32_t(below(1u << 20)), below(6) ? uint32_t(below(3) ? 48000 : 44100) : uint32_t(below(3))};
            if (below(8) == 0) e.info.position = uint32_t(next()), e.info.duration = uint32_t(next());
            e.time = g_now - int64_t(below(400000)) + 1000;
        }
    }
    image_global<SourcePositions*>(kSourcePositions) = &l;
    // the mixer
    VoiceList& voices = image_global<VoiceList>(kVoices);
    const uint32_t n = uint32_t(below(7));
    voices.count = int32_t(n), voices.first = n ? &g.voices[0] : nullptr, voices.last = n ? &g.voices[n - 1] : nullptr;
    for (uint32_t i = 0; i < 6; ++i) {
        g.voices[i].next = i + 1 < n ? &g.voices[i + 1] : nullptr;
        g.voices[i].state = int32_t(below(4));
        g.voices[i].settings = g.settings[i];
        g.settings[i][3] = g.sounds[i];
    }
    for (uint32_t i = 0; i < 4; ++i) g.bus_list[i] = g.busses[i];
    image_global<Array>(kMixBusses) = {g.bus_list, uint32_t(below(5))};
    image_global<Array>(kFrameDevices) = {g.outputs, uint32_t(below(5))};
    // streams
    StreamDevice& d = g.device;
    d.io.no_memory = below(4) ? 0 : uint8_t(1 + below(255));
    const uint32_t m = uint32_t(below(6));
    d.streams = m ? &g.streams[0] : nullptr;
    for (uint32_t i = 0; i < 6; ++i) {
        Stream& s = g.streams[i];
        s.vtable = g_stream_vtable;
        s.next = i + 1 < m ? &g.streams[i + 1] : nullptr;
        s.device = &d.io;
        s.bytes = &g.file_bytes[i];
        s.priority = int8_t(below(4) ? 50 + below(2) : next());
        s.asked = g_now - int64_t(below(4) * 5000);
        s.block = below(4) ? 0x800 : uint32_t(1 + below(3));
        s.position = below(8) ? 0x800 * below(16) : 0x100000000ull + 0x800 * below(16);
        g.file_bytes[i] = 0x800 * below(16) + below(3) + (below(8) ? 0 : 0x100000000ull);
        if (below(2)) s.flags &= uint8_t(~kStreamEnds);
        if (below(2)) s.status = uint8_t((s.status & 0xf0) | below(5));
    }
    g_most = uint32_t(below(4) ? 0x8000 + below(0x8000) : next());
    // interactive music
    image_global<uint64_t>(kMusicEngine) = below(3) ? 0 : 0x1110;
    image_global<uint64_t>(kMusicEnded) = 0x7770;
    image_global<uint64_t>(kPlayingIds) = 0x8880;
    for (uint64_t at = 0; at < 0x30; at += 8) image_global<uint64_t>(kMusicState + at) = next();
    image_global<float>(kMusicVolume) = 3;
    const uint32_t k = uint32_t(below(6));
    image_global<void*>(kMusicContexts) = k ? g.contexts[0] : nullptr;
    image_global<void*>(kMusicContexts + 8) = k ? g.contexts[k - 1] : nullptr;
    for (uint32_t i = 0; i < 5; ++i) {
        g.contexts[i][0] = g_node_vtable;
        g.contexts[i][0x14] = i + 1 < k ? g.contexts[i + 1] : nullptr;
        g.contexts[i][0x12] = below(4) ? g.sequences[i] : nullptr;
        if (below(4) == 0) std::memset(g.sequences[i] + 0x30, 0, 4);
    }
    g.number = uint32_t(below(5));
    image_global<uint64_t>(0x0294d3c0) = 5;
}

void run() {
#define PICK(name) (g_side == 0 ? original<decltype(name)>(g_which) : g_side == 1 ? &name : &name##_enhanced)
    const uint32_t id = 100 + uint32_t(below(10));
    switch (g_which) {
    case 0: put("= %u", PICK(music_position_add)(&g.list.music, id)); break;
    case 1: PICK(music_position_set)(&g.list.music, id, reinterpret_cast<SegmentInfo*>(g.memory)); break;
    case 2: PICK(source_position_set)(&g.list.source, id, reinterpret_cast<SourceInfo*>(g.memory), below(3)); break;
    case 3: put("= %u", PICK(source_position_get)(&g.list.source, id, &g.number, uint8_t(below(2) ? next() : 0))); break;
    case 4: PICK(mix_frame)(); break;
    case 5: PICK(stream_device_starts)(&g.device); break;
    case 6: put("= %s", place(PICK(stream_schedule)(&g.device, &g.value)).c_str()); break;
    case 7: {
        const uint8_t writes = below(4) ? 0 : uint8_t(below(3) ? 1 : next());
        void* buffer = below(10) ? g.memory : nullptr;
        const uint32_t size = uint32_t(below(4) ? 0x800 * below(8) : below(0x4000));
        const uint8_t blocking = below(2) ? 0 : uint8_t(next()), priority = uint8_t(below(6) ? below(101) : 99 + below(60));
        static const float kIn[] = {0, 1.5f, 380, 0, -0.0f, -1, __builtin_nanf("")};
        const float in = kIn[below(5) ? below(5) : below(7)];
        put("= %u", PICK(stream_transfer)(&g.streams[0], writes, buffer, size, blocking, priority, in, &g.number));
        break;
    }
    case 8: put("= %u", PICK(music_start)(below(2) ? &g.value : nullptr)); break;
    case 9: PICK(music_stop)(below(3) ? g.memory : nullptr); break;
    case 10: PICK(music_context_remove)(nullptr, g.contexts[g.number]); break;
    case 11: PICK(bank_thread_done)(1, nullptr, uint32_t(next()), uint32_t(next()), g.cookie); break;
    default: PICK(bank_manager_with_thread_create)(g.bank); break;
    }
#undef PICK
    if (g_locked) put("still locked %d", g_locked);
    if (g.list.source.entries == reinterpret_cast<SourcePosition*>(g_moved)) g.list.source.entries = reinterpret_cast<SourcePosition*>(g.entries[0]);
    if (g_moved[0] || g_moved[0x28]) std::memcpy(g.entries[0], g_moved, sizeof g_moved);
    if (g_bank_enhanced) return;
    bytes("state", &g, sizeof g);
    bytes("music", &image_global<uint8_t>(kMusicEngine), 0x70);
    bytes("voices", &image_global<uint8_t>(kVoices), 0x18);
    bytes("bank thread", &image_global<uint8_t>(0x0294d3c0), 8);
}
}  // namespace

// --- the PC's side ---
namespace d1::os {
constexpr uint64_t kFrequency = 2'994'375'000;  // (not a whole number of ticks to the microsecond)
uint64_t clock_ticks() {
    const auto us = static_cast<unsigned __int128>(time_now());
    return uint64_t((us * kFrequency + 999999) / 1000000);  // the first tick of that microsecond
}
uint64_t clock_frequency() { return kFrequency; }
}  // namespace d1::os
namespace d1 {
HostMutex* host_mutex_at(HostMutex** s) { return reinterpret_cast<HostMutex*>(s); }
int host_mutex_lock(HostMutex* m) { return locks(m), 0; }
int host_mutex_unlock(HostMutex* m) { return unlocks(m), 0; }
HostEventFlag* host_event_create(uint64_t bits, const char* name) { return put("event %s %llx", name, ull(bits)), reinterpret_cast<HostEventFlag*>(0x7770); }
int host_event_destroy(HostEventFlag* e) { return put("event delete %llx", ull(reinterpret_cast<uint64_t>(e))), 0; }
void host_event_set(HostEventFlag* e, uint64_t bits) { put("event set %llx %llx", ull(reinterpret_cast<uint64_t>(e)), ull(bits)); }
int host_event_wait(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t* result, uint32_t* us) {
    put("event wait %llx %llx %x %d %d", ull(reinterpret_cast<uint64_t>(e)), ull(want), mode, result != nullptr, us != nullptr);
    return waits(), 0;
}
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
#define F(f) reinterpret_cast<const void*>(&f)
    static const void* const kFns[] = {
        F(stub_clock), F(stub_lock), F(stub_unlock), F(event_create), F(event_delete), F(event_wait), F(event_set),
        F(pool_allocate), F(pool_free), F(busses_begin), F(busses_update), F(voice_ready), F(voice_source), F(voice_none),
        F(voice_mix), F(voice_release), F(voice_stop), F(voice_destroy), F(bus_effects), F(bus_mix), F(output_first),
        F(output_second), F(by_buffer), F(manual_only), F(manual_add), F(manual_remove), F(waiter), F(wait_for),
        F(positions_begin), F(hook_a), F(hook_b), F(hook_c), F(stop_all), F(end_batch), F(contexts_end), F(positions_end),
        F(state_end), F(position_remove), F(playing_remove), F(sequence_end), F(bank_base), F(bank_callbacks), F(attr_init),
        F(attr_type), F(attr_destroy), F(mutex_init)};
#undef F
    return reinterpret_cast<uint64_t>(kFns[i]);
}
void probe_set_original(int which, uint64_t addr) { g_original[which] = addr; }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_run(int which, uint64_t seed, uint64_t cases, uint64_t* checked) {
    g_which = which;
    g_stream_vtable[0] = reinterpret_cast<void*>(&v_destroy);
    g_stream_vtable[2] = reinterpret_cast<void*>(&v_can_destroy);
    g_stream_vtable[7] = reinterpret_cast<void*>(&v_deadline);
    g_stream_vtable[9] = reinterpret_cast<void*>(&v_most);
    g_node_vtable[0x90 / 8] = reinterpret_cast<void*>(&context_node);
    g_node_vtable[0x140 / 8] = reinterpret_cast<void*>(&node_event);
    for (uint64_t c = 0; c < cases; ++c) {
        for (int pass = 0; pass < 2; ++pass) {
            std::string logs[2], left[2];
            g_bank_enhanced = pass == 1 && which == 12;
            for (int s = 0; s < 2; ++s) {
                g_side = pass ? (s ? 2 : 0) : s;
                g_seed = seed * 0x9E3779B97F4A7C15ull + c * 2 + uint64_t(pass) + 1;
                for (int i = 0; i < 8; ++i) next();
                set_up();
                g_log.clear(), g_bytes.clear(), g_names.clear();
                run();
                logs[s] = g_log, left[s] = g_bytes;
            }
            if (logs[0] != logs[1]) {
                g_report = std::string(pass ? "enhanced" : "faithful") + "\n--- original\n" + logs[0] + "--- ours\n" + logs[1];
                return c + 1;
            }
            for (size_t i = 0; i < left[0].size(); ++i)
                if (left[0][i] != left[1][i]) {
                    char b[64];
                    std::snprintf(b, sizeof b, " memory differs at %zx (", i);
                    g_report = (pass ? "enhanced" : "faithful") + std::string(b) + g_names + ")\n" + logs[0];
                    return c + 1;
                }
            ++checked[pass];
        }
    }
    return 0;
}
}
