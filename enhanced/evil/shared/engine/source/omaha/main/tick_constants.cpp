// P0140: the shipped code's constants for 30 ticks a second, right at any tick rate (include/omaha/main/tick_constants.h).
// Each entry is the smallest change that keeps its time: a number in an instruction, a float only that code reads, a call
// that converts, a countdown. What each is for is as far as docs/frame-scheduler.md established it.
#include "omaha/main/tick_constants.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

#include "engine/frame/game_time.h"

namespace d1::omaha {
namespace {

constexpr TickCount kCounts[] = {
    {0x001b3c96, "81c3f0000000", 0, 240, Use::kAmount, "before a record is used again"},
    {0x003c2e31, "41bf96000000", 0, 150, Use::kAmount, "before the next entry of a list of objects"},
    {0x0019753c, "3d2d010000", 0, 301, Use::kBelow, "a record is dropped"},
    {0x003d69b5, "81f92d010000", 0, 301, Use::kBelow, "a record is dropped"},
    {0x0073f4c3, "432b843e0006000083f877", 8, 119, Use::kAtMost, "shown after a change of the player's state"},
    {0x00708ea7, "83c01e8983c4010000", 0, 30, Use::kAmount, "after a weapon part leaves state 2"},
    {0x00708f75, "83c01e41898424c4010000", 0, 30, Use::kAmount, "after a weapon part leaves state 2"},
    {0x0070933a, "83c01e8983c4010000", 0, 30, Use::kAmount, "after a weapon part leaves state 2"},
    {0x00709a3c, "83c01e29c8", 0, 30, Use::kAmount, "the ticks passed of it"},
    {0x001b0c97, "412b471083f805", 4, 5, Use::kBelow, "a window of 5 ticks"},
    {0x001b0ee4, "412b461083f805", 4, 5, Use::kBelow, "a window of 5 ticks"},
    {0x001b1e13, "2b431083f805", 3, 5, Use::kBelow, "a window of 5 ticks"},
    {0x001b21bc, "2b430c83f805", 3, 5, Use::kBelow, "a window of 5 ticks"},
    {0x0014b6d0, "432b44273c83f80a", 5, 10, Use::kBelow, "since a record's tick"},
    {0x001f7129, "2b431483f821", 3, 33, Use::kBelow, "since a record's tick"},
    {0x004d7581, "412b85dc00000083f80e", 7, 14, Use::kAtMost, "the ground's samples are used"},
    {0x004d7e83, "4d8dbc24dc00000083f80e", 8, 14, Use::kAtMost, "the ground's samples are used"},
    // (one more than the vehicles' two above: they let a query go while it is still theirs. Freed by both, its list is a circle.)
    {0x0020cd0e, "83c20f413b542408", 0, 15, Use::kAmount, "a ray query nobody has taken is dropped"},
    {0x007376fa, "448bb3cc0900004183c602", 7, 2, Use::kAmount, "waiting for an answer"},
    {0x0073d3a4, "83c00289842484010000", 0, 2, Use::kAmount, "waiting for an answer"},
    {0x0072e67a, "4183fc02", 0, 2, Use::kBelow, "waiting for an answer"},
    {0x0072eadf, "4183fc01", 0, 1, Use::kAtMost, "waiting for an answer"},
    // (counted down every update, and each update goes 1/count of the way)
    {0x0037a6a6, "41c746401e000000", 0, 30, Use::kAmount, "an animation's way back"},
};

constexpr TickFactor kFactors[] = {
    {0x01619d84, 0.95f, Factor::kKeep, "0019e770: a value falls"},
    {0x01619dac, 0.9f, Factor::kKeep, "0019e770: a falling value follows"},
    {0x01619da8, 0.100000024f, Factor::kShare, "0019e770: a falling value follows"},
    {0x0162d56c, 0.8f, Factor::kKeep, "003acc80: turning while walking"},
    {0x0162d568, 0.2f, Factor::kShare, "003acc80: turning while walking"},
    {0x01631784, 0.1f, Factor::kShare, "00452090: a position follows"},
    {0x0163178c, 0.05f, Factor::kShare, "00452090: a position follows"},
    {0x01631790, 0.005f, Factor::kShare, "00452090: a position follows"},
};

constexpr uint32_t kSecondsToTicks = 0x00591c80;
constexpr TickCall kCalls[] = {
    // the times of an animation action (its bytes +0x1e6 to +0x1ed), and the ticks it has run
    {0x0037da19, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0037e103, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0037e2bf, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0037e2d7, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0037e2ef, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0037e312, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0037e334, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0037e4cc, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0037e501, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x0038048e, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x00380559, kSecondsToTicks, Convert::kSeconds, "animation action"},
    {0x003806cb, 0x003b5050, Convert::kElapsed, "animation action"},
    // the player's timers +0x674, +0x675 (009187e0) and +0x2842 (0091a620), at most 127
    {0x00918806, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x00918814, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x00918828, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x00918838, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x00918844, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x00918856, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x00918866, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x00918878, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x0091a646, kSecondsToTicks, Convert::kHold, "player timer"},
    {0x005f5818, 0x002411a0, Convert::kSeconds, "a component's movement to a point (+0x1050)"},
    // where the bodies the cloth touches were a step before
    {0x0084dc76, 0x0023fd10, Convert::kFrame, "the cloth's bodies"},
};

constexpr Countdown kCountdowns[] = {
    {0x009176fd, "418a841d74060000", 0, 8, 0x00917736, false, "player timers +0x674, +0x675"},
    {0x00917876, "418a841d42280000", 0, 8, 0x0091788e, false, "player timer +0x2842"},
    {0x005f518f, "41fe8e50100000", 0, 7, 0, false, "a component's movement to a point (+0x1050)"},
    {0x00496555, "ffc8418986fc000000", 0, 9, 0, false, "10 updates (+0xfc)"},
    {0x003d7afe, "ffc941898eb0040000", 0, 9, 0, false, "30 updates (+0x4b0)"},
    {0x003d7f31, "ffc841898424b4260000", 0, 10, 0, false, "10 updates (+0x26b4)"},
    {0x003d8f9b, "ffc841898784000000", 0, 9, 0, false, "10 updates (+0x84)"},
    {0x00122763, "ffc8898318020000", 0, 8, 0, false, "5 updates (+0x218)"},
    // entering an activity: 150 updates of the world controller, once a frame
    {0x00796447, "41ff8fb0010000", 0, 7, 0, true, "the first slice set's time to load"},
    {0x00797f5d, "ffc8894330", 0, 5, 0, true, "an activity's time to start"},
};

struct Code {
    uint8_t bytes[16];
    size_t size;
};
constexpr uint8_t nibble(char c) { return uint8_t(c <= '9' ? c - '0' : c - 'a' + 10); }
Code code(const char* hex) {
    Code c{};
    for (; *hex; hex += 2) c.bytes[c.size++] = uint8_t(nibble(hex[0]) << 4 | nibble(hex[1]));
    return c;
}
uint8_t* image(uint64_t va) { return &image_global<uint8_t>(va); }
bool there(uint32_t va, const char* hex) {
    const Code c = code(hex);
    return std::memcmp(image(va), c.bytes, c.size) == 0;
}
// A call's displacement goes from the instruction after it.
int32_t relative(const uint8_t* next, const uint8_t* target) { return int32_t(target - next); }
void put32(uint8_t* to, int32_t v) { std::memcpy(to, &v, 4); }

struct Writer {
    uint8_t* p;
    void bytes(const uint8_t* b, size_t n) { std::memcpy(p, b, n), p += n; }
    void op(std::initializer_list<uint8_t> b) { bytes(b.begin(), b.size()); }
    void rel32(const uint8_t* target, int after = 0) { put32(p, relative(p + 4 + after, target)), p += 4; }
};
constexpr size_t kStub = 64;

// The block's place: a jump to its stub.
void jump_out(uint32_t block, size_t size, const uint8_t* stub) {
    uint8_t* const at = image(block);
    at[0] = 0xe9;
    put32(at + 1, relative(at + 5, stub));
    std::memset(at + 5, 0x90, size - 5);
}

bool install_count(const TickCount& e, int32_t rate, uint8_t* (*near_alloc)(size_t)) {
    const Code c = code(e.bytes);
    const int32_t value = scaled_ticks(e.ticks, e.use, rate);
    const size_t opcode = e.at + ((c.bytes[e.at] & 0xf0) == 0x40 ? 1 : 0);  // (after a REX prefix)
    if (c.bytes[opcode] != 0x83) {  // a 32-bit number, the instruction's end
        put32(image(e.block) + c.size - 4, value);
        return true;
    }
    if (value <= 127) {
        image(e.block)[opcode + 2] = uint8_t(value);
        return true;
    }
    // The 8-bit form (83 /n ib) becomes the 32-bit one (81 /n id), two or three bytes longer.
    uint8_t* const stub = c.size >= 5 ? near_alloc(kStub) : nullptr;
    if (!stub) return false;
    Writer w{stub};
    w.bytes(c.bytes, opcode);
    w.op({0x81, c.bytes[opcode + 1]});
    put32(w.p, value), w.p += 4;
    w.bytes(c.bytes + opcode + 3, c.size - opcode - 3);
    w.op({0xe9}), w.rel32(image(e.block) + c.size);
    jump_out(e.block, c.size, stub);
    return true;
}

bool install_countdown(const Countdown& e, uint8_t* (*near_alloc)(size_t)) {
    const Code c = code(e.bytes);
    uint8_t* const stub = near_alloc(kStub);
    if (!stub) return false;
    const uint8_t* const step = e.frame ? &authored_steps->frame : &authored_steps->tick;
    const uint8_t* const back = image(e.block) + c.size;
    Writer w{stub};
    w.bytes(c.bytes, e.before);
    w.op({0x80, 0x3d}), w.rel32(step, 1), w.op({0});  // cmp byte ptr [rip + step], 0
    w.op({0x0f, 0x84});                               // je
    uint8_t* const skip = w.p;
    w.p += 4;
    w.bytes(c.bytes + e.before, e.counted);
    put32(skip, relative(skip + 4, e.skip_to ? image(e.skip_to) : w.p));
    w.bytes(c.bytes + e.before + e.counted, c.size - e.before - e.counted);
    w.op({0xe9}), w.rel32(back);
    jump_out(e.block, c.size, stub);
    return true;
}

// Seconds of the game's time to 1/30 s, as 00591c80 did: with slow motion a tick is longer and there are fewer.
int32_t authored_ticks(float seconds) {
    const float share = float(engine::game_time()->tick_rate) / float(authored_steps->rate);
    return int32_t(std::lrintf(seconds * 30.0f * share));
}
D1_GAME_ABI int32_t seconds_to_authored_ticks(float seconds) { return authored_ticks(seconds); }
// The same for a timer that is set again every tick, for a tick or two: those stay, or it would run out in between.
D1_GAME_ABI int32_t seconds_to_authored_hold(float seconds) {
    const int32_t ticks = int32_t(std::lrintf(seconds * float(engine::game_time()->tick_rate)));
    return std::max(authored_ticks(seconds), std::min(ticks, 2));
}
// 003b5050 (the update's ticks, +0x28): the 1/30 s steps in them.
D1_GAME_ABI int32_t elapsed_authored_ticks(const uint8_t* update) {
    int32_t ticks;
    std::memcpy(&ticks, update + 0x28, 4);
    const int64_t now = engine::game_time()->ticks;
    return int32_t(authored_tick(now, authored_steps->rate) - authored_tick(now - ticks, authored_steps->rate));
}

D1_GAME_ABI float cloth_step_seconds() { return cloth_step(); }

const uint8_t* converter(Convert convert, uint8_t* (*near_alloc)(size_t)) {
    const void* const fn = convert == Convert::kSeconds ? reinterpret_cast<const void*>(&seconds_to_authored_ticks)
                           : convert == Convert::kHold  ? reinterpret_cast<const void*>(&seconds_to_authored_hold)
                           : convert == Convert::kFrame ? reinterpret_cast<const void*>(&cloth_step_seconds)
                                                        : reinterpret_cast<const void*>(&elapsed_authored_ticks);
    uint8_t* const stub = near_alloc(16);
    if (!stub) return nullptr;
    Writer w{stub};
    w.op({0xff, 0x25, 0, 0, 0, 0});  // jmp [rip]
    std::memcpy(w.p, &fn, 8);
    return stub;
}

}  // namespace

std::span<const TickCount> tick_counts() { return kCounts; }
std::span<const TickFactor> tick_factors() { return kFactors; }
std::span<const TickCall> tick_calls() { return kCalls; }
std::span<const Countdown> countdowns() { return kCountdowns; }

int32_t scaled_ticks(int32_t ticks, Use use, int32_t rate) {
    const auto scaled = [rate](int32_t n) { return std::max(1, int32_t(std::lrint(double(n) * rate / 30.0))); };
    return use == Use::kAtMost ? scaled(ticks + 1) - 1 : scaled(ticks);
}

float scaled_factor(float value, Factor factor, int32_t rate) {
    if (rate == 30) return value;
    const double keep = std::pow(factor == Factor::kKeep ? value : 1.0 - double(value), 30.0 / rate);
    return float(factor == Factor::kKeep ? keep : 1.0 - keep);
}

const char* install_tick_constants(int32_t rate, uint8_t* (*near_alloc)(size_t), uint8_t* (*near_data)(size_t)) {
    for (const auto& e : kCounts)
        if (!there(e.block, e.bytes)) return e.what;
    for (const auto& e : kCountdowns)
        if (!there(e.block, e.bytes)) return e.what;
    for (const auto& e : kFactors)
        if (image_global<float>(e.va) != e.value) return e.what;
    for (const auto& e : kCalls) {
        const uint8_t* const at = image(e.site);
        int32_t target;
        std::memcpy(&target, at + 1, 4);
        if (at[0] != 0xe8 || at + 5 + target != image(e.target)) return e.what;
    }
    if (image_global<float>(kShortestClothFrame) != 0.001f) return "the shortest frame for the cloth";
    for (const auto& e : kFrameLengths) {
        const uint8_t* const at = image(e.site);  // vmovss xmm0, [rip + n]
        int32_t from;
        std::memcpy(&from, at + 4, 4);
        if (std::memcmp(at, "\xc5\xfa\x10\x05", 4) || at + 8 + from != image(e.va) || image_global<float>(e.va) != e.most) return "a frame's length";
    }
    auto* const steps = reinterpret_cast<AuthoredSteps*>(near_data(sizeof(AuthoredSteps)));
    if (!steps) return "no memory near the code";
    *steps = {1, 1, rate, 0.0f, {}};
    for (size_t i = 0; i < std::size(kFrameLengths); ++i) {
        steps->length[i] = kFrameLengths[i].most;
        uint8_t* const at = image(kFrameLengths[i].site);
        put32(at + 4, relative(at + 8, reinterpret_cast<const uint8_t*>(&steps->length[i])));
    }
    authored_steps = steps;
    bool ok = true;
    for (const auto& e : kCountdowns)
        if (e.frame || rate != 30) ok &= install_countdown(e, near_alloc);
    image_global<float>(kShortestClothFrame) = 1e-6f;
    const uint8_t* to[4];
    for (const auto c : {Convert::kSeconds, Convert::kHold, Convert::kElapsed, Convert::kFrame}) ok &= !!(to[int(c)] = converter(c, near_alloc));
    for (const auto& e : kCalls)
        if (const uint8_t* const fn = to[int(e.convert)]; fn && (e.convert == Convert::kFrame || rate != 30))
            put32(image(e.site) + 1, relative(image(e.site) + 5, fn));
    if (rate != 30) {
        for (const auto& e : kCounts) ok &= install_count(e, rate, near_alloc);
        for (const auto& e : kFactors) image_global<float>(e.va) = scaled_factor(e.value, e.factor, rate);
    }
    return ok ? nullptr : "no memory near the code";
}

// The current tick moves on by one (00591ba0) in every tick the world runs, or is set (00591700).
static void note_tick() {
    AuthoredSteps* const s = authored_steps;
    if (!s) return;
    const int64_t tick = engine::game_time()->ticks;
    s->tick = authored_tick(tick, s->rate) != authored_tick(tick - 1, s->rate);
}
D1_GAME_ABI void count_tick_enhanced(const engine::TickInput* input) { engine::count_tick(input), note_tick(); }
D1_ENHANCED(00591ba0, count_tick_enhanced);
D1_GAME_ABI void set_current_tick_enhanced(int32_t tick) { engine::set_current_tick(tick), note_tick(); }
D1_ENHANCED(00591700, set_current_tick_enhanced);

}  // namespace d1::omaha
