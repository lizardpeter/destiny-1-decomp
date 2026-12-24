// P0144: the length of Wwise's audio frame. The sound engine mixes in steps, and a sound that the game starts is in the next one;
// 1024 samples (21.3 ms) on the console, a constant compiled into some 25 of its functions. On the PC 256 (5.3 ms), as Wwise's own
// PC versions allow: where each constant is, what it is for, and what it becomes.
#pragma once
#include <cstddef>
#include <cstdint>

namespace d1::wwise {

constexpr uint32_t kPcFrameSamples = 256;

// The bytes of the instructions there, and what they become.
struct FramePatch {
    uint32_t va;
    const char* original;  // hex
    const char* now;
    const char* what;
};
extern const FramePatch kFramePatches[];
extern const size_t kFramePatchCount;

// Puts them in place, all or none: false when the executable isn't the one they are for.
bool install_frame_size();
// How far ahead the next sound of a sequence is made ready, a setting counted in frames: as long as it was. Before the engine starts.
void set_look_ahead();

}  // namespace d1::wwise
