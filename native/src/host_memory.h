#pragma once
#include <cstdint>
#include "native_mapping_contract.h"

namespace d1 {
// Host mapping metadata used by native GPU resources. No retail ABI types.
uint64_t guest_region_extent(uint64_t addr);
// Every byte of a range in the engine's memory and readable (what an engine call hands over, before it is read).
bool guest_readable_range(uint64_t addr,uint64_t size);
uint64_t guest_mapping_identity(uint64_t addr, uint64_t size);
bool guest_write_current_mapping(uint64_t addr, uint64_t size, uint64_t identity,
                                 void (*write)(void*, void*), void* context);
void register_native_host_region(uint64_t base, uint64_t size);
// The PC's own memory for the engine's memory functions (enhanced/.../engine/memory/virtual_region.cpp):
// a reservation (0: none), host memory committed inside one (at its place, for the engine's two-ended
// regions), and allocations of their own, freed by address. Committed memory is in the mapping table.
uint64_t native_memory_reserve(uint64_t size, uint64_t align);
bool native_memory_commit(uint64_t address, uint64_t size, const char* name);
void* native_memory_alloc(uint64_t size, uint64_t align, const char* name);
bool native_memory_free(void* p);
// The host's own answers for the engine's memory checks (enhanced/.../engine/memory/memory_check.cpp): every
// byte of a range committed and readable (no size: the byte at the address), the bytes of the process's
// readable or writable memory, and the bytes of the game-shipped modules loaded beside the executable.
bool native_readable(const void* p, uint64_t size);
uint64_t native_committed_bytes();
uint64_t native_module_bytes();
} // namespace d1
