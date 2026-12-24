// Requests of the port's own to its backend (backend_ask.h).
#include "backend_ask.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "port.h"
#include "settings.h"

namespace d1 {

void backend_run(std::function<void()> job) {
    struct Queue {
        std::mutex lock;
        std::condition_variable work;
        std::deque<std::function<void()>> jobs;
        Queue() {
            std::thread([this] {
                for (;;) {
                    std::unique_lock l(lock);
                    work.wait(l, [&] { return !jobs.empty(); });
                    const auto next = std::move(jobs.front());
                    jobs.pop_front();
                    l.unlock();
                    next();
                }
            }).detach();
        }
    };
    static Queue& q = *new Queue;  // (its thread ends with the program)
    {
        std::lock_guard l(q.lock);
        q.jobs.push_back(std::move(job));
    }
    q.work.notify_one();
}

bool backend_ask(const char* service, const char* method, const std::string& path, const char* type, const std::string& body, BackendReply& reply) {
    std::vector<std::pair<std::string, std::string>> headers = {{"Authorization", "Bearer d1b-D1NATIVE-" + settings().name}};
    if (type) headers.push_back({"Content-Type", type});
    if (!backend_http(method, std::string(service) + ".np.playstation.net", std::string("/npwebapi/") + service + path, headers, body.data(), body.size(),
                      reply)) {
        log("backend: %s %s: it can't be reached", method, path.c_str());
        return false;
    }
    if (reply.status == 200) return true;
    log("backend: %s %s: it answers %d", method, path.c_str(), reply.status);
    return false;
}

}  // namespace d1
