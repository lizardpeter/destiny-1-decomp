// Voice chat's engine: one local talker (the player) and 20 remote ones, the voice packets between the players'
// machines, the queues they wait in for a network packet, and what the game's own sound plays of them. Above it, voice_globals (0282eda0, 00b43030..00b46f80) decides
// who hears whom. On the console it drives the system's voice library: a microphone, an encoder and a headset port for
// each signed-in player, a decoder for each of seven speakers at a time, and a thread that carries the decoded samples
// (00b4a430). On the PC (P0098) none of that exists: see native/src/native_voice.h. Names are made up
// (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

constexpr int kVoiceRemoteTalkers = 20, kVoiceLocalGroups = 4, kVoiceRemoteGroups = 7;
constexpr uint32_t kVoiceRecordBytes = 0x15;  // a voice packet's: a header and at most 0x13 bytes of sound
constexpr int32_t kNoPort = 0xff;

struct VoicePort {
    int32_t id;         // kNoPort: none
    int32_t direction;  // 1: the engine reads from it (or the player hears it); 0: it writes to it
};
struct VoiceTalker {
    uint16_t next;    // the number of the next voice frame (11 bits); 0xffff: none yet
    uint8_t flags;    // 1 muted, 2 in use
    uint8_t pad_03;
    float quiet;      // remote: 1 - volume. (The local talker has the user here, an int32_t.)
    int32_t id;
};
struct LocalTalker {
    uint16_t next;
    uint8_t flags;
    uint8_t pad_03;
    int32_t user;     // -1: none
    int32_t id;
};
struct LocalVoice {  // a signed-in player's ports
    VoicePort microphone, encoded, headset;
    int32_t user;      // +0x18: -1 but for the player at the console
    int32_t talker;    // +0x1c: -1: none
    uint8_t has_microphone;  // +0x20
    uint8_t pad_21[3];
};
struct RemoteVoice {  // a speaker's ports
    VoicePort encoded, sound, headset;
    float quiet;       // +0x18
    uint32_t pad_1c;
    int64_t heard;     // +0x20: when, in microseconds
    int32_t written;   // +0x28
    int32_t talker;    // +0x2c: -1: none
    int32_t state;     // +0x30: 0 free, 1 speaking, 2 ending
    uint32_t pad_34;
};
struct VoiceData {  // [0282ee90]
    VoiceTalker talkers[kVoiceRemoteTalkers];
    LocalTalker local;                      // +0xf0
    LocalVoice locals[kVoiceLocalGroups];   // +0xfc
};
struct VoiceRing {  // what the game's sound plays of a talker: 16-bit samples, 16 kHz
    int16_t samples[0x800];
    int32_t written, read;
};
struct VoiceBuffers {  // Wwise's request
    uint32_t unknown_00, unknown_04;
    int32_t channels;  // +0x08
    uint32_t pad_0c;
    int16_t* channel[8];
};
struct VoicePortInfo {
    int32_t type, state;
    uint64_t unknown_08;
    uint32_t bytes;  // +0x10: written and not read yet
    uint32_t frame;  // +0x14: bytes of a frame
    uint32_t unknown_18, unknown_1c;
};
struct VoiceGroups {  // what the helpers of the ports are given
    RemoteVoice* remotes;
    void* second;  // the locals or the rings
};
static_assert(sizeof(VoiceTalker) == 0xc && sizeof(LocalTalker) == 0xc && sizeof(LocalVoice) == 0x24);
static_assert(sizeof(RemoteVoice) == 0x38 && offsetof(RemoteVoice, heard) == 0x20 && offsetof(RemoteVoice, state) == 0x30);
static_assert(offsetof(VoiceData, local) == 0xf0 && offsetof(VoiceData, locals) == 0xfc && sizeof(VoiceData) == 0x18c);
static_assert(sizeof(VoiceRing) == 0x1008 && offsetof(VoiceBuffers, channel) == 0x10 && offsetof(VoicePortInfo, bytes) == 0x10);

// voice_globals: only what is used here.
constexpr uint64_t kVoiceGlobals = 0x0282eda0, kVoiceSourceRate = 0x0282ee9c;
constexpr uint32_t kVoiceEngine = 0x1d60, kVoiceQueues = 0x1db8, kVoicePlayers = 0xc0, kVoicePlayerBytes = 0x48;

struct VoiceRecord {  // one that waits
    uint32_t to[2];     // +0x00: a bit for each player slot it should reach
    uint8_t flag;       // +0x08
    uint8_t pad_09[3];
    uint32_t left;      // +0x0c: those it hasn't been sent to
    uint8_t record[kVoiceRecordBytes];
    uint8_t pad_25[3];
};
struct VoiceQueue {  // a speaker's
    uint8_t open;
    uint8_t pad_01[3];
    int32_t count;      // +0x04
    uint32_t left;      // +0x08: every record's
    int32_t slot;       // +0x0c: whose it is
    VoiceRecord records[19];
    uint8_t unknown_308[0x28];
    struct {
        int32_t records, bytes;
    } waiting[kVoiceRemoteTalkers];  // +0x330: for each player slot
};
struct VoiceQueues {
    uint8_t open;
    uint8_t pad_01[3];
    VoiceQueue of[kVoiceRemoteTalkers];
    int32_t next[kVoiceRemoteTalkers];  // +0x4c44: whose turn it is, for each player slot
};
struct VoiceSource {  // whose, and how many
    uint8_t in_order, slot, count;
};
struct BitStream {  // the engine's (00072240)
    uint8_t *data, *end;
    int32_t size;       // +0x10
    int32_t unit;       // +0x14: bytes the end is filled up to
    uint32_t unknown_18;
    uint8_t failed;     // +0x1c
    uint8_t pad_1d[3];
    struct {
        int32_t stored, moved;  // +0x20: bits; moved counts them all
        uint64_t bits;          // +0x28
        int32_t held;           // +0x30: of `bits`
        uint32_t pad_34;
        uint8_t* at;            // +0x38
    } now;
    int32_t kept;       // +0x40
    uint32_t pad_44;
    decltype(now) before[4];
    uint64_t unknown_c8[2];
    int32_t room() const { return size * 8 - now.stored - now.held; }  // bits
};
static_assert(sizeof(VoiceRecord) == 0x28 && offsetof(VoiceQueue, records) == 0x10 && offsetof(VoiceQueue, waiting) == 0x330);
static_assert(sizeof(VoiceQueue) == 0x3d0 && offsetof(VoiceQueues, next) == 0x4c44 && offsetof(BitStream, before) == 0x48 && sizeof(BitStream) == 0xd8);

constexpr uint64_t kVoiceData = 0x0282ee90, kVoiceLock = 0x0282eeb8, kVoiceRemotes = 0x0282eec0, kVoiceRings = 0x0282f04c,
                   kVoiceThread = 0x028430f0, kVoiceThreadRuns = 0x02843148, kVoiceMemory = 0x02843150;
// The game's setting for where voices are heard, as 00b44400 leaves it.
constexpr uint64_t kVoiceInMix = 0x0282ee48, kVoiceNotOnHeadset = 0x0282ee49;

inline VoiceData* voice_data() { return image_global<VoiceData*>(kVoiceData); }
// The voice engine's data, with no talker (00b48280's first half; no part of it is the console's).
inline void voice_data_make() {
    const int32_t* const heap = image_global<const int32_t*>(0x0196c478);
    game_function<D1_GAME_ABI void(VoiceData**, const char*, uint64_t, uint32_t, int32_t, uint32_t, uint32_t, uint32_t, const void*)>(
        0x0023e010)(&image_global<VoiceData*>(kVoiceData), &image_global<const char>(0x0168bd28), sizeof(VoiceData), 4, heap ? *heap : -1, 2, 3,
                    0x19, &image_global<uint8_t>(0x0100c8c0));
    VoiceData* const v = voice_data();
    game_function<D1_GAME_ABI void*(void*, int, uint64_t)>(0x012aa980)(v, 0, sizeof *v);
    if (v) game_function<D1_GAME_ABI void(VoiceData*)>(0x00b49ce0)(v);
}
inline void voice_data_drop() {
    game_function<D1_GAME_ABI void(VoiceData**)>(0x0023e240)(&image_global<VoiceData*>(kVoiceData));
}
// The player, when `user` is the one who talks here.
inline LocalTalker* voice_local(int32_t user) {
    LocalTalker* const t = &voice_data()->local;
    return t->user == user ? t : nullptr;
}
// `id`: the talker's slot, with the engine's mark above it.
inline int32_t voice_slot(uint64_t id) { return game_function<D1_GAME_ABI int32_t(uint64_t)>(0x000a0430)(id); }

// self: the voice engine's part of voice_globals, one byte: open or not.
D1_GAME_ABI void voice_open(uint8_t* self);                                   // 00b48280
D1_GAME_ABI void voice_close(uint8_t* self);                                  // 00b489b0
D1_GAME_ABI void voice_tick(uint8_t* self);                                   // 00b48ea0
D1_GAME_ABI uint8_t voice_local_join(uint8_t* self, int32_t user);            // 00b48f80
D1_GAME_ABI uint8_t voice_local_leave(uint8_t* self, int32_t user);           // 00b49040
D1_GAME_ABI uint8_t voice_local_channel(uint8_t* self, int32_t user);         // 00b490d0
D1_GAME_ABI uint8_t voice_local_unmute(uint8_t* self, int32_t user);          // 00b49210
D1_GAME_ABI uint8_t voice_local_mute(uint8_t* self, int32_t user);            // 00b49290
D1_GAME_ABI uint8_t voice_packets(uint8_t* self, int32_t user, uint8_t* out, uint32_t size, int32_t* bytes, int32_t* count);  // 00b49310
D1_GAME_ABI uint8_t voice_talker_leave(uint8_t* self, uint64_t id);           // 00b49550
D1_GAME_ABI uint8_t voice_talker_mute(uint8_t* self, uint64_t id);            // 00b49640
D1_GAME_ABI uint8_t voice_packet(uint8_t* self, uint64_t id, const uint8_t* record);  // 00b496e0
D1_GAME_ABI uint8_t voice_local_speaks(uint8_t* self, int32_t user);          // 00b499a0
D1_GAME_ABI uint8_t voice_ring_read(VoiceRing* ring, const VoiceBuffers* to, int32_t frames, int32_t* got);  // 00b49ab0
D1_GAME_ABI void voice_talker_quiet(float quiet, uint8_t* self, uint64_t id);  // 00b49c00

D1_GAME_ABI void voice_queue_add(VoiceQueues* self, int32_t source, const uint8_t* record, int32_t size, const uint32_t (*to)[2],
                                 const uint8_t* flag);                              // 00b4be30
D1_GAME_ABI uint8_t voice_queue_waits(VoiceQueues* self, int32_t slot);             // 00b4bf40
D1_GAME_ABI void voice_queue_write(VoiceQueues* self, int32_t slot, BitStream* to); // 00b4bfb0
D1_GAME_ABI void voice_queue_read(VoiceQueues* self, BitStream* from);              // 00b4c260
D1_GAME_ABI void voice_queue_clear(VoiceQueues* self);                              // 00b4bde0

// The network's sender ([02802130]), only what is used here. It keeps 38 machines, 0x140 bytes each.
constexpr uint64_t kSender = 0x02802130;
constexpr uint32_t kSenderPaced = 0x2f88, kSenderTuning = 0x3150, kSenderVoiceBits = 0x3158, kMachineBytes = 0x140;
struct Machine {
    uint8_t unknown_00[0xa];
    uint8_t in_game;     // +0x0a
    uint8_t unknown_0b[2];
    uint8_t in_world;    // +0x0d: the game's own state goes to it
    uint8_t unknown_0e[6];
    float interval;      // +0x14: between two packets
    uint8_t unknown_18[8];
    int64_t voice_next;  // +0x20: when voice may go again, in ms
    uint8_t unknown_28[0x118];
};
static_assert(sizeof(Machine) == kMachineBytes && offsetof(Machine, interval) == 0x14 && offsetof(Machine, voice_next) == 0x20);
// How soon a packet should go to a machine: its interval after the last one, -1 at once, 0 not at all. voice: voice may be in it, late: by how many ms it is due; limited: the link's own limit decided.
D1_GAME_ABI float packet_due(uint8_t* sender, uint32_t machine, uint8_t closing, uint8_t urgent, uint8_t wanted, uint8_t* voice,
                             int64_t* late, uint8_t* limited);                      // 00b0ace0

}  // namespace d1::engine::platform
