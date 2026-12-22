// The engine's gamepad module and boot-time button check (include/engine/input/gamepad.h) as the console build
// has them: libScePad handles, ScePadData read each frame, controller information, vibration and light bar
// parameters through the executable's import stubs, and the user service for the pad's owner. The file path
// is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/input/gamepad.h"

#include <immintrin.h>

namespace d1::engine {
namespace {
template <class F>
F* stub(uint64_t va) { return game_function<F>(va); }
constexpr uint64_t kPadInit = 0x012aae00, kPadOpen = 0x012aae10, kPadRead = 0x012aae20, kPadClose = 0x012aae30,
                   kPadGetInformation = 0x012ab0d0, kPadReadState = 0x012ab0e0, kPadSetVibration = 0x012ab0f0,
                   kPadSetLightBar = 0x012ab100, kUserGetInitialUser = 0x012aac40, kUserInitialize = 0x012aac50,
                   kSysmoduleLoad = 0x012aa830, kAppContentInitialize = 0x012aadf0,
                   kDownloadDataAvailableSpaceKb = 0x012aae40;
constexpr int32_t kUserNotInitialized = int32_t(0x80960002u);
constexpr uint64_t kButtonBits = 0x015b5ab0;  // the engine buttons' ScePadData bits (kGamepadButtons)

// libScePad's types (0x78, 0x1c).
struct PadTouch {
    uint16_t x, y;
    uint8_t id, reserve[3];
};
struct PadData {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2, pad_0a[2];
    float orientation[4];
    float acceleration[3];
    float angular_velocity[3];
    uint8_t touch_count, reserve_35[3];
    uint32_t reserve_38;
    PadTouch touch[2];
    bool connected;
    uint8_t pad_4d[3];
    uint64_t timestamp;
    uint8_t extension[0x10];
    uint8_t connected_count;
    uint8_t reserve_69[0xf];
};
static_assert(sizeof(PadData) == 0x78 && offsetof(PadData, touch) == 0x3c && offsetof(PadData, connected_count) == 0x68);
struct PadInformation {
    float pixel_density;
    uint16_t width, height;
    uint8_t dead_zone_left, dead_zone_right;
    uint8_t connection_type, connected_count;
    bool connected;
    uint8_t pad_0d[3];
    int32_t device_class;
    uint8_t reserve[8];
};
static_assert(sizeof(PadInformation) == 0x1c);

int32_t initial_user(int32_t* user) {
    int32_t r = stub<D1_GAME_ABI int32_t(int32_t*)>(kUserGetInitialUser)(user);
    if (r == kUserNotInitialized) {
        stub<D1_GAME_ABI int32_t(const void*)>(kUserInitialize)(nullptr);
        r = stub<D1_GAME_ABI int32_t(int32_t*)>(kUserGetInitialUser)(user);
    }
    return r;
}
// The information's touch pad size (as floats), connection count and type.
void take_information(GamepadRecord& p, const PadInformation& info) {
    p.connected_count = info.connected_count;
    p.connected = info.connected;
    p.touch_width = float(info.width);
    p.touch_height = float(info.height);
    p.remote_play = info.connection_type == 1;
}
// A touch coordinate as a fraction of the pad (0 for a pad of no size).
float fraction(uint16_t v, float size) {
    const float m = __builtin_bit_cast(float, __builtin_bit_cast(uint32_t, size) & 0x7fffffffu);
    return m + __builtin_bit_cast(float, 0xb8d1b717u) >= 0.0f ? float(v) / size : 0.0f;
}
int32_t truncate(float v) { return _mm_cvttss_si32(_mm_set_ss(v)); }  // (the console's cvttss2si)
}  // namespace

D1_GAME_ABI void gamepad_open() {
    GamepadModule& m = gamepad_module();
    __builtin_memset(&m, 0, sizeof m);
    stub<D1_GAME_ABI int32_t()>(kPadInit)();
    if (initial_user(&m.user) != 0) {
        m.user = 0;
    } else if (m.user != 0) {
        GamepadRecord& p = m.pad[0];
        p.handle = stub<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t, const void*)>(kPadOpen)(m.user, 0, 0, nullptr);
        if (p.handle >= 0) {
            PadInformation info;
            if (stub<D1_GAME_ABI int32_t(int32_t, PadInformation*)>(kPadGetInformation)(p.handle, &info) != 0) {
                stub<D1_GAME_ABI int32_t(int32_t)>(kPadClose)(p.handle);
            } else {
                p.opened = true;
                take_information(p, info);
            }
        }
    }
    m.open = true;
}
D1_FAITHFUL(000ada40, gamepad_open);

D1_GAME_ABI void gamepad_close() {
    GamepadModule& m = gamepad_module();
    m.open = false;
    if (m.pad[0].opened) {
        stub<D1_GAME_ABI int32_t(int32_t)>(kPadClose)(m.pad[0].handle);
        m.pad[0].opened = false;
    }
}
D1_FAITHFUL(000adbd0, gamepad_close);

D1_GAME_ABI void gamepad_state_update(uint32_t pad, const void* data, GamepadState* s, uint64_t, int32_t ms) {
    const PadData& d = *static_cast<const PadData*>(data);
    gamepad_trigger(s, 0, d.l2, ms);
    gamepad_trigger(s, 1, d.r2, ms);
    const uint32_t* bits = &image_global<const uint32_t>(kButtonBits);
    for (int i = 0; i < kGamepadButtons; ++i)
        gamepad_count(s->button_frames[i], s->button_ms[i], (d.buttons & bits[i]) != 0, ms);
    const auto axis = [](uint8_t v) { return int16_t(uint16_t(uint32_t(v) * 0xffffu / 0xffu + 0x8000u)); };
    s->stick[0] = axis(d.lx);
    s->stick[1] = axis(uint8_t(d.ly ^ 0xff));
    s->stick[2] = axis(d.rx);
    s->stick[3] = axis(uint8_t(d.ry ^ 0xff));
    s->motion[1] = -d.angular_velocity[0];
    s->motion[0] = -d.angular_velocity[1];
    s->motion[2] = -d.angular_velocity[2];
    const GamepadRecord& p = gamepad_module().pad[pad];
    // The touches: touch_count entries of the two (a count above 2, which libScePad never reports, would
    // read past them: kept, B0228).
    const uint32_t n = d.touch_count;
    GamepadContact c[256];
    for (uint32_t k = 0; k < n; ++k) {
        const PadTouch& t = (&d.touch[0])[k];
        c[k] = {t.id, fraction(t.x, p.touch_width), fraction(t.y, p.touch_height)};
    }
    gamepad_touches(s, c, n);
}
D1_FAITHFUL(000adc00, gamepad_state_update);

D1_GAME_ABI bool gamepad_poll(uint32_t pad, int32_t ms, GamepadState* s) {
    GamepadRecord& p = gamepad_module().pad[pad];
    if (!p.opened) return false;
    PadData d;
    if (stub<D1_GAME_ABI int32_t(int32_t, PadData*)>(kPadReadState)(p.handle, &d) != 0 || !d.connected) return false;
    if (d.connected_count != p.connected_count) {
        PadInformation info;
        if (stub<D1_GAME_ABI int32_t(int32_t, PadInformation*)>(kPadGetInformation)(p.handle, &info) == 0)
            take_information(p, info);
    }
    gamepad_state_update(pad, &d, s, 0, ms);
    return true;
}
D1_FAITHFUL(000ae0c0, gamepad_poll);

D1_GAME_ABI void gamepad_vibration(bool stop, int32_t count, uint64_t, const GamepadMotors* motors) {
    if (count <= 0) return;
    GamepadModule& m = gamepad_module();
    const auto send = [](const GamepadRecord& p, uint8_t large, uint8_t small) {
        uint8_t param[2] = {large, small};
        stub<D1_GAME_ABI int32_t(int32_t, const uint8_t*)>(kPadSetVibration)(p.handle, param);
    };
    if (stop) {
        for (int16_t n = 1;; n = int16_t(n + 1)) {
            const GamepadRecord& p = m.pad[int16_t(n - 1)];
            if (p.opened) send(p, 0, 0);
            if (!(n < count)) break;
        }
        return;
    }
    for (int16_t i = 0; i < count; i = int16_t(i + 1)) {
        const GamepadRecord& p = m.pad[i];
        if (!p.opened) continue;
        send(p, uint8_t(truncate(255.0f * motors[i].large)), uint8_t(truncate(255.0f * motors[i].small)));
    }
}
D1_FAITHFUL(000ae260, gamepad_vibration);

D1_GAME_ABI void gamepad_light_bar(int32_t count, const float (*colour)[3]) {
    const float kLeast = __builtin_bit_cast(float, 0x3d60e0e1u);  // 14 / 255 (016136f4)
    GamepadModule& m = gamepad_module();
    for (int16_t i = 0; i < count; i = int16_t(i + 1)) {
        const GamepadRecord& p = m.pad[i];
        if (!p.opened) continue;
        float r = colour[i][0], g = colour[i][1], b = colour[i][2];
        if (kLeast > r && kLeast > g && kLeast > b) {  // too dark: brightened to the least, hue kept
            float most = r - g >= 0.0f ? r : g;
            most = most - b >= 0.0f ? most : b;
            if (most > __builtin_bit_cast(float, 0x38d1b717u)) {
                const float k = kLeast / most;
                b *= k, g *= k, r *= k;
            } else {
                r = g = b = kLeast;
            }
        }
        if (!(g >= 0.0f)) g = 0.0f;
        if (!(b >= 0.0f)) b = 0.0f;
        if (!(r >= 0.0f)) r = 0.0f;
        const auto byte = [](float v) { return v + -1.0f >= 0.0f ? uint8_t(0xff) : uint8_t(truncate(v * 255.0f)); };
        uint8_t param[4] = {byte(r), byte(g), byte(b), 0};
        stub<D1_GAME_ABI int32_t(int32_t, const uint8_t*)>(kPadSetLightBar)(p.handle, param);
    }
}
D1_FAITHFUL(000ae390, gamepad_light_bar);

D1_GAME_ABI bool boot_button_check(bool skip_check) {
    stub<D1_GAME_ABI int32_t(uint32_t)>(kSysmoduleLoad)(0xb4);  // app content
    alignas(32) uint8_t init[0x20] = {}, boot[0x28] = {};
    stub<D1_GAME_ABI int32_t(void*, void*)>(kAppContentInitialize)(init, boot);
    int32_t user;
    initial_user(&user);
    stub<D1_GAME_ABI int32_t()>(kPadInit)();
    const int32_t handle = stub<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t, const void*)>(kPadOpen)(user, 0, 0, nullptr);
    bool skip = skip_check;
    if (handle >= 0) {
        PadData d;
        int32_t r;
        while ((r = stub<D1_GAME_ABI int32_t(int32_t, PadData*, int32_t)>(kPadRead)(handle, &d, 1)) == 0)
            game_function<D1_GAME_ABI void(uint32_t)>(0x000f7690)(1);  // thread_sleep_ms
        if (r == 1 && (d.buttons & 0x4010) == 0x4010) skip = true;  // Cross + d-pad up
        stub<D1_GAME_ABI int32_t(int32_t)>(kPadClose)(handle);
    }
    game_function<D1_GAME_ABI uint64_t(bool)>(0x0008a1a0)(skip);  // temp_storage_mount
    char* download = &image_global<char>(0x01ac6240);
    game_function<D1_GAME_ABI void(char*, const char*, int64_t)>(0x00065030)(download, &image_global<const char>(0x01610046), 0x10);
    uint64_t kib;
    stub<D1_GAME_ABI int32_t(const char*, uint64_t*)>(kDownloadDataAvailableSpaceKb)(download, &kib);
    return true;
}
D1_FAITHFUL(0008a040, boot_button_check);

}  // namespace d1::engine
