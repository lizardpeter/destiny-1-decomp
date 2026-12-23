// Voice chat's sound (src/voice_chat.h, voice_queue.h): frames have the size they should, speech comes back, bursts, losses and late
// frames play without holes, the delay stays short, and bytes that are no voice frame do no harm.
#include "voice_chat.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <tuple>

using namespace d1::voice;
static int g_failed = 0;
#define CHECK(c, ...) \
    do { \
        if (!(c)) std::printf("line %d: %s: ", __LINE__, #c), std::printf(__VA_ARGS__), std::printf("\n"), ++g_failed; \
    } while (0)

// Something like a voice: a buzz whose pitch and loudness move.
static float voice(int i) {
    static double phase = 0;
    const double t = double(i) / kRate;
    phase += (140 + 40 * std::sin(t * 5)) / kRate;
    double v = 0;
    for (int h = 1; h < 90; ++h) v += std::sin(6.283185307 * phase * h) / h * (h == 4 || h == 9 || h == 15 ? 2 : 0.6);
    return float(v * 0.12 * (0.6 + 0.4 * std::sin(t * 20)));
}
static double loudness(const std::vector<float>& s, size_t from, size_t to) {
    double e = 0;
    for (size_t i = from; i < to; ++i) e += s[i] * s[i];
    return std::sqrt(e / double(to - from));
}
// How alike two pieces are, at the best shift.
static double alike(const std::vector<float>& a, const std::vector<float>& b, size_t at, size_t n, int most) {
    double best = 0;
    for (int d = 0; d < most; ++d) {
        double ab = 0, aa = 0, bb = 0;
        for (size_t i = at; i < at + n && i + size_t(d) < b.size(); ++i) ab += a[i] * b[i + d], aa += a[i] * a[i], bb += b[i + d] * b[i + d];
        if (bb > 0) best = std::max(best, ab / std::sqrt(aa * bb));
    }
    return best;
}
struct Packet {
    std::vector<uint8_t> bytes;
    int number;
};

int main() {
    std::mt19937 random(5);
    std::vector<float> said;
    std::vector<Packet> packets;
    {  // the microphone gives any number of samples at a time
        Speaking s;
        for (int i = 0; i < kRate * 6; ++i) said.push_back(voice(i));
        for (size_t at = 0; at < said.size();) {
            const uint32_t n = uint32_t(std::min<size_t>(1 + random() % 2100, said.size() - at));
            s.add(said.data() + at, n), at += n;
            uint8_t b[kFrameBytes + 4];
            std::memset(b, 0xaa, sizeof b);
            while (const uint32_t size = s.next(b)) {
                CHECK(size <= kFrameBytes && b[kFrameBytes] == 0xaa, "%u", size);
                packets.push_back({{b, b + size}, int(packets.size())});
            }
        }
        CHECK(packets.size() == 600, "%zu frames", packets.size());
        size_t all = 0;
        for (const Packet& p : packets) all += p.bytes.size();
        std::printf("%.1f kbit/s\n", double(all) * 8 / 6000);
        CHECK(all * 8 > 6 * 54000 && all * 8 < 6 * 70000, "%zu bytes", all);
        for (int i = 0; i < 70; ++i) s.add(said.data() + i * kFrameSamples, kFrameSamples);  // nobody takes them
        uint8_t b[kFrameBytes];
        size_t n = 0;
        while (s.next(b)) ++n;
        CHECK(n == kMostWaiting, "%zu", n);
        const std::vector<float> quiet(kRate * 2);
        n = 0;
        for (int i = 0; i < 200; ++i) {
            s.add(quiet.data(), kFrameSamples);
            while (s.next(b)) ++n;
        }
        CHECK(n < 60, "silence sent %zu of 200 frames", n);
        const float bad[4] = {NAN, INFINITY, -INFINITY, 1e30f};
        for (int i = 0; i < 1200; ++i) s.add(bad, 4);
    }
    {  // decoded straight
        Listening l;
        std::vector<float> heard;
        for (const Packet& p : packets) {
            const auto& s = l.decode(p.bytes.data(), uint32_t(p.bytes.size()), 0);
            CHECK(s.size() == size_t(kFrameSamples), "%zu", s.size());
            heard.insert(heard.end(), s.begin(), s.end());
        }
        const double like = alike(said, heard, kRate * 2, kRate, 1200);
        CHECK(like > 0.7, "alike %.3f", like);
        const double ratio = loudness(heard, kRate, kRate * 5) / loudness(said, kRate, kRate * 5);
        CHECK(ratio > 0.7 && ratio < 1.3, "loudness %.2f", ratio);
        std::printf("speech: %.2f alike, loudness %.2f\n", like, ratio);
    }
    // through a network: the sender's ticks, a delay that varies, losses; played 10 ms at a time
    struct Net {
        const char* name;
        double tick, jitter, loss, most_delay;
        int most_holes;
    };
    for (const Net& net : {Net{"30 ticks", 33.3, 0, 0, 60, 0}, Net{"60 ticks", 16.7, 3, 0, 45, 0}, Net{"jitter", 33.3, 40, 0.03, 130, 6}}) {
        Listening l;
        Playout play;
        struct Arrival {
            double at;
            const Packet* p;
        };
        std::vector<Arrival> arrivals;
        for (const Packet& p : packets) {
            const double sent = std::ceil((p.number + 1) * 10 / net.tick) * net.tick;
            if (random() % 1000 < net.loss * 1000) continue;
            const double at = sent + 20 + (random() % 1000) * net.jitter / 1000;
            arrivals.push_back({arrivals.empty() ? at : std::max(at, arrivals.back().at), &p});
        }
        size_t next = 0;
        int due = 0, holes = 0;
        double start = -1, worst = 0;
        std::vector<float> heard;
        for (double now = 0; now < 6400; now += 10) {
            for (; next < arrivals.size() && arrivals[next].at <= now; ++next) {
                const Packet& p = *arrivals[next].p;
                const int lost = frames_lost(uint32_t(due) & 0x7ff, uint32_t(p.number) & 0x7ff);
                CHECK(lost == p.number - due, "%d", lost);
                const auto& s = l.decode(p.bytes.data(), uint32_t(p.bytes.size()), uint32_t(lost));
                play.add(s.data(), uint32_t(s.size()), arrivals[next].at);
                due = p.number + 1;
            }
            float out[kFrameSamples];
            const uint32_t n = play.take(out, kFrameSamples, now);
            CHECK(n == 0 || n == uint32_t(kFrameSamples), "%u", n);
            if (n && start < 0) start = now;
            if (start >= 0 && !n && now < 5900) ++holes;
            if (n && now > 1500 && now < 5900) worst = std::max(worst, play.left() * 1000.0 / kRate);
            heard.insert(heard.end(), out, out + n);
        }
        CHECK(holes <= net.most_holes, "%s: %d holes", net.name, holes);
        CHECK(worst <= net.most_delay, "%s: %.0f ms waited", net.name, worst);
        CHECK(play.left() == 0, "%u", play.left());
        for (size_t i = 1; i < heard.size(); ++i)
            if (std::abs(heard[i]) > 1.5f) {
                CHECK(false, "a click");
                break;
            }
        std::printf("%s: %d holes, at most %.0f ms waiting, heard from %.0f ms\n", net.name, holes, worst, start);
    }
    {  // bursts further apart than usual are waited for, a single frame is heard, and a flood is cut
        Playout play;
        const std::vector<float> s(kRate * 2, 0.1f);
        float out[kFrameSamples];
        int holes = 0;
        bool started = false;
        for (int i = 0; i < 1000; ++i) {
            const int k = i % 100;  // half a second of speech, then a pause
            if (k == 0 || k == 20 || k == 24 || k == 44) play.add(s.data(), 12 * kFrameSamples, i * 10);
            if (k == 0) started = false;
            const bool some = play.take(out, kFrameSamples, i * 10);
            started |= some;
            holes += started && !some && i > 300 && k < 50;
        }
        CHECK(holes == 0, "%d holes with bursts 40 and 200 ms apart", holes);
        play.clear();
        play.add(s.data(), kFrameSamples, 0);
        int heard = 0;
        for (int i = 0; i < 30; ++i) heard += play.take(out, kFrameSamples, i * 10) != 0;
        CHECK(heard >= 1 && heard <= 2, "%d", heard);
        play.add(s.data(), kRate * 2, 1000);
        CHECK(play.left() == uint32_t(kRate / 2), "%u", play.left());
    }
    {  // a pause of a quarter second once: the wait it causes is cut again
        Playout play;
        const std::vector<float> s(kFrameSamples, 0.1f);
        double early = 0, late = 0;
        for (int i = 0; i < 1500; ++i) {
            if (i < 100 || i >= 120) play.add(s.data(), kFrameSamples, i * 10);
            if (i == 120)
                for (int k = 0; k < 20; ++k) play.add(s.data(), kFrameSamples, i * 10);
            float out[kFrameSamples];
            play.take(out, kFrameSamples, i * 10);
            if (i == 130) early = play.left();
            if (i == 1499) late = play.left();
            for (float v : out) CHECK(std::abs(v) < 0.11f || !std::isfinite(v), "%f", v);
        }
        CHECK(early > kRate / 10 && late <= kRate * 45 / 1000, "%.0f then %.0f", early, late);
    }
    {  // the way out: every player a frame is for gets it once, in order; no room and old age
        Queue q;
        Frame f{};
        for (int i = 0; i < 6; ++i) f.number = uint16_t(i), f.to = i == 3 ? 0b100 : 0b110, f.since = i * 10, q.add(f);
        f.to = 0, f.number = 99, q.add(f);
        const auto take = [&](uint32_t slot, double now, size_t room) {
            std::vector<int> got;
            q.send(slot, now, [&](const Frame& s) { return got.size() < room && (got.push_back(s.number), true); });
            return got;
        };
        CHECK(q.waiting(1, 60) && q.waiting(2, 60) && !q.waiting(0, 60) && !q.waiting(3, 60), "waiting");
        CHECK((take(1, 60, 2) == std::vector<int>{0, 1}), "first");
        CHECK((take(1, 60, 9) == std::vector<int>{2, 4, 5}) && !q.waiting(1, 60), "the rest");
        CHECK((take(2, 325, 9) == std::vector<int>{3, 4, 5}) && !q.waiting(2, 325), "old ones dropped");
        f.to = 2, f.since = 1000, q.add(f);
        CHECK(q.waiting(1, 1300) && !q.waiting(1, 1301), "age");
        CHECK(q.oldest(1000) == 0, "%f", q.oldest(1000));
        q.add(f);
        CHECK(q.oldest(1040) == 40, "%f", q.oldest(1040));
        q.add(f), q.clear();
        CHECK(!q.waiting(1, 1000), "cleared");
    }
    // Speech through packets of 512 bytes, as many a second as the game sends: nothing is lost for want of room once the
    // rate has settled, and it is the whole rate again when the connection is.
    for (const auto& [hz, least, most] : {std::tuple{30., 64000, 64000}, {20., 64000, 64000}, {10., 16000, 40000}, {5., 16000, 20000}}) {
        Speaking s;
        Queue q;
        Rate rate;
        int made = 0, went = 0, late_made = 0, late_went = 0, changes = 0;
        double next = 0;
        const auto step = [&](int i, double every) {
            const double now = i * 10;
            s.add(said.data() + size_t(i % 600) * kFrameSamples, kFrameSamples);
            if (i % 3 == 0) {  // the engine's tick
                if (rate.tick(q.oldest(now), now)) s.set_rate(rate.bits()), ++changes;
                Frame f{};
                while (const uint32_t n = s.next(f.bytes)) f.size = uint16_t(n), f.to = 1, f.since = now, q.add(f), ++made, late_made += i > 1500 && i < 2950;
            }
            if (now < next) return;
            next += every;
            int room = 512;
            q.send(0, now, [&](const Frame& f) { return room >= f.size + 4 && (room -= f.size + 4, ++went, late_went += i > 1500 && i < 2950, true); });
        };
        for (int i = 0; i < 3000; ++i) step(i, 1000 / hz);
        const int settled = rate.bits();
        CHECK(settled >= least && settled <= most, "%.0f packets a second: %d", hz, settled);
        CHECK(late_went >= late_made * (hz < 10 ? 0.93 : 0.97), "%.0f packets a second: %d of %d went", hz, late_went, late_made);
        std::printf("%.0f packets a second: %d kbit/s, %d of %d frames went, %d changes\n", hz, settled / 1000, late_went, late_made, changes);
        for (int i = 3000; i < 7000; ++i) step(i, 1000 / 30.);
        CHECK(rate.bits() == kBitRate, "%d", rate.bits());
    }
    for (int next : {0, 5, 0x7fe, 0x7ff}) {
        CHECK(frames_lost(uint32_t(next), uint32_t(next)) == 0, "%d", next);
        CHECK(frames_lost(uint32_t(next), uint32_t(next + 3) & 0x7ff) == 3, "%d", next);
        CHECK(frames_lost(uint32_t(next), uint32_t(next + 0x7ff) & 0x7ff) == -1, "%d", next);
        CHECK(frames_lost(uint32_t(next), uint32_t(next + 0x7f0) & 0x7ff) == -1, "%d", next);
        CHECK(frames_lost(uint32_t(next), uint32_t(next + 0x7ef) & 0x7ff) == 0, "%d", next);
    }
    {  // anything at all in a frame
        Listening l;
        for (int i = 0; i < 60000; ++i) {
            uint8_t b[200];
            for (uint8_t& v : b) v = uint8_t(random());
            const auto& s = l.decode(b, random() % 201, random() % 8);
            CHECK(s.size() <= size_t(kRate) / 5, "%zu", s.size());
            if (i % 1000 == 0) l.reset();
        }
    }
    if (!g_failed) std::printf("voice: passed\n");
    return g_failed ? 1 : 0;
}
