// The native backend's display buffers: the memory the engine registered with the video out for each
// (the presenter is its video out), and the image each one renders to and flips. The engine names the one
// a frame renders to by index (present_prepare puts it in record 1: display_record); a flip names it by the
// memory it registered.
#pragma once
#include <cstdint>

namespace d1::nb {

constexpr uint32_t kDisplays = 16;
void set_display_buffers(int start, const uint64_t* bases, int n);  // (a buffer whose memory changed loses its image)
uint64_t display_base(uint32_t index);
uintptr_t display_image(uint32_t index);
void set_display_image(uint32_t index, uintptr_t image);
uintptr_t display_image_of(uint64_t base);  // (the image of the buffer registered at base; 0: none)

}  // namespace d1::nb
