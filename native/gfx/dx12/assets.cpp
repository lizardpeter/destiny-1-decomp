#include "assets.h"
#include "device_lists.h"

namespace d1 {
void native_shader_built(void* obj, bool vs, const void* code, uint32_t bytes, const void* fetch, uint32_t fetch_bytes) {
    if (!obj || !code || !bytes || (fetch_bytes && !fetch)) throw std::invalid_argument("empty DX12 shader asset");
    nb::engine_shader_register(static_cast<uint8_t*>(obj), UINT32_MAX, vs, static_cast<const uint8_t*>(code), bytes,
                               static_cast<const uint8_t*>(fetch), fetch_bytes);
    if (!dx12::shader_handle(obj, vs)) throw std::runtime_error("DX12 shader registration failed");
}
void native_shader_bound(void* obj, uint32_t handle, uint64_t address, bool vs, bool repoint) {
    if (repoint && dx12::shader_handle(obj, vs)) return;
    if (!obj || address < 0x10000) throw std::invalid_argument("invalid DX12 shader binding");
    nb::engine_shader_bind(static_cast<uint8_t*>(obj), handle, address, vs);
    if (!dx12::shader_handle(obj, vs)) throw std::runtime_error("DX12 shader binding failed");
}
}
