// This PC's place in the network (pc_network.h).
#include "pc_network.h"

#include <cstdlib>
#include <cstring>
#include <string>

#include "hle.h"
#include "net_compat.h"
#include "settings.h"

namespace d1 {

const char* backend_host() {
    static const char* const host = getenv("D1_BACKEND");
    return host && *host ? host : nullptr;
}

namespace {
// Bungie's, DemonWare's and Sony's names.
constexpr const char* kBackendDomains[] = {
    "deadorbit.net", "gravityshavings.net", "bungie.net", "bungie.com", "demonware.net", "playstation.net", "sonyentertainmentnetwork.com",
};
bool is_backend_name(const std::string& host) {
    for (const char* d : kBackendDomains) {
        const size_t n = std::strlen(d);
        if (host.size() >= n && host.compare(host.size() - n, n, d) == 0 && (host.size() == n || host[host.size() - n - 1] == '.')) return true;
    }
    return false;
}

// The backend's address (0: none), looked up once.
uint32_t backend_address() {
    static const uint32_t found = []() -> uint32_t {
        const char* const host = backend_host();
        if (!host) return 0;
        addrinfo hints{}, *list = nullptr;
        hints.ai_family = AF_INET;
        if (getaddrinfo(host, nullptr, &hints, &list) != 0 || !list) {
            log("net: cannot find the backend '%s'", host);
            return 0;
        }
        const uint32_t ip = ntohl(reinterpret_cast<const sockaddr_in*>(list->ai_addr)->sin_addr.s_addr);
        freeaddrinfo(list);
        log("net: the backend is %s (%u.%u.%u.%u)", host, ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255);
        return ip;
    }();
    return found;
}

constexpr uint32_t kThisPc = 0x7F000001;
bool in_this_pc(uint32_t ip) { return ip >> 24 == 127; }

// The address this PC would send from to reach another. Nothing is sent: a datagram socket's connect only picks the route.
uint32_t address_towards(uint32_t ip) {
    const net::sock s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == net::kInvalid) return 0;
    sockaddr_in to{}, own{};
    to.sin_family = AF_INET, to.sin_port = htons(3074), to.sin_addr.s_addr = htonl(ip);
    socklen_t size = sizeof own;
    const bool found = connect(s, reinterpret_cast<const sockaddr*>(&to), sizeof to) == 0 &&
                       getsockname(s, reinterpret_cast<sockaddr*>(&own), &size) == 0;
    net::close(s);
    return found ? ntohl(own.sin_addr.s_addr) : 0;
}
}  // namespace

bool backend_route(const char* host, uint32_t* addr_be) {
    uint32_t ip;
    if (!pc::network_find(host, ip)) return false;
    *addr_be = htonl(ip);
    return true;
}

namespace pc {

bool network_on() {
    static const bool on = [] {
        const char* const v = getenv("D1_NET");
        return (v && std::strcmp(v, "link") == 0) || getenv("D1_BACKEND") != nullptr;
    }();
    return on;
}

uint32_t network_test_player() {
    static const uint32_t player = [] {
        const char* const v = getenv("D1_NET_ID");
        const int n = v ? std::atoi(v) : 0;
        return n >= 4 && n <= 254 ? uint32_t(n) : 0u;
    }();
    return player;
}

uint32_t network_to_socket(uint32_t ip) {
    const uint32_t player = network_test_player();
    if (!player) return ip;
    if (ip >> 8 == 0x0A0002 && (ip & 255) >= 4) return 0x7F000000 | (ip & 255);
    return ip ? ip : 0x7F000000 | player;
}

uint32_t network_from_socket(uint32_t ip) {
    return network_test_player() && ip >> 8 == 0x7F0000 && (ip & 255) >= 4 ? 0x0A000200 | (ip & 255) : ip;
}

// A backend on this PC has no other players' network, so then it is the one the PC's own traffic goes out on (the address
// asked for is one of those set aside for documents, which no route is special to).
uint32_t network_address() {
    if (const uint32_t player = network_test_player()) return 0x0A000200 | player;
    static const uint32_t own = [] {
        const uint32_t backend = backend_address();
        uint32_t ip = backend && !in_this_pc(backend) ? address_towards(backend) : 0;
        if (!ip) ip = address_towards(0xC0000201);
        if (!ip) ip = kThisPc;
        log("net: this PC is %u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255);
        return ip;
    }();
    return own;
}

// Made up locally (02:D1), then a hash of the player's name and the test player.
void network_machine(uint8_t (&id)[6]) {
    uint32_t h = 2166136261u;
    for (char c : settings().name) h = (h ^ uint8_t(c)) * 16777619u;
    h = (h ^ network_test_player()) * 16777619u;
    const uint8_t m[6] = {0x02, 0xD1, uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h | 1)};
    std::memcpy(id, m, 6);
}

bool network_find(const char* host, uint32_t& ip) {
    if (!host || !is_backend_name(host)) return false;
    ip = backend_address();
    return ip != 0;
}

}  // namespace pc
}  // namespace d1
