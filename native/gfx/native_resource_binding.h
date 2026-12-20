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
// 0x7D4480: pure descriptor reconstruction arguments. The remaining
// retail layout constructors calculate the actual tile pitch/size.
struct MipPlan {
    uint32_t width,height,depth,levels,format,tile,fragments;
    bool cube,volume;
    uint64_t base;
};
inline MipPlan mip_plan(const void* object,uint64_t low,uint64_t high) {
    const uint32_t word1=load<uint32_t>(object,4),word3=load<uint32_t>(object,12);
    const uint32_t type=load<uint32_t>(object,0x40);
    MipPlan p{load<uint16_t>(object,0x28),load<uint16_t>(object,0x2a),
              load<uint16_t>(object,0x2c),load<uint8_t>(object,0x31),
              ((word1>>20)&63)|(((word1>>26)&15)<<8)|((word3&0xfff)<<12),
              (word3>>20)&31,(word3>>28)>=14?(word3>>16)&15:0,
              type==2,type==3,high?high:low};
    if(!high){
        p.width=p.width<4?1:p.width>>1;
        p.height=p.height<4?1:p.height>>1;
        if(load<uint8_t>(object,0x35)){
            p.width=(p.width+3)&0xfffc;
            p.height=(p.height+3)&0xfffc;
        }
        p.depth=p.depth<4?1:p.depth>>1;
        --p.levels; // original 32-bit subtraction, including malformed zero
    }
    if(!p.volume)p.depth=1;
    if(p.cube)p.fragments=0;
    return p;
}
inline void mip_base(void* object,uint64_t base) {
    store(object,0,uint32_t(base>>8));
    store(object,4,load<uint32_t>(object,4)&0xffffffc0u);
}
} // namespace d1::ng::binding
