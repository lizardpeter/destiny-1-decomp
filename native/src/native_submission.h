#pragma once
#include <cstdint>
namespace d1 {
#ifdef D1_DX12
namespace engine::gfx { struct GfxGlobals; }
void native_dx12_frame_begin();
bool native_dx12_finish_frame(engine::gfx::GfxGlobals&);
void native_dx12_present(int64_t arg, uint32_t* completion, uint32_t label);
#endif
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
// How many submissions the GPU has finished (their labels are written before), and the wait until it finished
// another one than `seen` of them, or most_us passed.
uint64_t native_gpu_finished();
void native_wait_gpu_finished(uint64_t seen, uint32_t most_us);
// Blocks until the presenter shows another frame than the one whose flip status reported tsc.
void native_wait_next_flip(uint64_t tsc);
// Blocks until the presenter has shown every frame submitted for flipping.
void native_wait_flips_done();
// The presenter as the engine's display (gfx_device_init): its port handle, and the display buffers the
// engine renders its frames into (their memory, size and pitch in pixels).
int32_t native_display_open();
// The display size the engine sets its device up for: the render resolution setting (1920x1080 by default).
void native_display_size(uint32_t& width, uint32_t& height);
void native_display_register_buffers(const uint64_t* addresses, int count, uint32_t width, uint32_t height, uint32_t pitch);
// The exponent the shown frame's colours are raised to (1: as they are).
void native_display_gamma(float gamma);
NativeSubmission* native_device_capture_record(uint64_t record);
void native_queue_submit(NativeSubmission* batch,bool flip,int32_t buffer,int64_t arg);
} // namespace d1
