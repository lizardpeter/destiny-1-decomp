// Investment rewards: what a reward bundle does to a character. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "spasaha/investment/rewards.h"

#include <cstring>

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

D1_GAME_ABI void reward_bundle_execute(void* context, void* cause, const GrantSnapshot* snapshot,
                                       const RewardContext* reward, const RewardBundle* bundle, uint32_t index,
                                       RewardBundleStack* stack) {
    const int32_t depth = stack->depth;
    stack->depth = depth + 1;
    stack->indices[depth] = uint16_t(index);
    float progression_scale = 1.0f, loot_scale = 1.0f;
    uint8_t suppress_items = 0;
    const uint8_t* settings = virtual_at<D1_GAME_ABI const uint8_t*(void*)>(context, kContextSettings)(context);
    if ((settings[0x2dc] & 4) != 0) {
        for (int64_t i = 0; i < bundle->modifiers.count; ++i)
            game_function<D1_GAME_ABI void(void*, uint32_t, const RewardContext*, float*, float*, uint8_t*)>(
                kRewardModifier)(context, bundle->modifiers.data()[i], reward, &progression_scale, &loot_scale,
                                 &suppress_items);
    }
    const ProgressionGrant* grants = bundle->grants.offset != 0 ? bundle->grants.data() : nullptr;
    game_function<D1_GAME_ABI void(void*, void*, int64_t, const ProgressionGrant*, const GrantSnapshot*, float)>(
        0x0027a080)(context, cause, bundle->grants.count, grants, snapshot, progression_scale);
    for (int64_t i = 0; i < bundle->consumed.count; ++i) {
        const RewardItemRow& row = bundle->consumed.data()[i];
        int32_t quantity = row.quantity;
        if (quantity == 0)
            quantity = game_function<D1_GAME_ABI int32_t(void*, uint32_t, uint32_t)>(kItemOwnedCount)(
                context, row.definition, 0xff);
        uint8_t consumption[0x27];
        game_function<D1_GAME_ABI void(uint32_t, int32_t, uint8_t*)>(kItemConsumption)(row.definition, quantity,
                                                                                       consumption);
        game_function<D1_GAME_ABI void(void*, uint8_t*, uint32_t)>(kItemConsume)(context, consumption, 0xff);
    }
    if (suppress_items == 0) {
        if (bundle->items.count > 0) {
            const uint8_t* types = image_global<const uint8_t*>(kItemGrantType);
            for (int64_t i = 0; i < bundle->items.count; ++i) {
                const uint8_t* type = *reinterpret_cast<const uint8_t* const*>(types + 8);
                PendingItemGrant grant;
                const uint64_t size = game_function<D1_GAME_ABI uint64_t(const uint8_t*, uint32_t, uint32_t)>(
                    kTypeSize)(type, 0, 0xffffffffu);
                std::memset(&grant, 0, size);
                const uint16_t flags = *reinterpret_cast<const uint16_t*>(type + 0x1c);
                bool construct = (flags & 0x78) != 0;
                // The original tests flags & 0x40 only when flags & 0x78 is 0, so the base-type path never runs; it is
                // an inlined type helper compiled whole, kept as the original has it.
                if (!construct) {
                    uint32_t bits = *reinterpret_cast<const uint32_t*>(type + 0x20);
                    if ((flags & 0x40) != 0) {
                        const uint8_t* base = game_function<D1_GAME_ABI const uint8_t*(const uint8_t*, PendingItemGrant*)>(
                            kTypeBase)(type, &grant);
                        bits = base == nullptr ? bits | 0x5488bf
                                               : (*reinterpret_cast<const uint32_t*>(base + 0x20) & 0x5488bf) | bits;
                    }
                    construct = (bits & 0xc08070) != 0;
                }
                if (construct)
                    game_function<D1_GAME_ABI void(const uint8_t*, PendingItemGrant*, uint32_t, uint32_t, uint64_t)>(
                        kTypeConstruct)(type, &grant, 0, 0xffffffffu, 0);
                grant.kind = reward->kind;
                grant.value_a = reward->value_a;
                grant.value_b = reward->value_b;
                void* character = virtual_at<D1_GAME_ABI void*(void*)>(context, kContextCharacterObject)(context);
                grant.character = game_function<D1_GAME_ABI int32_t(void*)>(kCharacterGrantId)(character);
                const RewardItemRow& row = bundle->items.data()[i];
                grant.quantity = row.quantity;
                grant.definition = row.definition;
                if (bundle->item_byte != 0xff) grant.item_byte = bundle->item_byte;
                game_function<D1_GAME_ABI void(void*, void*, uint32_t, PendingItemGrant*)>(kQueueItemGrant)(
                    context, cause, reward->queue, &grant);
            }
        }
        const int16_t loot = bundle->loot_table;
        RewardContext scaled = *reward;
        scaled.scale = loot_scale * reward->scale;
        if (loot != -1) {
            const uint8_t item_byte = bundle->item_byte;
            void* defs = definitions_manager();
            if (virtual_at<D1_GAME_ABI const void*(void*)>(defs, kDefinitionsLootTables)(defs) != nullptr) {
                defs = definitions_manager();
                virtual_at<D1_GAME_ABI const void*(void*)>(defs, kDefinitionsLootTables)(defs);
                // EDX is the i16 in a register whose upper half is stale; 0025b660 reads only the low 16 bits.
                // RCX is not set by the caller and not read by 0027ab00.
                game_function<D1_GAME_ABI void(void*, void*, uint32_t, uint64_t, RewardContext*, uint32_t, uint32_t,
                                               uint64_t, uint64_t)>(kLootEvaluate)(
                    context, cause, uint16_t(loot), 0, &scaled, item_byte, 0xffff, 0, 0);
            }
        }
    }
    game_function<D1_GAME_ABI void(void*, const uint8_t*, const uint8_t*)>(kUnlockEffects)(
        context, bundle->unlock_flags, bundle->unlock_values);
    for (int64_t i = 0; i < bundle->presets.count; ++i)
        game_function<D1_GAME_ABI void(void*, void*, uint32_t, uint32_t)>(kStatePreset)(context, cause,
                                                                                       bundle->presets.data()[i], 3);
    // No depth limit or cycle check, and the index stack is written without a bound (B0206).
    for (int64_t i = 0; i < bundle->nested.count; ++i) {
        const uint16_t nested = bundle->nested.data()[i];
        void* defs = definitions_manager();
        const uint8_t* row =
            virtual_at<D1_GAME_ABI const uint8_t*(void*, uint32_t)>(defs, kDefinitionsRewardBundle)(defs, nested);
        reward_bundle_execute(context, cause, snapshot, reward, reinterpret_cast<const RewardBundle*>(row + 8), nested,
                              stack);
    }
    game_function<D1_GAME_ABI void(void*, const uint8_t*)>(kRewardBookkeeping)(context, bundle->bookkeeping);
    --stack->depth;
}
D1_FAITHFUL(002788c0, reward_bundle_execute);

}  // namespace d1::spasaha
