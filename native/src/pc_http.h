// Web requests on the PC's sockets (P0109): plain HTTP/1.1 to the port's own backend, which stands in for every service the game
// knows, told apart by the Host header. A request belongs to one thread, which waits while it is sent and answered; only stop()
// is for the others. Bodies pass through in the pieces the caller asks for, so a download of any size takes no memory. What the
// server says is not trusted: sizes and lengths of lines are checked, and an answer cut short is a failure, never a short file.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace d1::pc {

enum class HttpFailure {
    none,
    bad_request,    // the caller's: an address, a header or a size that can't be sent
    no_host,        // not a name the backend stands in for, or there is no backend
    no_connection,  // nobody answers there
    timed_out,
    stopped,    // stop()
    lost,       // the connection ended too early
    bad_answer  // not HTTP, or against its rules
};
const char* http_failure_name(HttpFailure f);

struct HttpAddress {
    std::string scheme, host, path;  // the path with its query, "/" at least
    uint16_t port = 0;
};
// "http://host:port/path?query#fragment"; false if it isn't one, or holds what could not be sent as it is.
bool http_address(const char* url, HttpAddress& a);

using HttpHeaders = std::vector<std::pair<std::string, std::string>>;

class HttpRequest {
public:
    explicit HttpRequest(HttpAddress to);
    ~HttpRequest();
    HttpRequest(const HttpRequest&) = delete;
    HttpRequest& operator=(const HttpRequest&) = delete;

    // Before it is sent.
    void set_method(const char* method) { method_ = method; }
    void set_header(const char* name, const std::string& value);  // in place of one there
    void set_size(uint64_t bytes) { size_ = bytes, in_pieces_ = false; }  // of the body; 0 unless said
    void set_in_pieces() { in_pieces_ = true; }                           // the body's size is not known
    // The answer from its byte `first` on, up to `last` (0: to the end). A server that answers with the whole anyway is right
    // to; then what is before is read and dropped, so that who continues a download gets the bytes that belong there.
    void set_range(uint32_t first, uint32_t last);

    // The next bytes of the body. The first call connects.
    bool send(const void* data, size_t size);
    // The end of the body, and the wait for the answer up to where its own body starts.
    bool receive();

    int status() const { return status_; }  // 0 before there is an answer
    const HttpHeaders& headers() const { return headers_; }
    bool answer_size(uint64_t& bytes) const;  // false: the server doesn't say
    // Up to `room` bytes of the answer's body, as soon as there are any: how many, 0 at its end, -1 when it fails.
    int64_t read(void* to, size_t room);
    int64_t read_full(void* to, size_t room);  // waits until the room is full or the answer ends

    HttpFailure failure() const { return failure_; }
    const HttpAddress& address() const { return to_; }

    // From any thread: whatever the request waits for, it fails within kStopMs.
    void stop() { stopped_.store(true, std::memory_order_relaxed); }

private:
    enum class Body { none, sized, pieces, until_closed };
    bool fail(HttpFailure why);
    bool wait(bool to_send, uint64_t until);
    bool connect();
    bool send_head();
    bool send_all(const char* data, size_t size);
    int64_t receive_some(char* to, size_t room);  // from the socket: 0 when the other end is done
    bool fill();                                  // more in in_, which must be empty
    bool line(std::string& text, size_t& budget);
    bool head();
    bool next_piece();
    int64_t body(char* to, size_t room);
    bool drop(uint64_t bytes);

    HttpAddress to_;
    std::string method_ = "GET";
    HttpHeaders given_;
    uint64_t size_ = 0, sent_ = 0;
    uint32_t first_ = 0, last_ = 0;
    bool in_pieces_ = false;
    int socket_ = -1;
    HttpFailure failure_ = HttpFailure::none;
    int status_ = 0;
    HttpHeaders headers_;
    Body body_ = Body::none;
    uint64_t left_ = 0;                   // of the body, or of its piece
    uint64_t most_ = UINT64_MAX;          // of what the caller asked for
    bool in_body_ = false;                // a piece has been read: its line end comes before the next
    std::unique_ptr<char[]> in_;          // what the socket gave and nobody has read yet
    size_t in_at_ = 0, in_end_ = 0;
    std::atomic<bool> stopped_{false};
};

constexpr int kStopMs = 50;

}  // namespace d1::pc
