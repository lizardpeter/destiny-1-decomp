#include "shader.h"
#include <spirv_hlsl.hpp>
#include <stdexcept>

namespace d1::dx12 {
std::string hlsl(const gcn::Result& program) {
    if (!program.problems.empty()) throw std::runtime_error(program.problems.front());
    spirv_cross::CompilerHLSL compiler(program.spirv);
    auto options = compiler.get_hlsl_options();
    options.shader_model = 60;
    compiler.set_hlsl_options(options);
    if (!compiler.get_shader_resources().subpass_inputs.empty())
        throw std::runtime_error("DX12 needs an explicit attachment snapshot for local reads");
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
    return compiler.compile();
}
}
