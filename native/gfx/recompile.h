// GCN (gfx7) -> SPIR-V: d1-native's shader recompiler (docs/native-shaders.md).
//
// Each game program becomes a structured native shader, one invocation per GCN lane:
// - Control flow is SPIR-V selections and loops. GCN branches are decisions of the whole wave, so their
//   conditions are subgroup-uniform: a scalar condition as it is, a lane mask through
//   OpGroupNonUniformAny.
// - Registers are function-local variables, which drivers make SSA values; scalar registers hold
//   uniform values. Lane masks (EXEC, VCC, compare results) are this lane's bit, 0/1 in the low half.
// - EXEC is data. Vector instructions between two EXEC changes run inside one per-lane `if (exec)`;
//   where EXEC is known to be every lane (the whole-quad prologue, a restored copy) there is no `if`.
//   Only instructions that read other lanes (implicit derivatives, swizzles, the first active lane) run
//   in uniform control flow and write through a select on EXEC. The pixel shader's last export demotes
//   lanes outside EXEC (discarded pixels).
//
// Resources are resolved statically: user SGPRs and extended user data (Gnm input usage
// slots), resource tables and the SMRD loads that read them map every T#, S# and V# the
// shader uses to an engine API slot. All shaders index into a single global descriptor set
// (set 0) bound once per command buffer:
//   bindings 0..11: bindless sampled image arrays (uint32_t(TexDim) * 3 + tex_kind)
//   binding 12:     bindless sampler array
// Set 1 (push descriptors, set per draw): the constant buffers, one uniform buffer per API slot the
// shader reads: binding slot (vertex stage), 16 + slot (pixel stage); each an array of uvec4 (std140
// layout: dword i is element i / 4, component i % 4), at most 64 KiB.
// Push constants (128 bytes): for each stage and texture/sampler API slot, (view_id & 0xFFFF) |
// (sampler_id << 16): words 0..15 the vertex stage's slots, 16..31 the pixel stage's.
// Set 2 (bound per draw that reads an attachment in place): binding j, the input attachment of colour
// attachment j (InputAttachmentIndex j), for a texture slot read in place (ShaderDesc::tex_kind 3 + j).
#pragma once
#include <cstdint>
#include <string>
#include <vector>


namespace d1::gcn {

constexpr uint32_t kBindlessImageBindings = 12;
constexpr uint32_t kBindlessSamplerBinding = 12;
constexpr uint32_t kConstBufferSet = 1;          // descriptor set of the constant buffers
constexpr uint32_t kInputAttachmentSet = 2;      // descriptor set of the attachments read in place
constexpr uint32_t kMaxLocalReadAttachments = 4; // colour attachments 0..3 can be read in place
constexpr uint32_t kConstBufferBytes = 65536;    // the most a constant buffer binding covers
// The vertex stage's constant buffer with an instance's matrix (the transform block's slot in the engine's scopes), 64 bytes.
// A program that qualifies (Result::reads_matrices) reads instance i's at i * 64.
constexpr uint8_t kMatrixSlot = 11;
constexpr uint32_t kSlotWordsBytes = 128;        // push constants: 2 stages x 16 slots
constexpr uint32_t kMaxBindlessViews = 16384;
constexpr uint32_t kMaxBindlessSamplers = 1024;

enum class Stage : uint8_t { Vertex, Pixel };

struct UsageSlot {
    uint8_t type, api_slot, start_reg, flags;
};
// Gnm input usage types used by Destiny 1's shaders
enum : uint8_t {
    kUsageImmResource = 0x00, kUsageImmSampler = 0x01, kUsageImmConstBuffer = 0x02, kUsageImmVertexBuffer = 0x03,
    kUsageSubPtrFetchShader = 0x12, kUsagePtrResourceTable = 0x13, kUsagePtrSamplerTable = 0x15,
    kUsagePtrConstBufferTable = 0x16, kUsagePtrVertexBufferTable = 0x17,
    kUsagePtrInternalResourceTable = 0x1A, kUsagePtrExtendedUserData = 0x1B,
};

enum class TexDim : uint8_t { Tex2D, Tex2DArray, Tex3D, Cube };

// How a compressed export's two registers hold its four values (a nibble of SPI_SHADER_COL_FORMAT).
enum : uint32_t { kExportFp16 = 4, kExportUnorm16 = 5, kExportSnorm16 = 6 };
constexpr uint32_t kColFormatHalf = 0x44444444;

struct ShaderDesc {
    Stage stage = Stage::Pixel;
    uint64_t id = 0;  // the engine's shader object (diagnostics: D1_NG_PROBE)
    const uint8_t* code = nullptr;
    uint32_t code_size = 0;
    std::vector<UsageSlot> slots;
    uint32_t user_sgprs = 0;
    uint32_t ps_input_addr = 0;     // pixel: SPI_PS_INPUT_ADDR (VGPR layout of the inputs)
    uint32_t col_format = kColFormatHalf;  // pixel: SPI_SHADER_COL_FORMAT, how each colour export is packed (4 bits each)
    const uint8_t* fetch = nullptr;  // vertex: fetch shader
    uint32_t fetch_size = 0;
    TexDim tex_dims[16] = {};        // per texture API slot (from the bound T#s)
    uint8_t tex_kind[16] = {};       // per texture API slot: 0 float, 1 uint, 2 sint (T# number format);
                                     // 3 + j: colour attachment j, read in place at this fragment (local read:
                                     // only for a slot in Result::own_pixel_mask)
    // vertex: inputs whose format comes from the V# at draw time and is an integer format
    uint32_t uint_inputs = 0, sint_inputs = 0;  // bit per input location
    // inputs fetched as integers (uint_inputs / sint_inputs say which) and converted to float in
    // the shader: SCALED vertex formats on GPUs that cannot read them as vertex attributes
    uint32_t scaled_inputs = 0;
    // pixel: PS attribute index -> vertex parameter location (SPI_PS_INPUT_CNTL OFFSET, from
    // the Gnm semantic tables of the PS and the VS it runs with); 0xFF = not exported (reads 0)
    bool remap_inputs = false;
    uint8_t input_location[32] = {};
    // vertex: where each parameter export goes (0xFF: its own index, 0xFE: dropped) and the locations it does not export,
    // written as 0 (a pixel shader reading a parameter the vertex shader does not have reads 0). With
    // locations fixed by semantic (location = semantic - 15 for the game's semantics 15..22) a pixel shader
    // is translated without knowing its vertex shader.
    uint8_t export_location[32] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                   0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    uint32_t zero_outputs = 0;
};

struct Binding {
    enum Kind : uint8_t { Texture, Sampler, ConstBuffer } kind;
    uint8_t api_slot;
    uint32_t binding;
};

// One vertex attribute read by the fetch shader: becomes a Vulkan vertex input.
struct VertexAttrib {
    uint32_t location;
    uint32_t vb_slot;      // vertex buffer index in the vertex buffer table
    uint32_t offset;       // byte offset inside the element
    uint8_t dfmt, nfmt;    // buffer data / number format (MTBUF); 0xFF: from the V# at draw time
    uint8_t components;    // VGPRs written
    uint8_t vgpr;          // first destination VGPR
    uint8_t index_vgpr;    // index register: 0 vertex id, 3 instance id, 1/2 instance id / step rate
};

struct Result {
    std::vector<uint32_t> spirv;
    std::vector<Binding> bindings;
    std::vector<VertexAttrib> attribs;  // vertex
    uint16_t tex_mask = 0;              // bitmask of texture API slots (0..15) used
    uint16_t samp_mask = 0;             // bitmask of sampler API slots (0..15) used
    uint16_t cb_mask = 0;               // bitmask of constant buffer API slots (0..15) used
    uint32_t param_exports = 0;         // vertex: mask of parameter outputs (locations)
    uint32_t ps_inputs = 0;             // pixel: mask of interpolated attributes read
    uint32_t ps_flat_inputs = 0;        // pixel: attributes read flat (v_interp_mov)
    uint32_t color_outputs = 0;         // pixel: MRT mask
    // Vertex: draws of one instance each that differ in nothing but their matrix (kMatrixSlot) can be one draw, the matrices
    // in a row. So for a program that reads that buffer at known places within the matrix only and whose output
    // depends on its instance's number in no other way; one that isn't clear about it doesn't qualify.
    bool reads_matrices = false;
    bool writes_depth = false, discards = false, uses_branches = false;
    uint16_t sampler_textures[16] = {};  // per sampler slot: the texture slots it samples (filter choice)
    // Texture slots every read of which is at this fragment's own pixel, so that reading the attachment the
    // slot names in place (a local read) gives the same value: integer coordinates that are the position
    // input, or float coordinates that are the position times two constants which must then be
    // 1/width and 1/height of the texture (own_pixel[slot]: checked at the draw, from the constant buffer).
    uint16_t own_pixel_mask = 0;
    struct OwnPixel {
        uint8_t want = 0;       // 0: exact (no constants), 1: the constants are 1/width, 1/height, 2: both 1.0
        uint8_t cb = 0;         // constant-buffer API slot of the constants
        uint16_t dword[2] = {};  // their dwords in it (x, y)
    } own_pixel[16];
    // What the program reads, by its code alone: what a shader is converted for ahead of time. Per texture
    // slot its shape (TexDim; 3D may also be 2D for a slot in tex_maybe_2d: two reads share the third
    // coordinate, and one of them is the 3D one) and number format (as ShaderDesc::tex_kind).
    uint8_t tex_shapes[16] = {}, tex_formats[16] = {};
    uint16_t tex_maybe_2d = 0;
    // ... and the vertex inputs of the bound stream's format that are integers (as ShaderDesc::uint_inputs).
    uint32_t uint_reads = 0, sint_reads = 0;
    std::vector<std::string> problems;  // anything not translated exactly
};

// Whether shaders may ask for exact infinities, NaN and signed zeros (vk::Context::special_floats). Set before the first
// conversion; offline ones ask for it.
inline bool g_keeps_special_floats = true;

Result recompile(const ShaderDesc& d);
// Offline local shader conversion. Vertex attributes feed the hull stage.
Result recompile_control_point(const ShaderDesc& d, uint32_t stride);

// Identifies the translator by the content of its sources and the compiler (a hash made by
// CMakeLists.txt): the shader cache on disk and the precompile marker are used by every build with the
// same translator, and by no other.
std::string recompiler_build_id();

// A translation as bytes (the shader cache on disk), and back. read() fails on anything malformed.
std::vector<uint8_t> write_result(const Result& r);
bool read_result(const uint8_t* p, size_t n, Result& r);

}  // namespace d1::gcn

namespace d1::gcn {
// Geometry shader that turns each GCN rect-list primitive (three corners of a rectangle) into
// two triangles: the fourth corner is A + B - C (C: the right-angle corner, found as the
// vertex opposite the longest edge) for the position and every parameter.
// `param_exports`: the vertex shader's parameter locations.
std::vector<uint32_t> rect_list_gs(uint32_t param_exports);
}  // namespace d1::gcn
