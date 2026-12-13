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

// D1_STATE_PRESS=<state>:<letter>@<secs>[+<hold secs>],...[;<state>:...] (headless testing):
// once the game reaches that state (exact name), press each button (letters as for
// D1_AUTOPRESS) at the given time after it, once, for two seconds (several frames even with
// software rendering) or the given hold (m Options, u / d D-pad up / down, q / e L1 / R1, f R2
// fire, a L2 aim). h j k l push the left stick left / down / up / right (moves the cursor);
// y / g push the right stick right / up; Y@<secs>+<yaw> pushes it right until the player faces
// that yaw (radians, 0 to 6.28). Several scripts, separated by ';', each start the first time
// the game reaches their state. E.g. setup:orbit:h@5+1.5,j@7+0.8,x@9 moves the orbit cursor
// down-left onto a button and presses Cross.
float hooks_player_yaw();
bool hooks_player_position(float out[3]);
struct StickPush { int8_t x, y, rx = 0, ry = 0; };
namespace {
struct Press { char c; uint64_t at, hold; bool announced = false, reached = false; float tx = 0, ty = 0; };
struct StateScript { std::string state; std::vector<Press> presses; uint64_t since = 0; };
}  // namespace
static std::vector<StateScript> parse_state_scripts(const std::string& env) {
    std::vector<StateScript> scripts;
    size_t start = 0;
    while (start < env.size()) {
        size_t semi = env.find(';', start);
        const std::string spec = env.substr(start, semi == std::string::npos ? std::string::npos : semi - start);
        start = semi == std::string::npos ? env.size() : semi + 1;
        const size_t colon = spec.rfind(':', spec.find('@'));
        if (colon == std::string::npos) continue;
        StateScript script{spec.substr(0, colon), {}};
        const std::string rest = spec.substr(colon + 1);
        size_t pos = 0;
        while (pos < rest.size()) {
            size_t comma = rest.find(',', pos);
            const std::string item = rest.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            if (item.size() > 2 && item[1] == '@') {
                const size_t plus = item.find('+');
                const double hold = plus == std::string::npos ? 2.0 : atof(item.c_str() + plus + 1);
                script.presses.push_back({item[0], uint64_t(atof(item.c_str() + 2) * 1e6), uint64_t(hold * 1e6)});
                if (item[0] == 'W' && plus != std::string::npos) {  // W@<secs>+<x>/<y>: walk to a point
                    const size_t slash = item.find('/', plus);
                    script.presses.back().tx = float(atof(item.c_str() + plus + 1));
                    script.presses.back().ty = slash == std::string::npos ? 0.0f : float(atof(item.c_str() + slash + 1));
                    script.presses.back().hold = 0;
                }
            }
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
        scripts.push_back(std::move(script));
    }
    return scripts;
}
static uint32_t state_buttons(uint64_t now_us, StickPush& stick) {
    static const char* env = getenv("D1_STATE_PRESS");
    if (!env) return 0;
    static std::vector<StateScript> scripts = parse_state_scripts(env);
    const char* gs = game_state();
    uint32_t b = 0;
    for (auto& s : scripts) {
        if (!s.since) {
            if (gs && s.state == gs) s.since = now_us;  // exact: setup:orbit is not setup:orbit_loading
            continue;
        }
        const uint64_t t = now_us - s.since;
        bool walking = false;
        for (auto& p : s.presses) {
            if (p.c == 'W') {  // face the point (turning with the right stick), walk while facing it
                if (t < p.at || p.reached || walking) continue;
                walking = true;  // one point at a time, in order
                float pos[3];
                if (!hooks_player_position(pos)) continue;
                const float dx = p.tx - pos[0], dy = p.ty - pos[1];
                if (dx * dx + dy * dy < 1.0f) {
                    p.reached = true;
                    log("input: %s: reached %.1f %.1f", s.state.c_str(), p.tx, p.ty);
                    continue;
                }
                const float d = std::remainder(std::atan2(dy, dx) - hooks_player_yaw(), 6.2831853f);
                if (std::fabs(d) > 0.15f) stick.rx = d > 0 ? -127 : 127;  // yaw grows turning left
                if (std::fabs(d) < 0.6f) stick.y = -127;
                // stuck against something: jump (Cross) for a moment
                static uint64_t check = 0, hop_until = 0;
                static float last_pos[2] = {0, 0};
                if (now_us - check > 2000000) {
                    const float mx = pos[0] - last_pos[0], my = pos[1] - last_pos[1];
                    if (check && mx * mx + my * my < 1.0f && std::fabs(d) < 0.6f) hop_until = now_us + 1500000;  // long enough at 1 fps
                    check = now_us, last_pos[0] = pos[0], last_pos[1] = pos[1];
                }
                if (now_us < hop_until) b |= 0x4000u;
                static uint64_t last = 0;
                if (!p.announced || now_us - last > 5000000) {
                    p.announced = true, last = now_us;
                    log("input: %s: walk to %.1f %.1f: at %.1f %.1f %.1f, yaw %.2f, off by %.2f", s.state.c_str(), p.tx, p.ty,
                        pos[0], pos[1], pos[2], hooks_player_yaw(), d);
                }
                continue;
            }
            if (p.c == 'Y') {  // turn until the player faces the yaw given in place of the hold
                if (t < p.at || p.reached) continue;
                const float d = std::remainder(hooks_player_yaw() - float(p.hold / 1e6), 6.2831853f);
                if (std::fabs(d) < 0.2f) { p.reached = true; continue; }
                stick.rx = 127;
                if (!p.announced) p.announced = true, log("input: %s: turn to yaw %.2f at %.1f s", s.state.c_str(), p.hold / 1e6, p.at / 1e6);
                continue;
            }
            if (t < p.at || t >= p.at + p.hold) continue;
            switch (p.c) {
                case 'h': stick.x = -127; break;
                case 'l': stick.x = 127; break;
                case 'k': stick.y = -127; break;
                case 'j': stick.y = 127; break;
                case 'y': stick.rx = 127; break;  // right stick right (turn)
                case 'g': stick.ry = -127; break;  // right stick up (look up)
                default:
                    b |= p.c == 'o' ? 0x2000u : p.c == 't' ? 0x1000u : p.c == 's' ? 0x8000u : p.c == 'p' ? 0x100000u
                       : p.c == 'm' ? 0x8u /* Options */ : p.c == 'u' ? 0x10u : p.c == 'd' ? 0x40u : p.c == 'q' ? 0x400u
                       : p.c == 'e' ? 0x800u : p.c == 'f' ? 0x200u /* R2 fire */ : p.c == 'a' ? 0x100u /* L2 aim */
                       : 0x4000u;
            }
            if (!p.announced) p.announced = true, log("input: %s: press '%c' at %.1f s", s.state.c_str(), p.c, p.at / 1e6);
        }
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
