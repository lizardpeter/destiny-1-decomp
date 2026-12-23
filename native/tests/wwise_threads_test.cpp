// Wwise's threads (P0115, enhanced/external_libraries/wwise/threads.cpp) on real threads: the I/O thread serves what it
// is asked while it may, sleeps when it has nothing to do, and ends at once; whoever waits for a transfer is woken; a
// game thread that finds the command queue full sleeps until the audio thread has emptied it, and loses nothing.
#include <sys/mman.h>
#include <time.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "external_libraries/wwise/threads.h"
#include "host_condition.h"
#include "host_sync.h"

using namespace d1::wwise;
using d1::image_global;
using Clock = std::chrono::steady_clock;

namespace d1 {
void log(const char*, ...) {}
void* tls_create_thread_block() { return nullptr; }
void tls_set_current(void*) {}
void register_guest_thread(const char*) {}
std::string describe_addr(uint64_t) { return {}; }
extern "C" D1_SYSV uint64_t d1_call_guest_exitable(const void* f, uint64_t a, uint64_t*) {
    return reinterpret_cast<D1_GAME_ABI uint64_t (*)(uint64_t)>(const_cast<void*>(f))(a);
}
extern "C" D1_SYSV void d1_guest_exit(uint64_t, uint64_t) { __builtin_trap(); }
namespace os {
uint32_t thread_id() { return 1; }
void set_thread_name(const char*) {}
}  // namespace os
namespace audio {
void stream_thread_priority() {}
}  // namespace audio
namespace wwise {
decltype(io_thread_start) io_thread_start_enhanced;
decltype(io_thread_stop) io_thread_stop_enhanced;
decltype(io_manual_add) io_manual_add_enhanced, io_manual_remove_enhanced, io_transfer_ended_enhanced;
decltype(task_waits) task_waits_enhanced;
decltype(io_wait_for_task) io_wait_for_task_enhanced;
decltype(io_task_done) io_task_done_enhanced;
decltype(command_queue_create) command_queue_create_enhanced;
decltype(command_queue_destroy) command_queue_destroy_enhanced;
decltype(command_queue_put) command_queue_put_enhanced;
decltype(command_queue_end_batch) command_queue_end_batch_enhanced;
}  // namespace wwise
}  // namespace d1

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
static double cpu_ms() {
    timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

// --- a device: each transfer serves one task
static IoThread g_device;
static StreamTask g_task;
static std::atomic<int> g_served{0}, g_ending{0};
static D1_GAME_ABI void transfer(IoThread* d) {
    if (d->run == 0) return;
    ++g_served;
    io_manual_remove_enhanced(d);
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    if (g_task.waiting) io_task_done_enhanced(d, &g_task);
}
static D1_GAME_ABI bool ended(IoThread*) { return ++g_ending > 2; }  // (two transfers are under way at the end)
static D1_GAME_ABI void starts(IoThread*) {}

// --- the queue's ring: 8 commands, and what the audio thread takes out of it
static std::vector<uint16_t> g_ring, g_done;
static D1_GAME_ABI uint32_t ring_put(void*, const uint16_t* command, uint32_t) {
    if (g_ring.size() == 8) return 0x34;
    g_ring.push_back(command[1]);
    return 1;
}
static D1_GAME_ABI uint32_t largest() { return 0x800; }
template <class F>
static void hook(uint64_t va, F* f) {
    uint8_t* p = &image_global<uint8_t>(va);
    void* page = reinterpret_cast<void*>(reinterpret_cast<uint64_t>(p) & ~0xfffull);
    if (mmap(page, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != page) std::abort();
    const uint8_t code[] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    std::memcpy(p, code, sizeof code);
    std::memcpy(p + 2, &f, 8);
}

int main() {
    using namespace std::chrono_literals;
    hook(0x00ecaca0, &ring_put);
    hook(0x00084e50, &largest);
    if (mmap(&image_global<uint8_t>(0x0294d000), 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED) return 2;

    // the I/O thread
    void* vtable[8] = {};
    vtable[2] = reinterpret_cast<void*>(&transfer), vtable[3] = reinterpret_cast<void*>(&ended), vtable[4] = reinterpret_cast<void*>(&starts);
    g_device.vtable = vtable;
    g_device.max_transfers = 8;
    const ThreadSettings settings{0x100, {}, 0x3f, 0x10000, 1, {}};
    check(io_thread_start_enhanced(&g_device, &settings) == 1 && g_device.thread, "the I/O thread starts");
    for (int i = 0; i < 1000; ++i) io_manual_add_enhanced(&g_device);
    for (int i = 0; i < 2000 && g_served < 1000; ++i) std::this_thread::sleep_for(1ms);
    check(g_served == 1000, "every transfer asked for is done");
    std::this_thread::sleep_for(20ms);  // (the last one is out)
    for (int i = 0; i < 100; ++i) {
        task_waits_enhanced(&g_task);
        io_manual_add_enhanced(&g_device);
        io_wait_for_task_enhanced(&g_device, &g_task);
    }
    check(g_served == 1100 && g_task.waiting == 0, "whoever waits for a transfer is woken");
    double cpu = cpu_ms();
    std::this_thread::sleep_for(300ms);
    check(cpu_ms() - cpu < 30, "an I/O thread with nothing to do sleeps");
    const auto stop = Clock::now();
    io_thread_stop_enhanced(&g_device);
    check(ms_since(stop) < 90, "it ends without the console's pauses of 100 ms");
    check(g_ending == 3 && !g_device.thread && !g_device.lock && !g_device.wake && !g_device.done && !g_device.done_lock, "nothing is left of it");

    // the command queue, with an audio thread that comes round every 21 ms
    static CommandQueue q;
    command_queue_create_enhanced(&q);
    std::atomic<bool> end{false};
    std::thread audio([&] {
        while (!end) {
            std::this_thread::sleep_for(21ms);
            auto* lock = reinterpret_cast<d1::HostMutex*>(q.lock);
            d1::host_mutex_lock(lock);
            g_done.insert(g_done.end(), g_ring.begin(), g_ring.end());
            g_ring.clear();
            q.drain = 0;
            d1::host_mutex_unlock(lock);
            auto* drained = reinterpret_cast<d1::HostMutex*>(q.drained_lock);
            d1::host_mutex_lock(drained);
            q.drained = 1;
            d1::host_condition_broadcast(reinterpret_cast<d1::HostCondition*>(q.drained_wake));
            d1::host_mutex_unlock(drained);
        }
    });
    cpu = cpu_ms();
    const auto start = Clock::now();
    std::vector<std::thread> game;
    for (int t = 0; t < 2; ++t)
        game.emplace_back([t] {
            for (int i = 0; i < 50; ++i) {
                auto* lock = reinterpret_cast<d1::HostMutex*>(q.lock);
                d1::host_mutex_lock(lock);
                uint16_t command[4] = {0, uint16_t(t * 100 + i), 0, 0};
                check(command_queue_put_enhanced(&q, command, 8) == 1, "a command goes in");
                d1::host_mutex_unlock(lock);
            }
        });
    for (auto& g : game) g.join();
    const double took = ms_since(start), used = cpu_ms() - cpu;
    std::this_thread::sleep_for(50ms);
    end = true;
    audio.join();
    check(g_done.size() == 100, "no command is lost");
    int next[2] = {};
    for (const uint16_t c : g_done) check(c % 100 == next[c / 100]++, "each thread's commands stay in order");
    check(took > 200 && used < took / 4, "a thread that waits for room sleeps");
    command_queue_destroy_enhanced(&q);
    std::printf("%s: 100 commands through a queue of 8 in %.0f ms, %.1f ms of CPU\n", failures ? "FAILED" : "ok", took, used);
    return failures != 0;
}
