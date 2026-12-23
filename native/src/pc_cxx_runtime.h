// The executable's C++ runtime: exceptions, unwinding and RTTI (pc_cxx_runtime.cpp).
#pragma once
#include <cstdint>
#include <string>

namespace d1 {

// The module whose frames exceptions travel through: where it is mapped and its .eh_frame_hdr (PT_GNU_EH_FRAME;
// Module::eh_frame_hdr). Call once, after loading and before any of its code runs. Throws std::runtime_error when
// the tables are not in the form the executable has.
void cxx_runtime_init(uint64_t base, uint64_t size, uint64_t eh_frame_hdr);

// The address of the entry (or, for is_object, the data object) for an import of the executable from libc;
// nullptr when it is not one of the C++ runtime's. All of them are bound, or none: they share the exception object.
void* native_cxx_runtime_import(const std::string& nid, bool is_object);

// How a frame stopped at pc is left, as the unwind table states it: the caller's stack pointer (the CFA) is
// register cfa_reg + cfa_offset, and the registers in `saved` were stored at CFA + offset (DWARF numbers: 3 rbx,
// 6 rbp, 7 rsp, 12-15 r12-r15, 16 the return address).
struct CxxFrameRow {
    uint32_t cfa_reg;
    int64_t cfa_offset;
    uint32_t saved;  // a bit per register
    int64_t offset[17];
};
// False when pc is not inside a function with unwind information.
bool cxx_runtime_frame_row(uint64_t pc, CxxFrameRow& row);

}  // namespace d1
