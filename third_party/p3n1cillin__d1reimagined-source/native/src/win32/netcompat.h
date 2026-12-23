// SPDX-License-Identifier: GPL-2.0-or-later
// d1native on Windows: the BSD socket, poll and epoll calls hle_net.c and shadnet.c use, over Winsock.
// A socket is a small int in [D1W_SOCK_BASE, +D1W_SOCK_MAX) that maps to a SOCKET, so the guest's descriptor
// numbers never collide with the CRT's file descriptors (win32.c). Errors are returned as POSIX errno.
#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>
#undef near
#undef far
#undef ERROR
#undef interface

#define D1W_SOCK_BASE 512      /* the game's fd_set holds descriptors below 1024 only; files stay below 512 */
#define D1W_SOCK_MAX 480
#define D1W_EP_BASE 992
#ifndef SHUT_RDWR
#define SHUT_RDWR 2
#endif
void d1n_init(void);
int d1n_close(int fd);         /* 0, -1 (errno set), or -2 when fd is not a socket or epoll */
int d1n_is_net_fd(int fd);
#define SOCK_CLOEXEC 0
#define MSG_NOSIGNAL 0
#define MSG_DONTWAIT 0x10000   /* private bit: d1n_recv/send test the socket first */
#define SO_REUSEPORT SO_REUSEADDR
#define SOCK_NONBLOCK 0x20000000   /* private bit, d1n_socket applies it */
static inline char* d1n_strcasestr(const char* h, const char* n) {
    size_t l = strlen(n);
    for (; *h; h++) if (!_strnicmp(h, n, l)) return (char*)h;
    return l ? NULL : (char*)h;
}
#define strcasestr d1n_strcasestr
#define EPOLLIN 1
#define EPOLLOUT 4
#define EPOLLERR 8
#define EPOLLHUP 0x10
#define EPOLLRDHUP 0x2000
#define EPOLL_CTL_ADD 1
#define EPOLL_CTL_DEL 2
#define EPOLL_CTL_MOD 3
#define EPOLL_CLOEXEC 0
struct epoll_event { uint32_t events; union { void* ptr; int fd; uint64_t u64; } data; };
struct iovec { void* iov_base; size_t iov_len; };
struct msghdr { void* msg_name; socklen_t msg_namelen; struct iovec* msg_iov; int msg_iovlen; void* msg_control; size_t msg_controllen; int msg_flags; };

int d1n_socket(int af, int type, int proto);
int d1n_bind(int fd, const struct sockaddr* a, socklen_t l);
int d1n_listen(int fd, int backlog);
int d1n_connect(int fd, const struct sockaddr* a, socklen_t l);
int d1n_accept(int fd, struct sockaddr* a, socklen_t* l);
long long d1n_send(int fd, const void* b, size_t n, int flags);
long long d1n_recv(int fd, void* b, size_t n, int flags);
long long d1n_sendto(int fd, const void* b, size_t n, int flags, const struct sockaddr* a, socklen_t l);
long long d1n_recvfrom(int fd, void* b, size_t n, int flags, struct sockaddr* a, socklen_t* l);
long long d1n_sendmsg(int fd, const struct msghdr* m, int flags);
int d1n_setsockopt(int fd, int level, int opt, const void* v, socklen_t l);
int d1n_getsockopt(int fd, int level, int opt, void* v, socklen_t* l);
int d1n_shutdown(int fd, int how);
int d1n_getsockname(int fd, struct sockaddr* a, socklen_t* l);
int d1n_getpeername(int fd, struct sockaddr* a, socklen_t* l);
int d1n_nonblock(int fd, int on);    /* on = -1 asks */
uintptr_t d1n_native(int fd);        /* the SOCKET behind a descriptor (OpenSSL wants it) */
int d1n_epoll_create(int flags);
int d1n_epoll_ctl(int ep, int op, int fd, struct epoll_event* ev);
int d1n_epoll_wait(int ep, struct epoll_event* out, int max, int timeout_ms);

#ifndef D1N_IMPL
#define socket d1n_socket
#define bind d1n_bind
#define listen d1n_listen
#define connect d1n_connect
#define accept4(s, a, l, f) d1n_accept((s), (a), (l))
#define send d1n_send
#define recv d1n_recv
#define sendto d1n_sendto
#define recvfrom d1n_recvfrom
#define sendmsg d1n_sendmsg
#define setsockopt d1n_setsockopt
#define getsockopt d1n_getsockopt
#define shutdown d1n_shutdown
#define getsockname d1n_getsockname
#define getpeername d1n_getpeername
#define epoll_create1 d1n_epoll_create
#define epoll_ctl d1n_epoll_ctl
#define epoll_wait d1n_epoll_wait
#endif
#endif
