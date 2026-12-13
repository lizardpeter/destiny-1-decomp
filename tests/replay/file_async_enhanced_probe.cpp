// The probe for verify_file_async_enhanced.py: the enhanced 00081cd0 (P0037) with the faithful test's recorders.
#include "file_async_probe.cpp"

namespace d1::engine {
D1_GAME_ABI bool file_async_service_slots_enhanced(FileAsyncDevice* d);
}
extern "C" uint8_t recon_enhanced(uint64_t d) {
    return d1::engine::file_async_service_slots_enhanced(reinterpret_cast<d1::engine::FileAsyncDevice*>(d));
}
