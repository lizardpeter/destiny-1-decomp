// The presenter: the display's buffers, the queue of submissions and frames, and what the engine waits for.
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

#include "port.h"
#include "os.h"
#include "../gfx/backend/low_latency.h"
#include "../gfx/render_api.h"
#include "frame_latency.h"
#include "frame_telemetry.h"
#include "native_submission.h"
#include "host_memory.h"
#include "runtime.h"
#include "settings.h"

namespace d1 {

namespace render {
Perf& perf() {
    static Perf p;
    return p;
}
}  // namespace render
static uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
}
static void note_guest_frame() {
    static std::atomic<uint64_t> last{0};
    const uint64_t t = now_ns(), prev = last.exchange(t);
    if (prev && t - prev < 2'000'000'000ull) {
        auto& p = render::perf();
        p.guest_ns += t - prev;
        ++p.guest_frames;
    }
}

bool native_gfx_active();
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
    nb::low_latency().draws(frame_latency::drawing());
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

void print_gpu_summary() {
    log("native GPU: %llu presented frames", (unsigned long long)g_frames.load());
}

}  // namespace d1
