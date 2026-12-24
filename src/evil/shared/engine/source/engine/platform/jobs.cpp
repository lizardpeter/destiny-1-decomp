// The job system's queues, workers and waits (engine/platform/jobs.h).
#include "engine/platform/jobs.h"

#include <cstring>

namespace d1::engine {
namespace {
constexpr int kTries = 10000;
uint16_t index_of(uint32_t link) { return uint16_t(link); }
uint32_t link_to(uint16_t node, uint32_t before) { return uint32_t(node) | (((before >> 16) + 1) & 0xffff) << 16; }
uint32_t load(const uint32_t* p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
// The value found: `expected` when it was changed.
template <class T>
T swap_if(T* p, T expected, T value) {
    __atomic_compare_exchange_n(p, &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
template <class T>
void set_locked(T* p, T value) {
    for (T before = *p; swap_if(p, before, value) != before; before = *p) {}
}
uint32_t* link_at(const EngineQueue* q, uint16_t node) { return reinterpret_cast<uint32_t*>(q->nodes + int32_t(node * q->node_size)); }
uint16_t* value_at(const EngineQueue* q, uint16_t node) { return reinterpret_cast<uint16_t*>(q->nodes + int32_t(node * q->node_size) + 4); }

uint16_t take_node(EngineQueue* q) {
    for (uint32_t free = load(&q->free_head);;) {
        const uint16_t node = index_of(free);
        if (node == 0xffff) return 0xffff;
        const uint32_t next = link_to(uint16_t(*link_at(q, node)), free);
        const uint32_t found = swap_if(&q->free_head, free, next);
        if (found == free) {
            __atomic_fetch_sub(&q->free_count, 1, __ATOMIC_SEQ_CST);
            return node;
        }
        free = found;
    }
}
void give_node(EngineQueue* q, uint16_t node) {
    uint32_t* const link = link_at(q, node);
    for (uint32_t free = load(&q->free_head);;) {
        *link = free;
        const uint32_t found = swap_if(&q->free_head, free, link_to(node, free));
        if (found == free) break;
        free = found;
    }
    __atomic_fetch_add(&q->free_count, 1, __ATOMIC_SEQ_CST);
}
// (no node left: 0xffff is used as if it were one, B0279)
void put(EngineQueue* q, uint16_t value) {
    const uint16_t node = take_node(q);
    *reinterpret_cast<uint16_t*>(link_at(q, node)) = 0xffff;
    *value_at(q, node) = value;
    for (int i = 0; i < kTries; ++i) {
        const uint32_t tail = load(&q->ends->tail);
        uint32_t* const last = link_at(q, index_of(tail));
        const uint32_t next = *last;
        if (tail != load(&q->ends->tail)) continue;
        if (index_of(next) != 0xffff) {
            swap_if(&q->ends->tail, tail, link_to(index_of(next), tail));
            continue;
        }
        if (swap_if(last, next, link_to(node, next)) != next) continue;
        swap_if(&q->ends->tail, tail, link_to(node, tail));
        return;
    }
}
bool take(EngineQueue* q, uint16_t* value) {
    for (int i = 0; i < kTries; ++i) {
        const uint32_t head = load(&q->ends->head), tail = load(&q->ends->tail);
        const uint32_t next = *link_at(q, index_of(head));
        if (head != load(&q->ends->head)) continue;
        if (index_of(head) == index_of(tail)) {
            if (index_of(next) == 0xffff) return false;
            swap_if(&q->ends->tail, tail, link_to(index_of(next), tail));
            continue;
        }
        if (index_of(next) == 0xffff) continue;
        *value = *value_at(q, index_of(next));
        if (swap_if(&q->ends->head, head, link_to(index_of(next), head)) != head) continue;
        if (index_of(head) != 0xffff) give_node(q, index_of(head));
        return true;
    }
    return false;
}

void lock_slot(JobSlot* s) {
    for (;;) {
        while (*const_cast<volatile uint32_t*>(&s->lock)) __builtin_ia32_pause();
        if (!swap_if(&s->lock, 0u, 1u)) return;
    }
}
// One blocker less; true when that was the last and nobody else has made the job ready.
bool unblock(JobSlot* s) {
    return __atomic_fetch_sub(&s->blockers, 1, __ATOMIC_SEQ_CST) == 1 && swap_if(&s->blockers, 0, 0x10000) == 0;
}
template <class R, class... A>
R call(uint64_t va, A... a) { return game_function<D1_GAME_ABI R(A...)>(va)(a...); }
bool done(const JobHandle& h) { return call<bool>(0x000fe0f0, job_manager(), &h); }
void idle() {
    void* callback = call<void*>(0x000fc6d0);
    call<void>(0x000fc930, callback);
}
void run(uint16_t job, int32_t index, uint64_t order) {
    JobManager* m = job_manager();
    m->records[job].state = kJobRunning;
    m = job_manager();
    JobHandle h;
    call<void>(0x000fd8f0, &h, &m->records[job]);
    uint64_t handle;
    std::memcpy(&handle, &h, 8);
    call<void>(0x000fa980, &m->slots[job], index, handle, uint64_t(0), order);
}
void waits_begin(uint64_t* watch, JobHandle h) {  // what 0100c340 counts a wait in
    std::memset(watch, 0, 0x28);
    std::memcpy(&watch[1], &h, 8);
    call<uint64_t>(0x000ff850, job_manager(), uint32_t(h.job) | h.generation << 16);
}
}  // namespace

D1_GAME_ABI bool job_queue_pop(EngineQueue* queues, const uint8_t* order, uint16_t* job) {
    uint8_t own[8];
    const uint64_t all = __atomic_load_n(reinterpret_cast<const uint64_t*>(order), __ATOMIC_SEQ_CST);
    std::memcpy(own, &all, 8);
    for (const uint8_t q : own) {
        if (q == 0xff || int8_t(q) > 13) continue;
        if (take(queues + int8_t(q), job)) return true;
    }
    return false;
}
D1_FAITHFUL(000fa750, job_queue_pop);

D1_GAME_ABI bool job_steal() {
    const int32_t index = call<int32_t>(0x000fc4e0);
    const JobWorker* w = call<JobWorker*>(0x000fc520);
    // its own queues but the odd ones up to 9
    uint8_t own[8], order[8];
    std::memcpy(own, w->order, 8);
    std::memset(order, 0xff, 8);
    int n = 0;
    for (const uint8_t q : own)
        if (q > 9 || !(0x2aa >> q & 1)) order[n++] = q;
    for (int misses = 0; misses < 2; ++misses) {
        uint16_t job = kNoJob;
        if (!call<bool>(0x000fa750, &job_manager()->ready[0], &order[0], &job)) continue;
        const uint32_t before = call<uint32_t>(0x000fc560);
        call<void>(0x000fc460, uint32_t(job));
        uint64_t packed;
        std::memcpy(&packed, order, 8);
        run(job, index, packed);
        call<void>(0x000fc460, before);
        return true;
    }
    return false;
}
D1_FAITHFUL(000faac0, job_steal);

D1_GAME_ABI uint64_t job_worker_run(JobWorker* w, int32_t index) {
    call<void>(0x000fb030);
    call<void>(0x000fc500, index);
    call<void>(0x000fc540, w);
    w->thread = call<int64_t>(0x000f7c30);
    w->job = kNoJob;
    w->unknown_20 = -1;
    const auto stop = [&] { return __atomic_load_n(&w->state, __ATOMIC_SEQ_CST) == 2; };
    if (!stop()) do {
        call<void>(0x000f81b0);
        call<int32_t>(0x000fe910, job_manager(), index);
        for (int misses = 0; misses < 10;) {
            uint16_t job = kNoJob;
            call<void>(0x000fefd0, job_manager());
            if (!call<bool>(0x000fa750, w->queues, &w->order[0], &job)) {
                for (int i = 0; i < 4; ++i) __builtin_ia32_pause();
                ++misses;
                continue;
            }
            const uint32_t before = call<uint32_t>(0x000fc560);
            call<void>(0x000fc460, uint32_t(job));
            w->job = job;
            run(job, index, __atomic_load_n(reinterpret_cast<uint64_t*>(w->order), __ATOMIC_SEQ_CST));
            w->job = kNoJob;
            call<void>(0x000fc460, before);
            misses = 0;
        }
    } while (!stop());
    call<void>(0x000fc500, 0);
    set_locked(&w->state, 3);
    return 1;
}
D1_FAITHFUL(000fad30, job_worker_run);

D1_GAME_ABI void job_wait(JobHandle h) {
    uint64_t watch[5];
    waits_begin(watch, h);
    while (!done(h)) {
        call<void>(0x0100c340, &watch[0]);
        call<bool>(0x000faac0);
        idle();
    }
}
D1_FAITHFUL(000fb750, job_wait);

D1_GAME_ABI bool job_run_pending() {
    const bool ran = call<bool>(0x000faac0);
    if (ran) idle();
    else for (int i = 0; i < 17; ++i) __builtin_ia32_pause();
    return ran;
}
D1_FAITHFUL(000fb860, job_run_pending);

D1_GAME_ABI void job_wait_asleep(JobHandle h) {
    uint64_t watch[5];
    waits_begin(watch, h);
    while (!done(h)) {
        call<void>(0x0100c340, &watch[0]);
        call<void>(0x000f7690, 0);
        idle();
    }
}
D1_FAITHFUL(000fb8b0, job_wait_asleep);

D1_GAME_ABI void job_threads_start(int32_t general, int32_t async) {
    int32_t config[16];
    const auto handle = [](int i) { return image_global<int32_t>(0x025d12bc + i * 4); };
    call<void>(0x001008a0, &config[0], general, async, handle(0), handle(1), handle(2), handle(3), handle(4), handle(5), handle(6),
               handle(7), handle(8), handle(9), handle(10));
    call<void>(0x000fc8b0, &config[0]);
    set_locked(&image_global<int32_t>(0x025d28f8), 0);
    JobThreadSpec specs[16];
    uint64_t arguments[16];
    const auto start = [&](uint64_t threads, uint64_t name, int32_t n) {
        call<void>(0x000f87f0, kImageBase + threads, kImageBase + name, n, kImageBase + 0x000fce80, &arguments[0]);
        call<void>(0x000f88e0, kImageBase + threads, &specs[0], n);
    };
    for (JobThreadSpec& s : specs) s = {0, 3, 0, 0};
    for (int32_t i = 0; i < general; ++i) {
        arguments[i] = uint64_t(i);
        specs[i] = {0x100000, 5, image_global<int32_t>(0x015b60c0 + (i & 0xf) * 4), 0};
    }
    start(0x025d12e8, 0x01617147, general);
    if (async != 0) {
        for (JobThreadSpec& s : specs) s = {0, 3, 0, 0};
        for (int32_t i = 0; i < async; ++i) {
            arguments[i] = uint32_t(general + i) | uint32_t(i + 1) << 16;
            specs[i] = {0x40000, i < 2 ? 2 : 0, 7, 0};
        }
        start(0x025d1df0, 0x0161714b, async);
    }
    __atomic_fetch_add(&image_global<int32_t>(0x025d28f8), 1, __ATOMIC_SEQ_CST);
    call<void>(0x000fb3a0, 1);
    call<void>(0x000f7690, 60);
}
D1_FAITHFUL(000fcee0, job_threads_start);

D1_GAME_ABI uint16_t job_slot_take(JobManager* m) {
    uint16_t job = kNoJob;
    take(&m->free_slots, &job);
    return job;
}
D1_FAITHFUL(000fe110, job_slot_take);

D1_GAME_ABI void job_workers_wake(JobManager* m) { call<void>(0x0100c790, &m->wakes, 0); }
D1_FAITHFUL(000fe700, job_workers_wake);

D1_GAME_ABI int32_t job_worker_sleep(JobManager* m, uint32_t index) {
    call<bool>(0x000f4f80, m->wakes.semaphores[index], 1);
    return swap_if(&m->wakes.signalled[index], 1, 0);
}
D1_FAITHFUL(000fe910, job_worker_sleep);

D1_GAME_ABI void job_workers_signal(JobManager* m) {
    for (const uint32_t s : m->wakes.semaphores) call<uint32_t>(0x000f4e40, s, 0);
}
D1_FAITHFUL(000fe950, job_workers_signal);

D1_GAME_ABI void job_ready(JobManager* m, uint64_t job) {
    JobRecord& r = m->records[job];
    __atomic_store_n(&r.state, uint8_t(kJobReady), __ATOMIC_SEQ_CST);
    if (r.flags & 0x20) return call<void>(0x000fec00, m, uint32_t(uint16_t(job)), 0);
    put(&m->ready[r.queue + (r.flags >> 3 & 1)], uint16_t(job));
}
D1_FAITHFUL(000fe9f0, job_ready);

D1_GAME_ABI void job_finished(JobManager* m, uint32_t job) {
    call<void>(0x000fefd0, m);
    if (m->records[job].state != kJobAgain) m->records[job].state = kJobRan;
    const uint16_t j = uint16_t(job);
    JobRecord& r = m->records[j];
    JobSlot& s = m->slots[j];
    if (r.state == kJobAgain) {
        r.state = kJobKicked;
        return call<void>(0x000fe9f0, m, uint64_t(j));
    }
    lock_slot(&s);
    __atomic_fetch_add(&r.generation, 1, __ATOMIC_SEQ_CST);
    set_locked(&s.lock, 0u);
    if (s.waiting_count > 0) {
        bool any = false;
        for (uint16_t waiting; call<bool>(0x000ff370, &s.waiting_count, &m->waiting_nodes, &waiting);) {
            if (!unblock(&m->slots[waiting])) continue;
            call<void>(0x000fe9f0, m, uint64_t(waiting));
            if (!any) call<void>(0x0100c790, &m->wakes, 0);
            any = true;
        }
        if (any) call<void>(0x0100c790, &m->wakes, 0);
    }
    r.state = kJobFree;
    put(&m->free_slots, j);
    const int64_t took = s.ended - s.began;
    if (took > call<int64_t>(0x00068e90)) {
        const uint32_t n = __atomic_fetch_add(&m->slow_count, 1, __ATOMIC_SEQ_CST) & 15;
        m->slow[n] = {&s, s.function, s.began, s.ended};
    }
}
D1_FAITHFUL(000fec00, job_finished);

D1_GAME_ABI void job_released_drain(JobManager* m) {
    for (uint16_t job; take(&m->released, &job);)
        if (unblock(&m->slots[job])) call<void>(0x000fe9f0, m, uint64_t(job));
}
D1_FAITHFUL(000fefd0, job_released_drain);

D1_GAME_ABI void job_wait_for(JobManager* m, uint16_t job, uint16_t other, uint32_t generation) {
    call<void>(0x000fefd0, m);
    if (load(&m->records[other].generation) != generation) return;
    if (job != kNoJob) {
        EngineQueue* q = &m->waiting_nodes;
        const uint16_t node = take_node(q);
        uint32_t* const link = link_at(q, node);
        JobSlot& s = m->slots[other];
        for (uint32_t first = load(&s.waiting);;) {
            *link = first;
            const uint32_t found = swap_if(&s.waiting, first, uint32_t(node) | uint32_t(job) << 16);
            if (found == first) break;
            first = found;
        }
        __atomic_fetch_add(&s.waiting_count, 1, __ATOMIC_SEQ_CST);
    }
    __atomic_fetch_add(&m->slots[job].blockers, 1, __ATOMIC_SEQ_CST);
}
D1_FAITHFUL(000ff490, job_wait_for);

D1_GAME_ABI void job_wakes_signal(JobWakes* w, bool always) {
    for (int i = 0; i < 8; ++i)
        if (always || swap_if(&w->signalled[i], 0, 1) == 0) call<uint32_t>(0x000f4e40, w->semaphores[i], 0);
}
D1_FAITHFUL(0100c790, job_wakes_signal);

}  // namespace d1::engine
