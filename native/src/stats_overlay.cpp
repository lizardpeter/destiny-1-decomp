// The stats overlay (stats_overlay.h). A thread of its own reads the counters and draws the panel four times a second
// while it is on, and sleeps while it is off; the presenter copies the panel over the frame (gfx/display_notice.h).
#include "stats_overlay.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#ifndef D1_DX12
#include "../gfx/backend/low_latency.h"
#else
#include "../gfx/dx12/pacing.h"
#endif
#include "../gfx/backend/window_wish.h"
#include "../gfx/backend/display_notice.h"
#ifndef D1_DX12
#include "../gfx/render_api.h"
#endif
#include "frame_latency.h"
#include "frontend.h"
#include "port.h"
#include "native_input.h"
#include "os.h"
#include "pc_audio.h"
#include "settings.h"
#include "stats_panel.h"

namespace d1::stats_overlay {
namespace {
struct State {
    std::mutex m;
    std::condition_variable cv;
    bool on = false, running = false;
};
State& state() {
    static State& s = *new State;
    return s;
}

void run() {
    using Clock = std::chrono::steady_clock;
    os::set_thread_name("stats overlay");
    State& s = state();
    const Settings& st = settings();
    const auto wait = std::chrono::milliseconds(250);
    uint64_t reports = 0;
    double recent[4] = {};  // the mouse's last second, by quarters: the busiest is its rate while it moves
    size_t quarter = 0;
    Clock::time_point last{};
    for (;;) {
        {
            std::unique_lock l(s.m);
            if (!s.on) {
                ng::notices().panel(nullptr);
                s.cv.wait(l, [&] { return s.on; });
                last = {};
            }
        }
        const Clock::time_point now = Clock::now();
        const uint64_t total = input::mouse_reports();
        recent[quarter++ % 4] = last == Clock::time_point{} ? 0 : double(total - reports) / std::chrono::duration<double>(now - last).count();
        reports = total, last = now;
        uint32_t w = 0, h = 0;
        frontend::drawable_size(w, h);
        if (w && h) {
            const nb::PresentMode mode = nb::window_wish().mode;
            const std::string vsync = mode == nb::PresentMode::Fifo ? "on" : mode == nb::PresentMode::Mailbox ? "off, no tearing" : "off, may tear";
            char output[128];
            std::snprintf(output, sizeof output, "%dx%d in %ux%u", st.render_width, st.render_height, w, h);
            const FrameSummary f = frame_latency::recent();
#ifndef D1_DX12
            ng::notices().panel(stats_panel(stats_text(f, *std::max_element(recent, recent + 4), audio::output_delay_ms(), output, vsync, nb::low_latency_name(nb::low_latency().mode()), ng::gpu_name()), f.times,
                                            std::clamp(ng::notice_scale(w, h), 0.5, 4.0)));
#else
            ng::notices().panel(stats_panel(stats_text(f, *std::max_element(recent, recent + 4), audio::output_delay_ms(), output, vsync, nb::low_latency_name(dx12::low_latency_mode()), "Direct3D 12"), f.times,
                                            std::clamp(ng::notice_scale(w, h), 0.5, 4.0)));
#endif
        }
        std::unique_lock l(s.m);
        s.cv.wait_for(l, wait, [&] { return !s.on; });
    }
}

void set(bool on) {
    State& s = state();
    {
        std::lock_guard l(s.m);
        s.on = on;
        if (on && !s.running) s.running = true, std::thread(run).detach();
    }
    s.cv.notify_all();
}
}  // namespace

void start() {
    if (settings().overlay) set(true);
}
void show(bool on) { set(on); }
bool shown() {
    std::lock_guard l(state().m);
    return state().on;
}
void toggle() {
    bool on;
    {
        std::lock_guard l(state().m);
        on = !state().on;
    }
    set(on);
}
}  // namespace d1::stats_overlay
