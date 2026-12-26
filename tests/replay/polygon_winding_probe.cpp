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

// The upper crossing bound is y + 0 and the lower bound is y itself.
// With FTZ but without DAZ only the upper bound becomes zero.
extern "C" int winding_boundary(void* address, unsigned mode) {
    const unsigned saved = _mm_getcsr();
    _mm_setcsr((saved & ~0x8040u) | mode);
    const float tiny = 0x1p-149f;
    const V p = _mm_setr_ps(0, tiny, 0, 1);
    const V vertices[] = {_mm_setr_ps(1, tiny, 0, 1), _mm_setr_ps(1, 1, 0, 1), _mm_setr_ps(-1, 1, 0, 1)};
    V out;
    winding_call(address, &p, vertices, 3, nullptr, &out);
    const int result = _mm_movemask_ps(out);
    _mm_setcsr(saved);
    return result;
}
