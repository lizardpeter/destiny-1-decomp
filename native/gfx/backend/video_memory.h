// How much video memory there is, how much of it is taken, and how the CPU reaches it.
//
// The limit is the system's, not the card's size: VK_EXT_memory_budget says what this process may use now, other
// programs' use taken off (the whole heap, less a fifth, where a driver can't say). What the renderer does about it is
// in textures.cpp: with room to spare every texture keeps its sharpest level; past the limit those go first.
#pragma once
#include <atomic>
#include <cstdint>

#include "../vk/vk.h"

namespace d1::nb {

enum class Room : uint8_t { Plenty, Tight, Over, Full };

// Shares of the limit at which each begins, and what trimming aims for: under Tight's end with some to spare, so that one
// trim lasts.
struct RoomLevels {
    static constexpr uint64_t kTight = 80, kOver = 90, kFull = 97, kTarget = 86;  // per cent
    static Room of(uint64_t used, uint64_t limit) {
        if (!limit) return Room::Plenty;
        const uint64_t p = used >= limit ? 100 : used * 100 / limit;
        return p >= kFull ? Room::Full : p >= kOver ? Room::Over : p >= kTight ? Room::Tight : Room::Plenty;
    }
    // To take back: nothing until Over.
    static uint64_t excess(uint64_t used, uint64_t limit) {
        const uint64_t target = limit / 100 * kTarget;
        return of(used, limit) >= Room::Over && used > target ? used - target : 0;
    }
};

// How the CPU writes video memory. Window: only a small part of it (256 MiB, a PC without Resizable BAR). Whole:
// Resizable BAR (AMD: Smart Access Memory). Shared: an integrated GPU, whose memory is the PC's.
enum class Reach : uint8_t { Hidden, Window, Whole, Shared };
Reach reach_of(const VkPhysicalDeviceMemoryProperties& memory, bool integrated);
const char* reach_name(Reach r);

class VideoMemory {
public:
    // Finds the heap images live in and logs it. D1_NG_VRAM_MB: a smaller limit (to see what happens past it).
    void init(const vk::Context& ctx);
    // Asks the driver again. held: what the renderer took for images (for a driver that doesn't say); idle: of that, what
    // it has nothing in (its blocks' free space).
    void update(uint64_t held, uint64_t idle);
    Room room() const { return room_.load(std::memory_order_relaxed); }
    uint64_t excess() const { return RoomLevels::excess(used_, limit_); }
    uint64_t used() const { return used_; }
    uint64_t limit() const { return limit_; }
    // Whether loaded data can be written where it stays, without a staging copy.
    bool direct() const { return reach_ >= Reach::Whole; }
    Reach reach() const { return reach_; }

private:
    const vk::Context* ctx_ = nullptr;
    uint32_t heap_ = 0;
    uint64_t test_limit_ = 0;
    std::atomic<uint64_t> used_{0}, limit_{0};
    std::atomic<Room> room_{Room::Plenty};
    Reach reach_ = Reach::Hidden;
};

}  // namespace d1::nb
