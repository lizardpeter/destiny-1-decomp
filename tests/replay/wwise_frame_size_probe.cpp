// The probe for verify_wwise_frame_size.py: runs a stretch of the original's machine code with the registers given.
#include <cstdint>
#include <cstring>

#include "external_libraries/wwise/frame_size.h"

namespace {
// rax rcx rdx rbx rsi rdi r8..r15 and the flags, in and out. [rsp] is 256 bytes of its own.
extern "C" void run_piece(uint64_t entry, uint64_t* regs);
extern "C" uint8_t run_piece_end[];
asm(R"(
.intel_syntax noprefix
.globl run_piece
.hidden run_piece
run_piece:
  push rbx; push rbp; push r12; push r13; push r14; push r15
  sub rsp, 0x808
  mov [rsp+0x800], rsi
  mov [rsp+0x7f8], rdi
  mov rbp, rsi
  mov rax, [rbp]
  mov rcx, [rbp+8]
  mov rdx, [rbp+16]
  mov rbx, [rbp+24]
  mov rsi, [rbp+32]
  mov rdi, [rbp+40]
  mov r8, [rbp+48]
  mov r9, [rbp+56]
  mov r10, [rbp+64]
  mov r11, [rbp+72]
  mov r12, [rbp+80]
  mov r13, [rbp+88]
  mov r14, [rbp+96]
  mov r15, [rbp+104]
  jmp qword ptr [rsp+0x7f8]
.globl run_piece_end
.hidden run_piece_end
run_piece_end:
  pushfq
  pop qword ptr [rsp+0x7f0]
  mov rbp, [rsp+0x800]
  mov [rbp], rax
  mov [rbp+8], rcx
  mov [rbp+16], rdx
  mov [rbp+24], rbx
  mov [rbp+32], rsi
  mov [rbp+40], rdi
  mov [rbp+48], r8
  mov [rbp+56], r9
  mov [rbp+64], r10
  mov [rbp+72], r11
  mov [rbp+80], r12
  mov [rbp+88], r13
  mov [rbp+96], r14
  mov [rbp+104], r15
  mov rax, [rsp+0x7f0]
  mov [rbp+112], rax
  add rsp, 0x808
  pop r15; pop r14; pop r13; pop r12; pop rbp; pop rbx
  ret
.att_syntax
)");
}  // namespace

extern "C" {
bool probe_install() { return d1::wwise::install_frame_size(); }
int probe_patches() { return int(d1::wwise::kFramePatchCount); }
uint32_t probe_va(int i) { return d1::wwise::kFramePatches[i].va; }
int probe_size(int i) { return int(std::strlen(d1::wwise::kFramePatches[i].original) / 2); }
void probe_look_ahead() { d1::wwise::set_look_ahead(); }
// From `from` to `to`, for `n` sets of 15 registers.
void probe_run(uint8_t* from, uint8_t* to, uint64_t* regs, int n) {
    uint8_t saved[14];
    std::memcpy(saved, to, 14);
    const uint8_t jump[6] = {0xff, 0x25, 0, 0, 0, 0};
    const uint64_t end = reinterpret_cast<uint64_t>(run_piece_end);
    std::memcpy(to, jump, 6), std::memcpy(to + 6, &end, 8);
    for (int i = 0; i < n; ++i) run_piece(reinterpret_cast<uint64_t>(from), regs + 15 * i);
    std::memcpy(to, saved, 14);
}
}
