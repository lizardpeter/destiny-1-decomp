// What the engine asks the platform about the network itself: is there one, over what, the machine's own number, and an
// address written as text. On the PC (P0107) native/src/pc_network.h answers. Names are made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "engine/platform/socket.h"

namespace d1::engine::platform {

D1_GAME_ABI void network_machine_number(uint8_t* bytes, uint64_t* number);  // 00068910: 6 bytes, and the same as a number
D1_GAME_ABI uint8_t network_address_read(const char* text, NetworkAddress* to);  // 002e46d0: "1.2.3.4:5"
D1_GAME_ABI void network_link_state(uint8_t* up, uint8_t* wireless);  // 002e82f0
D1_GAME_ABI uint32_t network_signal(uint32_t* strength);              // 002e8390: 1 (as dBm) if there is one to tell
D1_GAME_ABI uint8_t network_takes_packets_of(uint32_t bytes);         // 002e8400
D1_GAME_ABI void report_session();                                    // 00aeb850: session and address, for crash reports
D1_GAME_ABI void sound_network_open();                                // 00c40810
D1_GAME_ABI void sound_network_close();                               // 00c40830

constexpr uint64_t kSoundNetworkOpen = 0x0291f620;
// A crash report's fields by name (00241890 finds one's number, once).
inline void report_field(uint64_t guard, uint64_t number, uint64_t name, const char* value, uint32_t flag) {
    if (!image_global<uint8_t>(guard) && game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x012aa7d0)(&image_global<uint64_t>(guard))) {
        image_global<uint32_t>(number) = game_function<D1_GAME_ABI uint32_t(const char*)>(0x00241890)(&image_global<const char>(name));
        game_function<D1_GAME_ABI void(uint64_t*)>(0x012aa7e0)(&image_global<uint64_t>(guard));
    }
    game_function<D1_GAME_ABI void(uint32_t, const char*, uint32_t)>(0x00241a20)(image_global<uint32_t>(number), value, flag);
}
inline void report_session_id() {
    report_field(0x02801610, 0x0280160c, 0x01614df9, game_function<D1_GAME_ABI const char*()>(0x00059170)(), 1);
}
inline void report_address(const char* text) { report_field(0x02801620, 0x02801618, 0x0167eac3, text, 0); }

}  // namespace d1::engine::platform
