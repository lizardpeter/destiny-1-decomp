// main_loop (00594460): the game's main loop. Each iteration reads the system state (suspend, shutdown and
// three more flags), then either starts the next frame when its time has come and the render and GPU stage
// graphs are free (00593970 builds and kicks the frame's stage graphs), or handles a suspend, and finally
// sleeps or spins until there's something to do. On the console the next frame is due one tick period
// (time control +0x08, 33,366 us) after the last one started, or at a vertical blank in mode 2: the frame rate
// is the tick rate. Returns when the game shuts down.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include <immintrin.h>

#include "engine/frame/frame_scheduler.h"

namespace d1::engine {

namespace {
template <class F>
F* fn(uint64_t va) { return game_function<F>(va); }

uint32_t& shared(uint64_t va) { return image_global<uint32_t>(va); }
void store(uint64_t va, uint32_t v) { __atomic_exchange_n(&shared(va), v, __ATOMIC_SEQ_CST); }  // (lock cmpxchg loop)
uint32_t load(uint64_t va) { return __atomic_load_n(&shared(va), __ATOMIC_RELAXED); }

int64_t cvtt64(float f) { return _mm_cvttss_si64(_mm_set_ss(f)); }

// The scheduler's clock in microseconds, from the TSC; rebased once more than a second has passed.
int64_t scheduler_now(FrameScheduler* s) {
    const int64_t tsc = fn<D1_GAME_ABI int64_t()>(0x00069780)();
    const int64_t d = cvtt64(float(tsc - s->time_tsc) / s->tsc_per_us);
    const int64_t now = s->time_us + d;
    if (d >= 1000001) {
        s->time_tsc = tsc;
        s->time_us = now;
    }
    return now;
}

// The thread-local "in the main loop" flag (offset in 01a1f418 from the thread pointer).
void set_main_loop_thread_flag(uint8_t v) {
    *(static_cast<uint8_t*>(guest_thread_pointer()) + image_global<int64_t>(0x01a1f418)) = v;
}

bool stage_graph_free(uint64_t graph) { return fn<D1_GAME_ABI bool(uint32_t)>(0x0023cec0)(image_global<uint32_t>(graph)); }
bool stage_graph_idle(uint64_t graph) { return fn<D1_GAME_ABI bool(uint32_t)>(0x0023ce80)(image_global<uint32_t>(graph)); }
bool job_done(const JobHandle& h) { return fn<D1_GAME_ABI bool(uint64_t)>(0x000fba50)(job_bits(h)); }
void job_release(const JobHandle& h) { fn<D1_GAME_ABI void(uint64_t)>(0x000fb630)(job_bits(h)); }

struct Pair {
    uint64_t a, b;
};

// The suspend work, run once per iteration while suspended (when 018dcaad is set and 00ae3640 allows it).
void suspend_work() {
    fn<D1_GAME_ABI void()>(0x00ae8a40)();
    fn<D1_GAME_ABI void()>(0x001d2800)();
    fn<D1_GAME_ABI void()>(0x00ae8710)();
    fn<D1_GAME_ABI void()>(0x00ae8040)();
    fn<D1_GAME_ABI void()>(0x00ae3a40)();
    fn<D1_GAME_ABI void()>(0x00ae8060)();
    fn<D1_GAME_ABI void()>(0x00ae8370)();
    fn<D1_GAME_ABI void()>(0x00ae81d0)();
    fn<D1_GAME_ABI void()>(0x001d2800)();
    fn<D1_GAME_ABI void()>(0x00ae8a50)();
}
}  // namespace

// When the next frame is due (microseconds on the scheduler's clock), from the last frame's start: one tick
// period later, or in mode 2 the next vertical-blank window. 007e9a10 off or the frame-info datum's +0x40 set:
// at once.
int64_t next_frame_time(int64_t now, int64_t period) {
    const int32_t handle = *image_global<const int32_t*>(0x026bcd10);
    const int32_t hi = handle >> 13;
    const uint32_t pool = uint32_t(hi) & ((uint32_t(hi) >> 18) | 0x3ffu);
    const uint8_t* rec = *image_global<const uint8_t**>(0x01a238a0) + uint64_t(pool) * 0x40;
    const uint8_t* base = *reinterpret_cast<const uint8_t* const*>(rec + 0x10);
    const uint32_t off = uint32_t(handle & 0x1fff) * *reinterpret_cast<const uint32_t*>(rec + 0x30);
    const uint64_t header = *reinterpret_cast<const uint64_t*>(base + off + 8);
    const uint64_t mask = uint64_t(int64_t(*reinterpret_cast<const int32_t*>(rec + 0x34)));
    if (!fn<D1_GAME_ABI bool()>(0x007e9a10)()) return frame_scheduler()->frame_start_us;
    const uint8_t* info = base + off - (header & mask);
    FrameScheduler* s = frame_scheduler();
    int64_t next = s->frame_start_us;
    if (*reinterpret_cast<const int32_t*>(info + 0x40) != 0) return next;
    const TimeControl* tc = time_control();
    const int64_t vblank_tsc = image_global<int64_t>(0x026bcd28);
    if (tc->mode != 2) return next + (period < 0 ? tc->period_us : period);
    const int64_t vblank = cvtt64(float(vblank_tsc - s->time_tsc) / s->tsc_per_us) + s->time_us;
    int64_t from = next + tc->vblank_lead;
    if (from < now) from = now;
    from -= vblank;
    if (from < 0) from = 0;
    const int64_t phase = from % tc->vblank_period;
    if (phase < tc->vblank_early) return vblank - phase + tc->vblank_early + from;
    if (phase < tc->vblank_late) return vblank + from;
    return tc->vblank_period + vblank - phase + tc->vblank_early + from;
}

void main_loop_paced(int64_t (*next_frame)(int64_t now)) {
    store(0x026bcd30, 1);
    set_main_loop_thread_flag(1);
    for (;;) {
        fn<D1_GAME_ABI void()>(0x000672a0)();
        fn<D1_GAME_ABI void()>(0x000c59d0)();
        uint32_t flags = fn<D1_GAME_ABI uint8_t()>(0x00752710)();
        if (load(0x026bcd3c) != 0 || fn<D1_GAME_ABI bool()>(0x00752730)()) flags |= 2;
        flags = fn<D1_GAME_ABI bool()>(0x000014d0)() ? flags | 4 : flags & ~4u;
        flags = fn<D1_GAME_ABI bool()>(0x000c72b0)() ? flags | 0x10 : flags & ~0x10u;
        frame_scheduler()->flags = flags;
        FrameScheduler* s14 = frame_scheduler();
        float wait;          // rbp-0x60: milliseconds to wait before the next iteration
        bool sleep;          // r15b: sleep (rather than spin)
        bool started = false;  // r12b: a frame was started this iteration (to 000f8210)
        int64_t now = 0;     // r14
        if ((flags & 0x1f) == 0) {
            store(0x026bcd34, 0);
            if (load(0x026bcd38) != 0) {
                store(0x026bcd38, 0);
                fn<D1_GAME_ABI void()>(0x00592900)();
                s14->released = 1;
            }
            now = scheduler_now(frame_scheduler());
            FrameScheduler* s = frame_scheduler();  // (read before next_frame_time's calls, as the original does)
            const int64_t next = next_frame(now);
            bool ready = stage_graph_free(0x026ec3a0) && stage_graph_free(0x026ec43c);
            const int64_t until = next - now;
            bool job = true;
            if (job_valid(s->job_30)) job = job_done(s->job_30);
            ready = ready && job;
            if (until <= 13) {
                if (ready) {
                    s->frame_start_us = now;
                    fn<D1_GAME_ABI void(int64_t)>(0x00593970)(now);
                    fn<D1_GAME_ABI void()>(0x0023ab00)();
                    fn<D1_GAME_ABI void()>(0x00000380)();
                    now = 0;
                    started = true;
                    wait = 40.0f;
                    sleep = true;
                    goto waited;
                }
                wait = 41.0f;
            } else {
                wait = 43.0f;
                if (ready) wait = _mm_cvtss_f32(_mm_max_ss(_mm_set_ss(float(until + -13) / 1000.0f), _mm_set_ss(0.0f)));
            }
            sleep = !ready;
        } else {
            if (s14->released) {
                s14->released = 0;
                if (image_global<uint8_t>(0x026bcce0) && job_valid(s14->job_48) && job_valid(s14->job_50)) {
                    if (image_global<uint8_t>(0x026bcce1)) {
                        job_release(s14->job_48);
                        s14->job_48.value = 0;
                        s14->job_48.id = 0xffff, s14->job_48.extra = 0;
                    }
                    job_release(s14->job_50);
                    s14->job_50.value = 0;
                    s14->job_50.id = 0xffff, s14->job_50.extra = 0;
                }
                fn<D1_GAME_ABI void()>(0x005928e0)();
            }
            if (load(0x026bcd34) == 0 && stage_graph_idle(0x026c6fd0) && stage_graph_idle(0x026ec3a0) &&
                stage_graph_idle(0x026ec43c))
                store(0x026bcd34, 1);
            if (load(0x026bcd38) == 0 && fn<D1_GAME_ABI bool()>(0x00592920)() && load(0x026bcd34) != 0) {
                bool done = true;
                if (job_valid(s14->job_40)) done = job_done(s14->job_40);
                store(0x026bcd38, done);
            }
            if (load(0x026bcd38) != 0) {  // suspended: hand over
                if (flags & 3) fn<D1_GAME_ABI void(uint32_t)>(0x005938e0)((flags & 2) >> 1);
                if (flags & 4) fn<D1_GAME_ABI void(uint32_t)>(0x000f8210)(0);  // B0009: the original passes whatever is in edi
                if (flags & 0x10) fn<D1_GAME_ABI void()>(0x000c6fc0)();
                frame_scheduler()->flags = 0;
                wait = 0.0f;
                sleep = false;
                goto waited;
            }
            sleep = true;
            if (load(0x026bcd34) == 0) {  // suspending: start the suspend job once
                if (time_control()->mode != 0) {
                    FrameScheduler* s = frame_scheduler();
                    if (load(0x026bcd40) == 0 && job_valid(s->job_38)) {
                        const uint64_t before = job_bits(s->job_40);
                        const Pair p{image_global<uint64_t>(0x025d11c0), image_global<uint64_t>(0x025d11c8)};
                        using MakeJob = D1_GAME_ABI uint64_t(uint64_t, uint32_t, uint8_t, uint64_t, uint32_t, uint64_t, Pair,
                                                             Pair, Pair);
                        const uint64_t job = fn<MakeJob>(0x000fb400)(
                            0, image_global<uint32_t>(0x026bcdd0), image_global<uint8_t>(0x025d12ad),
                            image_global<uint64_t>(0x025d11c0), image_global<uint32_t>(0x025d11c8),
                            image_global<uint64_t>(0x025d11c0), p, p, p);
                        __builtin_memcpy(&s->job_40, &job, 8);
                        fn<D1_GAME_ABI void(uint64_t, uint64_t)>(0x000fb6e0)(job_bits(s->job_40), job_bits(s->job_30));
                        fn<D1_GAME_ABI void(uint64_t, uint64_t)>(0x000fb6e0)(job_bits(s->job_40), job_bits(s->job_38));
                        if ((before & 0xffff00000000ull) != 0xffff00000000ull)
                            fn<D1_GAME_ABI void(uint64_t, uint64_t)>(0x000fb6e0)(job_bits(s->job_40), before);
                        store(0x026bcd40, 1);
                        fn<D1_GAME_ABI void(uint64_t)>(0x000fb5c0)(job_bits(s->job_40));
                    }
                }
                wait = 42.0f;
            } else {
                if (image_global<uint8_t>(0x018dcaad) && !fn<D1_GAME_ABI uint8_t*()>(0x00ae3640)()[1]) {
                    if (fn<D1_GAME_ABI bool()>(0x00592670)()) {
                        suspend_work();
                    } else {
                        uint8_t scope[8];
                        fn<D1_GAME_ABI void(void*)>(0x00592650)(scope);
                        suspend_work();
                        fn<D1_GAME_ABI void(void*)>(0x00592690)(scope);
                    }
                }
                wait = 2.0f;
            }
        }
    waited:
        fn<D1_GAME_ABI void(uint32_t)>(0x000f8210)(started);
        if ((flags & 2) && load(0x026bcd38) != 0) {
            store(0x026bcd30, 0);
            set_main_loop_thread_flag(0);
            return;
        }
        if (wait > 3.0f || sleep) {
            int32_t ms = _mm_cvttss_si32(_mm_set_ss(wait + -1.5f));
            if (ms <= 0) ms = 1;
            fn<D1_GAME_ABI void(uint32_t, int32_t)>(0x000f4f80)(image_global<uint32_t>(0x026bcd44), ms);
            continue;
        }
        if (!(wait > 0.0f)) continue;
        const int64_t limit = cvtt64(wait * 1000.0f);
        int64_t t;
        do {
            for (int i = 0; i < 50; ++i) _mm_pause(), _mm_pause(), _mm_pause(), _mm_pause();
            t = scheduler_now(frame_scheduler());
        } while (t - now < limit);
    }
}

D1_GAME_ABI void main_loop() {
    main_loop_paced([](int64_t now) { return next_frame_time(now, -1); });
}
D1_FAITHFUL(00594460, main_loop);

}  // namespace d1::engine
