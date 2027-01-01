// SDL2 window, event loop and controller for builds with the native renderer. The keyboard
// and mouse are native (native_input.h): on Windows a raw-input thread of their own, elsewhere this
// event loop; they reach the game's abstract buttons through the bindings (bind_* in d1-native.cfg,
// kActions below; bound_input) and never become pad input. Raw mouse look goes straight into the
// game's aim (hooks.cpp). Clicking in the window captures the mouse; F2 or losing focus releases it.
// F11 or Alt+Enter goes between a window and fullscreen (borderless or exclusive). Controllers use SDL's game-controller mapping.
#include <SDL.h>
#include <SDL_syswm.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

#include "display_color.h"
#include "frontend.h"
#include "native_input.h"
#include "native_voice.h"
#include "os.h"
#include "settings.h"
#include "settings_menu.h"
#include "stats_overlay.h"
#include "pc_frontend.h"
#ifndef D1_DX12
#include "../gfx/backend/camera_latch.h"
#include "../gfx/backend/low_latency.h"
#else
#include "../gfx/dx12/pacing.h"
#endif
#include "../gfx/backend/window_wish.h"
#include "../gfx/backend/display_notice.h"
#include "notice_card.h"
#ifndef D1_DX12
#include "../gfx/render_api.h"
#endif

#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#endif

namespace d1 {
void log(const char* fmt, ...);
void hooks_request_launch();
void hooks_request_join();
void native_invitation_answer(bool accept);
const char* game_state();
}

namespace d1::frontend {
void apply_wanted_mode();  // [window thread]
void toggle_fullscreen();
}  // namespace d1::frontend

namespace d1::render {

namespace {
SDL_Window* g_window = nullptr;
std::atomic<uint32_t> g_w{0}, g_h{0};
std::mutex g_title_m;
std::string g_status;
bool g_status_dirty = false;
SDL_GameController* g_pad = nullptr;
std::mutex g_pad_mutex;
d1::controller::State g_state{};
bool g_state_valid = false;
// The touch pad's fingers: each touch gets a new id while it stays down.
struct TouchFinger { bool down = false; uint8_t id = 0; };
TouchFinger g_fingers[2];
uint8_t g_next_finger_id = 0;
// Rumble and light asked by the game thread, applied by the window loop.
struct Feedback { float large = 0, small = 0, r = 0, g = 0, b = 0; };
Feedback g_feedback, g_feedback_applied{-1, -1, -1, -1, -1};
uint32_t g_rumble_ms = 0;
// Mouse: motion is accumulated by the event loop (1 ms cadence) and drained by the game's
// aim hook, so a count reaches the game at most ~1 ms after SDL sees it.
std::atomic<bool> g_captured{false};
std::atomic<bool> g_pointer_mode{false};  // the menu pointer (P0022, below)

std::atomic<bool> g_menu_open{false};     // the settings panel

bool g_focused = false;
// SDL's mouse buttons to the bindings' Mouse1-5 (left, right, middle, back, forward)
int mouse_button_of(int sdl) {
    switch (sdl) {
    case SDL_BUTTON_LEFT: return 1;
    case SDL_BUTTON_RIGHT: return 2;
    case SDL_BUTTON_MIDDLE: return 3;
    case SDL_BUTTON_X1: return 4;
    case SDL_BUTTON_X2: return 5;
    }
    return 0;
}
void set_capture(bool on) {
    if (on == g_captured.load()) return;
#ifdef _WIN32
    // The raw-input thread reads the mouse; the cursor is only hidden and held at the window's centre
    // (SDL's relative mode would register raw input for its own window in place of that thread).
    SDL_ShowCursor(on ? SDL_DISABLE : SDL_ENABLE);
    SDL_SetWindowGrab(g_window, on ? SDL_TRUE : SDL_FALSE);
    if (on) {
        int w = 0, h = 0;
        SDL_GetWindowSize(g_window, &w, &h);
        const SDL_Rect centre{w / 2, h / 2, 1, 1};
        SDL_SetWindowMouseRect(g_window, &centre);
    } else {
        SDL_SetWindowMouseRect(g_window, nullptr);
    }
#else
    SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);  // X server raw motion
#endif
    g_captured = on;
    if (!on) g_pointer_mode = false;  // (released: the next capture starts in mouse look)
    d1::input::set_focus(g_focused, on);
    d1::log("input: mouse %s", on ? "captured (F2 releases)" : "released");
}

// The menu pointer (P0022): while the game's menu cursor update keeps asking (menu_pointer), the mouse is
// released from look capture inside the window: the OS pointer moves freely (still hidden, the game draws its
// own cursor) and its position drives the game's cursor. Look capture returns when the menu closes.
std::atomic<uint32_t> g_pointer_asked{0};  // SDL_GetTicks of the game's last call (0: never)
std::atomic<float> g_pointer_x{0.5f}, g_pointer_y{0.5f}, g_cursor_x{0.5f}, g_cursor_y{0.5f};
std::atomic<uint32_t> g_pointer_moves{0};
std::atomic<uint32_t> g_pointer_interval{0};  // ms between the game's last two calls (one per frame)
// The menu is gone once the game stops asking for 250 ms, or three of its frames when frames are slower.
uint32_t pointer_hold_ms() { return std::max<uint32_t>(250, 3 * g_pointer_interval.load(std::memory_order_relaxed)); }

void set_pointer_mode(bool on) {
    int w = 0, h = 0;
    SDL_GetWindowSize(g_window, &w, &h);
#ifdef _WIN32
    if (on) {
        SDL_SetWindowMouseRect(g_window, nullptr);  // free inside the window (the grab stays)
    } else {
        const SDL_Rect centre{w / 2, h / 2, 1, 1};
        SDL_SetWindowMouseRect(g_window, &centre);
    }
#else
    SDL_SetRelativeMouseMode(on ? SDL_FALSE : SDL_TRUE);
    if (on) SDL_SetWindowGrab(g_window, SDL_TRUE), SDL_ShowCursor(SDL_DISABLE);
#endif
    if (on) {  // start where the game's cursor is
        const int x = int(g_cursor_x.load() * float(w)), y = int(g_cursor_y.load() * float(h));
        SDL_WarpMouseInWindow(g_window, x, y);
        g_pointer_x = float(x) / float(w > 0 ? w : 1), g_pointer_y = float(y) / float(h > 0 ? h : 1);
    }
    d1::input::discard_motion();  // motion while the menu was up never turns the view
    g_pointer_mode = on;
    d1::log("input: %s", on ? "menu pointer (the mouse moves the menu cursor)" : "menu pointer off (mouse look)");
}

// Once per event-loop pass: enter or leave pointer mode, and follow the OS pointer.
void update_pointer() {
    const uint32_t asked = g_pointer_asked.load(std::memory_order_relaxed);
    // (signed: the game thread may have asked after this thread read the clock)
    const bool want = g_captured && asked && int32_t(SDL_GetTicks() - asked) < int32_t(pointer_hold_ms());
    if (want != g_pointer_mode.load()) set_pointer_mode(want);
    if (!g_pointer_mode) return;
    int mx = 0, my = 0, w = 0, h = 0;
    SDL_GetMouseState(&mx, &my);
    SDL_GetWindowSize(g_window, &w, &h);
    if (w <= 0 || h <= 0) return;
    const float x = std::clamp(float(mx) / float(w), 0.0f, 1.0f), y = std::clamp(float(my) / float(h), 0.0f, 1.0f);
    if (x != g_pointer_x.load() || y != g_pointer_y.load()) {
        g_pointer_x = x, g_pointer_y = y;
        g_pointer_moves.fetch_add(1, std::memory_order_release);
    }
}

float axis(int v) {  // SDL -32768..32767 -> -1..1
    return std::max(float(v) / 32767.0f, -1.0f);
}

void update_drawable_size() {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(g_window, &w, &h);
    if (SDL_GetWindowFlags(g_window) & SDL_WINDOW_MINIMIZED) w = h = 0;
    g_w = uint32_t(std::max(w, 0)), g_h = uint32_t(std::max(h, 0));
}

// ---- key bindings (PC defaults as in Destiny 2; bind_<action> lines in d1-native.cfg)
// Each action drives the game's abstract buttons (input_abstraction_update numbers them 0-20, the
// pad's buttons in the order 0 L2, 1 R2, 2-5 d-pad up/down/left/right, 6 Options, 7 touch pad, 8 L3,
// 9 R3, 10 Cross, 11 Circle, 12 Square, 13 Triangle, 14 L1, 15 R1, 16 touch pad): held, or a short
// press where the game gives one button two meanings (reload is Square pressed briefly, interact Square
// held), a move axis, or a weapon asked for directly, by index or as a step (weapon_1..3, next_weapon, prev_weapon:
// the enhanced control_program_run, P0082), or voice chat's key (P0098).
enum class Kind { hold, tap, move, weapon, weapon_step, talk };
enum Axis { kForward, kLeftward };
constexpr uint32_t slot(int k) { return 1u << k; }
constexpr uint32_t kSlotL2 = slot(0), kSlotR2 = slot(1), kSlotUp = slot(2), kSlotDown = slot(3), kSlotLeft = slot(4),
                   kSlotRight = slot(5), kSlotOptions = slot(6), kSlotTouchPad = slot(7) | slot(16), kSlotL3 = slot(8),
                   kSlotR3 = slot(9), kSlotCross = slot(10), kSlotCircle = slot(11), kSlotSquare = slot(12),
                   kSlotTriangle = slot(13), kSlotL1 = slot(14), kSlotR1 = slot(15);
struct Action {
    const char* name;
    const char* defaults;
    Kind kind;
    uint32_t slots;  // hold / tap: abstract buttons; move: axis (kForward / kLeftward); weapon: index
    int sign;
};
constexpr Action kActions[] = {
    {"move_forward", "W", Kind::move, kForward, +1},
    {"move_back", "S", Kind::move, kForward, -1},
    {"move_left", "A", Kind::move, kLeftward, +1},
    {"move_right", "D", Kind::move, kLeftward, -1},
    {"jump", "Space", Kind::hold, kSlotCross, 0},
    {"crouch", "Left Ctrl", Kind::hold, kSlotCircle, 0},
    {"sprint", "Left Shift", Kind::hold, kSlotL3, 0},
    {"fire", "Mouse1", Kind::hold, kSlotR2, 0},
    {"aim", "Mouse2", Kind::hold, kSlotL2, 0},
    {"reload", "R", Kind::tap, kSlotSquare, 0},
    {"interact", "E", Kind::hold, kSlotSquare, 0},
    {"melee", "C", Kind::hold, kSlotR1, 0},
    {"grenade", "Q", Kind::hold, kSlotL1, 0},
    {"super", "F", Kind::hold, kSlotL1 | kSlotR1, 0},
    {"weapon_1", "1", Kind::weapon, 0, 0},
    {"weapon_2", "2", Kind::weapon, 1, 0},
    {"weapon_3", "3", Kind::weapon, 2, 0},
    {"swap_weapon", "`", Kind::hold, kSlotTriangle, 0},  // (held, it is what prompts ask for: the Ghost's "Go to orbit")
    {"next_weapon", "WheelUp", Kind::weapon_step, 0, +1},
    {"prev_weapon", "WheelDown", Kind::weapon_step, 0, -1},
    {"push_to_talk", "V", Kind::talk, 0, 0},
    {"ghost", "Tab", Kind::hold, kSlotTouchPad, 0},
    {"director", "M", Kind::tap, kSlotTouchPad, 0},
    {"character", "I", Kind::tap, kSlotOptions, 0},
    {"menu", "Escape", Kind::hold, kSlotOptions, 0},
    {"back", "Backspace", Kind::hold, kSlotCircle, 0},
    {"confirm", "Return", Kind::hold, kSlotCross, 0},
    {"emote_up", "Up", Kind::hold, kSlotUp, 0},
    {"emote_down", "Down", Kind::hold, kSlotDown, 0},
    {"emote_left", "Left", Kind::hold, kSlotLeft, 0},
    {"emote_right", "Right", Kind::hold, kSlotRight, 0},
    {"pad_cross", "", Kind::hold, kSlotCross, 0},
    {"pad_circle", "", Kind::hold, kSlotCircle, 0},
    {"pad_square", "", Kind::hold, kSlotSquare, 0},
    {"pad_triangle", "", Kind::hold, kSlotTriangle, 0},
    {"pad_l1", "", Kind::hold, kSlotL1, 0},
    {"pad_r1", "", Kind::hold, kSlotR1, 0},
    {"pad_l2", "", Kind::hold, kSlotL2, 0},
    {"pad_r2", "", Kind::hold, kSlotR2, 0},
    {"pad_l3", "", Kind::hold, kSlotL3, 0},
    {"pad_r3", "", Kind::hold, kSlotR3, 0},
    {"pad_options", "", Kind::hold, kSlotOptions, 0},
    {"pad_touchpad", "", Kind::hold, kSlotTouchPad, 0},
    {"pad_up", "", Kind::hold, kSlotUp, 0},
    {"pad_down", "", Kind::hold, kSlotDown, 0},
    {"pad_left", "", Kind::hold, kSlotLeft, 0},
    {"pad_right", "", Kind::hold, kSlotRight, 0},
};
constexpr int kActionCount = int(sizeof kActions / sizeof kActions[0]);

// An input: a keyboard scancode, a mouse button (1-5) or a wheel direction.
struct Input {
    enum { key, mouse, wheel_up, wheel_down } type;
    int code;
};
std::vector<Input> g_binds[kActionCount];
float g_right = 0.0f, g_up = 0.0f;  // direction_keys, of this input frame
WeaponRequest g_weapon;  // this input frame's (written and read by the game stage)

bool parse_input(std::string name, Input& out) {
    name.erase(0, name.find_first_not_of(" \t"));
    name.erase(name.find_last_not_of(" \t") + 1);
    if (name.empty()) return false;
    std::string lower;
    for (char c : name) lower += char(std::tolower(static_cast<unsigned char>(c)));
    if (lower == "wheelup") return out = {Input::wheel_up, 0}, true;
    if (lower == "wheeldown") return out = {Input::wheel_down, 0}, true;
    if (lower.size() == 6 && lower.rfind("mouse", 0) == 0 && lower[5] >= '1' && lower[5] <= '5')
        return out = {Input::mouse, lower[5] - '0'}, true;
    const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
    if (sc == SDL_SCANCODE_UNKNOWN) return false;
    return out = {Input::key, int(sc)}, true;
}

std::once_flag g_binds_once;
void load_binds_once() {
    const auto& user = d1::settings().binds;
    for (int a = 0; a < kActionCount; ++a) {
        std::string spec = kActions[a].defaults;
        for (const auto& [name, keys] : user)
            if (name == kActions[a].name) spec = keys;
        std::string lower;
        for (char c : spec) lower += char(std::tolower(static_cast<unsigned char>(c)));
        if (lower == "none") continue;
        size_t pos = 0;
        while (pos <= spec.size()) {
            size_t comma = spec.find(',', pos);
            if (comma == std::string::npos) comma = spec.size();
            const std::string one = spec.substr(pos, comma - pos);
            Input in;
            if (parse_input(one, in)) g_binds[a].push_back(in);
            else if (one.find_first_not_of(" \t") != std::string::npos)
                d1::log("input: bind_%s: unknown key '%s'", kActions[a].name, one.c_str());
            pos = comma + 1;
        }
    }
    for (const auto& [name, keys] : user) {
        bool known = false;
        for (const auto& a : kActions) known |= name == a.name;
        if (!known) d1::log("input: unknown action bind_%s", name.c_str());
    }
}


std::string input_name(const Input& in) {
    switch (in.type) {
    case Input::mouse: {
        static const char* names[] = {"", "LMB", "RMB", "MMB", "Mouse 4", "Mouse 5"};
        return names[in.code];
    }
    case Input::wheel_up:
        return "Wheel Up";
    case Input::wheel_down:
        return "Wheel Down";
    case Input::key:
        break;
    }
    std::string n = SDL_GetScancodeName(SDL_Scancode(in.code));
    for (const char* side : {"Left ", "Right "})
        if (n.rfind(side, 0) == 0 && n.size() > std::strlen(side) + 1) n = n.substr(std::strlen(side));
    if (n == "Escape") n = "Esc";
    if (n == "Return") n = "Enter";
    if (n == "Backspace") n = "Bksp";
    if (n == "`") n = "~";  // (the key's other sign: one can read it)
    return n;
}

// The action a DualShock 4 glyph stands for in prompts (what the player presses on PC).
const char* glyph_action(uint32_t glyph) {
    switch (glyph) {
    case 0xE000: return "jump";         // Cross
    case 0xE001: return "crouch";       // Circle
    case 0xE002: return "interact";     // Square (prompts are mostly "hold to interact")
    case 0xE003: return "swap_weapon";  // Triangle
    case 0xE005: return "director";     // touch pad
    case 0xE006: return "fire";         // R2
    case 0xE007: return "aim";          // L2
    case 0xE008: return "grenade";      // L1
    case 0xE009: return "melee";        // R1
    case 0xE010: return "mouse_look";   // R3 / right stick (the glyph is the stick)
    case 0xE012: return "movement";     // L3 / left stick ("use the left stick to move ...")
    case 0xE013: return "emote_up";     // D-pad
    case 0xE014: return "emote_right";
    case 0xE015: return "emote_down";
    case 0xE016: return "emote_left";
    case 0xE017: return "character";    // Options
    }
    return nullptr;
}

// The controller only: the keyboard and mouse never become controller input (bound_input).
void poll_input() {
    using namespace d1::controller;
    State st{};
    if (g_pad) {
        struct { SDL_GameControllerButton b; uint32_t bit; } btns[] = {
            {SDL_CONTROLLER_BUTTON_A, kSouth},                {SDL_CONTROLLER_BUTTON_B, kEast},
            {SDL_CONTROLLER_BUTTON_X, kWest},                 {SDL_CONTROLLER_BUTTON_Y, kNorth},
            {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kLeftShoulder}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kRightShoulder},
            {SDL_CONTROLLER_BUTTON_LEFTSTICK, kLeftStick},    {SDL_CONTROLLER_BUTTON_RIGHTSTICK, kRightStick},
            {SDL_CONTROLLER_BUTTON_START, kStart},            {SDL_CONTROLLER_BUTTON_BACK, kBack},
            {SDL_CONTROLLER_BUTTON_TOUCHPAD, kTouchpad},      {SDL_CONTROLLER_BUTTON_DPAD_UP, kDpadUp},
            {SDL_CONTROLLER_BUTTON_DPAD_DOWN, kDpadDown},     {SDL_CONTROLLER_BUTTON_DPAD_LEFT, kDpadLeft},
            {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kDpadRight},
        };
        for (auto& [b, bit] : btns)
            if (SDL_GameControllerGetButton(g_pad, b)) st.buttons |= bit;
        st.left_x = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX));
        st.left_y = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY));
        st.right_x = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTX));
        st.right_y = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTY));
        st.left_trigger = std::max(0.0f, axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT)));
        st.right_trigger = std::max(0.0f, axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT)));
        if (SDL_GameControllerIsSensorEnabled(g_pad, SDL_SENSOR_GYRO))
            SDL_GameControllerGetSensorData(g_pad, SDL_SENSOR_GYRO, st.gyro, 3);
        const int fingers = SDL_GameControllerGetNumTouchpads(g_pad) > 0 ? SDL_GameControllerGetNumTouchpadFingers(g_pad, 0) : 0;
        for (int f = 0; f < 2; ++f) {
            Uint8 down = 0;
            float x = 0, y = 0, pressure = 0;
            if (f < fingers) SDL_GameControllerGetTouchpadFinger(g_pad, 0, f, &down, &x, &y, &pressure);
            TouchFinger& tf = g_fingers[f];
            if (down && !tf.down) tf.id = g_next_finger_id++ & 0x7f;
            tf.down = down;
            if (down) st.finger[st.fingers++] = {tf.id, x, y};
        }
    }
    Feedback want;
    {
        std::lock_guard lk(g_pad_mutex);
        g_state = st;
        g_state_valid = g_pad != nullptr;
        want = g_feedback;
    }
    if (!g_pad) return;
    // Rumble lasts a second past each refresh (renewed every half second), so a game that stops asking
    // doesn't leave it on.
    const uint32_t now = SDL_GetTicks();
    if (want.large != g_feedback_applied.large || want.small != g_feedback_applied.small || now - g_rumble_ms > 500) {
        SDL_GameControllerRumble(g_pad, Uint16(want.large * 0xffff), Uint16(want.small * 0xffff), 1000);
        g_rumble_ms = now;
    }
    if (want.r != g_feedback_applied.r || want.g != g_feedback_applied.g || want.b != g_feedback_applied.b)
        SDL_GameControllerSetLED(g_pad, Uint8(std::lround(want.r * 255)), Uint8(std::lround(want.g * 255)),
                                 Uint8(std::lround(want.b * 255)));
    g_feedback_applied = want;
}

// D1_KEY_TEST=<state>:<key>@<seconds>[+<hold>],... (test runs): presses keys by name from when the game
// enters the state, through the same native input as a real keyboard.
void scripted_keys() {
    static const char* env = getenv("D1_KEY_TEST");
    if (!env) return;
    struct Press { int sc; double at, hold; bool down; };
    static std::vector<Press> presses;
    static std::string state;
    static bool parsed = false;
    static uint32_t since = 0;
    if (!parsed) {
        parsed = true;
        std::string spec = env;
        const size_t colon = spec.rfind(':', spec.find('@'));  // (state names have colons: activity:in_world)
        state = spec.substr(0, colon);
        std::string rest = spec.substr(colon + 1);
        size_t pos = 0;
        while (pos < rest.size()) {
            size_t comma = rest.find(',', pos);
            const std::string item = rest.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            const size_t at = item.find('@');
            if (at != std::string::npos) {
                const SDL_Scancode sc = SDL_GetScancodeFromName(item.substr(0, at).c_str());
                const size_t plus = item.find('+', at);
                presses.push_back({int(sc), atof(item.c_str() + at + 1), plus == std::string::npos ? 0.5 : atof(item.c_str() + plus + 1), false});
            }
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
    if (!since) {
        if (const char* gs = d1::game_state(); gs && state == gs) since = SDL_GetTicks(), d1::input::set_focus(true, true);
        return;
    }
    const double t = (SDL_GetTicks() - since) / 1000.0;
    for (Press& p : presses) {
        const bool want = t >= p.at && t < p.at + p.hold;
        if (want != p.down) {
            p.down = want;
            d1::input::key_event(p.sc, want);
            d1::log("input: test key %s %s", SDL_GetScancodeName(SDL_Scancode(p.sc)), want ? "down" : "up");
        }
    }
}

void open_first_controller() {
    if (g_pad) return;
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i) && (g_pad = SDL_GameControllerOpen(i))) {
            d1::log("input: controller \"%s\"", SDL_GameControllerName(g_pad));
            if (SDL_GameControllerHasSensor(g_pad, SDL_SENSOR_GYRO))
                SDL_GameControllerSetSensorEnabled(g_pad, SDL_SENSOR_GYRO, SDL_TRUE);
            for (auto& f : g_fingers) f.down = false;
            g_feedback_applied = {-1, -1, -1, -1, -1};
            return;
        }
}
}  // namespace

// What the bindings make of the keys as they are (`in`), for one of the readers: the frame's (menus, prompts, push to talk) or the
// player's controls', once for every step of the world (P0240). Each has its own view of what was pressed.
namespace {
struct Bindings {
    d1::input::HeldButton held[kActionCount];
    bool toggled[kActionCount] = {};
};
void bind(const d1::input::Sample& in, Bindings& b, bool steps, bool begins, BoundInput& out) {
    out = {};
    const bool alt = in.key[SDL_SCANCODE_LALT] || in.key[SDL_SCANCODE_RALT];  // Alt+Enter is the fullscreen toggle
    const bool pointer = g_pointer_mode.load(std::memory_order_relaxed);
    if (pointer) {
        if (in.mouse[1]) out.slots |= kSlotCross, out.any = true;
        if (in.mouse[2]) out.slots |= kSlotCircle, out.any = true;
    }
    const auto down = [&](const Input& i) {
        switch (i.type) {
        case Input::key: return in.key[i.code] && !(alt && i.code == SDL_SCANCODE_RETURN);
        case Input::mouse: return in.mouse[i.code] && !pointer;  // (menu pointer: left selects, right goes back)
        case Input::wheel_up: return in.wheel_up > 0;
        case Input::wheel_down: return in.wheel_down > 0;
        }
        return false;
    };
    const auto pressed_times = [&](const Input& i) {
        switch (i.type) {
        case Input::key: return down(i) ? int(in.key_presses[i.code]) : 0;
        case Input::mouse: return down(i) ? int(in.mouse_presses[i.code]) : 0;
        case Input::wheel_up: return in.wheel_up;
        case Input::wheel_down: return in.wheel_down;
        }
        return 0;
    };
    if (steps) g_weapon = {};  // (a request nothing took, in a menu, is dropped)
    const bool aim_toggle = __atomic_load_n(&d1::settings().aim_toggle, __ATOMIC_RELAXED);
    for (int a = 0; a < kActionCount; ++a) {
        bool on = false;
        int presses = 0;
        for (const Input& i : g_binds[a]) on |= down(i), presses += pressed_times(i);
        const bool pressed = presses > 0;
        out.any |= on;
        const Action& act = kActions[a];
        switch (act.kind) {
        case Kind::hold:
            if (aim_toggle && std::strcmp(act.name, "aim") == 0) {
                // toggle aim: a press starts aiming, the next press stops (as does losing the mouse capture)
                if (presses & 1) b.toggled[a] = !b.toggled[a];
                if (!in.captured) b.toggled[a] = false;
                if (b.toggled[a]) out.slots |= act.slots, out.any = true;
            } else if (b.held[a].step(on, presses, begins)) {
                out.slots |= act.slots, out.any = true;
            }
            break;
        case Kind::tap:  // the game reads a short press of this button (reload is Square pressed briefly)
            // It acts when the button is let go, so a press of the key is a press of one frame: nothing waits for the key
            // to come up (holding the button has a key of its own).
            if (b.held[a].step(false, presses, begins)) out.slots |= act.slots, out.any = true;
            break;
        case Kind::move:
            if (on) (act.slots == kForward ? out.forward : out.left) += float(act.sign);
            break;
        case Kind::weapon:
            if (pressed && steps) g_weapon.index = int(act.slots);
            break;
        case Kind::weapon_step:
            if (steps) g_weapon.step += act.sign * presses;
            break;
        case Kind::talk:
            if (!steps) d1::voice_talk_key(on);
            break;
        }
    }
}
}  // namespace

void bound_input(BoundInput& out) {
    std::call_once(g_binds_once, load_binds_once);
    static d1::input::Sample in;
    static Bindings bindings;
    d1::input::sample(in);
    bind(in, bindings, false, true, out);
    const auto arrow = [&](uint32_t slot) { return out.slots & slot ? 1.0f : 0.0f; };
    g_right = std::clamp(arrow(kSlotRight) - arrow(kSlotLeft) - out.left, -1.0f, 1.0f);
    g_up = std::clamp(arrow(kSlotUp) - arrow(kSlotDown) + out.forward, -1.0f, 1.0f);
}

void step_input(int64_t until, bool begins, BoundInput& out, int32_t& dx, int32_t& dy) {
    std::call_once(g_binds_once, load_binds_once);
    static d1::input::Step step;
    static Bindings bindings;
    d1::input::read_until(until, step);
    bind(step.keys, bindings, true, begins, out);
    const bool look = g_window && step.keys.captured && !g_pointer_mode.load();  // (a menu's pointer doesn't turn the view)
    dx = look ? int32_t(step.dx) : 0, dy = look ? int32_t(step.dy) : 0;
}

bool direction_keys(float& right, float& up) {
    right = g_right, up = g_up;
    return right != 0.0f || up != 0.0f;
}

bool window_active() {
    return g_window != nullptr;
}

WeaponRequest weapon_keys() { return g_weapon; }

bool keyboard_prompts() {
    const std::string& mode = d1::settings().prompts;
    if (mode == "controller") return false;
    if (mode == "keyboard") return true;
    return d1::input::keyboard_mouse_last();
}

int prompt_label(uint32_t glyph, char16_t* out, int max) {
    const char* action = glyph_action(glyph);
    if (!action) return 0;
    std::call_once(g_binds_once, load_binds_once);
    auto put = [&](const std::string& text) {
        int n = 0;
        for (char c : text)
            if (n < max - 1) out[n++] = char16_t(static_cast<unsigned char>(c));
        out[n] = 0;
        return n;
    };
    if (!std::strcmp(action, "mouse_look")) return put("Mouse");
    if (!std::strcmp(action, "movement")) {  // the four move keys, e.g. "WASD"
        std::string keys;
        for (const char* m : {"move_forward", "move_left", "move_back", "move_right"})
            for (int a = 0; a < kActionCount; ++a)
                if (!std::strcmp(kActions[a].name, m) && !g_binds[a].empty()) keys += input_name(g_binds[a][0]);
        return keys.size() == 4 ? put(keys) : put("Move keys");
    }
    for (int a = 0; a < kActionCount; ++a) {
        if (std::strcmp(kActions[a].name, action) != 0 || g_binds[a].empty()) continue;
        return put(input_name(g_binds[a][0]));
    }
    return 0;
}

bool menu_pointer(float cursor_x, float cursor_y, float& x, float& y) {
    g_cursor_x = cursor_x, g_cursor_y = cursor_y;
    const uint32_t now = SDL_GetTicks() | 1, before = g_pointer_asked.load(std::memory_order_relaxed);
    if (before) g_pointer_interval.store(std::min<uint32_t>(now - before, 1000), std::memory_order_relaxed);
    g_pointer_asked.store(now, std::memory_order_relaxed);
    static uint32_t seen = 0;
    if (!g_pointer_mode.load()) return false;
    const uint32_t m = g_pointer_moves.load(std::memory_order_acquire);
    if (m == seen) return false;
    seen = m;
    x = g_pointer_x.load(), y = g_pointer_y.load();
    return true;
}

bool pending_mouse_motion(int32_t& dx, int32_t& dy) {
    int64_t x = 0, y = 0;
    if (!g_window || g_pointer_mode.load() || !d1::input::pending_mouse_motion(x, y)) return false;
    dx = int32_t(x), dy = int32_t(y);
    return true;
}

bool read_controller(d1::controller::State& out) {
    if (!g_window) return false;
    std::lock_guard lk(g_pad_mutex);
    if (!g_state_valid) return false;
    out = g_menu_open ? d1::controller::State{} : g_state;  // (the settings panel has it)
    return true;
}

void controller_feedback(float large, float small, float r, float g, float b) {
    std::lock_guard lk(g_pad_mutex);
    g_feedback = {large, small, r, g, b};
}

namespace {
// ---- the settings panel (F1, settings_menu.h): while it is open the keyboard, the mouse and the controller are its own
std::unique_ptr<d1::SettingsMenu> g_menu;  // [window thread] open: not null
bool g_menu_gives_back = false;            // the mouse was the game's
uint32_t g_menu_saved = 0;                 // SDL_GetTicks of the last change not yet in the file (0: none)

void menu_picture() {
    uint32_t w = g_w, h = g_h;
    if (g_menu && w && h) d1::ng::notices().sheet(g_menu->picture(std::clamp(d1::ng::notice_scale(w, h), 0.5, 4.0)));
}
void close_menu() {
    if (!g_menu) return;
    g_menu.reset();
    g_menu_open = false;
    d1::ng::notices().sheet(nullptr);
    d1::save_settings(), g_menu_saved = 0;
    if (g_menu_gives_back && g_focused) set_capture(true);
    else d1::input::set_focus(g_focused, g_captured);
}
void open_menu() {
    SDL_DisplayMode desktop{};
    std::string size;
    if (SDL_GetDesktopDisplayMode(std::max(0, SDL_GetWindowDisplayIndex(g_window)), &desktop) == 0) size = std::to_string(desktop.w) + "x" + std::to_string(desktop.h);
    // (F3 and F11 change these too)
    const auto running = [](const std::string& key) -> std::string {
        if (key == "overlay") return d1::stats_overlay::shown() ? "true" : "false";
        if (key == "fullscreen") return d1::frontend::mode() == d1::frontend::Mode::kWindow ? "window" : d1::frontend::mode() == d1::frontend::Mode::kBorderless ? "borderless" : "exclusive";
        return d1::running_setting_text(key);
    };
    const auto saved = [&](const std::string& key) { return key == "overlay" || key == "fullscreen" ? running(key) : d1::setting_text(key); };
#ifndef D1_DX12
    const d1::nb::LowLatencyFound modes = d1::nb::low_latency().has();
#else
    const d1::nb::LowLatencyFound modes = d1::dx12::low_latency_found();
#endif
    g_menu = std::make_unique<d1::SettingsMenu>(d1::settings_menu(d1::frontend::refresh_rates(), size, saved, running, modes));
    g_menu_gives_back = g_captured;
    set_capture(false);
    d1::input::set_focus(false, false);  // (every key goes up for the game)
    g_menu_open = true;
    menu_picture();
}
void menu_changed(const std::string& key, const std::string& value) {
    d1::change_setting(key, value);
    g_menu_saved = SDL_GetTicks() | 1;
    if (key == "fullscreen" || key == "refresh_rate") {
        const std::string mode = key == "fullscreen" ? value : d1::setting_text("fullscreen");
        const int rate = std::atoi(d1::setting_text("refresh_rate").c_str());
        if (key == "fullscreen" || mode == "exclusive")
            d1::frontend::set_mode(mode == "exclusive" ? d1::frontend::Mode::kExclusive : mode == "borderless" ? d1::frontend::Mode::kBorderless : d1::frontend::Mode::kWindow, rate);
    }
    if (key == "vsync")
        d1::nb::window_wish().mode = value == "on" ? d1::nb::PresentMode::Fifo : value == "off" ? d1::nb::PresentMode::Mailbox : d1::nb::PresentMode::Immediate;
    if (key == "hdr") d1::nb::window_wish().hdr10 = value != "off";
#ifndef D1_DX12
    if (key == "low_latency") d1::nb::low_latency().wish(d1::nb::low_latency_wish(value));
#else
    if (key == "low_latency") d1::dx12::low_latency_wish(d1::nb::low_latency_wish(value));
#endif
    if (key == "overlay") d1::stats_overlay::show(value == "true");
}
// An event while the panel is open. True: it was the panel's.
bool menu_event(const SDL_Event& e) {
    const auto change = [](int by, bool fine) {
        if (!g_menu->change(by, fine)) return;
        const d1::MenuItem& m = g_menu->items[size_t(g_menu->chosen)];
        menu_changed(m.key, m.value);
    };
    const auto pointer = [](int x, int y) {
        int w = 1, h = 1;
        SDL_GetWindowSize(g_window, &w, &h);
        return g_menu->hit(int(int64_t(x) * g_w / std::max(1, w)), int(int64_t(y) * g_h / std::max(1, h)), g_w, g_h);
    };
    const bool fine = SDL_GetModState() & KMOD_SHIFT;
    switch (e.type) {
    case SDL_KEYDOWN:
        switch (e.key.keysym.sym) {
        case SDLK_F1:
            if (!e.key.repeat) close_menu();
            return true;
        case SDLK_ESCAPE: return true;  // (closes when it is let go: the game would take the rest of the press)
        case SDLK_UP: case SDLK_w: g_menu->move(-1); break;
        case SDLK_DOWN: case SDLK_s: g_menu->move(1); break;
        case SDLK_LEFT: case SDLK_a: change(-1, fine); break;
        case SDLK_RIGHT: case SDLK_d: change(1, fine); break;
        case SDLK_F3: case SDLK_F11: close_menu(); return false;  // (their own keys)
        default: return !(e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) || (close_menu(), false);
        }
        break;
    case SDL_KEYUP:
        if (e.key.keysym.sym == SDLK_ESCAPE) close_menu();
        return true;
    case SDL_CONTROLLERBUTTONUP:
        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) close_menu();
        return true;
    case SDL_TEXTINPUT: case SDL_MOUSEBUTTONUP: return true;
    case SDL_MOUSEMOTION: {
        const auto at = pointer(e.motion.x, e.motion.y);
        if (at.row < 0 || at.row == g_menu->chosen) return true;
        g_menu->chosen = at.row;
        break;
    }
    case SDL_MOUSEBUTTONDOWN: {
        const auto at = pointer(e.button.x, e.button.y);
        if (at.row < 0) return true;
        g_menu->chosen = at.row;
        if (at.side && (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT)) change(at.side, fine);
        break;
    }
    case SDL_MOUSEWHEEL:
        if (e.wheel.y) change(e.wheel.y > 0 ? 1 : -1, fine);
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        switch (e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: g_menu->move(-1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: g_menu->move(1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: change(-1, false); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: change(1, false); break;
        default: return true;
        }
        break;
    default: return false;
    }
    menu_picture();
    return true;
}
}  // namespace

void run_window_loop() {
    if (!g_window) return;
    d1::stats_overlay::start();
    for (;;) {
        update_pointer();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (g_menu && menu_event(e)) continue;
            switch (e.type) {
            case SDL_QUIT:
                d1::save_settings();
                return;
            case SDL_WINDOWEVENT:
                if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_MINIMIZED ||
                    e.window.event == SDL_WINDOWEVENT_RESTORED || e.window.event == SDL_WINDOWEVENT_MAXIMIZED)
                    update_drawable_size(), menu_picture();
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    g_focused = false;
                    set_capture(false);
                    d1::input::set_focus(false, false);
                }
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                    g_focused = true;
                    d1::reload_mouse_settings();
                    if (!g_menu) d1::input::set_focus(true, g_captured);
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                d1::input::controller_used();
                break;
            case SDL_CONTROLLERAXISMOTION:
                if (std::abs(int(e.caxis.value)) > 16000) d1::input::controller_used();
                break;
#ifndef _WIN32  // (on Windows the raw-input thread produces the keyboard and mouse)
            case SDL_MOUSEMOTION:
                d1::input::mouse_motion(e.motion.xrel, e.motion.yrel);
                break;
            case SDL_MOUSEBUTTONUP:
                d1::input::mouse_button_event(mouse_button_of(e.button.button), false);
                break;
            case SDL_MOUSEWHEEL:
                d1::input::mouse_wheel(e.wheel.y);
                break;
            case SDL_KEYUP:
                d1::input::key_event(int(e.key.keysym.scancode), false);
                break;
#endif
            case SDL_MOUSEBUTTONDOWN:
                if (!g_captured && e.button.button == SDL_BUTTON_LEFT) {
                    set_capture(true);  // the click that captures the mouse is not a game press
                    break;
                }
#ifndef _WIN32
                d1::input::mouse_button_event(mouse_button_of(e.button.button), true);
#endif
                break;
            case SDL_KEYDOWN:
#ifndef _WIN32
                if (!e.key.repeat) d1::input::key_event(int(e.key.keysym.scancode), true);
#endif
                if (!e.key.repeat && e.key.keysym.sym == SDLK_F1) open_menu();
                if (!e.key.repeat && e.key.keysym.sym == SDLK_F2) set_capture(!g_captured);
                if (!e.key.repeat && e.key.keysym.sym == SDLK_F3) d1::stats_overlay::toggle();
                if (!e.key.repeat && e.key.keysym.sym == SDLK_F6) d1::native_invitation_answer(true);   // (nothing without an
                if (!e.key.repeat && e.key.keysym.sym == SDLK_F7) d1::native_invitation_answer(false);  //  invitation shown)
                if (!e.key.repeat && e.key.keysym.sym == SDLK_F9) d1::hooks_request_launch();   // co-op test keys
                if (!e.key.repeat && e.key.keysym.sym == SDLK_F10) d1::hooks_request_join();
                if (!e.key.repeat && (e.key.keysym.sym == SDLK_F11 ||
                                      (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)))) {
                    d1::frontend::toggle_fullscreen();
                }
                break;
            case SDL_CONTROLLERDEVICEADDED:
                open_first_controller();
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (g_pad && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad))) {
                    SDL_GameControllerClose(g_pad);
                    g_pad = nullptr;
                    open_first_controller();
                }
                break;
            default:
                break;
            }
        }
        d1::frontend::apply_wanted_mode();
        if (g_menu_saved && SDL_GetTicks() - g_menu_saved > 1000) d1::save_settings(), g_menu_saved = 0;
        poll_input();
        scripted_keys();
        {
            std::lock_guard lk(g_title_m);
            if (g_status_dirty) {
                g_status_dirty = false;
                SDL_SetWindowTitle(g_window, g_status.c_str());
            }
        }
        SDL_Delay(1);  // input is at most ~1 ms old when the game reads the pad
    }
}

}  // namespace d1::render

namespace d1::frontend {
using namespace d1::render;
namespace {
std::atomic<int> g_mode{0}, g_want_mode{-1}, g_want_rate{0};  // (Mode; -1: nothing asked)
int g_full = int(Mode::kBorderless), g_rate = 0;              // [window thread] what F11 goes to, and its refresh rate

// The display's mode at the desktop's size and the rate asked for (0 or one it doesn't have: its highest).
bool display_mode(int display, int rate, SDL_DisplayMode& out) {
    SDL_DisplayMode desktop, best{}, asked{};
    if (SDL_GetDesktopDisplayMode(display, &desktop) != 0) return false;
    for (int i = 0, n = SDL_GetNumDisplayModes(display); i < n; ++i) {
        SDL_DisplayMode m;
        if (SDL_GetDisplayMode(display, i, &m) != 0 || m.w != desktop.w || m.h != desktop.h || SDL_BITSPERPIXEL(m.format) < 24) continue;
        if (m.refresh_rate > best.refresh_rate) best = m;
        if (rate > 0 && m.refresh_rate == rate && !asked.w) asked = m;
    }
    out = asked.w ? asked : best.w ? best : desktop;
    return true;
}
uint64_t monitor_of_window() {  // (HMONITOR; 0 elsewhere)
#ifdef _WIN32
    Handles h;
    if (handles(h)) return uint64_t(uintptr_t(MonitorFromWindow(reinterpret_cast<HWND>(h.window), MONITOR_DEFAULTTONEAREST)));
#endif
    return 0;
}
// Whether the window covers a display in HDR (B0402). Asked every second: it can be switched, and white made brighter, at any
// time. [window thread]
void look_at_display(Mode mode) {
    const float white = mode == Mode::kWindow ? 0 : d1::display_hdr_white(monitor_of_window());
    const float before = nb::window_wish().hdr_white.exchange(white);
    if ((white > 0) != (before > 0) && mode != Mode::kWindow)
        white > 0 ? d1::log("window: the display is in HDR, ordinary white at %.0f nits", double(white)) : d1::log("window: the display is not in HDR");
}
void apply_mode(Mode mode, int rate) {  // [window thread]
    nb::window_wish().monitor = 0;     // (the swapchain gives the display back first)
    if (mode == Mode::kExclusive) {
        SDL_DisplayMode m;
        if (!display_mode(std::max(0, SDL_GetWindowDisplayIndex(g_window)), rate, m)) mode = Mode::kBorderless;
        else {
            // (from borderless SDL keeps the desktop's mode: through a window)
            if (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) SDL_SetWindowFullscreen(g_window, 0);
            SDL_SetWindowDisplayMode(g_window, &m);
            if (SDL_SetWindowFullscreen(g_window, SDL_WINDOW_FULLSCREEN) != 0) {
                d1::log("window: exclusive fullscreen at %dx%d, %d Hz: %s; borderless instead", m.w, m.h, m.refresh_rate, SDL_GetError());
                mode = Mode::kBorderless;
            }
        }
    }
    if (mode != Mode::kExclusive) SDL_SetWindowFullscreen(g_window, mode == Mode::kBorderless ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    else nb::window_wish().monitor = monitor_of_window();
    if (mode != Mode::kWindow) g_full = int(mode), g_rate = rate;
    g_mode = int(mode);
    look_at_display(mode);
    update_drawable_size();
    SDL_DisplayMode now{};
    SDL_GetCurrentDisplayMode(std::max(0, SDL_GetWindowDisplayIndex(g_window)), &now);
    d1::log("window: %s, %ux%u, the display at %dx%d, %d Hz", mode == Mode::kWindow ? "a window" : mode == Mode::kBorderless ? "borderless fullscreen" : "exclusive fullscreen",
            g_w.load(), g_h.load(), now.w, now.h, now.refresh_rate);
}
}  // namespace

void apply_wanted_mode() {
    if (const int want = g_want_mode.exchange(-1); want >= 0) apply_mode(Mode(want), g_want_rate);
    static Uint32 looked = 0;
    if (const Uint32 now = SDL_GetTicks(); now - looked >= 1000) looked = now, look_at_display(Mode(g_mode.load()));
}
void toggle_fullscreen() { apply_mode(Mode(g_mode.load()) == Mode::kWindow ? Mode(g_full) : Mode::kWindow, g_rate); }
void set_mode(Mode mode, int refresh_rate) { g_want_rate = refresh_rate, g_want_mode = int(mode); }
Mode mode() { return Mode(g_mode.load()); }
std::vector<int> refresh_rates() {
    std::vector<int> rates;
    SDL_DisplayMode desktop;
    const int display = g_window ? std::max(0, SDL_GetWindowDisplayIndex(g_window)) : 0;
    if (SDL_GetDesktopDisplayMode(display, &desktop) != 0) return rates;
    for (int i = 0, n = SDL_GetNumDisplayModes(display); i < n; ++i) {
        SDL_DisplayMode m;
        if (SDL_GetDisplayMode(display, i, &m) == 0 && m.w == desktop.w && m.h == desktop.h && m.refresh_rate > 0) rates.push_back(m.refresh_rate);
    }
    std::sort(rates.rbegin(), rates.rend());
    rates.erase(std::unique(rates.begin(), rates.end()), rates.end());
    return rates;
}

bool open(int width, int height, Mode mode, int refresh_rate) {
    if (const char* v = std::getenv("D1_WINDOW"); v && v[0] == '0') return false;
#ifndef _WIN32
    if (!std::getenv("DISPLAY")) return false;  // Xlib surfaces only
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "x11");
#endif
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Relative mode from raw input (WM_INPUT on Windows) without warping the cursor and
    // without the OS pointer-acceleration curve: the aim hook gets device counts.
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_MODE_WARP, "0");
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "0");
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SPEED_SCALE, "1.0");
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        d1::log("window: SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    g_window = SDL_CreateWindow("Destiny (d1-native)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                width > 0 ? width : 1280, height > 0 ? height : 720,
                                SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                    (mode != Mode::kWindow ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (!g_window) {
        d1::log("window: SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }
    Handles h;
    if (!handles(h)) {
        d1::log("window: unsupported window system");
        SDL_DestroyWindow(g_window);
        g_window = nullptr;
        return false;
    }
#ifndef _WIN32
    // Windows takes its class icon directly from the executable. X11 needs _NET_WM_ICON.
    static Uint32 icon_pixels[] = {
#include "window_icon.inc"
    };
    static_assert(sizeof(icon_pixels) == 128 * 128 * 4);
    if (auto* icon = SDL_CreateRGBSurfaceWithFormatFrom(icon_pixels, 128, 128, 32, 128 * 4, SDL_PIXELFORMAT_ARGB8888)) {
        SDL_SetWindowIcon(g_window, icon);
        SDL_FreeSurface(icon);
    } else {
        d1::log("window: could not create icon: %s", SDL_GetError());
    }
#endif
    // The keyboard and mouse: raw input on a thread of its own (Windows). No fallback to cursor input.
#ifndef D1_DX12
    d1::nb::camera_latch().mouse_from(d1::input::mouse_totals);
#endif
    if (!d1::input::start_raw_input()) {
        d1::os::error_box("Windows refused raw keyboard and mouse input.\n\nDetails are in d1-native.log.");
        std::_Exit(1);
    }
#ifdef _WIN32
    // Windows 11 rounds a window's corners, which cuts the game image at the bottom corners in
    // windowed mode (the title bar has the top ones); a game window keeps its corners square,
    // with a dark title bar. (Windows 10 ignores both attributes.)
    if (h.type == Handles::kWin32) {
        const HWND hwnd = reinterpret_cast<HWND>(h.window);
        const DWORD square = 1;  // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &square, sizeof square);
        const BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    }
#endif
    if (mode == Mode::kWindow) update_drawable_size();
    else apply_mode(mode, refresh_rate);
    open_first_controller();
    d1::log("window: %s, %ux%u", h.type == Handles::kWin32 ? "Windows" : "X11", g_w.load(), g_h.load());
    return true;
}

bool handles(Handles& out) {
    if (!g_window) return false;
    SDL_SysWMinfo wm;
    SDL_VERSION(&wm.version);
    if (!SDL_GetWindowWMInfo(g_window, &wm)) return false;
    switch (wm.subsystem) {
#ifdef SDL_VIDEO_DRIVER_WINDOWS
    case SDL_SYSWM_WINDOWS:
        out.type = Handles::kWin32;
        out.display = wm.info.win.hinstance;
        out.window = uint64_t(wm.info.win.window);
        return true;
#endif
#ifdef SDL_VIDEO_DRIVER_X11
    case SDL_SYSWM_X11:
        out.type = Handles::kXlib;
        out.display = wm.info.x11.display;
        out.window = uint64_t(wm.info.x11.window);
        return true;
#endif
    default:
        return false;
    }
}

void drawable_size(uint32_t& w, uint32_t& h) {
    w = g_w.load(std::memory_order_relaxed);
    h = g_h.load(std::memory_order_relaxed);
}

void set_status(const char* text) {
    std::lock_guard lk(g_title_m);
    g_status = text;
    g_status_dirty = true;
}

bool show_progress(const char* what, const char* how_far) {
    if (!g_window) return true;
    SDL_PumpEvents();  // (or the system calls the window one that doesn't answer)
    const bool go_on = !SDL_HasEvent(SDL_QUIT);
    if (!what) {
        SDL_DestroyWindowSurface(g_window);  // (the graphics card's from here on)
        return go_on;
    }
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    SDL_SetWindowTitle(g_window, (std::string(what) + " " + how_far).c_str());
    SDL_Surface* const s = SDL_GetWindowSurface(g_window);
    if (!s) return go_on;
    const auto card = notice_card(std::nullopt, what, how_far, 0x3d7fc4, std::clamp(ng::notice_scale(uint32_t(s->w), uint32_t(s->h)) * 1.5, 0.5, 6.0));
    SDL_FillRect(s, nullptr, SDL_MapRGB(s->format, 0, 0, 0));
    if (SDL_Surface* const c = SDL_CreateRGBSurfaceWithFormatFrom(card->rgba.data(), int(card->pixels_w), int(card->pixels_h), 32, int(card->pixels_w) * 4, SDL_PIXELFORMAT_RGBA32)) {
        SDL_Rect to{(s->w - c->w) / 2, (s->h - c->h) / 2, c->w, c->h};
        SDL_BlitSurface(c, nullptr, s, &to);
        SDL_FreeSurface(c);
    }
    SDL_UpdateWindowSurface(g_window);
    return go_on;
}

}  // namespace d1::frontend
