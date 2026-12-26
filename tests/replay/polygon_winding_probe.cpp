// Keep the complete mask returned in XMM0.
#include <xmmintrin.h>
#include "d1/image.h"

using V = __m128;
extern "C" void winding_call(void* address, const V* p, const V* v, int count, const V* margin, V* out) {
    if (margin)
        *out = reinterpret_cast<D1_GAME_ABI V (*)(const V*, const V*, int, const V*)>(address)(p, v, count, margin);
    else
        *out = reinterpret_cast<D1_GAME_ABI V (*)(const V*, const V*, int)>(address)(p, v, count);
}
