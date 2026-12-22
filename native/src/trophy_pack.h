// The game's trophy pack (sce_sys/trophy/trophy00.trp): an archive of icons and encrypted texts. The icon of a trophy.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <vector>

#include "picture.h"

namespace d1 {
inline std::optional<Picture> trophy_icon(const std::vector<uint8_t>& pack, int trophy) {
    const size_t n = pack.size();
    if (n < 0x60 || png::big(pack.data()) != 0xdca24d00) return {};
    const uint32_t files = png::big(&pack[16]), entry = png::big(&pack[20]), first = png::big(&pack[4]) >= 3 ? 0x60 : 0x40;
    if (entry < 0x40 || files > (n - first) / entry) return {};
    char name[32];
    std::snprintf(name, sizeof name, "TROP%03d.PNG", trophy);
    for (uint32_t i = 0; i < files; ++i) {
        const uint8_t* const e = &pack[first + size_t(i) * entry];
        if (std::strncmp(reinterpret_cast<const char*>(e), name, sizeof name) != 0) continue;
        if (png::big(e + 32) || png::big(e + 40)) return {};
        const size_t at = png::big(e + 36), size = png::big(e + 44);
        if (at > n || size > n - at) return {};
        return png::read(pack.data() + at, size);
    }
    return {};
}
}  // namespace d1
