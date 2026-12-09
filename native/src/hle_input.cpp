// libScePad: one always-connected DualShock 4. Input comes from a real game controller on the window
// (SDL's game-controller mapping), plus D1_AUTOPRESS / D1_STATE_PRESS for headless tests. The keyboard
// and mouse are never pad input: they reach the game's abstract buttons through the bindings
// (native_input.h, enhanced input_abstraction_update).
#include <cmath>
#include <time.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "hle.h"
#include "pc_frontend.h"

namespace d1 {


struct PadTouch { uint16_t x, y; uint8_t id, reserve[3]; };
struct PadData {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry;
    uint8_t l2, r2, pad_[2];
    float orientation[4];
    float acceleration[3];
    float angular_velocity[3];
    struct { uint8_t num, reserve[3]; uint32_t held_time; PadTouch touch[2]; } touch;
    bool connected;
    uint64_t timestamp;
    struct { uint32_t id; uint8_t reserve, len, data[10]; } ext;
    uint8_t connected_count;
    uint8_t reserve[2];
    uint8_t unique_len;
    uint8_t unique[12];
};
static_assert(sizeof(PadData) == 0x78, "ScePadData layout");

struct PadInfo {
    float pixel_density;
    uint16_t res_x, res_y;
    uint8_t dead_left, dead_right;
    uint8_t connection_type, connected_count;
    bool connected;
    int32_t device_class;
    uint8_t reserve[8];
};

static constexpr int32_t kPadHandle = 1;

// D1_AUTOPRESS=<seconds>[:<buttons>]: hold a button for a third of every N-second period
// (headless testing; long enough to be seen at the low frame rates of software rendering).
// Buttons cycle through the letters given (x Cross, o Circle, t Triangle, s Square, p touch
// pad); the
// default is Cross only.
static uint32_t scripted_buttons(uint64_t now_us) {
    static const char* env = getenv("D1_AUTOPRESS");
    if (!env) return 0;
    // D1_AUTOPRESS_UNTIL=<state prefix>: stop pressing once the game reaches that state
    static const char* until = getenv("D1_AUTOPRESS_UNTIL");
    static bool stopped = false;
    if (until && !stopped)
        if (const char* gs = game_state(); gs && std::strncmp(gs, until, std::strlen(until)) == 0) stopped = true;
    if (stopped) return 0;
    const uint64_t period = uint64_t(atof(env) * 1e6);
    if (!period || (now_us % period) >= period / 3) return 0;
    const char* seq = strchr(env, ':');
    seq = seq && seq[1] ? seq + 1 : "x";
    const char c = seq[(now_us / period) % strlen(seq)];
    switch (c) {
        case 'o': return 0x2000u;
        case 't': return 0x1000u;
        case 's': return 0x8000u;
        case 'p': return 0x100000u;  // touch pad (the director)
        default: return 0x4000u;
    }
}

// D1_STATE_PRESS=<state>:<letter>@<secs>[+<hold secs>],... (headless testing): once the game
// reaches that state (exact name), press each button (letters as for D1_AUTOPRESS) at the
// given time, once, for two seconds (several frames even with software rendering) or the
// given hold (m Options, u / d D-pad up / down, q / e L1 / R1, f R2 fire, a L2 aim). h j k l push the left stick
// left / down / up / right (moves the cursor); y / g push the right stick right / up;
// Y@<secs>+<yaw> pushes it right until the player faces that yaw (radians, 0 to 6.28). E.g.
// setup:orbit:h@5+1.5,j@7+0.8,x@9 moves the orbit cursor down-left onto a button and
// presses Cross.
float hooks_player_yaw();
struct StickPush { int8_t x, y, rx = 0, ry = 0; };
static uint32_t state_buttons(uint64_t now_us, StickPush& stick) {
    static const char* env = getenv("D1_STATE_PRESS");
    if (!env) return 0;
    struct Press { char c; uint64_t at, hold; };
    static std::string prefix;
    static std::vector<Press> presses;
    static bool parsed = false;
    static uint64_t since = 0;
    if (!parsed) {
        parsed = true;
        const std::string spec = env;
        const size_t colon = spec.rfind(':', spec.find('@'));
        prefix = spec.substr(0, colon);
        std::string rest = spec.substr(colon + 1);
        size_t pos = 0;
        while (pos < rest.size()) {
            size_t comma = rest.find(',', pos);
            const std::string item = rest.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            if (item.size() > 2 && item[1] == '@') {
                const size_t plus = item.find('+');
                const double hold = plus == std::string::npos ? 2.0 : atof(item.c_str() + plus + 1);
                presses.push_back({item[0], uint64_t(atof(item.c_str() + 2) * 1e6), uint64_t(hold * 1e6)});
            }
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
    if (!since) {
        if (const char* gs = game_state(); gs && prefix == gs) since = now_us;  // exact: setup:orbit is not setup:orbit_loading
        return 0;
    }
    uint32_t b = 0;
    static size_t announced = 0;
    for (size_t i = 0; i < presses.size(); ++i) {
        const auto& [c, at, hold] = presses[i];
        if (c == 'Y') {  // turn until the player faces the yaw given in place of the hold
            static std::vector<bool> reached(presses.size());
            if (now_us - since < at || reached[i]) continue;
            const float d = std::remainder(hooks_player_yaw() - float(hold / 1e6), 6.2831853f);
            if (std::fabs(d) < 0.2f) { reached[i] = true; continue; }
            stick.rx = 127;
            if (announced <= i) announced = i + 1, log("input: state turn to yaw %.2f at %.1f s", hold / 1e6, at / 1e6);
            continue;
        }
        if (now_us - since < at || now_us - since >= at + hold) continue;
        switch (c) {
            case 'h': stick.x = -127; break;
            case 'l': stick.x = 127; break;
            case 'k': stick.y = -127; break;
            case 'j': stick.y = 127; break;
            case 'y': stick.rx = 127; break;  // right stick right (turn)
            case 'g': stick.ry = -127; break;  // right stick up (look up)
            default:
                b |= c == 'o' ? 0x2000u : c == 't' ? 0x1000u : c == 's' ? 0x8000u : c == 'p' ? 0x100000u
                   : c == 'm' ? 0x8u /* Options */ : c == 'u' ? 0x10u : c == 'd' ? 0x40u : c == 'q' ? 0x400u : c == 'e' ? 0x800u
                   : c == 'f' ? 0x200u /* R2 fire */ : c == 'a' ? 0x100u /* L2 aim */
                   : 0x4000u;
        }
        if (announced <= i) announced = i + 1, log("input: state press '%c' at %.1f s", c, at / 1e6);
    }
    return b;
}

static void fill(PadData* d) {
    std::memset(d, 0, sizeof *d);
    d->lx = d->ly = d->rx = d->ry = 0x80;
    d->orientation[3] = 1.0f;
    d->connected = true;
    d->connected_count = 1;
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    d->timestamp = uint64_t(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
    StickPush stick{0, 0};
    d->buttons = scripted_buttons(d->timestamp) | state_buttons(d->timestamp, stick);
    d->lx = uint8_t(0x80 + stick.x), d->ly = uint8_t(0x80 + stick.y);
    d->rx = uint8_t(0x80 + stick.rx), d->ry = uint8_t(0x80 + stick.ry);
    if (d->buttons & 0x200u) d->r2 = 0xFF;  // triggers are analog too
    if (d->buttons & 0x100u) d->l2 = 0xFF;
    render::PadState p;
    if (render::read_pad(p)) {  // window input (renderer build)
        d->buttons |= p.buttons;
        if (!stick.x && !stick.y) d->lx = p.lx, d->ly = p.ly;
        if (!stick.rx && !stick.ry) d->rx = p.rx, d->ry = p.ry;
        d->l2 = p.l2, d->r2 = p.r2;
    }
}

static int32_t scePadInit() { return SCE_OK; }
HLE("scePadInit", scePadInit)
static int32_t scePadOpen(int32_t user, int32_t type, int32_t index, const void*) { return kPadHandle; }
HLE("scePadOpen", scePadOpen)
static int32_t scePadClose(int32_t) { return SCE_OK; }
HLE("scePadClose", scePadClose)
static int32_t scePadRead(int32_t, PadData* d, int32_t num) {
    if (num < 1) return 0;
    fill(d);
    return 1;
}
HLE("scePadRead", scePadRead)
static int32_t scePadReadState(int32_t, PadData* d) { fill(d); return SCE_OK; }
HLE("scePadReadState", scePadReadState)
static int32_t scePadGetControllerInformation(int32_t, PadInfo* i) {
    std::memset(i, 0, sizeof *i);
    i->pixel_density = 44.86f;
    i->res_x = 1920;
    i->res_y = 943;
    i->dead_left = i->dead_right = 13;
    i->connected_count = 1;
    i->connected = true;
    return SCE_OK;
}
HLE("scePadGetControllerInformation", scePadGetControllerInformation)
static int32_t scePadSetVibration(int32_t, const void*) { return SCE_OK; }
HLE("scePadSetVibration", scePadSetVibration)
static int32_t scePadSetLightBar(int32_t, const void*) { return SCE_OK; }
HLE("scePadSetLightBar", scePadSetLightBar)

}  // namespace d1
