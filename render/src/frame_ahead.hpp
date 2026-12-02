#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "nyan/cs2/hg_image.hpp"

namespace nyan::render {

// Decodes animations' coming frames on threads of their own, so the drawing thread only uploads
// them: a full-screen JPEG frame takes several milliseconds (12 to 18 on a mid-range tablet, where a
// frame lasts 16.7), one for every frame drawn until each has been seen once. Nekopara's engine
// does so too: each animated image decodes its first six frames as it loads and the rest on a
// worker of its own (cs2.exe 0x745ba0, 0x747980), and waits for one that isn't ready (0x747af0).
// Here only the next few of the two images asked for last, to bound the memory, on two threads,
// as one may only just keep up (Cyanotype's engine, 0x64fba0, decodes them all as the image loads).
class FrameAhead {
public:
    FrameAhead() = default;
    ~FrameAhead();
    FrameAhead(const FrameAhead&) = delete;
    FrameAhead& operator=(const FrameAhead&) = delete;

    // What to decode of this image, in this order; its other frames decoded or waiting are dropped.
    void want(std::shared_ptr<const cs2::HgImage> image, const std::vector<size_t>& frames);
    // A frame decoded ahead, waiting for it if it is being decoded now; none otherwise (or if it
    // can't be decoded: the caller finds out why).
    std::optional<cs2::RgbaImage> take(const cs2::HgImage& image, size_t frame);
    void clear();

private:
    static constexpr size_t kImages = 2;
    using Job = std::pair<const cs2::HgImage*, size_t>;
    struct Entry {
        std::shared_ptr<const cs2::HgImage> image;
        std::vector<size_t> wanted;
        uint64_t used = 0;
    };
    void run();
    bool busy(const Job& job) const;

    std::mutex mutex_;
    std::condition_variable work_, done_;
    std::map<const cs2::HgImage*, Entry> images_;
    uint64_t clock_ = 0;
    std::vector<Job> queue_;  // in order
    std::map<Job, cs2::RgbaImage> ready_;
    std::vector<Job> busy_;  // being decoded; their images are held meanwhile
    bool stop_ = false;
    std::vector<std::thread> threads_;  // started by the first want()
};

}  // namespace nyan::render
