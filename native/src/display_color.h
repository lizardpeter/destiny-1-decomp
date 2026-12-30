#pragma once
// Whether Windows shows a display in HDR, and how bright it shows white there (display_color.cpp).
#include <cstdint>

namespace d1 {

// The nits of ordinary white on a display in HDR: Windows' "SDR content brightness". 0: the display isn't in HDR.
float display_hdr_white(uint64_t monitor /* HMONITOR */);

}  // namespace d1
