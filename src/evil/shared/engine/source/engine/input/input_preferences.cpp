// Player settings and the per-map input abstraction. Proposed names and file (records/names.tsv).
#include <cmath>
#include <cstring>

#include "engine/input/input_abstraction.h"

namespace d1::engine {
namespace {
// The existing input_player_settings() begins after the two turn speeds.
struct PlayerPreferences {
    float turn_speed[2];
    InputPlayerSettings settings;
    uint8_t unknown_9e[2];
    float scale[2];
};
static_assert(sizeof(PlayerPreferences) == kInputPlayerSettingsStride);
static_assert(offsetof(PlayerPreferences, settings) == 8 && offsetof(PlayerPreferences, scale) == 0xa0);
static_assert(offsetof(InputPlayerSettings, negate_look_vertical) == 0x93);
static_assert(offsetof(InputPlayerSettings, negate_look_horizontal) == 0x94);
static_assert(offsetof(InputAbstractButton, unknown_10) == 0x10 && offsetof(InputAbstractButton, unknown_0c) == 0xc);
static_assert(offsetof(InputAbstractButton, flags) == 4 && offsetof(InputAbstractButton, down_frames) == 2);

struct Abstraction {
    PlayerPreferences preferences[kInputPlayers];
    InputAbstractionPlayer players[kInputPlayers];
    uint32_t time_ms;
    uint8_t active[kInputPlayers];
    uint8_t initialized;
    uint8_t custom_dead_zones;
    uint8_t unknown_eaa[6];
};
constexpr uint64_t kAbstractionVa = kInputPlayerSettingsVa - offsetof(PlayerPreferences, settings);
static_assert(kAbstractionVa == 0x0273ed40 && sizeof(Abstraction) == 0xeb0);
static_assert(kAbstractionVa + offsetof(Abstraction, players) == kInputAbstractionPlayersVa);
static_assert(offsetof(Abstraction, time_ms) == 0xea0 && offsetof(Abstraction, initialized) == 0xea8);
static_assert(kAbstractionVa + offsetof(Abstraction, active) == kInputAbstractionActiveVa);
static_assert(kAbstractionVa + offsetof(Abstraction, custom_dead_zones) == kInputCustomDeadZonesVa);

Abstraction& globals() { return image_global<Abstraction>(kAbstractionVa); }
// Three routines load this address through a relocation instead of using the direct address.
Abstraction& indirect() { return *image_global<Abstraction*>(0x01a1f5b8); }

struct Profile {
    uint8_t unknown_00[0x12];
    int8_t layout, speed_index;
    uint8_t unknown_14[10];
    uint8_t invert_vertical, invert_horizontal, option;
};
static_assert(offsetof(Profile, layout) == 0x12 && offsetof(Profile, speed_index) == 0x13);
static_assert(offsetof(Profile, invert_vertical) == 0x1e && offsetof(Profile, option) == 0x20);

struct TurnSpeed {
    float pitch, yaw;
};
struct SpeedTable {
    uint8_t unknown_00[0x140];
    TurnSpeed first;
};
static_assert(offsetof(SpeedTable, first) == 0x140 && sizeof(TurnSpeed) == 8);

struct StickPreferences {
    uint8_t unknown_00[0x10];
    uint64_t curve_relative;
    uint8_t unknown_18[0x18];
    float speed_adjustment[2];
};
static_assert(offsetof(StickPreferences, curve_relative) == 0x10);
static_assert(offsetof(StickPreferences, speed_adjustment) == 0x30);
struct StickCurve {
    uint8_t unknown_00[8];
    uint8_t data[1];
};
static_assert(offsetof(StickCurve, data) == 8);

const StickPreferences* preferences(int32_t player) {
    return game_function<D1_GAME_ABI const StickPreferences*(int32_t)>(0x005287f0)(player);
}

constexpr TurnSpeed kDefaultSpeed{__builtin_bit_cast(float, 0x3f860a92u), __builtin_bit_cast(float, 0x40060a92u)};

void set_preferences(PlayerPreferences& dest, TurnSpeed speed, const Profile* profile) {
    // Both initialization and reset write all 36 words of the binding table, in this order.
    constexpr int32_t bindings[] = {
        10, 11, 13, 12, 15, 14, 0, 1, 8, 9, 0, 11, 11, 2, 6, 7, 4, 5,
        4, 10, 11, 3, 2, 4, 5, 15, 14, 2, 13, 2, 3, 7, 4, 12, 8, 9,
    };
    dest.turn_speed[0] = speed.yaw;
    dest.turn_speed[1] = speed.pitch;
    auto& s = dest.settings;
    static_assert(sizeof(bindings) == sizeof(s.unknown_00));
    std::memcpy(s.unknown_00, bindings, sizeof(bindings));
    s.stick_layout = profile ? profile->layout : 0;
    s.unknown_92 = profile ? profile->option : 0;
    s.negate_look_vertical = profile ? profile->invert_vertical : 0;
    s.negate_look_horizontal = profile ? profile->invert_horizontal : 0;
    s.negate_axes_6_7 = 0;
    dest.unknown_9e[0] = dest.unknown_9e[1] = 0;
    dest.scale[0] = dest.scale[1] = 1.0f;
}

void clear_bindings(InputAbstractionPlayer& state) {
    for (auto& button : state.buttons) button.unknown_10 = kInputNoBinding;
}

float axis(int16_t raw) {
    const float v = float(raw) * (1.0f / 32767.0f);
    return v <= -1.0f ? -1.0f : v >= 1.0f ? 1.0f : v;
}

void apply_curve(int32_t player, float* pair) {
    if (!globals().custom_dead_zones) return;
    const StickPreferences* cfg = preferences(player);
    if (!cfg || !cfg->curve_relative) return;
    const auto address = reinterpret_cast<uintptr_t>(&cfg->curve_relative) + cfg->curve_relative;
    if (!address) return;
    const auto* curve = reinterpret_cast<const StickCurve*>(address);
    const float length = std::sqrt(pair[0] * pair[0] + pair[1] * pair[1]);
    using Evaluate = D1_GAME_ABI float(const void*, float);
    float response = game_function<Evaluate>(0x00239650)(curve->data, length);
    if (!(response >= 0.0f)) response = 0.0f;  // unordered also goes to zero
    float scale = 1.0f;
    if (std::fabs(length) - 0.0001f >= 0.0f) {
        if (response - 1.0f >= 0.0f) response = 1.0f;
        scale = response / length;
    }
    pair[0] *= scale;
    pair[1] *= scale;
}
}  // namespace

D1_GAME_ABI void input_abstraction_initialize() {
    game_function<D1_GAME_ABI uint32_t()>(0x000ad120)();
    auto& g = globals();
    std::memset(&g, 0, sizeof(g));
    for (int p = 0; p < kInputPlayers; ++p) {
        set_preferences(g.preferences[p], kDefaultSpeed, nullptr);
        g.active[p] = game_function<D1_GAME_ABI uint8_t(int32_t)>(0x000ad470)(p);
        clear_bindings(g.players[p]);
    }
    g.time_ms = game_function<D1_GAME_ABI uint32_t()>(0x000697a0)();
    g.initialized = 1;
    game_function<D1_GAME_ABI uint64_t()>(0x000ad140)();
}
D1_FAITHFUL(00925ee0, input_abstraction_initialize);

D1_GAME_ABI void input_abstraction_dispose() {
    std::memset(&globals(), 0, sizeof(Abstraction));
}
D1_FAITHFUL(009261d0, input_abstraction_dispose);

D1_GAME_ABI void input_abstraction_initialize_for_new_map() {
    for (auto& player : indirect().players) clear_bindings(player);
    globals().custom_dead_zones = 1;
}
D1_FAITHFUL(009261f0, input_abstraction_initialize_for_new_map);

D1_GAME_ABI void input_abstraction_dispose_from_old_map() {
    globals().custom_dead_zones = 0;
}
D1_FAITHFUL(009262f0, input_abstraction_dispose_from_old_map);

D1_GAME_ABI void input_abstraction_sticks_to_float(int32_t player, const int16_t* sticks, float* out) {
    for (int i = 0; i < 4; i += 2) {
        out[i] = axis(sticks[i]);
        out[i + 1] = axis(sticks[i + 1]);
        apply_curve(player, out + i);
    }
}
D1_FAITHFUL(00926320, input_abstraction_sticks_to_float);

D1_GAME_ABI void input_abstraction_reset_player(uint32_t player) {
    if (player >= kInputPlayers) return;
    const auto* profile = game_function<D1_GAME_ABI const Profile*(uint32_t)>(0x009496e0)(player);
    if (!profile) return;
    const auto* table = game_function<D1_GAME_ABI const SpeedTable*()>(0x00526f80)();
    TurnSpeed speed = kDefaultSpeed;
    if (table) {
        // 00926632 sign-extends the index and does no bounds check (B0296).
        const auto addr = reinterpret_cast<uintptr_t>(&table->first) + intptr_t(profile->speed_index) * sizeof(TurnSpeed);
        std::memcpy(&speed, reinterpret_cast<const void*>(addr), sizeof(speed));
    }
    auto& g = globals();
    clear_bindings(g.players[player]);
    set_preferences(g.preferences[player], speed, profile);
}
D1_FAITHFUL(00926600, input_abstraction_reset_player);

D1_GAME_ABI void* input_abstraction_copy_preferences(void* dest, int32_t player) {
    return std::memcpy(dest, &indirect().preferences[player], sizeof(PlayerPreferences));
}
D1_FAITHFUL(00928520, input_abstraction_copy_preferences);

D1_GAME_ABI InputAbstractionPlayer* input_abstraction_player_state(int32_t player) {
    return &input_abstraction_player(player);
}
D1_FAITHFUL(00928560, input_abstraction_player_state);

D1_GAME_ABI void input_abstraction_turn_speed(int32_t player, float* out) {
    const auto& g = globals();
    out[0] = g.preferences[player].turn_speed[0];
    out[1] = g.preferences[player].turn_speed[1];
    if (g.custom_dead_zones) {
        if (const auto* cfg = preferences(player)) {
            out[0] = cfg->speed_adjustment[0] + out[0];
            out[1] = cfg->speed_adjustment[1] + out[1];
        }
    }
}
D1_FAITHFUL(00928590, input_abstraction_turn_speed);

D1_GAME_ABI uint8_t input_abstraction_button_frames(int32_t player, uint32_t index) {
    const auto& b = indirect().players[player].buttons[index];
    if (b.flags & 1) return 0;
    if (b.unknown_10 != kInputNoBinding && b.unknown_10 != b.unknown_0c) return 0;
    return b.down_frames;
}
D1_FAITHFUL(00928610, input_abstraction_button_frames);

D1_GAME_ABI void input_abstraction_look_rate(const InputAbstractionPlayer* state, const float* turn_speed,
                                            uint8_t alternate, float* out, float dt) {
    const auto& a = state->axes;
    const int vertical = alternate ? 6 : 4;
    float yaw = a[3], pitch = a[vertical + 1];
    if (state->look_per_frame && dt > 0.0001f) {
        yaw += a[2] / dt;
        pitch += a[vertical] / dt;
    }
    const float y = pitch * turn_speed[1];
    out[0] = yaw * turn_speed[0];
    out[1] = y;
}
D1_FAITHFUL(00928670, input_abstraction_look_rate);

}  // namespace d1::engine
