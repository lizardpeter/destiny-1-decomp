// The frame scheduler's state: the time-control configuration (*026bcd08) and the scheduler (*026bcd18) the
// main loop (00594460) paces frames with. Names made up (records/names.tsv); fields not yet understood are
// padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// A job handle: the upper half's low 16 bits are 0xffff when none.
struct JobHandle {
    uint32_t value;
    uint16_t id;
    uint16_t extra;
};
static_assert(sizeof(JobHandle) == 8);
inline bool job_valid(const JobHandle& h) { return h.id != 0xffff; }
inline uint64_t job_bits(const JobHandle& h) {
    uint64_t v;
    __builtin_memcpy(&v, &h, 8);
    return v;
}

struct TimeControl {
    int32_t mode;           // +0x00 0 none, 2 paced to the display's vertical blank, else a fixed period
    uint8_t unknown_04[4];
    int64_t period_us;      // +0x08 the tick (and on the console the frame) period: 33,366
    uint8_t unknown_10[8];
    int64_t vblank_early;   // +0x18 mode 2: the window around a vertical blank
    int64_t vblank_late;    // +0x20
    int64_t vblank_period;  // +0x28
    int64_t vblank_lead;    // +0x30 after the last frame's start
    int32_t tick_rate;      // +0x38 ticks per second (30)
};
static_assert(offsetof(TimeControl, period_us) == 0x08);
static_assert(offsetof(TimeControl, vblank_lead) == 0x30);
static_assert(offsetof(TimeControl, tick_rate) == 0x38);

struct FrameScheduler {
    int64_t time_us;          // +0x00 microseconds, advanced from the TSC (rebased each second)
    int64_t time_tsc;         // +0x08 the TSC at time_us
    int64_t frame_start_us;   // +0x10 when the last frame was started
    uint8_t unknown_18[0x10];
    float tsc_per_us;         // +0x28
    uint8_t unknown_2c[4];
    JobHandle job_30;         // +0x30 checked before a frame starts
    JobHandle job_38;         // +0x38
    JobHandle job_40;         // +0x40 the suspend job, made once
    JobHandle job_48;         // +0x48
    JobHandle job_50;         // +0x50
    uint8_t unknown_58[0x20];
    uint32_t flags;           // +0x78 this iteration's system flags (bits 0-4)
    uint8_t released;         // +0x7c set when the suspend was released
};
static_assert(offsetof(FrameScheduler, tsc_per_us) == 0x28);
static_assert(offsetof(FrameScheduler, job_30) == 0x30);
static_assert(offsetof(FrameScheduler, flags) == 0x78);
static_assert(offsetof(FrameScheduler, released) == 0x7c);

inline TimeControl* time_control() { return image_global<TimeControl*>(0x026bcd08); }
inline FrameScheduler* frame_scheduler() { return image_global<FrameScheduler*>(0x026bcd18); }

// How long before it is due the loop starts a frame, in microseconds; it also wakes that much early.
constexpr int64_t kStartsEarly = 13;

// 00594460: the main loop (returns when the game shuts down).
D1_GAME_ABI void main_loop();
// The main loop with the time the next frame is due given by next_frame (the faithful one: next_frame_time).
// starting, if there is one, is called right before a frame starts; true: it took a while, and the frame starts later.
// Shared with the enhanced override, which paces frames apart from the tick.
void main_loop_paced(int64_t (*next_frame)(int64_t now), int64_t (*starting)() = nullptr);
// When the next frame is due on the console: a tick period after the last frame started (or the next
// vertical-blank window in mode 2; at once when 007e9a10 is off or the frame-info datum says so). period >= 0
// replaces the tick period (the enhanced loop's frame pacing); -1 is the console's.
int64_t next_frame_time(int64_t now, int64_t period);
// How many passes the last frame started still needs: one that owes several ticks runs the game's stages once for each,
// and only the last pass moves the camera and draws (the frame-info datum's +0x40).
int32_t passes_left();

}  // namespace d1::engine
