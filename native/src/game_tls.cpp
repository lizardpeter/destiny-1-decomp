#include "game_tls.h"

#include <cstring>
#include <vector>

#include "d1/image.h"
#include "os.h"
#if D1_WINDOWS
#include <windows.h>
#endif

namespace d1 {

const GameTlsSlot kGameTlsSlots[] = {
    {0x01a1f168, -0x1ff0}, {0x01a1f170, -0x1f88}, {0x01a1f178, -0x1f80}, {0x01a1f210, -0x1468}, {0x01a1f218, -0x1110}, {0x01a1f220, -0x1108},
    {0x01a1f228, -0x1104}, {0x01a1f230, -0x1100}, {0x01a1f238, -0x10fc}, {0x01a1f240, -0x107c}, {0x01a1f248, -0x1078}, {0x01a1f250, -0x1070},
    {0x01a1f258, -0x1068}, {0x01a1f268, -0x60}, {0x01a1f280, -0x1000}, {0x01a1f288, -0x58}, {0x01a1f290, -0x50}, {0x01a1f2d0, -0xff8},
    {0x01a1f2e0, -0xff0}, {0x01a1f2e8, -0xf88}, {0x01a1f310, -0xf78}, {0x01a1f380, -0xf3c}, {0x01a1f388, -0x538}, {0x01a1f390, -0x530},
    {0x01a1f3a8, -0x52c}, {0x01a1f3b0, -0x50c}, {0x01a1f3b8, -0x4fc}, {0x01a1f3c0, -0x4e4}, {0x01a1f3c8, -0x4b0}, {0x01a1f418, -0x490},
    {0x01a1f4b0, -0x488}, {0x01a1f4c8, -0x380}, {0x01a1f578, -0x378}, {0x01a1f5c0, -0x370}, {0x01a1f5c8, -0x36c}, {0x01a1ff80, -0x368},
    {0x01a20088, -0x48}, {0x01a20090, -0x40}, {0x01a200a0, -0x38}, {0x01a200a8, -0x30}, {0x01a200b0, -0x28}, {0x01a200b8, -0x20},
    {0x01a200c0, -0x18}, {0x01a200c8, -0x10}, {0x01a200d0, -0x8},
};
const size_t kGameTlsSlotCount = sizeof kGameTlsSlots / sizeof *kGameTlsSlots;

alignas(64) static thread_local uint8_t t_variables[kGameTlsBytes];

#if D1_WINDOWS
// The system calls this for every thread before anything else runs on it.
static DWORD g_slot = TLS_OUT_OF_INDEXES;
static void NTAPI on_thread(void*, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) g_slot = TlsAlloc();
    if ((reason == DLL_PROCESS_ATTACH || reason == DLL_THREAD_ATTACH) && g_slot != TLS_OUT_OF_INDEXES)
        TlsSetValue(g_slot, t_variables + kGameTlsBytes);
}
extern "C" __attribute__((section(".CRT$XLB"), used)) const PIMAGE_TLS_CALLBACK d1_game_tls_callback = on_thread;
static uint32_t slot_in_gs() { return 0x1480 + g_slot * 8; }  // (TEB.TlsSlots, the first 64)
void* guest_thread_pointer() { return reinterpret_cast<void*>(__readgsqword(slot_in_gs())); }
#else
void* guest_thread_pointer() { return __builtin_thread_pointer(); }
#endif

bool game_tls_bind(uint8_t* image, const uint8_t* text, const uint8_t* text_end, const char** why) {
    const auto refuse = [&](const char* what) { return *why = what, false; };
    const auto slot = [&](size_t i) { return reinterpret_cast<int64_t*>(image + kGameTlsSlots[i].at); };
    for (size_t i = 0; i < kGameTlsSlotCount; ++i)
        if (*slot(i) != kGameTlsSlots[i].offset) return refuse("a thread_local's offset is another");
    std::vector<uint8_t*> loads;
    static const uint8_t kPointer[9] = {0x64, 0x48, 0x8B, 0x04, 0x25, 0, 0, 0, 0};  // mov rax, fs:[0]
    for (const uint8_t* p = text; p + 16 <= text_end; ++p) {
        if (*p != kPointer[0] || std::memcmp(p, kPointer, 9)) continue;
        const uint8_t add[3] = {0x48, 0x03, 0x05};  // add rax, [slot]
        int32_t to;
        std::memcpy(&to, p + 12, 4);
        bool known = false;
        for (size_t i = 0; i < kGameTlsSlotCount; ++i) known |= p + 16 + to == image + kGameTlsSlots[i].at;
        if (std::memcmp(p + 9, add, 3) || !known) return refuse("a thread_local is reached in another way");
        loads.push_back(const_cast<uint8_t*>(p));
        p += 15;
    }
    if (loads.size() != kGameTlsAccesses) return refuse("the number of accesses to thread_locals is another");
#if D1_WINDOWS
    if (g_slot >= TLS_MINIMUM_AVAILABLE) return refuse("the system has no thread slot free");
    const uint32_t at = slot_in_gs();
    for (uint8_t* p : loads) *p = 0x65, std::memcpy(p + 5, &at, 4);
#else
    const int64_t end = t_variables + kGameTlsBytes - static_cast<uint8_t*>(guest_thread_pointer());
    for (size_t i = 0; i < kGameTlsSlotCount; ++i) *slot(i) += end;
#endif
    return true;
}

}  // namespace d1
