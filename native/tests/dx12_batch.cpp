#include "../gfx/dx12/batch.h"
#include "../gfx/dx12/latch.h"
#include "../src/frame_line.h"
#include "../gfx/dx12/texture.h"
#include "../src/native_query_result.h"
#include "../gfx/dx12/primitives.h"
#include <algorithm>
#include <barrier>
#include <cstdio>
#include <thread>
#include <vector>

using namespace d1::dx12;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failed at %d: %s\n", __LINE__, #x); return 1; } } while (0)
template<class F> static bool refused(F f) {
    try { f(); } catch (const std::exception&) { return true; }
    return false;
}

int main() {
    {
        CameraScenes scenes;
        CameraRows rows;
        alignas(16) float constants[12] = {};
        rows.track(reinterpret_cast<unsigned char*>(constants), 32);
        const float* valid[] = {constants + 4, constants};
        const float* invalid[] = {constants, constants + 8};
        const float* unaligned[] = {constants + 1};
        const auto ticket = scenes.add({{INT32_MAX, 7}, {1, 1}, {-2,-2}, {2,2}});
        CHECK(!rows.reserve(scenes, ticket, 2, invalid));
        CHECK(!rows.reserve(scenes, ticket, 1, unaligned));
        auto* pair = rows.reserve(scenes, ticket, 2, valid);
        CHECK(pair);
        for (int j = 0; j < 6; ++j) pair[0].c[j][0] = float(j + 1);
        pair[1].c[1][3] = 3;
        rows.apply(scenes, INT32_MAX, 7);
        CHECK(constants[4] == 0);
        // Decided once a scene: all its lists turn alike.
        rows.apply(scenes, INT32_MIN, 2);
        CHECK(constants[4] == 0);
        scenes.reset(), rows.reset();
        rows.track(reinterpret_cast<unsigned char*>(constants), 32);
        const auto second = scenes.add({{INT32_MAX, 7}, {1, 1}, {-2,-2}, {2,2}});
        pair = rows.reserve(scenes, second, 2, valid);
        CHECK(pair);
        for (int j = 0; j < 6; ++j) pair[0].c[j][0] = float(j + 1);
        pair[1].c[1][3] = 3;
        rows.apply(scenes, INT32_MIN, 2);
        // Yaw wraps to +1. Pitch clamps to -2.
        CHECK(constants[4] == 1 + 2 - 6 + 4 + 20 - 12);
        CHECK(constants[3] == 3 && constants[8] == 0);
        scenes.reset();
        CHECK(!rows.reserve(scenes, ticket, 1, valid));
        rows.apply(scenes, 2, 7);
        CHECK(constants[3] == 3);
        rows.reset();
        CHECK(!rows.reserve(scenes, scenes.add({}), 1, valid));
    }
    {
        d1::frame_latency::FrameLine line;
        static double clock = 0;
        const auto now = [] { return clock; };
        line.handed(1), line.finished(line.submitted(), 2); // boot present
        for (unsigned i = 1; i <= 12; ++i) {
            const double at = 10.0 * i;
            line.start(at);
            line.ready(at + 1);
            line.ready(at + 2);
            clock = at + 2;
            line.handed(at + 3);
            const auto frame = line.submitted();
            CHECK(frame.number == i && frame.ready == at + 1);
            clock = at + 3;
            // one on the GPU since at + 1 for 7 ms, the CPU's 1, the reserve
            if (i == 12) CHECK(line.wait(now, false, 0) > 3.6 && line.wait(now, false, 0) < 3.8);
            line.finished(frame, at + 8);
            clock = at + 8;
            CHECK(line.wait(now, true, 0) == 0);
        }
        {   // one on the GPU, one ready behind it: no other
            d1::frame_latency::FrameLine two;
            two.start(1), two.ready(2), two.handed(3);
            const auto drawn = two.submitted();
            two.start(4), two.ready(5);
            CHECK(two.wait(now, true, 0) > 0);
            two.finished(drawn, 6);
        }
        // a start that never drew does not count once the engine's stages are empty
        line.start(130), clock = 130;
        CHECK(line.wait(now, false, 0) > 0 && line.wait(now, true, 0) == 0);
        const auto summary = line.recent(129);
        CHECK(summary.any && summary.fps == 100 && summary.delay > 7.999999 && summary.delay < 8.000001 && summary.gpu > 6.999 && summary.gpu < 7.001);
    }
    Batch batch;
    TablePool pool;
    std::array<Record, Batch::capacity> records{};
    std::array<Record*, Batch::capacity> order{};
    std::array<unsigned, Batch::capacity> owners{};
    std::array<unsigned, TablePool::capacity> allocated{};
    std::array<unsigned, Batch::capacity> data{};
    Record stale{};
    CHECK(refused([&] { batch.start(33); }));
    CHECK(refused([&] { batch.claim(); }));
    batch.start(0);
    batch.take({});
    constexpr unsigned threads = 4, passes = 256;
    std::barrier sync(threads + 1);
    std::vector<std::jthread> workers;
    for (unsigned t = 0; t < threads; ++t) workers.emplace_back([&, t] {
        for (unsigned pass = 0; pass < passes; ++pass) {
            sync.arrive_and_wait();
            for (unsigned r = t; r < records.size(); r += threads) {
                const auto slot = batch.claim();
                owners[r] = slot;
                data[slot] = r + 100 * pass;
                TablePool::Cursor cursor;
                constexpr unsigned n = TablePool::capacity / Batch::capacity;
                for (unsigned i = 0; i < n; ++i) allocated[r * n + i] = cursor.acquire(pool);
                batch.close(slot, records[r]);
            }
            sync.arrive_and_wait();
        }
    });
    // Abort instead of returning into jthread destructors while a barrier is active.
    bool valid = true;
    for (unsigned pass = 0; pass < passes; ++pass) {
        pool.next.store(0);
        batch.start(Batch::capacity);
        sync.arrive_and_wait();
        sync.arrive_and_wait();
        for (unsigned i = 0; i < order.size(); ++i) order[i] = &records[(31 - i + pass) % 32];
        const auto saved = order[0];
        order[0] = order[1];
        valid &= refused([&] { batch.take(order); });
        order[0] = &stale;
        valid &= refused([&] { batch.take(order); });
        order[0] = saved;
        stale = *saved;
        const auto sequence = batch.take(order);
        valid &= refused([&] { batch.take(order); });
        for (unsigned i = 0; i < order.size(); ++i) {
            const auto r = (31 - i + pass) % 32;
            valid &= sequence[i] == owners[r] && data[sequence[i]] == r + 100 * pass;
        }
        std::sort(allocated.begin(), allocated.end());
        for (unsigned i = 0; i < allocated.size(); ++i) valid &= allocated[i] == i;
        valid &= refused([&] { TablePool::Cursor{}.acquire(pool); });
    }
    CHECK(valid);
    batch.start(1);
    CHECK(refused([&] { batch.start(1); }));
    CHECK(refused([&] { batch.take(Order(order.data(), 1)); }));
    auto slot = batch.claim();
    CHECK(refused([&] { batch.claim(); }));
    batch.close(slot, records[0]);
    order[0] = nullptr;
    CHECK(refused([&] { batch.take(Order(order.data(), 1)); }));
    order[0] = &records[0];
    CHECK(batch.take(Order(order.data(), 1))[0] == slot);
    for (uint32_t slot = 0; slot < query_count; ++slot) {
        const auto ticket = query_token(621, slot);
        CHECK(query_slot(621, ticket) == slot);
        CHECK(refused([&] { query_slot(622, ticket); }));
    }
    uint64_t counters[16]{};
    d1::publish_samples(counters, 317);
    for (int i = 0; i < 16; ++i)
        CHECK(counters[i] == ((1ull << 63) | (i == 1 ? 317 : 0)));
    std::vector<uint16_t> indices(quad_capacity * 6);
    make_quad_indices(indices);
    for (unsigned i = 0; i < indices.size(); ++i) {
        constexpr unsigned corners[] = {0, 1, 2, 0, 2, 3};
        CHECK(indices[i] == (i / 6) * 4 + corners[i % 6]);
    }
    constexpr uint32_t expected[] = {7, 14, 8, 21, 9, 9, 21, 28};
    for (uint32_t type = 0; type < 8; ++type) {
        CHECK(vertex_count(type, 7) == expected[type]);
        CHECK(!vertex_count(type, 0));
    }
    CHECK(assembly(0, false, false) == Assembly::Points);
    CHECK(assembly(2, false, true) == Assembly::Lines);
    CHECK(assembly(2, true, false) == Assembly::Lines16);
    CHECK(assembly(5, true, true) == Assembly::Triangles32);
    CHECK(assembly(5, true, false) == Assembly::Triangles16);
    CHECK(assembly(7, true, true) == Assembly::Triangles);
    CHECK(refused([] { assembly(8, false, false); }));
    check_triangle_patch(3, true, 1, 4);
    check_triangle_patch(6, false, 0, 0);
    CHECK(refused([] { check_triangle_patch(4, false, 0, 0); }));
    CHECK(refused([] { check_triangle_patch(3, true, UINT32_MAX, 4); }));
    CHECK(refused([] { check_triangle_patch(6, true, 1, 6); }));
    CHECK(refused([] { expanded_capacity(true, UINT32_MAX); }));
    CHECK(refused([] { expanded_capacity(false, 7); }));
    const uint16_t fan[] = {9, 10, 11, 12, 65535, 8, 65535, 14, 15, 16};
    const uint32_t wide[] = {99999, 65535, 2, UINT32_MAX, 1, 2, 3};
    const uint32_t corners[] = {7, 3, 8, 6};
    uint32_t output[24]{};
    auto bytes = [](const auto* p) { return reinterpret_cast<const uint8_t*>(p); };
    CHECK(expand_triangles<uint16_t>(output, bytes(fan), 10, true) == 9);
    const uint32_t f[] = {9,10,11,9,11,12,14,15,16};
    CHECK(std::equal(f, f + 9, output));
    CHECK(expand_triangles<uint32_t>(output, bytes(wide), 7, true) == 6);
    const uint32_t w[] = {99999,65535,2,1,2,3};
    CHECK(std::equal(w, w + 6, output));
    CHECK(expand_triangles<uint32_t>(output, bytes(corners), 4, false) == 6);
    const uint32_t q[] = {7,3,8,7,8,6};
    CHECK(std::equal(q, q + 6, output));
    CHECK(expand_triangles<uint16_t>(output, nullptr, 4, true) == 6);
    const uint32_t seq[] = {0,1,2,0,2,3};
    CHECK(std::equal(seq, seq + 6, output));
    CHECK(refused([&] { expand_triangles<uint32_t>({}, bytes(corners), 4, false); }));
    CHECK(vertex_count(3, 7) == 21 && vertex_count(7, 7) == 28);
    CHECK(refused([] { vertex_count(7, INT32_MAX); }));
    CHECK(refused([] { vertex_count(3, -1); }));
    CHECK(vertex_count(6, 1) == 3);
    CHECK(refused([] { vertex_count(8, 1); }));
    namespace gfx = d1::engine::gfx;
    gfx::GfxGlobals ring{};
    ring.ring_head = ring.ring_tail = UINT32_MAX - 1;
    Batch::Slots slots{};
    unsigned size = 99;
    batch.start(32);
    for (unsigned i = 0; i < 3; ++i) {
        auto& record = ring.records[i];
        gfx::queue_record(ring, record);
        record.final_close = i == 2;
    }
    CHECK(ring.ring_head == 1 && ring.records[2].count_930 == 0);
    // Reserve in ring order, record last first, leave a hole in the middle.
    for (auto i : {2, 0}) {
        batch.close(batch.claim(), ring.records[i]);
        gfx::publish_record(ring.records[i]);
    }
    CHECK(!batch.take_frame(ring, slots, size));
    CHECK(ring.ring_tail == UINT32_MAX - 1 && size == 99);
    batch.close(batch.claim(), ring.records[1]);
    gfx::publish_record(ring.records[1]);
    ring.ring[63] = ring.ring[62];
    CHECK(refused([&] { batch.take_frame(ring, slots, size); }));
    CHECK(ring.ring_tail == UINT32_MAX - 1 && size == 99);
    ring.ring[63] = &ring.records[1];
    CHECK(batch.take_frame(ring, slots, size));
    CHECK(size == 3 && slots[0] == 1 && slots[1] == 2 && slots[2] == 0);
    CHECK(ring.ring_tail == 1 && !ring.ring[62] && !ring.ring[63] && !ring.ring[0]);
    CHECK(ring.ring_count == 3 && ring.queued == 3);
    auto surface = [](unsigned format, unsigned w, unsigned h, unsigned levels) {
        return Surface{format, w, h, levels};
    };
    CHECK(surface(0xfac00a, 3, 2, 1).bytes() == 24);
    CHECK(surface(0xfac00a, 3, 2, 1).mapping() == 0x1688);
    CHECK(surface(0x800001, 512, 128, 1).mapping() == 0x1124);
    CHECK(surface(0xfac70c, 128, 1, 1).bytes() == 1024);
    CHECK(surface(0xfac023, 8, 8, 4).bytes() == 56);
    CHECK(surface(0xfac027, 8, 8, 4).bytes() == 112);
    CHECK(surface(0xfac027, 8, 8, 5).bytes() == 0);
    CHECK(surface(0xfac027, 7, 8, 3).bytes() == 0);
    CHECK(surface(0xfac00a, 0, 8, 1).bytes() == 0);
    CHECK(surface(0xfac00a, 8, 16385, 1).bytes() == 0);
    CHECK(surface(0xfac20a, 4, 4, 1).bytes() == 0);
    const auto color = surface(0xfac00a, 8, 8, 1);
    color.check_rows(0, 32, 8);
    color.check_rows(128, 32, 8);
    CHECK(refused([&] { color.check_rows(7, 8, 1); }));
    CHECK(refused([&] { color.check_rows(0, 33, 1); }));
    CHECK(refused([&] { color.check_rows(0, 7, 1); }));
    CHECK(refused([&] { color.check_rows(0, 4, 9); }));
    CHECK(refused([&] { surface(0xfac027, 8, 8, 1).check_rows(0, 16, 1); }));
    std::puts("DX12 submit ring, format mappings, mip layouts and upload bounds passed");
    std::puts("DX12 batch: 8192 lists and 1048576 table allocations passed");
}
