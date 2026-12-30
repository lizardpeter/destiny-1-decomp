// The window's swapchain (window_chain.h).
#include "window_chain.h"

#include <algorithm>
#include <utility>

#include "low_latency.h"

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {
using namespace vk;

WindowWish& window_wish() {
    static WindowWish& w = *new WindowWish;
    return w;
}
namespace {
constexpr uint32_t kSettled = 8;  // acquires and presents that went well: the chain fits its window
}

const char* present_mode_name(VkPresentModeKHR mode) {
    return mode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "Immediate" : mode == VK_PRESENT_MODE_MAILBOX_KHR ? "Mailbox" : "Fifo";
}

bool WindowChain::open(const Context& ctx, WindowSystem system, void* display, uint64_t window) {
    if (!create_surface(ctx, system, display, window, &surface)) {
        log("native renderer: could not create a window surface; not presenting");
        return false;
    }
    VkBool32 ok = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(ctx.gpu, ctx.queue_family, surface, &ok);
    if (!ok || !vkCreateSwapchainKHR) {
        log("native renderer: %s cannot present to this window", ctx.name);
        return false;
    }
    return true;
}

VkSurfaceFormatKHR WindowChain::choose(const Context& ctx, bool want_hdr10) const {
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(ctx.gpu, surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(ctx.gpu, surface, &n, formats.data());
    if (want_hdr10)
        for (const auto& f : formats)
            if (f.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT &&
                (f.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || f.format == VK_FORMAT_A2R10G10B10_UNORM_PACK32))
                return f;
    // 8-bit UNORM (the video-out bytes are already sRGB-encoded; no conversion), the engine's display format first: its
    // passes then draw into the window with the pipelines they have
    for (const VkFormat want : {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM})
        for (const auto& f : formats)
            if (f.format == want && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) return f;
    return formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : formats[0];
}

bool WindowChain::stale(uint32_t w, uint32_t h) const {
    const WindowWish& wish = window_wish();
    return (wish.hdr_white.load() > 0) != want_hdr_ || wish.hdr10.load() != want_hdr10_ || !chain || outdated_ || std::chrono::steady_clock::now() >= again_ || w != want_w_ || h != want_h_ || wish.mode.load() != want_mode_ || wish.monitor.load() != want_monitor_;
}

bool WindowChain::wants_surface() const {
    return surface_lost || (had_display_ && !window_wish().monitor.load()) || short_lived_ >= 2;
}

VkSwapchainKHR WindowChain::make(const Context& ctx, uint32_t w, uint32_t h) {
    const PresentMode wish = window_wish().mode.load();
    const uint64_t monitor = window_wish().monitor.load();
    want_hdr_ = window_wish().hdr_white.load() > 0, want_hdr10_ = window_wish().hdr10.load();
    format = choose(ctx, want_hdr_ && want_hdr10_);
    hdr10 = format.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT;
    // present mode: the wished one if offered, else the one with the next least latency, else FIFO (always available)
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(ctx.gpu, surface, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(ctx.gpu, surface, &n, modes.data());
    const auto offered = [&](VkPresentModeKHR m) { return std::find(modes.begin(), modes.end(), m) != modes.end(); };
    mode = wish == PresentMode::Immediate && offered(VK_PRESENT_MODE_IMMEDIATE_KHR) ? VK_PRESENT_MODE_IMMEDIATE_KHR
         : wish != PresentMode::Fifo && offered(VK_PRESENT_MODE_MAILBOX_KHR)        ? VK_PRESENT_MODE_MAILBOX_KHR
                                                                                    : VK_PRESENT_MODE_FIFO_KHR;
    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(ctx.gpu, surface, &caps);
    VkExtent2D size{w, h};
    if (caps.currentExtent.width != UINT32_MAX) size = caps.currentExtent;
    size.width = std::clamp(size.width, caps.minImageExtent.width, std::max(caps.minImageExtent.width, caps.maxImageExtent.width));
    size.height = std::clamp(size.height, caps.minImageExtent.height, std::max(caps.minImageExtent.height, caps.maxImageExtent.height));
    if (!size.width || !size.height) return VK_NULL_HANDLE;  // minimised
    constexpr VkImageUsageFlags kCopied = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    constexpr VkImageUsageFlags kDrawn = kCopied | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
    uint32_t count = std::max(caps.minImageCount, mode == VK_PRESENT_MODE_MAILBOX_KHR ? 3u : 2u);
    drawable = !hdr10 && mode != VK_PRESENT_MODE_FIFO_KHR && (caps.supportedUsageFlags & kDrawn) == kDrawn && (!caps.maxImageCount || caps.maxImageCount >= count + 2);
    if (drawable) count += 2;
    else if (mode == VK_PRESENT_MODE_IMMEDIATE_KHR) ++count;  // (one for the frame, one shown, one on its way there)
    if (caps.maxImageCount) count = std::min(count, caps.maxImageCount);
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = surface;
    ci.minImageCount = count;
    ci.imageFormat = format.format;
    ci.imageColorSpace = format.colorSpace;
    ci.imageExtent = size;
    ci.imageArrayLayers = 1;
    ci.imageUsage = drawable ? kDrawn : kCopied;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            : VkCompositeAlphaFlagBitsKHR(caps.supportedCompositeAlpha & -caps.supportedCompositeAlpha);
    ci.presentMode = mode;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = chain;
    // Exclusive fullscreen: the display is this swapchain's alone (adopt takes it). A driver that refuses gets the same
    // window, in the display mode it asked for, without that.
    made_exclusive_ = false;
    // A display in HDR is only given to a chain that is in HDR too, by us or by the driver itself for a window that covers
    // it: with an ordinary one it leaves HDR, and the picture is dark and grey (B0402).
    const bool desktops = want_hdr_ && !hdr10;
    if (desktops && want_hdr10_) log("native renderer: the display is in HDR, but %s offers no HDR10 for it: shown through the desktop", ctx.name);
    if (monitor && monitor != refused_monitor_ && !desktops) {
        if (!exclusive_supported(ctx, surface, monitor)) {
            log("native renderer: exclusive fullscreen: %s has none for this display; a window over all of it instead", ctx.name);
            refused_monitor_ = monitor;
        } else made_exclusive_ = true;
    }
    ExclusiveRequest request(desktops ? 0 : monitor);
    // (Reflex can be switched on in a chain made for it alone)
    const VkSwapchainLatencyCreateInfoNV latency{VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV, nullptr, VK_TRUE};
    const void* const others = ctx.reflex ? &latency : nullptr;
    ci.pNext = made_exclusive_ || (desktops && ctx.exclusive_fullscreen) ? request.chain(others) : others;
    VkSwapchainKHR made = VK_NULL_HANDLE;
    VkResult r = vkCreateSwapchainKHR(ctx.device, &ci, nullptr, &made);
    if (r != VK_SUCCESS && made_exclusive_) {
        log("native renderer: exclusive fullscreen: no swapchain for it (%d); a window over all of the display instead", int(r));
        refused_monitor_ = monitor, made_exclusive_ = false, ci.pNext = others;
        ci.oldSwapchain = VK_NULL_HANDLE;  // (retired by the call that failed)
        retire(ctx);
        r = vkCreateSwapchainKHR(ctx.device, &ci, nullptr, &made);
    }
    if (r != VK_SUCCESS) {
        log("native renderer: vkCreateSwapchainKHR failed (%d)", int(r));
        return VK_NULL_HANDLE;
    }
    extent = size, want_w_ = w, want_h_ = h, want_mode_ = wish, want_monitor_ = monitor, outdated_ = false;
    return made;
}

void WindowChain::adopt(const Context& ctx, VkSwapchainKHR made, uint32_t frames_in_flight) {
    chain = made;
    uint32_t n = 0;
    vkGetSwapchainImagesKHR(ctx.device, chain, &n, nullptr);
    images.resize(n);
    vkGetSwapchainImagesKHR(ctx.device, chain, &n, images.data());
    ready.resize(n), acquired.resize(frames_in_flight + 2 + WindowFrames::kAhead);
    const VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (auto* const all : {&ready, &acquired})
        for (VkSemaphore& s : *all) vkCreateSemaphore(ctx.device, &si, nullptr, &s);
    frames.reset(uint32_t(acquired.size()));
    exclusive = false, again_ = std::chrono::steady_clock::time_point::max(), shown_ = 0;
    if (made_exclusive_) {
        const VkResult r = vkAcquireFullScreenExclusiveModeEXT(ctx.device, chain);
        exclusive = r == VK_SUCCESS, had_display_ |= exclusive;
        if (!exclusive) again_ = std::chrono::steady_clock::now() + std::chrono::seconds(1);  // (the window hasn't the focus yet)
        if (exclusive || told_) told_ = !exclusive;
        else told_ = true, log("native renderer: exclusive fullscreen: the display is not given yet (%d); asked for every second", int(r));
    }
    low_latency().swapchain(chain);
    log("native renderer: presenting %s%s%s, format %d, %ux%u, %u images%s", present_mode_name(mode), exclusive ? ", exclusive fullscreen" : "",
        hdr10 ? ", HDR10" : "", int(format.format), extent.width, extent.height, n, drawable ? ", drawn into by the game's own passes at this size" : "");
}

void WindowChain::retire(const Context& ctx) {
    low_latency().swapchain(VK_NULL_HANDLE);
    if (exclusive) vkReleaseFullScreenExclusiveModeEXT(ctx.device, chain);
    exclusive = false;
    if (chain) vkDestroySwapchainKHR(ctx.device, chain, nullptr);
    for (auto* const all : {&ready, &acquired}) {
        for (VkSemaphore s : *all) vkDestroySemaphore(ctx.device, s, nullptr);
        all->clear();
    }
    chain = VK_NULL_HANDLE;
    images.clear(), frames.reset(0);
}
void WindowChain::close(const Context& ctx) {
    retire(ctx);
    if (surface) vkDestroySurfaceKHR(ctx.instance, surface, nullptr);
    surface = VK_NULL_HANDLE, surface_lost = had_display_ = false, short_lived_ = 0;
}

bool WindowChain::acquire(const Context& ctx, uint64_t patience, WindowFrames::Frame& f) {
    return shown(vkAcquireNextImageKHR(ctx.device, chain, patience, acquired[f.ticket], VK_NULL_HANDLE, &f.image), "vkAcquireNextImageKHR");
}

bool WindowChain::show(VkQueue queue, uint32_t image) {
    LowLatencyModes::Present named;
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, low_latency().before_present(named)};
    pi.waitSemaphoreCount = pi.swapchainCount = 1;
    pi.pWaitSemaphores = &ready[image], pi.pSwapchains = &chain, pi.pImageIndices = &image;
    const VkResult r = vkQueuePresentKHR(queue, &pi);
    low_latency().after_present();
    return shown(r, "vkQueuePresentKHR");
}

bool WindowChain::shown(VkResult r, const char* call) {
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
        if (++shown_ > kSettled) short_lived_ = 0;
        return true;
    }
    if (r == VK_NOT_READY || r == VK_TIMEOUT) return false;
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) {
        // (another program took the display, or the window lost the focus: taken again with the next chain)
        if (r == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) exclusive = false;
        if (!std::exchange(outdated_, true)) {
            short_lived_ += shown_ <= kSettled;
            if (static int told = 0; told++ < 20) log("native renderer: the window's swapchain is out of date after %u calls (%s: %d)", shown_, call, int(r));
        }
        return false;
    }
    static int logged = 0;
    if (logged++ < 5) log("native renderer: %s failed (%d)", call, int(r));
    surface_lost |= r == VK_ERROR_SURFACE_LOST_KHR;
    return false;
}

}  // namespace d1::nb
