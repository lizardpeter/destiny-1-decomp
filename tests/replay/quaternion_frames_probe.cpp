// Preserve all four quaternion lanes, including the sign convention.
#include <xmmintrin.h>
#include "d1/image.h"

using V = __m128;
extern "C" void quaternion_frame_call(void* address, int arity, const V* v, V* out) {
    using P = const V*;
    switch (arity) {
    case 1: *out = reinterpret_cast<D1_GAME_ABI V (*)(P)>(address)(v); break;
    case 2: *out = reinterpret_cast<D1_GAME_ABI V (*)(P, P)>(address)(v, v + 1); break;
    case 3: *out = reinterpret_cast<D1_GAME_ABI V (*)(P, P, P)>(address)(v, v + 1, v + 2); break;
    }
}
