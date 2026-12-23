// P0117: DemonWare's threads, mutexes, semaphores and time are the PC's (host_sync.h, os.h), which its objects hold and it
// calls directly. Its threads carry a name and have room for the PC code they run (names looked up, HTTP). Elapsed times are
// the CPU's counter's, so a clock that is set while the game runs neither ends a wait nor makes one endless (B0242); a thread
// that did not start is not joined (B0244).
#include "external_libraries/demonware/platform_thread.h"

#include "host_sync.h"
#include "os.h"

namespace d1::demonware {
namespace {
constexpr uint64_t kStack = 512 * 1024;  // (DemonWare gives no size: the console had its default)
constexpr int kPriority = 700;           // (the console's default; kept to be read back, the PC schedules)
constexpr uint64_t kAnyCore = 0x7f;
HostMutex* mutex(uint64_t* m) { return host_mutex_at(reinterpret_cast<HostMutex**>(m)); }
HostSemaphore* semaphore(const uint64_t* s) { return reinterpret_cast<HostSemaphore*>(*s); }

// Microseconds since 1970 when the game first asked, and from then on only forwards. DemonWare compares its own times, and
// seeds its random numbers with one, which is why it starts from the date.
uint64_t now_us() {
    static const struct {
        uint64_t ticks = os::clock_ticks();
        uint64_t us = uint64_t(os::realtime_us());
    } start;
    const int64_t passed = int64_t(os::clock_ticks() - start.ticks);
    if (passed <= 0) return start.us;
    const uint64_t f = os::clock_frequency(), t = uint64_t(passed);
    return start.us + t / f * 1000000 + t % f * 1000000 / f;
}
}  // namespace

D1_GAME_ABI bool thread_create_enhanced(ThreadStart start, void* run, uint64_t* handle, int32_t, uint32_t, uint32_t, uint32_t) {
    int error = 0;
    return host_thread_create(start, run, kStack, false, kPriority, kAnyCore, "DemonWare", reinterpret_cast<HostThread**>(handle), &error);  // (*handle 0 if not)
}
D1_ENHANCED(0123f440, thread_create_enhanced);
D1_GAME_ABI void thread_join_enhanced(const uint64_t* handle) {
    if (*handle) host_thread_join(reinterpret_cast<HostThread*>(*handle), nullptr);
}
D1_ENHANCED(0123f480, thread_join_enhanced);
D1_GAME_ABI void* thread_main_enhanced(ThreadRun* run) {
    run->runnable->table->run(run->runnable, run->args);  // (nobody asks for its result)
    __atomic_store_n(&run->thread->running, uint8_t(0), __ATOMIC_RELEASE);
    return nullptr;
}
D1_ENHANCED(01228e30, thread_main_enhanced);

D1_GAME_ABI uint64_t mutex_create_enhanced() { return reinterpret_cast<uint64_t>(host_mutex_create(kMutexRecursive, "DemonWare")); }
D1_ENHANCED(0123ea60, mutex_create_enhanced);
D1_GAME_ABI bool mutex_lock_enhanced(uint64_t* m) { return host_mutex_lock(mutex(m)) == 0; }
D1_ENHANCED(0123eb90, mutex_lock_enhanced);
D1_GAME_ABI bool mutex_unlock_enhanced(uint64_t* m) { return host_mutex_unlock(mutex(m)) == 0; }
D1_ENHANCED(0123ebf0, mutex_unlock_enhanced);
D1_GAME_ABI bool mutex_destroy_enhanced(uint64_t* m) {
    host_mutex_destroy(reinterpret_cast<HostMutex**>(m));
    return true;
}
D1_ENHANCED(0123ec50, mutex_destroy_enhanced);

D1_GAME_ABI uint64_t semaphore_create_enhanced(int32_t initial, int32_t most) {
    return reinterpret_cast<uint64_t>(host_semaphore_create(initial, most, "DemonWare"));
}
D1_ENHANCED(012aa440, semaphore_create_enhanced);
D1_GAME_ABI void semaphore_destroy_enhanced(const uint64_t* s) { host_semaphore_destroy(semaphore(s)); }
D1_ENHANCED(012aa4c0, semaphore_destroy_enhanced);
D1_GAME_ABI void semaphore_signal_enhanced(const uint64_t* s) { host_semaphore_signal(semaphore(s), 1); }
D1_ENHANCED(012aa4d0, semaphore_signal_enhanced);
D1_GAME_ABI bool semaphore_wait_enhanced(const uint64_t* s) { return host_semaphore_wait(semaphore(s), 1, nullptr) == 0; }
D1_ENHANCED(012aa4e0, semaphore_wait_enhanced);

D1_GAME_ABI uint64_t time_us_enhanced() { return now_us(); }
D1_ENHANCED(0123f750, time_us_enhanced);
D1_GAME_ABI uint32_t time_ms_enhanced() { return uint32_t(now_us() / 1000); }
D1_ENHANCED(0123f7f0, time_ms_enhanced);
D1_GAME_ABI void sleep_ms_enhanced(uint32_t ms) { os::sleep_us(uint64_t(ms) * 1000); }
D1_ENHANCED(0123f7e0, sleep_ms_enhanced);

}  // namespace d1::demonware
