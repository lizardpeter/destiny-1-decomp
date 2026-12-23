// Who plays, to the servers the game signs on to (P0101). The name itself is native_player_name (native_system.h).
#pragma once
#include <cstddef>

namespace d1 {
// Whether there is a server to play on (the port's backend); decided when the port starts.
bool native_player_online();
// What the sign-on service knows a player by: written with its terminator; the size without it. 0: no such player.
size_t native_sign_on_token(const char* player, char* out, size_t capacity);
}  // namespace d1
