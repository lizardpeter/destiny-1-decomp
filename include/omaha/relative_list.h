#pragma once
#include <cstddef>
#include <cstdint>

namespace d1::omaha {
// The displacement starts at its own address and points to a 16-byte header.
struct RelativeList {
    int64_t count, displacement;
    template<class T> const T* data() const {
        return reinterpret_cast<const T*>(reinterpret_cast<uintptr_t>(&displacement) + displacement + 16);
    }
};
static_assert(sizeof(RelativeList) == 16 && offsetof(RelativeList, displacement) == 8);
}  // namespace d1::omaha
