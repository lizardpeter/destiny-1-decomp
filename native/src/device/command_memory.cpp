// The memory the engine's contexts write constants into (read by the GPU where it is), and its command-buffer manager.
#include "device.h"

namespace d1 {

namespace nd {
static void* ctx_alloc_at(int c, uint32_t bytes, uint32_t align_log2);
static void bind_constants_at(int c, nb::ContextState& cx, uint32_t stage, uint32_t slot, uint64_t addr, uint32_t bytes);

}  // namespace nd

static uint64_t r_alloc_constants(uint64_t dev, uint32_t stage, uint32_t slot, uint32_t bytes) {
    // The original body only allocates aligned storage, constructs a
    // constant descriptor and calls the already-native binding entry.
    nb::ContextState& cx=nb::context(dev);
    const uint64_t ctx=cx.engine_context;
    const int c=ctx==dev+0x60||ctx==dev+0xEC0?nd::index_of(cx,dev):nd::ctx_of_cb(ctx);
    const uint64_t p=uint64_t(nd::ctx_alloc_at(c,bytes,4));
    if(!p){log("nd: native constant allocation failed (%u bytes)",bytes);std::abort();}
    // (the original builds a V#: stride 16, (bytes + 15) / 16 records)
    if (c >= 0) nd::bind_constants_at(c, c == cx.index ? cx : nb::context(nd::dev_addr(c)), stage, slot, p, (bytes + 15) & ~15u);
    const int s = nr::gnm_stage_index(stage);
    if (!ctx && s >= 0 && slot < 16) cx.bound.cb[s][slot] = {p, bytes};  // (bind_constants binds it on a context)
    return p;
}

namespace nd {

static uint32_t cbm_sample(uint64_t cbm){
    return __atomic_load_n(reinterpret_cast<uint32_t*>(field<uint64_t>(cbm,0x20)),__ATOMIC_ACQUIRE);
}

static void cbm_require(uint64_t cbm){
    if(!g_cbm_pool||cbm!=g_cbm_manager){log("nd: invalid native CBM manager");std::abort();}
}

// The retail CBM still owns chunk indices and list fence bookkeeping.
// Replace its two GPU memory allocations with ordinary PC host memory.
D1_SYSV void h_cbm_init(uint64_t cbm,uint32_t bytes){
    using namespace ng::cbm;
    const auto l=layout(bytes,os::granularity());
    if(!l.bytes||field<uint64_t>(cbm,0)||field<uint64_t>(cbm,0x30)){
        log("nd: invalid or repeated native CBM initialization");std::abort();
    }
    void* memory=nullptr;
    for(uint64_t hint:{0xA80000000ull,0xA00000000ull,0x980000000ull,0x900000000ull}){
        void* p=os::alloc(hint,l.bytes,os::kRead|os::kWrite,false);
        if(p&&uint64_t(p)<(1ull<<40)-l.bytes){memory=p;break;}
        if(p)os::release(p,l.bytes);
    }
    if(!memory){log("nd: native CBM backing allocation failed");std::abort();}
    const uint64_t base=uint64_t(memory);
    register_native_host_region(base,l.bytes);
    {
        if(g_cbm_pool){log("nd: duplicate native CBM pool");std::abort();}
        g_cbm_manager=cbm;g_cbm_base=base;
        g_cbm_pool=std::make_unique<Pool>(uint32_t(bytes/chunk_bytes),field<uint32_t>(cbm,0x1c));
        for(uint32_t i=0;i<slot_count;++i){g_cbm_table[i*2]=0;g_cbm_table[i*2+1]=invalid_chain;}
        put_field(cbm,0,uint64_t(g_cbm_table.data()));
        put_field(cbm,8,uint64_t(0));put_field(cbm,0x18,uint32_t(0));
        put_field(cbm,0x20,base+l.label);put_field(cbm,0x30,uint64_t(0));
        put_field(base,l.label,uint32_t(field<uint32_t>(cbm,0x1c)-1));
        log("nd: native CBM owns %u chunks and all 512 completion slots",uint32_t(bytes/chunk_bytes));
        return;
    }
}

D1_SYSV bool h_cbm_retire(uint64_t cbm){
    cbm_require(cbm);
    return g_cbm_pool->retire(cbm_sample(cbm),[&](uint32_t slot,uint32_t head){
        g_cbm_table[slot*2]=0;g_cbm_table[slot*2+1]=ng::cbm::invalid_chain;
        put_field(cbm,8,head);
    });
}

D1_SYSV void h_cbm_wait(uint64_t cbm){
    cbm_require(cbm);
    while(!g_cbm_pool->empty()&&!h_cbm_retire(cbm))os::sleep_us(30);
}

D1_SYSV void h_cbm_reclaim(uint64_t cbm){
    while(h_cbm_retire(cbm)){}
}

D1_SYSV uint64_t h_cbm_reserve(uint64_t cbm){
    cbm_require(cbm);
    for(;;){
        auto r=g_cbm_pool->reserve([&](ng::cbm::Pool::Reservation r,uint32_t tail,uint32_t seq){
            g_cbm_table[r.slot*2]=ng::cbm::open_value(r.seq);
            g_cbm_table[r.slot*2+1]=ng::cbm::invalid_chain;
            put_field(cbm,0x1c,seq);put_field(cbm,0xc,tail);
        });
        if(r.slot!=UINT32_MAX)return r.slot;
        h_cbm_wait(cbm);
    }
}

D1_SYSV uint64_t h_cbm_chunk(uint64_t cbm,uint32_t bytes,uint32_t alignment,uint64_t rec){
    cbm_require(cbm);
    // All recovered callers request a full 512 KiB chunk, aligned to 128.
    if(bytes!=ng::cbm::chunk_bytes||alignment!=0x80||!rec){
        log("nd: unsupported native CBM allocation (%u, %u)",bytes,alignment);std::abort();
    }
    const uint32_t slot=field<uint32_t>(rec,0x1c);
    if(slot>=ng::cbm::slot_count)std::abort();
    for(uint32_t retry=0;;++retry){
        const auto id=g_cbm_pool->allocate(slot,[&](uint32_t id,uint32_t count){
            // The first 24 bytes retain the original full-chunk allocation
            // bookkeeping. The actual free-list links live in the native pool.
            put_field(rec,8,id);
            if(count==1)put_field(rec,12,id);
            put_field(rec,16,uint32_t(count*ng::cbm::chunk_bytes));
        });
        if(id==ng::cbm::Pool::invalid_slot){log("nd: native CBM allocation on a non-open slot");std::abort();}
        if(id!=ng::cbm::Pool::exhausted)return g_cbm_base+uint64_t(id)*ng::cbm::chunk_bytes;
        if(retry==1500000){log("nd: native CBM exhausted");std::abort();}
        if(!h_cbm_retire(cbm))os::sleep_us(10);
    }
}

D1_SYSV void h_cbm_close(uint64_t cbm,uint32_t emit,uint32_t index,uint64_t rec,uint64_t gfx){
    cbm_require(cbm);
    uint32_t sequence=0;
    if(!g_cbm_pool->close(index,[&](uint32_t seq,uint32_t last){
        sequence=seq;g_cbm_table[index*2+1]=last;g_cbm_table[index*2]=seq;
    })){log("nd: native CBM close without reservation");std::abort();}
    if(!rec||field<uint32_t>(rec,0x1c)!=index){log("nd: native CBM record/slot mismatch");std::abort();}
    if(emit==1){
        nd::ctx_eop_label(gfx,field<uint64_t>(cbm,0x20),1,sequence,false);
    }
}

D1_SYSV void h_cbm_tick(uint64_t cbm){
    h_cbm_reclaim(cbm);put_field(cbm,0x14,uint32_t(1));
}

D1_SYSV uint32_t h_cbm_block_size(uint64_t cbm){
    cbm_require(cbm);return uint32_t(ng::cbm::chunk_bytes);
}

D1_SYSV void h_cbm_destroy(uint64_t cbm){
    if(!g_cbm_pool)return;
    cbm_require(cbm);
    while(!g_cbm_pool->empty())h_cbm_wait(cbm);
    put_field(cbm,0,uint64_t(0));put_field(cbm,0x30,uint64_t(0));
    g_cbm_pool.reset();g_cbm_base=g_cbm_manager=0;
    // As with the backing-only mode, the mapped bytes are not recycled
    // during this process; delayed completion writes retain their identity.
}

bool arena_init() {
    for (uint64_t at : {0xF80000000ull, 0xF00000000ull, 0xE80000000ull, 0xE00000000ull, 0xD00000000ull}) {
        void* p = os::alloc(at, kArenaReserve, os::kRead | os::kWrite, true);
        if (p == reinterpret_cast<void*>(at)) { g_arena = static_cast<uint8_t*>(p); break; }
        if (p) os::release(p, kArenaReserve);
    }
    if (!g_arena) { log("nd: no command-buffer arena below 1 TiB"); return false; }
    g_arena_size = ng::constant_memory(g_arena, kArenaReserve) / kArenaChunk * kArenaChunk;
    if (!g_arena_size) { log("nd: the GPU cannot read the command-buffer arena"); return false; }
    register_native_host_region(uint64_t(g_arena), g_arena_size);
    for (uint32_t i = uint32_t(g_arena_size / kArenaChunk); i-- > 0;) g_arena_free.push_back(i);
    log("nd: command-buffer arena at %p (%llu MiB, GPU-visible)", (void*)g_arena, (unsigned long long)(g_arena_size >> 20));
    return true;
}

static uint8_t* arena_chunk() {
    std::lock_guard lk(g_arena_m);
    if (g_arena_free.empty()) {
        static bool once = false;
        if (!once) once = true, log("nd: the command-buffer arena is exhausted (%llu MiB)", (unsigned long long)(g_arena_size >> 20));
        return nullptr;
    }
    const uint32_t i = g_arena_free.back();
    g_arena_free.pop_back();
    return g_arena + uint64_t(i) * kArenaChunk;
}

static void arena_free(uint8_t* p) {
    std::lock_guard lk(g_arena_m);
    g_arena_free.push_back(uint32_t(uint64_t(p - g_arena) / kArenaChunk));
}
static void* ctx_alloc(uint64_t cb, uint32_t bytes, uint32_t align_log2) { return ctx_alloc_at(ctx_of_cb(cb), bytes, align_log2); }

static void* ctx_alloc_at(int c, uint32_t bytes, uint32_t align_log2) {
    // (at least the GPU's uniform-buffer alignment: the GPU binds the constants where the engine wrote them)
    const uint64_t align = std::max<uint64_t>(uint64_t(1) << std::min(align_log2, 12u), ng::constant_alignment());
    List* l = list_of(c);
    const size_t need = size_t(bytes) + align;
    if (need > kArenaChunk) return nullptr;
    if (!l) {
        std::lock_guard lk(g_global_alloc_m);
        static uint8_t* cur = nullptr;
        static size_t used = 0;
        if (!cur || used + need > kArenaChunk) {
            uint8_t* ch = arena_chunk();
            if (!ch) return nullptr;
            g_global_alloc.push_back(ch), cur = ch, used = 0;
        }
        const uint64_t p = (uint64_t(cur) + used + align - 1) & ~(align - 1);
        used = size_t(p - uint64_t(cur)) + bytes;
        return reinterpret_cast<void*>(p);
    }
    if (l->chunks.empty() || l->used + need > kArenaChunk) {
        uint8_t* ch = arena_chunk();
        if (!ch) return nullptr;
        l->chunks.push_back(ch);
        l->used = 0;
    }
    const uint64_t base = uint64_t(l->chunks.back());
    const uint64_t p = (base + l->used + align - 1) & ~(align - 1);
    l->used = size_t(p - base) + bytes;
    return reinterpret_cast<void*>(p);
}

// A constant buffer bound on a context (the engine's own calls: native_bind_constants). addr 0: unbound.
static void bind_constants_at(int c, nb::ContextState& cx, uint32_t stage, uint32_t slot, uint64_t addr, uint32_t bytes) {
    const int s = nr::gnm_stage_index(stage);
    if (s < 0 || slot >= 16) return;
    const ng::Bound::Cb cbv = addr ? ng::Bound::Cb{addr, std::min<uint32_t>(bytes, 1u << 20)} : ng::Bound::Cb{};
    // (the device context's draw reads it from now on)
    ng::Bound::Cb& was = cx.bound.cb[s][slot];
    g_ctx_cb[c][s][slot] = cbv;
    if (was.addr == cbv.addr && was.size == cbv.size) return;
    was = cbv;
    if (const List* l = g_ctx[c].cur.load(std::memory_order_relaxed); l && l->rec) ng::recording_bind(l->rec, ng::kBindConstants, 1u << (s * 16 + slot));
}

static void bind_constants(uint64_t ctx, uint32_t stage, uint32_t slot, uint64_t addr, uint32_t bytes) {
    if (const int c = ctx_of_cb(ctx); c >= 0) bind_constants_at(c, nb::context(dev_addr(c)), stage, slot, addr, bytes);
}

void retire_chunks(std::vector<uint8_t*>&& cs) {
    const uint64_t now = ng::record_serial();
    std::lock_guard lk(g_retired_m);
    auto inherited = [](uint8_t* chunk) {
        const uint64_t base = uint64_t(chunk);
        auto in = [&](const ng::Bound::Cb& cb) { return cb.addr >= base && cb.addr - base < kArenaChunk; };
        for (int c = 0; c < kMaxCtx; ++c)
            for (int s = 0; s < ng::kStages; ++s)
                for (int i = 0; i < 16; ++i)
                    if (in(g_ctx_cb[c][s][i])) return true;
        std::lock_guard lk(g_snap_cb_m);
        for (const auto& [view, cbs] : g_snap_cb)
            for (const ng::Bound::Cb& cb : cbs)
                if (in(cb)) return true;
        return false;
    };
    std::vector<uint8_t*> still_bound;
    for (auto it = g_retired.begin(); it != g_retired.end();) {
        if (!ng::records_done(it->first)) break;
        auto& chunks = it->second;
        for (size_t i = 0; i < chunks.size();) {
            if (inherited(chunks[i])) { still_bound.push_back(chunks[i]); ++i; continue; }
            arena_free(chunks[i]);
            chunks[i] = chunks.back();
            chunks.pop_back();
        }
        // (the still-bound ones are released again below, at the current serial)
        it = g_retired.erase(it);
    }
    for (uint8_t* c : still_bound) cs.push_back(c);
    if (!cs.empty()) g_retired.emplace_back(now, std::move(cs));
}

}  // namespace nd

void* native_alloc_constants_raw(uint64_t device, uint32_t bytes, uint32_t align_log2) {
    return nd::ctx_alloc(field<uint64_t>(device, 0x50), bytes, align_log2);
}

void native_bind_constants(uint64_t device, uint32_t stage, uint32_t slot, const void* addr, uint32_t bytes) {
    nd::bind_constants(field<uint64_t>(device, 0x50), stage, slot, uint64_t(addr), bytes);
}

nb::LatchRow* native_latch_rows(uint64_t device, uint32_t scene, uint32_t n, const float* const* addresses) {
    ng::ListRecording* const list = nd_recording(nb::context(device), device);
    return list ? nb::camera_latch().rows(scene, list, n, addresses) : nullptr;
}

uint64_t native_alloc_constants(uint64_t device, uint32_t stage, uint32_t slot, uint32_t bytes) {
    return r_alloc_constants(device, stage, slot, bytes);
}

}  // namespace d1
