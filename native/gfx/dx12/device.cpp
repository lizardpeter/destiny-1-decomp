#include "device.h"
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
    check(factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER));
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, count};
    check(gpu->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtvs)));
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    check(gpu->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&dsvs)));
    for (auto& frame : frames) {
        check(gpu->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frame.allocator)));
        for (auto* cmd : {frame.list.GetAddressOf(), frame.tail.GetAddressOf()}) {
            check(gpu->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frame.allocator.Get(), nullptr,
                                         IID_PPV_ARGS(cmd)));
            check((*cmd)->Close());
        }
    }
    targets();

    D3D12_DESCRIPTOR_HEAP_DESC resources{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                                         gcn::kMaxBindlessViews + 32 * count * tables_per_frame,
                                         D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    check(gpu->CreateDescriptorHeap(&resources, IID_PPV_ARGS(&views)));
    resources.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    resources.NumDescriptors = gcn::kMaxBindlessSamplers;
    check(gpu->CreateDescriptorHeap(&resources, IID_PPV_ARGS(&samplers)));
    D3D12_ROOT_PARAMETER params[4]{};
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
    D3D12_ROOT_SIGNATURE_DESC signature{4, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> bytes, error;
    HRESULT result = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &error);
    if (FAILED(result) && error) throw std::runtime_error(static_cast<const char*>(error->GetBufferPointer()));
    check(result);
    check(gpu->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(), IID_PPV_ARGS(&root)));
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
    if (phase != Phase::Idle) throw std::logic_error("resize during DX12 recording");
    if (!w || !h || (w == width && h == height)) return;
    drain();
    for (auto& f : frames) f.target.Reset(), f.depth.Reset();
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

void Device::retire(Buffer&& buffer) {
    if (phase != Phase::Upload && phase != Phase::Finished) throw std::logic_error("DX12 retirement during recording");
    frames[current].uploads.push_back(std::move(buffer));
}
Buffer Device::geometry(const void* source, UINT bytes, bool index) {
    if (phase != Phase::Upload) throw std::logic_error("DX12 geometry outside upload phase");
    if (!source || !bytes) throw std::invalid_argument("empty geometry");
    auto& upload = frames[current].uploads.emplace_back(buffer(bytes, D3D12_HEAP_TYPE_UPLOAD, source));
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    auto desc = upload.resource->GetDesc();
    Buffer result{{}, bytes};
    check(gpu->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                       nullptr, IID_PPV_ARGS(&result.resource)));
    auto& list = frames[current].list;
    list->CopyBufferRegion(result.resource.Get(), 0, upload.resource.Get(), 0, bytes);
    D3D12_RESOURCE_BARRIER ready{};
    ready.Transition = {result.resource.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST,
                        index ? D3D12_RESOURCE_STATE_INDEX_BUFFER : D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER};
    list->ResourceBarrier(1, &ready);
    return result;
}

ComPtr<ID3D12PipelineState> Device::pipeline(D3D12_SHADER_BYTECODE vs, D3D12_SHADER_BYTECODE ps,
        std::span<const D3D12_INPUT_ELEMENT_DESC> inputs, const NativeFixedState& state) {
    using F = NativeFixedState;
    if ((state.flags & (F::DepthBounds | F::DepthBias)) ||
        (state.flags & F::CullBack && state.flags & F::CullFront))
        throw std::invalid_argument("unsupported DX12 raster/depth state");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root.Get();
    d.VS = vs;
    d.PS = ps;
    d.InputLayout = {inputs.data(), UINT(inputs.size())};
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = state.flags & F::CullFront ? D3D12_CULL_MODE_FRONT :
                                 state.flags & F::CullBack ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = TRUE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    auto& ds = d.DepthStencilState;
    ds.DepthEnable = (state.flags & F::DepthTest) != 0;
    ds.DepthWriteMask = state.flags & F::DepthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    if (state.depth_compare > 7) throw std::invalid_argument("bad depth compare");
    ds.DepthFunc = D3D12_COMPARISON_FUNC(state.depth_compare + 1);
    ds.StencilEnable = (state.flags & F::StencilTest) != 0;
    ds.StencilReadMask = state.stencil_compare_mask;
    ds.StencilWriteMask = state.stencil_write_mask;
    auto face = [](uint8_t ops, uint8_t zcmp) {
        if ((ops | zcmp) & 0x88) throw std::invalid_argument("bad stencil state");
        return D3D12_DEPTH_STENCILOP_DESC{D3D12_STENCIL_OP((ops & 7) + 1),
            D3D12_STENCIL_OP((zcmp & 7) + 1), D3D12_STENCIL_OP((ops >> 4) + 1),
            D3D12_COMPARISON_FUNC((zcmp >> 4) + 1)};
    };
    ds.FrontFace = face(state.front_ops, state.front_zfail_cmp);
    ds.BackFace = face(state.back_ops, state.back_zfail_cmp);
    auto& b = d.BlendState.RenderTarget[0];
    b.RenderTargetWriteMask = state.write_mask & 15;
    if (state.flags & F::Blend) {
        static constexpr D3D12_BLEND factors[] = {D3D12_BLEND_ZERO, D3D12_BLEND_ONE, D3D12_BLEND_SRC_COLOR,
            D3D12_BLEND_INV_SRC_COLOR, D3D12_BLEND_DEST_COLOR, D3D12_BLEND_INV_DEST_COLOR, D3D12_BLEND_SRC_ALPHA,
            D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_DEST_ALPHA, D3D12_BLEND_INV_DEST_ALPHA};
        if (state.color_src >= 10 || state.color_dst >= 10 || state.alpha_src >= 10 || state.alpha_dst >= 10 ||
            state.color_op > 4 || state.alpha_op > 4) throw std::invalid_argument("unsupported DX12 blend");
        b.BlendEnable = TRUE;
        b.SrcBlend = factors[state.color_src];
        b.DestBlend = factors[state.color_dst];
        b.SrcBlendAlpha = factors[state.alpha_src];
        b.DestBlendAlpha = factors[state.alpha_dst];
        b.BlendOp = D3D12_BLEND_OP(1 + state.color_op);
        b.BlendOpAlpha = D3D12_BLEND_OP(1 + state.alpha_op);
    }
    d.SampleMask = UINT_MAX;
    d.SampleDesc.Count = 1;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = format;
    ComPtr<ID3D12PipelineState> pso;
    check(gpu->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)));
    return pso;
}
void Device::transition(ID3D12GraphicsCommandList* cmd, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Transition = {frames[current].target.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    cmd->ResourceBarrier(1, &barrier);
}
void Device::viewport(Commands& commands, const uint32_t xywh[4], float near_z, float far_z) {
    D3D12_VIEWPORT vp{float(int32_t(xywh[0])), float(int32_t(xywh[1])), float(xywh[2]), float(xywh[3]), near_z, far_z};
    commands.list->RSSetViewports(1, &vp);
}
void* Device::allocate_constant(Commands& commands, UINT bytes, D3D12_CONSTANT_BUFFER_VIEW_DESC& result) {
    if (!bytes || bytes > gcn::kConstBufferBytes) throw std::invalid_argument("bad constant size");
    auto& f = commands;
    const UINT size = (bytes + 255u) & ~255u;
    constexpr UINT capacity = 256 * 1024;
    if (f.offset + size > capacity) ++f.page, f.offset = 0;
    if (f.page == f.pages.size()) {
        Commands::Page p{buffer(capacity, D3D12_HEAP_TYPE_UPLOAD), nullptr};
        D3D12_RANGE none{};
        void* mapped;
        check(p.upload.resource->Map(0, &none, &mapped));
        p.mapped = static_cast<uint8_t*>(mapped);
        f.pages.push_back(std::move(p));
    }
    const auto& p = f.pages[f.page];
    result = {p.upload.resource->GetGPUVirtualAddress() + f.offset, size};
    auto* dest = p.mapped + f.offset;
    f.offset += size;
    std::memset(dest + bytes, 0, size - bytes);
    return dest;
}
void Device::begin(const float clear[4], float depth, uint8_t stencil) {
    if (phase != Phase::Idle) throw std::logic_error("DX12 frame already open");
    current = chain->GetCurrentBackBufferIndex();
    auto& f = frames[current];
    wait(f.done);
    f.uploads.clear();
    f.tables.next.store(0, std::memory_order_relaxed);
    check(f.allocator->Reset());
    auto& list = f.list;
    check(list->Reset(f.allocator.Get(), nullptr));
    transition(list.Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    list->ClearDepthStencilView(f.dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, depth, stencil, 0, nullptr);
    list->ClearRenderTargetView(f.rtv, clear, 0, nullptr);
    phase = Phase::Upload;
}

// Publish immutable targets and geometry before dispatching the engine jobs.
void Device::start_lists(UINT n) {
    if (phase != Phase::Upload || n > Batch::capacity) throw std::logic_error("invalid DX12 list count or phase");
    check(frames[current].list->Close());
    auto& f = frames[current];
    for (UINT i = 0; i < n; ++i) {
        auto& c = f.workers[i];
        if (c.list) continue;
        c.slot = i;
        check(gpu->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&c.allocator)));
        check(gpu->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, c.allocator.Get(), nullptr, IID_PPV_ARGS(&c.list)));
        check(c.list->Close());
    }
    batch.start(n);
    phase = Phase::Recording;
}

Commands& Device::open_list() {
    auto& f = frames[current];
    auto& c = f.workers[batch.claim()];
    c.tables = {};
    c.page = c.offset = 0;
    check(c.allocator->Reset());
    check(c.list->Reset(c.allocator.Get(), nullptr));
    c.list->SetGraphicsRootSignature(root.Get());
    D3D12_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
    D3D12_RECT scissor{0, 0, LONG(width), LONG(height)};
    c.list->RSSetViewports(1, &viewport);
    c.list->RSSetScissorRects(1, &scissor);
    c.list->OMSetRenderTargets(1, &f.rtv, FALSE, &f.dsv);
    ID3D12DescriptorHeap* heaps[] = {views.Get(), samplers.Get()};
    c.list->SetDescriptorHeaps(2, heaps);
    c.list->SetGraphicsRootDescriptorTable(1, views->GetGPUDescriptorHandleForHeapStart());
    c.list->SetGraphicsRootDescriptorTable(2, samplers->GetGPUDescriptorHandleForHeapStart());
    return c;
}

void Device::close_list(Commands& c, Record& record) {
    check(c.list->Close());
    batch.close(c.slot, record);
}

// The upload/clear list always runs first. Only the engine order determines
// which worker list runs next. The final list owns readback and presentation.
void Device::finish_lists(Order order) {
    if (phase != Phase::Recording) throw std::logic_error("no DX12 lists to submit");
    const auto slots = batch.take(order);
    auto& f = frames[current];
    list_count = 0;
    ordered[list_count++] = f.list.Get();
    for (UINT i = 0; i < order.size(); ++i) ordered[list_count++] = f.workers[slots[i]].list.Get();
    check(f.tail->Reset(f.allocator.Get(), nullptr));
    phase = Phase::Finished;
}
ComPtr<ID3D12Resource> Device::upload_rgba(UINT slot, UINT w, UINT h, std::span<const uint32_t> pixels) {
    if (phase != Phase::Upload) throw std::logic_error("DX12 texture outside upload phase");
    if (slot >= gcn::kMaxBindlessViews || !w || !h || w > 16384 || h > 16384 || pixels.size() != size_t(w) * h)
        throw std::invalid_argument("bad RGBA upload");
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.Format = format;
    d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
    D3D12_HEAP_PROPERTIES props{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> texture;
    check(gpu->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST,
                                       nullptr, IID_PPV_ARGS(&texture)));
    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    UINT64 bytes;
    gpu->GetCopyableFootprints(&d, 0, 1, 0, &src.PlacedFootprint, nullptr, nullptr, &bytes);
    auto& staging = frames[current].uploads.emplace_back(buffer(UINT(bytes), D3D12_HEAP_TYPE_UPLOAD));
    src.pResource = staging.resource.Get();
    dst.pResource = texture.Get();
    D3D12_RANGE none{};
    void* data;
    check(src.pResource->Map(0, &none, &data));
    for (UINT y = 0; y < h; ++y)
        std::memcpy(static_cast<char*>(data) + y * src.PlacedFootprint.Footprint.RowPitch, pixels.data() + y * w, w * 4);
    src.pResource->Unmap(0, nullptr);
    auto& list = frames[current].list;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {texture.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE};
    list->ResourceBarrier(1, &b);
    auto handle = views->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += slot * gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    gpu->CreateShaderResourceView(texture.Get(), nullptr, handle);
    return texture;
}
void Device::load_sampler(void* asset) {
    if (phase != Phase::Upload) throw std::logic_error("DX12 sampler outside upload phase");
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
void Device::draw(Commands& commands, ID3D12PipelineState* pso, const Mesh& mesh, UINT n, UINT instances, UINT first, bool indexed) {
    commands.list->SetPipelineState(pso);
    commands.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    commands.list->IASetVertexBuffers(0, mesh.stream_count, mesh.streams.data());
    if (indexed) {
        commands.list->IASetIndexBuffer(&mesh.indices);
        commands.list->DrawIndexedInstanced(n, instances, first, 0, 0);
    } else commands.list->DrawInstanced(n, instances, first, 0);
}
void Device::present(bool vsync, Buffer* readback) {
    if (phase != Phase::Finished) throw std::logic_error("DX12 lists not ready");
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
    queue->ExecuteCommandLists(list_count, ordered.data());
    const HRESULT shown = chain->Present(vsync ? 1 : 0, !vsync && flags ? DXGI_PRESENT_ALLOW_TEARING : 0);
    check(queue->Signal(fence.Get(), ++serial));
    frames[current].done = serial;
    phase = Phase::Idle;
    check(shown);
    if (readback) wait(serial);
}
}
