# Displays in HDR

The game's picture is an ordinary one (sRGB, 8 bits). With Windows in HDR the desktop turns ordinary windows into HDR, white at
the level of its "SDR content brightness" setting. A window that covers the display can bypass the desktop: a Vulkan driver may
hand it the display by itself (NVIDIA, a player's log and TV), and exclusive fullscreen does so on purpose. With an ordinary
swapchain the display then leaves HDR, and the player's picture was dark and grey (B0402).

| Screen | Display in HDR | Swapchain |
|---|---|---|
| window | any | ordinary, through the desktop |
| borderless, exclusive | no | ordinary |
| borderless, exclusive | yes, `hdr = auto` | HDR10 (10 bits, BT.2020, PQ), if the driver offers it |
| borderless, exclusive | yes, `hdr = off` or no HDR10 offered | ordinary, and the driver is told not to take the display (`VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT`) |

`native/src/display_color.cpp` asks Windows once a second whether the window's display is in HDR and how bright white is.
In HDR10 the frame, its brightness curve and the notices go into a picture of the window's size as always; one more
pass (`backend/display_hdr10_fs.inc`) encodes that into the window's image. The engine's passes can't draw into the window's
image then. This isn't HDR lighting: nothing is brighter than the desktop's white.

Direct3D 12 shows its frames through DXGI's flip model without exclusive fullscreen; Windows converts them.

Checked: on Linux with an ordinary window told to be HDR10, the character screen's PQ picture decoded back to the ordinary one
(median difference 0.3 of 255; the rest is the character moving); switching while running; no complaint of the validation layer
about it. Not checked: Windows, a display in HDR, any vendor's driver, the pass's cost on a real GPU.
