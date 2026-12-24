// game_tls.h on an image that has nothing but its slots and accesses: anything unlike the tables is refused with the image
// untouched; then the accesses run, on several threads at once, and each thread has its own variables, zero at first.
#include "game_tls.h"

#include "d1/image.h"
#include "os.h"
#if D1_WINDOWS
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace d1;
#define CHECK(c) \
    do { \
        if (!(c)) return std::fprintf(stderr, "line %d: %s\n", __LINE__, #c), 1; \
    } while (0)

int main() {
    constexpr size_t kImage = 0x01a21000, kStep = 0x111;  // (the accesses at any alignment)
#if D1_WINDOWS
    auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, kImage, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    CHECK(image);
#else
    auto* image = static_cast<uint8_t*>(mmap(nullptr, kImage, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    CHECK(image != MAP_FAILED);
#endif
    uint8_t *text = image + 0x1000, *text_end = text + kGameTlsAccesses * kStep;
    const auto at = [&](size_t i) { return text + i * kStep; };
    for (size_t i = 0; i < kGameTlsSlotCount; ++i) {
        const int64_t offset = kGameTlsSlots[i].offset;
        CHECK(offset < 0 && offset >= -int64_t(kGameTlsBytes));
        std::memcpy(image + kGameTlsSlots[i].at, &offset, 8);
    }
    for (size_t i = 0; i < kGameTlsAccesses; ++i) {
        uint8_t code[17] = {0x64, 0x48, 0x8B, 0x04, 0x25, 0, 0, 0, 0, 0x48, 0x03, 0x05, 0, 0, 0, 0, 0xC3};
        const int32_t to = int32_t(image + kGameTlsSlots[i % kGameTlsSlotCount].at - (at(i) + 16));
        std::memcpy(code + 12, &to, 4);
        std::memcpy(at(i), code, 17);
    }
    const std::vector<uint8_t> before(image, image + kImage);
    const char* why = nullptr;
    for (uint8_t* p : {image + kGameTlsSlots[7].at, at(700), at(700) + 9, at(700) + 12, at(700) + 5}) {
        *p ^= 1;
        CHECK(!game_tls_bind(image, text, text_end, &why) && why);
        *p ^= 1;
        CHECK(!std::memcmp(image, before.data(), kImage));
    }
    CHECK(!game_tls_bind(image, text, text_end - kStep, &why));

    std::thread early([&] {});  // (a thread that ended before)
    early.join();
    if (!game_tls_bind(image, text, text_end, &why)) return std::fprintf(stderr, "refused: %s\n", why), 1;
    CHECK(!game_tls_bind(image, text, text_end, &why));  // done twice

    constexpr int kThreads = 8;
    std::vector<uint8_t*> places[kThreads];
    int bad[kThreads] = {};
    std::vector<std::thread> threads;
    std::atomic<int> ready{0};
    for (int t = 0; t < kThreads; ++t)
        threads.emplace_back([&, t] {
            for (size_t i = 0; i < kGameTlsAccesses; ++i) {
                auto* p = reinterpret_cast<D1_SYSV uint8_t* (*)()>(at(i))();
                const GameTlsSlot& s = kGameTlsSlots[i % kGameTlsSlotCount];
                // the port's own way to the same variable (engine/platform/thread.h)
                bad[t] += p != static_cast<uint8_t*>(guest_thread_pointer()) + *reinterpret_cast<int64_t*>(image + s.at);
                if (i < kGameTlsSlotCount) {
                    places[t].push_back(p);
                    bad[t] += *p != 0;
                    *p = uint8_t(t + 1);
                }
                bad[t] += p != places[t][i % kGameTlsSlotCount] || p - places[t][0] != s.offset - kGameTlsSlots[0].offset;
            }
            for (++ready; ready < kThreads;) std::this_thread::yield();
            for (uint8_t* p : places[t]) bad[t] += *p != t + 1;
        });
    for (auto& t : threads) t.join();
    for (int t = 0; t < kThreads; ++t) {
        CHECK(!bad[t]);
        for (int u = 0; u < t; ++u) CHECK(places[t][0] != places[u][0]);
    }
    std::printf("game-tls: %zu accesses to %zu variables on %d threads\n", kGameTlsAccesses, kGameTlsSlotCount, kThreads);
    return 0;
}
