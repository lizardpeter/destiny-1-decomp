// User settings: d1-native.cfg next to the executable (created with defaults on first run),
// overridden by environment variables for quick experiments.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace d1 {

// Mouse look. Sensitivity is on the Destiny 2 / Modern Warfare (2019) scale: 1.0 = 0.0066 degrees per mouse count
// (1.5 at 3200 DPI = 28.9 cm per 360).
struct MouseSettings {
    double sensitivity = 1.5;
    double vertical = 1.0;    // vertical sensitivity as a multiple of horizontal
    double ads = 1.0;         // multiplies the sensitivity while aiming down sights
    double zoom_scale = 1.0;  // how much aiming down sights slows the mouse: 1 the game's own, 0 not at all
    bool invert = false;
    double dpi = 0.0;         // the mouse's DPI, 0 unknown: for cm per 360
    double cm_per_360 = 0.0;  // with dpi: sets the sensitivity (0: sensitivity is used)
};
struct Settings {
    float fov = 72.0f;
    // game files: the installed 01.33 game (eboot.bin, sce_module/, packages/), only ever
    // read. Relative paths are relative to the executable's folder.
    std::string game_dir = "game";
    // the player's name: the PSN online id and console user name the game sees (3-16 of
    // A-Z a-z 0-9 - _)
    std::string name = "Guardian";
    // the game's language: "auto" (the PC's), or one by name ("french") or tag ("fr"). English if its files aren't installed.
    std::string language = "auto";
    // backend: "local" starts d1-backend from the executable's folder; "off" plays without
    // one; anything else is the host name or address of a backend server.
    std::string backend = "local";
    // account: empty plays the player's own account (data/backend). A name plays the account
    // in accounts/<name> beside the executable (a saved Bungie.net account, imported by the
    // backend on first use) from its own folder data/backend-<name>.
    std::string account;
    // research hooks needed to get past sign-in for now (see README)
    std::string bypass = "prereq,transport,localres,profile";
    // internal render resolution (the game's own render targets; 1920x1080 on the console)
    int render_width = 1920;
    int render_height = 1080;
    // window
    int window_width = 1280;
    int window_height = 720;
    // the screen: a window, all of the desktop without a mode change (borderless), or the display to itself (exclusive)
    enum class Screen { kWindow, kBorderless, kExclusive } screen = Screen::kBorderless;
    int refresh_rate = 0;  // exclusive fullscreen's, in Hz; 0: the highest at the desktop's resolution
    // "on" (vsync, Fifo), "off" (Mailbox: no vsync wait, no tearing), "off-tearing" (Immediate)
    std::string vsync = "off-tearing";
    // voice chat: "push_to_talk" (bind_push_to_talk), "open" (the microphone is always heard) or "off"
    std::string voice_chat = "push_to_talk";
    // stats overlay (stats_overlay.h) shown at start; F3 switches it in the game
    bool overlay = false;
    // a picture in HDR10 for a display in HDR (fullscreen); else it goes through the desktop
    bool hdr = true;
    // what keeps frames from waiting in line for the GPU: "auto", "off", "built-in", "reflex", "reflex-boost", "anti-lag"
    std::string low_latency = "auto";
    // the mouse of the last moment in the camera: 0 off, 1 as the camera is made, 2 also by the GPU before it draws
    int late_latch = 2;
    // frame-rate cap (the enhanced main loop's frame pacing); 0 = unlimited
    int fps = 0;
    // simulation ticks per second (the console's 30 until the systems tuned for 30 are fixed)
    int tick_rate = 120;
    // Discord Rich Presence
    bool motion_blur = false;
    bool discord = true;
    std::string discord_app_id = "1559335126528426075";  // the "Destiny" Discord application
    // copy the game's own log messages into d1-native.log
    bool game_log = true;
    MouseSettings mouse;  // as loaded; mouse_settings() has the current ones
    // aim down sights: false = hold the aim key, true = press to aim, press again to stop
    bool aim_toggle = false;
    // button prompts: "auto" (key names while on keyboard and mouse, glyphs on a controller),
    // "keyboard" or "controller"
    std::string prompts = "auto";
    // key bindings: "bind_<action> = <key>, <key>" lines, in file order (frontend_sdl.cpp
    // has the actions and the PC defaults; an action listed here replaces its defaults)
    std::vector<std::pair<std::string, std::string>> binds;
};

void load_settings(const std::string& path);
// The mouse's settings now: the file's mouse lines are read again when the window gets the focus back and the file
// has changed (reload_mouse_settings), so they can be tuned without a restart.
MouseSettings mouse_settings();
void reload_mouse_settings();
const Settings& settings();
std::string settings_path();
// The settings panel's (settings_menu.h): a setting's text as the file has or will have it, and as the game runs with it
// (they differ for what takes effect at the next start); a change, in effect at once where it can be, in the file with
// save_settings. The window's thread.
std::string setting_text(const std::string& key);
std::string running_setting_text(const std::string& key);
void change_setting(const std::string& key, const std::string& value);
void save_settings();  // (nothing changed: nothing written)
// `file` with `key = value`: on the line that sets it, whose comment stays, else on one of its own at the end.
std::string with_setting(const std::string& file, const std::string& key, const std::string& value);

}  // namespace d1
