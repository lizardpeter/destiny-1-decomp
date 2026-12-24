// The probe for verify_http_wrapper.py: external_libraries/demonware/http_wrapper.cpp and engine/platform/web_worker.cpp, and the
// enhanced overrides (P0109, P0110). The console's calls, DemonWare's log, clock and memory are stand-ins that log what they are
// given; for the overrides the PC's request (pc_http.h) is, which also knows whether it is still there.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "engine/platform/web_worker.h"
#include "external_libraries/demonware/http_wrapper.h"
#include "port.h"
#include "pc_http.h"

using namespace d1;
using namespace d1::demonware;
using d1::engine::platform::WebWorker;
#define ABI D1_GAME_ABI

namespace d1::demonware {
ABI void http_init_enhanced(HttpWrapper*);
ABI void http_shutdown_enhanced(HttpWrapper*);
ABI void http_abort_enhanced(HttpWrapper*);
ABI uint8_t http_parse_uri_enhanced(HttpWrapper*, const char*);
ABI uint8_t http_set_connection_and_request_enhanced(HttpWrapper*, const char*);
ABI uint8_t http_set_request_headers_enhanced(HttpWrapper*, uint64_t, const char*, uint32_t, uint32_t, const char*);
ABI int32_t http_start_upload_enhanced(HttpWrapper*, const char*, uint8_t*, HttpBytes*, int32_t, uint64_t, const char*);
ABI int32_t http_start_post_enhanced(HttpWrapper*, const char*, uint8_t*, int32_t, uint8_t*, uint32_t, const char*, uint64_t);
ABI void http_perform_operation_enhanced(HttpWrapper*);
}  // namespace d1::demonware
namespace d1::engine::platform {
ABI void web_worker_create_enhanced(WebWorker*, uint8_t);
}

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
template <class T, size_t N>
T any(const T (&list)[N]) { return list[below(N)]; }
std::string g_log, g_first;
void put_list(const char* f, va_list a) {
    char b[2048];
    std::vsnprintf(b, sizeof b, f, a);
    g_log += b, g_log += '\n';
}
void put(const char* f, ...) {
    va_list a;
    va_start(a, f), put_list(f, a), va_end(a);
}

alignas(16) WebWorker g_worker;
HttpWrapper& g_w = g_worker.http;
uint8_t g_data[0x9000], g_piece[0x2000], g_answer[0x800];
char g_room[2048], g_path[700], g_query[700];
bool g_hold_back, g_again;  // a cancel, or a new request, may come from another thread while the overrides work
struct Where {
    char text[40];
};
// An address as the same text in both runs.
Where where(const void* p) {
    Where w;
    const auto a = reinterpret_cast<uint64_t>(p);
    const auto in = [&](const char* name, const void* from, size_t size) {
        const auto at = reinterpret_cast<uint64_t>(from);
        if (a < at || a >= at + size) return false;
        return std::snprintf(w.text, sizeof w.text, "%s+%llx", name, (unsigned long long)(a - at)), true;
    };
    if (!p) std::strcpy(w.text, "null");
    else if (!in("object", &g_worker, sizeof g_worker) && !in("data", g_data, sizeof g_data) && !in("piece", g_piece, sizeof g_piece) &&
             !in("answer", g_answer, sizeof g_answer) && !in("room", g_room, sizeof g_room) && !in("image", reinterpret_cast<void*>(kImageBase), 0x3000000))
        std::strcpy(w.text, "elsewhere");
    return w;
}
constexpr int32_t kErrors[] = {-1, int32_t(0x80431066), int32_t(0x80431065), int32_t(0x8041012f), int32_t(0x8041013d), int32_t(0x80436006), int32_t(0x80436007),
                               int32_t(0x80436008), int32_t(0x80436009), int32_t(0x80431100)};
int32_t result(int32_t good) { return below(6) ? good : any(kErrors); }
int32_t made() { return below(8) ? int32_t(below(4) * below(300)) : any(kErrors); }  // a number of the console library's

ABI void s_lock(void** l) { put("lock %s", where(l).text); }
ABI void s_unlock(void** l) { put("unlock %s", where(l).text); }
ABI void s_say(int32_t kind, const char* word, const char* channel, const char* file, const char* function, uint32_t line, const char* text, ...) {
    put("say %d '%s' '%s' '%s' '%s' %u '%s'", kind, word, channel, file, function, line, text);
    va_list a;
    va_start(a, text), put_list(text, a), va_end(a);
}
ABI int32_t s_text(char* to, uint32_t room, const char* f, ...) {
    va_list a;
    va_start(a, f);
    const int n = std::vsnprintf(to, room, f, a);
    va_end(a);
    return put("text %u '%s'", room, f), n;
}
ABI void* s_alloc(uint64_t n) { return put("alloc %llu", (unsigned long long)n), static_cast<void*>(g_room); }
ABI void s_free(void* p) { put("free %s", where(p).text); }

// The console library's shared object.
ABI void s_console_end(ConsoleHttp* c) { put("console end %d", c->users); }
void* const g_console_calls[] = {nullptr, reinterpret_cast<void*>(s_console_end)};
ConsoleHttp g_console;
ABI ConsoleHttp** s_console(ConsoleHttp** to) { return put("console"), g_console = {g_console_calls, int32_t(1 + below(3))}, *to = &g_console, to; }
ABI int64_t s_library(ConsoleHttp* c) { return put("library %d", c == &g_console), int64_t(below(6)) - (below(3) ? 0 : 1); }

ABI int32_t s_template(int32_t c, const char* name, int32_t version, int32_t proxy) { return put("template %d '%s' %d %d", c, name, version, proxy), made(); }
ABI int32_t s_template_end(int32_t t) { return put("template end %d", t), 0; }
ABI int32_t s_judge(int32_t t, const void* f, const void* of) { return put("judge %d %s %s", t, where(f).text, where(of).text), result(0); }
ABI int32_t s_patience(int32_t t, uint32_t us) { return put("patience %d %u", t, us), result(0); }
ABI int32_t s_tries(int32_t t, int32_t n) { return put("tries %d %d", t, n), result(0); }
ABI int32_t s_abort(int32_t r) { return put("abort %d", r), below(2) ? 0 : any(kErrors); }
ABI int32_t s_pieces(int32_t r, int32_t on) { return put("pieces %d %d", r, on), result(0); }
ABI int32_t s_size(int32_t r, uint64_t n) { return put("size %d %llx", r, (unsigned long long)n), result(0); }
ABI int32_t s_uri(ConsoleUri* to, const char* url, char* room, uint64_t* need, uint64_t size) {
    put("uri %s '%s' %s %d %llu", where(to).text, url, where(room).text, need != nullptr, (unsigned long long)size);
    if (need) *need = 1 + below(2000);
    if (to) to->port = uint16_t(next()), to->path = g_path;
    return result(0);
}
ABI int32_t s_connection(int32_t t, const char* host, const char* scheme, uint16_t port, int32_t keep) { return put("connection %d '%s' '%s' %u %d", t, host, scheme, port, keep), made(); }
ABI int32_t s_request(int32_t c, const char* method, const char* path, uint64_t size) { return put("request %d '%s' '%s' %llu", c, method, path, (unsigned long long)size), made(); }
ABI int32_t s_header(int32_t r, const char* name, const char* value, int32_t mode) { return put("header %d '%s' '%s' %d", r, name, value, mode), result(0); }
ABI int32_t s_header_end(int32_t r, const char* name) { return put("no header %d '%s'", r, name), result(0); }
void maybe_cancel() {
    if (g_hold_back && !below(12)) g_w.cancelled = 1, put("cancelled");
}
ABI int32_t s_send(int32_t r, const void* data, uint64_t size) { return put("send %d %s %llx", r, where(data).text, (unsigned long long)size), maybe_cancel(), below(9) ? 0 : below(4) ? any(kErrors) : 5; }
constexpr uint32_t kCodes[] = {200, 200, 200, 200, 201, 202, 204, 204, 206, 299, 300, 199, 404, 503, 0};
ABI int32_t s_code(int32_t r, uint32_t* to) { return put("code %d %s", r, where(to).text), *to = any(kCodes), result(0); }
ABI int32_t s_length(int32_t r, int32_t* unknown, uint64_t* size) {
    put("length %d %llu", r, (unsigned long long)*size);
    *unknown = int32_t(below(2)), *size = below(8) ? below(0x5000) : 0;
    return result(0);
}
int32_t amount(uint64_t room) { return below(12) ? int32_t(1 + below(room < 0x7fffffff ? (room ? room : 1) : 1)) : 0; }
ABI int32_t s_read(int32_t r, void* to, uint64_t room) { return put("read %d %s %llx", r, where(to).text, (unsigned long long)room), maybe_cancel(), result(amount(room)); }
ABI int32_t s_request_end(int32_t r) { return put("request end %d", r), 0; }
ABI int32_t s_connection_end(int32_t r) { return put("connection end %d", r), 0; }
ABI void s_explain(void*, int32_t e) { put("explain %x", e); }
ABI void s_watch(uint64_t* t) { *t = 7; }
ABI void s_watch_start(uint64_t* t) { put("watch %llu", (unsigned long long)*t), *t = 11; }
ABI float s_seconds(uint64_t* t) { return put("seconds %llu", (unsigned long long)*t), any({0.0f, 0.125f, 0.25f, 0.26f, 1.0f, 1.25f, 9.5f}); }

int32_t g_takes;
ABI int32_t s_take(HttpBytes* b, void* to, uint32_t room, uint32_t offset) {
    put("take %d %s %x %x", b->calls != nullptr, where(to).text, room, offset), maybe_cancel();
    const int32_t n = --g_takes <= 0 ? 0 : int32_t(1 + below(room));
    if (g_again && !below(15)) return put("took %d", n % 2 ? -1 : int32_t(room) + 1), n % 2 ? -1 : int32_t(room) + 1;
    return put("took %d", n), n;
}
ABI int32_t s_give(HttpBytes* b, const void* from, uint32_t size) { return put("give %d %s %x", b->calls != nullptr, where(from).text, size), int32_t(below(100)); }
const HttpBytes::Calls g_take_calls = {nullptr, nullptr, reinterpret_cast<void*>(s_take)}, g_give_calls = {nullptr, nullptr, reinterpret_cast<void*>(s_give)};
HttpBytes g_take = {&g_take_calls}, g_give = {&g_give_calls};

ABI void s_shutdown(HttpWrapper* w) { put("shutdown %s", where(w).text), w->ready = 0; }
ABI void s_init(HttpWrapper* w) { put("init %s", where(w).text), w->console = &g_console; }
ABI void s_end_thread(HttpWrapper* w) { put("end thread %s %d %d", where(w).text, w->cancelled, w->ready); }
ABI uint8_t s_parse(HttpWrapper* w, const char* url) { return put("parse %s '%s' %d", where(w).text, url, w->state), w->state = below(5) ? w->state : 3, uint8_t(below(9)); }
ABI uint8_t s_connect(HttpWrapper* w, const char* method) { return put("connect %s '%s'", where(w).text, method), w->request = int32_t(below(1000)), uint8_t(below(9)); }
ABI uint8_t s_headers(HttpWrapper* w, uint64_t id, const char* sum, uint32_t a, uint32_t b, const char* to) {
    put("headers %s %llu '%s' %u %u %s", where(w).text, (unsigned long long)id, sum ? sum : "none", a, b, where(to).text);
    g_w.size ^= 1, g_w.data++;  // (a start function gives them again)
    return uint8_t(below(9));
}
ABI uint8_t s_start(HttpWrapper* w, int32_t operation) { return put("start %s %d", where(w).text, operation), w->state = 1, w->operation = operation, 1; }

ABI void s_base(HttpWrapper* w) { put("base %s", where(w).text), w->calls = nullptr; }
ABI void s_stream(engine::platform::WebStream* s) { put("stream %s", where(s).text), s->calls = nullptr; }
ABI const char* s_certificate() { return put("certificate"), "CERTIFICATE"; }
ABI uint64_t s_strlen(const char* t) { return std::strlen(t); }
ABI int32_t s_trust(int32_t library, int32_t n, const char* const* const* list, const void* a, const void* b) {
    return put("trust %d %d '%s' %llu %s %s", library, n, (*list)[0], (unsigned long long)reinterpret_cast<uint64_t>((*list)[1]), where(a).text, where(b).text), result(0);
}
ABI uint64_t s_engine_ready() { return put("engine ready"), 0x500 | below(3); }  // (only the lowest byte counts)
ABI int32_t s_event(const void* o) { return put("event %s", where(o).text), int32_t(below(100)); }
ABI int32_t s_engine_lock(const void* o) { return put("made lock %s", where(o).text), int32_t(below(100)); }
ABI void s_commit() { put("commit"); }
ABI uint8_t s_thread(WebWorker* w) { return put("thread %s %d", where(w).text, w->running), w->http.state = 9, uint8_t(below(3)); }
ABI void s_trouble(uint8_t on) { put("trouble %d", on); }

template <class F>
F* as(void* f) { return reinterpret_cast<F*>(f); }
constexpr const char* kUrls[] = {"https://www1.signon.deadorbit.net/SignOn?a=b", "http://cdn.example.com:8080/x", "nonsense"};
const char* maybe(const char* text) { return below(2) ? text : nullptr; }

// Everything the functions see, from the seed alone.
void fill(uint64_t seed) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    for (size_t i = 0; i < sizeof g_worker; ++i) reinterpret_cast<uint8_t*>(&g_worker)[i] = uint8_t(next());
    std::memset(g_room, 0x55, sizeof g_room);
    for (char* text : {g_path, g_query}) {
        const size_t n = below(4) ? below(40) : below(699);
        for (size_t i = 0; i < n; ++i) text[i] = char('a' + below(26));
        text[n] = 0;
    }
    g_console = {g_console_calls, int32_t(below(3))};
    g_w.ready = uint8_t(below(2));
    g_w.console = below(3) ? nullptr : &g_console;
    g_w.settings = int32_t(below(5)) - 1, g_w.connection = int32_t(below(5)) - 1, g_w.request = int32_t(below(5)) - 1;
    g_w.uri = {0, {}, g_room, nullptr, nullptr, g_room, g_path, g_query, nullptr, uint16_t(next()), {}};
    std::strcpy(g_room, "a name");
    g_w.uri_text = below(4) ? g_room : nullptr;
    g_w.state = below(4) ? kHttpRunning : int32_t(below(6));
    g_w.operation = 1 + int32_t(below(7));
    if (!below(20)) g_w.operation = 0;
    g_w.cancelled = below(12) ? 0 : 1;
    g_w.talkative = uint8_t(below(2));
    g_w.data = g_data, g_w.size = uint32_t(below(4) ? below(0x7000) : below(3) * 0x2800 + below(3));
    g_w.piece = g_piece, g_w.piece_size = sizeof g_piece;
    g_w.download = below(2) ? &g_give : nullptr, g_w.upload = below(2) ? &g_take : nullptr;
    g_w.in_pieces = uint8_t(below(2));
    g_w.answer = g_answer, g_w.answer_size = uint32_t(below(sizeof g_answer));
    g_takes = int32_t(below(5));
    g_hold_back = below(3) == 0;
}

void call(int which, void* f) {
    const char* const url = any(kUrls);
    const auto id = below(3) ? next() : 0;
    const char* const sum = maybe("a sum");
    const int32_t size = below(4) ? int32_t(below(3000)) : below(2) ? 0 : -1;
    const uint32_t first = uint32_t(below(2) * next()), last = uint32_t(below(2) * next());
    HttpBytes* const from = below(2) ? &g_take : nullptr;
    int64_t r = 0;
    switch (which) {
    case 0: case 1: case 2: case 8: as<ABI void(HttpWrapper*)>(f)(&g_w); break;
    case 3: r = as<ABI uint8_t(HttpWrapper*, const char*)>(f)(&g_w, url); break;
    case 4: r = as<ABI uint8_t(HttpWrapper*, const char*)>(f)(&g_w, "COPY"); break;
    case 5: r = as<ABI uint8_t(HttpWrapper*, uint64_t, const char*, uint32_t, uint32_t, const char*)>(f)(&g_w, id, sum, first, last, maybe("a place")); break;
    case 6: r = as<ABI int32_t(HttpWrapper*, const char*, uint8_t*, HttpBytes*, int32_t, uint64_t, const char*)>(f)(&g_w, url, g_data + 5, from, size, id, sum); break;
    case 7: r = as<ABI int32_t(HttpWrapper*, const char*, uint8_t*, int32_t, uint8_t*, uint32_t, const char*, uint64_t)>(f)(&g_w, url, g_data + 5, size, g_answer, uint32_t(below(2000)), "text/plain", id); break;
    case 9: as<ABI void(WebWorker*, uint8_t)>(f)(&g_worker, uint8_t(below(3))); break;
    }
    put("= %lld", (long long)r);
}
// (Between the fields are bytes nobody writes: they count too.)
void put_object() {
    std::string text;
    char b[4];
    for (size_t i = 0; i < sizeof g_worker; ++i) std::snprintf(b, sizeof b, "%02x", reinterpret_cast<uint8_t*>(&g_worker)[i]), text += b;
    put("console %d", g_console.users);
    g_log += text + "\n";
}
void run(int which, uint64_t seed, void* f) {
    fill(seed);
    g_again = false;
    call(which, f);
    put_object();
}

std::map<const pc::HttpRequest*, int> g_live;  // each one's number
int g_made;
void there(const pc::HttpRequest* r) {
    if (!g_live.count(r)) put("GONE");
}
}  // namespace

namespace d1 {
void log(const char* f, ...) {
    va_list a;
    va_start(a, f), put_list(("LOG " + std::string(f)).c_str(), a), va_end(a);
}
}  // namespace d1

// The PC's request: what it is told, and answers as the seed has them.
namespace d1::pc {
const char* http_failure_name(HttpFailure f) { return f == HttpFailure::no_host ? "no host" : "failed"; }
bool http_address(const char* url, HttpAddress& a) { return put("WEB address '%s'", url), a = {"http", "host", "/path", 80}, url[0] == 'h'; }
HttpRequest::HttpRequest(HttpAddress to) : to_(std::move(to)) { g_live[this] = ++g_made, put("WEB new %d", g_live[this]); }
HttpRequest::~HttpRequest() { there(this), put("WEB end %d", g_live[this]), g_live.erase(this); }
void HttpRequest::set_header(const char* name, const std::string& value) { there(this), put("WEB header %s: %s", name, value.c_str()); }
constexpr uint32_t kTell = ~0u;  // (the probe's own question: the body it was told of)
void HttpRequest::set_range(uint32_t a, uint32_t b) {
    if (there(this); a == kTell && b == kTell) put("body %llu %d", (unsigned long long)size_, in_pieces_);
    else put("WEB range %u %u", a, b);
}
bool HttpRequest::fail(HttpFailure why) { return failure_ = why, false; }
bool HttpRequest::send(const void* data, size_t size) {
    there(this), put("WEB send %s %zx", where(data).text, size);
    if (g_hold_back && !below(10)) put("ABORT"), http_abort_enhanced(&g_w);
    if (g_again && !below(10)) put("AGAIN"), http_parse_uri_enhanced(&g_w, "http://again/"), g_w.request = 1;
    if (stopped_) return put("failed"), fail(HttpFailure::stopped);
    return below(12) || (below(2) ? (put("failed: no host"), fail(HttpFailure::no_host)) : (put("failed"), fail(HttpFailure::lost)));
}
bool HttpRequest::receive() {
    there(this);
    if (stopped_ || !below(12)) return put("WEB receive failed"), fail(HttpFailure::lost);
    return status_ = int(any({200u, 200u, 201u, 202u, 204u, 204u, 206u, 199u, 203u, 205u, 299u, 300u, 404u, 500u})), put("WEB receive %d", status_), true;
}
bool HttpRequest::answer_size(uint64_t& n) const {
    there(this);
    if (!below(3)) return put("WEB size unknown"), false;
    return n = below(4) ? below(0x9000) : g_w.size, put("WEB size %llu", (unsigned long long)n), true;
}
int64_t HttpRequest::read(void* to, size_t room) {
    there(this);
    const int64_t n = stopped_ || !below(15) ? (fail(HttpFailure::lost), -1) : below(6) ? int64_t(1 + below(room)) : 0;
    return put("WEB read %s %zx = %lld", where(to).text, room, (long long)n), n;
}
int64_t HttpRequest::read_full(void* to, size_t room) {
    there(this);
    const int64_t n = stopped_ || !below(15) ? (fail(HttpFailure::lost), -1) : int64_t(below(room + 1));
    return put("WEB read_full %s %zx = %lld", where(to).text, room, (long long)n), n;
}
}  // namespace d1::pc

#define ALL(suffix)                                                                                                                             \
    (void*)http_init##suffix, (void*)http_shutdown##suffix, (void*)http_abort##suffix, (void*)http_parse_uri##suffix,                           \
        (void*)http_set_connection_and_request##suffix, (void*)http_set_request_headers##suffix, (void*)http_start_upload##suffix,              \
        (void*)http_start_post##suffix, (void*)http_perform_operation##suffix, (void*)d1::engine::platform::web_worker_create##suffix
extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {
        (void*)s_lock, (void*)s_unlock, (void*)s_say, (void*)s_text, (void*)s_alloc, (void*)s_free, (void*)s_console, (void*)s_library, (void*)s_template,
        (void*)s_template_end, (void*)s_judge, (void*)s_patience, (void*)s_tries, (void*)s_abort, (void*)s_pieces, (void*)s_size, (void*)s_uri, (void*)s_connection,
        (void*)s_request, (void*)s_header, (void*)s_header_end, (void*)s_send, (void*)s_code, (void*)s_length, (void*)s_read, (void*)s_request_end,
        (void*)s_connection_end, (void*)s_explain, (void*)s_watch, (void*)s_watch_start, (void*)s_seconds, (void*)s_end_thread, (void*)s_start, (void*)s_base,
        (void*)s_stream, (void*)s_stream, (void*)s_certificate, (void*)s_strlen, (void*)s_trust, (void*)s_engine_ready, (void*)s_event, (void*)s_engine_lock,
        (void*)s_commit, (void*)s_thread, (void*)s_trouble, (void*)s_shutdown, (void*)s_parse, (void*)s_connect, (void*)s_headers, (void*)s_init, (void*)s_watch};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {ALL()};
    run(which, seed, reinterpret_cast<void*>(original[which])), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
// The overrides work on each other's requests, so a case starts with one that is ready to be done, and ends the object.
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {ALL(_enhanced)};
    fill(seed);
    g_live.clear(), g_made = 0;
    g_again = below(3) == 0;
    g_w.work = nullptr, g_w.request = 0, g_w.code = 0, g_w.fault = kFaultNone;
    if (which != 9 && below(5)) http_parse_uri_enhanced(&g_w, "http://first/");
    if (which == 8 || which == 5 || which == 4) {
        if (!g_w.work) http_parse_uri_enhanced(&g_w, "http://first/");
        if (which != 4) http_set_connection_and_request_enhanced(&g_w, "GET");
    }
    put("given %d %d %u %d %d %d %d %d", g_w.operation, g_w.state, g_w.size, g_w.upload != nullptr, g_w.download != nullptr, g_w.answer_size, g_w.cancelled, g_w.ready);
    call(which, ours[which]);
    if (which == 6 || which == 7)
        for (const auto& [request, number] : g_live) const_cast<pc::HttpRequest*>(request)->set_range(~0u, ~0u);
    put("after %d %u %d %d %d %d %d %s %u %d %d", g_w.state, g_w.moved, int(g_w.code), g_w.fault, g_w.request, g_w.work != nullptr, g_w.cancelled, where(g_w.data).text, g_w.size, g_w.ready, g_w.upload != nullptr);
    put("worker %d %x %d %d %d %d", g_worker.wake, g_worker.current_lock, g_worker.running, g_worker.room, g_worker.queue_lock, g_worker.count);
    if (which != 9) http_shutdown_enhanced(&g_w);
    put("left %zu %d", which == 9 ? size_t(0) : g_live.size(), g_w.request);
    return g_log.c_str();
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
