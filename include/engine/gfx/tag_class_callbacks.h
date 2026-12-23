// The graphics layer's tag class callbacks. The tag system reports a structured tag's states to its class's callback
// (000d2660: callback(event, tag, data), for the events in the class's mask); 000e7b00 registers one. Names made up.
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// What the tag system reports (the event is a bit of a class's mask). Found at the calls of 000d2660.
enum TagEvent : uint32_t {
    kTagLoaded = 0,  // 000d3f10: the tag's data is in its package's memory
    kTagMoved = 3,   // 000dc021, 000dca70: its data is at another address (defragmentation)
};
using TagClassCallback = D1_GAME_ABI uint64_t(uint32_t event, uint32_t tag, uint8_t* data);

// 007e7b40: at the renderer's start, four classes (ids behind 01947f48, 01947f38, 01947f28, 01947f18; -1 when the
// class is not known) each get a mask (0x60, 0x24, 0xe0, 0x40) and the empty callback 00001df0, which returns 0.
D1_GAME_ABI void graphics_tag_classes_register();

}  // namespace d1::engine::gfx
