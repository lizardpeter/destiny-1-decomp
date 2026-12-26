// Dispatch the three packed call shapes and retain all four return lanes.
#include <xmmintrin.h>
#include "d1/image.h"

using V = __m128;
extern "C" void capsule_call(void* address, unsigned arity, const V* v, V* out) {
    using P = const V*;
    switch (arity) {
    case 2:
        *out = reinterpret_cast<D1_GAME_ABI V (*)(P, P)>(address)(v, v + 2);
        break;
    case 3:
        *out = reinterpret_cast<D1_GAME_ABI V (*)(P, P, P)>(address)(v, v + 2, v + 3);
        break;
    case 5:
        *out = reinterpret_cast<D1_GAME_ABI V (*)(P, P, P, P, P)>(address)(v + 2, v + 3, v, v + 4, v + 5);
        break;
    }
}
