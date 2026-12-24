// The engine's pages (host_memory.h, P0063) over a long session: far more than its address range taken and given back in
// all, with something of the executable's in the middle of the range, which must come to no harm.
#include "host_memory.h"

#include <cstring>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "port.h"
#include "os.h"
#include "runtime.h"

namespace d1 {
void log(const char*, ...) {}

Runtime& rt() { static Runtime r; return r; }
bool gpu_active() { return false; }
}  // namespace d1

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok && ++failures < 10) std::fprintf(stderr, "FAIL: %s\n", what);
}

int main() {
    using namespace d1;
    os::init();
    constexpr uint64_t kExe = 0x800000000ull, kMiB = 1 << 20;
    auto* exe = static_cast<uint64_t*>(os::alloc(kExe, 16 * kMiB, os::kRead | os::kWrite, false));
    check(uint64_t(exe) == kExe, "the executable's place");
    for (uint64_t i = 0; i < 16 * kMiB / 8; i += 512) exe[i] = i ^ 0x1234;
    const auto whole = [&] {
        for (uint64_t i = 0; i < 16 * kMiB / 8; i += 512)
            if (exe[i] != (i ^ 0x1234)) return false;
        return true;
    };
    {  // the hooks' area behind it: code sealed (hooks.cpp, seal_code), the data after it still written, by that code too
        constexpr uint64_t kCode = kMiB, kData = 0x10000;
        auto* near = static_cast<uint8_t*>(os::alloc(kExe + 48 * kMiB, kCode + kData, os::kRead | os::kWrite | os::kExec, false));
        check(uint64_t(near) == kExe + 48 * kMiB, "near the executable");
        const uint8_t count[] = {0xFF, 0x05, 0xFA, 0xFF, 0x0F, 0x00, 0x8B, 0x05, 0xF4, 0xFF, 0x0F, 0x00, 0xC3};  // inc [data]; mov eax, [data]; ret
        std::memcpy(near, count, sizeof count);
        check(os::protect(near, kCode, os::kRead | os::kExec) && os::protect(near + kCode, kData, os::kRead | os::kWrite), "sealed");
        const auto run = reinterpret_cast<int (*)()>(near);
        check(run() == 1 && run() == 2 && *reinterpret_cast<int*>(near + kCode) == 2, "sealed code runs");
        check(os::protect(near, kCode, os::kRead | os::kWrite) && (near[0] = 0xC3, true), "opened again");
    }
    // some that stay, some that go, of several sizes: 96 GiB in all, at most 1 GiB at a time
    struct Page { uint64_t* p; uint64_t size, mark; };
    std::vector<Page> held;
    uint64_t total = 0, n = 0;
    while (total < 96ull << 30 && failures < 10) {
        const uint64_t size = (n * 7 % 61 + 1) * kMiB + n % 5 * 0x4000;
        auto* p = static_cast<uint64_t*>(native_memory_alloc(size, 0x4000, "pages"));
        check(p != nullptr, "pages");
        if (!p) break;
        check(!(uint64_t(p) & 0x3fff), "aligned");
        check(p[0] == 0 && p[size / 8 - 1] == 0, "zeroed");
        p[0] = p[size / 8 - 1] = n;
        held.push_back({p, size, n});
        total += size, ++n;
        if (held.size() > 32) {
            const size_t at = n * 13 % held.size();
            const Page& h = held[at];
            check(h.p[0] == h.mark && h.p[h.size / 8 - 1] == h.mark, "nobody else's");
            check(native_memory_free(h.p), "given back");
            held.erase(held.begin() + ptrdiff_t(at));
        }
        if (n % 256 == 0) check(whole(), "the executable is whole");
    }
    check(total >= 96ull << 30, "96 GiB in all");
    check(whole(), "the executable is whole at the end");
    // a reservation's place is not given to pages
    const uint64_t region = native_memory_reserve(256 * kMiB, 0x10000);
    check(region && native_memory_commit(region, kMiB, "region"), "a region");
    for (const Page& h : held) check(native_memory_free(h.p) && !native_memory_free(h.p), "given back once");
    auto* p = native_memory_alloc(300 * kMiB, 0x4000, "pages");
    check(p && (uint64_t(p) >= region + 256 * kMiB || uint64_t(p) + 300 * kMiB <= region), "apart from the region");
    std::printf("native memory: %.1f GiB in %llu pieces: %s\n", double(total) / double(1 << 30), static_cast<unsigned long long>(n), failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
