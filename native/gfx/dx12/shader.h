#pragma once
#include "../recompile.h"

namespace d1::dx12 {
// Asset compiler only. SPIR-V is the recompiler's intermediate representation.
// The device consumes only the resulting DXIL.
std::string hlsl(const gcn::Result& program);
}
