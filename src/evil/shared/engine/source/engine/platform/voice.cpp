// The voice engine on the console's voice library (include/engine/platform/voice.h). Verified by
// tests/replay/verify_voice.py. The names are made up (records/names.tsv).
#include "engine/platform/voice.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
RemoteVoice* remotes() { return &image_global<RemoteVoice>(kVoiceRemotes); }

struct Lock {
    uint32_t id = image_global<uint32_t>(kVoiceLock);
    Lock() { call<D1_GAME_ABI void(uint32_t, int32_t)>(0x000f2c60)(id, 0); }
    ~Lock() { call<D1_GAME_ABI void(uint32_t, int32_t)>(0x000f2dc0)(id, 0); }
};

// The ports (00b47ba0..00b48000).
VoicePortInfo port_info(const VoicePort* p) {
    VoicePortInfo i;
    call<D1_GAME_ABI void(const VoicePort*, VoicePortInfo*)>(0x00b47ca0)(p, &i);
    return i;
}
bool has_ports(const LocalVoice* l) { return call<D1_GAME_ABI uint8_t(const LocalVoice*)>(0x00b47e30)(l); }
void mute_encoded(LocalVoice* l, bool muted) { call<D1_GAME_ABI void(LocalVoice*, uint32_t)>(0x00b47e50)(l, muted); }
void remote_ends(RemoteVoice* r) { call<D1_GAME_ABI void(RemoteVoice*)>(0x00b48000)(r); }

// The local talker's ports; none: a null pointer the original doesn't check either.
LocalVoice* ports_of(const LocalTalker* t) {
    for (LocalVoice& l : voice_data()->locals)
        if (l.talker == t->id) return &l;
    return nullptr;
}
RemoteVoice* speaking(int32_t talker) {
    for (int i = 0; i < kVoiceRemoteGroups; ++i)
        if (remotes()[i].talker == talker) return &remotes()[i];
    return nullptr;
}
}  // namespace

D1_GAME_ABI void voice_open(uint8_t* self) {
    voice_data_make();
    call<D1_GAME_ABI void(uint32_t*)>(0x00b48410)(&image_global<uint32_t>(kVoiceLock));  // the lock, no ports, the thread
    struct alignas(32) {
        uint32_t application;
        uint32_t pad;
        uint64_t callback, user, unknown_18, unknown_20;
    } settings = {0x20000000, 0, 0, 0, 0, 0};
    call<D1_GAME_ABI int32_t(void*, uint32_t)>(0x012abce0)(&settings, 0x64);  // sceVoiceInit
    uint64_t resources[1];
    call<D1_GAME_ABI int32_t(void*)>(0x012abcf0)(resources);  // sceVoiceGetResourceInfo
    VoiceGroups groups;
    {
        const Lock lock;
        groups = {remotes(), voice_data()->locals};
        call<D1_GAME_ABI void(VoiceGroups*)>(0x00b485a0)(&groups);  // makes the ports
        call<D1_GAME_ABI void(VoiceGroups*)>(0x00b48840)(&groups);  // and joins them
    }
    struct {
        void* memory;
        uint32_t size;
        uint8_t unknown_0c[0x14];
    } start;
    start.memory = &image_global<uint8_t>(kVoiceMemory);
    start.size = 0x40000;
    call<D1_GAME_ABI int32_t(void*)>(0x012abd00)(&start);  // sceVoiceStart
    *self = 1;
}
D1_FAITHFUL(00b48280, voice_open);

D1_GAME_ABI void voice_close(uint8_t* self) {
    if (*self) {
        __atomic_store_n(&image_global<int32_t>(kVoiceThreadRuns), 0, __ATOMIC_SEQ_CST);
        void* const thread = &image_global<uint8_t>(kVoiceThread);
        call<D1_GAME_ABI void(void*)>(0x000f83a0)(thread);
        call<D1_GAME_ABI void(void*)>(0x000f83f0)(thread);
        call<D1_GAME_ABI int32_t()>(0x012abd20)();  // sceVoiceStop
        {
            const Lock lock;
            VoiceGroups groups = {remotes(), voice_data()->locals};
            call<D1_GAME_ABI void(VoiceGroups*)>(0x00b48ab0)(&groups);
            call<D1_GAME_ABI void(VoiceGroups*)>(0x00b48c80)(&groups);
        }
        voice_data_drop();
        call<D1_GAME_ABI int32_t()>(0x012abd30)();  // sceVoiceEnd
        call<D1_GAME_ABI int32_t()>(0x012abd40)();  // sceNpPartyTerminate
    }
    *self = 0;
}
D1_FAITHFUL(00b489b0, voice_close);

D1_GAME_ABI void voice_tick(uint8_t*) {
    LocalVoice* locals = voice_data()->locals;
    call<D1_GAME_ABI void(LocalVoice**)>(0x00b48ef0)(&locals);  // who has a microphone
    call<D1_GAME_ABI int32_t()>(0x012abd50)();                  // sceNpPartyCheckCallback
}
D1_FAITHFUL(00b48ea0, voice_tick);

D1_GAME_ABI uint8_t voice_local_join(uint8_t* self, int32_t user) {
    VoiceData* const v = voice_data();
    if (!*self || v->local.user != -1) return 0;
    v->local.user = user;
    v->local.flags |= 2;
    uint8_t joined = 0;
    for (LocalVoice& l : v->locals) {
        if (!has_ports(&l) || l.user == -1 || l.talker != -1) continue;
        l.talker = v->local.id;
        mute_encoded(&l, false);
        call<D1_GAME_ABI void(LocalVoice*)>(0x00b47f00)(&l);  // what was heard before is dropped
        joined = 1;
        break;
    }
    v->local.next = 0;
    return joined;
}
D1_FAITHFUL(00b48f80, voice_local_join);

D1_GAME_ABI uint8_t voice_local_leave(uint8_t* self, int32_t user) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t) return 0;
    call<D1_GAME_ABI void(LocalVoice*)>(0x00b47ed0)(ports_of(t));  // muted, and nobody's
    call<D1_GAME_ABI void(LocalTalker*)>(0x00b47de0)(t);
    return 1;
}
D1_FAITHFUL(00b49040, voice_local_leave);

D1_GAME_ABI uint8_t voice_local_channel(uint8_t* self, int32_t user) {
    if (*self && voice_local(user)) {
        const Lock lock;
        VoiceGroups groups = {remotes(), &image_global<VoiceRing>(kVoiceRings)};
        call<D1_GAME_ABI void(VoiceGroups*)>(0x00b49160)(&groups);  // nobody speaks any more
    }
    return 0;
}
D1_FAITHFUL(00b490d0, voice_local_channel);

D1_GAME_ABI uint8_t voice_local_unmute(uint8_t* self, int32_t user) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t) return 0;
    t->next = 0;
    t->flags &= ~1;
    mute_encoded(ports_of(t), false);
    return 1;
}
D1_FAITHFUL(00b49210, voice_local_unmute);

D1_GAME_ABI uint8_t voice_local_mute(uint8_t* self, int32_t user) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t) return 0;
    t->flags |= 1;
    mute_encoded(ports_of(t), true);
    return 1;
}
D1_FAITHFUL(00b49290, voice_local_mute);

D1_GAME_ABI uint8_t voice_packets(uint8_t* self, int32_t user, uint8_t* out, uint32_t, int32_t* bytes, int32_t* count) {
    LocalTalker* const t = *self ? voice_local(user) : nullptr;
    if (!t || t->flags & 1) return 0;
    VoicePort* const port = &ports_of(t)->encoded;
    const VoicePortInfo i = port_info(port);
    const int32_t waiting = int32_t(i.bytes / i.frame), most = waiting < 10 ? waiting : 10;
    int32_t n = 0, at = 0;
    while (n < most) {
        const uint32_t size = call<D1_GAME_ABI uint32_t(VoicePort*, void*, uint32_t)>(0x00b47cc0)(port, out + at + 2, kVoiceRecordBytes - 2);
        if (!size) break;
        *reinterpret_cast<uint16_t*>(out + at) = uint16_t(t->next << 5 | (size & 0x1f));
        at += kVoiceRecordBytes;
        t->next = (t->next + 1) & 0x7ff;
        ++n;
    }
    *bytes = at;
    *count = n;
    return 1;
}
D1_FAITHFUL(00b49310, voice_packets);

D1_GAME_ABI uint8_t voice_talker_leave(uint8_t* self, uint64_t id) {
    if (!*self) return 0;
    VoiceData* const v = voice_data();
    VoiceTalker* const t = &v->talkers[voice_slot(id)];
    {
        const Lock lock;
        if (RemoteVoice* r = speaking(t->id)) remote_ends(r);
    }
    call<D1_GAME_ABI void(VoiceTalker*)>(0x00b47db0)(t);
    return 1;
}
D1_FAITHFUL(00b49550, voice_talker_leave);

D1_GAME_ABI uint8_t voice_talker_mute(uint8_t* self, uint64_t id) {
    if (!*self) return 0;
    VoiceData* const v = voice_data();
    VoiceTalker* const t = &v->talkers[voice_slot(id)];
    t->flags |= 1;
    const Lock lock;
    if (RemoteVoice* r = speaking(t->id)) remote_ends(r);
    return 1;
}
D1_FAITHFUL(00b49640, voice_talker_mute);

D1_GAME_ABI uint8_t voice_packet(uint8_t* self, uint64_t id, const uint8_t* record) {
    if (!*self) return 0;
    VoiceData* const v = voice_data();
    VoiceTalker* const t = &v->talkers[voice_slot(id)];
    const int32_t talker = t->id;
    const Lock lock;
    RemoteVoice* r = speaking(talker);
    if (!r) {  // speaks up: the first free ports are the talker's
        if (*reinterpret_cast<uint16_t*>(&t->flags) != 2) return 0;
        for (int i = 0; i < kVoiceRemoteGroups && !r; ++i)
            if (remotes()[i].talker == -1 && remotes()[i].state == 0) r = &remotes()[i];
        if (!r) return 0;
        call<D1_GAME_ABI void(VoicePort*, uint32_t)>(0x00b47c40)(&r->encoded, 0);  // heard
        r->heard = call<D1_GAME_ABI int64_t()>(0x000694d0)();
        call<D1_GAME_ABI void(RemoteVoice*)>(0x00b47f00)(r);
        r->talker = talker;
        r->state = 1;
        call<D1_GAME_ABI void(RemoteVoice*, float)>(0x00b47fa0)(r, t->quiet);
        call<D1_GAME_ABI void(VoiceTalker*)>(0x00086430)(t);  // no number yet
    }
    const VoicePortInfo i = port_info(&r->encoded);
    const bool numbered = call<D1_GAME_ABI uint8_t(const VoiceTalker*)>(0x00b47d70)(t);
    const uint32_t header = *reinterpret_cast<const uint16_t*>(record), number = header >> 5, size = header & 0x1f;
    int32_t lost = 0;
    if (numbered) {
        const int32_t ahead = int32_t(number) - t->next;
        lost = ahead;
        if (int16_t(ahead) < 0 && -int32_t(int16_t(ahead)) > 0x400) lost = int16_t(ahead) + 0x800;
        lost = int16_t(lost);
    } else {
        t->next = uint16_t(number);
    }
    if (lost >= 0) t->next = (number + size / i.frame) & 0x7ff;
    if (size % i.frame || i.bytes < i.frame) return 0;
    return size == call<D1_GAME_ABI uint32_t(RemoteVoice*, const void*, uint32_t, int32_t)>(0x00b47d00)(r, record + 2, size, lost);
}
D1_FAITHFUL(00b496e0, voice_packet);

D1_GAME_ABI uint8_t voice_local_speaks(uint8_t* self, int32_t user) {
    const LocalTalker* const t = *self ? voice_local(user) : nullptr;
    return t && port_info(&ports_of(t)->encoded).bytes != 0;
}
D1_FAITHFUL(00b499a0, voice_local_speaks);

D1_GAME_ABI uint8_t voice_ring_read(VoiceRing* ring, const VoiceBuffers* to, int32_t frames, int32_t* got) {
    constexpr int32_t kSize = 0x800;
    const int32_t written = __atomic_load_n(&ring->written, __ATOMIC_SEQ_CST), read = __atomic_load_n(&ring->read, __ATOMIC_SEQ_CST);
    int32_t n = (written + kSize - read) % kSize;
    if (n > frames) n = frames;
    const int32_t to_end = kSize - read, first = n < to_end ? n : to_end;
    const auto copy = [](void* a, const void* b, int64_t size) {
        call<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(a, b, uint64_t(size));
    };
    // (one ring's worth further on for each channel: there is only ever one)
    const auto samples = [&](int32_t channel) { return reinterpret_cast<const int16_t*>(ring) + int64_t(int8_t(channel)) * kSize; };
    for (int32_t c = 0; c < to->channels; ++c) copy(to->channel[c], samples(c) + read, int64_t(first) * 2);
    if (n > to_end)
        for (int32_t c = 0; c < to->channels; ++c) copy(to->channel[c] + first, samples(c), int64_t(n - first) * 2);
    int32_t expected = read;
    __atomic_compare_exchange_n(&ring->read, &expected, (n + read) % kSize, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    *got = n;
    return 1;
}
D1_FAITHFUL(00b49ab0, voice_ring_read);

D1_GAME_ABI void voice_talker_quiet(float quiet, uint8_t* self, uint64_t id) {
    if (!*self) return;
    VoiceData* const v = voice_data();
    VoiceTalker* const t = &v->talkers[voice_slot(id)];
    if (t->quiet == quiet) return;
    t->quiet = quiet;
    const Lock lock;
    if (RemoteVoice* r = speaking(t->id)) call<D1_GAME_ABI void(RemoteVoice*, float)>(0x00b47fa0)(r, quiet);
}
D1_FAITHFUL(00b49c00, voice_talker_quiet);

namespace {
void* zero_(void* p, uint64_t n) { return call<D1_GAME_ABI void*(void*, int, uint64_t)>(0x012aa980)(p, 0, n); }
}  // namespace

// The queues of records that wait for a network packet.
D1_GAME_ABI void voice_queue_add(VoiceQueues* self, int32_t source, const uint8_t* record, int32_t size, const uint32_t (*to)[2], const uint8_t* flag) {
    if (!self->open || call<D1_GAME_ABI int32_t(int32_t)>(0x00b45cf0)(0) != size) return;
    VoiceQueue* const q = &self->of[source];
    if (!q->open) return;
    int32_t n = q->count;
    if (n > 18) {  // full: all are dropped
        q->count = 0, q->left = 0;
        zero_(q->records, 0x3c0);  // (and the tallies)
        n = 0;
    }
    VoiceRecord* const r = &q->records[n];
    const uint32_t slots = (*to)[0];
    r->left = slots;
    for (int i = 0; i < kVoiceRemoteTalkers; ++i)
        if (slots >> i & 1) ++q->waiting[i].records, q->waiting[i].bytes += size;
    r->to[0] = slots, r->to[1] = (*to)[1];
    r->flag = *flag;
    call<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(r->record, record, uint64_t(int64_t(size)));
    q->left |= slots;
    ++q->count;
}
D1_FAITHFUL(00b4be30, voice_queue_add);

namespace {
// The player's own queue, if it holds something for a slot.
bool own_waits(const VoiceQueues* self, int32_t slot) {
    if (!self->open) return false;
    const int32_t user = call<D1_GAME_ABI int32_t()>(0x00244e40)();
    const int32_t own = user == -1 ? -1 : call<D1_GAME_ABI int32_t(int32_t)>(0x00b44f50)(user);
    return own != -1 && self->of[own].open && self->of[own].left >> (slot & 31) & 1;
}
void write_bit(BitStream* s, uint32_t bit) {
    if (s->now.held < 0x40) {
        ++s->now.held, ++s->now.moved;
        s->now.bits = s->now.bits << 1 | bit;
    } else {
        call<D1_GAME_ABI void(BitStream*, uint64_t, int32_t)>(0x000733a0)(s, bit, 1);
    }
}
}  // namespace

D1_GAME_ABI uint8_t voice_queue_waits(VoiceQueues* self, int32_t slot) { return own_waits(self, slot); }
D1_FAITHFUL(00b4bf40, voice_queue_waits);

D1_GAME_ABI void voice_queue_write(VoiceQueues* self, int32_t slot, BitStream* to) {
    if (!own_waits(self, slot) || to->room() <= 0) return;
    write_bit(to, 0);  // not relayed
    int32_t last = -1;
    for (int32_t i = 0; i < kVoiceRemoteTalkers; ++i) {
        const int32_t source = (self->next[slot] + i) % kVoiceRemoteTalkers;
        VoiceQueue* const q = &self->of[source];
        if (!q->open || !(q->left >> (slot & 31) & 1) || to->room() <= 2) continue;
        to->before[to->kept++] = to->now;
        write_bit(to, 1);  // another speaker
        const int32_t room = to->room();
        call<D1_GAME_ABI void(VoiceQueue*, BitStream*, int32_t, uint8_t, int32_t)>(0x00b4c7f0)(q, to, slot, 0, 1);
        const bool none = to->room() == room;
        call<D1_GAME_ABI void(BitStream*, uint32_t)>(0x00072350)(to, none);  // takes the bit back
        if (!none) last = source;
    }
    if (last != -1) self->next[slot] = (last + 1) % kVoiceRemoteTalkers;
    write_bit(to, 0);
}
D1_FAITHFUL(00b4bfb0, voice_queue_write);

D1_GAME_ABI void voice_queue_read(VoiceQueues* self, BitStream* from) {
    if (!self->open) return;
    const auto bit = call<D1_GAME_ABI uint8_t(BitStream*)>(0x00073430);
    const auto bits = call<D1_GAME_ABI uint64_t(BitStream*, int32_t)>(0x00072c70);
    const uint32_t relayed = uint32_t(bits(from, 1)) & 1;
    if (!bit(from)) return;
    do {
        VoiceSource s;
        s.in_order = bit(from);
        s.slot = uint8_t(bits(from, 5));
        s.count = uint8_t(bits(from, 5) + 1);
        if (s.slot >= kVoiceRemoteTalkers) return;
        if (s.count && s.count <= 20) {
            call<D1_GAME_ABI void(VoiceQueue*, BitStream*, const VoiceSource*, uint32_t)>(0x00b4ce20)(&self->of[s.slot], from, &s, relayed);
            if (call<D1_GAME_ABI uint8_t(const BitStream*)>(0x00072210)(from)) return;  // read past the end
        }
    } while (bit(from));
}
D1_FAITHFUL(00b4c260, voice_queue_read);

D1_GAME_ABI void voice_queue_clear(VoiceQueues* self) {
    if (!self->open) return;
    for (VoiceQueue& q : self->of) {
        q.count = 0, q.left = 0;
        zero_(q.records, 0x3c0);
    }
}
D1_FAITHFUL(00b4bde0, voice_queue_clear);

D1_GAME_ABI float packet_due(uint8_t* sender, uint32_t machine, uint8_t closing, uint8_t urgent, uint8_t wanted, uint8_t* voice,
                             int64_t* late, uint8_t* limited) {
    const auto connecting = call<D1_GAME_ABI uint8_t(uint32_t)>(0x00af5560);
    const Machine* const m = reinterpret_cast<const Machine*>(sender + int64_t(int32_t(machine)) * kMachineBytes);
    const bool paced = *reinterpret_cast<const uint64_t*>(sender + kSenderPaced) >> (machine & 63) & 1;
    bool speaks = call<D1_GAME_ABI uint8_t(uint32_t)>(0x00b45df0)(machine) & 1;
    int64_t by = -1;
    if (paced && speaks) {
        const int64_t next = m->voice_next;
        by = (image_global<uint8_t>(0x026553a8) ? image_global<int64_t>(0x026553b0) : call<D1_GAME_ABI int64_t()>(0x000694d0)()) - next;
        speaks = by >= 0;
    }
    float due = -1;
    if (closing) {
        connecting(machine);
    } else {
        if (!(*reinterpret_cast<const uint64_t*>(sender + kSenderPaced) & 1ull << (machine & 63))) due = urgent || wanted || speaks ? -1.f : 0.f;
        else if (!wanted && !urgent && !speaks) due = m->in_world ? m->interval : 0;
        else if (m->in_world || m->in_game) due = m->interval;
        else due = urgent || speaks ? -1.f : 4.f;
        if (connecting(machine)) {
            int32_t most, now;
            call<D1_GAME_ABI void(uint32_t, int32_t*, int32_t*)>(0x00af5580)(machine, &most, &now);
            const float* const tuning = *reinterpret_cast<const float* const*>(sender + kSenderTuning);
            const float full = float(now) / (float(most) * tuning[0x58 / 4]);
            if (!(full >= 1)) {
                const float rate = 1 / call<D1_GAME_ABI float(float, float, float, float, float)>(0x000ab5f0)(1, 0, tuning[0x5c / 4], tuning[0x60 / 4], full);
                if (!(due > 0) || !(rate > due)) *limited = 1, due = rate;
            }
        }
    }
    *voice = speaks;
    *late = by;
    return due;
}
D1_FAITHFUL(00b0ace0, packet_due);

}  // namespace d1::engine::platform
