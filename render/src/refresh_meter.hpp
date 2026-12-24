#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace nyan::render {

// Smooth motion: the display's refresh period, as the median of the last calls' intervals (it
// follows a rate change within a few dozen refreshes). Only used to tell whether the display is
// faster than the game: if not, there is nothing to show between frames, and each refresh shows the
// frame itself.
struct RefreshMeter {
    std::array<double, 31> samples{};
    size_t count = 0, next = 0;
    void add(double interval) {
        if (!(interval > 0.0) || interval > 0.25) return;
        samples[next] = interval;
        next = (next + 1) % samples.size();
        count = std::min(count + 1, samples.size());
    }
    // 0 until enough intervals were seen.
    double period() const {
        if (count < 8) return 0.0;
        std::array<double, 31> sorted = samples;
        std::sort(sorted.begin(), sorted.begin() + static_cast<long>(count));
        return sorted[count / 2];
    }
};

}  // namespace nyan::render
