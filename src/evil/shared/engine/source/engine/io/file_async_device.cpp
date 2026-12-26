// FILE ASYNC IO device and ring lifetime. Proposed names and path (records/names.tsv).
#include <cstring>

#include "engine/io/file_async.h"
#include "engine/io/file_platform.h"

namespace d1::engine {
namespace {
using Action = D1_GAME_ABI void();
using DeviceAction = D1_GAME_ABI void(FileAsyncDevice*);
using Allocate = D1_GAME_ABI uint8_t*(uint16_t, int32_t, uint64_t, int32_t, const char*, uint16_t*);
using InitBuffer = D1_GAME_ABI void(uint8_t*, const void*);
using CreateQueue = D1_GAME_ABI uint32_t(const void*, const char*, uint32_t);

FileAsyncDevice* device() { return &image_global<FileAsyncDevice>(kFileAsyncDevice); }
void* queue() { return &image_global<uint8_t>(kFileRequestQueue); }

uint8_t* storage(uint64_t size, uint64_t label, uint16_t& id) {
    return game_function<Allocate>(0x000af600)(0xffff, 1, size, 3, &image_global<char>(label), &id);
}

int32_t next_slot(const FileAsyncDevice& d, int32_t i) {
    const int32_t distance = (i - d.head + d.slot_capacity) % d.slot_capacity;
    if (distance < 0 || distance >= d.count - 1) return -1;
    return (i + 1) % d.slot_capacity;
}

bool read_finished(const FileRequest& r) {
    static_assert(offsetof(FileRequest, unknown_6c) + 4 == 0x70);
    uint32_t completed;
    std::memcpy(&completed, r.unknown_6c + 4, sizeof(completed));
    return completed != 0;
}
}  // namespace

D1_GAME_ABI void file_async_device_init() {
    game_function<DeviceAction>(0x00081160)(device());
    game_function<Action>(0x000f6810)();
    game_function<D1_GAME_ABI uint32_t()>(0x00082920)();
    game_function<Action>(0x000f6550)();
}
D1_FAITHFUL(00081140, file_async_device_init);

D1_GAME_ABI void file_async_device_create(FileAsyncDevice* d) {
    game_function<D1_GAME_ABI void(void*, uint16_t*)>(0x0007bed0)(queue(), &d->pending_head);
    auto expected = __atomic_load_n(&d->pause_count, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&d->pause_count, &expected, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}

    auto* data = storage(0x100000, 0x0160fe89, d->pools.data_id);
    d->pools.data = data;
    for (int i = 0; i < 4; ++i)
        game_function<D1_GAME_ABI void(FileAsyncSlot*, uint8_t*)>(0x000813e0)(&d->slots[i], data + 0x40000 * i);
    d->pools.buffers = storage(0x100, 0x0160fe89, d->pools.buffers_id);
    for (auto& p : d->read_buffers) p = nullptr;
    for (int i = 0; i < 2; ++i) {
        game_function<InitBuffer>(0x0006be40)(d->pools.buffers + 0x80 * i, &image_global<uint8_t>(0x00080d00));
        d->read_buffers[i] = d->pools.buffers + 0x80 * i;
    }
    game_function<Action>(0x0006bb50)();
    d->enabled = 1;
    if (game_function<D1_GAME_ABI bool()>(0x000fc810)()) {
        auto register_job = game_function<CreateQueue>(0x000f97b0);
        d->job_queues[0] = register_job(&image_global<uint8_t>(0x00080e20), &image_global<char>(0x0160feac), 0);
        d->job_queues[1] = register_job(&image_global<uint8_t>(0x00080dc0), &image_global<char>(0x0160fec2), 0);
    }
}
D1_FAITHFUL(00081160, file_async_device_create);

D1_GAME_ABI void file_async_device_dispose() {
    game_function<DeviceAction>(0x00081300)(device());
}
D1_FAITHFUL(000812f0, file_async_device_dispose);

D1_GAME_ABI void file_async_device_destroy(FileAsyncDevice* d) {
    if (!d->enabled) return;
    game_function<Action>(0x0006bb60)();
    d->enabled = 0;
    d->job_queues[0] = d->job_queues[1] = 0xffffffff;
    auto release = game_function<D1_GAME_ABI void(uint16_t)>(0x000af8f0);
    release(d->pools.data_id);
    d->pools.data_id = 0xffff;
    d->pools.data = nullptr;
    for (auto& p : d->read_buffers) {
        if (!p) continue;
        game_function<D1_GAME_ABI void(void*)>(0x0006bfd0)(p);
        p = nullptr;
    }
    release(d->pools.buffers_id);
    d->pools.buffers_id = 0xffff;
    // B0325: no releases here for the slots' destination arrays. The +0x318 pointer also stays set.
}
D1_FAITHFUL(00081300, file_async_device_destroy);

D1_GAME_ABI void file_async_slot_init(FileAsyncSlot* s, uint8_t* data) {
    s->work.context = 0;
    s->progress.destination_count = 0;
    s->progress.unknown_a0 = 0;
    s->progress.unknown_98 = 0;
    s->read_data = data;
    file_async_clear_counter(*s);
    s->work.requests = {0xffff, 0xffff, 0};
    s->buffer = nullptr;
    auto* array = storage(0x4000, 0x0160fde1, s->progress.destinations_id);
    s->progress.destinations = reinterpret_cast<FileAsyncDestination*>(array);
    file_async_reset_slot(*s);
}
D1_FAITHFUL(000813e0, file_async_slot_init);

D1_GAME_ABI FileAsyncDevice* file_async_device() { return device(); }
D1_FAITHFUL(00081b80, file_async_device);

D1_GAME_ABI bool file_async_reads_complete(FileAsyncDevice* d) {
    if (!d->enabled || !d->count) return true;
    for (int i = d->head; i != -1; i = next_slot(*d, i)) {
        const auto& slot = d->slots[i];
        auto* request = game_function<D1_GAME_ABI FileRequest*(uint16_t)>(0x0007d7f0)(slot.progress.read_request);
        if (request && !read_finished(*request)) return false;
        const auto& job = slot.work.jobs[1];
        if (job.index != 0xffff) {
            uint64_t handle;
            std::memcpy(&handle, &job, sizeof(handle));
            if (!game_function<D1_GAME_ABI bool(uint64_t)>(0x000fba50)(handle)) return false;
        }
    }
    return true;
}
D1_FAITHFUL(00081ba0, file_async_reads_complete);

D1_GAME_ABI uint16_t file_async_reserve_request(FileAsyncDevice* d) {
    if (!d->enabled) return 0xffff;
    using Reserve = D1_GAME_ABI uint16_t(void*, int32_t, uint16_t*);
    return game_function<Reserve>(0x0007bf10)(queue(), 5, &d->pending_head);
}
D1_FAITHFUL(00081c90, file_async_reserve_request);

D1_GAME_ABI bool file_async_has_decompression(FileAsyncDevice* d) {
    if (!d->count) return false;
    for (int i = d->head; i != -1; i = next_slot(*d, i))
        if (d->slots[i].state == 3) return true;
    return false;
}
D1_FAITHFUL(000824a0, file_async_has_decompression);

D1_GAME_ABI void file_async_pause_reads() {
    __atomic_fetch_add(&device()->pause_count, 1u, __ATOMIC_SEQ_CST);
}
D1_FAITHFUL(00082520, file_async_pause_reads);

D1_GAME_ABI void file_async_resume_reads() {
    __atomic_fetch_sub(&device()->pause_count, 1u, __ATOMIC_SEQ_CST);
}
D1_FAITHFUL(00082530, file_async_resume_reads);

D1_GAME_ABI bool file_async_reads_pending() {
    return !game_function<D1_GAME_ABI bool(FileAsyncDevice*)>(0x00081ba0)(device());
}
D1_FAITHFUL(00082540, file_async_reads_pending);

}  // namespace d1::engine
