// The late latch (gfx/backend/camera_latch.h): the turn comes from the mouse's totals when a scene's first list is handed
// over, within its limits, once for all its lists; the rows become the constants in place; with no turn nothing is written.
#include <cmath>
#include <cstdio>
#include <vector>

#include "backend/camera_latch.h"

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1
using namespace d1;

namespace {
int g_bad = 0;
void expect(bool ok, const char* what) {
    if (!ok) std::printf("FAILED: %s\n", what), ++g_bad;
}
bool near(float a, double b) { return std::fabs(double(a) - b) < 1e-5 * (1 + std::fabs(b)); }
int32_t g_x = 0, g_y = 0;
}  // namespace

int main() {
    constexpr size_t kConstants = 4096;
    alignas(16) static float constants[(kConstants + 1) * 4];
    static nb::CameraLatch latch;
    latch.open(uint64_t(constants), kConstants * 16);
    const auto mouse = [](int32_t x, int32_t y) { g_x = x, g_y = y; };
    // n constants from `at` (in vec4) for a list, each with its own polynomial.
    const auto fill = [&](uint32_t slot, const void* list, size_t at, uint32_t n) {
        std::vector<const float*> to(n);
        for (uint32_t i = 0; i < n; ++i) to[i] = constants + (at + i) * 4;
        nb::LatchRow* const r = latch.rows(slot, list, n, to.data());
        if (!r) return false;
        for (uint32_t i = 0; i < n; ++i)
            for (int c = 0; c < 4; ++c) {
                const float base = float(i) + 0.25f * float(c);
                constants[(at + i) * 4 + size_t(c)] = r[i].c[0][c] = base;
                r[i].c[1][c] = 2, r[i].c[2][c] = -3, r[i].c[3][c] = 5, r[i].c[4][c] = 7, r[i].c[5][c] = float(c);
            }
        return true;
    };
    const auto turned = [&](size_t at, uint32_t n, double y, double p) {
        for (uint32_t i = 0; i < n; ++i)
            for (int c = 0; c < 4; ++c) {
                const double base = i + 0.25 * c;
                if (!near(constants[(at + i) * 4 + size_t(c)], base + 2 * y - 3 * p + 5 * y * y + 7 * p * p + c * y * p)) return false;
            }
        return constants[(at + n) * 4] == 0;  // (and nothing after them)
    };
    constexpr size_t kEarly = 1000, kLate = kConstants - 3;
    int list_a, list_b;
    // no mouse: no turn
    uint32_t slot = latch.begin({{5, 5}, {1, 1}, {-1, -1}, {1, 1}});
    fill(slot, &list_a, kEarly, 1), latch.recorded(&list_a, 1), latch.apply(1);
    expect(turned(kEarly, 1, 0, 0), "without a mouse");
    latch.mouse_from([](int32_t& x, int32_t& y) { x = g_x, y = g_y; });
    // counts across the wrap; the totals move between the camera and the handing over, and again between two lists
    slot = latch.begin({{INT32_MAX - 9, 100}, {-0.001f, 0.002f}, {-0.1f, -0.1f}, {0.1f, 0.1f}});
    expect(fill(slot, &list_a, kEarly, 130) && fill(slot, &list_b, kLate, 3), "rows");
    latch.recorded(&list_a, 7), latch.recorded(&list_b, 8);
    mouse(int32_t(uint32_t(INT32_MAX) - 9 + 40), 110);
    latch.apply(7), latch.apply(9);
    mouse(5000, 5000);
    latch.apply(8);
    expect(turned(kEarly, 130, -0.04, 0.02), "the turn is what the mouse did");
    expect(turned(kLate, 3, -0.04, 0.02), "one turn a frame, and the memory's end");
    // limits
    mouse(1000000, -1000000);
    slot = latch.begin({{0, 0}, {0.001f, 0.001f}, {-0.05f, -0.02f}, {0.03f, 0.05f}});
    fill(slot, &list_a, kEarly, 4), constants[(kEarly + 4) * 4] = 0, latch.recorded(&list_a, 1), latch.apply(1);
    expect(turned(kEarly, 4, 0.03, -0.02), "the limits");
    // no turn: not written, whatever the row says; and a list only once
    mouse(3, 4);
    slot = latch.begin({{3, 4}, {0.001f, 0.001f}, {-1, -1}, {1, 1}});
    fill(slot, &list_a, kEarly, 1), constants[kEarly * 4] = 42, latch.recorded(&list_a, 2), latch.apply(2);
    expect(constants[kEarly * 4] == 42, "no turn, no write");
    // lists that come to nothing, and addresses that aren't constants
    mouse(50, 50);
    slot = latch.begin({{3, 4}, {0.001f, 0.001f}, {-1, -1}, {1, 1}});
    fill(slot, &list_a, kEarly, 1), latch.recorded(&list_a, UINT32_MAX);
    fill(slot, &list_b, kEarly, 1), latch.recorded(&list_b, 3), latch.dropped(3);
    constants[kEarly * 4] = 42, latch.apply(3);
    expect(constants[kEarly * 4] == 42, "dropped");
    const float elsewhere[4] = {};
    const float* const to = elsewhere;
    expect(!latch.rows(slot, &list_a, 1, &to), "not the constant memory");
    // the log's figures, and the usual wait: up at once, down slowly
    nb::latch_report();
    nb::latch_use().wait = 0.010f;
    float t[2];
    nb::LatchFrame f{{0, 0}, {0.01f, 0.01f}, {-0.1f, -0.1f}, {0.1f, 0.1f}, 1000};
    nb::latch_turn(f, 3, 4, t, 21000), nb::latch_turn(f, 100, 0, t, 1000), nb::latch_turn(f, 0, 0, t, 1000);
    expect(near(nb::latch_use().wait, (0.010 + 0.010 * 0.2) * 0.98 * 0.98), "the usual wait");
    expect(nb::latch_report().rfind("late latch: 2 of 3 frames turned to the newest mouse, by 4.30 degrees on average, 5.73 at most; 1 cut off", 0) == 0 && nb::latch_report().empty(), "the log's line");
    std::printf("camera latch: %s\n", g_bad ? "FAILED" : "ok");
    return g_bad != 0;
}
