// FILE ASYNC IO read completion, sweep and fill. Names and path inferred (records/names.tsv).
// The namespace keeps the reconstructed entries separate from the service loop's inline calls.
#include <cstring>

#include "engine/io/file_async.h"
#include "engine/io/file_platform.h"

namespace d1::engine::slots {
namespace {
// The generic file request, followed by the callback fields used by the block reader.
struct BlockRequest {
    FileRequest base;
    uint8_t unknown_98[0x10];
    uint64_t callback;
    uint64_t context;

    FileAsyncBlock block() const {
        FileAsyncBlock b;
        std::memcpy(&b, base.unknown_32 + 2, sizeof(b));
        return b;
    }

    int32_t priority() const {
        int32_t value;
        std::memcpy(&value, base.unknown_32 + 0x22, sizeof(value));
        return value;
    }

    bool cancelled() const {
        uint32_t value;
        std::memcpy(&value, base.unknown_6c, sizeof(value));
        return value != 0;
    }
};
static_assert(offsetof(FileRequest, unknown_32) + 2 == 0x34 && offsetof(FileRequest, unknown_6c) == 0x6c);
static_assert(offsetof(BlockRequest, callback) == 0xa8 && offsetof(BlockRequest, context) == 0xb0);

using Read = D1_GAME_ABI uint32_t(float, uint32_t, uint64_t, uint32_t, uint32_t, int32_t, uint64_t, uint64_t);
using Finish = D1_GAME_ABI void(uint64_t, uint32_t, bool, int32_t);
using Move = D1_GAME_ABI void(void*, uint32_t, uint16_t*, IndexChain*);
using Remove = D1_GAME_ABI void(void*, uint32_t, void*);
using Copy = D1_GAME_ABI void*(void*, const void*, uint64_t);

void* queue() { return &image_global<uint8_t>(kFileRequestQueue); }
BlockRequest& request(uint16_t id) {
    return *game_function<D1_GAME_ABI BlockRequest*(uint64_t)>(0x0007c280)(id);
}
uint16_t next(uint16_t id) {
    return image_global<IndexListPool*>(kFileRequestPool)->links()[id].next;
}

void issue_read(FileAsyncSlot& slot) {
    auto& w = slot.work;
    auto& p = slot.progress;
    p.result = 1;
    p.unknown_a0 = 0;
    p.unknown_98 = 0;
    const uint32_t aligned = (w.block.size + 0x7ffu) & ~0x7ffu;
    const uint64_t callback = kImageBase + 0x000815c0;
    p.read_request = uint16_t(game_function<Read>(0x00083d40)(
        0.0f, uint32_t(w.file), uintptr_t(slot.read_data), w.block.offset, aligned, w.priority,
        callback, uintptr_t(&slot)));
    slot.state = 2;
    game_function<D1_GAME_ABI void()>(0x00082a70)();
}

void finish_or_retry(FileAsyncSlot& slot) {
    auto& w = slot.work;
    auto& p = slot.progress;
    if (p.result != 2 && p.retries < 4) {
        file_async_clear_counter(slot);
        w.jobs[1] = {0, kNoNode, 0};
        w.jobs[0] = {0, kNoNode, 0};
        slot.state = 1;
        p.result = 1;
        ++p.retries;
        p.read_request = kNoNode;
        return;
    }
    while (w.requests.head != kNoNode) {
        const uint16_t id = w.requests.head;
        // 0007ffb0 forwards ECX, the saved result, as the sixth argument of 0007e090.
        game_function<Finish>(0x0007ffb0)(id, 4, p.result == 2, p.result);
        game_function<Remove>(0x0007bf60)(queue(), id, &w.requests);
    }
    slot.state = 5;
}

void cancel(FileAsyncDevice& d, uint16_t id, BlockRequest& r) {
    game_function<D1_GAME_ABI void(uint64_t, BlockRequest*, uint32_t)>(0x0007d050)(id, &r, 4);
    game_function<Remove>(0x0007bf60)(queue(), id, &d.pending_head);
}

void gather(FileAsyncDevice& d, FileAsyncSlot& slot, uint16_t* pending) {
    auto& w = slot.work;
    uint16_t id = d.pending_head;
    while (id != kNoNode) {
        auto& r = request(id);
        if (r.cancelled()) {
            cancel(d, id, r);
            // This path reads the link *after* the queue operation.
            id = next(id);
        } else {
            if (r.base.file != w.file || r.block().offset != w.block.offset) break;
            const uint16_t following = next(id);
            game_function<Move>(0x0007bf30)(queue(), id, pending, &w.requests);
            id = following;
        }
    }
    slot.progress.destination_count = w.requests.count;
    uint32_t i = 0;
    for (id = w.requests.head; id != kNoNode; id = next(id)) {
        const auto& r = request(id).base;
        slot.progress.destinations[i++] = {r.destination, r.size, uint32_t(r.base)};
    }
}
}  // namespace

D1_GAME_ABI void file_async_read_completed(uint16_t id, FileAsyncSlot* slot, int32_t result) {
    auto& p = slot->progress;
    if (p.result == 1) p.result = result;
    if (result != 2) {
        finish_or_retry(*slot);
        return;
    }

    const auto& r = request(id);
    const auto& b = r.base;
    if (b.done < b.size) {
        // B0329: on a short read both positions advance by the requested size, not the delivered count.
        game_function<Read>(0x00083d40)(0.0f, uint32_t(b.file), uintptr_t(b.destination) + b.size,
            uint32_t(b.base) + b.size, b.size - b.done, r.priority(), r.callback, r.context);
        return;
    }
    if (slot->work.block.flags & 1) {
        slot->state = 3;
        return;
    }
    for (uint32_t i = 0; i < p.destination_count; ++i) {
        const auto& dest = p.destinations[i];
        game_function<Copy>(0x012aa7c0)(dest.data, slot->read_data + dest.offset, dest.size);
    }
    slot->state = 4;
}
D1_FAITHFUL(000815c0, file_async_read_completed);

D1_GAME_ABI bool file_async_advance_slots(FileAsyncDevice* d) {
    if (!d->count) return false;
    int i = d->head;
    while (i != -1) {
        auto& slot = d->slots[i];
        switch (slot.state) {
        case 1:
            // B0330: only exactly one outstanding pause stops this sweep.
            if (__atomic_load_n(&d->pause_count, __ATOMIC_RELAXED) == 1) return false;
            issue_read(slot);
            break;
        case 2:
            break;
        case 3:
            // B0208: when no buffer is available, move on without a second pass here.
            if (game_function<D1_GAME_ABI bool(FileAsyncSlot*)>(0x00081800)(&slot)) continue;
            break;
        case 4:
            finish_or_retry(slot);
            continue;
        case 5:
            if (d->count && i == d->head) {
                file_async_reset_slot(slot);
                if (!d->count) return false;
                d->head = (d->head + 1) % d->slot_capacity;
                if (--d->count == 0) return false;
                i = d->head;
                continue;
            }
            break;
        default:
            continue;  // 00081d77: an invalid active state leaves the index unchanged.
        }

        const int distance = (i - d->head + d->slot_capacity) % d->slot_capacity;
        if (distance < 0 || distance >= d->count - 1) break;
        i = (i + 1) % d->slot_capacity;
    }
    return false;
}
D1_FAITHFUL(00081d20, file_async_advance_slots);

D1_GAME_ABI bool file_async_fill_slots(FileAsyncDevice* d) {
    if (d->count == d->slot_capacity) return false;
    // The source list passed to the move helper comes through a relocated device pointer.
    auto* pending = &image_global<FileAsyncDevice*>(0x01a1f1a0)->pending_head;
    while (d->count != d->slot_capacity && d->pending_count != 0) {
        const uint16_t id = d->pending_head;
        if (id == kNoNode) continue;
        auto& r = request(id);
        if (r.cancelled()) {
            cancel(*d, id, r);
            continue;
        }
        auto& slot = d->slots[(d->head + d->count) % d->slot_capacity];
        ++d->count;
        slot.work.block = r.block();
        slot.work.context = r.context;
        slot.state = 1;
        slot.work.file = r.base.file;
        slot.work.priority = r.priority();
        game_function<Move>(0x0007bf30)(queue(), id, pending, &slot.work.requests);
        gather(*d, slot, pending);
        issue_read(slot);
    }
    return false;
}
D1_FAITHFUL(00082140, file_async_fill_slots);

}  // namespace d1::engine::slots
