// The low latency modes (low_latency.h).
#include "low_latency.h"

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {
using namespace vk;
namespace {
// The longest wait for a driver to say that a frame may begin; one that doesn't answer several times in a row is not asked again.
constexpr uint64_t kLongest = 100'000'000;
constexpr int kUnanswered = 5;
bool is_reflex(LowLatency m) { return m == LowLatency::Reflex || m == LowLatency::ReflexBoost; }
thread_local uint64_t t_draws = 0;
thread_local bool t_submitted = false;
}  // namespace

LowLatencyModes& low_latency() {
    static LowLatencyModes& l = *new LowLatencyModes;
    return l;
}

LowLatencyWish low_latency_wish(const std::string& s) {
    return s == "off"            ? LowLatencyWish::Off
           : s == "built-in"     ? LowLatencyWish::BuiltIn
           : s == "reflex"       ? LowLatencyWish::Reflex
           : s == "reflex-boost" ? LowLatencyWish::ReflexBoost
           : s == "anti-lag"     ? LowLatencyWish::AntiLag
                                 : LowLatencyWish::Auto;
}

LowLatency LowLatencyModes::mode() const {
    switch (wish_.load()) {
    case LowLatencyWish::Off: return LowLatency::Off;
    case LowLatencyWish::BuiltIn: return LowLatency::BuiltIn;
    case LowLatencyWish::ReflexBoost:
        if (reflex_) return LowLatency::ReflexBoost;
        break;
    case LowLatencyWish::AntiLag:
        if (anti_lag_) return LowLatency::AntiLag;
        break;
    default: break;
    }
    return reflex_ ? LowLatency::Reflex : anti_lag_ ? LowLatency::AntiLag : LowLatency::BuiltIn;
}
const char* LowLatencyModes::name(LowLatency mode) {
    switch (mode) {
    case LowLatency::Off: return "off";
    case LowLatency::BuiltIn: return "built in";
    case LowLatency::Reflex: return "NVIDIA Reflex";
    case LowLatency::ReflexBoost: return "NVIDIA Reflex + Boost";
    case LowLatency::AntiLag: return "AMD Anti-Lag 2";
    }
    return "";
}

void LowLatencyModes::open(const Context& ctx) {
    device_ = ctx.device;
    VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    const VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
    reflex_ = ctx.reflex && vkCreateSemaphore(ctx.device, &info, nullptr, &slept_) == VK_SUCCESS;
    anti_lag_ = ctx.anti_lag;
    log("native renderer: low latency modes: built in%s%s", reflex_ ? ", NVIDIA Reflex" : "", anti_lag_ ? ", AMD Anti-Lag 2" : "");
}

void LowLatencyModes::sleep_mode(LowLatency mode) {
    if (!reflex_ || !chain_) return;
    VkLatencySleepModeInfoNV info{VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV};
    info.lowLatencyMode = is_reflex(mode);
    info.lowLatencyBoost = mode == LowLatency::ReflexBoost;
    vkSetLatencySleepModeNV(device_, chain_, &info);
}
void LowLatencyModes::anti_lag(VkAntiLagModeAMD mode, VkAntiLagStageAMD stage, uint64_t frame) {
    VkAntiLagPresentationInfoAMD at{VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD};
    at.stage = stage, at.frameIndex = frame;
    VkAntiLagDataAMD data{VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD};
    data.mode = mode;
    data.pPresentationInfo = mode == VK_ANTI_LAG_MODE_ON_AMD ? &at : nullptr;
    vkAntiLagUpdateAMD(device_, &data);
}
void LowLatencyModes::mark(uint64_t frame, VkLatencyMarkerNV what) {
    if (!frame || !is_reflex(mode_)) return;
    std::lock_guard l(m_);
    if (!chain_) return;
    VkSetLatencyMarkerInfoNV info{VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV};
    info.presentID = frame, info.marker = what;
    vkSetLatencyMarkerNV(device_, chain_, &info);
}

void LowLatencyModes::swapchain(VkSwapchainKHR chain) {
    std::lock_guard l(m_);
    chain_ = chain;
    if (is_reflex(mode_)) sleep_mode(mode_);  // (a new one begins in no mode)
}

bool LowLatencyModes::start(uint64_t frame) {
    const LowLatency now = mode(), before = mode_;
    if (now != before || !told_) {
        {
            std::lock_guard l(m_);
            mode_ = now;
            if (is_reflex(before) || is_reflex(now)) sleep_mode(now);
        }
        if (before == LowLatency::AntiLag) anti_lag(VK_ANTI_LAG_MODE_OFF_AMD, VK_ANTI_LAG_STAGE_INPUT_AMD, 0);
        told_ = true, unanswered_ = 0;
        log("low latency: %s", name(now));
    }
    if (is_reflex(now)) {
        VkResult r = VK_ERROR_UNKNOWN;
        {
            // (it returns at once: the semaphore is what is waited for, without the lock)
            std::lock_guard l(m_);
            if (chain_) {
                VkLatencySleepInfoNV info{VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV};
                info.signalSemaphore = slept_, info.value = sleeps_ + 1;
                r = vkLatencySleepNV(device_, chain_, &info);
            }
        }
        if (r == VK_SUCCESS) {
            ++sleeps_;
            VkSemaphoreWaitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
            wait.semaphoreCount = 1, wait.pSemaphores = &slept_, wait.pValues = &sleeps_;
            unanswered_ = vkWaitSemaphores(device_, &wait, kLongest) == VK_SUCCESS ? 0 : unanswered_ + 1;
            if (unanswered_ == kUnanswered) {
                log("low latency: the driver's Reflex doesn't answer; not used any more");
                reflex_ = false;
            }
        }
        mark(frame, VK_LATENCY_MARKER_SIMULATION_START_NV);
        mark(frame, VK_LATENCY_MARKER_INPUT_SAMPLE_NV);
    } else if (now == LowLatency::AntiLag) {
        anti_lag(VK_ANTI_LAG_MODE_ON_AMD, VK_ANTI_LAG_STAGE_INPUT_AMD, frame);
    }
    return is_reflex(now) || now == LowLatency::AntiLag;
}
void LowLatencyModes::built(uint64_t frame) { mark(frame, VK_LATENCY_MARKER_SIMULATION_END_NV); }

void LowLatencyModes::draws(uint64_t frame) {
    if (frame <= presented_) frame = 0;  // (presents' numbers only go up)
    if (frame != t_draws) t_submitted = false;
    t_draws = frame;
}
const void* LowLatencyModes::submission(VkLatencySubmissionPresentIdNV& out) {
    if (!t_draws || !is_reflex(mode_)) return nullptr;
    if (!t_submitted) t_submitted = true, mark(t_draws, VK_LATENCY_MARKER_RENDERSUBMIT_START_NV);
    out = {VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV, nullptr, t_draws};
    return &out;
}
const void* LowLatencyModes::before_present(Present& out) {
    if (!t_draws) return nullptr;
    presented_ = t_draws;
    const LowLatency now = mode_;
    if (now == LowLatency::AntiLag) anti_lag(VK_ANTI_LAG_MODE_ON_AMD, VK_ANTI_LAG_STAGE_PRESENT_AMD, t_draws);
    if (!is_reflex(now)) return nullptr;
    mark(t_draws, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV);
    mark(t_draws, VK_LATENCY_MARKER_PRESENT_START_NV);
    out.id = t_draws;
    out.info = {VK_STRUCTURE_TYPE_PRESENT_ID_KHR, nullptr, 1, &out.id};
    return &out.info;
}
void LowLatencyModes::after_present() {
    mark(t_draws, VK_LATENCY_MARKER_PRESENT_END_NV);
    draws(0);
}

}  // namespace d1::nb
