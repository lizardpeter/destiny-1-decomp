// The engine's look at its own memory for the sign-on report (include/engine/memory/memory_check.h), as the
// console build does it: the console kernel's virtual and protection queries, walked range by range.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/memory/memory_check.h"

namespace d1::engine {
namespace {
// sceKernelVirtualQuery's 0x48 bytes
struct VirtualQueryInfo {
    uint64_t start, end, offset;
    int32_t prot, memory_type;
    uint8_t kind;  // bit 0 flexible memory, bit 1 direct memory, bit 2 stack, ...
    char name[32];
    uint8_t rest[7];
};
static_assert(sizeof(VirtualQueryInfo) == 0x48 && offsetof(VirtualQueryInfo, name) == 0x21);

int32_t virtual_query(uint64_t addr, int flags, VirtualQueryInfo* info) {
    return game_function<D1_GAME_ABI int32_t(uint64_t, int, VirtualQueryInfo*, uint64_t)>(0x012aab60)(addr, flags, info, 0x48);
}
int32_t query_protection(const uint8_t* addr, void** start, const uint8_t** end, uint8_t* prot) {
    return game_function<D1_GAME_ABI int32_t(const uint8_t*, void**, const uint8_t**, uint8_t*)>(0x012ab790)(addr, start, end, prot);
}
// strnlen (00065290) and strncasecmp (00064f00), the engine's own
int32_t length_within(const char* s, int32_t n) { return game_function<D1_GAME_ABI int32_t(const char*, int32_t)>(0x00065290)(s, n); }
int32_t compare_folded(const char* a, const char* b, int64_t n) {
    return game_function<D1_GAME_ABI int32_t(const char*, const char*, int64_t)>(0x00064f00)(a, b, n);
}
// every part of [p, p + bytes) readable, walked range by range (the query's end is where the next range starts)
bool readable(const uint8_t* p, int64_t bytes) {
    const uint8_t* const end = p + bytes;
    const uint8_t* q = p;
    do {
        void* start;
        const uint8_t* next;
        uint8_t prot[4];
        if (query_protection(q, &start, &next, prot) != 0 || !(prot[0] & 1)) return false;
        q = next;
    } while (q < end);
    return true;
}
const uint32_t* crc_table() { return &image_global<const uint32_t>(0x0265b090); }
}  // namespace

D1_GAME_ABI void memory_report_refresh() {
    MemoryReport& r = image_global<MemoryReport>(kMemoryReport);
    r.remaining = 0, r.total = 0, r.prx_bytes = 0;
    r.segment[3] = 0, r.segment[2] = 0, r.segment[1] = 0, r.segment[0] = 0;
    int64_t mapped = 0;
    VirtualQueryInfo info;
    if (virtual_query(0, 1, &info) == 0) {
        do {
            if (info.kind & 3) {  // (flexible or direct memory)
                const int32_t n = length_within(info.name, 0x20);
                const int64_t size = int64_t(info.end - info.start);
                if (n > 3 && compare_folded(info.name + (n - 3), &image_global<const char>(0x0160f5c0), 3) == 0)
                    r.prx_bytes += size;
                mapped += size;
            }
        } while (virtual_query(info.end, 1, &info) == 0);
    }
    r.remaining = int64_t(0x120000000) - mapped;
    const auto word = [](uint64_t va) { return image_global<int64_t>(va); };
    r.segment[0] = word(0x01a1f120) - word(0x01a1f128);
    r.segment[1] = word(0x01a1f130) - word(0x01a1f138);
    r.segment[2] = word(0x01a1f140) - word(0x01a1f148);
    r.segment[3] = word(0x01a1f150) - word(0x01a1f158);
    r.total = r.segment[1] + r.segment[0] + r.segment[2] + r.segment[3] + r.total + r.prx_bytes;
}
D1_FAITHFUL(00058490, memory_report_refresh);

D1_GAME_ABI int32_t crc32_lanes_update_checked(Crc32Lanes* c, const uint8_t* p, int64_t bytes) {
    if (!readable(p, bytes)) return 0x13;
    const uint8_t* const end = p + bytes;
    const uint32_t* table = crc_table();
    if (c->lanes == 1) {
        uint32_t crc = c->crc[0];
        if (bytes > 0)
            for (; p < end; ++p) crc = crc >> 8 ^ table[uint8_t(crc) ^ *p];
        c->crc[0] = crc;
        return 0;
    }
    uint32_t crc = c->crc[0];
    int32_t lane = 0;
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
D1_FAITHFUL(002aec30, crc32_lanes_update_checked);

D1_GAME_ABI int32_t hash_update_checked(void* context, const uint8_t* p, int64_t bytes) {
    if (!readable(p, bytes)) return 0x14;
    const bool ok = game_function<D1_GAME_ABI bool(void*, const uint8_t*, int64_t)>(0x0006d960)(context, p, bytes);
    return ok ? 0 : 0x17;
}
D1_FAITHFUL(002aed70, hash_update_checked);

namespace {
// (the console's SceKernelModuleInfo)
struct ModuleInfo {
    uint64_t size;
    char name[256];
    struct { uint64_t start; uint32_t bytes; int32_t protection; } segments[4];  // +0x108
    uint32_t segment_count;                                                      // +0x148
    uint8_t fingerprint[20];
};
static_assert(sizeof(ModuleInfo) == 0x160 && offsetof(ModuleInfo, segments) == 0x108 && offsetof(ModuleInfo, segment_count) == 0x148);
}  // namespace
D1_GAME_ABI int32_t module_code_range(const char* name, const char*, uint64_t* start, uint64_t* bytes) {
    int32_t modules[0x100];
    uint64_t count;
    *start = 0, *bytes = 0;
    if (game_function<D1_GAME_ABI int32_t(int32_t*, uint64_t, uint64_t*)>(0x012aac10)(modules, 0x100, &count) != 0) return 0x15;  // sceKernelGetModuleList
    for (uint64_t i = 0; i < count; ++i) {
        ModuleInfo info{};
        info.size = sizeof info;
        if (game_function<D1_GAME_ABI int32_t(int32_t, ModuleInfo*)>(0x012aac20)(modules[i], &info) != 0) continue;  // sceKernelGetModuleInfo
        if (game_function<D1_GAME_ABI int32_t(const char*, const char*)>(0x012aa800)(info.name, name) != 0 &&        // strcmp
            game_function<D1_GAME_ABI uint64_t(const char*)>(0x000652b0)(name) != 0) continue;                      // strlen
        if (info.segment_count == 0) continue;
        *start = info.segments[0].start, *bytes = info.segments[0].bytes;
        return 0;
    }
    return 0xa;
}
D1_FAITHFUL(002aee30, module_code_range);

}  // namespace d1::engine
