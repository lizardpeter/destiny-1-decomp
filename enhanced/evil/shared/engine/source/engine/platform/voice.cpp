// P0098: voice chat on the PC (native/src/native_voice.h): the player's microphone, a PC codec whose frames travel in
// the voice part of the engine's network packets, and the other players on the headset or in the game's sound, as its setting says.
// There are no ports, no thread that carries samples and no limit of seven speakers at a time: a packet is decoded when
// it comes in and played by whoever plays it. Who hears whom is still the engine's own decision.
#include "engine/platform/voice.h"

#include <chrono>
#include <cstring>
#include <mutex>
#include <vector>

#include "native_voice.h"
#include "voice_numbers.h"
#include "voice_queue.h"

namespace d1::engine::platform {
namespace {
constexpr uint8_t kMuted = 1, kInUse = 2;
static_assert(kVoiceTalkers == kVoiceRemoteTalkers && kVoiceFrameBytes == voice::kFrameBytes);

// The player's frames: the tick's, and those that wait for a packet to each player.
struct Outgoing {
    std::mutex mutex;
    std::vector<voice::Frame> tick;
    voice::Queue queue;
};
Outgoing& outgoing() {
    static Outgoing& o = *new Outgoing;
    return o;
}
double now_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void forget_outgoing() {
    std::lock_guard lock(outgoing().mutex);
    outgoing().tick.clear(), outgoing().queue.clear();
}
uint8_t* globals() { return image_global<uint8_t*>(kVoiceGlobals); }
template <class T>
T& at(uint8_t* p, uint64_t offset) { return *reinterpret_cast<T*>(p + offset); }
}  // namespace

D1_GAME_ABI void voice_open_enhanced(uint8_t* self) {
    voice_data_make();
    for (LocalVoice& l : voice_data()->locals) game_function<D1_GAME_ABI void(LocalVoice*)>(0x00b47df0)(&l);
    image_global<uint32_t>(kVoiceSourceRate) = kVoiceRate;  // of the sources that play voices in the game's sound
    voice_start();
    *self = 1;
}
D1_ENHANCED(00b48280, voice_open_enhanced);

D1_GAME_ABI void voice_close_enhanced(uint8_t* self) {
    if (*self) {
        forget_outgoing();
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

// The caller (00b43660) works out who should hear them and hands every record on to the queue, which here takes the
// tick's frames all at once: what it is told of is that one time, and nothing is in its buffer.
D1_GAME_ABI uint8_t voice_packets_enhanced(uint8_t* self, int32_t user, uint8_t*, uint32_t, int32_t* bytes, int32_t* count) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t || t->flags & kMuted) return 0;
    Outgoing& o = outgoing();
    std::lock_guard lock(o.mutex);
    o.tick.clear();
    voice_link(o.queue.oldest(now_ms()));  // (how well the packets take them)
    voice::Frame f{};
    f.since = now_ms();
    while (const uint32_t size = voice_next_frame(f.bytes)) {
        f.size = uint16_t(size), f.number = t->next;
        o.tick.push_back(f);
        t->next = (t->next + 1) & 0x7ff;
    }
    *bytes = 0;
    *count = !o.tick.empty();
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

// Between the players: the voice part of a network packet (at most 512 bytes) is a bit that is 1 (the console's begins
// with a 0), then for each frame a 1, flag:1 speaker:5 number:11 size:8 and its bytes, then a 0.
D1_GAME_ABI void voice_queue_add_enhanced(VoiceQueues* self, int32_t source, const uint8_t*, int32_t, const uint32_t (*to)[2], const uint8_t* flag) {
    Outgoing& o = outgoing();
    std::lock_guard lock(o.mutex);
    if (self->open && self->of[source].open) {
        for (voice::Frame& f : o.tick) {
            f.to = (*to)[0] & ((1u << kVoiceRemoteTalkers) - 1), f.source = uint8_t(source), f.flag = *flag & 1;
            o.queue.add(f);
        }
    }
    o.tick.clear();
}
D1_ENHANCED(00b4be30, voice_queue_add_enhanced);

D1_GAME_ABI uint8_t voice_queue_waits_enhanced(VoiceQueues* self, int32_t slot) {
    std::lock_guard lock(outgoing().mutex);
    return self->open && outgoing().queue.waiting(uint32_t(slot), now_ms());
}
D1_ENHANCED(00b4bf40, voice_queue_waits_enhanced);

D1_GAME_ABI void voice_queue_write_enhanced(VoiceQueues* self, int32_t slot, BitStream* to) {
    constexpr int32_t kHeadBits = 1 + 1 + 5 + 11 + 8;
    const auto bits = game_function<D1_GAME_ABI void(BitStream*, const void*, int32_t)>(0x00072e30);
    const auto put = [&](uint32_t v, int32_t n) {
        const uint8_t b[4] = {uint8_t(v << (32 - n) >> 24), uint8_t(v << (32 - n) >> 16), uint8_t(v << (32 - n) >> 8), uint8_t(v << (32 - n))};
        bits(to, b, n);
    };
    std::lock_guard lock(outgoing().mutex);
    if (!self->open || to->room() < 2 || !outgoing().queue.waiting(uint32_t(slot), now_ms())) return;
    const int32_t before = to->room();
    put(1, 1);
    outgoing().queue.send(uint32_t(slot), now_ms(), [&](const voice::Frame& f) {
        if (to->room() < kHeadBits + f.size * 8 + 1) return false;
        put(1u << 25 | uint32_t(f.flag) << 24 | uint32_t(f.source) << 19 | uint32_t(f.number) << 8 | f.size, kHeadBits);
        bits(to, f.bytes, f.size * 8);
        return true;
    });
    put(0, 1);
    // The network's sender (00b05280) takes voice beyond the console's small allowance out of what the game itself may
    // send. It is given the allowance for all of it: the voice of a fireteam is nothing to a PC's connection.
    if (uint8_t* const sender = image_global<uint8_t*>(kSender)) at<int32_t>(sender, kSenderVoiceBits) += (before - to->room() + 7) & ~7;
}
D1_ENHANCED(00b4bfb0, voice_queue_write_enhanced);

namespace {
// A frame that came in, by the engine's own rules for who is heard (00b4c5f0, 00b45c50).
void came_in(uint32_t slot, uint8_t flag, uint32_t number, const uint8_t* bytes, uint32_t size) {
    uint8_t* const g = globals();
    if (!game_function<D1_GAME_ABI uint8_t(uint32_t)>(0x00b44ce0)(slot) || game_function<D1_GAME_ABI uint8_t(uint32_t)>(0x00b459b0)(slot)) return;
    game_function<D1_GAME_ABI void(uint8_t*, uint32_t, uint8_t)>(0x00b4b130)(game_function<D1_GAME_ABI uint8_t*()>(0x00b435d0)(), slot, flag);
    uint8_t* const player = g + kVoicePlayers + slot * kVoicePlayerBytes;
    if (!g[0x1761] || !at<int32_t>(g, 8) || !(player[0x18] & 0x10) || (!at<int32_t>(player, 0x14) && !at<int32_t>(g, 0x1764 + slot * 4))) return;
    at<int64_t>(player, 0x38) =
        image_global<uint8_t>(0x026553a8) ? image_global<int64_t>(0x026553b0) : game_function<D1_GAME_ABI int64_t()>(0x000694d0)();
    if (!g[kVoiceEngine]) return;
    VoiceTalker* const t = &voice_data()->talkers[slot];
    if ((t->flags & (kMuted | kInUse)) != kInUse) return;
    const int lost = t->next == 0xffff ? 0 : voice::frames_lost(t->next, number);
    if (lost < 0) return;  // too late: its place was filled
    t->next = (number + 1) & 0x7ff;
    voice_hear(t->id, bytes, size, uint32_t(lost), 1 - t->quiet, !image_global<uint8_t>(kVoiceNotOnHeadset), image_global<uint8_t>(kVoiceInMix));
}
}  // namespace

D1_GAME_ABI void voice_queue_read_enhanced(VoiceQueues* self, BitStream* from) {
    if (!self->open) return;
    const auto bits = game_function<D1_GAME_ABI uint64_t(BitStream*, int32_t)>(0x00072c70);
    const auto room = [&] { return from->size * 8 - from->now.moved; };  // (another player's machine is not to be trusted)
    if (room() < 1 || !bits(from, 1)) return;
    while (room() >= 26 && bits(from, 1)) {
        const uint32_t flag = uint32_t(bits(from, 1)), slot = uint32_t(bits(from, 5)), number = uint32_t(bits(from, 11)), size = uint32_t(bits(from, 8));
        if (slot >= uint32_t(kVoiceRemoteTalkers) || !size || size > kVoiceFrameBytes || room() < int32_t(size) * 8) return;
        uint8_t bytes[kVoiceFrameBytes];
        game_function<D1_GAME_ABI void(BitStream*, void*, int32_t)>(0x000730b0)(from, bytes, int32_t(size) * 8);
        came_in(slot, uint8_t(flag), number, bytes, size);
    }
}
D1_ENHANCED(00b4c260, voice_queue_read_enhanced);

D1_GAME_ABI void voice_queue_clear_enhanced(VoiceQueues* self) {
    if (self->open) forget_outgoing();
}
D1_ENHANCED(00b4bde0, voice_queue_clear_enhanced);

// The console sends voice five times a second to a machine that is in the world (its tuning's +0xb0): 512 bytes each, so
// 20 kbit/s at most, in lumps of 200 ms. Here it goes with every packet of the game's, 30 a second.
D1_GAME_ABI float packet_due_enhanced(uint8_t* sender, uint32_t machine, uint8_t closing, uint8_t urgent, uint8_t wanted, uint8_t* voice,
                                      int64_t* late, uint8_t* limited) {
    if (at<uint64_t>(sender, kSenderPaced) >> (machine & 63) & 1)  // (others have no place in its table)
        reinterpret_cast<Machine*>(sender + int64_t(int32_t(machine)) * kMachineBytes)->voice_next = 0;
    return packet_due(sender, machine, closing, urgent, wanted, voice, late, limited);
}
D1_ENHANCED(00b0ace0, packet_due_enhanced);

}  // namespace d1::engine::platform
