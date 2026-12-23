// DemonWare's sockets: what its bdSocket and bdStreamSocket ask of the platform (bdPlatformSocket-ps4.cpp,
// bdPlatformStreamSocket-ps4.cpp, and its address type's text), and its look-up of names. The game's peer-to-peer play goes
// through the datagram ones. On the PC (P0103) they are the PC's. Names are made up where the game's own messages do not
// give them (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::demonware {

// What the calls return in place of a number of bytes. The names are after the console's errors each stands for.
enum SocketResult : int32_t {
    kSuccess = 1,
    kConnectionClosed = 0,
    kFailed = -1,
    kWouldBlock = -2,
    kAddressInUse = -4,
    kConnectionReset = -5,
    kTooBig = -6,
    kInvalid = -7,
    kInterrupted = -8,
    kNoSocket = -10,
    kNotConnected = -11,
    kRefused = -12,
    kUnreachable = -13,  // and no answer in time
};

struct Address {  // bdInetAddr
    uint32_t ip;  // as sent (the first number is the first byte)
    uint8_t rest[0x7c];
    uint16_t family;  // +0x80: 2, or 0x17
    uint16_t pad_82;
};
static_assert(offsetof(Address, family) == 0x80 && sizeof(Address) == 0x84);
constexpr uint16_t kFamily4 = 2;

D1_GAME_ABI int32_t socket_create(uint8_t blocking, uint8_t broadcast);  // 0123f870
D1_GAME_ABI uint8_t socket_close(int32_t* s);                            // 0123fac0
D1_GAME_ABI int32_t socket_bind(int32_t* s, uint16_t port, Address at);  // 0123faf0: the address is not used
D1_GAME_ABI int32_t socket_send_to(int32_t s, uint16_t port, const void* data, uint32_t size, Address to);  // 0123fbc0
D1_GAME_ABI int32_t socket_receive_from(int32_t s, Address* from, uint16_t* port, void* data, uint32_t size);  // 0123fcf0
D1_GAME_ABI int32_t names_open(int32_t* pool);                           // 0123fdf0
D1_GAME_ABI void names_close(int32_t resolver, int32_t pool);            // 0123ff10
D1_GAME_ABI uint8_t names_find(const char* host, Address* to, uint32_t most, int32_t resolver);  // 0123ffd0
D1_GAME_ABI void names_stop(int32_t resolver);                           // 01240170
D1_GAME_ABI uint8_t socket_set_send_buffer(int32_t s, int32_t bytes);    // 01240180
D1_GAME_ABI uint8_t socket_set_receive_buffer(int32_t s, int32_t bytes);  // 012401d0
D1_GAME_ABI void address_read(Address* a, const char* text);             // 01240240
D1_GAME_ABI void address_read_family(Address* a, uint16_t family, const char* text);  // 01240270
D1_GAME_ABI void address_read_other(Address* a, const char* text);       // 012402a0
D1_GAME_ABI uint64_t address_write(const Address* a, char* to, uint32_t room);  // 012402d0
D1_GAME_ABI uint64_t address_write_family(const Address* a, uint16_t family, char* to, uint32_t room);  // 01240310

D1_GAME_ABI int32_t stream_create(uint8_t blocking);                     // 012a99d0
D1_GAME_ABI uint8_t stream_close(int32_t s);                             // 012a9b40
D1_GAME_ABI int32_t stream_listen(int32_t s, uint16_t port, Address at);  // 012a9b60
D1_GAME_ABI int32_t stream_connect(int32_t s, uint16_t port, Address to);  // 012a9c80
D1_GAME_ABI uint8_t stream_accept(int32_t s, int32_t* made, Address* from, uint16_t* port);  // 012a9da0
D1_GAME_ABI int32_t stream_send(int32_t s, const void* data, uint32_t size);  // 012a9e50
D1_GAME_ABI int32_t stream_receive(int32_t s, void* data, uint32_t size);  // 012a9f00
D1_GAME_ABI uint8_t stream_failed(int32_t s);                            // 012a9f80
D1_GAME_ABI uint8_t stream_writable(int32_t s, int32_t* result);         // 012aa0a0

constexpr uint64_t kStreamBytesSent = 0x02f68ea0, kStreamBytesReceived = 0x02f68ea8;  // int64

}  // namespace d1::demonware
