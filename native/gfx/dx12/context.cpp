#include "runtime.h"
#include <optional>
#include "assets.h"
#include "device_lists.h"
#include "../backend/buffer_binding.h"
#include <algorithm>
#include <atomic>
#include <memory>
#include <stdexcept>

namespace d1::dx12 {
namespace {
thread_local std::optional<Context> recording;
Context& acquire(uint64_t owner) {
    if (recording) {
        if (recording->recording_list() || recording->publication.owns_lock())
            throw std::logic_error("DX12 worker switched devices during a list or publication");
        recording.reset();
    }
    auto& runtime = Runtime::active();
    return recording.emplace(runtime.device, runtime.geometry, runtime.pipelines, owner);
}
struct Format {
    UINT bytes;
    DXGI_FORMAT unorm, snorm, u, i, f;
};
constexpr auto X = DXGI_FORMAT_UNKNOWN;
constexpr Format formats[] = {
    {},
    {1, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_SNORM, DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R8_SINT, X},
    {2, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_SNORM, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R16_SINT, DXGI_FORMAT_R16_FLOAT},
    {2, DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_SNORM, DXGI_FORMAT_R8G8_UINT, DXGI_FORMAT_R8G8_SINT, X},
    {4, X, X, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_SINT, DXGI_FORMAT_R32_FLOAT},
    {4, DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_SNORM, DXGI_FORMAT_R16G16_UINT, DXGI_FORMAT_R16G16_SINT, DXGI_FORMAT_R16G16_FLOAT},
    {}, {}, {},
    {4, DXGI_FORMAT_R10G10B10A2_UNORM, X, DXGI_FORMAT_R10G10B10A2_UINT, X, X},
    {4, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R8G8B8A8_UINT, DXGI_FORMAT_R8G8B8A8_SINT, X},
    {8, X, X, DXGI_FORMAT_R32G32_UINT, DXGI_FORMAT_R32G32_SINT, DXGI_FORMAT_R32G32_FLOAT},
    {8, DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_SNORM, DXGI_FORMAT_R16G16B16A16_UINT,
        DXGI_FORMAT_R16G16B16A16_SINT, DXGI_FORMAT_R16G16B16A16_FLOAT},
    {12, X, X, DXGI_FORMAT_R32G32B32_UINT, DXGI_FORMAT_R32G32B32_SINT, DXGI_FORMAT_R32G32B32_FLOAT},
    {16, X, X, DXGI_FORMAT_R32G32B32A32_UINT, DXGI_FORMAT_R32G32B32A32_SINT, DXGI_FORMAT_R32G32B32A32_FLOAT}
};
}
// Shader fetch locations and declaration indices are independent. Resolve
// them once here, before the command list can use the pipeline.
void Pipelines::prepare(const gfx::VsWrapper* vertex, const void* pixel, const Layout& layout,
                        const NativeFixedState& state, Formats attachments, bool rectangle, Bias bias) {
    const auto& shader = nb::engine_shader_desc(reinterpret_cast<const uint8_t*>(vertex), true);
    if (!shader.code || !nb::fixed_semantics(shader)) throw std::invalid_argument("unlinked DX12 shader");
    resolve({variant(nb::shader_content(shader), true, 0, 0, 0, &layout), pixel ? package_key(pixel, false) : 0, layout.id,
             state, attachments, rectangle, bias}, layout, state);
}
// The engine also constructs combinations dynamically. Resolve them from
// immutable DXIL with the actual formats. No object pointers survive a bind.
uint64_t Pipelines::variant(uint64_t content, bool vertex, UINT volumes, UINT cubes, UINT stencil, const Layout* layout) const {
    if (!content) return 0;
    nb::ShaderVariant variant;
    const auto flat = nb::shader_key(content, vertex, variant, true, 0);
    const bool integers = layout && (layout->uint_elements | layout->sint_elements);
    if (!integers && !(volumes | cubes | stencil)) return flat;
    const auto& program = programs.get(flat, vertex);
    // Vertex declarations are indexed by fetch element. Shader masks are
    // indexed by input location, which need not follow declaration order.
    if (integers) {
        for (const auto& a : program.inputs) {
            if (a.element >= layout->count || a.location >= 32)
                throw std::invalid_argument("invalid DX12 integer fetch");
            if (layout->uint_elements & (1u << a.element)) variant.uint_in |= 1u << a.location;
            if (layout->sint_elements & (1u << a.element)) variant.sint_in |= 1u << a.location;
        }
    }
    const UINT used = program.header.textures;
    volumes &= used;
    cubes &= used;
    stencil &= used;
    if (!(volumes | cubes | stencil | variant.uint_in | variant.sint_in)) return flat;
    for (; stencil; stencil &= stencil - 1)
        variant.kinds[std::countr_zero(stencil)] = 1;
    for (; cubes; cubes &= cubes - 1)
        variant.dims[std::countr_zero(cubes)] = gcn::TexDim::Cube;
    for (; volumes; volumes &= volumes - 1)
        variant.dims[std::countr_zero(volumes)] = gcn::TexDim::Tex3D;
    return nb::shader_key(content, vertex, variant, true, 0);
}
const Pipeline& Pipelines::resolve(const PipelineKey& key, const Layout& layout, const NativeFixedState& state) const {
    {
        std::shared_lock guard(lock);
        auto it = entries.find(key);
        if (it != entries.end()) return it->second;
    }
    std::unique_lock guard(lock);
    if (auto it = entries.find(key); it != entries.end()) return it->second;
    const auto* patch = key.assembly == Assembly::TrianglePatches ? &patches().get(uint32_t(key.vertex)) : nullptr;
    const Program& vs = patch ? patches().stage(patch->vertex) : programs.get(key.vertex, true);
    if (!key.pixel && (!key.formats.depth || key.formats.count()))
        throw std::invalid_argument("missing DX12 pixel shader outside depth-only pass");
    const Program* ps = key.pixel ? &programs.get(key.pixel, false) : nullptr;
    Requirements requirements(vs.header, ps ? ps->header : ProgramHeader{});
    PatchStages stages{};
    if (patch) {
        if (key.rectangle || patch->pixel != key.pixel) throw std::logic_error("mismatched patch pipeline");
        auto bind = [&](uint32_t id) {
            const auto& p = patches().stage(id);
            requirements.constants |= p.header.constants;
            requirements.textures |= p.header.textures;
            requirements.samplers |= p.header.samplers;
            return D3D12_SHADER_BYTECODE{p.code.data(), p.code.size()};
        };
        stages = {bind(patch->hull), bind(patch->domain)};
    }
    std::array<D3D12_INPUT_ELEMENT_DESC, 32> inputs{};
    UINT n = 0, vertices = 0, instances = 0;
    for (const auto& a : vs.inputs) {
        if (a.element >= layout.count || (a.index != 0 && a.index != 3))
            throw std::invalid_argument("unsupported DX12 fetch stream or divisor");
        auto input = layout.inputs[a.element];
        const auto format = ng::vertex_format(layout.elements[a.element].format);
        if (a.format != 0xff && (a.format != format.dfmt || a.number != format.nfmt))
            throw std::invalid_argument("DX12 fetch needs a different typed format");
        const auto slot = input.InputSlot;
        if (uint64_t(input.AlignedByteOffset) + a.offset + formats[format.dfmt].bytes > layout.stride[slot])
            throw std::invalid_argument("DX12 fetch crosses the vertex stride");
        input.AlignedByteOffset += a.offset;
        input.SemanticIndex = a.location;
        if (a.index == 3) {
            input.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
            input.InstanceDataStepRate = 1;
            instances |= 1u << slot;
        } else vertices |= 1u << slot;
        inputs[n++] = input;
    }
    if (vertices & instances) throw std::invalid_argument("mixed DX12 stream input rates");
    D3D12_SHADER_BYTECODE gs{};
    if (key.rectangle) {
        const auto& program = programs.rectangle(vs.header.outputs);
        gs = {program.code.data(), program.code.size()};
    }
    D3D12_SHADER_BYTECODE pixel{};
    if (ps) pixel = {ps->code.data(), ps->code.size()};
    auto pso = device.pipeline({vs.code.data(), vs.code.size()}, pixel,
                               {inputs.data(), n}, state, key.formats, gs, key.bias, key.assembly, stages);
    return entries.emplace(key, Pipeline{std::move(pso), requirements, vertices, instances, (vs.header.outputs & kReadsMatrices) != 0}).first->second;
}

void Geometry::publish(Device& device, uint32_t& ref, uint64_t owner, const void* data, uint64_t bytes, bool index, UINT handle) {
    if (!owner || bytes > UINT_MAX) throw std::invalid_argument("bad geometry");
    replace(device, ref, owner, device.geometry(data, UINT(bytes), index), index);
    entries[ref].handle = handle;
}
void Geometry::replace(Device& device, uint32_t& ref, uint64_t owner, Buffer&& next, bool index) {
    if (ref && ref < entries.size() && entries[ref].owner == owner) {
        device.retire(std::move(entries[ref].buffer));
    } else if (!free.empty()) {
        ref = free.back();
        free.pop_back();
    } else {
        ref = uint32_t(entries.size());
        entries.emplace_back();
    }
    entries[ref] = {std::move(next), owner, index};
}
const Buffer& Geometry::get(uint32_t ref, uint64_t owner, bool index) const {
    if (!ref || ref >= entries.size() || !owner || entries[ref].owner != owner || entries[ref].index != index)
        throw std::invalid_argument("stale DX12 geometry handle");
    return entries[ref].buffer;
}
void Geometry::release_pool(Device& device, UINT pool) {
    for (UINT i = 1; i < entries.size(); ++i)
        if (in_pool(entries[i].handle, pool)) release(device, i, entries[i].owner);
}
void Geometry::release(Device& device, uint32_t ref, uint64_t owner) {
    if (!ref || ref >= entries.size() || !owner || entries[ref].owner != owner) return;
    device.retire(std::move(entries[ref].buffer));
    entries[ref] = {};
    free.push_back(ref);
}

Context::Context(Device& d, Geometry& g, const Pipelines& cache, uint64_t engine)
    : device(d), geometry(g), publication(g.publication, std::defer_lock), pipelines(cache), owner(engine), mesh{} {}
Runtime::~Runtime() {
    recording.reset();
    installed = nullptr;
    // Display::~Display joins its fence worker before geometry is destroyed.
}
std::unique_lock<std::shared_mutex> Context::writer() {
    if (publication.owns_lock()) return {};
    return std::unique_lock(geometry.publication);
}
std::shared_lock<std::shared_mutex> Context::reader() {
    if (publication.owns_lock()) return {};
    return std::shared_lock(geometry.publication);
}
Context::~Context() = default;
Commands& Context::commands() const {
    if (!current_list) throw std::logic_error("DX12 command outside an engine list");
    return *current_list;
}
void Context::begin_list() {
    if (current_list) throw std::logic_error("nested DX12 command list");
    current_list = &device.open_list();
    if (fixed.flags & NativeFixedState::DepthBounds) depth_bounds(min_depth, max_depth);
    if (has_viewport) viewport(vp);
    dirty = used != 0;
    bindings.dirty = bindings.images | bindings.samplers;
}
void Context::attach(const void* context) {
    if (context && context == attached) return;
    if (!context && current_list) throw std::logic_error("DX12 context detached while recording");
    if (!context || attached) {
        // List-local upload addresses and mesh views must not survive a
        // detach or a switch to another engine recording context.
        used = bound = 0;
        dirty = has_viewport = false;
        mesh = {};
        bindings = {};
        selected = nullptr;
        layout = nullptr;
        vertex_generation = pixel_generation = vs = ps = 0;
        targets = {};
        bias = {};
    }
    attached = context;
}
void Context::begin_pass() {
    auto& c = commands();
    if (!c.in_pass) device.begin_pass(c, targets);
}
void Context::end_pass() {
    if (current_list) device.end_pass(*current_list);
}
void Context::viewport(D3D12_VIEWPORT value) {
    vp = value;
    has_viewport = true;
    if (current_list) {
        current_list->viewport = value;
        current_list->list->RSSetViewports(1, &vp);
    }
}
// Every GPU address here belongs to the recording frame. Saving a view
// copies only immutable bindings. It never shares an allocator or cursor.
struct View {
    uint64_t generation;
    std::array<D3D12_CONSTANT_BUFFER_VIEW_DESC, 32> constants;
    UINT used;
    Bindings resources;
    D3D12_VIEWPORT vp;
    UINT has_viewport;
    Attachments targets;
    Bias bias;
};
static_assert(std::is_trivially_copyable_v<View> && sizeof(View) <= sizeof(gfx::SavedDeviceState::native_view));
void Context::save(gfx::SavedDeviceState& saved) const {
    commands();
    View view{device.generation_id(), constants, used, bindings, vp, has_viewport, targets, bias};
    std::memcpy(saved.native_view, &view, sizeof view);
}
void Context::inherit(const gfx::SavedDeviceState* saved) {
    commands();
    if (!saved) return;
    View view;
    std::memcpy(&view, saved->native_view, sizeof view);
    if (view.generation != device.generation_id()) throw std::logic_error("expired DX12 view");
    if (targets != view.targets) {
        end_pass();
        targets = view.targets;
        selected = nullptr;
    }
    bias = view.bias;
    selected = nullptr;
    constants = view.constants;
    used = view.used;
    dirty = used != 0;
    bindings = view.resources;
    bindings.dirty = bindings.images | bindings.samplers;
    if (view.has_viewport) viewport(view.vp);
}
void Context::close_list(Record& record) {
    device.close_list(commands(), record);
    current_list = nullptr;
}
Context& Context::active() {
    return recording ? *recording : acquire(0);
}
void Context::set_layout(const Layout* l) {
    if (layout == l) return;
    layout = l;
    selected = nullptr;
    bound = mesh.stream_count = 0;
    mesh.streams = {};
}
Context& Context::current(uint64_t owner) {
    if (!owner) throw std::invalid_argument("null DX12 engine device");
    return recording && recording->owner == owner ? *recording : acquire(owner);
}
void Context::stream(UINT slot, const Buffer& vb, UINT offset, UINT vertices) {
    if (!layout || slot >= 4 || !layout->stride[slot] || !vb.resource ||
        uint64_t(vertices) * layout->stride[slot] + offset > vb.bytes)
        throw std::invalid_argument("invalid DX12 stream range");
    mesh.streams[slot] = {vb.resource->GetGPUVirtualAddress() + offset, vertices * layout->stride[slot], layout->stride[slot]};
    mesh.stream_count = std::max(mesh.stream_count, slot + 1);
    bound |= 1u << slot;
}
void Context::indices(const Buffer& ib, bool wide) {
    if (!ib.resource || ib.bytes % (wide ? 4 : 2)) throw std::invalid_argument("invalid DX12 index buffer");
    mesh.index_data = ib.index_data.empty() ? nullptr : ib.index_data.data();
    mesh.indices = {ib.resource->GetGPUVirtualAddress(), ib.bytes, wide ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
}
void* Context::allocate(UINT stage, UINT slot, UINT bytes) {
    const UINT index = slot_index(stage, slot);
    void* p = device.allocate_constant(commands(), bytes, constants[index]);
    used |= 1u << index;
    dirty = true;
    return p;
}
void Context::bind_constants(UINT stage, UINT slot, const void* data, UINT bytes) {
    if (!data) {
        used &= ~(1u << slot_index(stage, slot));
        return;
    }
    std::memcpy(allocate(stage, slot, bytes), data, bytes);
}
void Context::depth_bounds(float lo, float hi) {
    min_depth = lo;
    max_depth = hi;
    if (!current_list) return;
    ComPtr<ID3D12GraphicsCommandList1> extended;
    check(current_list->list.As(&extended));
    extended->OMSetDepthBounds(lo, hi);
}
void Context::set_fixed(const NativeFixedState& state) {
    auto next = state;
    next.stencil_ref = fixed.stencil_ref;
    if (std::memcmp(&next, &fixed, sizeof fixed)) selected = nullptr;
    fixed = state;
}
bool Context::draw(UINT primitive, UINT first, UINT count, UINT instances, bool indexed,
                   const void* vertices, UINT stride, UINT patch_tag, bool matrices) {
    if (!enabled || !count || !instances) return true;
    if (!patch_tag && !vs) throw std::logic_error("incomplete DX12 draw bindings");
    const bool quads = primitive == 7;
    const bool rect = primitive == 6;
    const auto mode = patch_tag ? Assembly::TrianglePatches : assembly(primitive, indexed, mesh.indices.Format == DXGI_FORMAT_R32_UINT);
    if (quads && (count % 4 || (!indexed && first > INT_MAX)))
        throw std::invalid_argument("bad DX12 quad range");
    begin_pass();
    auto& cmd = commands();
    if (!selected || patch_tag != selected_patch || rect != selected_rect || mode != selected_assembly) {
        // Fullscreen vertex-ID draws do not have a vertex declaration.
        static const Layout empty{};
        const auto& input = layout ? *layout : empty;
        const auto vertex = patch_tag ? patch_tag : pipelines.variant(vs, true, bindings.volumes & 0xffff, bindings.cubes & 0xffff, bindings.stencil & 0xffff, &input);
        const auto pixel = patch_tag ? pipelines.patches().get(patch_tag).pixel : pipelines.variant(ps, false, bindings.volumes >> 16, bindings.cubes >> 16, bindings.stencil >> 16);
        selected = &pipelines.resolve({vertex, pixel, input.id, fixed, cmd.formats, rect, bias, mode}, input, fixed);
        selected_patch = patch_tag;
        selected_rect = rect;
        selected_assembly = mode;
    }
    const auto& pipeline = *selected;
    if (matrices && !pipeline.reads_matrices) return false;  // (its instances can't be told apart: one draw each)
    bindings.require(pipeline.resources, used);
    // Inline vertices replace the streams only for this draw. Keep the
    // context's original mesh intact even when validation rejects a call.
    Mesh immediate;
    if (vertices) {
        if (!stride || stride > 2048 || uint64_t(stride) * count > UINT_MAX || pipeline.instance_streams)
            throw std::invalid_argument("bad DX12 inline geometry");
        for (unsigned i = 0; i < 4; ++i)
            if ((pipeline.vertex_streams & (1u << i)) && layout->stride[i] != stride)
                throw std::invalid_argument("DX12 inline stride mismatch");
        D3D12_GPU_VIRTUAL_ADDRESS address;
        auto* dest = device.transient(commands(), count * stride, address);
        std::memcpy(dest, vertices, count * stride);
        for (unsigned i = 0; i < 4; ++i) if (pipeline.vertex_streams & (1u << i)) {
            immediate.streams[i] = {address, count * stride, stride};
            immediate.stream_count = i + 1;
        }
    }
    const Mesh& input = vertices ? immediate : mesh;
    if (!vertices && ((pipeline.vertex_streams | pipeline.instance_streams) & ~bound))
        throw std::logic_error("missing DX12 input stream");
    const uint64_t end = uint64_t(first) + count;
    if (indexed && end * (input.indices.Format == DXGI_FORMAT_R32_UINT ? 4 : 2) > input.indices.SizeInBytes)
        throw std::out_of_range("DX12 index range");
    for (UINT i = 0; i < input.stream_count; ++i) {
        const uint64_t records = (pipeline.instance_streams >> i & 1) ? instances :
                                 (!indexed && (pipeline.vertex_streams >> i & 1)) ? end : 0;
        if (records * input.streams[i].StrideInBytes > input.streams[i].SizeInBytes)
            throw std::out_of_range("DX12 vertex or instance range");
    }
    UINT feedback = 0;
    for (auto mask = pipeline.resources.textures; mask; mask &= mask - 1) {
        const UINT id = bindings.words[std::countr_zero(mask)] & 0xffff;
        if (id && std::find(cmd.active_views.begin(), cmd.active_views.end(), id) != cmd.active_views.end())
            feedback |= mask & -mask;
    }
    if (feedback) {
        auto words = bindings.words;
        std::array<UINT, 7> views{};
        for (auto mask = feedback; mask; mask &= mask - 1) {
            auto& word = words[std::countr_zero(mask)];
            const auto& active = cmd.active_views;
            const auto index = std::find(active.begin(), active.end(), word & 0xffff) - active.begin();
            if (index >= 7) throw std::logic_error("invalid DX12 feedback attachment");
            if (!views[index]) views[index] = device.snapshot(cmd, UINT(index));
            word = (word & 0xffff0000u) | views[index];
        }
        device.bind(cmd, words, bindings.dirty | feedback);
        // Restore the original texture slots on the next ordinary draw.
        bindings.dirty = feedback;
    }
    if (dirty && used) {
        device.constants(cmd, constants, used);
        dirty = false;
    }
    if (!feedback && bindings.dirty) {
        device.bind(cmd, bindings.words, bindings.dirty);
        bindings.dirty = 0;
    }
    device.stencil_ref(cmd, fixed.stencil_ref);
    if (patch_tag) device.draw_patches(cmd, pipeline.pso.Get(), input, count, instances, first, indexed);
    else device.draw(cmd, pipeline.pso.Get(), input, count, instances, first, indexed, primitive);
    return true;
}
}

namespace d1 {
using dx12::Context;
uint32_t native_latch_scene(const nb::LatchFrame& frame) {
    return Context::active().device.scenes.add(frame);
}
nb::LatchRow* native_latch_rows(uint64_t dev, uint32_t scene, uint32_t count, const float* const* addresses) {
    auto& c = Context::current(dev);
    return c.commands().camera.reserve(c.device.scenes, scene, count, addresses);
}
void native_end_of_pipe_interrupt(uint64_t dev) { Context::current(dev).commands().interrupt = true; }
void device_list_begin(uint64_t dev) { Context::current(dev).begin_list(); }
void device_list_save(uint64_t dev, uint64_t saved) {
    if (!saved) throw std::invalid_argument("null DX12 view");
    Context::current(dev).save(*reinterpret_cast<engine::gfx::SavedDeviceState*>(saved));
}
void device_list_inherit(uint64_t dev, uint64_t saved) {
    Context::current(dev).inherit(reinterpret_cast<const engine::gfx::SavedDeviceState*>(saved));
}
void device_list_close(uint64_t dev, uint64_t record) {
    if (!record) throw std::invalid_argument("null DX12 command record");
    Context::current(dev).close_list(*reinterpret_cast<dx12::Record*>(record));
}
void* native_vertex_layout_create(const void* elements, int32_t count, const uint32_t* strides) {
    if (count < 0 || count > 32 || !strides || (count && !elements)) throw std::invalid_argument("bad DX12 layout");
    auto layout = std::make_unique<dx12::Layout>();
    static std::atomic<uint64_t> next_id{1};
    layout->id = next_id.fetch_add(1, std::memory_order_relaxed);
    layout->count = UINT(count);
    std::memcpy(layout->stride, strides, sizeof layout->stride);
    if (count) std::memcpy(layout->elements, elements, count * sizeof layout->elements[0]);
    for (int i = 0; i < count; ++i) {
        auto& e = layout->elements[i];
        const auto fmt = ng::vertex_format(e.format);
        const auto& f = dx12::formats[fmt.dfmt];
        const DXGI_FORMAT types[] = {f.unorm, f.snorm, dx12::X, dx12::X, f.u, f.i, dx12::X, f.f};
        const UINT stream = e.stream & 31;
        if (stream >= 4 || types[fmt.nfmt] == dx12::X || e.offset + f.bytes > strides[stream] || strides[stream] > 2048)
            throw std::invalid_argument("unsupported DX12 vertex element");
        if (fmt.nfmt == 4) layout->uint_elements |= 1u << i;
        if (fmt.nfmt == 5) layout->sint_elements |= 1u << i;
        layout->inputs[i] = {"TEXCOORD", UINT(i), types[fmt.nfmt], stream, e.offset};
    }
    return static_cast<engine::gfx::VertexLayout*>(layout.release());
}
void native_vertex_layout_destroy(void* p) {
    delete static_cast<dx12::Layout*>(static_cast<engine::gfx::VertexLayout*>(p));
}
void native_ctx_layout(uint64_t dev, const void* p) {
    Context::current(dev).set_layout(static_cast<const dx12::Layout*>(static_cast<const engine::gfx::VertexLayout*>(p)));
}
void native_ctx_shaders(uint64_t dev, const void* vs, const void* ps) {
    auto& c = Context::current(dev);
    const auto vertex = dx12::shader_handle(vs, true);
    const auto pixel = dx12::shader_handle(ps, false);
    if ((vs && !vertex) || (ps && !pixel)) throw std::invalid_argument("unregistered DX12 shader");
    if (vertex == c.vertex_generation && pixel == c.pixel_generation) return;
    // Hash each immutable shader generation just once per recording worker.
    thread_local std::unordered_map<uint64_t, uint64_t> keys;
    auto resolve = [](uint64_t generation, const void* object, bool vertex) -> uint64_t {
        if (!generation) return 0;
        if (auto it = keys.find(generation); it != keys.end()) return it->second;
        const auto& shader = nb::engine_shader_desc(static_cast<const uint8_t*>(object), vertex);
        if (!nb::fixed_semantics(shader)) throw std::invalid_argument("unlinked DX12 shader");
        return keys.emplace(generation, nb::shader_content(shader)).first->second;
    };
    const auto v = resolve(vertex, vs, true), p = resolve(pixel, ps, false);
    if (v != c.vs || p != c.ps) c.selected = nullptr;
    c.vs = v;
    c.ps = p;
    c.vertex_generation = vertex;
    c.pixel_generation = pixel;
}
void native_clear(uint64_t dev, uint32_t mask, const NativeClearValues& v) {
    auto& c = Context::current(dev);
    c.begin_pass();
    c.device.clear(c.commands(), mask, v.color, v.depth, v.stencil, v.stencil_write_mask);
}
void native_ctx_context(uint64_t dev, const void* ctx) { Context::current(dev).attach(ctx); }
void native_ctx_raster(uint64_t dev, float units, float scale) {
    auto& c = Context::current(dev);
    auto bias = dx12::Bias::make(units, scale);
    if (c.bias != bias) c.selected = nullptr;
    c.bias = bias;
}
void native_ctx_depth_bounds(uint64_t dev, float lo, float hi) { Context::current(dev).depth_bounds(lo, hi); }
void native_ctx_fixed(uint64_t dev, const NativeFixedState* state) { Context::current(dev).set_fixed(*state); }
bool native_engine_texture_described(const void* object) {
    auto guard = Context::active().reader();
    return Context::active().device.resident(dx12::Texture::read(object));
}
static uint32_t target_name(const void* object) {
    uint32_t word = 0;
    if (object) std::memcpy(&word, object, sizeof word);
    return word >> 24 == 0xd2 ? word & 0xfffff : 0;
}
bool native_texture_named(const void* object) {
    return native_engine_texture_described(object) || Context::active().device.bound(target_name(object));
}
bool native_texture_resident(const void* object) { return native_engine_texture_described(object); }
uint64_t native_texture_bytes(uint32_t format, uint32_t w, uint32_t h, uint32_t mips) {
    return dx12::Surface{format, w, h, mips}.bytes();
}
bool native_engine_texture_create(void* object, uint32_t handle, uint32_t format, uint32_t w, uint32_t h, uint32_t mips) {
    auto guard = Context::active().writer();
    return Context::active().device.create_texture(object, handle, {format, w, h, mips});
}
void native_engine_texture_write(const void* object, const uint8_t* src, uint32_t stride, uint32_t bytes, uint32_t rows) {
    auto guard = Context::active().writer();
    Context::active().device.write_texture(dx12::Texture::read(object), src, stride, bytes, rows);
}
void native_engine_texture_freed(const void* object) {
    auto guard = Context::active().writer();
    Context::active().device.free_texture(dx12::Texture::read(object));
}
bool native_texture_build_size(uint32_t handle, uint32_t* w, uint32_t* h) {
    auto guard = Context::active().reader();
    return Context::active().device.texture_size(handle, w, h);
}
uint64_t native_texture_build_mip_bytes(uint32_t bytes, uint32_t w, uint32_t h, uint32_t level) {
    return uint64_t(bytes) * dx12::Surface::extent(w, level, true) * dx12::Surface::extent(h, level, true);
}
void native_texture_built(uint32_t handle, const uint8_t* blocks, uint32_t first, uint32_t levels) {
    auto guard = Context::active().writer();
    Context::active().device.build_texture(handle, blocks, first, levels);
}
void native_ctx_texture(uint64_t dev, uint32_t stage, uint32_t slot, const void* texture) {
    auto& c = Context::current(dev);
    auto guard = c.reader();
    const auto ref = target_name(texture);
    const auto id = ref ? c.device.target_view(ref) : texture ? c.device.descriptor(dx12::Texture::read(texture)) : 0;
    const UINT bit = 1u << dx12::slot_index(stage, slot);
    const UINT stencil = (ref & dx12::Device::stencil_plane) ? bit : 0;
    if ((c.bindings.stencil & bit) != stencil) c.selected = nullptr;
    c.bindings.stencil = (c.bindings.stencil & ~bit) | stencil;
    const UINT cube = !ref && id && c.device.cube(id) ? bit : 0;
    if ((c.bindings.cubes & bit) != cube) c.selected = nullptr;
    c.bindings.cubes = (c.bindings.cubes & ~bit) | cube;
    const UINT volume = !ref && id && c.device.volume(id) ? bit : 0;
    if ((c.bindings.volumes & bit) != volume) c.selected = nullptr;
    c.bindings.volumes = (c.bindings.volumes & ~bit) | volume;
    c.bindings.set(stage, slot, false, id, texture != nullptr);
}
void native_ctx_resources(uint64_t dev, const void* textures, const void* samplers) {
    auto t = static_cast<const void* const*>(textures);
    auto s = static_cast<const void* const*>(samplers);
    native_ctx_textures_clear(dev);
    for (UINT st : {1u, 2u}) for (UINT i = 0; i < 16; ++i) {
        if (t && t[st * 16 + i]) native_ctx_texture(dev, st, i, t[st * 16 + i]);
        if (s && s[st * 16 + i]) native_ctx_sampler(dev, st, i, s[st * 16 + i]);
    }
}
void native_ctx_index(uint64_t dev, uint32_t handle, const void* object) {
    native_index_buffer(dev, handle, object);
}
void native_sampler_loaded(void* descriptor) {
    auto& c = Context::active();
    auto guard = c.writer();
    c.device.load_sampler(descriptor);
}
void native_ctx_sampler(uint64_t dev, uint32_t stage, uint32_t slot, const void* sampler) {
    dx12::Sampler s{};
    if (sampler) {
        std::memcpy(&s, sampler, sizeof s);
        if (s.mark != dx12::Sampler::tag) throw std::invalid_argument("unpublished DX12 sampler");
    }
    Context::current(dev).bindings.set(stage, slot, true, s.descriptor, sampler != nullptr);
}
void native_ctx_textures_clear(uint64_t dev) {
    auto& c = Context::current(dev);
    if (c.bindings.volumes || c.bindings.cubes || c.bindings.stencil) c.selected = nullptr;
    c.bindings = {};
}
void native_bind_constants(uint64_t dev, uint32_t stage, uint32_t slot, const void* data, uint32_t bytes) {
    Context::current(dev).bind_constants(stage, slot, data, bytes);
}
// Keep lock scope at publication and stream binding. Draws only use the
// GPU addresses already recorded on their context.
bool native_resource_pool_destroying(uint32_t) {
    // Finish any publication that could still be reading pool storage.
    auto guard = Context::active().writer();
    return true;
}
void native_resource_pool_destroyed(uint32_t pool, bool retiring) {
    if (!retiring) return;
    auto& c = Context::active();
    auto guard = c.writer();
    c.geometry.release_pool(c.device, pool);
    c.device.release_pool(pool);
    nb::engine_shaders_released(pool);
}
void native_resource_publish_begin() { Context::active().publication.lock(); }
void native_resource_publish_end() { Context::active().publication.unlock(); }
void* native_vertex_buffer_memory(void* object, uint32_t* ref, uint64_t bytes) {
    if (!object || !ref || !bytes || bytes > UINT_MAX) throw std::invalid_argument("bad dynamic vertex allocation");
    auto& c = Context::active();
    auto guard = c.writer();
    auto next = c.device.writable(UINT(bytes));
    auto* mapped = next.mapped;
    c.geometry.replace(c.device, *ref, uint64_t(object), std::move(next), false);
    return mapped;
}
void native_buffer_bound(void* object, uint32_t handle, bool index, bool) {
    auto& c = Context::active();
    auto guard = c.writer();
    if (!object) throw std::invalid_argument("null geometry");
    if (index) {
        auto& ib = *static_cast<engine::gfx::IndexBufferData*>(object);
        c.geometry.publish(c.device, ib.native_buffer, uint64_t(object), reinterpret_cast<void*>(ib.address),
                           uint64_t(ib.count) * (ib.wide ? 4 : 2), true, handle);
    } else {
        auto& vb = *static_cast<engine::gfx::VertexBufferData*>(object);
        c.geometry.publish(c.device, vb.native_buffer, uint64_t(object), reinterpret_cast<void*>(vb.address), vb.bytes, false, handle);
    }
}
void native_buffer_free(uint32_t ref, uint64_t object) {
    auto& c = Context::active();
    auto guard = c.writer();
    c.geometry.release(c.device, ref, object);
}
void native_vertex_stream(uint64_t dev, uint32_t slot, uint32_t, const void* object, uint32_t offset, uint32_t vertices) {
    auto& c = Context::current(dev);
    auto guard = c.reader();
    if (!object) throw std::invalid_argument("null vertex stream");
    const auto& vb = *static_cast<const engine::gfx::VertexBufferData*>(object);
    c.stream(slot, c.geometry.get(vb.native_buffer, uint64_t(object), false), offset, vertices);
}
void native_index_buffer(uint64_t dev, uint32_t, const void* object) {
    auto& c = Context::current(dev);
    auto guard = c.reader();
    if (!object) return c.clear_indices();
    const auto& ib = *static_cast<const engine::gfx::IndexBufferData*>(object);
    c.indices(c.geometry.get(ib.native_buffer, uint64_t(object), true), ib.wide != 0);
}
void native_ctx_draws_on(uint64_t dev, uint8_t on) { Context::current(dev).enabled = on != 0; }
void native_ctx_viewport(uint64_t dev, const uint32_t* xywh, float zmin, float zmax) {
    auto& c = Context::current(dev);
    c.viewport({float(int32_t(xywh[0])), float(int32_t(xywh[1])), float(xywh[2]), float(xywh[3]), zmin, zmax});
}
uint64_t native_alloc_constants(uint64_t dev, uint32_t stage, uint32_t slot, uint32_t bytes) {
    return uint64_t(Context::current(dev).allocate(stage, slot, bytes));
}
void* native_alloc_constants_raw(uint64_t dev, uint32_t bytes, uint32_t align_log2) {
    if (align_log2 > 8) throw std::invalid_argument("DX12 constant alignment exceeds 256");
    auto& c = Context::current(dev);
    D3D12_GPU_VIRTUAL_ADDRESS address;
    return c.device.transient(c.commands(), bytes, address);
}
void native_draw_fullscreen(uint64_t dev, uint64_t) {
    Context::current(dev).draw(6, 0, 3, 1, false);
}
void native_draw_inline(uint64_t dev, uint32_t prim, int32_t primitives, const void* data, int32_t stride, uint64_t) {
    auto& c = Context::current(dev);
    if (!c.layout || !data || !c.enabled || !primitives) return;
    c.draw(prim, 0, dx12::vertex_count(prim, primitives), 1, false, data, UINT(stride));
}
void native_draw_quads(uint64_t dev, uint32_t prim, uint32_t first, int32_t primitives, uint64_t) {
    auto& c = Context::current(dev);
    if (!c.enabled || !primitives) return;
    const UINT n = dx12::vertex_count(prim, primitives);
    if (uint64_t(first) + n > 0xffff) throw std::out_of_range("DX12 shared index range");
    c.draw(prim, first, n, 1, false);
}
void native_draw(uint64_t dev, uint32_t prim, uint32_t n, uint32_t instances, uint64_t) {
    Context::current(dev).draw(prim, 0, n, instances, false);
}
void native_draw_indexed_patch(uint64_t dev, uint32_t technique, uint32_t first, uint32_t count) {
    Context::current(dev).draw_patches(technique, first, count, 1, true);
}
void native_draw_indexed_matrices(uint64_t dev, uint32_t prim, int32_t first, uint32_t count, uint32_t slot, const void* const* matrix, uint32_t n, uint64_t caller) {
    auto& c = Context::current(dev);
    if (first < 0) throw std::out_of_range("negative DX12 first index");
    if (n > 1 && slot == gcn::kMatrixSlot) {
        auto* out = static_cast<uint8_t*>(c.allocate(2, slot, n * 64));
        for (uint32_t i = 0; i < n; ++i) std::memcpy(out + i * 64, matrix[i], 64);
        if (c.draw(prim, UINT(first), count, n, true, nullptr, 0, 0, true)) return;
    }
    for (uint32_t i = 0; i < n; ++i)
        std::memcpy(c.allocate(2, slot, 64), matrix[i], 64), native_draw_indexed(dev, prim, first, count, 1, caller);
}
void native_draw_indexed(uint64_t dev, uint32_t prim, int32_t first, uint32_t n, uint32_t instances, uint64_t) {
    if (first < 0) throw std::out_of_range("negative DX12 first index");
    Context::current(dev).draw(prim, UINT(first), n, instances, true);
}
}
