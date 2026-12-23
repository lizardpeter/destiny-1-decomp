// What the engine says about itself to the console's network platform at the start (002962a0), and what it asks of it each
// network tick (002c1010). On the PC (P0119) there is nobody to tell or ask: everything that read what 002962a0 leaves in
// memory was the NP Toolkit's start and the sign-on's (P0106, P0101). Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

struct TitleSecret {  // (the console's SceNpTitleId and SceNpTitleSecret)
    char id[0x10];
    uint8_t secret[0x80];
};
constexpr uint64_t kTitleSecret = 0x02653a62;
constexpr uint64_t kClientId = 0x02655270;      // [0x88] a text
constexpr uint64_t kClientSecret = 0x02655300;  // [0x20] a text
struct CommunicationIds {  // the server's configuration may change them
    char main[0xc], other[0xc];
    uint8_t passphrase[0x80];  // +0x18
    uint8_t signature[0xa0];   // +0x98
};
constexpr uint64_t kCommunicationIds = 0x018dc83c;
struct CommunicationId {  // as the toolkit takes it
    char id[0xc];
    uint8_t passphrase[0x80], signature[0xa0];
};
static_assert(sizeof(CommunicationId) == 0x12c && offsetof(CommunicationIds, signature) == 0x98);
constexpr uint64_t kCommunicationMain = 0x02653d58, kCommunicationOther[2] = {0x026540dc, 0x02653e84};
struct ContentRestriction {  // (the console's SceNpContentRestriction)
    uint64_t size;
    uint8_t age, pad_09[3];
    int32_t ages;  // of countries: none
    const void* of_countries;
};
static_assert(sizeof(ContentRestriction) == 0x18);

D1_GAME_ABI bool title_setup();    // 002962a0: whether the console took the age
D1_GAME_ABI void platform_tick();  // 002c1010

}  // namespace d1::engine::platform
