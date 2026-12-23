// The PC's sockets (native/src/pc_socket.h) between two ends in this process: what the engine and DemonWare rely on.
// Alone: clang++ -std=c++20 -O2 -Inative/src native/tests/pc_socket_test.cpp native/src/pc_socket.cpp native/src/pc_network.cpp
// (Windows: x86_64-w64-mingw32-clang++ with -static -lws2_32).
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "net_compat.h"
#include "pc_network.h"
#include "pc_socket.h"
#include "settings.h"

using namespace d1::pc;

namespace d1 {
static bool g_quiet = false;
void log(const char* f, ...) {
    if (g_quiet) return;
    va_list a;
    va_start(a, f), std::vprintf(f, a), va_end(a), std::puts("");
}
const Settings& settings() {
    static Settings s;
    s.name = "tester";
    return s;
}
}  // namespace d1

static bool under_wine() {
#if D1_WINDOWS
    return GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
#else
    return false;
#endif
}

static int g_bad = 0;
#define CHECK(x) ((x) ? void() : (std::printf("line %d: %s [%s %d]\n", __LINE__, #x, socket_error_name(socket_error()), socket_error_number()), void(++g_bad)))

using Clock = std::chrono::steady_clock;
static double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }
constexpr uint32_t kHere = 0x7F000001;

static int datagrams(uint16_t& port) {
    const int s = socket_open(SocketKind::datagrams);
    SocketAddress at{};
    CHECK(s != kNoSocket && socket_bind(s, {kHere, 0}) && socket_bound_to(s, at) && at.ip == kHere && at.port);
    port = at.port;
    return s;
}

static void test_datagrams() {
    uint16_t a_port, b_port;
    const int a = datagrams(a_port), b = datagrams(b_port);
    char data[2048];
    SocketAddress from{1, 2};
    CHECK(socket_receive_from(a, data, sizeof data, from) == -1 && socket_error() == SocketError::would_block);
    CHECK(from.ip == 1 && from.port == 2);  // untouched
    CHECK(!socket_has_data(a));
    CHECK(socket_send_to(b, "hello", 5, {kHere, a_port}) == 5);
    CHECK(socket_wait(&a, 1, 1000) == 1 && socket_has_data(a));
    CHECK(socket_receive_from(a, data, sizeof data, from) == 5 && !std::memcmp(data, "hello", 5) && from.ip == kHere && from.port == b_port);
    CHECK(socket_send_to(b, "", 0, {kHere, a_port}) == 0);  // an empty one is one too
    CHECK(socket_wait(&a, 1, 1000) == 1 && socket_receive_from(a, data, sizeof data, from) == 0);
    CHECK(socket_receive_from(a, data, sizeof data, from) == -1 && socket_error() == SocketError::would_block);
    // one that is too long for the room is cut off, and the next is whole
    CHECK(socket_send_to(b, "0123456789", 10, {kHere, a_port}) == 10 && socket_send_to(b, "next", 4, {kHere, a_port}) == 4);
    CHECK(socket_wait(&a, 1, 1000) == 1 && socket_receive_from(a, data, 4, from) == 4 && !std::memcmp(data, "0123", 4) && from.port == b_port);
    CHECK(socket_wait(&a, 1, 1000) == 1 && socket_receive_from(a, data, sizeof data, from) == 4 && !std::memcmp(data, "next", 4));
    static char big[70000];
    CHECK(socket_send_to(b, big, sizeof big, {kHere, a_port}) == -1 && socket_error() == SocketError::too_big);

    // Nobody at the port it is sent to: the reads after it know nothing of it (Windows would fail them).
    uint16_t gone_port;
    socket_close(datagrams(gone_port));
    for (int i = 0; i < 3; ++i) CHECK(socket_send_to(a, "?", 1, {kHere, gone_port}) == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(socket_receive_from(a, data, sizeof data, from) == -1 && socket_error() == SocketError::would_block);
    CHECK(socket_send_to(b, "still", 5, {kHere, a_port}) == 5 && socket_wait(&a, 1, 1000) == 1);
    CHECK(socket_receive_from(a, data, sizeof data, from) == 5);

    // A burst that nobody reads for a while (200 packets of 1,200 bytes) is all there afterwards.
    int sent = 0, got = 0;
    for (int i = 0; i < 200; ++i) sent += socket_send_to(b, big, 1200, {kHere, a_port}) == 1200;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    while (socket_receive_from(a, data, sizeof data, from) == 1200) ++got;
    CHECK(sent == 200 && got == 200);
    std::printf("burst: %d of %d arrived\n", got, sent);

    // Waiting: until the packet, not until the time is up; and no longer than asked.
    const int both[] = {a, b};
    Clock::time_point start = Clock::now();
    CHECK(socket_wait(both, 2, 30) == 0 && ms_since(start) >= 25 && ms_since(start) < 500);
    std::vector<double> late;
    for (int i = 0; i < 20; ++i) {
        Clock::time_point sent_at;
        std::thread other([&, s = b] {
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
            sent_at = Clock::now();
            socket_send_to(s, "now", 3, {kHere, a_port});
        });
        CHECK(socket_wait(both, 2, 2000) == 1);
        const double woke = ms_since(Clock::time_point{});
        other.join();
        late.push_back(woke - std::chrono::duration<double, std::milli>(sent_at - Clock::time_point{}).count());
        CHECK(socket_receive_from(a, data, sizeof data, from) == 3);
    }
    double worst = 0, sum = 0;
    for (double l : late) worst = l > worst ? l : worst, sum += l;
    std::printf("a waiting reader wakes %.3f ms after the packet is sent (%.3f at worst)\n", sum / 20, worst);
    CHECK(sum / 20 < 15);

    CHECK(socket_allow_broadcast(a, true) && socket_set_receive_buffer(a, 1000) && socket_set_send_buffer(a, 1000));
    CHECK(socket_set_blocking(a, true) && socket_set_blocking(a, false));
    uint16_t taken = a_port;
    const int c = socket_open(SocketKind::datagrams);
    d1::g_quiet = true;
    CHECK(!socket_bind(c, {kHere, taken}) && socket_error() == SocketError::address_used);
    if (!under_wine()) CHECK(!socket_bind(c, {0xC0000201, 0}) && socket_error() == SocketError::address_unknown);  // (Wine takes any)
    d1::g_quiet = false;
    CHECK(socket_close(c) && socket_close(a) && socket_close(b));
    CHECK(!socket_bound_to(b, from));
    CHECK(!socket_close(b) && socket_error() == SocketError::not_a_socket);
    CHECK(socket_send_to(b, "x", 1, {kHere, 1}) == -1 && socket_error() == SocketError::not_a_socket);
    CHECK(socket_receive_from(kNoSocket, data, 1, from) == -1 && socket_error() == SocketError::not_a_socket);
}

static Connection settle(int s) {
    Connection c = Connection::under_way;
    for (int i = 0; i < 5000 && c == Connection::under_way; ++i) {
        c = socket_connection(s);
        if (c == Connection::under_way) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return c;
}

static void test_streams() {
    const int door = socket_open(SocketKind::stream);
    SocketAddress at{}, who{};
    CHECK(socket_bind(door, {kHere, 0}) && socket_listen(door, 5) && socket_bound_to(door, at));
    CHECK(socket_accept(door, &who) == kNoSocket && socket_error() == SocketError::would_block);
    const int out = socket_open(SocketKind::stream);
    if (!socket_connect(out, at)) CHECK(socket_error() == SocketError::under_way);
    CHECK(settle(out) == Connection::made);
    CHECK(socket_wait(&door, 1, 1000) == 1);
    const int in = socket_accept(door, &who);
    SocketAddress own{};
    CHECK(in != kNoSocket && socket_bound_to(out, own) && who.ip == own.ip && who.port == own.port);
    int on = 0;
    socklen_t size = sizeof on;
    CHECK(getsockopt(d1::net::sock(out), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&on), &size) == 0 && on);
    on = 0;
    CHECK(getsockopt(d1::net::sock(in), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&on), &size) == 0 && on);

    char data[256];
    CHECK(socket_receive(in, data, sizeof data) == -1 && socket_error() == SocketError::would_block);  // it does not block either
    const SocketPart parts[] = {{"head", 4}, {"", 0}, {"and body", 8}};
    CHECK(socket_send_parts(out, parts, 3) == 12);
    CHECK(socket_wait(&in, 1, 1000) == 1 && socket_receive(in, data, sizeof data) == 12 && !std::memcmp(data, "headand body", 12));
    CHECK(socket_send(in, "reply", 5) == 5 && socket_wait(&out, 1, 1000) == 1 && socket_receive(out, data, sizeof data) == 5);

    // Full: it takes a part, then says so at once, and has room again when the other end has read.
    static char big[1 << 16];
    long sent = 0;
    int n;
    Clock::time_point start = Clock::now();
    while ((n = socket_send(out, big, sizeof big)) > 0 && sent < 1l << 28) sent += n;
    CHECK(n == -1 && socket_error() == SocketError::would_block && sent > 0 && ms_since(start) < 5000);
    long got = 0;
    while (got < sent && socket_wait(&in, 1, 1000) == 1 && (n = socket_receive(in, big, sizeof big)) > 0) got += n;
    CHECK(got == sent && settle(out) == Connection::made);

    // The other end is done, then this one: 0 to read; sending into it fails before long.
    CHECK(socket_close(in) && socket_wait(&out, 1, 1000) == 1 && socket_receive(out, data, sizeof data) == 0);
    CHECK(socket_stop_receiving(out) && !socket_stop_receiving(kNoSocket));
    SocketError why = SocketError::none;
    for (int i = 0; i < 200 && why == SocketError::none; ++i) {
        if (socket_send(out, "x", 1) < 0) why = socket_error();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(why == SocketError::closed || why == SocketError::reset || why == SocketError::aborted);
    socket_close(out);

    // Nobody listens there any more: it is told, whether at the call or later (Windows tries for two seconds first).
    CHECK(socket_close(door));
    const int late = socket_open(SocketKind::stream);
    d1::g_quiet = true;
    if (!socket_connect(late, at) && socket_error() == SocketError::under_way) {
        CHECK(settle(late) == Connection::failed);
        CHECK(socket_error() == SocketError::refused);
    } else {
        CHECK(socket_error() == SocketError::refused);
    }
    d1::g_quiet = false;
    CHECK(socket_receive(late, data, 1) <= 0);
    socket_close(late);
    const int fresh = socket_open(SocketKind::stream);
    CHECK(socket_send(fresh, "x", 1) == -1);
    why = socket_error();
    CHECK(why == SocketError::not_connected || why == SocketError::closed || (under_wine() && why == SocketError::reset));
    socket_close(fresh);
}

// Every error the callers tell apart, by the system's own number for it.
static void test_errors() {
#if D1_WINDOWS
#define SYSTEM(x) WSA##x
    const auto set = [](int n) { WSASetLastError(n); };
#else
#define SYSTEM(x) x
    const auto set = [](int n) { errno = n; };
#endif
    using E = SocketError;
    const struct {
        int number;
        E is;
    } all[] = {{0, E::none}, {SYSTEM(EWOULDBLOCK), E::would_block}, {SYSTEM(ENOBUFS), E::would_block}, {SYSTEM(EINPROGRESS), E::under_way},
               {SYSTEM(EINTR), E::interrupted}, {SYSTEM(ENOTSOCK), E::not_a_socket}, {SYSTEM(EBADF), E::not_a_socket}, {SYSTEM(EACCES), E::not_allowed},
               {SYSTEM(EINVAL), E::invalid},  {SYSTEM(EMSGSIZE), E::too_big}, {SYSTEM(ENETUNREACH), E::no_network},
               {SYSTEM(EHOSTUNREACH), E::no_host}, {SYSTEM(EHOSTDOWN), E::host_down}, {SYSTEM(ECONNRESET), E::reset}, {SYSTEM(ECONNABORTED), E::aborted},
               {SYSTEM(ENOTCONN), E::not_connected}, {SYSTEM(EISCONN), E::connected}, {SYSTEM(ECONNREFUSED), E::refused}, {SYSTEM(ETIMEDOUT), E::timed_out},
               {SYSTEM(EADDRINUSE), E::address_used}, {SYSTEM(EADDRNOTAVAIL), E::address_unknown}, {SYSTEM(ENETDOWN), E::other}, {SYSTEM(EAFNOSUPPORT), E::other}};
#if D1_WINDOWS
    const int closed = WSAESHUTDOWN;
#else
    const int closed = EPIPE;
#endif
    set(closed);
    CHECK(socket_error() == E::closed);
    for (const auto& one : all) {
        set(one.number);
        CHECK(socket_error() == one.is && socket_error_number() == one.number);
    }
}

static void test_addresses() {
    uint32_t ip = 7;
    CHECK(address_read("12.34.56.78", ip) && ip == 0x0C22384E);
    for (const char* bad : {"", "1.2.3", "::1", "256.1.1.1", "1.2.3.4 ", "example.com"}) CHECK(!address_read(bad, ip) && ip == 0x0C22384E);
    char text[17];
    std::memset(text, '~', sizeof text);
    CHECK(address_write(0xFFFFFFFF, text, 16) == 15 && !std::strcmp(text, "255.255.255.255") && text[16] == '~');
    std::memset(text, '~', sizeof text);
    CHECK(address_write(0xFFFFFFFF, text, 15) == 0 && text[0] == '~');
    CHECK(address_write(1, text, 8) == 7 && !std::strcmp(text, "0.0.0.1"));

    const uint32_t own = network_address();
    CHECK(own && own >> 28 != 14);
    CHECK(network_find("stun1.signon.deadorbit.net", ip) && ip == kHere && network_find("bungie.net", ip));
    for (const char* no : {"", "example.com", "notbungie.net", "bungie.net.example.com"}) CHECK(!network_find(no, ip));
    CHECK(!network_find(nullptr, ip));
    uint8_t id[6];
    network_machine(id);
    CHECK(id[0] == 2 && id[1] == 0xD1 && id[5] & 1);
    CHECK(network_to_socket(0x0A000207) == 0x0A000207 && network_from_socket(0x7F000007) == 0x7F000007);
}

// Two of the test players (D1_NET_ID), each its own process.
static int test_player(int me) {
    const uint32_t other = 0x0A000200u | uint32_t(me == 15 ? 16 : 15);
    CHECK(network_address() == (0x0A000200u | uint32_t(me)));
    const int s = socket_open(SocketKind::datagrams);
    CHECK(socket_bind(s, {0, 47174}));
    char data[16];
    SocketAddress from{};
    bool met = false;
    for (int i = 0; i < 2000 && !met; ++i) {
        socket_send_to(s, "hi", 2, {other, 47174});
        met = socket_wait(&s, 1, 10) == 1 && socket_receive_from(s, data, sizeof data, from) == 2;
    }
    for (int i = 0; i < 20; ++i) socket_send_to(s, "hi", 2, {other, 47174});
    CHECK(met && from.ip == other && from.port == 47174);
    return g_bad;
}

int main(int argc, char** argv) {
#if D1_WINDOWS
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    if (argc > 1) {
#if D1_WINDOWS
        _putenv_s("D1_BACKEND", "127.0.0.1"), _putenv_s("D1_NET_ID", argv[1]);
#else
        setenv("D1_BACKEND", "127.0.0.1", 1), setenv("D1_NET_ID", argv[1], 1);
#endif
        return test_player(std::atoi(argv[1])) != 0;
    }
#if D1_WINDOWS
    _putenv_s("D1_BACKEND", "127.0.0.1");
#else
    setenv("D1_BACKEND", "127.0.0.1", 1);
#endif
    test_errors();
    test_addresses();
    test_datagrams();
    test_streams();
    // (Wine puts every 127.0.0.x at 0.0.0.0, so two test players cannot meet there)
    if (!under_wine()) {
        const std::string self = std::string("\"") + argv[0] + "\"";
        int theirs = -1;
        std::thread second([&] { theirs = std::system((self + " 16").c_str()); });
        CHECK(std::system((self + " 15").c_str()) == 0);
        second.join();
        CHECK(theirs == 0);
    }
    std::printf(g_bad ? "%d failed\n" : "pc_socket: all good\n", g_bad);
    return g_bad != 0;
}
