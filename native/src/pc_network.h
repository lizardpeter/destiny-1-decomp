// This PC's place in the network: whether the game may use it, its address, the number other players' machines know it by,
// and the names the game may look up.
#pragma once
#include <cstdint>

namespace d1::pc {

bool network_on();  // the game plays with a backend (D1_BACKEND, or D1_NET=link); else it has no network at all

// The PC's own address on the network its backend and the other players are on (127.0.0.1 without one). The first number is
// the highest byte.
uint32_t network_address();
// Six bytes the game makes its machine id from: the player's, so that no two players have the same.
void network_machine(uint8_t (&id)[6]);

// Several players on one PC, for tests (D1_NET_ID=<n>, 4..254; 0: off): this one is 10.0.2.<n> to the others, and its
// sockets are at 127.0.0.<n>, so that each can have port 3074.
uint32_t network_test_player();
// An address as the game has it, as the sockets do, and back. The same without D1_NET_ID.
uint32_t network_to_socket(uint32_t ip);
uint32_t network_from_socket(uint32_t ip);

// The address of one of the services the backend stands in for. Every other name is refused: the game never reaches the
// real ones.
bool network_find(const char* host, uint32_t& ip);

}  // namespace d1::pc
