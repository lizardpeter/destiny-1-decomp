// DemonWare's web requests on the console's libSceHttp (include/external_libraries/demonware/http_wrapper.h). Verified by
// tests/replay/verify_http_wrapper.py. Names: records/names.tsv.
#include "external_libraries/demonware/http_wrapper.h"

#include <initializer_list>

namespace d1::demonware {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
template <uint64_t kVa, class... A>
int32_t console(A... a) { return call<D1_GAME_ABI int32_t(A...)>(kVa)(a...); }

void take_lock(void** lock) { call<D1_GAME_ABI void(void**)>(0x01229780)(lock); }
void leave_lock(void** lock) { call<D1_GAME_ABI void(void**)>(0x01229790)(lock); }
int64_t library(ConsoleHttp* c) { return call<D1_GAME_ABI int64_t(ConsoleHttp*)>(0x01231000)(c); }  // the console library's number
void release(ConsoleHttp* c) {
    if (c && __atomic_fetch_sub(&c->users, 1, __ATOMIC_SEQ_CST) == 1) reinterpret_cast<D1_GAME_ABI void (*)(ConsoleHttp*)>(c->calls[1])(c);
}

// DemonWare's log.
enum LogKind : int32_t { kInfo = 0, kMessage = 1, kWarning = 2, kError = 3 };
template <class... A>
void say(LogKind kind, const char* function, uint32_t line, const char* text, A... values) {
    static constexpr const char* kKinds[] = {"info/", "message/", "warn/", "err/"};
    call<D1_GAME_ABI void(int32_t, const char*, const char*, const char*, const char*, uint32_t, const char*, ...)>(0x0123f1b0)(
        kind, kKinds[kind], "bdHTTPWrapper", R"(D:\bungie\external_libraries\DemonWare\48\bdLobby\bdHTTPWrapper\bdHTTPWrapper-ps4.cpp)", function, line, text,
        values...);
}
template <class... A>
void write_text(char* to, uint32_t room, const char* format, A... values) {
    call<D1_GAME_ABI int32_t(char*, uint32_t, const char*, ...)>(0x01228070)(to, room, format, values...);
}

int32_t add_header(HttpWrapper* w, const char* name, const char* value) {  // sceHttpAddRequestHeader, in place of one there
    return console<0x012ac230, int32_t, const char*, const char*, int32_t>(w->request, name, value, 0);
}
void remove_header(HttpWrapper* w, const char* name) { console<0x012ac240, int32_t, const char*>(w->request, name); }  // sceHttpRemoveRequestHeader
int32_t set_size(HttpWrapper* w, int32_t size) { return console<0x012ac1f0, int32_t, int64_t>(w->request, size); }     // sceHttpSetRequestContentLength
int32_t send(HttpWrapper* w, const void* data, uint32_t size) {  // sceHttpSendRequest
    return console<0x012ac250, int32_t, const void*, uint64_t>(w->request, data, size);
}
int32_t get_code(HttpWrapper* w) { return console<0x012ac260, int32_t, uint32_t*>(w->request, &w->code); }  // sceHttpGetStatusCode
int32_t read(HttpWrapper* w, void* to, uint64_t room) { return console<0x012ac270, int32_t, void*, uint64_t>(w->request, to, room); }  // sceHttpReadData

bool start(HttpWrapper* w, HttpOperation operation) { return call<D1_GAME_ABI uint8_t(HttpWrapper*, int32_t)>(0x0122c680)(w, operation); }  // startAsyncOperation

void abort_request(HttpWrapper* w) {
    w->cancelled = 1;
    take_lock(&w->request_lock);
    if (w->request) {
        if (const int32_t e = console<0x012ac1d0, int32_t>(w->request))  // sceHttpAbortRequest
            say(kWarning, "abortOperation", 0x93, "Potential error aborting HTTP transaction, error: [0x%08X]", e);
    }
    leave_lock(&w->request_lock);
}
void delete_settings(HttpWrapper* w) {
    if (w->settings <= 0) return;
    console<0x012ac190, int32_t>(w->settings);  // sceHttpDeleteTemplate
    w->settings = 0;
}

struct Watch {  // DemonWare's stop watch
    uint64_t since;
    Watch() { step(0x012a3a30), step(0x012a3a40), step(0x012a3a50); }
    void step(uint64_t va) { call<D1_GAME_ABI void(Watch*)>(va)(this); }
    float seconds() { return call<D1_GAME_ABI float(Watch*)>(0x012a3a70)(this); }
};
constexpr const char kPerform[] = "performOperation";
bool taken(uint32_t code) { return (code & ~1u) == 200; }
}  // namespace

D1_GAME_ABI void http_init(HttpWrapper* w) {
    if (w->ready) call<D1_GAME_ABI void(HttpWrapper*)>(0x0122d140)(w);
    if (!w->console) {
        ConsoleHttp* made;
        call<D1_GAME_ABI ConsoleHttp**(ConsoleHttp**)>(0x01230de0)(&made);
        release(w->console);
        w->console = made;
        if (made) __atomic_add_fetch(&made->users, 1, __ATOMIC_SEQ_CST);
        release(made);
        if (library(w->console) < 0) return say(kError, "init", 0x54, "HTTP Context Uninitialized");
    }
    delete_settings(w);
    w->settings = console<0x012ac1a0, int32_t, const char*, int32_t, int32_t>(int32_t(library(w->console)), "sce-ps4", 2, 1);  // sceHttpCreateTemplate: HTTP 1.1
    if (w->settings < 0) {
        w->state = kHttpFailed;
        say(kError, "init", 99, "Failed to create template, error code: [0x%08X]", w->settings);
    }
    if (const int32_t e = console<0x012aafb0, int32_t, void*, HttpWrapper*>(w->settings, &image_global<uint8_t>(0x0122d270), w); e < 0)  // sceHttpsSetSslCallback: sslCallback
        say(kError, "init", 0x69, "Unable to set ssl callback: [0x%08X]", e);
    if (const int32_t e = console<0x012ac1b0, int32_t, uint32_t>(w->settings, 20'000'000); e < 0)  // sceHttpSetConnectTimeOut
        say(kError, "init", 0x6f, "Failed to set HTTP connection timout: [0x%08X]", e);
    if (const int32_t e = console<0x012ac1c0, int32_t, int32_t>(w->settings, 3); e < 0)  // sceHttpSetResolveRetry
        say(kError, "init", 0x75, "Failed to set HTTP resolve retry limit: [0x%08X]", e);
    w->ready = 1;
}
D1_FAITHFUL(0122ce20, http_init);

D1_GAME_ABI void http_shutdown(HttpWrapper* w) {
    abort_request(w);
    call<D1_GAME_ABI void(HttpWrapper*)>(0x0122c610)(w);  // ends its thread
    delete_settings(w);
    w->ready = 0;
}
D1_FAITHFUL(0122d140, http_shutdown);

D1_GAME_ABI void http_abort(HttpWrapper* w) { abort_request(w); }
D1_FAITHFUL(0122d410, http_abort);

D1_GAME_ABI uint8_t http_parse_uri(HttpWrapper* w, const char* url) {
    uint64_t need;
    const auto parse = [&](ConsoleUri* to, char* room, uint64_t* wanted, uint64_t size) {  // sceHttpUriParse
        return console<0x012ac200, ConsoleUri*, const char*, char*, uint64_t*, uint64_t>(to, url, room, wanted, size);
    };
    if (const int32_t e = parse(nullptr, nullptr, &need, 0); e < 0) {
        w->state = kHttpFailed;
        say(kError, "parseURI", 0xc7, "Failed to parse URL %s, error code %x", url, e);
    } else {
        w->uri_text = call<D1_GAME_ABI char*(uint64_t)>(0x01224590)(need);
        const int32_t e2 = parse(&w->uri, w->uri_text, nullptr, need);
        if (e2 >= 0) {
            say(kMessage, "parseURI", 0xda, "Beginning HTTP operation to [%s]", url);
            return 1;
        }
        say(kError, "parseURI", 0xd3, "Failed to parse URL [%s], error code: [0x%08X]", url, e2);
    }
    if (w->uri_text) {
        call<D1_GAME_ABI void(void*)>(0x012245c0)(w->uri_text);
        w->uri_text = nullptr;
    }
    return 0;
}
D1_FAITHFUL(0122d560, http_parse_uri);

D1_GAME_ABI uint8_t http_set_connection_and_request(HttpWrapper* w, const char* method) {
    const auto fail = [&](uint32_t line, const char* text, int32_t e) {
        w->state = kHttpFailed;
        say(kError, "setConnectionAndRequest", line, text, e);
        return false;
    };
    const auto make = [&] {
        w->connection = console<0x012ac210, int32_t, const char*, const char*, uint16_t, int32_t>(w->settings, w->uri.host, w->uri.scheme, w->uri.port, 0);  // sceHttpCreateConnection
        if (w->connection < 0) return fail(0xf0, "Failed to create connection, errorCode: [0x%08X]", w->connection);
        char path[512];  // (a longer one is cut off)
        uint32_t size = 0;
        for (const char* from : {w->uri.path, w->uri.query})
            while (*from && size < sizeof path - 1) path[size++] = *from++;
        path[size] = 0;
        w->request = console<0x012ac220, int32_t, const char*, const char*, uint64_t>(w->connection, method, path, 0);  // sceHttpCreateRequest2
        return w->request >= 0 || fail(0xfe, "Failed to create request, errorCode: [0x%08X]", w->request);
    };
    const bool good = make();
    if (w->uri_text) {
        call<D1_GAME_ABI void(void*)>(0x012245c0)(w->uri_text);
        w->uri_text = nullptr;
    }
    return good;
}
D1_FAITHFUL(0122d6e0, http_set_connection_and_request);

D1_GAME_ABI uint8_t http_set_request_headers(HttpWrapper* w, uint64_t transaction, const char* checksum, uint32_t first, uint32_t last,
                                             const char* destination) {
    constexpr const char kHere[] = "setRequestHeaders";
    const auto general = [&] {
        char number[25];
        write_text(number, sizeof number, "%llu", transaction);
        if (const int32_t e = add_header(w, "X-TransactionID", number); e < 0) {
            say(kError, kHere, 0x115, "Failed to set header X-TransactionID to %llu, error code [0x%08X]", transaction, e);
            return false;
        }
        if (!checksum) {
            remove_header(w, "X-Checksum");
        } else if (const int32_t e = add_header(w, "X-Checksum", checksum); e < 0) {
            say(kError, kHere, 0x120, "Failed to set header X-Checksum to [%s], error code [0x%08X]", checksum, e);
            return false;
        }
        if (!first && !last) {
            remove_header(w, "range");
            return true;
        }
        char range[50];
        if (last) write_text(range, sizeof range, "bytes=%u-%u", first, last);
        else write_text(range, sizeof range, "bytes=%u-", first);
        const int32_t e = add_header(w, "range", range);
        if (e < 0) say(kError, kHere, 0x13c, "Failed to set header 'range' to [%u-%u], error code: [0x%08X]", first, last, e);
        return e >= 0;
    };
    bool good = general();
    if (!destination) {
        remove_header(w, "Destination");
        return good;
    }
    int32_t e = add_header(w, "Destination", destination);
    say(kWarning, kHere, 0x149, "set destination: %s", destination);
    if (e < 0) {
        say(kError, kHere, 0x14c, "Failed to set header Destination to [%s], error code: [0x%08X]", destination, e);
        good = false;
    }
    e = add_header(w, "Overwrite", "T");
    say(kWarning, kHere, 0x151, "set Overwrite: T");
    if (e < 0) {
        say(kError, kHere, 0x154, "Failed to set header Overwrite to T, error code: [0x%08X]", e);
        good = false;
    }
    return good;
}
D1_FAITHFUL(0122d8d0, http_set_request_headers);

D1_GAME_ABI int32_t http_start_upload(HttpWrapper* w, const char* url, uint8_t* data, HttpBytes* from, int32_t size, uint64_t transaction,
                                      const char* checksum) {
    w->download = nullptr;
    w->data = data, w->size = uint32_t(size), w->upload = from;
    w->code = 0, w->fault = kFaultNone, w->cancelled = 0;
    w->state = kHttpStarting;
    if (call<D1_GAME_ABI uint8_t(HttpWrapper*, const char*)>(0x0122d560)(w, url) &&
        call<D1_GAME_ABI uint8_t(HttpWrapper*, const char*)>(0x0122d6e0)(w, "PUT") &&
        call<D1_GAME_ABI uint8_t(HttpWrapper*, uint64_t, const char*, uint32_t, uint32_t, const char*)>(0x0122d8d0)(w, transaction, checksum, 0, 0, nullptr)) {
        w->data = data, w->size = uint32_t(size), w->upload = from;
        w->in_pieces = from && !size;
        const int32_t e = w->in_pieces ? console<0x012ac1e0, int32_t, int32_t>(w->request, 1) : set_size(w, size);  // sceHttpSetChunkedTransferEnabled
        if (e < 0) {
            w->state = kHttpFailed;
            say(kError, "setRequestContent", 0xb7, "Failed to set content length or transfer encoding, errorCode = %x", e);
        } else {
            start(w, kHttpUpload);
        }
    }
    return w->state;
}
D1_FAITHFUL(0122dcf0, http_start_upload);

D1_GAME_ABI int32_t http_start_post(HttpWrapper* w, const char* url, uint8_t* data, int32_t size, uint8_t* answer, uint32_t answer_size,
                                    const char* type, uint64_t transaction) {
    w->download = w->upload = nullptr;
    w->data = data, w->size = uint32_t(size);
    w->code = 0, w->fault = kFaultNone, w->cancelled = 0;
    w->answer = answer, w->answer_size = answer_size;
    w->state = kHttpStarting;
    if (!call<D1_GAME_ABI uint8_t(HttpWrapper*, const char*)>(0x0122d560)(w, url) ||
        !call<D1_GAME_ABI uint8_t(HttpWrapper*, const char*)>(0x0122d6e0)(w, "POST"))
        return w->state;
    if (const int32_t e = set_size(w, size); e < 0) {
        w->state = kHttpFailed;
        say(kError, "startPost", 0x1e3, "Failed to set content length, errorCode: [0x%08X]", e);
    } else if (const int32_t e2 = add_header(w, "Content-Type", type); e2 < 0) {
        say(kError, "startPost", 0x1ed, "Failed to set header for Content-Type, error code: [0x%08X]", e2);
    } else if (call<D1_GAME_ABI uint8_t(HttpWrapper*, uint64_t, const char*, uint32_t, uint32_t, const char*)>(0x0122d8d0)(w, transaction, nullptr, 0, 0, nullptr)) {
        start(w, kHttpPost);
    }
    return w->state;
}
D1_FAITHFUL(0122df50, http_start_post);

namespace {
bool perform_upload(HttpWrapper* w, Watch& watch) {
    uint32_t left = w->size, sent = 0;
    int32_t e = 0;
    bool good = true, done = false;
    while (good && !done) {
        if (w->upload) {
            const int32_t size = w->upload->take(w->piece, w->piece_size, w->moved);
            if (size || w->in_pieces) e = send(w, w->piece, uint32_t(size));
            if (!e) {
                w->moved += uint32_t(size), sent += uint32_t(size);
            } else {
                if (e == int32_t(0x80431066)) say(kInfo, kPerform, 0x24e, "Chunked Transfer may not be enabled.");
                say(kWarning, kPerform, 0x250, "Failed to send HTTP request: error: [0x%X]", e);
                good = false;
            }
            done = !size;
        } else {
            const uint32_t size = left < 0x2800 ? left : 0x2800;
            e = send(w, w->data + sent, size);
            if (!e) {
                sent += size, left -= size;
                w->moved = sent;
                done = !left;
            } else {
                say(kWarning, kPerform, 0x267, "Failed to send HTTP request: error [0x%08X]", e);
                good = false;
            }
        }
        const float seconds = watch.seconds();
        if (seconds > 1.0f) w->speed = float(sent) / seconds;
        if (w->cancelled) good = false;
        if (!w->talkative) continue;
        if (done) say(kInfo, kPerform, 0x287, "Upload complete [%u] total bytes ([%.2f] B/sec)", w->moved, double(w->speed));
        else if (w->speed > 0.0f) say(kInfo, kPerform, 0x28b, "Sent [%i] bytes in [%.2f] seconds ([%.2f] B/sec)", sent, double(seconds), double(w->speed));
        else say(kInfo, kPerform, 0x28f, "Sent [%i] bytes in [%.2f] seconds", sent, double(seconds));
    }
    if (!good) return false;
    if (e = get_code(w); e < 0) {
        say(kError, kPerform, 0x299, "Failed to get HTTP status code: [0x%08X]", e);
        good = false;
    }
    const uint32_t code = w->code;
    const double seconds = double(watch.seconds());
    if (!taken(code)) {
        say(kMessage, kPerform, 0x2a7, "Got unexpected status code [%i]. Elapsed time is [%.2f]", code, seconds);
        return false;
    }
    say(kMessage, kPerform, 0x2a1, "Got expected status code. Elapsed time is [%.2f]", seconds);
    const uint32_t moved = w->moved;
    w->speed = float(moved) / watch.seconds();
    if (!good) return false;
    if (e = read(w, w->reply, sizeof w->reply); e < 0) {
        say(kError, kPerform, 0x2b2, "Failed to get HTTP response [0x%08X]", e);
        good = false;
    }
    say(kInfo, kPerform, 0x2b6, "Got response. Elapsed time is [%.2f]", double(watch.seconds()));
    return good;
}

bool perform_download(HttpWrapper* w, Watch& watch) {
    int32_t e = send(w, nullptr, 0);
    if (e < 0) {
        say(kError, kPerform, 0x2c2, "Failed to send HTTP DOWNLOAD request: [0x%08X]", e);
        return false;
    }
    if (e = get_code(w); e < 0) say(kError, kPerform, 0x2cc, "Failed to get HTTP response: [0x%08X]", e);
    if (w->code - 200 >= 100) {
        say(kError, kPerform, 0x2d4, "File not found: [%d]", w->code);
        return false;
    }
    if (e < 0) return false;
    uint64_t size = 0;
    int32_t unknown;
    bool good = true;
    if (console<0x012ac280, int32_t, int32_t*, uint64_t*>(w->request, &unknown, &size) < 0) {  // sceHttpGetResponseContentLength
        if (unknown) size = 0;
        good = false;
    }
    if (!w->download && size > w->size) {
        say(kError, kPerform, 0x2eb, "Not enough buffer space to download content");
        good = false;
    }
    if (!good || !size) return good;
    w->moved = 0;
    do {
        int32_t got;
        if (w->download) {
            got = read(w, w->piece, w->piece_size);
            say(kInfo, kPerform, 0x2fe, "Handled [%u] bytes in handleDownload", w->download->give(w->piece, got < 0 ? 0 : uint32_t(got)));
        } else {
            got = read(w, w->data + w->moved, size - w->moved);
        }
        if (got < 0) {
            good = false;
        } else {
            w->moved += uint32_t(got);
            const float seconds = watch.seconds();
            w->speed = seconds > 0.25f ? float(w->moved) / seconds : 0.0f;
        }
        if (w->cancelled) good = false;
    } while (good && w->moved < size);
    return good;
}

bool perform_delete(HttpWrapper* w) {
    int32_t e = send(w, nullptr, 0);
    if (e < 0) {
        say(kError, kPerform, 0x31f, "Failed to send HTTP DELETE request: [0x%08X]", e);
        return false;
    }
    if (e = get_code(w); e < 0) say(kError, kPerform, 0x329, "Failed to get HTTP response: [%d]", e);
    if (w->code == 204) return e >= 0;
    say(kError, kPerform, 0x330, "File not found: [%d]", w->code);
    return false;
}

bool perform_copy(HttpWrapper* w) {
    int32_t e = send(w, nullptr, 0);
    if (e < 0) {
        say(kError, kPerform, 0x33d, "Failed to send HTTP COPY request: [0x%08X]", e);
        return false;
    }
    e = get_code(w);
    say(kInfo, kPerform, 0x345, "HTTP error code is %d", w->code);
    if (e < 0) {
        say(kError, kPerform, 0x348, "Failed to get HTTP response: [%d]", e);
        return false;
    }
    say(kMessage, kPerform, 0x34d, "Copy operation complete with HTTP code: [%d]", w->code);
    return w->code - 200 < 100;
}

bool perform_post(HttpWrapper* w, Watch& watch) {
    const uint32_t size = w->size;
    int32_t e = send(w, w->data, size);
    bool good = e >= 0;
    if (good) {
        w->moved += size;
    } else if (e == int32_t(0x8041012f)) {
        say(kError, kPerform, 0x35f, "Value of specified address family is not supported by socket protocol family");
    } else if (e == int32_t(0x8041013d)) {
        say(kError, kPerform, 0x363, "Connection request was denied");
    } else if (e == int32_t(0x80436007) || e == int32_t(0x80436009)) {
        say(kError, kPerform, 0x367, "DNS Host lookup failed");
        w->fault = kFaultNoHost;
    } else {
        say(kError, kPerform, 0x36c, "Failed to send HTTP POST request: [0x%08X]", e);
        call<D1_GAME_ABI void(HttpWrapper*, int32_t)>(0x0122f1c0)(w, e);  // logSonyHTTPErrorCode
    }
    if (const float seconds = watch.seconds(); seconds > 1.0f) w->speed = float(good ? size : 0) / seconds;
    if (!good || w->cancelled) return false;
    if (e = get_code(w); e < 0) {
        say(kError, kPerform, 0x386, "Failed to get HTTP status code: [0x%08X]", e);
        good = false;
    }
    const uint32_t code = w->code;
    const double seconds = double(watch.seconds());
    if (!taken(code)) {
        say(kMessage, kPerform, 0x394, "Got unexpected status code [%d] Elapsed time is [%.2f]", code, seconds);
        return false;
    }
    say(kMessage, kPerform, 0x38e, "Got expected status code. Elapsed time is [%.2f]", seconds);
    const uint32_t moved = w->moved;
    w->speed = float(moved) / watch.seconds();
    if (!good) return false;
    int32_t got = read(w, w->answer, w->answer_size);
    if (got < 0) {
        say(kError, kPerform, 0x39f, "Failed to get HTTP response: [0x%08X]", got);
        good = false;
        got = int32_t(w->moved);
    } else {
        w->moved = uint32_t(got);
    }
    say(kInfo, kPerform, 0x3a7, "Got [%d] bytes in response. Elapsed time is [%.2f]", got, double(watch.seconds()));
    return good;
}
}  // namespace

D1_GAME_ABI void http_perform_operation(HttpWrapper* w) {
    Watch watch;
    w->moved = 0, w->speed = 0;
    bool good = true;
    switch (w->operation) {
    case kHttpUpload: good = perform_upload(w, watch); break;
    case kHttpDownload: good = perform_download(w, watch); break;
    case kHttpDelete: good = perform_delete(w); break;
    case kHttpCopy: good = perform_copy(w); break;
    case kHttpPost: good = perform_post(w, watch); break;
    default: say(kWarning, kPerform, 0x3ad, "Illegal HTTP operation: [%d]", w->operation);
    }
    take_lock(&w->request_lock);
    if (w->request > 0) {
        console<0x012ac290, int32_t>(w->request);  // sceHttpDeleteRequest
        w->request = 0;
        w->size = 0, w->data = nullptr;
    }
    if (w->connection > 0) {
        console<0x012ac2a0, int32_t>(w->connection);  // sceHttpDeleteConnection
        w->connection = 0;
    }
    leave_lock(&w->request_lock);
    if (good && w->state == kHttpRunning) w->state = kHttpDone;
    else if (w->state != kHttpDone) w->state = kHttpFailed;
    say(kMessage, kPerform, 0x3cb, "HTTP operation complete. Elapsed time is [%.2f]", double(watch.seconds()));
}
D1_FAITHFUL(0122e140, http_perform_operation);

}  // namespace d1::demonware
