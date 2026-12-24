// The PC controller device (pc_controller.h): slot 0 is the player's controller. Each read takes the window's
// game controller (pc_frontend.h read_controller) and adds the test scripts' presses: D1_AUTOPRESS,
// D1_STATE_PRESS and D1_PAD_FILE (headless and windowed test runs). Rumble and light go to the window's controller.
#include "pc_controller.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "port.h"
#include "native_invitations.h"
#include "pc_frontend.h"

namespace d1 {
float hooks_player_yaw();
bool hooks_player_position(float out[3]);
uint64_t hooks_test_clock_us();
}  // namespace d1

namespace d1::controller {
namespace {
// The scripts' button letters.
uint32_t letter_button(char c) {
    switch (c) {
    case 'o': return kEast;
    case 't': return kNorth;
    case 's': return kWest;
    case 'p': return kTouchpad;  // (the director)
    case 'm': return kStart;
    case 'u': return kDpadUp;
    case 'd': return kDpadDown;
    case 'q': return kLeftShoulder;
    case 'e': return kRightShoulder;
    default: return kSouth;
    }
}
using d1::game_state;
using d1::hooks_player_position;
using d1::hooks_test_clock_us;
using d1::hooks_player_yaw;
using d1::log;

// D1_AUTOPRESS=<seconds>[:<buttons>]: hold a button for a third of every N-second period
// (headless testing; long enough to be seen at the low frame rates of software rendering).
// Buttons cycle through the letters given (x South / Cross, o East / Circle, t North / Triangle, s West /
// Square, p the touch pad); the default is South only.
uint32_t scripted_buttons(uint64_t now_us) {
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
    return letter_button(c);
}

// D1_STATE_PRESS=<state>:<letter>@<secs>[+<hold secs>],...[;<state>:...] (headless testing):
// once the game reaches that state (exact name), press each button (letters as for
// D1_AUTOPRESS) at the given time after it, once, for two seconds (several frames even with
// software rendering) or the given hold (m Start / Options, u / d D-pad up / down, q / e left / right
// shoulder, f the right trigger (fire), a the left (aim)). h j k l push the left stick left / down / up / right (moves the cursor);
// y / g push the right stick right / up; Y@<secs>+<yaw> pushes it right until the player faces
// that yaw (radians, 0 to 6.28). Several scripts, separated by ';', each start the first time
// the game reaches their state. E.g. setup:orbit:h@5+1.5,j@7+0.8,x@9 moves the orbit cursor
// down-left onto a button and presses Cross. The state "clock" is the test clock (D1_FRAME_STEP_US): times are its
// seconds, so runs get the same input in the same frames.
struct StickPush { int8_t x = 0, y = 0, rx = 0, ry = 0; bool fire = false, aim = false; };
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
uint32_t state_buttons(uint64_t now_us, StickPush& stick) {
    static const char* env = getenv("D1_STATE_PRESS");
    if (!env) return 0;
    static std::vector<StateScript> scripts = parse_state_scripts(env);
    const char* gs = game_state();
    uint32_t b = 0;
    for (auto& s : scripts) {
        const bool clocked = s.state == "clock";
        if (!clocked && !s.since) {
            if (gs && s.state == gs) s.since = now_us;  // exact: setup:orbit is not setup:orbit_loading
            continue;
        }
        const uint64_t t = clocked ? hooks_test_clock_us() : now_us - s.since;
        if (clocked && !t) continue;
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
                if (now_us < hop_until) b |= kSouth;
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
                case 'f': stick.fire = true; break;  // right trigger (fire)
                case 'a': stick.aim = true; break;   // left trigger (aim)
                default: b |= letter_button(p.c);
            }
            if (!p.announced) p.announced = true, log("input: %s: press '%c' at %.1f s", s.state.c_str(), p.c, p.at / 1e6);
        }
    }
    return b;
}

// D1_PAD_FILE=<path> (testing): a controller another program holds. The file is seven little-endian 32-bit
// words, read anew at every read of the controller: the Button bits, then the left stick's x and y, the right
// stick's x and y and the left and right triggers as floats, in State's ranges. A missing or short file is a
// controller at rest.
void add_pad_file(State& out) {
    static const char* path = getenv("D1_PAD_FILE");
    if (!path) return;
    struct { uint32_t buttons; float axes[6]; } pad;
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return;
    const bool whole = std::fread(&pad, sizeof pad, 1, f) == 1;
    std::fclose(f);
    if (!whole) return;
    out.buttons |= pad.buttons;
    float* const axes[6] = {&out.left_x, &out.left_y, &out.right_x, &out.right_y, &out.left_trigger, &out.right_trigger};
    for (int i = 0; i < 6; ++i)
        if (pad.axes[i] != 0.0f) *axes[i] = std::clamp(pad.axes[i], i < 4 ? -1.0f : 0.0f, 1.0f);
}

uint64_t now_us() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint64_t(ts.tv_sec) * 1000000 + uint64_t(ts.tv_nsec) / 1000;
}
float push(int8_t v) { return float(v) / 127.0f; }
struct Feedback {
    std::atomic<float> large{0}, small{0}, r{0}, g{0}, b{0};
} g_feedback;
void send_feedback() {
    render::controller_feedback(g_feedback.large, g_feedback.small, g_feedback.r, g_feedback.g, g_feedback.b);
}
}  // namespace

bool read(int slot, State& out) {
    if (slot != 0) return false;
    out = State{};
    if (render::read_controller(out)) out.fingers = std::min<uint32_t>(out.fingers, 2);
    const uint64_t now = now_us();
    StickPush stick;
    out.buttons |= scripted_buttons(now) | state_buttons(now, stick);
    if (stick.x || stick.y) out.left_x = push(stick.x), out.left_y = push(stick.y);
    if (stick.rx || stick.ry) out.right_x = push(stick.rx), out.right_y = push(stick.ry);
    if (stick.fire) out.right_trigger = 1.0f;
    if (stick.aim) out.left_trigger = 1.0f;
    add_pad_file(out);
    native_invitation_buttons(out.buttons);
    return true;
}

void rumble(int slot, float large, float small) {
    if (slot != 0) return;
    if (g_feedback.large == large && g_feedback.small == small) return;
    g_feedback.large = large, g_feedback.small = small;
    send_feedback();
}

void light(int slot, float r, float g, float b) {
    if (slot != 0) return;
    if (g_feedback.r == r && g_feedback.g == g && g_feedback.b == b) return;
    g_feedback.r = r, g_feedback.g = g, g_feedback.b = b;
    send_feedback();
}

}  // namespace d1::controller
