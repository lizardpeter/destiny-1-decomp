// SPDX-License-Identifier: GPL-2.0-or-later
// The sockets the game listens on stay off the network: "any" means the lab address (or loopback where that
// is not on this PC), also for a listen() without a bind. Real sockets on this PC only.
#include "../src/hle_net.c"
#include <assert.h>

void d1_log(const char* fmt, ...) {}
int d1_errno_to_bsd(int e) { return e; }
static int guest_errno;
int* d1_guest_errno(void) { return &guest_errno; }

static u32 bound_to(int s) {
    struct sockaddr_in h = {0};
    socklen_t hl = sizeof h;
    assert(!getsockname(s, (struct sockaddr*)&h, &hl));
    return ntohl(h.sin_addr.s_addr);
}

int main(void) {
#ifdef __APPLE__
    puts("skipped: macOS has 127.0.0.1 only on lo0, the addresses used here are not");
    return 0;
#endif
    static const u8 any[16] = {16, 2};
    unsetenv("D1_NET_SELF");
    unsetenv("D1_NET_REDIRECT");
    // 192.0.2.1 (documentation block) is on no PC: the fallback
    setenv("D1_GUEST_IP", "192.0.2.1", 1);
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    assert(!sceNetBind(s, any, sizeof any) && bound_to(s) == INADDR_LOOPBACK);
    close(s);
    // the guest address when this PC has it
    setenv("D1_GUEST_IP", "127.0.0.9", 1);
    s = socket(AF_INET, SOCK_STREAM, 0);
    assert(!sceNetBind(s, any, sizeof any) && bound_to(s) == 0x7F000009u);
    close(s);
    // contained: beside the relay
    setenv("D1_NET_REDIRECT", "127.0.0.2", 1);
    s = socket(AF_INET, SOCK_STREAM, 0);
    assert(!sceNetListen(s, 1) && bound_to(s) == 0x7F000001u);
    close(s);
    s = socket(AF_INET, SOCK_STREAM, 0);
    assert(!px_listen(s, 1) && bound_to(s) == 0x7F000001u);
    close(s);
    // ports the relay moved (read at the first use, so set only here): the relay's own addresses and no other
    setenv("D1_NET_MOVED_PORTS", "31315=31415,8080=28180", 1);
    static const char* const relay[] = {"127.0.0.2", "127.0.0.1", "127.0.0.9"}; // contained, loop side, lab
    struct in_addr a;
    for (int i = 0; i < 3; i++) {
        assert(inet_pton(AF_INET, relay[i], &a) == 1);
        assert(d1_net_moved_port(a.s_addr, 31315) == 31415 && d1_net_moved_port(a.s_addr, 8080) == 28180);
        assert(d1_net_moved_port(a.s_addr, 443) == 443); // did not move
    }
    assert(inet_pton(AF_INET, "192.0.2.7", &a) == 1 && d1_net_moved_port(a.s_addr, 31315) == 31315);
    puts("guest sockets stay local");
}
