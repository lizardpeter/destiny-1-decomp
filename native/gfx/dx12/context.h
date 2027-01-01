#pragma once
#include "device.h"
#include "material.h"
#include "material_index.h"
#include "patch_library.h"
#include <optional>
#include <shared_mutex>
#include "engine/gfx/device_context.h"

namespace d1::dx12 {
namespace gfx = engine::gfx;

// The engine owns the layout. Its header remains usable by set_vertex_stream.
// The D3D input elements are produced once at vertex_layout_create.
struct Layout final : gfx::VertexLayout {
    std::array<D3D12_INPUT_ELEMENT_DESC, 32> inputs{};
    uint64_t id = 0;
    UINT uint_elements = 0, sint_elements = 0;
};
struct Pipeline {
    ComPtr<ID3D12PipelineState> pso;
    Requirements resources;
    UINT vertex_streams, instance_streams;
    bool reads_matrices;  // (ProgramHeader)
};
class Pipelines {
    Device& device;
    const Programs& programs;
    std::optional<PatchLibrary> patch_library;
    mutable std::shared_mutex lock;
    // No erases. A published entry remains stable across rehashes.
    mutable std::unordered_map<PipelineKey, Pipeline, PipelineKey::Hash> entries;
public:
    Pipelines(Device& d, const Programs& p) : device(d), programs(p) {}
    size_t load_patches(std::istream& file) {
        if (patch_library || !entries.empty()) throw std::logic_error("patches must precede pipeline creation");
        return patch_library.emplace(file, programs).size();
    }
    const PatchLibrary& patches() const { return patch_library.value(); }
    void prepare(const gfx::VsWrapper*, const void*, const Layout&, const NativeFixedState&, Formats = {}, bool rectangle = false, Bias = {});
    template<class Lookup>
    void prepare_material(const MaterialIndex& index, uint32_t tag, Lookup lookup, const Layout& layout,
                          const NativeFixedState& state, Formats attachments = {}, bool rectangle = false, Bias bias = {}) {
        const auto& pair = index.get(tag);

        const auto* vs = static_cast<const gfx::VsWrapper*>(lookup(pair.vertex, true));
        const void* ps = pair.pixel == UINT32_MAX ? nullptr : lookup(pair.pixel, false);
        if (!vs || (!ps && pair.pixel != UINT32_MAX)) throw std::invalid_argument("unloaded DX12 material shader");
        prepare(vs, ps, layout, state, attachments, rectangle, bias);
    }
    uint64_t variant(uint64_t content, bool vertex, UINT volumes, UINT cubes, UINT stencil, const Layout* layout = nullptr) const;
    const Pipeline& resolve(const PipelineKey&, const Layout&, const NativeFixedState&) const;
    const Pipeline& get(const PipelineKey& key) const { std::shared_lock guard(lock); return entries.at(key); }
    size_t size() const { std::shared_lock guard(lock); return entries.size(); }
};

// A device-local handle table. Engine objects store the handle directly.
// Retired allocations remain owned by the recording frame until its fence.
class Geometry {
public:
    std::shared_mutex publication;
    void replace(Device&, uint32_t& ref, uint64_t owner, Buffer&& next, bool index);
    void publish(Device&, uint32_t& ref, uint64_t owner, const void* data, uint64_t bytes, bool index, UINT handle = UINT_MAX);
    const Buffer& get(uint32_t ref, uint64_t owner, bool index) const;
    void release_pool(Device&, UINT pool);
    void release(Device&, uint32_t ref, uint64_t owner);
private:
    struct Entry {
        Buffer buffer{};
        uint64_t owner = 0;
        bool index = false;
        UINT handle = UINT_MAX;
    };
    std::vector<Entry> entries{1};
    std::vector<uint32_t> free;
};

// One scope per recording. Its state never survives the allocator fence.
// Pipeline, layout and static buffer objects are owned by the asset caller.
struct Context {
    Context(Device&, Geometry&, const Pipelines&, uint64_t owner);
    static Context& active();
    Commands& commands() const;
    Commands* recording_list() const { return current_list; }
    Attachments targets{};
    Bias bias{};
    void attach(const void* context);
    void begin_list();
    void begin_pass();
    void end_pass();
    void viewport(D3D12_VIEWPORT vp);
    void save(gfx::SavedDeviceState&) const;
    void inherit(const gfx::SavedDeviceState*);
    void close_list(Record& record);
    void set_layout(const Layout* l);
    ~Context();
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    static Context& current(uint64_t owner);
    void stream(UINT slot, const Buffer&, UINT offset, UINT vertices);
    void clear_indices() { mesh.indices = {}; mesh.index_data = nullptr; }
    void indices(const Buffer&, bool wide);
    // matrices: the instances are draws of one each, a matrix for each in a row; false if the program can't draw them so.
    bool draw(UINT primitive, UINT first, UINT count, UINT instances, bool indexed,
              const void* vertices = nullptr, UINT stride = 0, UINT patch_tag = 0, bool matrices = false);
    void draw_patches(UINT tag, UINT first, UINT count, UINT instances, bool indexed) {
        if (!tag) throw std::invalid_argument("missing patch technique");
        draw(3, first, count, instances, indexed, nullptr, 0, tag);
    }
    void* allocate(UINT stage, UINT slot, UINT bytes);
    Device& device;
    Geometry& geometry;
    std::unique_lock<std::shared_mutex> publication;
    std::unique_lock<std::shared_mutex> writer();
    std::shared_lock<std::shared_mutex> reader();
    const Layout* layout = nullptr;
    uint64_t vs = 0, ps = 0, vertex_generation = 0, pixel_generation = 0;
    const Pipelines& pipelines;
    bool selected_rect = false;
    UINT selected_patch = 0;
    Assembly selected_assembly = Assembly::Triangles;
    const Pipeline* selected = nullptr;
    NativeFixedState fixed{};
    Bindings bindings;
    float min_depth = 0, max_depth = 1;
    void depth_bounds(float lo, float hi);
    void set_fixed(const NativeFixedState& state);
    void bind_constants(UINT stage, UINT slot, const void* data, UINT bytes);
    bool enabled = true;
private:
    D3D12_VIEWPORT vp{};
    bool has_viewport = false;
    const void* attached = nullptr;
    Commands* current_list = nullptr;
    uint64_t owner;
    Mesh mesh;
    UINT bound = 0;
    std::array<D3D12_CONSTANT_BUFFER_VIEW_DESC, 32> constants{};
    UINT used = 0;
    bool dirty = false;
};
}
