#include "shader.h"
#include "../backend/engine_shaders.h"
#include <spirv_hlsl.hpp>
#include <stdexcept>

namespace d1::dx12 {
namespace {
// DXC assigns registers in declaration order. Vertex and domain programs
// export all eight fixed semantics, then SV_Position. Keep unused columns
// before each live pixel input so the two signatures agree at PSO creation.
void align_pixel_inputs(std::string& source) {
    auto start = source.find("struct SPIRV_Cross_Input\n{\n");
    if (start == std::string::npos) return; // no inputs
    start = source.find("{\n", start) + 2;
    const auto end = source.find("};", start);
    if (end == std::string::npos) throw std::runtime_error("missing pixel input terminator");
    std::string fields;
    unsigned next = 0;
    for (size_t pos = start; pos < end;) {
        const auto newline = source.find('\n', pos);
        if (newline >= end) throw std::runtime_error("malformed pixel input");
        const auto line = source.substr(pos, newline + 1 - pos);
        auto semantic = line.find(": TEXCOORD");
        if (semantic != std::string::npos || line.find(": SV_Position;") != std::string::npos) {
            const unsigned location = semantic == std::string::npos ? nb::kSemanticCount :
                unsigned(std::stoul(line.substr(semantic + 10)));
            if (location < next || location > nb::kSemanticCount)
                throw std::runtime_error("unexpected pixel semantic order");
            for (; next < location; ++next) {
                const auto index = std::to_string(next);
                fields += "    float4 d1_unused" + index + " : TEXCOORD" + index + ";\n";
            }
            ++next;
        }
        fields += line;
        pos = newline + 1;
    }
    source.replace(start, end - start, fields);
}

// The recompiler uses an explicit execution mask. WaveReadLaneFirst
// alone would choose the wrong lane when that mask excludes lane zero.
class Hlsl final : public spirv_cross::CompilerHLSL {
public:
    using CompilerHLSL::CompilerHLSL;
    bool ballot = false;
private:
    void emit_subgroup_op(const spirv_cross::Instruction& instruction) override {
        const auto* a = stream(instruction);
        if (evaluate_constant_u32(a[2]) != spv::ScopeSubgroup)
            throw std::runtime_error("unexpected wave scope");
        switch (instruction.op) {
        case spv::OpGroupNonUniformQuadBroadcast:
            emit_binary_func_op(a[0], a[1], a[3], a[4], "QuadReadLaneAt");
            break;
        case spv::OpGroupNonUniformAny:
            emit_unary_func_op(a[0], a[1], a[3], "WaveActiveAnyTrue");
            break;
        case spv::OpGroupNonUniformBallot:
            emit_unary_func_op(a[0], a[1], a[3], "WaveActiveBallot");
            break;
        case spv::OpGroupNonUniformBallotFindLSB:
            ballot = true;
            emit_unary_func_op(a[0], a[1], a[3], "d1FirstLane");
            break;
        case spv::OpGroupNonUniformShuffle:
            emit_binary_func_op(a[0], a[1], a[3], a[4], "WaveReadLaneAt");
            break;
        default: throw std::runtime_error("unsupported DX12 wave operation");
        }
    }
};
constexpr auto wave = R"(
uint d1FirstLane(uint4 mask) {
    if (mask.x) return firstbitlow(mask.x);
    if (mask.y) return 32u + firstbitlow(mask.y);
    if (mask.z) return 64u + firstbitlow(mask.z);
    return mask.w ? 96u + firstbitlow(mask.w) : 0u;
}
)";
// SPIRV-Cross emits this GLSL intrinsic for OpUMulExtended. Split
// into 16-bit products so SM6 devices need no optional int64 support.
constexpr auto multiply = R"(
void umulExtended(uint x, uint y, out uint hi, out uint lo) {
    uint a = x & 65535u, b = x >> 16, c = y & 65535u, d = y >> 16;
    uint ac = a*c, ad = a*d, bc = b*c;
    uint carry = ((ac >> 16) + (ad & 65535u) + (bc & 65535u)) >> 16;
    hi = b*d + (ad >> 16) + (bc >> 16) + carry;
    lo = x*y;
}
)";
}
std::string hlsl(const gcn::Result& program) {
    if (!program.problems.empty()) throw std::runtime_error(program.problems.front());
    Hlsl compiler(program.spirv);
    auto options = compiler.get_hlsl_options();
    options.shader_model = 60;
    compiler.set_hlsl_options(options);
    for (auto& input : compiler.get_shader_resources().subpass_inputs) {
        if (compiler.get_decoration(input.id, spv::DecorationInputAttachmentIndex) != 1)
            throw std::runtime_error("unexpected local read attachment");
    }
    // Each typed image array starts at t0 in its own space. They can alias the
    // same GPU heap offsets. Samplers occupy the separate sampler heap.
    spirv_cross::HLSLResourceBinding map{};
    map.stage = compiler.get_execution_model();
    for (unsigned i = 0; i <= gcn::kBindlessSamplerBinding; ++i) {
        map.binding = i;
        map.srv = {i, 0};
        map.sampler = {0, 0};
        compiler.add_hlsl_resource_binding(map);
    }
    map.desc_set = gcn::kInputAttachmentSet;
    map.binding = 1;
    map.srv = {gcn::kBindlessImageBindings, 0};
    compiler.add_hlsl_resource_binding(map);
    map.desc_set = gcn::kConstBufferSet;
    for (unsigned i = 0; i < 32; ++i) {
        map.binding = i;
        map.cbv = {0, i};
        compiler.add_hlsl_resource_binding(map);
    }
    map.desc_set = spirv_cross::ResourceBindingPushConstantDescriptorSet;
    map.binding = spirv_cross::ResourceBindingPushConstantBinding;
    map.cbv = {1, 0};
    compiler.add_hlsl_resource_binding(map);
    auto source = compiler.compile();
    if (map.stage == spv::ExecutionModelFragment) align_pixel_inputs(source);
    if (compiler.ballot) source.insert(0, wave);
    if (source.find("umulExtended(") != std::string::npos) source.insert(0, multiply);
    return source;
}
}
