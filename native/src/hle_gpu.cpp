// Retail graphics/event ABI adapter. All rendering and GPU work are native Vulkan.
#include <time.h>
#include <x86intrin.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

#include "hle.h"
#include "os.h"
#include "../gfx/nrender.h"
#include "frame_latency.h"
#include "frame_telemetry.h"
#include "native_submission.h"
#include "host_memory.h"
#include "runtime.h"
#include "settings.h"

namespace d1 {

// ------------------------------------------------------------------ kernel event queues
struct KEvent {
    uint64_t ident;
    int16_t filter;
    uint16_t flags;
    uint32_t fflags;
    uint64_t data;
    void* udata;
};
static_assert(sizeof(KEvent) == 32);

constexpr int16_t kFilterUser = -11;

struct Equeue {
    std::mutex m;
    std::condition_variable cv;
    struct Entry { KEvent ev; bool triggered; };
    std::vector<Entry> events;
    std::string name;

    void add(const KEvent& e) {
        std::lock_guard lk(m);
        for (auto& x : events)
            if (x.ev.ident == e.ident && x.ev.filter == e.filter) { x.ev = e; return; }
        events.push_back({e, false});
    }
    bool trigger(uint64_t ident, int16_t filter, uint64_t data, bool display = false) {
        bool found = false;
        {
            std::lock_guard lk(m);
            for (auto& x : events)
                if (x.ev.ident == ident && x.ev.filter == filter) {
                    if (display) {
                        uint64_t counter = (x.ev.data >> 12) & 0xF;
                        if (counter != 0xF) ++counter;
                        x.ev.data = (os::clock_ticks() & 0xFFF) | (counter << 12) | (data & 0xFFFFFFFFFFFF0000ull);
                    } else {
                        x.ev.data = data;
                    }
                    x.triggered = true;
                    found = true;
                }
        }
        cv.notify_all();
        return found;
    }
};

static std::mutex g_eq_mutex;
static std::vector<Equeue*> g_equeues;

static int32_t sceKernelCreateEqueue(Equeue** out, const char* name) {
    auto* q = new Equeue;
    if (name) q->name = name;
    { std::lock_guard lk(g_eq_mutex); g_equeues.push_back(q); }
    *out = q;
    return SCE_OK;
}
HLE("sceKernelCreateEqueue", sceKernelCreateEqueue)
static int32_t sceKernelDeleteEqueue(Equeue* q) { return SCE_OK; }
HLE("sceKernelDeleteEqueue", sceKernelDeleteEqueue)

namespace render {
Perf& perf() {
    static Perf p;
    return p;
}
}  // namespace render
static thread_local bool t_flip_thread = false;  // the game's thread that submits frames
static uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
}
static void note_guest_frame() {
    static std::atomic<uint64_t> last{0};
    t_flip_thread = true;
    const uint64_t t = now_ns(), prev = last.exchange(t);
    if (prev && t - prev < 2'000'000'000ull) {
        auto& p = render::perf();
        p.guest_ns += t - prev;
        ++p.guest_frames;
    }
}

static int32_t sceKernelWaitEqueue(Equeue* q, KEvent* ev, int num, int* out, uint32_t* timeout_us) {
    struct WaitTimer {
        uint64_t t0 = t_flip_thread ? now_ns() : 0;
        ~WaitTimer() { if (t0) render::perf().guest_wait_ns += now_ns() - t0; }
    } wait_timer;
    std::unique_lock lk(q->m);
    auto any = [&] { for (auto& x : q->events) if (x.triggered) return true; return false; };
    if (timeout_us) {
        if (!q->cv.wait_for(lk, std::chrono::microseconds(*timeout_us), any)) {
            if (out) *out = 0;
            return sce_err(60);
        }
    } else {
        q->cv.wait(lk, any);
    }
    int n = 0;
    for (auto& x : q->events)
        if (x.triggered && n < num) {
            ev[n++] = x.ev;
            x.triggered = false;
        }
    if (out) *out = n;
    return SCE_OK;
}
HLE("sceKernelWaitEqueue", sceKernelWaitEqueue)

static uint64_t sceKernelGetEventData(const KEvent* e) { return e->data; }
HLE("sceKernelGetEventData", sceKernelGetEventData)
static uint64_t sceKernelGetEventId(const KEvent* e) { return e->ident; }
HLE("sceKernelGetEventId", sceKernelGetEventId)
static int sceKernelGetEventFilter(const KEvent* e) { return e->filter; }
HLE("sceKernelGetEventFilter", sceKernelGetEventFilter)
static void* sceKernelGetEventUserData(const KEvent* e) { return e->udata; }
HLE("sceKernelGetEventUserData", sceKernelGetEventUserData)

static int32_t sceKernelAddUserEvent(Equeue* q, int id) {
    q->add({uint64_t(id), kFilterUser, 1, 0, 0, nullptr});
    return SCE_OK;
}
HLE("sceKernelAddUserEvent", sceKernelAddUserEvent)
HLE("sceKernelAddUserEventEdge", sceKernelAddUserEvent)
static int32_t sceKernelTriggerUserEvent(Equeue* q, int id, void* udata) {
    {
        std::lock_guard lk(q->m);
        for (auto& x : q->events)
            if (x.ev.ident == uint64_t(id) && x.ev.filter == kFilterUser) { x.ev.udata = udata; x.triggered = true; }
    }
    q->cv.notify_all();
    return SCE_OK;
}
HLE("sceKernelTriggerUserEvent", sceKernelTriggerUserEvent)
bool native_gfx_active();
bool gpu_active() { return native_gfx_active(); }

void native_gfx_flip(void* addr, uint32_t width, uint32_t height);
void native_gfx_display_buffers(int start, void* const* addrs, int n);

// ------------------------------------------------------------------ video out
struct FlipStatus {
    uint64_t count, process_time, tsc;
    int64_t flip_arg;
    uint64_t submit_tsc, reserved0;
    int32_t gc_queue_num, flip_pending_num, current_buffer;
    uint32_t reserved1;
};
// Retail ABI layout; translated here, never exposed to the native frontend.
// The presenter's display: the buffers the engine registered and the flip status the engine's flip wait
// and shutdown read (native_flip_completion).
static struct VideoOutPort {
    std::mutex m;
    FlipStatus status{0, 0, 0, -1, 0, 0, 0, 0, -1, 0};
    void* buffers[16] = {};
    uint32_t width = 0, height = 0;
} g_vo;
static constexpr int32_t kVoHandle = 1;

int32_t native_display_open() { return kVoHandle; }
void native_display_size(uint32_t& width, uint32_t& height) {
    width = uint32_t(settings().render_width);
    height = uint32_t(settings().render_height);
}
void native_display_register_buffers(const uint64_t* addresses, int count, uint32_t width, uint32_t height, uint32_t pitch) {
    void* addrs[16] = {};
    for (int i = 0; i < count && i < 16; ++i) addrs[i] = reinterpret_cast<void*>(addresses[i]);
    {
        std::lock_guard lk(g_vo.m);
        for (int i = 0; i < count && i < 16; ++i) g_vo.buffers[i] = addrs[i];
        g_vo.width = width, g_vo.height = height;
    }
    native_gfx_display_buffers(0, addrs, count);
    log("display: %d buffers registered with the presenter, %ux%u pitch %u", count, width, height, pitch);
}
NativeFlipCompletion native_flip_completion() {
    std::lock_guard lk(g_vo.m);
    const auto& s=g_vo.status;
    return {s.flip_arg,s.tsc,s.gc_queue_num,s.flip_pending_num};
}
void native_flip_rate_hint(uint32_t rate) {
    static uint32_t last = ~0u;
    if (rate != last) { log("display: flip rate %u (%s)", rate, rate == 0 ? "60 Hz" : rate == 1 ? "30 Hz" : "20 Hz"); last = rate; }
}
void native_display_gamma(float gamma) {
    log("display: gamma %.3f (the brightness setting)", gamma);
    ng::set_display_gamma(gamma);
}

// The console's video-out and Gnm entry points the engine no longer reaches: its device setup, flip wait,
// frame end and shutdown are overridden (P0040-P0042) and go to the presenter. Reaching one is a BLOCKER.
#define D1_GPU_BLOCKER(NAME)                                                                           \
    static int32_t D1_CAT(blocked_, NAME)() {                                                            \
        log("nd: BLOCKER: the console's " #NAME " was called; the engine reaches the presenter natively"); \
        std::abort();                                                                                    \
    }                                                                                                    \
    HLE(#NAME, D1_CAT(blocked_, NAME))
D1_GPU_BLOCKER(sceVideoOutOpen)
D1_GPU_BLOCKER(sceVideoOutClose)
D1_GPU_BLOCKER(sceVideoOutSetBufferAttribute)
D1_GPU_BLOCKER(sceVideoOutRegisterBuffers)
D1_GPU_BLOCKER(sceVideoOutSetFlipRate)
D1_GPU_BLOCKER(sceVideoOutGetFlipStatus)
D1_GPU_BLOCKER(sceVideoOutIsFlipPending)
D1_GPU_BLOCKER(sceVideoOutGetBufferLabelAddress)
D1_GPU_BLOCKER(sceVideoOutAddFlipEvent)
D1_GPU_BLOCKER(sceVideoOutAddVblankEvent)
D1_GPU_BLOCKER(sceVideoOutGetResolutionStatus)
D1_GPU_BLOCKER(sceVideoOutSubmitFlip)
D1_GPU_BLOCKER(sceKernelAddGpuExceptionEvent)
// The one way the engine still gets here is its fatal stop (RELEASE_VHALT, 009489d0), which shows a crash screen of
// its own: the reason it formatted (0274412c) is what matters, so it goes to the log.
void dump_all_threads();  // runtime.cpp
static int32_t blocked_sceGnmSubmitDone() {
    const char* reason = reinterpret_cast<const char*>(rt().modules[0].base + 0x274412C);
    if (*reason) log("the game stopped itself (RELEASE_VHALT): %.1023s", reason);
    else log("nd: BLOCKER: the console's sceGnmSubmitDone was called; the engine reaches the presenter natively");
    dump_all_threads();
    std::fflush(nullptr);
    if (*reason) os::error_box("The game found a problem it can't continue from, and stopped:\n\n" + std::string(reason, strnlen(reason, 1023)) + "\n\nDetails are in d1-native.log.");
    std::abort();
}
HLE("sceGnmSubmitDone", blocked_sceGnmSubmitDone)
D1_GPU_BLOCKER(sceGnmAddEqEvent)
D1_GPU_BLOCKER(sceGnmDrawInitDefaultHardwareState)
D1_GPU_BLOCKER(sceGnmDispatchInitDefaultHardwareState)
D1_GPU_BLOCKER(sceGnmSetPsShader)
D1_GPU_BLOCKER(sceGnmSetVsShader)
D1_GPU_BLOCKER(sceGnmSetCsShader)
D1_GPU_BLOCKER(sceGnmSetEsShader)
D1_GPU_BLOCKER(sceGnmSetGsShader)
D1_GPU_BLOCKER(sceGnmSetHsShader)
D1_GPU_BLOCKER(sceGnmSetLsShader)
D1_GPU_BLOCKER(sceGnmInsertWaitFlipDone)
#undef D1_GPU_BLOCKER

// The display events the engine's flip wait (wait_for_flip, 007e5450) blocks on, natively: an end-of-pipe
// (a submission finished) and a flip. Each is pending until consumed, the oldest first.
static struct DisplayEvents {
    std::mutex m;
    std::condition_variable cv;
    uint64_t eop_seq = 0, flip_seq = 0, seq = 0;  // (0: not pending; else the order it was raised in)
    uint64_t flip_tsc = 0;
    uint64_t finished = 0;  // submissions the GPU finished
} g_display;
static void display_event(bool flip, uint64_t tsc) {
    {
        std::lock_guard lk(g_display.m);
        uint64_t& s = flip ? g_display.flip_seq : g_display.eop_seq;
        if (!s) s = ++g_display.seq;
        if (flip) g_display.flip_tsc = tsc;
        else ++g_display.finished;
    }
    g_display.cv.notify_all();
}
void native_wait_display_event() {
    std::unique_lock lk(g_display.m);
    g_display.cv.wait(lk, [] { return g_display.eop_seq || g_display.flip_seq; });
    uint64_t& first = !g_display.flip_seq || (g_display.eop_seq && g_display.eop_seq < g_display.flip_seq) ? g_display.eop_seq
                                                                                                             : g_display.flip_seq;
    first = 0;
}
uint64_t native_gpu_finished() {
    std::lock_guard lk(g_display.m);
    return g_display.finished;
}
void native_wait_gpu_finished(uint64_t seen, uint32_t most_us) {
    std::unique_lock lk(g_display.m);
    g_display.cv.wait_for(lk, std::chrono::microseconds(most_us), [seen] { return g_display.finished != seen; });
}
void native_wait_next_flip(uint64_t tsc) {
    std::unique_lock lk(g_display.m);
    g_display.cv.wait(lk, [tsc] { return g_display.flip_tsc != tsc; });
}

void native_wait_flips_done() {
    for (;;) {
        const NativeFlipCompletion fs = native_flip_completion();
        if (fs.pending_count <= 0) return;
        native_wait_next_flip(fs.tsc);
    }
}

static std::atomic<uint64_t> g_frames{0};
uint64_t gpu_flip_count() { return g_frames.load(); }
static void gpu_stats(uint64_t frame);
static void do_flip(int32_t index, int64_t arg) {
    uint64_t tsc_now = 0;
    {
        std::lock_guard lk(g_vo.m);
        auto& s = g_vo.status;
        ++s.count;
        timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        s.process_time = uint64_t(t.tv_sec) * 1000000 + t.tv_nsec / 1000;
        s.tsc = tsc_now = os::clock_ticks();  // (the game's timebase: sceKernelReadTsc's)
        s.flip_arg = arg;
        s.current_buffer = index;
        if (s.flip_pending_num > 0) --s.flip_pending_num;
        if (s.gc_queue_num > 0) --s.gc_queue_num;
    }
    display_event(true, tsc_now);
    uint64_t n = ++g_frames;
    if (n == 1 || n == 10 || n == 100 || n % 1000 == 0) log("flip #%llu (buffer %d, arg %lld)", n, index, arg);
    static const bool rate = getenv("D1_GPU_STATS") != nullptr;
    if (rate) {
        static auto t0 = std::chrono::steady_clock::now();
        static uint64_t n0 = 0;
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (s >= 5.0) {
            log("gpu stats: %.1f flips per second", double(n - n0) / s);
            t0 = std::chrono::steady_clock::now(), n0 = n;
        }
    }
    gpu_stats(n);
}
// ------------------------------------------------------------------ null GPU command processor
void print_call_rates(uint64_t frames);
static void gpu_stats(uint64_t frame) {
    if (getenv("D1_GPU_STATS") && frame % 300 == 0) print_call_rates(300);
}

static void signal_eop() {
    display_event(false, 0);
}

bool native_device_active();
struct NativeSubmission;
void native_device_execute_submit(NativeSubmission* batch);
void gnm_signal_eop() { signal_eop(); }

namespace gpuq {
struct Job {
    bool flip = false;
    NativeSubmission* native = nullptr; // consumed once by the queue thread
    int32_t buf = -1;
    int64_t arg = 0;
};
constexpr int kAheadFlips = 2;
std::mutex m;
std::condition_variable cv, cv_space;
std::vector<Job> queue;
size_t head = 0;
int queued_flips = 0;
bool busy = false;
std::atomic<uint64_t> wait_ns{0};

bool enabled() {
    static const bool on = [] { const char* v = getenv("D1_NG_ASYNC"); return !v || std::atoi(v) != 0; }();
    return on && native_gfx_active();
}
void run(Job& j) {
    if (j.native) {
        native_device_execute_submit(j.native);
        j.native = nullptr;
    }
    if (!j.flip) return;
    void* addr = nullptr;
    uint32_t width = 0, height = 0;
    {
        std::lock_guard lk(g_vo.m);
        if (j.buf >= 0 && j.buf < 16) addr = g_vo.buffers[j.buf];
        width = g_vo.width;
        height = g_vo.height;
    }
    if (addr) native_gfx_flip(addr, width, height);
    frame_latency::submitted();
    do_flip(j.buf, j.arg);
}
void worker() {
    os::set_thread_name("gpu queue");
    for (;;) {
        Job j;
        {
            std::unique_lock lk(m);
            cv.wait(lk, [] { return head < queue.size(); });
            j = std::move(queue[head++]);
            if (head == queue.size()) queue.clear(), head = 0;
            busy = true;
        }
        run(j);
        {
            std::lock_guard lk(m);
            busy = false;
            if (j.flip) --queued_flips;
        }
        cv_space.notify_all();
    }
}
void push(Job&& j) {
    static std::once_flag once;
    std::call_once(once, [] {
        std::thread(worker).detach();
        log("gpu queue: submissions and flips run on their own thread (D1_NG_ASYNC=0 turns it off)");
    });
    std::unique_lock lk(m);
    if (j.flip) {
        const auto t0 = std::chrono::steady_clock::now();
        cv_space.wait(lk, [] { return queued_flips < kAheadFlips; });
        wait_ns += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        ++queued_flips;
    }
    queue.push_back(std::move(j));
    lk.unlock();
    cv.notify_one();
}
}  // namespace gpuq

uint64_t gpu_queue_wait_ns() { return gpuq::wait_ns.load(); }

void native_queue_submit(NativeSubmission* batch,bool flip,int32_t buffer,int64_t arg) {
    if (!batch || !native_device_active()) {
        log("native GPU: invalid native queue submission");
        std::abort();
    }
    gpuq::Job j;
    j.native=batch;
    j.flip=flip;
    j.buf=buffer;
    j.arg=arg;
    if(flip)note_guest_frame();
    if(gpuq::enabled()) {
        if(flip) {
            std::lock_guard lk(g_vo.m);
            ++g_vo.status.flip_pending_num;
            ++g_vo.status.gc_queue_num;
        }
        gpuq::push(std::move(j));
    } else gpuq::run(j);
}

static int32_t sceGnmIsUserPaEnabled() { return 0; }
HLE("sceGnmIsUserPaEnabled", sceGnmIsUserPaEnabled)

void print_gpu_summary() {
    log("native GPU: %llu presented frames", (unsigned long long)g_frames.load());
}

}  // namespace d1
