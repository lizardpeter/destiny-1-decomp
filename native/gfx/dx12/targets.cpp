#include "context.h"
#include "device_lists.h"
#include "host_memory.h"
#include "engine/gfx/render_target_records.h"
#include "../recompile.h"
#include <algorithm>

namespace d1::dx12 {
namespace {
constexpr auto read_state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
constexpr auto color_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
constexpr auto depth_state = D3D12_RESOURCE_STATE_DEPTH_WRITE;

void barrier(Commands& c, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    c.list->ResourceBarrier(1, &b);
}
}

// A fill holds a stable slot for the entire frame. Reusing a record ID
// never changes a previously saved pass. Recycle storage after its fence.
UINT Device::fill(UINT id, UINT w, UINT h, bool depth, UINT code, bool display, UINT slices, bool publish) {
    if (phase != Phase::Upload && phase != Phase::Recording)
        throw std::logic_error("DX12 fill outside a frame");
    if (!id || id >= latest.size() || !w || !h || w > 16384 || h > 16384)
        throw std::invalid_argument("bad DX12 target extent or record");
    if (display && (id != 1 || w != width || h != height || depth))
        throw std::invalid_argument("invalid DX12 window fill");
    const Surface layout{code, w, h, 1};
    if (!depth && std::find(std::begin(gfx::kRenderTargetFormats), std::end(gfx::kRenderTargetFormats), code)
                   == std::end(gfx::kRenderTargetFormats))
        throw std::invalid_argument("unsupported DX12 color format");
    auto& frame = frames[current];
    if (!slices || slices > max_targets || (display && slices != 1))
        throw std::invalid_argument("bad DX12 slice count");
    const auto base = frame.used.fetch_add(slices, std::memory_order_relaxed);
    if (base > max_targets - slices) throw std::overflow_error("DX12 target pool exhausted");
    // Each slice has its own 2D attachment, shader view and stable fill.
    for (UINT slot = base; slot < base + slices; ++slot) {
        auto& t = frame.pool[slot];
        t.slices = slot == base ? slices : 1;
        t.selected = t.snapshot = 0;
        if (display) {
            t.surface.Reset();
            t.resource = frame.target.Get();
            t.cpu = frame.rtv;
            t.srv = display_view();
        } else if (!t.surface || w != t.width || h != t.height || depth != t.depth || code != t.code) {
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width = w;
            d.Height = h;
            d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
            d.Format = depth ? DXGI_FORMAT_R32G8X24_TYPELESS : texture_format(layout);
            d.Flags = depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_HEAP_PROPERTIES props{D3D12_HEAP_TYPE_DEFAULT};
            t.surface.Reset();
            check(gpu->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &d, read_state, nullptr,
                                                IID_PPV_ARGS(&t.surface)));
            t.resource = t.surface.Get();
            auto* heap = depth ? dsvs.Get() : rtvs.Get();
            t.cpu = heap->GetCPUDescriptorHandleForHeapStart();
            const UINT index = current * max_targets + slot;
            t.cpu.ptr += (count + index) * gpu->GetDescriptorHandleIncrementSize(heap->GetDesc().Type);
            if (depth) {
                D3D12_DEPTH_STENCIL_VIEW_DESC ds{};
                ds.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
                ds.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
                gpu->CreateDepthStencilView(t.resource, &ds, t.cpu);
            } else gpu->CreateRenderTargetView(t.resource, nullptr, t.cpu);
            t.srv = gcn::kMaxBindlessViews - count * max_targets + index;
            auto view = views->GetCPUDescriptorHandleForHeapStart();
            view.ptr += t.srv * gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = depth ? DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS : d.Format;
            srv.Shader4ComponentMapping = depth ? D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING : layout.mapping();
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Texture2D.MipLevels = 1;
            gpu->CreateShaderResourceView(t.resource, &srv, view);
            if (depth) {
                view.ptr -= count * max_targets * gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                srv.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
                srv.Texture2D.PlaneSlice = 1;
                srv.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(1, 4, 4, 5);
                gpu->CreateShaderResourceView(t.resource, &srv, view);
            }
        }
        t.width = w;
        t.height = h;
        t.depth = depth;
        t.code = code;
        t.display = display;
        const UINT fill = next_fill.fetch_add(1, std::memory_order_relaxed) % 4095 + 1;
        t.ref = fill << 8 | id;
        frame.lookup[fill].store(slot + 1, std::memory_order_release);
    }
    const UINT ref = frame.pool[base].ref;
    if (publish) latest[id].store(ref, std::memory_order_release);
    return ref;
}
// Copy the previous contents before this draw. All lists on the direct
// queue agree on the boundary state. Reuse one private sibling per fill,
// including when multiple workers record this same attachment in parallel.
UINT Device::snapshot(Commands& c, UINT attachment) {
    if (attachment >= c.active_views.size() || !c.in_pass) throw std::logic_error("unsupported DX12 feedback plane");
    const auto pass = c.targets;
    if (attachment == 6) {
        end_pass(c);
        {
            std::lock_guard guard(snapshot_creation);
            copy_display(frames[current], c.list.Get());
        }
        begin_pass(c, pass);
        return display_view();
    }
    const auto* src = target(attachment >= 4 ? pass.depth : pass.colors[attachment]);
    if (!src || src->display || src->depth != (attachment >= 4)) throw std::logic_error("unsampleable DX12 attachment");
    std::atomic_ref saved(src->snapshot);
    auto ref = saved.load(std::memory_order_acquire);
    if (!ref) {
        std::lock_guard guard(snapshot_creation);
        ref = saved.load(std::memory_order_relaxed);
        if (!ref) {
            ref = fill(src->ref & 255, src->width, src->height, src->depth, src->code, false, 1, false);
            saved.store(ref, std::memory_order_release);
        }
    }
    copy(c, src->ref, ref, nullptr);
    begin_pass(c, pass);
    const auto view = target_view(attachment == 5 ? ref | stencil_plane : ref);
    if (attachment == 1) {
        auto handle = views->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += view * gpu->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        c.list->SetGraphicsRootDescriptorTable(4, handle);
    }
    return view;
}
void Device::select_slice(UINT id, UINT slice) {
    auto* t = target(current_fill(id));
    if (!t || slice >= t->slices) throw std::out_of_range("invalid DX12 slice");
    std::atomic_ref(t->selected).store(slice, std::memory_order_release);
}
UINT Device::binding(UINT id) const {
    const auto* t = target(current_fill(id));
    return t ? t[std::atomic_ref(t->selected).load(std::memory_order_acquire)].ref : UINT_MAX;
}
UINT Device::current_fill(UINT id) const {
    const auto ref = id < latest.size() ? latest[id].load(std::memory_order_acquire) : 0;
    return ref ? ref : UINT_MAX;
}
const Device::Target* Device::target(UINT ref) const {
    if (!ref || ref >= 1u << 20) return nullptr;
    const auto& f = frames[current];
    const auto index = f.lookup[ref >> 8].load(std::memory_order_acquire);
    if (!index || f.pool[index - 1].ref != ref) return nullptr;
    return &f.pool[index - 1];
}
bool Device::bound(UINT ref) const {
    auto* t = target(ref & ~stencil_plane);
    return t && (!(ref & stencil_plane) || t->depth);
}
UINT Device::target_view(UINT ref) const {
    auto* t = target(ref & ~stencil_plane);
    if (!t || !t->srv || ((ref & stencil_plane) && !t->depth))
        throw std::invalid_argument("DX12 target has no sampled view");
    return t->srv - ((ref & stencil_plane) ? count * max_targets : 0);
}

// Lists enter and leave with every offscreen resource shader-readable.
// This makes barriers independent of the order in which workers record.
void Device::end_pass(Commands& c) {
    if (!c.in_pass) return;
    c.list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    for (auto ref : c.targets.colors) {
        if (auto* t = target(ref); t && !t->display) barrier(c, t->resource, color_state, read_state);
    }
    if (auto* t = target(c.targets.depth)) barrier(c, t->resource, depth_state, read_state);
    c.in_pass = false;
}
void Device::begin_pass(Commands& c, const Attachments& a) {
    if (c.in_pass && c.targets == a) return;
    end_pass(c);
    c.targets = a;
    c.active_views = {};
    c.active_views[6] = display_view();
    auto& frame = frames[current];
    c.formats.colors = {};
    c.formats.depth = a.depth != 0;
    for (UINT i = 0; i < 4; ++i) {
        const auto ref = a.colors[i];
        if (!ref) continue;
        if (ref == Attachments::window) {
            c.rt[i] = frame.rtv;
            c.formats.colors[i] = 0xfac00a;
        } else {
            auto* t = target(ref);
            if (!t || t->depth) throw std::logic_error("invalid DX12 color target");
            c.rt[i] = t->cpu;
            c.formats.colors[i] = t->code;
            if (!t->display) c.active_views[i] = t->srv;
        }
        for (UINT j = 0; j < i; ++j)
            if (a.colors[j] && c.rt[i].ptr == c.rt[j].ptr) throw std::logic_error("duplicate DX12 color target");
    }
    const auto n = c.formats.count();
    if (a.depth == Attachments::window_depth) c.ds = frame.dsv;
    else if (a.depth) {
        auto* t = target(a.depth);
        if (!t || !t->depth) throw std::logic_error("invalid DX12 depth target");
        c.ds = t->cpu;
        c.active_views[4] = t->srv;
        c.active_views[5] = t->srv - count * max_targets;
        barrier(c, t->resource, read_state, depth_state);
    }
    for (auto ref : a.colors)
        if (auto* t = target(ref); t && !t->display) barrier(c, t->resource, read_state, color_state);
    c.list->OMSetRenderTargets(n, c.rt, FALSE, a.depth ? &c.ds : nullptr);
    c.in_pass = true;
}

void Device::copy(Commands& c, UINT src, UINT dst, const Region* region) {
    auto* s = target(src);
    auto* d = target(dst);
    if (!s || !d || s->resource == d->resource || s->depth != d->depth ||
        s->resource->GetDesc().Format != d->resource->GetDesc().Format)
        throw std::invalid_argument("incompatible DX12 target copy");
    if (region ? (s->depth || !region->fits(s->width, s->height, d->width, d->height))
               : (s->width != d->width || s->height != d->height))
        throw std::invalid_argument("invalid DX12 copy rectangle");
    end_pass(c);
    const auto before_s = s->display ? color_state : read_state;
    const auto before_d = d->display ? color_state : read_state;
    barrier(c, s->resource, before_s, D3D12_RESOURCE_STATE_COPY_SOURCE);
    barrier(c, d->resource, before_d, D3D12_RESOURCE_STATE_COPY_DEST);
    if (region) {
        const auto& r = *region;
        D3D12_BOX box{UINT(r.sx), UINT(r.sy), 0, UINT(r.sx + r.width), UINT(r.sy + r.height), 1};
        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
        from.pResource = s->resource;
        to.pResource = d->resource;
        c.list->CopyTextureRegion(&to, r.dx, r.dy, 0, &from, &box);
    } else c.list->CopyResource(d->resource, s->resource);
    barrier(c, s->resource, D3D12_RESOURCE_STATE_COPY_SOURCE, before_s);
    barrier(c, d->resource, D3D12_RESOURCE_STATE_COPY_DEST, before_d);
}
}

namespace d1 {
using dx12::Context;
uint32_t native_render_target_filled(const NativeTargetFill& t) {
    return Context::active().device.fill(t.id, t.width, t.height, t.depth, t.format, false, t.slices ? t.slices : 1);
}
uint32_t native_display_record(uint32_t index, uint32_t w, uint32_t h) {
    if (index >= dx12::Device::count) throw std::invalid_argument("bad display index");
    return Context::active().device.fill(1, w, h, false, 0xfac00a, true);
}
uint32_t native_render_target_view(const NativeTargetFill& t, NativeTargetSource source) {
    if (source == NativeTargetSource::Memory) return native_render_target_filled(t);
    if (source != NativeTargetSource::Target && source != NativeTargetSource::Stencil)
        throw std::invalid_argument("unknown DX12 target plane");
    auto& dev = Context::active().device;
    auto ref = dev.current_fill(t.id);
    if (source == NativeTargetSource::Stencil) ref |= dx12::Device::stencil_plane;
    dev.target_view(ref);
    return ref;
}
uint32_t native_render_target_fill(uint32_t id) { return Context::active().device.current_fill(id); }
uint32_t native_render_target_binding(uint32_t id) { return Context::active().device.binding(id); }
void native_render_target_slice(uint32_t id, uint32_t slice) { Context::active().device.select_slice(id, slice); }
void native_render_target_written(uint32_t id, const void* rows, uint32_t pitch) {
    auto& c = Context::active();
    c.device.write_target(c.recording_list(), id, rows, pitch);
}
void native_render_target_read_back(uint64_t dev, uint32_t src, uint64_t address, uint32_t pitch) {
    auto& c = Context::current(dev);
    c.device.read_target(c.commands(), src, address, pitch);
}
bool native_render_target_bound(uint32_t ref) { return Context::active().device.bound(ref); }
void device_list_targets(uint64_t dev, const uint32_t* colors, uint32_t depth) {
    auto& c = Context::current(dev);
    dx12::Attachments a{};
    std::copy_n(colors, 4, a.colors.begin());
    a.depth = depth == UINT_MAX ? 0 : depth;
    if (a == c.targets) return;
    c.end_pass();
    c.targets = a;
    c.selected = nullptr;
}
uint32_t device_list_depth(uint64_t dev) { return Context::current(dev).targets.depth; }
void device_list_new_pass(uint64_t dev) {
    auto& c = Context::current(dev);
    c.end_pass();
    c.begin_pass();
}
void native_render_target_copy(uint64_t dev, uint32_t src, uint32_t dst) {
    auto& c = Context::current(dev);
    c.device.copy(c.commands(), src, dst, nullptr);
}
void native_compute_copy(uint64_t dev, uint32_t src, int32_t sx, int32_t sy, int32_t w, int32_t h,
                         uint32_t dst, int32_t dx, int32_t dy) {
    auto& c = Context::current(dev);
    dx12::Region region{sx, sy, w, h, dx, dy};
    c.device.copy(c.commands(), src, dst, &region);
}
void native_gpu_sync(uint64_t dev) {
    // All writable attachments return to shader-read state at pass end.
    Context::current(dev).end_pass();
}
void native_gpu_flush_targets(uint64_t dev, const void* const* colors, const uint32_t* refs, int n, uint32_t depth) {
    auto& c = Context::current(dev);
    if (depth && depth == c.targets.depth) return c.end_pass();
    for (int i = 0; i < n && i < 4; ++i) {
        if (!colors || !colors[i]) continue;
        if (!refs || std::find(c.targets.colors.begin(), c.targets.colors.end(), refs[i]) != c.targets.colors.end())
            return c.end_pass();
    }
}
}

namespace d1::dx12 {
namespace {
struct Footprint {
    D3D12_TEXTURE_COPY_LOCATION image{}, staging{};
    UINT bytes, size;
    Footprint(ID3D12Device* gpu, ID3D12Resource* resource, UINT pitch) {
        const auto desc = resource->GetDesc();
        image.pResource = resource;
        staging.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        UINT rows;
        UINT64 row, total;
        gpu->GetCopyableFootprints(&desc, 0, 1, 0, &staging.PlacedFootprint, &rows, &row, &total);
        if (!row || pitch < row || rows != desc.Height || total > UINT_MAX)
            throw std::invalid_argument("invalid DX12 target pitch or footprint");
        bytes = UINT(row);
        size = UINT(total);
    }
    UINT stride() const { return staging.PlacedFootprint.Footprint.RowPitch; }
};
}

void Device::write_target(Commands* c, UINT id, const void* rows, UINT pitch) {
    const auto* t = target(binding(id));
    if (!t || t->depth || t->display || !rows || (c ? phase != Phase::Recording : phase != Phase::Upload))
        throw std::invalid_argument("invalid DX12 memory texture write");
    Footprint fp(gpu.Get(), t->resource, pitch);
    auto& storage = c ? c->writes : frames[current].uploads;
    auto& upload = storage.emplace_back(buffer(fp.size, D3D12_HEAP_TYPE_UPLOAD));
    D3D12_RANGE none{};
    void* mapped;
    check(upload.resource->Map(0, &none, &mapped));
    for (UINT y = 0; y < t->height; ++y)
        std::memcpy(static_cast<uint8_t*>(mapped) + size_t(y) * fp.stride(),
                    static_cast<const uint8_t*>(rows) + size_t(y) * pitch, fp.bytes);
    upload.resource->Unmap(0, nullptr);
    fp.staging.pResource = upload.resource.Get();
    if (c) end_pass(*c);
    auto* list = c ? c->list.Get() : frames[current].list.Get();
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {t->resource, 0, read_state, D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(1, &b);
    list->CopyTextureRegion(&fp.image, 0, 0, 0, &fp.staging, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
}

void Device::read_target(Commands& c, UINT ref, UINT64 address, UINT pitch) {
    if (!address) return;
    const auto* t = target(ref);
    if (!t || t->depth) throw std::invalid_argument("invalid DX12 readback source");
    Footprint fp(gpu.Get(), t->resource, pitch);
    const auto span = UINT64(t->height - 1) * pitch + fp.bytes;
    const auto mapping = guest_mapping_identity(address, span);
    if (!mapping) throw std::invalid_argument("unmapped DX12 readback destination");
    c.reads.push_back({buffer(fp.size, D3D12_HEAP_TYPE_READBACK), address, mapping, span,
                       pitch, fp.stride(), fp.bytes, t->height});
    fp.staging.pResource = c.reads.back().storage.resource.Get();
    end_pass(c);
    const auto state = t->display ? color_state : read_state;
    barrier(c, t->resource, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    c.list->CopyTextureRegion(&fp.staging, 0, 0, 0, &fp.image, nullptr);
    barrier(c, t->resource, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
}

void TargetRead::publish() {
    struct Copy { const TargetRead& r; void* data; } copy{*this, nullptr};
    D3D12_RANGE range{0, storage.bytes};
    check(storage.resource->Map(0, &range, &copy.data));
    guest_write_current_mapping(address, span, mapping, [](void* out, void* args) {
        const auto& [r, data] = *static_cast<Copy*>(args);
        for (UINT y = 0; y < r.rows; ++y)
            std::memcpy(static_cast<uint8_t*>(out) + size_t(y) * r.pitch,
                        static_cast<const uint8_t*>(data) + size_t(y) * r.stride, r.bytes);
    }, &copy);
    D3D12_RANGE none{};
    storage.resource->Unmap(0, &none);
}
}
