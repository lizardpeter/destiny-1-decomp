// Windows game host. Use the game's SDL window, input and settings.
#include "pacing.h"
#include "runtime.h"
#include "../backend/window_wish.h"
#include "frontend.h"
#include "settings.h"
#include "port.h"
#include "os.h"
#include <filesystem>
#include <fstream>

namespace d1 {
namespace {
std::ifstream asset(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Missing DX12 asset " + path.string());
    return input;
}
}
bool native_gfx_install() {
    const auto& st = settings();
    const auto root = os::exe_dir();
    auto directory = std::filesystem::path(std::u8string(root.begin(), root.end())) / "dx12";
    auto shaders = asset(directory / "shaders.d1dx");
    auto textures = asset(directory / "textures.d1tx");
    auto materials = asset(directory / "materials.d1mt");
    nb::window_wish().mode = st.vsync == "on" ? nb::PresentMode::Fifo :
        st.vsync == "off-tearing" ? nb::PresentMode::Immediate : nb::PresentMode::Mailbox;
    frontend::Handles handles;
    if (!frontend::open(st.window_width, st.window_height, frontend::Mode(st.screen), st.refresh_rate)
        || !frontend::handles(handles) || handles.type != frontend::Handles::kWin32)
        throw std::runtime_error("Could not open the DX12 game window");
    // Process lifetime, as the engine's detached threads may use the
    // display until process exit.
    static auto& runtime = *new dx12::Runtime(reinterpret_cast<HWND>(handles.window),
        st.render_width, st.render_height, false, st.vsync == "on", shaders, &textures);
    runtime.materials.emplace(materials);
    if (std::filesystem::exists(directory / "patches.d1pt")) {
        auto patches = asset(directory / "patches.d1pt");
        log("DX12: %zu triangle patch techniques", runtime.pipelines.load_patches(patches));
    }
    runtime.display.latency.wish(nb::low_latency_wish(st.low_latency));
    runtime.display.follow_settings = true;
    log("DX12: low latency modes: %s", runtime.display.latency_modes.c_str());
    log("DX12: %u x %u, %zu techniques", st.render_width, st.render_height, runtime.materials->size());
    return true;
}
void dx12::low_latency_wish(nb::LowLatencyWish wish) { Display::active().latency.wish(wish); }
nb::LowLatency dx12::low_latency_mode() { return Display::active().latency.mode(); }
nb::LowLatencyFound dx12::low_latency_found() { return Display::active().latency.has(); }
void print_gpu_summary() {
    log("DX12: %llu completed submissions", (unsigned long long)dx12::Display::active().finished());
}
}
