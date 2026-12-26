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
#include "batch.h"
#include "texture.h"
#include "primitives.h"
#include <unordered_map>

namespace d1::dx12 {
using Microsoft::WRL::ComPtr;
void check(HRESULT result);
struct Buffer {
    ComPtr<ID3D12Resource> resource;
    UINT bytes;
};
struct Mesh {
    std::array<D3D12_VERTEX_BUFFER_VIEW, 4> streams{};
    UINT stream_count = 0;
    D3D12_INDEX_BUFFER_VIEW indices{};
};
// Each direct list owns its allocator and upload pages until its frame's
// fence signals. The device never redirects a shared command-list pointer.
struct alignas(64) Commands {
    struct Page { Buffer upload; uint8_t* mapped; };
    std::vector<Page> pages;
    UINT page = 0, offset = 0, slot = 0;
    TablePool::Cursor tables;
    bool interrupt = false;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
};
struct Device {
    static constexpr UINT count = 3;
    static constexpr DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Device(HWND window, UINT width, UINT height, bool warp);
    ~Device();
    Device(const Device&) = delete;
    void resize(UINT width, UINT height);
    Buffer buffer(UINT bytes, D3D12_HEAP_TYPE type, const void* initial = nullptr);
    Buffer geometry(const void* source, UINT bytes, bool index);
    void retire(Buffer&& buffer);
    ComPtr<ID3D12PipelineState> pipeline(D3D12_SHADER_BYTECODE vs, D3D12_SHADER_BYTECODE ps,
                                       std::span<const D3D12_INPUT_ELEMENT_DESC> inputs, const NativeFixedState& state);
    void begin(const float clear[4], float depth = 1.0f, uint8_t stencil = 0);
    void start_lists(UINT capacity = Batch::capacity);
    uint64_t generation_id() const { return batch.generation_id(); }
    Commands& open_list();
    void close_list(Commands&, Record&);
    bool finish_frame(engine::gfx::GfxGlobals&);
    void clear(Commands&, UINT mask, const float color[4], float depth, uint8_t stencil, uint8_t write_mask);

    void stencil_ref(Commands& commands, UINT ref) { commands.list->OMSetStencilRef(ref); }
    void* transient(Commands&, UINT bytes, D3D12_GPU_VIRTUAL_ADDRESS&);
    void* allocate_constant(Commands& commands, UINT bytes, D3D12_CONSTANT_BUFFER_VIEW_DESC& result);
    bool create_texture(void* object, UINT handle, const Surface&);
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
    void draw(Commands& commands, ID3D12PipelineState* pipeline, const Mesh& mesh, UINT indices, UINT instances, UINT first, bool indexed, bool quads);
    UINT64 present(bool vsync, Buffer* readback = nullptr);
    void drain();
    void size(UINT& w, UINT& h) const { w = width; h = height; }
    void begin_recording();
    UINT pitch() const { return (width * 4 + 255) & ~255u; }
private:
    friend class Display;
    static constexpr UINT tables_per_frame = TablePool::capacity;
    struct Frame {
        ComPtr<ID3D12GraphicsCommandList> list, tail;
        TablePool tables;
        std::array<Commands, Batch::capacity> workers;
        ComPtr<ID3D12Resource> depth;
        D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12Resource> target;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        std::vector<Buffer> uploads;
        std::vector<UINT> retired;
        UINT64 done = 0;
    };
    struct Image {
        Surface surface{};
        UINT handle = 0, initialized = 0;
        uint64_t generation = 0;
        ComPtr<ID3D12Resource> resource;
    };
    std::vector<Image> images{1};
    std::vector<UINT> available;
    std::unordered_map<UINT, Texture> textures;
    void copy_levels(Image&, const uint8_t*, UINT first, UINT levels, UINT stride, UINT bytes, UINT rows);
    std::vector<SamplerState> sampler_states;
    std::array<Frame, count> frames;
    ComPtr<ID3D12Device> gpu;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain3> chain;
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
    void targets();
    void wait(UINT64 value);
    void transition(ID3D12GraphicsCommandList* cmd, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to);
};
}
