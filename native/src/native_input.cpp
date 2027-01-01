// Native keyboard and mouse: the state producers write and the bindings read (native_input.h).
#include "native_input.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>

#include "port.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace d1::input {

int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

namespace {
std::atomic<int64_t> g_dx{0}, g_dy{0};  // the motion in the log

// The log behind read_until. Producers add to its end, the one reader takes from its front.
struct Event {
    enum What : uint8_t { key, button, wheel, motion } what;
    bool down;
    int16_t code;  // (wheel: notches, + up)
    int32_t dx, dy;
    int64_t us;
};
struct Log {
    std::mutex mutex;
    std::deque<Event> events;
    bool key[kKeys] = {}, mouse[kMouseButtons] = {};  // as of what was read

    void add(const Event& e) {
        std::lock_guard lock(mutex);
        // (an 8 kHz mouse: a quarter of a millisecond in one entry)
        if (e.what == Event::motion && !events.empty() && events.back().what == Event::motion && e.us - events.back().us < 250) {
            events.back().dx += e.dx, events.back().dy += e.dy;
            return;
        }
        events.push_back(e);
        if (events.size() > 16384) take(events.front()), events.pop_front();  // (nobody reads: a loading screen)
    }
    void take(const Event& e) {  // (read, or dropped)
        if (e.what == Event::motion) g_dx.fetch_sub(e.dx, std::memory_order_relaxed), g_dy.fetch_sub(e.dy, std::memory_order_relaxed);
        if (e.what == Event::key) key[e.code] = e.down;
        if (e.what == Event::button) mouse[e.code] = e.down;
    }
} g_log;
// Per key and mouse button: bit 0 down, bits 1-31 a count of presses (so a sample sees a press that was
// released again before it).
std::atomic<uint32_t> g_keys[kKeys];
std::atomic<uint32_t> g_buttons[kMouseButtons];
std::atomic<uint32_t> g_wheel_up{0}, g_wheel_down{0};
std::atomic<bool> g_focused{false}, g_captured{false}, g_kbm_last{true};
// Counts moved since the controller was last used: motion means the player went back to the mouse once it adds up
// (an 8 kHz mouse reports a count or two at a time, so no single report says so).
std::atomic<int64_t> g_motion_since_controller{0};
constexpr int64_t kMouseUsedCounts = 60;

// D1_INPUT_STATS=1: once every five seconds, the mouse reports received a second, the longest gap between two
// while they were coming in, and how old the newest report was when a frame took the motion.
const bool g_stats = std::getenv("D1_INPUT_STATS") != nullptr;
std::atomic<uint64_t> g_reports{0};
std::atomic<int64_t> g_last_report_us{0}, g_longest_gap_us{0};
void motion_report() {
    g_reports.fetch_add(1, std::memory_order_relaxed);
    if (!g_stats) return;
    const int64_t now = now_us(), last = g_last_report_us.exchange(now, std::memory_order_relaxed);
    if (const int64_t gap = now - last; gap < 100000 && gap > g_longest_gap_us.load(std::memory_order_relaxed))
        g_longest_gap_us.store(gap, std::memory_order_relaxed);
}
void frame_stats(bool moved) {
    if (!g_stats) return;
    static int64_t since = now_us(), age_sum = 0, age_max = 0;
    static uint64_t frames = 0, moving = 0, reports0 = 0;
    const int64_t now = now_us();
    ++frames;
    if (moved) {
        const int64_t age = now - g_last_report_us.load(std::memory_order_relaxed);
        ++moving, age_sum += age;
        if (age > age_max) age_max = age;
    }
    if (now - since < 5000000) return;
    const double secs = double(now - since) / 1e6;
    const uint64_t r = g_reports.load(std::memory_order_relaxed);
    d1::log("input: %.0f mouse reports/s, longest gap %.2f ms | %.0f input frames/s, %.0f%% with motion, newest "
            "report %.3f ms old on average (%.3f ms at most)", double(r - reports0) / secs,
            double(g_longest_gap_us.exchange(0)) / 1000.0, double(frames) / secs, 100.0 * double(moving) / double(frames),
            moving ? double(age_sum) / double(moving) / 1000.0 : 0.0, double(age_max) / 1000.0);
    since = now, reports0 = r, frames = moving = 0, age_sum = age_max = 0;
}

void set_state(std::atomic<uint32_t>& s, bool down, Event::What what, int code) {
    uint32_t v = s.load(std::memory_order_relaxed);
    for (;;) {
        const bool was = v & 1;
        if (was == down) return;
        const uint32_t next = down ? ((v + 2) | 1) : (v & ~1u);
        if (s.compare_exchange_weak(v, next, std::memory_order_release, std::memory_order_relaxed))
            return g_log.add({what, down, int16_t(code), 0, 0, now_us()});
    }
}
}  // namespace

void key_event(int scancode, bool down) {
    if (scancode <= 0 || scancode >= kKeys) return;
    if (down && !g_focused.load(std::memory_order_relaxed)) return;
    set_state(g_keys[scancode], down, Event::key, scancode);
    if (down) g_kbm_last.store(true, std::memory_order_relaxed);
}

void mouse_button_event(int button, bool down) {
    if (button <= 0 || button >= kMouseButtons) return;
    if (down && !g_captured.load(std::memory_order_relaxed)) return;
    set_state(g_buttons[button], down, Event::button, button);
    if (down) g_kbm_last.store(true, std::memory_order_relaxed);
}

void mouse_wheel(int notches) {
    if (!g_captured.load(std::memory_order_relaxed) || !notches) return;
    (notches > 0 ? g_wheel_up : g_wheel_down).fetch_add(uint32_t(notches > 0 ? notches : -notches), std::memory_order_relaxed);
    g_log.add({Event::wheel, false, int16_t(notches), 0, 0, now_us()});
}

static std::atomic<uint32_t> g_total_x{0}, g_total_y{0};  // (one thread reports)
void mouse_totals(int32_t& x, int32_t& y) { x = int32_t(g_total_x.load(std::memory_order_acquire)), y = int32_t(g_total_y.load(std::memory_order_acquire)); }

void mouse_motion(int64_t dx, int64_t dy) {
    if (!g_captured.load(std::memory_order_relaxed)) return;
    motion_report();
    g_dx.fetch_add(dx, std::memory_order_relaxed);
    g_dy.fetch_add(dy, std::memory_order_relaxed);
    g_log.add({Event::motion, false, 0, int32_t(dx), int32_t(dy), now_us()});
    const uint32_t x = g_total_x.load(std::memory_order_relaxed) + uint32_t(dx), y = g_total_y.load(std::memory_order_relaxed) + uint32_t(dy);
    g_total_x.store(x, std::memory_order_release), g_total_y.store(y, std::memory_order_release);
    if (!g_kbm_last.load(std::memory_order_relaxed)) {
        const int64_t d = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
        if (g_motion_since_controller.fetch_add(d, std::memory_order_relaxed) + d >= kMouseUsedCounts)
            g_kbm_last.store(true, std::memory_order_relaxed);
    }
}

int WheelSteps::add(int delta) {
    if ((delta > 0) != (rest > 0)) rest = 0;  // (a turn back starts afresh)
    rest += delta;
    const int notches = rest / 120;
    rest -= notches * 120;
    return notches;
}

bool AbsolutePointer::move(int32_t x, int32_t y, int width, int height, int64_t& dx, int64_t& dy) {
    const double px = double(x) * width / 65536.0, py = double(y) * height / 65536.0;
    const bool had = known;
    known = true;
    if (had) fx += px - lx, fy += py - ly;
    lx = px, ly = py;
    dx = int64_t(fx), dy = int64_t(fy);
    fx -= double(dx), fy -= double(dy);
    return dx || dy;
}

void set_focus(bool focused, bool captured) {
    g_focused.store(focused, std::memory_order_relaxed);
    if (captured != g_captured.exchange(captured, std::memory_order_relaxed)) discard_motion();
    if (!focused) {  // nothing stays held while the game isn't looking
        for (int k = 0; k < kKeys; ++k) set_state(g_keys[k], false, Event::key, k);
    }
    if (!focused || !captured)
        for (int b = 0; b < kMouseButtons; ++b) set_state(g_buttons[b], false, Event::button, b);
}

void sample(Sample& out) {
    // previous press counts, per consumer frame
    static uint32_t last_keys[kKeys], last_buttons[kMouseButtons], last_up, last_down;
    for (int k = 0; k < kKeys; ++k) {
        const uint32_t v = g_keys[k].load(std::memory_order_acquire);
        const uint32_t presses = (v >> 1) - (last_keys[k] >> 1);
        out.key[k] = (v & 1) || presses;
        out.key_presses[k] = uint8_t(presses < 255 ? presses : 255);
        last_keys[k] = v;
    }
    for (int b = 0; b < kMouseButtons; ++b) {
        const uint32_t v = g_buttons[b].load(std::memory_order_acquire);
        const uint32_t presses = (v >> 1) - (last_buttons[b] >> 1);
        out.mouse[b] = (v & 1) || presses;
        out.mouse_presses[b] = uint8_t(presses < 255 ? presses : 255);
        last_buttons[b] = v;
    }
    const uint32_t up = g_wheel_up.load(std::memory_order_relaxed), dn = g_wheel_down.load(std::memory_order_relaxed);
    out.wheel_up = int(up - last_up), out.wheel_down = int(dn - last_down);
    last_up = up, last_down = dn;
    out.captured = g_captured.load(std::memory_order_relaxed);
}

uint64_t mouse_reports() { return g_reports.load(std::memory_order_relaxed); }
void read_until(int64_t us, Step& out) {
    std::memset(&out, 0, sizeof out);
    Sample& s = out.keys;
    {
        std::lock_guard lock(g_log.mutex);
        for (; !g_log.events.empty() && g_log.events.front().us <= us; g_log.events.pop_front()) {
            const Event& e = g_log.events.front();
            g_log.take(e);
            switch (e.what) {
            case Event::key: s.key_presses[e.code] = uint8_t(s.key_presses[e.code] + e.down); break;
            case Event::button: s.mouse_presses[e.code] = uint8_t(s.mouse_presses[e.code] + e.down); break;
            case Event::wheel: (e.code > 0 ? s.wheel_up : s.wheel_down) += e.code > 0 ? e.code : -e.code; break;
            case Event::motion: out.dx += e.dx, out.dy += e.dy; break;
            }
        }
        for (int k = 0; k < kKeys; ++k) s.key[k] = g_log.key[k] || s.key_presses[k];
        for (int b = 0; b < kMouseButtons; ++b) s.mouse[b] = g_log.mouse[b] || s.mouse_presses[b];
    }
    s.captured = g_captured.load(std::memory_order_relaxed);
    frame_stats(out.dx || out.dy);
}

bool pending_mouse_motion(int64_t& dx, int64_t& dy) {
    if (!g_captured.load(std::memory_order_relaxed)) return false;
    dx = g_dx.load(std::memory_order_relaxed), dy = g_dy.load(std::memory_order_relaxed);
    return dx || dy;
}

void discard_motion() {
    std::lock_guard lock(g_log.mutex);
    for (Event& e : g_log.events)
        if (e.what == Event::motion) g_dx.fetch_sub(e.dx, std::memory_order_relaxed), g_dy.fetch_sub(e.dy, std::memory_order_relaxed), e.dx = e.dy = 0;
}

bool keyboard_mouse_last() { return g_kbm_last.load(std::memory_order_relaxed); }
void controller_used() {
    g_motion_since_controller.store(0, std::memory_order_relaxed);
    g_kbm_last.store(false, std::memory_order_relaxed);
}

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

void raw_mouse(const RAWMOUSE& m, HANDLE device) {
    if (m.usFlags & MOUSE_MOVE_ABSOLUTE) {  // remote desktops, virtual machines, tablets: positions, not counts
        static std::map<HANDLE, AbsolutePointer> pointers;
        const bool desk = m.usFlags & MOUSE_VIRTUAL_DESKTOP;
        int64_t dx = 0, dy = 0;
        if (pointers[device].move(m.lLastX, m.lLastY, GetSystemMetrics(desk ? SM_CXVIRTUALSCREEN : SM_CXSCREEN),
                                  GetSystemMetrics(desk ? SM_CYVIRTUALSCREEN : SM_CYSCREEN), dx, dy))
            mouse_motion(dx, dy);
    } else if (m.lLastX || m.lLastY) {
        mouse_motion(m.lLastX, m.lLastY);
    }
    const USHORT f = m.usButtonFlags;
    if (!f) return;
    static const USHORT down[] = {0, RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_DOWN,
                                  RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_5_DOWN};
    static const USHORT up[] = {0, RI_MOUSE_LEFT_BUTTON_UP, RI_MOUSE_RIGHT_BUTTON_UP, RI_MOUSE_MIDDLE_BUTTON_UP,
                                RI_MOUSE_BUTTON_4_UP, RI_MOUSE_BUTTON_5_UP};
    for (int b = 1; b < kMouseButtons; ++b) {
        if (f & down[b]) mouse_button_event(b, true);
        if (f & up[b]) mouse_button_event(b, false);
    }
    static WheelSteps wheel;  // (a high-resolution wheel's partial steps add up to notches)
    if (f & RI_MOUSE_WHEEL) mouse_wheel(wheel.add(SHORT(m.usButtonData)));
}

void raw_event(const RAWINPUT& r) {
    if (r.header.dwType == RIM_TYPEMOUSE) {
        raw_mouse(r.data.mouse, r.header.hDevice);
    } else if (r.header.dwType == RIM_TYPEKEYBOARD) {
        const RAWKEYBOARD& k = r.data.keyboard;
        if (const int sc = scancode_of(k.MakeCode, k.Flags)) key_event(sc, !(k.Flags & RI_KEY_BREAK));
    }
}

// Everything queued, in one call for up to a few hundred reports: at 8000 reports a second, taking them one
// message at a time (WM_INPUT, GetRawInputData, DefWindowProc) costs several system calls each. False when the
// buffered read failed.
bool drain_raw_input() {
    alignas(16) static unsigned char buffer[64 * 1024];
    for (;;) {
        UINT size = sizeof buffer;
        const UINT n = GetRawInputBuffer(reinterpret_cast<RAWINPUT*>(buffer), &size, sizeof(RAWINPUTHEADER));
        if (n == UINT(-1)) return false;
        if (n == 0) return true;
        const unsigned char* p = buffer;
        for (UINT i = 0; i < n; ++i) {
            const RAWINPUT& r = *reinterpret_cast<const RAWINPUT*>(p);
            raw_event(r);
            p += (r.header.dwSize + 7) & ~size_t(7);
        }
    }
}

std::atomic<int> g_raw_state{0};  // 0 starting, 1 running, -1 failed
DWORD g_raw_error = 0;

DWORD WINAPI raw_thread(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = DefWindowProcW;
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
    // What GetRawInputBuffer takes stays marked as new in the thread's queue status, and a wait would return for it again and
    // again; GetQueueStatus clears the marks. They are cleared before the queue is read, and the raw input is read last: what
    // comes at any moment is either read here or marked for the wait, never neither (a key's release would be missed until
    // the next report).
    for (;;) {
        MsgWaitForMultipleObjectsEx(0, nullptr, INFINITE, QS_ALLINPUT, 0);
        GetQueueStatus(QS_ALLINPUT);
        // The window's other messages, leaving WM_INPUT to the buffered read.
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, WM_INPUT - 1, PM_REMOVE) ||
               PeekMessageW(&msg, nullptr, WM_INPUT + 1, 0xffff, PM_REMOVE))
            DispatchMessageW(&msg);
        if (!drain_raw_input()) {
            d1::log("input: reading raw input failed (error %lu)", (unsigned long)GetLastError());
            std::_Exit(1);  // (no fallback to cursor input)
        }
    }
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
    d1::log("input: raw input thread (keyboard and mouse, buffered WM_INPUT)");
    return true;
}
#else
bool start_raw_input() { return true; }  // the window's event loop is the producer here
#endif

}  // namespace d1::input
