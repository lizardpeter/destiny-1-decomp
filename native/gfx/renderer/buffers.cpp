// Vertex and index buffers.
#include "renderer.h"

namespace d1::ng {

bool Renderer::geo_alloc(uint64_t size, int& block, uint64_t& off, bool device_local) {
    std::lock_guard lk(geo_block_m);
    size = (size + 255) & ~255ull;
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t b = 0; b < geo_blocks.size(); ++b)
            if (geo_blocks[b].device_local == device_local)
            for (auto it = geo_blocks[b].free.begin(); it != geo_blocks[b].free.end(); ++it)
                if (it->second >= size) {
                    block = int(b), off = it->first;
                    const uint64_t rest = it->second - size;
                    geo_blocks[b].free.erase(it);
                    if (rest) geo_blocks[b].free[off + size] = rest;
                    geo_bytes += size;
                    if (lt_on) {
                        std::lock_guard l(lt_m);
                        if (lt_live.size() <= b) lt_live.resize(b + 1);
                        lt_live[b][off] = size;
                    }
                    return true;
                }
        static const size_t max_blocks = [] {
            const char* v = std::getenv("D1_NG_GEO_MB");  // geometry cache budget (default 1 GiB)
            return size_t(std::clamp<long long>((v ? std::atoll(v) : 1024) / 64, 1, kMaxGeoBlocks));
        }();
        if (geo_blocks.capacity() < max_blocks) geo_blocks.reserve(max_blocks);  // (first call, before any reader)
        if (pass || geo_blocks.size() >= max_blocks) return false;
        // Preserve at least half of the budget for CPU-written/dynamic geometry.
        // The device-local pool does not consume a BAR mapping.
        if (device_local && size_t(std::count_if(geo_blocks.begin(), geo_blocks.end(),
                [](const GeoBlock& b) { return b.device_local; })) >= max_blocks / 2) return false;
        GeoBlock nb;
        nb.device_local = device_local;
        constexpr VkBufferUsageFlags usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        if (device_local)
            nb.buf = make_native_buffer(64ull << 20, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, false);
        else
            nb.buf = make_buffer(64ull << 20, usage, true, true);
        if (!nb.buf.buf || (!device_local && !nb.buf.map)) return false;
        nb.free[0] = nb.buf.size;
        block_buffer[geo_blocks.size()].store(nb.buf.buf, std::memory_order_release);
        geo_blocks.push_back(std::move(nb));
        geo_published.store(geo_blocks.size(), std::memory_order_release);
    }
    return false;
}

uint32_t Renderer::buffer_new(uint64_t object) {
    uint32_t id;
    if (buf_free.empty() && bufs.size() >= kMaxBuffers) { log("native renderer: BLOCKER: more than %u engine buffers", kMaxBuffers); std::abort(); }
    if (buf_free.empty()) id = uint32_t(bufs.size()), bufs.emplace_back();
    else id = buf_free.back(), buf_free.pop_back();
    bufs[id] = NativeBuffer{}, bufs[id].object = object, bufs[id].live = true;
    return id;
}

void Renderer::buffer_end(uint32_t id) {
    NativeBuffer& e = bufs[id];
    if (e.block >= 0) buffer_memory_end(e);
    e = NativeBuffer{};
    place(id);
    buf_free.push_back(id), ++nbuf_retired;
    nbuf_gen.fetch_add(1, std::memory_order_release);
}

// New memory for a vertex buffer the engine writes: at its creation (no reference yet: a new buffer, whose
// reference the object keeps), then at each lock; the old allocation retires once the GPU has read it.
void* Renderer::dynamic_buffer_memory(uint64_t object, uint32_t& ref, uint64_t bytes) {
    if (!bytes) return nullptr;
    int block = -1;
    uint64_t off = 0;
    if (!geo_alloc(bytes, block, off, false)) {
        if (dyn_failed++ < 10)
            log("native renderer: BLOCKER: no host-visible geometry memory left for an engine-written vertex buffer (%llu bytes); "
                "it keeps its current memory", (unsigned long long)bytes);
        return nullptr;
    }
    {
        std::unique_lock w(nbuf_mu);
        uint32_t id = buffer_id(ref, object);
        if (!id) id = buffer_new(object);
        NativeBuffer& e = bufs[id];
        if (e.block >= 0) buffer_memory_end(e);
        e.block = block, e.off = off, e.size = bytes, e.dynamic = true;
        place(id);
        ref = kBufferRef | id;
    }
    // (a live draw keeps its streams' addresses: they are read again after this)
    nbuf_gen.fetch_add(1, std::memory_order_release);
    ++dyn_allocs;
    dyn_bytes += bytes;
    return geo_blocks[size_t(block)].buf.map + off;
}

// The engine freed a buffer's object (tag_object_free).
void Renderer::buffer_free(uint32_t ref, uint64_t object) {
    std::unique_lock w(nbuf_mu);
    if (const uint32_t id = buffer_id(ref, object)) buffer_end(id);
}

void Renderer::lt_ref(VkBuffer b, uint64_t offset) {
    if (!lt_on || !b || rc().cur == UINT32_MAX) return;
    int block = -1;
    for (size_t i = 0; i < geo_blocks.size(); ++i)
        if (geo_blocks[i].buf.buf == b) { block = int(i); break; }
    if (block < 0) return;  // (not a geometry block: the ring, inline data)
    std::lock_guard l(lt_m);
    ++lt_refs_n;
    const auto& live = lt_live.size() > size_t(block) ? lt_live[size_t(block)] : std::map<uint64_t, uint64_t>{};
    auto it = live.upper_bound(offset);
    if (it == live.begin() || (--it, offset >= it->first + it->second)) {
        if (lt_stale++ < 20)
            log("native renderer: LIFETIME: a draw binds geometry block %d offset %#llx, which is not allocated (freed or never)",
                block, (unsigned long long)offset);
        return;
    }
    subs[rc().cur].lt_refs.push_back(uint64_t(block) << 40 | it->first);
}

void Renderer::geo_free_now(int block, uint64_t off, uint64_t size) {
    if (lt_on) {
        std::lock_guard l(lt_m);
        if (lt_live.size() > size_t(block)) lt_live[size_t(block)].erase(off);
        const uint64_t key = uint64_t(block) << 40 | off;
        for (size_t i = 0; i < subs.size(); ++i) {
            const Sub& sb = subs[i];
            if (sb.state == Sub::Idle) continue;
            if (std::find(sb.lt_refs.begin(), sb.lt_refs.end(), key) != sb.lt_refs.end() && lt_early++ < 20)
                log("native renderer: LIFETIME: geometry block %d offset %#llx freed while submission slot %zu (state %d, recording %llu) still uses it",
                    block, (unsigned long long)off, i, int(sb.state), (unsigned long long)sb.submit_no);
        }
    }
    std::lock_guard lk(geo_block_m);
    size = (size + 255) & ~255ull;
    geo_bytes -= size;
    auto& fr = geo_blocks[size_t(block)].free;
    auto next = fr.lower_bound(off);
    if (next != fr.end() && next->first == off + size) {
        size += next->second;
        next = fr.erase(next);
    }
    if (next != fr.begin()) {
        auto prev = std::prev(next);
        if (prev->first + prev->second == off) {
            off = prev->first, size += prev->second;
            fr.erase(prev);
        }
    }
    fr[off] = size;
}

// After the submissions that may read the region have completed.
void Renderer::geo_free_later(int block, uint64_t off, uint64_t size) {
    std::lock_guard lk(grave_m);
    grave.push_back({submit_seq.load(), nullptr, {uint64_t(block), off, size}});
}

// An engine buffer was bound (the engine has finished loading it) or re-pointed: its native buffer, made here
// with the bytes it hands over. The same resource bound again, or moved, keeps it.
// Returns the reference the object keeps.
uint32_t Renderer::engine_buffer_bind(uint32_t ref, uint64_t object, uint32_t handle, uint64_t base, uint64_t size) {
    if (!ntex_on || handle == UINT32_MAX || base < 0x10000 || !size || size >= (64ull << 20)) return ref;
    ++nbuf_events;
    {
        std::shared_lock r(nbuf_mu);
        if (const uint32_t id = buffer_id(ref, object))
            if (bufs[id].dynamic || (bufs[id].handle == handle && bufs[id].size == size)) { ++nbuf_moves; return ref; }
    }
    const uint64_t t0 = now_ns();
    int block = -1;
    uint64_t off = 0;
    if (!guest_readable_range(base, size) || !geo_alloc(size, block, off, true)) {
        if (nbuf_rejected++ < 8)
            log("native renderer: BLOCKER: a buffer the engine loaded (object %#llx, %llu bytes at %#llx) has no native buffer: %s",
                (unsigned long long)object, (unsigned long long)size, (unsigned long long)base, block < 0 ? "not readable, or no geometry memory left" : "");
        return ref;
    }
    if (!buffer_copy(block, off, reinterpret_cast<const uint8_t*>(base), size)) {
        geo_free_now(block, off, size);
        ++nbuf_rejected;
        return ref;
    }
    std::unique_lock w(nbuf_mu);
    uint32_t id = buffer_id(ref, object);
    if (!id) id = buffer_new(object);
    NativeBuffer& e = bufs[id];
    if (e.block >= 0) buffer_memory_end(e);
    e.block = block, e.off = off, e.size = size, e.handle = handle;
    const int32_t hi = int32_t(handle) >> 13;
    e.pool = uint32_t(hi) & (uint32_t(hi) >> 18 | 0x3FF);  // (the handle's pool: its package's)
    place(id);
    nbuf_gen.fetch_add(1, std::memory_order_release);
    nbuf_ns += now_ns() - t0;
    return kBufferRef | id;
}

// A loaded buffer's bytes, on their way to its device-local memory: written to a staging page in the engine's call,
// copied on the GPU ahead of the next lists submitted (record_buffer_copies), so ahead of every draw that can name it.
bool Renderer::buffer_copy(int block, uint64_t off, const uint8_t* bytes, uint64_t size) {
    std::lock_guard lk(buf_copy_m);
    StagingSpan span;
    if (!buf_pages.empty()) span = staging_span(buf_pages.back().size, buf_page_used, size);
    if (!span.valid) {
        Buffer page = make_native_buffer(staging_page_size(size), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0, true);
        if (!page.map) return false;
        span = staging_span(page.size, 0, size);
        buf_pages.push_back(page);
    }
    buf_page_used = span.offset + span.size;
    uint8_t* const to = buf_pages.back().map + span.offset;
    std::memcpy(to, bytes, size);
    std::memset(to + size, 0, span.size - size);
    buf_copies.push_back({buf_pages.back().buf, block, {span.offset, off, span.size}});
    ++nbuf_uploads, nbuf_bytes += size;
    return true;
}

// A buffer's memory ends: a copy into it that was not recorded yet with it (the memory may be another's by then).
void Renderer::buffer_memory_end(NativeBuffer& e) {
    if (!e.dynamic) {
        std::lock_guard lk(buf_copy_m);
        std::erase_if(buf_copies, [&](const BufferCopy& c) { return c.block == e.block && c.region.dstOffset == e.off; });
    }
    geo_free_later(e.block, e.off, e.size);
}

// The copies of the buffers loaded since the last submission, into the upload slot, which is submitted next.
void Renderer::record_buffer_copies() {
    std::lock_guard lk(buf_copy_m);
    if (buf_pages.empty()) return;
    Recorder* const prev = upload_list();
    if (rc().cur != UINT32_MAX) {  // (always: begin_record keeps a slot for it)
        for (const BufferCopy& c : buf_copies) vkCmdCopyBuffer(rc().cmd, c.from, geo_blocks[size_t(c.block)].buf.buf, 1, &c.region);
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                           VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(rc().cmd, &di);
        auto& staging = subs[rc().cur].staging;  // (the pages end when the GPU has copied them)
        staging.insert(staging.end(), buf_pages.begin(), buf_pages.end());
        buf_pages.clear(), buf_copies.clear(), buf_page_used = 0;
    }
    tr = prev;
}

// The engine released a package's pool: its buffers' allocations end (the GPU's last reads first).
void Renderer::engine_buffers_released(uint32_t pool) {
    std::unique_lock w(nbuf_mu);
    for (uint32_t id = 1; id < bufs.size(); ++id)
        if (bufs[id].live && !bufs[id].dynamic && bufs[id].pool == pool) buffer_end(id);
}

// Where the native buffer an engine object names is.
bool Renderer::native_buffer(BufferUse& b) {
    if (!b.object) return false;
    const uint32_t id = b.ref & 0xFFFFFF;
    if ((b.ref & 0xFF000000u) != kBufferRef || id >= kMaxBuffers) { ++nbuf_unowned; return false; }
    const uint64_t at = places[id].at.load(std::memory_order_acquire);
    if (!at || places[id].object.load(std::memory_order_relaxed) != b.object) { ++nbuf_unowned; return false; }
    b.buffer = uint64_t(block_buffer[(at >> 40) - 1].load(std::memory_order_acquire)), b.at = at & 0xFFFFFFFFFFull;
    return true;
}

}  // namespace d1::ng
