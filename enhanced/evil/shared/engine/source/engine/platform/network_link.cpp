// P0107: the PC's network answers (native/src/pc_network.h), not the console's settings of one.
#include "engine/platform/network_link.h"

#include <charconv>
#include <cstring>
#include <string>

#include "pc_network.h"
#include "pc_socket.h"

namespace d1::engine::platform {

D1_GAME_ABI void network_machine_number_enhanced(uint8_t* bytes, uint64_t* number) {
    uint8_t id[6];
    pc::network_machine(id);
    std::memcpy(bytes, id, sizeof id);
    *number = 0;
    std::memcpy(number, id, sizeof id);
}
D1_ENHANCED(00068910, network_machine_number_enhanced);

D1_GAME_ABI uint8_t network_address_read_enhanced(const char* text, NetworkAddress* to) {
    const char* const colon = std::strchr(text, ':');
    uint32_t ip;
    uint16_t port;
    if (!colon || std::from_chars(colon + 1, colon + 1 + std::strlen(colon + 1), port).ec != std::errc{} ||
        !pc::address_read(std::string(text, colon).c_str(), ip))
        return 0;
    to->ip = ip, to->port = port, to->type = kAddress4;
    return 1;
}
D1_ENHANCED(002e46d0, network_address_read_enhanced);

// (How a PC is connected, and the size of its packets, are its own affair: the system splits what is too big. The engine
// asks the first only to report a console's signal.)
D1_GAME_ABI void network_link_state_enhanced(uint8_t* up, uint8_t* wireless) { *up = pc::network_on(), *wireless = 0; }
D1_ENHANCED(002e82f0, network_link_state_enhanced);
D1_GAME_ABI uint32_t network_signal_enhanced(uint32_t*) { return 0; }
D1_ENHANCED(002e8390, network_signal_enhanced);
D1_GAME_ABI uint8_t network_takes_packets_of_enhanced(uint32_t) { return 1; }
D1_ENHANCED(002e8400, network_takes_packets_of_enhanced);

D1_GAME_ABI void report_session_enhanced() {
    report_session_id();
    char text[16];
    if (pc::network_on() && pc::address_write(pc::network_address(), text, sizeof text)) report_address(text);
}
D1_ENHANCED(00aeb850, report_session_enhanced);

D1_GAME_ABI void sound_network_open_enhanced() { image_global<uint8_t>(kSoundNetworkOpen) = 1; }
D1_ENHANCED(00c40810, sound_network_open_enhanced);
D1_GAME_ABI void sound_network_close_enhanced() {}
D1_ENHANCED(00c40830, sound_network_close_enhanced);

}  // namespace d1::engine::platform
