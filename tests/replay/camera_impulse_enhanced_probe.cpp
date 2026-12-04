// The probe for verify_camera_impulse_enhanced.py: the enhanced camera_impulse_sample (P0003) with the faithful
// test's recorders.
#include "camera_impulse_probe.cpp"

namespace d1::omaha {
D1_GAME_ABI bool camera_impulse_sample_enhanced(float tick, int32_t slot, float* total, float* kick, float* third);
}

extern "C" uint32_t recon_enhanced(float tick, int32_t slot, float* total, float* kick, float* third) {
    return d1::omaha::camera_impulse_sample_enhanced(tick, slot, total, kick, third);
}
