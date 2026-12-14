#pragma once
#include <cstdint>
namespace d1 {
// Native GPU queue API, shared with the transitional import adapter.
struct NativeSubmission;
struct NativeFlipCompletion {
    int64_t arg;
    uint64_t tsc;
    int32_t queue_count,pending_count;
};
NativeFlipCompletion native_flip_completion();
void native_flip_rate_hint(uint32_t rate);
// The engine's flip wait, natively: blocks until the GPU queue finished a submission or the presenter
// showed a frame since the last call (each consumed once, oldest first, as the console's event queue
// with its end-of-pipe and flip events does).
void native_wait_display_event();
// Blocks until the presenter shows another frame than the one whose flip status reported tsc.
void native_wait_next_flip(uint64_t tsc);
// Blocks until the presenter has shown every frame submitted for flipping.
void native_wait_flips_done();
NativeSubmission* native_device_capture_record(uint64_t record);
void native_queue_submit(NativeSubmission* batch,bool flip,int32_t buffer,int64_t arg);
} // namespace d1
