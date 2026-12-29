# Low latency modes

When the GPU is the slowest part, frames made as early as possible wait in line for it, and the input each was made from
gets old there. A low latency mode holds the game back at a frame's start, before it reads its input, just long enough.
`low_latency` in d1-native.cfg, or the settings panel (F1).

| Mode | Needs | Who decides the wait |
|---|---|---|
| built in (P0087) | any GPU | `native/src/frame_line.h`, from what the GPU took for the last frames |
| NVIDIA Reflex, Reflex + Boost (P0146, P0230) | Vulkan: `VK_NV_low_latency2`, `VK_KHR_present_id`; Direct3D 12: `nvapi64.dll`, part of the driver | the driver, from the marks each frame sets |
| AMD Radeon Anti-Lag 2 (P0146, P0230) | Vulkan: `VK_AMD_anti_lag`; Direct3D 12: `IAmdExtAntiLagApi` of `amdxc64.dll`, part of the driver | the driver, inside its update call |
| Intel Xe Low Latency (P0230) | Direct3D 12 only: `libxell.dll`, Intel's library, next to `d1-dx12.exe` | Intel's library, from the marks |

`auto` is the built-in one. It took the vendor's until B0394: those only shorten the driver's own queue, and this engine hands
the GPU a frame when it has finished the last, so there is none; meanwhile the engine's own stages filled (a player's log on a
GTX 970 with Reflex: up to four frames at once, 46 ms). Now the built-in timing also runs under a vendor's mode; it stops only
with `off`. The modes are chosen by what the driver offers, never by the card's name; the
choice is one function for both renderers (`backend/low_latency_mode.h`). The panel lists the modes the GPU has; `d1-native.log` says which were found and which is in use.

## A frame's way

| Moment | Thread | What happens |
|---|---|---|
| `main_loop_enhanced` starts a frame (its first pass) | main loop | `frame_latency::start`: the frame's number, the wait, "simulation start", "input" |
| `frame_latency::ready` | game's submission | its first work for the GPU is ready: "simulation end" |
| the presenter's queue takes the frame's lists | GPU queue | `draws(number)`; each `vkQueueSubmit2` carries the number; "submit start" at the first |
| `Renderer::present` | GPU queue | "submit end", "present start", the number as present id, `vkQueuePresentKHR`, "present end" |

A frame that owes several ticks runs in passes; only the first reads input, so only it is held back. Reflex' wait is a timeline
semaphore, waited for a tenth of a second at most; a driver that doesn't answer five times in a row isn't asked again
and the built-in mode is left alone. The swapchain is made for Reflex, and a new one is put in the mode again.

On Direct3D 12 (`gfx/dx12/latency.h`) the marks are the same, set by `Display` and `Device::present`; the driver's own sleep
call does the waiting. A driver that says no once isn't asked again, and the built-in mode is left alone. `libxell.dll` isn't in this repository: it is in
Intel's XeSS SDK (github.com/intel/xess, `bin/`), which may be passed on with its `LICENSE.txt`.

## How it is checked

`low-latency-test`: a driver played by the test (every call in order with its frame's number, a new swapchain, a driver that
never answers). By hand: Earth patrol against a stand-in Vulkan library that offers the extensions and logs the calls. Not
checked: the vendors' drivers, and how much delay they save. Direct3D 12: `dx12-latency-test`, a driver played the same way.
