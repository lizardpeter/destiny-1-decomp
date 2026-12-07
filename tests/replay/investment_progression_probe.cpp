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
bool g_grant_mode;   // the grant test: slot +0x478 answers from the grant definitions (low 16 bits logged)
constexpr size_t kGrant = 0x1a000;  // category +0, definitions +0x400 (16 of 0x40), snapshot +0x800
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
    if (g_grant_mode) {  // the callee reads the i16 only: the rest of the register is not logged
        log({11, rel(self), index & 0xffff});
        const int16_t i = int16_t(index);
        return mix(90, uint16_t(i)) % 9 == 0 ? nullptr : g_mem + kGrant + 0x400 + (uint16_t(i) % 16) * 0x40;
    }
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
// progression_grant_category's callees.
R const void* defs_category(void* self, uint32_t index) {
    log({18, rel(self), index});
    return g_mem + kGrant;
}
R void* ctx_account_object(void* self) { log({19, rel(self)}); return g_mem + kAccount; }
R void* ctx_character_object(void* self) { log({20, rel(self)}); return g_mem + kCharacter; }
R void* ctx_items(void* self) { log({21, rel(self)}); return g_mem + kObjects + 0x300; }
int32_t g_inventory_count;
R void inventory_next(InventoryIterator* it) {
    log({22, rel(it->entries), uint32_t(it->index), it->valid, uint32_t(it->unknown_18), rel(it->items_a), rel(it->items_b)});
    it->valid = it->index < g_inventory_count;
}
R uint8_t* inventory_item(void* items, const uint8_t* entry) {
    log({23, rel(items), rel(entry)});
    return g_mem + kItems + (mix(91, rel(entry)) % 16) * 0x100;
}
R uint8_t inventory_equipped(void* equipment, void* mask, const uint8_t* entry) {
    log({24, rel(equipment), rel(mask), rel(entry)});
    const uint64_t r = mix(92, rel(entry));
    return r % 5 == 0 ? uint8_t(r >> 8) : uint8_t(r & 1);
}
R bool records_valid(CharacterRecordIterator* it) {
    log({25, uint32_t(it->index), it->valid});
    return it->valid;
}
R void records_next(CharacterRecordIterator* it) {
    log({26, rel(it->character), rel(it->character_b), uint32_t(it->index), it->valid});
    auto* list = reinterpret_cast<CharacterProgressions*>(it->character_b + kCharacterProgressions);
    ++it->index;
    while (it->index < list->count && list->records[it->index].progression == -1) ++it->index;
    it->valid = it->index < list->count;
}
uint32_t g_apply_calls;
R int32_t apply_stand_in(void* ctx, void* cause, ProgressionTarget* target, ProgressionRecord* record, int32_t amount) {
    uint64_t t;
    std::memcpy(&t, target, 8);
    log({27, rel(ctx), uint64_t(cause), t, rel(record), uint32_t(amount)});
    // Uses part of the amount, sometimes more than is left (the caller's loop must stop on the sign).
    const uint64_t r = mix(93, ++g_apply_calls);
    const int64_t a = amount;
    int64_t used = r % 4 == 0 ? a : r % 4 == 1 ? (a > 0 ? 1 : -1) * int64_t(r >> 8 & 0xff) + (a > 0 ? 1 : -1)
                 : r % 4 == 2 ? a / 2 + (a > 0 ? 1 : -1) : a + (a > 0 ? 1 : -1) * int64_t(r >> 16 & 7);
    if (r % 97 == 0) used = -used;  // the wrong sign once in a while: what is left grows
    if (++g_apply_calls > 5000) used = a;  // keep a case bounded
    return int32_t(used);
}
R void counter_add(void* ctx, uint32_t counter, int32_t amount) { log({28, rel(ctx), counter, uint32_t(amount)}); }
R void grant_category_stand_in(void* ctx, void* cause, uint64_t category, int32_t amount, const void* snapshot) {
    log({29, rel(ctx), uint64_t(cause), category, uint32_t(amount), rel(snapshot)});
}
#undef R

const void* g_defs_vtable[0x100];
const void* g_ctx_vtable[0x40];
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
uint64_t probe_grant() { return uint64_t(&progression_grant_category); }
uint64_t probe_grant_list() { return uint64_t(&progression_grant_list); }
uint64_t probe_record_rank() { return uint64_t(&progression_record_rank); }
uint64_t probe_apply() { return uint64_t(&progression_apply_to_record); }
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return kMemSize; }
uint64_t probe_context() { return uint64_t(g_mem + kObjects + 0x100); }
// Hooks, by number: 0 definitions manager, 1 context profile, 2 iterator begin, 3 iterator next,
// 4 rank cap (00274c10), 5 policy terms (00275220), 6 rank reached (0026a4a0), 7 expression present (0028eba0),
// 8 expression evaluate (0028e530), 9 inventory iterator next (01016840, also its vtable 0190f7d0 +0x10),
// 10 inventory item (00260190), 11 equipped (00269780), 12 apply to record (00275370), 13 unlock counter add
// (0028d4f0), 14 / 15 character record iterator valid / next (vtable 0190fc30 +0x08 / +0x10).
uint64_t probe_hook(int i) {
    switch (i) {
    case 4: return uint64_t(&rank_cap);
    case 5: return uint64_t(&policy_terms);
    case 6: return uint64_t(&rank_reached);
    case 7: return uint64_t(&expr_present);
    case 8: return uint64_t(&expr_evaluate);
    case 9: return uint64_t(&inventory_next);
    case 10: return uint64_t(&inventory_item);
    case 11: return uint64_t(&inventory_equipped);
    case 12: return uint64_t(&apply_stand_in);
    case 13: return uint64_t(&counter_add);
    case 14: return uint64_t(&records_valid);
    case 15: return uint64_t(&records_next);
    case 16: return uint64_t(&grant_category_stand_in);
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
    g_defs_vtable[0x468 / 8] = reinterpret_cast<const void*>(&defs_category);
    g_defs_vtable[0x478 / 8] = reinterpret_cast<const void*>(&defs_steps);
    void** defs_obj = reinterpret_cast<void**>(g_mem + kObjects);
    defs_obj[0] = g_defs_vtable;
    for (auto& v : g_ctx_vtable) v = nullptr;
    g_ctx_vtable[0x08 / 8] = reinterpret_cast<const void*>(&ctx_account);
    g_ctx_vtable[0x10 / 8] = reinterpret_cast<const void*>(&ctx_character);
    g_ctx_vtable[0x40 / 8] = reinterpret_cast<const void*>(&ctx_item);
    g_ctx_vtable[0xc8 / 8] = reinterpret_cast<const void*>(&ctx_state);
    g_ctx_vtable[0x88 / 8] = reinterpret_cast<const void*>(&ctx_account_object);
    g_ctx_vtable[0x90 / 8] = reinterpret_cast<const void*>(&ctx_character_object);
    g_ctx_vtable[0xa8 / 8] = reinterpret_cast<const void*>(&ctx_items);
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
    g_grant_mode = false;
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

// A progression_grant_category case: a category of up to 12 progressions (indices from a small set, so records
// match), their definitions (scopes 0-2 and others, account slots), character records, inventory entries and
// items carrying those indices, a snapshot (listed items, rank budgets per record), counter effects; runs fn.
uint64_t probe_grant_run(uint64_t fn, uint64_t seed) {
    probe_case(seed);
    g_grant_mode = true;
    g_apply_calls = 0;
    for (size_t i = 0; i < 0x1000; i += 8) {
        const uint64_t v = mix(100, kGrant + i);
        std::memcpy(g_mem + kGrant + i, &v, 8);
    }
    auto index = [](uint64_t k) { return int16_t(mix(k) % 24) - 2; };  // -2..21 (-1 included)
    uint8_t* cat = g_mem + kGrant;
    cat[4] = uint8_t(mix(101) % 3 == 0 ? mix(102) & 0xff : 0);
    const int64_t n = int64_t(mix(103) % 13);
    const int64_t offset = 0x100 - 0x10 - 0x10;  // progressions at +0x100
    std::memcpy(cat + 8, &n, 8);
    std::memcpy(cat + 0x10, &offset, 8);
    for (int i = 0; i < n; ++i) {
        const int16_t v = index(104 + i);
        std::memcpy(cat + 0x100 + 2 * i, &v, 2);
    }
    const int64_t m = int64_t(mix(120) % 5);
    const int64_t offset2 = 0x200 - 0x20 - 0x10;  // counter effects at +0x200
    std::memcpy(cat + 0x18, &m, 8);
    std::memcpy(cat + 0x20, &offset2, 8);
    for (int d = 0; d < 16; ++d) {  // definitions: scope, account slot
        uint8_t* def = g_mem + kGrant + 0x400 + d * 0x40;
        const uint64_t r = mix(121, d);
        def[4] = uint8_t(r % 8 < 7 ? r % 3 : (r >> 8) & 0xff);
        const int16_t slot = int16_t((r >> 16) % 48);
        std::memcpy(def + 0x30, &slot, 2);
        // the account slot's record carries this index or another
        const int16_t at = r >> 40 & 1 ? int16_t(d) : index(122 + d);
        std::memcpy(g_mem + kAccount + 0x304c + slot * 16 + 0xc, &at, 2);
    }
    // Character records: indices from the small set, some -1.
    const int32_t count = int32_t(mix(123) % 10 == 0 ? -int32_t(mix(124) % 3) : int32_t(mix(124) % 40));
    std::memcpy(g_mem + kCharacter + 0x3660, &count, 4);
    for (int i = 0; i < 127; ++i) {
        const int16_t v = mix(125, i) % 4 == 0 ? -1 : index(126 + i * 7);
        std::memcpy(g_mem + kCharacter + 0x3664 + i * 16 + 0xc, &v, 2);
    }
    // Inventory: entries at character +0x40 (ids), items with indices from the set.
    g_inventory_count = int32_t(mix(127) % 24);
    for (int i = 0; i < 16; ++i) {
        const int16_t v = index(128 + i * 5);
        std::memcpy(g_mem + kItems + i * 0x100 + 0x44, &v, 2);
    }
    // Snapshot: listed item ids (some of the inventory's), budgets for some records.
    uint8_t* snap = g_mem + kGrant + 0x800;
    const int32_t items = int32_t(mix(129) % 22) - 1;
    std::memcpy(snap, &items, 4);
    for (int k = 0; k < 20; ++k) {
        const uint64_t id = mix(130, k) % 2 ? *reinterpret_cast<uint64_t*>(g_mem + kCharacter + 0x40 + (mix(131, k) % 24) * 0x20)
                                            : mix(132, k);
        std::memcpy(snap + 8 + 8 * k, &id, 8);
    }
    const int32_t budgets = int32_t(mix(133) % 9) - 1;
    std::memcpy(snap + 0xa8, &budgets, 4);
    for (int k = 0; k < 8; ++k) {
        const uint64_t r = mix(134, k);
        uint8_t* rec = r % 3 == 0   ? g_mem + kAccount + 0x304c + (r >> 8) % 48 * 16
                       : r % 3 == 1 ? g_mem + kCharacter + 0x3664 + (r >> 8) % 40 * 16
                                    : g_mem + kItems + (r >> 8) % 16 * 0x100 + 0x38;
        const int32_t b = int32_t(r >> 32) % 7 - 1;
        std::memcpy(snap + 0xb0 + 16 * k, &rec, 8);
        std::memcpy(snap + 0xb8 + 16 * k, &b, 4);
    }
    const int32_t amount = int32_t(mix(135) % 6 == 0 ? 0 : mix(135) % 6 == 1 ? -int32_t(mix(136) % 5000) - 1
                                                                                  : int32_t(mix(136) % 50000) + 1);
    void* cause = reinterpret_cast<void*>(mix(137));
    const uint32_t category_register = uint32_t(mix(138));
    g_log_n = 0;
    using Grant = D1_GAME_ABI void (*)(void*, void*, uint32_t, int32_t, const void*);
    reinterpret_cast<Grant>(fn)(g_mem + kObjects + 0x100, cause, category_register, amount, snap);
    return g_apply_calls;
}

// A progression_grant_list case: up to 40 grants (categories over the i16 range, extreme amounts, scaled or not:
// the flag byte is any value), counts that are negative, 0 or past the list, multipliers 1, 0, 1.1, 1.25, 1.5,
// negative, huge, NaN and infinities; runs fn with 00274230 stood in for (grant_category_stand_in).
void probe_grant_list_run(uint64_t fn, uint64_t seed) {
    probe_case(seed);
    uint8_t* rows = g_mem + kGrant + 0xc00;
    for (int i = 0; i < 40; ++i) {
        const uint64_t r = mix(140, i);
        const int16_t category = int16_t(r % 4 == 0 ? r >> 8 : (r >> 8) % 204);
        const int32_t amounts[] = {0, 1, -1, 0x7fffffff, int32_t(0x80000000u), 100, 2500, -40};
        const int32_t amount = r % 3 == 0 ? amounts[(r >> 24) % 8] : int32_t(r >> 32) % 100000;
        const uint8_t scaled = (r >> 56) % 3 == 0 ? 0 : (r >> 56) % 3 == 1 ? 1 : uint8_t(r >> 48);
        std::memcpy(rows + 12 * i, &category, 2);
        std::memcpy(rows + 12 * i + 4, &amount, 4);
        rows[12 * i + 8] = scaled;
    }
    const uint64_t r = mix(141);
    const int32_t count = r % 8 == 0 ? -int32_t(r >> 8 & 7) : int32_t((r >> 8) % 41);
    const uint32_t mbits[] = {0x3f800000u, 0, 0x3f8ccccdu, 0x3fa00000u, 0x3fc00000u, 0xbf800000u, 0x7f7fffffu,
                              0x7fc00000u, 0x7f800000u, 0xff800000u, 0x4f000000u, 0x3dcccccdu};
    float multiplier;
    const uint32_t bits = r % 5 == 0 ? uint32_t(r >> 32) : mbits[(r >> 16) % 12];
    std::memcpy(&multiplier, &bits, 4);
    void* cause = reinterpret_cast<void*>(mix(142));
    g_log_n = 0;
    reinterpret_cast<decltype(&progression_grant_list)>(fn)(g_mem + kObjects + 0x100, cause, count,
        reinterpret_cast<const ProgressionGrant*>(rows), reinterpret_cast<const GrantSnapshot*>(g_mem + kGrant + 0x800),
        multiplier);
}

// A progression_record_rank case: a step table at kSteps (0-40 steps, counts with zero or negative low 32 bits,
// repeating or not, costs around 0 and extreme; a repeating table's last step costs enough to end, B0205), or no
// definition; a record total at and around the step sums. Returns the result.
int32_t probe_record_rank_run(uint64_t fn, uint64_t seed) {
    probe_case(seed);
    g_grant_mode = false;
    g_policy_mode = false;
    uint8_t* def = g_mem + kSteps;
    const uint64_t r = mix(150);
    const int n = int(r % 41);
    const int64_t count = r % 9 == 0 ? (int64_t(1) << 32) + (r % 18 == 0 ? 0 : n) : r % 17 == 0 ? -int64_t(n) : n;
    const int64_t offset = 0x20;
    std::memcpy(def + 8, &count, 8);
    std::memcpy(def + 0x10, &offset, 8);
    def[5] = uint8_t(r >> 8) % 3 == 0 ? 0 : uint8_t(r >> 16);
    int64_t sum = 0;
    int32_t sums[42] = {0};
    for (int i = 0; i < n; ++i) {
        const uint64_t c = mix(151, i);
        int32_t cost = c % 7 == 0 ? 0 : c % 11 == 0 ? -int32_t(c >> 8 & 0xff) : c % 23 == 0 ? int32_t(0x7fffffff)
                     : int32_t(c >> 8) % 20000;
        if (i == n - 1 && def[5] != 0 && cost < 1000) cost = 1000 + int32_t(c >> 40 & 0xffff);
        std::memcpy(def + 0x40 + 8 * i, &cost, 4);
        sum += cost;
        sums[i + 1] = int32_t(sum);
    }
    g_no_definition = mix(152) % 25 == 0;
    auto* record = reinterpret_cast<ProgressionRecord*>(g_mem + kApply + 0x40);
    record->progression = int16_t(mix(154) % 3 == 0 ? mix(154) >> 16 : mix(154) >> 16 & 0xff);  // negative too
    const uint64_t t = mix(153);
    const int32_t totals[] = {0, -1, 1, int32_t(0x7fffffff), int32_t(0x80000000u)};
    record->total = t % 4 == 0 ? totals[(t >> 8) % 5]
                  : t % 4 == 1 ? int32_t(uint32_t(sums[(t >> 8) % (n + 1)]) + uint32_t(int32_t(t >> 16) % 3 - 1))
                               : int32_t(t >> 32) % 400000;
    g_log_n = 0;
    return reinterpret_cast<decltype(&progression_record_rank)>(fn)(record);
}
}
