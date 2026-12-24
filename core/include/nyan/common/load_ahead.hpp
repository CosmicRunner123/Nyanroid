#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace nyan {

// Files read and decoded on a thread of their own before they are asked for, by name, from a list of
// what is likely to come. A wrong guess only costs that thread's time: whoever needs a result takes
// it if it is there, waits if it is being made, and otherwise makes it itself, the same way.
template <class T>
class LoadAhead {
public:
    // Makes the result, or nothing (it can't be made: the one who asks for it finds out why). Runs
    // on the thread; what it uses must outlive this object and be safe to read there.
    using Job = std::function<std::optional<T>()>;

    LoadAhead() = default;
    ~LoadAhead() {
        {
            std::lock_guard lock(mutex_);
            stop_ = true;
        }
        work_.notify_all();
        if (thread_.joinable()) thread_.join();
    }
    LoadAhead(const LoadAhead&) = delete;
    LoadAhead& operator=(const LoadAhead&) = delete;

    // What to make, in this order. Results and jobs of the list before that are not in it are dropped.
    void want(std::vector<std::pair<std::string, Job>> jobs) {
        {
            std::lock_guard lock(mutex_);
            std::erase_if(ready_, [&](const auto& r) {
                return std::none_of(jobs.begin(), jobs.end(), [&](const auto& j) { return j.first == r.first; });
            });
            unwanted_ = std::none_of(jobs.begin(), jobs.end(), [&](const auto& j) { return j.first == busy_; });
            std::set<std::string> seen;  // a name twice in the list is made once
            std::erase_if(jobs, [&](const auto& j) {
                return ready_.count(j.first) || j.first == busy_ || !seen.insert(j.first).second;
            });
            queue_ = std::move(jobs);
            if (queue_.empty()) return;
            if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
        }
        work_.notify_all();
    }
    std::optional<T> take(const std::string& name) {
        std::unique_lock lock(mutex_);
        std::erase_if(queue_, [&](const auto& j) { return j.first == name; });  // not begun: the caller makes it
        if (busy_ == name) unwanted_ = false;  // dropped from the list, but asked for after all
        done_.wait(lock, [&] { return busy_ != name; });
        auto node = ready_.extract(name);
        if (node.empty()) return std::nullopt;
        return std::move(node.mapped());
    }
    // Calls fn(name, result) for each result waiting to be taken.
    template <class Fn>
    void each(Fn&& fn) {
        std::lock_guard lock(mutex_);
        for (auto& [name, r] : ready_) {
            if (r) fn(name, *r);
        }
    }
    void clear() { want({}); }

private:
    static std::optional<T> made(const Job& job) {
        try {
            return job();
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }
    void run() {
        std::unique_lock lock(mutex_);
        while (true) {
            work_.wait(lock, [&] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            auto [name, job] = std::move(queue_.front());
            queue_.erase(queue_.begin());
            busy_ = name;
            unwanted_ = false;
            lock.unlock();
            std::optional<T> out = made(job);
            lock.lock();
            if (!unwanted_) ready_[name] = std::move(out);
            busy_.clear();
            done_.notify_all();
        }
    }

    std::mutex mutex_;
    std::condition_variable work_, done_;
    std::vector<std::pair<std::string, Job>> queue_;
    std::map<std::string, std::optional<T>> ready_;
    std::string busy_;  // being made
    bool unwanted_ = false;  // a newer list no longer has it: its result is dropped
    bool stop_ = false;
    std::thread thread_;  // started by the first want()
};

}  // namespace nyan
