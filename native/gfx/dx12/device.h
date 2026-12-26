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
struct Device {
    static constexpr UINT count = 3;
    static constexpr DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Device(HWND window, UINT width, UINT height, bool warp);
    ~Device();
    Device(const Device&) = delete;
    void resize(UINT width, UINT height);
    Buffer buffer(UINT bytes, D3D12_HEAP_TYPE type, const void* initial = nullptr);
    Buffer geometry(const void* source, UINT bytes, bool index);
    void retire(Buffer buffer) { frames[current].uploads.push_back(std::move(buffer)); }
    ComPtr<ID3D12PipelineState> pipeline(D3D12_SHADER_BYTECODE vs, D3D12_SHADER_BYTECODE ps,
                                       std::span<const D3D12_INPUT_ELEMENT_DESC> inputs, const NativeFixedState& state);
    void begin(const float clear[4], float depth = 1.0f, uint8_t stencil = 0);
    void viewport(const uint32_t xywh[4], float near_z, float far_z);
    void stencil_ref(UINT ref) { list->OMSetStencilRef(ref); }
    void* allocate_constant(UINT bytes, D3D12_CONSTANT_BUFFER_VIEW_DESC& result);
    // During recording. The caller owns the returned texture until its last
    // frame completes. Publish only into an unused or retired descriptor slot.
    ComPtr<ID3D12Resource> upload_rgba(UINT slot, UINT w, UINT h, std::span<const uint32_t> pixels);
    void load_sampler(void* asset);
    void bind(const std::array<UINT, 32>& slots, UINT dirty);
    // One descriptor table per changed set. Buffers must remain alive
    // through frame completion. Pixel cb0 starts at slot 16.
    void constants(const std::array<D3D12_CONSTANT_BUFFER_VIEW_DESC, 32>& table, uint32_t used);
    void draw(ID3D12PipelineState* pipeline, const Mesh& mesh, UINT indices, UINT instances, UINT first, bool indexed);
    void present(bool vsync, Buffer* readback = nullptr);
    void drain();
    UINT pitch() const { return (width * 4 + 255) & ~255u; }
private:
    static constexpr UINT tables_per_frame = 4096;
    struct Page {
        Buffer upload;
        uint8_t* mapped;
    };
    struct Frame {
        std::vector<Page> pages;
        UINT page = 0, offset = 0;
        ComPtr<ID3D12Resource> depth;
        D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
        UINT tables = 0;
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12Resource> target;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        std::vector<Buffer> uploads;
        UINT64 done = 0;
    };
    std::vector<SamplerState> sampler_states;
    std::array<Frame, count> frames;
    ComPtr<ID3D12Device> gpu;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain3> chain;
    ComPtr<ID3D12DescriptorHeap> rtvs, dsvs, views, samplers;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    UINT64 serial = 0;
    UINT current = 0, width = 0, height = 0, flags = 0;
    void targets();
    void wait(UINT64 value);
    void transition(D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to);
};
}
