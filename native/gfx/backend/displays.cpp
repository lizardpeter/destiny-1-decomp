// The native backend's display buffers (displays.h).
#include "displays.h"

#include <mutex>

namespace d1::nb {
namespace {
struct Display { uint64_t base = 0; uintptr_t image = 0; };
Display g_displays[kDisplays];
std::mutex g_m;
}  // namespace

void set_display_buffers(int start, const uint64_t* bases, int n) {
    std::lock_guard l(g_m);
    for (int i = 0; i < n && start + i < int(kDisplays); ++i)
        if (g_displays[start + i].base != bases[i]) g_displays[start + i] = {bases[i], 0};
}
uint64_t display_base(uint32_t index) {
    std::lock_guard l(g_m);
    return index < kDisplays ? g_displays[index].base : 0;
}
uintptr_t display_image(uint32_t index) {
    std::lock_guard l(g_m);
    return index < kDisplays ? g_displays[index].image : 0;
}
void set_display_image(uint32_t index, uintptr_t image) {
    std::lock_guard l(g_m);
    if (index < kDisplays) g_displays[index].image = image;
}
uintptr_t display_image_of(uint64_t base) {
    std::lock_guard l(g_m);
    for (const auto& d : g_displays)
        if (d.base && d.base == base) return d.image;
    return 0;
}

}  // namespace d1::nb
