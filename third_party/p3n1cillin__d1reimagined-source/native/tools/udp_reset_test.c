// SPDX-License-Identifier: GPL-2.0-or-later
// Windows only: a datagram sent to a port nobody listens on must not make the next recvfrom fail. Winsock reports
// the answer "port unreachable" there as ECONNRESET unless told not to; the game takes that for a broken socket.
#ifdef NDEBUG
#error This standalone regression requires assertions; compile with -UNDEBUG.
#endif
#define D1N_IMPL
#include "netcompat.h"
#include <assert.h>
#include <pthread.h>
#include <errno.h>

// win_net.c's table lock is win32.c's; one thread here needs none
int d1w_mutex_lock(pthread_mutex_t* m) { return 0; }
int d1w_mutex_unlock(pthread_mutex_t* m) { return 0; }

static int udp(struct sockaddr_in* a) {
    int s = d1n_socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    *a = (struct sockaddr_in){.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    assert(s >= 0 && !d1n_bind(s, (struct sockaddr*)a, sizeof *a));
    socklen_t l = sizeof *a;
    assert(!d1n_getsockname(s, (struct sockaddr*)a, &l));
    return s;
}

// A thread waits in recv on a TCP socket and another one sends on it: the send must not wait for the recv.
static int tcp;
static DWORD WINAPI listener(void* got) {
    *(long long*)got = d1n_recv(tcp, (char[8]){0}, 8, 0);
    return 0;
}
static DWORD WINAPI sender(void* sent) {
    *(long long*)sent = d1n_send(tcp, "hi", 2, 0);
    return 0;
}
static void send_beside_recv(void) {
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t l = sizeof a;
    int host = d1n_socket(AF_INET, SOCK_STREAM, 0), ends[2];
    assert(host >= 0 && !d1n_bind(host, (struct sockaddr*)&a, sizeof a) && !d1n_listen(host, 1));
    assert(!d1n_getsockname(host, (struct sockaddr*)&a, &l));
    ends[0] = d1n_socket(AF_INET, SOCK_STREAM, 0);
    assert(ends[0] >= 0 && !d1n_connect(ends[0], (struct sockaddr*)&a, sizeof a));
    ends[1] = d1n_accept(host, NULL, NULL);
    assert(ends[1] >= 0);
    for (int i = 0; i < 2; i++) {  // a socket of our own, and an accepted one
        long long got = -1, sent = -1;
        tcp = ends[i];
        HANDLE r = CreateThread(NULL, 0, listener, &got, 0, NULL);
        Sleep(200);  // it waits in recv by now
        HANDLE w = CreateThread(NULL, 0, sender, &sent, 0, NULL);
        assert(WaitForSingleObject(w, 5000) == WAIT_OBJECT_0 && sent == 2);
        assert(d1n_send(ends[!i], "bye", 3, 0) == 3);
        assert(WaitForSingleObject(r, 5000) == WAIT_OBJECT_0 && got == 3);
        CloseHandle(r); CloseHandle(w);
        assert(d1n_recv(ends[!i], (char[8]){0}, 8, 0) == 2);
    }
    d1n_close(ends[0]); d1n_close(ends[1]); d1n_close(host);
}

int main(void) {
    send_beside_recv();
    struct sockaddr_in me, gone, from;
    int s = udp(&me), g = udp(&gone);
    assert(!d1n_close(g));
    char b[8];
    for (int i = 0; i < 3; i++) {
        assert(d1n_sendto(s, "x", 1, 0, (struct sockaddr*)&gone, sizeof gone) == 1);
        Sleep(50);
        socklen_t l = sizeof from;
        errno = 0;
        assert(d1n_recvfrom(s, b, sizeof b, 0, (struct sockaddr*)&from, &l) == -1 && errno == EAGAIN);
    }
    // the socket still works
    assert(d1n_sendto(s, "ok", 2, 0, (struct sockaddr*)&me, sizeof me) == 2);
    Sleep(50);
    socklen_t l = sizeof from;
    assert(d1n_recvfrom(s, b, sizeof b, 0, (struct sockaddr*)&from, &l) == 2 && b[0] == 'o');
    return d1n_close(s);
}
