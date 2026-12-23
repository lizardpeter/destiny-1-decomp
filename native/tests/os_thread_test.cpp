// Windows: a thread's name of any length, and nothing left of a thread that slept (os_win.cpp).
#include "os.h"

#include <windows.h>

#include <cstdio>
#include <string>
#include <thread>

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
static std::wstring name_now() {
    PWSTR w = nullptr;
    if (FAILED(GetThreadDescription(GetCurrentThread(), &w))) return {};
    const std::wstring s = w;
    LocalFree(w);
    return s;
}
static DWORD handles() {
    DWORD n = 0;
    GetProcessHandleCount(GetCurrentProcess(), &n);
    return n;
}

int main() {
    using namespace d1;
    os::init();
    for (size_t n : {1u, 15u, 62u, 63u, 64u, 65u, 300u}) {
        os::set_thread_name(std::string(n, 'n').c_str());
        check(name_now() == std::wstring(n, L'n'), "the whole name");
    }
    os::set_thread_name("\xc3\xa9t\xc3\xa9");
    check(name_now() == L"\u00e9t\u00e9", "a name in UTF-8");
    const auto sleeper = [] { std::thread([] { os::sleep_us(100); }).join(); };
    sleeper();
    const DWORD before = handles();
    for (int i = 0; i < 100; ++i) sleeper();
    check(handles() < before + 20, "threads that slept leave nothing open");
    std::printf("os threads: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
