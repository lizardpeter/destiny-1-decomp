// The probe for verify_main_loop_enhanced.py: the enhanced main_loop (P0021) with the faithful test's recorders
// and the frame period set by the test.
#include <utility>

#include "main_loop_probe.cpp"
#include "frame_latency.h"
#include "pc_frontend.h"

namespace {
int64_t g_period = -1;  // -1: the time control's own period
}
int64_t d1::render::frame_period_us() {
    return g_period >= 0 ? g_period : reinterpret_cast<const d1::engine::TimeControl*>(g_tc)->period_us;
}
// The pacing's own part (frame_line.h, frame_pace.h have their tests): no wait, or the test's distance between starts.
int64_t g_pace = 0;
int32_t g_started = 0;
bool g_asked = false;
int32_t g_unasked = 0;  // frames started without asking when they may (B0398)
namespace d1::frame_latency {
int64_t start() { return ++g_started, g_unasked += !std::exchange(g_asked, false), 0; }
int64_t next_start(int64_t, bool (*)()) { return g_asked = true, d1::engine::frame_scheduler()->frame_start_us + g_pace; }
}
namespace d1::engine {
D1_GAME_ABI void main_loop_enhanced();
}
extern "C" {
void probe_period(int64_t p) { g_period = g_edge_period = p; }
void probe_pace(int64_t p) { g_pace = p; }
int32_t probe_passes_left() { return d1::engine::passes_left(); }
int32_t probe_unasked() { return std::exchange(g_unasked, 0); }
int32_t probe_started() { return std::exchange(g_started, 0); }
void recon_enhanced() { d1::engine::main_loop_enhanced(); }
}
