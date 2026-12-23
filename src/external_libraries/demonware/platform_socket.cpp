// DemonWare's sockets on the console's (include/external_libraries/demonware/platform_socket.h). Verified by
// tests/replay/verify_demonware_socket.py. Names: records/names.tsv.
#include "external_libraries/demonware/platform_socket.h"

namespace d1::demonware {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
template <uint64_t kVa, class... A>
int32_t console(A... a) { return call<D1_GAME_ABI int32_t(A...)>(kVa)(a...); }
const char* text(uint64_t va) { return &image_global<const char>(va); }

int32_t console_error() { return *call<D1_GAME_ABI const int32_t*()>(0x012ac340)(); }  // sceNetErrnoLoc
constexpr int32_t kSocketLevel = 0xffff;
int32_t option(int32_t s, int32_t which, const int32_t& value) {  // sceNetSetsockopt
    return console<0x012ac330, int32_t, int32_t, int32_t, const int32_t*, uint32_t>(s, kSocketLevel, which, &value, 4);
}
struct ConsoleAddress {  // SceNetSockaddrIn
    uint8_t length, family;
    uint16_t port;
    uint32_t ip;
    uint8_t zero[8];
};
ConsoleAddress console_address(uint16_t port, uint32_t ip) {
    return {0, 2, call<D1_GAME_ABI uint16_t(uint16_t)>(0x012ac360)(port), ip, {}};  // sceNetHtons
}
uint16_t port_of(const ConsoleAddress& a) { return call<D1_GAME_ABI uint16_t(uint16_t)>(0x012ac3a0)(a.port); }  // sceNetNtohs
int32_t bind_to(int32_t s, uint16_t port) {
    const ConsoleAddress a = console_address(port, 0);
    return console<0x012ac370, int32_t, const ConsoleAddress*, uint32_t>(s, &a, sizeof a);  // sceNetBind
}
int32_t close_socket(int32_t s) { return console<0x012ac350>(s); }  // sceNetSocketClose

// DemonWare's log: kind "err/", channel, file, function, line, message and what goes into it.
struct Place {
    uint64_t kind, channel, file;
};
constexpr Place kSockets = {0x016bc621, 0x016bc626, 0x016bc63d}, kStreams = {0x016ccdd2, 0x016ccdd7, 0x016ccded};
template <class T>
void complain(const Place& p, uint64_t function, uint32_t line, uint64_t message, T value) {
    call<D1_GAME_ABI void(int32_t, const char*, const char*, const char*, const char*, uint32_t, const char*, ...)>(0x0123f1b0)(
        3, text(p.kind), text(p.channel), text(p.file), text(function), line, text(message), value);
}
void name(char* to, uint32_t room, uint64_t format, uint64_t counter) {
    uint32_t& made = image_global<uint32_t>(counter);
    call<D1_GAME_ABI int32_t(char*, uint32_t, const char*, ...)>(0x01228070)(to, room, text(format), made++);
}
}  // namespace

D1_GAME_ABI int32_t socket_create(uint8_t blocking, uint8_t broadcast) {
    char label[11];
    name(label, sizeof label, 0x016bc618, 0x0294e550);
    const int32_t s = console<0x012ac320, const char*, int32_t, int32_t, int32_t>(label, 2, 2, 0);  // sceNetSocket
    if (s < 0) return s;
    const auto fail = [&](uint32_t line, uint64_t message) {
        complain(kSockets, 0x016bc69c, line, message, console_error());
        close_socket(s);
        return -1;
    };
    if (option(s, 0x1105, 10000) < 0) return fail(0x2f, 0x016bc6a3);  // waits 10 ms at most to send
    if (broadcast) {
        if (option(s, 0x20, 1) < 0) return fail(0x40, 0x016bc6d8);
        if (option(s, 0x10000, 1) < 0) return fail(0x4d, 0x016bc70e);
    }
    if (option(s, 0x1200, blocking ^ 1) < 0) return fail(0x5d, 0x016bc744);
    return s;
}
D1_FAITHFUL(0123f870, socket_create);

D1_GAME_ABI uint8_t socket_close(int32_t* s) {
    if (*s < 0) return 1;
    const bool good = close_socket(*s) == 0;
    *s = -1;
    return good;
}
D1_FAITHFUL(0123fac0, socket_close);

D1_GAME_ABI int32_t socket_bind(int32_t* s, uint16_t port, Address) {
    if (*s < 0) return kNoSocket;
    if (bind_to(*s, port) >= 0) return kSuccess;
    complain(kSockets, 0x016bc773, 0x7c, 0x016bc778, console_error());
    return kFailed;
}
D1_FAITHFUL(0123faf0, socket_bind);

D1_GAME_ABI int32_t socket_send_to(int32_t s, uint16_t port, const void* data, uint32_t size, Address to) {
    if (s < 0) return kNoSocket;
    const ConsoleAddress a = console_address(port, to.ip);
    const int32_t sent = console<0x012ac380, int32_t, const void*, uint64_t, int32_t, const ConsoleAddress*, uint32_t>(s, data, size, 0, &a, sizeof a);  // sceNetSendto
    if (sent >= 0) return sent;
    switch (console_error()) {
    case 4: return kInterrupted;
    case 9: return kNoSocket;
    case 13: case 22: return kInvalid;
    case 32: return kConnectionClosed;
    case 35: return kWouldBlock;
    case 40: return kTooBig;
    case 51: return kUnreachable;
    case 57: return kNotConnected;
    case 64: return kConnectionReset;
    default: return kFailed;
    }
}
D1_FAITHFUL(0123fbc0, socket_send_to);

D1_GAME_ABI int32_t socket_receive_from(int32_t s, Address* from, uint16_t* port, void* data, uint32_t size) {
    if (s < 0) return kNoSocket;
    ConsoleAddress a = {};
    uint32_t bytes = sizeof a;
    const int32_t got = console<0x012ac390, int32_t, void*, uint64_t, int32_t, ConsoleAddress*, uint32_t*>(s, data, size, 0x80, &a, &bytes);  // sceNetRecvfrom, not waiting
    if (got >= 0) {
        *port = port_of(a);
        from->ip = a.ip;
        return got;
    }
    switch (console_error()) {
    case 4: return kInterrupted;
    case 9: return kNoSocket;
    case 22: return kInvalid;
    case 35: return kWouldBlock;
    case 57: return kNotConnected;
    default: return kFailed;
    }
}
D1_FAITHFUL(0123fcf0, socket_receive_from);

D1_GAME_ABI int32_t names_open(int32_t* pool) {
    char label[11];
    name(label, sizeof label, 0x016bc7a1, 0x0294e554);
    *pool = console<0x012ab820, const char*, int32_t, int32_t>(label, 0x4000, 0);  // sceNetPoolCreate
    if (*pool < 0) {
        complain(kSockets, 0x016bc7ac, 0x114, 0x016bc7b9, console_error());
        return 0;
    }
    const int32_t resolver = console<0x012ac3b0, const char*, int32_t, int32_t>(label, *pool, 0);  // sceNetResolverCreate
    if (resolver < 0) complain(kSockets, 0x016bc7ac, 0x11d, 0x016bc7dd, console_error());
    return resolver;
}
D1_FAITHFUL(0123fdf0, names_open);

D1_GAME_ABI void names_close(int32_t resolver, int32_t pool) {
    if (resolver >= 0 && console<0x012ac3c0>(resolver) < 0)  // sceNetResolverDestroy
        complain(kSockets, 0x016bc805, 300, 0x016bc816, console_error());
    if (pool >= 0 && console<0x012ab8b0>(pool) != 0)  // sceNetPoolDestroy
        complain(kSockets, 0x016bc805, 0x135, 0x016bc816, console_error());
}
D1_FAITHFUL(0123ff10, names_close);

D1_GAME_ABI uint8_t names_find(const char* host, Address* to, uint32_t, int32_t resolver) {
    Address found;
    call<D1_GAME_ABI void(Address*)>(0x01240220)(&found);
    if (console<0x012ac3d0, int32_t, const char*, Address*, int32_t, int32_t, int32_t>(resolver, host, &found, 1000000, 4, 0) >= 0) {  // sceNetResolverStartNtoa
        const uint16_t pad = to->pad_82;
        *to = found;
        to->pad_82 = pad;
        return 1;
    }
    if (console_error() == 0xe6) complain(kSockets, 0x016bc83f, 0x14a, 0x016bc84d, host);
    else if (console_error() == 0xe8) complain(kSockets, 0x016bc83f, 0x14e, 0x016bc86b, host);
    else complain(kSockets, 0x016bc83f, 0x152, 0x016bc891, console_error());
    return 0;
}
D1_FAITHFUL(0123ffd0, names_find);

D1_GAME_ABI void names_stop(int32_t resolver) { console<0x012ac3e0>(resolver, 0); }  // sceNetResolverAbort
D1_FAITHFUL(01240170, names_stop);

D1_GAME_ABI uint8_t socket_set_send_buffer(int32_t s, int32_t bytes) { return option(s, 0x1001, bytes) == 0; }
D1_FAITHFUL(01240180, socket_set_send_buffer);

D1_GAME_ABI uint8_t socket_set_receive_buffer(int32_t s, int32_t bytes) { return option(s, 0x1002, bytes) == 0; }
D1_FAITHFUL(012401d0, socket_set_receive_buffer);

D1_GAME_ABI void address_read_family(Address* a, uint16_t family, const char* from) {
    console<0x012ab900, int32_t, const char*, Address*>(2, from, a);  // sceNetInetPton
    a->family = family;
}
D1_FAITHFUL(01240270, address_read_family);

D1_GAME_ABI void address_read(Address* a, const char* from) {
    console<0x012ab900, int32_t, const char*, Address*>(2, from, a);
    a->family = kFamily4;
}
D1_FAITHFUL(01240240, address_read);

D1_GAME_ABI void address_read_other(Address* a, const char* from) {
    console<0x012ab900, int32_t, const char*, Address*>(2, from, a);
    a->family = kFamily4;
}
D1_FAITHFUL(012402a0, address_read_other);

D1_GAME_ABI uint64_t address_write(const Address* a, char* to, uint32_t room) {
    if (!call<D1_GAME_ABI const char*(int32_t, const Address*, char*, uint32_t)>(0x012ac3f0)(2, a, to, room)) return 0;  // sceNetInetNtop
    return call<D1_GAME_ABI uint64_t(const char*)>(0x012aa810)(to);  // strlen
}
D1_FAITHFUL(012402d0, address_write);

D1_GAME_ABI uint64_t address_write_family(const Address* a, uint16_t, char* to, uint32_t room) {
    if (!call<D1_GAME_ABI const char*(int32_t, const Address*, char*, uint32_t)>(0x012ac3f0)(2, a, to, room)) return 0;
    return call<D1_GAME_ABI uint64_t(const char*)>(0x012aa810)(to);
}
D1_FAITHFUL(01240310, address_write_family);

D1_GAME_ABI int32_t stream_create(uint8_t blocking) {
    char label[12];
    name(label, sizeof label, 0x016ccdc8, 0x02959eac);
    const int32_t s = console<0x012ac320, const char*, int32_t, int32_t, int32_t>(label, 2, 1, 0);
    if (s < 0) return s;
    const auto fail = [&](uint32_t line, uint64_t message) {
        complain(kStreams, 0x016cce52, line, message, console_error());
        close_socket(s);
        return -1;
    };
    if (option(s, 0x1105, 1000000) < 0) return fail(0x2b, 0x016cce59);  // waits a second at most to send
    if (option(s, 0x1200, blocking ^ 1) < 0) return fail(0x3c, 0x016cce8e);
    return s;
}
D1_FAITHFUL(012a99d0, stream_create);

D1_GAME_ABI uint8_t stream_close(int32_t s) { return s < 0 || close_socket(s) == 0; }
D1_FAITHFUL(012a9b40, stream_close);

D1_GAME_ABI int32_t stream_listen(int32_t s, uint16_t port, Address) {
    if (s < 0) return kNoSocket;
    if (bind_to(s, port) < 0) {
        complain(kStreams, 0x016ccebf, 0x5e, 0x016ccec4, console_error());
        return kFailed;
    }
    if (console<0x012acf50>(s, 5) < 0) {  // sceNetListen
        complain(kStreams, 0x016ccebf, 0x65, 0x016cceed, console_error());
        return kFailed;
    }
    return kSuccess;
}
D1_FAITHFUL(012a9b60, stream_listen);

D1_GAME_ABI int32_t stream_connect(int32_t s, uint16_t port, Address to) {
    if (s < 0) return kNoSocket;
    const ConsoleAddress a = console_address(port, to.ip);
    if (console<0x012acf60, int32_t, const ConsoleAddress*, uint32_t>(s, &a, sizeof a) >= 0) return kSuccess;  // sceNetConnect
    switch (console_error()) {
    case 4: return kInterrupted;
    case 9: return kNoSocket;
    case 13: case 22: case 49: return kInvalid;
    case 35: case 60: return kUnreachable;
    case 36: return kWouldBlock;
    case 48: return kAddressInUse;
    case 56: return kSuccess;
    case 61: return kRefused;
    default: return kFailed;
    }
}
D1_FAITHFUL(012a9c80, stream_connect);

D1_GAME_ABI uint8_t stream_accept(int32_t s, int32_t* made, Address* from, uint16_t* port) {
    if (s < 0) return 0;
    ConsoleAddress a = console_address(*port, from->ip);
    uint32_t bytes = sizeof a;
    const int32_t next = console<0x012acf70, int32_t, ConsoleAddress*, uint32_t*>(s, &a, &bytes);  // sceNetAccept
    if (next < 0) return 0;
    *port = port_of(a);
    from->ip = a.ip;
    *made = next;
    return 1;
}
D1_FAITHFUL(012a9da0, stream_accept);

D1_GAME_ABI int32_t stream_send(int32_t s, const void* data, uint32_t size) {
    if (s < 0) return kNoSocket;
    const int32_t sent = console<0x012aafd0, int32_t, const void*, uint64_t, int32_t>(s, data, size, 0);  // sceNetSend
    if (sent >= 0) {
        image_global<int64_t>(kStreamBytesSent) += sent;
        return sent;
    }
    switch (console_error()) {
    case 4: return kInterrupted;
    case 9: return kNoSocket;
    case 22: return kInvalid;
    case 32: return kConnectionClosed;
    case 35: return kWouldBlock;
    case 40: return kTooBig;
    case 51: return kUnreachable;
    case 54: return kConnectionReset;
    case 57: return kNotConnected;
    default: return kFailed;
    }
}
D1_FAITHFUL(012a9e50, stream_send);

D1_GAME_ABI int32_t stream_receive(int32_t s, void* data, uint32_t size) {
    if (s < 0) return kNoSocket;
    const int32_t got = console<0x012acf80, int32_t, void*, uint64_t, int32_t>(s, data, size, 0x80);  // sceNetRecv, not waiting
    if (got >= 0) {
        image_global<int64_t>(kStreamBytesReceived) += got;
        return got;
    }
    switch (console_error()) {
    case 4: return kInterrupted;
    case 9: return kNoSocket;
    case 22: case 53: return kConnectionReset;
    case 35: return kWouldBlock;
    default: return kFailed;
    }
}
D1_FAITHFUL(012a9f00, stream_receive);

namespace {
// The error a socket has kept (SO_ERROR), or why there is none to be had.
bool kept_error(int32_t s, int32_t& error) {
    uint32_t bytes = 4;
    if (console<0x012acf90, int32_t, int32_t, int32_t, int32_t*, uint32_t*>(s, kSocketLevel, 0x1007, &error, &bytes) >= 0) return true;  // sceNetGetsockopt
    error = console_error();
    return false;
}
struct ConsoleEvent {  // SceNetEpollEvent
    uint32_t events, reserved;
    uint64_t id, data;
};
constexpr uint32_t kEventWrite = 2, kEventError = 8;
}  // namespace

D1_GAME_ABI uint8_t stream_failed(int32_t s) {
    int32_t error;
    if (!kept_error(s, error)) complain(kStreams, 0x016ccf1b, 0x135, 0x016ccf30, error);
    else if (error) complain(kStreams, 0x016ccf1b, 0x13a, 0x016ccf59, error);
    else return 0;
    return 1;
}
D1_FAITHFUL(012a9f80, stream_failed);

D1_GAME_ABI uint8_t stream_writable(int32_t s, int32_t* result) {
    *result = kSuccess;
    if (s < 0) {
        *result = kNoSocket;
        return 0;
    }
    const int32_t waiting = console<0x012acfa0, const char*, int32_t>(text(0x016ccf6a), 0);  // sceNetEpollCreate
    if (waiting < 0) {
        complain(kStreams, 0x016ccf7e, 0x154, 0x016ccf89, console_error());
        *result = kFailed;
        return 0;
    }
    uint8_t writable = 0;
    ConsoleEvent wanted = {kEventWrite | kEventError, 0, uint64_t(int64_t(s)), 0}, event;
    if (console<0x012acfb0, int32_t, int32_t, int32_t, ConsoleEvent*>(waiting, 1, s, &wanted) < 0) {  // sceNetEpollControl
        complain(kStreams, 0x016ccf7e, 0x163, 0x016ccfb2, console_error());
        *result = kFailed;
    } else if (console<0x012acfc0, int32_t, ConsoleEvent*, int32_t, int32_t>(waiting, &event, 1, 0) > 0) {  // sceNetEpollWait
        if (event.events & kEventError) {
            int32_t error;
            const bool kept = kept_error(s, error);
            complain(kStreams, 0x016ccf7e, kept ? 0x180 : 0x17c, kept ? 0x016ccf59 : 0x016ccf30, error);
            *result = kFailed;
        } else {
            writable = (event.events & kEventWrite) != 0;
        }
    }
    console<0x012acfd0>(waiting);  // sceNetEpollDestroy
    return writable;
}
D1_FAITHFUL(012aa0a0, stream_writable);

}  // namespace d1::demonware
