// Investment stats over a character's equipment. The file path is a proposal (docs/source-tree.md); the names are
// made up (records/names.tsv).
#include "spasaha/investment/stats.h"

namespace d1::spasaha {
namespace {
template <class F>
F* virtual_at(const void* object, int offset) {
    const auto* vtable = *static_cast<const uint8_t* const*>(object);
    return *reinterpret_cast<F* const*>(vtable + offset);
}
void* definitions_manager() { return game_function<D1_GAME_ABI void*()>(0x0025a550)(); }
}  // namespace

D1_GAME_ABI int32_t equipment_stat_total(void* stat_context, const uint8_t* header, const uint64_t* equipment,
                                         const uint32_t* mask, void* items, uint8_t flag, uint8_t stat,
                                         const StatOverrides* overrides, const ExcludedSlots* excluded) {
    int32_t total = 0;
    if (overrides != nullptr && overrides->active != 0) {
        for (int i = 0; i <= 6; ++i)
            if (overrides->entries[i].stat == stat) return overrides->entries[i].value;
    }
    EquipmentStatIterator it;
    game_function<D1_GAME_ABI void(EquipmentStatIterator*, const uint64_t*, const uint32_t*, uint8_t)>(
        kEquipmentStatIteratorBegin)(&it, equipment, mask, header[2]);
    if (it.valid) {
        do {
            bool skip = false;
            for (int32_t k = 0; k < excluded->count; ++k)
                if (it.slot == excluded->slots[k]) {
                    skip = true;
                    break;
                }
            if (!skip) {
                const void* definition;
                const uint8_t* item;
                if (game_function<D1_GAME_ABI bool(EquipmentStatIterator*)>(kEquipmentStatIteratorHasItem)(&it)) {
                    const void* entry =
                        game_function<D1_GAME_ABI const void*(EquipmentStatIterator*)>(kEquipmentStatIteratorEntry)(&it);
                    item = game_function<D1_GAME_ABI const uint8_t*(void*, const void*)>(kItemResolve)(items, entry);
                    if (item == nullptr) goto next;
                    void* defs = definitions_manager();
                    definition = virtual_at<D1_GAME_ABI const void*(void*, uint32_t)>(defs, kDefinitionsItem)(
                        defs, *reinterpret_cast<const uint16_t*>(item + kItemDefinitionIndex));
                } else {
                    void* defs = definitions_manager();
                    auto* lookup = virtual_at<D1_GAME_ABI const void*(void*, uint32_t)>(defs, kDefinitionsItem);
                    // 00269540 zero-extends the u16 itself; the caller passes EAX on as it is.
                    const uint32_t index =
                        game_function<D1_GAME_ABI uint32_t(EquipmentStatIterator*)>(kEquipmentStatIteratorDefinition)(&it);
                    definition = lookup(defs, index);
                    item = nullptr;
                }
                if (definition != nullptr) {
                    const int32_t factor = game_function<D1_GAME_ABI int32_t(const void*, uint32_t, void*)>(
                        kDefinitionStatFactor)(definition, stat, stat_context);
                    const int32_t value =
                        game_function<D1_GAME_ABI int32_t(const void*, const uint8_t*, uint32_t, uint32_t, const void*)>(
                            kItemStatValue)(definition, item, stat, flag, nullptr);
                    total = int32_t(uint32_t(total) + uint32_t(value) * uint32_t(factor));
                }
            }
        next:
            game_function<D1_GAME_ABI void(EquipmentStatIterator*)>(0x00269300)(&it);
        } while (it.valid);
    }
    game_function<D1_GAME_ABI void(void*, uint32_t, int32_t, int32_t*, const void*)>(kStatTotalAdjust)(
        stat_context, stat, total, &total, nullptr);
    return total;
}
D1_FAITHFUL(002661e0, equipment_stat_total);

}  // namespace d1::spasaha
