// The PC's web requests (native/src/pc_http.h) against a small server in this process, which answers as each case says: whole, in
// pieces, cut short, wrong, or not at all. Alone: clang++ -std=c++20 -O2 -Inative/src native/tests/pc_http_test.cpp
// native/src/pc_http.cpp native/src/backend_ask.cpp native/src/pc_socket.cpp native/src/pc_network.cpp
// (Windows: x86_64-w64-mingw32-clang++ with -static -lws2_32).
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "backend_ask.h"
#include "port.h"
#include "net_compat.h"
#include "pc_http.h"
#include "settings.h"

using namespace d1::pc;
namespace net = d1::net;

namespace d1 {
void log(const char*, ...) {}
const Settings& settings() {
    static Settings s;
    s.name = "tester";
    return s;
}
}  // namespace d1

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x))))
using Clock = std::chrono::steady_clock;
static double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }
static void set_env(const char* name, const std::string& value) {
#if D1_WINDOWS
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

static net::sock g_door = net::kInvalid;
static void open_door() {
#if D1_WINDOWS
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
#endif
    g_door = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET, a.sin_addr.s_addr = htonl(0x7F000001);
    socklen_t size = sizeof a;
    CHECK(bind(g_door, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 && listen(g_door, 5) == 0);
    CHECK(getsockname(g_door, reinterpret_cast<sockaddr*>(&a), &size) == 0);
    set_env("D1_BACKEND", "127.0.0.1");
    set_env("D1_BACKEND_HTTP_PORT", std::to_string(ntohs(a.sin_port)));
}

// One visitor of the server's.
struct Visit {
    net::sock s;
    std::string got;
    bool more() {
        char b[4096];
        const int n = int(recv(s, b, sizeof b, 0));
        if (n > 0) got.append(b, size_t(n));
        return n > 0;
    }
    std::string head() {
        while (got.find("\r\n\r\n") == got.npos)
            if (!more()) return "";
        const size_t end = got.find("\r\n\r\n") + 4;
        const std::string h = got.substr(0, end);
        got.erase(0, end);
        return h;
    }
    std::string body(size_t size) {
        while (got.size() < size && more()) {}
        return got;
    }
    bool say(const std::string& text) {
        for (size_t at = 0; at < text.size();) {
            const int n = int(::send(s, text.data() + at, int(text.size() - at), MSG_NOSIGNAL));
            if (n <= 0) return false;
            at += size_t(n);
        }
        return true;
    }
    void leave() {  // (what has not been read would turn the end into a reset)
        shutdown(s, 1);
        char b[4096];
        while (recv(s, b, sizeof b, 0) > 0) {}
    }
};
// The server for one request.
struct Server {
    std::thread thread;
    explicit Server(std::function<void(Visit&)> answer) {
        thread = std::thread([answer = std::move(answer)] {
            Visit v{accept(g_door, nullptr, nullptr), {}};
            const int on = 1;
            setsockopt(v.s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof on);
            answer(v);
            net::close(v.s);
        });
    }
    ~Server() { thread.join(); }
};

static HttpAddress at(const char* url) {
    HttpAddress a;
    CHECK(http_address(url, a));
    return a;
}
static const HttpAddress kHere = {"http", "test.bungie.net", "/x", 80};

static void test_addresses() {
    HttpAddress a = at("https://www1.signon.deadorbit.net/SignOn?platform=orbis&build=1#top");
    CHECK(a.scheme == "https" && a.host == "www1.signon.deadorbit.net" && a.port == 443 && a.path == "/SignOn?platform=orbis&build=1");
    a = at("HTTP://h:8080");
    CHECK(a.scheme == "http" && a.host == "h" && a.port == 8080 && a.path == "/");
    CHECK(at("http://h?q=/:").path == "/?q=/:" && at("http://h?q=/:").host == "h" && at("http://h/a:b@c").host == "h");
    for (const char* bad : {"", "h/x", "ftp://h/x", "http://", "http:///x", "http://h:/x", "http://h:0/x", "http://h:65536/x", "http://h:8x/x", "http://u@h/x", "http://h/a b",
                            "http://h/a\r\nX: y", "http://h\n/", "http://h:99999999999999999999/"})
        CHECK(!http_address(bad, a));
    CHECK(!http_address(nullptr, a));
}

static std::string all(HttpRequest& r, size_t step = 4096) {
    std::string text(1 << 20, 0);
    size_t have = 0;
    for (int64_t n; (n = r.read(text.data() + have, std::min(step, text.size() - have))) != 0; have += size_t(n))
        if (n < 0) return "FAILED";
    return text.substr(0, have);
}

static void test_exchanges() {
    {
        std::string head;
        Server s([&](Visit& v) { head = v.head(), v.say("HTTP/1.1 200 OK\r\ncontent-length:  5 \r\nX-One: 1\r\n\r\nhelloand more"); });
        HttpRequest r(kHere);
        r.set_header("A", "1"), r.set_header("a", "2");
        CHECK(r.receive() && r.status() == 200);
        uint64_t size = 0;
        CHECK(r.answer_size(size) && size == 5 && r.headers().size() == 2 && r.headers()[1].second == "1");
        CHECK(all(r, 2) == "hello" && all(r).empty() && r.failure() == HttpFailure::none);
        CHECK(head == "GET /x HTTP/1.1\r\nHost: test.bungie.net\r\na: 2\r\nConnection: close\r\n\r\n");
    }
    {  // a body in several sends, and news before the answer, which comes a byte at a time
        std::string head, body;
        Server s([&](Visit& v) {
            head = v.head(), body = v.body(10);
            for (const char c : std::string("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.0 201\r\n\r\nto the end")) v.say(std::string(1, c));
            v.leave();
        });
        HttpRequest r(kHere);
        r.set_method("POST"), r.set_size(10);
        CHECK(r.send("01234", 5) && r.send("", 0) && r.send("56789", 5) && r.receive() && r.status() == 201);
        uint64_t size;
        CHECK(!r.answer_size(size) && all(r) == "to the end" && body == "0123456789" && head.find("Content-Length: 10\r\n") != head.npos);
    }
    {  // both bodies in pieces
        std::string body;
        Server s([&](Visit& v) {
            CHECK(v.head().find("Transfer-Encoding: chunked\r\n") != std::string::npos);
            while (v.got.find("0\r\n\r\n") == v.got.npos && v.more()) {}
            body = v.got;
            for (const char* part : {"HTTP/1.1 200 OK\r\nTransfer-Encoding: Chunked\r\n\r\n", "5;a=b\r", "\nhel", "lo\r\n00", "A\r\n, and more", "\r\n0\r\nTrailer: x\r\n\r\n"}) {
                v.say(part);
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            v.leave();
        });
        HttpRequest r(kHere);
        r.set_method("PUT"), r.set_in_pieces();
        CHECK(r.send("abc", 3) && r.send("", 0) && r.send(std::string(20, 'x').data(), 20) && r.receive());
        char text[32] = {};
        CHECK(r.read_full(text, 7) == 7 && !std::memcmp(text, "hello, ", 7) && r.read_full(text, 32) == 8 && !std::memcmp(text, "and more", 8) && r.read(text, 1) == 0);
        CHECK(body == "3\r\nabc\r\n14\r\n" + std::string(20, 'x') + "\r\n0\r\n\r\n");
    }
    {
        Server s([](Visit& v) { v.head(), v.say("HTTP/1.1 204 No Content\r\nContent-Length: 7\r\n\r\n"); });
        HttpRequest r(kHere);
        r.set_method("DELETE");
        CHECK(r.receive() && r.status() == 204 && all(r).empty());
    }
}

static void test_wrong_answers() {
    const struct {
        std::string answer;
        bool head;  // is good, and the body is not
        HttpFailure why;
    } cases[] = {
        {"", false, HttpFailure::lost},
        {"HTTP/1.1 200 OK\r\nContent-Le", false, HttpFailure::lost},
        {"SSH-2.0-OpenSSH_9.6\r\n\r\n", false, HttpFailure::bad_answer},
        {"HTTP/1.1 20 OK\r\n\r\n", false, HttpFailure::bad_answer},
        {"HTTP/1.1 2000 OK\r\n\r\n", false, HttpFailure::bad_answer},
        {"HTTP/1.1x200 OK\r\n\r\n", false, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\n: no name\r\n\r\n", false, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nno colon\r\n\r\n", false, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nContent-Length: -1\r\n\r\nx", false, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nContent-Length: 99999999999999999999\r\n\r\nx", false, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nxy", false, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n", false, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nX: " + std::string(70000, 'x') + "\r\n\r\n", false, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n12345", true, HttpFailure::lost},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhel", true, HttpFailure::lost},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n", true, HttpFailure::lost},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhelloXX0\r\n\r\n", true, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhelloX\r\n0\r\n\r\n", true, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\nTrailer: x", true, HttpFailure::lost},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n-5\r\nhello\r\n0\r\n\r\n", true, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nffffffffffffffffff\r\nhello", true, HttpFailure::bad_answer},
        {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n\r\nhello", true, HttpFailure::bad_answer},
    };
    for (const auto& c : cases) {
        Server s([&](Visit& v) { v.head(), v.say(c.answer), v.leave(); });
        HttpRequest r(kHere);
        CHECK(r.receive() == c.head);
        if (c.head) CHECK(all(r) == "FAILED");
        if (r.failure() != c.why) std::printf("  '%.60s': %s\n", c.answer.c_str(), http_failure_name(r.failure()));
        CHECK(r.failure() == c.why);
        char b;
        CHECK(r.read(&b, 1) == -1);
    }
}

static void test_wrong_use() {
    const auto refused = [](auto use) {
        HttpRequest r(kHere);
        use(r);
        CHECK(!r.receive() && r.failure() == HttpFailure::bad_request);
    };  // (none of them connects: the server would still wait for one)
    refused([](HttpRequest& r) { r.set_header("X", "a\r\nY: b"); });
    refused([](HttpRequest& r) { r.set_header("X:a", "b"); });
    refused([](HttpRequest& r) { r.set_header("X a", "b"); });
    refused([](HttpRequest& r) { r.set_header("", "b"); });
    refused([](HttpRequest& r) { r.set_method("GET /y HTTP/1.1\r\n"); });
    refused([](HttpRequest& r) { r.set_size(5); });
    refused([](HttpRequest& r) { r.set_size(5), CHECK(!r.send("123456", 6)); });
    refused([](HttpRequest& r) { r.set_range(5, 4); });
    refused([](HttpRequest& r) { char b; CHECK(r.read(&b, 1) == -1); });

    HttpRequest other({"http", "example.com", "/", 80});
    CHECK(!other.receive() && other.failure() == HttpFailure::no_host);
}

static void test_ranges() {
    const auto ask = [](uint32_t first, uint32_t last, const std::string& answer, uint64_t expected_size, const std::string& expected) {
        std::string head;
        Server s([&](Visit& v) { head = v.head(), v.say(answer), v.leave(); });
        HttpRequest r(kHere);
        r.set_range(first, last);
        uint64_t size = 0;
        if (expected == "FAILED") {
            CHECK(!r.receive() && r.failure() == HttpFailure::bad_answer);
        } else {
            CHECK(r.receive() && (!expected_size || (r.answer_size(size) && size == expected_size)) && all(r, 3) == expected);
        }
        return head.substr(0, head.find("Connection"));
    };
    const std::string whole = "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n0123456789", pieces = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\n0123\r\n6\r\n456789\r\n0\r\n\r\n";
    CHECK(ask(6, 0, "HTTP/1.1 206 Partial\r\nContent-Range: bytes 6-9/10\r\nContent-Length: 4\r\n\r\n6789", 4, "6789").ends_with("Range: bytes=6-\r\n"));
    CHECK(ask(6, 7, "HTTP/1.1 206 Partial\r\nContent-Range: bytes 6-7/10\r\nContent-Length: 2\r\n\r\n67", 2, "67").ends_with("Range: bytes=6-7\r\n"));
    ask(6, 0, "HTTP/1.1 206 Partial\r\nContent-Range: bytes 0-9/10\r\nContent-Length: 10\r\n\r\n0123456789", 0, "FAILED");
    ask(6, 0, whole, 4, "6789");  // a server that knows no ranges
    ask(6, 7, whole, 2, "67");
    ask(0, 3, whole, 4, "0123");
    ask(10, 0, whole, 0, "");
    ask(11, 0, whole, 0, "FAILED");
    ask(6, 0, pieces, 0, "6789");
    ask(3, 5, pieces, 0, "345");
    ask(11, 0, pieces, 0, "FAILED");
}

static uint8_t pattern(uint64_t i) { return uint8_t(i * 31 + (i >> 13)); }
static void test_large() {
    constexpr uint64_t kSize = 96ull << 20;
    Server s([&](Visit& v) {
        v.head(), v.say("HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(kSize) + "\r\n\r\n");
        std::string part(1 << 16, 0);
        for (uint64_t at = 0; at < kSize; at += part.size()) {
            for (size_t i = 0; i < part.size(); ++i) part[i] = char(pattern(at + i));
            if (!v.say(part)) return;
        }
    });
    HttpRequest r(kHere);
    const auto start = Clock::now();
    CHECK(r.receive());
    static uint8_t piece[0x2000];
    uint64_t have = 0, wrong = 0;
    for (int64_t n; (n = r.read_full(piece, sizeof piece)) > 0; have += uint64_t(n))
        for (int64_t i = 0; i < n; ++i) wrong += piece[i] != pattern(have + uint64_t(i));
    CHECK(have == kSize && !wrong && r.failure() == HttpFailure::none);
    std::printf("96 MB in 8 KB pieces: %.0f MB/s\n", 96 / ms_since(start) * 1000);
}

// Whatever a request waits for, a stop from another thread ends it soon.
static void test_stops() {
    const auto stopped = [](const char* what, auto answer, auto work) {
        std::atomic<bool> over{false};
        Server s([&](Visit& v) {
            v.head();
            answer(v);
            while (!over) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        });
        HttpRequest r(kHere);
        Clock::time_point when;
        std::thread other([&] { std::this_thread::sleep_for(std::chrono::milliseconds(150)), when = Clock::now(), r.stop(); });
        const bool good = work(r);
        const Clock::time_point end = Clock::now();
        other.join();
        over = true;
        const double late = std::chrono::duration<double, std::milli>(end - when).count();
        CHECK(!good && r.failure() == HttpFailure::stopped && late < 1000);  // (kStopMs and the machine's own delays)
        std::printf("stopped %s: %.0f ms after\n", what, late);
    };
    stopped("waiting for an answer", [](Visit&) {}, [](HttpRequest& r) { return r.receive(); });
    stopped("in a body", [](Visit& v) { v.say("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n123"); },
            [](HttpRequest& r) { char b[10]; return r.receive() && r.read_full(b, 10) == 10; });
    stopped("sending to nobody who reads", [](Visit&) {}, [](HttpRequest& r) {
        const std::string part(1 << 20, 'x');
        r.set_method("PUT"), r.set_in_pieces();
        for (int i = 0; i < 1000; ++i)
            if (!r.send(part.data(), part.size())) return false;
        return true;
    });
    HttpRequest r(kHere);
    r.stop();
    CHECK(!r.receive() && r.failure() == HttpFailure::stopped);
}

static void test_backend() {
    std::string head, body;
    {
        Server s([&](Visit& v) { head = v.head(), body = v.body(4), v.say("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n0\r\n\r\n"); });
        d1::BackendReply reply;
        CHECK(d1::backend_ask("userProfile", "PUT", "/v1/users/tester/x", "application/json", "true", reply) && reply.status == 200 && reply.body == "{}");
        CHECK(reply.headers.size() == 1);
    }
    CHECK(head == "PUT /npwebapi/userProfile/v1/users/tester/x HTTP/1.1\r\nHost: userProfile.np.playstation.net\r\nAuthorization: Bearer d1b-D1NATIVE-tester\r\n"
                  "Content-Type: application/json\r\nContent-Length: 4\r\nConnection: close\r\n\r\n" && body == "true");
    {
        Server s([&](Visit& v) { v.head(), v.say("HTTP/1.1 500 No\r\nContent-Length: 0\r\n\r\n"); });
        d1::BackendReply reply;
        CHECK(!d1::backend_ask("userProfile", "GET", "/x", nullptr, "", reply) && reply.status == 500);
    }
    {  // more than anybody wants to keep
        Server s([&](Visit& v) {
            v.head(), v.say("HTTP/1.1 200 OK\r\n\r\n");
            const std::string part(1 << 20, 'x');
            for (int i = 0; i < 40 && v.say(part); ++i) {}
        });
        d1::BackendReply reply;
        CHECK(!d1::backend_http("GET", "test.bungie.net", "/x", {}, nullptr, 0, reply));
    }
    CHECK(!([] { d1::BackendReply reply; return d1::backend_http("GET", "example.com", "/x", {}, nullptr, 0, reply); }()));
}

int main() {
    open_door();
    test_addresses();
    test_exchanges();
    test_wrong_answers();
    test_wrong_use();
    test_ranges();
    test_large();
    test_stops();
    test_backend();
    net::close(g_door);
    HttpRequest nobody(kHere);
    CHECK(!nobody.receive() && nobody.failure() == HttpFailure::no_connection);
    if (!g_failed) std::puts("pc-http: all passed");
    return g_failed != 0;
}
