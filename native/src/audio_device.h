#pragma once
// The system's default sound device under the audio output (native_audio.cpp): it calls `take` on its own thread
// whenever it needs samples. Windows: WASAPI (audio_wasapi.cpp); elsewhere SDL.
#include <cstdint>
#include <string>

namespace d1::audio {

struct Device {
    uint32_t channels;  // 1, 2, 4, 6 or 8, in the order of WAVEFORMATEXTENSIBLE's mask
    uint32_t period;    // samples asked for at a time (at 48 kHz, whatever the device's own rate)
    std::string name, driver;
};
using Take = void (*)(float* out, uint32_t frames, uint32_t channels);

bool device_open(Take take, Device& out, std::string& why);  // why: what failed
bool device_running();                                       // false once it is gone or no longer the default
uint32_t device_buffered();                                  // samples the device keeps of its own, now (at 48 kHz)
void device_close();
void mixer_thread_priority();  // the calling thread is the one that makes the sound

}  // namespace d1::audio
