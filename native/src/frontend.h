// Native SDL2 window and Vulkan surface handles.
#pragma once
#include <cstdint>
#include <vector>

namespace d1::frontend {

// Native handles of the window for a Vulkan surface.
struct Handles {
    enum Type { kNone, kWin32, kXlib } type = kNone;
    void* display = nullptr;   // Win32: HINSTANCE; Xlib: Display*
    uint64_t window = 0;       // Win32: HWND; Xlib: Window
};

// Opens the game window (main thread). False when D1_WINDOW=0, there is no display, or SDL
// fails; the game then runs without a window.
enum class Mode { kWindow, kBorderless, kExclusive };
bool open(int width, int height, Mode mode, int refresh_rate);
// Another mode (any thread; done by the window's). refresh_rate: exclusive fullscreen's, 0 the highest.
void set_mode(Mode mode, int refresh_rate);
Mode mode();
// The refresh rates the window's display has at the desktop's resolution, highest first.
std::vector<int> refresh_rates();
bool handles(Handles& out);
// Drawable size in pixels (0 x 0 while minimised).
void drawable_size(uint32_t& w, uint32_t& h);
// Shown in the title bar (frames per second and the like); any thread.
void set_status(const char* text);
// Before the game's first frame, on the window's own thread: what is being done and how far it is, in the middle of the window.
// Null: done. False: the window was closed.
bool show_progress(const char* what, const char* how_far);

}  // namespace d1::frontend
