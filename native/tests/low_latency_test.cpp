// The low latency modes (low_latency.h) against a driver played here: which calls each mode makes, in what order, with which
// frame's number; a new swapchain; a driver that never answers.
#include "backend/low_latency.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace d1;
using namespace d1::nb;

static std::string g_calls;
static bool g_answers = true;
static uint64_t g_signalled = 0;
static int g_failed = 0;
#define CHECK(x) \
    if (!(x)) std::printf("FAILED line %d: %s\n", __LINE__, #x), ++g_failed
#define CALLS(want) \
    if (g_calls != want) std::printf("FAILED line %d: %s\n", __LINE__, g_calls.c_str()), ++g_failed; \
    g_calls.clear()

static void called(const std::string& s) { g_calls += s + " "; }
static std::string chain_name(VkSwapchainKHR c) { return std::to_string(uint64_t(c)); }

namespace d1 {
void log(const char*, ...) {}
namespace vk {
PFN_vkCreateSemaphore vkCreateSemaphore = [](VkDevice, const VkSemaphoreCreateInfo*, const VkAllocationCallbacks*, VkSemaphore* s) {
    *s = VkSemaphore(7);
    return VK_SUCCESS;
};
PFN_vkWaitSemaphores vkWaitSemaphores = [](VkDevice, const VkSemaphoreWaitInfo* w, uint64_t) {
    CHECK(w->pSemaphores[0] == VkSemaphore(7));
    return w->pValues[0] <= g_signalled ? VK_SUCCESS : VK_TIMEOUT;
};
PFN_vkSetLatencySleepModeNV vkSetLatencySleepModeNV = [](VkDevice, VkSwapchainKHR c, const VkLatencySleepModeInfoNV* i) {
    called("mode" + chain_name(c) + (i->lowLatencyMode ? i->lowLatencyBoost ? ":boost" : ":on" : ":off"));
    return VK_SUCCESS;
};
PFN_vkLatencySleepNV vkLatencySleepNV = [](VkDevice, VkSwapchainKHR c, const VkLatencySleepInfoNV* i) {
    called("sleep" + chain_name(c));
    CHECK(i->value == g_signalled + 1 || !g_answers);
    if (g_answers) g_signalled = i->value;
    return VK_SUCCESS;
};
PFN_vkSetLatencyMarkerNV vkSetLatencyMarkerNV = [](VkDevice, VkSwapchainKHR, const VkSetLatencyMarkerInfoNV* i) {
    static const char* const names[] = {"sim", "sim-end", "submit", "submit-end", "present", "present-end", "input"};
    called(std::string(names[i->marker]) + "#" + std::to_string(i->presentID));
};
PFN_vkAntiLagUpdateAMD vkAntiLagUpdateAMD = [](VkDevice, const VkAntiLagDataAMD* d) {
    if (d->mode == VK_ANTI_LAG_MODE_OFF_AMD) return called("lag-off");
    called(std::string(d->pPresentationInfo->stage == VK_ANTI_LAG_STAGE_INPUT_AMD ? "lag-input#" : "lag-present#") + std::to_string(d->pPresentationInfo->frameIndex));
};
}  // namespace vk
}  // namespace d1

// A frame from its start to its present, in `submissions` submissions.
static void frame(LowLatencyModes& l, uint64_t n, int submissions) {
    l.start(n);
    l.built(n);
    for (int i = 0; i < submissions; ++i) {
        l.draws(n);
        VkLatencySubmissionPresentIdNV id;
        if (const void* p = l.submission(id)) CHECK(p == &id && id.presentID == n && !id.pNext);
    }
    LowLatencyModes::Present present;
    if (const void* p = l.before_present(present)) CHECK(p == &present.info && *present.info.pPresentIds == n && present.info.swapchainCount == 1);
    called("PRESENT");
    l.after_present();
}

int main() {
    CHECK(low_latency_wish("auto") == LowLatencyWish::Auto && low_latency_wish("nonsense") == LowLatencyWish::Auto);
    CHECK(low_latency_wish("anti-lag") == LowLatencyWish::AntiLag && low_latency_wish("reflex-boost") == LowLatencyWish::ReflexBoost);
    vk::Context gpu;
    {
        // neither: built in, whatever is wished, or off; no driver call
        LowLatencyModes l;
        l.open(gpu);
        for (LowLatencyWish w : {LowLatencyWish::Auto, LowLatencyWish::Reflex, LowLatencyWish::ReflexBoost, LowLatencyWish::AntiLag, LowLatencyWish::BuiltIn}) {
            l.wish(w);
            CHECK(l.mode() == LowLatency::BuiltIn);
        }
        frame(l, 1, 2);
        l.wish(LowLatencyWish::Off);
        CHECK(l.mode() == LowLatency::Off);
        frame(l, 2, 1);
        CALLS("PRESENT PRESENT ");
    }
    {
        gpu.reflex = true;
        LowLatencyModes l;
        l.open(gpu);
        l.swapchain(VkSwapchainKHR(1));
        CHECK(l.mode() == LowLatency::BuiltIn);  // (auto)
        l.wish(LowLatencyWish::Reflex);
        CHECK(l.mode() == LowLatency::Reflex && l.has().reflex && !l.has().anti_lag);
        frame(l, 1, 3);
        CALLS("mode1:on sleep1 sim#1 input#1 sim-end#1 submit#1 submit-end#1 present#1 PRESENT present-end#1 ");
        frame(l, 2, 1);
        CALLS("sleep1 sim#2 input#2 sim-end#2 submit#2 submit-end#2 present#2 PRESENT present-end#2 ");
        // the same frame drawn again, and one that isn't the game's: no number
        l.draws(2);
        VkLatencySubmissionPresentIdNV id;
        LowLatencyModes::Present present;
        CHECK(!l.submission(id) && !l.before_present(present));
        l.after_present();
        CALLS("");
        // a new swapchain: named by nobody in between, then in the same mode
        l.start(3);
        g_calls.clear();
        l.swapchain(VK_NULL_HANDLE);
        l.built(3), l.start(4);
        CALLS("");
        l.swapchain(VkSwapchainKHR(2));
        CALLS("mode2:on ");
        l.wish(LowLatencyWish::ReflexBoost);
        l.start(5);
        CALLS("mode2:boost sleep2 sim#5 input#5 ");
        l.wish(LowLatencyWish::Off);
        frame(l, 6, 1);
        CALLS("mode2:off PRESENT ");
        // no answer: given up after a few, for the built-in one
        l.wish(LowLatencyWish::Reflex), g_answers = false;
        for (uint64_t n = 7; n < 12; ++n) {
            CHECK(l.mode() == LowLatency::Reflex);
            l.start(n);
        }
        CHECK(l.mode() == LowLatency::BuiltIn);
        g_calls.clear();
        l.start(12);
        CALLS("");
        g_answers = true;
    }
    {
        gpu.reflex = false, gpu.anti_lag = true;
        LowLatencyModes l;
        l.open(gpu);
        l.swapchain(VkSwapchainKHR(1));
        l.wish(LowLatencyWish::AntiLag);
        CHECK(l.mode() == LowLatency::AntiLag);
        frame(l, 1, 2), frame(l, 2, 1);
        CALLS("lag-input#1 lag-present#1 PRESENT lag-input#2 lag-present#2 PRESENT ");
        l.wish(LowLatencyWish::BuiltIn);
        frame(l, 3, 1);
        CALLS("lag-off PRESENT ");
    }
    std::printf("%s\n", g_failed ? "failed" : "the low latency modes work");
    return g_failed != 0;
}
