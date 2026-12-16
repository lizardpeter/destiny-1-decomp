// The probe for verify_fetch_shader.py: the reconstruction (engine/gfx/fetch_shader.cpp).
#include <cstdint>

#include "engine/gfx/fetch_shader.h"

using namespace d1::engine::gfx;
extern "C" {
void recon_plan(void* b, const uint32_t* regs, int32_t inputs, const uint32_t* step, uint8_t v, uint8_t i) {
    fetch_shader_plan(static_cast<FetchShaderBuild*>(b), regs, inputs, step, v, i);
}
void recon_write(uint32_t* out, const void* b) { fetch_shader_write(out, static_cast<const FetchShaderBuild*>(b)); }
uint64_t recon_size(const uint32_t* h) { return fetch_shader_size(h); }
void recon_generate(uint32_t* out, uint32_t* obj, const uint32_t* h, const uint32_t* step) { fetch_shader_generate(out, obj, h, step); }
}
