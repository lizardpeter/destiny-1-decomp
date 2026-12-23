// P0098: voice chat on the PC (native/src/native_voice.h): the player's microphone, a PC codec whose frames travel in
// the engine's own voice packets, and the other players on the headset or in the game's sound, as its setting says.
// There are no ports, no thread that carries samples and no limit of seven speakers at a time: a packet is decoded when
// it comes in and played by whoever plays it. Who hears whom is still the engine's own decision.
#include "engine/platform/voice.h"

#include <cstring>

#include "native_voice.h"
#include "voice_numbers.h"

namespace d1::engine::platform {
namespace {
constexpr uint8_t kMuted = 1, kInUse = 2;
static_assert(kVoiceTalkers == kVoiceRemoteTalkers && kVoiceFrameBytes == kVoiceRecordBytes - 2);
}  // namespace

D1_GAME_ABI void voice_open_enhanced(uint8_t* self) {
    voice_data_make();
    for (LocalVoice& l : voice_data()->locals) game_function<D1_GAME_ABI void(LocalVoice*)>(0x00b47df0)(&l);
    voice_start();
    *self = 1;
}
D1_ENHANCED(00b48280, voice_open_enhanced);

D1_GAME_ABI void voice_close_enhanced(uint8_t* self) {
    if (*self) {
        voice_stop();
        voice_data_drop();
    }
    *self = 0;
}
D1_ENHANCED(00b489b0, voice_close_enhanced);

D1_GAME_ABI void voice_tick_enhanced(uint8_t* self) {
    if (!*self) return;
    VoiceData* const v = voice_data();
    bool company = false;
    for (const VoiceTalker& t : v->talkers) company |= (t.flags & (kMuted | kInUse)) == kInUse;
    d1::voice_tick(company);
    v->locals[0].has_microphone = voice_has_microphone();
}
D1_ENHANCED(00b48ea0, voice_tick_enhanced);

D1_GAME_ABI uint8_t voice_local_join_enhanced(uint8_t* self, int32_t user) {
    VoiceData* const v = voice_data();
    if (!*self || v->local.user != -1) return 0;
    v->local.user = user;
    v->local.flags |= kInUse;
    v->local.next = 0;
    v->locals[0].user = 0;
    v->locals[0].talker = v->local.id;
    voice_send(!(v->local.flags & kMuted));
    return 1;
}
D1_ENHANCED(00b48f80, voice_local_join_enhanced);

D1_GAME_ABI uint8_t voice_local_leave_enhanced(uint8_t* self, int32_t user) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t) return 0;
    voice_send(false);
    voice_data()->locals[0].talker = -1;
    game_function<D1_GAME_ABI void(LocalTalker*)>(0x00b47de0)(t);
    return 1;
}
D1_ENHANCED(00b49040, voice_local_leave_enhanced);

D1_GAME_ABI uint8_t voice_local_channel_enhanced(uint8_t* self, int32_t user) {
    if (*self && voice_local(user)) voice_silence(-1);
    return 0;
}
D1_ENHANCED(00b490d0, voice_local_channel_enhanced);

// The numbers of the player's frames go on where they were: those who hear them would take a second 0 for a late frame.
D1_GAME_ABI uint8_t voice_local_unmute_enhanced(uint8_t* self, int32_t user) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t) return 0;
    t->flags &= uint8_t(~kMuted);
    voice_send(true);
    return 1;
}
D1_ENHANCED(00b49210, voice_local_unmute_enhanced);

D1_GAME_ABI uint8_t voice_local_mute_enhanced(uint8_t* self, int32_t user) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t) return 0;
    t->flags |= kMuted;
    voice_send(false);
    return 1;
}
D1_ENHANCED(00b49290, voice_local_mute_enhanced);

D1_GAME_ABI uint8_t voice_packets_enhanced(uint8_t* self, int32_t user, uint8_t* out, uint32_t size, int32_t* bytes, int32_t* count) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t || t->flags & kMuted) return 0;
    uint32_t n = 0;
    for (; n < 10 && (n + 1) * kVoiceRecordBytes <= size; ++n) {
        uint8_t record[kVoiceRecordBytes] = {};  // (whole records are sent)
        const uint32_t held = voice_next_frame(record + 2);
        if (!held) break;
        const uint16_t header = uint16_t(t->next << 5 | held);
        std::memcpy(record, &header, sizeof header);
        std::memcpy(out + n * kVoiceRecordBytes, record, sizeof record);
        t->next = (t->next + 1) & 0x7ff;
    }
    *bytes = int32_t(n * kVoiceRecordBytes);
    *count = int32_t(n);
    return 1;
}
D1_ENHANCED(00b49310, voice_packets_enhanced);

D1_GAME_ABI uint8_t voice_talker_leave_enhanced(uint8_t* self, uint64_t id) {
    if (!*self) return 0;
    VoiceTalker* const t = &voice_data()->talkers[voice_slot(id)];
    voice_silence(t->id);
    game_function<D1_GAME_ABI void(VoiceTalker*)>(0x00b47db0)(t);
    return 1;
}
D1_ENHANCED(00b49550, voice_talker_leave_enhanced);

D1_GAME_ABI uint8_t voice_talker_mute_enhanced(uint8_t* self, uint64_t id) {
    if (!*self) return 0;
    VoiceTalker* const t = &voice_data()->talkers[voice_slot(id)];
    t->flags |= kMuted;
    voice_silence(t->id);
    return 1;
}
D1_ENHANCED(00b49640, voice_talker_mute_enhanced);

D1_GAME_ABI uint8_t voice_packet_enhanced(uint8_t* self, uint64_t id, const uint8_t* record) {
    if (!*self) return 0;
    VoiceTalker* const t = &voice_data()->talkers[voice_slot(id)];
    if ((t->flags & (kMuted | kInUse)) != kInUse) return 0;
    uint16_t header;
    std::memcpy(&header, record, sizeof header);
    const uint32_t number = header >> 5, size = header & 0x1f;
    if (!size || size > kVoiceFrameBytes) return 0;  // (another player's machine is not to be trusted)
    const int lost = t->next == 0xffff ? 0 : voice::frames_lost(t->next, number);
    if (lost < 0) return 0;  // too late: its place was filled
    t->next = (number + 1) & 0x7ff;
    voice_hear(t->id, record + 2, size, uint32_t(lost), 1 - t->quiet, !image_global<uint8_t>(kVoiceNotOnHeadset),
               image_global<uint8_t>(kVoiceInMix));
    return 1;
}
D1_ENHANCED(00b496e0, voice_packet_enhanced);

D1_GAME_ABI uint8_t voice_local_speaks_enhanced(uint8_t* self, int32_t user) {
    return *self && voice_local(user) && voice_frame_waiting();
}
D1_ENHANCED(00b499a0, voice_local_speaks_enhanced);

// The game's sound asks with the talker's ring; the ring itself is not used.
D1_GAME_ABI uint8_t voice_ring_read_enhanced(VoiceRing* ring, const VoiceBuffers* to, int32_t frames, int32_t* got) {
    *got = 0;
    if (frames <= 0 || to->channels <= 0) return 1;
    *got = int32_t(voice_mix(int(ring - &image_global<VoiceRing>(kVoiceRings)), to->channel[0], uint32_t(frames)));
    for (int32_t c = 1; c < to->channels; ++c) std::memcpy(to->channel[c], to->channel[0], size_t(*got) * 2);
    return 1;
}
D1_ENHANCED(00b49ab0, voice_ring_read_enhanced);

D1_GAME_ABI void voice_talker_quiet_enhanced(float quiet, uint8_t* self, uint64_t id) {
    if (!*self) return;
    VoiceTalker* const t = &voice_data()->talkers[voice_slot(id)];
    if (t->quiet == quiet) return;
    t->quiet = quiet;
    voice_gain(t->id, 1 - quiet);
}
D1_ENHANCED(00b49c00, voice_talker_quiet_enhanced);

}  // namespace d1::engine::platform
