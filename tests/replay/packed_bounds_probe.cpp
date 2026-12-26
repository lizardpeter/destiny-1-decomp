// The slab query returns one full mask in XMM0. The other bounds functions have scalar ABI returns.
#include <xmmintrin.h>

#include "d1/image.h"
#include "evil/shared/engine/source/engine/math/oriented_box.h"

using d1::bounds::OrientedBox;

extern "C" void box_slab_call(void* address, const OrientedBox* box, const __m128* sphere, __m128* result) {
    *result = reinterpret_cast<D1_GAME_ABI __m128 (*)(const OrientedBox*, const __m128*)>(address)(box, sphere);
}
