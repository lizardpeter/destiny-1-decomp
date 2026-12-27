#include "backend/resource_objects.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace d1::ng::binding;
static void check(bool b){if(!b)std::abort();}
int main(){
    std::mt19937_64 rng(0xd10133);
    for(unsigned i=0;i<1000;++i){
        std::array<uint8_t,80> obj{};
        for(auto& b:obj)b=uint8_t(rng());
        auto v=vertex_source(obj.data());
        check(v.base==load<uint64_t>(obj.data(),0x28)&&v.size==load<uint32_t>(obj.data(),0)&&v.count==load<uint32_t>(obj.data(),0x30));
        auto x=index_source(obj.data());
        check(x.base==load<uint64_t>(obj.data(),0x30)&&x.size==uint64_t(x.count)*x.width&&x.width==(load<uint32_t>(obj.data(),0x38)?4u:2u));
    }
    std::puts("buffer sources passed");
}
