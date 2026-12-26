// Completion of direct, buffered and write requests. Proposed path and names (records/names.tsv).
#include "engine/io/file_async.h"
#include "engine/io/file_buffer_manager.h"

namespace d1::engine {
namespace {
using Complete = D1_GAME_ABI void(uint32_t, int32_t, uint32_t);
using Buffered = D1_GAME_ABI void(uint64_t, int32_t, int64_t);
using Finish = D1_GAME_ABI void(uint64_t, uint32_t, uint64_t, uint32_t, uint32_t, uint32_t);
using Result = D1_GAME_ABI void(const FileRequest*, int32_t*, int32_t*);
using Move = D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t);
using Release = D1_GAME_ABI uint32_t(IndexListPool*, IndexChain*, uint64_t);

FileRequestQueue& queue() { return image_global<FileRequestQueue>(kFileRequestQueue); }
FileBufferManager& buffers() { return image_global<FileBufferManager>(kFileBufferManager); }

void clear(int32_t& flag) {
    auto old = __atomic_load_n(&flag, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&flag, &old, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
}

void finish(uint64_t id, bool ok, uint32_t error) {
    game_function<Finish>(0x0007e090)(uint16_t(id), 2, ok, 0, 2, error);
}

bool short_read(const FileRequest& r, int32_t status) {
    return game_function<D1_GAME_ABI bool(const FileRequest*, int32_t)>(0x00080570)(&r, status);
}

bool read_succeeded(int32_t status) {
    return status == image_global<int32_t>(0x015b4dbc) || status == image_global<int32_t>(0x015b4dc4);
}

uint32_t error_code(int32_t status) {
    return game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x00080820)(uint32_t(status));
}

void requeue(uint64_t id, FileRequest& r, const FileObject& file) {
    r.metadata.unknown_58 = 1;
    clear(r.flags.completed);
    const auto handle = file_location_handle(file);
    const auto category = handle == -1 ? 0u : file_location(handle)->category;
    auto& m = buffers();
    --file_transfer_count(m, file_transfer_group(category));
    game_function<Release>(0x00077290)(&m.pool, &m.active, r.buffer);
    r.buffer = kNoNode;
    auto& q = queue();
    auto& md = q.pool->item<FileRequestEntry>(id)->base.metadata;
    game_function<Move>(0x00077390)(q.pool, &q.active, &q.groups[md.group][md.priority], uint16_t(id));
}

void poll_one(uint16_t id, FileRequest& r, int32_t success) {
    const auto busy = __atomic_load_n(&r.busy, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (busy || r.metadata.unknown_58 != 1 || uint32_t(r.metadata.type) - 5 > 1) return;
    int32_t count, status;
    game_function<Result>(0x00080a20)(&r, &count, &status);
    if (game_function<D1_GAME_ABI bool(int32_t, int32_t)>(0x00080a30)(count, status)) status = success;
    else if (!game_function<D1_GAME_ABI bool(int32_t)>(0x00080950)(status)) return;
    if (r.metadata.type == 6) game_function<Complete>(0x0007ca10)(id, status, uint32_t(count));
    else if (r.metadata.type == 5) {
        // EDX zero-extends to RDX for the buffered reader's 64-bit signed test.
        if (r.identity.unknown_00 == 2) game_function<Buffered>(0x0007c730)(id, status, uint32_t(count));
        else if (r.identity.unknown_00 == 3) game_function<Complete>(0x0007c600)(id, status, uint32_t(count));
    }
}
}  // namespace

D1_GAME_ABI void file_request_poll() {
    auto& q = queue();
    auto id = q.active.head;
    if (id == kNoNode) return;
    const auto success = image_global<int32_t>(0x015b4dbc);
    while (id != kNoNode) {
        const auto following = q.pool->links()[id].next;
        poll_one(id, q.pool->item<FileRequestEntry>(id)->base, success);
        id = following;
    }
}
D1_FAITHFUL(0007c450, file_request_poll);

D1_GAME_ABI void file_request_complete_direct(uint32_t id, int32_t status, uint32_t count) {
    auto& r = queue().pool->item<FileRequestEntry>(id)->base;
    auto* file = file_object(&r);
    r.done += count;
    if (short_read(r, status)) finish(id, false, 13);
    else if (read_succeeded(status)) finish(id, true, 2);
    else finish(id, false, error_code(status));
    clear(file->busy);
}
D1_FAITHFUL(0007c600, file_request_complete_direct);

D1_GAME_ABI void file_request_complete_buffered(uint64_t id, int32_t status, int64_t count) {
    auto& r = queue().pool->item<FileRequestEntry>(id)->base;
    auto* file = file_object(&r);
    const uint32_t remaining = r.done < r.size ? r.size - r.done : 0;
    if (count > 0) {
        auto& b = *buffers().pool.item<FileBuffer>(r.buffer);
        b.handle = int32_t(file->handle);
        b.offset = r.read_offset;
        b.count = int32_t(count);
        const uint32_t start = uint32_t(r.base) + r.done;
        const uint32_t skip = start > r.read_offset ? start - r.read_offset : 0;
        // B0354: subtraction wraps if the operation returned fewer bytes than the alignment prefix.
        const uint32_t available = uint32_t(count) - skip;
        const uint32_t n = available < remaining ? available : remaining;
        game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(
            r.destination + r.done, b.data + skip, n);
        r.done += n;
    }
    if (short_read(r, status)) finish(id, false, 13);
    else if (!read_succeeded(status)) finish(id, false, error_code(status));
    else if (r.done < r.size && !r.flags.cancelled) requeue(id, r, *file);
    else finish(id, true, r.flags.cancelled ? 3 : 2);
    clear(file->busy);
}
D1_FAITHFUL(0007c730, file_request_complete_buffered);

D1_GAME_ABI void file_request_complete_write(uint32_t id, int32_t status, uint32_t count) {
    auto* slot = queue().pool->item<FileRequestEntry>(id);
    if (!slot) return;
    auto& r = slot->base;
    auto* file = file_object(&r);
    const bool ok = status == image_global<int32_t>(0x015b4dbc);
    if (ok) r.done += count;
    finish(id, ok, ok ? 2 : error_code(status));
    clear(file->busy);
}
D1_FAITHFUL(0007ca10, file_request_complete_write);

}  // namespace d1::engine
