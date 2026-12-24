// Web requests on the PC's sockets (pc_http.h).
#include "pc_http.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "port.h"
#include "pc_network.h"
#include "pc_socket.h"

namespace d1::pc {
namespace {
constexpr uint64_t kConnectMs = 20'000;  // (the game's own number for it)
constexpr uint64_t kQuietMs = 30'000;    // nothing sent or received for so long: the server is gone
constexpr size_t kRoom = 16 * 1024;
constexpr size_t kMostHead = 64 * 1024;  // an answer's lines before its body, or after it
constexpr size_t kMostAnswer = 16 * 1024 * 1024;  // backend_http's, which keeps all of it

uint64_t now_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
uint16_t backend_port() {
    static const uint16_t port = [] {
        const char* const v = getenv("D1_BACKEND_HTTP_PORT");
        const int n = v ? std::atoi(v) : 0;
        return uint16_t(n > 0 && n < 65536 ? n : 8080);
    }();
    return port;
}

char small(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return small(x) == small(y); });
}
bool digit(char c) { return c >= '0' && c <= '9'; }
std::string_view trimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}
// A whole number and nothing else, below 2^60.
bool number(std::string_view s, unsigned base, uint64_t& n) {
    if (s.empty()) return false;
    n = 0;
    for (const char c : s) {
        const char l = small(c);
        const unsigned d = digit(l) ? unsigned(l - '0') : l >= 'a' && l <= 'f' ? unsigned(l - 'a') + 10 : 99;
        if (d >= base || n >= uint64_t(1) << 56) return false;
        n = n * base + d;
    }
    return true;
}
// Nothing that would end a line, or (in an address) the address.
bool plain(std::string_view s, bool spaces) {
    return std::all_of(s.begin(), s.end(), [&](char c) { return uint8_t(c) > (spaces ? 0x1f : 0x20) && c != 0x7f; });
}
}  // namespace

const char* http_failure_name(HttpFailure f) {
    static constexpr const char* kNames[] = {"no failure", "it can't be sent", "no backend for this host", "nobody answers", "no answer in time", "stopped",
                                             "the connection was lost", "the answer makes no sense"};
    static_assert(sizeof kNames / sizeof *kNames == size_t(HttpFailure::bad_answer) + 1);
    return kNames[size_t(f)];
}

bool http_address(const char* url, HttpAddress& a) {
    if (!url) return false;
    std::string_view s = url;
    const size_t colon = s.find("://");
    if (colon == s.npos) return false;
    const std::string_view scheme = s.substr(0, colon);
    const bool secret = same(scheme, "https");
    if (!secret && !same(scheme, "http")) return false;
    s.remove_prefix(colon + 3);
    s = s.substr(0, s.find('#'));
    const size_t end = std::min(s.find_first_of("/?"), s.size());
    std::string_view host = s.substr(0, end);
    const std::string_view path = s.substr(end);
    uint64_t port = secret ? 443 : 80;
    if (const size_t at = host.find(':'); at != host.npos) {
        if (!number(host.substr(at + 1), 10, port) || port == 0 || port > 65535) return false;
        host = host.substr(0, at);
    }
    if (host.empty() || host.find('@') != host.npos || !plain(host, false) || !plain(path, false)) return false;
    a.scheme = secret ? "https" : "http";
    a.host = host;
    a.path = path.empty() || path[0] == '?' ? "/" + std::string(path) : std::string(path);
    a.port = uint16_t(port);
    return true;
}

HttpRequest::HttpRequest(HttpAddress to) : to_(std::move(to)) {}
HttpRequest::~HttpRequest() {
    if (socket_ != kNoSocket) socket_close(socket_);
}

bool HttpRequest::fail(HttpFailure why) {
    if (failure_ == HttpFailure::none) failure_ = why;  // the first one is the reason
    return false;
}

void HttpRequest::set_header(const char* name, const std::string& value) {
    if (!*name || !plain(name, false) || std::strchr(name, ':') || !plain(value, true)) {
        fail(HttpFailure::bad_request);
        return;
    }
    std::erase_if(given_, [&](const auto& h) { return same(h.first, name); });
    given_.emplace_back(name, value);
}

void HttpRequest::set_range(uint32_t first, uint32_t last) {
    first_ = first, last_ = last;
    if (last && last < first) fail(HttpFailure::bad_request);
    else if (first || last) set_header("Range", "bytes=" + std::to_string(first) + "-" + (last ? std::to_string(last) : ""));
}

// The socket's turn to send or receive, waited for in short steps: no system wakes such a wait from another thread in the same
// way, and a step ends as soon as there is something, so it costs nothing but how soon a stop is noticed.
bool HttpRequest::wait(bool to_send, uint64_t until) {
    for (;;) {
        if (stopped_.load(std::memory_order_relaxed)) return fail(HttpFailure::stopped);
        const uint64_t now = now_ms();
        if (now >= until) return fail(HttpFailure::timed_out);
        const int ms = int(std::min<uint64_t>(until - now, kStopMs));
        const int ready = to_send ? socket_wait_to_send(socket_, ms) : socket_wait(&socket_, 1, ms);
        if (ready > 0) return true;
        if (ready < 0 && socket_error() != SocketError::interrupted) return fail(HttpFailure::lost);
    }
}

bool HttpRequest::connect() {
    if (stopped_.load(std::memory_order_relaxed)) return fail(HttpFailure::stopped);
    uint32_t ip;
    if (!network_find(to_.host.c_str(), ip)) return fail(HttpFailure::no_host);
    socket_ = socket_open(SocketKind::stream);
    if (socket_ == kNoSocket) return fail(HttpFailure::no_connection);
    if (socket_connect(socket_, {ip, backend_port()})) return true;
    if (socket_error() != SocketError::under_way) return fail(HttpFailure::no_connection);
    if (!wait(true, now_ms() + kConnectMs)) return false;
    return socket_connection(socket_) == Connection::made || fail(HttpFailure::no_connection);
}

bool HttpRequest::send_all(const char* data, size_t size) {
    while (size) {
        if (stopped_.load(std::memory_order_relaxed)) return fail(HttpFailure::stopped);
        const int sent = socket_send(socket_, data, int(std::min<size_t>(size, 1 << 20)));
        if (sent > 0) {
            data += sent, size -= size_t(sent);
            continue;
        }
        const SocketError e = socket_error();
        if (sent < 0 && e != SocketError::would_block && e != SocketError::interrupted) return fail(HttpFailure::lost);
        if (!wait(true, now_ms() + kQuietMs)) return false;
    }
    return true;
}

bool HttpRequest::send_head() {
    if (method_.empty() || !plain(method_, false)) return fail(HttpFailure::bad_request);
    std::string head = method_ + " " + to_.path + " HTTP/1.1\r\nHost: " + to_.host + "\r\n";
    for (const auto& [name, value] : given_) head += name + ": " + value + "\r\n";
    if (in_pieces_) head += "Transfer-Encoding: chunked\r\n";
    else if (size_ || method_ == "POST" || method_ == "PUT") head += "Content-Length: " + std::to_string(size_) + "\r\n";
    head += "Connection: close\r\n\r\n";
    return connect() && send_all(head.data(), head.size());
}

bool HttpRequest::send(const void* data, size_t size) {
    if (failure_ != HttpFailure::none) return false;
    if (status_ || (!in_pieces_ && size > size_ - sent_)) return fail(HttpFailure::bad_request);
    if (socket_ == kNoSocket && !send_head()) return false;
    if (!size) return true;  // (an empty piece would end the body)
    if (in_pieces_) {
        char text[24];
        const int digits = std::snprintf(text, sizeof text, "%zx\r\n", size);
        if (!send_all(text, size_t(digits))) return false;
    }
    if (!send_all(static_cast<const char*>(data), size)) return false;
    sent_ += size;
    return !in_pieces_ || send_all("\r\n", 2);
}

int64_t HttpRequest::receive_some(char* to, size_t room) {
    for (;;) {
        if (stopped_.load(std::memory_order_relaxed)) return fail(HttpFailure::stopped), -1;
        const int got = socket_receive(socket_, to, int(std::min<size_t>(room, 1 << 20)));
        if (got >= 0) return got;
        const SocketError e = socket_error();
        if (e != SocketError::would_block && e != SocketError::interrupted) return fail(HttpFailure::lost), -1;
        if (!wait(false, now_ms() + kQuietMs)) return -1;
    }
}

bool HttpRequest::fill() {
    if (!in_) in_.reset(new char[kRoom]);
    const int64_t got = receive_some(in_.get(), kRoom);
    if (got < 0) return false;
    if (!got) return fail(HttpFailure::lost);
    in_at_ = 0, in_end_ = size_t(got);
    return true;
}

// A line without its end. The budget is what all of them together may still take.
bool HttpRequest::line(std::string& text, size_t& budget) {
    text.clear();
    for (;;) {
        if (in_at_ == in_end_ && !fill()) return false;
        const char* const from = in_.get() + in_at_;
        const size_t there = in_end_ - in_at_;
        const void* const end = std::memchr(from, '\n', there);
        const size_t size = end ? size_t(static_cast<const char*>(end) - from) + 1 : there;
        if (size > budget) return fail(HttpFailure::bad_answer);
        budget -= size, in_at_ += size;
        text.append(from, size);
        if (!end) continue;
        text.pop_back();
        if (!text.empty() && text.back() == '\r') text.pop_back();
        return true;
    }
}

// The status line and the headers, and from them where the body ends.
bool HttpRequest::head() {
    std::string text;
    size_t budget = kMostHead;
    do {
        if (!line(text, budget)) return false;
        // "HTTP/1.1 200 OK"
        if (text.size() < 12 || text.compare(0, 7, "HTTP/1.") != 0 || !digit(text[7]) || text[8] != ' ' || text[9] < '1' || text[9] > '9' || !digit(text[10]) ||
            !digit(text[11]) || (text.size() > 12 && text[12] != ' '))
            return fail(HttpFailure::bad_answer);
        const int code = (text[9] - '0') * 100 + (text[10] - '0') * 10 + (text[11] - '0');
        headers_.clear();
        for (;;) {
            if (!line(text, budget)) return false;
            if (text.empty()) break;
            const size_t colon = text.find(':');
            if (colon == 0 || colon == text.npos) return fail(HttpFailure::bad_answer);
            headers_.emplace_back(text.substr(0, colon), trimmed(std::string_view(text).substr(colon + 1)));
        }
        status_ = code;
    } while (status_ < 200);  // (only news that the answer comes)

    body_ = Body::until_closed;
    bool sized = false, pieces = false;
    uint64_t size = 0;
    for (const auto& [name, value] : headers_) {
        if (same(name, "Content-Length")) {
            uint64_t n;
            if (!number(value, 10, n) || (sized && n != size)) return fail(HttpFailure::bad_answer);
            sized = true, size = n;
        } else if (same(name, "Transfer-Encoding")) {
            if (!same(value, "chunked") || pieces) return fail(HttpFailure::bad_answer);
            pieces = true;
        }
    }
    if (method_ == "HEAD" || status_ == 204 || status_ == 304) body_ = Body::none;
    else if (pieces) body_ = Body::pieces;
    else if (sized) body_ = Body::sized, left_ = size;
    return true;
}

bool HttpRequest::receive() {
    if (failure_ != HttpFailure::none) return false;
    if (status_ || (!in_pieces_ && sent_ != size_)) return fail(HttpFailure::bad_request);
    if (socket_ == kNoSocket && !send_head()) return false;
    if (in_pieces_ && !send_all("0\r\n\r\n", 5)) return false;
    if (!head()) return false;
    if (!first_ && !last_) return true;
    if (status_ == 206) {
        // "bytes 100-199/1000"
        const std::string want = "bytes " + std::to_string(first_) + "-";
        for (const auto& [name, value] : headers_)
            if (same(name, "Content-Range") && !same(std::string_view(value).substr(0, want.size()), want)) return fail(HttpFailure::bad_answer);
    } else if (status_ == 200) {
        if (!drop(first_)) return false;
    }
    if (last_) most_ = uint64_t(last_) - first_ + 1;
    return true;
}

bool HttpRequest::drop(uint64_t bytes) {
    const std::unique_ptr<char[]> bin(new char[kRoom]);
    while (bytes) {
        const int64_t got = body(bin.get(), size_t(std::min<uint64_t>(bytes, kRoom)));
        if (got < 0) return false;
        if (!got) return fail(HttpFailure::bad_answer);
        bytes -= uint64_t(got);
    }
    return true;
}

bool HttpRequest::answer_size(uint64_t& bytes) const {
    if (body_ != Body::sized && body_ != Body::none) return false;
    bytes = body_ == Body::none ? 0 : std::min(left_, most_);
    return true;
}

// The next piece's size in left_; after the last one there is no body any more.
bool HttpRequest::next_piece() {
    std::string text;
    size_t budget = kMostHead;
    if (in_body_ && (!line(text, budget) || !text.empty())) return fail(HttpFailure::bad_answer);
    in_body_ = true;
    if (!line(text, budget)) return false;
    if (!number(trimmed(std::string_view(text).substr(0, text.find(';'))), 16, left_)) return fail(HttpFailure::bad_answer);
    if (left_) return true;
    do {
        if (!line(text, budget)) return false;
    } while (!text.empty());
    body_ = Body::none;
    return true;
}

int64_t HttpRequest::body(char* to, size_t room) {
    if (body_ == Body::pieces && !left_ && !next_piece()) return -1;
    if (body_ == Body::none || (body_ == Body::sized && !left_)) return 0;
    if (body_ != Body::until_closed) room = size_t(std::min<uint64_t>(room, left_));
    int64_t got;
    if (in_at_ != in_end_) {
        got = int64_t(std::min(room, in_end_ - in_at_));
        std::memcpy(to, in_.get() + in_at_, size_t(got));
        in_at_ += size_t(got);
    } else {
        got = receive_some(to, room);
        if (got < 0) return -1;
        if (!got && body_ != Body::until_closed) return fail(HttpFailure::lost), -1;
        if (!got) body_ = Body::none;
    }
    if (body_ != Body::until_closed) left_ -= uint64_t(got);
    return got;
}

int64_t HttpRequest::read(void* to, size_t room) {
    if (failure_ != HttpFailure::none) return -1;
    if (!status_) return fail(HttpFailure::bad_request), -1;
    room = size_t(std::min<uint64_t>(room, most_));
    if (!room) return 0;
    const int64_t got = body(static_cast<char*>(to), room);
    if (got > 0 && last_) most_ -= uint64_t(got);
    return got;
}

int64_t HttpRequest::read_full(void* to, size_t room) {
    size_t have = 0;
    while (have < room) {
        const int64_t got = read(static_cast<char*>(to) + have, room - have);
        if (got < 0) return -1;
        if (!got) break;
        have += size_t(got);
    }
    return int64_t(have);
}

}  // namespace d1::pc

namespace d1 {

// One of the port's own requests, whole (backend_ask.h, hooks.cpp).
bool backend_http(const std::string& method, const std::string& host, const std::string& path, const std::vector<std::pair<std::string, std::string>>& headers,
                  const void* data, size_t size, BackendReply& out) {
    pc::HttpAddress to;
    if (!pc::http_address(("http://" + host + path).c_str(), to)) return false;
    pc::HttpRequest r(std::move(to));
    r.set_method(method.c_str());
    for (const auto& [name, value] : headers) r.set_header(name.c_str(), value);
    r.set_size(size);
    if (!r.send(data, size) || !r.receive()) return false;
    std::string body;
    char piece[4096];
    for (int64_t got; (got = r.read(piece, sizeof piece)) != 0;) {
        if (got < 0 || body.size() + size_t(got) > pc::kMostAnswer) return false;
        body.append(piece, size_t(got));
    }
    out.status = r.status();
    out.headers = r.headers();
    out.body = std::move(body);
    return true;
}

}  // namespace d1
