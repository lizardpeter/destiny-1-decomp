// host_sync.h's semaphores and event flags on real threads: counts, the maximum, timed waits and the time
// left, a destroy refused while a thread waits, all / any patterns and both clear modes. (Its threads run the
// game's code and need the runtime: the replay test and the game check those.)
#include "host_sync.h"

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <thread>

namespace d1 {
void log(const char*, ...) {}
void* tls_create_thread_block() { return nullptr; }
void tls_set_current(void*) {}
void register_guest_thread(const char*) {}
std::string describe_addr(uint64_t) { return {}; }
extern "C" D1_SYSV uint64_t d1_call_guest_exitable(const void*, uint64_t, uint64_t*) { return 0; }
extern "C" D1_SYSV void d1_guest_exit(uint64_t, uint64_t) { __builtin_trap(); }
namespace os {
uint32_t thread_id() { return 1; }
void set_thread_name(const char*) {}
}  // namespace os
}  // namespace d1

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
static void settle() { std::this_thread::sleep_for(std::chrono::milliseconds(30)); }

int main() {
    using namespace d1;
    // semaphores
    HostSemaphore* s = host_semaphore_create(1, 2, "test");
    check(host_semaphore_wait(s, 1, nullptr) == 0, "a unit available");
    uint32_t t = 20000;
    check(host_semaphore_wait(s, 1, &t) == kHostTimedOut && t == 0, "a timed wait runs out, no time left");
    check(host_semaphore_signal(s, 3) == kHostInvalid, "a signal past the maximum is refused");
    check(host_semaphore_wait(s, 3, nullptr) == kHostInvalid, "a wait for more than the maximum is refused");
    check(host_semaphore_signal(s, 0) == kHostInvalid, "no units");
    std::atomic<int> got{0};
    std::thread w([&] { got = host_semaphore_wait(s, 2, nullptr) == 0 ? 1 : -1; });
    settle();
    check(host_semaphore_destroy(s) == kHostBusy, "a destroy while a thread waits is refused");
    check(host_semaphore_signal(s, 1) == 0 && (settle(), got == 0), "one unit does not satisfy a wait for two");
    check(host_semaphore_signal(s, 1) == 0, "the second unit");
    w.join();
    check(got == 1, "the wait for two returns");
    check(host_semaphore_signal(s, 1) == 0, "signal");
    t = 500000;
    check(host_semaphore_wait(s, 1, &t) == 0 && t == 500000, "an available unit uses none of the time");
    std::thread w2([&] { std::this_thread::sleep_for(std::chrono::milliseconds(50)); host_semaphore_signal(s, 1); });
    t = 2000000;
    check(host_semaphore_wait(s, 1, &t) == 0 && t < 2000000 && t > 0, "a timed wait that is signalled has time left");
    w2.join();
    host_semaphore_fill(s, 5);
    check(host_semaphore_signal(s, 1) == kHostInvalid && host_semaphore_wait(s, 2, nullptr) == 0, "filled to the maximum, no further");
    host_semaphore_fill(s, 0), host_semaphore_fill(s, -1), t = 1000;
    check(host_semaphore_wait(s, 1, &t) == kHostTimedOut, "a fill with nothing adds nothing");
    std::atomic<int> filled{0};
    std::thread f1([&] { host_semaphore_wait(s, 1, nullptr), ++filled; }), f2([&] { host_semaphore_wait(s, 1, nullptr), ++filled; });
    settle();
    host_semaphore_fill(s, 1000);
    f1.join(), f2.join();
    check(filled == 2, "a fill wakes the threads that wait");
    check(host_semaphore_destroy(s) == 0, "destroyed when nothing waits");

    // event flags
    HostEventFlag* e = host_event_create(0, "test");
    uint64_t seen = 0;
    check(host_event_poll(e, 1, kEventAll, &seen) == kHostBusy && seen == 0, "nothing set");
    host_event_set(e, 0b101);
    check(host_event_poll(e, 0b111, kEventAll, &seen) == kHostBusy, "all of a pattern: not all set");
    check(host_event_poll(e, 0b110, kEventAny, &seen) == 0 && seen == 0b101, "any of a pattern");
    check(host_event_wait(e, 0b100, kEventAll | kEventClearPattern, &seen, nullptr) == 0, "wait, clearing the pattern");
    check(host_event_poll(e, 0b001, kEventAll, &seen) == 0 && seen == 0b001, "the rest kept");
    check(host_event_wait(e, 0b001, kEventAll | kEventClearAll, &seen, nullptr) == 0, "wait, clearing all");
    check(host_event_poll(e, ~0ull, kEventAny, &seen) == kHostBusy && seen == 0, "all cleared");
    t = 20000;
    check(host_event_wait(e, 1, kEventAll, &seen, &t) == kHostTimedOut && t == 0, "a timed event wait runs out");
    std::atomic<int> woke{0};
    std::thread a([&] { host_event_wait(e, 1, kEventAll, nullptr, nullptr); ++woke; });
    std::thread b([&] { host_event_wait(e, 1, kEventAll, nullptr, nullptr); ++woke; });
    settle();
    check(host_event_destroy(e) == kHostBusy, "a destroy while threads wait is refused");
    host_event_set(e, 1);
    a.join(), b.join();
    check(woke == 2, "a set wakes every waiter (no clear)");
    host_event_clear(e, 0);
    check(host_event_poll(e, 1, kEventAll, &seen) == kHostBusy, "cleared");
    check(host_event_destroy(e) == 0, "destroyed when nothing waits");
    std::printf("host sync: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
