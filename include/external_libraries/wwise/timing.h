// Where Wwise reads the clock: the positions of playing sounds and music, the stream manager's scheduler, and the
// audio frame that stamps them; and the interactive music's end (its event). Reconstructed from the 01.33 executable;
// the names are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "external_libraries/wwise/threads.h"

namespace d1::wwise {

// All times are microseconds of the console's CLOCK_MONOTONIC; only their differences are used, in ms: divided by
// this float (1000).
constexpr uint64_t kTicksPerMs = 0x0294d010;

// ---- positions, by playing id: an array that grows by one, under its lock
template <class Entry>
struct PositionList {
    Entry* entries;
    uint32_t count;
    uint32_t capacity;
    uint64_t lock;       // +0x10 recursive
    int64_t frame_time;  // +0x18 (sources only) when the present audio frame began
};
// Where a music track is (AkSegmentInfo), as it was at `time`.
struct SegmentInfo {
    uint64_t unknown_00, unknown_08;
    uint32_t unknown_10;
};
struct MusicPosition {
    uint32_t playing_id;
    uint32_t unknown_04;
    uint64_t info_00, info_08;  // SegmentInfo
    uint32_t info_10;
    uint32_t unknown_1c;
    int64_t time;
};
// Where a sound's source is: samples and how fast it goes.
struct SourceInfo {
    uint32_t position;     // samples
    float rate;            // of time
    uint32_t duration;     // samples
    uint32_t sample_rate;  // 1: not known
};
struct SourcePosition {
    uint32_t playing_id;
    uint32_t unknown_04;
    SourceInfo info;
    int64_t time;
    uint64_t source;  // +0x20 the one that reports it (the first)
};
static_assert(sizeof(MusicPosition) == 0x28 && offsetof(MusicPosition, time) == 0x20 && sizeof(SourcePosition) == 0x28 &&
              offsetof(SourcePosition, time) == 0x18 && offsetof(PositionList<MusicPosition>, frame_time) == 0x18);
using MusicPositions = PositionList<MusicPosition>;
using SourcePositions = PositionList<SourcePosition>;
constexpr uint64_t kSourcePositions = 0x0294cfc0, kMusicPositions = 0x0294cec0;

// ---- streams
// A stream of the stream manager (its beginning).
struct Stream {
    void** vtable;           // +0x00 destroys, +0x10 can be destroyed -> bool, +0x38 ms until it needs data -> float,
                             // +0x48 the most bytes it can take
    uint64_t waiting;        // +0x08 (StreamTask)
    Stream* next;            // +0x10
    uint64_t file;           // +0x18
    const uint64_t* bytes;   // +0x20 the file's description, its size first
    uint64_t lock;           // +0x28
    int64_t asked;           // +0x30 when it was asked for data
    IoThread* device;        // +0x38
    uint8_t unknown_40[8];
    uint32_t block;          // +0x48 transfers are multiples of it
    int8_t priority;         // +0x4c
    uint8_t flags;           // +0x4d
    uint8_t unknown_4e[10];
    uint64_t position;       // +0x58
    void* buffer;            // +0x60
    uint8_t unknown_68[8];
    uint32_t size;           // +0x70
    uint8_t unknown_74[12];
    uint32_t transferred;    // +0x80
    float deadline;          // +0x84 ms
    uint8_t status;          // +0x88 low half: 1 done, 2 pending, 4 failed
};
static_assert(offsetof(Stream, block) == 0x48 && offsetof(Stream, flags) == 0x4d && offsetof(Stream, position) == 0x58 &&
              offsetof(Stream, size) == 0x70 && offsetof(Stream, transferred) == 0x80 && offsetof(Stream, status) == 0x88);
enum : uint8_t {
    kStreamWrites = 0x02,
    kStreamEnds = 0x08,       // to be destroyed
    kStreamOpen = 0x10,       // the file's size is known
    kStreamCounted = 0x20,    // one of its device's manual_waiting or automatic
    kStreamLimited = 0x40,    // by +0x48
    kStreamNeedsData = 0x80,
};
// A streaming device.
struct StreamDevice {
    IoThread io;               // +0x00
    int64_t now;               // +0x50 when the scheduler last looked
    Stream* streams;           // +0x58
    uint64_t caching_streams;  // +0x60
    uint64_t lock;             // +0x68
};
static_assert(offsetof(StreamDevice, now) == 0x50 && offsetof(StreamDevice, lock) == 0x68);

// ---- voices, as the audio frame sees them
struct MixState {
    uint64_t data;          // +0x00
    uint8_t unknown_08[8];
    uint16_t max_samples;   // +0x10
    uint16_t valid;         // +0x12
    uint16_t offset;        // +0x14
    uint8_t unknown_16[2];
    uint64_t markers;       // +0x18
    uint32_t position;      // +0x20
    uint8_t unknown_24[12];
    int32_t result;         // +0x30
    uint8_t zero_34, zero_35;
    uint8_t unknown_36[2];
    void* voice;            // +0x38
    uint64_t zero_40;       // +0x40
    uint8_t low_latency;    // +0x48 (made up: a bit of its sound's settings; 8 samples asked for, not 1024)
    uint8_t unknown_49[7];
};
static_assert(offsetof(MixState, result) == 0x30 && offsetof(MixState, low_latency) == 0x48);
struct Voice {
    uint64_t unknown_00;
    Voice* next;  // +0x08
    uint8_t* const* settings;  // +0x10; [3]: the sound
    uint8_t unknown_18[0x28];
    int32_t state;  // +0x40 1 plays, 2 is over
};
static_assert(offsetof(Voice, state) == 0x40);
struct VoiceList {
    int32_t count;
    uint8_t unknown_04[4];
    Voice* first;
    Voice* last;
};
constexpr uint64_t kVoices = 0x0294d460, kMixBusses = 0x0294d450, kFrameDevices = 0x0294d0c0;

// ---- interactive music
constexpr uint64_t kMusicEngine = 0x0294cea8, kMusicContexts = 0x0294ceb0, kMusicState = 0x0294ced8, kMusicVolume = 0x0294cf08,
                   kMusicEnded = 0x0294cf10, kPlayingIds = 0x0294cfb8;

D1_GAME_ABI uint32_t music_position_add(MusicPositions* l, uint32_t playing_id);
D1_GAME_ABI void music_position_set(MusicPositions* l, uint32_t playing_id, const SegmentInfo* info);
D1_GAME_ABI void source_position_set(SourcePositions* l, uint32_t playing_id, const SourceInfo* info, uint64_t source);
D1_GAME_ABI uint32_t source_position_get(SourcePositions* l, uint32_t playing_id, uint32_t* ms, uint8_t extrapolate);
D1_GAME_ABI void mix_frame();
D1_GAME_ABI void stream_device_starts(StreamDevice* d);
D1_GAME_ABI Stream* stream_schedule(StreamDevice* d, float* deadline);
D1_GAME_ABI uint32_t stream_transfer(Stream* s, uint8_t writes, void* buffer, uint32_t size, uint8_t blocking, uint8_t priority,
                                     float deadline, uint32_t* accepted);
D1_GAME_ABI uint32_t music_start(const float* settings);
D1_GAME_ABI void music_stop(void* engine);
D1_GAME_ABI void music_context_remove(void* unused, void** context);
D1_GAME_ABI void bank_thread_done(uint32_t bank, const void* memory, uint32_t result, uint32_t pool, uint32_t* cookie);
D1_GAME_ABI void bank_manager_with_thread_create(void* p);

}  // namespace d1::wwise
