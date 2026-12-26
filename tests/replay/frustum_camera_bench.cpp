// Use the same scene builder as the differential replay and the image's own camera setup.
#include "frustum_query_probe.cpp"
#include <algorithm>
#include <ctime>

namespace umbra {
D1_GAME_ABI uint32_t previous_query(float, const Query*, uint32_t, const void*, const void*, const DistanceParameters*, int32_t, int32_t);
}

extern "C" int time_cameras(int layout, bool ranged, bool ortho, int samples, int repeats, double* times) {
    constexpr int count = 4096;
    g_seed = 170;
    Scene s;
    const QueryCall calls[] = {previous_query, query_frustum_enhanced};
    int hits = 0;
    for (int i = 0; i < samples; ++i) {
        s.make(count, ranged, 0, 100);
        if (layout) {
            auto* boxes = reinterpret_cast<ObjectBox*>(s.tome.data() + 0x100);
            auto* limits = reinterpret_cast<ObjectRange*>(s.tome.data() + 0x100 + count * sizeof(ObjectBox));
            for (int j = 0; j < count; ++j) {
                if (layout == 1 && !(j / 32 % 2)) continue;
                boxes[j].min[0] += 1000;
                boxes[j].max[0] += 1000;
                if (ranged) {
                    limits[j].min[0] += 1000;
                    limits[j].max[0] += 1000;
                }
            }
        }
        s.look(i * 0.123f, 0.2f, ortho ? 0.02f : 1.0f, ortho, 0, 0);
        const auto run = [&](QueryCall fn) {
            s.visible.count = 0;
            return fn(0, reinterpret_cast<const Query*>(s.query), 0, s.visibility, s.camera, nullptr, 0, 1);
        };
        if (run(reinterpret_cast<QueryCall>(d1::kImageBase + 0x00f52c30))) return -1;
        const int n = s.visible.count;
        hits += n;
        const std::vector<int32_t> expected(s.found.begin(), s.found.begin() + n);
        for (int pass = 0; pass < 2; ++pass) {
            int v = (i + pass) % 2;
            std::fill(s.found.begin(), s.found.end(), -1);
            if (run(calls[v]) || s.visible.count != n || !std::equal(expected.begin(), expected.end(), s.found.begin())) return -2;
            const auto start = std::clock();
            for (int j = 0; j < repeats; ++j) run(calls[v]);
            times[v * samples + i] = 1e6 * (std::clock() - start) / CLOCKS_PER_SEC / repeats;
        }
    }
    return hits;
}
