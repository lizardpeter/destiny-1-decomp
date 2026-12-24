// The PC's sockets (pc_socket.h).
#include "pc_socket.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "port.h"
#include "net_compat.h"
#include "pc_network.h"
#if D1_WINDOWS
#include <mswsock.h>
#else
#include <sys/uio.h>
#endif

namespace d1::pc {
namespace {
// What datagram sockets get at least: the game reads them once a tick, and 64 KB (what Windows gives) fills up while it is
// held up, say in loading; what comes after that is lost.
constexpr int kDatagramRoom = 512 * 1024;

net::sock of(int s) {
#if D1_WINDOWS
    return s == kNoSocket ? INVALID_SOCKET : SOCKET(uint32_t(s));  // (handles have 32 significant bits)
#else
    return s;
#endif
}
sockaddr_in system_address(SocketAddress a) {
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(a.port);
    to.sin_addr.s_addr = htonl(network_to_socket(a.ip));
    return to;
}
SocketAddress game_address(const sockaddr_in& a) { return {network_from_socket(ntohl(a.sin_addr.s_addr)), ntohs(a.sin_port)}; }
const sockaddr* plain(const sockaddr_in& a) { return reinterpret_cast<const sockaddr*>(&a); }
sockaddr* plain(sockaddr_in& a) { return reinterpret_cast<sockaddr*>(&a); }

bool option(int s, int level, int which, int value) {
    return setsockopt(of(s), level, which, reinterpret_cast<const char*>(&value), sizeof value) == 0;
}
bool at_least(int s, int which, int bytes) {
    int now = 0;
    socklen_t size = sizeof now;
    if (getsockopt(of(s), SOL_SOCKET, which, reinterpret_cast<char*>(&now), &size) == 0 && now >= bytes) return true;
    return option(s, SOL_SOCKET, which, bytes);
}
void fail_with(int number) {
#if D1_WINDOWS
    WSASetLastError(number);
#else
    errno = number;
#endif
}
void log_failure(const char* what, SocketAddress a) {
    const int number = socket_error_number();
    log("net: %s %u.%u.%u.%u:%u failed: %s (%d)", what, a.ip >> 24, a.ip >> 16 & 255, a.ip >> 8 & 255, a.ip & 255, a.port,
        socket_error_name(socket_error()), number);
    fail_with(number);  // (writing the log may have changed it)
}
}  // namespace

int socket_open(SocketKind kind) {
    const bool stream = kind == SocketKind::stream;
    if (!network_on()) {
#if D1_WINDOWS
        fail_with(WSAENETDOWN);
#else
        fail_with(ENETDOWN);
#endif
        return kNoSocket;
    }
#if D1_WINDOWS
    const SOCKET made = WSASocketW(AF_INET, stream ? SOCK_STREAM : SOCK_DGRAM, 0, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
    if (made == INVALID_SOCKET) return kNoSocket;
    const int s = int(uint32_t(made));
    if (!stream) {
        // Windows fails the next read when a packet sent earlier found nobody at its port (as the first ones of two players who
        // are finding each other do), and the read after such a failure is a tick later. No other system does it to a socket
        // that sends to many.
        BOOL no = FALSE;
        DWORD got = 0;
        WSAIoctl(made, SIO_UDP_CONNRESET, &no, sizeof no, nullptr, 0, &got, nullptr, nullptr);
#ifndef SIO_UDP_NETRESET
#define SIO_UDP_NETRESET _WSAIOW(IOC_VENDOR, 15)
#endif
        WSAIoctl(made, SIO_UDP_NETRESET, &no, sizeof no, nullptr, 0, &got, nullptr, nullptr);
    }
#else
    const int s = ::socket(AF_INET, (stream ? SOCK_STREAM : SOCK_DGRAM) | SOCK_CLOEXEC, 0);
    if (s < 0) return kNoSocket;
#endif
    if (!socket_set_blocking(s, false)) {
        const int number = socket_error_number();
        socket_close(s);
        fail_with(number);
        return kNoSocket;
    }
    if (stream) socket_set_no_delay(s, true);
    else at_least(s, SO_RCVBUF, kDatagramRoom), at_least(s, SO_SNDBUF, kDatagramRoom);
    return s;
}
bool socket_close(int s) { return net::close(of(s)) == 0; }
bool socket_set_blocking(int s, bool blocking) { return net::set_nonblocking(of(s), !blocking); }
bool socket_allow_broadcast(int s, bool allow) { return option(s, SOL_SOCKET, SO_BROADCAST, allow); }
bool socket_set_no_delay(int s, bool on) { return option(s, IPPROTO_TCP, TCP_NODELAY, on); }
bool socket_set_send_buffer(int s, int bytes) { return at_least(s, SO_SNDBUF, bytes); }
bool socket_set_receive_buffer(int s, int bytes) { return at_least(s, SO_RCVBUF, bytes); }

bool socket_bind(int s, SocketAddress at) {
    const sockaddr_in a = system_address(at);
    if (::bind(of(s), plain(a), sizeof a) == 0) return true;
    log_failure("taking", at);
    return false;
}
bool socket_listen(int s, int waiting) { return ::listen(of(s), waiting) == 0; }

bool socket_connect(int s, SocketAddress to) {
    const sockaddr_in a = system_address(to);
    if (::connect(of(s), plain(a), sizeof a) == 0) return true;
#if D1_WINDOWS
    if (WSAGetLastError() == WSAEWOULDBLOCK) WSASetLastError(WSAEINPROGRESS);  // the same, by the others' name
#endif
    if (socket_error() != SocketError::under_way) log_failure("connecting to", to);
    return false;
}
int socket_accept(int s, SocketAddress* from) {
    sockaddr_in a{};
    socklen_t size = sizeof a;
#if D1_WINDOWS
    const SOCKET made = ::accept(of(s), plain(a), &size);  // (blocks or not as s does)
    if (made == INVALID_SOCKET) return kNoSocket;
    const int next = int(uint32_t(made));
#else
    const int next = ::accept4(s, plain(a), &size, SOCK_CLOEXEC | (fcntl(s, F_GETFL) & O_NONBLOCK ? SOCK_NONBLOCK : 0));
    if (next < 0) return kNoSocket;
#endif
    socket_set_no_delay(next, true);
    if (from) *from = game_address(a);
    return next;
}
bool socket_bound_to(int s, SocketAddress& at) {
    sockaddr_in a{};
    socklen_t size = sizeof a;
    if (::getsockname(of(s), plain(a), &size) != 0) return false;
    at = game_address(a);
    return true;
}
bool socket_stop_receiving(int s) { return ::shutdown(of(s), 0) == 0; }

int socket_send(int s, const void* data, int size) {
    return int(::send(of(s), static_cast<const char*>(data), size_t(size), MSG_NOSIGNAL));
}
int socket_send_to(int s, const void* data, int size, SocketAddress to) {
    const sockaddr_in a = system_address(to);
    return int(::sendto(of(s), static_cast<const char*>(data), size_t(size), MSG_NOSIGNAL, plain(a), sizeof a));
}
int socket_send_parts(int s, const SocketPart* parts, int count) {
    count = std::clamp(count, 0, kSocketParts);
#if D1_WINDOWS
    WSABUF list[kSocketParts];
    for (int i = 0; i < count; ++i) list[i] = {ULONG(parts[i].size), static_cast<char*>(const_cast<void*>(parts[i].data))};
    DWORD sent = 0;
    return WSASend(of(s), list, DWORD(count), &sent, 0, nullptr, nullptr) == 0 ? int(sent) : -1;
#else
    iovec list[kSocketParts];
    for (int i = 0; i < count; ++i) list[i] = {const_cast<void*>(parts[i].data), size_t(parts[i].size)};
    msghdr m{};
    m.msg_iov = list, m.msg_iovlen = size_t(count);
    return int(::sendmsg(s, &m, MSG_NOSIGNAL));
#endif
}
int socket_receive(int s, void* data, int size) { return int(::recv(of(s), static_cast<char*>(data), size_t(size), 0)); }

int socket_receive_from(int s, void* data, int size, SocketAddress& from) {
    sockaddr_in a{};
    socklen_t bytes = sizeof a;
    int got = int(::recvfrom(of(s), static_cast<char*>(data), size_t(size), 0, plain(a), &bytes));
#if D1_WINDOWS
    if (got < 0 && WSAGetLastError() == WSAEMSGSIZE) got = size;  // it was longer: the room is full
#endif
    if (got >= 0) from = game_address(a);
    return got;
}

// Winsock's select and the others' poll: each is its system's one call for it, and both wake at the packet.
int socket_wait(const int* sockets, int count, int ms) {
    count = std::clamp(count, 0, kSocketsWaited);
#if D1_WINDOWS
    static_assert(FD_SETSIZE >= kSocketsWaited);
    fd_set read;
    FD_ZERO(&read);
    for (int i = 0; i < count; ++i) read.fd_array[read.fd_count++] = of(sockets[i]);
    const timeval wait = {ms / 1000, ms % 1000 * 1000};
    return ::select(0, &read, nullptr, nullptr, &wait);
#else
    pollfd list[kSocketsWaited];
    for (int i = 0; i < count; ++i) list[i] = {sockets[i], POLLIN, 0};
    return ::poll(list, nfds_t(count), ms);
#endif
}
bool socket_has_data(int s) { return socket_wait(&s, 1, 0) > 0; }

int socket_wait_to_send(int s, int ms) {
#if D1_WINDOWS
    // (a connection that fails is told of among the errors)
    fd_set write, error;
    FD_ZERO(&write), FD_ZERO(&error);
    write.fd_array[write.fd_count++] = error.fd_array[error.fd_count++] = of(s);
    const timeval wait = {ms / 1000, ms % 1000 * 1000};
    return ::select(0, nullptr, &write, &error, &wait);
#else
    pollfd p = {s, POLLOUT, 0};
    return ::poll(&p, 1, ms);
#endif
}

Connection socket_connection(int s) {
#if D1_WINDOWS
    // (WSAPoll says nothing of a connection that failed on Windows before 10 2004)
    fd_set write, error;
    FD_ZERO(&write), FD_ZERO(&error);
    write.fd_array[write.fd_count++] = error.fd_array[error.fd_count++] = of(s);
    const timeval now = {};
    const int ready = ::select(0, nullptr, &write, &error, &now);
    const bool bad = ready < 0 || error.fd_count;
#else
    pollfd p = {s, POLLOUT, 0};
    const int ready = ::poll(&p, 1, 0);
    const bool bad = ready < 0 || (p.revents & (POLLERR | POLLHUP | POLLNVAL));
#endif
    if (!bad) return ready ? Connection::made : Connection::under_way;
    int why = 0;
    socklen_t size = sizeof why;
    if (getsockopt(of(s), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&why), &size) == 0 && why) fail_with(why);
    return Connection::failed;
}

int socket_error_number() {
#if D1_WINDOWS
    return WSAGetLastError();
#else
    return errno;
#endif
}
SocketError socket_error() {
#if D1_WINDOWS
    switch (WSAGetLastError()) {
    case 0: return SocketError::none;
    case WSAEWOULDBLOCK:
    case WSAENOBUFS: return SocketError::would_block;  // no room for now
    case WSAEINPROGRESS: return SocketError::under_way;
    case WSAEINTR: return SocketError::interrupted;
    case WSAENOTSOCK:
    case WSAEBADF: return SocketError::not_a_socket;
    case WSAEACCES: return SocketError::not_allowed;
    case WSAEINVAL: return SocketError::invalid;
    case WSAESHUTDOWN: return SocketError::closed;
    case WSAEMSGSIZE: return SocketError::too_big;
    case WSAENETUNREACH: return SocketError::no_network;
    case WSAEHOSTUNREACH: return SocketError::no_host;
    case WSAEHOSTDOWN: return SocketError::host_down;
    case WSAENETRESET:
    case WSAECONNRESET: return SocketError::reset;
    case WSAECONNABORTED: return SocketError::aborted;
    case WSAENOTCONN: return SocketError::not_connected;
    case WSAEISCONN: return SocketError::connected;
    case WSAECONNREFUSED: return SocketError::refused;
    case WSAETIMEDOUT: return SocketError::timed_out;
    case WSAEADDRINUSE: return SocketError::address_used;
    case WSAEADDRNOTAVAIL: return SocketError::address_unknown;
    default: return SocketError::other;
    }
#else
    switch (errno) {
    case 0: return SocketError::none;
    case EAGAIN:
    case ENOBUFS: return SocketError::would_block;
    case EINPROGRESS: return SocketError::under_way;
    case EINTR: return SocketError::interrupted;
    case ENOTSOCK:
    case EBADF: return SocketError::not_a_socket;
    case EPERM:  // a firewall's no
    case EACCES: return SocketError::not_allowed;
    case EINVAL: return SocketError::invalid;
    case EPIPE: return SocketError::closed;
    case EMSGSIZE: return SocketError::too_big;
    case ENETUNREACH: return SocketError::no_network;
    case EHOSTUNREACH: return SocketError::no_host;
    case EHOSTDOWN: return SocketError::host_down;
    case ECONNRESET: return SocketError::reset;
    case ECONNABORTED: return SocketError::aborted;
    case ENOTCONN: return SocketError::not_connected;
    case EISCONN: return SocketError::connected;
    case ECONNREFUSED: return SocketError::refused;
    case ETIMEDOUT: return SocketError::timed_out;
    case EADDRINUSE: return SocketError::address_used;
    case EADDRNOTAVAIL: return SocketError::address_unknown;
    default: return SocketError::other;
    }
#endif
}
const char* socket_error_name(SocketError e) {
    static constexpr const char* kNames[] = {
        "no error", "nothing for now", "under way", "interrupted", "not a socket", "not allowed", "not valid", "closed", "too big",
        "no network", "no such host", "the host is down", "reset by the other end", "aborted", "not connected", "connected already",
        "refused", "no answer in time", "the address is in use", "not an address of this PC's", "failed"};
    static_assert(sizeof kNames / sizeof *kNames == size_t(SocketError::other) + 1);
    return kNames[size_t(e)];
}

bool address_read(const char* text, uint32_t& ip) {
    in_addr a;
    if (inet_pton(AF_INET, text, &a) != 1) return false;
    ip = ntohl(a.s_addr);
    return true;
}
int address_write(uint32_t ip, char* to, int room) {
    char text[16];
    const int size = std::snprintf(text, sizeof text, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255);
    if (size >= room) return 0;
    std::memcpy(to, text, size_t(size) + 1);
    return size;
}

}  // namespace d1::pc
