#pragma once
#include "../backend/shader_library.h"
#include <stdexcept>

namespace d1::dx12 {
// The registry ID includes a generation. It changes when a pool reuses an
// object. Draw state carries this ID, never a shader object address.
inline uint64_t shader_handle(const void* object, bool vertex) {
    return nb::engine_shader_key(static_cast<const uint8_t*>(object), vertex);
}
// Asset preparation only. The first supported package variant uses the
// engine's fixed semantics, float inputs and 2D floating-point textures.
inline uint64_t package_key(const void* object, bool vertex) {
    const auto& shader = nb::engine_shader_desc(static_cast<const uint8_t*>(object), vertex);
    if (!shader.code || !nb::fixed_semantics(shader)) throw std::invalid_argument("missing or unlinked engine shader");
    return nb::shader_key(nb::shader_content(shader), vertex, {}, true, 0);
}
}
