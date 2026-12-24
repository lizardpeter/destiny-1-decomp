#pragma once
// The game's own thread_local variables (45 of them, 0x1ff0 bytes, all zero at first), as thread_locals of this program.
//
// The original's code reaches one with the 16 bytes every compiler makes for it: the thread pointer (mov rax, fs:[0]) and an
// offset from a slot that the linker filled in (add rax, [slot]). On Linux FS is this program's thread pointer too: the
// slots get the offsets that the variables have here, which is what a linker does with R_X86_64_TPOFF64, and the code runs
// as it is. On Windows a thread's pointer is in one of the system's own slots (TlsAlloc) at a fixed place in GS: the 9 bytes
// become mov rax, gs:[that place], of the same length (P0122).
#include <cstddef>
#include <cstdint>

namespace d1 {

constexpr size_t kGameTlsBytes = 0x1ff0;
constexpr size_t kGameTlsAccesses = 2542;
struct GameTlsSlot {
    uint32_t at;     // the slot, from the start of the image
    int32_t offset;  // the variable's place before the end of the 0x1ff0 bytes
};
extern const GameTlsSlot kGameTlsSlots[];
extern const size_t kGameTlsSlotCount;

// Makes the image's thread_locals this program's. False, with nothing changed and *why set, if a slot, an access or their
// number isn't what the tables say.
bool game_tls_bind(uint8_t* image, const uint8_t* text, const uint8_t* text_end, const char** why);

}  // namespace d1
