#pragma once
// The system's microphone and headset under voice chat (native_voice.cpp): the default devices for calls, mono at
// voice::kRate. Windows: WASAPI (voice_wasapi.cpp); elsewhere SDL (voice_sdl.cpp). A device that goes away, or another
// that becomes the default, is followed while it is wanted.
#include <cstdint>

namespace d1::voice {

using Said = void (*)(const float* samples, uint32_t frames);
using Wanted = void (*)(float* samples, uint32_t frames);

bool microphone_present();
// Open while on, closed otherwise. Neither waits; the calls come on a thread of the device's.
void microphone(bool on, Said said);
void headset(bool on, Wanted wanted);
bool headset_apart();  // it is another device than the one the game's sound is on

}  // namespace d1::voice
