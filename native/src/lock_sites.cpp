#include "lock_sites.h"

#include <cstring>

#include "host_condition.h"
#include "host_sync.h"

namespace d1 {

enum class Lock : uint8_t {
    Enter, Leave, Try, MakeChecked, MakeRecursive, MakePlain, End, ConditionMake, ConditionEnd, ConditionWakeAll,
    Nothing,  // a mutex attribute made, set or ended: the kind is in the making's own name
    Count
};
const LockSite kLockSites[] = {
#include "lock_sites.inc"
};
const size_t kLockSiteCount = sizeof kLockSites / sizeof *kLockSites;

// What the sites call. 0, or -1 when it failed: their code looks at no more than zero or not, or the sign
// (tools/lock_sites.py --results).
static int answer(int error) { return error ? -1 : 0; }
static D1_SYSV int enter(HostMutex** slot) { return answer(host_mutex_lock(host_mutex_at(slot))); }
static D1_SYSV int leave(HostMutex** slot) { return answer(host_mutex_unlock(host_mutex_at(slot))); }
static D1_SYSV int try_enter(HostMutex** slot) { return answer(host_mutex_trylock(host_mutex_at(slot))); }
template <HostMutexKind Kind>
static D1_SYSV int make(HostMutex** slot) { *slot = host_mutex_create(Kind, nullptr); return 0; }
static D1_SYSV int end(HostMutex** slot) { host_mutex_destroy(slot); return 0; }
static D1_SYSV int condition_make(HostCondition** slot) { *slot = host_condition_create(); return 0; }
static D1_SYSV int condition_end(HostCondition** slot) { host_condition_destroy(slot); return 0; }
static D1_SYSV int condition_wake_all(HostCondition** slot) { return answer(host_condition_broadcast(host_condition_at(slot))); }

bool lock_sites_to_pc(uint8_t* image, uint8_t* entries, uint32_t* bad) {
    for (size_t i = 0; i < kLockSiteCount; ++i) {
        const LockSite& s = kLockSites[i];
        int32_t to;
        std::memcpy(&to, image + s.at + 1, 4);
        const bool nothing = Lock(s.what) == Lock::Nothing;
        if (image[s.at] != (s.jump ? 0xE9 : 0xE8) || s.at + 5 + uint32_t(to) != s.console || s.what >= uint8_t(Lock::Count) ||
            (nothing && s.jump)) {
            *bad = s.at;
            return false;
        }
    }
    void* const functions[] = {
        reinterpret_cast<void*>(&enter), reinterpret_cast<void*>(&leave), reinterpret_cast<void*>(&try_enter),
        reinterpret_cast<void*>(&make<kMutexChecked>), reinterpret_cast<void*>(&make<kMutexRecursive>),
        reinterpret_cast<void*>(&make<kMutexPlain>), reinterpret_cast<void*>(&end), reinterpret_cast<void*>(&condition_make),
        reinterpret_cast<void*>(&condition_end), reinterpret_cast<void*>(&condition_wake_all)};
    static_assert(sizeof functions / sizeof *functions == size_t(Lock::Nothing));
    static_assert(size_t(Lock::Nothing) * 16 <= kLockEntryBytes);
    for (size_t k = 0; k < size_t(Lock::Nothing); ++k) {
        const uint8_t jump[6] = {0xFF, 0x25, 0, 0, 0, 0};  // jmp [the address after it]
        std::memcpy(entries + k * 16, jump, 6);
        std::memcpy(entries + k * 16 + 6, &functions[k], 8);
    }
    for (size_t i = 0; i < kLockSiteCount; ++i) {
        const LockSite& s = kLockSites[i];
        if (Lock(s.what) == Lock::Nothing) {
            const uint8_t answered_0[5] = {0x31, 0xC0, 0x0F, 0x1F, 0x00};  // xor eax,eax; nop
            std::memcpy(image + s.at, answered_0, 5);
            continue;
        }
        const int32_t to = int32_t(entries + s.what * 16 - (image + s.at + 5));
        std::memcpy(image + s.at + 1, &to, 4);
    }
    return true;
}

}  // namespace d1
