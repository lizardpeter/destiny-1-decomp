// DemonWare's network started with the game's settings (002eaae0): where its STUN servers and this machine are, how it
// sends, and its transport made. Names and layouts are made up (records/names.tsv), but for the bd ones of its messages.
#pragma once
#include <cstddef>
#include <cstdint>
#include <initializer_list>

#include "d1/image.h"

namespace d1::engine::platform {

struct bdInetAddr {
    uint32_t ip;  // in network order
    uint8_t rest[0x80];
};
static_assert(sizeof(bdInetAddr) == 0x84);
template <class T>
struct bdArray {
    T* data;
    uint32_t room, size;
};
struct TransportConfig {
    uint8_t flag;  // +0x00: kFlag00
    uint8_t unknown_01[0x17];
    bdArray<void*> servers;     // +0x18: names, counted references
    uint8_t unknown_28[8];
    bdArray<bdInetAddr> local;  // +0x30: this machine's addresses
    bdInetAddr address_40;
    uint8_t unknown_c4[0x10];
    uint32_t unknown_d4;  // a float
    uint8_t unknown_d8[0x14];
    bdInetAddr address_ec;
    uint8_t unknown_170[8];
    uint64_t unknown_178;
    uint8_t unknown_180[0xc];
    uint32_t unknown_18c;  // a float
    uint8_t unknown_190, unknown_191[8], unknown_199, unknown_19a, unknown_19b[0x1d];
    uint64_t unknown_1b8;
    uint32_t unknown_1c0, unknown_1c4, unknown_1c8, unknown_1cc;
    uint8_t unknown_1d0[8];
    uint32_t unknown_1d8;
    uint8_t unknown_1dc, thread_safe, unknown_1de[2];
    uint32_t unknown_1e0, unknown_1e4, unknown_1e8;
    uint8_t unknown_1ec[0x20];
    uint8_t machine[6];  // +0x20c
    uint8_t unknown_212[6];
};
static_assert(offsetof(TransportConfig, local) == 0x30 && offsetof(TransportConfig, address_ec) == 0xec && offsetof(TransportConfig, unknown_178) == 0x178 &&
              offsetof(TransportConfig, unknown_18c) == 0x18c && offsetof(TransportConfig, unknown_19a) == 0x19a && offsetof(TransportConfig, unknown_1b8) == 0x1b8 &&
              offsetof(TransportConfig, thread_safe) == 0x1dd && offsetof(TransportConfig, machine) == 0x20c && sizeof(TransportConfig) == 0x218);
struct LocalAddress {  // what the STUN client is told
    uint32_t ip;       // in host order
    uint8_t unknown_04[0xe];
    uint16_t kind;  // +0x12: 4
    uint32_t unknown_14;
};
static_assert(sizeof(LocalAddress) == 0x18 && offsetof(LocalAddress, kind) == 0x12);
constexpr uint64_t kTransport = 0x02f66f68;

D1_GAME_ABI uint8_t demonware_start();  // 002eaae0

// One line of the engine's log, whose number the text gets the first time: `guard` and `id` are the original's.
template <class... A>
void log_line(uint64_t guard, uint64_t id, uint64_t text, A... a) {
    if (!game_function<D1_GAME_ABI bool(uint32_t, uint32_t)>(0x000e4d70)(1, 4)) return;
    const char* const format = &image_global<const char>(text);
    void* const g = &image_global<uint8_t>(guard);
    if (!image_global<uint8_t>(guard) && game_function<D1_GAME_ABI int32_t(void*)>(0x012aa7d0)(g)) {  // __cxa_guard_acquire
        image_global<uint32_t>(id) = game_function<D1_GAME_ABI uint32_t(const char*)>(0x000e4a10)(format);
        game_function<D1_GAME_ABI void(void*)>(0x012aa7e0)(g);  // __cxa_guard_release
    }
    char line[320];
    game_function<D1_GAME_ABI void(char*, const char*, ...)>(0x01008290)(line, format, a...);
    game_function<D1_GAME_ABI void(uint32_t, const char*)>(0x000e4aa0)(image_global<uint32_t>(id), line);
}

inline void bd_address_end(bdInetAddr* a) { game_function<D1_GAME_ABI void(bdInetAddr*)>(0x01225ab0)(a); }
inline void bd_address_copy(bdInetAddr* to, const bdInetAddr* from) { game_function<D1_GAME_ABI void(bdInetAddr*, const bdInetAddr*)>(0x01225b40)(to, from); }
inline void* bd_alloc(uint64_t bytes) { return game_function<D1_GAME_ABI void*(uint64_t)>(0x01224590)(bytes); }
inline void bd_free(void* p) { game_function<D1_GAME_ABI void(void*)>(0x012245c0)(p); }
inline void bd_stop() { __asm__ volatile("int $0x41"); }  // (the original's: the program ends there)
inline void bd_names_drop(bdArray<void*>& names) {
    void** p = names.data;
    for (uint32_t n = names.size; n; --n) game_function<D1_GAME_ABI void(void**)>(0x012285a0)(p++);
    bd_free(names.data);
    names = {};
}
inline void bd_append(bdArray<bdInetAddr>& a, const bdInetAddr* one) {
    if (a.size == a.room) {
        const uint32_t room = a.size + (a.size ? a.size : 1);
        bdInetAddr* data = nullptr;
        if (room) {
            data = static_cast<bdInetAddr*>(bd_alloc(room * uint64_t(sizeof(bdInetAddr))));
            for (uint32_t i = 0, n = a.size; i < n; ++i) bd_address_copy(&data[i], &a.data[i]);
        }
        for (uint32_t i = 0, n = a.size; i < n; ++i) bd_address_end(&a.data[i]);
        bd_free(a.data);
        a.data = data, a.room = room;
    }
    bd_address_copy(&a.data[a.size], one);
    ++a.size;
}

// `own_address` gives this machine's address in network order, or false when there is none.
template <class OwnAddress>
uint8_t demonware_start_with(OwnAddress own_address) {
    TransportConfig c;
    game_function<D1_GAME_ABI void(TransportConfig*)>(0x01235f70)(&c);  // its own settings
    const uint8_t* const machine = game_function<D1_GAME_ABI const uint8_t*()>(0x00068540)();
    for (int i = 0; i < 6; ++i) c.machine[i] = machine[i];
    c.flag = image_global<uint8_t>(0x02686b86);
    c.unknown_190 = 0;
    uint32_t ip;
    if (own_address(ip)) {
        bdInetAddr a;
        game_function<D1_GAME_ABI void(bdInetAddr*, uint32_t)>(0x01225b00)(&a, ip);
        bd_append(c.local, &a);
        bd_address_end(&a);
    }
    c.unknown_1e0 = 0, c.unknown_1e4 = 1, c.unknown_1e8 = 4;
    c.unknown_19a = image_global<uint8_t>(0x02686b81), c.unknown_199 = image_global<uint8_t>(0x02686b82);
    c.unknown_1b8 = image_global<uint64_t>(0x02686b78);
    bd_names_drop(c.servers);  // none of its own servers
    c.unknown_d4 = 0x3f800000, c.unknown_18c = 0x47c34f80;  // 1, 99999
    c.unknown_1dc = image_global<uint8_t>(0x02686b84);
    alignas(32) uint32_t limits[8];
    game_function<D1_GAME_ABI void(uint32_t*)>(0x0009f880)(limits);
    for (uint32_t& v : limits) v = 0;
    game_function<D1_GAME_ABI void(uint32_t*)>(0x002e3a80)(limits);
    c.unknown_1c0 = 3, c.unknown_1c4 = 0x40000000;  // 2
    c.unknown_1cc = c.unknown_1d8 = limits[7];
    c.thread_safe = 0;
    char value[320];
    value[0] = 0;
    if (game_function<D1_GAME_ABI bool(const char*, char*)>(0x0023fff0)(&image_global<const char>(0x016291ab), value)) c.thread_safe = 1;  // "demonware_enable_thread_safety"
    c.unknown_178 = image_global<uint64_t>(0x02686b70);
    if (c.local.size) {
        LocalAddress a{};
        // (a byte each time, and DemonWare's range check before each)
        uint32_t read[4];
        for (uint32_t& r : read) {
            game_function<D1_GAME_ABI void(bool, const char*, const char*, const char*, uint32_t, const char*, ...)>(0x01240520)(
                c.local.size != 0, &image_global<const char>(0x0162921b), &image_global<const char>(0x01629229), &image_global<const char>(0x01629273), 0x69,
                &image_global<const char>(0x0162927e));
            r = game_function<D1_GAME_ABI uint32_t(const bdInetAddr*)>(0x01225cd0)(c.local.data);
        }
        a.ip = read[0] >> 24 | (read[1] >> 8 & 0xff00) | (read[2] << 8 & 0xff0000) | read[3] << 24;
        a.kind = 4;
        void* const stun = game_function<D1_GAME_ABI void*()>(0x002dfef0)();
        game_function<D1_GAME_ABI void(void*, const LocalAddress*)>(0x002e0300)(stun, &a);
    } else {
        log_line(0x02686bb0, 0x02686ba8, 0x016291ca);  // "unable to set local address for failback transport startup"
    }
    struct Transport { const struct { void* unknown_00; D1_GAME_ABI void (*destroy)(Transport*); } * calls; };
    Transport*& transport = image_global<Transport*>(kTransport);
    if (!transport) {
        auto* const t = static_cast<Transport*>(bd_alloc(0x5120));
        game_function<D1_GAME_ABI void(Transport*)>(0x012395f0)(t);
        transport = t;
        if (!t) {
            bd_stop();
        } else {
            void* const ends = game_function<D1_GAME_ABI void*()>(0x01019d10)();
            if (!game_function<D1_GAME_ABI bool(void*, void*)>(0x01019da0)(ends, &image_global<uint8_t>(0x01019e60))) {  // what ends it, registered
                if (transport) transport->calls->destroy(transport);
                transport = nullptr;
                bd_stop();
            }
        }
    }
    const uint8_t started = game_function<D1_GAME_ABI uint8_t(Transport*, TransportConfig*)>(0x01236200)(transport, &c);
    bd_address_end(&c.address_ec);
    bd_address_end(&c.address_40);
    bdInetAddr* a = c.local.data;
    for (uint32_t n = c.local.size; n; --n) bd_address_end(a++);
    bd_free(c.local.data);
    c.local = {};
    bd_names_drop(c.servers);
    return started;
}

}  // namespace d1::engine::platform
