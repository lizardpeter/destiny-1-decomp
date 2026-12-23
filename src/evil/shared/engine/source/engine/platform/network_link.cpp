// What the engine asks the console about its network (include/engine/platform/network_link.h). Verified by
// tests/replay/verify_network_link.py. The names are made up (records/names.tsv).
#include "engine/platform/network_link.h"

#include <cstring>

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
union Info {  // SceNetCtlInfo
    uint32_t number;
    char text[256];
};
enum : int32_t { kInfoDevice = 1, kInfoMtu = 3, kInfoLink = 4, kInfoSignal = 8, kInfoAddress = 14 };
bool info(int32_t which, Info& to) { return call<D1_GAME_ABI int32_t(int32_t, Info*)>(0x012aaf90)(which, &to) == 0; }  // sceNetCtlGetInfo
}  // namespace

D1_GAME_ABI void network_machine_number(uint8_t* bytes, uint64_t* number) {
    uint8_t mac[6];
    call<D1_GAME_ABI int32_t(uint8_t*, int32_t)>(0x012aac70)(mac, 0);  // sceNetGetMacAddress
    std::memcpy(bytes, mac, 6);
    *number = 0;
    std::memcpy(number, bytes, 6);
}
D1_FAITHFUL(00068910, network_machine_number);

D1_GAME_ABI uint8_t network_address_read(const char* text, NetworkAddress* to) {
    const char* const colon = call<D1_GAME_ABI const char*(const char*, int32_t)>(0x012ab210)(text, ':');  // strchr
    if (!colon) return 0;
    char ip[256];
    const int32_t room = int32_t(uint32_t(uintptr_t(colon)) - uint32_t(uintptr_t(text)) + 1);
    call<D1_GAME_ABI void(char*, const char*, int64_t)>(0x00065030)(ip, text, room < 256 ? room : 256);  // a copy, ended with a 0
    uint16_t port;
    if (call<D1_GAME_ABI int32_t(const char*, const char*, ...)>(0x012ab8f0)(colon + 1, &image_global<const char>(0x01628e76), &port) != 1) return 0;  // sscanf
    uint32_t address = 0;
    if (call<D1_GAME_ABI int32_t(int32_t, const char*, uint32_t*)>(0x012ab900)(2, ip, &address) <= 0) return 0;  // sceNetInetPton
    to->type = kAddress4;
    to->ip = __builtin_bswap32(address);
    to->port = port;
    return 1;
}
D1_FAITHFUL(002e46d0, network_address_read);

D1_GAME_ABI void network_link_state(uint8_t* up, uint8_t* wireless) {
    Info i;
    bool linked = false, by_radio = false;
    if (info(kInfoLink, i) && i.number == 1) {
        linked = true;
        by_radio = info(kInfoDevice, i) && i.number == 1;
    }
    *up = linked;
    *wireless = by_radio;
}
D1_FAITHFUL(002e82f0, network_link_state);

D1_GAME_ABI uint32_t network_signal(uint32_t* strength) {
    Info i;
    if (!info(kInfoSignal, i)) return 0;
    *strength = i.number;
    return 1;
}
D1_FAITHFUL(002e8390, network_signal);

D1_GAME_ABI uint8_t network_takes_packets_of(uint32_t bytes) {
    Info i;
    if (!info(kInfoMtu, i) || bytes <= i.number) return 1;
    constexpr uint64_t kGuard = 0x02686970, kNumber = 0x02686968, kText = 0x01628fa4;
    const char* const text = &image_global<const char>(kText);
    if (!image_global<uint8_t>(kGuard) && call<D1_GAME_ABI int32_t(uint64_t*)>(0x012aa7d0)(&image_global<uint64_t>(kGuard))) {  // __cxa_guard_acquire
        image_global<uint32_t>(kNumber) = call<D1_GAME_ABI uint32_t(const char*)>(0x000e4a10)(text);
        call<D1_GAME_ABI void(uint64_t*)>(0x012aa7e0)(&image_global<uint64_t>(kGuard));  // __cxa_guard_release
    }
    char line[320];
    call<D1_GAME_ABI void(char*, const char*, ...)>(0x01008290)(line, text, i.number, bytes);
    call<D1_GAME_ABI void(uint32_t, const char*)>(0x000e4aa0)(image_global<uint32_t>(kNumber), line);
    return 0;
}
D1_FAITHFUL(002e8400, network_takes_packets_of);

D1_GAME_ABI void report_session() {
    report_session_id();
    Info i;
    if (info(kInfoAddress, i) && i.text[0]) report_address(i.text);
}
D1_FAITHFUL(00aeb850, report_session);

D1_GAME_ABI void sound_network_open() {
    if (image_global<uint8_t>(kSoundNetworkOpen)) return;
    call<D1_GAME_ABI int32_t()>(0x012abe50)();  // sceNetInit
    image_global<uint8_t>(kSoundNetworkOpen) = 1;
}
D1_FAITHFUL(00c40810, sound_network_open);

D1_GAME_ABI void sound_network_close() { call<D1_GAME_ABI int32_t()>(0x012abe60)(); }  // sceNetTerm
D1_FAITHFUL(00c40830, sound_network_close);

}  // namespace d1::engine::platform
