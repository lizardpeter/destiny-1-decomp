// The settings panel (F1): the port's own settings, changed while the game runs. This file is what it holds, how it is
// moved about in, and its picture; the window opens it and hands it the input (frontend_sdl.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../gfx/backend/display_notice.h"
#include "../gfx/backend/low_latency_mode.h"
#include "os.h"

namespace d1 {

struct MenuItem {
    std::string key, label;  // the settings file's name for it, and the player's
    std::string help;
    std::vector<std::pair<std::string, std::string>> choices;  // value, what it is called; empty: a number
    double low = 0, high = 0, step = 0;                        // (a number's)
    int digits = 0;
    bool restart = false;  // takes effect the next time the game starts
    std::string value, before;  // as in the file; before: what the running game has

    std::string shown() const {
        for (const auto& [v, name] : choices)
            if (v == value) return name;
        return value;
    }
    // One further (+1) or back; fine: a number's smallest step. False: it is at its end.
    bool change(int by, bool fine) {
        std::string next = value;
        if (!choices.empty()) {
            int at = 0;
            for (int i = 0; i < int(choices.size()); ++i)
                if (choices[size_t(i)].first == value) at = i;
            next = choices[size_t(std::clamp(at + by, 0, int(choices.size()) - 1))].first;
        } else {
            const double least = std::pow(10.0, -digits), by_much = fine ? least : step;
            const double now = std::atof(value.c_str());
            // (a step lands on whole steps: 1.53 goes to 1.55)
            double v = fine ? now + by * least : by > 0 ? (std::floor(now / by_much + 1e-6) + 1) * by_much : (std::ceil(now / by_much - 1e-6) - 1) * by_much;
            v = std::clamp(v, std::min(low, now), std::max(high, now));
            if (std::abs(v - now) < least / 2) return false;
            char b[32];
            std::snprintf(b, sizeof b, "%.*f", digits, v);
            next = b;
        }
        if (next == value) return false;
        value = next;
        return true;
    }
    // A choice that isn't one of ours (the player's own in the file) stays one.
    void take(const std::string& now) {
        value = before = now;
        if (choices.empty()) return;
        for (const auto& c : choices)
            if (c.first == now) return;
        const double n = std::atof(now.c_str());
        auto at = choices.begin();
        while (at != choices.end() && !(at->first == "0") && std::atof(at->first.c_str()) < n) ++at;
        if (at != choices.end() && at->first == "0") {
            ++at;
            while (at != choices.end() && std::atof(at->first.c_str()) < n) ++at;
        }
        choices.insert(at, {now, now});
    }
};

class SettingsMenu {
public:
    static constexpr int kWidth = 900, kTop = 74, kRow = 38, kFoot = 92, kEdge = 26;  // (in a window 1920 by 1080)
    std::vector<MenuItem> items;
    int chosen = 0;

    int height() const { return kTop + int(items.size()) * kRow + kFoot; }
    void move(int by) {
        if (!items.empty()) chosen = (chosen + by % int(items.size()) + int(items.size())) % int(items.size());
    }
    bool change(int by, bool fine) { return !items.empty() && items[size_t(chosen)].change(by, fine); }

    // Where the pointer is, in a window ww by wh: the row under it (-1: none) and which half of its value (-1, +1; 0: neither).
    struct Hit { int row = -1, side = 0; bool inside = false; };
    Hit hit(int x, int y, uint32_t ww, uint32_t wh) const {
        const ng::NoticePlace p = ng::sheet_place(kWidth, uint32_t(height()), ww, wh);
        Hit h;
        if (!p.w || x < p.x || y < p.y || x >= p.x + int(p.w) || y >= p.y + int(p.h)) return h;
        h.inside = true;
        const double s = double(p.w) / kWidth, u = (x - p.x) / s, v = (y - p.y) / s;
        const int row = int((v - kTop) / kRow);
        if (v < kTop || row >= int(items.size())) return h;
        h.row = row;
        if (u >= kValue) h.side = u < (kValue + kWidth - kEdge) / 2.0 ? -1 : 1;
        return h;
    }

    std::shared_ptr<ng::Notice> picture(double scale) const {
        const auto px = [&](double v) { return int(v * scale + 0.5); };
        auto n = std::make_shared<ng::Notice>();
        const int w = px(kWidth), h = px(height());
        n->w = kWidth, n->h = uint32_t(height()), n->pixels_w = uint32_t(w), n->pixels_h = uint32_t(h);
        n->rgba.resize(size_t(w) * size_t(h) * 4);
        struct Colour { uint8_t c[3]; };
        constexpr Colour kBack{{0x14, 0x17, 0x1c}}, kField{{0x26, 0x2d, 0x36}}, kLine{{0x33, 0x3b, 0x46}}, kGrey{{0x9a, 0xa4, 0xb0}},
            kWhite{{0xf2, 0xf4, 0xf6}}, kMark{{0x5c, 0xc8, 0x8f}}, kLater{{0xe8, 0xb2, 0x4a}};
        const auto put = [&](int x, int y, const Colour& c, int alpha) {
            if (x < 0 || y < 0 || x >= w || y >= h) return;
            uint8_t* const to = &n->rgba[(size_t(y) * size_t(w) + size_t(x)) * 4];
            for (int i = 0; i < 3; ++i) to[i] = uint8_t((c.c[i] * alpha + to[i] * (255 - alpha) + 127) / 255);
            to[3] = 255;
        };
        const auto fill = [&](int x0, int y0, int x1, int y1, const Colour& c) {
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) put(x, y, c, 255);
        };
        enum Side { kLeft, kCentre, kRight };
        const auto text = [&](const std::string& s, int x, int y, int size, bool bold, const Colour& c, Side side) {
            const os::TextPicture p = os::text_picture(s, size, bold);
            if (side == kRight) x -= p.w;
            if (side == kCentre) x -= p.w / 2;
            for (int v = 0; v < p.h; ++v)
                for (int u = 0; u < p.w; ++u) put(x + u, y + v, c, p.coverage[size_t(v) * size_t(p.w) + size_t(u)]);
        };
        fill(0, 0, w, h, kBack);
        text("Settings", px(kEdge), px(16), px(30), true, kWhite, kLeft);
        text("F1 or Esc closes", w - px(kEdge), px(26), px(16), false, kGrey, kRight);
        bool later = false;
        for (size_t i = 0; i < items.size(); ++i) {
            const MenuItem& m = items[i];
            const int y = px(kTop + int(i) * kRow);
            const bool on = int(i) == chosen, changed = m.restart && m.value != m.before;
            later |= changed;
            if (on) fill(px(kEdge - 12), y, w - px(kEdge - 12), y + px(kRow - 3), kField), fill(px(kEdge - 12), y, px(kEdge - 9), y + px(kRow - 3), kMark);
            text(m.label, px(kEdge), y + px(7), px(18), false, on ? kWhite : kGrey, kLeft);
            const int from = px(kValue), to = w - px(kEdge), mid = (from + to) / 2;
            text(m.shown(), mid, y + px(7), px(18), on, changed ? kLater : kWhite, kCentre);
            if (on) text("<", from, y + px(7), px(18), true, kMark, kLeft), text(">", to, y + px(7), px(18), true, kMark, kRight);
        }
        const int foot = px(height() - kFoot);
        fill(px(kEdge), foot + px(8), w - px(kEdge), foot + px(8) + std::max(1, px(1)), kLine);
        if (!items.empty()) text(items[size_t(chosen)].help, px(kEdge), foot + px(20), px(16), false, kGrey, kLeft);
        if (later) text("What is in yellow takes effect the next time the game starts.", px(kEdge), foot + px(48), px(16), false, kLater, kLeft);
        else text("Arrow keys or the mouse. Hold Shift for smaller steps. Changes are saved to d1-native.cfg.", px(kEdge), foot + px(48), px(16), false, kGrey, kLeft);
        return n;
    }

private:
    static constexpr int kValue = 520;  // where the values begin
};

// The panel's rows. rates: the display's refresh rates, highest first; desktop: its size ("2560x1440", empty: unknown);
// value: a setting's text, as in the file; running: as the game runs with it; reflex, anti_lag: whether the GPU has them.
inline SettingsMenu settings_menu(const std::vector<int>& rates, const std::string& desktop, const std::function<std::string(const std::string&)>& value,
                                  const std::function<std::string(const std::string&)>& running,
                                  nb::LowLatencyFound has = {}) {
    SettingsMenu menu;
    const auto choice = [&](const char* key, const char* label, const char* help, std::vector<std::pair<std::string, std::string>> choices, bool restart = false) {
        MenuItem m;
        m.key = key, m.label = label, m.help = help, m.choices = std::move(choices), m.restart = restart;
        m.take(value(key));
        m.before = running(key);
        menu.items.push_back(std::move(m));
    };
    const auto number = [&](const char* key, const char* label, const char* help, double low, double high, double step, int digits) {
        MenuItem m;
        m.key = key, m.label = label, m.help = help, m.low = low, m.high = high, m.step = step, m.digits = digits;
        m.take(value(key));
        menu.items.push_back(std::move(m));
    };
    choice("fullscreen", "Screen", "Exclusive gives the game the display to itself, at the refresh rate below.",
           {{"window", "Window"}, {"borderless", "Borderless fullscreen"}, {"exclusive", "Exclusive fullscreen"}});
    std::vector<std::pair<std::string, std::string>> list = {{"0", rates.empty() ? "Highest" : "Highest (" + std::to_string(rates[0]) + " Hz)"}};
    for (auto r = rates.rbegin(); r != rates.rend(); ++r) list.push_back({std::to_string(*r), std::to_string(*r) + " Hz"});
    choice("refresh_rate", "Refresh rate", "Used in exclusive fullscreen only.", list);
#ifndef D1_DX12  // (Direct3D 12 shows its frames through DXGI, which keeps a display in HDR)
    choice("hdr", "HDR display", "Fullscreen on a display in HDR. Automatic: an HDR picture as bright as the desktop's.", {{"auto", "Automatic"}, {"off", "Through the desktop"}});
#endif
    list.clear();
    std::vector<std::pair<int, int>> sizes = {{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}, {5120, 1440}, {5120, 2880}, {7680, 4320}};
    for (const std::string& also : {desktop, value("render_resolution")}) {
        std::pair<int, int> s{0, 0};
        if (std::sscanf(also.c_str(), "%dx%d", &s.first, &s.second) == 2 && std::find(sizes.begin(), sizes.end(), s) == sizes.end()) sizes.push_back(s);
    }
    std::sort(sizes.begin(), sizes.end(), [](auto a, auto b) { return int64_t(a.first) * a.second < int64_t(b.first) * b.second; });
    for (auto [w, h] : sizes) {
        const std::string s = std::to_string(w) + "x" + std::to_string(h);
        list.push_back({s, s == desktop ? s + " (your display)" : s});
    }
    choice("render_resolution", "Render resolution", "The size the game draws at. Higher is sharper and harder on the graphics card.", list, true);
    choice("vsync", "V-sync", "Off is the fastest to respond. Without tearing shows the newest frame at each refresh.",
           {{"off-tearing", "Off"}, {"off", "Off, without tearing"}, {"on", "On"}});
    list = {{"auto", "Automatic (built in)"}, {"off", "Off"}, {"built-in", "Built in"}};
    if (has.reflex) list.push_back({"reflex", "NVIDIA Reflex"}), list.push_back({"reflex-boost", "NVIDIA Reflex + Boost"});
    if (has.anti_lag) list.push_back({"anti-lag", "AMD Anti-Lag 2"});
    if (has.xell) list.push_back({"xell", "Intel Xe Low Latency"});
    choice("low_latency", "Low latency mode", "Keeps frames from waiting in line for the graphics card with old input.", list);
    choice("late_latch", "Late latch", "Turns the finished camera by the mouse's newest movement, last thing before it is drawn.",
           {{"off", "Off"}, {"cpu", "On the processor"}, {"gpu", "On the graphics card"}});
    list = {{"0", "Unlimited"}};
    for (int f : {30, 60, 72, 90, 117, 120, 138, 141, 144, 160, 165, 180, 224, 237, 240, 300, 354, 360, 480}) list.push_back({std::to_string(f), std::to_string(f)});
    choice("fps", "Frame rate limit", "With G-Sync or FreeSync, a few below the refresh rate avoids tearing.", list);
    choice("motion_blur", "Motion blur", "The console's blur towards the edges while the view turns.", {{"false", "Off"}, {"true", "On"}});
    number("fov", "Field of view", "In degrees; the console's is 72.", 60, 120, 1, 0);
    number("sensitivity", "Mouse sensitivity", "The same scale as Destiny 2 and Modern Warfare 2019 on the PC.", 0.05, 20, 0.05, 2);
    number("ads_sensitivity", "Aiming sensitivity", "Multiplies the sensitivity while you aim down sights.", 0.1, 5, 0.05, 2);
    number("mouse_vertical", "Vertical sensitivity", "As a multiple of the horizontal.", 0.1, 5, 0.05, 2);
    number("mouse_zoom_scale", "Zoom slows the mouse", "1: as the game does while aiming. 0: not at all.", 0, 1, 0.1, 2);
    choice("mouse_invert", "Invert the mouse", "Pushing the mouse forward looks down.", {{"false", "Off"}, {"true", "On"}});
    choice("aim", "Aim down sights", "", {{"hold", "Hold the key"}, {"toggle", "Press on, press off"}});
    choice("tick_rate", "World updates a second", "How often the world moves on. Lower it if the processor can't keep up.",
           {{"30", "30 (console)"}, {"60", "60"}, {"120", "120"}, {"240", "240"}}, true);
    choice("overlay", "Stats overlay", "Frame rate, frame times and delays in the corner (F3).", {{"false", "Off"}, {"true", "On"}});
    return menu;
}

}  // namespace d1
