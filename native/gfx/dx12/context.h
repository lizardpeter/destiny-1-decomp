#pragma once
#include "device.h"
#include "engine/gfx/device_context.h"

namespace d1::dx12 {
namespace gfx = engine::gfx;

// The engine owns the layout. Its header remains usable by set_vertex_stream.
// The D3D input elements are produced once at vertex_layout_create.
struct Layout final : gfx::VertexLayout {
    std::array<D3D12_INPUT_ELEMENT_DESC, 32> inputs{};
    UINT streams = 0;
};
struct VertexProgram final : gfx::VsWrapper {
    D3D12_SHADER_BYTECODE code{};
};
struct Material {
    const VertexProgram* vertex;
    const Layout* layout;
    ComPtr<ID3D12PipelineState> pso;
    UINT stencil_ref;
    Material(Device&, const VertexProgram&, const Layout&, D3D12_SHADER_BYTECODE pixel, const NativeFixedState&);
};

// A device-local handle table. Engine objects store the handle directly.
// Retired allocations remain owned by the recording frame until its fence.
class Geometry {
public:
    void publish(Device&, uint32_t& ref, uint64_t owner, const void* data, uint64_t bytes, bool index);
    const Buffer& get(uint32_t ref, uint64_t owner, bool index) const;
    void release(Device&, uint32_t ref, uint64_t owner);
private:
    struct Entry {
        Buffer buffer{};
        uint64_t owner = 0;
        bool index = false;
    };
    std::vector<Entry> entries{1};
    std::vector<uint32_t> free;
};

// One scope per recording. Its state never survives the allocator fence.
// Material, layout and static buffer objects are owned by the asset caller.
struct Context {
    Context(Device&, Geometry&, gfx::GfxDevice&);
    static Context& active();
    void set_layout(const Layout* l);
    ~Context();
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    static Context& current(uint64_t owner);
    void stream(UINT slot, const Buffer&, UINT offset, UINT vertices);
    void clear_indices() { mesh.indices = {}; }
    void indices(const Buffer&, bool wide);
    void draw(UINT primitive, UINT first, UINT count, UINT instances, bool indexed);
    void* allocate(UINT stage, UINT slot, UINT bytes);
    Device& device;
    Geometry& geometry;
    const Layout* layout = nullptr;
    const VertexProgram* vs = nullptr;
    const Material* ps = nullptr;
    bool enabled = true;
private:
    uint64_t owner;
    Mesh mesh;
    UINT bound = 0;
    std::array<D3D12_CONSTANT_BUFFER_VIEW_DESC, 32> constants{};
    UINT used = 0;
    bool dirty = false;
};
}
