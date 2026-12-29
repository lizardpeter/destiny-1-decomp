#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <array>
#include <span>
#include <vector>
#include "../../src/native_fixed_state.h"
#include "sampler.h"
#include "../backend/display_notice.h"
#include "batch.h"
#include "latch.h"
#include "latency.h"
#include "package.h"
#include "targets.h"
#include "primitives.h"
#include <unordered_map>
#include <mutex>
#include "../../src/native_query_result.h"

namespace d1::dx12 {
using Microsoft::WRL::ComPtr;
void check(HRESULT result);
struct Buffer {
    ComPtr<ID3D12Resource> resource;
    UINT bytes;
    void* mapped = nullptr;
    std::vector<uint8_t> index_data{};
};
struct TargetRead {
    Buffer storage;
    UINT64 address, mapping, span;
    UINT pitch, stride, bytes, rows;
    void publish();
};
struct PatchStages {
    D3D12_SHADER_BYTECODE hull{}, domain{};
};
struct Mesh {
    std::array<D3D12_VERTEX_BUFFER_VIEW, 4> streams{};
    UINT stream_count = 0;
    D3D12_INDEX_BUFFER_VIEW indices{};
    const uint8_t* index_data = nullptr;
};
// Each direct list owns its allocator and upload pages until its frame's
// fence signals. The device never redirects a shared command-list pointer.
struct alignas(64) Commands {
    CameraRows camera;
    std::vector<Buffer> writes;
    std::vector<TargetRead> reads;
    Attachments targets{};
    Formats formats{};
    bool in_pass = false;
    D3D12_CPU_DESCRIPTOR_HANDLE rt[4]{}, ds{};
    std::array<UINT, 7> active_views{};
    D3D12_VIEWPORT viewport{};
    struct Page { Buffer upload; uint8_t* mapped; };
    std::vector<Page> pages;
    UINT page = 0, offset = 0, slot = 0;
    TablePool::Cursor tables;
    bool interrupt = false, predicating = false;
    UINT query = 0;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
};
// Same pool identity as the engine's signed tag handles. Built-in
// resources have no pool and outlive package unloads.
inline bool in_pool(UINT handle, UINT pool) {
    const auto hi = int32_t(handle) >> 13;
    return handle != UINT_MAX && ((uint32_t(hi) >> 18 | 0x3ffu) & uint32_t(hi)) == pool;
}
struct Device {
    std::atomic<float> gamma{1};
    CameraScenes scenes;
    static constexpr UINT count = 3;
    // Target IDs are below 96. Bit 7 of a sampled reference selects its stencil plane.
    static constexpr UINT stencil_plane = 0x80;
    static constexpr DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Device(HWND window, UINT width, UINT height, bool warp);
    ~Device();
    Device(const Device&) = delete;
    void resize(UINT width, UINT height);
    Buffer buffer(UINT bytes, D3D12_HEAP_TYPE type, const void* initial = nullptr);
    Buffer writable(UINT bytes);
    Buffer geometry(const void* source, UINT bytes, bool index);
    void retire(Buffer&& buffer);
    ComPtr<ID3D12PipelineState> pipeline(D3D12_SHADER_BYTECODE vs, D3D12_SHADER_BYTECODE ps,
                                       std::span<const D3D12_INPUT_ELEMENT_DESC> inputs, const NativeFixedState& state, Formats formats,
                                       D3D12_SHADER_BYTECODE gs, Bias bias, Assembly assembly, PatchStages stages = {});
    void begin(const float clear[4], float depth = 1.0f, uint8_t stencil = 0);
    void ensure_upload();
    void release_pool(UINT pool);
    void start_lists(UINT capacity = Batch::capacity);
    uint64_t generation_id() const { return batch.generation_id(); }
    Commands& open_list();
    void close_list(Commands&, Record&);
    bool finish_frame(engine::gfx::GfxGlobals&);
    UINT fill(UINT id, UINT width, UINT height, bool depth, UINT code, bool display = false, UINT slices = 1, bool publish = true);
    UINT snapshot(Commands&, UINT attachment);
    void select_slice(UINT id, UINT slice);
    UINT binding(UINT id) const;
    void write_target(Commands*, UINT id, const void*, UINT pitch);
    void read_target(Commands&, UINT ref, UINT64 address, UINT pitch);
    UINT current_fill(UINT id) const;
    bool bound(UINT ref) const;
    UINT target_view(UINT ref) const;
    void begin_pass(Commands&, const Attachments&);
    void end_pass(Commands&);
    void copy(Commands&, UINT src, UINT dst, const Region*);
    void query(Commands&, bool end, UINT& ticket, NativeQueryResult result);
    void predicate(Commands&, UINT ticket, bool visible, bool end);
    void clear(Commands&, UINT mask, const float color[4], float depth, uint8_t stencil, uint8_t write_mask);

    void stencil_ref(Commands& commands, UINT ref) { commands.list->OMSetStencilRef(ref); }
    void* transient(Commands&, UINT bytes, D3D12_GPU_VIRTUAL_ADDRESS&);
    void* allocate_constant(Commands& commands, UINT bytes, D3D12_CONSTANT_BUFFER_VIEW_DESC& result);
    bool create_texture(void* object, UINT handle, const Surface&, UINT volume_depth = 0, bool cube = false);
    bool cube(UINT slot) const { return images.at(slot).cube; }
    bool volume(UINT slot) const { return images.at(slot).volume; }
    TextureIndex texture_index;
    bool owns_texture(UINT handle, Texture t) const { return resident(t) && images[t.slot].handle == handle; }
    void load_package_texture(void*, UINT handle, UINT64 address, bool initial, bool high);
    void drop_top(void*, UINT handle);
    void free_texture(Texture);
    bool resident(Texture) const;
    UINT descriptor(Texture) const;
    void write_texture(Texture, const uint8_t*, UINT stride, UINT bytes, UINT rows);
    bool texture_size(UINT handle, UINT* width, UINT* height) const;
    void build_texture(UINT handle, const uint8_t*, UINT first, UINT levels);
    void load_sampler(void* asset);
    void bind(Commands& commands, const std::array<UINT, 32>& slots, UINT dirty);
    // One descriptor table per changed set. Buffers must remain alive
    // through frame completion. Pixel cb0 starts at slot 16.
    void constants(Commands& commands, const std::array<D3D12_CONSTANT_BUFFER_VIEW_DESC, 32>& table, uint32_t used);
    void draw_patches(Commands&, ID3D12PipelineState*, const Mesh&, UINT count, UINT instances, UINT first, bool indexed);
    void draw(Commands& commands, ID3D12PipelineState* pipeline, const Mesh& mesh, UINT indices, UINT instances, UINT first, bool indexed, UINT primitive);
    // latency: marked with what happens to `frame` here.
    UINT64 present(bool vsync, Buffer* readback = nullptr, bool tear = true, const Latency* latency = nullptr, uint64_t frame = 0);
    ID3D12Device* d3d() const { return gpu.Get(); }
    void drain();
    void size(UINT& w, UINT& h) const { w = width; h = height; }
    void begin_recording();
    UINT pitch() const { return (width * 4 + 255) & ~255u; }
private:
    friend class Display;
    static constexpr UINT tables_per_frame = TablePool::capacity;
    static constexpr UINT max_targets = 256;
    struct Target {
        UINT ref = 0, width = 0, height = 0, code = 0, srv = 0;
        bool depth = false, display = false;
        UINT slices = 1;
        mutable UINT selected = 0, snapshot = 0;
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        ComPtr<ID3D12Resource> surface;
        ID3D12Resource* resource = nullptr;
    };
    const Target* target(UINT ref) const;
    static DXGI_FORMAT texture_format(Surface);
    std::array<std::atomic<UINT>, 96> latest{};
    std::atomic<UINT> next_fill{0};
    std::mutex snapshot_creation;
    struct Queries {
        ComPtr<ID3D12QueryHeap> heap;
        ComPtr<ID3D12Resource> predicate;
        Buffer readback;
        std::atomic<UINT> used{0};
        std::vector<NativeQueryResult> results = std::vector<NativeQueryResult>(query_count);
        std::mutex lock;
        UINT64 serial = 0;
    };
    struct Overlay {
        std::shared_ptr<const ng::Notice> picture;
        ComPtr<ID3D12Resource> image;
    };
    struct Frame {
        std::array<Overlay, 3> overlays;
        Queries queries;
        std::vector<TargetRead> reads;
        std::vector<Target> pool = std::vector<Target>(max_targets);
        std::array<std::atomic<UINT>, 4096> lookup{};
        std::atomic<UINT> used{0};
        ComPtr<ID3D12GraphicsCommandList> list, tail;
        TablePool tables;
        std::array<Commands, Batch::capacity> workers;
        ComPtr<ID3D12Resource> depth;
        D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12Resource> target, gamma_source;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        std::vector<Buffer> uploads, discarded;
        std::vector<UINT> retired;
        UINT64 done = 0;
    };
    struct Image {
        Surface surface{};
        UINT handle = 0, initialized = 0;
        bool volume = false, cube = false;
        uint64_t generation = 0;
        ComPtr<ID3D12Resource> resource;
    };
    std::vector<Image> images{1};
    std::vector<UINT> available;
    std::unordered_map<UINT, Texture> textures;
    void copy_levels(Image&, const uint8_t*, UINT first, UINT levels, UINT stride, UINT bytes, UINT rows);
    // Exact-size reuse only after the last reading frame has retired.
    std::unordered_multimap<UINT, Buffer> writable_pool;
    UINT64 pooled_bytes = 0;
    std::vector<SamplerState> sampler_states;
    std::array<Frame, count> frames;
    ComPtr<ID3D12Device> gpu;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain3> chain;
    HANDLE display_free = nullptr;  // the display took the last frame (the swapchain's waitable object)
    ComPtr<ID3D12DescriptorHeap> rtvs, dsvs, views, samplers;
    ComPtr<ID3D12RootSignature> root;
    Buffer quad_indices{};
    Batch batch;
    enum class Phase { Idle, Upload, Recording, Finished };
    Phase phase = Phase::Idle;
    std::array<ID3D12CommandList*, Batch::capacity + 2> ordered{};
    UINT list_count = 0;
    bool interrupt = false;
    ComPtr<ID3D12Fence> fence;
    UINT64 serial = 0;
    UINT current = 0, width = 0, height = 0, flags = 0;
    ComPtr<ID3D12PipelineState> gamma_pipeline;
    std::array<ComPtr<ID3D12PipelineState>, 256> masked_clear;
    std::mutex clear_creation;
    void clear_stencil(Commands&, uint8_t value, uint8_t mask);
    void prepare_gamma();
    UINT display_view() const;
    void copy_display(Frame&, ID3D12GraphicsCommandList*);
    void apply_gamma(Frame&);
    void draw_overlays(Frame&);
    void create_queries(Frame&);
    void read_queries(Frame&);
    void publish_queries(UINT index, UINT64 serial);
    void targets();
    void wait(UINT64 value);
    void transition(ID3D12GraphicsCommandList* cmd, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to);
};
}
