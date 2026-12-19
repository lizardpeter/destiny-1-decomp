// The native C++ ABI entries (src/pc_cxxabi.cpp): the static-initialisation guard keeps libc.prx's layout
// (byte 0 set when initialised, the lock word at +4 free again), exactly one of many racing threads
// initialises, and the 128-bit division is exact.
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "nid.h"

namespace d1 {
void* native_cxxabi_import(const std::string& nid);
void log(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    std::vfprintf(stderr, fmt, a);
    va_end(a);
}
}  // namespace d1

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "failed: %s (line %d)\n", #c, __LINE__); return 1; } } while (0)

int main() {
    using Acquire = int32_t (*)(uint8_t*);
    using Release = void (*)(uint8_t*);
    using Div = unsigned __int128 (*)(unsigned __int128, unsigned __int128);
    auto acquire = reinterpret_cast<Acquire>(d1::native_cxxabi_import(d1::nid_of("__cxa_guard_acquire")));
    auto release = reinterpret_cast<Release>(d1::native_cxxabi_import(d1::nid_of("__cxa_guard_release")));
    auto div = reinterpret_cast<Div>(d1::native_cxxabi_import(d1::nid_of("__udivti3")));
    CHECK(acquire && release && div && d1::native_cxxabi_import(d1::nid_of("__cxa_pure_virtual")));
    CHECK(!d1::native_cxxabi_import(d1::nid_of("__cxa_throw")));

    for (int round = 0; round < 200; ++round) {
        alignas(8) uint8_t guard[8] = {};
        std::atomic<int> inits{0}, done{0};
        int object = 0;
        std::vector<std::thread> threads;
        for (int t = 0; t < 8; ++t)
            threads.emplace_back([&] {
                if (guard[0] != 1 && acquire(guard)) {
                    ++inits;
                    object = 42;
                    release(guard);
                }
                if (object == 42) ++done;
            });
        for (auto& t : threads) t.join();
        CHECK(inits == 1 && done == 8);
        uint32_t lock;
        std::memcpy(&lock, guard + 4, 4);
        CHECK(guard[0] == 1 && lock == 0);
        CHECK(acquire(guard) == 0);
    }
    const unsigned __int128 a = (unsigned __int128)0x0123456789abcdefull << 64 | 0xfedcba9876543210ull;
    CHECK(div(a, 0x1000) == a >> 12 && div(a, a) == 1 && div(7, 2) == 3);
    std::printf("guards (200 rounds of 8 threads, libc.prx's layout) and 128-bit division passed\n");
    return 0;
}
