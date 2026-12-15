#pragma once
#include <cstdint>
namespace d1::ng {
// A vertex stream as a draw reads it: the engine's declaration element (its format word) on the bound
// buffer. The data and number formats are the ones the engine's format word names (as 01.33's F7CF90 sets
// them in a V#: the data format only for a format code 1-14 without bit 11), read here directly instead of
// being packed into a console descriptor and decoded again.
struct VertexStream {
    uint64_t address = 0;
    uint32_t stride = 0, records = 0;
    uint8_t dfmt = 0, nfmt = 0, pad[6] = {};
};
constexpr VertexStream vertex_stream(uint64_t address,uint32_t format,uint32_t stride,uint32_t count){
    VertexStream v;
    v.address=address;
    v.stride=stride&0x3fffu;
    v.records=count;
    const uint32_t low=format&0xffu;
    v.dfmt=uint8_t((!(format&0x800u)&&low&&low<15)?(format&15u):0);
    v.nfmt=uint8_t((format>>8)&7u);
    return v;
}
// Constant and memory-type descriptor leaves from 01.33 F7D180/F7D010, kept for their tests.
constexpr void constant_words(uint32_t* out,uint64_t address,uint32_t bytes){
    out[0]=uint32_t(address);
    out[1]=(uint32_t(address>>32)&0xfffu)|0x100000u;
    out[2]=(bytes+15u)>>4;
    out[3]=0x20077facu;
}
constexpr void buffer_memory_type(uint32_t* out,uint32_t type){
    out[3]=((type&0x1cu)<<25)|(out[3]&0xc7ffffffu);
    out[1]=((type&0x60u)<<7)|((type&3u)<<14)|(out[1]&0xffff0fffu);
}
// Original vertex binding uses the full count if the byte offset is zero,
// even when a nonzero explicit count is provided.
constexpr uint32_t vertex_records(uint32_t full,uint32_t offset,uint32_t stride,int32_t requested){
    return !offset?full:requested?uint32_t(requested):stride?full-offset/stride:full;
}
constexpr bool vertex_bind_changed(uint32_t old_handle,uint32_t old_offset,uint32_t handle,uint32_t offset){
    return handle!=UINT32_MAX&&(old_handle!=handle||old_offset!=offset);
}
} // namespace d1::ng
