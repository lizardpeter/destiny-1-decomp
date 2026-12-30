// The pipeline memo (gfx/backend/pipeline_memo.h): what is put is found, by many threads while others write over the same
// places, and never another key's.
#include <cstdio>
#include <thread>

#include "backend/pipeline_memo.h"

struct P { uint64_t key; };

int main() {
    static d1::nb::PipelineMemo<P> memo;
    constexpr uint64_t kKeys = 64, kPlace = 1u << 14;
    static P p[kKeys];
    for (uint64_t i = 0; i < kKeys; ++i) p[i].key = 5 + i * kPlace;  // (all in the same four places)
    if (memo.get(5) || memo.take_misses() != 1) return std::puts("FAILED: something in an empty one"), 1;
    for (uint64_t i = 0; i < 4; ++i) memo.put(p[i].key, &p[i]);
    for (uint64_t i = 0; i < 4; ++i)
        if (memo.get(p[i].key) != &p[i]) return std::puts("FAILED: not found"), 1;
    memo.put(p[1].key, &p[1]);
    if (memo.get(p[1].key) != &p[1] || memo.get(p[3].key) != &p[3]) return std::puts("FAILED: put again"), 1;
    std::atomic<bool> stop{false}, wrong{false};
    std::atomic<uint64_t> found{0};
    std::vector<std::thread> readers;
    for (int t = 0; t < 3; ++t)
        readers.emplace_back([&, t] {
            for (uint64_t i = uint64_t(t); !stop; ++i)
                if (const P* x = memo.get(p[i % kKeys].key)) wrong = wrong || x != &p[i % kKeys], ++found;
        });
    for (uint64_t i = 0; i < 400000; ++i) memo.put(p[i % kKeys].key, &p[i % kKeys]);
    stop = true;
    for (auto& t : readers) t.join();
    if (wrong || !found) return std::puts("FAILED: another key's pipeline"), 1;
    std::printf("pipeline memo: %llu found while written, all their own\n", (unsigned long long)found);
}
