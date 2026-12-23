// The probe for verify_lock_sites.py: the loader's own lock_sites.cpp and host_sync.cpp on the mapped executable.
#include "lock_sites.h"

#include <string>
#include <thread>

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
}  // namespace d1

extern "C" {
uint32_t probe_count() { return uint32_t(d1::kLockSiteCount); }
uint32_t probe_site(uint32_t i, int field) {
    const auto& s = d1::kLockSites[i];
    return field == 0 ? s.at : field == 1 ? s.jump : s.console;
}
uint32_t probe_apply(uint8_t* image, uint8_t* entries) {  // 0, or the site refused
    uint32_t bad = 0;
    return d1::lock_sites_to_pc(image, entries, &bad) ? 0 : bad;
}
void* probe_mutex() { return d1::host_mutex_create(d1::kMutexChecked, nullptr); }
int probe_taken(d1::HostMutex* m) {  // by a thread of its own
    int r = 0;
    std::thread([&] { r = d1::host_mutex_trylock(m); if (!r) d1::host_mutex_unlock(m); }).join();
    return r != 0;
}
}
