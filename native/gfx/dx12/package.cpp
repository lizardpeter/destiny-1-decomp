#include "context.h"
#include "device_lists.h"
#include "host_memory.h"

namespace d1::dx12 {
void Device::load_package_texture(void* object, UINT handle, UINT64 address, bool initial, bool high) {
    const auto& asset = texture_index.at(handle);
    auto s = initial ? asset.initial : high ? asset.full : asset.low();
    const auto source = asset.layout(s, initial);
    if (!address || !guest_readable_range(address, source.total_size))
        throw std::invalid_argument("missing DX12 texture payload");
    auto linear = PackageTexture::unpack(s, source, reinterpret_cast<const uint8_t*>(address), source.total_size);
    if (asset.volume_depth() && s.blocks()) linear = asset.expand_bc5(s, asset.volume_depth(), linear);
    if (!create_texture(object, handle, s, asset.volume_depth(), asset.flags & PackageTexture::cube)) throw std::runtime_error("could not publish DX12 package image");
    auto& image = images[textures.at(handle).slot];
    copy_levels(image, linear.data(), 0, s.mips, 0, 0, 0);
}

void Device::drop_top(void* object, UINT handle) {
    auto old = Texture::read(object);
    if (!resident(old) || images[old.slot].handle != handle)
        throw std::invalid_argument("stale DX12 mip release");
    const auto& asset = texture_index.at(handle);
    auto low = asset.low();
    const auto full = images[old.slot].surface;
    if (full.mips == low.mips) return;
    if (full.mips != low.mips + 1 || full.width != asset.full.width || full.height != asset.full.height)
        throw std::invalid_argument("invalid high mip dimensions");
    // Keep reading from the old GPU allocation through the frame fence.
    // This callback runs after the engine releases the high CPU payload.
    auto* source = images[old.slot].resource.Get();
    const bool cube = asset.flags & PackageTexture::cube;
    if (!create_texture(object, handle, low, 0, cube)) throw std::runtime_error("DX12 mip eviction failed");
    auto& dest = images[textures.at(handle).slot];
    auto* list = frames[current].list.Get();
    D3D12_RESOURCE_BARRIER b[2]{};
    b[0].Transition = {source, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                       D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
    b[1].Transition = {dest.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                       D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(2, b);
    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.pResource = source;
    dst.pResource = dest.resource.Get();
    for (UINT sub = 0; sub < low.mips * (cube ? 6u : 1u); ++sub) {
        const UINT i = sub % low.mips;
        src.SubresourceIndex = (sub / low.mips) * full.mips + i + 1;
        dst.SubresourceIndex = sub;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        dest.initialized |= 1u << i;
    }
    for (auto& barrier : b) std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(2, b);
}
}
namespace d1 {
namespace {
thread_local bool pairing = false;
}
void native_texture_mips_pair_begin() {
    if (pairing) throw std::logic_error("nested mip update");
    pairing = true;
}
void native_texture_mips_pair_end() {
    if (!pairing) throw std::logic_error("missing mip update");
    pairing = false;
}
void native_texture_bound(void* object, uint32_t handle, uint64_t address, bool repoint) {
    if (!object || (pairing && !repoint)) return;
    auto& c = dx12::Context::active();
    auto guard = c.writer();
    auto& device = c.device;
    if (repoint && device.owns_texture(handle, dx12::Texture::read(object))) return;
    device.load_package_texture(object, handle, address, true, false);
}
void native_texture_mips(void* object, uint32_t handle, uint64_t low, uint64_t high) {
    auto& c = dx12::Context::active();
    auto guard = c.writer();
    auto& device = c.device;
    if (!low && !high) return device.drop_top(object, handle);
    device.load_package_texture(object, handle, high ? high : low, false, high != 0);
}
}
