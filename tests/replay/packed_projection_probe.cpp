// Preserve XMM0 in full. The caller snapshots the whole aligned vector array, outputs included.
#include <xmmintrin.h>

#include "d1/image.h"

using V = __m128;
using In = const V*;
using Out = V*;

extern "C" int projection_call(uint64_t va, void* address, V* a, int variant) {
    switch (va) {
    case 0x925d0:
    case 0x97e20:
    case 0x98020: {
        Out fraction = a + 3;
        if (variant == 1) fraction = nullptr;
        if (variant == 2) fraction = a;
        a[6] = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In, Out)>(address)(a, a + 1, a + 2, fraction);
        break;
    }
    case 0x926f0:
        a[6] = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In, In, Out, Out)>(address)(
            a, a + 1, a + 2, a + 3, a + 4, a + 5);
        break;
    case 0x92810:
    case 0x928b0:
    case 0x929d0:
    case 0x97d10:
        a[6] = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In)>(address)(a, a + 1, a + 2);
        break;
    case 0x92b00:
    case 0x92c80:
        a[6] = reinterpret_cast<D1_GAME_ABI V (*)(In, In, In, In)>(address)(a, a + 1, a + 2, a + 3);
        break;
    case 0x97f30:
        reinterpret_cast<D1_GAME_ABI void (*)(In, In, In, Out, Out)>(address)(
            a, a + 1, a + 2, variant == 2 ? a : a + 3, a + 4);
        break;
    default:
        return -1;
    }
    return 0;
}
