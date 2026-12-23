// P0103: the engine's sockets are the PC's (native/src/pc_socket.h). An endpoint holds the PC's own socket and its address
// goes to the PC's call as it is. No console socket number, address layout, option, set of sockets or errno is left here.
// The engine's own flow around them stays: its endpoints never block, and the thread that reads them waits for 15 ms at most.
#include "engine/platform/socket.h"

#include <algorithm>
#include <cstring>

#include "pc_socket.h"

#if defined(_WIN32)
#include <winsock2.h>
#else
#include <netinet/in.h>
#endif

namespace d1::engine::platform {
namespace {
// The engine's address object: its own code (0009b1d0..0009b290) reads and writes the port and the address where the PC's
// has them too.
static_assert(sizeof(sockaddr_in) == sizeof(SocketAddress) && offsetof(sockaddr_in, sin_port) == 2 && offsetof(sockaddr_in, sin_addr) == 4);
pc::SocketAddress read(const SocketAddress* a) {
    sockaddr_in from;
    std::memcpy(&from, a, sizeof from);
    return {__builtin_bswap32(from.sin_addr.s_addr), __builtin_bswap16(from.sin_port)};
}
void write(SocketAddress* a, pc::SocketAddress of) {
    sockaddr_in to{};
    to.sin_family = AF_INET, to.sin_port = __builtin_bswap16(of.port), to.sin_addr.s_addr = __builtin_bswap32(of.ip);
    std::memcpy(a, &to, sizeof to);
}
// (The engine's 16-byte addresses never worked on the console either, which was handed 16 bytes of a 28-byte one.)
bool usable(const NetworkAddress* a) { return a->type == kAddress4 || a->type == kAddress4Too; }
int32_t done(bool good) { return good ? 0 : -1; }

int64_t endpoint_failure() {
    switch (pc::socket_error()) {
    case pc::SocketError::would_block:
    case pc::SocketError::under_way: return kEndpointWouldBlock;
    case pc::SocketError::no_host: return kEndpointNoHost;
    default: return kEndpointFailed;
    }
}
bool open(Endpoint* e) { return game_function<D1_GAME_ABI uint8_t(Endpoint*)>(0x002e6bb0)(e); }
}  // namespace

D1_GAME_ABI void socket_address_init_enhanced(SocketAddress* a) { write(a, {}); }
D1_ENHANCED(0009b260, socket_address_init_enhanced);

D1_GAME_ABI int32_t socket_failure_enhanced() {
    switch (pc::socket_error()) {
    case pc::SocketError::would_block:
    case pc::SocketError::under_way: return kSocketWouldBlock;
    case pc::SocketError::no_network: return kSocketNoNetwork;
    case pc::SocketError::reset: return kSocketReset;
    case pc::SocketError::timed_out: return kSocketTimedOut;
    case pc::SocketError::refused: return kSocketRefused;
    case pc::SocketError::no_host: return kSocketNoHost;
    default: return kSocketUnknown;
    }
}
D1_ENHANCED(000a0270, socket_failure_enhanced);

D1_GAME_ABI int32_t socket_open_enhanced(int32_t kind, int32_t) {
    return pc::socket_open(kind == 0 ? pc::SocketKind::stream : pc::SocketKind::datagrams);
}
D1_ENHANCED(000a0310, socket_open_enhanced);

// (The flags of the calls that take them are always 0.)
D1_GAME_ABI int32_t socket_send_enhanced(int32_t s, const void* data, int32_t size, int32_t) { return pc::socket_send(s, data, size); }
D1_ENHANCED(000a0340, socket_send_enhanced);

D1_GAME_ABI int32_t socket_send_parts_enhanced(int32_t s, const void* const* data, const int32_t* sizes, int32_t count, int32_t) {
    pc::SocketPart parts[pc::kSocketParts];
    count = std::clamp(count, 0, pc::kSocketParts);
    for (int32_t i = 0; i < count; ++i) parts[i] = {data[i], sizes[i]};
    return pc::socket_send_parts(s, parts, count);
}
D1_ENHANCED(000a0350, socket_send_parts_enhanced);

D1_GAME_ABI int64_t socket_receive_enhanced(int32_t s, void* data, int32_t size, int32_t) { return pc::socket_receive(s, data, size); }
D1_ENHANCED(000a0400, socket_receive_enhanced);

D1_GAME_ABI int32_t socket_stop_receiving_enhanced(int32_t s) { return done(pc::socket_stop_receiving(s)); }
D1_ENHANCED(000a0410, socket_stop_receiving_enhanced);

D1_GAME_ABI int32_t socket_close_enhanced(int32_t s) { return done(pc::socket_close(s)); }
D1_ENHANCED(000a0420, socket_close_enhanced);

D1_GAME_ABI int64_t socket_receive_from_enhanced(int32_t s, void* data, int32_t size, int32_t, SocketAddress* from) {
    pc::SocketAddress a{};
    const int got = pc::socket_receive_from(s, data, size, a);
    if (got >= 0) write(from, a);
    return got;
}
D1_ENHANCED(000a0450, socket_receive_from_enhanced);

D1_GAME_ABI int32_t socket_accept_enhanced(int32_t s, SocketAddress* from) {
    pc::SocketAddress a{};
    const int32_t made = pc::socket_accept(s, &a);
    if (made != pc::kNoSocket) write(from, a);
    return made;
}
D1_ENHANCED(000a04d0, socket_accept_enhanced);

D1_GAME_ABI int32_t socket_listen_enhanced(int32_t s, int32_t waiting) { return done(pc::socket_listen(s, waiting)); }
D1_ENHANCED(000a0530, socket_listen_enhanced);

D1_GAME_ABI int32_t socket_bind_enhanced(int32_t s, const SocketAddress* at) { return done(pc::socket_bind(s, read(at))); }
D1_ENHANCED(000a0570, socket_bind_enhanced);

D1_GAME_ABI int64_t socket_send_to_enhanced(int32_t s, const void* data, int32_t size, int32_t, const SocketAddress* to) {
    return pc::socket_send_to(s, data, size, read(to));
}
D1_ENHANCED(000a05f0, socket_send_to_enhanced);

D1_GAME_ABI int32_t socket_bound_to_enhanced(int32_t s, SocketAddress* at) {
    pc::SocketAddress a{};
    if (!pc::socket_bound_to(s, a)) return -1;
    write(at, a);
    return 0;
}
D1_ENHANCED(000a0650, socket_bound_to_enhanced);

D1_GAME_ABI int32_t socket_set_blocking_enhanced(int32_t s) { return done(pc::socket_set_blocking(s, true)); }
D1_ENHANCED(000a06b0, socket_set_blocking_enhanced);

D1_GAME_ABI int32_t socket_set_not_blocking_enhanced(int32_t s) { return done(pc::socket_set_blocking(s, false)); }
D1_ENHANCED(000a0700, socket_set_not_blocking_enhanced);

// A line in the backend connection's debug report, of the console's rates and queues: it says that there are none.
D1_GAME_ABI uint8_t socket_statistics_enhanced(int32_t, SocketStatistics* to) {
    *to = {};
    return 0;
}
D1_ENHANCED(000a0a10, socket_statistics_enhanced);

D1_GAME_ABI int64_t endpoint_send_to_enhanced(const Endpoint* e, const void* data, int64_t size, const NetworkAddress* to) {
    if (!usable(to)) return kEndpointFailed;
    const int sent = pc::socket_send_to(e->socket, data, int(size), {to->ip, to->port});
    return sent >= 0 ? sent : endpoint_failure();
}
D1_ENHANCED(002e6790, endpoint_send_to_enhanced);

D1_GAME_ABI uint8_t endpoint_set_option_enhanced(const Endpoint* e, uint32_t which, int64_t value) {
    if (e->socket == pc::kNoSocket) return 0;
    switch (which) {
    case kBroadcast: return pc::socket_allow_broadcast(e->socket, value != 0);
    case kSendBuffer: return pc::socket_set_send_buffer(e->socket, int(value));
    case kReceiveBuffer: return pc::socket_set_receive_buffer(e->socket, int(value));
    case kNoDelay: return pc::socket_set_no_delay(e->socket, value != 0);
    case kReuseAddress:  // Nobody asks for the first two. On Windows the first would let another program take our port.
    case kLinger:
    case kConsoleOnly: return 1;
    default: return 0;
    }
}
D1_ENHANCED(002e6910, endpoint_set_option_enhanced);

D1_GAME_ABI uint8_t endpoint_bind_enhanced(Endpoint* e, const NetworkAddress* at) {
    const pc::SocketAddress where = {at->ip, at->port};
    return usable(at) && open(e) && pc::socket_bind(e->socket, where);
}
D1_ENHANCED(002e6a70, endpoint_bind_enhanced);

D1_GAME_ABI uint8_t endpoint_connect_enhanced(Endpoint* e, const NetworkAddress* to) {
    const pc::SocketAddress where = {to->ip, to->port};
    if (!usable(to) || !open(e) || !game_function<D1_GAME_ABI uint8_t(Endpoint*, uint8_t)>(0x002e5210)(e, 0)) return 0;
    if (!pc::socket_connect(e->socket, where)) return pc::socket_error() == pc::SocketError::under_way;
    e->flags |= kEndpointConnected | kEndpointOpened;
    return 1;
}
D1_ENHANCED(002e6ce0, endpoint_connect_enhanced);

D1_GAME_ABI int64_t endpoints_wait_enhanced(const EndpointWait* of, int64_t count, int64_t ms) {
    int sockets[pc::kSocketsWaited], waited = 0;
    for (int64_t i = 0; i < count && waited < pc::kSocketsWaited; ++i)  // (its one caller has two)
        if (of[i].socket != pc::kNoSocket) sockets[waited++] = of[i].socket;
    const int ready = waited ? pc::socket_wait(sockets, waited, int(ms)) : -1;
    return ready >= 0 ? ready : kEndpointFailed;
}
D1_ENHANCED(002e7410, endpoints_wait_enhanced);

D1_GAME_ABI uint8_t endpoint_has_data_enhanced(const Endpoint* e) {
    if (e->socket == pc::kNoSocket) return 0;
    if (e->flags & kEndpointToldOfData) return (e->flags & kEndpointHasData) != 0;
    return pc::socket_has_data(e->socket);
}
D1_ENHANCED(002e77a0, endpoint_has_data_enhanced);

D1_GAME_ABI uint8_t endpoint_check_connection_enhanced(Endpoint* e, uint8_t* connected) {
    if (e->socket == pc::kNoSocket) return 0;
    const pc::Connection now = pc::socket_connection(e->socket);
    if (now == pc::Connection::made) {
        e->flags |= kEndpointConnected | kEndpointOpened;
        *connected = 1;
    }
    return now != pc::Connection::failed;
}
D1_ENHANCED(002e78c0, endpoint_check_connection_enhanced);

}  // namespace d1::engine::platform
