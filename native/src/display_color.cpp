// A display's colour mode, from Windows' display configuration (display_color.h).
#include "display_color.h"

#ifndef _WIN32
namespace d1 {
float display_hdr_white(uint64_t) { return 0; }
}  // namespace d1
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cwchar>
#include <vector>

namespace d1 {
namespace {
template <class T>
bool ask(T& info, DISPLAYCONFIG_DEVICE_INFO_TYPE type, LUID adapter, UINT32 id) {
    info = {};
    info.header.type = type, info.header.size = sizeof info, info.header.adapterId = adapter, info.header.id = id;
    return DisplayConfigGetDeviceInfo(&info.header) == ERROR_SUCCESS;
}

bool in_hdr(const DISPLAYCONFIG_PATH_TARGET_INFO& t) {
    // (Windows 11 24H2 tells HDR from the wide-gamut mode of an ordinary display; before it there was no such mode)
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 now;
    if (ask(now, DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2, t.adapterId, t.id))
        return now.activeColorMode == DISPLAYCONFIG_ADVANCED_COLOR_MODE_HDR;
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO before;
    return ask(before, DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, t.adapterId, t.id) && before.advancedColorEnabled && !before.wideColorEnforced;
}
}  // namespace

float display_hdr_white(uint64_t monitor) {
    MONITORINFOEXW screen{};
    screen.cbSize = sizeof screen;
    if (!GetMonitorInfoW(reinterpret_cast<HMONITOR>(uintptr_t(monitor)), &screen)) return 0;
    UINT32 paths = 0, modes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes) != ERROR_SUCCESS) return 0;
    std::vector<DISPLAYCONFIG_PATH_INFO> path(paths);
    std::vector<DISPLAYCONFIG_MODE_INFO> mode(modes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, path.data(), &modes, mode.data(), nullptr) != ERROR_SUCCESS) return 0;
    path.resize(paths);
    for (const auto& p : path) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name;
        if (!ask(name, DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, p.sourceInfo.adapterId, p.sourceInfo.id) ||
            std::wcscmp(name.viewGdiDeviceName, screen.szDevice) != 0 || !in_hdr(p.targetInfo))
            continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL white;
        const bool known = ask(white, DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, p.targetInfo.adapterId, p.targetInfo.id) && white.SDRWhiteLevel;
        return known ? float(white.SDRWhiteLevel) * 80 / 1000 : 200;
    }
    return 0;
}

}  // namespace d1
#endif
