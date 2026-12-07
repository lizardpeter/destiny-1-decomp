// The probe for verify_investment_loot.py: exports the reconstruction (spasaha/investment/investment_loot.cpp,
// engine/math/curve.cpp) and
// builds, from a seed, the world the count policies read: the tag table (*01a238a0), the type globals 0197e218 /
// 0197e220 / 0197e228, the investment globals (026527e0), the definitions manager (0025a550: +8 the root, whose
// +0x408 names the count policy table; +0x200 the table of references to it), count policies of every family with
// random weights, chance curves and rank rows, a roll state and a source item. Stand-ins for the type test
// (000e8020), the definitions manager and the record rank (00274e30) log their arguments (pointers relative to the
// probe's memory) and answer from the seed. Pure callees (01017850, 000915e0) are not stood in.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "spasaha/investment/loot.h"

using namespace d1::spasaha;

namespace {
alignas(64) uint8_t g_mem[0x10000];
constexpr size_t kPools = 0x0;           // 2 pools of 0x40
constexpr size_t kRoot = 0x100;          // +0x408 the policy table's handle
constexpr size_t kPolicyTable = 0x800;   // the tag: TagArray at +0x18, rows from +0x40
constexpr size_t kRefs = 0xc00;          // count (i32), offset; rows of 0x10 from +0x20
constexpr size_t kKinds = 0xe00;         // pool 1: 16 kind objects of 0x20
constexpr size_t kData = 0x2000;         // weights, curves, rank rows
constexpr size_t kState = 0x8000;        // LootRollState: seed + 16 accumulators
constexpr size_t kItem = 0x8100;         // a source item: record at +0x38
constexpr size_t kTypes = 0x8200;        // three type descriptors (+8 the type) and the types
constexpr size_t kTablePointer = 0x8300; // *01a238a0 points here; this points at kPools
constexpr size_t kGlobals = 0x8400;      // the investment globals object
uint64_t g_log[1 << 12];
uint32_t g_log_n;
uint64_t g_seed;
size_t g_bump;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < (1u << 12)) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem) return 0x1000000000ull + (a - uint64_t(g_mem));
    return p ? 0xdead0000ull : 0;
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
template <class T>
void put(size_t at, T v) { std::memcpy(g_mem + at, &v, sizeof v); }
// A tag array at `at` whose elements start at `data`.
void array_at(size_t at, int64_t count, size_t data) {
    put<int64_t>(at, count);
    put<int64_t>(at + 8, int64_t(data) - int64_t(at + 8) - 0x10);
}
size_t alloc(size_t n) {
    const size_t at = g_bump;
    g_bump += (n + 15) & ~size_t(15);
    return at;
}
float some_float(uint64_t r) {
    switch (r % 20) {
    case 0: return NAN;
    case 17: return INFINITY;
    case 18: return -INFINITY;
    case 1: return 0.0f;
    case 2: return -0.0f;
    case 3: return 1.0f;
    default: return float(int32_t(r >> 32) % 3000) / 1000.0f - 0.5f;
    }
}
int16_t some_weight(uint64_t r) {
    switch (r % 12) {
    case 0: return 0;
    case 1: return int16_t(-int16_t(r >> 16 & 0xff));
    case 2: return int16_t(0x4000 + (r >> 20 & 0x3fff));  // sums overflow
    default: return int16_t(r >> 24 & 0x3ff);
    }
}
void weights(size_t at, uint64_t key) {
    const uint64_t r = mix(10, key);
    const int64_t n = r % 9 == 0 ? 0 : r % 17 == 0 ? -1 : int64_t(1 + (r >> 8) % 6);
    const size_t data = alloc(4 * 8);
    for (int i = 0; i < 8; ++i) {
        put<int16_t>(data + 4 * i, int16_t(mix(11, key, i)));
        put<int16_t>(data + 4 * i + 2, some_weight(mix(12, key, i)));
    }
    array_at(at, n, data);
}
void curve(size_t at, uint64_t key) {
    const uint64_t r = mix(20, key);
    const int64_t n = r % 7 == 0 ? 0 : int64_t(1 + (r >> 8) % 5);
    const size_t data = alloc(8 * 6);
    float x = some_float(mix(21, key)) * 4.0f;
    for (int i = 0; i < 6; ++i) {
        const uint64_t q = mix(22, key, i);
        put<float>(data + 8 * i, x);
        put<float>(data + 8 * i + 4, q % 5 == 0 ? some_float(q >> 3) : float(q >> 40 & 0xff) / 160.0f - 0.2f);
        if (q % 29 == 0) put<float>(data + 8 * i, NAN);       // one point's x, the next ones go on
        if (q % 31 == 0) put<float>(data + 8 * i, i == 0 ? -INFINITY : INFINITY);
        x = q % 11 == 0 ? x - 0.5f : q % 13 == 0 ? x : x + float(1 + (q >> 8) % 40) / 10.0f;  // unsorted, repeats
    }
    array_at(at, n, data);
}
void rank_rows(size_t at, uint64_t key) {
    const uint64_t r = mix(30, key);
    const int64_t n = r % 8 == 0 ? 0 : int64_t(1 + (r >> 8) % 4);
    const size_t data = alloc(0x18 * 5);
    int32_t m = int32_t(mix(31, key) % 5) - 2;
    for (int i = 0; i < 5; ++i) {
        put<int32_t>(data + 0x18 * i, m);
        weights(data + 0x18 * i + 8, key * 8 + i + 1000);
        m += int32_t(mix(32, key, i) % 6) - 1;
    }
    array_at(at, n, data);
}

const void* g_globals_vtable[4];
const void* g_defs_vtable[0x50];
uint8_t g_defs_object[16];

#define R D1_GAME_ABI
R bool ready(void* self) { log({1, rel(self)}); return mix(40) % 9 != 0; }
R bool is_a(const uint8_t* object, const uint8_t* type) {
    log({2, rel(object), rel(type)});
    const int family = int((type - (g_mem + kTypes + 0x80)) / 0x10);
    const uint64_t r = mix(41, rel(object), family);
    if (r % 23 == 0 && family != 2) return true;  // a by-rank answer needs rank rows at +8
    return object[0] == family;
}
R void* defs_manager() { log({3}); return g_defs_object; }
R const uint8_t* defs_root(void* self) { log({4, uint64_t(self == g_defs_object)}); return g_mem + kRoot; }
R const uint8_t* defs_refs(void* self) {
    log({5, uint64_t(self == g_defs_object)});
    return mix(42) % 15 == 0 ? nullptr : g_mem + kRefs;
}
R int32_t record_rank(const ProgressionRecord* record) {
    log({6, rel(record)});
    return int32_t(mix(43) % 12) - 3;
}
#undef R

void build(uint64_t seed) {
    g_seed = seed;
    g_log_n = 0;
    g_bump = kData;
    for (size_t i = 0; i < sizeof g_mem; i += 8) put<uint64_t>(i, mix(1, i));
    // Tag table: pool 0 holds the policy table tag (element 0, at kPolicyTable); pool 1
    // the kind objects (stride 0x20). Masks are 0 or -1 with a header that undoes the element's offset.
    put<uint64_t>(kTablePointer, uint64_t(g_mem + kPools));
    put<uint64_t>(kPools + 0x10, uint64_t(g_mem + kPolicyTable));
    put<uint32_t>(kPools + 0x30, 0x400);
    put<int32_t>(kPools + 0x34, 0);
    put<uint64_t>(kPolicyTable + 8, 0);
    put<uint64_t>(kPools + 0x40 + 0x10, uint64_t(g_mem + kKinds));
    put<uint32_t>(kPools + 0x40 + 0x30, 0x20);
    const bool masked = mix(2) % 3 == 0;
    put<int32_t>(kPools + 0x40 + 0x34, masked ? -1 : 0);
    for (int e = 0; e < 16; ++e) {
        g_mem[kKinds + 0x20 * e] = uint8_t(mix(3, e) % 4);  // family 0..2, 3 none
        put<uint64_t>(kKinds + 0x20 * e + 8, 0);            // header: with mask -1, 0 leaves the address
    }
    // The policy table: n rows of LootCountPolicy (0..12; sometimes none).
    const int n = mix(4) % 10 == 0 ? 0 : int(1 + mix(4) % 12);
    put<int32_t>(kRoot + kRootCountPolicies, 0);  // handle: pool 0, element 0
    array_at(kPolicyTable + 0x18, mix(6) % 13 == 0 ? -int64_t(n) : n, kPolicyTable + 0x40);
    for (int i = 0; i < 13; ++i) {  // row 12 lies past the table's count
        const size_t row = kPolicyTable + 0x40 + 0x28 * i;
        const uint64_t r = mix(7, i);
        const int e = int(r % 16);
        put<int32_t>(row + 4, r % 19 == 0 ? -1 : int32_t((1 << 13) | e));
        if (g_mem[kKinds + 0x20 * e] == 2) rank_rows(row + 8, i); else weights(row + 8, i);
        curve(row + 0x18, i);
    }
    // References: 0..12 rows, each to a policy row, to a row past the table, or 0.
    const int refs = int(mix(8) % 13);
    put<int32_t>(kRefs, mix(9) % 17 == 0 ? -1 : refs);
    put<int32_t>(kRefs + 4, int32_t(mix(9)));
    put<int64_t>(kRefs + 8, 0x20 - 8 - 0x10);
    for (int i = 0; i < 18; ++i) {
        const size_t field = kRefs + 0x20 + 0x10 * i + 8;
        const uint64_t r = mix(13, i);
        const size_t target = kPolicyTable + 0x40 + 0x28 * (r % 13);  // 12: past the table
        put<int64_t>(field, r % 11 == 0 ? 0 : int64_t(target) - int64_t(field));
    }
    // Roll state, source item, types, globals.
    put<uint32_t>(kState, uint32_t(mix(14)));
    for (int i = 0; i < 16; ++i) put<float>(kState + 4 + 4 * i, some_float(mix(15, i)) * (mix(16, i) % 2 ? 1 : 8));
    put<int16_t>(kItem + 0x38 + 0xc, mix(17) % 4 == 0 ? -1 : int16_t(mix(17) >> 8));
    for (int f = 0; f < 3; ++f) put<uint64_t>(kTypes + 0x10 * f + 8, uint64_t(g_mem + kTypes + 0x80 + 0x10 * f));
    using d1::image_global;
    image_global<const uint8_t*>(0x01a238a0) = g_mem + kTablePointer;
    image_global<const uint8_t*>(kCountPolicyAccumulated) = g_mem + kTypes;
    image_global<const uint8_t*>(kCountPolicyWeighted) = g_mem + kTypes + 0x10;
    image_global<const uint8_t*>(kCountPolicyByRank) = g_mem + kTypes + 0x20;
    *reinterpret_cast<const void**>(g_mem + kGlobals) = g_globals_vtable;
    g_globals_vtable[0] = reinterpret_cast<const void*>(&ready);
    image_global<const uint8_t*>(kInvestmentGlobals) = mix(18) % 10 == 0 ? nullptr : g_mem + kGlobals;
    *reinterpret_cast<const void**>(g_defs_object) = g_defs_vtable;
    g_defs_vtable[kDefinitionsRoot / 8] = reinterpret_cast<const void*>(&defs_root);
    g_defs_vtable[kDefinitionsCountPolicies / 8] = reinterpret_cast<const void*>(&defs_refs);
}
const LootCountPolicy* some_policy(uint64_t r, bool inside = false) {
    if (inside && r % 7 == 0) return reinterpret_cast<const LootCountPolicy*>(g_mem + kPolicyTable + 0x44);  // inside a row
    return reinterpret_cast<const LootCountPolicy*>(g_mem + kPolicyTable + 0x40 + 0x28 * (r % 13));
}
// A row whose kind is the by-rank family (its +8 holds rank rows), or null.
const LootCountPolicy* by_rank_policy(uint64_t r) {
    for (int k = 0; k < 13; ++k) {
        const int i = int((r + k) % 13);
        const int32_t kind = *reinterpret_cast<const int32_t*>(g_mem + kPolicyTable + 0x40 + 0x28 * i + 4);
        if (kind != -1 && g_mem[kKinds + 0x20 * (kind & 0x1fff)] == 2)
            return reinterpret_cast<const LootCountPolicy*>(g_mem + kPolicyTable + 0x40 + 0x28 * i);
    }
    return nullptr;
}
// A count policy index: in range, past the references, or any i16 (not with a count of -1, which the original
// reads unsigned and so accepts every index: the rows past the 18 built are not memory).
int16_t some_index(uint64_t r) {
    if (r % 9 == 0 && *reinterpret_cast<const int32_t*>(g_mem + kRefs) != -1) return int16_t(r >> 8);
    return int16_t(r % 18);
}
uint32_t bits(float f) { uint32_t b; std::memcpy(&b, &f, 4); return b; }
}  // namespace

extern "C" {
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_log() { return uint64_t(g_log); }
uint64_t probe_hook(int i) {
    switch (i) {
    case 0: return uint64_t(&is_a);
    case 1: return uint64_t(&defs_manager);
    case 2: return uint64_t(&record_rank);
    }
    return 0;
}
uint64_t probe_function(int which) {
    switch (which) {
    case 0: return uint64_t(&d1::lerp);
    case 1: return uint64_t(&d1::curve_evaluate);
    case 2: return uint64_t(&investment_definitions_ready);
    case 3: return uint64_t(&item_record_rank);
    case 4: return uint64_t(&loot_count_policy_slot);
    case 5: return uint64_t(&loot_count_accumulated);
    case 6: return uint64_t(&loot_count_by_rank);
    case 7: return uint64_t(&loot_count);
    case 8: return uint64_t(&loot_count_reset);
    }
    return 0;
}
// Builds the case for `seed`, runs function `which` at fn, logs its result; returns the log length.
uint32_t probe_run(int which, uint64_t fn, uint64_t seed) {
    build(seed);
    auto* state = reinterpret_cast<LootRollState*>(g_mem + kState);
    const uint8_t* item = g_mem + kItem;
    const uint64_t r = mix(50);
    const float scale = mix(51) % 6 == 0 ? some_float(mix(52)) : float(mix(52) % 400) / 100.0f;
    switch (which) {
    case 0: {
        const float a = some_float(mix(53)), b = some_float(mix(54)) * 7, t = some_float(mix(55));
        log({99, bits(reinterpret_cast<decltype(&d1::lerp)>(fn)(a, b, t))});
        break;
    }
    case 1: {
        const auto* c = &some_policy(r)->chance;
        const float x = mix(56) % 5 == 0 ? some_float(mix(57)) : float(int32_t(mix(57) % 2400) - 200) / 100.0f;
        log({99, bits(reinterpret_cast<decltype(&d1::curve_evaluate)>(fn)(c, x))});
        break;
    }
    case 2: log({99, reinterpret_cast<decltype(&investment_definitions_ready)>(fn)()}); break;
    case 3:
        log({99, uint32_t(reinterpret_cast<decltype(&item_record_rank)>(fn)(
                     reinterpret_cast<const ProgressionRecord*>(item + 0x38)))});
        break;
    case 4: log({99, uint8_t(reinterpret_cast<decltype(&loot_count_policy_slot)>(fn)(some_policy(r, true)))}); break;
    case 5: {
        // A quarter of the cases put the chance exactly at the coming draw's roll, just under it, or at 0 with a
        // draw of 0 (the gate's edges: the roll is draw / 65535).
        auto* policy = const_cast<LootCountPolicy*>(some_policy(r));
        if (mix(60) % 4 == 0) {
            const uint64_t kind = mix(61) % 3;
            if (kind == 2) {
                uint32_t inverse = kLootRandomMultiplier;  // Newton: the multiplier's inverse mod 2^32
                for (int i = 0; i < 5; ++i) inverse *= 2 - kLootRandomMultiplier * inverse;
                state->seed = (uint32_t(mix(62) & 0xffff) - kLootRandomIncrement) * inverse;
            }
            const uint32_t draw = (state->seed * kLootRandomMultiplier + kLootRandomIncrement) >> 16;
            const float roll = float(int32_t(draw)) * 1.5259021893143654e-05f + 0.0f;
            const size_t data = alloc(8);
            put<float>(data, 0.0f);
            put<float>(data + 4, kind == 0 ? roll : kind == 1 ? std::nextafter(roll, -INFINITY) : 0.0f);
            array_at(size_t(reinterpret_cast<uint8_t*>(&policy->chance) - g_mem), 1, data);
        }
        log({99, uint32_t(reinterpret_cast<decltype(&loot_count_accumulated)>(fn)(
                     reinterpret_cast<void*>(mix(58)), policy, &state->accumulated[r % 16], &state->seed, scale))});
        break;
    }
    case 6:
        if (by_rank_policy(r) == nullptr) { log({98}); break; }
        log({99, uint32_t(reinterpret_cast<decltype(&loot_count_by_rank)>(fn)(reinterpret_cast<void*>(mix(58)),
                                                                              by_rank_policy(r), item, &state->seed))});
        break;
    case 7:
        log({99, uint32_t(reinterpret_cast<decltype(&loot_count)>(fn)(
                     g_mem + kGlobals, state, some_index(r),
                     mix(59) % 4 == 0 ? nullptr : item, scale))});
        break;
    case 8:
        reinterpret_cast<decltype(&loot_count_reset)>(fn)(g_mem + kGlobals, state,
                                                          some_index(r));
        log({99});
        break;
    }
    return g_log_n;
}
}
