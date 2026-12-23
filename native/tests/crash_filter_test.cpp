// Which faults the crash handler may take for crashes (crash_filter.h): a probe of Windows' own that catches its fault goes
// on; the program's own code, code of no module (the game's) and the C library are crashes.
#include "crash_filter.h"

#include <cstdio>
#include <cstring>

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), ++failures;
}
static int seen = 0;
static std::wstring where;
static LONG CALLBACK handler(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    ++seen, where = d1::foreign_module(reinterpret_cast<void*>(e->ContextRecord->Rip));
    if (where.empty()) {
        std::printf("crash filter: FAILED (a caught fault taken for a crash)\n"), std::fflush(stdout);
        TerminateProcess(GetCurrentProcess(), 1);  // (as the runtime's handler does)
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

int main() {
    check(d1::foreign_module(reinterpret_cast<const void*>(&main)).empty(), "the program itself");
    void* const code = VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    check(d1::foreign_module(code).empty(), "code of no module");
    check(d1::foreign_module(nullptr).empty(), "a jump to nowhere");
    check(d1::foreign_module(reinterpret_cast<const void*>(GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "memcpy"))).empty(), "the C library");
    check(!d1::foreign_module(reinterpret_cast<const void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetTickCount"))).empty(), "another module");
    AddVectoredExceptionHandler(1, handler);
    void* const none = VirtualAlloc(nullptr, 4096, MEM_RESERVE, PAGE_NOACCESS);
    check(IsBadReadPtr(none, 16) != 0, "a probe answers");
    check(seen > 0 && !where.empty(), "its fault was seen here first, as another module's");
    std::printf("crash filter: %s (%d fault in %ls)\n", failures ? "FAILED" : "ok", seen, where.c_str());
    return failures ? 1 : 0;
}
