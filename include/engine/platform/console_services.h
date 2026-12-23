// Sony's NP Toolkit (its start and stop; friends.h and the store below ask it), the console's store, and the console's
// screens for a player's profile. On the PC (P0106) there is no toolkit, no store and no such screen. Names and layouts are
// made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/platform/friends.h"

namespace d1::engine::platform {

constexpr uint64_t kToolkitArena = 0x026535d0;
constexpr uint32_t kToolkitMemory = 0x8000000;  // 128 MB
constexpr uint32_t kSignInChanged = 0x0c;       // event
struct ToolkitString {
    uint64_t unknown_00;
    union {
        char* text;  // allocated from room 0x10 on
        char inside[0x10];
    };
    uint64_t size, room;
};
static_assert(offsetof(ToolkitString, room) == 0x20);
struct ToolkitSettings {  // what 00f8fe10 is given
    uint16_t unknown_00;
    uint8_t unknown_02, pad_03[5];
    const void *out, *err;  // std::cout, std::cerr
    uint8_t title[0x90];    // +0x18: 00296240
    const void* event;      // +0xa8: 00294e40
    uint64_t unknown_b0[2];
    ToolkitString text;  // +0xc0
    void* memory;        // +0xe8
    uint64_t memory_size;
    uint64_t unknown_f8[5];
    int32_t unknown_120;  // +0x120
    uint8_t unknown_124, pad_125[3];
};
static_assert(offsetof(ToolkitSettings, event) == 0xa8 && offsetof(ToolkitSettings, memory) == 0xe8 && offsetof(ToolkitSettings, unknown_120) == 0x120);

struct StoreRequest {  // a product, and from +0x31 a category
    char product[0x31];
    char category[0x11];
};
static_assert(sizeof(StoreRequest) == 0x42);
enum StoreStep : uint32_t { kStoreIdle, kStoreLooking, kStoreCategory, kStoreProduct, kStoreCheckout, kStoreCode };
enum StoreResult : uint32_t { kStoreBought = 0, kStoreClosed = 1, kStoreNotOpened = 5, kStoreNotFound = 6, kStoreFailed = 7, kStoreCodeNotOpened = 8 };
struct Store {  // 0266d6b0
    uint8_t ready, pad_01[3];
    uint32_t step;
    uint32_t result;
    int32_t code;
    struct {  // c_marketplace_product_info_async_task
        PlatformTask task;
        uint8_t answer[0x1480];
        char product[0x30];  // +0x14a8
        char offer[0x38];    // +0x14d8
        int32_t user;        // +0x1510
        int32_t service;     // +0x1514
        uint8_t owned, pad_1519[7];  // +0x1518
    } look;  // +0x10
    StoreRequest request;  // +0x1530
};
static_assert(offsetof(Store, look.product) == 0x14b8 && offsetof(Store, look.owned) == 0x1528 && offsetof(Store, request) == 0x1530);
constexpr uint64_t kStore = 0x0266d6b0;

D1_GAME_ABI void toolkit_start();                                   // 00294bb0
D1_GAME_ABI void toolkit_stop();                                    // 00295430
D1_GAME_ABI void store_tick();                                      // 002b53d0
D1_GAME_ABI void store_open(const StoreRequest* request);           // 002b5620
D1_GAME_ABI void store_open_code(const StoreRequest* request);      // 002b5740
D1_GAME_ABI void profile_dialog_shutdown();                         // 00b405a0
D1_GAME_ABI void console_dialogs_tick();                            // 00b405c0
D1_GAME_ABI int32_t profile_dialog_open(uint64_t, PlayerIdentity player);  // 00b407f0

inline Store& store() { return image_global<Store>(kStore); }
inline void no_network_events() {
    for (uint32_t i = 0; i != kNetworkEvents; ++i) __atomic_store_n(&(&image_global<int32_t>(kPendingEvents))[i], 0, __ATOMIC_SEQ_CST);
}
inline void* profile_listener() { return &image_global<uint8_t>(0x00aeb030); }

}  // namespace d1::engine::platform
