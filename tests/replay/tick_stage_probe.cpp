// The probe for verify_tick_stage.py: tick_end_stage (0074ce50) against the original and its enhanced override (P0130, P0227).
// Every callee is a recorder that logs which it is, the arguments it has and the state it would see.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>

#include "engine/frame/game_time.h"
#include "engine/frame/frame_time.h"
#include "engine/frame/tick_stage.h"

namespace d1::engine {
D1_GAME_ABI void tick_end_stage_enhanced();
D1_GAME_ABI void tick_begin_stage_enhanced();
}
using namespace d1;
using namespace d1::engine;

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }

// The arguments each takes: i 32-bit, p pointer into the image or a value passed on, s the caller's own 8 bytes to
// fill, t those bytes again, f a float; for the begin stage also: gg two floats and an integer, r gives a float, w gives the
// world, n a count to fill.
struct Callee { uint32_t va; const char* args; };
constexpr Callee kCallees[] = {
    {0x592650, "u"}, {0x242de0, "ii"}, {0xaca7d0, ""}, {0x2b15c0, "pii"}, {0x2b1950, "p"}, {0xae8eb0, "p"},
    {0x2b1970, "p"}, {0x953cb0, ""}, {0x327c40, "sii"}, {0x917990, ""}, {0x326f80, "i"}, {0x331aa0, ""},
    {0x2e36f0, ""}, {0x22a1a0, ""}, {0x2140f0, ""}, {0x215750, ""}, {0x907ed0, ""}, {0x916ae0, ""}, {0x2141b0, ""},
    {0x294300, ""}, {0x2fc4c0, ""}, {0x331ab0, ""}, {0x32a6f0, ""}, {0x32ead0, ""}, {0x3279d0, ""}, {0x8e3350, ""},
    {0x5a4670, ""}, {0x542860, ""}, {0x917670, "p"}, {0x907220, ""}, {0x7e9a10, ""}, {0x7ce920, "f"},
    {0x85dde0, ""}, {0x7d8c30, "f"}, {0x873f50, "f"}, {0x5d6e30, ""}, {0x232bb0, ""}, {0x8fe9a0, ""},
    {0x8ef5a0, ""}, {0x6404c0, ""}, {0xacd6e0, ""}, {0x8819c0, "f"}, {0xb9fdd0, "p"}, {0x12aa7d0, "p"},
    {0x241890, "p"}, {0x12aa7e0, "p"}, {0x241a20, "iii"}, {0x327e50, "t"}, {0x906e00, ""}, {0x542890, ""},
    {0xacd710, ""}, {0x7ca8b0, "f"}, {0x906f70, ""}, {0xb9f080, ""}, {0xbb65c0, "pi"}, {0xb9fe40, "p"},
    {0xb9ff20, ""}, {0xae8370, ""}, {0x5e51c0, ""}, {0x242ea0, "i"}, {0x592690, "v"},
    // (the begin stage's)
    {0x510e40, ""}, {0x68e80, ""}, {0x8823d0, ""}, {0x929a00, ""}, {0xad120, ""}, {0x9298c0, ""}, {0xad140, ""}, {0xae8710, ""},
    {0xae3a40, ""}, {0xb9f450, ""}, {0x929ef0, "gg"}, {0x93ca20, ""}, {0x591b30, ""}, {0x591b60, "r"}, {0x592080, ""},
    {0x3006b0, "i"}, {0x2ff6c0, "p"}, {0xfc4e0, ""}, {0x232b30, "ii"}, {0xb9fc40, "ipp"}, {0x232b50, ""}, {0xb9fca0, "pp"},
    {0xb9fd60, "p"}, {0xb9f380, "w"}, {0xbb67d0, "pn"}, {0xba0060, "pp"}, {0xba00e0, "p"}, {0xba00c0, "p"}, {0xb9f400, ""}};
constexpr size_t kCount = std::size(kCallees);
std::string g_log;
float g_effect_step = -1.0f;  // what the effects must be given (enhanced); -1: whatever it is, logged

int32_t g_world[0x12];
float g_answer;  // (what the one that gives a float gives)

uint64_t record(size_t index, uint64_t a, uint64_t b, uint64_t c, float f, float g) {
    const Callee& callee = kCallees[index];
    const uint64_t v[3] = {a, b, c};
    char s[160];
    int n = std::snprintf(s, sizeof s, "%x", callee.va);
    const uint64_t answer = callee.va == 0xacd6e0 ? 0 : next();  // (gives nothing; the enhanced one may leave it out)
    for (int i = 0; callee.args[i]; ++i) {
        switch (callee.args[i]) {
        case 'g':
            if (i == 0) n += std::snprintf(s + n, sizeof s - size_t(n), " %a %a %x", double(f), double(g), uint32_t(a));
            break;
        case 'r': g_answer = answer % 3 ? float(answer % 5) : answer % 2 ? __builtin_nanf("") : 0.0f; break;
        case 'w':
            g_world[2] = int32_t(answer % 3), g_world[0x11] = int32_t(answer / 3 % 2);
            return reinterpret_cast<uint64_t>(g_world);
        case 'n': *reinterpret_cast<int32_t*>(b) = int32_t(answer % 5) - 1; break;
        case 'i': n += std::snprintf(s + n, sizeof s - size_t(n), " %x", uint32_t(v[i])); break;
        case 'p': n += std::snprintf(s + n, sizeof s - size_t(n), " %llx", (unsigned long long)v[i]); break;
        case 'u': *reinterpret_cast<uint32_t*>(v[i]) = uint32_t(answer); break;  // (4 bytes: the begin stage keeps more behind them)
        case 'v': n += std::snprintf(s + n, sizeof s - size_t(n), " %x", *reinterpret_cast<uint32_t*>(v[i])); break;
        case 's': *reinterpret_cast<uint64_t*>(v[i]) = answer; break;
        case 't': n += std::snprintf(s + n, sizeof s - size_t(n), " %llx", *reinterpret_cast<unsigned long long*>(v[i])); break;
        case 'f':
            if (g_effect_step >= 0.0f && callee.va != 0x7ca8b0) f = f == g_effect_step ? frame_time_now().step : -7.0f;
            n += std::snprintf(s + n, sizeof s - size_t(n), " %a", double(f));
            break;
        }
    }
    g_log += s, g_log += '\n';
    if (callee.va == 0x12aa7e0) *reinterpret_cast<uint8_t*>(a) = 1;
    if (callee.va == 0xba0060 && answer % 3) image_global<uint32_t>(0x026c70e4) |= 0x10;
    if (callee.va == 0xaca7d0 || callee.va == 0x916ae0) {  // the state may change under it
        if (answer % 5 == 0) image_global<uint32_t>(0x026c70e4) ^= uint32_t(answer >> 8) & 3;
    }
    return callee.va == 0x7e9a10 || callee.va == 0x2b1950 || callee.va == 0x906e00 || callee.va == 0x906f70 ||
                   callee.va == 0xb9ff20 || callee.va == 0x591b30 || callee.va == 0x592080 || callee.va == 0xba00e0 ? (answer & ~0xffull) | (answer >> 20 & 1)
                                         : answer;
}
template <size_t I>
D1_GAME_ABI uint64_t recorder(uint64_t a, uint64_t b, uint64_t c, float f, float g) {
    const uint64_t answer = record(I, a, b, c, f, g);
    asm("" : : : "xmm1");
    return answer;
}
// (gives a float: its own, so that the answer is in xmm0)
constexpr size_t kSpeed = [] { size_t i = 0; while (kCallees[i].va != 0x591b60) ++i; return i; }();
D1_GAME_ABI float speed() { return record(kSpeed, 0, 0, 0, 0, 0), g_answer; }
template <size_t... I>
uint64_t recorder_at(size_t i, std::index_sequence<I...>) {
    static const void* const all[] = {reinterpret_cast<const void*>(&recorder<I>)...};
    return reinterpret_cast<uint64_t>(all[i]);
}

struct { FrameTime time[2]; } g_time;
GameTime g_game_time{1, {}, 30, 1.0f / 30.0f, 0, {}};
struct Bytes { FrameTime time[2]; uint32_t flags; int32_t event; uint64_t guard; };
Bytes bytes() {
    Bytes b;
    std::memcpy(b.time, &image_global<FrameTime>(0x026c6fd8), sizeof b.time);
    b.flags = image_global<uint32_t>(0x026c70e4), b.event = image_global<int32_t>(0x026c8e18);
    b.guard = image_global<uint64_t>(0x026c8e20);
    return b;
}
std::string g_report;
}  // namespace

extern "C" int probe_count() { return int(kCount); }
extern "C" uint32_t probe_va(int i) { return kCallees[i].va; }
extern "C" uint64_t probe_fn(int i) { return size_t(i) == kSpeed ? uint64_t(&speed) : recorder_at(size_t(i), std::make_index_sequence<kCount>()); }
extern "C" const char* probe_report() { return g_report.c_str(); }

extern "C" uint64_t probe_run(uint64_t original, uint64_t cases, uint64_t* ticked) {
    image_global<GameTime*>(0x026bc880) = &g_game_time;
    for (uint64_t c = 0; c < cases; ++c) {
        const uint64_t seed = (c + 1) * 0x9e3779b97f4a7c15ull;
        std::string log[3];
        Bytes after[3];
        for (int side = 0; side < 3; ++side) {
            g_seed = seed, g_log.clear();
            for (FrameTime& t : g_time.time) {
                for (size_t i = 0; i < sizeof t; ++i) reinterpret_cast<uint8_t*>(&t)[i] = uint8_t(next());
                t.last_pass = uint8_t(next() % 2);
                t.ticked = next() % 4 ? uint8_t(next() % 3) : 0;
                const uint32_t kind = next() % 10;
                const uint32_t nan = 0x7fc00000;
                t.step = kind == 0 ? 0.0f : kind == 1 ? -0.0f : float(next() % 1000 + 1) / 9000.0f;
                if (kind == 2) std::memcpy(&t.step, &nan, 4);
            }
            std::memcpy(&image_global<FrameTime>(0x026c6fd8), g_time.time, sizeof g_time.time);
            image_global<int32_t>(0x026c7048) = int32_t(next() % 2);
            image_global<uint32_t>(0x026c70e4) = uint32_t(next());
            image_global<int32_t>(0x018dcab8) = int32_t(next() % 2);
            image_global<int32_t>(0x026c8390) = int32_t(next() % 2);
            image_global<uint64_t>(0x0265b510) = next();
            image_global<uint64_t>(0x026c8e20) = next() % 3 ? 1 : 0x100;
            image_global<int32_t>(0x026c8e18) = int32_t(next());
            // (a not-a-number step is compared by its log alone, which the enhanced side can't match by value)
            const float step = frame_time_now().step;
            g_effect_step = side == 2 && step == step ? g_game_time.tick_seconds : -1.0f;
            if (side == 2 && step != step) { log[2] = log[0], after[2] = after[0]; break; }
            if (side == 0) reinterpret_cast<D1_GAME_ABI void (*)()>(original)();
            else if (side == 1) tick_end_stage();
            else tick_end_stage_enhanced();
            log[side] = g_log, after[side] = bytes();
            if (side == 2 && !frame_time_now().last_pass) {  // P0227: all the same but the menus' objects
                if (log[2].find("acd6e0") != std::string::npos) { g_report = "menu objects before the last pass"; return c + 1; }
                if (const size_t at = log[0].find("acd6e0\n"); at != std::string::npos) log[2].insert(at, "acd6e0\n");
            }
        }
        *ticked += log[0].find("8819c0") != std::string::npos;
        for (int side = 1; side < 3; ++side)
            if (log[side] != log[0] || std::memcmp(&after[side], &after[0], sizeof after[0]) != 0) {
                g_report = std::string(side == 1 ? "faithful" : "enhanced") + "\n--- original\n" + log[0] + "--- ours\n" + log[side];
                return c + 1;
            }
    }
    return 0;
}

// 0074bb00, faithful and enhanced (P0240: the player controlled in every pass).
extern "C" uint64_t probe_begin(uint64_t original, uint64_t cases, uint64_t* counts) {
    uint8_t slice = 0;
    image_global<uint8_t*>(0x026c70d8) = &slice;
    for (uint64_t c = 0; c < cases; ++c) {
        const uint64_t seed = (c + 1) * 0x9e3779b97f4a7c15ull;
        std::string log[3];
        Bytes after[3];
        for (int side = 0; side < 3; ++side) {
            g_seed = seed, g_log.clear(), g_effect_step = -1.0f;
            for (FrameTime& t : g_time.time) {
                for (size_t i = 0; i < sizeof t; ++i) reinterpret_cast<uint8_t*>(&t)[i] = uint8_t(next());
                t.elapsed = float(next() % 1000) / 9000.0f, t.step = float(next() % 1000) / 9000.0f, t.ticks = int32_t(next() % 6);
                t.first_pass = uint8_t(next() % 3), t.has_tick = uint8_t(next() % 3);
            }
            std::memcpy(&image_global<FrameTime>(0x026c6fd8), g_time.time, sizeof g_time.time);
            image_global<int32_t>(0x026c7048) = int32_t(next() % 2);
            image_global<uint32_t>(0x026c70e4) = uint32_t(next());
            slice = uint8_t(c);
            (side == 0 ? reinterpret_cast<D1_GAME_ABI void (*)()>(original) : side == 1 ? &tick_begin_stage : &tick_begin_stage_enhanced)();
            if (slice != uint8_t(c + 1)) return g_report = "the timeslice", c + 1;
            log[side] = g_log, after[side] = bytes();
            if (side == 2 && !frame_time_now().first_pass) {
                // after the world's controller: whether there is a world, and if so the player's controls with the pass's time
                const size_t at = log[2].find("b9f450\n") + 7;
                const FrameTime& t = frame_time_now();
                char controls[120];
                std::snprintf(controls, sizeof controls, "b9ff20\nad120\n929ef0 %a %a %x\nad140\n", double(t.elapsed), double(t.step), uint32_t(t.ticks));
                const bool controlled = log[2].compare(at, std::strlen(controls), controls) == 0;
                if (!controlled && log[2].compare(at, 7, "b9ff20\n") != 0) return g_report = "no controls in a further pass\n" + log[2], c + 1;
                counts[1] += controlled;
                if (log[2].find("929ef0") != std::string::npos && !controlled) return g_report = "controls out of place\n" + log[2], c + 1;
                log[2] = log[0], after[2] = after[0];  // (its answers are others from there on)
            }
        }
        counts[0] += log[0].find("b9fd60") != std::string::npos;
        for (int side = 1; side < 3; ++side)
            if (log[side] != log[0] || std::memcmp(&after[side], &after[0], sizeof after[0]) != 0) {
                g_report = std::string(side == 1 ? "faithful" : "enhanced") + "\n--- original\n" + log[0] + "--- ours\n" + log[side];
                return c + 1;
            }
    }
    return 0;
}
