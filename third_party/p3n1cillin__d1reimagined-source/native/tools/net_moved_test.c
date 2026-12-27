// SPDX-License-Identifier: GPL-2.0-or-later
// D1_NET_MOVED_PORTS: what is read, and which port goes each way. No sockets.
#include "../src/d1_moved.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    D1Moved m;
    assert(!d1_moved_parse("8080=28180", &m) && m.n == 1);
    assert(!d1_moved_parse(" 8080 = 28180 , 80=20180 ", &m) && m.n == 2);
    assert(d1_moved_out(&m, 8080) == 28180 && d1_moved_out(&m, 80) == 20180 && d1_moved_out(&m, 443) == 443);
    assert(d1_moved_in(&m, 28180) == 8080 && d1_moved_in(&m, 20180) == 80 && d1_moved_in(&m, 8080) == 8080);
    assert(!d1_moved_parse("1=65535", &m));
    assert(!d1_moved_parse("1=101,2=102,3=103,4=104,5=105,6=106,7=107,8=108,9=109,10=110,11=111,12=112,13=113,14=114,15=115,16=116", &m) && m.n == 16);
    static const char* const bad[] = {
        "", " ", "8080", "8080=", "=28180", "8080=28180,", ",8080=28180", "8080=28180;80=20180", "0=1", "1=0", "65536=1",
        "1=65536", "1=4294967297", "-1=2", "0x50=2", "8080=28180=1", "1=2,1=3", "1=3,2=3", "8 0=2",
        "1=101,2=102,3=103,4=104,5=105,6=106,7=107,8=108,9=109,10=110,11=111,12=112,13=113,14=114,15=115,16=116,17=117",
    };
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
        assert(d1_moved_parse(bad[i], &m) == -1);
        assert(!m.n && d1_moved_out(&m, 1) == 1);
    }
    puts("moved ports are read and mapped both ways");
}
