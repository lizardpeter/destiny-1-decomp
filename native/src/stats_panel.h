// The stats overlay's picture: lines of a label and a value, and a graph of the frame times, on a dark panel.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../gfx/backend/display_notice.h"
#include "frame_stats.h"
#include "os.h"

namespace d1 {
struct StatsText {
    std::string big;                                         // the frame rate
    std::vector<std::pair<std::string, std::string>> lines;  // label, value
};
// What the numbers are called. mouse: reports a second (0: it doesn't move); audio: ms, negative: none.
inline StatsText stats_text(const FrameSummary& f, double mouse, double audio, const std::string& output, const std::string& vsync,
                            const std::string& latency, const std::string& gpu) {
    const auto say = [](const char* format, auto... v) {
        char b[96];
        std::snprintf(b, sizeof b, format, v...);
        return std::string(b);
    };
    StatsText t;
    t.big = f.any ? say(f.fps < 9.95 ? "%.1f fps" : "%.0f fps", f.fps) : "- fps";
    t.lines = {
        {"Frame time", f.any ? say("%.1f ms, 1%% over %.1f", f.frame, f.worst) : "-"},
        {"Input to GPU done", f.any ? say("%.1f ms", f.delay) : "-"},
        {"GPU per frame", f.any ? say("%.1f ms", f.gpu) : "-"},
        {"Mouse", mouse > 0 ? say("%.0f reports/s", mouse) : "still"},
        {"Sound output", audio >= 0 ? say("%.1f ms", audio) : "none"},
        {"Picture", output},
        {"V-sync", vsync},
        {"Low latency", latency},
        {"GPU", gpu.size() > 34 ? gpu.substr(0, 33) + "." : gpu},
    };
    return t;
}
// The graph's full height in ms: 1/30 s, or more when frames take longer.
inline float stats_graph_top(const std::vector<float>& times) {
    float top = 33.4f;
    for (float t : times) top = std::max(top, std::min(t, 1000.0f));
    return top;
}
// Always the same size for a scale (ng::notice_scale).
inline std::shared_ptr<ng::Notice> stats_panel(const StatsText& t, const std::vector<float>& times, double scale) {
    const auto px = [&](double v) { return std::max(1, int(v * scale + 0.5)); };
    constexpr double kWidth = 400, kHeight = 332, kEdge = 14, kGraph = 64;
    auto n = std::make_shared<ng::Notice>();
    const int w = px(kWidth), h = px(kHeight);
    n->w = uint32_t(kWidth), n->h = uint32_t(kHeight), n->pixels_w = uint32_t(w), n->pixels_h = uint32_t(h);
    n->rgba.resize(size_t(w) * size_t(h) * 4);
    struct Colour {
        uint8_t c[3];
    };
    constexpr Colour kBack{{0x14, 0x17, 0x1c}}, kField{{0x1f, 0x24, 0x2b}}, kGrey{{0x9a, 0xa4, 0xb0}}, kWhite{{0xf2, 0xf4, 0xf6}};
    constexpr Colour kGood{{0x5c, 0xc8, 0x8f}}, kSlow{{0xe8, 0xb2, 0x4a}}, kBad{{0xe8, 0x62, 0x5a}};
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
    const auto text = [&](const std::string& s, int x, int y, int size, bool bold, const Colour& c, bool right) {
        const os::TextPicture p = os::text_picture(s, size, bold);
        if (right) x -= p.w;
        for (int v = 0; v < p.h; ++v)
            for (int u = 0; u < p.w; ++u) put(x + u, y + v, c, p.coverage[size_t(v) * size_t(p.w) + size_t(u)]);
    };
    fill(0, 0, w, h, kBack);
    const int left = px(kEdge), right = w - px(kEdge);
    text(t.big, left, px(8), px(30), true, kWhite, false);
    // the graph: a column a frame, the newest at the right; green up to 1/60 s, amber up to 1/30, red over
    const int y0 = px(50), y1 = px(50 + kGraph);
    fill(left, y0, right, y1, kField);
    const float top = stats_graph_top(times);
    const int width = right - left;
    for (int x = 0; x < width; ++x) {
        const size_t back = size_t(width - 1 - x) * FrameHistory::kTimes / size_t(width);
        if (back >= times.size()) continue;
        const float ms = times[times.size() - 1 - back];
        const int tall = std::clamp(int(std::lround(std::min(ms, top) / top * float(y1 - y0))), 1, y1 - y0);
        fill(left + x, y1 - tall, left + x + 1, y1, ms <= 16.8f ? kGood : ms <= 33.5f ? kSlow : kBad);
    }
    int y = px(50 + kGraph + 10);
    for (const auto& [label, value] : t.lines) {
        text(label, left, y, px(16), false, kGrey, false);
        text(value, right, y, px(16), false, kWhite, true);
        y += px(22);
    }
    return n;
}
}  // namespace d1
