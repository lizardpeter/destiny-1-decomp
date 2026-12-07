// The probe for verify_investment_progression.py: exports the reconstruction
// (spasaha/investment/investment_progression.cpp) and stands in for what its functions call: the definitions
// manager (0025a550) and its progression slots, an investment context (account, character, items, profile)
// and the equipped-item iterator (002693a0 / 00269300). Every stand-in logs its calls (pointers relative to the
// probe's memory) and answers from data that depends only on the case's seed.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "spasaha/investment/progression.h"

using namespace d1::spasaha;

namespace {
uint64_t g_log[4096];
uint32_t g_log_n;
uint64_t g_seed;
alignas(64) uint8_t g_mem[0x20000];
// Layout of g_mem.
constexpr size_t kAccount = 0x0000;      // account object: progressions at +0x304c (up to 64 slots)
constexpr size_t kCharacter = 0x4000;    // character object: equipment +0x2b80, progressions +0x3660
constexpr size_t kProfile = 0x8000;      // profile object (+0x4804 mask)
constexpr size_t kItems = 0xd000;        // 16 items of 0x100
constexpr size_t kDefs = 0xe000;         // 64 progression definitions of 0x40
constexpr size_t kObjects = 0xf000;      // vtables and objects
constexpr size_t kMemSize = sizeof g_mem;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 4096) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + kMemSize) return 0x1000000000ull + (a - uint64_t(g_mem));
    return 0xdead0000ull | (a & 0xffff);
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// The case's equipped items: ids, and which id each item answers to.
int g_equipped;            // number of equipped entries the iterator visits
uint64_t g_ids[16];

#define R D1_GAME_ABI
bool g_policy_mode;  // the policy tests: slot +0x470 answers with the definition at kSteps
R void* defs_manager() { log({1}); return g_mem + kObjects; }
R const void* defs_progression(void* self, uint32_t index) {
    log({2, rel(self), index});
    return g_policy_mode ? g_mem + 0x10000 : g_mem + kDefs + (index % 64) * 0x40;
}
R void* ctx_account(void* self) { log({3, rel(self)}); return g_mem + kAccount; }
R void* ctx_character(void* self) { log({4, rel(self)}); return g_mem + kCharacter; }
R void* ctx_item(void* self, uint64_t id) {
    log({5, rel(self), id});
    for (int i = 0; i < 16; ++i)
        if (g_ids[i] == id) return mix(9, i) % 6 ? g_mem + kItems + i * 0x100 : nullptr;
    return nullptr;
}
R void* ctx_profile(void* self) { log({6, rel(self)}); return g_mem + kProfile; }
// (the iterator is on the caller's stack: its address is not logged)
R uint64_t it_current(EquipmentIterator* it) { log({7, uint64_t(it->slot)}); return g_ids[it->slot & 15]; }
const void* g_it_vtable[1] = {reinterpret_cast<const void*>(&it_current)};
R void it_begin(EquipmentIterator* it, void* items, void* mask) {
    log({8, rel(items), rel(mask)});
    std::memset(it, 0xcc, sizeof *it);
    it->vtable = g_it_vtable;
    it->slot = 0;
    it->valid = g_equipped > 0;
}
R void it_next(EquipmentIterator* it) {
    log({9, uint64_t(it->slot)});
    ++it->slot;
    it->valid = it->slot < g_equipped;
}

// progression_apply_to_record's callees. The step table is at kSteps (definition row, then steps from +0x40).
constexpr size_t kSteps = 0x10000;
constexpr size_t kApply = 0x18000;  // target +0, record +0x40, context state +0x80
uint64_t g_table_ret;
bool g_no_definition;
int32_t g_rank_cap;
float g_multiplier;
int32_t g_cap_a, g_cap_b;
R uint64_t defs_table(void* self) { log({10, rel(self)}); return g_table_ret; }
R const void* defs_steps(void* self, uint32_t index) {
    log({11, rel(self), index});
    return g_no_definition ? nullptr : g_mem + kSteps;
}
uint32_t g_state_calls;
R uint8_t* ctx_state(void* self) { ++g_state_calls; log({12, rel(self)}); return g_mem + kApply + 0x80; }
R int32_t rank_cap(void* ctx, const void* target, const void* record) {
    log({13, rel(ctx), rel(target), rel(record)});
    return g_rank_cap;
}
R void policy_terms(void* ctx, const void* target, uint32_t index, int32_t rank, int32_t bound, float* m, int32_t* a,
                    int32_t* b) {
    log({14, rel(ctx), rel(target), index, uint32_t(rank), uint32_t(bound)});
    *m = g_multiplier;
    *a = g_cap_a;
    *b = g_cap_b;
}
uint32_t g_reached;
R void rank_reached(void* ctx, void* cause, uint32_t progression, int32_t rank) {
    ++g_reached;
    log({15, rel(ctx), uint64_t(cause), progression, uint32_t(rank)});
}
// The unlock expressions of the policies: present and true or false by the expression's address.
R bool expr_present(const void* expr) {
    log({16, rel(expr)});
    return mix(60, rel(expr)) % 4 != 0;
}
R uint8_t expr_evaluate(void* ctx, const void* expr) {
    log({17, rel(ctx), rel(expr)});
    const uint64_t r = mix(61, rel(expr));
    return r % 16 == 0 ? uint8_t(r >> 8) : uint8_t(r & 1);  // bytes other than 0 and 1 too: passed on raw
}
#undef R

const void* g_defs_vtable[0x100];
const void* g_ctx_vtable[0x20];
}  // namespace

extern "C" {
uint64_t probe_walk_steps() { return uint64_t(&progression_walk_steps); }
uint64_t probe_find_record() { return uint64_t(&progression_find_record); }
uint32_t probe_reached() { return g_reached; }
uint32_t probe_state_calls() { return g_state_calls; }
uint64_t probe_policy_applies() { return uint64_t(&progression_policy_applies); }
uint64_t probe_rank_cap() { return uint64_t(&progression_rank_cap); }
uint64_t probe_policy_terms() { return uint64_t(&progression_policy_terms); }
uint64_t probe_combine(int which) { return which ? uint64_t(&policy_combine_and) : uint64_t(&policy_combine_or); }
uint64_t probe_apply() { return uint64_t(&progression_apply_to_record); }
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return kMemSize; }
uint64_t probe_context() { return uint64_t(g_mem + kObjects + 0x100); }
// Hooks, by number: 0 definitions manager, 1 context profile, 2 iterator begin, 3 iterator next,
// 4 rank cap (00274c10), 5 policy terms (00275220), 6 rank reached (0026a4a0), 7 expression present (0028eba0),
// 8 expression evaluate (0028e530).
uint64_t probe_hook(int i) {
    switch (i) {
    case 4: return uint64_t(&rank_cap);
    case 5: return uint64_t(&policy_terms);
    case 6: return uint64_t(&rank_reached);
    case 7: return uint64_t(&expr_present);
    case 8: return uint64_t(&expr_evaluate);
    case 0: return uint64_t(&defs_manager);
    case 1: return uint64_t(&ctx_profile);
    case 2: return uint64_t(&it_begin);
    case 3: return uint64_t(&it_next);
    }
    return 0;
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
// A case: random account slots, character records, definitions (scope, slot), items and equipment.
void probe_case(uint64_t seed) {
    g_seed = seed;
    g_log_n = 0;
    for (size_t i = 0; i < kObjects; i += 8) {
        const uint64_t v = mix(100, i);
        std::memcpy(g_mem + i, &v, 8);
    }
    // Definitions: scope mostly 0-2, sometimes another value; account slot within the account's 64.
    for (int d = 0; d < 64; ++d) {
        uint8_t* def = g_mem + kDefs + d * 0x40;
        const uint64_t r = mix(11, d);
        def[4] = uint8_t(r % 8 < 6 ? r % 3 : (r >> 8) & 0xff);
        const int16_t slot = int16_t((r >> 16) % 64);
        std::memcpy(def + 0x30, &slot, 2);
    }
    // Character records: a count (sometimes 0 or negative) and indices drawn from a small range.
    uint8_t* ch = g_mem + kCharacter;
    const uint64_t rc = mix(12);
    const int32_t count = rc % 10 == 0 ? -int32_t(rc >> 40 & 3) : int32_t((rc >> 8) % 128);
    std::memcpy(ch + 0x3660, &count, 4);
    for (int i = 0; i < 127; ++i) {
        const int16_t idx = int16_t(mix(13, i) % 70) - 3;
        std::memcpy(ch + 0x3664 + i * 16 + 0xc, &idx, 2);
    }
    // Items: their own progression index at +0x44, ids.
    for (int i = 0; i < 16; ++i) {
        const int16_t idx = int16_t(mix(14, i) % 70) - 3;
        std::memcpy(g_mem + kItems + i * 0x100 + 0x44, &idx, 2);
        g_ids[i] = mix(15, i) % 4 ? mix(16, i) : mix(16, i - 1);
    }
    g_equipped = int(mix(17) % 18);
    // Vtables.
    for (auto& v : g_defs_vtable) v = nullptr;
    g_defs_vtable[0x470 / 8] = reinterpret_cast<const void*>(&defs_progression);
    g_defs_vtable[0x1b8 / 8] = reinterpret_cast<const void*>(&defs_table);
    g_defs_vtable[0x478 / 8] = reinterpret_cast<const void*>(&defs_steps);
    void** defs_obj = reinterpret_cast<void**>(g_mem + kObjects);
    defs_obj[0] = g_defs_vtable;
    for (auto& v : g_ctx_vtable) v = nullptr;
    g_ctx_vtable[0x08 / 8] = reinterpret_cast<const void*>(&ctx_account);
    g_ctx_vtable[0x10 / 8] = reinterpret_cast<const void*>(&ctx_character);
    g_ctx_vtable[0x40 / 8] = reinterpret_cast<const void*>(&ctx_item);
    g_ctx_vtable[0xc8 / 8] = reinterpret_cast<const void*>(&ctx_state);
    void** ctx_obj = reinterpret_cast<void**>(g_mem + kObjects + 0x100);
    ctx_obj[0] = g_ctx_vtable;
}

// A progression_apply_to_record case (after probe_case): a step table, a record, a target, the policies' terms
// and an amount; runs fn (the original or the reconstruction) on them and returns its result.
int32_t probe_apply_run(uint64_t fn, uint64_t seed) {
    probe_case(seed);
    auto pick = [](uint64_t k, std::initializer_list<int64_t> v) { return v.begin()[mix(k) % v.size()]; };
    // Steps: the level table sometimes, else random costs (0 and negative included).
    static const int32_t level[] = {0, 900, 4100, 5000, 6000, 7000, 8000, 9000, 9000, 9000, 9000, 9000, 9000, 9000,
                                    9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000,
                                    9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000, 9000, 10000, 15000, 20000};
    const bool use_level = mix(20) % 5 == 0;
    const bool repeat = !use_level && mix(21) % 3 == 0;
    const int32_t n = use_level ? 40 : int32_t(pick(22, {0, 1, 2, 3, 5, 8, 40, int64_t(mix(23) % 60 + 1)}));
    int64_t count = mix(24) % 8 ? n : pick(25, {-1, 0, -int64_t(n), (1ll << 32) + n, 0x80000000ll + n});
    if (repeat && n > 0) count = n;  // B0200: only tables whose repeated step ends (cost >= 1000) are run
    uint8_t* def = g_mem + kSteps;
    def[4] = uint8_t(mix(26) % 3);
    def[5] = repeat;
    std::memcpy(def + 8, &count, 8);
    const int64_t offset = 0x20;
    std::memcpy(def + 0x10, &offset, 8);
    for (int i = 0; i < 0x400; ++i) {  // past the table too: some counts read beyond n
        const uint64_t r = mix(27, i);
        int32_t cost = use_level && i < 40 ? level[i]
                       : i >= n           ? int32_t(r % 5000 + 1)
                       : r % 7 == 0       ? 0
                       : r % 11 == 0      ? -int32_t(r >> 40 & 63)
                                          : int32_t(r >> 8) % (r % 2 ? 20 : 12000);
        if (repeat && i == n - 1 && cost < 1000) cost = 1000 + int32_t(r >> 20) % 9000;
        const int16_t reach = r >> 60 & 1 ? -1 : int16_t(r >> 32);
        std::memcpy(def + 0x40 + 8 * i, &cost, 4);
        std::memcpy(def + 0x44 + 8 * i, &reach, 2);
    }
    for (size_t i = 0; i < 0x100; i += 8) {
        const uint64_t v = mix(57, i);
        std::memcpy(g_mem + kApply + i, &v, 8);
    }
    // Totals near a step boundary (or anywhere); accumulators near the caps.
    int32_t sum = 0;
    const int32_t at = n ? int32_t(mix(28) % (n + 1)) : 0;
    for (int i = 0; i < at; ++i) sum += *reinterpret_cast<int32_t*>(def + 0x40 + 8 * i);
    const int32_t total = int32_t(pick(29, {sum, sum - 1, sum + 1, sum + int64_t(mix(30) % 2000) - 1000, 0, -1,
                                            0x7fffffff, int64_t(INT32_MIN), int64_t(int32_t(mix(31)))}));
    auto* record = reinterpret_cast<ProgressionRecord*>(g_mem + kApply + 0x40);
    record->total = total;
    record->accumulator_a = int32_t(pick(32, {0, total, int64_t(mix(33) % 100000), 0x7ffffff0, int64_t(int32_t(mix(34)))}));
    record->accumulator_b = int32_t(pick(35, {0, total, int64_t(mix(36) % 100000), int64_t(int32_t(mix(37)))}));
    record->progression = int16_t(mix(38));
    auto* target = reinterpret_cast<ProgressionTarget*>(g_mem + kApply);
    target->rank_budget = int32_t(pick(39, {-1, -1, 0, 1, 2, 5, -2, int64_t(int32_t(mix(40)))}));
    // The policies' terms.
    g_table_ret = mix(41);
    g_rank_cap = int32_t(pick(42, {0, 0, 0, 1, 2, 7, 34, 40, -1, int64_t(mix(43) % 64)}));
    const float nan = __builtin_nanf(""), inf = __builtin_inff();
    const float mults[] = {1.0f, 1.0f, 1.1f, 1.25f, 1.5f, 0.0f, 0.0005f, -0.0005f, 0.001f, -0.001f, 2.0f, -1.0f,
                           nan, inf, -inf, 1e-30f, float(mix(44) % 3000) / 1000.0f};
    g_multiplier = mults[mix(45) % (sizeof mults / sizeof *mults)];
    g_cap_a = int32_t(pick(46, {0, 0, record->accumulator_a, int64_t(record->accumulator_a) + int64_t(mix(47) % 3000),
                                int64_t(mix(48) % 100000)}));
    g_cap_b = int32_t(pick(49, {0, 0, record->accumulator_b, int64_t(record->accumulator_b) + int64_t(mix(50) % 3000),
                                int64_t(mix(51) % 100000)}));
    // No table: the original reads it once the multiplier is not negligible (B0201), so only with one that is.
    g_no_definition = mix(52) % 30 == 0;
    if (g_no_definition) g_multiplier = 0.0f;
    const int32_t amount = int32_t(pick(53, {0, 1, -1, 100, -100, 900, 4100, 25000, -25000, 0x7fffffff,
                                             int64_t(INT32_MIN), int64_t(int32_t(mix(54)) >> int(mix(55) % 31))}));
    void* cause = reinterpret_cast<void*>(mix(56));
    g_log_n = 0;
    g_policy_mode = false;
    g_reached = 0;
    g_state_calls = 0;
    using Apply = D1_GAME_ABI int32_t (*)(void*, void*, ProgressionTarget*, ProgressionRecord*, int32_t);
    if (fn == 0) return amount;
    return reinterpret_cast<Apply>(fn)(g_mem + kObjects + 0x100, cause, target, record, amount);
}

// The policy helpers: a definition at kSteps with a step table (as above) and random policies, a record, a
// target. kind 0 runs progression_policy_applies on one policy, 1 progression_rank_cap, 2
// progression_policy_terms (outputs written to kApply + 0xa0.., some left null). Returns the result.
uint64_t probe_policy_run(uint64_t fn, uint64_t seed, int kind) {
    probe_apply_run(0, seed);  // fn 0: only builds the case
    g_policy_mode = true;
    uint8_t* def = g_mem + kSteps;
    const int64_t count = int64_t(mix(70) % 10 ? mix(71) % 12 : mix(72) % 64);
    const int64_t offset = 0x2400 - 0x20 - 0x10;
    std::memcpy(def + 0x18, &count, 8);
    std::memcpy(def + 0x20, &offset, 8);
    auto* record = reinterpret_cast<ProgressionRecord*>(g_mem + kApply + 0x40);
    const int32_t near = int32_t(mix(73) % 42);  // ranks around the record's and the level table's
    auto around = [&](uint64_t k) -> int32_t {
        const uint64_t r = mix(k);
        return r % 3 == 0 ? 0 : r % 7 == 0 ? -int32_t(r >> 32 & 7) : near + int32_t(r >> 8 & 7) - 3;
    };
    for (int i = 0; i < 64; ++i) {
        auto* p = reinterpret_cast<ProgressionPolicy*>(g_mem + kSteps + 0x2400 + i * 0x40);
        for (int j = 0; j < 0x40; j += 8) {
            const uint64_t v = mix(74, i, j);
            std::memcpy(reinterpret_cast<uint8_t*>(p) + j, &v, 8);
        }
        const uint64_t r = mix(75, i);
        p->combine = int8_t(r & 1);
        p->min_rank = r >> 1 & 1 ? around(mix(76, i)) : 0;
        p->max_rank = r >> 2 & 1 ? around(mix(77, i)) : 0;
        p->bound_margin_min = r >> 3 & 1 ? around(mix(78, i)) : 0;
        p->bound_margin_max = r >> 4 & 1 ? around(mix(79, i)) : 0;
        p->needs_no_budget = r >> 5 & 3 ? 0 : uint8_t(r >> 40 & 3);
        p->needs_flag_4 = r >> 7 & 3 ? 0 : 1;
        p->needs_not_flag_4 = r >> 9 & 3 ? 0 : 1;
        p->needs_flag_5 = r >> 11 & 3 ? 0 : 1;
        p->needs_not_flag_5 = r >> 13 & 3 ? 0 : 1;
        const float mults[] = {1.0f, 1.1f, 1.25f, 1.5f, 0.0f, 2.0f, 0.5f, -1.0f, __builtin_nanf(""), 1e30f};
        p->multiplier = mults[(r >> 16) % 10];
        p->cap_a = (r >> 20) % 3 == 0 ? 0 : int32_t(mix(80, i) % 200000) - 1000;
        p->cap_b = (r >> 22) % 3 == 0 ? 0 : int32_t(mix(81, i) % 200000) - 1000;
        p->rank_cap = (r >> 24) % 3 == 0 ? 0 : int32_t(mix(82, i) % 50) - 5;
    }
    auto* target = reinterpret_cast<ProgressionTarget*>(g_mem + kApply);
    const uint64_t t = mix(83);
    target->flag_4 = uint8_t(t % 4 == 3 ? t >> 8 : t & 1);
    target->flag_5 = uint8_t(t % 8 == 7 ? t >> 16 : t >> 1 & 1);
    void* ctx = g_mem + kObjects + 0x100;
    const int32_t rank = near + int32_t(mix(84) % 9) - 4;
    const int32_t bound = mix(85) % 3 == 0 ? 0 : near + int32_t(mix(86) % 15) - 7;
    g_log_n = 0;
    using Applies = D1_GAME_ABI bool (*)(const void*, void*, const void*, int32_t, int32_t);
    using RankCap = D1_GAME_ABI int32_t (*)(void*, const void*, const void*);
    using Terms = D1_GAME_ABI void (*)(void*, const void*, uint32_t, int32_t, int32_t, float*, int32_t*, int32_t*);
    switch (kind) {
    case 0: {
        const auto* p = g_mem + kSteps + 0x2400 + (mix(87) % 64) * 0x40;
        return reinterpret_cast<Applies>(fn)(p, ctx, target, rank, bound);
    }
    case 1: return uint32_t(reinterpret_cast<RankCap>(fn)(ctx, target, record));
    default: {
        uint8_t* out = g_mem + kApply + 0xa0;
        const uint64_t nulls = mix(88);
        const uint32_t index = uint32_t(mix(89));
        reinterpret_cast<Terms>(fn)(ctx, target, index, rank, bound, nulls % 5 ? reinterpret_cast<float*>(out) : nullptr,
                                    nulls % 7 ? reinterpret_cast<int32_t*>(out + 4) : nullptr,
                                    nulls % 9 ? reinterpret_cast<int32_t*>(out + 8) : nullptr);
        return 0;
    }
    }
}
}
