// The executable's stdio and iostream imports (pc_libc_stdio.h). Offsets are libc.prx's functions, whose behaviour
// each one keeps. Left out is what no import of the executable can reach: setvbuf's modes, ungetc's push-back
// and the wide-character orientation (nothing it imports sets them).
#include "pc_libc_stdio.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iterator>
#include <mutex>
#include <new>
#include <system_error>
#include <unordered_map>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "file_device.h"
#include "port.h"
#include "nid.h"

namespace d1 {
namespace pc_libc {

// A stream's mode, in libc.prx's bits.
enum : uint16_t {
    kReadable = 1,
    kWritable = 2,
    kAppend = 4,
    kTruncate = 8,
    kCreate = 0x10,
    kBinary = 0x20,
    kOwnBuffer = 0x40,    // the buffer is allocated
    kAllocated = 0x80,    // the stream is (fopen's), and is freed by fclose
    kAtEnd = 0x100,       // sticky: only a seek clears it
    kFailed = 0x200,      // nothing the executable imports clears it
    kLineBuffered = 0x400,
    kReading = 0x1000,    // the buffer holds what was read ahead
    kWriting = 0x2000,    // the buffer holds what is not written yet
};
constexpr size_t kBufferSize = 0x10000;   // fopen's streams, allocated at the first transfer
constexpr size_t kStandardBufferSize = 0x100;

struct Stream {
    std::recursive_mutex lock;
    std::atomic<uint16_t> mode = 0;   // (fopen reads every stream's, without its lock)
    bool standard = false;            // `file` is the process's descriptor 0, 1 or 2, not the device's file
    int64_t file = -1;
    uint8_t* buffer = &fallback;
    uint8_t* buffer_end = &fallback;
    uint8_t* next = &fallback;        // the next byte to read or write
    uint8_t* read_end = &fallback;    // the end of what was read
    uint8_t* write_end = &fallback;   // the end of the room to write (the buffer's start: _Fwprep first)
    uint8_t fallback = 0;             // the buffer when none can be allocated: one byte

    void reset(uint8_t* at) { next = read_end = write_end = at; }
};

namespace {
constexpr size_t kStreams = 256;  // open at once, the standard ones included

// libc.prx's stream table and its lock. Never destroyed: game threads may still print while the process exits.
struct Table {
    std::recursive_mutex lock;
    Stream standard[3];
    uint8_t buffers[3][kStandardBufferSize];
    Stream* streams[kStreams] = {};
    Table() {
        for (int i = 0; i < 3; ++i) {
            Stream& s = standard[i];
            s.mode = uint16_t((i == 0 ? kReadable : kWritable) | kLineBuffered);
            s.standard = true;
            s.file = i;
            s.buffer = buffers[i];
            s.buffer_end = buffers[i] + kStandardBufferSize;
            s.reset(s.buffer);
            streams[i] = &s;
        }
    }
};
Table& table() {
    alignas(Table) static uint8_t place[sizeof(Table)];
    static Table* const t = new (place) Table;
    return *t;
}

// ---- the file under a stream. The host's own errno (its numbers, set even by calls that succeed) does not reach
// the game's: only a failure sets it, to libc.prx's number.
struct KeepErrno {
    int saved = errno;
    ~KeepErrno() { errno = saved; }
    void fail(int32_t number) { saved = number; }
};
// The console library sees a file's error through FIOS, which has fewer: the kernel's errno became a FIOS code
// (fios_binary_contract.h) and libc.prx (the tables at 0xa2b4, 0xa3f0, 0xa610, 0xa710) made an errno of that.
int32_t file_errno(const std::error_code& ec) {
    const int32_t n = file_device::game_errno(ec);
    switch (n) {
    case 13: case 66: return 1;                    // EACCES, ENOTEMPTY: EPERM
    case 22: case 45: case 63: case 89: return 2;  // EINVAL, EOPNOTSUPP, ENAMETOOLONG, EBADMSG: ENOENT
    case 16: case 17: case 21: case 27: case 60: return 5;  // EBUSY, EEXIST, EISDIR, EFBIG, ETIMEDOUT: EIO
    case 78: return 19;                            // ENOSYS: ENODEV
    default: return n;
    }
}
constexpr int32_t kIoError = 5;

// Runs a device call; an exception of the host's (no memory, a name it can't convert) is an I/O error.
template <class F> int64_t device_call(KeepErrno& game, F&& call) {
    std::error_code ec;
    int64_t result = -1;
    try {
        result = call(ec);
    } catch (const std::exception& e) {
        log("stdio: %s", e.what());
        ec = std::make_error_code(std::errc::io_error);
    }
    if (!ec) return result;
    game.fail(file_errno(ec));
    return -1;
}
int64_t file_read(Stream& s, uint8_t* dst, size_t n) {
    KeepErrno game;
    if (!s.standard) {
        return device_call(game, [&](std::error_code& ec) {
            return int64_t(file_device::read(uint32_t(s.file), dst, n, ec));
        });
    }
    const auto r = ::read(int(s.file), dst, unsigned(n));
    if (r < 0) game.fail(file_device::game_errno({errno, std::generic_category()}));
    return r;
}
int64_t file_write(Stream& s, const uint8_t* src, size_t n) {
    KeepErrno game;
    if (!s.standard) {
        return device_call(game, [&](std::error_code& ec) {
            return int64_t(file_device::write(uint32_t(s.file), src, n, ec));
        });
    }
    const auto r = ::write(int(s.file), src, unsigned(n));
    if (r < 0) game.fail(file_device::game_errno({errno, std::generic_category()}));
    return r;
}
// The standard streams have no position (libc.prx asked FIOS, which has no such file).
int64_t file_seek(Stream& s, int64_t offset, int32_t whence) {
    KeepErrno game;
    int64_t at = -1;
    if (!s.standard) {
        at = device_call(game, [&](std::error_code& ec) {
            return file_device::seek(uint32_t(s.file), offset, whence, ec);
        });
    }
    if (at < 0) game.fail(kIoError);
    return at;
}

// ---- the buffer
void allocate_buffer(Stream& s) {
    if (s.buffer != &s.fallback) return;
    if (auto* b = static_cast<uint8_t*>(std::malloc(kBufferSize))) {
        s.mode |= kOwnBuffer;
        s.buffer = b;
        s.buffer_end = b + kBufferSize;
    } else {
        s.buffer_end = s.buffer + 1;
    }
}
// _Frprep (0x182d0): 1 with something to read in the buffer, 0 at the end, -1 on an error.
int32_t prepare_read(Stream& s) {
    if (s.next < s.read_end) return 1;
    if (s.mode & kAtEnd) return 0;
    if ((s.mode & (kReadable | kWriting)) != kReadable) {
        s.mode |= kFailed;
        return -1;
    }
    allocate_buffer(s);
    s.reset(s.buffer);
    const int64_t n = file_read(s, s.buffer, size_t(s.buffer_end - s.buffer));
    if (n < 0) {
        s.mode |= kFailed;
        return -1;
    }
    if (n == 0) {
        s.mode = uint16_t((s.mode & ~kReading) | kAtEnd);
        return 0;
    }
    s.mode |= kReading;
    s.read_end += n;
    return 1;
}
// _Fwprep (0x18560): 0 with room in the buffer, -1 on an error (a stream still reading ahead refuses a write
// until a seek or the end of the file).
int32_t prepare_write(Stream& s) {
    if (s.next < s.write_end) return 0;
    if ((s.mode & (kWritable | kReading)) != kWritable) {
        s.mode |= kFailed;
        return -1;
    }
    if ((s.mode & kWriting) && s.next >= s.buffer_end && stream_flush(&s)) return -1;
    const bool fresh = s.buffer == &s.fallback;
    allocate_buffer(s);
    if (fresh) s.next = s.buffer;
    s.read_end = s.buffer;
    s.write_end = s.buffer_end;
    s.mode |= kWriting;
    return 0;
}
// fputc (0x11810)
int32_t put_byte(uint8_t c, Stream& s) {
    std::lock_guard hold(s.lock);
    if (s.next >= s.write_end && prepare_write(s) < 0) return -1;
    *s.next++ = c;
    if ((s.mode & kLineBuffered) && c == '\n' && stream_flush(&s)) return -1;
    return c;
}

// ---- opening
// _Foprep's reading of the mode (0x18070): r, w or a, then any '+' and 'b', each once; what follows is ignored.
// 0 for a mode that starts with something else.
uint16_t open_mode(const char* text) {
    uint16_t mode = *text == 'r'   ? uint16_t(kReadable)
                    : *text == 'w' ? uint16_t(kWritable | kTruncate | kCreate)
                    : *text == 'a' ? uint16_t(kWritable | kAppend | kCreate)
                                   : uint16_t(0);
    if (!mode) return 0;
    for (++text;; ++text) {
        if (*text == 'b' && !(mode & kBinary)) mode |= kBinary;
        else if (*text == '+' && (mode & (kReadable | kWritable)) != (kReadable | kWritable)) mode |= kReadable | kWritable;
        else return mode;
    }
}
// _Fopen (0x212a0)
int64_t file_open(const char* path, uint16_t mode) {
    KeepErrno game;
    pc_io::OpenOptions options;
    options.access = (mode & 3) == 3    ? pc_io::Access::read_write
                     : mode & kWritable ? pc_io::Access::write
                                        : pc_io::Access::read;
    options.append = mode & kAppend;
    options.truncate = mode & kTruncate;
    options.create = mode & kCreate;
    options.permissions = 0666;
    return device_call(game, [&](std::error_code& ec) {
        const uint32_t file = file_device::open(path, options, ec);
        return file ? int64_t(file) : int64_t(-1);
    });
}
// _Fofree (0x17fa0): the stream's place in the table given up. A standard stream stays there with mode 0, and the
// next fopen takes it over (_Fofind, 0x17f40).
void release(Stream* s) {
    Table& t = table();
    std::lock_guard hold(t.lock);
    if (s->mode & kAllocated) {
        *std::find(t.streams, t.streams + kStreams - 1, s) = nullptr;
        delete s;
        return;
    }
    s->mode = 0;
    s->standard = false;
    s->file = -1;
    s->buffer = s->buffer_end = &s->fallback;
    s->reset(&s->fallback);
}
void free_buffer(Stream* s) {
    if (s->mode & kOwnBuffer) std::free(s->buffer);
    s->mode &= uint16_t(~kOwnBuffer);
}

// strerror (0x20920)
const char* error_text(int32_t number, char (&unknown)[24]) {
    static const char* const kTexts[] = {
        "No error",
        "Operation not permitted",
        "No such file or directory",
        "No such process",
        "Interrupted system call",
        "Input/output error",
        "Device not configured",
        "Argument list too long",
        "Exec format error",
        "Bad file descriptor",
        "No child processes",
        "Resource deadlock avoided",
        "Cannot allocate memory",
        "Permission denied",
        "Bad address",
        "Block device required",
        "Device busy",
        "File exists",
        "Cross-device link",
        "Operation not supported by device",
        "Not a directory",
        "Is a directory",
        "Invalid argument",
        "Too many open files in system",
        "Too many open files",
        "Inappropriate ioctl for device",
        "Text file busy",
        "File too large",
        "No space left on device",
        "Illegal seek",
        "Read-only filesystem",
        "Too many links",
        "Broken pipe",
        "Numerical argument out of domain",
        "Result too large",
        "Resource temporarily unavailable",
        "Operation now in progress",
        "Operation already in progress",
        "Socket operation on non-socket",
        "Destination address required",
        "Message too long",
        "Protocol wrong type for socket",
        "Protocol not available",
        "Protocol not supported",
        "Socket type not supported",
        "Operation not supported",
        "Protocol family not supported",
        "Address family not supported by protocol family",
        "Address already in use",
        "Can't assign requested address",
        "Network is down",
        "Network is unreachable",
        "Network dropped connection on reset",
        "Software caused connection abort",
        "Connection reset by peer",
        "No buffer space available",
        "Socket is already connected",
        "Socket is not connected",
        "Can't send after socket shutdown",
        "Too many references: can't splice",
        "Operation timed out",
        "Connection refused",
        "Too many levels of symbolic links",
        "File name too long",
        "Host is down",
        "No route to host",
        "Directory not empty",
        "Too many processes",
        "Too many users",
        "Disc quota exceeded",
        "Stale NFS file handle",
        "Too many levels of remote in path",
        "RPC struct is bad",
        "RPC version wrong",
        "RPC prog. not avail",
        "Program version wrong",
        "Bad procedure for program",
        "No locks available",
        "Function not implemented",
        "Inappropriate file type or format",
        "Authentication error",
        "Need authenticator",
        "Identifier removed",
        "No message of desired type",
        "Value too large to be stored in data type",
        "Operation canceled",
        "Illegal byte sequence",
        "Attribute not found",
        "Programming error",
        "Bad message",
        "Multihop attempted",
        "Link has been severed",
        "Protocol error",
        "Capabilities insufficient",
        "Not permitted in capability mode",
    };
    if (number >= 0 && size_t(number) < std::size(kTexts)) return kTexts[number];
    switch (number) {
    case 0x98: return "File positioning error";
    case 0x410: return "No message available";
    case 0x41a: return "No stream resources";
    case 0x41b: return "Not a stream";
    case 0x420: return "State not recoverable";
    case 0x426: return "Other";
    case 0x428: return "Owner dead";
    case 0x432: return "Stream timeout";
    default: std::snprintf(unknown, sizeof unknown, "error_code=0x%08x", unsigned(number)); return unknown;
    }
}

// _Printf's output onto a stream (0x16470): a short write ends the text with an error
void* put_on_stream(void* stream, const char* text, size_t n) {
    return stream_write(text, 1, n, static_cast<Stream*>(stream)) == n ? stream : nullptr;
}
}  // namespace

Stream* standard_input() { return &table().standard[0]; }
Stream* standard_output() { return &table().standard[1]; }
Stream* standard_error() { return &table().standard[2]; }

// 0x116a0
Stream* stream_open(const char* path, const char* mode) {
    Table& t = table();
    std::lock_guard hold(t.lock);
    // _Fofind (0x17f40): the first free place, or a closed standard stream (mode 0: a use after
    // its close, which marks it failed, keeps it from being taken)
    Stream* s = nullptr;
    for (Stream*& place : t.streams) {
        if (place && place->mode) continue;
        if (!place) {
            place = new (std::nothrow) Stream;
            if (place) place->mode = kAllocated;
        }
        s = place;
        break;
    }
    if (!s) {
        errno = 12;  // ENOMEM: too many streams, or no memory for one
        return nullptr;
    }
    const uint16_t bits = open_mode(mode);
    s->file = bits && path ? file_open(path, bits) : -1;
    if (s->file < 0) {
        release(s);
        if (!bits) errno = 22;  // EINVAL
        return nullptr;
    }
    s->mode = uint16_t((s->mode & kAllocated) | bits);
    return s;
}

// 0x10c30
int32_t stream_close(Stream* s) {
    if (!s) return -1;
    if (!(s->mode & (kReadable | kWritable)) || s->file < 0) {
        release(s);
        errno = 9;  // EBADF
        return -1;
    }
    const int32_t flushed = stream_flush(s);
    std::lock_guard hold(table().lock);
    free_buffer(s);
    int32_t closed = 0;
    if (!s->standard && !file_device::close(uint32_t(s->file))) {
        errno = 9;
        closed = -1;
    }
    release(s);
    return closed | flushed;
}

// 0x10e60
int32_t stream_flush(Stream* s) {
    if (!s) {
        Table& t = table();
        std::lock_guard hold(t.lock);
        int32_t result = 0;
        for (Stream* each : t.streams)
            if (each && stream_flush(each) < 0) result = -1;
        return result;
    }
    std::lock_guard hold(s->lock);
    if (!(s->mode & kWriting)) return 0;
    for (const uint8_t* at = s->buffer; at < s->next;) {
        const int64_t n = file_write(*s, at, size_t(s->next - at));
        if (n <= 0) {  // (what was not written is dropped)
            s->next = s->write_end = s->buffer;
            s->mode |= kFailed;
            return -1;
        }
        at += n;
    }
    s->next = s->write_end = s->buffer;
    s->mode &= uint16_t(~kWriting);
    return 0;
}

// 0x11c60
uint64_t stream_read(void* dst, uint64_t size, uint64_t count, Stream* s) {
    if (!size || !count) return 0;
    if (count > UINT64_MAX / size) {
        errno = 22;  // EINVAL
        return 0;
    }
    std::lock_guard hold(s->lock);
    const uint64_t total = size * count;
    auto* out = static_cast<uint8_t*>(dst);
    uint64_t left = total;
    while (left) {
        if (s->next >= s->read_end && prepare_read(*s) <= 0) break;
        const size_t n = size_t(std::min<uint64_t>(left, uint64_t(s->read_end - s->next)));
        std::memcpy(out, s->next, n);
        s->next += n;
        out += n;
        left -= n;
    }
    return (total - left) / size;
}

// 0x12250
uint64_t stream_write(const void* src, uint64_t size, uint64_t count, Stream* s) {
    const uint64_t total = size * count;
    if (!total) return 0;
    std::lock_guard hold(s->lock);
    const auto* in = static_cast<const uint8_t*>(src);
    uint64_t left = total, lost = 0;  // lost: taken into the buffer, then dropped by a failed flush
    while (left) {
        if (s->next >= s->write_end && prepare_write(*s) < 0) break;
        uint64_t run = left;
        bool line = false;
        if (s->mode & kLineBuffered) {  // up to the end of the first line, written at once
            if (const auto* end = static_cast<const uint8_t*>(std::memchr(in, '\n', size_t(left)))) {
                run = uint64_t(end + 1 - in);
                line = true;
            }
        }
        const uint64_t room = uint64_t(s->write_end - s->next);
        const size_t n = size_t(std::min(run, room));
        std::memcpy(s->next, in, n);
        s->next += n;
        in += n;
        left -= n;
        if (line && run <= room) {
            const uint64_t held = uint64_t(s->next - s->buffer);
            if (stream_flush(s)) {
                lost = held;
                break;
            }
        }
    }
    return (total - left - lost) / size;
}

// 0x11f60, 0x11fb0: _Fspos (0x183e0)
int32_t stream_seek(Stream* s, int64_t offset, int32_t whence) {
    std::lock_guard hold(s->lock);
    if (!(s->mode & (kReadable | kWritable)) || stream_flush(s)) return -1;
    if (whence < 0 || whence > 2) {
        errno = 22;  // EINVAL
        return -1;
    }
    if (whence == SEEK_CUR && (s->mode & kReading)) offset -= s->read_end - s->next;
    // (not asked of the file: a move by nothing, and the position -1)
    int64_t at = offset;
    if (whence == SEEK_SET ? offset != -1 : whence == SEEK_END || offset != 0) at = file_seek(*s, offset, whence);
    if (at == -1) return -1;
    if (s->mode & (kReading | kWriting)) s->reset(s->buffer);
    s->mode &= uint16_t(~(kReading | kWriting | kAtEnd));
    return 0;
}

// 0x12040, 0x12070: _Fgpos (0x17e30)
int64_t stream_tell(Stream* s) {
    std::lock_guard hold(s->lock);
    const int64_t at = file_seek(*s, 0, SEEK_CUR);
    if (!(s->mode & (kReadable | kWritable)) || at == -1) return -1;
    if (s->mode & kWriting) return at + (s->next - s->buffer);
    if (s->mode & kReading) return at - (s->read_end - s->next);
    return at;
}

// 0x10e00
int32_t stream_error(Stream* s) {
    if (!s) return 0;
    std::lock_guard hold(s->lock);
    return s->mode & kFailed;
}

// 0x11090
int32_t stream_get(Stream* s) {
    std::lock_guard hold(s->lock);
    if (s->next >= s->read_end && prepare_read(*s) <= 0) return -1;
    return *s->next++;
}

// 0x11980
int32_t stream_put_text(const char* text, Stream* s) {
    std::lock_guard hold(s->lock);
    while (*text) {
        if (s->next >= s->write_end && prepare_write(*s) < 0) return -1;
        const char* end = s->mode & kLineBuffered ? std::strrchr(text, '\n') : nullptr;  // the last line's end
        const size_t run = end ? size_t(end + 1 - text) : std::strlen(text);
        const size_t room = size_t(s->write_end - s->next);
        const size_t n = std::min(run, room);
        std::memcpy(s->next, text, n);
        s->next += n;
        text += n;
        if (end && run <= room && stream_flush(s)) return -1;
    }
    return 0;
}

// 0x16420
int32_t stream_format(Stream* s, const char* fmt, const SysvVaList* ap) {
    std::lock_guard hold(s->lock);
    return format(&put_on_stream, s, fmt, ap, false);
}

// 0x134e0
int32_t put_line(const char* text) {
    Stream* out = standard_output();
    std::lock_guard hold(out->lock);
    return stream_put_text(text, out) < 0 || put_byte('\n', *out) < 0 ? -1 : 0;
}

// 0x13320
void print_error(const char* prefix) {
    Stream* err = standard_error();
    if (prefix && *prefix) {
        stream_put_text(prefix, err);
        stream_put_text(": ", err);
    }
    char unknown[24];
    stream_put_text(error_text(errno, unknown), err);
    put_byte('\n', *err);
}

}  // namespace pc_libc

namespace {
using namespace pc_libc;

// printf and fprintf, entered with the game's own System V call: every argument register is a parameter, read back
// as a va_list of that call (as pc_libc_imports.cpp's snprintf).
struct RegSave {
    uint64_t gp[6];
    struct { double v; uint64_t pad; } fp[8];
};
static_assert(sizeof(RegSave) == 176);
// 0x13390: (fmt, ...)
D1_SYSV int32_t print(const char* fmt, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                      double x0, double x1, double x2, double x3, double x4, double x5, double x6, double x7) {
    RegSave r{{reinterpret_cast<uint64_t>(fmt), a1, a2, a3, a4, a5},
              {{x0, 0}, {x1, 0}, {x2, 0}, {x3, 0}, {x4, 0}, {x5, 0}, {x6, 0}, {x7, 0}}};
    const SysvVaList ap{8, 48, static_cast<uint8_t*>(__builtin_frame_address(0)) + 16, reinterpret_cast<uint8_t*>(&r)};
    return stream_format(standard_output(), fmt, &ap);
}
// 0x116f0: (stream, fmt, ...)
D1_SYSV int32_t print_on(Stream* s, const char* fmt, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                         double x0, double x1, double x2, double x3, double x4, double x5, double x6, double x7) {
    RegSave r{{reinterpret_cast<uint64_t>(s), reinterpret_cast<uint64_t>(fmt), a2, a3, a4, a5},
              {{x0, 0}, {x1, 0}, {x2, 0}, {x3, 0}, {x4, 0}, {x5, 0}, {x6, 0}, {x7, 0}}};
    const SysvVaList ap{16, 48, static_cast<uint8_t*>(__builtin_frame_address(0)) + 16, reinterpret_cast<uint8_t*>(&r)};
    return stream_format(s, fmt, &ap);
}
// 0x16650
int32_t print_list(const char* fmt, const SysvVaList* ap) { return stream_format(standard_output(), fmt, ap); }
// 0x12510
int32_t get_standard() { return stream_get(standard_input()); }

// std::cout and std::cerr. The executable takes their addresses once, for NP Toolkit's start parameters
// (00294bb0, at +8 and +0x10), and the toolkit reads neither (00f8fe10 -> 00f906f0 -> 00f96480 -> 00f95e30 takes
// its other fields); it imports no stream operation and inlines none. So the objects have the console's size and
// no stream behind them: the null vtable pointer, which every use of an ostream reads first, stops one at once.
struct UnusedStream {
    const void* vtable = nullptr;
    uint8_t rest[0x58] = {};
};
static_assert(sizeof(UnusedStream) == 0x60);
UnusedStream g_cout, g_cerr;

// ios_base::Init and _Winit (0x59f10 / 0x5a320, 0x5ce20 / 0x5cfd0): the executable has one of each in 83 source
// files, made by the static initialisers and destroyed at exit. The first made libc.prx's stream objects (above:
// nobody uses them); the last one destroyed flushes them, and with them standard output and error.
template <int kWhich> struct StreamUsers {
    static inline std::atomic<int32_t> count = 0;
    static void enter(void*) { ++count; }
    static void leave(void*) {
        if (--count) return;
        stream_flush(standard_output());
        stream_flush(standard_error());
    }
};
}  // namespace

void* native_stdio_import(const std::string& nid, bool is_object) {
    static const std::unordered_map<std::string, void*> functions{
        {nid_of("printf"), reinterpret_cast<void*>(&print)},
        {nid_of("fprintf"), reinterpret_cast<void*>(&print_on)},
        {nid_of("vfprintf"), guest_entry<&stream_format>()},
        {nid_of("vprintf"), guest_entry<&print_list>()},
        {nid_of("puts"), guest_entry<&put_line>()},
        {nid_of("fputs"), guest_entry<&stream_put_text>()},
        {nid_of("perror"), guest_entry<&print_error>()},
        {nid_of("fflush"), guest_entry<&stream_flush>()},
        {nid_of("fopen"), guest_entry<&stream_open>()},
        {nid_of("fclose"), guest_entry<&stream_close>()},
        {nid_of("fread"), guest_entry<&stream_read>()},
        {nid_of("fwrite"), guest_entry<&stream_write>()},
        {nid_of("fseek"), guest_entry<&stream_seek>()},
        {nid_of("fseeko"), guest_entry<&stream_seek>()},
        {nid_of("ftell"), guest_entry<&stream_tell>()},
        {nid_of("ftello"), guest_entry<&stream_tell>()},
        {nid_of("ferror"), guest_entry<&stream_error>()},
        {nid_of("fgetc"), guest_entry<&stream_get>()},
        {nid_of("getchar"), guest_entry<&get_standard>()},
        {nid_of("_ZNSt8ios_base4InitC1Ev"), guest_entry<&StreamUsers<0>::enter>()},
        {nid_of("_ZNSt8ios_base4InitD1Ev"), guest_entry<&StreamUsers<0>::leave>()},
        {nid_of("_ZNSt6_WinitC1Ev"), guest_entry<&StreamUsers<1>::enter>()},
        {nid_of("_ZNSt6_WinitD1Ev"), guest_entry<&StreamUsers<1>::leave>()},
    };
    static const std::unordered_map<std::string, void*> objects{
        {nid_of("_Stdin"), standard_input()},
        {nid_of("_Stdout"), standard_output()},
        {nid_of("_Stderr"), standard_error()},
        {nid_of("_ZSt4cout"), &g_cout},
        {nid_of("_ZSt4cerr"), &g_cerr},
    };
    const auto& entries = is_object ? objects : functions;
    const auto it = entries.find(nid);
    return it == entries.end() ? nullptr : it->second;
}
}  // namespace d1
