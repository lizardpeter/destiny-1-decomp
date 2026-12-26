// Single-precision transforms, stored as a uniform scale, three columns and a translation.
// Names and source path are proposals. The scalar instructions have no alignment requirement.
#include <cstddef>

#include "d1/image.h"

namespace d1 {
namespace {

struct Triple {
    float x, y, z;
};

struct Basis {
    Triple first, second, third;
};

struct Transform {
    float scale;
    Basis basis;
    Triple translation;
};

static_assert(sizeof(Triple) == 12 && offsetof(Triple, y) == 4 && offsetof(Triple, z) == 8);
static_assert(sizeof(Basis) == 36 && offsetof(Basis, second) == 12 && offsetof(Basis, third) == 24);
static_assert(sizeof(Transform) == 52 && offsetof(Transform, basis) == 4 && offsetof(Transform, translation) == 40);

Triple cross(Triple a, Triple b) {
    return {a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, a.x * b.y - a.y * b.x};
}

float dot(Triple a, Triple b) {
    return (a.x * b.x + a.y * b.y) + a.z * b.z;
}

Triple apply(const Basis& m, Triple v) {
    return {(v.x * m.first.x + v.y * m.second.x) + v.z * m.third.x,
            (v.x * m.first.y + v.y * m.second.y) + v.z * m.third.y,
            (v.x * m.first.z + v.y * m.second.z) + v.z * m.third.z};
}

void set_axes(Basis& m, const Triple* first, const Triple* third) {
    m.first = *first;
    m.second = cross(*third, *first);
    m.third = *third;
}

D1_GAME_ABI void transform_from_axes(Transform* out, const Triple* first, const Triple* third) {
    out->scale = 1.0f;
    set_axes(out->basis, first, third);
    out->translation = {};
}
D1_FAITHFUL(000a7690, transform_from_axes);

D1_GAME_ABI void transform_from_origin_axes(Transform* out, const Triple* origin,
                                             const Triple* first, const Triple* third) {
    out->scale = 1.0f;
    set_axes(out->basis, first, third);
    // B0292: the clear precedes the origin read, observable for origin == &out->translation.
    out->translation = {};
    out->translation = *origin;
}
D1_FAITHFUL(000a7b00, transform_from_origin_axes);

D1_GAME_ABI void compose_transforms(const Transform* a, const Transform* b, Transform* out) {
    // Both operands may alias the destination. Composition scales the rotated translation;
    // transform_point below instead scales the input before multiplying by the basis.
    const Basis product{apply(a->basis, b->basis.first), apply(a->basis, b->basis.second),
                        apply(a->basis, b->basis.third)};
    const Triple offset = apply(a->basis, b->translation);
    const Triple translation{a->translation.x + a->scale * offset.x,
                             a->translation.y + a->scale * offset.y,
                             a->translation.z + a->scale * offset.z};
    out->basis = product;
    out->translation = translation;
    out->scale = a->scale * b->scale;
}
D1_FAITHFUL(000a7d00, compose_transforms);

D1_GAME_ABI Triple* transform_point(const Transform* m, const Triple* point, Triple* out) {
    const Triple v = apply(m->basis, {m->scale * point->x, m->scale * point->y, m->scale * point->z});
    *out = {v.x + m->translation.x, v.y + m->translation.y, v.z + m->translation.z};
    return out;
}
D1_FAITHFUL(000a7fb0, transform_point);

D1_GAME_ABI Triple* transform_direction(const Transform* m, const Triple* v, Triple* out) {
    *out = apply(m->basis, *v);
    return out;
}
D1_FAITHFUL(000a80c0, transform_direction);

D1_GAME_ABI Basis* basis_from_axes(Basis* out, const Triple* first, const Triple* third) {
    set_axes(*out, first, third);
    return out;
}
D1_FAITHFUL(000a8350, basis_from_axes);

D1_GAME_ABI void mix_axis_cross(float s, float c, Triple* v, const Triple* axis) {
    const Triple w = cross(*axis, *v);
    *v = {v->x * c + w.x * s, v->y * c + w.y * s, w.z * s + v->z * c};
}
D1_FAITHFUL(000a8900, mix_axis_cross);

D1_GAME_ABI void mix_axis_pair(float s, float c, Triple* a, Triple* b) {
    const Triple old = *a;
    *a = {old.x * c + s * b->x, old.y * c + s * b->y, old.z * c + s * b->z};
    *b = {c * b->x - old.x * s, c * b->y - old.y * s, c * b->z - old.z * s};
}
D1_FAITHFUL(000a8980, mix_axis_pair);

D1_GAME_ABI void split_along_axis(const Triple* v, const Triple* axis, Triple* along, Triple* across) {
    const float denom = dot(*axis, *axis);
    if (denom == 0.0f) {
        *along = {};
        *across = *v;
        return;
    }
    const float scale = dot(*axis, *v) / denom;
    *along = {axis->x * scale, scale * axis->y, scale * axis->z};
    *across = {v->x - along->x, v->y - along->y, v->z - along->z};
}
D1_FAITHFUL(000a95a0, split_along_axis);

}  // namespace
}  // namespace d1
