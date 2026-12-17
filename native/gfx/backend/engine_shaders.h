// The native backend's engine shaders (resource type 9: vertex shader, 0x7D48C0; type 8: pixel shader,
// 0x7D4B90): the shader's description is read from the engine object's Gnm header once, at the engine's
// bind, its program copied, and the object carries the native shader's id from then on (see
// engine_shaders.cpp). Draws name a shader by that id.
#pragma once
#include <cstdint>
#include <vector>

#include "gcn.h"
#include "recompile.h"

namespace d1::nb {

struct GnmShader {
    const uint8_t* code = nullptr;
    uint32_t code_size = 0;
    std::vector<gcn::UsageSlot> slots;
    uint32_t user_sgprs = 0, ps_input_addr = 0;
    const uint8_t* fetch = nullptr;
    uint32_t fetch_size = 0;
    std::vector<uint16_t> semantics;  // VS: export semantics; PS: input semantics
};

uint32_t rd32(const uint8_t* p);

// The game's parameter semantics are 15..22 (every vertex and pixel shader in the packages, measured):
// a shader whose semantics are all among them passes parameters at location semantic - 15, so a pixel
// shader is translated without knowing its vertex shader (see translate.h export_location).
constexpr uint32_t kSemanticBase = 15, kSemanticCount = 8;
bool fixed_semantics(const GnmShader& g);

// vs: engine vertex shader object (fetch shader size, fetch address, Gnm VsShader at +0x14)
GnmShader parse_shader(const uint8_t* obj, bool vs);

struct NativeShader;
constexpr uint32_t kEngineShaderMark = 0xD15A0000u;
const NativeShader* engine_shader(const uint8_t* obj, bool vs);
uint64_t engine_shader_key(const uint8_t* obj, bool vs);  // (id and generation; 0: not an engine shader)
// Ahead of time (package_scan): a shader read from a package file, described by the scanner's copy.
extern thread_local const uint8_t* t_ahead_obj;
extern thread_local GnmShader t_ahead_desc;
const GnmShader& engine_shader_desc(const uint8_t* obj, bool vs);
void engine_shader_register(uint8_t* obj, uint32_t handle, bool vs, const uint8_t* code, uint32_t code_bytes,
                            const uint8_t* fetch, uint32_t fetch_bytes);
void engine_shader_bind(uint8_t* obj, uint32_t handle, uint64_t address, bool vs);
void engine_shaders_released(uint32_t pool);

}  // namespace d1::nb
