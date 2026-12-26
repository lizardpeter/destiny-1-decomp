// Return all four lanes. Arrange the geometry types exactly as the two call conventions require.
#include <cstring>
#include <xmmintrin.h>

#include "d1/image.h"
#include "evil/shared/engine/source/engine/math/affine_types.h"

using V = __m128;
using In = const V*;
using Out = V*;
using d1::affine::Transform;

extern "C" int frame_call(uint64_t va, void* address, V* a, Transform* transform) {
    float angles[2];
    std::memcpy(angles, a, sizeof(angles));
    switch (va) {
    case 0x903f0:
        reinterpret_cast<D1_GAME_ABI void (*)(const Transform*, Out)>(address)(transform, a);
        break;
    case 0x904e0:
    case 0x905e0:
        reinterpret_cast<D1_GAME_ABI void (*)(In, Transform*)>(address)(a, transform);
        break;
    case 0x93a50:
        a[4] = reinterpret_cast<D1_GAME_ABI V (*)(In, In)>(address)(a, a + 1);
        break;
    case 0x94460:
        a[4] = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In)>(address)(a, a + 1, a + 2);
        break;
    case 0x97b50:
        a[4] = reinterpret_cast<D1_GAME_ABI V (*)(const float*)>(address)(angles);
        if (std::memcmp(angles, a, sizeof(angles))) return -1;
        break;
    case 0x97c30:
        a[4] = reinterpret_cast<D1_GAME_ABI V (*)(float, float)>(address)(angles[0], angles[1]);
        break;
    case 0x98130:
        a[4] = reinterpret_cast<D1_GAME_ABI V (*)(In)>(address)(a);
        break;
    case 0x98230:
        reinterpret_cast<D1_GAME_ABI void (*)(In, Out, Out)>(address)(a, a + 1, a + 2);
        break;
    case 0x99840:
        reinterpret_cast<D1_GAME_ABI void (*)(In, In, Out)>(address)(a, a + 1, a + 2);
        break;
    default:
        return -1;
    }
    return 0;
}
