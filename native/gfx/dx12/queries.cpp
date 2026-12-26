#include "context.h"
#include "device_lists.h"

namespace d1::dx12 {
// Each frame owns a query heap and its GPU predicate and CPU readback
// buffers. A slot is reserved at query begin, never looked up by address.
void Device::create_queries(Frame& f) {
    auto& q = f.queries;
    D3D12_QUERY_HEAP_DESC heap{D3D12_QUERY_HEAP_TYPE_OCCLUSION, query_count, 0};
    check(gpu->CreateQueryHeap(&heap, IID_PPV_ARGS(&q.heap)));
    q.readback = buffer(query_count * sizeof(uint64_t), D3D12_HEAP_TYPE_READBACK);
    auto desc = q.readback.resource->GetDesc();
    D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
    check(gpu->CreateCommittedResource(&local, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                       nullptr, IID_PPV_ARGS(&q.predicate)));
}
void Device::query(Commands& c, bool end, UINT& ticket, NativeQueryResult output) {
    auto& q = frames[current].queries;
    if (c.predicating) throw std::logic_error("DX12 query within predicate");
    if (!end) {
        if (c.query) throw std::logic_error("nested DX12 queries");
        const UINT slot = q.used.fetch_add(1, std::memory_order_relaxed);
        if (slot >= query_count) throw std::overflow_error("too many DX12 queries");
        q.results[slot] = output;
        ticket = c.query = query_token(batch.generation_id(), slot);
        c.list->BeginQuery(q.heap.Get(), D3D12_QUERY_TYPE_OCCLUSION, slot);
    } else {
        if (!ticket || c.query != ticket) throw std::logic_error("mismatched DX12 query end");
        const UINT slot = query_slot(batch.generation_id(), ticket);
        c.list->EndQuery(q.heap.Get(), D3D12_QUERY_TYPE_OCCLUSION, slot);
        c.list->ResolveQueryData(q.heap.Get(), D3D12_QUERY_TYPE_OCCLUSION, slot, 1, q.predicate.Get(), slot * 8);
        c.query = 0;
    }
}
void Device::predicate(Commands& c, UINT ticket, bool visible, bool end) {
    if (c.query || c.predicating != end) throw std::logic_error("unbalanced DX12 predicate");
    auto& q = frames[current].queries;
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {q.predicate.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PREDICATION};
    if (end) {
        c.list->SetPredication(nullptr, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        c.list->ResourceBarrier(1, &b);
    } else {
        const UINT slot = query_slot(batch.generation_id(), ticket);
        if (slot >= q.used.load(std::memory_order_acquire)) throw std::logic_error("unissued DX12 query");
        c.list->ResourceBarrier(1, &b);
        c.list->SetPredication(q.predicate.Get(), slot * 8,
            visible ? D3D12_PREDICATION_OP_EQUAL_ZERO : D3D12_PREDICATION_OP_NOT_EQUAL_ZERO);
    }
    c.predicating = !end;
}
void Device::read_queries(Frame& f) {
    auto& q = f.queries;
    const UINT n = q.used.load(std::memory_order_acquire);
    if (!n) return;
    if (n > query_count) throw std::overflow_error("bad DX12 query count");
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {q.predicate.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE};
    f.tail->ResourceBarrier(1, &b);
    f.tail->CopyBufferRegion(q.readback.resource.Get(), 0, q.predicate.Get(), 0, n * 8);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    f.tail->ResourceBarrier(1, &b);
}
// Both back-buffer reuse and the completion thread can arrive first. Only
// one may publish a result, and only for the corresponding fence serial.
void Device::publish_queries(UINT index, UINT64 serial) {
    auto& q = frames[index].queries;
    std::lock_guard guard(q.lock);
    if (!serial || q.serial != serial) return;
    auto n = q.used.load(std::memory_order_relaxed);
    if (n) {
        D3D12_RANGE range{0, n * 8};
        void* p;
        check(q.readback.resource->Map(0, &range, &p));
        for (UINT i = 0; i < n; ++i) {
            const auto& r = q.results[i];
            if (r.publish) r.publish(r.address, r.mapping, static_cast<const uint64_t*>(p)[i]);
        }
        D3D12_RANGE none{};
        q.readback.resource->Unmap(0, &none);
    }
    for (auto& read : frames[index].reads) read.publish();
    frames[index].reads.clear();
    q.serial = 0;
}
}

namespace d1 {
void native_occlusion_counters(uint64_t dev, bool end, uint32_t& ticket, NativeQueryResult result) {
    auto& c = dx12::Context::current(dev);
    c.device.query(c.commands(), end, ticket, result);
}
void native_predicate_begin(uint64_t dev, uint32_t ticket, bool visible) {
    auto& c = dx12::Context::current(dev);
    c.device.predicate(c.commands(), ticket, visible, false);
}
void native_predicate_end(uint64_t dev) {
    auto& c = dx12::Context::current(dev);
    c.device.predicate(c.commands(), 0, false, true);
}
}
