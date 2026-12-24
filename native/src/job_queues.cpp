#include "job_queues.h"

#include <immintrin.h>

#include <chrono>

namespace d1 {

bool JobQueues::take_locked(const JobOrder& order, uint16_t* job) {
    const uint32_t filled = filled_.load(std::memory_order_relaxed);
    if (!(filled & order.mask)) return false;
    for (int i = 0; i < order.count; ++i) {
        const int q = order.queue[i];
        if (!(filled >> q & 1)) continue;
        Ring& r = ring_[q];
        *job = r.job[r.head++ % kSlots];
        if (r.head == r.tail) filled_.store(filled & ~(1u << q), std::memory_order_relaxed);
        return true;
    }
    return false;
}
JobQueues::Sleeper* JobQueues::call_locked(size_t i) {
    Sleeper* s = sleepers_[i];
    sleepers_.erase(sleepers_.begin() + ptrdiff_t(i));
    if (s->count) counting_.fetch_sub(1);
    s->called.store(true, std::memory_order_release);
    return s->asleep ? s : nullptr;  // (one still looking sees `called`)
}
// Someone for a job in the queue: a worker before a thread that waits for its own job, one still looking before one asleep,
// then the last to fall asleep.
JobQueues::Sleeper* JobQueues::call_for_locked(int queue) {
    size_t best = sleepers_.size();
    int rank = -1;
    for (size_t i = sleepers_.size(); i-- > 0;) {
        const Sleeper& s = *sleepers_[i];
        const int r = (s.worker ? 2 : 0) + (s.asleep ? 0 : 1);
        if (s.mask >> queue & 1 && r > rank) best = i, rank = r;
    }
    return rank < 0 ? nullptr : call_locked(best);
}

void JobQueues::push(int queue, uint16_t job) {
    Sleeper* s;
    {
        std::lock_guard lock(lock_);
        Ring& r = ring_[queue];
        r.job[r.tail++ % kSlots] = job;
        filled_.fetch_or(1u << queue, std::memory_order_relaxed);
        s = call_for_locked(queue);
    }
    if (s) s->wake.notify_one();
}
bool JobQueues::take(const JobOrder& order, uint16_t* job) {
    if (!(filled_.load(std::memory_order_acquire) & order.mask)) return false;
    std::lock_guard lock(lock_);
    return take_locked(order, job);
}

JobQueues::Found JobQueues::wait(Sleeper& me, const JobOrder& order, uint16_t* job, const uint32_t* count, uint32_t while_is) {
    {
        std::unique_lock lock(lock_);
        if (count) {
            // (counted before the look at it: `counted` changes first and then asks whether anyone waits)
            counting_.fetch_add(1, std::memory_order_seq_cst);
            if (__atomic_load_n(count, __ATOMIC_SEQ_CST) != while_is) {
                counting_.fetch_sub(1);
                // a job this thread was called for goes to another
                Sleeper* other = nullptr;
                for (int i = 0; i < order.count && !other; ++i)
                    if (filled_.load(std::memory_order_relaxed) >> order.queue[i] & 1) other = call_for_locked(order.queue[i]);
                lock.unlock();
                if (other) other->wake.notify_one();
                return Found::kDone;
            }
        }
        if (take_locked(order, job)) {
            if (count) counting_.fetch_sub(1);
            return Found::kJob;
        }
        me.called.store(false, std::memory_order_relaxed);
        me.mask = order.mask, me.count = count;
        sleepers_.push_back(&me);
    }
    // Two threads at most look for work at a time.
    if (look_ticks_ > 0) {
        if (looking_.fetch_add(1) < 2) {
            const uint64_t began = __rdtsc();
            while (!me.called.load(std::memory_order_acquire) && int64_t(__rdtsc() - began) < look_ticks_) _mm_pause();
        }
        looking_.fetch_sub(1);
    }
    if (!me.called.load(std::memory_order_acquire)) {
        std::unique_lock lock(lock_);
        me.asleep = true;
        me.wake.wait(lock, [&] { return me.called.load(std::memory_order_relaxed); });
        me.asleep = false;
    }
    return Found::kCalled;
}

void JobQueues::counted(const uint32_t* count) {
    if (counting_.load(std::memory_order_seq_cst) == 0) return;
    std::lock_guard lock(lock_);
    for (size_t i = sleepers_.size(); i-- > 0;)
        if (sleepers_[i]->count == count)
            if (Sleeper* s = call_locked(i)) s->wake.notify_one();
}
void JobQueues::wake_all() {
    std::lock_guard lock(lock_);
    while (!sleepers_.empty())
        if (Sleeper* s = call_locked(sleepers_.size() - 1)) s->wake.notify_one();
}

void JobSlots::reset(int first, int last) {
    std::lock_guard lock(lock_);
    free_.clear();
    for (int i = last; i >= first; --i) free_.push_back(uint16_t(i));
}
bool JobSlots::take(uint16_t* slot, int wait_ms) {
    std::unique_lock lock(lock_);
    if (free_.empty() && wait_ms > 0) {
        ++waiting_;
        given_.wait_for(lock, std::chrono::milliseconds(wait_ms), [&] { return !free_.empty(); });
        --waiting_;
    }
    if (free_.empty()) return false;
    *slot = free_.back();
    free_.pop_back();
    return true;
}
void JobSlots::give(uint16_t slot) {
    std::lock_guard lock(lock_);
    free_.push_back(slot);
    if (waiting_) given_.notify_one();
}

}  // namespace d1
