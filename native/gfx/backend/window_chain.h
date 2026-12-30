// The window's swapchain: its surface, format, present mode and images, and the display it has to itself in exclusive
// fullscreen, and its images' way through the renderer's frames. The driver's calls are the presenting thread's alone.
#pragma once
#include <chrono>
#include <cstdint>
#include <vector>

#include "../vk/vk.h"
#include "window_frames.h"
#include "window_wish.h"

namespace d1::nb {

const char* present_mode_name(VkPresentModeKHR mode);

struct WindowChain {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR chain = VK_NULL_HANDLE;
    VkSurfaceFormatKHR format{};
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    std::vector<VkSemaphore> ready;     // per image: signalled when it can be shown
    std::vector<VkSemaphore> acquired;  // per ticket: signalled when the display is done with the image
    WindowFrames frames;
    uint64_t drawn_frames = 0, put_frames = 0;  // (statistics: rendered in the window's image, or put there at the end)
    bool exclusive = false;  // this chain has the display to itself
    bool hdr10 = false;      // its images are HDR10: the frame is encoded for them (display_output.h)
    // The engine's passes can render into its images (every use a render target has, and images enough to hand them out
    // ahead). Not with vsync: there a frame's image is asked for as late as it can be, so that no frame waits in line.
    bool drawable = false;

    // The surface (ctx: made with its window system's extensions). False: this GPU can't show in it.
    bool open(const vk::Context& ctx, vk::WindowSystem system, void* display, uint64_t window);
    // Whether the wish, a size or a lost display calls for another chain.
    bool stale(uint32_t w, uint32_t h) const;
    // A chain for a window of w x h; the old one is left to the caller (made: the new one, null while the window has no
    // size or on failure, which is logged).
    VkSwapchainKHR make(const vk::Context& ctx, uint32_t w, uint32_t h);
    void adopt(const vk::Context& ctx, VkSwapchainKHR made, uint32_t frames_in_flight);  // (after the old one is gone)
    void retire(const vk::Context& ctx);                      // the chain (the GPU idle)
    void close(const vk::Context& ctx);                       // the chain and the surface
    // An image, waited for as long as `patience` (ns), and its ticket (f.ticket, from frames.ticket()).
    bool acquire(const vk::Context& ctx, uint64_t patience, WindowFrames::Frame& f);
    // Shows an image that is ready, with what the driver's latency modes want to know.
    bool show(VkQueue queue, uint32_t image);
    // The wait for an acquired image, and the signal that it can be shown.
    VkSemaphoreSubmitInfo wait_for(uint32_t ticket) const { return whole(acquired[ticket]); }
    VkSemaphoreSubmitInfo signal_of(uint32_t image) const { return whole(ready[image]); }
    // The result of an acquire or a present: true if the frame is on its way, else what to do is noted (a new chain, a new
    // surface).
    bool shown(VkResult r, const char* call);
    // The surface is lost, or no good for another chain (B0400): one whose display was taken for exclusive fullscreen, once
    // that is over, or one whose new chains are out of date as soon as they are shown.
    bool wants_surface() const;
    bool surface_lost = false;

private:
    // The format for the window: HDR10 if asked for and offered, else what takes the engine's own display format.
    VkSurfaceFormatKHR choose(const vk::Context& ctx, bool want_hdr10) const;
    static VkSemaphoreSubmitInfo whole(VkSemaphore s) {
        VkSemaphoreSubmitInfo i{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        return i.semaphore = s, i.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, i;
    }
    uint32_t want_w_ = 0, want_h_ = 0;
    PresentMode want_mode_ = PresentMode::Immediate;
    uint64_t want_monitor_ = 0, refused_monitor_ = 0;
    bool want_hdr_ = false, want_hdr10_ = false;
    bool outdated_ = false, made_exclusive_ = false, told_ = false;
    bool had_display_ = false;           // the surface's display was a chain's alone
    uint32_t shown_ = 0, short_lived_ = 0;  // presents of this chain; chains in a row that were out of date at once
    std::chrono::steady_clock::time_point again_ = std::chrono::steady_clock::time_point::max();  // the display wasn't given: asked for again then
};

}  // namespace d1::nb
