// Investment progression: the step tables of progression definitions and the records that hold a character's,
// account's or item's progress in them. Names made up (records/names.tsv); fields not yet understood are
// padding. The file path is a proposal (docs/source-tree.md): the binary names the investment classes
// (c_investment_character_progression_iterator, ...) but gives no source path for them.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::spasaha {

// A tag array as definitions lay it out: a 64-bit count, then a 64-bit offset relative to the offset field
// itself, pointing at a 16-byte array header that the elements follow.
template <class T>
struct TagArray {
    int64_t count;
    int64_t offset;
    const T* data() const {
        return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(&offset) + offset + 0x10);
    }
};
static_assert(sizeof(TagArray<int>) == 0x10);

// One step of a progression: the points it costs to complete.
struct ProgressionStep {
    int32_t cost;               // +0x00
    int16_t on_reach;           // +0x04 -1 none; otherwise a reached step forces a derived-state refresh (00275370)
    uint8_t unknown_06[2];
};
static_assert(sizeof(ProgressionStep) == 8);

// A policy of a progression (0x40 bytes): when its clauses hold for a record, its multiplier and caps apply.
// Clauses are combined with the operator `combine` picks from the table at 0190fba0 (0 or, 1 and), starting
// from true for and, false for or; a clause is only tested when its field is set (00274fd0). With no clause
// the policy holds. The field names are made up from what the clauses test.
struct ProgressionPolicy {
    int8_t combine;              // +0x00
    uint8_t unknown_01[7];
    TagArray<uint8_t> expression;  // +0x08 unlock expression (0028eba0 tests it is present, 0028e530 evaluates)
    int32_t min_rank;            // +0x18 > 0: clause rank >= min_rank
    int32_t max_rank;            // +0x1c > 0: clause rank <= max_rank
    int32_t bound_margin_min;    // +0x20 > 0, with a bound: clause rank <= bound - this
    int32_t bound_margin_max;    // +0x24 > 0, with a bound: clause rank > bound - this
    uint8_t unknown_28[2];
    uint8_t needs_no_budget;     // +0x2a clause: the target's rank budget is <= 0 and not -1 (none)
    uint8_t needs_flag_4;        // +0x2b clause target byte +4 set
    uint8_t needs_not_flag_4;    // +0x2c clause target byte +4 clear
    uint8_t needs_flag_5;        // +0x2d clause target byte +5 set
    uint8_t needs_not_flag_5;    // +0x2e clause target byte +5 clear
    uint8_t unknown_2f;
    float multiplier;            // +0x30
    int32_t cap_a;               // +0x34 nonzero: accumulator A may not pass it
    int32_t cap_b;               // +0x38 nonzero: accumulator B may not pass it
    int32_t rank_cap;            // +0x3c nonzero: the total may not pass this many steps
};
static_assert(sizeof(ProgressionPolicy) == 0x40);
static_assert(offsetof(ProgressionPolicy, min_rank) == 0x18);
static_assert(offsetof(ProgressionPolicy, needs_no_budget) == 0x2a);
static_assert(offsetof(ProgressionPolicy, multiplier) == 0x30);

// The combine operators (0190fba0: 16-byte rows, the function at +8; 00275200 or, 00275210 and).
constexpr uint64_t kPolicyCombineTable = 0x0190fba0;

// A progression definition (0x38-byte row of the progression table, tag class 0x80801779 named by the investment
// root at +0x338; definitions manager +0x470 returns it bounds-checked, +0x478 unchecked).
enum class ProgressionScope : int8_t { account = 0, character = 1, equipped_item = 2 };
struct ProgressionDefinition {
    uint32_t hash;                         // +0x00
    ProgressionScope scope;                // +0x04
    uint8_t repeat_last;                   // +0x05 the last step repeats for ever
    uint8_t unknown_06[2];
    TagArray<ProgressionStep> steps;       // +0x08
    TagArray<ProgressionPolicy> policies;  // +0x18
    uint8_t unknown_28[8];
    int16_t account_slot;                  // +0x30 scope 0: the record's slot in the account's table
    uint8_t unknown_32[6];
};
static_assert(sizeof(ProgressionDefinition) == 0x38);
static_assert(offsetof(ProgressionDefinition, scope) == 0x04);
static_assert(offsetof(ProgressionDefinition, repeat_last) == 0x05);
static_assert(offsetof(ProgressionDefinition, steps) == 0x08);
static_assert(offsetof(ProgressionDefinition, policies) == 0x18);
static_assert(offsetof(ProgressionDefinition, account_slot) == 0x30);

// What a grant is applied for (passed down from 00274230): a budget of ranks (-1 none; 00275370 lowers it by
// the ranks a grant crosses, not below 0) and two condition bytes the policies can test.
struct ProgressionTarget {
    int32_t rank_budget;  // +0x00
    uint8_t flag_4;       // +0x04 00274230: the item is listed in the grant's snapshot (or the category is for all)
    uint8_t flag_5;       // +0x05 00274230: the item is equipped
    uint8_t unknown_06[2];
};

// A progression record (engine type 0x8080176B, 16 bytes): the total points, two more accumulators that every
// grant adds to as well (00275370; their windows are not known yet), and the progression definition index.
struct ProgressionRecord {
    int32_t total;           // +0x00
    int32_t accumulator_a;   // +0x04
    int32_t accumulator_b;   // +0x08
    int16_t progression;     // +0x0c definition index, -1 none
    uint8_t unknown_0e[2];
};
static_assert(sizeof(ProgressionRecord) == 0x10);

// Calls through an object's vtable at a byte offset (the investment interfaces have no layout yet: which slot
// is what is said where each one is used).
template <class F>
inline F* virtual_slot(const void* object, int offset) {
    const uint8_t* vtable = *reinterpret_cast<const uint8_t* const*>(object);
    return *reinterpret_cast<F* const*>(vtable + offset);
}

// The definitions manager (0025a550 returns it).
constexpr uint64_t kDefinitionsManager = 0x0025a550;
constexpr int kDefinitionsProgressionTable = 0x1b8;  // () -> the progression table (tag data + 8)
constexpr int kDefinitionsProgression = 0x470;       // (i16 index) -> ProgressionDefinition* (bounds-checked)
constexpr int kDefinitionsProgressionSteps = 0x478;  // (i16 index) -> ProgressionDefinition* (unchecked)

inline void* definitions_manager() { return game_function<D1_GAME_ABI void*()>(kDefinitionsManager)(); }

// The investment context a progression is looked up in (its provider interface). Slots used here.
constexpr int kContextAccount = 0x08;    // () -> account object
constexpr int kContextCharacter = 0x10;  // () -> active character object
constexpr int kContextItem = 0x40;       // (u64 item id) -> item object or null
constexpr uint64_t kProgressionApplyToRecord = 0x00275370;
constexpr uint64_t kProgressionRankCap = 0x00274c10;
constexpr uint64_t kProgressionRank = 0x00274e30;  // progression_record_rank
constexpr uint64_t kProgressionPolicyApplies = 0x00274fd0;
constexpr uint64_t kUnlockExpressionPresent = 0x0028eba0;   // (expression) -> bool
constexpr uint64_t kUnlockExpressionEvaluate = 0x0028e530;  // (context, expression) -> bool
constexpr uint64_t kProgressionPolicyTerms = 0x00275220;
constexpr uint64_t kProgressionRankReached = 0x0026a4a0;  // (context, cause, u16 progression, rank)
constexpr int kContextState = 0xc8;      // () -> state bytes: +0 derived state valid, +2 progress changed
constexpr uint64_t kContextProfile = 0x002601f0;  // (context) -> profile object

// Account: its progression records (scope 0) at +0x304c, one per slot.
constexpr int kAccountProgressions = 0x304c;
// Character: the equipped-item ids at +0x2b80; its progression records (scope 1, member 8) at +0x3660.
constexpr int kCharacterEquipment = 0x2b80;
struct CharacterProgressions {
    int32_t count;                  // +0x3660
    ProgressionRecord records[127]; // +0x3664
};
constexpr int kCharacterProgressions = 0x3660;
// Profile: the equipment-slot mask the equipment iterator reads, at +0x4804.
constexpr int kProfileEquipmentMask = 0x4804;
// Item: its own progression record (scope 2) at +0x38, the definition index inside it at +0x44.
constexpr int kItemProgression = 0x38;

// The equipped-item iterator (vtable 0190fa10): 002693a0 starts it, 00269300 steps it, slot 0 of its vtable
// gives the current item id. +0x11 is set while it is on an item.
struct EquipmentIterator {
    const void* vtable;
    const uint64_t* items;   // +0x08
    int8_t slot;             // +0x10
    uint8_t valid;           // +0x11
    uint8_t unknown_12[6];
    const uint32_t* mask;    // +0x18
};
static_assert(sizeof(EquipmentIterator) == 0x20);
constexpr uint64_t kEquipmentIteratorBegin = 0x002693a0;
constexpr uint64_t kEquipmentIteratorNext = 0x00269300;

// 00274af0: walk a step table with a total of points. Each output is optional: the number of steps completed,
// the points left over, the cost of the step in progress (0 when there is none) and the step index.
D1_GAME_ABI void progression_walk_steps(const ProgressionDefinition* definition, int32_t total, int32_t* completed,
                                        int32_t* remaining, int32_t* next_cost, int32_t* step_index);


// 00275a00: the record of a progression in a context: the account's slot (scope 0), the active character's
// record (scope 1) or the first equipped item's own record (scope 2) with that definition index; null if none.
// The index is an i16 in the low half of its register (callers zero-extend it).
D1_GAME_ABI ProgressionRecord* progression_find_record(void* context, uint32_t index_register);

// A grant category (0x28-byte row, definitions manager +0x468): the progressions an amount goes to, and the
// unlock counters it also adds to.
struct GrantCounterEffect {
    uint16_t counter;                // +0x00 unlock counter index (0028d4f0)
    uint8_t unknown_02[6];
    TagArray<uint8_t> expression;    // +0x08 condition (none: always)
};
static_assert(sizeof(GrantCounterEffect) == 0x18);
struct GrantCategory {
    uint32_t hash;                          // +0x00
    uint8_t all_items;                      // +0x04 0: only items listed in the snapshot
    uint8_t unknown_05[3];
    TagArray<int16_t> progressions;         // +0x08 progression definition indices
    TagArray<GrantCounterEffect> counters;  // +0x18
};
static_assert(sizeof(GrantCategory) == 0x28);
constexpr int kDefinitionsGrantCategory = 0x468;  // (i16 index) -> GrantCategory*

// What a grant was given for (00274230's last argument; built by its callers): the items it is for, and a rank
// budget per record.
struct GrantSnapshotBudget {
    const void* record;  // +0x00 a ProgressionRecord
    int32_t budget;      // +0x08
    uint8_t unknown_0c[4];
};
struct GrantSnapshot {
    int32_t item_count;                 // +0x00
    uint8_t unknown_04[4];
    uint64_t items[20];                 // +0x08 inventory entry ids
    int32_t budget_count;               // +0xa8
    uint8_t unknown_ac[4];
    GrantSnapshotBudget budgets[1];     // +0xb0 (budget_count of them)
};
static_assert(offsetof(GrantSnapshot, items) == 0x08);
static_assert(offsetof(GrantSnapshot, budget_count) == 0xa8);
static_assert(offsetof(GrantSnapshot, budgets) == 0xb0);

// Context slots 00274230 uses: the account, the active character, the item resolver.
constexpr int kContextAccountObject = 0x88;
constexpr int kContextCharacterObject = 0x90;
constexpr int kContextItems = 0xa8;

// The character's inventory as an iterator walks it (vtable 0190f7d0; its +0x10, 01016840, also starts it).
struct InventoryIterator {
    const void* vtable;   // +0x00
    uint8_t* entries;     // +0x08 character +0x30: entries of 0x20 from +0x10, the first u64 the entry id
    int32_t index;        // +0x10
    uint8_t valid;        // +0x14
    uint8_t unknown_15[3];
    int32_t unknown_18;   // +0x18
    uint8_t unknown_1c[4];
    void* items_a;        // +0x20
    void* items_b;        // +0x28 the item resolver
};
static_assert(sizeof(InventoryIterator) == 0x30);
constexpr uint64_t kInventoryIteratorVtable = 0x0190f7d0;
constexpr uint64_t kInventoryIteratorNext = 0x01016840;
constexpr uint64_t kInventoryItem = 0x00260190;      // (resolver, entry) -> item object
constexpr uint64_t kInventoryEquipped = 0x00269780;  // (character +0x2b80, profile +0x4804, entry) -> bool
constexpr int kItemProgressionIndex = 0x44;

// The character's progression records as an iterator walks them (vtable 0190fc30: +0x08 valid, +0x10 next).
struct CharacterRecordIterator {
    const void* vtable;  // +0x00
    uint8_t* character;  // +0x08
    int32_t index;       // +0x10
    uint8_t valid;       // +0x14
    uint8_t unknown_15[3];
    uint8_t* character_b;  // +0x18
};
static_assert(sizeof(CharacterRecordIterator) == 0x20);
constexpr uint64_t kCharacterRecordIteratorVtable = 0x0190fc30;
constexpr uint64_t kUnlockCounterAdd = 0x0028d4f0;  // (context, u16 counter, amount)

// 00274230: distribute an amount to every record of the category's progressions the context owns (account slot,
// active character, inventory items), then add it to the category's unlock counters.
D1_GAME_ABI void progression_grant_category(void* context, void* cause, uint32_t category_register, int32_t amount,
                                            const GrantSnapshot* snapshot);

// A progression grant of a reward bundle (12 bytes, bundle +0x18): a grant category, an amount and whether the
// bundle's multiplier scales it.
struct ProgressionGrant {
    int16_t category;        // +0x00
    uint8_t unknown_02[2];
    int32_t amount;          // +0x04
    uint8_t scaled;          // +0x08
    uint8_t unknown_09[3];
};
static_assert(sizeof(ProgressionGrant) == 0xc);
constexpr uint64_t kProgressionGrantCategory = 0x00274230;

// 002741c0: each grant in turn to progression_grant_category; a scaled amount is cvttss2si(float(amount) *
// multiplier). The count is a 32-bit loop count (none if not positive).
D1_GAME_ABI void progression_grant_list(void* context, void* cause, int32_t count, const ProgressionGrant* grants,
                                        const GrantSnapshot* snapshot, float multiplier);

// 00274e30: the rank of a progression record: its completed steps (the walk of 00274af0 on the record's total),
// -1 when the definition (slot +0x478) is null or has no steps.
D1_GAME_ABI int32_t progression_record_rank(const ProgressionRecord* record);

// 00275200 / 00275210: the policy combine operators (bytes or'ed / and'ed, as passed).
D1_GAME_ABI uint8_t policy_combine_or(uint8_t a, uint8_t b);
D1_GAME_ABI uint8_t policy_combine_and(uint8_t a, uint8_t b);
// 00274fd0: whether a policy holds for a target at a rank (bound 0: the bound clauses are skipped).
D1_GAME_ABI bool progression_policy_applies(const ProgressionPolicy* policy, void* context, const ProgressionTarget* target,
                                            int32_t rank, int32_t bound);
// 00274c10: the smallest rank cap among the record's policies that hold at its current rank (0 none).
D1_GAME_ABI int32_t progression_rank_cap(void* context, const ProgressionTarget* target, const ProgressionRecord* record);
// 00275220: the product of the multipliers of the policies that hold, and their smallest nonzero caps A and B.
// The index is passed on to the definitions manager whole, as 00275370 leaves it.
D1_GAME_ABI void progression_policy_terms(void* context, const ProgressionTarget* target, uint32_t index_register,
                                          int32_t rank, int32_t bound, float* multiplier, int32_t* cap_a, int32_t* cap_b);
// 00275370: apply part of a grant to a record, up to the next step, under the policies; returns how much of the
// (unscaled) amount it used. cause is handed to the rank callback 0026a4a0.
D1_GAME_ABI int32_t progression_apply_to_record(void* context, void* cause, ProgressionTarget* target,
                                                ProgressionRecord* record, int32_t amount);

}  // namespace d1::spasaha
