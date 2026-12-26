// Manager-owned synchronization objects, above the platform API.
// The engine uses the same 24-byte prefix for each record.
#include "d1/image.h"
#include "sync_record.h"

namespace d1::engine {
namespace {
using namespace sync;

struct Record {
    SyncHeader header;
    uint64_t object;
};
struct SemaphoreRecord {
    Record record;
    uint8_t untracked;
    uint8_t unknown_21[7];
    uint32_t held[32];
};
struct LockSpec {
    uint64_t label;
    uint32_t mode;
    uint8_t unknown_0c, flag;
};
struct OwnerSpec {
    uint64_t label;
    uint8_t initially_owned;
};
struct EventSpec {
    uint64_t label;
    uint8_t manual, initial;
};
struct SemaphoreSpec {
    uint64_t label;
    int32_t initial, maximum;
    uint8_t untracked;
};
struct Scope {
    uint32_t handle;
    uint8_t active;
};
struct Wait {
    uint64_t unknown_00;
    uint32_t handle, owner;
};
static_assert(offsetof(Record, object) == 24 && sizeof(Record) == 32);
static_assert(offsetof(SemaphoreRecord, untracked) == 0x20 && offsetof(SemaphoreRecord, held) == 0x28);
static_assert(sizeof(SemaphoreRecord) == 168 && offsetof(Scope, active) == 4);
static_assert(offsetof(LockSpec, mode) == 8 && offsetof(LockSpec, flag) == 13);
static_assert(offsetof(OwnerSpec, initially_owned) == 8);
static_assert(offsetof(EventSpec, manual) == 8 && offsetof(EventSpec, initial) == 9);
static_assert(offsetof(SemaphoreSpec, maximum) == 12 && offsetof(SemaphoreSpec, untracked) == 16);
static_assert(offsetof(Wait, handle) == 8 && offsetof(Wait, owner) == 12);

Record* mutex(uint32_t h) { return game_function<D1_GAME_ABI Record*(uint32_t)>(0x000f6f90)(h); }
Record* event(uint32_t h) { return game_function<D1_GAME_ABI Record*(uint32_t)>(0x000f6fc0)(h); }
SemaphoreRecord* semaphore(uint32_t h) {
    return game_function<D1_GAME_ABI SemaphoreRecord*(uint32_t)>(0x000f6ff0)(h);
}
int32_t slot() { return game_function<D1_GAME_ABI int32_t()>(0x000f6ac0)(); }
void begin(Wait& w, uint32_t h, uint32_t owner = UINT32_MAX) {
    game_function<D1_GAME_ABI void(Wait*, uint32_t, uint32_t)>(0x000f7060)(&w, h, owner);
}
void finish(Wait& w) { game_function<D1_GAME_ABI void(Wait*)>(0x000f7070)(&w); }

D1_GAME_ABI void sync_wait_init(Wait* w, uint32_t h, uint32_t owner) {
    w->handle = h;
    w->owner = owner;
}
D1_FAITHFUL(000f7060, sync_wait_init);

D1_GAME_ABI void sync_mutex_init(Record* r, uint32_t h, uint32_t id, const LockSpec* spec) {
    game_function<D1_GAME_ABI void(uint64_t*, uint32_t)>(0x000f3030)(&r->object, spec->mode);
    initialize(r->header, h, id);
    r->header.flags = spec->flag != 0;
}
D1_FAITHFUL(000f2bc0, sync_mutex_init);

D1_GAME_ABI int32_t sync_mutex_destroy(Record* r) {
    return game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x000f30a0)(&r->object);
}
D1_FAITHFUL(000f2c50, sync_mutex_destroy);

uint32_t owner(const Record* r) {
    const auto depth = __atomic_load_n(&r->header.state, __ATOMIC_RELAXED);
    return depth && depth < 0x80000000u ? __atomic_load_n(&r->header.owner, __ATOMIC_RELAXED) : UINT32_MAX;
}
void acquired(Record* r, uint32_t index) {
    atomic_store_loop(r->header.owner, index);
    __atomic_fetch_add(&r->header.state, 1u, __ATOMIC_SEQ_CST);
}
D1_GAME_ABI void sync_mutex_lock(uint32_t h, int32_t nested) {
    Record* r = mutex(h);
    if (nested != 1) game_function<D1_GAME_ABI void(Record*)>(0x000f71f0)(r);
    Wait w;
    begin(w, h, owner(r));
    const uint32_t thread = slot();
    game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x000f30b0)(&r->object);
    acquired(r, thread);
    finish(w);
}
D1_FAITHFUL(000f2c60, sync_mutex_lock);

D1_GAME_ABI bool sync_mutex_try_lock(uint32_t h) {
    Record* r = mutex(h);
    Wait w;
    begin(w, h, owner(r));
    const uint32_t thread = slot();
    const bool ok = game_function<D1_GAME_ABI bool(uint64_t*)>(0x000f30c0)(&r->object);
    if (ok) acquired(r, thread);
    finish(w);
    return ok;
}
D1_FAITHFUL(000f2d10, sync_mutex_try_lock);

void release(Record* r, bool nested) {
    __atomic_fetch_sub(&r->header.state, 1u, __ATOMIC_SEQ_CST);
    game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x000f30d0)(&r->object);
    if (!nested) game_function<D1_GAME_ABI void(Record*)>(0x000f72b0)(r);
}
D1_GAME_ABI void sync_mutex_unlock(uint32_t h, int32_t nested) { release(mutex(h), nested == 1); }
D1_FAITHFUL(000f2dc0, sync_mutex_unlock);

D1_GAME_ABI void sync_scope_enter(Scope* scope, uint32_t h) {
    scope->handle = h;
    scope->active = 0;
    if (h != UINT32_MAX) {
        game_function<D1_GAME_ABI void(uint32_t, int32_t)>(0x000f2c60)(h, 0);
        scope->active = 1;
    }
}
D1_FAITHFUL(000f2e30, sync_scope_enter);

D1_GAME_ABI void sync_scope_leave(const Scope* scope) {
    if (scope->active) release(mutex(scope->handle), false);
}
D1_FAITHFUL(000f2e70, sync_scope_leave);

D1_GAME_ABI void sync_type2_init(Record* r, uint32_t h, uint32_t id, const OwnerSpec* spec) {
    initialize(r->header, h, id);
    if (spec->initially_owned) {
        atomic_store_loop(r->header.owner, uint32_t(slot()));
        atomic_store_loop(r->header.state, 1);
    }
}
D1_FAITHFUL(000f4a90, sync_type2_init);

D1_GAME_ABI void sync_type2_reset(Record* r) { r->object = UINT32_MAX; }
D1_FAITHFUL(000f4b30, sync_type2_reset);

D1_GAME_ABI void sync_semaphore_init(SemaphoreRecord* s, uint32_t h, uint32_t id, const SemaphoreSpec* spec) {
    const auto object = game_function<D1_GAME_ABI uint64_t(int32_t, int32_t)>(0x000f51c0)(spec->initial, spec->maximum);
    initialize(s->record.header, h, id);
    s->record.object = object;
    s->untracked = spec->untracked;
    for (auto& count : s->held) count = 0;
}
D1_FAITHFUL(000f4ce0, sync_semaphore_init);

D1_GAME_ABI bool sync_semaphore_destroy(SemaphoreRecord* s) {
    const uint64_t object = s->record.object;
    s->record.object = UINT32_MAX;
    return game_function<D1_GAME_ABI bool(uint64_t)>(0x000f5210)(object);
}
D1_FAITHFUL(000f4e20, sync_semaphore_destroy);

D1_GAME_ABI uint32_t sync_semaphore_signal(uint32_t h, bool* success) {
    auto* s = semaphore(h);
    // B0345: the lower-level signal routine ignores the second argument.
    uint32_t previous = 0;
    const bool ok = game_function<D1_GAME_ABI bool(uint64_t, uint32_t*)>(0x000f5220)(s->record.object, &previous);
    if (ok && !s->untracked) {
        auto& count = s->held[slot()];
        --count;
        if (count & 0x80000000u) count = 0;
    }
    if (success) *success = ok;
    return previous;
}
D1_FAITHFUL(000f4e40, sync_semaphore_signal);

template<bool Timed>
bool wait_semaphore(uint32_t h, int32_t ms) {
    auto* s = semaphore(h);
    Wait w;
    begin(w, h);
    bool ok;
    if constexpr (Timed) ok = game_function<D1_GAME_ABI bool(uint64_t, int32_t)>(0x000f5280)(s->record.object, ms);
    else ok = game_function<D1_GAME_ABI bool(uint64_t)>(0x000f5240)(s->record.object);
    if (ok && !s->untracked) ++s->held[slot()];
    finish(w);
    return ok;
}
D1_GAME_ABI void sync_semaphore_wait(uint32_t h) { wait_semaphore<false>(h, 0); }
D1_FAITHFUL(000f4ee0, sync_semaphore_wait);
D1_GAME_ABI bool sync_semaphore_wait_ms(uint32_t h, int32_t ms) { return wait_semaphore<true>(h, ms); }
D1_FAITHFUL(000f4f80, sync_semaphore_wait_ms);

D1_GAME_ABI int32_t sync_semaphore_maximum(uint32_t h) {
    return game_function<D1_GAME_ABI const SemaphoreSpec*(uint32_t)>(0x000f7040)(h)->maximum;
}
D1_FAITHFUL(000f5030, sync_semaphore_maximum);

D1_GAME_ABI void sync_event_init(Record* r, uint32_t h, const EventSpec* spec) {
    const auto object = game_function<D1_GAME_ABI uint64_t(uint8_t, uint8_t)>(0x000f5a80)(spec->manual, spec->initial);
    initialize(r->header, h, UINT32_MAX);
    r->object = object;
}
D1_FAITHFUL(000f5730, sync_event_init);

D1_GAME_ABI void sync_event_destroy(Record* r) {
    game_function<D1_GAME_ABI void(uint64_t)>(0x000f5ad0)(r->object);
    r->object = UINT32_MAX;
}
D1_FAITHFUL(000f57b0, sync_event_destroy);

template<bool Timed>
void wait_event(uint32_t h, int32_t ms) {
    Record* r = event(h);
    game_function<D1_GAME_ABI const EventSpec*(uint32_t)>(0x000f7020)(h);
    Wait w;
    begin(w, h);
    if constexpr (Timed) game_function<D1_GAME_ABI bool(uint64_t, int32_t)>(0x000f5b60)(r->object, ms);
    else game_function<D1_GAME_ABI void(uint64_t)>(0x000f5b00)(r->object);
    finish(w);
}
D1_GAME_ABI void sync_event_wait(uint32_t h) { wait_event<false>(h, 0); }
D1_FAITHFUL(000f57e0, sync_event_wait);
D1_GAME_ABI bool sync_event_wait_ms(uint32_t h, int32_t ms) {
    wait_event<true>(h, ms);
    return false;  // B0346: explicitly cleared even if the platform call reports success.
}
D1_FAITHFUL(000f5850, sync_event_wait_ms);

D1_GAME_ABI void sync_event_set(uint32_t h) {
    game_function<D1_GAME_ABI void(uint64_t)>(0x000f5be0)(event(h)->object);
}
D1_FAITHFUL(000f58d0, sync_event_set);
D1_GAME_ABI void sync_event_reset(uint32_t h) {
    game_function<D1_GAME_ABI void(uint64_t)>(0x000f5c00)(event(h)->object);
}
D1_FAITHFUL(000f5900, sync_event_reset);

void dependencies(const SyncHeader* header, bool entering) {
    if (header->result == UINT32_MAX) return;
    void* queue = game_function<D1_GAME_ABI void*()>(0x000f6b40)();
    uint32_t handles[8];
    using Query = D1_GAME_ABI int32_t(void*, uint32_t, uint32_t, uint32_t, uint32_t*);
    const int32_t n = game_function<Query>(0x000f3e90)(queue, header->result, 8, 0, handles);
    for (int32_t i = 0; i < n; ++i) {
        const uint32_t h = handles[entering ? i : n - 1 - i];
        const uint32_t type = (h >> 24) & 15;
        using Change = D1_GAME_ABI void(uint32_t, int32_t);
        if (type == 1) game_function<Change>(entering ? 0x000f2c60 : 0x000f2dc0)(h, 1);
        if (type == 2) game_function<Change>(0x000ed7d0)(h, 1);
    }
}
D1_GAME_ABI void sync_lock_dependencies(const SyncHeader* h) { dependencies(h, true); }
D1_FAITHFUL(000f71f0, sync_lock_dependencies);
D1_GAME_ABI void sync_unlock_dependencies(const SyncHeader* h) { dependencies(h, false); }
D1_FAITHFUL(000f72b0, sync_unlock_dependencies);
}  // namespace
}  // namespace d1::engine
