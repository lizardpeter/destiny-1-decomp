// The C++ ABI entries the executable calls that need no C++ runtime (no exceptions, RTTI or unwinding),
// as native functions with libc.prx's behaviour: the static-initialisation guards, the pure-virtual and
// terminate handlers, and 128-bit division. The exception ABI, RTTI vtables and Dinkumware's throw helpers
// stay with libc.prx until the C++ runtime moves as a whole (docs/native-platform-inventory.md).
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>
#include <unordered_map>

#include "port.h"
#include "nid.h"

namespace d1 {
namespace {
// The guard is libc.prx's (0x4ab80 / 0x4abf0 / 0x4abe0): byte 0 set once the object is initialised (the
// game's inline check reads only that byte), the 32-bit word at +4 a spin lock held while one thread
// initialises (the others yield until it is released).
std::atomic_ref<uint32_t> guard_lock(uint8_t* g) { return std::atomic_ref<uint32_t>(*reinterpret_cast<uint32_t*>(g + 4)); }
int32_t guard_acquire(uint8_t* g) {
    if (std::atomic_ref<uint8_t>(g[0]).load(std::memory_order_acquire) == 1) return 0;
    auto lock = guard_lock(g);
    for (uint32_t free = 0; !lock.compare_exchange_strong(free, 1, std::memory_order_acquire); free = 0)
        std::this_thread::yield();
    if (std::atomic_ref<uint8_t>(g[0]).load(std::memory_order_acquire) == 1) {
        lock.store(0, std::memory_order_release);
        return 0;
    }
    return 1;  // (the caller initialises, then releases)
}
void guard_release(uint8_t* g) {
    std::atomic_ref<uint8_t>(g[0]).fetch_or(1, std::memory_order_release);
    guard_lock(g).store(0, std::memory_order_release);
}
// (libc.prx reports its error 0xa002000a / 0xa0020008 and stops; the executable installs no terminate
// handler of its own)
[[noreturn]] void pure_virtual() {
    log("C++: pure virtual function called");
    std::abort();
}
[[noreturn]] void terminate() {
    log("C++: std::terminate called");
    std::abort();
}
unsigned __int128 udivti3(unsigned __int128 a, unsigned __int128 b) { return a / b; }
}  // namespace

void* native_cxxabi_import(const std::string& nid) {
    static const std::unordered_map<std::string, void*> entries{
        {nid_of("__cxa_guard_acquire"), guest_entry<&guard_acquire>()},
        {nid_of("__cxa_guard_release"), guest_entry<&guard_release>()},
        {nid_of("__cxa_pure_virtual"), guest_entry<&pure_virtual>()},
        {nid_of("_ZSt9terminatev"), guest_entry<&terminate>()},
        {nid_of("__udivti3"), guest_entry<&udivti3>()},
    };
    const auto it = entries.find(nid);
    return it == entries.end() ? nullptr : it->second;
}

}  // namespace d1
