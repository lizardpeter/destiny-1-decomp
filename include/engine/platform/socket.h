// The engine's sockets: its socket calls (000a0270..000a0a10), the address object they take (0009b190..0009b290), and the
// transport endpoints built on them (002e6790..002e7ab0), which carry the backend's connection and the network links that
// do not go through DemonWare. On the PC (P0103) an endpoint holds the PC's own socket. Names are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

// What the engine makes of a failed call (000a0270; its names for them are at 01905020).
enum SocketFailure : int32_t {
    kSocketWouldBlock = 0,  // also a connection on its way
    kSocketNoHost = 1,
    kSocketReset = 2,
    kSocketRefused = 3,
    kSocketNoNetwork = 4,
    kSocketTimedOut = 5,
    kSocketUnknown = 7,
};
// What an endpoint's callers get instead of a number of bytes.
constexpr int64_t kEndpointNoHost = -1, kEndpointWouldBlock = -2, kEndpointFailed = -4;

struct SocketAddress {  // 16 bytes that the platform's own calls read
    uint8_t bytes[16];  // console: length, family, port and address (big-endian). PC: its sockaddr_in
};
struct NetworkAddress {  // the engine's own
    union {
        uint32_t ip;  // the first number is the highest byte
        uint16_t words[8];
    };
    uint16_t port;  // +0x10
    int16_t type;   // +0x12
};
static_assert(offsetof(NetworkAddress, port) == 0x10 && sizeof(NetworkAddress) == 0x14);
constexpr int16_t kAddress4 = 4, kAddress16 = 0x10, kAddress4Too = -3;

enum EndpointOption : uint32_t {
    kReuseAddress, kLinger, kBroadcast, kSendBuffer, kReceiveBuffer, kNoDelay, kConsoleOnly,
};
struct Endpoint {
    int32_t socket;  // -1: none
    uint32_t type;   // 0..3 datagrams (0 goes through DemonWare instead), 4 a stream
    int64_t reader;  // +0x08: its place in the reading thread's table, or -1
    uint32_t unknown_10;
    uint16_t flags;  // +0x14
    uint16_t pad_16;
    const char* name;  // +0x18
};
static_assert(offsetof(Endpoint, flags) == 0x14 && offsetof(Endpoint, name) == 0x18);
constexpr uint16_t kEndpointConnected = 1, kEndpointListens = 2, kEndpointHasData = 4, kEndpointToldOfData = 8, kEndpointBlocks = 0x10,
                   kEndpointOpened = 0x20, kEndpointConsoleOnly = 0x40;
struct EndpointWait {  // one of those a thread waits for (002e5400)
    int32_t socket;
    uint32_t pad_04;
    const char* name;
    uint32_t type;
    uint32_t pad_14;
};
static_assert(sizeof(EndpointWait) == 0x18);
struct SocketStatistics {  // 000a0a10, for the backend connection's report (00b2ebd0)
    uint8_t known;         // 1: the first three; 2: the rest
    uint8_t pad_01[3];
    uint32_t state, receive_queue, send_queue;
    int32_t type, policy;
    uint32_t receive_rate, send_rate, rates[4], receive_room, send_room;
};
static_assert(sizeof(SocketStatistics) == 0x38);

D1_GAME_ABI void socket_address_init(SocketAddress* a);                    // 0009b260
D1_GAME_ABI int32_t socket_failure();                                      // 000a0270
D1_GAME_ABI int32_t socket_open(int32_t kind, int32_t protocol);           // 000a0310: 1 datagrams, 0 a stream
D1_GAME_ABI int32_t socket_send(int32_t s, const void* data, int32_t size, int32_t flags);  // 000a0340
D1_GAME_ABI int32_t socket_send_parts(int32_t s, const void* const* data, const int32_t* sizes, int32_t count, int32_t flags);  // 000a0350
D1_GAME_ABI int64_t socket_receive(int32_t s, void* data, int32_t size, int32_t flags);     // 000a0400
D1_GAME_ABI int32_t socket_stop_receiving(int32_t s);                      // 000a0410
D1_GAME_ABI int32_t socket_close(int32_t s);                               // 000a0420
D1_GAME_ABI int64_t socket_receive_from(int32_t s, void* data, int32_t size, int32_t flags, SocketAddress* from);  // 000a0450
D1_GAME_ABI int32_t socket_accept(int32_t s, SocketAddress* from);         // 000a04d0
D1_GAME_ABI int32_t socket_listen(int32_t s, int32_t waiting);             // 000a0530
D1_GAME_ABI int32_t socket_connect(int32_t s, const SocketAddress* to);    // 000a0540
D1_GAME_ABI int32_t socket_bind(int32_t s, const SocketAddress* at);       // 000a0570
D1_GAME_ABI int64_t socket_send_to(int32_t s, const void* data, int32_t size, int32_t flags, const SocketAddress* to);  // 000a05f0
D1_GAME_ABI int32_t socket_bound_to(int32_t s, SocketAddress* at);         // 000a0650
D1_GAME_ABI int32_t socket_set_blocking(int32_t s);                        // 000a06b0
D1_GAME_ABI int32_t socket_set_not_blocking(int32_t s);                    // 000a0700
D1_GAME_ABI uint8_t socket_statistics(int32_t s, SocketStatistics* to);    // 000a0a10

D1_GAME_ABI int64_t endpoint_send_to(const Endpoint* e, const void* data, int64_t size, const NetworkAddress* to);  // 002e6790
D1_GAME_ABI uint8_t endpoint_set_option(const Endpoint* e, uint32_t option, int64_t value);  // 002e6910
D1_GAME_ABI uint8_t endpoint_bind(Endpoint* e, const NetworkAddress* at);     // 002e6a70
D1_GAME_ABI uint8_t endpoint_connect(Endpoint* e, const NetworkAddress* to);  // 002e6ce0
D1_GAME_ABI int64_t endpoints_wait(const EndpointWait* of, int64_t count, int64_t ms);  // 002e7410
D1_GAME_ABI uint8_t endpoint_has_data(const Endpoint* e);                     // 002e77a0
D1_GAME_ABI uint8_t endpoint_check_connection(Endpoint* e, uint8_t* connected);  // 002e78c0: 0 if it failed

}  // namespace d1::engine::platform
