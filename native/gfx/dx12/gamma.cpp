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
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    check(gpu->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&gamma_pipeline)));
}

void Device::apply_gamma(Frame& frame) {
    const float exponent = gamma.load(std::memory_order_relaxed);
    if (exponent == 1.0f) return;
    const UINT slot = gcn::kMaxBindlessViews - count * (max_targets + 1) + current;
    constexpr auto read = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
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
    auto* list = frame.tail.Get();
    D3D12_RESOURCE_BARRIER barriers[2]{};
    barriers[0].Transition = {frame.target.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    barriers[1].Transition = {frame.gamma_source.Get(), 0, read, D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(2, barriers);
    list->CopyResource(frame.gamma_source.Get(), frame.target.Get());
    for (auto& b : barriers) std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(2, barriers);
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
