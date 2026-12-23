// P0103: DemonWare's sockets are the PC's (native/src/pc_socket.h). They never block: both of its callers ask for that, and
// a socket that takes no more is told of at once, where the console could wait 10 ms (datagrams) or a second first. What goes
// wrong is in the port's log, not DemonWare's. The names it looks up are those the backend stands in for.
#include "external_libraries/demonware/platform_socket.h"

#include "pc_network.h"
#include "pc_socket.h"

namespace d1::demonware {
namespace {
using pc::SocketError;
uint32_t number(const Address& a) { return __builtin_bswap32(a.ip); }
bool open(int32_t s) { return s >= 0; }
int32_t result(bool good) { return good ? kSuccess : kFailed; }

// The errors that every call knows; the others are each call's own.
int32_t failure(SocketError e) {
    switch (e) {
    case SocketError::interrupted: return kInterrupted;
    case SocketError::not_a_socket: return kNoSocket;
    case SocketError::would_block: return kWouldBlock;
    default: return kFailed;
    }
}
int32_t send_failure(SocketError e) {
    switch (e) {
    case SocketError::invalid: return kInvalid;
    case SocketError::closed: return kConnectionClosed;
    case SocketError::too_big: return kTooBig;
    case SocketError::no_network: return kUnreachable;
    case SocketError::not_connected: return kNotConnected;
    default: return failure(e);
    }
}
}  // namespace

D1_GAME_ABI int32_t socket_create_enhanced(uint8_t, uint8_t broadcast) {
    const int s = pc::socket_open(pc::SocketKind::datagrams);
    if (!open(s) || !broadcast || pc::socket_allow_broadcast(s, true)) return s;
    pc::socket_close(s);
    return pc::kNoSocket;
}
D1_ENHANCED(0123f870, socket_create_enhanced);

D1_GAME_ABI uint8_t socket_close_enhanced(int32_t* s) {
    if (!open(*s)) return 1;
    const bool good = pc::socket_close(*s);
    *s = pc::kNoSocket;
    return good;
}
D1_ENHANCED(0123fac0, socket_close_enhanced);

D1_GAME_ABI int32_t socket_bind_enhanced(int32_t* s, uint16_t port, Address) {
    return open(*s) ? result(pc::socket_bind(*s, {0, port})) : kNoSocket;
}
D1_ENHANCED(0123faf0, socket_bind_enhanced);

D1_GAME_ABI int32_t socket_send_to_enhanced(int32_t s, uint16_t port, const void* data, uint32_t size, Address to) {
    if (!open(s)) return kNoSocket;
    const int sent = pc::socket_send_to(s, data, int(size), {number(to), port});
    if (sent >= 0) return sent;
    const SocketError e = pc::socket_error();
    return e == SocketError::not_allowed ? kInvalid : e == SocketError::host_down ? kConnectionReset : send_failure(e);
}
D1_ENHANCED(0123fbc0, socket_send_to_enhanced);

D1_GAME_ABI int32_t socket_receive_from_enhanced(int32_t s, Address* from, uint16_t* port, void* data, uint32_t size) {
    if (!open(s)) return kNoSocket;
    pc::SocketAddress a;
    const int got = pc::socket_receive_from(s, data, int(size), a);
    if (got >= 0) {
        from->ip = __builtin_bswap32(a.ip);
        *port = a.port;
        return got;
    }
    const SocketError e = pc::socket_error();
    return e == SocketError::invalid ? kInvalid : e == SocketError::not_connected ? kNotConnected : failure(e);
}
D1_ENHANCED(0123fcf0, socket_receive_from_enhanced);

// (There is nothing to open, close or stop: the backend's address is known.)
D1_GAME_ABI int32_t names_open_enhanced(int32_t* pool) { return *pool = 0; }
D1_ENHANCED(0123fdf0, names_open_enhanced);
D1_GAME_ABI void names_close_enhanced(int32_t, int32_t) {}
D1_ENHANCED(0123ff10, names_close_enhanced);
D1_GAME_ABI void names_stop_enhanced(int32_t) {}
D1_ENHANCED(01240170, names_stop_enhanced);

D1_GAME_ABI uint8_t names_find_enhanced(const char* host, Address* to, uint32_t, int32_t) {
    uint32_t ip;
    if (!pc::network_find(host, ip)) return 0;
    to->ip = __builtin_bswap32(ip);
    to->family = kFamily4;
    return 1;
}
D1_ENHANCED(0123ffd0, names_find_enhanced);

D1_GAME_ABI uint8_t socket_set_send_buffer_enhanced(int32_t s, int32_t bytes) { return pc::socket_set_send_buffer(s, bytes); }
D1_ENHANCED(01240180, socket_set_send_buffer_enhanced);
D1_GAME_ABI uint8_t socket_set_receive_buffer_enhanced(int32_t s, int32_t bytes) { return pc::socket_set_receive_buffer(s, bytes); }
D1_ENHANCED(012401d0, socket_set_receive_buffer_enhanced);

D1_GAME_ABI void address_read_family_enhanced(Address* a, uint16_t family, const char* text) {
    uint32_t ip;
    if (pc::address_read(text, ip)) a->ip = __builtin_bswap32(ip);
    a->family = family;
}
D1_ENHANCED(01240270, address_read_family_enhanced);
D1_GAME_ABI void address_read_enhanced(Address* a, const char* text) { address_read_family_enhanced(a, kFamily4, text); }
D1_ENHANCED(01240240, address_read_enhanced);
D1_GAME_ABI void address_read_other_enhanced(Address* a, const char* text) { address_read_family_enhanced(a, kFamily4, text); }
D1_ENHANCED(012402a0, address_read_other_enhanced);

D1_GAME_ABI uint64_t address_write_enhanced(const Address* a, char* to, uint32_t room) {
    return uint64_t(pc::address_write(number(*a), to, int(room)));
}
D1_ENHANCED(012402d0, address_write_enhanced);
D1_GAME_ABI uint64_t address_write_family_enhanced(const Address* a, uint16_t, char* to, uint32_t room) {
    return address_write_enhanced(a, to, room);
}
D1_ENHANCED(01240310, address_write_family_enhanced);

D1_GAME_ABI int32_t stream_create_enhanced(uint8_t) { return pc::socket_open(pc::SocketKind::stream); }
D1_ENHANCED(012a99d0, stream_create_enhanced);

D1_GAME_ABI uint8_t stream_close_enhanced(int32_t s) { return !open(s) || pc::socket_close(s); }
D1_ENHANCED(012a9b40, stream_close_enhanced);

D1_GAME_ABI int32_t stream_listen_enhanced(int32_t s, uint16_t port, Address) {
    return open(s) ? result(pc::socket_bind(s, {0, port}) && pc::socket_listen(s, 5)) : kNoSocket;
}
D1_ENHANCED(012a9b60, stream_listen_enhanced);

D1_GAME_ABI int32_t stream_connect_enhanced(int32_t s, uint16_t port, Address to) {
    if (!open(s)) return kNoSocket;
    if (pc::socket_connect(s, {number(to), port})) return kSuccess;
    switch (const SocketError e = pc::socket_error()) {
    case SocketError::under_way: return kWouldBlock;
    case SocketError::connected: return kSuccess;
    case SocketError::not_allowed:
    case SocketError::invalid:
    case SocketError::address_unknown: return kInvalid;
    case SocketError::would_block:  // (the system has no port left for it)
    case SocketError::timed_out: return kUnreachable;
    case SocketError::address_used: return kAddressInUse;
    case SocketError::refused: return kRefused;
    default: return failure(e);
    }
}
D1_ENHANCED(012a9c80, stream_connect_enhanced);

D1_GAME_ABI uint8_t stream_accept_enhanced(int32_t s, int32_t* made, Address* from, uint16_t* port) {
    pc::SocketAddress a;
    const int next = open(s) ? pc::socket_accept(s, &a) : pc::kNoSocket;
    if (next == pc::kNoSocket) return 0;
    *port = a.port;
    from->ip = __builtin_bswap32(a.ip);
    *made = next;
    return 1;
}
D1_ENHANCED(012a9da0, stream_accept_enhanced);

D1_GAME_ABI int32_t stream_send_enhanced(int32_t s, const void* data, uint32_t size) {
    if (!open(s)) return kNoSocket;
    const int sent = pc::socket_send(s, data, int(size));
    if (sent >= 0) {
        image_global<int64_t>(kStreamBytesSent) += sent;
        return sent;
    }
    const SocketError e = pc::socket_error();
    return e == SocketError::reset ? kConnectionReset : send_failure(e);
}
D1_ENHANCED(012a9e50, stream_send_enhanced);

D1_GAME_ABI int32_t stream_receive_enhanced(int32_t s, void* data, uint32_t size) {
    if (!open(s)) return kNoSocket;
    const int got = pc::socket_receive(s, data, int(size));
    if (got >= 0) {
        image_global<int64_t>(kStreamBytesReceived) += got;
        return got;
    }
    const SocketError e = pc::socket_error();
    return e == SocketError::invalid || e == SocketError::aborted ? kConnectionReset : failure(e);
}
D1_ENHANCED(012a9f00, stream_receive_enhanced);

D1_GAME_ABI uint8_t stream_failed_enhanced(int32_t s) { return pc::socket_connection(s) == pc::Connection::failed; }
D1_ENHANCED(012a9f80, stream_failed_enhanced);

D1_GAME_ABI uint8_t stream_writable_enhanced(int32_t s, int32_t* result) {
    *result = open(s) ? kSuccess : kNoSocket;
    if (!open(s)) return 0;
    const pc::Connection now = pc::socket_connection(s);
    if (now == pc::Connection::failed) *result = kFailed;
    return now == pc::Connection::made;
}
D1_ENHANCED(012aa0a0, stream_writable_enhanced);

}  // namespace d1::demonware
