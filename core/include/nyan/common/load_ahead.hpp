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

// Files read and decoded on threads of their own before they are asked for, by name, from a list of
// what is likely to come. A wrong guess only costs those threads' time: whoever needs a result takes
// it if it is there, waits if it is being made, and otherwise makes it itself, the same way.
template <class T>
class LoadAhead {
public:
    // Makes the result, or nothing (it can't be made: the one who asks for it finds out why). Runs
    // on a thread; what it uses must outlive this object and be safe to read there.
    using Job = std::function<std::optional<T>()>;

    explicit LoadAhead(size_t threads = 1) : most_(threads) {}
    ~LoadAhead() {
        {
            std::lock_guard lock(mutex_);
            stop_ = true;
        }
        work_.notify_all();
        for (auto& t : threads_) t.join();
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
            for (auto& [name, wanted] : busy_) {  // a job of a list no longer there: its result is dropped
                wanted = std::any_of(jobs.begin(), jobs.end(), [&](const auto& j) { return j.first == name; });
            }
            std::set<std::string> seen;  // a name twice in the list is made once
            std::erase_if(jobs, [&](const auto& j) {
                return ready_.count(j.first) || busy_.count(j.first) || !seen.insert(j.first).second;
            });
            queue_ = std::move(jobs);
            if (queue_.empty()) return;
            while (threads_.size() < std::min(most_, queue_.size() + busy_.size())) threads_.emplace_back([this] { run(); });
        }
        work_.notify_all();
    }
    // Whether take(name) has it, at once or once it is made.
    bool has(const std::string& name) {
        std::lock_guard lock(mutex_);
        return ready_.count(name) || busy_.count(name);
    }
    std::optional<T> take(const std::string& name) {
        std::unique_lock lock(mutex_);
        std::erase_if(queue_, [&](const auto& j) { return j.first == name; });  // not begun: the caller makes it
        if (auto b = busy_.find(name); b != busy_.end()) b->second = true;  // even if dropped from the list since
        done_.wait(lock, [&] { return !busy_.count(name); });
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
            busy_[name] = true;
            lock.unlock();
            std::optional<T> out = made(job);
            lock.lock();
            if (busy_.extract(name).mapped()) ready_[name] = std::move(out);
            done_.notify_all();
        }
    }

    std::mutex mutex_;
    std::condition_variable work_, done_;
    std::vector<std::pair<std::string, Job>> queue_;
    std::map<std::string, std::optional<T>> ready_;
    std::map<std::string, bool> busy_;  // being made, and whether the result is still wanted
    bool stop_ = false;
    size_t most_;
    std::vector<std::thread> threads_;  // started as there is work for them
};

}  // namespace nyan
