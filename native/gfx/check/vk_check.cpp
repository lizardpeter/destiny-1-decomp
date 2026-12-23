// The shader check's own Vulkan functions, instance and device. It runs in the background beside the game's renderer: with one
// set of functions for both, opening its device took the window's functions from the renderer (null: it has no window), and
// gave it the other device's for the rest, which on a PC with two GPUs are another driver's.
#define D1_VK_SPACE vk_check
#include "../vk/vk_context.cpp"
