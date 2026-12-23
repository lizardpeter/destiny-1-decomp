// The PC's sockets (P0103): Winsock on Windows, BSD sockets elsewhere, as the engine's and DemonWare's own functions call
// them. A socket is the PC's own number (Windows' handles fit 32 bits), there is no table of them, and a call that fails
// leaves its reason with the system, where socket_error reads it.
#pragma once
#include <cstdint>

namespace d1::pc {

constexpr int kNoSocket = -1;
struct SocketAddress {
    uint32_t ip;  // the first number is the highest byte
    uint16_t port;
};
enum class SocketKind { datagrams, stream };
enum class SocketError {
    none,
    would_block,
    under_way,  // a connection
    interrupted,
    not_a_socket,
    not_allowed,
    invalid,
    closed,  // this end was closed for sending
    too_big,
    no_network,
    no_host,
    host_down,
    reset,
    aborted,
    not_connected,
    connected,
    refused,
    timed_out,
    address_used,
    address_unknown,
    other,
};
enum class Connection { under_way, made, failed };

// A new socket, which never blocks (kNoSocket if there is none: the game is offline, or the system refuses). Datagrams get
// room for a burst of them; a stream sends what it is given at once.
int socket_open(SocketKind kind);
bool socket_close(int s);
bool socket_set_blocking(int s, bool blocking);
bool socket_allow_broadcast(int s, bool allow);
bool socket_set_no_delay(int s, bool on);
// A wish for more room; less than the PC gives is not taken. (Making a datagram socket's small only loses packets.)
bool socket_set_send_buffer(int s, int bytes);
bool socket_set_receive_buffer(int s, int bytes);

bool socket_bind(int s, SocketAddress at);  // ip 0: every address of this PC's
bool socket_listen(int s, int waiting);
bool socket_connect(int s, SocketAddress to);  // false with under_way: ask socket_connection
int socket_accept(int s, SocketAddress* from);
bool socket_bound_to(int s, SocketAddress& at);
bool socket_stop_receiving(int s);

// How many bytes, or -1. A datagram longer than the room it is given is cut off, as on the console.
int socket_send(int s, const void* data, int size);
int socket_send_to(int s, const void* data, int size, SocketAddress to);
struct SocketPart {
    const void* data;
    int size;
};
constexpr int kSocketParts = 16;
int socket_send_parts(int s, const SocketPart* parts, int count);  // at most kSocketParts, sent as one
int socket_receive(int s, void* data, int size);                   // 0: the other end is done
int socket_receive_from(int s, void* data, int size, SocketAddress& from);

// Waits until one of them has something to read, at most ms: how many have, or -1. At most kSocketsWaited.
constexpr int kSocketsWaited = 64;
int socket_wait(const int* sockets, int count, int ms);
bool socket_has_data(int s);
int socket_wait_to_send(int s, int ms);  // the same for one that is to send, or to connect (then ask socket_connection)
Connection socket_connection(int s);

SocketError socket_error();      // why the thread's last call here failed
int socket_error_number();       // the system's number for it, for a log
const char* socket_error_name(SocketError e);

// "1.2.3.4"
bool address_read(const char* text, uint32_t& ip);
int address_write(uint32_t ip, char* to, int room);  // its length, or 0 if there is no room for it

}  // namespace d1::pc
