#pragma once
// The engine's job system (names made up, records/names.tsv). Up to 511 jobs at a time, each with a slot; a job that waits for
// no other is ready and lies in one of 14 queues; workers take jobs from the queues in an order of their own. On the console
// four "job" workers (the first takes only queues 9 and 8, the other three 7 to 0) and four "async_job" (11, 10 or 13, 12).
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// A lock-free queue of 16-bit values (Michael and Scott's), its nodes from a free list. A link is a node's index and, above
// it, a count that every change raises.
struct EngineQueueNode {
    uint32_t link;
    uint16_t value;
    uint16_t unknown_6;
};
struct EngineQueueEnds {
    uint8_t unknown_0[0x20];
    uint32_t head, tail;  // the head is a node already taken
};
struct EngineQueue {
    uint32_t free_head;
    int32_t free_count;
    int32_t capacity;
    int32_t node_size;
    uint8_t* nodes;
    EngineQueueEnds* ends;
    uint8_t unknown_20[0x10];
};
static_assert(sizeof(EngineQueue) == 0x30 && offsetof(EngineQueue, nodes) == 0x10 && offsetof(EngineQueueEnds, head) == 0x20);

constexpr uint16_t kNoJob = 0xffff;
enum JobState : uint8_t { kJobFree = 0, kJobMade = 1, kJobKicked = 2, kJobReady = 4, kJobRunning = 5, kJobRan = 6, kJobAgain = 7 };
// A job by its slot and the slot's count when it was made: it is done when the slot has another count.
struct JobHandle {
    uint32_t generation;
    uint16_t job;
    uint16_t zero;
};
static_assert(sizeof(JobHandle) == 8);

struct JobSlot {
    uint32_t lock;
    uint8_t unknown_4[0x3c];
    int64_t began, ended;    // +0x40 clock ticks
    int32_t waiting_count;   // +0x50 jobs that wait for this one
    uint32_t waiting;        // +0x54 their list
    int32_t blockers;        // +0x58 what this one still waits for; 0x10000 once it is ready
    uint8_t flags;           // +0x5c
    uint8_t unknown_5d[3];
    uint64_t function;       // +0x60
    uint8_t unknown_68[0x18];
};
static_assert(sizeof(JobSlot) == 0x80 && offsetof(JobSlot, function) == 0x60);
struct JobRecord {
    uint32_t generation;
    uint16_t job, next;
    uint8_t state;     // +0x08 JobState
    uint8_t flags;     // +0x09 8: the odd queue beside its own; 0x20: nothing to run
    uint8_t queue;     // +0x0a
    uint8_t unknown_b[5];
};
static_assert(sizeof(JobRecord) == 0x10);
struct SlowJob {
    JobSlot* slot;
    uint64_t function;
    int64_t began, ended;
};
struct JobWorker {
    EngineQueue* queues;
    uint8_t order[8];  // +0x08 the queues it takes from, first to last; 0xff: none
    uint8_t general;   // +0x10
    uint8_t unknown_11[3];
    int32_t state;     // +0x14 1 runs, 2 asked to stop, 3 stopped
    int32_t index;     // +0x18
    uint16_t job;      // +0x1c what it runs
    uint8_t unknown_1e[2];
    int64_t unknown_20;
    int64_t thread;
};
static_assert(sizeof(JobWorker) == 0x30 && offsetof(JobWorker, thread) == 0x28);

constexpr int kJobSlots = 0x200, kJobQueues = 14, kMostWorkers = 16;
struct JobWakes {
    int32_t signalled[8];
    uint32_t semaphores[8];
};
struct JobManager {
    JobSlot slots[kJobSlots];
    JobRecord records[kJobSlots];           // +0x10000
    uint8_t unknown_12000[0x2080];
    JobWakes wakes;                         // +0x14080 a worker each
    EngineQueue free_slots;                 // +0x140c0
    uint8_t unknown_140f0[0x10];
    EngineQueue waiting_nodes;              // +0x14100 (its free list only)
    uint8_t unknown_14130[0x5650];
    SlowJob slow[16];                       // +0x19780
    uint32_t slow_count;                    // +0x19980
    uint8_t unknown_19984[0xc];
    EngineQueue ready[kJobQueues];          // +0x19990
    EngineQueue released;                   // +0x19c30 blockers gone, to count down (nothing puts any in)
    uint8_t unknown_19c60[0x20];
    JobWorker workers[kMostWorkers];        // +0x19c80
};
static_assert(offsetof(JobManager, records) == 0x10000 && offsetof(JobManager, wakes) == 0x14080 &&
              offsetof(JobManager, free_slots) == 0x140c0 && offsetof(JobManager, waiting_nodes) == 0x14100 &&
              offsetof(JobManager, slow) == 0x19780 && offsetof(JobManager, slow_count) == 0x19980 &&
              offsetof(JobManager, ready) == 0x19990 && offsetof(JobManager, released) == 0x19c30 &&
              offsetof(JobManager, workers) == 0x19c80);

constexpr uint64_t kJobManager = 0x025d1270;   // JobManager*
constexpr uint64_t kIdleCallback = 0x025d12a0; // called by whoever waits for a job
constexpr uint64_t kBeforeJob = 0x01a231f8;
inline JobManager* job_manager() { return image_global<JobManager*>(kJobManager); }

struct JobThreadSpec {
    int32_t half_stack, priority, core;
    uint32_t flags;
};
static_assert(sizeof(JobThreadSpec) == 0x10);

D1_GAME_ABI bool job_queue_pop(EngineQueue* queues, const uint8_t* order, uint16_t* job);       // 000fa750
D1_GAME_ABI bool job_steal();                                                                   // 000faac0
D1_GAME_ABI uint64_t job_worker_run(JobWorker* w, int32_t index);                               // 000fad30
D1_GAME_ABI void job_wait(JobHandle h);                                                         // 000fb750
D1_GAME_ABI bool job_run_pending();                                                             // 000fb860
D1_GAME_ABI void job_wait_asleep(JobHandle h);                                                  // 000fb8b0
D1_GAME_ABI void job_threads_start(int32_t general, int32_t async);                             // 000fcee0
D1_GAME_ABI uint16_t job_slot_take(JobManager* m);                                              // 000fe110
D1_GAME_ABI void job_workers_wake(JobManager* m);                                               // 000fe700
D1_GAME_ABI int32_t job_worker_sleep(JobManager* m, uint32_t index);                            // 000fe910
D1_GAME_ABI void job_workers_signal(JobManager* m);                                             // 000fe950
D1_GAME_ABI void job_ready(JobManager* m, uint64_t job);                                        // 000fe9f0
D1_GAME_ABI void job_finished(JobManager* m, uint32_t job);                                     // 000fec00
D1_GAME_ABI void job_released_drain(JobManager* m);                                             // 000fefd0
D1_GAME_ABI void job_wait_for(JobManager* m, uint16_t job, uint16_t other, uint32_t generation);  // 000ff490
D1_GAME_ABI void job_wakes_signal(JobWakes* w, bool always);                                    // 0100c790

}  // namespace d1::engine
