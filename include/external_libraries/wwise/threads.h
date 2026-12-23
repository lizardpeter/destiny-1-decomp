// Wwise's threads and what wakes them: the audio thread and the command queue it empties, and the stream manager's
// I/O thread (one for each streaming device). Reconstructed from the 01.33 executable; the names are made up
// (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::wwise {

// How a thread is made (AkThreadProperties).
struct ThreadSettings {
    int32_t priority;  // the console's: 0x100 the highest, 700 the default; outside 0x100..0x2ff the default is kept
    uint8_t unknown_04[4];
    uint64_t affinity;
    uint64_t stack;
    int32_t policy;
    uint8_t unknown_1c[4];
};
static_assert(sizeof(ThreadSettings) == 0x20);

using ThreadMain = D1_GAME_ABI void*(void*);

// A stream with something for the I/O thread to do.
struct StreamTask {
    void** vtable;
    uint64_t waiting;  // +0x08 the thread that waits for the transfer; 0: none
};

// The stream manager's I/O thread: the base of a streaming device. It has work while fewer than max_transfers
// are under way and a stream needs data: a manual one, or an automatic one while there is memory for it.
struct IoThread {
    void** vtable;           // +0x10 do one transfer, +0x18 everything is ended -> bool, +0x20 the thread starts
    uint32_t max_transfers;  // +0x08
    uint8_t unknown_0c[4];
    uint64_t thread;          // +0x10
    uint64_t lock;            // +0x18 recursive; also the device's I/O memory (other functions lock it)
    uint64_t wake;            // +0x20 condition variable
    int32_t manual_waiting;   // +0x28 manual streams that need a transfer
    int32_t automatic;        // +0x2c automatic streams that need data
    uint8_t no_memory;        // +0x30 (set by 00f281a0)
    uint8_t unknown_31[3];
    uint32_t transfers;       // +0x34 under way
    uint64_t done_lock;       // +0x38
    uint64_t done;            // +0x40 condition variable: a transfer somebody waits for has ended
    uint8_t run;              // +0x48
};
static_assert(offsetof(IoThread, wake) == 0x20 && offsetof(IoThread, transfers) == 0x34 && offsetof(IoThread, run) == 0x48);

// The audio thread (in the command queue at +0xa8).
struct AudioThread {
    uint64_t event;  // set for every batch of commands; nothing waits on it (the thread follows the output)
    uint8_t stop;
    uint8_t unknown_09[7];
};

// The command queue: what the game asks of the sound engine, carried out by the audio thread.
struct CommandQueue {
    uint64_t lock;              // recursive
    uint8_t ring_00[0x14];      // +0x08 the ring's blocks
    uint32_t read_block;        // +0x1c
    uint32_t read_offset;       // +0x20
    uint32_t write_block;       // +0x24
    uint32_t write_offset;      // +0x28
    uint8_t ring_full;          // +0x2c
    uint8_t unknown_2d[3];
    uint8_t drain;              // +0x30 a writer waits for room: carry out everything
    uint8_t unknown_31[3];
    uint32_t zero_34;
    uint8_t unknown_38[0x18];
    uint32_t zero_50, zero_54, zero_58;
    uint8_t unknown_5c[0x24];
    uint32_t zero_80, zero_84, zero_88;
    uint8_t unknown_8c[0xc];
    uint32_t frame;             // +0x98 audio frames made
    uint32_t batches;           // +0x9c batches the game has ended
    uint32_t batches_done;      // +0xa0
    uint8_t unknown_a4[4];
    AudioThread thread;         // +0xa8
    uint64_t drained_lock;      // +0xb8
    uint64_t drained_wake;      // +0xc0 condition variable
    uint8_t drained;            // +0xc8
    uint8_t unknown_c9[7];
    uint64_t zero_d0;
    uint32_t zero_d8;
    uint8_t unknown_dc[4];
};
static_assert(offsetof(CommandQueue, read_block) == 0x1c && offsetof(CommandQueue, drain) == 0x30 &&
              offsetof(CommandQueue, zero_50) == 0x50 && offsetof(CommandQueue, zero_80) == 0x80 &&
              offsetof(CommandQueue, frame) == 0x98 && offsetof(CommandQueue, thread) == 0xa8 &&
              offsetof(CommandQueue, drained) == 0xc8 && offsetof(CommandQueue, zero_d8) == 0xd8);

constexpr uint64_t kAudioThreadHandle = 0x0294d610, kAudioThreadSelf = 0x0294d618, kAudioThreadStarted = 0x0294cfd0,
                   kAudioThreadSettings = 0x018fb918, kCommandQueue = 0x0294cf78;

D1_GAME_ABI void thread_create(ThreadMain* entry, void* arg, const ThreadSettings* settings, uint64_t* handle, const char* name);

D1_GAME_ABI void task_waits(StreamTask* t);
D1_GAME_ABI uint32_t io_thread_start(IoThread* d, const ThreadSettings* settings);
D1_GAME_ABI void* io_thread_main(IoThread* d);
D1_GAME_ABI void io_thread_stop(IoThread* d);
D1_GAME_ABI void io_manual_add(IoThread* d);
D1_GAME_ABI void io_manual_remove(IoThread* d);
D1_GAME_ABI void io_automatic_add(IoThread* d);
D1_GAME_ABI void io_automatic_remove(IoThread* d);
D1_GAME_ABI void io_memory_freed(IoThread* d);
D1_GAME_ABI void io_transfer_ended(IoThread* d);
D1_GAME_ABI void io_wait_for_task(IoThread* d, StreamTask* t);
D1_GAME_ABI void io_task_done(IoThread* d, StreamTask* t);

D1_GAME_ABI void* audio_thread_main(AudioThread* t);
D1_GAME_ABI uint32_t audio_thread_start(AudioThread* t);
D1_GAME_ABI void audio_thread_stop(AudioThread* t);
D1_GAME_ABI void command_queue_create(CommandQueue* q);
D1_GAME_ABI void command_queue_destroy(CommandQueue* q);
D1_GAME_ABI uint32_t command_queue_end_batch(CommandQueue* q);
D1_GAME_ABI uint32_t command_queue_put(CommandQueue* q, uint16_t* command, uint32_t size);

}  // namespace d1::wwise
