// The probe for verify_main_loop.py: the reconstruction (engine/frame/main_loop.cpp) and a recorder for every
// callee of 00594460. Recorders log each call and answer from the case's seed and their own call count, so both
// sides see the same answers as long as they make the same calls. The loop is ended after a set number of
// iterations by making the next one a shutdown (system flag 2 with the suspend acknowledged).
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/frame/frame_scheduler.h"

namespace {
uint64_t g_log[1 << 16];
uint32_t g_log_n;
uint64_t g_seed;
uint32_t g_iterations, g_last;  // iterations started, the last one
uint32_t g_count[64];
bool g_flag4;                    // 000014d0's answer this iteration
alignas(64) uint8_t g_mem[0x2000];
uint8_t* const g_tc = g_mem;              // TimeControl
uint8_t* const g_sched = g_mem + 0x100;   // FrameScheduler
uint8_t* const g_handle = g_mem + 0x200;  // *026bcd10: the frame-info handle
uint8_t* const g_table = g_mem + 0x300;   // tag table (4 pools of 0x40)
uint8_t* const g_tags = g_mem + 0x400;    // tag data
uint8_t* const g_tls = g_mem + 0x1f00;    // the thread's flag lands here
uint8_t* g_table_ptr = g_table;
int64_t g_tsc;
int64_t g_edge_period = -1;  // the frame period whose edge the clock looks for; -1: the time control's

uint32_t& image32(uint64_t va) { return *reinterpret_cast<uint32_t*>(d1::kImageBase + va); }
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < (1u << 16)) g_log[g_log_n++] = x;
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
// A recorder's yes/no: true one time in `odds`, from its tag and how often it was called.
bool yes(int tag, uint64_t odds) { return mix(tag, g_count[tag]++) % odds == 0; }
bool shutting_down() { return g_iterations > g_last; }

#define R D1_GAME_ABI
R void r672a0() {
    log({1});
    if (++g_iterations > g_last) image32(0x026bcd38) = 1;  // end: suspended and shutting down
}
R void rc59d0() { log({2}); }
R uint32_t r752710() { log({3}); return shutting_down() ? 0 : uint32_t(yes(3, 9)) | 0xab00; }
R uint32_t r752730() { log({4}); return shutting_down() || yes(4, 12); }
R uint32_t r14d0() {  // B0009: never with the suspend acknowledged (the original then passes an unset edi)
    log({5});
    g_flag4 = !shutting_down() && image32(0x026bcd38) == 0 && yes(5, 10);
    return g_flag4;
}
R uint32_t rc72b0() { log({6}); return !shutting_down() && yes(6, 12); }
R void r592900() { log({7}); }
// The clock: usually a random step forward; sometimes exactly at an edge the loop tests (a frame 12-14 us
// from due, the rebase after a second, a vertical-blank window's edges), computed back from the scheduler's
// state (the probe's cases with 1 TSC tick per microsecond keep that exact).
int64_t edge_tsc(int64_t now_target) {
    const auto* s = reinterpret_cast<const d1::engine::FrameScheduler*>(g_sched);
    return s->time_tsc + int64_t(float(now_target - s->time_us) * s->tsc_per_us);
}
R int64_t r69780() {
    const uint64_t r = mix(8, g_count[8]++);
    const auto* s = reinterpret_cast<const d1::engine::FrameScheduler*>(g_sched);
    const auto* tc = reinterpret_cast<const d1::engine::TimeControl*>(g_tc);
    const int64_t vblank = int64_t(float(*reinterpret_cast<int64_t*>(d1::kImageBase + 0x026bcd28) - s->time_tsc) /
                                   s->tsc_per_us) + s->time_us;
    switch (r % 12) {
    case 0: g_tsc = edge_tsc(s->frame_start_us + (g_edge_period < 0 ? tc->period_us : g_edge_period) - int64_t(12 + (r >> 8) % 3)); break;
    case 1: g_tsc = s->time_tsc + int64_t(float(1000000 + int64_t((r >> 8) % 2)) * s->tsc_per_us); break;
    case 2: g_tsc = edge_tsc(vblank + tc->vblank_late + tc->vblank_period * int64_t((r >> 8) % 3)); break;
    case 3: g_tsc = edge_tsc(vblank + tc->vblank_early + tc->vblank_period * int64_t((r >> 8) % 3)); break;
    default: g_tsc += 400 + int64_t(r % 20000);
    }
    log({8, uint64_t(g_tsc), uint64_t(s->time_us), uint64_t(s->time_tsc), uint64_t(s->frame_start_us)});
    return g_tsc;
}
R uint32_t r7e9a10() { log({9}); return !yes(9, 6); }
R uint32_t r23cec0(uint32_t g) { log({10, g}); return !yes(10, 5); }
R uint32_t rfba50(uint64_t h) { log({11, h}); return !yes(11, 4); }
R void r593970(int64_t now) { log({12, uint64_t(now)}); }
R void r23ab00() { log({13}); }
R void r380() { log({14}); }
R void rfb630(uint64_t h) { log({15, h}); }
R void r5928e0() { log({16}); }
R uint32_t r23ce80(uint32_t g) { log({17, g}); return !yes(17, 3); }
R uint32_t r592920() { log({18}); return !g_flag4 && yes(18, 3); }
R void r5938e0(uint32_t a) { log({19, a}); }
R void rf8210(uint32_t a) { log({20, a & 0xff}); }
R void rc6fc0() { log({21}); }
struct Pair { uint64_t a, b; };
R uint64_t rfb400(uint64_t a0, uint32_t a1, uint8_t a2, uint64_t a3, uint32_t a4, uint64_t a5, Pair p, Pair q, Pair r) {
    log({22, a0, a1, a2, a3, a4, a5, p.a, p.b, q.a, q.b, r.a, r.b});
    return mix(22, g_count[22]++) & 0x0000ffff7fffffffull;
}
R void rfb6e0(uint64_t a, uint64_t b) { log({23, a, b}); }
R void rfb5c0(uint64_t a) { log({24, a}); }
alignas(8) uint8_t g_ae3640[8];
R uint8_t* rae3640() { log({25}); g_ae3640[1] = uint8_t(yes(25, 3)); return g_ae3640; }
R uint32_t r592670() { log({26}); return yes(26, 2); }
R void r592650(void*) { log({27}); }
R void r592690(void*) { log({28}); }
R void rae8a40() { log({29}); }
R void r1d2800() { log({30}); }
R void rae8710() { log({31}); }
R void rae8040() { log({32}); }
R void rae3a40() { log({33}); }
R void rae8060() { log({34}); }
R void rae8370() { log({35}); }
R void rae81d0() { log({36}); }
R void rae8a50() { log({37}); }
R void rf4f80(uint32_t e, int32_t ms) { log({38, e, uint32_t(ms)}); }
#undef R
}  // namespace

void* d1::guest_thread_pointer() {
    void* p;
    asm volatile("mov %%fs:0, %0" : "=r"(p));
    return p;
}

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {
        (const void*)&r672a0,  (const void*)&rc59d0,  (const void*)&r752710, (const void*)&r752730, (const void*)&r14d0,
        (const void*)&rc72b0,  (const void*)&r592900, (const void*)&r69780,  (const void*)&r7e9a10, (const void*)&r23cec0,
        (const void*)&rfba50,  (const void*)&r593970, (const void*)&r23ab00, (const void*)&r380,    (const void*)&rfb630,
        (const void*)&r5928e0, (const void*)&r23ce80, (const void*)&r592920, (const void*)&r5938e0, (const void*)&rf8210,
        (const void*)&rc6fc0,  (const void*)&rfb400,  (const void*)&rfb6e0,  (const void*)&rfb5c0,  (const void*)&rae3640,
        (const void*)&r592670, (const void*)&r592650, (const void*)&r592690, (const void*)&rae8a40, (const void*)&r1d2800,
        (const void*)&rae8710, (const void*)&rae8040, (const void*)&rae3a40, (const void*)&rae8060, (const void*)&rae8370,
        (const void*)&rae81d0, (const void*)&rae8a50, (const void*)&rf4f80};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_tc() { return uint64_t(g_tc); }
uint64_t probe_sched() { return uint64_t(g_sched); }
uint64_t probe_handle() { return uint64_t(g_handle); }
uint64_t probe_table_ptr() { return uint64_t(&g_table_ptr); }
int64_t probe_tls_offset() { return int64_t(g_tls) - int64_t(d1::guest_thread_pointer()); }
void probe_case(uint64_t seed, uint32_t iterations) {
    g_seed = seed, g_log_n = 0, g_iterations = 0, g_last = iterations, g_flag4 = false;
    std::memset(g_count, 0, sizeof g_count);
    for (size_t i = 0; i < sizeof g_mem; ++i) g_mem[i] = uint8_t(mix(100, i));
    g_tsc = int64_t(mix(101) & 0xffffffffffull);
    // time control: mode 0, 1 (period) or 2 (vertical blank)
    auto* tc = reinterpret_cast<d1::engine::TimeControl*>(g_tc);
    tc->mode = int32_t(mix(102) % 3);
    tc->period_us = mix(103) % 2 ? 33366 : int64_t(mix(104) % 40000);
    tc->vblank_period = 16683 + int64_t(mix(105) % 2) * 16683;
    tc->vblank_early = int64_t(mix(106) % 4000);
    tc->vblank_late = tc->vblank_early + int64_t(mix(107) % 10000);
    tc->vblank_lead = int64_t(mix(108) % 20000);
    auto* s = reinterpret_cast<d1::engine::FrameScheduler*>(g_sched);
    s->time_us = int64_t(mix(109) % 100000000);
    s->time_tsc = g_tsc - int64_t(mix(110) % 2000000);
    s->frame_start_us = s->time_us - int64_t(mix(111) % 60000);
    s->tsc_per_us = mix(112) % 3 == 0 ? 1.6f : 1.0f;
    d1::engine::JobHandle* jobs[] = {&s->job_30, &s->job_38, &s->job_40, &s->job_48, &s->job_50};
    for (int k = 0; k < 5; ++k)
        if (mix(113, k) % 3 == 0) jobs[k]->id = 0xffff;
    s->released = uint8_t(mix(114) % 3 == 0);
    // the frame-info handle (pool 0-1, index 0-3) and its tag data (+0x40: start at once)
    const int32_t handle = int32_t(((mix(115) % 2) << 13) | (mix(116) % 4));
    std::memcpy(g_handle, &handle, 4);
    for (int p = 0; p < 2; ++p) {
        uint8_t* rec = g_table + p * 0x40;
        const uint64_t base = uint64_t(g_tags + p * 0x200 + 0x40);
        const uint32_t stride = 0x40;
        const int32_t mask = p ? -1 : 0;
        std::memcpy(rec + 0x10, &base, 8), std::memcpy(rec + 0x30, &stride, 4), std::memcpy(rec + 0x34, &mask, 4);
        for (int t = 0; t < 4; ++t) {
            uint8_t* tag = g_tags + p * 0x200 + 0x40 + t * 0x40;
            const uint64_t header = p ? 0x20 : mix(117, t);
            std::memcpy(tag + 8, &header, 8);
            uint8_t* info = p ? tag - 0x20 : tag;
            const int32_t at_once = mix(118, p, t) % 5 == 0;
            std::memcpy(info + 0x40, &at_once, 4);
        }
    }
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, uint64_t(g_log_n) * 8);
    return g_log_n;
}
void recon() { d1::engine::main_loop(); }
}
