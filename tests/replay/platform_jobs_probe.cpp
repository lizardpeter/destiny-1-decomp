// The probe for verify_platform_jobs.py: engine/platform/jobs.cpp against the original. Both sides work on the same job
// manager (the probe's memory, its queues made here and filled at random) in the mapped image; the engine's functions they call
// are patched to stand-ins that answer from the case's seed and log every call. A second run has the original and the
// reconstruction share queues from several threads at once.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "engine/platform/jobs.h"

using namespace d1::engine;

namespace {
constexpr int kNodes = 0x201, kLists = kJobQueues + 3;
struct State {
    JobManager m;
    EngineQueueNode nodes[kLists][kNodes];
    EngineQueueEnds ends[kLists];
};
alignas(64) State g_state, g_start;
uint64_t g_seed, g_log;
int g_left;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull, g_log ^= g_log >> 29; }
void text(const char* s) { while (*s) L(uint8_t(*s++)); }
uint64_t bytes(const void* p, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 1099511628211ull;
    return h;
}
uint64_t place(const void* p) {
    const uint64_t at = uint64_t(p) - uint64_t(&g_state);
    return at < sizeof g_state ? at : ~0ull;
}
JobWorker* g_context;
uint64_t g_callback[1];

D1_GAME_ABI bool s_pop(EngineQueue* q, const uint8_t* order, uint16_t* job) {
    L(1), L(place(q)), L(bytes(order, 8)), L(*job);
    if (--g_left <= 0) __atomic_store_n(&g_context->state, 2, __ATOMIC_SEQ_CST);
    if (next() % 3 == 0) return false;
    *job = uint16_t(1 + next() % 0x1ff);
    return true;
}
D1_GAME_ABI bool s_steal() { L(2); return next() % 2; }
D1_GAME_ABI void s_run(JobSlot* s, uint32_t index, uint64_t handle, uint64_t, uint64_t order) {
    L(3), L(place(s)), L(index), L(handle), L(order), L(g_context->job), L(g_state.m.records[(place(s) >> 7) & 0x1ff].state);
}
D1_GAME_ABI void s_handle(JobHandle* h, const JobRecord* r) { L(4), L(place(r)); *h = {r->generation, r->job, 0}; }
D1_GAME_ABI uint64_t s_index() { L(5); return next() % 8; }
D1_GAME_ABI JobWorker* s_context() { L(6); return g_context; }
D1_GAME_ABI uint64_t s_current() { L(7); return next() % 0x200; }
D1_GAME_ABI void s_set_current(uint32_t j) { L(8), L(j); }
D1_GAME_ABI void s_set_index(uint32_t i) { L(9), L(i); }
D1_GAME_ABI void s_set_context(JobWorker* w) { L(10), L(place(w)); }
D1_GAME_ABI void s_clear_handle() { L(11); }
D1_GAME_ABI int64_t s_thread_id() { L(12); return int64_t(next()); }
D1_GAME_ABI void s_suspend_point() { L(13), L(g_context->thread != 0); }
D1_GAME_ABI int32_t s_sleep(JobManager* m, uint32_t i) { L(14), L(place(m)), L(i); return 0; }
D1_GAME_ABI void s_drain(JobManager* m) { L(15), L(place(m)); }
D1_GAME_ABI bool s_done(JobManager* m, const JobHandle* h) { L(16), L(place(m)), L(bytes(h, 8)); return --g_left <= 0; }
D1_GAME_ABI void s_watch(const uint64_t* w) { L(17), L(w[0]), L(w[1]), L(w[2] & 0xffff), L(w[3]), L(w[4]); }
D1_GAME_ABI void* s_callback() { L(18); return g_callback; }
D1_GAME_ABI void s_idle(void* c) { L(19), L(c == g_callback); }
D1_GAME_ABI void s_msleep(int32_t ms) { L(20), L(uint32_t(ms)); }
D1_GAME_ABI void s_ready(JobManager* m, uint64_t j) { L(21), L(place(m)), L(j), L(g_state.m.records[j & 0x1ff].state); }
D1_GAME_ABI void s_finished(JobManager* m, uint32_t j, uint32_t z) { L(22), L(place(m)), L(j), L(z); }
D1_GAME_ABI void s_wake(JobWakes* w, bool always) { L(23), L(place(w)), L(always); }
D1_GAME_ABI uint64_t s_signal(uint32_t s, uint32_t z) { L(24), L(s), L(z); return next() % 2; }
D1_GAME_ABI bool s_wait_ms(uint32_t s, uint32_t ms) { L(25), L(s), L(ms); return next() % 2; }
D1_GAME_ABI int64_t s_frequency() { L(26); return 1000; }
D1_GAME_ABI void s_config(int32_t* c, int32_t a, int32_t b, int32_t d, int32_t e, int32_t f, int32_t g, int32_t h, int32_t i, int32_t j,
                          int32_t k, int32_t l, int32_t m, int32_t n) {
    L(27);
    for (int32_t v : {a, b, d, e, f, g, h, i, j, k, l, m, n}) L(uint32_t(v));
    c[0] = a, c[1] = b;
}
D1_GAME_ABI void s_init(const int32_t* c) { L(28), L(uint32_t(c[0])), L(uint32_t(c[1])), L(d1::image_global<uint32_t>(0x025d28f8)); }
D1_GAME_ABI void s_threads(uint64_t group, const char* name, int32_t n, uint64_t entry, const uint64_t* a) {
    L(29), L(group), text(name), L(uint32_t(n)), L(entry), L(d1::image_global<uint32_t>(0x025d28f8));
    if (n > 0) L(bytes(a, size_t(n) * 8));
}
D1_GAME_ABI void s_start(uint64_t group, const JobThreadSpec* s, int32_t n) { L(30), L(group), L(uint32_t(n)), L(bytes(s, 15 * sizeof *s)); }
D1_GAME_ABI void s_running(bool on) { L(31), L(on), L(d1::image_global<uint32_t>(0x025d28f8)); }

struct Stub {
    uint32_t va;
    void* to;
    uint8_t before[12];
};
Stub g_stubs[] = {{0x000fa750, (void*)&s_pop, {}},         {0x000faac0, (void*)&s_steal, {}},   {0x000fa980, (void*)&s_run, {}},
                  {0x000fd8f0, (void*)&s_handle, {}},      {0x000fc4e0, (void*)&s_index, {}},   {0x000fc520, (void*)&s_context, {}},
                  {0x000fc560, (void*)&s_current, {}},     {0x000fc460, (void*)&s_set_current, {}}, {0x000fc500, (void*)&s_set_index, {}},
                  {0x000fc540, (void*)&s_set_context, {}}, {0x000fb030, (void*)&s_clear_handle, {}}, {0x000f7c30, (void*)&s_thread_id, {}},
                  {0x000f81b0, (void*)&s_suspend_point, {}}, {0x000fe910, (void*)&s_sleep, {}}, {0x000fefd0, (void*)&s_drain, {}},
                  {0x000fe0f0, (void*)&s_done, {}},        {0x0100c340, (void*)&s_watch, {}},   {0x000fc6d0, (void*)&s_callback, {}},
                  {0x000fc930, (void*)&s_idle, {}},        {0x000f7690, (void*)&s_msleep, {}},  {0x000fe9f0, (void*)&s_ready, {}},
                  {0x000fec00, (void*)&s_finished, {}},    {0x0100c790, (void*)&s_wake, {}},    {0x000f4e40, (void*)&s_signal, {}},
                  {0x000f4f80, (void*)&s_wait_ms, {}},     {0x00068e90, (void*)&s_frequency, {}}, {0x001008a0, (void*)&s_config, {}},
                  {0x000fc8b0, (void*)&s_init, {}},        {0x000f87f0, (void*)&s_threads, {}}, {0x000f88e0, (void*)&s_start, {}},
                  {0x000fb3a0, (void*)&s_running, {}}};
constexpr uint32_t kFunctions[] = {0x000fa750, 0x000faac0, 0x000fad30, 0x000fb750, 0x000fb860, 0x000fb8b0, 0x000fcee0, 0x000fe110,
                                   0x000fe700, 0x000fe910, 0x000fe950, 0x000fe9f0, 0x000fec00, 0x000fefd0, 0x000ff490, 0x0100c790};
uint8_t* at(uint32_t va) { return reinterpret_cast<uint8_t*>(d1::kImageBase + va); }
void patch(uint32_t tested, bool on) {
    for (Stub& s : g_stubs) {
        if (s.va == tested) continue;
        if (!on) {
            std::memcpy(at(s.va), s.before, 12);
            continue;
        }
        std::memcpy(s.before, at(s.va), 12);
        const uint8_t jump[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
        std::memcpy(at(s.va), jump, 12);
        std::memcpy(at(s.va) + 2, &s.to, 8);
    }
}

EngineQueue* list(State& s, int i) {
    return i < kJobQueues ? &s.m.ready[i] : i == kJobQueues ? &s.m.released : i == kJobQueues + 1 ? &s.m.free_slots : &s.m.waiting_nodes;
}
// queue i: its first node the one already taken, `n` values behind it, the rest free; links' counts at random. All pointers are
// to g_state, where both sides run.
void make_queue(State& s, int i, int capacity, int n, bool lagging) {
    EngineQueue& q = *list(s, i);
    EngineQueueNode* nodes = s.nodes[i];
    std::vector<uint16_t> order;
    for (int k = 0; k < capacity; ++k) order.push_back(uint16_t(k));
    for (int k = capacity - 1; k > 0; --k) std::swap(order[size_t(k)], order[next() % size_t(k + 1)]);
    q.capacity = capacity, q.node_size = 8, q.nodes = reinterpret_cast<uint8_t*>(g_state.nodes[i]), q.ends = &g_state.ends[i];
    const auto tag = [] { return uint32_t(next() % 4 ? next() : 0xffff) << 16; };
    for (int k = 0; k <= n; ++k)
        nodes[order[size_t(k)]] = {uint32_t(k < n ? order[size_t(k + 1)] : 0xffff) | tag(), uint16_t(1 + next() % 0x1ff), uint16_t(next())};
    for (int k = n + 1; k < capacity; ++k)
        nodes[order[size_t(k)]] = {uint32_t(k + 1 < capacity ? order[size_t(k + 1)] : 0xffff) | tag(), uint16_t(next()), 0};
    q.free_head = (n + 1 < capacity ? order[size_t(n + 1)] : 0xffffu) | tag();
    q.free_count = capacity - n - 1;
    s.ends[i].head = order[0] | tag();
    s.ends[i].tail = order[size_t(lagging && n ? n - 1 : n)] | tag();
}
void make_state(int which) {
    State& s = g_start;
    auto* words = reinterpret_cast<uint64_t*>(&s);
    for (size_t i = 0; i < sizeof s / 8; ++i) words[i] = next() * 0x9E3779B97F4A7C15ull;
    for (int i = 0; i < kLists; ++i) {
        const int capacity = i == kLists - 1 ? 0x40 : 2 + int(next() % 12);
        // (an empty free list only for a queue nobody puts in here)
        const bool put = which == 11 || (which == 12 && i == kJobQueues + 1);
        // (and always a node for one that waits: without any both write past the list's end)
        make_queue(s, i, capacity, i == kLists - 1 ? 0 : int(next() % uint64_t(capacity - put)), next() % 4 == 0);
    }
    for (int j = 0; j < kJobSlots; ++j) {
        JobSlot& slot = s.m.slots[j];
        slot.lock = 0;
        slot.blockers = int32_t(next() % 3);
        slot.waiting_count = 0, slot.waiting = 0xffff;
        slot.began = int64_t(next() % 5000), slot.ended = slot.began + int64_t(next() % 2000);
        static const uint8_t kStates[] = {kJobFree, kJobMade, kJobKicked, kJobReady, kJobRunning, kJobAgain};
        s.m.records[j] = {uint32_t(next()), uint16_t(j), 0xffff, kStates[next() % 6], uint8_t(next()), uint8_t(next() % 13), {}};
    }
    // some jobs wait for others: their nodes from the waiting list's free ones
    EngineQueue& w = s.m.waiting_nodes;
    for (int k = 0; k < 24 && uint16_t(w.free_head) != 0xffff; ++k) {
        JobSlot& on = s.m.slots[next() % 16];
        const uint16_t node = uint16_t(w.free_head);
        EngineQueueNode& n = s.nodes[kLists - 1][node];
        w.free_head = (n.link & 0xffff) | (w.free_head & 0xffff0000), --w.free_count;
        n.link = on.waiting;
        on.waiting = node | uint32_t(next() % kJobSlots) << 16;
        ++on.waiting_count;
    }
    for (int i = 0; i < 8; ++i) s.m.wakes.signalled[i] = int32_t(next() % 2);
    for (JobWorker& x : s.m.workers) {
        x.queues = &g_state.m.ready[0];
        for (uint8_t& q : x.order) q = next() % 5 == 0 ? 0xff : uint8_t(next() % 16);
        x.state = next() % 8 ? 1 : 2;
    }
}
struct Outcome {
    uint64_t log, ret, state;
    uint32_t started;
    bool operator==(const Outcome&) const = default;
};
Outcome run(int which, bool faithful, uint64_t seed) {
    std::memcpy(&g_state, &g_start, sizeof g_state);
    g_seed = seed ^ 0x55, g_log = 0, g_left = int(next() % 40), g_context = &g_state.m.workers[next() % 16];
    d1::image_global<JobManager*>(kJobManager) = &g_state.m;
    d1::image_global<uint32_t>(0x025d28f8) = 77;
    for (int i = 0; i < 11; ++i) d1::image_global<uint32_t>(0x025d12bc + uint64_t(i) * 4) = uint32_t(next());
    JobManager* m = &g_state.m;
    const uint64_t job = 1 + next() % 15, other = next() % kJobSlots, high = next() << 32;
    const uint32_t generation = m->records[other].generation + (next() % 4 == 0);
    uint64_t handle = next();
    JobHandle h;
    std::memcpy(&h, &handle, 8);
    uint8_t order[8];
    for (uint8_t& q : order) q = next() % 3 ? uint8_t(next() % 14) : next() % 2 ? 0xff : uint8_t(next() % 128);
    uint16_t out = 0xabcd;
    const int32_t general = int32_t(next() % 12) - 1, async = int32_t(next() % 6) - 1;
    const uint32_t worker = uint32_t(next() % 8);
    const auto f = [&]<class R, class... A>(D1_GAME_ABI R (*mine)(A...)) {
        return faithful ? mine : reinterpret_cast<D1_GAME_ABI R (*)(A...)>(at(kFunctions[which]));
    };
    uint64_t ret = 0;
    switch (which) {
        case 0: ret = f(&job_queue_pop)(m->ready, order, &out); break;
        case 1: ret = f(&job_steal)(); break;
        case 2: ret = f(&job_worker_run)(g_context, int32_t(worker)); break;
        case 3: f(&job_wait)(h); break;
        case 4: ret = f(&job_run_pending)(); break;
        case 5: f(&job_wait_asleep)(h); break;
        case 6: f(&job_threads_start)(general, async); break;
        case 7: ret = f(&job_slot_take)(m); break;
        case 8: f(&job_workers_wake)(m); break;
        case 9: ret = uint32_t(f(&job_worker_sleep)(m, worker)); break;
        case 10: f(&job_workers_signal)(m); break;
        case 11: f(&job_ready)(m, job); break;
        case 12: f(&job_finished)(m, uint32_t(job)); break;
        case 13: f(&job_released_drain)(m); break;
        case 14: f(&job_wait_for)(m, uint16_t(job), uint16_t(other), generation); break;
        case 15: f(&job_wakes_signal)(&m->wakes, high >> 32 & 1); break;
    }
    // (a node's unused half word is not anyone's)
    return {g_log, ret << 16 | out, bytes(&g_state, sizeof g_state), d1::image_global<uint32_t>(0x025d28f8)};
}
std::string g_report;
}  // namespace

extern "C" {
const char* probe_report() { return g_report.c_str(); }
uint32_t probe_function(int which) { return which < int(std::size(kFunctions)) ? kFunctions[which] : 0; }
uint64_t probe_run(int which, uint64_t seed, uint64_t count) {
    patch(kFunctions[which], true);
    uint64_t bad = 0;
    for (uint64_t c = 0; c < count && !bad; ++c) {
        const uint64_t s = seed * 0x9E3779B97F4A7C15ull + c * 0xD1B54A32D192ED03ull;
        g_seed = s;
        make_state(which);
        const Outcome o = run(which, false, s), f = run(which, true, s);
        if (o == f) continue;
        bad = c + 1;
        char t[120];
        std::snprintf(t, sizeof t, "calls %d result %llx/%llx state %d started %u/%u", o.log == f.log, (unsigned long long)o.ret,
                      (unsigned long long)f.ret, o.state == f.state, o.started, f.started);
        g_report = t;
    }
    patch(kFunctions[which], false);
    return bad;
}
// Two threads put jobs in the ready queues and two take them, one of each the original's and one the reconstruction's: every
// job must come out once.
uint64_t probe_together(uint64_t seed, uint32_t jobs) {
    g_seed = seed;
    make_state(11);
    for (int i = 0; i < kJobQueues; ++i) make_queue(g_start, i, kNodes, 0, false);
    for (JobRecord& r : g_start.m.records) r.flags = 0, r.queue = uint8_t(next() % 3);
    std::memcpy(&g_state, &g_start, sizeof g_state);
    JobManager* m = &g_state.m;
    std::vector<std::atomic<uint32_t>> in_flight(kJobSlots);
    std::atomic<uint32_t> put{0}, taken{0}, wrong{0};
    const uint8_t order[8] = {0, 1, 2, 0xff, 0xff, 0xff, 0xff, 0xff};
    const auto putter = [&](bool mine, uint32_t first) {
        auto* ready = mine ? &job_ready : reinterpret_cast<decltype(&job_ready)>(at(0x000fe9f0));
        for (uint32_t n = 0; n < jobs; ++n) {
            const uint32_t j = first + n % 200;
            while (in_flight[j].load()) std::this_thread::yield();
            in_flight[j].store(1);
            ready(m, j), ++put;
        }
    };
    const auto taker = [&](bool mine) {
        auto* pop = mine ? &job_queue_pop : reinterpret_cast<decltype(&job_queue_pop)>(at(0x000fa750));
        while (taken < jobs * 2 && !wrong) {
            uint16_t j = 0;
            if (!pop(m->ready, order, &j)) {
                std::this_thread::yield();
                continue;
            }
            if (j >= kJobSlots || in_flight[j].exchange(0) != 1) ++wrong;
            ++taken;
        }
    };
    std::thread t[] = {std::thread(putter, false, 1), std::thread(putter, true, 256), std::thread(taker, false), std::thread(taker, true)};
    for (std::thread& x : t) x.join();
    return wrong;
}
}
