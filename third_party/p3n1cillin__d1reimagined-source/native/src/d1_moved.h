// SPDX-License-Identifier: GPL-2.0-or-later
// D1_NET_MOVED_PORTS=P=Q[,P=Q...]: another program holds the relay's port P on this PC, so the relay listens on Q.
#ifndef D1_MOVED_H
#define D1_MOVED_H

#define D1_MOVED_MAX 16
typedef struct { int n; unsigned short p[D1_MOVED_MAX], q[D1_MOVED_MAX]; } D1Moved;

// one decimal port, blanks around it; 0 when there is none
static inline int d1_moved_num(const char** s) {
    int v = 0;
    while (**s == ' ' || **s == '\t') ++*s;
    for (; **s >= '0' && **s <= '9' && v <= 65535; ++*s) v = v * 10 + (**s - '0');
    while (**s == ' ' || **s == '\t') ++*s;
    return v <= 65535 ? v : 0;
}
// 0, or -1 (and an empty map) when the value is malformed
static inline int d1_moved_parse(const char* s, D1Moved* m) {
    for (m->n = 0; m->n < D1_MOVED_MAX;) {
        int p = d1_moved_num(&s);
        if (!p || *s++ != '=') break;
        int q = d1_moved_num(&s), dup = 0;
        for (int i = 0; i < m->n; i++) dup |= m->p[i] == p || m->q[i] == q;
        if (!q || dup) break;
        m->p[m->n] = (unsigned short)p;
        m->q[m->n++] = (unsigned short)q;
        if (!*s) return 0;
        if (*s++ != ',') break;
    }
    m->n = 0;
    return -1;
}
// the host port for the game's port, and the game's port for the host's
static inline unsigned short d1_moved_out(const D1Moved* m, unsigned short p) {
    for (int i = 0; i < m->n; i++)
        if (m->p[i] == p) return m->q[i];
    return p;
}
static inline unsigned short d1_moved_in(const D1Moved* m, unsigned short q) {
    for (int i = 0; i < m->n; i++)
        if (m->q[i] == q) return m->p[i];
    return q;
}
#endif
