// Windows, on a desktop: the raw-input thread (native_input.cpp) with input this program sends. Every press, release and count
// of motion arrives, soon, and between them the thread sleeps. (Not run by ctest: it moves the pointer and presses keys.)
#include "native_input.h"

#include <windows.h>

#include <cstdio>

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1

static double cpu_ms() {
    FILETIME a, b, k, u;
    GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
    return double((uint64_t(k.dwHighDateTime) << 32 | k.dwLowDateTime) + (uint64_t(u.dwHighDateTime) << 32 | u.dwLowDateTime)) / 1e4;
}
static void send_key(bool down) {
    INPUT i{};
    i.type = INPUT_KEYBOARD, i.ki.wVk = 'W', i.ki.wScan = 0x11, i.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &i, sizeof i);
}
static void send_motion(int dx) {
    INPUT i{};
    i.type = INPUT_MOUSE, i.mi.dx = dx, i.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &i, sizeof i);
}

int main() {
    using namespace d1::input;
    const HWND w = CreateWindowExW(0, L"STATIC", L"raw input test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 400, 300, nullptr, nullptr, nullptr, nullptr);
    SetForegroundWindow(w), SetFocus(w);
    if (!start_raw_input()) return 1;
    set_focus(true, true);
    const auto pump = [] {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    };
    Sleep(300), pump(), discard_motion();  // (the pointer's own first move)
    int late = 0;
    int64_t moved = 0;
    static Sample s;
    const auto wait_for = [&](bool down) {
        for (int ms = 0; ms < 500; ++ms) {
            pump();
            sample(s);
            if (s.key[26] == down) return;
            Sleep(1);
        }
        ++late;
    };
    for (int i = 0; i < 300; ++i) {
        send_key(true), wait_for(true);
        send_motion(i & 1 ? 3 : -2);
        send_key(false), wait_for(false);
        if (int64_t dx, dy; take_mouse_motion(dx, dy)) moved += dx;
    }
    Sleep(100), pump();
    if (int64_t dx, dy; take_mouse_motion(dx, dy)) moved += dx;
    const double before = cpu_ms();
    Sleep(2000);
    const double idle = cpu_ms() - before;
    const bool ok = !late && moved == 150 && idle < 100;
    std::printf("raw input: %d of 600 key events late, %lld of 150 counts, %.0f ms of CPU in 2 s without input: %s\n", late, static_cast<long long>(moved), idle, ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}
