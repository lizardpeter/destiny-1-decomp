// The window's images on their way through frames (gfx/backend/window_frames.h).
#include "backend/window_frames.h"

#include <cstdio>
#include <cstdlib>
#include <set>

using d1::nb::WindowFrames;
#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main() {
    WindowFrames f;
    f.reset(3);
    // a semaphore is acquired with again only once its image was shown and the GPU is past the submission that waited on it
    const uint32_t a = f.ticket(0), b = f.ticket(0), c = f.ticket(0);
    CHECK((std::set{a, b, c}.size() == 3) && f.ticket(0) == WindowFrames::kNone && !f.oldest_wait());
    f.waited(a, 7), f.waited(b, 9);
    CHECK(f.ticket(9) == WindowFrames::kNone && !f.oldest_wait());
    f.over(a), f.over(b);
    CHECK(f.ticket(6) == WindowFrames::kNone && f.oldest_wait() == 7 && f.ticket(7) == a);
    f.over(c);
    CHECK(f.ticket(0) == c);

    // images go to frames in the order they were acquired; the swapchain stays while a frame is in one
    f.reset(4);
    CHECK(!f.next() && f.wants_more() && !f.any_drawn() && !f.drawn(0) && !f.drawn(99));
    f.acquired({2, 0}), f.acquired({0, 1});
    CHECK(!f.wants_more());
    const auto first = f.next();
    CHECK(first && first->image == 2 && f.wants_more());
    f.draws(1, *first);
    CHECK(f.any_drawn() && f.drawn(1)->image == 2 && f.drawn(1)->ticket == 0 && !f.drawn(0) && !f.drawn(2));
    f.ends(1);
    CHECK(!f.any_drawn() && !f.drawn(1) && f.next()->image == 0 && !f.next());
    std::puts("window frames passed");
}
