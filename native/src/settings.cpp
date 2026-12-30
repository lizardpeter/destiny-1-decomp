#include "settings.h"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string_view>
#include <mutex>
#include <sstream>

#include "port.h"
#include "patient_file.h"

namespace d1 {

static Settings g_settings;
static std::string g_path;

const Settings& settings() { return g_settings; }
std::string settings_path() { return g_path; }

static const char* kDefaultFile = R"(# d1-native settings. Environment variables override these (shown in brackets).

# The installed game (CUSA00219 01.33: eboot.bin, sce_module, packages). Only ever read.
# A path relative to this folder, or a full path such as D:/Games/CUSA00219.
game_dir = game                # [D1_GAME_DIR]

# Keys of the window: F1 the settings panel (most of what is in this file, changed while you play and saved here),
# F2 lets go of the mouse (and takes it again), F3 the stats overlay, F11 or Alt+Enter
# fullscreen or a window.

# Your name in the game (PSN online id): 3-16 letters, digits, - or _. Your characters stay yours when you change it.
# Left at Guardian (or Guardian and a number) with an account below, you go by the account's name.
name = Guardian                # [D1_NAME]

# The game's language: auto (the one Windows is in), or english, japanese, german, french, spanish, mexican,
# italian, portuguese, ... Only a language whose files are in the game folder can be used; otherwise English.
language = auto                # [D1_LANGUAGE]

# Backend: local (start d1-backend from this folder), off, or a server's host name / IP.
backend = local                # [D1_BACKEND]

# Account to play. Empty: your own (characters you create; kept in data/backend).
# A name: the saved Bungie.net account in accounts/<name> next to d1-native, e.g. Dattowatto.
# It is imported the first time and then kept in data/backend-<name>; your own is untouched.
account =                      # [D1_ACCOUNT]

# Internal render resolution: the size the game itself renders at (1920x1080 on the
# console), e.g. 2560x1440 or 3840x2160. Not an upscale: every render target is this size.
render_resolution = 1920x1080  # [D1_RENDER_RESOLUTION=2560x1440]

# The screen: borderless (fullscreen at the desktop's resolution and refresh rate), exclusive (fullscreen with the
# display to itself, at refresh_rate) or window (of the size below). F11 or Alt+Enter goes between a window and
# fullscreen while running.
window_width = 1280            # [D1_WINDOW_SIZE=1920x1080]
window_height = 720
fullscreen = borderless        # [D1_FULLSCREEN=exclusive]
# Exclusive fullscreen's refresh rate in Hz; 0 = the highest your display has at the desktop's resolution.
refresh_rate = 0               # [D1_REFRESH_RATE=240]

# On a display that is in HDR in Windows, fullscreen: auto gives it an HDR picture, with white as bright as Windows'
# "SDR content brightness"; off leaves that to Windows' desktop, which can add a little delay.
hdr = auto                     # [D1_HDR=off]

# V-sync: on | off | off-tearing
#   on          wait for the display refresh (smoothest, adds latency)
#   off         present the newest frame at the next refresh, no tearing
#   off-tearing present immediately (lowest latency, may tear; default). With G-Sync /
#               FreeSync, cap fps a few frames under the refresh rate to avoid tearing.
vsync = off-tearing            # [D1_VSYNC]

# Motion blur: the console's blur towards the edges of the picture while the view turns or moves.
motion_blur = false            # [D1_MOTION_BLUR=1]

# Stats overlay: frame rate and times, delays, mouse reports, resolution. F3 switches it on and off in the game.
overlay = false                # [D1_OVERLAY=1]

# Low latency mode: keeps the frames you see made from your newest input by not letting them wait in line for the GPU.
#   auto         this program's own timing, on any card (the default; the same as built-in)
#   reflex | reflex-boost | anti-lag | xell    NVIDIA's, AMD's or Intel's (Direct3D 12 only) on top of it; boost also keeps an NVIDIA card's clocks up
#   off
low_latency = auto             # [D1_LOW_LATENCY]

# Late latch: the camera takes the mouse movement that comes in after a frame has begun.
#   gpu   until the frame goes to the graphics card (the default)
#   cpu   until the camera is made
#   off
late_latch = gpu               # [D1_LATE_LATCH]

# Frame-rate cap: 0 = unlimited (the default), e.g. 141 to stay under a 144 Hz G-Sync/FreeSync
# display. Frames are paced apart from the simulation: your look and the camera follow the
# mouse every frame, the world advances on its own fixed tick (tick_rate).
fps = 0                        # [D1_FPS]

# Simulation ticks per second: how often the world moves on. The console's is 30; the game's
# speeds and times are the same at any rate, and actions start sooner at a higher one. Lower it
# (60, 30) if the processor can't keep up. In a fireteam, use the same rate.
tick_rate = 120                # [D1_TICK_RATE]

# Voice chat with your fireteam: push_to_talk (hold bind_push_to_talk's key, V), open (you are heard whenever you
# speak), or off (you neither speak nor hear). It uses the microphone and headset Windows has as the default
# communication devices; the microphone is open only while someone is there to talk to.
voice_chat = push_to_talk      # [D1_VOICE_CHAT]

# Discord Rich Presence (needs the Discord desktop app running).
discord = true                 # [D1_DISCORD=0]
discord_app_id = 1559335126528426075   # [D1_DISCORD_APP_ID]

# Copy the game's own log messages into d1-native.log (useful when reporting problems).
game_log = true                # [D1_GAME_LOG]

# Mouse look (raw counts go straight into the game's aim, no stick emulation, no
# acceleration, no aim assist). Sensitivity uses the Destiny 2 PC scale (also Modern
# Warfare 2019 / Overwatch): 1.0 = 0.0066 degrees per count, so the same number feels the
# same as in Destiny 2. 1.5 at 3200 DPI is 28.9 cm per 360.
# Zoom scale: 1 = the game's own aim-down-sights slowdown, 0 = the same speed when zoomed.
fov = 72                       # [D1_FOV] field of view in degrees (72 = console default, e.g. 90 or 105)
sensitivity = 1.5              # [D1_SENSITIVITY] any value from 0.001 to 100
mouse_vertical = 1.0           # vertical sensitivity as a multiple of horizontal
ads_sensitivity = 1.0          # multiplies the sensitivity while aiming down sights
mouse_zoom_scale = 1.0         # [D1_MOUSE_ZOOM_SCALE]
mouse_invert = false           # [D1_MOUSE_INVERT=1]
# Your mouse's DPI (0 = not set), to show the distance for a full turn in d1-native.log; with it, cm_per_360
# (0 = off) sets the sensitivity from that distance instead.
mouse_dpi = 0
cm_per_360 = 0
# These mouse lines take effect without a restart: save this file and click back into the game.

# Aim down sights: hold (keep the aim key held) or toggle (press to aim, press again to stop).
aim = hold                     # [D1_AIM=toggle]

# Button prompts: auto (key names while you play on keyboard and mouse, controller buttons
# once you pick up a controller), keyboard, or controller.
prompts = auto                 # [D1_PROMPTS]

# Key bindings. Defaults follow Destiny 2 on PC; uncomment a line to change it. Several
# keys are separated by commas; "none" unbinds. Keys use SDL names (W, Space, Left Ctrl,
# Left Shift, Tab, Escape, Backspace, Return, `, F1, Up, Keypad 1, ...) plus Mouse1-Mouse5,
# WheelUp and WheelDown. A controller always works alongside.
# bind_move_forward = W
# bind_move_back = S
# bind_move_left = A
# bind_move_right = D
# bind_jump = Space
# bind_crouch = Left Ctrl
# bind_sprint = Left Shift
# bind_fire = Mouse1
# bind_aim = Mouse2
# bind_reload = R
# bind_interact = E
# bind_melee = C
# bind_grenade = Q
# bind_super = F
# bind_weapon_1 = 1           # kinetic / primary
# bind_weapon_2 = 2           # special
# bind_weapon_3 = 3           # heavy
# bind_swap_weapon = `        # the console's Triangle: tap to swap; hold for the heavy weapon, or orbit with the Ghost out
# bind_next_weapon = WheelUp
# bind_prev_weapon = WheelDown
# bind_push_to_talk = V
# bind_ghost = Tab            # hold: Ghost
# bind_director = M           # the map (Director)
# bind_character = I          # Character screen
# bind_menu = Escape
# bind_back = Backspace
# bind_confirm = Return
# bind_emote_up = Up
# bind_emote_down = Down
# bind_emote_left = Left
# bind_emote_right = Right
# Raw controller buttons can be bound too: pad_cross, pad_circle, pad_square, pad_triangle,
# pad_l1, pad_r1, pad_l2, pad_r2, pad_l3, pad_r3, pad_options, pad_touchpad, pad_up,
# pad_down, pad_left, pad_right (e.g. bind_pad_r3 = G).

# Research hooks for checks the backend cannot answer yet: prereq/transport (sign-in),
# localres (load global resources locally), profile (skip the first-start brightness /
# screen bounds screens: the screen bounds step never finishes yet, and both are in the
# game's settings menu). spawn (off: the backend's activity host spawns the player now)
# finishes loading into an activity without the host's sensor rows.
bypass = prereq,transport,localres,profile   # [D1_BYPASS]

# Any D1_* switch from the README can be set here too, e.g.
# D1_NG_READBACK_SYNC = 0
# and D1B_* backend settings for the local backend, e.g.
# D1B_ALL_ACTIVITIES = 1
)";

static bool truthy(const std::string& v) { return v == "1" || v == "true" || v == "on" || v == "yes"; }

// (true and false: what older files say)
static Settings::Screen screen_of(const std::string& v) {
    if (v == "exclusive") return Settings::Screen::kExclusive;
    return v == "borderless" || truthy(v) ? Settings::Screen::kBorderless : Settings::Screen::kWindow;
}

static bool apply_mouse_setting(MouseSettings& m, const std::string& key, const std::string& v) {
    const double n = std::atof(v.c_str());
    if (key == "sensitivity") m.sensitivity = n;
    else if (key == "mouse_sensitivity") {  // older configs: Source scale (0.022 degrees per count)
        m.sensitivity = n * 0.022 / 0.0066;
        log("settings: mouse_sensitivity (Source scale) %s = sensitivity %.2f on the Destiny 2 scale; "
            "use 'sensitivity' instead", v.c_str(), m.sensitivity);
    }
    else if (key == "mouse_vertical") m.vertical = n;
    else if (key == "ads_sensitivity") m.ads = n;
    else if (key == "mouse_zoom_scale") m.zoom_scale = n;
    else if (key == "mouse_invert") m.invert = truthy(v);
    else if (key == "mouse_dpi") m.dpi = n;
    else if (key == "cm_per_360") m.cm_per_360 = n;
    else return false;
    return true;
}
// The environment's, then the checks and the distance for a full turn.
static void finish_mouse_settings(MouseSettings& m) {
    if (const char* v = getenv("D1_SENSITIVITY")) m.sensitivity = std::atof(v), m.cm_per_360 = 0;
    if (const char* v = getenv("D1_MOUSE_INVERT")) m.invert = truthy(v);
    if (const char* v = getenv("D1_MOUSE_ZOOM_SCALE")) m.zoom_scale = std::atof(v);
    const MouseSettings normal;
    const auto check = [](const char* name, double& v, double low, double high, double normal_value) {
        if (v >= low && v <= high) return;  // (false for NaN)
        log("settings: %s %g is out of range (%g to %g); using %g", name, v, low, high, normal_value);
        v = normal_value;
    };
    check("mouse_dpi", m.dpi, 0, 100000, 0);
    check("cm_per_360", m.cm_per_360, 0, 10000, 0);
    constexpr double kDegreesPerCount = 0.0066;  // at sensitivity 1
    if (m.cm_per_360 > 0 && m.dpi > 0) m.sensitivity = 360.0 * 2.54 / (m.cm_per_360 * m.dpi * kDegreesPerCount);
    else if (m.cm_per_360 > 0) log("settings: cm_per_360 needs mouse_dpi; using sensitivity %g", m.sensitivity);
    check("sensitivity", m.sensitivity, 0.001, 100, normal.sensitivity);
    check("mouse_vertical", m.vertical, 0.01, 100, 1);
    check("ads_sensitivity", m.ads, 0.01, 100, 1);
    check("mouse_zoom_scale", m.zoom_scale, 0, 10, 1);
    char turn[64] = "";
    if (m.dpi > 0)
        std::snprintf(turn, sizeof turn, ", %.2f cm per 360 at %g DPI", 360.0 * 2.54 / (m.sensitivity * m.dpi * kDegreesPerCount), m.dpi);
    log("settings: mouse sensitivity %.4g (%.6f degrees a count%s), vertical x%g, aiming x%g, zoom scale %g%s", m.sensitivity,
        m.sensitivity * kDegreesPerCount, turn, m.vertical, m.ads, m.zoom_scale, m.invert ? ", inverted" : "");
}

static int late_latch_of(const std::string& v) { return v == "off" ? 0 : v == "cpu" ? 1 : 2; }
static void apply_setting(const std::string& key, const std::string& v) {
    auto& s = g_settings;
    if (key == "game_dir") s.game_dir = v;
    else if (key == "backend") s.backend = v;
    else if (key == "account") s.account = v;
    else if (key == "bypass") {
        // Older files have "spawn", from before the backend placed the player: it lets loading end without one, and a
        // place that fails to spawn you is then a black world. For research it is still in D1_BYPASS.
        s.bypass.clear();
        std::istringstream each(v);
        for (std::string b; std::getline(each, b, ',');)
            if (b != "spawn") s.bypass += (s.bypass.empty() ? "" : ",") + b;
    }
    else if (key == "render_resolution") std::sscanf(v.c_str(), "%dx%d", &s.render_width, &s.render_height);
    else if (key == "window_width") s.window_width = std::atoi(v.c_str());
    else if (key == "window_height") s.window_height = std::atoi(v.c_str());
    else if (key == "fullscreen") s.screen = screen_of(v);
    else if (key == "refresh_rate") s.refresh_rate = std::max(0, std::atoi(v.c_str()));
    else if (key == "vsync") s.vsync = v;
    else if (key == "overlay") s.overlay = truthy(v);
    else if (key == "motion_blur") __atomic_store_n(&s.motion_blur, truthy(v), __ATOMIC_RELAXED);
    else if (key == "voice_chat") s.voice_chat = v;
    else if (key == "hdr") s.hdr = v != "off";
    else if (key == "low_latency") s.low_latency = v;
    else if (key == "late_latch") __atomic_store_n(&s.late_latch, late_latch_of(v), __ATOMIC_RELAXED);
    else if (key == "fps") s.fps = std::atoi(v.c_str());
    else if (key == "tick_rate") s.tick_rate = std::atoi(v.c_str());
    else if (key == "fov") s.fov = static_cast<float>(std::atof(v.c_str()));
    else if (key == "discord") s.discord = truthy(v);
    else if (key == "discord_app_id") s.discord_app_id = v;
    else if (key == "name") s.name = v;
    else if (key == "language") s.language = v;
    else if (key == "game_log") s.game_log = truthy(v);
    else if (key == "skip_intro") {}  // (gone: the opening plays, and the game's own button skips it)
    else if (apply_mouse_setting(s.mouse, key, v)) {}
    else if (key == "prompts") s.prompts = v;
    else if (key == "aim") s.aim_toggle = v == "toggle";
    else if (key.rfind("bind_", 0) == 0) s.binds.emplace_back(key.substr(5), v);
    else if (key.rfind("D1_", 0) == 0 || key.rfind("D1B_", 0) == 0) {  // any D1_* environment setting (testing
        // switches) or D1B_* backend setting (the local backend inherits the environment), unless already set
        if (!std::getenv(key.c_str())) {
#if defined(_WIN32)
            _putenv_s(key.c_str(), v.c_str());
#else
            setenv(key.c_str(), v.c_str(), 1);
#endif
            log("settings: %s = %s", key.c_str(), v.c_str());
        }
    }
    else log("settings: unknown key '%s'", key.c_str());
}

template <class F>
static void read_lines(std::istream& in, F&& setting) {
    std::string line;
    while (std::getline(in, line)) {
        if (auto h = line.find('#'); h != std::string::npos) line.resize(h);
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string x) {
            x.erase(0, x.find_first_not_of(" \t\r"));
            x.erase(x.find_last_not_of(" \t\r") + 1);
            return x;
        };
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (!k.empty()) setting(k, v);
    }
}

// What this program wrote into the file as its default, and no longer is: replaced by today's, so a new default reaches
// a file from before it. Only the text it wrote itself, comment and all; what the player set stays.
static const char* const kOldTickRate[] = {
    "# Simulation ticks per second. 30 is the console's rate; higher rates wait on the game's\n"
    "# systems tuned for 30 ticks a second being fixed (docs/frame-scheduler.md).\n"
    "tick_rate = 30                 # [D1_TICK_RATE]\n",
    "# Simulation ticks per second. 30 is the console's rate. The game's constants for 30 ticks are\n"
    "# scaled to this one, so 60 and 120 keep its speeds and times; they cost more processor time and\n"
    "# have been played less (docs/frame-scheduler.md).\n"
    "tick_rate = 30                 # [D1_TICK_RATE]\n",
};
static std::string today(const std::string& file) {
    const std::string now = kDefaultFile;
    const size_t begin = now.find("# Simulation ticks per second"), end = now.find('\n', now.find("tick_rate =", begin)) + 1;
    for (const char* const old : kOldTickRate)
        for (const bool crlf : {false, true}) {
            const auto lines = [crlf](const std::string& text) {
                std::string out;
                for (const char c : text) out += c == '\n' && crlf ? "\r\n" : std::string(1, c);
                return out;
            };
            const std::string from = lines(old);
            if (const size_t at = file.find(from); at != std::string::npos)
                return std::string(file).replace(at, from.size(), lines(now.substr(begin, end - begin)));
        }
    return file;
}

static std::mutex g_mouse_mutex;
static MouseSettings g_mouse;
static std::filesystem::file_time_type g_mouse_file_time;
// time: the file's before it was read (what is saved while it is read is read the next time)
static void set_mouse_settings(const MouseSettings& m, std::filesystem::file_time_type time) {
    std::lock_guard lock(g_mouse_mutex);
    g_mouse = m;
    g_mouse_file_time = time;
}
MouseSettings mouse_settings() {
    std::lock_guard lock(g_mouse_mutex);
    return g_mouse;
}
void reload_mouse_settings() {
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(g_path, ec);
    {
        std::lock_guard lock(g_mouse_mutex);
        if (ec || time == g_mouse_file_time) return;
    }
    std::ifstream in(g_path);
    if (!in) return;
    MouseSettings m;
    read_lines(in, [&](const std::string& k, const std::string& v) { apply_mouse_setting(m, k, v); });
    log("settings: %s changed, mouse settings read again", g_path.c_str());
    finish_mouse_settings(m);
    set_mouse_settings(m, time);
}

static bool replace_file(const std::string& text);

void load_settings(const std::string& path) {
    g_path = path;
    // (only where there is none: one that can't be read just now is the player's all the same)
    std::error_code ec;
    if (!std::filesystem::exists(g_path, ec) && !ec) std::ofstream(g_path) << kDefaultFile;
    std::ifstream in;
    patiently(ec, [&](std::error_code& why) {
        errno = 0;
        in.clear(), in.open(g_path, std::ios::binary);
        why = in ? std::error_code() : std::error_code(errno ? errno : EIO, std::generic_category());
        return 0;
    });
    if (!in) log("settings: %s can't be read (%s): it is left as it is, and the defaults are used", g_path.c_str(), ec.message().c_str());
    std::string text(std::istreambuf_iterator<char>(in), {});
    in.close();
    if (std::string now = today(text); in && now != text) {
        replace_file(now);
        log("settings: tick_rate was the old default, 30; it is today's now");
        text = std::move(now);
    }
    std::istringstream lines(text);
    const auto file_time = std::filesystem::last_write_time(g_path, ec);
    read_lines(lines, apply_setting);
    auto& s = g_settings;
    if (const char* v = getenv("D1_GAME_DIR")) s.game_dir = v;
    if (const char* v = getenv("D1_BACKEND")) s.backend = v;
    if (const char* v = getenv("D1_ACCOUNT")) s.account = v;
    if (const char* v = getenv("D1_BYPASS")) s.bypass = v;
    if (const char* v = getenv("D1_RENDER_RESOLUTION")) std::sscanf(v, "%dx%d", &s.render_width, &s.render_height);
    if (s.render_width < 640 || s.render_height < 360 || s.render_width > 7680 || s.render_height > 4320) {
        log("settings: render_resolution %dx%d out of range; using 1920x1080", s.render_width, s.render_height);
        s.render_width = 1920, s.render_height = 1080;
    }
    if (const char* v = getenv("D1_WINDOW_SIZE")) std::sscanf(v, "%dx%d", &s.window_width, &s.window_height);
    if (const char* v = getenv("D1_FULLSCREEN")) s.screen = screen_of(v);
    if (const char* v = getenv("D1_REFRESH_RATE")) s.refresh_rate = std::max(0, std::atoi(v));
    if (const char* v = getenv("D1_VSYNC")) s.vsync = v;
    if (const char* v = getenv("D1_HDR")) s.hdr = std::string(v) != "off";
    if (const char* v = getenv("D1_LOW_LATENCY")) s.low_latency = v;
    if (const char* v = getenv("D1_LATE_LATCH")) s.late_latch = late_latch_of(v);
    if (const char* v = getenv("D1_FPS")) s.fps = std::atoi(v);
    if (const char* v = getenv("D1_TICK_RATE")) s.tick_rate = std::atoi(v);
    if (s.fps < 0) s.fps = 0;
    if (s.tick_rate < 30 || s.tick_rate > 1000) {
        log("settings: tick_rate %d out of range (30-1000); using 120", s.tick_rate);
        s.tick_rate = 120;
    }
    if (const char* v = getenv("D1_FOV")) s.fov = static_cast<float>(std::atof(v));
    if (const char* v = getenv("D1_OVERLAY")) s.overlay = truthy(v);
    if (const char* v = getenv("D1_VOICE_CHAT")) s.voice_chat = v;
    if (const char* v = getenv("D1_MOTION_BLUR")) s.motion_blur = truthy(v);
    if (const char* v = getenv("D1_DISCORD")) s.discord = truthy(v);
    if (const char* v = getenv("D1_DISCORD_APP_ID")) s.discord_app_id = v;
    if (const char* v = getenv("D1_NAME")) s.name = v;
    else if (!s.account.empty() && s.name.rfind("Guardian", 0) == 0 && s.name.find_first_not_of("0123456789", 8) == std::string::npos)
        s.name = s.account;  // (nobody chose that name: the account's own)
    if (const char* v = getenv("D1_LANGUAGE")) s.language = v;
    if (const char* v = getenv("D1_PROMPTS")) s.prompts = v;
    if (const char* v = getenv("D1_AIM")) s.aim_toggle = std::string(v) == "toggle";
    finish_mouse_settings(s.mouse);
    set_mouse_settings(s.mouse, file_time);
    {
        bool ok = s.name.size() >= 3 && s.name.size() <= 16;
        for (char c : s.name) ok &= std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
        if (!ok) {
            log("settings: name '%s' is not a valid online id (3-16 of A-Z a-z 0-9 - _); using Guardian", s.name.c_str());
            s.name = "Guardian";
        }
    }
    log("settings: name %s", s.name.c_str());
    log("settings: render resolution %dx%d", s.render_width, s.render_height);
    log("settings: %s (game %s, backend %s, window %dx%d%s, vsync %s, fps %s, tick %d, fov %.1f, discord %s)", g_path.c_str(), s.game_dir.c_str(), s.backend.c_str(), s.window_width,
        s.window_height, s.screen == Settings::Screen::kExclusive ? " exclusive fullscreen" : s.screen == Settings::Screen::kBorderless ? " borderless" : "", s.vsync.c_str(),
        s.fps ? std::to_string(s.fps).c_str() : "unlimited", s.tick_rate, s.fov,
        !s.discord ? "off" : s.discord_app_id.empty() ? "no app id" : "on");
}

// ---- the settings panel's changes
static std::map<std::string, std::string> g_changed;  // since the file was written
static std::map<std::string, std::string> g_later;    // for the next start
static std::string number_text(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.4f", v);
    std::string s = b;
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}
std::string running_setting_text(const std::string& key) {
    const Settings& s = g_settings;
    const MouseSettings m = mouse_settings();
    if (key == "fullscreen") return s.screen == Settings::Screen::kExclusive ? "exclusive" : s.screen == Settings::Screen::kBorderless ? "borderless" : "window";
    if (key == "refresh_rate") return std::to_string(s.refresh_rate);
    if (key == "render_resolution") return std::to_string(s.render_width) + "x" + std::to_string(s.render_height);
    if (key == "vsync") return s.vsync;
    if (key == "hdr") return s.hdr ? "auto" : "off";
    if (key == "low_latency") return s.low_latency;
    if (key == "late_latch") return s.late_latch == 0 ? "off" : s.late_latch == 1 ? "cpu" : "gpu";
    if (key == "fps") return std::to_string(s.fps);
    if (key == "fov") return number_text(double(s.fov));
    if (key == "sensitivity") return number_text(m.sensitivity);
    if (key == "ads_sensitivity") return number_text(m.ads);
    if (key == "mouse_vertical") return number_text(m.vertical);
    if (key == "mouse_zoom_scale") return number_text(m.zoom_scale);
    if (key == "mouse_invert") return m.invert ? "true" : "false";
    if (key == "aim") return s.aim_toggle ? "toggle" : "hold";
    if (key == "tick_rate") return std::to_string(s.tick_rate);
    if (key == "motion_blur") return s.motion_blur ? "true" : "false";
    if (key == "overlay") return s.overlay ? "true" : "false";
    return {};
}
std::string setting_text(const std::string& key) {
    const auto later = g_later.find(key);
    return later != g_later.end() ? later->second : running_setting_text(key);
}
void change_setting(const std::string& key, const std::string& value) {
    g_changed[key] = value;
    log("settings: %s = %s (the settings panel)", key.c_str(), value.c_str());
    if (key == "render_resolution" || key == "tick_rate") {  // (sizes and constants the engine was set up with)
        g_later[key] = value;
        return;
    }
    // (read by the game's threads: whole values, or under the lock)
    if (key == "fps") return __atomic_store_n(&g_settings.fps, std::max(0, std::atoi(value.c_str())), __ATOMIC_RELAXED);
    if (key == "fov") {
        float fov = float(std::atof(value.c_str()));
        return __atomic_store(&g_settings.fov, &fov, __ATOMIC_RELAXED);
    }
    if (key == "aim") return __atomic_store_n(&g_settings.aim_toggle, value == "toggle", __ATOMIC_RELAXED);
    std::lock_guard lock(g_mouse_mutex);
    if (!apply_mouse_setting(g_mouse, key, value)) {
        apply_setting(key, value);
        return;
    }
    if (key == "sensitivity" && g_mouse.cm_per_360 > 0) g_mouse.cm_per_360 = 0, g_changed["cm_per_360"] = "0";  // (it would set it again)
}
std::string with_setting(const std::string& file, const std::string& key, const std::string& value) {
    size_t from = std::string::npos, to = 0, line_end = 0;  // the value's place on the last line that sets it
    for (size_t at = 0; at < file.size();) {
        const size_t end = std::min(file.find('\n', at), file.size());
        std::string_view line(file.data() + at, end - at);
        line = line.substr(0, line.find('#'));
        const size_t eq = line.find('=');
        if (eq != std::string_view::npos) {
            const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
            size_t a = 0, b = eq;
            while (a < b && space(line[a])) ++a;
            while (b > a && space(line[b - 1])) --b;
            if (line.substr(a, b - a) == key) {
                size_t v = eq + 1, e = line.size();
                while (v < e && space(line[v])) ++v;
                while (e > v && space(line[e - 1])) --e;
                from = at + v, to = at + e, line_end = at + line.size();
            }
        }
        at = end + 1;
    }
    if (from == std::string::npos) {
        const bool crlf = file.find("\r\n") != std::string::npos;
        const std::string nl = crlf ? "\r\n" : "\n";
        return file + (file.empty() || file.back() == '\n' ? "" : nl) + key + " = " + value + nl;
    }
    // (the comment after it stays in its column where there is room)
    const bool comment = line_end < file.size() && file[line_end] == '#';
    size_t gap = line_end - to;
    const size_t was = to - from;
    if (comment) gap = value.size() < was + gap ? was + gap - value.size() : 1;
    return file.substr(0, from) + value + (comment ? std::string(gap, ' ') : file.substr(to, line_end - to)) + file.substr(line_end);
}
// (beside it first: a write that fails leaves the player's file whole)
static bool replace_file(const std::string& text) {
    std::error_code ec;
    const std::string beside = g_path + ".new";
    if (std::ofstream out(beside, std::ios::binary); !(out << text << std::flush)) ec = std::make_error_code(std::errc::io_error);
    if (!ec) std::filesystem::rename(beside, g_path, ec);
    if (std::error_code none; ec) std::filesystem::remove(beside, none);
    return !ec;
}
void save_settings() {
    if (g_changed.empty()) return;
    std::ifstream in(g_path, std::ios::binary);
    if (!in) return log("settings: %s can't be read: the panel's changes are not saved", g_path.c_str());
    std::string text(std::istreambuf_iterator<char>(in), {});
    in.close();
    for (const auto& [key, value] : g_changed) text = with_setting(text, key, value);
    if (!replace_file(text)) return log("settings: %s can't be written: the panel's changes are not saved", g_path.c_str());
    log("settings: %d changed settings saved to %s", int(g_changed.size()), g_path.c_str());
    g_changed.clear();
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(g_path, ec);
    std::lock_guard lock(g_mouse_mutex);
    if (!ec) g_mouse_file_time = time;  // (its own write: nothing to read again)
}

namespace render {
int64_t frame_period_us() {
    const int fps = __atomic_load_n(&settings().fps, __ATOMIC_RELAXED);
    return fps > 0 ? (1000000 + fps / 2) / fps : 0;
}
}  // namespace render

}  // namespace d1
