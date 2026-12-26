#pragma once

#include <algorithm>
#include <cstddef>
#include <exception>
#include <thread>
#include <vector>

namespace nyan {

// Runs fn(from, to) over [0, n) in parts of at least `least`, on as many threads as there are parts
// (`most` at the most, this one with them), and waits for all. The parts must not depend on each
// other. What the earliest part throws is thrown here.
template <class Fn>
void parallelParts(size_t n, size_t least, Fn&& fn, size_t most = 8) {
    const size_t cores = std::max(1u, std::thread::hardware_concurrency());
    const size_t parts = std::max<size_t>(1, std::min({n / std::max<size_t>(least, 1), cores, most}));
    if (parts == 1) return fn(size_t{0}, n);
    std::vector<std::exception_ptr> failed(parts);
    const auto part = [&](size_t k) {
        try {
            fn(n * k / parts, n * (k + 1) / parts);
        } catch (...) {
            failed[k] = std::current_exception();
        }
    };
    std::vector<std::thread> threads;
    for (size_t k = 1; k < parts; ++k) threads.emplace_back(part, k);
    part(0);
    for (auto& t : threads) t.join();
    for (const auto& f : failed) {
        if (f) std::rethrow_exception(f);
    }
}

}  // namespace nyan
