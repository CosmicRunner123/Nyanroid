#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::luca {

enum class VideoCodec { Vp8, Vp9 };

// The packets of a WebM movie's first video track, one after another, read from the file as they are wanted: what the
// exe's demultiplexer hands to its decoder (Kanon.exe 0x1402ab530 on top of libwebm). Sound tracks are passed over: the
// movies of BGMOVIE.PAK have none.
class WebmPackets {
public:
    // The movie lies in `size` bytes of the file from `offset` on. Throws nyan::Error if it is no WebM movie with a track
    // of pictures in VP8 or VP9.
    WebmPackets(std::shared_ptr<const RandomAccessFile> file, uint64_t offset, uint64_t size);

    VideoCodec codec() const { return codec_; }
    int width() const { return width_; }
    int height() const { return height_; }
    double frameRate() const { return frameRate_; }             // the track's FrameRate, 0 = it has none
    uint64_t defaultDuration() const { return defaultDuration_; }  // nanoseconds, 0 = none

    // The next packet; false at the end.
    bool next(Bytes& packet);
    // Back to the first one.
    void rewind();

private:
    struct Element {
        uint32_t id = 0;
        uint64_t start = 0, end = 0;  // of its content, in the movie
    };
    bool element(uint64_t& at, uint64_t end, Element& out) const;
    uint64_t number(const Element& e) const;
    double real(const Element& e) const;
    void tracks(const Element& e);
    bool block(const Element& e, Bytes& packet);

    std::shared_ptr<const RandomAccessFile> file_;
    uint64_t offset_, size_;
    VideoCodec codec_ = VideoCodec::Vp9;
    int width_ = 0, height_ = 0;
    uint64_t track_ = 0;
    double frameRate_ = 0;
    uint64_t defaultDuration_ = 0;
    uint64_t first_ = 0, segmentEnd_ = 0;  // the first cluster, the end of the movie's segment
    uint64_t at_ = 0;                      // where the next element begins
    uint64_t clusterEnd_ = 0;              // 0 = between clusters
    std::vector<std::pair<uint64_t, uint64_t>> laced_;  // packets of a block that has several, start and size
    size_t nextLaced_ = 0;
};

}  // namespace nyan::luca
