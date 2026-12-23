// P0072: the engine's memory checks on the PC's own memory. The console kernel's virtual and protection
// queries are gone: whether a range can be read is the host's answer (every byte committed and readable), and
// the report's mapped figures are the host's (the process's readable or writable memory; the game-shipped
// modules loaded beside the executable in place of the console's "prx" mappings). The executable's segment
// sizes, the CRC lanes and the hash are the engine's as before.
#include "engine/memory/memory_check.h"

#include <cstring>

#include "host_memory.h"

namespace d1::engine {
namespace {
// (the console walks the range from its first byte even when it is empty)
bool readable(const uint8_t* p, int64_t bytes) { return native_readable(p, bytes > 0 ? uint64_t(bytes) : 0); }
}  // namespace

D1_GAME_ABI void memory_report_refresh_enhanced() {
    MemoryReport& r = image_global<MemoryReport>(kMemoryReport);
    r.prx_bytes = int64_t(native_module_bytes());
    r.remaining = int64_t(0x120000000) - int64_t(native_committed_bytes());
    const auto word = [](uint64_t va) { return image_global<int64_t>(va); };
    r.segment[0] = word(0x01a1f120) - word(0x01a1f128);
    r.segment[1] = word(0x01a1f130) - word(0x01a1f138);
    r.segment[2] = word(0x01a1f140) - word(0x01a1f148);
    r.segment[3] = word(0x01a1f150) - word(0x01a1f158);
    r.total = r.segment[1] + r.segment[0] + r.segment[2] + r.segment[3] + r.prx_bytes;
}
D1_ENHANCED(00058490, memory_report_refresh_enhanced);

D1_GAME_ABI int32_t crc32_lanes_update_checked_enhanced(Crc32Lanes* c, const uint8_t* p, int64_t bytes) {
    if (!readable(p, bytes)) return 0x13;
    const uint8_t* const end = p + bytes;
    const uint32_t* table = &image_global<const uint32_t>(0x0265b090);
    uint32_t crc = c->crc[0];
    int32_t lane = 0;
    if (c->lanes == 1) {
        if (bytes > 0)
            for (; p < end; ++p) crc = crc >> 8 ^ table[uint8_t(crc) ^ *p];
        c->crc[0] = crc;
        return 0;
    }
    if (bytes > 0) {
        const uint8_t* turn = p + c->stride;
        for (; p < end; ++p) {
            if (p == turn) {
                c->crc[lane] = crc;
                turn = p + c->stride;
                lane = (lane + 1) % c->lanes;
                crc = c->crc[lane];
            }
            crc = crc >> 8 ^ table[uint8_t(crc) ^ *p];
        }
    }
    c->crc[lane] = crc;
    return 0;
}
D1_ENHANCED(002aec30, crc32_lanes_update_checked_enhanced);

D1_GAME_ABI int32_t hash_update_checked_enhanced(void* context, const uint8_t* p, int64_t bytes) {
    if (!readable(p, bytes)) return 0x14;
    const bool ok = game_function<D1_GAME_ABI bool(void*, const uint8_t*, int64_t)>(0x0006d960)(context, p, bytes);
    return ok ? 0 : 0x17;
}
D1_ENHANCED(002aed70, hash_update_checked_enhanced);

// P0119: the executable is the only module, and its code is where the port loads it.
D1_GAME_ABI int32_t module_code_range_enhanced(const char* name, const char*, uint64_t* start, uint64_t* bytes) {
    const bool found = !*name || std::strcmp(name, "eboot.bin") == 0;
    *start = found ? kImageBase : 0, *bytes = found ? kCodeBytes : 0;
    return found ? 0 : 0xa;
}
D1_ENHANCED(002aee30, module_code_range_enhanced);

}  // namespace d1::engine
