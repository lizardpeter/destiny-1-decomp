// Investment rewards: what a reward bundle does to a character. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "spasaha/investment/rewards.h"

namespace d1::spasaha {
namespace {
template <class F>
F* virtual_at(const void* object, int offset) {
    const auto* vtable = *static_cast<const uint8_t* const*>(object);
    return *reinterpret_cast<F* const*>(vtable + offset);
}
int32_t rank_of(const ProgressionRecord* record) {
    return game_function<D1_GAME_ABI int32_t(const ProgressionRecord*)>(kProgressionRank)(record);
}
}  // namespace

D1_GAME_ABI void reward_apply_progression(void* context, void* cause, int32_t count, const ProgressionGrant* grants,
                                          const GrantSnapshot* snapshot, float multiplier) {
    uint8_t* character = virtual_at<D1_GAME_ABI uint8_t*(void*)>(context, kContextCharacterObject)(context);
    int32_t item_count = 0, row_count = 0, rank_count = 0;
    uint8_t* items_before[kCharacterInventoryRows];
    int32_t rows[kCharacterInventoryRows];
    int32_t ranks[kCharacterInventoryRows];
    void* item_resolver = virtual_at<D1_GAME_ABI void*(void*)>(context, kContextItems)(context);
    ItemRecordIterator it;
    game_function<D1_GAME_ABI void(ItemRecordIterator*, uint8_t*, void*)>(kItemRecordIteratorSetUp)(&it, character,
                                                                                                  item_resolver);
    game_function<D1_GAME_ABI void(ItemRecordIterator*)>(kItemRecordIteratorFirst)(&it);
    int32_t changed = 0;
    if (game_function<D1_GAME_ABI bool(ItemRecordIterator*)>(kItemRecordIteratorValid)(&it)) {
        do {
            const auto* record =
                game_function<D1_GAME_ABI const ProgressionRecord*(ItemRecordIterator*)>(kItemRecordIteratorRecord)(&it);
            if (record->progression != -1) {
                items_before[item_count++] =
                    game_function<D1_GAME_ABI uint8_t*(ItemRecordIterator*)>(kItemRecordIteratorItem)(&it);
                rows[row_count++] = game_function<D1_GAME_ABI int32_t(ItemRecordIterator*)>(kItemRecordIteratorRow)(&it);
                ranks[rank_count++] = rank_of(record);
            }
            game_function<D1_GAME_ABI void(ItemRecordIterator*)>(kItemRecordIteratorNext)(&it);
        } while (game_function<D1_GAME_ABI bool(ItemRecordIterator*)>(kItemRecordIteratorValid)(&it));
        changed = item_count;
    }
    game_function<D1_GAME_ABI void(void*, void*, int64_t, const ProgressionGrant*, const GrantSnapshot*, float)>(
        0x002741c0)(context, cause, int64_t(count), grants, snapshot, multiplier);
    for (int64_t i = 0; i < changed; ++i) {
        const int64_t row = rows[i];
        const int32_t before = ranks[i];
        uint8_t* item = items_before[i];
        auto* record = reinterpret_cast<ProgressionRecord*>(item + kItemProgression);
        const int32_t after = rank_of(record);
        if (after <= before) continue;
        uint8_t* profile = game_function<D1_GAME_ABI uint8_t*(void*)>(kContextProfile)(context);
        game_function<D1_GAME_ABI void(ProgressionRecord*, uint8_t*, uint64_t, void*, uint8_t*, void*, uint8_t*)>(
            kTalentGridRecompute)(record, character + kCharacterTalentState, 0, context, profile + kProfileUnlockState,
                                  cause, item);
        uint8_t* slot = character + kCharacterInventory + row * 0x20;
        if (*reinterpret_cast<int16_t*>(slot) == -1) continue;
        if (!game_function<D1_GAME_ABI bool(ProgressionRecord*, int32_t, int32_t)>(kTalentThresholdCrossed)(record, before,
                                                                                                         after))
            continue;
        uint8_t* entry = game_function<D1_GAME_ABI uint8_t*(uint8_t*, uint8_t*, uint32_t)>(kNotificationFor)(
            character + kCharacterNotifications, slot, 3);
        entry[9] |= 2;
    }
}
D1_FAITHFUL(0027a080, reward_apply_progression);

}  // namespace d1::spasaha
