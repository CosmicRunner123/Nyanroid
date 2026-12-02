#include "frame_ahead.hpp"

#include <algorithm>
#include <exception>

namespace nyan::render {

FrameAhead::~FrameAhead() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    work_.notify_all();
    for (auto& t : threads_) t.join();
}

bool FrameAhead::busy(const Job& job) const {
    return std::find(busy_.begin(), busy_.end(), job) != busy_.end();
}

void FrameAhead::want(std::shared_ptr<const cs2::HgImage> image, const std::vector<size_t>& frames) {
    {
        std::lock_guard lock(mutex_);
        const cs2::HgImage* key = image.get();
        Entry& e = images_[key];
        e.image = std::move(image);
        e.wanted = frames;
        e.used = ++clock_;
        // Two images at most: the one used longest ago goes, with its frames.
        if (images_.size() > kImages) {
            auto old = std::min_element(images_.begin(), images_.end(), [](const auto& a, const auto& b) { return a.second.used < b.second.used; });
            const cs2::HgImage* gone = old->first;
            std::erase_if(ready_, [&](const auto& r) { return r.first.first == gone; });
            std::erase_if(queue_, [&](const Job& j) { return j.first == gone; });
            images_.erase(old);
        }
        auto wanted = [&](const Job& j) { return std::find(frames.begin(), frames.end(), j.second) != frames.end(); };
        std::erase_if(ready_, [&](const auto& r) { return r.first.first == key && !wanted(r.first); });
        std::erase_if(queue_, [&](const Job& j) { return j.first == key; });
        bool any = false;
        for (size_t f : frames) {
            const Job job{key, f};
            if (ready_.count(job) || busy(job)) continue;
            queue_.push_back(job);
            any = true;
        }
        if (!any) return;
        while (threads_.size() < 2) threads_.emplace_back([this] { run(); });
    }
    work_.notify_all();
}

std::optional<cs2::RgbaImage> FrameAhead::take(const cs2::HgImage& image, size_t frame) {
    std::unique_lock lock(mutex_);
    if (!images_.count(&image)) return std::nullopt;
    const Job job{&image, frame};
    done_.wait(lock, [&] { return !busy(job); });
    auto it = ready_.find(job);
    if (it == ready_.end()) {
        std::erase(queue_, job);  // not begun: the caller decodes it
        return std::nullopt;
    }
    cs2::RgbaImage out = std::move(it->second);
    ready_.erase(it);
    return out;
}

void FrameAhead::clear() {
    std::lock_guard lock(mutex_);
    images_.clear();
    queue_.clear();
    ready_.clear();
}

void FrameAhead::run() {
    std::unique_lock lock(mutex_);
    for (;;) {
        work_.wait(lock, [&] { return stop_ || !queue_.empty(); });
        if (stop_) return;
        const Job job = queue_.front();
        queue_.erase(queue_.begin());
        auto e = images_.find(job.first);
        if (e == images_.end()) continue;
        const std::shared_ptr<const cs2::HgImage> image = e->second.image;  // held while decoding
        busy_.push_back(job);
        lock.unlock();
        std::optional<cs2::RgbaImage> px;
        try {
            px = image->decode(job.second);
        } catch (const std::exception&) {
        }
        lock.lock();
        std::erase(busy_, job);
        // Kept only if still wanted (the image may have been dropped and its address reused).
        e = images_.find(job.first);
        if (px && e != images_.end() && e->second.image == image &&
            std::find(e->second.wanted.begin(), e->second.wanted.end(), job.second) != e->second.wanted.end()) {
            ready_.insert_or_assign(job, std::move(*px));
        }
        done_.notify_all();
    }
}

}  // namespace nyan::render
