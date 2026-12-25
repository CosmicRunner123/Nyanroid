#include "nyan/luca/png_cache.hpp"

#include <algorithm>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/luca/game_files.hpp"

namespace nyan::luca {

void PngCache::open(int first, int count) {
    const std::lock_guard<std::mutex> hold(lock_);
    first_ = first;
    entries_.assign(static_cast<size_t>(std::max(count, 0)), nullptr);
    ++opening_;
}

void PngCache::close() {
    const std::lock_guard<std::mutex> hold(lock_);
    entries_.clear();
    ++opening_;
}

std::shared_ptr<const ThumbnailImage>* PngCache::entry(int id) {
    if (id < first_ || id - first_ >= static_cast<int>(entries_.size())) return nullptr;
    return &entries_[static_cast<size_t>(id - first_)];
}

bool PngCache::decode(int id) {
    int opening = 0;
    {
        const std::lock_guard<std::mutex> hold(lock_);
        const auto* place = entry(id);
        if (!place) return false;
        if (*place) return true;
        opening = opening_;
    }
    if (!files_.has(FileKind::Images, id)) return false;
    static constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    std::shared_ptr<const ThumbnailImage> image;
    try {
        const Bytes file = files_.read(FileKind::Images, id);
        if (file.size() < sizeof kSignature || !std::equal(kSignature, kSignature + sizeof kSignature, file.begin())) return false;
        image = std::make_shared<const ThumbnailImage>(readThumbnail(file));
    } catch (const Error&) {
        return true;  // the exe marks it as failed and doesn't try a second time in this turn either (0x1401cca40)
    }
    const std::lock_guard<std::mutex> hold(lock_);
    if (opening != opening_) return false;
    if (auto* place = entry(id); place && !*place) *place = std::move(image);
    return true;
}

std::shared_ptr<const ThumbnailImage> PngCache::find(int id) const {
    const std::lock_guard<std::mutex> hold(lock_);
    const auto* place = const_cast<PngCache*>(this)->entry(id);
    return place ? *place : nullptr;
}

}  // namespace nyan::luca
