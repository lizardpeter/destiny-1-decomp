// os::readable and os::committed_bytes against memory this test maps, protects and releases; the clocks.
#include "os.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace d1 {
void log(const char* fmt, ...) {  // (os_*.cpp report through the runtime's log)
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}
}  // namespace d1

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}

int main() {
    using namespace d1;
    os::init();
    const uint64_t g = os::granularity(), n = 8 * g;
    const uint64_t before = os::committed_bytes();
    auto* p = static_cast<uint8_t*>(os::alloc(0, n, os::kRead | os::kWrite, false));
    check(p != nullptr, "alloc");
    check(os::committed_bytes() >= before + n / 2, "committed bytes grow with an allocation");
    check(os::readable(p, n), "an allocation is readable");
    check(os::readable(p + 3, 0), "a size of 0 asks for the byte at the address");
    check(os::readable(p + n - 1, 1), "its last byte");
    check(os::protect(p + 4 * g, g, 0), "protect");
    check(!os::readable(p, n), "not readable across a page with no access");
    check(os::readable(p, 4 * g), "readable up to it");
    check(!os::readable(p + 4 * g, 1), "the page itself");
    check(os::readable(p + 5 * g, 3 * g), "readable after it");
    check(os::protect(p + 4 * g, g, os::kRead), "protect read-only");
    check(os::readable(p, n), "read-only is readable");
    check(!os::readable(p, ~uint64_t(0)), "a range that wraps");
    check(os::release(p, n), "release");
    check(!os::readable(p, 1), "released memory");
    auto* r = static_cast<uint8_t*>(os::reserve(0, n, false));
    check(r && !os::readable(r, 1), "reserved address space is not readable");
    if (r) os::release(r, n);
    check(os::readable(&failures, sizeof failures), "the program's own data");
    // the clocks: monotonic, the frequency matching real time, the wall clock matching time()
    const uint64_t f = os::clock_frequency(), a = os::clock_ticks();
    os::sleep_us(50000);
    const uint64_t b = os::clock_ticks();
    const double s = double(b - a) / double(f);
    check(f > 0 && b > a, "the clock moves on");
    check(s > 0.045 && s < 0.5, "50 ms of sleep is about 50 ms of ticks");
    const int64_t us = os::realtime_us(), now = int64_t(std::time(nullptr));
    check(us / 1000000 >= now - 2 && us / 1000000 <= now + 2, "the wall clock is time()'s");
    std::printf("os memory: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
