#include "display.h"
#include "../recompile.h"
#include <bit>
#include "gamma_vs.h"
#include "gamma_ps.h"

namespace d1::dx12 {
void Device::prepare_gamma() {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root.Get();
    d.VS = {gamma_vs, sizeof gamma_vs};
    d.PS = {gamma_ps, sizeof gamma_ps};
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.SampleMask = UINT_MAX;
    d.SampleDesc.Count = 1;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = format;
    auto& blend = d.BlendState.RenderTarget[0];
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    blend.BlendEnable = TRUE;
    blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    check(gpu->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&gamma_pipeline)));
}

// D3D12 clear commands always replace all stencil bits. A depth-only
// fullscreen draw applies the engine's write mask without touching color.
void Device::clear_stencil(Commands& c, uint8_t value, uint8_t mask) {
    ID3D12PipelineState* clear;
    {
        std::lock_guard lock(clear_creation);
        auto& state = masked_clear[mask];
        if (!state) {
            NativeFixedState s{};
            s.flags = NativeFixedState::StencilTest;
            s.stencil_write_mask = mask;
            s.front_ops = s.back_ops = 2 << 4; // pass: replace
            s.front_zfail_cmp = s.back_zfail_cmp = 7 << 4; // always
            state = pipeline({gamma_vs, sizeof gamma_vs}, {}, {}, s, Formats{{}, true}, {}, {}, Assembly::Triangles);
        }
        clear = state.Get();
    }
    const auto* t = target(c.targets.depth);
    const UINT w = t ? t->width : width, h = t ? t->height : height;
    const D3D12_VIEWPORT full{0, 0, float(w), float(h), 0, 1};
    const D3D12_RECT bounds{0, 0, LONG(w), LONG(h)}, previous{0, 0, LONG(width), LONG(height)};
    c.list->OMSetRenderTargets(0, nullptr, FALSE, &c.ds);
    c.list->RSSetViewports(1, &full);
    c.list->RSSetScissorRects(1, &bounds);
    c.list->SetPipelineState(clear);
    c.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c.list->OMSetStencilRef(value);
    c.list->DrawInstanced(3, 1, 0, 0);
    c.list->OMSetRenderTargets(c.formats.count(), c.rt, FALSE, &c.ds);
    c.list->RSSetViewports(1, &c.viewport);
    c.list->RSSetScissorRects(1, &previous);
    // The regular draw binds its pipeline, topology and stencil reference.
}

void Device::draw_overlays(Frame& frame) {
    auto& notices = ng::notices();
    auto panel = notices.panel();
    auto message = notices.now(ng::Notices::Clock::now());
    auto sheet = notices.sheet();
    auto* list = frame.tail.Get();
    auto draw = [&](UINT layer, const std::shared_ptr<const ng::Notice>& picture, ng::NoticePlace place) {
        auto& cache = frame.overlays[layer];
        if (!picture || !place.w || !place.h) {
            cache = {};
            return;
        }
        const UINT w = picture->pixels_w, h = picture->pixels_h;
        if (!w || !h || w > 16384 || h > 16384 || picture->rgba.size() != size_t(w) * h * 4)
            throw std::invalid_argument("invalid DX12 overlay dimensions");
        const UINT index = gcn::kMaxBindlessViews - count * (2 * max_targets + 4) + current * 3 + layer;
        if (cache.picture != picture) {
            // This frame's fence retired before begin(). Other back buffers
            // retain independent textures, descriptors and upload lifetimes.
            auto desc = frame.target->GetDesc();
            desc.Flags = D3D12_RESOURCE_FLAG_NONE;
            desc.Width = w;
            desc.Height = h;
            D3D12_HEAP_PROPERTIES props{D3D12_HEAP_TYPE_DEFAULT};
            ComPtr<ID3D12Resource> image;
            check(gpu->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(&image)));
            const UINT row = (w * 4 + 255) & ~255u;
            auto& upload = frame.uploads.emplace_back(buffer(row * h, D3D12_HEAP_TYPE_UPLOAD));
            D3D12_RANGE none{};
            void* data;
            check(upload.resource->Map(0, &none, &data));
            for (UINT y = 0; y < h; ++y)
                std::memcpy(static_cast<uint8_t*>(data) + y * row, picture->rgba.data() + y * w * 4, w * 4);
            upload.resource->Unmap(0, nullptr);
            D3D12_TEXTURE_COPY_LOCATION src{upload.resource.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint.Footprint = {format, w, h, 1, row};
            D3D12_TEXTURE_COPY_LOCATION dst{image.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Transition = {image.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            list->ResourceBarrier(1, &barrier);
            auto handle = views->GetCPUDescriptorHandleForHeapStart();
            handle.ptr += index * gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            gpu->CreateShaderResourceView(image.Get(), nullptr, handle);
            cache = {picture, std::move(image)};
        }
        ID3D12DescriptorHeap* heaps[]{views.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root.Get());
        list->SetPipelineState(gamma_pipeline.Get());
        const UINT values[]{index, 0, UINT(place.x), UINT(place.y),
            std::bit_cast<UINT>(float(w) / place.full), std::bit_cast<UINT>(float(h) / place.h)};
        list->SetGraphicsRoot32BitConstants(0, 6, values, 0);
        list->SetGraphicsRootDescriptorTable(1, views->GetGPUDescriptorHandleForHeapStart());
        list->OMSetRenderTargets(1, &frame.rtv, FALSE, nullptr);
        D3D12_VIEWPORT view{float(place.x), float(place.y), float(place.w), float(place.h), 0, 1};
        D3D12_RECT area{0, 0, LONG(width), LONG(height)};
        list->RSSetViewports(1, &view);
        list->RSSetScissorRects(1, &area);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
    };
    draw(0, panel, panel ? ng::notice_place(panel->w, panel->h, 1, width, height) : ng::NoticePlace{});
    auto& card = message.notice;
    draw(1, card, card ? ng::notice_place(card->w, card->h, message.part, width, height, panel ? panel->h : 0) : ng::NoticePlace{});
    draw(2, sheet, sheet ? ng::sheet_place(sheet->w, sheet->h, width, height) : ng::NoticePlace{});
}

UINT Device::display_view() const {
    return gcn::kMaxBindlessViews - count * (2 * max_targets + 1) + current;
}
// Reuse the frame's gamma source for game draws that sample the display.
// Each copy and its consumer run in sequence on the same direct queue.
void Device::copy_display(Frame& frame, ID3D12GraphicsCommandList* list) {
    const UINT slot = display_view();
    constexpr auto read = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    if (!frame.gamma_source) {
        auto desc = frame.target->GetDesc();
        desc.Flags = D3D12_RESOURCE_FLAG_NONE;
        D3D12_HEAP_PROPERTIES props{D3D12_HEAP_TYPE_DEFAULT};
        check(gpu->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, read, nullptr,
                                            IID_PPV_ARGS(&frame.gamma_source)));
        auto view = views->GetCPUDescriptorHandleForHeapStart();
        view.ptr += slot * gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        gpu->CreateShaderResourceView(frame.gamma_source.Get(), nullptr, view);
    }
    D3D12_RESOURCE_BARRIER barriers[2]{};
    barriers[0].Transition = {frame.target.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    barriers[1].Transition = {frame.gamma_source.Get(), 0, read, D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(2, barriers);
    list->CopyResource(frame.gamma_source.Get(), frame.target.Get());
    for (auto& b : barriers) std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(2, barriers);
}
void Device::apply_gamma(Frame& frame) {
    const float exponent = gamma.load(std::memory_order_relaxed);
    if (exponent == 1.0f) return;
    const UINT slot = display_view();
    auto* list = frame.tail.Get();
    copy_display(frame, list);
    ID3D12DescriptorHeap* heaps[]{views.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootSignature(root.Get());
    list->SetPipelineState(gamma_pipeline.Get());
    const UINT settings[]{slot, std::bit_cast<UINT>(exponent)};
    list->SetGraphicsRoot32BitConstants(0, 2, settings, 0);
    list->SetGraphicsRootDescriptorTable(1, views->GetGPUDescriptorHandleForHeapStart());
    list->OMSetRenderTargets(1, &frame.rtv, FALSE, nullptr);
    const D3D12_VIEWPORT viewport{0,0,float(width),float(height),0,1};
    const D3D12_RECT rect{0,0,LONG(width),LONG(height)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &rect);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
}
}
namespace d1 {
void native_display_gamma(float value) {
    if (!std::isfinite(value) || value <= 0) throw std::invalid_argument("invalid display gamma");
    dx12::Display::active().device.gamma.store(value, std::memory_order_relaxed);
}
}
