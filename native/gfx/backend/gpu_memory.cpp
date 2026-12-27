// The native backend's GPU memory (gpu_memory.h).
#include "gpu_memory.h"

#include <algorithm>
#include <iterator>

#include "backend/memory_policy.h"

namespace d1 { void log(const char* fmt, ...); }
namespace d1::nb {
using namespace d1::vk;

void GpuMemory::Block::add(uint64_t off, uint64_t size) {
    free[off] = size;
    by_size.emplace(size, off);
}
void GpuMemory::Block::remove(uint64_t off, uint64_t size) {
    free.erase(off);
    for (auto [i, e] = by_size.equal_range(size); i != e; ++i)
        if (i->second == off) {
            by_size.erase(i);
            break;
        }
}

VkDeviceMemory GpuMemory::allocate(VkMemoryRequirements req, VkMemoryPropertyFlags required,
                                   VkMemoryPropertyFlags preferred, const void* next, uint32_t* type) {
    const auto& props = ctx_->memory;
    uint32_t flags[32]{};
    for (uint32_t i=0;i<props.memoryTypeCount;++i) flags[i]=props.memoryTypes[i].propertyFlags;
    const auto order=ng::memory_type_order(req.memoryTypeBits,flags,props.memoryTypeCount,required,preferred);
    for(size_t i=0;i<order.count;++i) {
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.pNext=next;
        ai.allocationSize=req.size;
        ai.memoryTypeIndex=order.indices[i];
        VkDeviceMemory memory=VK_NULL_HANDLE;
        if(vkAllocateMemory(ctx_->device,&ai,nullptr,&memory)==VK_SUCCESS) {
            if(type) *type=order.indices[i];
            return memory;
        }
    }
    return VK_NULL_HANDLE;
}

uint32_t GpuMemory::import_type(uint32_t bits) const {
    const auto& props = ctx_->memory;
    uint32_t flags[32]{};
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i) flags[i] = props.memoryTypes[i].propertyFlags;
    const auto order = ng::memory_type_order(bits, flags, props.memoryTypeCount,
                                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    const uint32_t type = order.count ? order.indices[0] : UINT32_MAX;
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
        log("native renderer: memory type %u (heap %u):%s%s%s%s%s%s", i, props.memoryTypes[i].heapIndex,
            flags[i] & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT ? " device-local" : "", flags[i] & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT ? " host-visible" : "",
            flags[i] & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ? " coherent" : "", flags[i] & VK_MEMORY_PROPERTY_HOST_CACHED_BIT ? " cached" : "",
            bits >> i & 1 ? " | takes the game's memory" : "", i == type ? ", used for it" : "");
    return type;
}

Alloc GpuMemory::image_memory(VkMemoryRequirements req, VkImage image, bool requires_dedicated, bool prefers_dedicated) {
    Alloc a;
    uint32_t type = vk::find_memory_type(*ctx_, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) type = vk::find_memory_type(*ctx_, req.memoryTypeBits, 0);
    if (type == UINT32_MAX) return a;
    const uint64_t align = std::max<uint64_t>({req.alignment, ctx_->props.limits.bufferImageGranularity, 256});
    auto dedicated = [&] {
        VkMemoryDedicatedAllocateInfo dai{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
        dai.image = image;
        a.mem = allocate(req, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &dai);
        a.size = req.size, a.offset = 0, a.block = -1;
        if (a.mem) used_ += req.size, dedicated_ += req.size;
        return a;
    };
    if (requires_dedicated || prefers_dedicated || req.size >= (64ull << 20)) return dedicated();
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t bi = 0; bi < blocks_.size(); ++bi) {
            auto& b = blocks_[bi];
            if (!b.mem || b.type != type) continue;
            // best fit: the smallest free ranges that can hold the size, until one does once aligned
            for (auto it = b.by_size.lower_bound(req.size); it != b.by_size.end(); ++it) {
                ++scans;
                const uint64_t fo = it->second, fs = it->first;
                const uint64_t start = (fo + align - 1) & ~(align - 1);
                if (start + req.size > fo + fs) continue;
                b.remove(fo, fs);
                if (start > fo) b.add(fo, start - fo);
                if (start + req.size < fo + fs) b.add(start + req.size, fo + fs - (start + req.size));
                a.mem = b.mem, a.offset = start, a.size = req.size, a.block = int(bi);
                used_ += req.size;
                return a;
            }
        }
        if (pass) break;
        // a new block
        Block nb;
        nb.type = type;
        for (uint64_t sz : {256ull << 20, 64ull << 20}) {
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.allocationSize = sz;
            ai.memoryTypeIndex = type;
            if (vkAllocateMemory(ctx_->device, &ai, nullptr, &nb.mem) == VK_SUCCESS) {
                nb.size = sz;
                break;
            }
            nb.mem = VK_NULL_HANDLE;
        }
        if (!nb.mem) break;
        ++blocks_made;
        nb.add(0, nb.size);
        reserved_ += nb.size;
        const auto gone = std::find_if(blocks_.begin(), blocks_.end(), [](const Block& b) { return !b.mem; });
        if (gone != blocks_.end()) *gone = std::move(nb);  // (a block's place: its images name it)
        else blocks_.push_back(std::move(nb));
    }
    return dedicated();
}

void GpuMemory::poll() {
    if (video.room() >= Room::Over)
        for (Block& b : blocks_)
            if (b.mem && b.free.size() == 1 && b.free.begin()->second == b.size) {
                vkFreeMemory(ctx_->device, b.mem, nullptr);
                reserved_ -= b.size;
                b = Block{};
            }
    video.update(reserved_ + dedicated_, reserved_ + dedicated_ - used_);
}

void GpuMemory::free(Alloc& a) {
    if (!a.mem) return;
    used_ -= a.size;
    if (a.block < 0) {
        vkFreeMemory(ctx_->device, a.mem, nullptr);
        dedicated_ -= a.size;
    } else {
        auto& blk = blocks_[size_t(a.block)];
        auto& fr = blk.free;
        uint64_t off = a.offset, size = a.size;
        auto next = fr.lower_bound(off);
        if (next != fr.end() && next->first == off + size) {  // merge with the following range
            const uint64_t no = next->first, ns = next->second;
            size += ns;
            blk.remove(no, ns);
        }
        next = fr.lower_bound(off);
        if (next != fr.begin()) {  // and the preceding one
            auto prev = std::prev(next);
            if (prev->first + prev->second == off) {
                const uint64_t po = prev->first, ps = prev->second;
                off = po, size += ps;
                blk.remove(po, ps);
            }
        }
        blk.add(off, size);
    }
    a = Alloc{};
}

}  // namespace d1::nb
