// Inverse transforms and basis conversion. Names and source path are proposals.
#include <xmmintrin.h>

#include "affine_types.h"
#include "d1/image.h"

namespace d1 {
namespace {
using namespace affine;

float inverse_scale(float scale) {
    // B0316: preserve the finite reciprocal near zero, even for negative zero.
    constexpr float limit = 0.0001f;
    const float positive = scale - limit >= 0.0f ? scale : limit;
    const float negative = scale + limit >= 0.0f ? -limit : scale;
    return 1.0f / (scale >= 0.0f ? positive : negative);
}

Triple apply_transpose(const Basis& basis, Triple v) {
    return {dot(v, basis.first), dot(v, basis.second), dot(v, basis.third)};
}

D1_GAME_ABI void invert_transform(const Transform* m, Transform* out) {
    const Basis b = m->basis;
    Triple offset{-m->translation.x, -m->translation.y, -m->translation.z};
    float scale = 1.0f;
    if (m->scale != 1.0f) {
        scale = inverse_scale(m->scale);
        offset = {scale * offset.x, scale * offset.y, scale * offset.z};
    }
    out->scale = scale;
    out->basis = {{b.first.x, b.second.x, b.third.x},
                  {b.first.y, b.second.y, b.third.y},
                  {b.first.z, b.second.z, b.third.z}};
    out->translation = apply_transpose(b, offset);
}
D1_FAITHFUL(000a7520, invert_transform);

D1_GAME_ABI float* basis_to_quaternion(const Basis* b, float q[4]) {
    const auto m = [b](int column, int row) {
        const Triple& v = column == 0 ? b->first : (column == 1 ? b->second : b->third);
        return row == 0 ? v.x : (row == 1 ? v.y : v.z);
    };
    const auto half_root = [](float v) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(v))) * 0.5f; };
    const float trace = (m(0, 0) + m(1, 1)) + m(2, 2);
    if (trace > 0.0f) {
        q[3] = half_root(trace + 1.0f);
        const float scale = 0.25f / q[3];
        q[0] = scale * (m(1, 2) - m(2, 1));
        q[1] = scale * (m(2, 0) - m(0, 2));
        q[2] = scale * (m(0, 1) - m(1, 0));
    } else {
        // The largest diagonal wins, keeping the earlier column on ties.
        int i = m(1, 1) > m(0, 0) ? 1 : 0;
        if (m(2, 2) > m(i, i)) i = 2;
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        q[i] = half_root(((m(i, i) - m(j, j)) - m(k, k)) + 1.0f);
        const float scale = 0.25f / q[i];
        q[3] = scale * (m(j, k) - m(k, j));
        q[j] = scale * (m(j, i) + m(i, j));
        q[k] = scale * (m(k, i) + m(i, k));
    }
    if (q[3] < 0.0f) {
        for (int i = 0; i < 4; ++i) q[i] = -q[i];
    }
    return q;
}
D1_FAITHFUL(000a7930, basis_to_quaternion);

D1_GAME_ABI Triple* transform_vector(const Transform* m, const Triple* v, Triple* out) {
    Triple local = *v;
    if (m->scale != 1.0f) local = {v->x * m->scale, v->y * m->scale, v->z * m->scale};
    *out = apply(m->basis, local);
    return out;
}
D1_FAITHFUL(000a8030, transform_vector);

Triple undo_scale_and_basis(const Transform& m, Triple v) {
    if (m.scale != 1.0f) {
        const float inv = inverse_scale(m.scale);
        v = {v.x * inv, v.y * inv, v.z * inv};
    }
    return apply_transpose(m.basis, v);
}

D1_GAME_ABI Triple* inverse_transform_point(const Transform* m, const Triple* point, Triple* out) {
    const Triple offset{point->x - m->translation.x, point->y - m->translation.y, point->z - m->translation.z};
    *out = undo_scale_and_basis(*m, offset);
    return out;
}
D1_FAITHFUL(000a8140, inverse_transform_point);

D1_GAME_ABI Triple* inverse_transform_vector(const Transform* m, const Triple* v, Triple* out) {
    *out = undo_scale_and_basis(*m, *v);
    return out;
}
D1_FAITHFUL(000a8220, inverse_transform_vector);

}  // namespace
}  // namespace d1
