// The crash report's header and core_dump_info.txt (include/engine/platform/crash_report.h). Verified by
// tests/replay/verify_crash_report.py. The file path is a proposal (docs/source-tree.md).
#include "engine/platform/crash_report.h"

namespace d1::engine::platform {

D1_GAME_ABI void report_header_fill(ReportHeader* r, const Crash* crash) {
    report_header_with(r, crash, [](char(&insecure)[0x10]) {
        char info[0x100];  // (the console's SceNetCtlInfo)
        if (game_function<D1_GAME_ABI int32_t(int32_t, char*)>(0x012aaf90)(14, info) == 0 && info[0])  // sceNetCtlGetInfo: the IP address
            copy_text(insecure, info, sizeof insecure);
    });
}
D1_FAITHFUL(0009c3d0, report_header_fill);

D1_GAME_ABI void core_dump_info_write(void*, const Crash* crash, Progress* progress, void* files) {
    core_dump_info_with(crash, progress, files, [] {
        int64_t now[2];
        return game_function<D1_GAME_ABI int32_t(int64_t*)>(0x012aaca0)(now) == 0 ? now[0] : 0;  // sceKernelGettimeofday
    });
}
D1_FAITHFUL(000c0820, core_dump_info_write);

}  // namespace d1::engine::platform
