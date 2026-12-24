// The output end of Wwise (Audiokinetic's sound engine, linked into the game): the sinks its mix goes to, one per
// output device. Each audio frame (1024 samples, 48 kHz) audio_frame (00f03550) runs the mixer (00ef8c00), which
// fills every sink's current buffer, and hands the buffers to the output, which paces the audio thread.
// On the console a sink is a libSceAudioOut port. On the PC (P0085) it is a stream of the PC audio device
// (native/src/pc_audio.h), in the device's own speaker layout.
// The console's sound engine also starts the hardware decoder (libSceAjm) for ATRAC9 sounds. Nothing in the game's
// banks uses it: all 96929 sounds and 5648 music tracks are Wwise Vorbis (docs/native-platform-inventory.md), which
// Wwise decodes itself.
// Names, layouts and file paths are made up (records/names.tsv); the folder is the build machine's
// (D:\bungie\external_libraries, docs/source-tree.md).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::wwise {

constexpr uint32_t kFrameSamples = 0x400;
// Wwise's channel masks. The mixer's interleaver (00ef95c0) knows these layouts: 3, 4, 0x3f (written as eight
// channels, the last two silent) and 0x63f (L R C LFE, back L R, side L R).
constexpr uint32_t kStereo = 3, kMono = 4, kSurround51 = 0x3f, kSurround71 = 0x63f;

// An output sink (0x70; vtable 01a0b070).
struct AudioSink {
    void* const* vtable;
    void* capture;           // +0x08 (00f0c8f0 ends it)
    uint32_t channel_mask;   // +0x10
    uint32_t channels;       // +0x14
    uint32_t samples;        // +0x18 of all channels, in one buffer
    uint32_t buffer_bytes;   // +0x1c (floats)
    uint8_t* current;        // +0x20 the frame's buffer, as the mixer sees it from here on
    uint32_t mix_mask;       // +0x28
    uint32_t state;          // +0x2c
    uint16_t valid_samples;  // +0x30
    uint16_t mixed_samples;  // +0x32
    uint8_t unknown_34[4];
    int32_t port;            // +0x38 the console's port; on the PC the stream
    int32_t type;            // +0x3c 0 main, 1 music, 2 voice, 3 personal, 4 controller speaker
    int32_t user;            // +0x40
    uint8_t unknown_44[4];
    uint8_t* buffers;        // +0x48 two buffers in one allocation
    uint16_t next_buffer;    // +0x50
    uint8_t unknown_52[6];
    uint8_t* buffer[2];      // +0x58
    uint8_t wanted;          // +0x68 (00f03b70, 00f03b80)
    uint8_t own_library;     // +0x69 0 when the audio library was started before
    uint8_t unknown_6a[6];
};
static_assert(offsetof(AudioSink, channel_mask) == 0x10 && offsetof(AudioSink, current) == 0x20);
static_assert(offsetof(AudioSink, state) == 0x2c && offsetof(AudioSink, mixed_samples) == 0x32);
static_assert(offsetof(AudioSink, port) == 0x38 && offsetof(AudioSink, buffers) == 0x48);
static_assert(offsetof(AudioSink, buffer) == 0x58 && offsetof(AudioSink, wanted) == 0x68 && sizeof(AudioSink) == 0x70);

// The settings a sink is made from (the first of AkOutputSettings' fields).
struct SinkSettings {
    uint32_t unknown_00;
    uint32_t channel_mask;  // 0: the output's own; the sink's afterwards
};

// The output devices of the mixer (0294d0c0), and one (0x50).
struct OutputDevice {
    uint8_t unknown_00[8];
    AudioSink* sink;
    uint8_t unknown_10[0x40];
};
static_assert(sizeof(OutputDevice) == 0x50);
struct OutputDevices {
    OutputDevice* entries;
    uint32_t count;
};
constexpr uint64_t kOutputDevices = 0x0294d0c0;

D1_GAME_ABI uint32_t sound_engine_start();
D1_GAME_ABI void sound_engine_stop();
D1_GAME_ABI AudioSink* sink_create(SinkSettings* settings, uint32_t kind, int32_t user);
AudioSink* sink_create_for(SinkSettings* settings, uint32_t kind, int32_t user, uint32_t frame);  // its buffers for that many samples
D1_GAME_ABI uint32_t sink_open(AudioSink* s, bool recordable);
D1_GAME_ABI void sink_close(AudioSink* s);
D1_GAME_ABI void audio_frame();

}  // namespace d1::wwise
