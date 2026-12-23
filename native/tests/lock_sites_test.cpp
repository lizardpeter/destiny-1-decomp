// lock_sites.h on an image that has nothing but the table's calls: a wrong byte or target is refused with the image
// untouched; then every one of them is run and must do to a real mutex or condition variable what its name says.
#include "lock_sites.h"

#include "os.h"

#if D1_WINDOWS
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "host_condition.h"
#include "host_sync.h"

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
enum class Lock : uint8_t { Enter, Leave, Try, MakeChecked, MakeRecursive, MakePlain, End, ConditionMake, ConditionEnd, ConditionWakeAll, Nothing };
}  // namespace d1
using namespace d1;

static int failures = 0;
static void check(bool ok, const char* what, uint32_t at) {
    if (!ok && ++failures < 20) std::fprintf(stderr, "FAIL: %08x %s\n", at, what);
}
static uint8_t* image;
static uint8_t* start;  // sub rsp, 8; jmp the site
// What the site's call answers, given `slot`.
static int run(const LockSite& s, void* slot) {
    uint8_t kept[5], back[5] = {0x48, 0x83, 0xC4, 0x08, 0xC3};  // add rsp, 8; ret
    std::memcpy(kept, image + s.at + 5, 5);
    uint8_t to[9] = {0x48, 0x83, 0xEC, 0x08, 0xE9};
    const int32_t rel = int32_t(image + s.at - (start + 9));
    std::memcpy(to + 5, &rel, 4);
    std::memcpy(start, to, 9);
    if (!s.jump) std::memcpy(image + s.at + 5, back, 5);
    // (a jump is a function's last instruction: straight to it)
    const int r = reinterpret_cast<D1_SYSV int (*)(void*)>(s.jump ? image + s.at : start)(slot);
    if (!s.jump) std::memcpy(image + s.at + 5, kept, 5);
    return r;
}
static int elsewhere(HostMutex* m) {  // whether another thread gets it
    int r = 0;
    std::thread([&] { r = host_mutex_trylock(m); if (!r) host_mutex_unlock(m); }).join();
    return r;
}

int main() {
    constexpr size_t kImage = 0x012ac400, kAll = kImage + 0x10000;
#if D1_WINDOWS
    image = static_cast<uint8_t*>(VirtualAlloc(nullptr, kAll, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!image) return 2;
#else
    image = static_cast<uint8_t*>(mmap(nullptr, kAll, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (image == MAP_FAILED) return 2;
#endif
    uint8_t* entries = image + kImage + 0x1000;
    start = image + kImage + 0x2000;
    for (size_t i = 0; i < kLockSiteCount; ++i) {
        const LockSite& s = kLockSites[i];
        check(!i || kLockSites[i - 1].at + 5 <= s.at, "is out of order", s.at);
        const int32_t to = int32_t(s.console - (s.at + 5));
        image[s.at] = s.jump ? 0xE9 : 0xE8;
        std::memcpy(image + s.at + 1, &to, 4);
    }
    const std::string before(reinterpret_cast<char*>(image), kImage);
    uint32_t bad = 0;
    for (size_t i : {size_t(0), kLockSiteCount / 2, kLockSiteCount - 1})
        for (int byte : {0, 1}) {  // the instruction, its target
            const uint32_t at = kLockSites[i].at;
            image[at + byte] ^= 1;
            check(!lock_sites_to_pc(image, entries, &bad) && bad == at, "a wrong call isn't refused", at);
            image[at + byte] ^= 1;
            check(!std::memcmp(image, before.data(), kImage), "a refusal changed the image", at);
        }
    if (!lock_sites_to_pc(image, entries, &bad)) return std::fprintf(stderr, "FAIL: refused at %08x\n", bad), 1;
    check(!lock_sites_to_pc(image, entries, &bad), "done twice", 0);

    for (size_t i = 0; i < kLockSiteCount; ++i) {
        const LockSite& s = kLockSites[i];
        HostMutex* m = host_mutex_create(kMutexPlain, nullptr);
        HostMutex* const given = m;
        HostCondition* c = nullptr;
        switch (Lock(s.what)) {
        case Lock::Enter:
            check(run(s, &m) == 0 && elsewhere(m), "doesn't lock", s.at);
            host_mutex_unlock(m);
            m = nullptr;  // (a static initialiser: made on first use)
            check(run(s, &m) == 0 && m && elsewhere(m), "doesn't make a static one", s.at);
            check(run(s, &m) == -1, "a second lock of a checked one isn't refused", s.at);
            host_mutex_unlock(m);
            break;
        case Lock::Leave:
            host_mutex_lock(m);
            check(run(s, &m) == 0 && !elsewhere(m), "doesn't unlock", s.at);
            break;
        case Lock::Try:
            check(run(s, &m) == 0 && elsewhere(m), "doesn't lock", s.at);
            check(run(s, &m) == -1, "gets a taken one", s.at);
            host_mutex_unlock(m);
            break;
        case Lock::MakeChecked: case Lock::MakeRecursive: case Lock::MakePlain: {
            const bool recursive = Lock(s.what) == Lock::MakeRecursive;
            check(run(s, &m) == 0 && m != given, "makes none", s.at);
            check(host_mutex_lock(m) == 0 && (host_mutex_trylock(m) == 0) == recursive, "makes another kind", s.at);
            if (recursive) host_mutex_unlock(m);
            host_mutex_unlock(m);
            check((host_mutex_unlock(m) != 0) == (Lock(s.what) != Lock::MakePlain), "checks otherwise", s.at);
            break;
        }
        case Lock::End: check(run(s, &m) == 0 && !m, "doesn't end it", s.at); break;
        case Lock::ConditionMake: check(run(s, &c) == 0 && c, "makes none", s.at); break;
        case Lock::ConditionEnd:
            c = host_condition_create();
            check(run(s, &c) == 0 && !c, "doesn't end it", s.at);
            break;
        case Lock::ConditionWakeAll: {
            c = host_condition_create();
            bool ready = false, woken = false;
            host_mutex_lock(m);
            std::thread t([&] {
                host_mutex_lock(m);
                ready = true;
                woken = host_condition_wait_us(c, m, 5'000'000) == 0;
                host_mutex_unlock(m);
            });
            while (!ready) { host_mutex_unlock(m); std::this_thread::yield(); host_mutex_lock(m); }
            host_mutex_unlock(m);
            check(run(s, &c) == 0, "fails", s.at);
            t.join();
            check(woken, "wakes nobody", s.at);
            break;
        }
        case Lock::Nothing:
            check(run(s, &m) == 0 && m == given, "touches the attribute", s.at);
            break;
        }
    }
    std::printf("lock-sites: %zu calls, %d failures\n", kLockSiteCount, failures);
    return failures != 0;
}
