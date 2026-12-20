#include "native_resource_binding.h"
#include "native_mip_source.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace d1::ng::binding;
static void check(bool b){if(!b)std::abort();}
int main(){
    using d1::ng::MipSource;
    using d1::ng::mip_source;
    static_assert(mip_source(false,true,0,0x10000,0,640,640,512)==MipSource::contiguous_high);
    static_assert(mip_source(false,true,0x20000,0x10000,128,640,640,512)==MipSource::contiguous_high);
    static_assert(mip_source(false,true,0x20000,0x10000,128,512,640,512)==MipSource::split_chain);
    static_assert(mip_source(false,true,0,0x10000,0,512,640,512)==MipSource::high_only);
    static_assert(mip_source(false,true,0,0x10000,0,511,640,512)==MipSource::invalid);
    static_assert(mip_source(true,false,0x20000,0,128,0,128,64)==MipSource::low_chain);
    static_assert(mip_source(true,false,0x20000,0,127,0,128,64)==MipSource::invalid);

    std::mt19937_64 rng(0xd10133);
    for(unsigned i=0;i<1000;++i){
        std::array<uint8_t,80> obj{};
        for(auto& b:obj)b=uint8_t(rng());
        auto v=vertex_source(obj.data());
        check(v.base==load<uint64_t>(obj.data(),0x28)&&v.size==load<uint32_t>(obj.data(),0)&&v.count==load<uint32_t>(obj.data(),0x30));
        auto x=index_source(obj.data());
        check(x.base==load<uint64_t>(obj.data(),0x30)&&x.size==uint64_t(x.count)*x.width&&x.width==(load<uint32_t>(obj.data(),0x38)?4u:2u));
    }
    for(unsigned i=0;i<100000;++i){
        std::array<uint8_t,80> object{};
        for(auto& byte:object)byte=uint8_t(rng());
        const uint32_t kind=i%3+1;
        store(object.data(),0x40,kind);
        const uint32_t w=load<uint16_t>(object.data(),0x28),h=load<uint16_t>(object.data(),0x2a);
        const uint32_t d=load<uint16_t>(object.data(),0x2c),l=object[0x31];
        const uint32_t word1=load<uint32_t>(object.data(),4),word3=load<uint32_t>(object.data(),12);
        const uint64_t low=rng(),high=(i&1)?rng()|1:0;
        auto p=mip_plan(object.data(),low,high);
        auto half=[&](uint32_t n){return n<=3?1:n/2;};
        auto rounded=[&](uint32_t n){return object[0x35]?((half(n)+3)/4*4):half(n);};
        check(p.width==(high?w:rounded(w))&&p.height==(high?h:rounded(h)));
        check(p.depth==(kind==3?(high?d:half(d)):1));
        check(p.levels==(high?l:l-1)&&p.base==(high?high:low));
        check(p.volume==(kind==3)&&p.cube==(kind==2));
        check(p.tile==(word3>>20&31));
        uint32_t packed=(word1>>20&63)|(word1>>26&15)<<8;
        for(unsigned j=0;j<4;++j)packed|=(word3>>(j*3)&7)<<(12+j*3);
        check(p.format==packed);
        check(p.fragments==(kind==2||word3>>28<14?0:word3>>16&15));
        auto expected=object;
        store(expected.data(),0,uint32_t(p.base>>8));expected[4]&=0xc0;
        mip_base(object.data(),p.base);
        check(object==expected);
    }
    std::puts("buffer sources and 100000 mip plans passed");
}
