// P0109: DemonWare's web requests are the PC's (native/src/pc_http.h), sent to the port's backend without encryption: no console
// library, no memory pool, certificates or numbers for them. The object's own thread still does the waiting, so the start
// functions return at once, and an abort from another thread ends a request that is under way, which it did not before. What
// goes wrong is in the port's log, not DemonWare's.
#include "external_libraries/demonware/http_wrapper.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>

#include "port.h"
#include "pc_http.h"

namespace d1::demonware {

// A request and who holds it: the object, until the next one is made or it ends, and its thread while that works on it.
struct HttpWork {
    pc::HttpRequest request;
    int users = 1;  // (under the object's lock)
};

namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }

struct Locked {
    HttpWrapper* w;
    explicit Locked(HttpWrapper* of) : w(of) { call<D1_GAME_ABI void(void**)>(0x01229780)(&w->request_lock); }
    ~Locked() { call<D1_GAME_ABI void(void**)>(0x01229790)(&w->request_lock); }
};
void let_go(HttpWork* work) {
    if (work && --work->users == 0) delete work;
}
void replace(HttpWrapper* w, HttpWork* with) {
    const Locked lock(w);
    if (w->work) w->work->request.stop();
    let_go(w->work);
    w->work = with;
}
void abort_request(HttpWrapper* w) {
    __atomic_store_n(&w->cancelled, 1, __ATOMIC_RELAXED);
    const Locked lock(w);
    if (w->work) w->work->request.stop();
}
bool cancelled(HttpWrapper* w) { return __atomic_load_n(&w->cancelled, __ATOMIC_RELAXED); }
void start(HttpWrapper* w, HttpOperation operation) { call<D1_GAME_ABI uint8_t(HttpWrapper*, int32_t)>(0x0122c680)(w, operation); }  // startAsyncOperation

// How far it is and how fast, which the game shows while it runs.
struct Progress {
    HttpWrapper* w;
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    void moved(uint32_t bytes, float after_seconds) {
        __atomic_store_n(&w->moved, bytes, __ATOMIC_RELAXED);
        const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - since).count();
        if (seconds > after_seconds) w->speed = float(bytes) / seconds;
    }
};
constexpr uint32_t kSendAtOnce = 0x2800;

// The answer's status, when it is one of a request that was done.
bool answered(HttpWrapper* w, pc::HttpRequest& r, uint32_t from, uint32_t to) {
    if (!r.receive()) return false;
    w->code = uint32_t(r.status());
    return w->code >= from && w->code <= to;
}

bool upload(HttpWrapper* w, pc::HttpRequest& r, Progress& progress) {
    uint32_t sent = 0;
    for (;;) {
        const uint8_t* from = w->data + sent;
        uint32_t size = std::min(w->size - sent, kSendAtOnce);
        if (w->upload) {
            const int32_t took = w->upload->take(w->piece, w->piece_size, sent);
            if (uint32_t(took) > w->piece_size) return false;  // (or less than none)
            from = w->piece, size = uint32_t(took);
        }
        if (!size) break;
        if (cancelled(w) || !r.send(from, size)) return false;
        progress.moved(sent += size, 1.0f);
    }
    return answered(w, r, 200, 201) && r.read_full(w->reply, sizeof w->reply) >= 0;
}

bool download(HttpWrapper* w, pc::HttpRequest& r, Progress& progress) {
    if (!answered(w, r, 200, 299)) return false;
    uint64_t size;
    if (!w->download && r.answer_size(size) && size > w->size) {
        log("http: %s: %llu bytes, and there is room for %u", r.address().path.c_str(), static_cast<unsigned long long>(size), w->size);
        return false;
    }
    for (uint32_t have = 0;;) {
        if (cancelled(w)) return false;
        uint8_t past;  // (where there is no more room, there must be no more bytes)
        const bool full = !w->download && have == w->size;
        uint8_t* const to = w->download ? w->piece : full ? &past : w->data + have;
        const int64_t got = w->download ? r.read_full(to, w->piece_size) : r.read(to, full ? 1 : w->size - have);
        if (got <= 0) return got == 0;
        if (full) return false;
        if (w->download) w->download->give(w->piece, uint32_t(got));
        progress.moved(have += uint32_t(got), 0.25f);
    }
}

bool post(HttpWrapper* w, pc::HttpRequest& r, Progress& progress) {
    if (!r.send(w->data, w->size)) {
        if (r.failure() == pc::HttpFailure::no_host) w->fault = kFaultNoHost;
        return false;
    }
    progress.moved(w->size, 1.0f);
    if (cancelled(w) || !answered(w, r, 200, 201)) return false;
    const int64_t got = r.read_full(w->answer, w->answer_size);
    if (got < 0) return false;
    w->moved = uint32_t(got);  // (how its reader knows the answer's size)
    return true;
}

bool perform(HttpWrapper* w, pc::HttpRequest& r) {
    Progress progress{w};
    switch (w->operation) {
    case kHttpUpload: return upload(w, r, progress);
    case kHttpDownload: return download(w, r, progress);
    case kHttpDelete: return answered(w, r, 204, 204);
    case kHttpCopy: return answered(w, r, 200, 299);
    case kHttpPost: return post(w, r, progress);
    default: return false;
    }
}
}  // namespace

D1_GAME_ABI void http_shutdown_enhanced(HttpWrapper* w) {
    abort_request(w);
    call<D1_GAME_ABI void(HttpWrapper*)>(0x0122c610)(w);  // ends its thread
    replace(w, nullptr);
    w->request = 0;
    w->ready = 0;
}
D1_ENHANCED(0122d140, http_shutdown_enhanced);

D1_GAME_ABI void http_init_enhanced(HttpWrapper* w) {
    if (w->ready) http_shutdown_enhanced(w);
    w->ready = 1;
}
D1_ENHANCED(0122ce20, http_init_enhanced);

D1_GAME_ABI void http_abort_enhanced(HttpWrapper* w) { abort_request(w); }
D1_ENHANCED(0122d410, http_abort_enhanced);

D1_GAME_ABI uint8_t http_parse_uri_enhanced(HttpWrapper* w, const char* url) {
    pc::HttpAddress to;
    if (!pc::http_address(url, to)) {
        w->state = kHttpFailed;
        log("http: '%s' is no address", url ? url : "");
        return 0;
    }
    replace(w, new HttpWork{pc::HttpRequest(std::move(to))});
    return 1;
}
D1_ENHANCED(0122d560, http_parse_uri_enhanced);

D1_GAME_ABI uint8_t http_set_connection_and_request_enhanced(HttpWrapper* w, const char* method) {
    w->work->request.set_method(method);
    w->request = 1;
    return 1;
}
D1_ENHANCED(0122d6e0, http_set_connection_and_request_enhanced);

D1_GAME_ABI uint8_t http_set_request_headers_enhanced(HttpWrapper* w, uint64_t transaction, const char* checksum, uint32_t first, uint32_t last,
                                                      const char* destination) {
    pc::HttpRequest& r = w->work->request;
    r.set_header("X-TransactionID", std::to_string(transaction));
    if (checksum) r.set_header("X-Checksum", checksum);
    r.set_range(first, last);
    if (destination) r.set_header("Destination", destination), r.set_header("Overwrite", "T");
    return 1;
}
D1_ENHANCED(0122d8d0, http_set_request_headers_enhanced);

namespace {
bool make(HttpWrapper* w, const char* url, const char* method, uint8_t* data, int32_t size) {
    w->download = nullptr;
    w->data = data, w->size = uint32_t(size);
    w->code = 0, w->fault = kFaultNone;
    __atomic_store_n(&w->cancelled, 0, __ATOMIC_RELAXED);
    w->state = kHttpStarting;
    if (http_parse_uri_enhanced(w, url) && size >= 0) return http_set_connection_and_request_enhanced(w, method);
    w->state = kHttpFailed;
    return false;
}
}  // namespace

D1_GAME_ABI int32_t http_start_upload_enhanced(HttpWrapper* w, const char* url, uint8_t* data, HttpBytes* from, int32_t size, uint64_t transaction,
                                               const char* checksum) {
    w->upload = from;
    if (make(w, url, "PUT", data, size)) {
        http_set_request_headers_enhanced(w, transaction, checksum, 0, 0, nullptr);
        w->in_pieces = from && !size;
        if (w->in_pieces) w->work->request.set_in_pieces();
        else w->work->request.set_size(uint64_t(size));
        start(w, kHttpUpload);
    }
    return w->state;
}
D1_ENHANCED(0122dcf0, http_start_upload_enhanced);

D1_GAME_ABI int32_t http_start_post_enhanced(HttpWrapper* w, const char* url, uint8_t* data, int32_t size, uint8_t* answer, uint32_t answer_size,
                                             const char* type, uint64_t transaction) {
    w->upload = nullptr;
    w->answer = answer, w->answer_size = answer_size;
    if (make(w, url, "POST", data, size)) {
        http_set_request_headers_enhanced(w, transaction, nullptr, 0, 0, nullptr);
        w->work->request.set_header("Content-Type", type);
        w->work->request.set_size(uint64_t(size));
        start(w, kHttpPost);
    }
    return w->state;
}
D1_ENHANCED(0122df50, http_start_post_enhanced);

D1_GAME_ABI void http_perform_operation_enhanced(HttpWrapper* w) {
    HttpWork* work;
    {
        const Locked lock(w);
        if ((work = w->work)) ++work->users;
    }
    w->moved = 0, w->speed = 0;
    const bool good = work && perform(w, work->request);
    if (work) {
        const pc::HttpRequest& r = work->request;
        const char* const why = r.failure() != pc::HttpFailure::none ? pc::http_failure_name(r.failure()) : "done";
        log("http: %s://%s%s -> %d (%s, %u bytes)", r.address().scheme.c_str(), r.address().host.c_str(), r.address().path.c_str(), r.status(), why, w->moved);
    }
    const Locked lock(w);
    if (work && work == w->work) {
        let_go(w->work);
        w->work = nullptr;
        w->request = 0;
        w->size = 0, w->data = nullptr;
    }
    let_go(work);
    // (last of all: who waits for it reads the answer then)
    if (good && w->state == kHttpRunning) __atomic_store_n(&w->state, kHttpDone, __ATOMIC_RELEASE);
    else if (w->state != kHttpDone) __atomic_store_n(&w->state, kHttpFailed, __ATOMIC_RELEASE);
}
D1_ENHANCED(0122e140, http_perform_operation_enhanced);

}  // namespace d1::demonware
