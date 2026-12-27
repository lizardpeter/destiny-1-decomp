// SPDX-License-Identifier: GPL-2.0-or-later
// Synthetic roster identities. No network connection or account is required.
#include "../src/hle_net.c"
#include <assert.h>

void d1_log(const char* fmt, ...) {}

int main(void) {
    u8 id[36], other[36];
    const char* player = "UGxheWVyQGExLnVzLm5wLnBsYXlzdGF0aW9uLm5ldA==";
    assert(!sceNpWebApiUtilityParseNpId(player, id));
    assert(!sceNpWebApiUtilityParseNpId("Player", other));
    assert(!memcmp(id, other, sizeof id) && !strcmp((char*)id, "Player"));
    for (int i = 6; i < 36; ++i) assert(!id[i]);
    assert(!sceNpWebApiUtilityParseNpId("QUJDQA", other));
    assert(!strcmp((char*)other, "QUJDQA"));
    assert(!sceNpWebApiUtilityParseNpId("YWJjZGVmZ2hpamtsbW5vcEBhMS51cy5ucC5wbGF5c3RhdGlvbi5uZXQ", other));
    assert(!sceNpCmpOnlineId((char*)other, "abcdefghijklmnop"));
    assert(sceNpCmpNpId((char*)other, "abcdefghijklmnoq"));
    assert(sceNpCmpOnlineId(NULL, "Player"));
    assert(sceNpWebApiUtilityParseNpId("abcdefghijklmnopq", other));
    for (int i = 0; i < 36; ++i) assert(!other[i]);
    memcpy(other, id, sizeof other);
    assert(sceNpWebApiUtilityParseNpId("", other));
    for (int i = 0; i < 36; ++i) assert(!other[i]);
    assert(sceNpWebApiUtilityParseNpId("QQBCQGExLnVzLm5wLnBsYXlzdGF0aW9uLm5ldA==", other));
    assert(sceNpWebApiUtilityParseNpId("UGxheWVyQGExLnVzLm5wLnBsYXlzdGF0aW9uLm5ldA===junk", other));
    assert(sceNpWebApiUtilityParseNpId("UGxheWVyQG5vdC50aGUuc2VydmljZQ==", other));
    assert(sceNpWebApiUtilityParseNpId(NULL, other));
    assert(sceNpWebApiUtilityParseNpId("Player", NULL));
    // the machines of a fireteam need numbers of their own: two equal ones and the second player loads for ever
    u8 mac[6], own[6];
    sceNetGetMacAddress(mac, 0);
    g_self = 0x0A4E0002; // 10.78.0.2
    sceNetGetMacAddress(own, 0);
    assert(memcmp(own, mac, 6) && !memcmp(own, "\x02\0\x0A\x4E\0\x02", 6));
    g_self = 0x0A4E0003;
    sceNetGetMacAddress(mac, 0);
    assert(memcmp(own, mac, 6));
    puts("roster handles OK");
}
