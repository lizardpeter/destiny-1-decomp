// Native keyboard and mouse: the state producers write and the bindings read (native_input.h).
#include "native_input.h"

#include <atomic>
#include <cstring>

#include "hle.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace d1::input {

namespace {
// Per key and mouse button: bit 0 down, bits 1-31 a count of presses (so a sample sees a press that was
// released again before it).
std::atomic<uint32_t> g_keys[kKeys];
std::atomic<uint32_t> g_buttons[kMouseButtons];
std::atomic<uint32_t> g_wheel_up{0}, g_wheel_down{0};
std::atomic<int64_t> g_dx{0}, g_dy{0};
std::atomic<bool> g_focused{false}, g_captured{false}, g_kbm_last{true};

void set_state(std::atomic<uint32_t>& s, bool down) {
    uint32_t v = s.load(std::memory_order_relaxed);
    for (;;) {
        const bool was = v & 1;
        if (was == down) return;
        const uint32_t next = down ? ((v + 2) | 1) : (v & ~1u);
        if (s.compare_exchange_weak(v, next, std::memory_order_release, std::memory_order_relaxed)) return;
    }
}
}  // namespace

void key_event(int scancode, bool down) {
    if (scancode <= 0 || scancode >= kKeys) return;
    if (down && !g_focused.load(std::memory_order_relaxed)) return;
    set_state(g_keys[scancode], down);
    if (down) g_kbm_last.store(true, std::memory_order_relaxed);
}

void mouse_button_event(int button, bool down) {
    if (button <= 0 || button >= kMouseButtons) return;
    if (down && !g_captured.load(std::memory_order_relaxed)) return;
    set_state(g_buttons[button], down);
    if (down) g_kbm_last.store(true, std::memory_order_relaxed);
}

void mouse_wheel(int notches) {
    if (!g_captured.load(std::memory_order_relaxed) || !notches) return;
    (notches > 0 ? g_wheel_up : g_wheel_down).fetch_add(uint32_t(notches > 0 ? notches : -notches), std::memory_order_relaxed);
}

void mouse_motion(int64_t dx, int64_t dy) {
    if (!g_captured.load(std::memory_order_relaxed)) return;
    g_dx.fetch_add(dx, std::memory_order_relaxed);
    g_dy.fetch_add(dy, std::memory_order_relaxed);
    if (dx > 2 || dx < -2 || dy > 2 || dy < -2) g_kbm_last.store(true, std::memory_order_relaxed);
}

void set_focus(bool focused, bool captured) {
    g_focused.store(focused, std::memory_order_relaxed);
    if (captured != g_captured.exchange(captured, std::memory_order_relaxed)) g_dx = 0, g_dy = 0;
    if (!focused) {  // nothing stays held while the game isn't looking
        for (auto& k : g_keys) set_state(k, false);
        for (auto& b : g_buttons) set_state(b, false);
    }
    if (!captured)
        for (auto& b : g_buttons) set_state(b, false);
}

void sample(Sample& out) {
    // previous press counts, per consumer frame
    static uint32_t last_keys[kKeys], last_buttons[kMouseButtons], last_up, last_down;
    for (int k = 0; k < kKeys; ++k) {
        const uint32_t v = g_keys[k].load(std::memory_order_acquire);
        out.key[k] = (v & 1) || (v >> 1) != (last_keys[k] >> 1);
        last_keys[k] = v;
    }
    for (int b = 0; b < kMouseButtons; ++b) {
        const uint32_t v = g_buttons[b].load(std::memory_order_acquire);
        out.mouse[b] = (v & 1) || (v >> 1) != (last_buttons[b] >> 1);
        last_buttons[b] = v;
    }
    const uint32_t up = g_wheel_up.load(std::memory_order_relaxed), dn = g_wheel_down.load(std::memory_order_relaxed);
    out.wheel_up = int(up - last_up), out.wheel_down = int(dn - last_down);
    last_up = up, last_down = dn;
    out.captured = g_captured.load(std::memory_order_relaxed);
}

bool take_mouse_motion(int64_t& dx, int64_t& dy) {
    if (!g_captured.load(std::memory_order_relaxed)) return false;
    dx = g_dx.exchange(0, std::memory_order_relaxed);
    dy = g_dy.exchange(0, std::memory_order_relaxed);
    return true;
}

void discard_motion() {
    g_dx.store(0, std::memory_order_relaxed);
    g_dy.store(0, std::memory_order_relaxed);
}

bool keyboard_mouse_last() { return g_kbm_last.load(std::memory_order_relaxed); }
void controller_used() { g_kbm_last.store(false, std::memory_order_relaxed); }

#ifdef _WIN32
namespace {
// Set-1 make codes (keyboard raw input) to SDL scancodes; [1] for codes with the E0 prefix.
int scancode_of(USHORT make, USHORT flags) {
    static const unsigned char plain[0x59] = {
        0,   41,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  45,  46,  42,  43,   // 00-0f
        20,  26,  8,   21,  23,  28,  24,  12,  18,  19,  47,  48,  40,  224, 4,   22,   // 10-1f
        7,   9,   10,  11,  13,  14,  15,  51,  52,  53,  225, 49,  29,  27,  6,   25,   // 20-2f
        5,   17,  16,  54,  55,  56,  229, 85,  226, 44,  57,  58,  59,  60,  61,  62,   // 30-3f
        63,  64,  65,  66,  67,  83,  71,  95,  96,  97,  86,  92,  93,  94,  87,  89,   // 40-4f
        90,  91,  98,  99,  0,   0,   100, 68,  69};                                     // 50-58
    if (flags & RI_KEY_E1) return make == 0x45 ? 72 : 0;  // Pause (its first half, 1d, is dropped)
    if (flags & RI_KEY_E0) {
        switch (make) {
        case 0x1c: return 88;   // keypad Enter
        case 0x1d: return 228;  // right Ctrl
        case 0x35: return 84;   // keypad /
        case 0x37: return 70;   // Print Screen
        case 0x38: return 230;  // right Alt
        case 0x47: return 74;   // Home
        case 0x48: return 82;   // Up
        case 0x49: return 75;   // Page Up
        case 0x4b: return 80;   // Left
        case 0x4d: return 79;   // Right
        case 0x4f: return 77;   // End
        case 0x50: return 81;   // Down
        case 0x51: return 78;   // Page Down
        case 0x52: return 73;   // Insert
        case 0x53: return 76;   // Delete
        case 0x5b: return 227;  // left Windows
        case 0x5c: return 231;  // right Windows
        case 0x5d: return 101;  // Menu
        default: return 0;      // (the fake shifts around Print Screen and the keypad)
        }
    }
    return make < sizeof plain ? plain[make] : 0;
}

LRESULT CALLBACK raw_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg != WM_INPUT) return DefWindowProcW(w, msg, wp, lp);
    alignas(8) unsigned char buf[256];
    UINT size = sizeof buf;
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER)) == UINT(-1))
        return DefWindowProcW(w, msg, wp, lp);
    const RAWINPUT& r = *reinterpret_cast<const RAWINPUT*>(buf);
    if (r.header.dwType == RIM_TYPEMOUSE) {
        const RAWMOUSE& m = r.data.mouse;
        if (!(m.usFlags & MOUSE_MOVE_ABSOLUTE) && (m.lLastX || m.lLastY)) mouse_motion(m.lLastX, m.lLastY);
        const USHORT f = m.usButtonFlags;
        static const USHORT down[] = {0, RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_DOWN,
                                      RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_5_DOWN};
        static const USHORT up[] = {0, RI_MOUSE_LEFT_BUTTON_UP, RI_MOUSE_RIGHT_BUTTON_UP, RI_MOUSE_MIDDLE_BUTTON_UP,
                                    RI_MOUSE_BUTTON_4_UP, RI_MOUSE_BUTTON_5_UP};
        for (int b = 1; b < kMouseButtons; ++b) {
            if (f & down[b]) mouse_button_event(b, true);
            if (f & up[b]) mouse_button_event(b, false);
        }
        if (f & RI_MOUSE_WHEEL) {  // whole notches; a smooth-scrolling wheel's partial step counts as one
            const int d = SHORT(m.usButtonData);
            mouse_wheel(d > 0 ? (d / WHEEL_DELTA > 0 ? d / WHEEL_DELTA : 1) : (d / WHEEL_DELTA < 0 ? d / WHEEL_DELTA : -1));
        }
    } else if (r.header.dwType == RIM_TYPEKEYBOARD) {
        const RAWKEYBOARD& k = r.data.keyboard;
        if (const int sc = scancode_of(k.MakeCode, k.Flags)) key_event(sc, !(k.Flags & RI_KEY_BREAK));
    }
    return DefWindowProcW(w, msg, wp, lp);
}

std::atomic<int> g_raw_state{0};  // 0 starting, 1 running, -1 failed
DWORD g_raw_error = 0;

DWORD WINAPI raw_thread(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = raw_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"d1-native raw input";
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    // INPUTSINK: the thread receives input while the game window has focus too (that window is another
    // thread's); key_event and the mouse calls drop input while the game isn't focused or captured.
    RAWINPUTDEVICE rid[2] = {{0x01, 0x02, RIDEV_INPUTSINK, w}, {0x01, 0x06, RIDEV_INPUTSINK, w}};
    if (!w || !RegisterRawInputDevices(rid, 2, sizeof rid[0])) {
        g_raw_error = GetLastError();
        g_raw_state = -1;
        return 1;
    }
    g_raw_state = 1;
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    return 0;
}
}  // namespace

bool start_raw_input() {
    HANDLE t = CreateThread(nullptr, 0, raw_thread, nullptr, 0, nullptr);
    if (!t) return false;
    CloseHandle(t);
    while (g_raw_state.load() == 0) Sleep(1);
    if (g_raw_state.load() < 0) {
        d1::log("input: Windows refused raw input registration (error %lu)", (unsigned long)g_raw_error);
        return false;
    }
    d1::log("input: raw input thread (keyboard and mouse, WM_INPUT)");
    return true;
}
#else
bool start_raw_input() { return true; }  // the window's event loop is the producer here
#endif

}  // namespace d1::input
