// The probe for verify_tick_constants.py: the table of 30-tick constants (P0140) against the code it changes.
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "engine/frame/game_time.h"
#include "omaha/main/tick_constants.h"

namespace d1::omaha { D1_GAME_ABI void set_current_tick_enhanced(int32_t); D1_GAME_ABI void count_tick_enhanced(const engine::TickInput*); }
using namespace d1;
using namespace d1::omaha;

namespace {
uint8_t* g_near;
size_t g_used;
uint8_t* near_alloc(size_t n) {
    if (!g_near) {
        void* const want = reinterpret_cast<void*>(kImageBase + 0x10000000);
        g_near = static_cast<uint8_t*>(mmap(want, 1 << 20, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
        if (g_near != want) return nullptr;
        std::memset(g_near, 0xcc, 1 << 20);
    }
    uint8_t* const p = g_near + g_used;
    g_used += (n + 15) & ~size_t(15);
    return p;
}
const engine::TickInput kInput{};
uint8_t* at(uint64_t va) { return &image_global<uint8_t>(va); }
uint64_t g_seed = 9;
uint32_t next() { return uint32_t((g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull) >> 33); }

// Memory that any of a block's operands reach: every register is kData, and [base + index] is twice that.
constexpr uint64_t kData = 0x100000000000;
constexpr size_t kSize = 0x10000;

// Runs the code at `entry` until it reaches one of two places, with every register but two given; rax and rcx after it, and
// the flags.
struct Regs {
    uint64_t rax, rcx, rbx, r12, flags;
    uint32_t stack;  // [rsp + 0x184]
};
extern "C" void run_block(uint64_t entry, Regs* regs, uint64_t data);
extern "C" uint8_t run_block_exit[];
asm(R"(
.intel_syntax noprefix
.globl run_block
.hidden run_block
run_block:
  push rbx; push rbp; push r12; push r13; push r14; push r15
  sub rsp, 0x808
  mov [rsp+0x800], rsi
  mov rax, [rsi]
  mov rcx, [rsi+8]
  mov r11, rdi
  mov rbx, [rsi+16]
  mov r12, [rsi+24]
  mov rsi, rdx
  mov rdi, rdx
  mov r8, rdx
  mov r9, rdx
  mov r10, rdx
  mov r13, rdx
  mov r14, rdx
  mov r15, rdx
  jmp r11
.globl run_block_exit
.hidden run_block_exit
run_block_exit:
  mov r11, [rsp+0x800]
  mov [r11], rax
  mov [r11+8], rcx
  mov [r11+16], rbx
  mov [r11+24], r12
  pushfq
  pop rax
  mov [r11+32], rax
  mov eax, [rsp+0x184]
  mov [r11+40], eax
  add rsp, 0x808
  pop r15; pop r14; pop r13; pop r12; pop rbp; pop rbx
  ret
.att_syntax
)");

// Stops at `end` (the instructions there are put back after).
struct Stop {
    uint8_t* p;
    uint8_t saved[14];
    explicit Stop(uint64_t end) : p(at(end)) {
        std::memcpy(saved, p, 14);
        const uint8_t jump[6] = {0xff, 0x25, 0, 0, 0, 0};
        const uint64_t to = reinterpret_cast<uint64_t>(&run_block_exit);
        std::memcpy(p, jump, 6), std::memcpy(p + 6, &to, 8);
    }
    ~Stop() { std::memcpy(p, saved, 14); }
};
bool less(uint64_t flags) { return ((flags >> 7) & 1) != ((flags >> 11) & 1); }
bool greater(uint64_t flags) { return !((flags >> 6) & 1) && !less(flags); }
size_t length(const char* hex) { return std::strlen(hex) / 2; }

// What a block says when `elapsed` ticks have passed: its comparison's answer, or the number of ticks it stands for.
int64_t block_says(const TickCount& e, int32_t elapsed) {
    static bool mapped = [] {
        for (uint64_t a : {kData, 2 * kData})
            if (mmap(reinterpret_cast<void*>(a), kSize, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
                reinterpret_cast<void*>(a))
                __builtin_trap();
        return true;
    }();
    (void)mapped;
    constexpr int32_t kStart = 1000;
    for (uint64_t a : {kData, 2 * kData})
        for (size_t i = 0; i < kSize; i += 4) *reinterpret_cast<int32_t*>(a + i) = kStart;
    const size_t size = length(e.bytes);
    // (the subtraction is part of some blocks and before others)
    const bool subtracts = e.use != Use::kAmount && e.at && e.block != 0x004d7e83;
    Regs r{uint64_t(uint32_t(subtracts ? kStart + elapsed : elapsed)), uint64_t(uint32_t(elapsed)), kData, kData, 0, 0};
    if (e.block == 0x0072e67a || e.block == 0x0072eadf) r.r12 = uint32_t(elapsed);
    if (e.block == 0x001b3c96) r.rbx = kStart;
    if (e.block == 0x00709a3c) r.rcx = 0;
    if (e.block == 0x0037a6a6) return *reinterpret_cast<int32_t*>(at(e.block) + size - 4);
    if (e.block == 0x003c2e31) return *reinterpret_cast<int32_t*>(at(e.block) + size - 4);
    if (e.block == 0x007376fa) {  // add r14d, n: read the number (the result is in no register that is kept)
        const uint8_t* const p = at(e.block);
        return p[0] == 0xe9 ? -1 : p[e.at + 3];
    }
    if (e.block == 0x0020cd0e) {  // add edx, n; cmp edx, [now] (edx is 0): the first `now` it isn't above is n
        const Stop stop(e.block + size);
        int32_t least = 0, most = 4096;
        while (least < most) {
            const int32_t now = (least + most) / 2;
            *reinterpret_cast<int32_t*>(kData + 8) = now;
            run_block(reinterpret_cast<uint64_t>(at(e.block)), &r, kData);
            r.r12 = kData;
            if (greater(r.flags)) least = now + 1;
            else most = now;
        }
        return least;
    }
    {
        const Stop stop(e.block + size);
        run_block(reinterpret_cast<uint64_t>(at(e.block)), &r, kData);
    }
    if (e.use == Use::kBelow) return less(r.flags);
    if (e.use == Use::kAtMost) return !greater(r.flags);
    if (e.block == 0x001b3c96) return int32_t(r.rbx) - kStart;
    if (e.block == 0x0073d3a4) return int32_t(r.stack) - elapsed;
    if (e.block != 0x00709a3c && *reinterpret_cast<int32_t*>(kData + 0x1c4) != int32_t(r.rax)) return -1;
    return int32_t(r.rax) - elapsed;
}

char g_report[400];
}  // namespace

extern "C" {
const char* probe_report() { return g_report; }
const char* probe_install(int32_t rate) {
    g_used = 0, authored_steps = nullptr;
    return install_tick_constants(rate, near_alloc, near_alloc);
}
void probe_count_tick(const engine::TickInput* input) { engine::count_tick(input); }
// The cloth's step in a frame of `seconds`, as the code at 0084dc76 is told.
float probe_frame_length(float seconds) {
    frame_length(seconds);
    int32_t rel;
    std::memcpy(&rel, at(0x0084dc77), 4);
    return reinterpret_cast<D1_GAME_ABI float (*)()>(at(0x0084dc7b) + rel)();
}
// What the instruction at a frame length's place loads.
float probe_loaded_length(int i) {
    const uint8_t* const site = at(kFrameLengths[i].site);
    int32_t from;
    float v;
    std::memcpy(&from, site + 4, 4), std::memcpy(&v, site + 8 + from, 4);
    return v;
}
uint64_t probe_lrintf() { return reinterpret_cast<uint64_t>(+[](float v) { return int32_t(std::lrintf(v)); }); }

// The answers of all blocks for 0 to `most` 1/30 s, in ticks of `rate`; out[entry][elapsed].
int probe_counts(int32_t scale, int32_t most, int64_t* out) {
    int n = 0;
    for (const auto& e : tick_counts())
        for (int32_t t = 0; t < most; ++t) out[n++] = block_says(e, t * scale + (scale > 1 ? int32_t(next() % uint32_t(scale)) : 0));
    return n;
}
int probe_count_use(int i) { return int(tick_counts()[size_t(i)].use); }
uint32_t probe_count_block(int i) { return tick_counts()[size_t(i)].block; }
int probe_count_size(int i) { return int(length(tick_counts()[size_t(i)].bytes)); }
float probe_value(int i) { return tick_factors()[size_t(i)].value; }
int probe_is_keep(int i) { return tick_factors()[size_t(i)].factor == Factor::kKeep; }
int probe_entries(int what) {
    return int(what == 0 ? tick_counts().size() : what == 1 ? tick_factors().size() : what == 2 ? tick_calls().size() : countdowns().size());
}
// How much is left after a second of 1/30 s steps, for every factor.
double probe_factor(int i, int32_t rate) {
    const auto& e = tick_factors()[size_t(i)];
    const double v = image_global<float>(e.va);
    return std::pow(e.factor == Factor::kKeep ? v : 1.0 - v, rate);
}

// One pass over a countdown's block, with the count at `count`: where it goes on, and what the count is after.
int probe_countdown(int i, int step, int count, int* after) {
    const Countdown& e = countdowns()[size_t(i)];
    (void)block_says(tick_counts()[0], 0);
    std::memset(reinterpret_cast<void*>(kData), 0, kSize), std::memset(reinterpret_cast<void*>(2 * kData), 0, kSize);
    const char* const hex = e.bytes;
    uint8_t b[16];
    const size_t size = length(hex);
    for (size_t k = 0; k < size; ++k) std::sscanf(hex + 2 * k, "%2hhx", &b[k]);
    // the count's address, from the instruction that stores it
    uint64_t where = 0;
    bool byte = false;
    if (e.block == 0x009176fd || e.block == 0x00917876) where = 2 * kData + (e.block == 0x009176fd ? 0x674 : 0x2842), byte = true;
    else if (e.block == 0x00797f5d) where = kData + 0x30;
    else { int32_t d; std::memcpy(&d, b + size - 4, 4); where = kData + uint32_t(d); byte = e.block == 0x005f518f; }
    if (byte) *reinterpret_cast<int8_t*>(where) = int8_t(count);
    else *reinterpret_cast<int32_t*>(where) = count;
    (e.frame ? authored_steps->frame : authored_steps->tick) = uint8_t(step);
    // (the code around it loaded the count into eax, or ecx)
    Regs r{uint64_t(count), uint64_t(count), kData, kData, 0, 0};
    {
        const Stop stop(e.skip_to ? e.skip_to : e.block + size);
        run_block(reinterpret_cast<uint64_t>(at(e.block)), &r, kData);
    }
    *after = byte ? *reinterpret_cast<int8_t*>(where) : *reinterpret_cast<int32_t*>(where);
    // what the code after it sees in the register
    if (e.block == 0x00496555 && int(r.rax) != *after) return 1;
    return 0;
}

// The player's timer (009187e0): the original's code, set to `seconds` and counted down by the block above; the 1/30 s
// until it is 0, from every phase of a tick.
int probe_timer(uint64_t fn, float seconds, int32_t rate, int32_t start) {
    static engine::GameTime time;
    static uint8_t players[0x3000];
    static struct { uint64_t a; uint8_t* data; } table;
    time.started = 1, time.tick_rate = rate, time.tick_seconds = 1.0f / float(rate);
    image_global<void*>(0x026bc880) = &time;
    table.data = players;
    image_global<void*>(0x0273ea80) = &table;
    std::memset(players, 0, sizeof players);
    set_current_tick_enhanced(start);
    reinterpret_cast<D1_GAME_ABI void (*)(float, float, uint16_t)>(fn)(seconds, 0.0f, 0);
    int ticks = 0;
    while (int8_t(players[0x674]) > 0 && ticks < 100000) {
        count_tick_enhanced(&kInput);
        if (rate == 30 || authored_steps->tick) --players[0x674];
        ++ticks;
    }
    return ticks;
}

// 1/30 s steps a second of `rate` ticks has, and frames of `fps`.
int probe_steps(int32_t rate, float fps, int frames) {
    static engine::GameTime time;
    if (!frames) image_global<void*>(0x026bc880) = &time;  // (no image is mapped for the frames)
    int n = 0;
    if (frames) {
        for (int i = 0; i < int(fps) * 10; ++i) authored_frame(1.0f / fps), n += authored_steps->frame;
    } else {
        set_current_tick_enhanced(0);
        for (int32_t t = 1; t <= rate * 10; ++t) count_tick_enhanced(&kInput), n += authored_steps->tick;
    }
    return n;
}

// 003b5050's caller: the 1/30 s steps in an update's ticks, over any division of time into updates.
int probe_elapsed(uint32_t site, int32_t total) {
    int32_t rel;
    std::memcpy(&rel, at(site) + 1, 4);
    const auto fn = reinterpret_cast<D1_GAME_ABI int32_t (*)(const void*)>(at(site) + 5 + rel);
    static engine::GameTime time;
    image_global<void*>(0x026bc880) = &time;
    set_current_tick_enhanced(0);
    int32_t steps = 0;
    for (int32_t t = 0; t < total;) {
        const int32_t n = std::min<int32_t>(1 + int32_t(next() % 9), total - t);
        t += n;
        for (int32_t i = 0; i < n; ++i) count_tick_enhanced(&kInput);
        uint8_t update[0x40] = {};
        std::memcpy(update + 0x28, &n, 4);
        steps += fn(update);
    }
    return steps;
}
}
