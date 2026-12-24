// The audio output's streams and mix (pc_audio_mix.h): samples pass in order whatever the block sizes, streams
// add up, layouts fold onto fewer speakers, and a closed stream plays out. When a mix begins (audio_schedule.h): in time, and no
// earlier than that takes.
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "audio_schedule.h"
#include "pc_audio_mix.h"

using d1::audio::DeviceBuffer;
using d1::audio::Mix;
using d1::audio::Schedule;

#define CHECK(c) \
    do { \
        if (!(c)) { std::printf("line %d: %s\n", __LINE__, #c); std::exit(1); } \
    } while (0)

static bool near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

static void in_order() {
    Mix m;
    CHECK(m.open(3) == 0 && m.open(6) == 0);
    const int id = m.open(8);
    CHECK(id > 0 && m.stream_channels(id) == 8);
    uint32_t written = 0, read = 0;
    unsigned seed = 1;
    std::vector<float> block(1024 * 8), out(700 * 8);
    for (int step = 0; step < 4000; ++step) {
        if (m.queued() < 736) {
            for (uint32_t i = 0; i < 1024 * 8; ++i) block[i] = float((written * 8 + i) % 1000003);
            m.write(id, block.data(), 1024), written += 1024;
            CHECK(m.queued() == written - read);
        }
        seed = seed * 1103515245 + 12345;
        const uint32_t n = std::min<uint32_t>(1 + (seed >> 16) % 480, m.queued());
        m.take(out.data(), n, 8);
        for (uint32_t i = 0; i < n * 8; ++i) CHECK(out[i] == float((read * 8 + i) % 1000003));
        read += n;
        CHECK(m.queued() == written - read);
    }
    CHECK(m.dry_runs() == 0 && read > 100000);
}

static void take_one(uint32_t channels, const float* in, uint32_t in_channels, float* out) {
    Mix m;
    m.write(m.open(in_channels), in, 1);
    m.take(out, 1, channels);
}
static void layouts() {
    constexpr float k = 0.70710678f;
    const float in[8] = {1, 10, 100, 1000, 10000, 20000, 40000, 80000};  // L R C LFE, back L R, side L R
    float o[8];
    take_one(8, in, 8, o);
    for (int c = 0; c < 8; ++c) CHECK(o[c] == in[c]);
    take_one(2, in, 2, o);
    CHECK(o[0] == 1 && o[1] == 10);
    take_one(8, in, 2, o);
    CHECK(o[0] == 1 && o[1] == 10 && o[2] == 0 && o[4] == 0 && o[6] == 0);
    take_one(2, in, 8, o);
    CHECK(near(o[0] / (1 + 100 * k + 50000 * k), 1) && near(o[1] / (10 + 100 * k + 100000 * k), 1));
    take_one(6, in, 8, o);
    CHECK(o[0] == 1 && o[1] == 10 && o[2] == 100 && o[3] == 1000);
    CHECK(near(o[4] / (10000 + 40000 * k), 1) && near(o[5] / (20000 + 80000 * k), 1));
    take_one(4, in, 8, o);
    CHECK(near(o[0] / (1 + 100 * k), 1) && near(o[1] / (10 + 100 * k), 1) && near(o[2] / (10000 + 40000 * k), 1) &&
          near(o[3] / (20000 + 80000 * k), 1));
    take_one(2, in, 1, o);
    CHECK(near(o[0], k) && near(o[1], k));
    take_one(1, in, 1, o);
    CHECK(o[0] == 1);
    take_one(1, in, 2, o);
    CHECK(near(o[0], 5.5f));
}

static void streams_and_closing() {
    Mix m;
    const int a = m.open(2), b = m.open(2);
    CHECK(a != b && m.queued() == 0);
    const float x[8] = {1, 2, 3, 4, 5, 6, 7, 8}, y[4] = {10, 20, 30, 40};
    m.write(a, x, 4), m.write(b, y, 2);
    CHECK(m.queued() == 2);
    float o[8];
    m.take(o, 1, 2);
    CHECK(o[0] == 11 && o[1] == 22);
    m.close(b);
    m.write(b, x, 4);  // (nothing more after its close)
    CHECK(m.queued() == 3);
    m.take(o, 3, 2);
    CHECK(o[0] == 33 && o[1] == 44 && o[2] == 5 && o[3] == 6 && o[4] == 7 && o[5] == 8);
    CHECK(m.stream_channels(b) == 0 && m.dry_runs() == 0);
    m.close(a);
    CHECK(m.stream_channels(a) == 0 && m.queued() == UINT32_MAX);
}

static void dry_runs() {
    Mix m;
    const int id = m.open(2);
    std::vector<float> block(1024 * 2), out(480 * 2);
    m.take(out.data(), 480, 2);
    CHECK(m.dry_runs() == 0);  // (nothing played yet)
    m.write(id, block.data(), 1024);
    for (int i = 0; i < 3; ++i) m.take(out.data(), 480, 2);
    CHECK(m.dry_runs() == 1);
    m.take(out.data(), 480, 2);
    CHECK(m.dry_runs() == 1);  // (one gap)
}

// A device that takes a period at even times, its thread up to `late` ms after them, and a mixer whose frames take
// `mix(n)` ms: how often the output runs dry in `seconds`, and the delay of a sound from the game's call on.
struct Run {
    uint32_t dry;
    double average, most;
};
template <class F>
static Run run(uint32_t period, double late, double seconds, F&& mix, Schedule& s, uint32_t frame = 1024) {
    Mix m;
    s.set_device(0, period, 48000);
    const int id = m.open(1);
    const std::vector<float> block(frame);
    std::vector<float> out(period);
    unsigned seed = 7;
    const auto random = [&] { return seed = seed * 1103515245 + 12345, ((seed >> 16) & 0x7fff) / 32768.; };
    const double length = period / 48.;
    uint64_t takes = 0, written = 0, read = 0;
    double now = 0, last = 0, sum = 0, most = 0, whole = 0, next = 5 + random() * late, mixed = 0;
    int n = 0;
    bool mixing = false;
    const auto take = [&] {
        const uint32_t had = m.queued(), before = m.dry_runs();
        m.take(out.data(), period, 1), s.taken(next, period), read += std::min(had, period);
        if (m.dry_runs() != before) s.ran_dry(next);
        next = 5 + double(++takes) * length + random() * late;
    };
    while (now < seconds * 1000) {
        const double begin = mixing ? mixed : std::max(now, s.begin_at(m.queued()));
        if (next < begin) { now = next, take(); continue; }
        now = begin;
        if (mixing) {
            m.write(id, block.data(), frame), written += frame, s.done(now), mixing = false;
            continue;
        }
        // a call since the last mix is heard with this frame's first sample, behind what is queued
        const double heard = m.queued() / 48. + (next - now) - 0, wait = now - last;
        if (now > 2000) sum += wait * (heard + wait / 2), whole += wait, most = std::max(most, heard + wait);
        last = now;
        s.begun(now, m.queued()), mixing = true, mixed = now + mix(n++);
    }
    return {m.dry_runs(), sum / whole, most};
}
static void schedule() {
    for (const uint32_t period : {128u, 144u, 256u, 441u, 480u, 1024u}) {
        Schedule s(1024);
        const Run r = run(period, 0.3, 120, [](int n) { return 1 + n % 5 * 0.2; }, s);
        std::printf("period %4u: %.1f ms on average from call to device, %.1f at most, %u dry\n", period, r.average, r.most, r.dry);
        CHECK(r.dry == 0 && r.average < 21.4 / 2 + s.budget() + period / 48. + 0.5);
        Schedule quarter(256);  // the game's frames now (P0144)
        const Run q = run(period, 0.3, 120, [](int n) { return 0.5 + n % 5 * 0.1; }, quarter, 256);
        std::printf("  in frames of 256: %.1f ms on average, %.1f at most, %u dry\n", q.average, q.most, q.dry);
        CHECK(q.dry == 0);
    }
    {  // the same in the game's frames, two or three to a period
        Schedule s(256);
        const Run r = run(480, 0.3, 300, [](int n) { return n % 600 == 599 ? 14. : 0.6; }, s, 256);
        CHECK(r.dry >= 1 && r.dry <= 4);
        const Run calm = run(480, 0.3, 600, [](int) { return 0.6; }, s, 256);
        CHECK(calm.dry == 0 && s.budget() < 5);
    }
    {  // a slow mix now and then: the margin grows until it fits, and goes back when they end
        Schedule s(1024);
        const Run r = run(480, 0.3, 300, [](int n) { return n % 150 == 149 ? 14. : 1.; }, s);
        CHECK(r.dry >= 1 && r.dry <= 3 && s.budget() > 14);
        const Run calm = run(480, 0.3, 600, [](int) { return 1.; }, s);
        CHECK(calm.dry == 0 && s.budget() < 5);
    }
    {  // always slow, but in time
        Schedule s(1024);
        const Run r = run(480, 0.3, 120, [](int) { return 17.; }, s);
        CHECK(r.dry <= 4);
    }
    {  // too slow: no end to the gaps, but the margin has one
        Schedule s(1024);
        run(480, 0.3, 120, [](int) { return 25.; }, s);
        CHECK(s.budget() <= Schedule::kMostMargin + 26);
    }
    {  // a device that stopped for a while: its times are learned again
        Schedule s(1024);
        s.set_device(-10, 480, 48000);
        for (int i = 0; i < 100; ++i) s.taken(i * 10, 480);
        CHECK(near(float(s.begin_at(0)), float(990 + 10 - s.budget())) && near(float(s.begin_at(1024)), float(990 + 30 - s.budget())));
        s.taken(5000, 480);
        CHECK(near(float(s.begin_at(479)), float(5010 - s.budget())));
    }
    {  // a device that takes its first samples late: one frame waits for it, whatever the clock says
        Schedule s(1024);
        s.set_device(2e6, 256, 48000);
        CHECK(s.begin_at(0) == 2e6 && s.begin_at(1024) > 2e6 + 250);
        s.begun(2e6, 0), s.done(2e6 + 1);
        s.taken(2e6 + 180, 256);
        CHECK(s.begin_at(768) > 2e6 + 180 && s.begin_at(768) < 2e6 + 200);
        s.set_device(3e6, 256, 48000);  // another device
        CHECK(s.begin_at(0) == 3e6 && s.begin_at(1024) > 3e6 + 250);
    }
    {  // a mix during which the PC slept for ten minutes: not a mix that takes so long
        Schedule s(1024);
        s.set_device(0, 480, 48000);
        s.taken(0, 480), s.begun(1, 480), s.done(600000), s.taken(600000, 480);
        CHECK(s.budget() <= Schedule::kSlowestMix + 3 && s.begin_at(4800) > 600000 + 40);
    }
}

static void device_buffer() {
    using B = DeviceBuffer;
    B b;
    const auto calm = [&](double length, int wakes, uint32_t held) {  // wakes a little early and late
        for (int i = 0; i < wakes; ++i) CHECK(b.woke(length * (1 + (i % 3 - 1) * 0.15), 48, held) == B::kNone);
    };
    b.set(480, 1056, true);
    CHECK(b.keep() == 960 && b.woke(5000, 48, 0) == B::kNone);
    calm(10, 990, 480);
    int less = 0;
    for (int i = 0; i < 40; ++i) less += b.woke(10, 48, b.keep() - 480) == B::kLess;
    CHECK(less == 1 && b.keep() == 480);
    calm(10, 5000, 0);
    CHECK(b.keep() == 480 && b.woke(16, 48, 0) == B::kMore && b.keep() == 960);  // a wake too late
    calm(10, 5000, 480);  // for good
    for (int i = 0; i < 100; ++i) CHECK(b.woke(20, 48, 0) == B::kNone);  // that much is held now
    CHECK(b.woke(30, 48, 0) == B::kMore && b.keep() == 1056);  // all there is
    for (int i = 0; i < 50; ++i) CHECK(b.woke(40, 48, 0) == B::kNone);
    b.set(480, 1056, true);  // late now and then: never less
    for (int i = 0; i < 20000; ++i) CHECK(b.woke(i % 500 == 499 ? 14 : 10, 48, 480) == B::kNone);
    CHECK(b.keep() == 960);
    b.set(480, 960, false);  // a converter between
    calm(10, 5000, 480);
    b.set(128, 512, true);  // 5 ms at the least
    CHECK(b.keep() == 256);
    calm(128 / 48., 10000, 128);
    b.set(480, 1056, true);
    for (int i = 0; i < 20; ++i) CHECK(b.woke(10, 48, 480) == B::kNone);
    CHECK(b.woke(10, 48, 960) == B::kMore);  // woken before the device took anything
}

int main() {
    in_order();
    layouts();
    streams_and_closing();
    dry_runs();
    schedule();
    device_buffer();
    std::puts("pc audio mix: ok");
}
