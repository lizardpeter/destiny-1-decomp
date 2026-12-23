#pragma once
// The C streams of the game (pc_libc_stdio.cpp): libc.prx's stdio (Dinkumware's) with its own buffering, mode
// rules, return values and errno, on the PC file device (file_device.h); standard input, output and error are the
// process's. Checked against libc.prx itself (tests/replay/verify_libc_stdio.py). The executable never looks
// inside a stream (every use of a FILE* or of _Stdin / _Stdout / _Stderr passes the pointer on), so the
// structure is this file's own.
#include <cstddef>
#include <cstdint>
#include <string>

#include "pc_libc_printf.h"

namespace d1 {

// The native entry of a stdio or iostream import of the executable, by its NID: a function's System V entry, or
// an object's address; nullptr for one that is not in this file.
void* native_stdio_import(const std::string& nid, bool is_object);

namespace pc_libc {

struct Stream;
Stream* standard_input();
Stream* standard_output();
Stream* standard_error();

Stream* stream_open(const char* path, const char* mode);                          // fopen
int32_t stream_close(Stream* s);                                                  // fclose
int32_t stream_flush(Stream* s);                                                  // fflush (null: every stream)
uint64_t stream_read(void* dst, uint64_t size, uint64_t count, Stream* s);        // fread
uint64_t stream_write(const void* src, uint64_t size, uint64_t count, Stream* s);  // fwrite
int32_t stream_seek(Stream* s, int64_t offset, int32_t whence);                   // fseek, fseeko
int64_t stream_tell(Stream* s);                                                   // ftell, ftello
int32_t stream_error(Stream* s);                                                  // ferror
int32_t stream_get(Stream* s);                                                    // fgetc
int32_t stream_put_text(const char* text, Stream* s);                             // fputs
int32_t stream_format(Stream* s, const char* fmt, const SysvVaList* ap);          // vfprintf
int32_t put_line(const char* text);                                               // puts
void print_error(const char* prefix);                                             // perror

}  // namespace pc_libc
}  // namespace d1
