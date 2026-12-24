// P0143: the engine's jobs on the PC's cores. Ready jobs lie in the PC's queues (native/src/job_queues.h) in place of the
// console's lock-free ones; a job wakes one worker that may take it, and a worker without work sleeps until it is called, in
// place of eight that each looked again every millisecond and were all woken for every job. Whoever waits for a job runs others
// meanwhile or sleeps until that one is done, in place of trying without end. Two of the console's four "async_job" workers take
// ordinary jobs too while they have none of their own, where the CPU has cores for them: five at a time in place of three. A job's
// slot, its place in the lists of jobs that wait for others and what it runs are the engine's own, as before.
#include "engine/platform/jobs.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>

#include "job_queues.h"
#include "os.h"
#include "port.h"

namespace d1::engine {
namespace {
template <class R, class... A>
R call(uint64_t va, A... a) { return game_function<D1_GAME_ABI R(A...)>(va)(a...); }

int cores() {
    static const int n = std::max(1, int(std::thread::hardware_concurrency()));
    return n;
}
// Workers beside the console's three for ordinary jobs: 4 and 5. What the game keeps for each worker by its number is there for
// six of them (the graphics devices that jobs draw with, 007e33e0; the threads Havok's job queue knows, 00c33310). The game's main
// thread, the renderer's and the console's workers have the CPU's first four cores.
int helpers() { return std::clamp(cores() - 4, 0, 2); }
JobQueues& queues() {
    static JobQueues q(cores() > 6 ? int64_t(os::clock_frequency() / 1000000 * 30) : 0);
    return q;
}
JobSlots& slots() {
    static JobSlots s;
    return s;
}
JobQueues::Sleeper& sleeper() {
    static thread_local JobQueues::Sleeper* const mine = new JobQueues::Sleeper;  // (never freed: another thread may still be calling it)
    return *mine;
}
JobOrder own_order(const JobWorker& w, bool waiting) {
    JobOrder o;
    for (const uint8_t q : w.order)
        if (q < kJobQueues && !(waiting && q <= 9 && q & 1)) o.add(q);
    return o;
}
// What a worker runs while the job it runs waits for another: its own kinds but the odd queues up to 9, as on the console; the
// ordinary kinds for an ordinary job.
JobOrder order_in_wait(const JobWorker& w) {
    if (w.job < kJobSlots && w.order[0] > 9) {
        const JobRecord& r = job_manager()->records[w.job];
        if (r.queue < 8) return {6, 4, 2, 0};
    }
    return own_order(w, true);
}
void run(JobWorker& w, uint16_t job) {
    JobManager* m = job_manager();
    const uint32_t before = call<uint32_t>(0x000fc560);
    const uint16_t outer = w.job;
    call<void>(0x000fc460, uint32_t(job));
    JobRecord& r = m->records[job];
    r.state = kJobRunning;
    w.job = job;
    const JobHandle h{r.generation, job, 0};
    uint64_t handle, order;
    std::memcpy(&handle, &h, 8);
    std::memcpy(&order, w.order, 8);
    call<void>(0x000fa980, &m->slots[job], w.index, handle, uint64_t(0), order);
    w.job = outer;
    call<void>(0x000fc460, before);
}
void idle() {
    void* callback = call<void*>(0x000fc6d0);
    call<void>(0x000fc930, callback);
}
void lock(uint32_t* l) {
    while (__atomic_exchange_n(l, 1u, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(l, __ATOMIC_RELAXED)) __builtin_ia32_pause();
}
void unlock(uint32_t* l) { __atomic_store_n(l, 0u, __ATOMIC_RELEASE); }
void wait_done(const JobHandle& h, const JobOrder& order, JobWorker* w) {
    JobManager* m = job_manager();
    const uint32_t* const generation = &m->records[h.job].generation;
    if (__atomic_load_n(generation, __ATOMIC_ACQUIRE) != h.generation) return;
    idle();  // (stops here once the game has crashed)
    for (uint16_t job;;) {
        const auto found = queues().wait(sleeper(), order, &job, generation, h.generation);
        if (found == JobQueues::Found::kDone) return;
        if (found == JobQueues::Found::kJob) run(*w, job);
    }
}
}  // namespace

D1_GAME_ABI bool job_steal_enhanced() {
    JobWorker* w = call<JobWorker*>(0x000fc520);
    uint16_t job;
    if (!w || !queues().take(order_in_wait(*w), &job)) return false;  // (only the job system's own threads run jobs)
    run(*w, job);
    return true;
}
D1_ENHANCED(000faac0, job_steal_enhanced);

D1_GAME_ABI uint64_t job_worker_run_enhanced(JobWorker* w, int32_t index) {
    call<void>(0x000fb030);
    call<void>(0x000fc500, index);
    call<void>(0x000fc540, w);
    w->thread = call<int64_t>(0x000f7c30);
    w->job = kNoJob;
    w->unknown_20 = -1;
    JobOrder order = own_order(*w, false);
    if (index >= 4 && index < 4 + helpers())
        for (int q = 7; q >= 0; --q) order.add(q);
    sleeper().worker = true;
    while (__atomic_load_n(&w->state, __ATOMIC_ACQUIRE) != 2) {
        call<void>(0x000f81b0);
        uint16_t job;
        if (queues().wait(sleeper(), order, &job) == JobQueues::Found::kJob) run(*w, job);
    }
    call<void>(0x000fc500, 0);
    __atomic_store_n(&w->state, 3, __ATOMIC_RELEASE);
    return 1;
}
D1_ENHANCED(000fad30, job_worker_run_enhanced);

D1_GAME_ABI void job_wait_enhanced(JobHandle h) {
    JobWorker* w = call<JobWorker*>(0x000fc520);
    wait_done(h, w ? order_in_wait(*w) : JobOrder(), w);
}
D1_ENHANCED(000fb750, job_wait_enhanced);
D1_GAME_ABI void job_wait_asleep_enhanced(JobHandle h) { wait_done(h, {}, nullptr); }
D1_ENHANCED(000fb8b0, job_wait_asleep_enhanced);

D1_GAME_ABI void job_threads_start_enhanced(int32_t general, int32_t async) {
    int32_t config[16];
    const auto handle = [](int i) { return image_global<int32_t>(0x025d12bc + i * 4); };
    call<void>(0x001008a0, &config[0], general, async, handle(0), handle(1), handle(2), handle(3), handle(4), handle(5), handle(6),
               handle(7), handle(8), handle(9), handle(10));
    call<void>(0x000fc8b0, &config[0]);
    slots().reset(1, kJobSlots - 1);
    queues();
    log("jobs: %d workers, %d of them for any job", general + async, std::max(general - 1, 0) + std::min(async, helpers()));
    __atomic_store_n(&image_global<int32_t>(0x025d28f8), 0, __ATOMIC_SEQ_CST);
    const auto start = [&](uint64_t threads, uint64_t name, int32_t n, auto argument) {
        JobThreadSpec specs[16];
        uint64_t arguments[16];
        for (int32_t i = 0; i < n; ++i) arguments[i] = argument(uint32_t(i)), specs[i] = {0x100000, 5, 8, 0};
        call<void>(0x000f87f0, kImageBase + threads, kImageBase + name, n, kImageBase + 0x000fce80, &arguments[0]);
        call<void>(0x000f88e0, kImageBase + threads, &specs[0], n);
    };
    start(0x025d12e8, 0x01617147, general, [](uint32_t i) { return uint64_t(i); });
    if (async) start(0x025d1df0, 0x0161714b, async, [&](uint32_t i) { return uint64_t((uint32_t(general) + i) | (i + 1) << 16); });
    __atomic_fetch_add(&image_global<int32_t>(0x025d28f8), 1, __ATOMIC_SEQ_CST);
    call<void>(0x000fb3a0, 1);  // (the workers find what was queued before they ran: nobody waits for them to start)
}
D1_ENHANCED(000fcee0, job_threads_start_enhanced);

D1_GAME_ABI uint16_t job_slot_take_enhanced(JobManager*) {
    for (uint16_t job;;) {
        if (slots().take(&job, 0)) return job;
        // All 511 are in use (B0279: the console went on without one and wrote past the end): one comes free when a job is
        // done, and this may be the thread that has to run it.
        static std::atomic<bool> said{false};
        if (!said.exchange(true)) log("jobs: all %d slots in use, waiting for one", kJobSlots - 1);
        if (!job_steal_enhanced() && slots().take(&job, 1)) return job;
    }
}
D1_ENHANCED(000fe110, job_slot_take_enhanced);

D1_GAME_ABI void job_workers_wake_enhanced(JobManager*) { queues().wake_all(); }
D1_ENHANCED(000fe700, job_workers_wake_enhanced);
D1_ENHANCED(000fe950, job_workers_wake_enhanced);
D1_GAME_ABI void job_wakes_signal_enhanced(JobWakes*, bool) {}  // (job_ready woke whom it takes)
D1_ENHANCED(0100c790, job_wakes_signal_enhanced);
D1_GAME_ABI void job_released_drain_enhanced(JobManager*) {}  // (nothing puts any in)
D1_ENHANCED(000fefd0, job_released_drain_enhanced);

D1_GAME_ABI void job_finished_enhanced(JobManager* m, uint32_t job);
D1_GAME_ABI void job_ready_enhanced(JobManager* m, uint64_t number) {
    const uint16_t job = uint16_t(number);
    JobRecord& r = m->records[job];
    __atomic_store_n(&r.state, uint8_t(kJobReady), __ATOMIC_RELEASE);
    if (r.flags & 0x20) return job_finished_enhanced(m, job);
    queues().push(r.queue + (r.flags >> 3 & 1), job);
}
D1_ENHANCED(000fe9f0, job_ready_enhanced);

D1_GAME_ABI void job_finished_enhanced(JobManager* m, uint32_t number) {
    const uint16_t job = uint16_t(number);
    JobRecord& r = m->records[job];
    JobSlot& s = m->slots[job];
    if (r.state == kJobAgain) {
        r.state = kJobKicked;
        return job_ready_enhanced(m, job);
    }
    r.state = kJobRan;
    lock(&s.lock);
    __atomic_fetch_add(&r.generation, 1, __ATOMIC_SEQ_CST);
    unlock(&s.lock);
    queues().counted(&r.generation);
    if (s.waiting_count > 0)
        for (uint16_t waiting; call<bool>(0x000ff370, &s.waiting_count, &m->waiting_nodes, &waiting);) {
            int32_t* const blockers = &m->slots[waiting].blockers;
            int32_t none = 0;
            if (__atomic_fetch_sub(blockers, 1, __ATOMIC_SEQ_CST) == 1 &&
                __atomic_compare_exchange_n(blockers, &none, 0x10000, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
                job_ready_enhanced(m, waiting);
        }
    if (s.ended - s.began > int64_t(os::clock_frequency())) {
        const uint32_t n = __atomic_fetch_add(&m->slow_count, 1, __ATOMIC_SEQ_CST) & 15;
        m->slow[n] = {&s, s.function, s.began, s.ended};
    }
    r.state = kJobFree;
    slots().give(job);
}
D1_ENHANCED(000fec00, job_finished_enhanced);

// The other job can't finish between the look at it and the list this one joins (B0280: on the console it could, and this one
// never ran).
D1_GAME_ABI void job_wait_for_enhanced(JobManager* m, uint16_t job, uint16_t other, uint32_t generation) {
    if (job >= kJobSlots) return;
    JobSlot& s = m->slots[other];
    lock(&s.lock);
    if (__atomic_load_n(&m->records[other].generation, __ATOMIC_SEQ_CST) == generation) {
        __atomic_fetch_add(&m->slots[job].blockers, 1, __ATOMIC_SEQ_CST);
        // (ff370's list: a node from the shared free ones, first in the other job's)
        EngineQueue& q = m->waiting_nodes;
        uint32_t free = __atomic_load_n(&q.free_head, __ATOMIC_SEQ_CST), next;
        uint32_t* link;
        do {
            if (uint16_t(free) == 0xffff) {
                log("jobs: more than 1024 waits for other jobs");
                std::abort();
            }
            link = reinterpret_cast<uint32_t*>(q.nodes + uint16_t(free) * q.node_size);
            next = (__atomic_load_n(link, __ATOMIC_RELAXED) & 0xffff) | (((free >> 16) + 1) << 16);
        } while (!__atomic_compare_exchange_n(&q.free_head, &free, next, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
        __atomic_fetch_sub(&q.free_count, 1, __ATOMIC_SEQ_CST);
        uint32_t first = __atomic_load_n(&s.waiting, __ATOMIC_SEQ_CST);
        do *link = first;
        while (!__atomic_compare_exchange_n(&s.waiting, &first, (free & 0xffff) | uint32_t(job) << 16, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
        __atomic_fetch_add(&s.waiting_count, 1, __ATOMIC_SEQ_CST);
    }
    unlock(&s.lock);
}
D1_ENHANCED(000ff490, job_wait_for_enhanced);

}  // namespace d1::engine
