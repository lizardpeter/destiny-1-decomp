// The audio output's streams and mix (pc_audio_mix.h): samples pass in order whatever the block sizes, streams
// add up, layouts fold onto fewer speakers, a closed stream plays out, and the samples kept ahead follow dry runs.
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "pc_audio_mix.h"

using d1::audio::Mix;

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
        if (m.wants_more()) {
            for (uint32_t i = 0; i < 1024 * 8; ++i) block[i] = float((written * 8 + i) % 1000003);
            m.write(id, block.data(), 1024), written += 1024;
            CHECK(!m.wants_more() || m.queued() == written - read);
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
    CHECK(m.stream_channels(a) == 0 && m.queued() == UINT32_MAX && !m.wants_more());
}

static void lead() {
    Mix m;
    m.set_period(480);
    const uint32_t least = m.lead();
    CHECK(least == 736);
    const int id = m.open(2);
    std::vector<float> block(1024 * 2), out(480 * 2);
    m.take(out.data(), 480, 2);
    CHECK(m.dry_runs() == 0);  // (nothing played yet)
    m.write(id, block.data(), 1024);
    for (int i = 0; i < 3; ++i) m.take(out.data(), 480, 2);
    CHECK(m.dry_runs() == 1 && m.lead() == least + Mix::kStep);
    m.take(out.data(), 480, 2);
    CHECK(m.dry_runs() == 1);  // (one gap)
    for (int i = 0; i < 40; ++i) {
        m.write(id, block.data(), 1024);
        for (int k = 0; k < 3; ++k) m.take(out.data(), 480, 2);
    }
    CHECK(m.lead() == Mix::kMostLead);
    // on time again: back down, never below the device's need
    for (int i = 0; i < 48000 / 480 * 600; ++i) {
        while (m.wants_more()) m.write(id, block.data(), 1024);
        m.take(out.data(), 480, 2);
    }
    CHECK(m.lead() >= least && m.lead() < Mix::kMostLead / 2);
    // late frames: the lead settles where they no longer run dry
    const uint32_t dry = m.dry_runs();
    uint32_t late = 0;
    for (int i = 0; i < 48000 / 480 * 120; ++i) {
        if (m.wants_more() && ++late > 2) {  // two periods late
            while (m.wants_more()) m.write(id, block.data(), 1024);
            late = 0;
        }
        m.take(out.data(), 480, 2);
    }
    CHECK(m.dry_runs() - dry < 8);
}

int main() {
    in_order();
    layouts();
    streams_and_closing();
    lead();
    std::puts("pc audio mix: ok");
}
