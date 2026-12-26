#include "omaha/animation/blend_selection.h"

namespace d1::omaha::blend {
namespace {
void thresholds(const RelativeList* list, Pair* out, float value) {
    const int count = int(list->count);
    if (count <= 0) { *out = {}; return; }
    const auto* keys = list->data<Key>();
    int i = 0;
    while (i + 1 < count && !(keys[i].threshold >= value)) ++i;
    sample(keys, i, value, out);
}
D1_GAME_ABI void pick_primary(const RelativeList* list, Pair* out, float value) { thresholds(list, out, value); }
D1_GAME_ABI void pick_secondary(const RelativeList* list, Pair* out, float value) { thresholds(list, out, value); }
D1_FAITHFUL(004b5650, pick_primary);
D1_FAITHFUL(004b5750, pick_secondary);

D1_GAME_ABI bool apply_primary(State* state, const RelativeList* list, float value) {
    Pair samples;
    game_function<Pick>(0x004b5650)(list, &samples, value);
    return apply(state, samples, 1);
}
D1_GAME_ABI bool apply_secondary(State* state, const RelativeList* list, float value) {
    Pair samples;
    game_function<Pick>(0x004b5750)(list, &samples, value);
    return apply(state, samples, 2);
}
D1_FAITHFUL(004b4b50, apply_primary);
D1_FAITHFUL(004b4c40, apply_secondary);

D1_GAME_ABI void pick_range(const Direction* direction, Pair* out, float value) {
    const int n = int(direction->ranges.count);
    if (n <= 0) { *out = {}; return; }
    const auto* ranges = direction->ranges.data<Range>();
    int i = n - 1;
    while (i && !(value > ranges[i].upper) && !(value > ranges[i].lower)) --i;
    range_sample(ranges, n, i, value, out);
}
D1_FAITHFUL(004b5850, pick_range);

D1_GAME_ABI const Direction* direction_at(const RelativeList* list, int64_t index) {
    return list->data<Direction>() + index;
}
D1_FAITHFUL(004b5b30, direction_at);

D1_GAME_ABI int nearest_direction(const RelativeList* list, float angle) {
    const int count = int(list->count);
    if (count == 1) return 0;
    int index = -1;
    float best = FLT_MAX;
    constexpr float pi = 3.14159265f;
    for (int i = 0; i < count; ++i) {
        float d = list->data<Direction>()[i].angle - angle;
        if (d + (-pi) >= 0) d -= 2 * pi;
        if (!(d + pi >= 0)) d += 2 * pi;
        const float distance = __builtin_fabsf(d);
        if (distance < best) {
            best = distance;
            index = i;
        }
    }
    return index;
}
D1_FAITHFUL(004b5b50, nearest_direction);
}  // namespace
}  // namespace d1::omaha::blend
