// P0120: the report the game writes when it stops itself has the PC's address and time.
#include "engine/platform/crash_report.h"

#include "os.h"
#include "pc_network.h"
#include "pc_socket.h"

namespace d1::engine::platform {

D1_GAME_ABI void report_header_fill_enhanced(ReportHeader* r, const Crash* crash) {
    report_header_with(r, crash, [](char(&insecure)[0x10]) {
        if (pc::network_on()) pc::address_write(pc::network_address(), insecure, sizeof insecure);
    });
}
D1_ENHANCED(0009c3d0, report_header_fill_enhanced);

D1_GAME_ABI void core_dump_info_write_enhanced(void*, const Crash* crash, Progress* progress, void* files) {
    core_dump_info_with(crash, progress, files, [] { return os::realtime_us() / 1000000; });
}
D1_ENHANCED(000c0820, core_dump_info_write_enhanced);

}  // namespace d1::engine::platform
