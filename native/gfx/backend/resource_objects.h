#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace d1::ng::binding {
// 01.33 resource object layouts. Writes deliberately preserve the fields
// read by the remaining retail callers; this is not a new GPU descriptor ABI.
template<class T> inline T load(const void* object,size_t off) {
    T value;std::memcpy(&value,static_cast<const uint8_t*>(object)+off,sizeof value);return value;
}
template<class T> inline void store(void* object,size_t off,T value) {
    std::memcpy(static_cast<uint8_t*>(object)+off,&value,sizeof value);
}
struct BufferSource { uint64_t base=0,size=0; uint32_t count=0,width=0; };
inline BufferSource vertex_source(const void* object) {
    return {load<uint64_t>(object,0x28),load<uint32_t>(object,0),load<uint32_t>(object,0x30),load<uint32_t>(object,4)};
}
inline BufferSource index_source(const void* object) {
    const uint32_t width=load<uint32_t>(object,0x38)?4:2,count=load<uint32_t>(object,0x3c);
    return {load<uint64_t>(object,0x30),uint64_t(count)*width,count,width};
}
} // namespace d1::ng::binding
