// Who plays (native_identity.h).
#include "native_identity.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hle.h"

namespace d1 {

bool native_player_online() {
    static const bool online = [] {
        const char* v = std::getenv("D1_NET");  // "link": online without a backend (research)
        return (v && std::strcmp(v, "link") == 0) || std::getenv("D1_BACKEND") != nullptr;
    }();
    return online;
}

size_t native_sign_on_token(const char* player, char* out, size_t capacity) {
    if (!player[0]) return 0;
    // The backend reads the player's name from it (backend/src/signon.rs) and keeps an account for each. A name is letters,
    // digits, - and _ (settings.cpp).
    const int n = std::snprintf(out, capacity, "{\"access_token\":\"d1b-D1NATIVE-%s\"}", player);
    if (n <= 0 || size_t(n) >= capacity) return 0;
    log("identity: signing on as %s", player);
    return size_t(n);
}

}  // namespace d1
