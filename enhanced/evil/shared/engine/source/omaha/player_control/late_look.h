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
    float owed[2] = {};      // a turn (yaw, pitch, before the scale) no frame had room for yet: the next one's (P0238)
    float rate = 0;          // how fast the view is being turned, radians a second (either axis, whichever is faster)
};
void set(const Look& look);
void clear();  // no look this frame: a menu, a cinematic, the controller
Look get();
// The turn the last camera showed before the facing had it (yaw, pitch, before the scale), and the scale it was shown with.
struct Shown { float turn[2] = {}, scale[2] = {1, 1}; int64_t at = 0; };  // (`at`: when it looked, render::input_now)
void set_shown(const Shown& shown);
Shown shown();
void shown_had(const float turn[2], int64_t until);  // the facing has this much more of it, the mouse's motion up to then

// What the renderer needs to turn the finished camera by what the mouse did since (P0147).
struct Latch {
    bool live = false;
    float forward[3] = {};           // where the camera it is for looks
    int32_t counts[2] = {};          // the mouse's totals in it
    float turn[2] = {};              // yaw, pitch of one count more
    float low[2] = {}, high[2] = {}; // how far it may turn yet (yaw, pitch, radians)
    int64_t made = 0;                // when (microseconds, steady clock)
    float most = 0;                  // the largest of these: how much wider the scene is culled
};
void set_latch(const Latch& latch);
// The newest latch, for a camera that looks this way or nearly (it may shake); one that isn't live if there is none.
Latch latch_for(const float* forward);
float latch_most();  // the newest one's

// view_facing with the late look; for the first-person camera it leaves a latch.
void facing(int32_t slot, float* direction, bool first_person);

}  // namespace d1::omaha::late_look
