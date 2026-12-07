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
constexpr int kCharacterTalentState = 0x4c98;
constexpr int kCharacterNotifications = 0x2ab8;
constexpr uint64_t kItemRecordIteratorSetUp = 0x00283780;
constexpr uint64_t kItemRecordIteratorFirst = 0x002836e0;
constexpr uint64_t kItemRecordIteratorValid = 0x01008190;
constexpr uint64_t kItemRecordIteratorRecord = 0x002837b0;
constexpr uint64_t kItemRecordIteratorItem = 0x002837e0;
constexpr uint64_t kItemRecordIteratorRow = 0x002836d0;
constexpr uint64_t kItemRecordIteratorNext = 0x00283640;
constexpr uint64_t kProgressionRank = 0x00274e30;
constexpr uint64_t kTalentGridRecompute = 0x00283da0;     // (record, talent state, 0, context, unlocks, cause, item)
constexpr uint64_t kTalentThresholdCrossed = 0x00287d50;  // (record, old rank, new rank)
constexpr uint64_t kNotificationFor = 0x0026df50;         // (list, row, 3): an entry whose byte +9 gets bit 2

// 0027a080: applies a bundle's progression grants (002741c0) and then, for each inventory item whose own
// record's rank went up, recomputes the item's talent grid (00283da0) and, if that crossed a talent threshold
// (00287d50) and the row is not empty, flags the row's notification (0026df50, byte +9 |= 2).
D1_GAME_ABI void reward_apply_progression(void* context, void* cause, int32_t count, const ProgressionGrant* grants,
                                          const GrantSnapshot* snapshot, float multiplier);

}  // namespace d1::spasaha
