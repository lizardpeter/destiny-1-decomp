// The late mouse look (P0083): what the camera needs to add the mouse motion that came in after the frame's input
// was read. The look of the frame (player_control_update_player) leaves it here; view_facing reads it.
#pragma once
#include <cstdint>

namespace d1::omaha::late_look {

struct Look {
    bool live = false;       // the mouse turned the view this frame, or could have
    int32_t slot = 0;
    float before[2] = {};    // the facing (yaw, pitch) before this frame's look
    float turn[2] = {};      // what the look asked for (yaw, pitch, radians)
    float scale[2] = {1, 1}; // the look's own scale for the mouse (the zoom slowdown)
};
void set(const Look& look);
void clear();  // no look this frame: a menu, a cinematic, the controller
Look get();

}  // namespace d1::omaha::late_look
