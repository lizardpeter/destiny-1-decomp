// A GCN (gfx7) wave interpreter: the reference the shader recompiler is checked against
// (docs/native-shaders.md, "Checked against the original"). It runs a game program as the hardware does,
// written from AMD's Sea Islands ISA and independent of the recompiler's lowering: 64 lanes, real EXEC /
// VCC masks, one program counter, descriptors (V#, T#, S#) read from memory and decoded.
//
// What is not the shader's own work comes from the harness: attribute interpolation (v_interp_p2 gives the
// interpolated value, as the rasteriser hands it to a Vulkan fragment shader) and texture filtering
// (nearest, one mip level, wrapped coordinates, the same sampler state the harness gives Vulkan).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../gcn.h"

namespace d1::gcn::interp {

// GPU memory: dword-addressed allocations (constant buffers, descriptor tables, extended user data).
struct Memory {
    std::map<uint64_t, std::vector<uint32_t>> blocks;  // by byte address
    uint64_t next = 0x10000;
    uint64_t add(const std::vector<uint32_t>& data) {
        const uint64_t a = next;
        blocks[a] = data;
        next += (data.size() * 4 + 0x1FF) & ~uint64_t(0xFF);
        return a;
    }
    bool read(uint64_t addr, uint32_t& v) const;
};

struct Texture {
    uint32_t w = 1, h = 1;
    std::vector<float> rgba;  // w * h texels
};

struct Env {
    Memory mem;
    std::vector<Texture> textures;  // a T#'s base address (256-byte units) is 1 + its index here
    uint32_t user_sgpr[16] = {};
    // pixel: the lane's interpolated attribute (attribute, channel) and its flat value; the lane's pixel
    std::function<float(uint32_t lane, uint32_t attr, uint32_t chan)> attribute, flat;
    float frag_coord[64][4] = {};
    bool front_facing = true;
    uint32_t col_format = 0x44444444;  // pixel: SPI_SHADER_COL_FORMAT (how compressed colour exports are packed)
    // Transcendental results (v_exp, v_log, v_rcp, v_rsq, v_sqrt, v_sin, v_cos) moved, in this direction (+1 / -1),
    // by the error the Vulkan spec allows a driver: the hardware's are approximations, and so are a driver's.
    // An output that changes when they move depends on their precision, not on the program's structure
    // (a hash like fract(x * 251) of a log2).
    int ulp_nudge = 0;
    // fp32 denormals kept instead of flushed (FLOAT_MODE flushes them; Vulkan leaves it to the device unless
    // a shader asks, and not every device can): a result that changes is not compared
    bool keep_denormals = false;
    // vertex: what the fetch shader call (s_swappc) leaves in the VGPRs, per lane: the attributes, as the
    // harness hands them to Vulkan's vertex input (the fetch shader's loads are the harness's, as
    // interpolation is for a pixel program)
    std::vector<std::pair<uint32_t, std::array<uint32_t, 64>>> fetched;
};

struct Output {
    float mrt[8][64][4] = {};
    uint8_t mrt_written = 0;
    bool mrt_compressed[8] = {};  // exported in 16 bits a value (compare at half precision)
    float depth[64] = {};
    uint64_t alive = 0;           // lanes in EXEC at the last (done) export: the pixels written
    std::vector<std::string> problems;
    uint64_t steps = 0;
    std::vector<uint32_t> vgprs_at_done;  // every VGPR at the done export ([vgpr * 64 + lane]; debugging)
    // vertex: the position (POS0) and parameter exports
    float pos[64][4] = {};
    float param[32][64][4] = {};
    uint32_t params_written = 0;
    uint64_t oob_lanes = 0;  // lanes that read a buffer past its range (0 here; only bounded on Vulkan)
    bool pos_written = false;
};

// Run a pixel program for one wave. live: the lanes covered (the rest are helper lanes, as in a 2x2 quad
// at a primitive's edge); ps_input_addr: SPI_PS_INPUT_ADDR.
Output run_pixel(const Program& p, const Env& env, uint32_t ps_input_addr, uint64_t live);

// Run a vertex program for one wave of 64 vertices: lane l is vertex l (v0), instance 0 (v3).
Output run_vertex(const Program& p, const Env& env);

}  // namespace d1::gcn::interp
