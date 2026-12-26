// Reconstruction calls for verify_file_request_queue.py.
#include "d1/image.h"
#include "engine/io/file_request_queue.h"

namespace d1::engine {
D1_GAME_ABI uint32_t file_error_wrap(uint32_t);
D1_GAME_ABI void file_request_queue_init(d1::engine::FileRequestQueue*);
D1_GAME_ABI void file_request_queue_dispose(d1::engine::FileRequestQueue*);
D1_GAME_ABI d1::engine::FileRequestEntry* file_request_queue_at(d1::engine::FileRequestQueue*, uint64_t);
D1_GAME_ABI void file_request_chain_clear(d1::engine::FileRequestQueue*, d1::engine::IndexChain*);
D1_GAME_ABI uint16_t file_request_chain_allocate(d1::engine::FileRequestQueue*, int32_t, d1::engine::IndexChain*);
D1_GAME_ABI void file_request_chain_move(d1::engine::FileRequestQueue*, uint32_t, d1::engine::IndexChain*, d1::engine::IndexChain*);
D1_GAME_ABI void file_request_chain_finish(d1::engine::FileRequestQueue*, uint32_t, d1::engine::IndexChain*);
D1_GAME_ABI void file_request_recycle(d1::engine::FileRequestQueue*, uint64_t, d1::engine::IndexChain*);
D1_GAME_ABI uint32_t file_request_group_count(d1::engine::FileRequestQueue*, int32_t, int32_t);
D1_GAME_ABI uint32_t file_request_work_count(d1::engine::FileRequestQueue*);
D1_GAME_ABI d1::engine::FileRequestEntry* file_request_at(uint64_t);
D1_GAME_ABI void file_request_finish_cancelled(uint64_t, d1::engine::FileRequestEntry*, uint32_t);
D1_GAME_ABI d1::engine::FileObject* file_request_resolve_file(int32_t);
D1_GAME_ABI d1::engine::FileRequestEntry* file_request_find(uint16_t);
D1_GAME_ABI void file_request_finish_block(uint64_t, uint32_t, uint8_t, uint32_t);
}  // namespace d1::engine

extern "C" {
uint32_t recon_wrap(uint32_t status) {
    return d1::engine::file_error_wrap(status);
}
void recon_init(d1::engine::FileRequestQueue* q) {
    d1::engine::file_request_queue_init(q);
}
void recon_dispose(d1::engine::FileRequestQueue* q) {
    d1::engine::file_request_queue_dispose(q);
}
d1::engine::FileRequestEntry* recon_at(d1::engine::FileRequestQueue* q, uint64_t id) {
    return d1::engine::file_request_queue_at(q, id);
}
void recon_clear(d1::engine::FileRequestQueue* q, d1::engine::IndexChain* chain) {
    d1::engine::file_request_chain_clear(q, chain);
}
uint16_t recon_allocate(d1::engine::FileRequestQueue* q, int32_t type, d1::engine::IndexChain* chain) {
    return d1::engine::file_request_chain_allocate(q, type, chain);
}
void recon_move(d1::engine::FileRequestQueue* q, uint32_t id, d1::engine::IndexChain* chain, d1::engine::IndexChain* destination) {
    d1::engine::file_request_chain_move(q, id, chain, destination);
}
void recon_finish(d1::engine::FileRequestQueue* q, uint32_t id, d1::engine::IndexChain* chain) {
    d1::engine::file_request_chain_finish(q, id, chain);
}
void recon_recycle(d1::engine::FileRequestQueue* q, uint64_t id, d1::engine::IndexChain* chain) {
    d1::engine::file_request_recycle(q, id, chain);
}
uint32_t recon_group_count(d1::engine::FileRequestQueue* q, int32_t group, int32_t type) {
    return d1::engine::file_request_group_count(q, group, type);
}
uint32_t recon_work_count(d1::engine::FileRequestQueue* q) {
    return d1::engine::file_request_work_count(q);
}
d1::engine::FileRequestEntry* recon_lookup(uint64_t id) {
    return d1::engine::file_request_at(id);
}
void recon_cancel(uint64_t id, d1::engine::FileRequestEntry* request, uint32_t kind) {
    d1::engine::file_request_finish_cancelled(id, request, kind);
}
d1::engine::FileObject* recon_resolve(int32_t handle) {
    return d1::engine::file_request_resolve_file(handle);
}
d1::engine::FileRequestEntry* recon_find(uint16_t id) {
    return d1::engine::file_request_find(id);
}
void recon_finish_block(uint64_t id, uint32_t kind, uint8_t ok, uint32_t result) {
    d1::engine::file_request_finish_block(id, kind, ok, result);
}
}
