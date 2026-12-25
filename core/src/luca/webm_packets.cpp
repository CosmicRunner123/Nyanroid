#include "nyan/luca/webm_packets.hpp"

#include <algorithm>
#include <bit>

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

// The elements of Matroska that matter here (the container WebM is a part of).
enum ElementId : uint32_t {
    kEbml = 0x1a45dfa3,
    kSegment = 0x18538067,
    kTracks = 0x1654ae6b,
    kTrackEntry = 0xae,
    kTrackNumber = 0xd7,
    kTrackType = 0x83,
    kCodec = 0x86,
    kDefaultDuration = 0x23e383,
    kVideo = 0xe0,
    kPixelWidth = 0xb0,
    kPixelHeight = 0xba,
    kFrameRate = 0x2383e3,
    kCluster = 0x1f43b675,
    kSimpleBlock = 0xa3,
    kBlockGroup = 0xa0,
    kBlock = 0xa1,
};

// How many bytes a number of variable length takes, by its first one; 0 = not a number.
int lengthOf(uint8_t first) { return first == 0 ? 0 : std::countl_zero(first) + 1; }

}  // namespace

bool WebmPackets::element(uint64_t& at, uint64_t end, Element& out) const {
    uint8_t head[12] = {};
    if (at >= end) return false;
    const size_t have = static_cast<size_t>(std::min<uint64_t>(sizeof head, end - at));
    file_->readAt(offset_ + at, head, have);
    const int idLength = lengthOf(head[0]);
    if (idLength == 0 || idLength > 4 || static_cast<size_t>(idLength) >= have) return false;
    out.id = 0;
    for (int i = 0; i < idLength; ++i) out.id = out.id << 8 | head[i];
    const int sizeLength = lengthOf(head[idLength]);
    if (sizeLength == 0 || static_cast<size_t>(idLength + sizeLength) > have) return false;
    uint64_t length = head[idLength] & (0xffu >> sizeLength);
    bool unknown = length == (0xffu >> sizeLength);
    for (int i = 1; i < sizeLength; ++i) {
        length = length << 8 | head[idLength + i];
        unknown = unknown && head[idLength + i] == 0xff;
    }
    out.start = at + static_cast<uint64_t>(idLength + sizeLength);
    // A size of ones only means "not known": up to the end of what it lies in.
    out.end = unknown || length > end - out.start ? end : out.start + length;
    at = out.end;
    return true;
}

uint64_t WebmPackets::number(const Element& e) const {
    uint8_t b[8] = {};
    const size_t n = static_cast<size_t>(std::min<uint64_t>(sizeof b, e.end - e.start));
    file_->readAt(offset_ + e.start, b, n);
    uint64_t v = 0;
    for (size_t i = 0; i < n; ++i) v = v << 8 | b[i];
    return v;
}

double WebmPackets::real(const Element& e) const {
    const uint64_t bits = number(e);
    if (e.end - e.start == 4) return std::bit_cast<float>(static_cast<uint32_t>(bits));
    if (e.end - e.start == 8) return std::bit_cast<double>(bits);
    return 0;
}

void WebmPackets::tracks(const Element& list) {
    Element entry;
    for (uint64_t at = list.start; track_ == 0 && element(at, list.end, entry);) {
        if (entry.id != kTrackEntry) continue;
        uint64_t number = 0, type = 0, duration = 0;
        int width = 0, height = 0;
        double rate = 0;
        std::string codec;
        Element e;
        for (uint64_t in = entry.start; element(in, entry.end, e);) {
            switch (e.id) {
                case kTrackNumber: number = this->number(e); break;
                case kTrackType: type = this->number(e); break;
                case kDefaultDuration: duration = this->number(e); break;
                case kCodec: {
                    const Bytes name = file_->readAt(offset_ + e.start, static_cast<size_t>(std::min<uint64_t>(e.end - e.start, 32)));
                    codec.assign(name.begin(), std::find(name.begin(), name.end(), uint8_t(0)));
                    break;
                }
                case kVideo: {
                    Element v;
                    for (uint64_t inside = e.start; element(inside, e.end, v);) {
                        if (v.id == kPixelWidth) width = static_cast<int>(this->number(v));
                        if (v.id == kPixelHeight) height = static_cast<int>(this->number(v));
                        if (v.id == kFrameRate) rate = real(v);
                    }
                    break;
                }
                default: break;
            }
        }
        if (type != 1 || number == 0) continue;
        if (codec == "V_VP9") codec_ = VideoCodec::Vp9;
        else if (codec == "V_VP8") codec_ = VideoCodec::Vp8;
        else fail("WebM: a movie in the format " + codec);
        if (width <= 0 || height <= 0 || width > 16384 || height > 16384) fail("WebM: a movie of a wrong size");
        track_ = number, width_ = width, height_ = height;
        frameRate_ = rate, defaultDuration_ = duration;
    }
}

WebmPackets::WebmPackets(std::shared_ptr<const RandomAccessFile> file, uint64_t offset, uint64_t size)
    : file_(std::move(file)), offset_(offset), size_(size) {
    if (offset_ > file_->size() || size_ > file_->size() - offset_) fail("WebM: the movie ends after its file");
    Element top;
    uint64_t at = 0;
    if (!element(at, size_, top) || top.id != kEbml) fail("WebM: not a WebM movie");
    while (element(at, size_, top) && top.id != kSegment) {}
    if (top.id != kSegment) fail("WebM: no segment");
    segmentEnd_ = top.end;
    Element e;
    for (uint64_t in = top.start; first_ == 0;) {
        const uint64_t begin = in;
        if (!element(in, segmentEnd_, e)) break;
        if (e.id == kTracks) tracks(e);
        if (e.id == kCluster) first_ = begin;
    }
    if (track_ == 0) fail("WebM: no track with pictures");
    if (first_ == 0) first_ = segmentEnd_;
    at_ = first_;
}

void WebmPackets::rewind() {
    at_ = first_;
    clusterEnd_ = 0;
    laced_.clear();
    nextLaced_ = 0;
}

// A block: the track's number, i16 time in the cluster, u8 flags (bits 1 and 2: how several packets are put together), then
// the packets.
bool WebmPackets::block(const Element& e, Bytes& packet) {
    uint8_t head[12] = {};
    const size_t have = static_cast<size_t>(std::min<uint64_t>(sizeof head, e.end - e.start));
    file_->readAt(offset_ + e.start, head, have);
    const int n = lengthOf(head[0]);
    if (n == 0 || static_cast<size_t>(n + 3) > have) return false;
    uint64_t track = head[0] & (0xffu >> n);
    for (int i = 1; i < n; ++i) track = track << 8 | head[i];
    if (track != track_) return false;
    uint64_t at = e.start + static_cast<uint64_t>(n + 3);
    const int lacing = head[n + 2] >> 1 & 3;
    laced_.clear();
    nextLaced_ = 0;
    if (lacing == 0) {
        laced_.push_back({at, e.end - at});
    } else {
        // Not used by any movie of the games, but part of the format libwebm reads.
        const Bytes data = file_->readAt(offset_ + at, static_cast<size_t>(e.end - at));
        size_t p = 0;
        const auto byte = [&]() -> uint8_t {
            if (p >= data.size()) fail("WebM: damaged block");
            return data[p++];
        };
        const size_t count = size_t(byte()) + 1;
        std::vector<int64_t> sizes(count, 0);
        int64_t sum = 0;
        if (lacing == 1) {
            for (size_t i = 0; i + 1 < count; ++i) {
                uint8_t b;
                do sizes[i] += b = byte();
                while (b == 0xff);
                sum += sizes[i];
            }
        } else if (lacing == 3) {
            for (size_t i = 0; i + 1 < count; ++i) {
                const uint8_t first = byte();
                const int length = lengthOf(first);
                if (length == 0) fail("WebM: damaged block");
                int64_t v = first & (0xff >> length);
                for (int k = 1; k < length; ++k) v = v << 8 | byte();
                sizes[i] = i == 0 ? v : sizes[i - 1] + v - ((int64_t(1) << (7 * length - 1)) - 1);
                sum += sizes[i];
            }
        }
        const int64_t rest = static_cast<int64_t>(data.size() - p);
        if (lacing == 2) std::fill(sizes.begin(), sizes.end(), rest / static_cast<int64_t>(count));
        else sizes[count - 1] = rest - sum;
        for (const int64_t s : sizes) {
            if (s < 0 || static_cast<size_t>(s) > data.size() - p) fail("WebM: damaged block");
            laced_.push_back({at + p, static_cast<uint64_t>(s)});
            p += static_cast<size_t>(s);
        }
    }
    return next(packet);
}

bool WebmPackets::next(Bytes& packet) {
    while (nextLaced_ < laced_.size()) {
        const auto [at, length] = laced_[nextLaced_++];
        if (length == 0) continue;
        packet.resize(static_cast<size_t>(length));
        file_->readAt(offset_ + at, packet.data(), packet.size());
        return true;
    }
    Element e;
    for (;;) {
        const uint64_t end = clusterEnd_ ? clusterEnd_ : segmentEnd_;
        const uint64_t begin = at_;
        if (!element(at_, end, e)) {
            if (clusterEnd_ == 0 || clusterEnd_ >= segmentEnd_) return false;
            at_ = clusterEnd_;
            clusterEnd_ = 0;
            continue;
        }
        if (e.id == kCluster) {  // also inside a cluster whose size is not known
            at_ = e.start;
            clusterEnd_ = e.end;
        } else if (clusterEnd_ != 0 && (e.id == kSimpleBlock || e.id == kBlock)) {
            if (block(e, packet)) return true;
        } else if (clusterEnd_ != 0 && e.id == kBlockGroup) {
            at_ = e.start;  // its block is read like one that lies in the cluster; what else is in it is passed over
        }
        if (at_ <= begin) return false;
    }
}

}  // namespace nyan::luca
