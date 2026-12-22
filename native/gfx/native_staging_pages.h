#pragma once
#include <cstdint>
#include <algorithm>
namespace d1::ng {
// Loaded buffers' bytes on their way to device-local memory: spans of pages, which end when the GPU has copied them.
constexpr uint64_t kGeometryStagingPage=4ull<<20;
struct StagingSpan { uint64_t offset=0, size=0; bool valid=false; };
constexpr StagingSpan staging_span(uint64_t capacity,uint64_t used,uint64_t bytes) {
    if(!bytes||bytes>UINT64_MAX-3||used>capacity||used>UINT64_MAX-3)return {};
    const uint64_t off=(used+3)&~3ull, size=(bytes+3)&~3ull;
    if(off>capacity||size>capacity-off)return {};
    return {off,size,true};
}
// The page made for a span no open page has room for.
constexpr uint64_t staging_page_size(uint64_t bytes) { return std::max<uint64_t>(kGeometryStagingPage,(bytes+3)&~3ull); }
} // namespace d1::ng
