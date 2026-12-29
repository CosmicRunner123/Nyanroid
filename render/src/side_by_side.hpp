#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace nyan::render {

// A few short jobs done side by side, on the calling thread and on helpers kept between the calls
// (started as they are first needed). The caller takes jobs too and only waits for those a helper has
// begun, so that a helper that wakes late costs nothing. (parallelParts starts its threads for each
// call: too much for what is done at every picture.)
class SideBySide {
public:
    explicit SideBySide(size_t helpers) : most_(helpers) {}
    ~SideBySide() {
        {
            std::lock_guard lock(mutex_);
            stop_ = true;
        }
        work_.notify_all();
        for (auto& t : threads_) t.join();
    }
    SideBySide(const SideBySide&) = delete;
    SideBySide& operator=(const SideBySide&) = delete;

    // job(0) .. job(count - 1), each once; it must not throw. Back when all are done.
    void run(size_t count, const std::function<void(size_t)>& job) {
        const size_t wanted = count > 0 ? std::min(most_, count - 1) : 0;
        if (wanted > 0) {
            {
                std::lock_guard lock(mutex_);
                job_ = &job, count_ = count, next_ = 0;
                while (threads_.size() < wanted) threads_.emplace_back([this] { help(); });
            }
            work_.notify_all();
            for (size_t k; take(k);) job(k);
            std::unique_lock lock(mutex_);
            job_ = nullptr;
            done_.wait(lock, [&] { return busy_ == 0; });
            return;
        }
        for (size_t k = 0; k < count; ++k) job(k);
    }

private:
    bool take(size_t& k) {
        std::lock_guard lock(mutex_);
        if (!job_ || next_ >= count_) return false;
        k = next_++;
        return true;
    }
    void help() {
        std::unique_lock lock(mutex_);
        while (true) {
            work_.wait(lock, [&] { return stop_ || (job_ && next_ < count_); });
            if (stop_) return;
            const auto* job = job_;
            const size_t k = next_++;
            ++busy_;
            lock.unlock();
            (*job)(k);
            lock.lock();
            if (--busy_ == 0) done_.notify_all();
        }
    }

    const size_t most_;
    std::vector<std::thread> threads_;
    std::mutex mutex_;
    std::condition_variable work_, done_;
    const std::function<void(size_t)>* job_ = nullptr;
    size_t count_ = 0, next_ = 0, busy_ = 0;
    bool stop_ = false;
};

}  // namespace nyan::render
