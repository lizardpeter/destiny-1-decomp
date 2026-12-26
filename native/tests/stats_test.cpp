// The stats overlay's numbers (frame_stats.h) and picture (stats_panel.h). With a folder: a panel, for a look.
#include <cmath>
#include <cstdio>
#include <fstream>

#include "../src/frame_intervals.h"
#include "../src/stats_panel.h"

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1
using namespace d1;
static int g_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(++g_failed, std::printf("line %d: %s\n", __LINE__, #x)))
static bool near(double a, double b, double by = 0.01) { return std::fabs(a - b) <= by; }

int main(int argc, char** argv) {
    frame_latency::IntervalWindow intervals;
    CHECK(intervals.take().fps() == 0);
    intervals.add(0, 3);
    auto first = intervals.take();
    CHECK(first.starts.count == 0 && first.ready.count == 1 && first.ready.p99 == 3);
    double time = 0;
    for (int i = 100; i > 0; --i) {
        time += i;
        intervals.add(time, time + 5);
    }
    auto window = intervals.take();
    CHECK(window.starts.count == 100 && near(window.starts.mean, 50.5));
    CHECK(window.starts.p50 == 50 && window.starts.p95 == 95 && window.starts.p99 == 99);
    CHECK(near(window.fps(), 1000.0 / 50.5) && window.ready.count == 100 && window.ready.p99 == 5);
    intervals.gap();
    intervals.add(time + 500, time + 499);  // unmatched ready timestamp
    intervals.add(time + 510, time + 513);
    window = intervals.take();
    CHECK(window.starts.count == 1 && window.fps() == 100 && window.starts.p99 == 10);
    CHECK(window.ready.count == 1 && window.ready.mean == 3 && intervals.take().starts.count == 0);

    FrameHistory h;
    CHECK(!h.summary(0).any && h.summary(0).times.empty());
    h.add({100, 5, 3});
    CHECK(!h.summary(100).any);
    h.add({3100, 7, 4});  // 0.3 fps
    FrameSummary s = h.summary(3200);
    CHECK(s.any && near(s.frame, 3000) && near(s.fps, 1.0 / 3, 0.001) && near(s.worst, 3000) && near(s.delay, 7) && near(s.gpu, 4));
    CHECK(h.summary(5099).any && !h.summary(5101).any);

    FrameHistory even;  // 10 s at 100 fps, then a second at 200 with another delay
    double t = 0;
    for (int i = 0; i < 1000; ++i) even.add({t += 10, 20, 8});
    CHECK(near(even.summary(t).fps, 100) && near(even.summary(t).worst, 10));
    for (int i = 0; i < 200; ++i) even.add({t += 5, 12, 4});
    s = even.summary(t);
    CHECK(near(s.fps, 200) && near(s.frame, 5) && near(s.delay, 12) && near(s.gpu, 4) && near(s.worst, 10));
    CHECK(s.times.size() == FrameHistory::kTimes && near(s.times.back(), 5) && near(s.times.front(), 5));

    FrameHistory stutter;  // one frame in 50 takes 50 ms
    t = 0;
    for (int i = 0; i < 2000; ++i) stutter.add({t += i % 50 ? 8 : 50, 10, 5});
    s = stutter.summary(t);
    CHECK(near(s.worst, 50) && s.fps > 100 && s.fps < 125);

    CHECK(stats_graph_top({5, 6}) == 33.4f && stats_graph_top({5, 80}) == 80 && stats_graph_top({5000}) == 1000);
    const StatsText none = stats_text({}, 0, -1, "a", "b", "c", "d");
    CHECK(none.big == "- fps" && none.lines[0].second == "-" && none.lines[3].second == "still" && none.lines[4].second == "none");
    s = even.summary(11000);
    const StatsText text = stats_text(s, 7996.4, 8.04, "1920x1080 in 2560x1440", "off, may tear", "built in", "NVIDIA GeForce RTX 4090 with a very long name");
    CHECK(text.big == "200 fps" && text.lines[0].second == "5.0 ms, 1% over 10.0" && text.lines[1].second == "12.0 ms");
    CHECK(text.lines[3].second == "7996 reports/s" && text.lines[4].second == "8.0 ms" && text.lines[7].second == "built in" && text.lines[8].second.size() == 34);
    for (double scale : {0.5, 0.667, 1.0, 1.333, 2.0, 4.0}) {
        const auto a = stats_panel(text, s.times, scale), b = stats_panel(none, {}, scale);
        CHECK(a->pixels_w == b->pixels_w && a->pixels_h == b->pixels_h && a->rgba.size() == size_t(a->pixels_w) * a->pixels_h * 4);
        bool opaque = true;
        for (size_t i = 3; i < a->rgba.size(); i += 4) opaque &= a->rgba[i] == 255;
        CHECK(opaque);
    }
    using namespace d1::ng;
    Notices n;
    CHECK(!n.panel());
    const auto p = std::make_shared<Notice>();
    n.panel(p);
    CHECK(n.panel() == p && !n.now({}).notice);
    CHECK(notice_place(400, 104, 1, 1920, 1080, 326).y == 366 && notice_place(400, 104, 1, 1920, 1080).y == 40);
    CHECK(notice_place(400, 104, 1, 1920, 1080, 5000).w == 0);
    if (argc > 1) {
        std::vector<float> times;
        for (int i = 0; i < 200; ++i) times.push_back(i % 61 == 7 ? 41.f : i % 23 == 5 ? 22.f : 6.4f + float(i % 5) * 0.3f);
        s.fps = 144, s.frame = 6.9, s.worst = 22.4, s.delay = 11.8, s.gpu = 5.6;
        const auto a = stats_panel(stats_text(s, 7996, 8.04, "1920x1080 in 2560x1440", "off, may tear", "built in", "NVIDIA GeForce RTX 4090"), times, 1.333);
        std::ofstream f(argv[1], std::ios::binary);
        f << "P7\nWIDTH " << a->pixels_w << "\nHEIGHT " << a->pixels_h << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
        f.write(reinterpret_cast<const char*>(a->rgba.data()), std::streamsize(a->rgba.size()));
    }
    std::printf(g_failed ? "%d failed\n" : "stats: all passed\n", g_failed);
    return g_failed != 0;
}
