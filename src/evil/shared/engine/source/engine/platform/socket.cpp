// The engine's sockets on the console's (include/engine/platform/socket.h). Verified by tests/replay/verify_socket.py.
// The names are made up (records/names.tsv).
#include "engine/platform/socket.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }

struct ConsoleAddress {  // FreeBSD's sockaddr_in
    uint8_t length, family;
    uint16_t port;
    uint32_t ip;
    uint8_t zero[8];
};
struct ConsoleAddress6 {  // its sockaddr_in6, of which the engine hands on only the first 16 bytes
    uint8_t length, family;
    uint16_t port;
    uint32_t flow;
    uint16_t words[8];
    uint32_t scope;
};
static_assert(sizeof(ConsoleAddress6) == 0x1c);
constexpr int32_t kAddressBytes = 16;
constexpr int32_t kSocketLevel = 0xffff, kTcpLevel = 6, kOptionNotBlocking = 0x1200, kOptionError = 0x1007;
struct Time {
    int64_t seconds, microseconds;
};
struct Set {
    uint64_t words[16] = {};
    void add(int32_t s) { words[uint64_t(int64_t(s)) >> 6] |= 1ull << (s & 63); }
    bool has(int32_t s) const { return words[uint64_t(int64_t(s)) >> 6] >> (s & 63) & 1; }
};
int32_t console_select(int32_t end, Set* read, Set* write, Set* error, const Time* wait, const char* name) {
    return call<D1_GAME_ABI int32_t(int32_t, Set*, Set*, Set*, const Time*, const char*)>(0x000a0440)(end, read, write, error, wait, name);
}
int32_t option(int32_t s, int32_t level, int32_t which, const void* value, uint32_t size) {  // setsockopt
    return call<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t, const void*, uint32_t)>(0x012ab090)(s, level, which, value, size);
}
int32_t not_blocking(int32_t s, int32_t on) { return option(s, kSocketLevel, kOptionNotBlocking, &on, 4); }
bool good(int32_t result) { return result >= 0; }

// The engine's address as the console's: false if it is none.
bool console_address(const NetworkAddress* from, SocketAddress* to) {
    if (from->type == kAddress4 || from->type == kAddress4Too) {
        const ConsoleAddress a = {kAddressBytes, 2, __builtin_bswap16(from->port), __builtin_bswap32(from->ip), {}};
        call<D1_GAME_ABI void(SocketAddress*, const void*)>(0x0009b1c0)(to, &a);
        return true;
    }
    if (from->type != kAddress16) return false;
    ConsoleAddress6 a = {sizeof(ConsoleAddress6), 0, __builtin_bswap16(from->port), 0, {}, 0};
    for (int i = 0; i < 8; ++i) a.words[i] = __builtin_bswap16(from->words[i]);
    call<D1_GAME_ABI void(SocketAddress*, const void*)>(0x0009b1c0)(to, &a);
    return true;
}
}  // namespace

D1_GAME_ABI void socket_address_init(SocketAddress* a) {
    *a = {};
    a->bytes[0] = kAddressBytes, a->bytes[1] = 2;
}
D1_FAITHFUL(0009b260, socket_address_init);

D1_GAME_ABI int32_t socket_failure() {
    switch (*call<D1_GAME_ABI const int32_t*()>(0x012aaeb0)()) {  // __error
    case 35: case 36: return kSocketWouldBlock;  // EAGAIN, EINPROGRESS
    case 51: return kSocketNoNetwork;
    case 54: return kSocketReset;
    case 60: return kSocketTimedOut;
    case 61: return kSocketRefused;
    case 65: return kSocketNoHost;
    default: return kSocketUnknown;
    }
}
D1_FAITHFUL(000a0270, socket_failure);

D1_GAME_ABI int32_t socket_open(int32_t kind, int32_t) {
    return call<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t)>(0x012aafc0)(2, kind == 1 ? 2 : kind == 0 ? 1 : 0, 0);  // socket
}
D1_FAITHFUL(000a0310, socket_open);

D1_GAME_ABI int32_t socket_send(int32_t s, const void* data, int32_t size, int32_t flags) {
    return call<D1_GAME_ABI int32_t(int32_t, const void*, int64_t, int32_t)>(0x012aafd0)(s, data, size, flags);  // sceNetSend
}
D1_FAITHFUL(000a0340, socket_send);

D1_GAME_ABI int32_t socket_send_parts(int32_t s, const void* const* data, const int32_t* sizes, int32_t count, int32_t flags) {
    struct Part {
        const void* data;
        int64_t size;
    } parts[16];  // (its callers have two at most; there is no check)
    struct Message {
        void* name;
        uint64_t name_size;
        Part* parts;
        int32_t count, pad;
        void* control;
        uint64_t control_size;
    } message = {nullptr, 0, parts, count, 0, nullptr, 0};
    for (int32_t i = 0; i < count; ++i) parts[i] = {data[i], sizes[i]};
    return call<D1_GAME_ABI int32_t(int32_t, const Message*, int32_t)>(0x012aafe0)(s, &message, flags);  // sceNetSendmsg
}
D1_FAITHFUL(000a0350, socket_send_parts);

D1_GAME_ABI int64_t socket_receive(int32_t s, void* data, int32_t size, int32_t flags) {
    return call<D1_GAME_ABI int64_t(int32_t, void*, int64_t, int32_t)>(0x012aaff0)(s, data, size, flags);  // recv
}
D1_FAITHFUL(000a0400, socket_receive);

D1_GAME_ABI int32_t socket_stop_receiving(int32_t s) {
    return call<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x012ab000)(s, 0);  // shutdown
}
D1_FAITHFUL(000a0410, socket_stop_receiving);

D1_GAME_ABI int32_t socket_close(int32_t s) { return call<D1_GAME_ABI int32_t(int32_t)>(0x012ab010)(s); }  // close
D1_FAITHFUL(000a0420, socket_close);

D1_GAME_ABI int64_t socket_receive_from(int32_t s, void* data, int32_t size, int32_t flags, SocketAddress* from) {
    uint32_t bytes = kAddressBytes;
    return call<D1_GAME_ABI int64_t(int32_t, void*, int64_t, int32_t, SocketAddress*, uint32_t*)>(0x012ab030)(s, data, size, flags, from, &bytes);  // recvfrom
}
D1_FAITHFUL(000a0450, socket_receive_from);

D1_GAME_ABI int32_t socket_accept(int32_t s, SocketAddress* from) {
    uint32_t bytes = kAddressBytes;
    return call<D1_GAME_ABI int32_t(int32_t, SocketAddress*, uint32_t*)>(0x012ab040)(s, from, &bytes);  // accept
}
D1_FAITHFUL(000a04d0, socket_accept);

D1_GAME_ABI int32_t socket_listen(int32_t s, int32_t waiting) {
    return call<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x012ab050)(s, waiting);  // listen
}
D1_FAITHFUL(000a0530, socket_listen);

D1_GAME_ABI int32_t socket_connect(int32_t s, const SocketAddress* to) {
    return call<D1_GAME_ABI int32_t(int32_t, const SocketAddress*, uint32_t)>(0x012ab060)(s, to, kAddressBytes);  // connect
}
D1_FAITHFUL(000a0540, socket_connect);

D1_GAME_ABI int32_t socket_bind(int32_t s, const SocketAddress* at) {
    return call<D1_GAME_ABI int32_t(int32_t, const SocketAddress*, uint32_t)>(0x012ab070)(s, at, kAddressBytes);  // bind
}
D1_FAITHFUL(000a0570, socket_bind);

D1_GAME_ABI int64_t socket_send_to(int32_t s, const void* data, int32_t size, int32_t flags, const SocketAddress* to) {
    return call<D1_GAME_ABI int64_t(int32_t, const void*, int64_t, int32_t, const SocketAddress*, uint32_t)>(0x012ab0a0)(s, data, size, flags, to,
                                                                                                                       kAddressBytes);  // sendto
}
D1_FAITHFUL(000a05f0, socket_send_to);

D1_GAME_ABI int32_t socket_bound_to(int32_t s, SocketAddress* at) {
    uint32_t bytes = kAddressBytes;
    return call<D1_GAME_ABI int32_t(int32_t, SocketAddress*, uint32_t*)>(0x012ab0b0)(s, at, &bytes);  // getsockname
}
D1_FAITHFUL(000a0650, socket_bound_to);

D1_GAME_ABI int32_t socket_set_blocking(int32_t s) { return not_blocking(s, 0); }
D1_FAITHFUL(000a06b0, socket_set_blocking);

D1_GAME_ABI int32_t socket_set_not_blocking(int32_t s) { return not_blocking(s, 1); }
D1_FAITHFUL(000a0700, socket_set_not_blocking);

D1_GAME_ABI uint8_t socket_statistics(int32_t s, SocketStatistics* to) {
    struct ConsoleSocket {  // SceNetSockInfo
        uint8_t name[0x28];
        int8_t type, policy;
        uint8_t unknown_2a[2];
        uint32_t receive_queue, send_queue;  // +0x2c
        uint8_t unknown_34[0x10];
        uint32_t state;  // +0x44
        uint32_t unknown_48;
        uint32_t numbers[8];  // +0x4c
        uint8_t unknown_6c[0x34];
    } info;
    static_assert(offsetof(ConsoleSocket, receive_queue) == 0x2c && offsetof(ConsoleSocket, state) == 0x44 && offsetof(ConsoleSocket, numbers) == 0x4c);
    *to = {};
    if (call<D1_GAME_ABI int32_t(int32_t, ConsoleSocket*, int32_t, int32_t)>(0x012ab0c0)(s, &info, 1, 0) < 0) {  // sceNetGetSockInfo
        call<D1_GAME_ABI int32_t()>(0x000a0270)();
        return 0;
    }
    to->known |= 3;
    to->state = info.state, to->receive_queue = info.receive_queue, to->send_queue = info.send_queue;
    to->type = info.type, to->policy = info.policy;
    to->receive_rate = info.numbers[0], to->send_rate = info.numbers[1];
    for (int i = 0; i < 4; ++i) to->rates[i] = info.numbers[2 + i];
    to->receive_room = info.numbers[6], to->send_room = info.numbers[7];
    return 1;
}
D1_FAITHFUL(000a0a10, socket_statistics);

D1_GAME_ABI int64_t endpoint_send_to(const Endpoint* e, const void* data, int64_t size, const NetworkAddress* to) {
    SocketAddress a;
    if (!console_address(to, &a)) return kEndpointFailed;
    const int32_t sent = call<D1_GAME_ABI int32_t(int32_t, const void*, int32_t, int32_t, const SocketAddress*, const char*)>(0x000a05f0)(
        e->socket, data, int32_t(size), 0, &a, e->name);
    if (good(sent)) return sent;
    switch (call<D1_GAME_ABI int32_t()>(0x000a0270)()) {
    case kSocketWouldBlock: return kEndpointWouldBlock;
    case kSocketNoHost: return kEndpointNoHost;
    default: return kEndpointFailed;
    }
}
D1_FAITHFUL(002e6790, endpoint_send_to);

D1_GAME_ABI uint8_t endpoint_set_option(const Endpoint* e, uint32_t which, int64_t value) {
    if (e->socket == -1) return 0;
    if (which == kConsoleOnly) return 1;
    if (which > kConsoleOnly) return 0;
    const int32_t number = image_global<int32_t>(0x015bb8b0 + uint64_t(which) * 8);  // {option, ?} of each
    if (good(call<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t, const void*, uint32_t, const char*)>(0x000a05e0)(
            e->socket, which == kNoDelay ? kTcpLevel : kSocketLevel, number, &value, 8, e->name)))
        return 1;
    call<D1_GAME_ABI int32_t()>(0x000a0270)();
    return 0;
}
D1_FAITHFUL(002e6910, endpoint_set_option);

D1_GAME_ABI uint8_t endpoint_bind(Endpoint* e, const NetworkAddress* at) {
    if (at->type != kAddress4 && at->type != kAddress4Too && at->type != kAddress16) return 0;
    const NetworkAddress where = *at;
    if (!call<D1_GAME_ABI uint8_t(Endpoint*)>(0x002e6bb0)(e)) return 0;  // opens its socket
    SocketAddress a;
    console_address(&where, &a);
    if (good(call<D1_GAME_ABI int32_t(int32_t, const SocketAddress*, const char*)>(0x000a0570)(e->socket, &a, e->name))) return 1;
    call<D1_GAME_ABI int32_t()>(0x000a0270)();
    return 0;
}
D1_FAITHFUL(002e6a70, endpoint_bind);

D1_GAME_ABI uint8_t endpoint_connect(Endpoint* e, const NetworkAddress* to) {
    if (to->type != kAddress4 && to->type != kAddress4Too && to->type != kAddress16) return 0;
    const NetworkAddress where = *to;
    if (!call<D1_GAME_ABI uint8_t(Endpoint*)>(0x002e6bb0)(e)) return 0;
    if (e->flags & kEndpointConsoleOnly) call<D1_GAME_ABI uint8_t(Endpoint*, uint32_t, int32_t)>(0x002e5150)(e, kConsoleOnly, 1);
    if (!call<D1_GAME_ABI uint8_t(Endpoint*, uint8_t)>(0x002e5210)(e, 0)) {  // not blocking
        call<D1_GAME_ABI int32_t()>(0x000a0270)();
        return 0;
    }
    SocketAddress a;
    console_address(&where, &a);
    if (!good(call<D1_GAME_ABI int32_t(int32_t, const SocketAddress*, const char*)>(0x000a0540)(e->socket, &a, e->name)))
        return call<D1_GAME_ABI int32_t()>(0x000a0270)() == kSocketWouldBlock;  // on its way: 002e78c0 asks later
    e->flags |= kEndpointConnected | kEndpointOpened;
    return 1;
}
D1_FAITHFUL(002e6ce0, endpoint_connect);

D1_GAME_ABI int64_t endpoints_wait(const EndpointWait* of, int64_t count, int64_t ms) {
    const Time wait = {ms / 1000, ms % 1000 * 1000};
    Set read;
    int32_t end = 0;
    const char* name = &image_global<const char>(0x012ad038);
    for (; count > 0; --count, ++of) {
        const EndpointWait* const w = reinterpret_cast<const EndpointWait*>((reinterpret_cast<uintptr_t>(of) + 7) & ~uintptr_t(7));
        if (w->socket == -1) continue;
        read.add(w->socket);
        if (w->socket >= end) end = w->socket + 1;
        name = w->name;
    }
    if (end <= 0) return kEndpointFailed;
    const int32_t ready = console_select(end, &read, nullptr, nullptr, &wait, name);
    if (good(ready)) return ready;
    call<D1_GAME_ABI int32_t()>(0x000a0270)();
    return kEndpointFailed;
}
D1_FAITHFUL(002e7410, endpoints_wait);

D1_GAME_ABI uint8_t endpoint_has_data(const Endpoint* e) {
    if (e->socket == -1) return 0;
    if (e->flags & kEndpointToldOfData) return (e->flags & kEndpointHasData) != 0;
    const Time now = {};
    Set read;
    read.add(e->socket);
    return good(console_select(e->socket + 1, &read, nullptr, nullptr, &now, e->name)) && read.has(e->socket);
}
D1_FAITHFUL(002e77a0, endpoint_has_data);

D1_GAME_ABI uint8_t endpoint_check_connection(Endpoint* e, uint8_t* connected) {
    if (e->socket == -1) return 0;
    const Time now = {};
    Set write, error;
    write.add(e->socket), error.add(e->socket);
    const int32_t ready = console_select(e->socket + 1, nullptr, &write, &error, &now, e->name);
    if (!good(ready)) {
        call<D1_GAME_ABI int32_t()>(0x000a0270)();
        return 0;
    }
    if (!ready) return 1;
    if (error.has(e->socket)) {
        int32_t why = 0;
        uint32_t bytes = 4;
        call<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t, void*, uint32_t*, uint64_t)>(0x000a05d0)(e->socket, kSocketLevel, kOptionError, &why, &bytes, 0);
        return 0;
    }
    if (write.has(e->socket)) {
        e->flags |= kEndpointConnected | kEndpointOpened;
        *connected = 1;
    }
    return 1;
}
D1_FAITHFUL(002e78c0, endpoint_check_connection);

}  // namespace d1::engine::platform
