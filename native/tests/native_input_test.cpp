// The native keyboard and mouse state (native_input.h): nothing a fast device reports is lost or counted twice
// between a producer thread and the frames that read it.
#include "native_input.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <thread>
#include <utility>

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1
using namespace d1::input;

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "native_input_test.cpp:%d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

// What a button held by a key does, frame by frame (HeldButton): every press seen as one, holds unbroken.
static void held_button() {
    const auto run = [](std::initializer_list<std::pair<bool, int>> frames) {
        HeldButton b;
        std::string seen;
        for (auto [down, presses] : frames) seen += b.frame(down, presses) ? '#' : '.';
        return seen;
    };
    CHECK(run({{false, 0}, {true, 1}, {true, 0}, {true, 0}, {false, 0}}) == ".###.");             // a hold
    CHECK(run({{true, 1}, {false, 0}, {true, 1}, {false, 0}}) == "#.#.");                         // taps within a frame
    CHECK(run({{true, 1}, {true, 1}, {true, 0}, {true, 0}, {false, 0}}) == "#.##.");              // let go and pressed again
    CHECK(run({{true, 1}, {true, 1}, {false, 0}, {false, 0}}) == "#.#.");                         // ... and let go at once
    CHECK(run({{true, 1}, {true, 3}, {false, 0}, {false, 0}, {false, 0}}) == "#.#..");            // no more than one waits
    CHECK(run({{true, 1}, {true, 1}, {true, 1}, {true, 1}}) == "#.#.");                          // faster than frames can show
}

int main() {
    held_button();
    static Sample s;
    int64_t dx = 0, dy = 0;

    // input counts only while the window has focus, and the mouse only while captured
    key_event(4, true), mouse_motion(5, 5);
    sample(s);
    CHECK(!s.key[4] && !take_mouse_motion(dx, dy));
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
    take_mouse_motion(dx, dy);
    constexpr int kReports = 2000000;
    std::atomic<bool> done{false};
    std::thread device([&] {
        for (int i = 0; i < kReports; ++i) mouse_motion(1, i % 3 - 1);
        done = true;
    });
    int64_t x = 0, y = 0, want_y = 0;
    for (int i = 0; i < kReports; ++i) want_y += i % 3 - 1;
    while (!done) {
        CHECK(take_mouse_motion(dx, dy));
        x += dx, y += dy;
    }
    device.join();
    int64_t px = 0, py = 0;
    pending_mouse_motion(px, py);  // looked at, not taken
    take_mouse_motion(dx, dy);
    CHECK(px == dx && py == dy);
    CHECK(x + dx == kReports && y + dy == want_y);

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
