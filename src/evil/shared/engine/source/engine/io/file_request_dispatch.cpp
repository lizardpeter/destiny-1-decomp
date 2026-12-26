// FILE ASYNC IO scheduler and per-request dispatch. Proposed path and names (records/names.tsv).
#include <cstring>

#include "engine/io/file_async.h"
#include "engine/io/file_buffer_manager.h"

namespace d1::engine {
namespace {
FileRequestQueue& queue() { return image_global<FileRequestQueue>(kFileRequestQueue); }
FileRequestEntry& request(uint32_t id) { return *queue().pool->item<FileRequestEntry>(id); }
FileBufferManager& manager() { return image_global<FileBufferManager>(kFileBufferManager); }

bool busy(const FileRequest& r) {
    auto value = __atomic_load_n(&r.busy, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return value != 0;
}

bool waiting(const FileRequest& r) {
    return !r.flags.completed && r.metadata.unknown_58 == 1 && !busy(r);
}

bool transfer(const FileRequest& r) { return r.metadata.type == 5 || r.metadata.type == 6; }

using Action = D1_GAME_ABI void();
using Move = D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t);
using Recycle = D1_GAME_ABI void(FileRequestQueue*, uint64_t, IndexChain*);
using Enter = D1_GAME_ABI void(void*, uint32_t);
using Leave = D1_GAME_ABI void(void*);

FileAsyncDevice* device() {
    return game_function<D1_GAME_ABI FileAsyncDevice*()>(0x00081b80)();
}

void recycle_finished(FileRequestQueue& q) {
    auto* pool = q.pool;
    auto recycle = game_function<Recycle>(0x0007bfd0);
    for (uint16_t id = q.finished.tail; id != kNoNode;) {
        const uint16_t previous = pool->links()[id].previous;
        if (request(id).base.metadata.unknown_58 == 0) recycle(&q, id, &q.finished);
        id = previous;
    }
    pool = q.pool;
    for (uint16_t id = q.finished.tail; id != kNoNode && q.pool->free_nodes.count < 25;) {
        const uint16_t previous = pool->links()[id].previous;
        recycle(&q, id, &q.finished);
        id = previous;
    }
}

bool work_queued(const FileRequestQueue& q) {
    for (const auto& group : q.groups)
        for (const auto& priority : group)
            if (int32_t(priority.count) > 0) return true;
    return false;
}
}  // namespace

D1_GAME_ABI bool file_request_ready(uint32_t id) {
    auto& r = request(id).base;
    switch (r.metadata.type) {
    case 1: {
        const auto handle = file_location_handle(*file_object(&r));
        if (handle != -1) {
            if (auto* loc = file_location(handle)) {
                const bool blocked = loc->handle != -1 &&
                    game_function<D1_GAME_ABI int32_t(int32_t)>(0x000b7bc0)(loc->handle) != 3;
                if (loc->state == 1 || blocked) return false;
            }
        }
        return waiting(r);
    }
    case 2:
    case 3: {
        auto* file = file_object(&r);
        if (!waiting(r)) return false;
        static_assert(offsetof(FileObject, unknown_0c) + 4 == 0x10);
        uint32_t count;
        std::memcpy(&count, file->unknown_0c + 4, sizeof(count));
        return count == 0;
    }
    case 5: {
        const auto* file = file_object(&r);
        return r.identity.unknown_00 != 1 && waiting(r) && file->state != 1 && manager().pool.free_nodes.count != 0;
    }
    case 6: {
        const auto* file = file_object(&r);
        return waiting(r) && file->state != 1;
    }
    case 9: return true;
    case 11: return waiting(r);
    default: return false;
    }
}
D1_FAITHFUL(0007d070, file_request_ready);

D1_GAME_ABI void file_request_dispatch(uint32_t id) {
    auto& entry = request(id);
    auto& r = entry.base;
    if (busy(r) || r.flags.completed) return;
    const uint32_t category = game_function<D1_GAME_ABI uint32_t(FileRequestEntry*)>(0x0007fec0)(&entry);
    const auto group = file_transfer_group(category);
    if (transfer(r)) {
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        auto old = __atomic_load_n(&r.busy, __ATOMIC_RELAXED);
        while (!__atomic_compare_exchange_n(&r.busy, &old, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
    }
    auto& q = queue();
    auto& m = request(id).base.metadata;
    const auto index = uint16_t(id);
    game_function<Move>(0x00077410)(q.pool, &q.groups[m.group][m.priority], &q.active, index);
    if (transfer(r)) ++file_transfer_count(manager(), group);  // B0348: includes the fallback word.

    using Start = D1_GAME_ABI void(uint32_t);
    switch (r.metadata.type) {
    case 1: game_function<Start>(0x0007e710)(index); break;
    case 2: game_function<Start>(0x0007e9b0)(index); break;
    case 3: game_function<Start>(0x0007f3e0)(index); break;
    case 5:
        if (r.identity.unknown_00 == 2) game_function<D1_GAME_ABI void(uint64_t)>(0x0007ee40)(index);
        else if (r.identity.unknown_00 == 3) game_function<Start>(0x0007eca0)(index);
        break;
    case 6: game_function<Start>(0x0007f280)(index); break;
    case 9: game_function<Start>(0x0007dff0)(index); break;
    case 11: game_function<Start>(0x0007eb30)(index); break;
    }
}
D1_FAITHFUL(0007d370, file_request_dispatch);

D1_GAME_ABI void file_request_pump() {
    uint64_t guard;
    game_function<Enter>(0x000f2e30)(&guard, image_global<uint32_t>(0x01ac4f18));
    auto& q = queue();
    constexpr int priorities[] = {4, 3, 2, 5, 1, 0};
    do {
        game_function<Action>(0x0007c450)();
        for (int p : priorities) game_function<D1_GAME_ABI bool(int32_t)>(0x0007cf20)(p);
        game_function<D1_GAME_ABI bool(FileAsyncDevice*)>(0x00081cd0)(device());
        game_function<Action>(0x000b8ab0)();
        recycle_finished(q);
    } while (work_queued(q) && !q.active.count &&
             !game_function<D1_GAME_ABI bool(FileAsyncDevice*)>(0x000824a0)(device()));
    game_function<Leave>(0x000f2e70)(&guard);
}
D1_FAITHFUL(0007d580, file_request_pump);

D1_GAME_ABI uint32_t file_request_category(FileRequestEntry* entry) {
    const auto& r = entry->base;
    auto handle = r.identity.unknown_04;
    if (handle == -1) {
        if (r.file == -1) return 0;
        handle = file_location_handle(*file_object(&r));
        if (handle == -1) return 0;
    }
    return file_location(handle)->category;
}
D1_FAITHFUL(0007fec0, file_request_category);

D1_GAME_ABI void file_reset_closed_state(FileObject* file) {
    uint64_t guard;
    game_function<Enter>(0x000f2e30)(&guard, image_global<uint32_t>(kFileDeviceLock));
    if (uint32_t(file->state) - 4 < 3) {
        file->state = 15;
        file->handle = 0;
    }
    const int32_t handle = file_location_handle(*file);
    if (handle != -1) {
        auto* loc = file_location(handle);
        if (uint32_t(loc->state) - 4 < 2) loc->state = 15;
    }
    game_function<Leave>(0x000f2e70)(&guard);
}
D1_FAITHFUL(0007ffd0, file_reset_closed_state);

}  // namespace d1::engine
