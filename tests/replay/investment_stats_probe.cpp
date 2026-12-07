// The probe for verify_investment_stats.py: exports the reconstruction (spasaha/investment/investment_stats.cpp)
// and stands in for everything 002661e0 calls: the equipment iterator (00269470 begin, 00269440 has item,
// 00269510 entry, 00269540 default definition, 00269300 next), the item resolver (002601c0), the definitions
// manager (0025a550, slot +0x410), the stat functions 00281930 / 0026fa00 and the total adjuster 00281d80. Every
// stand-in logs its arguments and answers from the case's seed.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "spasaha/investment/stats.h"

using namespace d1::spasaha;

namespace {
alignas(64) uint8_t g_mem[0x4000];
constexpr size_t kOverrides = 0x100, kExcluded = 0x200, kEquipment = 0x300, kMask = 0x400, kHeader = 0x500,
                 kItems = 0x600, kContext = 0x700, kDefs = 0x800, kInstances = 0x1000, kDefinitions = 0x2000;
uint64_t g_log[2048];
uint32_t g_log_n;
uint64_t g_seed;
int g_slot_count;
int8_t g_slots[16];
int g_pos;
uint64_t g_calls;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 2048) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem) return 0x1000000000ull + (a - uint64_t(g_mem));
    return p ? 0xdead0000ull : 0;  // a stack address: only whether it is null
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
int32_t pick_i32(uint64_t r) {
    switch (r % 8) {
    case 0: return 0;
    case 1: return int32_t(0x80000000u);
    case 2: return 0x7fffffff;
    case 3: return -1;
    default: return int32_t(r >> 8) % 2000 - 300;
    }
}

#define R D1_GAME_ABI
R void it_begin(EquipmentStatIterator* it, const uint64_t* equipment, const uint32_t* mask, uint32_t kind) {
    log({1, rel(equipment), rel(mask), kind & 0xff});
    std::memset(it, 0xcc, sizeof *it);
    g_pos = 0;
    it->items = equipment;
    it->mask = mask;
    it->kind = uint8_t(kind);
    it->valid = g_slot_count > 0;
    it->slot = g_slot_count > 0 ? g_slots[0] : -1;
    it->definition = uint16_t(mix(10, 0));
}
R void it_next(EquipmentStatIterator* it) {
    log({2, uint64_t(uint8_t(it->slot)), it->valid});
    ++g_pos;
    it->valid = g_pos < g_slot_count;
    it->slot = it->valid ? g_slots[g_pos] : int8_t(mix(11, g_pos));
    it->definition = uint16_t(mix(10, g_pos));
}
R bool it_has_item(EquipmentStatIterator* it) {
    log({3, uint64_t(uint8_t(it->slot))});
    return mix(12, g_pos) % 3 != 0;
}
R const void* it_entry(EquipmentStatIterator* it) {
    log({4, uint64_t(uint8_t(it->slot))});
    return g_mem + kEquipment + (g_pos & 15) * 8;
}
R uint64_t it_definition(EquipmentStatIterator* it) {
    log({5, uint64_t(uint8_t(it->slot))});
    return it->definition | (mix(13, g_pos) & 0xffff0000ull);  // upper bits: the caller must pass EAX on unchanged
}
R const uint8_t* resolve(void* items, const void* entry) {
    log({6, rel(items), rel(entry)});
    const uint64_t r = mix(14, rel(entry), ++g_calls);
    return r % 6 == 0 ? nullptr : g_mem + kInstances + (r >> 8) % 16 * 0x40;
}
R const void* item_definition(void* self, uint64_t index) {
    log({7, rel(self), index});
    const uint64_t r = mix(15, index, ++g_calls);
    return r % 7 == 0 ? nullptr : g_mem + kDefinitions + (r >> 8) % 16 * 0x40;
}
R void* defs_manager() {
    log({8});
    return g_mem + kDefs;
}
R int32_t stat_factor(const void* definition, uint64_t stat, void* context) {
    log({9, rel(definition), stat, rel(context)});
    return pick_i32(mix(16, rel(definition), ++g_calls));
}
R int32_t stat_value(const void* definition, const uint8_t* item, uint64_t stat, uint64_t flag, const void* tail) {
    log({10, rel(definition), rel(item), stat, flag, rel(tail)});
    return pick_i32(mix(17, rel(definition), ++g_calls));
}
R void total_adjust(void* context, uint64_t stat, uint64_t total, int32_t* out, const void* tail) {
    log({11, rel(context), stat, total, rel(out), *out == int32_t(total), rel(tail)});
    const uint64_t r = mix(18, total);
    if (r % 3 == 0) *out = int32_t(uint32_t(*out) * 3 + uint32_t(r >> 40));
}
#undef R

const void* g_defs_vtable[0x100];
}  // namespace

extern "C" {
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_log() { return uint64_t(g_log); }
uint64_t probe_function() { return uint64_t(&equipment_stat_total); }
// Hooks: 0 begin, 1 next, 2 has item, 3 entry, 4 default definition, 5 resolve, 6 definitions manager,
// 7 stat factor, 8 stat value, 9 total adjust.
uint64_t probe_hook(int i) {
    switch (i) {
    case 0: return uint64_t(&it_begin);
    case 1: return uint64_t(&it_next);
    case 2: return uint64_t(&it_has_item);
    case 3: return uint64_t(&it_entry);
    case 4: return uint64_t(&it_definition);
    case 5: return uint64_t(&resolve);
    case 6: return uint64_t(&defs_manager);
    case 7: return uint64_t(&stat_factor);
    case 8: return uint64_t(&stat_value);
    case 9: return uint64_t(&total_adjust);
    }
    return 0;
}
// Builds the case for `seed` and runs fn. Returns the result; the log length in *n.
uint32_t probe_run(uint64_t fn, uint64_t seed, uint32_t* n) {
    g_seed = seed;
    g_log_n = 0;
    g_calls = 0;
    std::memset(g_mem, 0, sizeof g_mem);
    for (size_t i = 0; i < sizeof g_mem; i += 8) {
        const uint64_t r = mix(1, i);
        std::memcpy(g_mem + i, &r, 8);
    }
    *reinterpret_cast<const void**>(g_mem + kDefs) = g_defs_vtable;
    g_defs_vtable[kDefinitionsItem / 8] = reinterpret_cast<const void*>(&item_definition);
    const uint64_t r = mix(2);
    const uint8_t stat = r % 5 == 0 ? uint8_t(r >> 8) : uint8_t(r >> 8) % 6;
    g_slot_count = int(mix(3) % 4 == 0 ? 0 : mix(3) % 13);
    for (int i = 0; i < 16; ++i) g_slots[i] = int8_t(mix(4, i) % 4 == 0 ? int8_t(mix(4, i) >> 8) : int8_t(mix(4, i) >> 8) % 12);
    auto* overrides = reinterpret_cast<StatOverrides*>(g_mem + kOverrides);
    overrides->active = mix(5) % 2 ? 0 : uint8_t(mix(5) >> 8) | 1;
    for (int i = 0; i < 7; ++i) {
        const uint64_t e = mix(6, i);
        overrides->entries[i].stat = e % 5 == 0 ? stat : uint8_t(e >> 8) % 8;
        overrides->entries[i].value = pick_i32(e >> 16);
    }
    auto* excluded = reinterpret_cast<ExcludedSlots*>(g_mem + kExcluded);
    const uint64_t x = mix(7);
    excluded->count = x % 5 == 0 ? -int32_t(x >> 8 & 3) : int32_t(x >> 8) % 5;
    for (int i = 0; i < 8; ++i) excluded->slots[i] = int8_t(mix(8, i) % 3 == 0 ? g_slots[mix(8, i) >> 8 & 15] : int8_t(mix(8, i) >> 16) % 12);
    const uint8_t flag = uint8_t(mix(9));
    const auto* ov = mix(5, 1) % 4 == 0 ? nullptr : overrides;
    *n = 0;
    const int32_t result = reinterpret_cast<decltype(&equipment_stat_total)>(fn)(
        g_mem + kContext, g_mem + kHeader, reinterpret_cast<const uint64_t*>(g_mem + kEquipment),
        reinterpret_cast<const uint32_t*>(g_mem + kMask), g_mem + kItems, flag, stat, ov, excluded);
    *n = g_log_n;
    return uint32_t(result);
}
}
