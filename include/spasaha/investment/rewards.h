// Investment rewards: what a reward bundle does to a character. Names made up (records/names.tsv).
#pragma once

#include <cstddef>
#include <cstdint>

#include "spasaha/investment/progression.h"
#include "spasaha/investment/unlock.h"

namespace d1::spasaha {

// The character's inventory rows (0x154 of 0x20 bytes from character +0x38: i16 at +0 is -1 for an empty row, the
// entry id at +8) walked with the item-record iterator (0x28 bytes, vtable 019100e0): 00283780 sets it up
// (character, items), 002836e0 finds the first row its vtable slot 0 accepts, 01008190 says whether it is on
// one, 002837b0 gives the item's progression record (item +0x38), 002837e0 the item, 002836d0 the row index,
// 00283640 steps.
struct ItemRecordIterator {
    const void* vtable;
    uint8_t* character;      // +0x08
    void* items;             // +0x10
    uint8_t valid;           // +0x18
    uint8_t unknown_19[3];
    int32_t row;             // +0x1c
    void* items_b;           // +0x20
};
static_assert(sizeof(ItemRecordIterator) == 0x28);
constexpr int kCharacterInventoryRows = 0x154;
constexpr int kCharacterInventory = 0x38;          // rows of 0x20
constexpr int kCharacterRollState = 0x4c98;  // LootRollState (loot.h); the talent grid rolls from it too
constexpr int kCharacterNotifications = 0x2ab8;
constexpr uint64_t kItemRecordIteratorSetUp = 0x00283780;
constexpr uint64_t kItemRecordIteratorFirst = 0x002836e0;
constexpr uint64_t kItemRecordIteratorValid = 0x01008190;
constexpr uint64_t kItemRecordIteratorRecord = 0x002837b0;
constexpr uint64_t kItemRecordIteratorItem = 0x002837e0;
constexpr uint64_t kItemRecordIteratorRow = 0x002836d0;
constexpr uint64_t kItemRecordIteratorNext = 0x00283640;
constexpr uint64_t kTalentGridRecompute = 0x00283da0;     // (record, talent state, 0, context, unlocks, cause, item)
constexpr uint64_t kTalentThresholdCrossed = 0x00287d50;  // (record, old rank, new rank)
constexpr uint64_t kNotificationFor = 0x0026df50;         // (list, row, 3): an entry whose byte +9 gets bit 2

// 0027a080: applies a bundle's progression grants (002741c0) and then, for each inventory item whose own
// record's rank went up, recomputes the item's talent grid (00283da0) and, if that crossed a talent threshold
// (00287d50) and the row is not empty, flags the row's notification (0026df50, byte +9 |= 2).
D1_GAME_ABI void reward_apply_progression(void* context, void* cause, int32_t count, const ProgressionGrant* grants,
                                          const GrantSnapshot* snapshot, float multiplier);

// The reward context a bundle is executed for (0x28 bytes; built by the callers, e.g. 00278710): its kind at +0,
// two values the explicit item grants carry (+8, +0x10), a scale at +0x18 (loot multiplies it by the bundle's loot
// multiplier), the byte at +0x20 passed to the item grant queue.
struct RewardContext {
    uint8_t kind;            // +0x00
    uint8_t unknown_01[7];
    uint64_t value_a;        // +0x08
    uint64_t value_b;        // +0x10
    float scale;             // +0x18
    uint8_t unknown_1c[4];
    uint8_t queue;           // +0x20
    uint8_t unknown_21[7];
};
static_assert(sizeof(RewardContext) == 0x28 && offsetof(RewardContext, scale) == 0x18);

// Rows of a reward bundle: an item definition and a quantity (explicit items +0x08, consumed items +0x48).
struct RewardItemRow {
    uint16_t definition;     // +0x00
    uint8_t unknown_02[2];
    int32_t quantity;        // +0x04 consumed: 0 means all the character owns (0026d6e0)
};
static_assert(sizeof(RewardItemRow) == 8);

// A reward bundle (definitions manager +0x4b0 gives the row; the bundle is at +8 of it). Only the fields the executor
// reads; the unlock effect lists at +0x28 / +0x38 are passed whole to 0027a330.
struct RewardBundle {
    int16_t loot_table;                     // +0x00 -1 none
    uint8_t unknown_02[6];
    TagArray<RewardItemRow> items;          // +0x08 explicit item grants
    TagArray<ProgressionGrant> grants;      // +0x18
    uint8_t unlock_flags[0x10];             // +0x28 (0027a330)
    uint8_t unlock_values[0x10];            // +0x38 (0027a330)
    TagArray<RewardItemRow> consumed;       // +0x48
    TagArray<uint16_t> presets;             // +0x58 state presets (00278230, kind 3)
    TagArray<uint16_t> modifiers;           // +0x68 multiplier and suppression definitions (0027d430)
    TagArray<uint16_t> nested;              // +0x78 bundles run after this one
    uint8_t item_byte;                      // +0x88 -1 none: else set at +0x34 of each explicit item grant
    uint8_t unknown_89[3];
    uint8_t bookkeeping[4];                 // +0x8c passed to 00280870
};
static_assert(offsetof(RewardBundle, nested) == 0x78 && offsetof(RewardBundle, bookkeeping) == 0x8c);

// The indices of the bundles being executed, innermost last.
struct RewardBundleStack {
    int32_t depth;
    uint16_t indices[1];     // +0x04
};

// An explicit item grant as queued by 002710b0 (its size is the engine type's at *0197e230 +8, at most 0x38).
struct PendingItemGrant {
    uint16_t definition;     // +0x00
    uint8_t unknown_02[2];
    int32_t quantity;        // +0x04
    uint8_t kind;            // +0x08 the reward context's
    uint8_t unknown_09[7];
    uint64_t value_a;        // +0x10
    uint64_t value_b;        // +0x18
    int32_t character;       // +0x20 002710a0 of the context's character
    uint8_t unknown_24[0x10];
    uint8_t item_byte;       // +0x34
    uint8_t unknown_35[3];
};
static_assert(sizeof(PendingItemGrant) == 0x38 && offsetof(PendingItemGrant, item_byte) == 0x34);

constexpr uint64_t kItemGrantType = 0x0197e230;       // global: +8 is the engine type of a pending item grant
constexpr uint64_t kTypeSize = 0x000e8680;            // (type, 0, -1)
constexpr uint64_t kTypeBase = 0x000e8a90;            // (type, object)
constexpr uint64_t kTypeConstruct = 0x000e6730;       // (type, object, 0, -1, 0)
constexpr uint64_t kRewardModifier = 0x0027d430;      // (context, index, reward context, &progression scale,
                                                      //  &loot scale, &suppress items)
constexpr uint64_t kItemOwnedCount = 0x0026d6e0;      // (context, definition, 0xff)
constexpr uint64_t kItemConsumption = 0x0026be50;     // (definition, quantity, out)
constexpr uint64_t kItemConsume = 0x0026d360;         // (context, consumption, 0xff)
constexpr uint64_t kCharacterGrantId = 0x002710a0;    // (character)
constexpr uint64_t kQueueItemGrant = 0x002710b0;      // (context, cause, queue byte, grant)
constexpr uint64_t kLootEvaluate = 0x0027ab00;
constexpr uint64_t kUnlockEffects = 0x0027a330;       // (context, flag effects, value effects)
constexpr uint64_t kStatePreset = 0x00278230;         // (context, cause, preset, 3)
constexpr uint64_t kRewardBookkeeping = 0x00280870;   // (context, bundle +0x8c)
constexpr int kDefinitionsLootTables = 0x1f0;
constexpr int kDefinitionsRewardBundle = 0x4b0;
constexpr int kContextSettings = 0x18;                 // () -> object whose byte +0x2dc bit 2 enables modifiers

// 002788c0: executes a reward bundle: modifiers (when enabled), progression grants (0027a080), consumed items,
// then unless a modifier suppressed them the explicit item grants and the loot table, unlock effects, state
// presets, nested bundles (recursively) and bookkeeping. The bundle's index is pushed on `stack` while it runs.
D1_GAME_ABI void reward_bundle_execute(void* context, void* cause, const GrantSnapshot* snapshot,
                                       const RewardContext* reward, const RewardBundle* bundle, uint32_t index,
                                       RewardBundleStack* stack);

}  // namespace d1::spasaha
