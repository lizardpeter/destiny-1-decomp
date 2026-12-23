#pragma once
// The PC audio output (native_audio.cpp), under Wwise's sinks (P0085, enhanced/external_libraries/wwise/
// audio_output.cpp): 48 kHz float streams mixed into the system's default device, which the game's audio thread
// follows. The device is opened in its own speaker layout, so the game's mixer pans for the speakers that are there.
// Without a device (none plugged in, a build without a window) the streams run silently at the clock's pace, and
// the device is opened when one appears.
#include <cstdint>

namespace d1::audio {

constexpr uint32_t kRate = 48000;

// The default device's speakers (1, 2, 4, 6 or 8 channels; 8 when there is no device).
uint32_t device_channels();

// A stream of frames of 1 (mono), 2 (L R) or 8 channels (L R C LFE, back L R, side L R): its id, or 0.
int open_stream(uint32_t channels);
// What was written still plays.
void close_stream(int stream);
// Queues frames; never blocks.
void write(int stream, const float* samples, uint32_t frames);
// The calling thread reads the sounds' files (Wwise's I/O thread): it goes before the game's own threads.
void stream_thread_priority();
// Until the device needs the next frames: as late as it can be without the output running dry.
void wait();
// From the start of a mix to its first sample leaving the device's buffer, in ms, at the least (the speakers' own delay isn't
// known); negative: no device.
double output_delay_ms();

}  // namespace d1::audio
