// The probe for verify_main_loop_enhanced.py: the enhanced main_loop (P0021) with the faithful test's recorders
// and the frame period set by the test.
#include "main_loop_probe.cpp"
#include "pc_frontend.h"

namespace {
int64_t g_period = -1;  // -1: the time control's own period
}
int64_t d1::render::frame_period_us() {
    return g_period >= 0 ? g_period : reinterpret_cast<const d1::engine::TimeControl*>(g_tc)->period_us;
}
namespace d1::engine {
D1_GAME_ABI void main_loop_enhanced();
}
extern "C" {
void probe_period(int64_t p) { g_period = p; }
void recon_enhanced() { d1::engine::main_loop_enhanced(); }
}
