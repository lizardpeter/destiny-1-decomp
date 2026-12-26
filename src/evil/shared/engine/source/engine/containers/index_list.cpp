// Faithful index-list operations. Names and path inferred from the layout, not symbols.
#include "d1/image.h"
#include "engine/containers/index_list.h"

namespace d1::engine {
namespace {
uint16_t take(IndexListPool& pool, bool front) {
    auto& free = pool.free_nodes;
    auto& end = front ? free.head : free.tail;
    const uint16_t id = end;
    if (id == kNoNode) return id;
    auto* links = pool.links();
    end = front ? links[id].next : links[id].previous;
    if (--free.count == 0) (front ? free.tail : free.head) = kNoNode;
    if (end != kNoNode) (front ? links[end].previous : links[end].next) = kNoNode;
    links[id] = {kNoNode, kNoNode};
    const uint16_t used = uint16_t(pool.capacity - free.count);
    if (used > pool.peak) pool.peak = used;
    return id;
}

// Repair the neighbors. A chain with no header keeps its head in the caller.
IndexLink detach(IndexLink* links, IndexChain* chain, uint64_t id) {
    const IndexLink old = links[id];
    if (old.next != kNoNode) links[old.next].previous = old.previous;
    else if (chain) chain->tail = old.previous;
    if (old.previous != kNoNode) links[old.previous].next = old.next;
    else if (chain) chain->head = old.next;
    if (chain) --chain->count;
    return old;
}

void push(IndexLink* links, IndexChain& chain, uint16_t id, bool front) {
    auto& end = front ? chain.head : chain.tail;
    links[id] = front ? IndexLink{end, kNoNode} : IndexLink{kNoNode, end};
    if (end != kNoNode) (front ? links[end].previous : links[end].next) = id;
    end = id;
    auto& opposite = front ? chain.tail : chain.head;
    if (opposite == kNoNode) opposite = id;
    ++chain.count;
}

void insert_before(IndexLink* links, IndexChain& chain, uint16_t id, uint16_t before) {
    const uint16_t previous = links[before].previous;
    links[before].previous = id;
    links[id] = {before, previous};
    if (previous == kNoNode) chain.head = id;
    else links[previous].next = id;
    ++chain.count;
}

void move_before(IndexListPool* pool, IndexChain* src, IndexChain* dest, uint16_t id, uint16_t before) {
    if (id == kNoNode || before == kNoNode || id == before) return;
    auto* links = pool->links();
    detach(links, src, id);
    insert_before(links, *dest, id, before);
}
}  // namespace

D1_GAME_ABI void index_list_init(IndexListPool* pool, uint64_t stride, uint16_t capacity,
                                 uint16_t reserved, void* data, IndexLink* links) {
    pool->data_delta = uintptr_t(data) - uintptr_t(&pool->data_delta);
    pool->links_delta = uintptr_t(links) - uintptr_t(&pool->links_delta);
    pool->stride = stride;
    pool->capacity = pool->upper = capacity;
    pool->reserved = reserved;
    pool->lower = uint16_t(capacity - reserved);
    pool->free_nodes = {kNoNode, kNoNode, 0};
    for (uint16_t i = capacity; i != 0;) {
        --i;
        links[i] = {kNoNode, kNoNode};
        if (i < pool->lower) push(links, pool->free_nodes, i, true);
    }
    pool->peak = 0;
}
D1_FAITHFUL(00076d30, index_list_init);

D1_GAME_ABI uint32_t index_list_prepend(IndexListPool* pool, uint16_t head) {
    const auto id = take(*pool, true);
    // B0291: even on exhaustion, the original writes link 0xffff.
    pool->links()[id] = {head, kNoNode};
    if (head != kNoNode) pool->links()[head].previous = id;
    return id;
}
D1_FAITHFUL(00076e10, index_list_prepend);

D1_GAME_ABI uint32_t index_list_remove(IndexListPool* pool, uint16_t head, uint64_t id) {
    const auto old = detach(pool->links(), nullptr, id);
    push(pool->links(), pool->free_nodes, uint16_t(id), true);
    return head == uint16_t(id) ? old.next : head;
}
D1_FAITHFUL(00076e90, index_list_remove);

D1_GAME_ABI uint16_t index_list_take_unlinked(IndexListPool* pool) {
    const auto id = take(*pool, true);
    pool->links()[id] = {kNoNode, kNoNode};  // B0291: no sentinel check.
    return id;  // 0007bd5f stores AX even though Ghidra inferred void.
}
D1_FAITHFUL(00076f10, index_list_take_unlinked);

D1_GAME_ABI bool index_list_unlinked(const IndexListPool* pool, uint64_t id) {
    const auto link = pool->links()[id];
    return link.next == kNoNode && link.previous == kNoNode;
}
D1_FAITHFUL(00076f80, index_list_unlinked);

D1_GAME_ABI uint16_t index_list_take_reserved(IndexListPool* pool, bool upper, IndexChain* chain) {
    const auto id = upper ? --pool->upper : pool->lower++;
    if (id != kNoNode) {
        // The reserved links start cleared. Only the next half is assigned here.
        const auto previous_head = chain->head;
        chain->head = id;
        pool->links()[id].next = previous_head;
        if (previous_head == kNoNode) chain->tail = id;
        else pool->links()[previous_head].previous = id;
        ++chain->count;
    }
    return id;
}
D1_FAITHFUL(00076fa0, index_list_take_reserved);

D1_GAME_ABI uint32_t index_list_push_front(IndexListPool* pool, bool front, IndexChain* chain) {
    const auto id = take(*pool, front);
    if (id != kNoNode) push(pool->links(), *chain, id, true);
    return id;
}
D1_FAITHFUL(00077010, index_list_push_front);

D1_GAME_ABI uint32_t index_list_push_back(IndexListPool* pool, bool front, IndexChain* chain) {
    const auto id = take(*pool, front);
    if (id != kNoNode) push(pool->links(), *chain, id, false);
    return id;
}
D1_FAITHFUL(00077100, index_list_push_back);

D1_GAME_ABI uint32_t index_list_insert_before(IndexListPool* pool, IndexChain* chain, uint16_t before) {
    const auto id = take(*pool, true);
    if (id != kNoNode) insert_before(pool->links(), *chain, id, before);
    return id;
}
D1_FAITHFUL(000771f0, index_list_insert_before);

D1_GAME_ABI uint32_t index_list_release_front(IndexListPool* pool, IndexChain* chain, uint64_t id) {
    const auto old = detach(pool->links(), chain, id);
    push(pool->links(), pool->free_nodes, uint16_t(id), true);
    return old.next;
}
D1_FAITHFUL(00077290, index_list_release_front);

D1_GAME_ABI uint32_t index_list_release_back(IndexListPool* pool, IndexChain* chain, uint64_t id) {
    const auto old = detach(pool->links(), chain, id);
    push(pool->links(), pool->free_nodes, uint16_t(id), false);
    return old.next;
}
D1_FAITHFUL(00077310, index_list_release_back);

D1_GAME_ABI void index_list_move_front(IndexListPool* pool, IndexChain* src, IndexChain* dest, uint16_t id) {
    if (id == kNoNode) return;
    detach(pool->links(), src, id);
    push(pool->links(), *dest, id, true);
}
D1_FAITHFUL(00077390, index_list_move_front);

D1_GAME_ABI void index_list_move_back(IndexListPool* pool, IndexChain* src, IndexChain* dest, uint16_t id) {
    if (id == kNoNode) return;
    detach(pool->links(), src, id);
    push(pool->links(), *dest, id, false);
}
D1_FAITHFUL(00077410, index_list_move_back);

D1_GAME_ABI void index_list_move_before(IndexListPool* pool, IndexChain* src, IndexChain* dest,
                                        uint16_t id, uint16_t before) {
    move_before(pool, src, dest, id, before);
}
D1_FAITHFUL(00077490, index_list_move_before);

D1_GAME_ABI void index_cursor_move_before(IndexCursor* cursor, IndexChain* src, IndexChain* dest, uint16_t before) {
    const auto id = cursor->current;
    const auto next = id == kNoNode ? kNoNode : cursor->pool->links()[id].next;
    cursor->current = next;
    if (cursor->first == id) cursor->first = next;
    move_before(cursor->pool, src, dest, id, before);
}
D1_FAITHFUL(00077520, index_cursor_move_before);
}  // namespace d1::engine
