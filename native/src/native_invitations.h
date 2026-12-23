// Invitations into a fireteam over the port's backend (P0121): what the console's own screens and network did. One is
// sent for the engine; those waiting for this player are asked for every few seconds, shown over the frame, and one that
// is accepted is handed to the engine as the console's "join this session" event.
#pragma once
#include <cstdint>
#include <string>

#include "native_sessions.h"

namespace d1 {
// Asks a player into this one's session (its id as the engine writes it). The poll tells the end once.
void native_invitation_send(const std::string& to, const std::string& session);
NativeSessionState native_invitation_sent();

// Once a frame, from the engine's own look at its invitations.
void native_invitations_tick();
// The player's answer to the invitation on the screen (the window's keys: F6 yes, F7 no). Nothing without one.
void native_invitation_answer(bool accept);
// The controller's buttons (pc_controller.h) at each read of it: holding the D-pad up or down answers too.
void native_invitation_buttons(uint32_t held);
}  // namespace d1
