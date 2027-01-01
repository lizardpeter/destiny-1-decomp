// The native keyboard and mouse state (native_input.h): nothing a fast device reports is lost or counted twice
// between a producer thread and the frames that read it.
#include "native_input.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1
using namespace d1::input;

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "native_input_test.cpp:%d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

// What a button held by a key does, step by step (HeldButton): every press seen as one, holds unbroken.
static void held_button() {
    const auto run = [](std::initializer_list<std::pair<bool, int>> steps) {
        HeldButton b;
        std::string seen;
        for (auto [down, presses] : steps) seen += b.step(down, presses) ? '#' : '.';
        return seen;
    };
    CHECK(run({{false, 0}, {true, 1}, {true, 0}, {true, 0}, {false, 0}}) == ".###.");    // a hold
    CHECK(run({{true, 1}, {false, 0}, {true, 1}, {false, 0}}) == "#.#.");                // taps within a step
    CHECK(run({{true, 1}, {true, 1}, {true, 0}, {true, 0}, {false, 0}}) == "#.##.");     // let go and pressed again
    CHECK(run({{true, 1}, {true, 1}, {false, 0}, {false, 0}}) == "#.#.");                // ... and let go at once
    CHECK(run({{true, 3}, {false, 0}, {false, 0}, {false, 0}, {false, 0}, {false, 0}}) == "#.#.#.");  // three taps in one step
}

// Keys pressed at any times, frames of any length: the world's steps, which are joined where frames come faster (a button down in
// any of a step's frames is down in it, 009146a0), see every press, each once, and no later than the presses before allow.
static void every_press() {
    uint64_t seed = 7;
    const auto next = [&](int lo, int hi) { return seed = seed * 6364136223846793005ull + 1442695040888963407ull, lo + int((seed >> 33) % uint64_t(hi - lo + 1)); };
    for (int run = 0; run < 3000; ++run) {
        const int frame_ms10 = next(0, 3) ? next(20, 1200) : next(1200, 4000);  // 2.5 to 500 frames a second, in tenths of a ms
        struct Press { int at, up; };
        std::vector<Press> presses;
        for (int t = next(0, 500); t < 20000;) {  // two seconds; no faster than 60 a second over time, but any two may be close
            const int held = next(5, 900), gap = next(5, 900);
            presses.push_back({t, t + held}), t += std::max(held + gap, 170);
        }
        HeldButton b;
        int seen = 0, tick = 0;
        bool joined = false, was = false, begins = true;
        size_t p = 0, up = 0;
        std::vector<int> when;
        const auto part = [&](int until, bool ticks) {  // (until: tenths of a ms)
            int n = 0;
            for (; p < presses.size() && presses[p].at <= until; ++p) ++n;
            for (; up < p && presses[up].up <= until; ++up) {}
            joined |= b.step(n || up < p, n, begins);
            begins = ticks;
            if (!ticks) return;
            if (joined && !was) ++seen, when.push_back(until);
            was = joined, joined = false;
        };
        for (int from = 0, now = 0; now < 24000; from = now) {
            now += std::max(10, frame_ms10 + next(-frame_ms10 / 3, frame_ms10 / 3));
            const int ticks = now * 120 / 10000 - tick;
            tick += ticks;
            for (int k = 0; k < std::max(ticks, 1); ++k) part(from + (now - from) * (k + 1) / std::max(ticks, 1), ticks > 0);
        }
        if (seen != int(presses.size())) {
            std::fprintf(stderr, "%d presses, %d seen at %.1f ms a frame\n", int(presses.size()), seen, frame_ms10 / 10.0);
            std::exit(1);
        }
        for (size_t i = 0; i < when.size(); ++i) CHECK(when[i] >= presses[i].at && when[i] - presses[i].at < frame_ms10 * 4 / 3 + 500);
    }
}

// What was reported comes back in the order and the parts of the time it came in, once.
static void timeline() {
    Step s;
    set_focus(true, true);
    read_until(now_us(), s);
    const auto wait = [] { std::this_thread::sleep_for(std::chrono::milliseconds(2)); };
    key_event(4, true), mouse_motion(3, -1);
    wait();
    const int64_t first = now_us();
    wait();
    key_event(4, false), key_event(4, true), mouse_button_event(1, true), mouse_button_event(1, false), mouse_wheel(-2), mouse_motion(5, 0), mouse_motion(5, 1);
    const int64_t second = now_us();
    wait();
    mouse_motion(7, 7);
    int64_t dx, dy;
    CHECK(pending_mouse_motion(dx, dy) && dx == 20 && dy == 7);
    read_until(first, s);
    CHECK(s.keys.key[4] && s.keys.key_presses[4] == 1 && !s.keys.mouse[1] && s.dx == 3 && s.dy == -1);
    CHECK(pending_mouse_motion(dx, dy) && dx == 17);
    read_until(second, s);
    CHECK(s.keys.key[4] && s.keys.key_presses[4] == 1 && s.keys.mouse[1] && s.keys.mouse_presses[1] == 1 && s.keys.wheel_down == 2 && s.dx == 10 && s.dy == 1);
    discard_motion();
    read_until(now_us(), s);
    CHECK(s.keys.key[4] && !s.keys.key_presses[4] && !s.keys.mouse[1] && s.dx == 0 && !pending_mouse_motion(dx, dy));
    // nobody reads for long: no more is kept than that, and the keys end up as they are
    for (int i = 0; i < 40000; ++i) key_event(5 + i % 3, true), key_event(5 + i % 3, false);
    mouse_motion(9, 9), key_event(4, false), key_event(9, true);
    read_until(now_us(), s);
    CHECK(!s.keys.key[4] && s.keys.key[9] && s.dx == 9);
    set_focus(false, false);
    read_until(now_us(), s);
    CHECK(!s.keys.key[9]);
}

int main() {
    held_button();
    every_press();
    timeline();
    static Sample s;
    int64_t dx = 0, dy = 0;
    sample(s);

    // input counts only while the window has focus, and the mouse only while captured
    key_event(4, true), mouse_motion(5, 5);
    sample(s);
    CHECK(!s.key[4] && !pending_mouse_motion(dx, dy));
    set_focus(true, true);

    // a tap shorter than a frame is one press in one frame
    key_event(4, true), key_event(4, false);
    mouse_button_event(1, true), mouse_button_event(1, false);
    sample(s);
    CHECK(s.key[4] && s.mouse[1]);
    sample(s);
    CHECK(!s.key[4] && !s.mouse[1]);
    key_event(4, true);
    sample(s), sample(s);
    CHECK(s.key[4]);
    CHECK(s.key_presses[4] == 0);
    key_event(4, false), key_event(4, true), key_event(4, false), key_event(4, true);  // let go and pressed twice
    sample(s);
    CHECK(s.key[4] && s.key_presses[4] == 2);
    set_focus(false, false);  // nothing stays held when the focus goes
    set_focus(true, true);
    sample(s), sample(s);
    CHECK(!s.key[4]);

    // a stream of one-count reports while frames read as fast as they can: the sum is exact
    static Step step;
    read_until(now_us(), step);
    constexpr int kReports = 2000000;
    std::atomic<bool> done{false};
    std::thread device([&] {
        for (int i = 0; i < kReports; ++i) mouse_motion(1, i % 3 - 1);
        done = true;
    });
    int64_t x = 0, y = 0, want_y = 0;
    for (int i = 0; i < kReports; ++i) want_y += i % 3 - 1;
    while (!done) {
        read_until(now_us(), step);
        x += step.dx, y += step.dy;
    }
    device.join();
    int64_t px = 0, py = 0;
    pending_mouse_motion(px, py);  // looked at, not taken
    read_until(now_us(), step);
    CHECK(px == step.dx && py == step.dy);
    CHECK(x + step.dx == kReports && y + step.dy == want_y);

    // the mouse takes the prompts back from the controller once its small reports add up, not on a bump
    controller_used();
    CHECK(!keyboard_mouse_last());
    for (int i = 0; i < 20; ++i) mouse_motion(1, 0);
    CHECK(!keyboard_mouse_last());
    for (int i = 0; i < 60; ++i) mouse_motion(0, -1);
    CHECK(keyboard_mouse_last());

    // wheels: whole notches, a high-resolution wheel's steps, a turn back
    WheelSteps w;
    CHECK(w.add(120) == 1 && w.add(-240) == -2);
    int notches = 0;
    for (int i = 0; i < 16; ++i) notches += w.add(15);
    CHECK(notches == 2);
    CHECK(w.add(60) == 0 && w.add(-60) == 0 && w.add(-60) == -1);

    // positions: motion adds up to the pixels moved, whatever the steps
    AbsolutePointer p;
    CHECK(!p.move(1000, 1000, 2560, 1440, dx, dy));
    x = y = 0;
    for (int i = 1; i <= 6553; ++i)
        if (p.move(1000 + i * 4, 1000 - i % 2, 2560, 1440, dx, dy)) x += dx, y += dy;
    CHECK(x == 1023 && y == 0);  // 26212 / 65536 of 2560 pixels
    std::puts("native input: passed");
}
