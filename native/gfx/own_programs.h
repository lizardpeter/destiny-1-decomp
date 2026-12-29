// Programs of our own in place of some of the game's: the same picture for less work. recompile() gives them for the game's
// (by a hash of its code), so both renderers and the check against the original (d1-shadertool check) get them.
#pragma once
#include <cstdint>
#include <span>

#include "recompile.h"

namespace d1::gcn {
// Ours for d's program, if there is one and it fits how d's textures are read; else empty.
std::span<const uint32_t> own_program(const ShaderDesc& d);
}  // namespace d1::gcn
