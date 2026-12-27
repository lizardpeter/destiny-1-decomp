// SPDX-License-Identifier: GPL-2.0-or-later
// d1native on Windows: the socket and epoll calls of hle_net.c and shadnet.c over Winsock. Descriptors the
// guest sees are small ints (win32/netcompat.h); failures set errno to the POSIX value the sources test.
#ifdef _WIN32
#define D1N_IMPL
#include "netcompat.h"
#include "guest_time.h"
#include <mswsock.h>
#include <errno.h>
#include <pthread.h>
#include <string.h>

static SOCKET socks[D1W_SOCK_MAX];
static pthread_mutex_t tab_lock = PTHREAD_MUTEX_INITIALIZER;
static INIT_ONCE wsa_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK wsa_init_cb(PINIT_ONCE o, PVOID p, PVOID* c) {
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
    return TRUE;
}
void d1n_init(void) { InitOnceExecuteOnce(&wsa_once, wsa_init_cb, NULL, NULL); }

static int map_err(int e) {
    switch (e) {
    case WSAEWOULDBLOCK: return EAGAIN;
    case WSAEINPROGRESS: return EINPROGRESS;
    case WSAEALREADY: return EALREADY;
    case WSAECONNREFUSED: return ECONNREFUSED;
    case WSAECONNRESET: case WSAECONNABORTED: return ECONNRESET;
    case WSAENOTCONN: return ENOTCONN;
    case WSAEADDRINUSE: return EADDRINUSE;
    case WSAEADDRNOTAVAIL: return EADDRNOTAVAIL;
    case WSAENETUNREACH: return ENETUNREACH;
    case WSAEHOSTUNREACH: return EHOSTUNREACH;
    case WSAEISCONN: return EISCONN;
    case WSAEMSGSIZE: return EMSGSIZE;
    case WSAETIMEDOUT: return ETIMEDOUT;
    case WSAEINTR: return EINTR;
    case WSAEINVAL: return EINVAL;
    case WSAEBADF: case WSAENOTSOCK: return EBADF;
    case WSAEAFNOSUPPORT: return EAFNOSUPPORT;
    case WSAEPROTONOSUPPORT: return EPROTONOSUPPORT;
    case WSAESHUTDOWN: case WSAENETDOWN: return EPIPE;
    case WSAEACCES: return EACCES;
    default: return e ? EIO : 0;
    }
}
static int fail(void) {
    errno = map_err(WSAGetLastError());
    return -1;
}

// a transfer that ran into the socket's own time limit: "try again", as on Linux
static int io_fail(SOCKET s, int limit) {
    int e = WSAGetLastError(), n = sizeof(DWORD);
    DWORD ms = 0;
    if (e == WSAETIMEDOUT && !getsockopt(s, SOL_SOCKET, limit, (char*)&ms, &n) && ms) e = WSAEWOULDBLOCK;
    errno = map_err(e);
    return -1;
}

int d1n_is_net_fd(int fd) { return fd >= D1W_SOCK_BASE && fd < D1W_SOCK_BASE + D1W_SOCK_MAX; }
static SOCKET get(int fd) {
    SOCKET s = INVALID_SOCKET;
    if (d1n_is_net_fd(fd)) {
        pthread_mutex_lock(&tab_lock);
        s = socks[fd - D1W_SOCK_BASE] ? socks[fd - D1W_SOCK_BASE] : INVALID_SOCKET;
        pthread_mutex_unlock(&tab_lock);
    }
    if (s == INVALID_SOCKET) WSASetLastError(WSAENOTSOCK);
    return s;
}
static int add(SOCKET s) {
    pthread_mutex_lock(&tab_lock);
    for (int i = 0; i < D1W_SOCK_MAX; i++)
        if (!socks[i]) { socks[i] = s; pthread_mutex_unlock(&tab_lock); return D1W_SOCK_BASE + i; }
    pthread_mutex_unlock(&tab_lock);
    closesocket(s);
    errno = EMFILE;
    return -1;
}
uintptr_t d1n_native(int fd) { SOCKET s = get(fd); return (uintptr_t)s; }

// ---- epoll over WSAPoll
#define EP_MAX 16
#define EP_ITEMS 256
static struct { int used, n; struct { int fd; uint32_t ev; } it[EP_ITEMS]; } eps[EP_MAX];
static pthread_mutex_t ep_lock = PTHREAD_MUTEX_INITIALIZER;

int d1n_close(int fd) {
    if (fd >= D1W_EP_BASE && fd < D1W_EP_BASE + EP_MAX) {
        pthread_mutex_lock(&ep_lock);
        eps[fd - D1W_EP_BASE].used = 0;
        pthread_mutex_unlock(&ep_lock);
        return 0;
    }
    if (!d1n_is_net_fd(fd)) return -2;
    pthread_mutex_lock(&tab_lock);
    SOCKET s = socks[fd - D1W_SOCK_BASE];
    socks[fd - D1W_SOCK_BASE] = 0;
    pthread_mutex_unlock(&tab_lock);
    if (!s) { errno = EBADF; return -1; }
    return closesocket(s) ? fail() : 0;
}

int d1n_socket(int af, int type, int proto) {
    d1n_init();
    // Overlapped, as socket() makes them: on any other kind a send waits until the recv of another thread has ended.
    SOCKET s = WSASocketW(af, type & ~SOCK_NONBLOCK, proto, NULL, 0, WSA_FLAG_OVERLAPPED);
    if (s == INVALID_SOCKET) return fail();
    if ((type & ~SOCK_NONBLOCK) == SOCK_DGRAM) {
        // Otherwise a datagram to a port that isn't open yet makes a later recvfrom fail with ECONNRESET, which
        // the game takes for a broken socket. The console never does that for UDP.
        BOOL report = FALSE;
        DWORD n = 0;
        WSAIoctl(s, SIO_UDP_CONNRESET, &report, sizeof report, NULL, 0, &n, NULL, NULL);
    }
    int fd = add(s);
    if (fd >= 0 && (type & SOCK_NONBLOCK)) d1n_nonblock(fd, 1);
    return fd;
}
int d1n_bind(int fd, const struct sockaddr* a, socklen_t l) {
    SOCKET s = get(fd);
    return s == INVALID_SOCKET || bind(s, a, l) ? fail() : 0;
}
int d1n_listen(int fd, int b) {
    SOCKET s = get(fd);
    return s == INVALID_SOCKET || listen(s, b) ? fail() : 0;
}
int d1n_connect(int fd, const struct sockaddr* a, socklen_t l) {
    SOCKET s = get(fd);
    if (s != INVALID_SOCKET && !connect(s, a, l)) return 0;
    if (WSAGetLastError() == WSAEWOULDBLOCK) { errno = EINPROGRESS; return -1; }
    return fail();
}
int d1n_accept(int fd, struct sockaddr* a, socklen_t* l) {
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    int n = l ? (int)*l : 0;
    SOCKET c = accept(s, a, l ? &n : NULL);
    if (c == INVALID_SOCKET) return fail();
    if (l) *l = (socklen_t)n;
    return add(c);
}
int d1n_nonblock(int fd, int on) {
    static unsigned char nb[D1W_SOCK_MAX]; // Winsock cannot read the flag back
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    if (on < 0) return nb[fd - D1W_SOCK_BASE];
    u_long v = on != 0;
    if (ioctlsocket(s, FIONBIO, &v)) return fail();
    nb[fd - D1W_SOCK_BASE] = (unsigned char)v;
    return 0;
}
// MSG_DONTWAIT on a blocking socket: look first, answer EAGAIN when nothing is there
static int not_ready(SOCKET s, short ev) {
    WSAPOLLFD p = {s, ev, 0};
    return WSAPoll(&p, 1, 0) == 0;
}
long long d1n_send(int fd, const void* b, size_t n, int flags) {
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    if ((flags & MSG_DONTWAIT) && not_ready(s, POLLWRNORM)) { errno = EAGAIN; return -1; }
    int r = send(s, b, (int)(n > 0x7fffffff ? 0x7fffffff : n), flags & ~MSG_DONTWAIT);
    return r < 0 ? io_fail(s, SO_SNDTIMEO) : r;
}
long long d1n_recv(int fd, void* b, size_t n, int flags) {
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    if ((flags & MSG_DONTWAIT) && not_ready(s, POLLRDNORM)) { errno = EAGAIN; return -1; }
    int r = recv(s, b, (int)(n > 0x7fffffff ? 0x7fffffff : n), flags & ~MSG_DONTWAIT);
    return r < 0 ? io_fail(s, SO_RCVTIMEO) : r;
}
long long d1n_sendto(int fd, const void* b, size_t n, int flags, const struct sockaddr* a, socklen_t l) {
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    int r = sendto(s, b, (int)n, flags & ~MSG_DONTWAIT, a, l);
    return r < 0 ? io_fail(s, SO_SNDTIMEO) : r;
}
long long d1n_recvfrom(int fd, void* b, size_t n, int flags, struct sockaddr* a, socklen_t* l) {
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    if ((flags & MSG_DONTWAIT) && not_ready(s, POLLRDNORM)) { errno = EAGAIN; return -1; }
    int al = l ? (int)*l : 0;
    int r = recvfrom(s, b, (int)n, flags & ~MSG_DONTWAIT, a, l ? &al : NULL);
    if (l) *l = (socklen_t)al;
    return r < 0 ? io_fail(s, SO_RCVTIMEO) : r;
}
long long d1n_sendmsg(int fd, const struct msghdr* m, int flags) {
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    WSABUF wb[16];
    int n = m->msg_iovlen > 16 ? 16 : m->msg_iovlen;
    for (int i = 0; i < n; i++) { wb[i].buf = m->msg_iov[i].iov_base; wb[i].len = (ULONG)m->msg_iov[i].iov_len; }
    DWORD sent = 0;
    if (WSASendTo(s, wb, n, &sent, 0, m->msg_name, m->msg_namelen, NULL, NULL)) return io_fail(s, SO_SNDTIMEO);
    return sent;
}
int d1n_setsockopt(int fd, int level, int opt, const void* v, socklen_t l) {
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    DWORD ms;
    struct linger lg;
    if (level == SOL_SOCKET && (opt == SO_SNDTIMEO || opt == SO_RCVTIMEO) && l == sizeof(struct timeval)) {
        ms = tv_ms(*(const struct timeval*)v); // Winsock wants milliseconds
        v = &ms; l = sizeof ms;
    } else if (level == SOL_SOCKET && opt == SO_LINGER && l == 8) {
        lg.l_onoff = (u_short)((const int*)v)[0]; lg.l_linger = (u_short)((const int*)v)[1];
        v = &lg; l = sizeof lg;
    }
    return setsockopt(s, level, opt, v, l) ? fail() : 0;
}
int d1n_getsockopt(int fd, int level, int opt, void* v, socklen_t* l) {
    SOCKET s = get(fd);
    if (s == INVALID_SOCKET) return fail();
    int n = l ? (int)*l : 0;
    if (level == SOL_SOCKET && (opt == SO_SNDTIMEO || opt == SO_RCVTIMEO) && n == sizeof(struct timeval)) {
        DWORD ms;
        n = sizeof ms;
        if (getsockopt(s, level, opt, (char*)&ms, &n)) return fail();
        *(struct timeval*)v = (struct timeval){ms / 1000, ms % 1000 * 1000};
        return 0;
    }
    if (getsockopt(s, level, opt, v, &n)) return fail();
    if (l) *l = (socklen_t)n;
    if (level == SOL_SOCKET && opt == SO_ERROR && n == 4) *(int*)v = map_err(*(int*)v);
    return 0;
}
int d1n_shutdown(int fd, int how) {
    SOCKET s = get(fd);
    return s == INVALID_SOCKET || shutdown(s, how) ? fail() : 0;
}
int d1n_getsockname(int fd, struct sockaddr* a, socklen_t* l) {
    SOCKET s = get(fd);
    int n = (int)*l;
    if (s == INVALID_SOCKET || getsockname(s, a, &n)) return fail();
    *l = (socklen_t)n;
    return 0;
}
int d1n_getpeername(int fd, struct sockaddr* a, socklen_t* l) {
    SOCKET s = get(fd);
    int n = (int)*l;
    if (s == INVALID_SOCKET || getpeername(s, a, &n)) return fail();
    *l = (socklen_t)n;
    return 0;
}

int d1n_epoll_create(int flags) {
    pthread_mutex_lock(&ep_lock);
    for (int i = 0; i < EP_MAX; i++)
        if (!eps[i].used) { eps[i].used = 1; eps[i].n = 0; pthread_mutex_unlock(&ep_lock); return D1W_EP_BASE + i; }
    pthread_mutex_unlock(&ep_lock);
    errno = EMFILE;
    return -1;
}
int d1n_epoll_ctl(int ep, int op, int fd, struct epoll_event* ev) {
    if (ep < D1W_EP_BASE || ep >= D1W_EP_BASE + EP_MAX || !eps[ep - D1W_EP_BASE].used) { errno = EBADF; return -1; }
    int r = 0;
    pthread_mutex_lock(&ep_lock);
    typeof(eps[0])* e = &eps[ep - D1W_EP_BASE];
    int at = -1;
    for (int i = 0; i < e->n; i++) if (e->it[i].fd == fd) at = i;
    if (op == EPOLL_CTL_ADD) {
        if (at >= 0) { errno = EEXIST; r = -1; }
        else if (e->n >= EP_ITEMS) { errno = ENOMEM; r = -1; }
        else { e->it[e->n].fd = fd; e->it[e->n].ev = ev ? ev->events : 0; e->n++; }
    } else if (at < 0) { errno = ENOENT; r = -1; }
    else if (op == EPOLL_CTL_MOD) e->it[at].ev = ev ? ev->events : 0;
    else e->it[at] = e->it[--e->n];
    pthread_mutex_unlock(&ep_lock);
    return r;
}
int d1n_epoll_wait(int ep, struct epoll_event* out, int max, int timeout_ms) {
    if (ep < D1W_EP_BASE || ep >= D1W_EP_BASE + EP_MAX || !eps[ep - D1W_EP_BASE].used) { errno = EBADF; return -1; }
    WSAPOLLFD p[EP_ITEMS];
    int fds[EP_ITEMS], n = 0;
    pthread_mutex_lock(&ep_lock);
    typeof(eps[0])* e = &eps[ep - D1W_EP_BASE];
    for (int i = 0; i < e->n; i++) {
        SOCKET s = get(e->it[i].fd);
        if (s == INVALID_SOCKET) continue;
        p[n].fd = s; p[n].revents = 0;
        p[n].events = (short)(((e->it[i].ev & EPOLLIN) ? POLLRDNORM : 0) | ((e->it[i].ev & EPOLLOUT) ? POLLWRNORM : 0));
        fds[n++] = e->it[i].fd;
    }
    pthread_mutex_unlock(&ep_lock);
    if (!n) { if (timeout_ms > 0) Sleep((DWORD)timeout_ms); return 0; }
    int r = WSAPoll(p, n, timeout_ms);
    if (r < 0) return fail();
    int k = 0;
    for (int i = 0; i < n && k < max; i++) {
        if (!p[i].revents) continue;
        uint32_t ev = 0;
        if (p[i].revents & (POLLRDNORM | POLLRDBAND)) ev |= EPOLLIN;
        if (p[i].revents & POLLWRNORM) ev |= EPOLLOUT;
        if (p[i].revents & POLLERR) ev |= EPOLLERR;
        if (p[i].revents & POLLHUP) ev |= EPOLLHUP;
        out[k].events = ev;
        out[k].data.u64 = 0;
        out[k].data.fd = fds[i];
        k++;
    }
    return k;
}
#endif
