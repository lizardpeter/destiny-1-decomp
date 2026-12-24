#pragma once
// The game's jobs on their way to the PC's cores: 14 queues of ready jobs behind one short lock, and the threads that have
// nothing to do. A job wakes one thread that may run it, at once; a thread without work sleeps until there is some (after a
// few microseconds of looking, on a CPU with cores to spare: waking a sleeping thread takes Windows longer than most jobs run).
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <initializer_list>
#include <mutex>
#include <vector>

namespace d1 {

// The queues a thread takes from, first to last.
struct JobOrder {
    uint8_t queue[14];
    uint8_t count = 0;
    uint32_t mask = 0;
    JobOrder() = default;
    JobOrder(std::initializer_list<int> queues) { for (int q : queues) add(q); }
    void add(int q) { queue[count++] = uint8_t(q), mask |= 1u << q; }
};

class JobQueues {
public:
    static constexpr int kQueues = 14, kSlots = 512;
    // A thread that waits. It has to outlive the queues' use of it: the game's threads keep theirs for good.
    struct Sleeper {
        std::condition_variable wake;
        std::atomic<bool> called{false};
        bool asleep = false;
        bool worker = false;   // (called before a thread that waits for a job of its own)
        uint32_t mask = 0;
        const uint32_t* count = nullptr;
    };
    enum class Found { kJob, kDone, kCalled };

    explicit JobQueues(int64_t look_ticks) : look_ticks_(look_ticks) {}
    void push(int queue, uint16_t job);  // each job at most once at a time
    bool take(const JobOrder& order, uint16_t* job);
    // A job of the order's, or done: *count is no longer `while_is` (count null: only jobs), or called by wake_all; until one
    // of them the thread sleeps.
    Found wait(Sleeper& me, const JobOrder& order, uint16_t* job, const uint32_t* count = nullptr, uint32_t while_is = 0);
    void counted(const uint32_t* count);  // *count was changed: whoever waits for that goes on
    void wake_all();

private:
    bool take_locked(const JobOrder& order, uint16_t* job);
    Sleeper* call_locked(size_t i);
    Sleeper* call_for_locked(int queue);

    struct Ring {
        uint16_t job[kSlots];
        uint32_t head = 0, tail = 0;
    };
    std::mutex lock_;
    Ring ring_[kQueues];
    std::atomic<uint32_t> filled_{0};  // a bit for each queue that has jobs
    std::vector<Sleeper*> sleepers_;   // the last to fall asleep at the end
    std::atomic<int> counting_{0};     // sleepers that wait for a count
    std::atomic<int> looking_{0};
    const int64_t look_ticks_;
};

// The numbers of the job slots nobody uses.
class JobSlots {
public:
    void reset(int first, int last);
    bool take(uint16_t* slot, int wait_ms);  // false: none within that time
    void give(uint16_t slot);

private:
    std::mutex lock_;
    std::condition_variable given_;
    std::vector<uint16_t> free_;
    int waiting_ = 0;
};

}  // namespace d1
