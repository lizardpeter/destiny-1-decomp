// Capture XMM0 in addition to the two output vectors.
#include <xmmintrin.h>
#include "d1/image.h"

using V = __m128;
extern "C" void segment_pair_call(void* address, V* v, V* first, V* second, V* result) {
    using Query = D1_GAME_ABI V(const V*, const V*, const V*, const V*, V*, V*);
    *result = reinterpret_cast<Query*>(address)(v, v + 1, v + 2, v + 3, first, second);
}
