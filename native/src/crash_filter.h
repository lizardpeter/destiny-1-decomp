#pragma once
// Windows shows every fault to the process's own handler first, before the code it happened in gets to handle it. Faults in
// other modules are often expected there: graphics drivers, overlays and Windows' own IsBadReadPtr look at memory that may
// not be there and catch what happens. Only a fault in the game's code (which is no module of Windows'), in the port's, or in
// the C library either of them called is certainly a crash; any other is its module's to handle, and only then a crash.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cwchar>
#include <iterator>
#include <string>

namespace d1 {

// The module of Windows' the code at `at` belongs to when it isn't this program or the C library: its file's name.
// Nothing here waits for a lock (the faulting thread may hold any).
inline std::wstring foreign_module(const void* at) {
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery(at, &m, sizeof m) || m.State != MEM_COMMIT || m.Type != MEM_IMAGE) return {};
    if (m.AllocationBase == GetModuleHandleW(nullptr)) return {};
    wchar_t path[1024];
    const DWORD n = GetModuleFileNameW(static_cast<HMODULE>(m.AllocationBase), path, DWORD(std::size(path)));
    const std::wstring whole(path, n < std::size(path) ? n : 0);
    const size_t slash = whole.find_last_of(L'\\');
    const std::wstring name = whole.empty() ? L"a module" : slash == std::wstring::npos ? whole : whole.substr(slash + 1);
    for (const wchar_t* c : {L"ucrtbase.dll", L"msvcrt.dll", L"vcruntime140.dll"})
        if (_wcsicmp(name.c_str(), c) == 0) return {};
    return name;
}

}  // namespace d1
