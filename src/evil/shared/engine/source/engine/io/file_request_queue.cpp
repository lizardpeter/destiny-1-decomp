// Indexed file requests and their lists. Proposed names and path (records/names.tsv).
#include <cstring>

#include "engine/io/file_async.h"
#include "engine/io/file_request_queue.h"

namespace d1::engine {
namespace {
using InitPool = D1_GAME_ABI void(IndexListPool*, uint64_t, uint16_t, uint16_t, void*, IndexLink*);
using Allocate = D1_GAME_ABI FileRequestStorage*(uint16_t, int32_t, uint64_t, int32_t, const char*, uint16_t*);
using Append = D1_GAME_ABI uint32_t(IndexListPool*, bool, IndexChain*);
using Move = D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t);
using Release = D1_GAME_ABI uint32_t(IndexListPool*, IndexChain*, uint64_t);
using Finish = D1_GAME_ABI void(uint64_t, uint32_t, uint64_t, uint32_t, uint32_t, uint32_t);
constexpr IndexChain empty{kNoNode, kNoNode, 0};

void reset_lists(FileRequestQueue& q) {
    auto* storage = reinterpret_cast<FileRequestStorage*>(q.pool);
    game_function<InitPool>(0x00076d30)(q.pool, sizeof(FileRequestEntry), 1700, 0, storage->entries, storage->links);
    q.available = q.finished = q.active = empty;
    for (int i = 0; i < 6; ++i)
        for (auto& group : q.groups) group[i] = empty;
}

void clear_flag(int32_t& flag) {
    int32_t expected = __atomic_load_n(&flag, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&flag, &expected, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
}

FileRequestEntry* global_request(uint64_t id) {
    return image_global<IndexListPool*>(kFileRequestPool)->item<FileRequestEntry>(id);
}
}  // namespace

D1_GAME_ABI uint32_t file_error_wrap(uint32_t status) {
    return ((status | ((status >> 8) & 0x8000u)) << 16) + 0x10;
}
D1_FAITHFUL(0007ba40, file_error_wrap);

D1_GAME_ABI void file_request_queue_init(FileRequestQueue* q) {
    if (q->initialized) return;
    auto* storage = game_function<Allocate>(0x000af600)(
        0xffff, 1, sizeof(FileRequestStorage), 3, &image_global<char>(0x0160fd28), &q->allocation);
    q->pool = storage ? &storage->pool : nullptr;
    if (!storage) return;
    reset_lists(*q);
    q->reserved = game_function<D1_GAME_ABI uint16_t(IndexListPool*)>(0x00076f10)(q->pool);
    for (int i = 0; i < 750; ++i) game_function<Append>(0x00077100)(q->pool, true, &q->available);
    q->initialized = 1;
}
D1_FAITHFUL(0007bc20, file_request_queue_init);

D1_GAME_ABI void file_request_queue_dispose(FileRequestQueue* q) {
    if (!q->initialized) return;
    q->initialized = 0;
    reset_lists(*q);
    if (q->allocation != kNoNode) {
        game_function<D1_GAME_ABI void(uint16_t)>(0x000af8f0)(q->allocation);
        q->allocation = kNoNode;
    }
    // B0337: the allocation id is cleared, but the pool pointer and reserved index remain.
}
D1_FAITHFUL(0007bda0, file_request_queue_dispose);

D1_GAME_ABI FileRequestEntry* file_request_queue_at(FileRequestQueue* q, uint64_t id) {
    return q->pool->item<FileRequestEntry>(id);
}
D1_FAITHFUL(0007beb0, file_request_queue_at);

D1_GAME_ABI void file_request_chain_clear(FileRequestQueue*, IndexChain* chain) {
    *chain = empty;
}
D1_FAITHFUL(0007bed0, file_request_chain_clear);

D1_GAME_ABI uint16_t file_request_chain_allocate(FileRequestQueue* q, int32_t, IndexChain* chain) {
    // The incoming third argument survives the writes to RDI and ESI at 0007bf14.
    return uint16_t(game_function<Append>(0x00077100)(q->pool, true, chain));
}
D1_FAITHFUL(0007bf10, file_request_chain_allocate);

D1_GAME_ABI void file_request_chain_move(FileRequestQueue* q, uint32_t id, IndexChain* src, IndexChain* dest) {
    game_function<Move>(0x00077410)(q->pool, src, dest, uint16_t(id));
}
D1_FAITHFUL(0007bf30, file_request_chain_move);

D1_GAME_ABI void file_request_chain_finish(FileRequestQueue* q, uint32_t id, IndexChain* chain) {
    game_function<Move>(0x00077410)(q->pool, chain, &q->finished, uint16_t(id));
}
D1_FAITHFUL(0007bf60, file_request_chain_finish);

D1_GAME_ABI void file_request_recycle(FileRequestQueue* q, uint64_t id, IndexChain* chain) {
    auto& slot = *q->pool->item<FileRequestEntry>(id);
    auto& r = slot.base;
    if (r.metadata.type == 5 || r.metadata.type == 6)
        game_function<Release>(0x00077290)(q->pool, chain, uint16_t(id));
    else
        game_function<Move>(0x00077410)(q->pool, chain, &q->available, uint16_t(id));

    r.identity.unknown_04 = -1;
    r.file = -1;
    r.base = 0;
    r.size = r.done = 0;
    r.actual = -1;
    r.read_offset = r.read_end = 0;
    r.destination = nullptr;
    r.buffer = kNoNode;
    r.metadata.priority = r.metadata.unknown_58 = r.metadata.type = -1;
    r.metadata.group = 4;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    clear_flag(r.busy);
    clear_flag(r.flags.cancelled);
    r.metadata.retries = 0;
    std::memset(&r.operation, 0, sizeof(r.operation));
    clear_flag(r.flags.completed);
    r.status = image_global<int32_t>(0x015b4dcc);
    slot.timestamp = 0;
    slot.delay = 0.0f;
    slot.context = 0;
    slot.callback = 0;
}
D1_FAITHFUL(0007bfd0, file_request_recycle);

D1_GAME_ABI uint32_t file_request_group_count(FileRequestQueue* q, int32_t group, int32_t type) {
    return q->groups[group][type].count;
}
D1_FAITHFUL(0007c1c0, file_request_group_count);

D1_GAME_ABI uint32_t file_request_work_count(FileRequestQueue* q) {
    uint32_t total = 0;
    for (auto& group : q->groups)
        for (auto& chain : group) total += chain.count;
    return total + uint32_t(image_global<FileAsyncDevice>(kFileAsyncDevice).pending_count);
}
D1_FAITHFUL(0007c1e0, file_request_work_count);

D1_GAME_ABI FileRequestEntry* file_request_at(uint64_t id) {
    return global_request(id);
}
D1_FAITHFUL(0007c280, file_request_at);

D1_GAME_ABI void file_request_finish_cancelled(uint64_t id, FileRequestEntry*, uint32_t kind) {
    game_function<Finish>(0x0007e090)(id, kind, 1, 0, 2, 3);
}
D1_FAITHFUL(0007d050, file_request_finish_cancelled);

D1_GAME_ABI FileObject* file_request_resolve_file(int32_t handle) {
    if (handle == -1) return nullptr;
    return reinterpret_cast<FileObject*>(const_cast<uint8_t*>(tag_data(handle)));
}
D1_FAITHFUL(0007d7a0, file_request_resolve_file);

D1_GAME_ABI FileRequestEntry* file_request_find(uint16_t id) {
    return id == kNoNode ? nullptr : global_request(id);
}
D1_FAITHFUL(0007d7f0, file_request_find);

D1_GAME_ABI void file_request_finish_block(uint64_t id, uint32_t kind, uint8_t ok, uint32_t result) {
    game_function<Finish>(0x0007e090)(id, kind, ok, 1, 2, result);
}
D1_FAITHFUL(0007ffb0, file_request_finish_block);

}  // namespace d1::engine
