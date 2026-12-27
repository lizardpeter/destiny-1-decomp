#pragma once
#include <cstdint>
namespace d1::ng {
// A vertex or index buffer in use: the engine's object, the reference to its native buffer that the object holds and
// its size; and where that native buffer is (a VkBuffer, the buffer's place in it), once it is uploaded.
struct BufferUse {
    uint64_t object = 0;  // (0: none bound)
    uint64_t size = 0;
    uint32_t ref = 0;
    uint64_t buffer = 0, at = 0;
};
// A vertex format as the engine's declaration element names it (its format word): the data format only for a format
// code 1-14 without bit 11.
struct VertexFormat { uint8_t dfmt = 0, nfmt = 0; };
constexpr VertexFormat vertex_format(uint32_t format) {
    const uint32_t low = format & 0xFF;
    return {uint8_t(!(format & 0x800) && low && low < 15 ? format & 15 : 0), uint8_t(format >> 8 & 7)};
}
// A vertex stream: a declaration element on the buffer bound to it, from byte offset on.
struct VertexStream {
    BufferUse buffer;
    uint32_t offset = 0, stride = 0, records = 0;
    uint8_t dfmt = 0, nfmt = 0;
};
} // namespace d1::ng
