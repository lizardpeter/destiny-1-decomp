// The low latency modes: how the game is held back at the start of a frame, before it reads its input, so that the frame
// doesn't wait in line behind others for the GPU.
// - Reflex: NVIDIA's, VK_NV_low_latency2. The driver decides the wait from the marks each frame sets on its way.
// - AntiLag: AMD's Radeon Anti-Lag 2, VK_AMD_anti_lag. The driver waits inside the call before the input.
// - BuiltIn: any GPU (native/src/frame_pace.h); nothing happens here.
// Frames have numbers that go up, one for each start(). Any thread, but for start().
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "../vk/vk.h"

namespace d1::nb {

enum class LowLatency : uint8_t { Off, BuiltIn, Reflex, ReflexBoost, AntiLag };  // Boost: and the GPU's clocks kept up
enum class LowLatencyWish : uint8_t { Auto, Off, BuiltIn, Reflex, ReflexBoost, AntiLag };
LowLatencyWish low_latency_wish(const std::string& setting);  // the setting's text (low_latency in d1-native.cfg)

class LowLatencyModes {
public:
    void wish(LowLatencyWish w) { wish_ = w; }
    // What the wish comes to on this GPU: Auto, or one it hasn't, is Reflex or Anti-Lag 2 where there is one, else built in.
    LowLatency mode() const;
    static const char* name(LowLatency mode);
    bool has_reflex() const { return reflex_; }
    bool has_anti_lag() const { return anti_lag_; }

    void open(const vk::Context& ctx);
    // A new swapchain, or none (before the old one is destroyed). In between nobody names it.
    void swapchain(VkSwapchainKHR chain);

    // Holds the start of `frame` back (a tenth of a second at most), then marks it as begun. True: a driver decided how long.
    bool start(uint64_t frame);
    void built(uint64_t frame);  // its first work for the GPU is ready
    // The GPU queue's thread. The frame its submissions and presents are for from now on (0: none of the game's).
    void draws(uint64_t frame);
    // What a submission of this thread hangs into its pNext to name its frame: `out`, or null.
    const void* submission(VkLatencySubmissionPresentIdNV& out);
    // Around the frame's present call. The first gives what goes into its pNext, or null.
    struct Present {
        VkPresentIdKHR info;
        uint64_t id;
    };
    const void* before_present(Present& out);
    void after_present();

private:
    void mark(uint64_t frame, VkLatencyMarkerNV what);
    void sleep_mode(LowLatency mode);                                  // (m_ held)
    void anti_lag(VkAntiLagModeAMD mode, VkAntiLagStageAMD stage, uint64_t frame);

    VkDevice device_ = VK_NULL_HANDLE;
    std::atomic<bool> reflex_{false}, anti_lag_{false};
    std::atomic<LowLatencyWish> wish_{LowLatencyWish::Auto};
    std::atomic<LowLatency> mode_{LowLatency::Off};  // the last start()'s
    std::mutex m_;                                   // the swapchain, and the calls that name it
    VkSwapchainKHR chain_ = VK_NULL_HANDLE;
    VkSemaphore slept_ = VK_NULL_HANDLE;  // timeline: Reflex signals it when the frame may begin
    uint64_t sleeps_ = 0, presented_ = 0;
    int unanswered_ = 0;
    bool told_ = false;
};
LowLatencyModes& low_latency();

}  // namespace d1::nb
