#include "nyan/luca/bgmovie.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

// A file held in memory, for the reader below.
class SpanFile final : public RandomAccessFile {
public:
    explicit SpanFile(ByteSpan data) : data_(data) {}
    uint64_t size() const override { return data_.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > data_.size() || length > data_.size() - offset) fail("BGMOVIE: read past the end");
        if (length) std::memcpy(dst, data_.data() + offset, length);
    }

private:
    ByteSpan data_;
};

// The exe's reader: a number that doesn't fit in what is left is 0 and takes nothing.
struct LenientReader {
    const RandomAccessFile& file;
    uint64_t size;
    uint64_t pos = 0;

    uint32_t take(size_t bytes) {
        if (size - pos < bytes) return 0;
        uint8_t b[4] = {};
        file.readAt(pos, b, bytes);
        pos += bytes;
        return readLE32(b);
    }
    int i8() { return static_cast<int8_t>(take(1)); }
    int i16() { return static_cast<int16_t>(take(2)); }
    int32_t i32() { return static_cast<int32_t>(take(4)); }

    // A movie: its size, then the movie itself. One that would end after the file isn't there at all.
    void movie(uint64_t& offset, uint64_t& length) {
        const int32_t n = i32();
        if (n <= 0 || static_cast<uint64_t>(n) > size - pos) return;
        offset = pos;
        length = static_cast<uint64_t>(n);
        pos += length;
    }
};

}  // namespace

bool isBgMovie(ByteSpan data) { return data.size() >= 3 && std::memcmp(data.data(), "MVT", 3) == 0; }

BgMovie readBgMovie(const RandomAccessFile& file) {
    LenientReader in{file, file.size()};
    uint8_t name[4] = {};
    if (in.size < 4) fail("Not a BGMOVIE file");
    file.readAt(0, name, 4);
    if (!isBgMovie(name) || name[3] != 0) fail("Not a BGMOVIE file");
    in.pos = 4;
    BgMovie m;
    m.width = in.i16(), m.height = in.i16();
    m.shownWidth = in.i16(), m.shownHeight = in.i16();
    m.anchorX = in.i16(), m.anchorY = in.i16();
    in.i16(), in.i16();
    m.statedRate = static_cast<int8_t>(in.i16());  // the exe keeps the low byte
    m.loop = in.i8() != 0;
    m.layout = static_cast<BgMovieLayout>(in.i8());
    m.option = in.i8();
    m.keepLast = in.i8() != 0;
    if (const int32_t skipped = in.i32(); skipped != 0) {
        if (in.size - in.pos >= 512) in.pos = (in.pos + 511) / 512 * 512;
        if (skipped > 0 && static_cast<uint64_t>(skipped) <= in.size - in.pos) in.pos += static_cast<uint64_t>(skipped);
    }
    in.movie(m.movieOffset, m.movieSize);
    if (m.movieSize != 0) {
        in.movie(m.smallOffset, m.smallSize);
        if (m.smallSize != 0) m.smallWidth = in.i16(), m.smallHeight = in.i16();
    }
    m.consumed = in.pos;
    return m;
}

BgMovie readBgMovie(ByteSpan data) { return readBgMovie(SpanFile(data)); }

double bgMovieFrameRate(double stated, uint64_t duration, MovieRateRule rule) {
    const double rate = static_cast<double>(static_cast<int>(stated + 0.5));
    if (rate != 0.0) return rate;
    // Without a duration either, CARTAGRA.exe divides by 0.
    if (rule == MovieRateRule::Thirty || duration == 0) return 30.0;
    // CARTAGRA.exe 0x1404700a0 is round(): halves away from 0.
    const double perSecond = std::round(1000.0 / (static_cast<double>(duration) / 1000000.0));
    return static_cast<double>(static_cast<int>(perSecond + 0.5));
}

double bgMovieDueTime(int64_t n, double rate) {
    return std::max(0.0, static_cast<double>(n) * 1000.0 / rate - 1000.0 / rate);
}

}  // namespace nyan::luca
