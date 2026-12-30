// Start-up: the renderer, the engine's command memory, and the console library's functions nothing may reach any more.
#include "device.h"

namespace d1 {

namespace nd {

// The console graphics library's functions the device layer used to reach. Every engine caller is overridden and calls
// the native device, so reaching one means a caller was missed: a logged blocker, not a path.
struct Unreachable { uint32_t offset; const char* what; };
static constexpr Unreachable kUnreachable[] = {
    {0xF7CF90, "vertex buffer descriptor builder"}, {0xF7D180, "constant buffer descriptor builder"}, {0xF7D010, "buffer memory type setter"},
    {0xF83530, "texture descriptor builder"},       {0xF83AB0, "texture descriptor builder"},         {0xF7FEB0, "constant memory allocation"},
    {0xF80C90, "end-of-pipe label"},                {0xF80D70, "end-of-pipe interrupt"},              {0xF80AE0, "occlusion counters"},
    {0xF809F0, "predication begin"},                {0xF80A80, "predication end"},                    {0xF8F3A0, "DMA"},
    {0xF8B500, "constant-buffer binding"}};
template <size_t I>
[[noreturn]] static D1_SYSV void unreachable() {  // (its arguments don't matter: it never returns)
    log("nd: BLOCKER: the console library's %s (%08x) was called from %p", kUnreachable[I].what, kUnreachable[I].offset, __builtin_return_address(0));
    std::abort();
}

static bool install() {
    bool ok = true;
    auto replace = [&](uint64_t off, auto* fn) {
        if (!replace_eboot_function(off, reinterpret_cast<const void*>(fn))) ok = false, log("nd: replacing eboot+%#llx failed", (unsigned long long)off);
    };
    [&]<size_t... I>(std::index_sequence<I...>) { (replace(kUnreachable[I].offset, &unreachable<I>), ...); }(std::make_index_sequence<std::size(kUnreachable)>());
    replace(0x7DB810, &h_record_segment);
    ok &= hook(0x7DB900, &h_save_state, o_save_state, "cmdlist_save_state");
    // the command-buffer manager
    replace(0x7EF7D0, &h_cbm_init), replace(0x7EF180, &h_cbm_wait), replace(0x7EF2A0, &h_cbm_retire), replace(0x7EEF90, &h_cbm_reclaim);
    replace(0x7EF460, &h_cbm_reserve), replace(0x7EF8B0, &h_cbm_chunk), replace(0x7EF3A0, &h_cbm_close), replace(0x7EF630, &h_cbm_tick);
    replace(0x7EFC00, &h_cbm_block_size), replace(0x7EF5C0, &h_cbm_destroy);
    return g_on = ok;
}

}  // namespace nd

bool native_gfx_active() { return nr::g_base && ng::active(); }

bool native_gfx_install() {
    const char* mode = getenv("D1_NATIVE_GFX");
    if (mode && std::strcmp(mode, "render") != 0) {
        log("native gfx: compatibility GPU mode is no longer supported; native Vulkan is required");
        return false;
    }
    nr::g_base = rt().modules[0].base;
    if (getenv("D1_NG_EVERY") || getenv("D1_NG_EVERY_WORLD"))
        log("native gfx: legacy frame-skipping controls removed; all frames use the native device");
    if (const char* v = getenv("D1_NG_DUMP_EVERY")) nr::g_dump_every = std::max(0, std::atoi(v));
    ng::Options opt;
    opt.frames_dir = getenv("D1_NG_FRAMES");
    opt.no_cull = getenv("D1_NG_NOCULL") != nullptr;
    opt.dump_targets = getenv("D1_NG_TARGETS") != nullptr;
    const Settings& st = settings();
    nb::low_latency().wish(nb::low_latency_wish(st.low_latency));
    nb::window_wish().hdr10 = st.hdr;
    nb::window_wish().mode = st.vsync == "on" ? nb::PresentMode::Fifo : st.vsync == "off-tearing" ? nb::PresentMode::Immediate : nb::PresentMode::Mailbox;
    static std::string cache_file;
    cache_file = rt().data_root + "/shader_cache";
    {
        std::error_code ec;
        std::filesystem::create_directories(cache_file, ec);
    }
    cache_file += "/native_pipelines.bin";
    opt.pipeline_cache = cache_file.c_str();
    if (const char* v = getenv("D1_NG_FRAMES_IN_FLIGHT")) opt.frames_in_flight = uint32_t(std::max(1, std::atoi(v)));
#ifdef D1_FRONTEND_SDL
    if (frontend::open(st.window_width, st.window_height, frontend::Mode(st.screen), st.refresh_rate)) {
        opt.window_handles = [](ng::WindowHandles& out) {
            frontend::Handles h;
            if (!frontend::handles(h)) return false;
            out.type = h.type == frontend::Handles::kWin32 ? ng::WindowHandles::kWin32 : ng::WindowHandles::kXlib;
            out.display = h.display;
            out.window = h.window;
            return true;
        };
        opt.window_size = [](uint32_t& w, uint32_t& h) { frontend::drawable_size(w, h); };
    }
#endif
    if (!ng::init(opt)) {
        log("native gfx: renderer unavailable; not capturing");
        if (opt.window_handles)
            os::error_box("The renderer could not start, so nothing can be drawn.\n\nIt needs a GPU driver with "
                          "Vulkan 1.4 (update the graphics driver). Details are in d1-native.log.");
        return false;
    }
    if (!d1::pkg::prepare_shaders(rt().app0, rt().data_root + "/shader_cache", frontend::show_progress)) {
        log("window closed while the shaders were being prepared");
        std::_Exit(0);
    }
    frontend::show_progress(nullptr, nullptr);
    if (!nd::arena_init()) {
        os::error_box("The GPU could not map the game's constant memory.\n\nDetails are in d1-native.log.");
        return false;
    }
    const bool ok = nd::install();
    log("native gfx: %s", ok ? "native device ready" : "required native device hooks failed");
    return ok;
}
bool native_device_active() { return nd::g_on; }

}  // namespace d1
