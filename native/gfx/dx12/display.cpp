#include "display.h"
#include "context.h"
#include "../backend/window_wish.h"
#include "os_tsc.h"
#include "port.h"
#include "frame_latency.h"
#include <chrono>

namespace {
double frame_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
}
namespace d1 {
namespace nb {
WindowWish& window_wish() {
    static WindowWish wish;
    return wish;
}
}
}
namespace d1::frame_latency {
int64_t start() {
    // (the driver's mode may hold the frame back here: it begins after that)
    static std::atomic<uint64_t> number{0};
    auto& display = dx12::Display::active();
    const double called = frame_ms();
    display.latency.start(++number);
    const double now = frame_ms();
    double world = 0;
    display.line.start(now, &world);
    return int64_t((now - called + world) * 1000);
}
int64_t next_start(int64_t now, bool (*stages_empty)()) {
    auto& display = dx12::Display::active();
    if (display.latency.mode() == nb::LowLatency::Off) return now;
    return now + int64_t(display.line.wait(frame_ms, stages_empty(), 4) * 1000);
}
void ready() {
    auto& display = dx12::Display::active();
    if (const uint64_t frame = display.line.ready(frame_ms())) display.latency.mark(frame, dx12::Mark::simulation_end);
}
uint64_t drawing() { return dx12::Display::active().line.next_drawn(); }
FrameSummary recent() { return dx12::Display::active().line.recent(frame_ms()); }
}
namespace d1::dx12 {
namespace {
Display* display = nullptr;
}
Display::Display(Device& d, bool sync) : device(d), latency(find_latency_driver(d.d3d(), latency_modes)), vsync(sync) {
    if (display) throw std::logic_error("DX12 display already registered");
    worker = std::thread(&Display::run, this);
    display = this;
}
Display::~Display() {
    {
        std::lock_guard guard(lock);
        stopping = true;
    }
    changed.notify_all();
    worker.join();
    display = nullptr;
}
Display& Display::active() {
    if (!display) throw std::logic_error("no DX12 display");
    return *display;
}
void Display::check_worker() const {
    if (failed) std::rethrow_exception(failed);
}
void Display::present(int64_t arg, uint32_t* label, uint32_t value, Buffer* pixels) {
    std::unique_lock guard(lock);
    changed.wait(guard, [&] { return failed || sent - done < pending.size(); });
    check_worker();
    guard.unlock();
    line.handed(frame_ms());
    const auto mode = nb::window_wish().mode.load(std::memory_order_relaxed);
    const auto serial = device.present(follow_settings ? mode == nb::PresentMode::Fifo : vsync,
                                       pixels, !follow_settings || mode == nb::PresentMode::Immediate,
                                       &latency, line.next_drawn());
    const auto frame = line.submitted();
    guard.lock();
    check_worker();
    pending[sent % pending.size()] = {serial, arg, label, value, device.interrupt, device.current, frame};
    ++sent;
    guard.unlock();
    changed.notify_all();
}
void Display::run() try {
    double reported = frame_ms();
    for (;;) {
        std::unique_lock guard(lock);
        changed.wait(guard, [&] { return stopping || done < sent; });
        if (done == sent) return;
        const auto job = pending[done % pending.size()];
        guard.unlock();
        device.wait(job.fence);
        line.finished(job.sample, frame_ms());
        if (const double now = frame_ms(); now - reported >= 15000) {
            const auto s = line.recent(now);
            d1::log("frame delay: %.1f ms from a frame's start (its input) to the GPU finishing it; %.1f fps, %.1f ms of a frame the GPU's, up to %zu frames at once",
                s.delay, s.fps, s.gpu, line.take_most());
            const auto parts = line.take_parts();
            d1::log("frame line: each frame lay ready %.1f ms behind the one before it, the GPU waited %.1f ms for one, the last list came %.1f ms after the first",
                parts.waited, parts.idle, parts.rest);
            if (const std::string latch = nb::latch_report(); !latch.empty()) d1::log("%s", latch.c_str());
            reported = now;
        }
        device.publish_queries(job.frame, job.fence);
        guard.lock();
        if (job.label) std::atomic_ref(*job.label).store(job.value, std::memory_order_release);
        ++done;
        // Timestamp is the observed completion of the queue fence after
        // Present. It carries no claim about monitor scanout.
        flip = {job.arg, os::tsc::ticks(), 0, 0};
        // Keep at most one pending event of each type.
        events |= job.interrupt ? 3u : 2u;
        guard.unlock();
        changed.notify_all();
    }
} catch (...) {
    std::lock_guard guard(lock);
    failed = std::current_exception();
    changed.notify_all();
}
NativeFlipCompletion Display::status() {
    std::lock_guard guard(lock);
    check_worker();
    auto result = flip;
    result.queue_count = result.pending_count = int32_t(sent - done);
    return result;
}
void Display::wait_event() {
    std::unique_lock guard(lock);
    changed.wait(guard, [&] { return failed || events; });
    check_worker();
    events &= events - 1;
}
void Display::wait_flip(uint64_t tsc) {
    std::unique_lock guard(lock);
    changed.wait(guard, [&] { return failed || flip.tsc != tsc; });
    check_worker();
}
void Display::drain() {
    std::unique_lock guard(lock);
    changed.wait(guard, [&] { return failed || done == sent; });
    check_worker();
}
uint64_t Display::finished() {
    std::lock_guard guard(lock);
    check_worker();
    return done;
}
void Display::wait_gpu(uint64_t seen, uint32_t us) {
    std::unique_lock guard(lock);
    changed.wait_for(guard, std::chrono::microseconds(us), [&] { return failed || seen != done; });
    check_worker();
}
}

namespace d1 {
using dx12::Display;
NativeFlipCompletion native_flip_completion() { return Display::active().status(); }
void native_wait_display_event() { Display::active().wait_event(); }
void native_wait_next_flip(uint64_t tsc) { Display::active().wait_flip(tsc); }
void native_wait_flips_done() { Display::active().drain(); }
uint64_t native_gpu_finished() { return Display::active().finished(); }
void native_wait_gpu_finished(uint64_t seen, uint32_t us) { Display::active().wait_gpu(seen, us); }
int32_t native_display_open() { Display::active(); return 1; }
void native_display_size(uint32_t& w, uint32_t& h) { Display::active().device.size(w, h); }
void native_display_register_buffers(const uint64_t*, int count, uint32_t w, uint32_t h, uint32_t pitch) {
    if (count != int(dx12::Device::count) || !w || !h || pitch < w)
        throw std::invalid_argument("invalid DX12 display buffers");
    Display::active().device.resize(w, h);
}
void native_dx12_frame_begin() {
    auto guard = dx12::Context::active().writer();
    Display::active().device.begin_recording();
}
bool native_dx12_finish_frame(engine::gfx::GfxGlobals& ring) {
    auto guard = dx12::Context::active().writer();
    return ring.ring_tail != ring.ring_head && Display::active().device.finish_frame(ring);
}
void native_dx12_present(int64_t arg, uint32_t* label, uint32_t value) {
    auto guard = dx12::Context::active().writer();
    Display::active().present(arg, label, value);
}
}
