#include "nyan/luca/thumbnail.hpp"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace nyan::luca {

ThumbnailRules ThumbnailRules::kanon() { return {222, 125}; }
ThumbnailRules ThumbnailRules::cartagra() { return {328, 184}; }
ThumbnailRules ThumbnailRules::summerPockets() { return {320, 180}; }
ThumbnailRules ThumbnailRules::air() { return {222, 125}; }
ThumbnailRules ThumbnailRules::lunaria() { return {408, 230}; }
ThumbnailRules ThumbnailRules::loopers() { return {368, 208}; }
ThumbnailRules ThumbnailRules::littleBusters() { return {228, 128}; }

ThumbnailRules thumbnailRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi: return {264, 149};  // KOUSAI_TOSHI.exe 0x140331130
        case LucaGame::Cartagra: return ThumbnailRules::cartagra();
        case LucaGame::SummerPocketsRB: return ThumbnailRules::summerPockets();
        case LucaGame::SnowGlobe: return {286, 161};  // planetarian_SnowGlobe.exe 0x1402faa00
        case LucaGame::Air: return ThumbnailRules::air();
        case LucaGame::Lunaria: return ThumbnailRules::lunaria();
        case LucaGame::Loopers: return ThumbnailRules::loopers();
        case LucaGame::LittleBusters: return ThumbnailRules::littleBusters();
        case LucaGame::Harmonia: return {368, 208};  // HarmoniaFHD.exe 0x1402d4380
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return ThumbnailRules::kanon();
}

// ---- the scaler

namespace {

constexpr double kPi = 3.141592653589793;
constexpr double kPiSquared = 9.869604401089358;
constexpr double kLobes = 3.0;

double windowedSine(double x) {
    if (std::fabs(x) < 2.220446049250313e-16) return 1.0;
    if (std::fabs(x) >= kLobes) return 0.0;
    return std::sin((x * kPi) / kLobes) * std::sin(x * kPi) / ((x * kPiSquared * x) / kLobes);
}

// For each target pixel which source pixels it is made of, and how much of each.
struct Taps {
    int count = 0;  // per target pixel; none if both sizes are the same
    std::vector<int> index;
    std::vector<double> weight;
};

Taps makeTaps(int from, int to) {
    Taps taps;
    if (from == to) return taps;
    const bool smaller = to < from;
    taps.count = smaller ? static_cast<int>((static_cast<int64_t>(from) * 6 - 1 + to) / to) : 6;
    const size_t all = static_cast<size_t>(taps.count) * static_cast<size_t>(to);
    taps.index.resize(all);
    taps.weight.resize(all);
    for (int i = 0; i < to; ++i) {
        int* const index = &taps.index[static_cast<size_t>(i) * static_cast<size_t>(taps.count)];
        double* const weight = &taps.weight[static_cast<size_t>(i) * static_cast<size_t>(taps.count)];
        const double center = ((i + 0.5) * from) / to;
        const double first = smaller ? std::floor(((i - 3 + 0.5) * from) / to + 0.5) : std::floor((center - kLobes) + 0.5);
        int source = static_cast<int>(first);
        double x = (source + 0.5) - center, sum = 0.0;
        for (int k = 0; k < taps.count; ++k, ++source) {
            if (smaller) x = ((source + 0.5) * to) / from - (i + 0.5);
            index[k] = std::clamp(source, 0, from - 1);
            weight[k] = windowedSine(x);
            sum += weight[k];
            x += 1.0;
        }
        for (int k = 0; k < taps.count; ++k) weight[k] /= sum;
    }
    return taps;
}

// The smallest and the largest value of the source pixels, -1 before the first.
struct Limits {
    int low = -1, high = -1;
    void add(int v) {
        if (low == -1 || v < low) low = v;
        if (high == -1 || high < v) high = v;
    }
    uint8_t hold(double v) const {
        double r = high;
        if (v <= high) r = v >= low ? v : low;
        return static_cast<uint8_t>(static_cast<int>(r));
    }
};

// One direction. `line` is the way from one pixel to the next along it, `across` to the next line of `lines`.
struct Pass {
    int from = 0, to = 0, lines = 0;
    size_t line = 0, across = 0, lineTo = 0, acrossTo = 0;
    bool columns = false;
};

void scalePass(const Pass& p, bool shrinkingWidth, const uint8_t* from, uint8_t* to) {
    const Taps taps = makeTaps(p.from, p.to);
    for (int l = 0; l < p.lines; ++l) {
        for (int i = 0; i < p.to; ++i) {
            const uint8_t* const source = from + static_cast<size_t>(l) * p.across;
            const int* const index = taps.count ? &taps.index[static_cast<size_t>(i) * static_cast<size_t>(taps.count)] : nullptr;
            const double* const weight = taps.count ? &taps.weight[static_cast<size_t>(i) * static_cast<size_t>(taps.count)] : nullptr;
            for (size_t c = 0; c < 3; ++c) {
                Limits limits;
                // The pixels it covers; when the width grows, those it is made of. The width decides for the columns too.
                if (shrinkingWidth) {
                    const int first = static_cast<int>(static_cast<int64_t>(i) * p.from / p.to);
                    const int last = std::min(static_cast<int>(static_cast<int64_t>(i + 1) * p.from / p.to), p.from - 1);
                    for (int s = first; s <= last; ++s) limits.add(source[static_cast<size_t>(s) * p.line + c]);
                }
                double value = 0.0001, sum = 0.0;
                for (int k = 0; k < taps.count; ++k) {
                    const int v = source[static_cast<size_t>(index[k]) * p.line + c];
                    if (!shrinkingWidth) limits.add(v);
                    value += v * weight[k];
                    sum += weight[k];
                }
                // Without taps the exe divides by nothing in the columns and takes the pixel itself in the rows. As the
                // limits are not set then, unless the width shrinks, the result is 255.
                if (p.columns || sum != 0.0) value /= sum;
                else value = source[static_cast<size_t>(std::min(i, p.from - 1)) * p.line + c];
                to[static_cast<size_t>(l) * p.acrossTo + static_cast<size_t>(i) * p.lineTo + c] = limits.hold(value);
            }
        }
    }
}

}  // namespace

ThumbnailImage scaleThumbnail(const ThumbnailImage& from, int width, int height) {
    if (from.channels != 3 || from.width <= 0 || from.height <= 0 || width <= 0 || height <= 0 ||
        from.pixels.size() != static_cast<size_t>(from.width) * static_cast<size_t>(from.height) * 3)
        fail("scaling a save's picture: only three channels and real sizes");
    if (from.width == width && from.height == height) return from;  // Kanon.exe 0x14025bda0, 0x140261940

    const size_t w = static_cast<size_t>(width) * 3, fromW = static_cast<size_t>(from.width) * 3;
    const bool shrinkingWidth = width < from.width;
    Bytes rows(w * static_cast<size_t>(from.height));
    scalePass({from.width, width, from.height, 3, fromW, 3, w, false}, shrinkingWidth, from.pixels.data(), rows.data());

    ThumbnailImage out;
    out.width = width;
    out.height = height;
    out.pixels.resize(w * static_cast<size_t>(height));
    scalePass({from.height, height, width, w, 3, w, 3, true}, shrinkingWidth, rows.data(), out.pixels.data());
    return out;
}

ThumbnailImage fromDib24(ByteSpan rows, int width, int height) {
    if (width <= 0 || height <= 0) fail("a save's picture without a size");
    const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height), pitch = ((w + 1) * 3) & ~size_t{3};
    if (rows.size() < pitch * h) fail("a save's picture is cut short");
    ThumbnailImage out;
    out.width = width;
    out.height = height;
    out.pixels.resize(w * h * 3);
    for (size_t y = 0; y < h; ++y) {
        const uint8_t* from = &rows[(h - 1 - y) * pitch];
        uint8_t* to = &out.pixels[y * w * 3];
        for (size_t x = 0; x < w; ++x, from += 3, to += 3) {
            to[0] = from[2];
            to[1] = from[1];
            to[2] = from[0];
        }
    }
    return out;
}

// ---- PNG

namespace {

constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
constexpr size_t kIdatSize = 8192;
constexpr int kColorRgb = 2, kColorPalette = 3, kColorRgba = 6;

void put32(Bytes& out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<uint8_t>(v >> shift));
}
uint32_t get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3];
}

void putChunk(Bytes& out, const char* type, ByteSpan data) {
    put32(out, static_cast<uint32_t>(data.size()));
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    put32(out, static_cast<uint32_t>(crc32(0, &out[start], static_cast<uInt>(out.size() - start))));
}

uint8_t paeth(int left, int up, int upLeft) {
    const int p = left + up - upLeft, a = std::abs(p - left), b = std::abs(p - up), c = std::abs(p - upLeft);
    return static_cast<uint8_t>(a <= b && a <= c ? left : b <= c ? up : upLeft);
}

// What a filter takes for the byte at x: 0 none, 1 left, 2 up, 3 their mean, 4 the nearest of three.
uint8_t predicted(int filter, const uint8_t* row, const uint8_t* above, size_t x, size_t pixel) {
    const int left = x >= pixel ? row[x - pixel] : 0, up = above[x], upLeft = x >= pixel ? above[x - pixel] : 0;
    switch (filter) {
        case 1: return static_cast<uint8_t>(left);
        case 2: return static_cast<uint8_t>(up);
        case 3: return static_cast<uint8_t>((left + up) / 2);
        case 4: return paeth(left, up, upLeft);
        default: return 0;
    }
}

int colorType(int channels) { return channels == 1 ? kColorPalette : channels == 3 ? kColorRgb : kColorRgba; }

}  // namespace

Bytes writeThumbnail(const ThumbnailImage& image) {
    const size_t w = static_cast<size_t>(image.width), h = static_cast<size_t>(image.height), pixel = static_cast<size_t>(image.channels);
    if (image.width <= 0 || image.height <= 0 || (pixel != 1 && pixel != 3 && pixel != 4) || image.pixels.size() != w * h * pixel ||
        (pixel == 1 && image.palette.size() != 256))
        fail("writing a save's picture: no such picture");

    Bytes out(std::begin(kSignature), std::end(kSignature));
    Bytes header;
    put32(header, static_cast<uint32_t>(w));
    put32(header, static_cast<uint32_t>(h));
    header.insert(header.end(), {8, static_cast<uint8_t>(colorType(image.channels)), 0, 0, 0});
    putChunk(out, "IHDR", header);
    if (pixel == 1) {
        Bytes colors, alphas;
        for (const auto& c : image.palette) {
            colors.insert(colors.end(), {c[0], c[1], c[2]});
            alphas.push_back(c[3]);
        }
        putChunk(out, "PLTE", colors);
        putChunk(out, "tRNS", alphas);
    }

    // The rows, each with the filter that leaves the smallest differences, the first of those that are equal. libpng
    // does not filter places in a palette.
    const size_t pitch = w * pixel;
    Bytes rows, line(pitch), best(pitch);
    rows.reserve((pitch + 1) * h);
    const Bytes nothing(pitch);
    for (size_t y = 0; y < h; ++y) {
        const uint8_t* const row = &image.pixels[y * pitch];
        const uint8_t* const above = y ? row - pitch : nothing.data();
        int bestFilter = 0;
        uint64_t smallest = UINT64_MAX;
        for (int filter = 0; filter < (pixel == 1 ? 1 : 5); ++filter) {
            uint64_t sum = 0;
            for (size_t x = 0; x < pitch; ++x) {
                line[x] = static_cast<uint8_t>(row[x] - predicted(filter, row, above, x, pixel));
                sum += line[x] < 128 ? line[x] : 256u - line[x];
            }
            if (sum >= smallest) continue;
            smallest = sum;
            bestFilter = filter;
            best.swap(line);
        }
        rows.push_back(static_cast<uint8_t>(bestFilter));
        rows.insert(rows.end(), best.begin(), best.end());
    }

    // A small picture gets a small window, as libpng does it.
    int windowBits = 15;
    if (rows.size() <= 16384)
        for (size_t half = size_t{1} << (windowBits - 1); rows.size() + 262 <= half; half >>= 1) --windowBits;
    z_stream z{};
    if (deflateInit2(&z, 6, Z_DEFLATED, windowBits, 8, pixel == 1 ? Z_DEFAULT_STRATEGY : Z_FILTERED) != Z_OK) fail("zlib does not start");
    Bytes packed(deflateBound(&z, static_cast<uLong>(rows.size())) + 64);
    z.next_in = rows.data();
    z.avail_in = static_cast<uInt>(rows.size());
    z.next_out = packed.data();
    z.avail_out = static_cast<uInt>(packed.size());
    const int result = deflate(&z, Z_FINISH);
    packed.resize(z.total_out);
    deflateEnd(&z);
    if (result != Z_STREAM_END) fail("zlib does not pack a save's picture");
    // libpng then notes in zlib's two bytes the smallest window that would have done (Kanon.exe 0x14037d2b0).
    if (int bits = packed[0] >> 4; rows.size() <= 16384 && bits > 0) {
        while (bits > 0 && rows.size() <= size_t{1} << (bits + 7)) --bits;
        packed[0] = static_cast<uint8_t>((packed[0] & 15) | bits << 4);
        const int level = packed[1] & 0xe0;
        packed[1] = static_cast<uint8_t>(level + 31 - ((packed[0] << 8) + level) % 31);
    }
    // Kanon.exe 0x14037e160. The last chunk is empty if the others were filled to the last byte.
    size_t at = 0;
    for (; packed.size() - at >= kIdatSize; at += kIdatSize) putChunk(out, "IDAT", ByteSpan(packed).subspan(at, kIdatSize));
    putChunk(out, "IDAT", ByteSpan(packed).subspan(at));
    putChunk(out, "IEND", {});
    return out;
}

namespace {

[[noreturn]] void damaged(const char* why) { fail(std::string("a save's picture can't be read: ") + why); }

// A PNG's chunks and the pixels in them as libpng goes through them, so that a damaged file fails where it does for the
// exe and is read where the exe reads it: up to the last row and the end of the chunk it lies in, no further.
class PngReader {
public:
    explicit PngReader(ByteSpan png) : png_(png) {}
    ~PngReader() {
        if (unpacking_) inflateEnd(&z_);
    }
    PngReader(const PngReader&) = delete;
    PngReader& operator=(const PngReader&) = delete;

    ByteSpan take(size_t size) {  // Kanon.exe 0x140287720
        if (size > png_.size() - at_) damaged("cut short");
        at_ += size;
        return png_.subspan(at_ - size, size);
    }

    // The next chunk's name; its size is in left().
    std::string next() {
        const ByteSpan head = take(8);
        left_ = get32(&head[0]);
        if (left_ > 0x7fffffff) damaged("a chunk's size");
        for (size_t i = 4; i < 8; ++i)
            if (head[i] < 'A' || head[i] > 'z' || (head[i] > 'Z' && head[i] < 'a')) damaged("a chunk's name");
        crc_ = crc32(0, &head[4], 4);
        return {reinterpret_cast<const char*>(&head[4]), 4};
    }
    size_t left() const { return left_; }

    ByteSpan data(size_t size) {
        const ByteSpan bytes = take(size);
        crc_ = crc32(crc_, bytes.data(), static_cast<uInt>(size));
        left_ -= size;
        return bytes;
    }
    // Whether the check value behind the chunk, whose remaining bytes are skipped, is right. For the chunks a PNG needs
    // a wrong one is only a warning to the exe's libpng (Kanon.exe 0x140372130): what follows decides.
    bool finish() {
        data(left_);
        return get32(take(4).data()) == crc_;
    }

    // Unpacks as many bytes, from this IDAT chunk and those behind it (Kanon.exe 0x1403774d0).
    void unpack(uint8_t* to, size_t size) {
        z_.next_out = to;
        z_.avail_out = static_cast<uInt>(size);
        do {
            const int result = step();
            if (result == Z_STREAM_END) {
                ended_ = true;
                break;
            }
            if (result != Z_OK) damaged("the pixels don't unpack");
        } while (z_.avail_out > 0);
        if (z_.avail_out > 0) damaged("too few pixels");
    }
    // After the last row. What zlib finds wrong now (its check value, or more pixels) is only a warning, but if there are
    // more pixels all of them have to be there.
    void endPixels() {
        if (!ended_) {
            Bytes unused(1024);
            size_t more = 0;
            do {
                z_.next_out = unused.data();
                z_.avail_out = static_cast<uInt>(unused.size());
                if (step() != Z_OK) break;
                more += unused.size() - z_.avail_out;
            } while (more != 0);
        }
        finish();
    }

private:
    int step() {
        if (!unpacking_) {
            if (inflateInit2(&z_, 0) != Z_OK) fail("zlib does not start");  // 0: a window as the data says
            unpacking_ = true;
        }
        if (z_.avail_in == 0) {
            while (left_ == 0) {
                finish();
                if (next() != "IDAT") damaged("too few pixels");
            }
            const ByteSpan bytes = data(std::min(left_, kIdatSize));
            z_.next_in = const_cast<Bytef*>(bytes.data());
            z_.avail_in = static_cast<uInt>(bytes.size());
        }
        return inflate(&z_, Z_NO_FLUSH);
    }

    ByteSpan png_;
    size_t at_ = 0, left_ = 0;
    uLong crc_ = 0;
    z_stream z_{};
    bool unpacking_ = false, ended_ = false;
};

// The chunks a PNG can do without that the exe's libpng reads something from.
bool knownChunk(std::string_view name) {
    constexpr std::string_view kKnown[] = {"bKGD", "cHRM", "gAMA", "hIST", "oFFs", "pCAL", "sCAL", "pHYs", "sBIT",
                                           "sRGB", "iCCP", "sPLT", "tEXt", "tIME", "tRNS", "zTXt", "iTXt"};
    return std::find(std::begin(kKnown), std::end(kKnown), name) != std::end(kKnown);
}

}  // namespace

ThumbnailImage readThumbnail(ByteSpan png) {
    PngReader reader(png);
    if (const ByteSpan signature = reader.take(sizeof kSignature); !std::equal(signature.begin(), signature.end(), std::begin(kSignature)))
        damaged("no PNG");

    ThumbnailImage out;
    Bytes colors, alphas;
    for (bool header = false;;) {
        const std::string type = reader.next();
        if (type == "IDAT") {
            if (!header) damaged("no header");
            break;
        }
        const size_t size = reader.left();
        const ByteSpan data = reader.data(size);
        const bool needed = (type[0] & 0x20) == 0;
        // Kanon.exe 0x14036a190: what libpng doesn't know it passes over even before the header
        if (!header && type != "IHDR" && (needed || knownChunk(type))) damaged("no header");
        if (!reader.finish() && !needed) continue;
        if (type == "IHDR") {
            if (header || size != 13) damaged("header");
            const uint32_t w = get32(&data[0]), h = get32(&data[4]);
            if (!w || !h || w > 0x7fff || h > 0x7fff || data[10] || data[11]) damaged("header");
            if (data[8] != 8 || data[12]) damaged("not of eight bits, or interlaced");
            if (data[9] != kColorRgb && data[9] != kColorPalette && data[9] != kColorRgba) damaged("another kind of colors");
            out.width = static_cast<int>(w);
            out.height = static_cast<int>(h);
            out.channels = data[9] == kColorPalette ? 1 : data[9] == kColorRgb ? 3 : 4;
            header = true;
        } else if (type == "PLTE") {
            if (out.channels != 1) continue;
            if (size % 3 || size > 768 || !colors.empty()) damaged("palette");
            colors.assign(data.begin(), data.end());
        } else if (type == "tRNS") {
            if (!colors.empty() && size <= colors.size() / 3) alphas.assign(data.begin(), data.end());
        } else if (needed) {
            damaged(type == "IEND" ? "no pixels" : "an unknown chunk");
        }
    }

    const size_t pixel = static_cast<size_t>(out.channels), pitch = static_cast<size_t>(out.width) * pixel, h = static_cast<size_t>(out.height);
    if (pixel == 1) {  // never tried on the PC: all exes copy the palette over their own stack and would crash
        if (colors.empty()) damaged("no palette");
        out.palette.resize(colors.size() / 3);
        for (size_t i = 0; i < out.palette.size(); ++i)
            out.palette[i] = {colors[i * 3], colors[i * 3 + 1], colors[i * 3 + 2], i < alphas.size() ? alphas[i] : uint8_t{255}};
    }

    out.pixels.resize(pitch * h);
    Bytes line(pitch + 1);
    const Bytes nothing(pitch);
    for (size_t y = 0; y < h; ++y) {
        reader.unpack(line.data(), line.size());
        if (line[0] > 4) damaged("an unknown filter");
        uint8_t* const row = &out.pixels[y * pitch];
        const uint8_t* const above = y ? row - pitch : nothing.data();
        for (size_t x = 0; x < pitch; ++x) row[x] = static_cast<uint8_t>(line[x + 1] + predicted(line[0], row, above, x, pixel));
    }
    reader.endPixels();
    return out;
}

}  // namespace nyan::luca
