// The functions of timing.h, for an Os that tells the time, locks and signals: the console's (src/external_libraries/
// wwise/timing.cpp, exact) or the PC's (enhanced/external_libraries/wwise/timing.cpp, P0116). What they do with it is the
// same code.
#pragma once
#include <xmmintrin.h>

#include "external_libraries/wwise/timing.h"

namespace d1::wwise {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
void* allocate(int32_t pool, uint64_t size) { return call<D1_GAME_ABI void*(int32_t, uint64_t)>(0x00e965e0)(pool, size); }
void release(int32_t pool, void* p) { call<D1_GAME_ABI void(int32_t, void*)>(0x00e96720)(pool, p); }
int32_t memory_pool() { return image_global<int32_t>(0x018fb8c0); }
int32_t stream_pool() { return image_global<int32_t>(0x018fb9e0); }
float ticks_per_ms() { return image_global<float>(kTicksPerMs); }
constexpr uint32_t kSuccess = 1, kFail = 2, kInvalidParameter = 0x1f;

template <class E>
E* find(E* first, uint32_t count, uint32_t id) {
    E* const end = first + count;
    for (E* e = first; e != end; ++e)
        if (e->playing_id == id) return e;
    return nullptr;
}
// The id's entry, a new one when there is none; null without memory.
template <class E>
E* find_or_add(PositionList<E>* l, uint32_t id) {
    if (E* e = find(l->entries, l->count, id)) return e;
    if (l->count >= l->capacity) {
        const uint32_t capacity = l->capacity + 1;
        E* grown = static_cast<E*>(allocate(memory_pool(), uint64_t(capacity) * sizeof(E)));
        if (!grown) return nullptr;
        if (l->entries) {
            for (uint32_t i = 0; i < l->count; ++i) grown[i] = l->entries[i];
            release(memory_pool(), l->entries);
        }
        l->entries = grown;
        l->capacity = capacity;
    }
    E* e = &l->entries[l->count++];
    e->playing_id = id;
    return e;
}

template <class R>
R virtual_call(Stream* s, size_t offset) {
    return reinterpret_cast<D1_GAME_ABI R (*)(Stream*)>(s->vtable[offset / 8])(s);
}
bool can_destroy(Stream* s) { return virtual_call<bool>(s, 0x10); }
Stream* destroy(StreamDevice* d, Stream* before, Stream* s) {
    Stream* next = s->next;
    (d->streams == s ? d->streams : before->next) = next;
    const int32_t pool = stream_pool();
    virtual_call<void>(s, 0x00);
    release(pool, s);
    return next;
}
void count_manual(Stream* s) { game_function<decltype(io_manual_add)>(0x00f28090)(s->device); }
// ---- positions
template <class Os>
D1_GAME_ABI uint32_t music_position_add_body(MusicPositions* l, uint32_t playing_id) {
    Os::lock(&l->lock);
    MusicPosition* e = find_or_add(l, playing_id);
    if (e) {
        e->info_10 = 0;
        e->info_08 = 0;
        e->info_00 = 0;
        e->time = Os::now_us();
    }
    Os::unlock(&l->lock);
    return e ? kSuccess : kFail;
}

template <class Os>
D1_GAME_ABI void music_position_set_body(MusicPositions* l, uint32_t playing_id, const SegmentInfo* info) {
    Os::lock(&l->lock);
    if (MusicPosition* e = find(l->entries, l->count, playing_id)) {
        e->info_10 = info->unknown_10;
        e->info_00 = info->unknown_00;
        e->info_08 = info->unknown_08;
        e->time = Os::now_us();
    }
    Os::unlock(&l->lock);
}

// The first source of a playing id reports where it is. (The original looks it up before it takes the lock, B0250.)
template <class Os>
D1_GAME_ABI void source_position_set_body(SourcePositions* l, uint32_t playing_id, const SourceInfo* info, uint64_t source) {
    if constexpr (Os::kLooksUpLocked) Os::lock(&l->lock);
    SourcePosition* e = find(l->entries, l->count, playing_id);
    if constexpr (!Os::kLooksUpLocked) Os::lock(&l->lock);
    if (e) {
        if (e->source != source) return Os::unlock(&l->lock);
    } else {
        e = find_or_add(l, playing_id);
        if (!e) return Os::unlock(&l->lock);
        if (l->count) l->frame_time = Os::now_us();
        e->source = source;
    }
    e->info = *info;
    e->time = l->frame_time;
    Os::unlock(&l->lock);
}

template <class Os>
D1_GAME_ABI uint32_t source_position_get_body(SourcePositions* l, uint32_t playing_id, uint32_t* ms, uint8_t extrapolate) {
    Os::lock(&l->lock);
    uint32_t r = kFail, at = 0;
    const SourcePosition* e = find(l->entries, l->count, playing_id);
    if (e && e->info.sample_rate != 1) {
        const float rate = float(int64_t(e->info.sample_rate));
        float position = float(int64_t(e->info.position)) * 1000.0f / rate;
        at = uint32_t(_mm_cvttss_si64(_mm_set_ss(float(int64_t(e->info.duration)) * 1000.0f / rate)));
        if (extrapolate) position += float(Os::now_us() - e->time) / ticks_per_ms() * e->info.rate;
        const uint32_t p = uint32_t(_mm_cvttss_si64(_mm_set_ss(position)));
        if (p < at) at = p;
        r = kSuccess;
    }
    *ms = at;
    Os::unlock(&l->lock);
    return r;
}

// ---- the audio frame's mix: the voices, the busses, the outputs
template <class Os>
D1_GAME_ABI void mix_frame_body() {
    auto* positions = image_global<SourcePositions*>(kSourcePositions);
    if (positions->count) positions->frame_time = Os::now_us();
    call<D1_GAME_ABI void(uint32_t)>(0x00ecef60)(Os::kFrame);
    call<D1_GAME_ABI void()>(0x00ef7bc0)();
    VoiceList& voices = image_global<VoiceList>(kVoices);
    Voice* before = nullptr;
    for (Voice* v = voices.first; v;) {
        MixState m;
        m.data = 0;
        m.offset = 0;
        m.markers = 0;
        m.max_samples = Os::kFrame;
        m.zero_34 = m.zero_35 = 0;
        m.result = 0x2b;
        m.low_latency = v->settings[3][0x196] >> 7;
        m.zero_40 = 0;
        if (m.low_latency) m.max_samples = Os::kFrame / 128;
        if (v->state == 1 && call<D1_GAME_ABI bool(Voice*, MixState*)>(0x00efcb80)(v, &m)) {
            m.voice = v;
            m.valid = 0;
            m.offset = 0;
            m.markers = 0;
            m.position = 0xffffffff;
            call<D1_GAME_ABI void(MixState*)>(0x00ef8440)(&m);
            if (m.result == 0x2e) call<D1_GAME_ABI void(void*, MixState*)>(0x00eff200)(m.voice, &m);
            else call<D1_GAME_ABI void(void*)>(0x00efdaf0)(m.voice);
        }
        call<D1_GAME_ABI void(Voice*, MixState*)>(0x00ef7b20)(v, &m);
        Voice* next = v->next;
        if (v->state == 2) {
            (voices.first == v ? voices.first : before->next) = next;
            if (voices.last == v) voices.last = before;
            --voices.count;
            call<D1_GAME_ABI void(Voice*)>(0x00ecf170)(v);
            call<D1_GAME_ABI void(Voice*, int32_t)>(0x00ecf360)(v, 0);
        } else {
            before = v;
        }
        v = next;
    }
    struct Array {
        uint8_t* entries;
        uint32_t count;
    };
    Array& busses = image_global<Array>(kMixBusses);
    for (uint32_t i = busses.count - 1; int32_t(i) >= 0; --i) {
        uint8_t* bus = reinterpret_cast<uint8_t**>(busses.entries)[i];
        if (bus[0x580] & 8) continue;
        call<D1_GAME_ABI void(void*)>(0x00ef5820)(bus);
        call<D1_GAME_ABI void(void*)>(0x00efad00)(bus);
    }
    Array& outputs = image_global<Array>(kFrameDevices);
    constexpr size_t kOutput = 0x50;
    if (outputs.count == 0) return;
    uint8_t* o = outputs.entries;
    do {
        call<D1_GAME_ABI void(void*)>(0x00ed06f0)(o);
        o += kOutput;
    } while (o != outputs.entries + size_t(outputs.count) * kOutput);
    if (outputs.count == 0) return;
    o = outputs.entries;
    do {
        call<D1_GAME_ABI void(void*)>(0x00ef92d0)(*reinterpret_cast<void**>(o));
        o += kOutput;
    } while (o != outputs.entries + size_t(outputs.count) * kOutput);
}

// ---- streams
template <class Os>
D1_GAME_ABI void stream_device_starts_body(StreamDevice* d) { d->now = Os::now_us(); }

// Which stream the I/O thread serves next, and in how many ms it needs its data: the most urgent. Streams that are
// over are destroyed on the way. When none is short of data, one that only caches its sound's start (00f21000).
template <class Os>
D1_GAME_ABI Stream* stream_schedule_body(StreamDevice* d, float* deadline) {
    Os::lock(&d->lock);
    d->now = Os::now_us();
    const auto by_buffer = call<D1_GAME_ABI Stream*(StreamDevice*)>(0x00f21000);
    Stream* best = nullptr;
    if (d->io.no_memory) {
        best = call<D1_GAME_ABI Stream*(StreamDevice*, float*)>(0x00f21550)(d, deadline);  // manual streams only
        Os::unlock(&d->lock);
        return best;
    }
    float best_in = 0;
    bool best_counted = false;
    Stream* before = nullptr;
    for (Stream* s = d->streams; s;) {
        if (s->flags & kStreamEnds) {
            if (can_destroy(s)) {
                s = destroy(d, before, s);
                continue;
            }
        } else if (s->flags & kStreamNeedsData) {
            const float in = virtual_call<float>(s, 0x38);
            const bool counted = s->flags & kStreamCounted;
            bool better;
            if (!best) better = true;
            else if (counted != best_counted) better = counted;
            else if (in < 0 || in > 0) better = !(in >= best_in);
            else
                better = s->priority > best->priority || best_in > 0 ||
                         (s->priority == best->priority &&
                          float(d->now - s->asked) / ticks_per_ms() > float(d->now - best->asked) / ticks_per_ms());
            if (better) best = s, best_in = in, best_counted = counted;
        }
        before = s;
        s = s->next;
    }
    if (best) *deadline = best_in;
    if (!best_counted) best = by_buffer(d);
    Os::unlock(&d->lock);
    return best;
}

// A manual stream's read or write.
template <class Os>
D1_GAME_ABI uint32_t stream_transfer_body(Stream* s, uint8_t writes, void* buffer, uint32_t size, uint8_t blocking, uint8_t priority,
                                     float deadline, uint32_t* accepted) {
    *accepted = 0;
    s->transferred = 0;
    const uint8_t status = s->status, flags = s->flags;
    s->status = status & 0xef;
    s->flags = uint8_t((flags & ~kStreamWrites) | uint8_t(writes * 2));
    s->priority = int8_t(priority);
    s->deadline = deadline;
    s->buffer = buffer;
    s->size = size;
    if (!buffer || priority > 100 || !(deadline >= 0)) return kInvalidParameter;
    if ((status & 0xf) == 2 || (status & 0xf) == 4) return kFail;
    if (!writes) {
        if (size % s->block) return kFail;
        if (flags & kStreamOpen) {
            const uint64_t at = s->position, end = *s->bytes;
            if (size + at > end) size = end > at ? uint32_t(end - at) : 0;
            if (flags & kStreamLimited) {
                const uint32_t most = virtual_call<uint32_t>(s, 0x48);
                if (size + at > most) size = most - uint32_t(at);
            }
        }
    }
    if (size == 0) {
        Os::lock(&s->lock);
        s->status = (s->status & 0xf0) | 1;
        uint8_t f = s->flags;
        const bool over = (f & kStreamEnds) && can_destroy(s);
        f = s->flags;
        if (over) {
            if (!(f & kStreamCounted)) s->flags = f | kStreamCounted, count_manual(s);
        } else {
            s->flags = f & ~kStreamNeedsData;
            if (f & kStreamCounted) {
                s->flags = f & ~(kStreamNeedsData | kStreamCounted);
                game_function<decltype(io_manual_remove)>(0x00f280d0)(s->device);
            }
        }
        *accepted = 0;
        Os::unlock(&s->lock);
        return kSuccess;
    }
    s->asked = Os::now_us();
    Os::lock(&s->lock);
    if (blocking) game_function<decltype(task_waits)>(0x00f27d30)(reinterpret_cast<StreamTask*>(s));
    s->status = (s->status & 0xf0) | 2;
    const bool over = (s->flags & kStreamEnds) && can_destroy(s);
    const uint8_t f = s->flags;
    if (!over) s->flags = f | kStreamNeedsData;
    if (!(f & kStreamCounted)) {
        s->flags = uint8_t(f | kStreamCounted | (over ? 0 : kStreamNeedsData));
        count_manual(s);
    }
    Os::unlock(&s->lock);
    uint32_t r = kSuccess;
    if (blocking) {
        game_function<decltype(io_wait_for_task)>(0x00f28220)(s->device, reinterpret_cast<StreamTask*>(s));
        r = (s->status & 0xf) == 1 ? kSuccess : kFail;
    }
    *accepted = size;
    return r;
}

// ---- interactive music
template <class Os>
D1_GAME_ABI uint32_t music_start_body(const float* settings) {
    void*& engine = image_global<void*>(kMusicEngine);
    if (!engine) {
        engine = allocate(memory_pool(), 1);
        if (!engine) return kFail;
        image_global<float>(kMusicVolume) = settings ? *settings : 1.0f;
        call<D1_GAME_ABI void(MusicPositions*)>(0x00e97d30)(&image_global<MusicPositions>(kMusicPositions));
        Os::event_create(&image_global<uint64_t>(kMusicEnded));
        image_global<uint32_t>(kMusicState + 0x20) = 0;
        image_global<uint32_t>(kMusicState + 0x1c) = 0xffffffff;
        image_global<uint64_t>(kMusicState + 0x28) = 0;
        image_global<uint64_t>(kMusicState + 0x10) = 0;
        image_global<uint64_t>(kMusicState + 0x08) = 0;
        image_global<uint64_t>(kMusicState) = 0;
    }
    using Register = D1_GAME_ABI void(void*);
    call<Register>(0x00ebadd0)(&image_global<uint8_t>(0x00e982b0));
    call<Register>(0x00ebae20)(&image_global<uint8_t>(0x00e98360));
    call<Register>(0x00ebae30)(&image_global<uint8_t>(0x00e9c930));
    return kSuccess;
}

template <class Os>
D1_GAME_ABI void music_stop_body(void* engine) {
    call<D1_GAME_ABI void(int64_t)>(0x00ebaeb0)(-1);  // stops everything
    call<D1_GAME_ABI uint32_t()>(0x00eb9400)();
    uint64_t& ended = image_global<uint64_t>(kMusicEnded);
    while (image_global<volatile uint64_t>(kMusicContexts) != 0)
        Os::event_wait(ended);
    Os::event_destroy(ended);
    ended = 0;
    call<D1_GAME_ABI void()>(0x00e9a0a0)();
    image_global<uint64_t>(kMusicContexts + 8) = 0;
    image_global<uint64_t>(kMusicContexts) = 0;
    call<D1_GAME_ABI void(void*)>(0x00e9a360)(&image_global<uint8_t>(kMusicPositions));
    call<D1_GAME_ABI void(void*)>(0x01215370)(&image_global<uint8_t>(kMusicState));
    if (engine) {
        image_global<void*>(kMusicEngine) = nullptr;
        release(memory_pool(), engine);
    }
}

// A piece of music is over: out of the list (first at 0294ceb0, last at 0294ceb8), its playing id told.
template <class Os>
D1_GAME_ABI void music_context_remove_body(void*, void** context) {
    constexpr size_t kNext = 0xa0 / 8, kSequence = 0x90 / 8;
    void**& first = image_global<void**>(kMusicContexts);
    void**& last = image_global<void**>(kMusicContexts + 8);
    void** before = nullptr;
    for (void** c = first; c; before = c, c = static_cast<void**>(c[kNext])) {
        if (c != context) continue;
        (first == c ? first : reinterpret_cast<void**&>(before[kNext])) = static_cast<void**>(c[kNext]);
        if (last == c) last = before;
        break;
    }
    using Virtual = D1_GAME_ABI void**(void**);
    if (auto* sequence = static_cast<uint8_t*>(context[kSequence])) {
        const uint32_t& playing_id = *reinterpret_cast<const uint32_t*>(sequence + 0x30);
        if (playing_id) {
            if (reinterpret_cast<uint8_t*>(context)[0x22] & 2)
                call<D1_GAME_ABI void(void*, uint32_t)>(0x00e9a680)(&image_global<uint8_t>(kMusicPositions), playing_id);
            call<D1_GAME_ABI void(void*, uint32_t, void*)>(0x00ee08c0)(image_global<void*>(kPlayingIds), playing_id, context + 3);
            const auto node = [&] { return reinterpret_cast<Virtual*>((*reinterpret_cast<void***>(context))[0x90 / 8])(context); };
            if (node()) {
                void** n = node();
                reinterpret_cast<D1_GAME_ABI void (*)(void**, int32_t)>((*reinterpret_cast<void***>(n))[0x140 / 8])(n, 3);
            }
        }
        const int32_t pool = memory_pool();
        call<D1_GAME_ABI void(void*)>(0x00e9b710)(sequence);
        release(pool, sequence);
    }
    Os::event_set(image_global<uint64_t>(kMusicEnded));
}
}  // namespace
}  // namespace d1::wwise
