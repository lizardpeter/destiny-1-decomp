// The command lists' memory and labels (include/engine/gfx/command_memory.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/command_memory.h"

#include <cstring>

namespace d1::engine::gfx {
namespace {
void report(uint64_t message) {
    const char* m = &image_global<const char>(message);
    if (auto* hook = image_global<void (*)(int, const char*, ...)>(0x01a231f0)) {
        hook(0, m);
        return;
    }
    game_function<void(const char*, ...)>(0x0005c750)(m);
    __builtin_trap();  // (the original writes to address 1)
}
void set_buffer(void* buffer, uint64_t memory, uint32_t bytes, void* grow, void* user) {
    game_function<D1_GAME_ABI void(void*, uint64_t, uint32_t, void*, void*)>(0x00f7d2f0)(buffer, memory, bytes, grow, user);
}
template <class T>
void put(void* base, uint32_t at, T v) { std::memcpy(static_cast<uint8_t*>(base) + at, &v, sizeof v); }
template <class T>
T get(const void* base, uint32_t at) { T v; std::memcpy(&v, static_cast<const uint8_t*>(base) + at, sizeof v); return v; }
}  // namespace

D1_GAME_ABI void ordering_init(OrderingSystem* o, uint32_t bytes) {
    void* pool = game_function<D1_GAME_ABI void*(uint64_t)>(0x012aacb0)(0x50);  // (operator new)
    game_function<D1_GAME_ABI void(void*)>(0x0006b100)(pool);
    o->pool = pool;
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t)>(0x0006b150)(pool, kCommandBlockBytes, bytes);
    game_function<D1_GAME_ABI void(OrderingSystem*, void*, uint32_t)>(0x007ef560)(o, o->pool, 0);
    void* memory = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b49b0)(bytes, 0xE);
    if (memory == nullptr) report(0x016606df);  // "Failed to allocate command buffer memory"
    game_function<D1_GAME_ABI void(void*, uint32_t, void*)>(0x0006b190)(o->pool, bytes, memory);
}
D1_FAITHFUL(007ef7d0, ordering_init);

D1_GAME_ABI void ordering_list_memory(OrderingSystem* o, GfxContext** context) {
    auto block = game_function<D1_GAME_ABI uint64_t(OrderingSystem*, uint32_t, uint32_t, GfxContext*)>(0x007ef8b0);
    void* grow = &image_global<uint8_t>(0x007efa80);
    uint64_t memory = block(o, kCommandBlockBytes, 0x80, context[1]);  // (the word after the context: the device's record)
    set_buffer(*context, memory, kCommandBlockBytes, grow, context);
    put(*context, 0xC88, get<uint64_t>(*context, 0));
    put(*context, 0xCA0, memory + kCommandBlockBytes);
    memory = block(o, kCommandBlockBytes, 0x80, context[1]);
    set_buffer(reinterpret_cast<uint8_t*>(*context) + 0x80, memory, kCommandBlockBytes, grow, context);
    put(*context, 0xC98, get<uint64_t>(*context, 0x80));
    put(*context, 0xCB0, memory + kCommandBlockBytes);
}
D1_FAITHFUL(007ef9c0, ordering_list_memory);

D1_GAME_ABI void ordering_end_label(OrderingSystem* o, uint32_t flush, uint32_t slot, CmdListRecord* record, GfxContext* context) {
    ListLabel* label = &o->labels[slot];
    label->block = get<int32_t>(record, 8);
    const int32_t value = label->value - 0x80000;
    game_function<D1_GAME_ABI void(void*, CmdListRecord*)>(0x0006b0c0)(o->pool, record);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    label->value = value;
    if (flush == 1)
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, volatile int32_t*, uint32_t, int64_t, uint32_t, uint32_t)>(0x00f80c90)(
            context, 4, 0, o->reached, 1, int64_t(uint32_t(value)), 0, 0);
}
D1_FAITHFUL(007ef3a0, ordering_end_label);

D1_GAME_ABI void ordering_retire_oldest(OrderingSystem* o) {
    auto load = game_function<D1_GAME_ABI uint32_t(void*)>(0x00057e60);
    const uint32_t oldest = load(o->shared + 8);
    ListLabel* const labels = o->labels;
    load(o->shared + 0xc);
    ListLabel* const label = &labels[oldest];
    const int32_t value = label->value;
    while (int32_t(uint32_t(*o->reached) - uint32_t(value)) < 0) {
        game_function<D1_GAME_ABI int32_t(uint32_t)>(0x012ab3b0)(30);  // sceKernelUsleep
        if (o->waits_to_report != 0) --o->waits_to_report;
    }
    const uint32_t next = oldest + 1 < kOrderingLabels ? oldest + 1 : 0;
    if (!game_function<D1_GAME_ABI bool(void*, uint32_t, uint32_t)>(0x00057fb0)(o->shared + 8, next, oldest)) return;  // (another thread did it)
    const int32_t block = label->block;
    if (block == kLabelFreed) report(0x0166062c);  // "Found invalid command buffer index"
    label->value = 0, label->block = kLabelFreed;
    game_function<D1_GAME_ABI void(void*, int32_t)>(0x0006aef0)(o->pool, block);
}
D1_FAITHFUL(007ef180, ordering_retire_oldest);

D1_GAME_ABI bool worker_device_init(GfxDevice* device, GfxGlobals* globals) {
    device->globals = globals;
    put(device, 0x28, uint32_t(1));
    const uint32_t bytes = game_function<D1_GAME_ABI uint32_t()>(0x00f8a990)();
    void* memory = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b48f0)(bytes, 0xE);
    auto init = game_function<D1_GAME_ABI void(GfxContext*, void*, void*, uint32_t, uint64_t, uint64_t, uint64_t, uint32_t)>(0x00f8eba0);
    for (int i = 0; i < 2; ++i)
        init(&device->contexts[i], memory, get<void*>(globals, i ? 0x10 : 0x08), get<uint32_t>(globals, 0x18), 0, 0, 0, 0);
    __atomic_exchange_n(reinterpret_cast<int32_t*>(&device->state_10), 1, __ATOMIC_SEQ_CST);
    return true;
}
D1_FAITHFUL(007e5d50, worker_device_init);

}  // namespace d1::engine::gfx
