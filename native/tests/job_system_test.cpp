// The engine's jobs on the PC (P0143, enhanced/.../engine/platform/jobs.cpp) on real threads: jobs that wait for others, jobs that
// make jobs and wait for them, threads outside the job system that wait. Every job runs once, after those it waits for, and
// on a thread that may run it; idle workers take no CPU time; a full job table is waited out.
#include <sys/mman.h>
#include <time.h>

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "engine/platform/jobs.h"
#include "os.h"

using namespace d1::engine;
using d1::image_global;
using Clock = std::chrono::steady_clock;

namespace d1 {
void log(const char* f, ...) {
    va_list a;
    va_start(a, f), std::vprintf(f, a), std::puts(""), va_end(a);
}
namespace os {
uint64_t clock_ticks() { return __builtin_ia32_rdtsc(); }
uint64_t clock_frequency() { return 2000000000; }
}  // namespace os
}  // namespace d1

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
double cpu_ms() {
    timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

alignas(64) JobManager g_m;
EngineQueueNode g_wait_nodes[1024];
struct Thread {
    uint32_t index = 0, current = 0xffffffff;
    JobWorker* context = nullptr;
};
thread_local Thread t_thread;

// a job of the test's: what it waits for, what it did
struct Job {
    std::atomic<int> ran{0};
    std::vector<int> after;
    int children = 0, queue = 0, spin = 0;
};
std::vector<Job>* g_jobs;
std::atomic<int> g_wrong_thread{0}, g_too_early{0}, g_not_waited{0}, g_most{0}, g_now{0};
int g_of_slot[kJobSlots];
std::atomic<int> g_child_ran{0};
constexpr int kChild = -1;

template <class R, class... A>
R engine(uint64_t va, A... a) { return d1::game_function<D1_GAME_ABI R(A...)>(va)(a...); }

JobHandle make(int queue, int number, const std::vector<JobHandle>& after) {
    const uint16_t j = engine<uint16_t>(0x000fe110, &g_m);
    JobSlot& s = g_m.slots[j];
    JobRecord& r = g_m.records[j];
    check(r.state == kJobFree, "a slot is given out while its job is there");
    r.state = kJobMade, r.queue = uint8_t(queue & ~1), r.flags = queue & 1 ? 8 : 0;
    s.waiting_count = 0, s.waiting = 0xffff, s.blockers = 1;  // (1: not kicked yet)
    g_of_slot[j] = number;
    const JobHandle h{__atomic_add_fetch(&r.generation, 1, __ATOMIC_SEQ_CST), j, 0};
    for (const JobHandle& a : after) engine<void>(0x000ff490, &g_m, j, a.job, a.generation);
    r.state = kJobKicked;
    int32_t none = 0;
    if (__atomic_fetch_sub(&s.blockers, 1, __ATOMIC_SEQ_CST) == 1 &&
        __atomic_compare_exchange_n(&s.blockers, &none, 0x10000, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        engine<void>(0x000fe9f0, &g_m, uint64_t(j));
    return h;
}

D1_GAME_ABI void s_run(JobSlot* s, uint32_t index, JobHandle h, uint64_t, uint64_t) {
    const int queue = g_m.records[h.job].queue + (g_m.records[h.job].flags >> 3 & 1), number = g_of_slot[h.job];
    if (index != t_thread.index || (queue >= 8 && queue <= 9 && index != 0) || (queue < 8 && (index == 0 || index >= 6)) ||
        (queue >= 10 && index < 4))
        ++g_wrong_thread;
    if (const int now = ++g_now; now > g_most) g_most = now;
    s->began = s->ended = 0;
    if (number == kChild) {
        ++g_child_ran;
    } else {
        Job& j = (*g_jobs)[size_t(number)];
        for (const int a : j.after)
            if (!(*g_jobs)[size_t(a)].ran) ++g_too_early;
        for (int i = 0; i < j.spin; ++i) __builtin_ia32_pause();
        std::vector<JobHandle> children;
        for (int i = 0; i < j.children; ++i) children.push_back(make(queue & ~1, kChild, {}));
        for (const JobHandle& c : children) {
            engine<void>(0x000fb750, c);
            if (g_m.records[c.job].generation == c.generation) ++g_not_waited;
        }
        ++j.ran;
    }
    --g_now;
    engine<void>(0x000fec00, &g_m, uint32_t(h.job), index);
}
D1_GAME_ABI uint32_t s_current() { return t_thread.current; }
D1_GAME_ABI void s_set_current(uint32_t j) { t_thread.current = j; }
D1_GAME_ABI void s_set_index(uint32_t i) { t_thread.index = i; }
D1_GAME_ABI JobWorker* s_context() { return t_thread.context; }
D1_GAME_ABI void s_set_context(JobWorker* w) { t_thread.context = w; }
D1_GAME_ABI int64_t s_nothing() { return 0; }
void* g_no_callback;
D1_GAME_ABI void* s_callback() { return &g_no_callback; }
D1_GAME_ABI void s_config(int32_t* c, int32_t general, int32_t async) { c[0] = general, c[1] = async; }
D1_GAME_ABI void s_init(const int32_t* c) {
    image_global<JobManager*>(kJobManager) = &g_m;
    for (int i = 0; i < kJobSlots; ++i) g_m.records[i] = {10, uint16_t(i), 0xffff, 0, 0, 0, {}};
    for (int i = 0; i < 1024; ++i) g_wait_nodes[i].link = i < 1023 ? uint32_t(i + 1) : 0xffff;
    g_m.waiting_nodes = {0, 1024, 1024, sizeof(EngineQueueNode), reinterpret_cast<uint8_t*>(g_wait_nodes), nullptr, {}};
    for (int i = 0; i < c[0] + c[1]; ++i) {
        static const uint8_t kOrders[4][8] = {{9, 8, 255, 255, 255, 255, 255, 255}, {7, 6, 5, 4, 3, 2, 1, 0},
                                              {11, 10, 255, 255, 255, 255, 255, 255}, {13, 12, 255, 255, 255, 255, 255, 255}};
        std::memcpy(g_m.workers[i].order, kOrders[i == 0 ? 0 : i < 4 ? 1 : i < 6 ? 2 : 3], 8);
        g_m.workers[i].index = i, g_m.workers[i].state = 1;
    }
}
std::vector<std::thread> g_threads;
D1_GAME_ABI void s_arguments(uint64_t, const char*, int32_t n, uint64_t, const uint64_t* a) {
    for (int i = 0; i < n; ++i)
        g_threads.emplace_back([index = int32_t(a[i] & 0xffff)] { engine<uint64_t>(0x000fad30, &g_m.workers[index], index); });
}
// ff370: a waiting job off a list, its node back to the free ones
D1_GAME_ABI bool s_pop_waiting(int32_t* count, EngineQueue* q, uint16_t* job) {
    auto* first = reinterpret_cast<uint32_t*>(count + 1);
    const uint32_t v = *first;
    const uint16_t node = uint16_t(v);
    if (node == 0xffff) return false;
    auto* link = reinterpret_cast<uint32_t*>(q->nodes + node * q->node_size);
    *first = *link;
    uint32_t free = __atomic_load_n(&q->free_head, __ATOMIC_SEQ_CST);
    do *link = free;
    while (!__atomic_compare_exchange_n(&q->free_head, &free, node | ((free >> 16) + 1) << 16, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    __atomic_fetch_add(&q->free_count, 1, __ATOMIC_SEQ_CST);
    *job = uint16_t(v >> 16);
    __atomic_fetch_sub(count, 1, __ATOMIC_SEQ_CST);
    return true;
}

void hook(uint64_t va, const void* f) {
    uint8_t* p = &image_global<uint8_t>(va);
    const uint8_t code[] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    std::memcpy(p, code, sizeof code);
    std::memcpy(p + 2, &f, 8);
}
uint64_t g_seed = 7;
int pick(int n) { return int((g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull) >> 33) % n; }
}  // namespace

int main() {
    using namespace std::chrono_literals;
    const auto map = [](uint64_t va, size_t size) {
        return mmap(&image_global<uint8_t>(va), size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != MAP_FAILED;
    };
    if (!map(0, 0x2a00000)) return 2;
    hook(0x000fa980, (void*)&s_run), hook(0x000fc560, (void*)&s_current), hook(0x000fc460, (void*)&s_set_current);
    hook(0x000fc500, (void*)&s_set_index), hook(0x000fc520, (void*)&s_context), hook(0x000fc540, (void*)&s_set_context);
    for (const uint64_t va : {0x000fb030, 0x000f7c30, 0x000f81b0, 0x000fc930, 0x000f88e0, 0x000fb3a0}) hook(va, (void*)&s_nothing);
    hook(0x000fc6d0, (void*)&s_callback), hook(0x001008a0, (void*)&s_config), hook(0x000fc8b0, (void*)&s_init);
    hook(0x000f87f0, (void*)&s_arguments), hook(0x000ff370, (void*)&s_pop_waiting);
    for (auto* f = d1::reconstructed_functions(); f; f = f->next) hook(f->va, f->fn);

    engine<void>(0x000fcee0, 4, 4);
    for (int round = 0; round < 30; ++round) {
        std::vector<Job> jobs(2000);
        g_jobs = &jobs;
        std::vector<JobHandle> handles;
        int children = 0;
        for (int i = 0; i < int(jobs.size()); ++i) {
            Job& j = jobs[size_t(i)];
            static const int kQueues[] = {8, 6, 4, 2, 2, 0, 0, 7, 5, 3, 1, 9, 10, 12, 11, 13};
            j.queue = kQueues[pick(16)], j.spin = pick(300);
            // (as in the game, only ordinary jobs make jobs and wait for them)
            if (j.queue < 8 && pick(8) == 0) children += j.children = 1 + pick(3);
            std::vector<JobHandle> after;
            for (int k = pick(4); k > 0 && i > 0; --k) {
                const int a = i - 1 - pick(std::min(i, 40));
                j.after.push_back(a), after.push_back(handles[size_t(a)]);
            }
            handles.push_back(make(j.queue, i, after));
            if (pick(200) == 0) {
                engine<void>(pick(2) ? 0x000fb750 : 0x000fb8b0, handles.back());  // from outside the job system
                check(j.ran == 1, "a wait ends when the job is done");
            }
        }
        for (const JobHandle& h : handles) engine<void>(0x000fb8b0, h);
        bool once = true;
        for (const Job& j : jobs) once &= j.ran == 1;
        check(once, "every job runs once");
        check(g_child_ran.exchange(0) == children, "every job made by a job runs once");
    }
    check(!g_too_early, "a job runs after those it waits for");
    check(!g_not_waited, "a job that waits for another goes on when that is done");
    check(!g_wrong_thread, "a job runs on a worker that takes its kind");
    std::printf("at once: %d jobs\n", g_most.load());

    // one at a time, the others asleep: nobody misses the call
    std::vector<Job> one(20000);
    g_jobs = &one;
    const auto began = Clock::now();
    for (int i = 0; i < int(one.size()); ++i) engine<void>(0x000fb8b0, make(i % 7, i, {}));
    std::printf("a job from asleep to done and back: %.1f us\n", std::chrono::duration<double, std::micro>(Clock::now() - began).count() / double(one.size()));

    const double before = cpu_ms();
    std::this_thread::sleep_for(500ms);
    const double idle = cpu_ms() - before;
    std::printf("CPU time of eight idle workers in half a second: %.2f ms\n", idle);
    check(idle < 5, "idle workers take no CPU time");
    check(!engine<bool>(0x000faac0), "a thread outside the job system runs no job");

    for (JobWorker& w : g_m.workers) __atomic_store_n(&w.state, w.state == 1 ? 2 : 0, __ATOMIC_SEQ_CST);
    for (int i = 0; i < 100; ++i) engine<void>(0x000fe700, &g_m), std::this_thread::sleep_for(1ms);
    int stopped = 0;
    for (const JobWorker& w : g_m.workers) stopped += w.state == 3;
    check(stopped == 8, "the workers stop when asked");
    if (stopped == 8) for (std::thread& t : g_threads) t.join();
    std::printf(failures ? "%d FAILED\n" : "job system: ok\n", failures);
    std::fflush(stdout);
    _exit(failures != 0);
}
