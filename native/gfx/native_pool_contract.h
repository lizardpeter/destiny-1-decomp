#pragma once
#include <cstdint>
#include <cstring>
#include "native_resource_move.h"
namespace d1::ng::pool {
template<class T> T read(uint64_t p,uint64_t off=0){
    T v;std::memcpy(&v,reinterpret_cast<const void*>(p+off),sizeof v);return v;
}
template<class T> void write(uint64_t p,uint64_t off,T v){
    std::memcpy(reinterpret_cast<void*>(p+off),&v,sizeof v);
}
// 6F5A0: the resource datum header stores the slot-relative address,
// not the absolute allocation pointer. The two IMULs wrap at 32 bits.
inline void set_datum(uint64_t table,uint32_t handle,uint64_t address,uint32_t flags){
    const auto off=uint32_t(move::pool_index(handle)*read<uint32_t>(table,0x10));
    const auto pool=read<uint64_t>(read<uint64_t>(table),uint64_t(off)+0x18);
    const auto slot=read<uint64_t>(pool,8)+move::datum_offset(handle,read<uint32_t>(pool,0x10));
    write(slot,8,slot-address);write(slot,0,flags);
}
} // namespace d1::ng::pool
