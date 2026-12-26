// Scalar direction and basis utilities. Names and source path are provisional.
#include <bit>
#include <xmmintrin.h>

#include "d1/image.h"
#include "affine_types.h"

namespace d1 {
namespace {
using affine::Triple;

float root(float value) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(value))); }
float masked(float value, uint64_t va) {
    return std::bit_cast<float>(std::bit_cast<uint32_t>(value) & image_global<uint32_t>(va));
}
float flip(float value, uint64_t va) {
    return std::bit_cast<float>(std::bit_cast<uint32_t>(value) ^ image_global<uint32_t>(va));
}
Triple cross(Triple a, Triple b) {
    return {a.y * b.z - b.y * a.z, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Triple axis(uint64_t va) { return *image_global<const Triple*>(va); }

struct Normalization {
    float epsilon, numerator;
    uint64_t mask;

    bool small(float v) const { return masked(v, mask) < epsilon; }
    bool near(Triple a, Triple b) const {
        return small(a.x - b.x) && small(a.y - b.y) && small(a.z - b.z);
    }
    bool apply(Triple& a) const {
        const float length = root(dot(a, a));
        if (small(length)) return false;
        const float multiplier = numerator / length;
        a = {a.x * multiplier, a.y * multiplier, a.z * multiplier};
        return length != 0.f;
    }
};

D1_GAME_ABI Triple* perpendicular_from_xy(const Triple* direction, Triple* out) {
    const Triple v = *direction;
    const float length = root((v.y * v.y + v.x * v.x) + 0.f);
    Triple side;
    if (masked(length, 0x01612ff0) < image_global<float>(0x01612b34) || length == 0.f) {
        side = axis(0x01905108);
    } else {
        const float scale = image_global<float>(0x01612b38) / length;
        side = {v.y * scale, flip(v.x * scale, 0x01613000), scale * 0.f};
    }
    *out = cross(side, v);
    return out;
}
D1_FAITHFUL(000a8ad0, perpendicular_from_xy);

D1_GAME_ABI void basis_from_forward(const Triple* forward, const Triple* up, Triple* first,
                                    Triple* second, Triple* third) {
    const Normalization norm{image_global<float>(0x01612b3c), image_global<float>(0x01612b40), 0x01613010};
    *first = *forward;
    if (!norm.apply(*first)) *first = axis(0x01905108);
    *second = cross(*up, *first);
    if (!norm.apply(*second)) {
        Triple reference = axis(0x01905118);
        if (norm.near(*first, reference) || norm.near(*first, axis(0x01905130)))
            reference = axis(0x01905108);
        *second = cross(reference, *first);
        norm.apply(*second);
    }
    *third = cross(*first, *second);
    norm.apply(*third);
}
D1_FAITHFUL(000a8be0, basis_from_forward);

D1_GAME_ABI void basis_from_up(const Triple* forward, const Triple* up, Triple* first,
                               Triple* second, Triple* third) {
    const Normalization norm{image_global<float>(0x01612b44), image_global<float>(0x01612b48), 0x01613020};
    *third = *up;
    if (!norm.apply(*third)) *third = axis(0x01905118);
    *second = cross(*third, *forward);
    if (!norm.apply(*second)) {
        Triple reference = axis(0x01905108);
        if (norm.near(*third, reference) || norm.near(*third, axis(0x01905120)))
            reference = axis(0x01905118);
        *second = cross(*third, reference);
        norm.apply(*second);
    }
    *first = cross(*second, *third);
    norm.apply(*first);
}
D1_FAITHFUL(000a8ef0, basis_from_up);

D1_GAME_ABI bool limit_direction_angle(float sine, float cosine, const Triple* direction,
                                       const Triple* reference, Triple* out) {
    const Triple v = *reference;
    if (dot(*direction, v) >= cosine) {
        *out = *direction;
        return false;
    }
    const Normalization norm{image_global<float>(0x01612b8c), image_global<float>(0x01612b90), 0x01613060};
    Triple normal = cross(v, *direction);
    if (!norm.apply(normal)) {
        const float x = masked(v.x, norm.mask), y = masked(v.y, norm.mask), z = masked(v.z, norm.mask);
        if (y >= x && z >= x)
            normal = {0.f, v.z, flip(v.y, 0x01613070)};
        else if (z >= y)
            normal = {flip(v.z, 0x01613070), 0.f, v.x};
        else
            normal = {v.y, flip(v.x, 0x01613070), 0.f};
        norm.apply(normal);
    }

    const float along = (norm.numerator - cosine) * dot(normal, v);
    const Triple side = cross(v, normal);
    *out = {(v.x * cosine + normal.x * along) - side.x * sine,
            (v.y * cosine + normal.y * along) - side.y * sine,
            (v.z * cosine + normal.z * along) - side.z * sine};
    return true;
}
D1_FAITHFUL(000a9290, limit_direction_angle);

D1_GAME_ABI void split_axis_projection(const Triple* v, const Triple* unit, Triple* residual, Triple* projection) {
    Triple local;
    // B0335: projection is stored before rereading v for the optional residual.
    if (!projection) projection = &local;
    const float along = dot(*v, *unit);
    projection->x = unit->x * along;
    projection->y = along * unit->y;
    projection->z = along * unit->z;
    if (residual) {
        residual->x = v->x - projection->x;
        residual->y = v->y - projection->y;
        residual->z = v->z - projection->z;
    }
}
D1_FAITHFUL(000a94f0, split_axis_projection);

}  // namespace
}  // namespace d1
