// c_respawning_camera's update (008f7730). The file path is a proposal (docs/source-tree.md); the names are made up
// (records/names.tsv), the class's is RTTI's.
#include "omaha/camera/respawning_camera.h"

#include <cmath>
#include <cstring>

namespace d1::omaha {

namespace {

template <class F>
F* fn(uint64_t va) { return game_function<F>(va); }

constexpr uint64_t kUnits = 0x026897f0, kObjects = 0x02692220;
constexpr float kPi = 3.14159274f;

const uint8_t* unit_data(int32_t handle) {
    const uint8_t* e = image_global<const uint8_t*>(kUnits + 8) + uint32_t(uint32_t(handle & 0x1fff) * image_global<uint32_t>(kUnits + 0x10));
    return e - (uint64_t(int64_t(image_global<int32_t>(kUnits + 0x28))) & *reinterpret_cast<const uint64_t*>(e + 8));
}
const float* object_data(int32_t handle) {
    return reinterpret_cast<const float*>(image_global<const uint8_t*>(kObjects + 8) +
                                          uint32_t(uint32_t(handle & 0x1fff) * image_global<uint32_t>(kObjects + 0x10)));
}
bool alive(int32_t unit) { return (3u >> (unit_data(unit)[0x42] & 31)) & 1; }  // state +0x42 is 0 or 1

int32_t watched(RespawningCamera* camera) {
    return reinterpret_cast<D1_GAME_ABI int32_t (*)(RespawningCamera*)>(camera->functions[3])(camera);
}
int32_t carrier(int32_t unit) { return fn<D1_GAME_ABI int32_t(int32_t)>(0x00bcf8a0)(unit); }
int32_t object_of(int32_t unit) { return fn<D1_GAME_ABI int32_t(int32_t)>(0x006ed8f0)(unit); }
float default_unknown_30() { return fn<D1_GAME_ABI float()>(0x008f26e0)(); }
bool film_played() { return fn<D1_GAME_ABI bool()>(0x00906f70)(); }
void wrap_angles(float* a) { fn<D1_GAME_ABI void(float*)>(0x008f67a0)(a); }
void axes_from_angles(CameraResult* r, const float* angles) {
    fn<D1_GAME_ABI void(float*, const float*)>(0x00090c20)(r->forward, angles);
}
void up_from_forward(CameraResult* r) { fn<D1_GAME_ABI void(const float*, float*)>(0x000a8ad0)(r->forward, r->up); }

void refer_to_body(CameraResult* r, int32_t unit) {
    ObjectReference reference;
    fn<D1_GAME_ABI void(ObjectReference*, int32_t)>(0x00072050)(&reference, object_of(carrier(unit)));
    r->body = reference;
    r->unknown_0c4 = 1;
    r->flags |= 0x40;
}
void take_unit_values(CameraResult* r, int32_t unit) {
    uint8_t* const raw = reinterpret_cast<uint8_t*>(r);
    fn<D1_GAME_ABI void(int32_t, void*)>(0x00bcee10)(carrier(unit), raw + 0x98);
    raw[1] |= 0x20;
}

// What 004cbcc0 says about the view of a unit that rides or carries something, as far as it is read here.
struct UnitView {
    int32_t unit;            // +0x00
    uint8_t unknown_04[4];
    int32_t tag;             // +0x08 (-1: none)
    uint8_t unknown_0c[4];
    int64_t definition;      // +0x10 offset in the tag
    uint8_t unknown_18[0x2c];
    int32_t target;          // +0x44
    float zoom;              // +0x48
    int32_t seat;            // +0x4c
    uint8_t unknown_50[0x10];
};
static_assert(sizeof(UnitView) == 0x60 && offsetof(UnitView, target) == 0x44);

// Behind the view of a living unit.
void watch_view(RespawningCamera* camera, int32_t unit, CameraResult* result, const RespawningCameraStep* step) {
    float offset[3];
    fn<D1_GAME_ABI void(int32_t, float*, float*, float*, float*, float*, void*)>(0x008f8260)(
        unit, result->position, offset, result->offset, result->forward, result->up, &result->distance);
    alignas(16) UnitView view;
    fn<D1_GAME_ABI void(int32_t, UnitView*)>(0x004cbcc0)(unit, &view);
    const uint8_t* data = nullptr;
    const uint8_t* definition = nullptr;
    int32_t target = -1;
    if (view.tag != -1) {
        definition = reinterpret_cast<const uint8_t*>(uint64_t(tag_data(view.tag)) + uint64_t(view.definition));
        data = unit_data(view.unit);
        target = fn<D1_GAME_ABI int32_t(int32_t)>(0x006ed9f0)(view.target);
    }
    if (target == -1) target = watched(camera);

    // The angles go a part of the way to the view's.
    float wanted[2], way[2];
    fn<D1_GAME_ABI void(float*, const float*)>(0x00090bc0)(wanted, result->forward);
    way[1] = wanted[1] - camera->angles[1];
    way[0] = wanted[0] - camera->angles[0];
    wrap_angles(way);
    for (float& w : way) {
        if (w >= kPi) w += -6.28318548f;
        w *= 0.75f;
    }
    for (int i = 1; i >= 0; --i) {
        const float turn = camera->turn[i];
        float move = turn + (way[i] - turn) * 0.1f * 0.5f;  // B0271: per frame, whatever its length
        if (step) move *= step->turn;
        camera->angles[i] = move + camera->angles[i];
        camera->turn[i] = turn + turn;
    }
    wrap_angles(camera->angles);
    axes_from_angles(result, camera->angles);
    float* const f = result->forward;
    const float length = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (!(0.0001f > std::fabs(length))) {
        const float k = 1.0f / length;
        for (int i = 0; i < 3; ++i) f[i] = f[i] * k;
    }
    up_from_forward(result);
    result->unknown_030 = default_unknown_30();
    const float degrees = fn<D1_GAME_ABI float(float, const void*, const void*)>(0x002faed0)(
        view.zoom, data, reinterpret_cast<const void*>(uint64_t(definition) + 0xf0));
    if (definition && degrees * 0.0174532924f > 0.0f) result->unknown_030 = degrees * 0.0174532924f;

    if (target != -1) {
        if (!camera->restart && definition) {
            if (const int64_t limits = *reinterpret_cast<const int64_t*>(definition + 0x158)) {
                // The offset follows the unit's at no more than a speed.
                float d[3];
                for (int i = 0; i < 3; ++i) d[i] = offset[i] - camera->offset[i];
                const float speed = *reinterpret_cast<const float*>(definition + limits + 0x158);
                const float most = speed * (step ? step->follow_seconds : fn<D1_GAME_ABI float()>(0x00591b80)());  // B0271
                const float square = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
                if (most > 0.0f && square > most * most) {
                    const float k = most * (1.0f / std::sqrt(square));
                    for (int i = 0; i < 3; ++i) offset[i] = d[i] * k + camera->offset[i];
                }
            }
        }
        camera->restart = 0;
        for (int i = 0; i < 3; ++i) {
            camera->offset[i] = offset[i];
            result->position[i] = offset[i] + result->position[i];
        }
    }
    if (target != camera->target || view.seat != camera->seat)
        result->blend_seconds = 0.5f > result->blend_seconds ? 0.5f : result->blend_seconds;
    camera->seat = view.seat;
    camera->target = target;
    if (view.seat != -1) refer_to_body(result, unit);
    if (target == -1) {
        result->flags |= 1;
        std::memcpy(result->unknown_054, image_global<const float*>(0x01905100), 12);
        return;
    }
    take_unit_values(result, target);
    if (film_played() && fn<D1_GAME_ABI float()>(0x0093d580)() == 1.0f && alive(unit) &&
        !fn<D1_GAME_ABI bool(int32_t)>(0x008f94d0)(unit)) {
        uint8_t* const raw = reinterpret_cast<uint8_t*>(result);
        const float blend = 0.05f;
        result->blend_seconds = result->blend_seconds + blend;
        std::memcpy(raw + 0x148, &blend, 4);
        raw[0x124] = 1;
    }
    if (definition && (definition[5] & 2)) result->flags |= 0x20;
    result->flags |= 1;
    fn<D1_GAME_ABI void(int32_t, float*, int32_t)>(0x00bcf2a0)(target, result->unknown_054, 0);
}

// The player's stick turns the camera.
void turn_by_input(float seconds, RespawningCamera* camera, int32_t player) {
    const uint8_t* input = fn<D1_GAME_ABI const uint8_t*(int32_t)>(0x00928560)(player);
    const float base = fn<D1_GAME_ABI float()>(0x00527390)();
    const auto word = [&](int at) { int32_t v; std::memcpy(&v, input + at, 4); return v; };
    const auto value = [&](int at) { float v; std::memcpy(&v, input + at, 4); return v; };
    const float pressed = !(input[4] & 1) && (word(0x10) == 0x25 || word(0x10) == word(0xc)) ? value(8) : 0.0f;
    float stick[2], turn[2];
    fn<D1_GAME_ABI void(int32_t, float*)>(0x00928590)(player, stick);
    fn<D1_GAME_ABI void(float, const void*, const float*, int32_t, float*)>(0x00928670)(seconds, input, stick, 0, turn);
    const float faster = fn<D1_GAME_ABI float(float, float)>(0x012aaf40)(base, pressed);  // powf
    if (film_played()) return;
    camera->angles[0] = seconds * turn[0] + camera->angles[0];
    if (camera->distance != 0.0f) {
        const float k = faster * seconds * value(0x2c4);
        float around = k * fn<D1_GAME_ABI float()>(0x00527330)() / camera->distance;
        around = around > -1.57079637f ? around : -1.57079637f;
        around = around < 1.57079637f ? around : 1.57079637f;
        camera->angles[0] = camera->angles[0] - around;
    }
    camera->angles[1] = seconds * turn[1] + camera->angles[1];
    wrap_angles(camera->angles);
}

// Around a unit.
void watch_unit(float seconds, RespawningCamera* camera, int32_t unit, int32_t view, CameraResult* result) {
    float centre[3] = {0.0f, 0.0f, 0.0f};
    const int32_t object = object_of(unit);
    if (object != -1) std::memcpy(centre, object_data(object) + 0x60 / 4, 12);
    fn<D1_GAME_ABI void(int32_t, const float*, float*)>(0x00bceb00)(unit, centre, result->position);
    fn<D1_GAME_ABI void(int32_t, float*, int32_t)>(0x00bcf2a0)(unit, result->unknown_054, 0);
    float axes[2][4];
    fn<D1_GAME_ABI void(int32_t, float*, float*)>(0x00bcefb0)(unit, axes[0], axes[1]);  // (not used)
    result->position[2] = result->position[2] + 0.25f;
    std::memcpy(&result->distance, &camera->distance, 4);
    result->blend_seconds = 0.0f;
    result->unknown_030 = default_unknown_30();
    const uint32_t valid = 1;
    std::memcpy(&result->flags, &valid, 4);
    const int32_t player = fn<D1_GAME_ABI int32_t(int32_t)>(0x00945900)(view);
    if (player != -1 && !fn<D1_GAME_ABI bool(int32_t)>(0x008de9d0)(player)) turn_by_input(seconds, camera, player);

    const auto lowest = [] { return -fn<D1_GAME_ABI float()>(0x005278d0)(); };
    const auto highest = [] { return -fn<D1_GAME_ABI float()>(0x00527860)(); };
    const float pitch = camera->angles[1];
    const float limited = pitch > lowest() ? pitch : lowest();
    if (highest() > limited) {
        if (!(pitch > lowest())) camera->angles[1] = lowest();
    } else {
        camera->angles[1] = highest();
    }

    const float away = fn<D1_GAME_ABI float()>(0x005275c0)();
    const int32_t outer = carrier(unit);
    const int32_t outer_object = object_of(outer);
    const float radius = outer_object == -1 ? 1.0f : object_data(outer_object)[0x6c / 4];
    float larger = 1.0f;
    if (unit_data(outer)[0x42] == 1) larger = radius * 1.5f > 1.0f ? radius * 1.5f : 1.0f;
    camera->distance = away * larger > radius * 1.1f ? away * larger : radius * 1.1f;
    wrap_angles(camera->angles);
    axes_from_angles(result, camera->angles);
    up_from_forward(result);
    refer_to_body(result, unit);
    take_unit_values(result, unit);
}

}  // namespace

void respawning_camera_step(float seconds, RespawningCamera* camera, int32_t view, CameraResult* result,
                            const RespawningCameraStep* step) {
    const int32_t unit = watched(camera);
    if (unit == -1) return;
    if (alive(unit)) watch_view(camera, unit, result, step);
    else watch_unit(seconds, camera, unit, view, result);
    fn<D1_GAME_ABI void(CameraResult*)>(0x008ef1c0)(result);
}

D1_GAME_ABI void respawning_camera_update(float seconds, RespawningCamera* camera, int32_t view, CameraResult* result) {
    respawning_camera_step(seconds, camera, view, result, nullptr);
}
D1_FAITHFUL(008f7730, respawning_camera_update);

}  // namespace d1::omaha
