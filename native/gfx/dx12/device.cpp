#include "device.h"
#include "draw_state.h"
#include "native_input.h"
#include "../recompile.h"
#include <cstdio>
#include <bit>
#include <stdexcept>

namespace d1::dx12 {
void check(HRESULT hr) {
    if (SUCCEEDED(hr)) return;
    char text[64];
    std::snprintf(text, sizeof text, "DX12 failure 0x%08lx", (unsigned long)hr);
    throw std::runtime_error(text);
}

Device::Device(HWND hwnd, UINT w, UINT h, bool warp) : width(w), height(h) {
    ComPtr<IDXGIFactory5> factory;
    check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter1> adapter;
    if (warp) check(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
    else if (ComPtr<IDXGIFactory6> fast; SUCCEEDED(factory.As(&fast)))  // the fastest graphics card, not the first one
        fast->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
    check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&gpu)));
    D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
    check(gpu->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof model));
    if (model.HighestShaderModel < D3D_SHADER_MODEL_6_0) throw std::runtime_error("DXIL needs SM 6.0");
    D3D12_COMMAND_QUEUE_DESC q{};
    check(gpu->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
    check(gpu->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    BOOL tearing = FALSE;
    if (SUCCEEDED(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof tearing)) && tearing)
        flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    flags |= DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = w;
    desc.Height = h;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = count;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = flags;
    ComPtr<IDXGISwapChain1> created;
    check(factory->CreateSwapChainForHwnd(queue.Get(), hwnd, &desc, nullptr, nullptr, &created));
    check(created.As(&chain));
    check(chain->SetMaximumFrameLatency(1));
    display_free = chain->GetFrameLatencyWaitableObject();
    check(factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER));
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, count * (1 + max_targets)};
    check(gpu->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtvs)));
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    check(gpu->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&dsvs)));
    for (auto& frame : frames) {
        create_queries(frame);
        check(gpu->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frame.allocator)));
        for (auto* cmd : {frame.list.GetAddressOf(), frame.tail.GetAddressOf()}) {
            check(gpu->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frame.allocator.Get(), nullptr,
                                         IID_PPV_ARGS(cmd)));
            check((*cmd)->Close());
        }
    }
    targets();
    std::vector<uint16_t> indices(quad_capacity * 6);
    make_quad_indices(indices);
    quad_indices = buffer(UINT(indices.size() * sizeof(uint16_t)), D3D12_HEAP_TYPE_UPLOAD, indices.data());

    D3D12_DESCRIPTOR_HEAP_DESC resources{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                                         gcn::kMaxBindlessViews + 32 * count * tables_per_frame,
                                         D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    check(gpu->CreateDescriptorHeap(&resources, IID_PPV_ARGS(&views)));
    resources.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    resources.NumDescriptors = gcn::kMaxBindlessSamplers;
    check(gpu->CreateDescriptorHeap(&resources, IID_PPV_ARGS(&samplers)));
    D3D12_ROOT_PARAMETER params[5]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 1, gcn::kSlotWordsBytes / 4};
    D3D12_DESCRIPTOR_RANGE views[gcn::kBindlessImageBindings]{};
    for (UINT i = 0; i < gcn::kBindlessImageBindings; ++i)
        views[i] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, gcn::kMaxBindlessViews, 0, i, 0};
    D3D12_DESCRIPTOR_RANGE samplers{D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, gcn::kMaxBindlessSamplers, 0, 0, 0};
    D3D12_DESCRIPTOR_RANGE constants{D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 32, 0, 0, 0};
    params[1].DescriptorTable = {gcn::kBindlessImageBindings, views};
    params[2].DescriptorTable = {1, &samplers};
    params[3].DescriptorTable = {1, &constants};
    D3D12_DESCRIPTOR_RANGE local{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, gcn::kBindlessImageBindings, 0};
    params[4].DescriptorTable = {1, &local};
    params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC signature{5, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> bytes, error;
    HRESULT result = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &error);
    if (FAILED(result) && error) throw std::runtime_error(static_cast<const char*>(error->GetBufferPointer()));
    check(result);
    check(gpu->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(), IID_PPV_ARGS(&root)));
    prepare_gamma();
}

void Device::targets() {
    D3D12_RESOURCE_DESC depth{};
    depth.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depth.Width = width;
    depth.Height = height;
    depth.MipLevels = depth.DepthOrArraySize = depth.SampleDesc.Count = 1;
    depth.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    depth.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
    D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_CLEAR_VALUE clear{};
    clear.Format = depth.Format;
    clear.DepthStencil.Depth = 1.0f;
    auto dsv = dsvs->GetCPUDescriptorHandleForHeapStart();
    auto rtv = rtvs->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < count; ++i) {
        auto& f = frames[i];
        check(chain->GetBuffer(i, IID_PPV_ARGS(&f.target)));
        gpu->CreateRenderTargetView(f.target.Get(), nullptr, rtv);
        check(gpu->CreateCommittedResource(&local, D3D12_HEAP_FLAG_NONE, &depth, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                                           &clear, IID_PPV_ARGS(&f.depth)));
        gpu->CreateDepthStencilView(f.depth.Get(), nullptr, dsv);
        f.dsv = dsv;
        dsv.ptr += gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        f.rtv = rtv;
        rtv.ptr += gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }
}
void Device::resize(UINT w, UINT h) {
    if (!w || !h || (w == width && h == height)) return;
    if (phase != Phase::Idle) throw std::logic_error("resize during DX12 recording");
    drain();
    for (auto& f : frames) f.target.Reset(), f.depth.Reset(), f.gamma_source.Reset();
    check(chain->ResizeBuffers(count, w, h, format, flags));
    width = w;
    height = h;
    targets();
}
void Device::wait(UINT64 value) {
    if (fence->GetCompletedValue() < value) check(fence->SetEventOnCompletion(value, nullptr));
    if (fence->GetCompletedValue() == UINT64_MAX) check(gpu->GetDeviceRemovedReason());
}
void Device::drain() {
    check(queue->Signal(fence.Get(), ++serial));
    wait(serial);
}
Device::~Device() {
    try { drain(); } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); }
    if (display_free) CloseHandle(display_free);
}
Buffer Device::buffer(UINT bytes, D3D12_HEAP_TYPE type, const void* initial) {
    if ((type != D3D12_HEAP_TYPE_UPLOAD && type != D3D12_HEAP_TYPE_READBACK) ||
        (initial && type != D3D12_HEAP_TYPE_UPLOAD)) throw std::invalid_argument("invalid staging buffer");
    D3D12_HEAP_PROPERTIES props{type};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Buffer result{{}, bytes};
    auto state = initial || type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST;
    check(gpu->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&result.resource)));
    if (initial) {
        D3D12_RANGE none{};
        void* dest;
        check(result.resource->Map(0, &none, &dest));
        std::memcpy(dest, initial, bytes);
        result.resource->Unmap(0, nullptr);
    }
    return result;
}

Buffer Device::writable(UINT bytes) {
    if (phase != Phase::Upload && phase != Phase::Recording)
        throw std::logic_error("DX12 dynamic vertex allocation outside frame");
    if (auto it = writable_pool.find(bytes); it != writable_pool.end()) {
        auto next = std::move(it->second);
        writable_pool.erase(it);
        pooled_bytes -= bytes;
        return next;
    }
    auto next = buffer(bytes, D3D12_HEAP_TYPE_UPLOAD);
    D3D12_RANGE none{};
    check(next.resource->Map(0, &none, &next.mapped));
    return next;
}

void Device::retire(Buffer&& buffer) {
    ensure_upload();
    if (buffer.mapped) {
        frames[current].discarded.push_back(std::move(buffer));
        return;
    }
    frames[current].uploads.push_back(std::move(buffer));
}
Buffer Device::geometry(const void* source, UINT bytes, bool index) {
    ensure_upload();
    if (phase == Phase::Finished) throw std::logic_error("DX12 geometry after submission");
    if (!source || !bytes) throw std::invalid_argument("empty geometry");
    auto& upload = frames[current].uploads.emplace_back(buffer(bytes, D3D12_HEAP_TYPE_UPLOAD, source));
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    auto desc = upload.resource->GetDesc();
    Buffer result{{}, bytes};
    check(gpu->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                       nullptr, IID_PPV_ARGS(&result.resource)));
    // Fans and indexed quads require source indices for expansion. The
    // snapshot moves with the GPU buffer into frame-fenced retirement.
    if (index) {
        const auto* data = static_cast<const uint8_t*>(source);
        result.index_data.assign(data, data + bytes);
    }
    auto& list = frames[current].list;
    list->CopyBufferRegion(result.resource.Get(), 0, upload.resource.Get(), 0, bytes);
    D3D12_RESOURCE_BARRIER ready{};
    ready.Transition = {result.resource.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST,
                        index ? D3D12_RESOURCE_STATE_INDEX_BUFFER : D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER};
    list->ResourceBarrier(1, &ready);
    return result;
}

namespace {
// Subobjects in a pipeline state stream must start at pointer alignment.
template<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Kind, class T>
struct alignas(void*) Part {
    D3D12_PIPELINE_STATE_SUBOBJECT_TYPE kind = Kind;
    T data;
};
struct BoundsStream {
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE, ID3D12RootSignature*> root;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS, D3D12_SHADER_BYTECODE> vs;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS, D3D12_SHADER_BYTECODE> ps;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS, D3D12_SHADER_BYTECODE> hs;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS, D3D12_SHADER_BYTECODE> ds;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS, D3D12_SHADER_BYTECODE> gs;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT, D3D12_INPUT_LAYOUT_DESC> inputs;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER, D3D12_RASTERIZER_DESC> raster;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND, D3D12_BLEND_DESC> blend;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE, D3D12_INDEX_BUFFER_STRIP_CUT_VALUE> cut;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY, D3D12_PRIMITIVE_TOPOLOGY_TYPE> topology;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS, D3D12_RT_FORMAT_ARRAY> colors;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT, DXGI_FORMAT> depth;
    Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1, D3D12_DEPTH_STENCIL_DESC1> tests;
};
}
ComPtr<ID3D12PipelineState> Device::pipeline(D3D12_SHADER_BYTECODE vs, D3D12_SHADER_BYTECODE ps,
        std::span<const D3D12_INPUT_ELEMENT_DESC> inputs, const NativeFixedState& state, Formats formats,
        D3D12_SHADER_BYTECODE gs, Bias bias, Assembly mode, PatchStages stages) {
    const bool patches = mode == Assembly::TrianglePatches;
    for (const auto& stage : {stages.hull, stages.domain})
        if (bool(stage.pShaderBytecode) != patches || bool(stage.BytecodeLength) != patches)
            throw std::invalid_argument("patch topology requires both hull and domain stages");
    using F = NativeFixedState;
    if (((state.flags & F::DepthBounds) && !formats.depth) ||
        (state.flags & F::CullBack && state.flags & F::CullFront))
        throw std::invalid_argument("unsupported DX12 raster/depth state");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root.Get();
    d.VS = vs;
    d.HS = stages.hull;
    d.DS = stages.domain;
    d.GS = gs;
    d.PS = ps;
    d.InputLayout = {inputs.data(), UINT(inputs.size())};
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = state.flags & F::CullFront ? D3D12_CULL_MODE_FRONT :
                                 state.flags & F::CullBack ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = TRUE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.RasterizerState.DepthBias = bias.units;
    d.RasterizerState.SlopeScaledDepthBias = std::bit_cast<float>(bias.slope_bits);
    if (!formats.depth && (state.flags & (F::DepthTest | F::DepthWrite | F::StencilTest)))
        throw std::invalid_argument("depth state requires a DX12 attachment");
    d.DSVFormat = formats.depth ? DXGI_FORMAT_D32_FLOAT_S8X24_UINT : DXGI_FORMAT_UNKNOWN;
    auto& ds = d.DepthStencilState;
    ds.DepthEnable = (state.flags & F::DepthTest) != 0;
    ds.DepthWriteMask = state.flags & F::DepthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    ds.DepthFunc = compare_op(state.depth_compare);
    ds.StencilEnable = (state.flags & F::StencilTest) != 0;
    ds.StencilReadMask = state.stencil_compare_mask;
    ds.StencilWriteMask = state.stencil_write_mask;
    ds.FrontFace = stencil_face(state.front);
    ds.BackFace = stencil_face(state.back);
    auto& b = d.BlendState.RenderTarget[0];
    b.RenderTargetWriteMask = state.write_mask & 15;
    if (state.flags & F::Blend) {
        b.BlendEnable = TRUE;
        b.SrcBlend = blend_factor(state.color_src);
        b.DestBlend = blend_factor(state.color_dst);
        b.SrcBlendAlpha = blend_factor(state.alpha_src);
        b.DestBlendAlpha = blend_factor(state.alpha_dst);
        b.BlendOp = blend_op(state.color_op);
        b.BlendOpAlpha = blend_op(state.alpha_op);
    }
    d.SampleMask = UINT_MAX;
    d.SampleDesc.Count = 1;
    d.PrimitiveTopologyType = patches ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH :
        mode == Assembly::Points ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT :
        mode == Assembly::Lines || mode == Assembly::Lines16 || mode == Assembly::Lines32 ?
        D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    if (mode == Assembly::Lines16 || mode == Assembly::Triangles16)
        d.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF;
    if (mode == Assembly::Lines32 || mode == Assembly::Triangles32)
        d.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFFFFFF;
    d.NumRenderTargets = formats.count();
    d.BlendState.IndependentBlendEnable = d.NumRenderTargets > 1;
    for (UINT i = 0; i < d.NumRenderTargets; ++i) {
        d.RTVFormats[i] = texture_format({formats.colors[i], 1, 1, 1});
        if (i) d.BlendState.RenderTarget[i] = b;
        d.BlendState.RenderTarget[i].RenderTargetWriteMask = (state.write_mask >> (4 * i)) & 15;
    }
    ComPtr<ID3D12PipelineState> pso;
    if (state.flags & F::DepthBounds) {
        D3D12_FEATURE_DATA_D3D12_OPTIONS2 options{};
        check(gpu->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS2, &options, sizeof options));
        if (!options.DepthBoundsTestSupported) throw std::runtime_error("DX12 adapter lacks depth bounds testing");
        BoundsStream stream{};
        stream.root.data = d.pRootSignature;
        stream.vs.data = d.VS;
        stream.hs.data = d.HS;
        stream.ds.data = d.DS;
        stream.ps.data = d.PS;
        stream.gs.data = d.GS;
        stream.inputs.data = d.InputLayout;
        stream.raster.data = d.RasterizerState;
        stream.blend.data = d.BlendState;
        stream.cut.data = d.IBStripCutValue;
        stream.topology.data = d.PrimitiveTopologyType;
        stream.colors.data.NumRenderTargets = d.NumRenderTargets;
        std::copy_n(d.RTVFormats, d.NumRenderTargets, stream.colors.data.RTFormats);
        stream.depth.data = d.DSVFormat;
        stream.tests.data = {ds.DepthEnable, ds.DepthWriteMask, ds.DepthFunc, ds.StencilEnable,
                             ds.StencilReadMask, ds.StencilWriteMask, ds.FrontFace, ds.BackFace, TRUE};
        D3D12_PIPELINE_STATE_STREAM_DESC description{sizeof stream, &stream};
        ComPtr<ID3D12Device2> extended;
        check(gpu.As(&extended));
        check(extended->CreatePipelineState(&description, IID_PPV_ARGS(&pso)));
    } else check(gpu->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)));
    return pso;
}
void Device::transition(ID3D12GraphicsCommandList* cmd, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Transition = {frames[current].target.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    cmd->ResourceBarrier(1, &barrier);
}
void* Device::allocate_constant(Commands& commands, UINT bytes, D3D12_CONSTANT_BUFFER_VIEW_DESC& result) {
    if (!bytes || bytes > gcn::kConstBufferBytes) throw std::invalid_argument("bad constant size");
    const UINT size = (bytes + 255u) & ~255u;
    D3D12_GPU_VIRTUAL_ADDRESS address;
    auto* dest = static_cast<uint8_t*>(transient(commands, size, address));
    commands.camera.track(dest, bytes);
    result = {address, size};
    std::memset(dest + bytes, 0, size - bytes);
    return dest;
}
// Reuse mapped upload storage for inline geometry and constant allocations.
// A large upload gets a larger page and is retained across frame fences.
void* Device::transient(Commands& f, UINT bytes, D3D12_GPU_VIRTUAL_ADDRESS& address) {
    if (!bytes || bytes > UINT_MAX - 255u) throw std::invalid_argument("bad transient size");
    const UINT size = (bytes + 255u) & ~255u;
    while (f.page < f.pages.size() && size > f.pages[f.page].upload.bytes - f.offset)
        ++f.page, f.offset = 0;
    const UINT capacity = std::max(256u * 1024, size);
    if (f.page == f.pages.size()) {
        Commands::Page p{buffer(capacity, D3D12_HEAP_TYPE_UPLOAD), nullptr};
        D3D12_RANGE none{};
        void* mapped;
        check(p.upload.resource->Map(0, &none, &mapped));
        p.mapped = static_cast<uint8_t*>(mapped);
        f.pages.push_back(std::move(p));
    }
    const auto& p = f.pages[f.page];
    address = p.upload.resource->GetGPUVirtualAddress() + f.offset;
    auto* dest = p.mapped + f.offset;
    f.offset += size;
    return dest;
}
void Device::begin(const float clear[4], float depth, uint8_t stencil) {
    if (phase != Phase::Idle) throw std::logic_error("DX12 frame already open");
    current = chain->GetCurrentBackBufferIndex();
    auto& f = frames[current];
    wait(f.done);
    publish_queries(current, f.done);
    f.queries.used.store(0, std::memory_order_relaxed);
    scenes.reset();
    f.uploads.clear();
    for (auto& b : f.discarded) {
        if (pooled_bytes + b.bytes > 64ull * 1024 * 1024) continue;
        pooled_bytes += b.bytes;
        writable_pool.emplace(b.bytes, std::move(b));
    }
    f.discarded.clear();
    f.used.store(0, std::memory_order_relaxed);
    for (auto& entry : f.lookup) entry.store(0, std::memory_order_relaxed);
    for (auto& ref : latest) ref.store(0, std::memory_order_relaxed);
    for (auto slot : f.retired) {
        images[slot] = {};
        available.push_back(slot);
    }
    f.retired.clear();
    f.tables.next.store(0, std::memory_order_relaxed);
    check(f.allocator->Reset());
    auto& list = f.list;
    check(list->Reset(f.allocator.Get(), nullptr));
    transition(list.Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    list->ClearDepthStencilView(f.dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, depth, stencil, 0, nullptr);
    list->ClearRenderTargetView(f.rtv, clear, 0, nullptr);
    phase = Phase::Upload;
}

void Device::ensure_upload() {
    if (phase == Phase::Idle) {
        constexpr float black[4] = {0, 0, 0, 1};
        begin(black);
    }
}
void Device::begin_recording() {
    ensure_upload();
    start_lists();
}

// Publish immutable targets and geometry before dispatching the engine jobs.
void Device::start_lists(UINT n) {
    if (phase != Phase::Upload || n > Batch::capacity) throw std::logic_error("invalid DX12 list count or phase");
    // Asset writers append to the upload list while workers record on
    // their own allocators. Seal uploads under the publication lock at submit.
    batch.start(n);
    phase = Phase::Recording;
}

Commands& Device::open_list() {
    auto& f = frames[current];
    const auto slot = batch.claim();
    auto& c = f.workers[slot];
    if (!c.list) {
        c.slot = slot;
        check(gpu->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&c.allocator)));
        check(gpu->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, c.allocator.Get(), nullptr, IID_PPV_ARGS(&c.list)));
        check(c.list->Close());
    }
    c.tables = {};
    c.interrupt = false;
    c.camera.reset();
    c.writes.clear();
    c.reads.clear();
    c.page = c.offset = 0;
    check(c.allocator->Reset());
    check(c.list->Reset(c.allocator.Get(), nullptr));
    c.list->SetGraphicsRootSignature(root.Get());
    D3D12_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
    D3D12_RECT scissor{0, 0, LONG(width), LONG(height)};
    c.viewport = viewport;
    c.list->RSSetViewports(1, &viewport);
    c.list->RSSetScissorRects(1, &scissor);
    c.in_pass = false;
    ID3D12DescriptorHeap* heaps[] = {views.Get(), samplers.Get()};
    c.list->SetDescriptorHeaps(2, heaps);
    c.list->SetGraphicsRootDescriptorTable(1, views->GetGPUDescriptorHandleForHeapStart());
    c.list->SetGraphicsRootDescriptorTable(2, samplers->GetGPUDescriptorHandleForHeapStart());
    return c;
}

void Device::close_list(Commands& c, Record& record) {
    if (c.query || c.predicating) throw std::logic_error("unclosed DX12 query or predicate");
    end_pass(c);
    check(c.list->Close());
    batch.close(c.slot, record);
}

// The upload/clear list always runs first. Only the engine order determines
// which worker list runs next. The final list owns readback and presentation.
bool Device::finish_frame(engine::gfx::GfxGlobals& ring) {
    if (phase != Phase::Recording) throw std::logic_error("no DX12 lists to submit");
    Batch::Slots slots;
    unsigned n;
    if (!batch.take_frame(ring, slots, n)) return false;
    auto& f = frames[current];
    check(f.list->Close());
    list_count = 0;
    ordered[list_count++] = f.list.Get();
    interrupt = false;
    for (UINT i = 0; i < n; ++i) {
        auto& c = f.workers[slots[i]];
        interrupt |= c.interrupt;
        // Publish overlapping destinations in engine submission order.
        for (auto& r : c.reads) f.reads.push_back(std::move(r));
        c.reads.clear();
        ordered[list_count++] = c.list.Get();
    }
    check(f.tail->Reset(f.allocator.Get(), nullptr));
    phase = Phase::Finished;
    return true;
}

void Device::clear(Commands& c, UINT mask, const float color[4], float depth, uint8_t stencil, uint8_t write_mask) {
    for (UINT i = 0; i < c.formats.count(); ++i)
        if (mask & (4u << i)) c.list->ClearRenderTargetView(c.rt[i], color, 0, nullptr);
    if (!c.formats.depth) return;
    UINT flags = mask & 0x40 ? D3D12_CLEAR_FLAG_DEPTH : 0;
    if ((mask & 0x80) && write_mask == 255) flags |= D3D12_CLEAR_FLAG_STENCIL;
    else if ((mask & 0x80) && write_mask) clear_stencil(c, stencil, write_mask);
    if (flags) c.list->ClearDepthStencilView(c.ds, D3D12_CLEAR_FLAGS(flags), depth, stencil, 0, nullptr);
}
DXGI_FORMAT Device::texture_format(Surface s) {
    const bool srgb = s.type() == 9, sn = s.type() == 1, fp = s.type() == 7;
    switch (s.code()) {
    case 1: return sn ? DXGI_FORMAT_R8_SNORM : DXGI_FORMAT_R8_UNORM;
    case 2: return fp ? DXGI_FORMAT_R16_FLOAT : sn ? DXGI_FORMAT_R16_SNORM : DXGI_FORMAT_R16_UNORM;
    case 3: return sn ? DXGI_FORMAT_R8G8_SNORM : DXGI_FORMAT_R8G8_UNORM;
    case 4: return DXGI_FORMAT_R32_FLOAT;
    case 5: return fp ? DXGI_FORMAT_R16G16_FLOAT : sn ? DXGI_FORMAT_R16G16_SNORM : DXGI_FORMAT_R16G16_UNORM;
    case 9: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case 11: return DXGI_FORMAT_R32G32_FLOAT;
    case 10: return srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : sn ? DXGI_FORMAT_R8G8B8A8_SNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    case 12: return fp ? DXGI_FORMAT_R16G16B16A16_FLOAT : sn ? DXGI_FORMAT_R16G16B16A16_SNORM : DXGI_FORMAT_R16G16B16A16_UNORM;
    case 14: return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case 35: return srgb ? DXGI_FORMAT_BC1_UNORM_SRGB : DXGI_FORMAT_BC1_UNORM;
    case 36: return srgb ? DXGI_FORMAT_BC2_UNORM_SRGB : DXGI_FORMAT_BC2_UNORM;
    case 37: return srgb ? DXGI_FORMAT_BC3_UNORM_SRGB : DXGI_FORMAT_BC3_UNORM;
    case 38: return sn ? DXGI_FORMAT_BC4_SNORM : DXGI_FORMAT_BC4_UNORM;
    case 39: return sn ? DXGI_FORMAT_BC5_SNORM : DXGI_FORMAT_BC5_UNORM;
    case 40: return sn ? DXGI_FORMAT_BC6H_SF16 : DXGI_FORMAT_BC6H_UF16;
    case 41: return srgb ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC7_UNORM;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

bool Device::create_texture(void* object, UINT handle, const Surface& s, UINT volume_depth, bool cube) {
    ensure_upload();
    if (phase == Phase::Finished) throw std::logic_error("DX12 texture after submission");
    if (!object || !s.bytes() || handle == UINT_MAX) return false;
    if (available.empty() && images.size() >= gcn::kMaxBindlessViews - count * (2 * max_targets + 4)) return false;
    D3D12_RESOURCE_DESC d{};
    if (cube && (volume_depth || s.width != s.height)) return false;
    if (volume_depth > 2048 || (volume_depth && (s.blocks() || s.width > 2048 || s.height > 2048))) return false;
    d.Dimension = volume_depth ? D3D12_RESOURCE_DIMENSION_TEXTURE3D : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = s.width;
    d.Height = s.height;
    d.MipLevels = UINT16(s.mips);
    d.Format = texture_format(s);
    d.SampleDesc.Count = 1;
    d.DepthOrArraySize = cube ? 6 : UINT16(std::max(1u, volume_depth));
    D3D12_HEAP_PROPERTIES props{D3D12_HEAP_TYPE_DEFAULT};
    Image image{};
    image.cube = cube;
    image.volume = volume_depth != 0;
    image.surface = s;
    image.handle = handle;
    check(gpu->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &d,
        D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&image.resource)));
    static std::atomic<uint64_t> generation{1};
    image.generation = generation.fetch_add(1, std::memory_order_relaxed);
    UINT slot = UINT(images.size());
    if (!available.empty()) {
        slot = available.back();
        available.pop_back();
    } else images.emplace_back();
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = d.Format;
    srv.ViewDimension = cube ? D3D12_SRV_DIMENSION_TEXTURECUBE : volume_depth ? D3D12_SRV_DIMENSION_TEXTURE3D : D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = s.mapping();
    if (cube) srv.TextureCube.MipLevels = s.mips;
    else if (volume_depth) srv.Texture3D.MipLevels = s.mips;
    else srv.Texture2D.MipLevels = s.mips;
    auto cpu = views->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += slot * gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    gpu->CreateShaderResourceView(image.resource.Get(), &srv, cpu);
    if (auto it = textures.find(handle); it != textures.end()) free_texture(it->second);
    const Texture t{Texture::tag, slot, image.generation};
    images[slot] = std::move(image);
    textures.emplace(handle, t);
    std::memcpy(object, &t, sizeof t);
    return true;
}
bool Device::resident(Texture t) const {
    return t.mark == Texture::tag && t.slot && t.slot < images.size() && t.generation &&
           images[t.slot].generation == t.generation;
}
UINT Device::descriptor(Texture t) const {
    if (!resident(t)) throw std::logic_error("stale DX12 texture");
    const auto& image = images[t.slot];
    if (image.initialized != (1u << image.surface.mips) - 1)
        throw std::logic_error("incomplete DX12 mip chain");
    return t.slot;
}
void Device::release_pool(UINT pool) {
    for (auto it = textures.begin(); it != textures.end();) {
        auto [handle, t] = *it++;
        if (in_pool(handle, pool)) free_texture(t);
    }
}
void Device::free_texture(Texture t) {
    if (!resident(t)) return;
    ensure_upload();
    frames[current].retired.push_back(t.slot);
    textures.erase(images[t.slot].handle);
    images[t.slot].generation = 0;
}
bool Device::texture_size(UINT handle, UINT* width, UINT* height) const {
    const auto it = textures.find(handle);
    if (it == textures.end() || !width || !height) return false;
    const auto& s = images[it->second.slot].surface;
    *width = s.width;
    *height = s.height;
    return true;
}
void Device::write_texture(Texture t, const uint8_t* src, UINT stride, UINT bytes, UINT rows) {
    if (!resident(t)) throw std::invalid_argument("missing DX12 texture");
    auto& image = images[t.slot];
    image.surface.check_rows(stride, bytes, rows);
    copy_levels(image, src, 0, 1, stride, bytes, rows);
}
void Device::build_texture(UINT handle, const uint8_t* src, UINT first, UINT levels) {
    auto& image = images[textures.at(handle).slot];
    if (!image.surface.blocks()) throw std::invalid_argument("DX12 texture builder requires blocks");
    copy_levels(image, src, first, levels, 0, 0, 0);
}

// One staging allocation per update, with the adapter's aligned row pitches
// and subresource offsets. All updates and draws use the same direct queue.
void Device::copy_levels(Image& image, const uint8_t* src, UINT first, UINT levels,
                         UINT stride, UINT bytes, UINT rows) {
    ensure_upload();
    if (phase == Phase::Finished) throw std::logic_error("DX12 write after submission");
    const auto& s = image.surface;
    if (!src || !levels || first >= s.mips || levels > s.mips - first)
        throw std::invalid_argument("invalid DX12 mip range");
    // D3D12 subresources are face-major. The detiler returns mip-major faces.
    if (image.cube && (first || levels != s.mips || bytes))
        throw std::invalid_argument("incomplete cube upload");
    const UINT faces = image.cube ? 6 : 1;
    const UINT count = faces * levels;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT places[15 * 6]{};
    UINT64 total = 0;
    auto d = image.resource->GetDesc();
    gpu->GetCopyableFootprints(&d, first, count, 0, places, nullptr, nullptr, &total);
    if (!total || total > UINT_MAX) throw std::overflow_error("DX12 texture upload too large");
    auto& f = frames[current];
    auto& staging = f.uploads.emplace_back(buffer(UINT(total), D3D12_HEAP_TYPE_UPLOAD));
    D3D12_RANGE none{};
    void* data;
    check(staging.resource->Map(0, &none, &data));
    for (UINT i = 0; i < levels; ++i) {
        for (UINT face = 0; face < faces; ++face) {
            const auto& place = places[face * levels + i];
            auto* out = static_cast<uint8_t*>(data) + place.Offset;
            const UINT pitch = place.Footprint.RowPitch;
            const UINT n = bytes ? bytes : s.pitch(first + i);
            const UINT h = rows ? rows : s.rows(first + i) * place.Footprint.Depth;
            for (UINT y = 0; y < h; ++y)
                std::memcpy(out + size_t(y) * pitch, src + size_t(y) * (bytes ? stride : n), n);
            if (!bytes) src += size_t(n) * h;
        }
    }
    staging.resource->Unmap(0, nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {image.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
    f.list->ResourceBarrier(1, &b);
    for (UINT i = 0; i < count; ++i) {
        const UINT mip = first + i % levels;
        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
        from.pResource = staging.resource.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = places[i];
        to.pResource = image.resource.Get();
        to.SubresourceIndex = first + i;
        D3D12_BOX box{0, 0, 0, bytes ? bytes / s.unit() : std::max(1u, s.width >> mip),
                      rows ? rows : std::max(1u, s.height >> mip), 1};
        f.list->CopyTextureRegion(&to, 0, 0, 0, &from, bytes ? &box : nullptr);
        image.initialized |= 1u << mip;
    }
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    f.list->ResourceBarrier(1, &b);
}

void Device::load_sampler(void* asset) {
    if (!asset) throw std::invalid_argument("null DX12 sampler");
    Sampler handle;
    std::memcpy(&handle, asset, sizeof handle);
    if (handle.mark == Sampler::tag) return;
    const auto state = SamplerState::asset(asset);
    const auto it = std::find(sampler_states.begin(), sampler_states.end(), state);
    const UINT index = UINT(it - sampler_states.begin());
    if (it == sampler_states.end()) {
        if (index >= gcn::kMaxBindlessSamplers) throw std::overflow_error("DX12 sampler heap exhausted");
        constexpr D3D12_TEXTURE_ADDRESS_MODE modes[] = {
            D3D12_TEXTURE_ADDRESS_MODE_WRAP, D3D12_TEXTURE_ADDRESS_MODE_MIRROR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE, D3D12_TEXTURE_ADDRESS_MODE_BORDER
        };
        D3D12_SAMPLER_DESC d{};
        d.AddressU = modes[state.address[0]];
        d.AddressV = modes[state.address[1]];
        d.AddressW = modes[state.address[2]];
        d.MaxAnisotropy = state.anisotropy;
        d.Filter = state.anisotropy > 1 ? D3D12_FILTER_ANISOTROPIC :
            D3D12_FILTER((state.min_linear << 4) | (state.mag_linear << 2) | state.mip_linear);
        d.MinLOD = state.low / 256.0f;
        d.MaxLOD = state.high / 256.0f;
        d.MipLODBias = state.bias / 256.0f;
        d.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        if (state.border == 2) std::fill_n(d.BorderColor, 4, 1.0f);
        if (state.border == 1) d.BorderColor[3] = 1.0f;
        auto dest = samplers->GetCPUDescriptorHandleForHeapStart();
        dest.ptr += index * gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
        gpu->CreateSampler(&d, dest);
        sampler_states.push_back(state);
    }
    handle = {index, {}, Sampler::tag};
    std::memcpy(asset, &handle, sizeof handle);
}
void Device::bind(Commands& commands, const std::array<UINT, 32>& slots, UINT dirty) {
    // One root update covering only the changed slots.
    if (!dirty) return;
    const UINT first = std::countr_zero(dirty);
    const UINT end = 32 - std::countl_zero(dirty);
    commands.list->SetGraphicsRoot32BitConstants(0, end - first, slots.data() + first, first);
}
void Device::constants(Commands& commands, const std::array<D3D12_CONSTANT_BUFFER_VIEW_DESC, 32>& table, uint32_t used) {
    auto& frame = frames[current];
    const UINT first = gcn::kMaxBindlessViews + 32 * (current * tables_per_frame + commands.tables.acquire(frame.tables));
    const UINT step = gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto cpu = views->GetCPUDescriptorHandleForHeapStart();
    auto address = views->GetGPUDescriptorHandleForHeapStart();
    address.ptr += first * step;
    for (; used; used &= used - 1) {
        const UINT slot = std::countr_zero(used);
        const auto& cb = table[slot];
        if (!cb.BufferLocation || !cb.SizeInBytes || cb.SizeInBytes > gcn::kConstBufferBytes ||
            ((cb.BufferLocation | cb.SizeInBytes) & (D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT - 1)))
            throw std::invalid_argument("invalid constant buffer binding");
        gpu->CreateConstantBufferView(&cb, {cpu.ptr + (first + slot) * step});
    }
    commands.list->SetGraphicsRootDescriptorTable(3, address);
}
// The patch contract is explicit. Ordinary triangle lists must retain
// their original assembly even when a patch uses the same vertex streams.
void Device::draw_patches(Commands& commands, ID3D12PipelineState* pso, const Mesh& mesh,
                          UINT n, UINT instances, UINT first, bool indexed) {
    if (indexed && mesh.indices.Format != DXGI_FORMAT_R16_UINT && mesh.indices.Format != DXGI_FORMAT_R32_UINT)
        throw std::invalid_argument("invalid patch index format");
    check_triangle_patch(n, indexed, first, mesh.indices.SizeInBytes / (mesh.indices.Format == DXGI_FORMAT_R32_UINT ? 4 : 2));
    if (!n || !instances) return;
    if (!pso || !commands.in_pass || mesh.stream_count > mesh.streams.size())
        throw std::invalid_argument("invalid patch draw state");
    auto* list = commands.list.Get();
    list->SetPipelineState(pso);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
    list->IASetVertexBuffers(0, mesh.stream_count, mesh.streams.data());
    if (indexed) {
        list->IASetIndexBuffer(&mesh.indices);
        list->DrawIndexedInstanced(n, instances, first, 0, 0);
    } else list->DrawInstanced(n, instances, first, 0);
}

void Device::draw(Commands& commands, ID3D12PipelineState* pso, const Mesh& mesh, UINT n, UINT instances, UINT first, bool indexed, UINT primitive) {
    commands.list->SetPipelineState(pso);
    static constexpr D3D12_PRIMITIVE_TOPOLOGY topologies[] = {
        D3D_PRIMITIVE_TOPOLOGY_POINTLIST, D3D_PRIMITIVE_TOPOLOGY_LINELIST, D3D_PRIMITIVE_TOPOLOGY_LINESTRIP,
        D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP,
        D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST};
    commands.list->IASetPrimitiveTopology(topologies[primitive]);
    commands.list->IASetVertexBuffers(0, mesh.stream_count, mesh.streams.data());
    if (primitive == 4 || (primitive == 7 && (indexed || n / 4 > quad_capacity))) {
        const bool fan = primitive == 4;
        const UINT capacity = expanded_capacity(fan, n);
        if (!capacity) return;
        if (indexed && !mesh.index_data) throw std::logic_error("missing DX12 index data");
        if (!indexed && first > INT_MAX) throw std::out_of_range("DX12 base vertex");
        const bool wide = mesh.indices.Format == DXGI_FORMAT_R32_UINT;
        const auto* src = indexed ? mesh.index_data + size_t(first) * (wide ? 4 : 2) : nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS address;
        auto* data = static_cast<uint32_t*>(transient(commands, capacity * 4, address));
        std::span<uint32_t> out(data, capacity);
        const UINT used = wide ? expand_triangles<uint32_t>(out, src, n, fan) :
                                 expand_triangles<uint16_t>(out, src, n, fan);
        if (!used) return;
        const D3D12_INDEX_BUFFER_VIEW view{address, used * 4, DXGI_FORMAT_R32_UINT};
        commands.list->IASetIndexBuffer(&view);
        commands.list->DrawIndexedInstanced(used, instances, 0, indexed ? 0 : INT(first), 0);
    } else if (primitive == 7) {
        const D3D12_INDEX_BUFFER_VIEW view{quad_indices.resource->GetGPUVirtualAddress(), quad_indices.bytes,
                                           DXGI_FORMAT_R16_UINT};
        commands.list->IASetIndexBuffer(&view);
        commands.list->DrawIndexedInstanced(n / 4 * 6, instances, 0, INT(first), 0);
    } else if (indexed) {
        commands.list->IASetIndexBuffer(&mesh.indices);
        commands.list->DrawIndexedInstanced(n, instances, first, 0, 0);
    } else commands.list->DrawInstanced(n, instances, first, 0);
}
UINT64 Device::present(bool vsync, Buffer* readback, bool tear, const Latency* latency, uint64_t frame) {
    const auto mark = [&](Mark what) { if (latency) latency->mark(frame, what); };
    if (phase != Phase::Finished) throw std::logic_error("DX12 lists not ready");
    read_queries(frames[current]);
    apply_gamma(frames[current]);
    draw_overlays(frames[current]);
    auto& tail = frames[current].tail;
    auto before = D3D12_RESOURCE_STATE_RENDER_TARGET;
    if (readback) {
        if (readback->bytes < UINT64(pitch()) * height) throw std::invalid_argument("short readback");
        transition(tail.Get(), before, D3D12_RESOURCE_STATE_COPY_SOURCE);
        before = D3D12_RESOURCE_STATE_COPY_SOURCE;
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = frames[current].target.Get();
        dst.pResource = readback->resource.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = {format, width, height, 1, pitch()};
        tail->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    transition(tail.Get(), before, D3D12_RESOURCE_STATE_PRESENT);
    check(tail->Close());
    ordered[list_count++] = tail.Get();
    // With vsync one frame waits for the display, no more: this one is handed over, with the newest mouse, when that one
    // is shown (frame_line.h holds the next frame's start back meanwhile). Without, the count is only kept.
    if (display_free) WaitForSingleObjectEx(display_free, vsync ? 1000 : 0, FALSE);
    if (!scenes.empty()) {
        int32_t x, y;
        input::mouse_totals(x, y);
        for (UINT i = 0; i < list_count - 2; ++i)
            frames[current].workers[i].camera.apply(scenes, x, y);
    }
    mark(Mark::submit_start);
    queue->ExecuteCommandLists(list_count, ordered.data());
    mark(Mark::submit_end), mark(Mark::present_start);
    const HRESULT shown = chain->Present(vsync ? 1 : 0, !vsync && tear && flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING ? DXGI_PRESENT_ALLOW_TEARING : 0);
    mark(Mark::present_end);
    check(queue->Signal(fence.Get(), ++serial));
    frames[current].done = serial;
    {
        auto& q = frames[current].queries;
        std::lock_guard guard(q.lock);
        q.serial = serial;
    }
    phase = Phase::Idle;
    check(shown);
    if (readback) wait(serial);
    return serial;
}
}
