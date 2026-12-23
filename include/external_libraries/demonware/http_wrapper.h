// DemonWare's web requests: what its bdHTTPWrapper asks of the platform (bdHTTPWrapper-ps4.cpp). One object carries one request
// at a time: a start function makes it and wakes the object's own thread, which sends it, takes the answer and leaves the
// result in the object. DemonWare's sign-in uses it, and the engine's "_DW HTTP Processor" (engine/platform/web_worker.h),
// through which the sign-on, the content manifest and all downloads go. On the PC (P0109) the request is the PC's
// (native/src/pc_http.h). Function names are DemonWare's own where its messages give them (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::demonware {

enum HttpState : int32_t { kHttpIdle = 0, kHttpRunning = 1, kHttpDone = 2, kHttpFailed = 3, kHttpStarting = 5 };
enum HttpOperation : int32_t { kHttpUpload = 1, kHttpDownload = 2, kHttpDelete = 3, kHttpCopy = 4, kHttpPost = 6 };
enum HttpFault : int32_t { kFaultNone = 0, kFaultCertificate = 1, kFaultNoHost = 2 };  // what the sign-in tells apart

// Where the bytes of an upload come from, or those of a download go to.
struct HttpBytes {
    struct Calls {
        void* end;
        void* free;
        void* move;
    };
    const Calls* calls;
    // the bytes from `offset` on, at most `room`: how many, 0 at the end
    int32_t take(void* to, uint32_t room, uint32_t offset) {
        return reinterpret_cast<D1_GAME_ABI int32_t (*)(HttpBytes*, void*, uint32_t, uint32_t)>(calls->move)(this, to, room, offset);
    }
    int32_t give(const void* from, uint32_t size) {
        return reinterpret_cast<D1_GAME_ABI int32_t (*)(HttpBytes*, const void*, uint32_t)>(calls->move)(this, from, size);
    }
};

struct ConsoleUri {  // SceHttpUriElement
    uint8_t opaque;
    uint8_t unknown_1[7];
    char *scheme, *user, *password, *host, *path, *query, *fragment;
    uint16_t port;
    uint8_t reserved[14];
};
static_assert(sizeof(ConsoleUri) == 0x50);

struct ConsoleHttp {  // bdSCEHTTPLibWrapper's shared handle: vtable, count, the library's object
    void* const* calls;
    int32_t users;
};

struct HttpWork;  // the PC's request (enhanced/)

struct HttpWrapper {
    void* const* calls;  // +0x00
    uint8_t unknown_8;
    uint8_t ready;     // +0x09
    uint8_t stopping;  // +0x0a: its thread is to end
    uint8_t unknown_b[5];
    void* lock;          // +0x10
    void* wake;          // +0x18: a semaphore
    void* thread;        // +0x20
    int32_t state;       // +0x28: HttpState
    int32_t operation;   // +0x2c: HttpOperation; 0 when its thread has nothing to do
    ConsoleHttp* console;  // +0x30: null on the PC
    union {
        struct {
            int32_t settings, connection;  // +0x38, +0x3c: the console library's numbers
        };
        HttpWork* work;  // on the PC
    };
    int32_t request;  // +0x40: the console library's number; on the PC 1. Its thread does nothing while it is 0
    uint32_t unknown_44;
    ConsoleUri uri;       // +0x48: not used on the PC
    char* uri_text;       // +0x98
    uint8_t cancelled;    // +0xa0
    uint8_t unknown_a1[7];
    void* request_lock;   // +0xa8: who aborts the request, and its end
    uint8_t* data;        // +0xb0: what is sent, or where a download goes
    uint32_t size;        // +0xb8
    uint32_t moved;       // +0xbc: bytes so far
    float speed;          // +0xc0: bytes a second
    uint32_t unknown_c4;
    uint8_t* piece;       // +0xc8: 8 KB that pass between the network and the two below
    uint32_t piece_size;  // +0xd0
    uint32_t unknown_d4;
    HttpBytes* download;  // +0xd8
    HttpBytes* upload;    // +0xe0
    uint8_t in_pieces;    // +0xe8: the upload's size is not known
    uint8_t unknown_e9[7];
    uint8_t* answer;       // +0xf0: a post's
    uint32_t answer_size;  // +0xf8
    uint8_t reply[0x400];  // +0xfc: an upload's
    uint32_t code;         // +0x4fc: the server's status
    int32_t fault;         // +0x500: HttpFault
    uint8_t unknown_504;
    uint8_t talkative;  // +0x505: an upload's progress goes to the log
    uint8_t unknown_506[2];
};
static_assert(offsetof(HttpWrapper, request) == 0x40 && offsetof(HttpWrapper, uri_text) == 0x98 && offsetof(HttpWrapper, data) == 0xb0 &&
              offsetof(HttpWrapper, upload) == 0xe0 && offsetof(HttpWrapper, answer) == 0xf0 && offsetof(HttpWrapper, code) == 0x4fc &&
              sizeof(HttpWrapper) == 0x508);

D1_GAME_ABI void http_init(HttpWrapper* w);                              // 0122ce20
D1_GAME_ABI void http_shutdown(HttpWrapper* w);                          // 0122d140: ends its thread
D1_GAME_ABI void http_abort(HttpWrapper* w);                             // 0122d410: from any thread
D1_GAME_ABI uint8_t http_parse_uri(HttpWrapper* w, const char* url);     // 0122d560
D1_GAME_ABI uint8_t http_set_connection_and_request(HttpWrapper* w, const char* method);  // 0122d6e0
D1_GAME_ABI uint8_t http_set_request_headers(HttpWrapper* w, uint64_t transaction, const char* checksum, uint32_t first, uint32_t last,
                                             const char* destination);  // 0122d8d0: bytes first..last (0: to the end)
D1_GAME_ABI int32_t http_start_upload(HttpWrapper* w, const char* url, uint8_t* data, HttpBytes* from, int32_t size, uint64_t transaction,
                                      const char* checksum);  // 0122dcf0
D1_GAME_ABI int32_t http_start_post(HttpWrapper* w, const char* url, uint8_t* data, int32_t size, uint8_t* answer, uint32_t answer_size,
                                    const char* type, uint64_t transaction);  // 0122df50
D1_GAME_ABI void http_perform_operation(HttpWrapper* w);  // 0122e140: on its thread

}  // namespace d1::demonware
