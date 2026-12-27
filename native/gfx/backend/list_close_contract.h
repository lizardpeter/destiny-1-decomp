#pragma once
#include <cstdint>
#include <cstring>
namespace d1::ng {
// 0x7DB810: compatibility ledger for the remaining engine record fields.
// Native list readiness is independent of this ledger. The original uses
// low 32-bit pointer differences and stores aligned lengths, not packets.
template<class T> T segment_read(const void* base,size_t off){
    T v;std::memcpy(&v,static_cast<const uint8_t*>(base)+off,sizeof v);return v;
}
template<class T> void segment_write(void* base,size_t off,T value){
    std::memcpy(static_cast<uint8_t*>(base)+off,&value,sizeof value);
}
inline bool record_segment(void* record,const void* context,uint32_t kind,uint32_t hint,uint32_t final_flag){
    const auto slot=segment_read<uint32_t>(record,0x24);
    if(slot>=64)return false;
    const auto dcb=segment_read<uint64_t>(context,0);
    const auto ccb=segment_read<uint64_t>(context,0x80);
    const auto dn=uint32_t(segment_read<uint64_t>(context,0x10))-uint32_t(dcb);
    const auto cn=uint32_t(segment_read<uint64_t>(context,0x90))-uint32_t(ccb);
    segment_write(record,0x630+slot*4,kind);
    segment_write(record,0x730+slot*4,hint);
    segment_write(record,0x830+slot*4,final_flag);
    if((dn|cn)>3){
        segment_write(record,0x430+slot*4,dn&~3u);
        segment_write(record,0x30+slot*8,dcb);
        segment_write(record,0x530+slot*4,cn&~3u);
        segment_write(record,0x230+slot*8,(cn&~3u)?ccb:uint64_t(0));
        segment_write(record,0x24,slot+1);
    }
    return true;
}
} // namespace d1::ng
