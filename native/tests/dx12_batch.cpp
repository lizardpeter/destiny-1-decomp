#include "../gfx/dx12/batch.h"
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
    std::puts("DX12 batch: 8192 lists and 1048576 table allocations passed");
}
