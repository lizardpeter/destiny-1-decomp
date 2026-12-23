// c_dead_camera's update (008e1330): the camera of a dead player follows the body and turns to the killer. The
// file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv), the class's is RTTI's.
#include "omaha/camera/dead_camera.h"

#include <cstring>

namespace d1::omaha {

namespace {

__m128 xyz(__m128 v) { return _mm_and_ps(v, _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0))); }

int32_t virtual_object(DeadCamera* camera, int slot) {
    return reinterpret_cast<D1_GAME_ABI int32_t (*)(DeadCamera*)>(camera->functions[slot])(camera);
}
int32_t unit_of(DeadCamera* camera) { return virtual_object(camera, 3); }
int32_t body_of(DeadCamera* camera) { return virtual_object(camera, 4); }

const CameraSettings* settings() { return game_function<D1_GAME_ABI const CameraSettings*()>(0x00526f80)(); }
const uint8_t* view_state(DeadCamera* camera) {
    return game_function<D1_GAME_ABI const uint8_t*(int32_t)>(0x008f2610)(camera->view);
}
int32_t resolve(const ObjectReference* r) { return game_function<D1_GAME_ABI int32_t(const ObjectReference*)>(0x00071f60)(r); }

// An element of one of the engine's object tables (data +0x08, stride +0x10).
const uint8_t* table_element(uint64_t table, int32_t handle) {
    return image_global<const uint8_t*>(table + 8) + uint32_t(uint32_t(handle & 0x1fff) * image_global<uint32_t>(table + 0x10));
}

// The body's middle, raised by the tag's height.
__m128 body_point(int32_t body) {
    alignas(16) __m128 centre = _mm_or_ps(
        xyz(_mm_load_ps(reinterpret_cast<const float*>(table_element(0x02692220, body) + 0x60))), _mm_setr_ps(0, 0, 0, 1.0f));
    const __m128 p = game_function<D1_GAME_ABI __m128(int32_t, const __m128*)>(0x002dd940)(body, &centre);
    const __m128 up = _mm_mul_ps(_mm_set1_ps(settings()->dead_height), _mm_setr_ps(0, 0, 1.0f, 0));
    return _mm_add_ps(p, xyz(up));
}

// Whether the unit's part 3 has an object whose data says not to follow the body (+0x718).
bool unit_body_hidden(DeadCamera* camera) {
    const uint8_t* part = game_function<D1_GAME_ABI const uint8_t*(int32_t, int32_t)>(0x00bcf4a0)(unit_of(camera), 3);
    if (!part) return false;
    const uint8_t* e = table_element(0x026897f0, *reinterpret_cast<const int32_t*>(part + 0x18));
    e -= uint64_t(int64_t(image_global<int32_t>(0x026897f0 + 0x28))) & *reinterpret_cast<const uint64_t*>(e + 8);
    const int32_t tag = *reinterpret_cast<const int32_t*>(e + 0xc0c);
    return tag != -1 && tag_data(tag)[0x718] != 0;
}

// Stays where the view is, looking where it looks.
void stay_at_view(DeadCamera* camera) {
    const __m128 at = _mm_or_ps(xyz(_mm_loadu_ps(reinterpret_cast<const float*>(view_state(camera)))), _mm_setr_ps(0, 0, 0, 1.0f));
    const __m128 forward = xyz(_mm_loadu_ps(reinterpret_cast<const float*>(view_state(camera) + 0x28)));
    camera->position = at;
    camera->has_position = 1;
    camera->target = _mm_add_ps(at, xyz(_mm_mul_ps(forward, image_global<__m128>(0x0273c0e0))));
    camera->has_target = 1;
    camera->distance = 0;
    camera->fixed = 1;
}

void approach(__m128& value, uint8_t& has, __m128 to, float share) {
    value = has ? _mm_add_ps(value, _mm_mul_ps(_mm_sub_ps(to, value), _mm_set1_ps(share))) : to;
    has = 1;
}

void store3(float out[3], __m128 v) {
    alignas(16) float f[4];
    _mm_store_ps(f, v);
    std::memcpy(out, f, 12);
}

void put(CameraResult* result, int offset, uint32_t v) { std::memcpy(reinterpret_cast<uint8_t*>(result) + offset, &v, 4); }

}  // namespace

void dead_camera_follow(float seconds, DeadCamera* camera, CameraResult* result, float share) {
    const int32_t body = body_of(camera);
    const CameraSettings* tag = settings();
    if (!camera->fixed) {
        const int32_t followed = body_of(camera);
        bool stay = false;
        if (followed == -1) {
            stay = !camera->fixed;
        } else {
            alignas(16) const __m128 p = body_point(followed);
            approach(camera->position, camera->has_position, p, share);
            ObjectReference reference;
            game_function<D1_GAME_ABI void(ObjectReference*, int32_t)>(0x00072050)(&reference, body);
            result->body = reference;
            result->unknown_0c4 = 1;
            result->flags |= 0x40;
            stay = unit_body_hidden(camera) || game_function<D1_GAME_ABI bool(const __m128*)>(0x00133a80)(&p);
        }
        if (stay) stay_at_view(camera);
    }

    if ((camera->killer.identifier == camera->killer.object && camera->killer.object == -1) || resolve(&camera->killer) == body) {
        // No killer, or the player: looks at the body.
        if (!camera->fixed) {
            const __m128 forward = xyz(_mm_loadu_ps(reinterpret_cast<const float*>(view_state(camera) + 0x28)));
            camera->target = _mm_add_ps(forward, camera->position);
            camera->has_target = 1;
        } else {
            const int32_t followed = body_of(camera);
            if (followed != -1) approach(camera->target, camera->has_target, body_point(followed), share);
        }
    } else if (resolve(&camera->killer) != -1) {
        approach(camera->target, camera->has_target,
                 game_function<D1_GAME_ABI __m128(int32_t)>(0x002dd860)(camera->killer.object), share);
    } else if (!camera->has_target) {
        stay_at_view(camera);
    }

    store3(result->position, camera->position);
    alignas(16) const __m128 look = _mm_sub_ps(camera->target, camera->position);
    alignas(16) const __m128 down = _mm_setr_ps(0, 0, -1.0f, 0);
    store3(result->forward, game_function<D1_GAME_ABI __m128(const __m128*, const __m128*)>(0x00099f80)(&look, &down));
    game_function<D1_GAME_ABI void(float*, const float*)>(0x00090bc0)(camera->angles, result->forward);
    const float least = -tag->dead_pitch_least;
    camera->angles[1] = least > camera->angles[1] ? least : camera->angles[1];  // (vmaxss)
    game_function<D1_GAME_ABI void(float*, const float*)>(0x00090c20)(result->forward, camera->angles);
    game_function<D1_GAME_ABI void(const float*, float*)>(0x000a8ad0)(result->forward, result->up);

    uint8_t* const raw = reinterpret_cast<uint8_t*>(result);
    bool blend_all = true;
    if (camera->fixed) {
        result->flags |= 0x10;
        result->blend_seconds = 0.0f;
    } else {
        float left = settings()->dead_blend_seconds - camera->seconds;
        left = 0.0f > left ? 0.0f : settings()->dead_blend_seconds - camera->seconds;
        result->blend_seconds = left;
        put(result, 0x128, 0);
        raw[0x11c] = 3;
        blend_all = camera->seconds == 0.0f;
        if (blend_all) result->distance = tag->dead_distance;
    }
    if (blend_all) {
        put(result, 0x138, 0);
        raw[0x120] = 3;
    }
    float effect[2];
    std::memcpy(effect, tag->dead_effect, 8);
    if (effect[0] > 0.0001f || effect[1] > 0.0001f) {
        put(result, 0x1b4, 1);
        put(result, 0x188, tag->dead_effect[0]);
        put(result, 0x190, 0);
        put(result, 0x18c, tag->dead_effect[1]);
        for (int i = 0; i < 4; ++i) put(result, 0x170 + 4 * i, tag->dead_effect[2 + i]);
        put(result, 0x180, 0);
        put(result, 0x184, 0);
        raw[0x1b8] = 1;
    }
    camera->seconds = seconds + camera->seconds;
    result->unknown_030 = camera->unknown_ac;
    std::memcpy(result->offset, image_global<const float*>(0x01905100), 12);
    std::memcpy(result->unknown_054, image_global<const float*>(0x01905100), 12);
    result->distance = camera->distance;
    result->flags |= 1;
    game_function<D1_GAME_ABI void(CameraResult*)>(0x008ef1c0)(result);
}

D1_GAME_ABI void dead_camera_update(float seconds, DeadCamera* camera, void*, CameraResult* result) {
    dead_camera_follow(seconds, camera, result, 0.1f);  // B0268: the share is per frame, whatever its length
}
D1_FAITHFUL(008e1330, dead_camera_update);

}  // namespace d1::omaha
