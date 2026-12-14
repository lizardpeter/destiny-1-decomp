// The GPU exception watchdog: a thread that waits on a kernel event queue for the console driver's GPU
// exception events (page faults, illegal instructions, submitDone timeouts) and reports them. Names made
// up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// The watchdog's state (globals 026ec308..026ec378).
constexpr uint64_t kGpuWatchdogThread = 0x026ec308;  // the engine's thread object
constexpr uint64_t kGpuWatchdogState = 0x026ec360;   // 0 constructed, 1 running, 2 stopping
constexpr uint64_t kGpuWatchdogQueue = 0x026ec368;   // its kernel event queue
constexpr uint64_t kGpuWatchdogArmed = 0x026ec370;   // 1: the queue has the GPU exception event
constexpr uint64_t kGpuWatchdogBody = 0x008062a0;    // the thread's loop

// gpu_watchdog_start (008061a0): creates the thread (affinity from 000f8530) and names it, marks the
// watchdog running, creates its event queue and adds the GPU exception event, then starts the thread
// (priority block {0x500020000, 5, 0}). False when the queue or the event could not be made and the
// watchdog was never armed. From 007e9e00.
D1_GAME_ABI bool gpu_watchdog_start();

}  // namespace d1::engine::gfx
