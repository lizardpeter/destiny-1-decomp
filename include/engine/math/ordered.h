// Preserve x86 packed arithmetic operand order for replay and native code.
#pragma once
#include <immintrin.h>

namespace d1::engine::ordered {

// The left input supplies the payload if both are NaNs. Ordinary intrinsics
// permit swapping commutative inputs, even with contraction disabled.
// VEX3 prevents LLVM shortening VEX prefixes by swapping high and low register arguments.
template<class V> __attribute__((target("avx"))) inline V add(V a, V b) {
    V result;
    __asm__("%{vex3%} vaddps {%2, %1, %0|%0, %1, %2}" : "=x"(result) : "x"(a), "x"(b));
    return result;
}
template<class V> __attribute__((target("avx"))) inline V mul(V a, V b) {
    V result;
    __asm__("%{vex3%} vmulps {%2, %1, %0|%0, %1, %2}" : "=x"(result) : "x"(a), "x"(b));
    return result;
}

}  // namespace d1::engine::ordered
