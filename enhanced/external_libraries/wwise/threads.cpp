// P0115: Wwise's threads and what wakes them, on the PC's own threads, mutexes and condition variables
// (host_sync.h, host_condition.h). The objects hold the host handles, so the functions of Wwise that still lock them
// through the console's names reach the same ones.
// - The audio thread follows the PC's sound device (P0085). The console's event for it, set for every batch of
//   commands though nothing waits on it, is gone.
// - A game thread that finds the command queue full sleeps until the audio thread has emptied it. (The original's
//   wait fails at once, B0249: it went round at full speed for up to an audio frame, 21 ms.)
// - The I/O thread goes before the game's threads, as on the console: a sound that starts has nothing buffered, so
//   what this thread waits for a core is heard as a late start.
// - At the end the I/O thread wakes when a transfer ends, not only every 100 ms.
#include "external_libraries/wwise/threads.h"

#include <ctime>

#include "host_condition.h"
#include "host_sync.h"
#include "pc_audio.h"

namespace d1::wwise {
D1_GAME_ABI uint32_t command_queue_put_enhanced(CommandQueue* q, uint16_t* command, uint32_t size);
namespace {
constexpr uint32_t kSuccess = 1, kFail = 2;
HostMutex** mutex(uint64_t& slot) { return reinterpret_cast<HostMutex**>(&slot); }
HostCondition** condition(uint64_t& slot) { return reinterpret_cast<HostCondition**>(&slot); }
uint64_t handle_of(const void* p) { return reinterpret_cast<uint64_t>(p); }
void signal(uint64_t& c) { host_condition_signal(host_condition_at(condition(c))); }
void wait(uint64_t& c, uint64_t& m) { host_condition_wait(host_condition_at(condition(c)), host_mutex_at(mutex(m))); }
struct Locked {
    HostMutex* m;
    explicit Locked(uint64_t& slot) : m(host_mutex_at(mutex(slot))) { host_mutex_lock(m); }
    ~Locked() { host_mutex_unlock(m); }
    Locked(const Locked&) = delete;
};
template <class R>
R virtual_call(IoThread* d, size_t offset) {
    return reinterpret_cast<D1_GAME_ABI R (*)(IoThread*)>(d->vtable[offset / 8])(d);
}
}  // namespace

D1_GAME_ABI void thread_create_enhanced(ThreadMain* entry, void* arg, const ThreadSettings* s, uint64_t* handle, const char* name) {
    constexpr int kDefault = 700;
    int error = 0;  // (the handle is 0 then)
    host_thread_create(entry, arg, s->stack, false, uint32_t(s->priority) - 0x100u <= 0x1ffu ? s->priority : kDefault,
                       s->affinity, name, reinterpret_cast<HostThread**>(handle), &error);
}
D1_ENHANCED(0121db90, thread_create_enhanced);

// ---- the stream manager's I/O thread
D1_GAME_ABI void task_waits_enhanced(StreamTask* t) { t->waiting = handle_of(host_thread_self()); }
D1_ENHANCED(00f27d30, task_waits_enhanced);

D1_GAME_ABI void* io_thread_main_enhanced(IoThread* d) {
    constexpr uint32_t kEndCheckUs = 5000;
    audio::stream_thread_priority();
    virtual_call<void>(d, 0x20);
    for (;;) {
        bool run;
        {
            Locked lock(d->lock);
            const auto work = [&] {
                return d->transfers < d->max_transfers && (d->manual_waiting != 0 || (d->automatic != 0 && d->no_memory == 0));
            };
            while (!work() && d->run != 0) wait(d->wake, d->lock);
            run = d->run != 0;
        }
        if (!run) {  // the device ends: what is under way first
            if (virtual_call<bool>(d, 0x18)) return nullptr;
            Locked lock(d->lock);
            host_condition_wait_us(host_condition_at(condition(d->wake)), lock.m, kEndCheckUs);
        }
        virtual_call<void>(d, 0x10);
    }
}
D1_ENHANCED(00f27f10, io_thread_main_enhanced);

D1_GAME_ABI uint32_t io_thread_start_enhanced(IoThread* d, const ThreadSettings* settings) {
    *mutex(d->done_lock) = host_mutex_create(kMutexChecked, nullptr);
    *condition(d->done) = host_condition_create();
    *mutex(d->lock) = host_mutex_create(kMutexRecursive, nullptr);
    *condition(d->wake) = host_condition_create();
    d->manual_waiting = 0;
    d->automatic = 0;
    d->transfers = 0;
    d->run = 1;
    thread_create_enhanced(reinterpret_cast<ThreadMain*>(&io_thread_main_enhanced), d, settings, &d->thread, "AK::IOThread");
    return d->thread ? kSuccess : kFail;
}
D1_ENHANCED(00f27dc0, io_thread_start_enhanced);

D1_GAME_ABI void io_thread_stop_enhanced(IoThread* d) {
    if (d->lock) {
        Locked lock(d->lock);
        d->run = 0;
        signal(d->wake);
    }
    if (d->thread) {
        host_thread_join(reinterpret_cast<HostThread*>(d->thread), nullptr);
        d->thread = 0;
    }
    host_mutex_destroy(mutex(d->lock));
    host_condition_destroy(condition(d->wake));
    host_mutex_destroy(mutex(d->done_lock));
    host_condition_destroy(condition(d->done));
}
D1_ENHANCED(00f27fd0, io_thread_stop_enhanced);

D1_GAME_ABI void io_manual_add_enhanced(IoThread* d) {
    Locked lock(d->lock);
    if (d->manual_waiting++ == 0) signal(d->wake);
}
D1_ENHANCED(00f28090, io_manual_add_enhanced);
D1_GAME_ABI void io_manual_remove_enhanced(IoThread* d) {
    Locked lock(d->lock);
    --d->manual_waiting;
}
D1_ENHANCED(00f280d0, io_manual_remove_enhanced);
D1_GAME_ABI void io_automatic_add_enhanced(IoThread* d) {
    Locked lock(d->lock);
    if (d->automatic++ == 0 && d->no_memory == 0) signal(d->wake);
}
D1_ENHANCED(00f28100, io_automatic_add_enhanced);
D1_GAME_ABI void io_automatic_remove_enhanced(IoThread* d) {
    Locked lock(d->lock);
    --d->automatic;
}
D1_ENHANCED(00f28150, io_automatic_remove_enhanced);
D1_GAME_ABI void io_memory_freed_enhanced(IoThread* d) {
    if (d->no_memory == 0) return;
    d->no_memory = 0;
    if (d->automatic != 0) signal(d->wake);
}
D1_ENHANCED(00f28180, io_memory_freed_enhanced);
D1_GAME_ABI void io_transfer_ended_enhanced(IoThread* d) {
    Locked lock(d->lock);
    --d->transfers;
    signal(d->wake);
}
D1_ENHANCED(00f281e0, io_transfer_ended_enhanced);

D1_GAME_ABI void io_wait_for_task_enhanced(IoThread* d, StreamTask* t) {
    Locked lock(d->done_lock);
    while (*const_cast<volatile uint64_t*>(&t->waiting) != 0) wait(d->done, d->done_lock);
}
D1_ENHANCED(00f28220, io_wait_for_task_enhanced);
D1_GAME_ABI void io_task_done_enhanced(IoThread* d, StreamTask* t) {
    Locked lock(d->done_lock);
    t->waiting = 0;
    host_condition_broadcast(host_condition_at(condition(d->done)));
}
D1_ENHANCED(00f28280, io_task_done_enhanced);

// ---- the audio thread
D1_GAME_ABI void* audio_thread_main_enhanced(AudioThread* t) {
    image_global<uint64_t>(kAudioThreadSelf) = handle_of(host_thread_self());
    image_global<int32_t>(kAudioThreadStarted) = int32_t(std::time(nullptr));
    do
        game_function<D1_GAME_ABI void(CommandQueue*)>(0x00ebc4d0)(image_global<CommandQueue*>(kCommandQueue));
    while (*const_cast<volatile uint8_t*>(&t->stop) == 0);
    return nullptr;
}
D1_ENHANCED(00f03290, audio_thread_main_enhanced);

D1_GAME_ABI uint32_t audio_thread_start_enhanced(AudioThread* t) {
    t->stop = 0;
    uint64_t& handle = image_global<uint64_t>(kAudioThreadHandle);
    thread_create_enhanced(reinterpret_cast<ThreadMain*>(&audio_thread_main_enhanced), t,
                           &image_global<ThreadSettings>(kAudioThreadSettings), &handle, "AK::EventManager");
    return handle ? kSuccess : kFail;
}
D1_ENHANCED(00f032e0, audio_thread_start_enhanced);

D1_GAME_ABI void audio_thread_stop_enhanced(AudioThread* t) {
    t->stop = 1;
    uint64_t& handle = image_global<uint64_t>(kAudioThreadHandle);
    if (!handle) return;
    host_thread_join(reinterpret_cast<HostThread*>(handle), nullptr);
    handle = 0;
}
D1_ENHANCED(00f03350, audio_thread_stop_enhanced);

// ---- the command queue
D1_GAME_ABI void command_queue_create_enhanced(CommandQueue* q) {
    *mutex(q->lock) = host_mutex_create(kMutexRecursive, nullptr);
    *reinterpret_cast<uint64_t*>(q->ring_00 + 8) = 0;
    *reinterpret_cast<uint64_t*>(q->ring_00) = 0;
    q->ring_full = 0;
    q->read_block = q->read_offset = q->write_block = q->write_offset = 0;
    q->drain = 0;
    q->zero_34 = q->zero_50 = q->zero_54 = q->zero_58 = q->zero_80 = q->zero_84 = q->zero_88 = 0;
    q->frame = q->batches = q->batches_done = 0;
    q->thread.event = 0;
    q->thread.stop = 0;
    image_global<uint64_t>(kAudioThreadHandle) = 0;
    *mutex(q->drained_lock) = host_mutex_create(kMutexChecked, nullptr);
    *condition(q->drained_wake) = host_condition_create();
    q->zero_d0 = 0;
    q->zero_d8 = 0;
}
D1_ENHANCED(00ebb960, command_queue_create_enhanced);

D1_GAME_ABI void command_queue_destroy_enhanced(CommandQueue* q) {
    host_condition_destroy(condition(q->drained_wake));
    host_mutex_destroy(mutex(q->drained_lock));
    host_mutex_destroy(mutex(q->lock));
}
D1_ENHANCED(00ebba90, command_queue_destroy_enhanced);

D1_GAME_ABI uint32_t command_queue_end_batch_enhanced(CommandQueue* q) {
    Locked lock(q->lock);
    if (q->read_block == q->write_block && q->read_offset == q->write_offset && q->ring_full == 0) return 1;
    alignas(8) uint16_t command[4] = {8, 0, 0, 0};
    command_queue_put_enhanced(q, command, 8);
    ++q->batches;
    return 1;
}
D1_ENHANCED(00ebc300, command_queue_end_batch_enhanced);

D1_GAME_ABI uint32_t command_queue_put_enhanced(CommandQueue* q, uint16_t* command, uint32_t size) {
    constexpr uint32_t kNoMemory = 0x34, kTooLarge = 0x51;
    command[0] = uint16_t(size);
    const auto put = [&] {
        return game_function<D1_GAME_ABI uint32_t(void*, const void*, uint32_t)>(0x00ecaca0)(q->ring_00, command, size);
    };
    uint32_t r = put();
    while (r == kNoMemory) {
        if (game_function<D1_GAME_ABI uint32_t()>(0x00084e50)() < size) return kTooLarge;
        {
            // The audio thread's next round sees drain, empties the queue and sets drained (00ebc5d0).
            Locked drained(q->drained_lock);
            q->drained = 0;
            q->drain = 1;
            host_mutex_unlock(host_mutex_at(mutex(q->lock)));
            while (*const_cast<volatile uint8_t*>(&q->drained) == 0) wait(q->drained_wake, q->drained_lock);
        }
        host_mutex_lock(host_mutex_at(mutex(q->lock)));
        r = put();
    }
    return r;
}
D1_ENHANCED(00ebc3a0, command_queue_put_enhanced);

}  // namespace d1::wwise
