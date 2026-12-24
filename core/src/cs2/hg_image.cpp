#include "nyan/cs2/hg_image.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <system_error>
#include <thread>

#if defined(__SSE2__)
#include <emmintrin.h>
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#include "nyan/common/zlib_util.hpp"
#include "stb_image.h"

namespace nyan::cs2 {
namespace {

// LSB-first bit reader over the zero-run command stream.
class BitReader {
public:
    explicit BitReader(ByteSpan data) : data_(data) {}

    uint32_t bit() {
        if (pos_ >= data_.size() * 8) fail("HG command stream exhausted");
        uint32_t b = (data_[pos_ >> 3] >> (pos_ & 7)) & 1;
        ++pos_;
        return b;
    }

    uint32_t eliasGamma() {
        // Away from the end, 57 bits or more at once; a code is its zeros, a one and as many bits.
        if (const size_t at = pos_ >> 3; at + 8 <= data_.size()) {
            const uint64_t w = (readLE32(data_.data() + at) | static_cast<uint64_t>(readLE32(data_.data() + at + 4)) << 32) >> (pos_ & 7);
            const int digits = w ? std::countr_zero(w) : 64;
            if (digits <= 28) {
                uint64_t rest = w >> digits >> 1;
                uint32_t value = 1;
                for (int k = 0; k < digits; ++k, rest >>= 1) value = value << 1 | static_cast<uint32_t>(rest & 1);
                pos_ += 2 * static_cast<size_t>(digits) + 1;
                return value;
            }
        }
        int digits = 0;
        while (!bit()) {
            if (++digits > 31) fail("HG command stream has an invalid Elias gamma code");
        }
        uint32_t value = 1u << digits;
        while (digits--) {
            if (bit()) value |= 1u << digits;
        }
        return value;
    }

private:
    ByteSpan data_;
    size_t pos_ = 0;
};

Bytes unrle(ByteSpan data, ByteSpan cmd) {
    BitReader bits(cmd);
    bool copy = bits.bit() != 0;
    uint32_t total = bits.eliasGamma();
    if (total > 512u * 1024 * 1024) fail("HG image too large");

    Bytes out = takePixels(total);  // every byte written below
    uint8_t* const o = out.data();
    size_t outPos = 0, dataPos = 0;
    // Most runs are short: 16 bytes are written whatever is asked where there is room, the next run
    // writes over the rest.
    while (outPos < total) {
        uint32_t n = bits.eliasGamma();
        if (n > total - outPos) fail("HG zero-run overflows output");
        const bool room = n <= 16 && total - outPos >= 16;
        if (copy) {
            if (n > data.size() - dataPos) fail("HG zero-run overflows input");
            if (room && data.size() - dataPos >= 16) std::memcpy(o + outPos, data.data() + dataPos, 16);
            else std::memcpy(o + outPos, data.data() + dataPos, n);
            dataPos += n;
        } else if (room) {
            std::memset(o + outPos, 0, 16);
        } else {
            std::memset(o + outPos, 0, n);
        }
        outPos += n;
        copy = !copy;
    }
    return out;
}

inline uint8_t unpackSigned(uint8_t c) {
    return (c & 1) ? static_cast<uint8_t>((c >> 1) ^ 0xFF) : static_cast<uint8_t>(c >> 1);
}

// The image's bytes from the four streams' 2-bit parts: byte 4i + k takes bits 2k of s1[i] (its top
// two), s2[i], s3[i] and s4[i], then the sign folded back (unpackSigned).
void weave(const uint8_t* s1, const uint8_t* s2, const uint8_t* s3, const uint8_t* s4, uint8_t* o, size_t n) {
    typedef uint8_t B16 __attribute__((vector_size(16)));
    size_t i = 0;
#if defined(__SSE2__) || defined(__ARM_NEON)
    auto load = [](const uint8_t* p) {
        B16 v;
        std::memcpy(&v, p, 16);
        return v;
    };
    for (; i + 16 <= n; i += 16, o += 64) {
        const B16 a = load(s1 + i), b = load(s2 + i), c = load(s3 + i), d = load(s4 + i);
        auto part = [&](int k) {
            const B16 v = (((a >> 2 * k) & 3) << 6) | (((b >> 2 * k) & 3) << 4) | (((c >> 2 * k) & 3) << 2) | ((d >> 2 * k) & 3);
            return (v >> 1) ^ (B16{} - (v & 1));
        };
        const B16 p[4] = {part(0), part(1), part(2), part(3)};
#if defined(__SSE2__)
        __m128i q[4];
        std::memcpy(q, p, sizeof q);
        const __m128i lo = _mm_unpacklo_epi8(q[0], q[1]), hi = _mm_unpackhi_epi8(q[0], q[1]);
        const __m128i lo2 = _mm_unpacklo_epi8(q[2], q[3]), hi2 = _mm_unpackhi_epi8(q[2], q[3]);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(o), _mm_unpacklo_epi16(lo, lo2));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(o + 16), _mm_unpackhi_epi16(lo, lo2));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(o + 32), _mm_unpacklo_epi16(hi, hi2));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(o + 48), _mm_unpackhi_epi16(hi, hi2));
#else
        uint8x16x4_t q;
        std::memcpy(&q, p, sizeof q);
        vst4q_u8(o, q);
#endif
    }
#endif
    for (; i < n; ++i) {
        for (int k = 0; k < 4; ++k) {
            *o++ = unpackSigned(static_cast<uint8_t>((((s1[i] >> 2 * k) & 3) << 6) | (((s2[i] >> 2 * k) & 3) << 4) |
                                                     (((s3[i] >> 2 * k) & 3) << 2) | ((s4[i] >> 2 * k) & 3)));
        }
    }
}

uint32_t strideFor(uint32_t width, uint32_t depthBytes) {
    return (width * depthBytes + 3) & ~3u;
}

// What the frame headers need of ByteReader, over a file: a little read at each place they jump to.
class FileReader {
public:
    explicit FileReader(const RandomAccessFile& file) : file_(file), size_(static_cast<size_t>(file.size())) {}

    size_t size() const { return size_; }
    size_t pos() const { return pos_; }
    void seek(size_t pos) {
        if (pos > size_) fail("Unexpected end of HG image at offset " + std::to_string(pos));
        pos_ = pos;
    }
    void skip(size_t n) { take(n); }
    uint16_t u16() { return readLE16(take(2)); }
    uint32_t u32() { return readLE32(take(4)); }
    int32_t i32() { return static_cast<int32_t>(u32()); }
    std::string fixedString(size_t n) {
        const auto* s = reinterpret_cast<const char*>(take(n));
        return std::string(s, std::find(s, s + n, '\0'));
    }

private:
    const uint8_t* take(size_t n) {
        if (n > size_ - pos_) fail("Unexpected end of HG image at offset " + std::to_string(pos_));
        if (pos_ < at_ || pos_ + n > at_ + window_.size()) {
            at_ = pos_;
            window_.resize(std::min(std::max<size_t>(n, 512), size_ - pos_));
            file_.readAt(at_, window_.data(), window_.size());
        }
        const uint8_t* p = window_.data() + (pos_ - at_);
        pos_ += n;
        return p;
    }

    const RandomAccessFile& file_;
    size_t size_, pos_ = 0, at_ = 0;
    Bytes window_;
};

}  // namespace

Bytes hgProcessImage(ByteSpan rleData, ByteSpan rleCmd, uint32_t width, uint32_t height, uint32_t depthBytes) {
    if (width == 0 || height == 0) fail("HG image has zero size");
    if (depthBytes < 3 || depthBytes > 4) fail("HG image has unsupported bit depth");

    Bytes unrled = unrle(rleData, rleCmd);
    uint32_t stride = strideFor(width, depthBytes);
    size_t expected = static_cast<size_t>(stride) * height;
    if (unrled.size() < expected || unrled.size() % 4 != 0) fail("HG image data size mismatch");

    Bytes out = takePixels(unrled.size());
    const size_t quarter = unrled.size() / 4;
    const uint8_t* s1 = unrled.data();
    weave(s1, s1 + quarter, s1 + 2 * quarter, s1 + 3 * quarter, out.data(), quarter);
    recyclePixels(std::move(unrled));

    // Undo delta filtering: first row against the pixel to the left, later rows against the row above.
    for (uint32_t x = depthBytes; x < stride; ++x) out[x] += out[x - depthBytes];
    for (uint32_t y = 1; y < height; ++y) {
        uint8_t* line = out.data() + static_cast<size_t>(y) * stride;
        const uint8_t* prev = line - stride;
        uint32_t x = 0;
        for (; x + 16 <= stride; x += 16) {
            typedef uint8_t B16 __attribute__((vector_size(16)));
            B16 a, b;
            std::memcpy(&a, line + x, 16), std::memcpy(&b, prev + x, 16);
            a += b;
            std::memcpy(line + x, &a, 16);
        }
        for (; x < stride; ++x) line[x] += prev[x];
    }
    out.resize(expected);
    return out;
}

HgImage HgImage::parse(Bytes data) {
    HgImage img;
    img.data_ = std::move(data);
    ByteReader r(img.data_, "HG image");
    parseFrames(img, r);
    return img;
}

HgImage HgImage::open(std::shared_ptr<const RandomAccessFile> file) {
    if (!file) fail("Cannot open the HG image");
    if (file->size() <= 256 * 1024) return parse(file->readAll());
    HgImage img;
    img.file_ = std::move(file);
    FileReader r(*img.file_);
    parseFrames(img, r);
    return img;
}

template <class Reader>
void HgImage::parseFrames(HgImage& img, Reader& r) {
    std::string sig = r.fixedString(4);
    uint32_t headerSize = r.u32();
    uint32_t version = r.u32();
    if (headerSize < 12) fail("HG image header too small");
    r.seek(headerSize);
    if (sig == "HG-3") {
        img.version_ = 3;
        parseHg3(img, r);
    } else if (sig == "HG-2") {
        img.version_ = 2;
        parseHg2(img, r, version & 0xFFFF);
    } else {
        fail("Not an HG-2/HG-3 image");
    }
    if (img.frames_.empty()) fail("HG image has no frames");
}

template <class Reader>
void HgImage::parseHg3(HgImage& img, Reader& r) {
    for (size_t frameStart = r.pos();;) {
        r.seek(frameStart);
        uint32_t frameNext = r.u32();
        HgFrame f;
        f.id = r.u32();
        bool haveStdinfo = false;

        for (size_t tagStart = r.pos();;) {
            r.seek(tagStart);
            std::string tag = r.fixedString(8);
            uint32_t tagNext = r.u32();
            uint32_t tagLength = r.u32();
            size_t body = r.pos();
            if (body + tagLength > r.size()) fail("HG-3 tag '" + tag + "' runs past end of file");

            if (tag == "stdinfo") {
                f.width = r.u32();
                f.height = r.u32();
                f.bitDepth = r.u32();
                f.offsetX = r.i32();
                f.offsetY = r.i32();
                f.totalWidth = r.u32();
                f.totalHeight = r.u32();
                f.transparent = r.u32() != 0;
                f.baseX = r.i32();
                f.baseY = r.i32();
                haveStdinfo = true;
            } else if (tag.size() == 7 && tag.starts_with("img") && std::isdigit(static_cast<unsigned char>(tag[3]))) {
                uint32_t sliceStart = r.u32();
                uint32_t sliceLength = r.u32();
                f.standard.compressedData = r.u32();
                f.standard.decompressedData = r.u32();
                f.standard.compressedCmd = r.u32();
                f.standard.decompressedCmd = r.u32();
                f.standard.dataOffset = r.pos();
                if (sliceStart != 0 || (haveStdinfo && sliceLength != f.height)) {
                    f.encoding = HgEncoding::Unsupported;
                    f.unsupportedTag = "multi-slice " + tag;
                } else {
                    f.encoding = HgEncoding::Standard;
                }
            } else if (tag == "img_jpg") {
                f.encoding = HgEncoding::Jpeg;
                f.blobOffset = body;
                f.blobLength = tagLength;
            } else if (tag == "img_al") {
                f.alphaCompressed = r.u32();
                f.alphaDecompressed = r.u32();
                f.alphaOffset = r.pos();
                if (f.encoding == HgEncoding::Jpeg) f.encoding = HgEncoding::JpegWithAlpha;
            } else if (tag == "img_wbp") {
                f.encoding = HgEncoding::WebP;
                f.unsupportedTag = tag;
                f.blobOffset = body;
                f.blobLength = tagLength;
            } else if (tag.starts_with("ats") && tag.size() == 7) {
                HgAttribute a{};
                a.id = static_cast<uint32_t>(std::stoul(tag.substr(3)));
                a.x = r.i32();
                a.y = r.i32();
                a.width = r.u32();
                a.height = r.u32();
                a.color = r.u32();
                f.attributes.push_back(a);
            } else if (tag == "img_jpa") {
                f.encoding = HgEncoding::Unsupported;
                f.unsupportedTag = tag;
            }
            // cptype, imgmode and unknown tags carry nothing we need yet.

            if (tagNext == 0) break;
            tagStart += tagNext;
        }

        if (!haveStdinfo) fail("HG-3 frame is missing its stdinfo tag");
        img.frames_.push_back(std::move(f));
        if (frameNext == 0) break;
        frameStart += frameNext;
    }
}

template <class Reader>
void HgImage::parseHg2(HgImage& img, Reader& r, uint32_t type) {
    if (type != 0x10 && type != 0x20 && type != 0x25) fail("Unknown HG-2 version " + std::to_string(type));
    for (size_t frameStart = r.pos();;) {
        r.seek(frameStart);
        HgFrame f;
        f.width = r.u32();
        f.height = r.u32();
        f.bitDepth = r.u16();
        r.skip(2 + 8);  // depth/planes, unused slice fields
        f.standard.compressedData = r.u32();
        f.standard.decompressedData = r.u32();
        f.standard.compressedCmd = r.u32();
        f.standard.decompressedCmd = r.u32();
        f.totalWidth = f.width;
        f.totalHeight = f.height;
        uint32_t next = 0;
        uint32_t dataOffset = 0;
        if (type >= 0x20) {
            dataOffset = r.u32();
            f.id = r.u32();
            f.totalWidth = r.u32();
            f.totalHeight = r.u32();
            f.offsetX = r.i32();
            f.offsetY = r.i32();
            f.transparent = r.u32() != 0;
            next = r.u32();
        }
        if (type >= 0x25) {
            f.baseX = r.i32();
            f.baseY = r.i32();
        }
        f.standard.dataOffset = frameStart + 0x24 + dataOffset;
        f.encoding = HgEncoding::Standard;
        img.frames_.push_back(std::move(f));
        if (next == 0) break;
        frameStart += next;
    }
}

RgbaImage HgImage::decode(size_t frameIndex) const {
    if (frameIndex >= frames_.size()) fail("HG frame index out of range");
    const HgFrame& f = frames_[frameIndex];
    Bytes held;  // what was read of the file last
    auto slice = [&](size_t off, size_t len) -> ByteSpan {
        const size_t size = file_ ? static_cast<size_t>(file_->size()) : data_.size();
        if (off > size || len > size - off) fail("HG frame data runs past end of file");
        if (!file_) return ByteSpan(data_).subspan(off, len);
        held = file_->readAt(off, len);
        return held;
    };

    RgbaImage out;
    out.width = f.width;
    out.height = f.height;
    out.pixels = takePixels(static_cast<size_t>(f.width) * f.height * 4);  // every pixel written below

    switch (f.encoding) {
    case HgEncoding::Standard: {
        const auto& s = f.standard;
        Bytes rleData = zlibInflate(slice(s.dataOffset, s.compressedData), s.decompressedData);
        Bytes rleCmd = zlibInflate(slice(s.dataOffset + s.compressedData, s.compressedCmd), s.decompressedCmd);
        uint32_t depthBytes = (f.bitDepth + 7) / 8;
        Bytes bgr = hgProcessImage(rleData, rleCmd, f.width, f.height, depthBytes);
        uint32_t stride = strideFor(f.width, depthBytes);
        for (uint32_t y = 0; y < f.height; ++y) {
            const uint8_t* src = bgr.data() + static_cast<size_t>(f.height - 1 - y) * stride;
            uint8_t* dst = out.pixels.data() + static_cast<size_t>(y) * f.width * 4;
            uint32_t x = 0;
            for (; depthBytes == 4 && x + 4 <= f.width; x += 4, src += 16, dst += 16) {  // little-endian words
                typedef uint32_t W4 __attribute__((vector_size(16)));
                W4 v;
                std::memcpy(&v, src, 16);
                v = (v & 0xff00ff00u) | ((v >> 16) & 0xffu) | ((v & 0xffu) << 16);
                std::memcpy(dst, &v, 16);
            }
            for (; x < f.width; ++x, src += depthBytes, dst += 4) {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
                dst[3] = depthBytes == 4 ? src[3] : 0xFF;
            }
        }
        recyclePixels(std::move(bgr));
        break;
    }
    case HgEncoding::Jpeg:
    case HgEncoding::JpegWithAlpha: {
        auto jpeg = slice(f.blobOffset, f.blobLength);
        int w = 0, h = 0, comp = 0;
        uint8_t* px = stbi_load_from_memory(jpeg.data(), static_cast<int>(jpeg.size()), &w, &h, &comp, 4);
        if (!px) fail(std::string("HG-3 JPEG decode failed: ") + stbi_failure_reason());
        bool ok = static_cast<uint32_t>(w) == f.width && static_cast<uint32_t>(h) == f.height;
        // The engine copies its JPEG decoder's bytes straight into its BGRA image (cs2.exe
        // 0x6a1330), so the files hold blue first: as plain RGB the channels come out swapped
        // (one of Nekopara's animated event pictures against its still, the same picture in its
        // ordinary frame: red and blue swapped).
        if (ok) {
            for (size_t i = 0; i < out.pixels.size(); i += 4) {
                out.pixels[i] = px[i + 2];
                out.pixels[i + 1] = px[i + 1];
                out.pixels[i + 2] = px[i];
                out.pixels[i + 3] = px[i + 3];
            }
        }
        stbi_image_free(px);
        if (!ok) fail("HG-3 JPEG size does not match stdinfo");
        if (f.encoding == HgEncoding::JpegWithAlpha) {
            Bytes alpha = zlibInflate(slice(f.alphaOffset, f.alphaCompressed), f.alphaDecompressed);
            if (alpha.size() < static_cast<size_t>(f.width) * f.height) fail("HG-3 alpha mask too small");
            for (size_t i = 0; i < static_cast<size_t>(f.width) * f.height; ++i) out.pixels[i * 4 + 3] = alpha[i];
        }
        break;
    }
    case HgEncoding::WebP:
    case HgEncoding::Unsupported:
        fail("Unsupported HG frame encoding: " + f.unsupportedTag);
    }
    return out;
}

RgbaImage HgImage::decodeFull(size_t frameIndex) const {
    RgbaImage part = decode(frameIndex);
    const HgFrame& f = frames_[frameIndex];
    RgbaImage full;
    full.width = std::max(f.totalWidth, 1u);
    full.height = std::max(f.totalHeight, 1u);
    full.pixels.assign(static_cast<size_t>(full.width) * full.height * 4, 0);
    for (uint32_t y = 0; y < part.height; ++y) {
        int64_t dy = static_cast<int64_t>(y) + f.offsetY;
        if (dy < 0 || dy >= full.height) continue;
        int64_t x0 = std::max<int64_t>(0, -static_cast<int64_t>(f.offsetX));
        int64_t x1 = std::min<int64_t>(part.width, static_cast<int64_t>(full.width) - f.offsetX);
        if (x1 <= x0) continue;
        std::memcpy(full.pixels.data() + (static_cast<size_t>(dy) * full.width + f.offsetX + x0) * 4,
                    part.pixels.data() + (static_cast<size_t>(y) * part.width + x0) * 4,
                    static_cast<size_t>(x1 - x0) * 4);
    }
    return full;
}

namespace {
std::mutex poolMutex;
std::vector<Bytes> pool;  // at most kPooled, the larger kept
constexpr size_t kPooled = 3;
}  // namespace

Bytes takePixels(size_t n) {
    if (n >= (size_t{1} << 20)) {
        std::lock_guard<std::mutex> lock(poolMutex);
        for (size_t i = 0; i < pool.size(); ++i) {
            if (pool[i].capacity() >= n) {
                Bytes b = std::move(pool[i]);
                pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(i));
                b.resize(n);
                return b;
            }
        }
    }
    return Bytes(n);
}

void recyclePixels(Bytes&& b) {
    // Only large ones: a fresh one of 8 MB or more costs a page fault per 4 KB as it is first written.
    if (b.capacity() < (size_t{8} << 20) || b.capacity() > (size_t{64} << 20)) return;
    std::lock_guard<std::mutex> lock(poolMutex);
    pool.push_back(std::move(b));
    std::sort(pool.begin(), pool.end(), [](const Bytes& x, const Bytes& y) { return x.capacity() > y.capacity(); });
    if (pool.size() > kPooled) pool.resize(kPooled);
}

namespace {

// (int)(v x f + 0.5), the product rounded to float first as the engine's MULSS then ADDSS (kept in
// separate statements so no fused multiply-add joins them).
int32_t scaledHalfUp(int32_t v, float f) {
    const float p = static_cast<float>(v) * f;
    return static_cast<int32_t>(p + 0.5f);
}

int32_t scaledDown(int32_t v, float f) {
    const float p = static_cast<float>(v) * f;
    return static_cast<int32_t>(p);
}

// Four channels at once (GCC / Clang vector extensions: SSE2 or NEON).
typedef uint32_t V4 __attribute__((vector_size(16)));
typedef uint8_t B4 __attribute__((vector_size(4)));

// n pixels' bytes, each to a V4.
void widen(const uint8_t* src, V4* dst, size_t n) {
    size_t j = 0;
#if defined(__SSE2__)
    const __m128i zero = _mm_setzero_si128();
    for (; j + 4 <= n; j += 4) {
        const __m128i b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + j * 4));
        const __m128i lo = _mm_unpacklo_epi8(b, zero), hi = _mm_unpackhi_epi8(b, zero);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + j), _mm_unpacklo_epi16(lo, zero));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + j + 1), _mm_unpackhi_epi16(lo, zero));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + j + 2), _mm_unpacklo_epi16(hi, zero));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + j + 3), _mm_unpackhi_epi16(hi, zero));
    }
#elif defined(__ARM_NEON)
    for (; j + 4 <= n; j += 4) {
        const uint8x16_t b = vld1q_u8(src + j * 4);
        const uint16x8_t lo = vmovl_u8(vget_low_u8(b)), hi = vmovl_u8(vget_high_u8(b));
        vst1q_u32(reinterpret_cast<uint32_t*>(dst + j), vmovl_u16(vget_low_u16(lo)));
        vst1q_u32(reinterpret_cast<uint32_t*>(dst + j + 1), vmovl_u16(vget_high_u16(lo)));
        vst1q_u32(reinterpret_cast<uint32_t*>(dst + j + 2), vmovl_u16(vget_low_u16(hi)));
        vst1q_u32(reinterpret_cast<uint32_t*>(dst + j + 3), vmovl_u16(vget_high_u16(hi)));
    }
#endif
    for (; j < n; ++j) {
        const uint8_t* p = src + j * 4;
        dst[j] = V4{p[0], p[1], p[2], p[3]};
    }
}

// n pixels' bytes, each to a V4 times `scale` (xs) and times q x scale (xqs), mod 2^32. q x a byte
// fits 16 bits (q <= 128) and so does scale (<= 32768): on SSE2 16-bit multiplies give the 32-bit
// products.
void widenScaled(const uint8_t* src, V4* xs, V4* xqs, size_t n, uint32_t scale, uint32_t q) {
    size_t j = 0;
#if defined(__SSE2__)
    const __m128i zero = _mm_setzero_si128();
    const __m128i s16 = _mm_set1_epi16(static_cast<int16_t>(static_cast<uint16_t>(scale)));
    const __m128i q16 = _mm_set1_epi16(static_cast<int16_t>(q));
    auto put = [&](V4* dst, __m128i v16) {
        const __m128i lo = _mm_mullo_epi16(v16, s16), hi = _mm_mulhi_epu16(v16, s16);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), _mm_unpacklo_epi16(lo, hi));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 1), _mm_unpackhi_epi16(lo, hi));
    };
    for (; j + 4 <= n; j += 4) {
        const __m128i b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + j * 4));
        const __m128i lo = _mm_unpacklo_epi8(b, zero), hi = _mm_unpackhi_epi8(b, zero);
        put(xs + j, lo), put(xs + j + 2, hi);
        put(xqs + j, _mm_mullo_epi16(lo, q16)), put(xqs + j + 2, _mm_mullo_epi16(hi, q16));
    }
#elif defined(__ARM_NEON)
    const uint32_t qs = q * scale;
    for (; j + 4 <= n; j += 4) {
        const uint8x16_t b = vld1q_u8(src + j * 4);
        const uint16x8_t lo = vmovl_u8(vget_low_u8(b)), hi = vmovl_u8(vget_high_u8(b));
        const uint32x4_t p[4] = {vmovl_u16(vget_low_u16(lo)), vmovl_u16(vget_high_u16(lo)), vmovl_u16(vget_low_u16(hi)),
                                 vmovl_u16(vget_high_u16(hi))};
        for (int k = 0; k < 4; ++k) {
            vst1q_u32(reinterpret_cast<uint32_t*>(xs + j + k), vmulq_n_u32(p[k], scale));
            vst1q_u32(reinterpret_cast<uint32_t*>(xqs + j + k), vmulq_n_u32(p[k], qs));
        }
    }
#endif
    for (; j < n; ++j) {
        const uint8_t* p = src + j * 4;
        const V4 v = {p[0], p[1], p[2], p[3]};
        xs[j] = v * scale, xqs[j] = v * (q * scale);
    }
}

// The low byte of each channel, stored as a pixel.
inline void store4(uint8_t* dst, V4 v) {
    v &= 0xffu;
#if defined(__SSE2__)
    __m128i p;
    std::memcpy(&p, &v, 16);
    p = _mm_packs_epi32(p, p);
    p = _mm_packus_epi16(p, p);
    const int32_t word = _mm_cvtsi128_si32(p);
    std::memcpy(dst, &word, 4);
#elif defined(__ARM_NEON)
    uint32x4_t n;
    std::memcpy(&n, &v, 16);
    const uint16x4_t h = vmovn_u32(n);
    const uint8x8_t b = vmovn_u16(vcombine_u16(h, h));
    const uint32_t word = vget_lane_u32(vreinterpret_u32_u8(b), 0);
    std::memcpy(dst, &word, 4);
#else
    const B4 b = __builtin_convertvector(v, B4);
    std::memcpy(dst, &b, 4);
#endif
}

// Runs fn(from, to) over [0, n) split between threads when there is enough work (`work`: the
// pixels to touch); rows or lines are independent, so the result is the same as in one go.
template <class Fn>
void parallelRows(int32_t n, size_t work, Fn&& fn) {
    unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
    if (work < (size_t{1} << 18) || n < 2) threads = 1;
    threads = std::min<unsigned>(threads, static_cast<unsigned>(std::max(1, n)));
    if (threads <= 1) {
        fn(0, n);
        return;
    }
    std::vector<std::thread> pool;
    pool.reserve(threads - 1);
    const int32_t per = (n + static_cast<int32_t>(threads) - 1) / static_cast<int32_t>(threads);
    for (unsigned t = 1; t < threads; ++t) {
        const int32_t from = static_cast<int32_t>(t) * per, to = std::min(n, from + per);
        if (from >= to) continue;
        try {
            pool.emplace_back([&fn, from, to] { fn(from, to); });
        } catch (const std::system_error&) {
            fn(from, to);  // no thread to be had: do this part here
        }
    }
    fn(0, std::min(n, per));
    for (auto& th : pool) th.join();
}

RgbaImage bilinear(const RgbaImage& s, uint32_t w, uint32_t h) {
    RgbaImage d;
    d.width = w, d.height = h;
    d.pixels = takePixels(static_cast<size_t>(w) * h * 4);  // every pixel written below
    const int32_t sw = static_cast<int32_t>(s.width), sh = static_cast<int32_t>(s.height);
    if (sw <= 0 || sh <= 0) {
        std::memset(d.pixels.data(), 0, d.pixels.size());
        return d;
    }
    const int32_t stepX = (sw << 15) / static_cast<int32_t>(w), stepY = (sh << 15) / static_cast<int32_t>(h);
    // Per column: the source pixel's byte offset, the right one's (past the right edge the first
    // stands in: grisaia.exe 0x53c870; past the bottom it stands in for both lower ones), the
    // fraction. sx = dx x stepX < sw << 15, so x and y are always inside.
    std::vector<size_t> colAt(w), colRight(w);
    std::vector<int32_t> colFx(w);
    for (uint32_t dx = 0; dx < w; ++dx) {
        const int32_t sx = static_cast<int32_t>(dx) * stepX, x = std::min(sx >> 15, sw - 1);
        colAt[dx] = static_cast<size_t>(x) * 4;
        colRight[dx] = x < sw - 1 ? 4 : 0;
        colFx[dx] = sx & 0x7fff;
    }
    const uint8_t* const src = s.pixels.data();
    uint8_t* const dst = d.pixels.data();
    const size_t srcStride = static_cast<size_t>(s.width) * 4;
    parallelRows(static_cast<int32_t>(h), static_cast<size_t>(w) * h, [&](int32_t fromRow, int32_t toRow) {
        const size_t* const ca = colAt.data();
        const size_t* const cr = colRight.data();
        const int32_t* const cf = colFx.data();
        for (uint32_t dy = static_cast<uint32_t>(fromRow); dy < static_cast<uint32_t>(toRow); ++dy) {
            const int32_t sy = static_cast<int32_t>(dy) * stepY, y = std::min(sy >> 15, sh - 1);
            const uint8_t* const row0 = src + static_cast<size_t>(y) * srcStride;
            const bool below = y < sh - 1;
            const uint8_t* const row1 = below ? row0 + srcStride : row0;
            const int32_t fy = sy & 0x7fff;
            uint8_t* o = dst + static_cast<size_t>(dy) * w * 4;
            for (uint32_t dx = 0; dx < w; ++dx, o += 4) {
                const uint8_t* p00 = row0 + ca[dx];
                const uint8_t* p10 = p00 + cr[dx];
                const uint8_t* p01 = below ? row1 + ca[dx] : p00;
                const uint8_t* p11 = below ? p01 + cr[dx] : p00;
                if (below && !cr[dx]) p11 = p00;
                const int32_t alpha = p00[3] + p10[3] + p01[3] + p11[3];
                if (alpha == 0) {
                    std::memset(o, 0, 4);
                    continue;
                }
                const int32_t fx = cf[dx];
                const int32_t w00 = ((0x8000 - fy) * (0x8000 - fx)) >> 15, w10 = ((0x8000 - fy) * fx) >> 15;
                const int32_t w01 = ((0x8000 - fx) * fy) >> 15, w11 = (fy * fx) >> 15;
                if (cr[dx] && below) {
                    // The left and right pixels side by side in memory: each pair of rows' 8 bytes
                    // times its two weights (each weight and byte fits 16 bits, the products 32).
                    const uint8_t* q1 = p01;
#if defined(__SSE2__)
                    const __m128i zero = _mm_setzero_si128();
                    const __m128i a = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(p00)), zero);
                    const __m128i b = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(q1)), zero);
                    const __m128i wa = _mm_unpacklo_epi64(_mm_set1_epi16(static_cast<int16_t>(static_cast<uint16_t>(w00))),
                                                          _mm_set1_epi16(static_cast<int16_t>(static_cast<uint16_t>(w10))));
                    const __m128i wb = _mm_unpacklo_epi64(_mm_set1_epi16(static_cast<int16_t>(static_cast<uint16_t>(w01))),
                                                          _mm_set1_epi16(static_cast<int16_t>(static_cast<uint16_t>(w11))));
                    const __m128i al = _mm_mullo_epi16(a, wa), ah = _mm_mulhi_epu16(a, wa);
                    const __m128i bl = _mm_mullo_epi16(b, wb), bh = _mm_mulhi_epu16(b, wb);
                    __m128i sum = _mm_add_epi32(_mm_add_epi32(_mm_unpacklo_epi16(al, ah), _mm_unpackhi_epi16(al, ah)),
                                                _mm_add_epi32(_mm_unpacklo_epi16(bl, bh), _mm_unpackhi_epi16(bl, bh)));
                    sum = _mm_srli_epi32(sum, 15);
                    V4 v;
                    std::memcpy(&v, &sum, 16);
                    if (alpha == 4 * 255) v[3] = 255;
                    store4(o, v);
                    continue;
#elif defined(__ARM_NEON)
                    const uint16x8_t a = vmovl_u8(vld1_u8(p00)), b = vmovl_u8(vld1_u8(q1));
                    const uint16x4_t w0 = vdup_n_u16(static_cast<uint16_t>(w00)), w1 = vdup_n_u16(static_cast<uint16_t>(w10));
                    const uint16x4_t w2 = vdup_n_u16(static_cast<uint16_t>(w01)), w3 = vdup_n_u16(static_cast<uint16_t>(w11));
                    uint32x4_t sum = vaddq_u32(vmull_u16(vget_low_u16(a), w0), vmull_u16(vget_high_u16(a), w1));
                    sum = vaddq_u32(sum, vaddq_u32(vmull_u16(vget_low_u16(b), w2), vmull_u16(vget_high_u16(b), w3)));
                    sum = vshrq_n_u32(sum, 15);
                    V4 v;
                    std::memcpy(&v, &sum, 16);
                    if (alpha == 4 * 255) v[3] = 255;
                    store4(o, v);
                    continue;
#endif
                }
                uint8_t res[4];
                for (int c = 0; c < 4; ++c) {
                    res[c] = static_cast<uint8_t>((p00[c] * w00 + p10[c] * w10 + p01[c] * w01 + p11[c] * w11) >> 15);
                }
                if (alpha == 4 * 255) res[3] = 255;
                std::memcpy(o, res, 4);
            }
        }
    });
    return d;
}

RgbaImage boxShrink(const RgbaImage& s, uint32_t w, uint32_t h, bool blocks) {
    RgbaImage d;
    d.width = w, d.height = h;
    d.pixels.assign(static_cast<size_t>(w) * h * 4, 0);
    const int32_t sw = static_cast<int32_t>(s.width), sh = static_cast<int32_t>(s.height);
    if (sw <= 0 || sh <= 0) return d;
    const size_t last = s.pixels.size() - 1;
    if (blocks) {
        // Cyanotype 0x58d700: a block of (int)(src / dst) from (int)(d x src / dst), each channel
        // averaged over it; the block is read on through memory past a row's end.
        const float fw = static_cast<float>(w), ry = static_cast<float>(sh) / static_cast<float>(h);
        const float rx = static_cast<float>(sw) / fw;
        const int32_t bw = std::max(1, static_cast<int32_t>(static_cast<float>(sw) / fw));
        const int32_t bh = std::max(1, static_cast<int32_t>(ry));
        for (uint32_t y = 0; y < h; ++y) {
            const float py = static_cast<float>(y) * ry;
            const size_t y0 = static_cast<size_t>(static_cast<int32_t>(py));
            for (uint32_t x = 0; x < w; ++x) {
                const float px = static_cast<float>(x) * rx;
                const size_t x0 = static_cast<size_t>(static_cast<int32_t>(px));
                uint8_t* o = &d.pixels[(static_cast<size_t>(y) * w + x) * 4];
                for (int c = 0; c < 4; ++c) {
                    uint32_t sum = 0, n = 0;
                    for (int32_t r = 0; r < bh && r < sh; ++r) {
                        for (int32_t k = 0; k < bw && k < sw; ++k) {
                            sum += s.pixels[std::min(last, ((y0 + static_cast<size_t>(r)) * s.width + x0 + static_cast<size_t>(k)) * 4 + static_cast<size_t>(c))];
                            ++n;
                        }
                    }
                    if (n) o[c] = static_cast<uint8_t>(sum / n);
                }
            }
        }
        return d;
    }
    // grisaia.exe 0x53d810: each pixel the average of the span from the last one's end to
    // src x (d + 1) / dst (at least one pixel).
    int32_t y0 = 0;
    for (uint32_t y = 0; y < h; ++y) {
        const int32_t y1 = sh * static_cast<int32_t>(y + 1) / static_cast<int32_t>(h);
        const int32_t rows = std::max(1, y1 - y0);
        int32_t x0 = 0;
        for (uint32_t x = 0; x < w; ++x) {
            const int32_t x1 = sw * static_cast<int32_t>(x + 1) / static_cast<int32_t>(w);
            const int32_t cols = std::max(1, x1 - x0);
            uint32_t sum[4] = {0, 0, 0, 0};
            for (int32_t r = 0; r < rows; ++r) {
                for (int32_t k = 0; k < cols; ++k) {
                    const size_t i = std::min(last - 3, (static_cast<size_t>(y0 + r) * s.width + static_cast<size_t>(x0 + k)) * 4);
                    for (int c = 0; c < 4; ++c) sum[c] += s.pixels[i + static_cast<size_t>(c)];
                }
            }
            uint8_t* o = &d.pixels[(static_cast<size_t>(y) * w + x) * 4];
            for (int c = 0; c < 4; ++c) o[c] = static_cast<uint8_t>(sum[c] / static_cast<uint32_t>(rows * cols));
            x0 = x1;
        }
        y0 = y1;
    }
    return d;
}

}  // namespace

RgbaImage stretchImage(const RgbaImage& src, uint32_t w, uint32_t h, bool blocks) {
    if (w == 0 || h == 0 || src.width == 0 || src.height == 0 || src.pixels.size() < static_cast<size_t>(src.width) * src.height * 4) {
        RgbaImage d;
        d.width = w, d.height = h;
        d.pixels.assign(static_cast<size_t>(w) * h * 4, 0);
        return d;
    }
    if (w < src.width || h < src.height) {
        if (w * 4 < src.width || h * 4 < src.height) return boxShrink(src, w, h, blocks);
        return bilinear(src, w, h);
    }
    if (w == src.width && h == src.height) return src;
    return bilinear(src, w, h);
}

void resizeAtLoad(RgbaImage& px, int32_t& offsetX, int32_t& offsetY, int32_t& baseX, int32_t& baseY, int32_t& canvasW,
                  int32_t& canvasH, std::vector<HgAttribute>* attributes, int32_t toW, int32_t toH, bool blocks) {
    if (canvasW <= 0 || canvasH <= 0 || toW <= 0 || toH <= 0) return;
    const float fx = static_cast<float>(toW) / static_cast<float>(canvasW);
    const float fy = static_cast<float>(toH) / static_cast<float>(canvasH);
    const int32_t w = scaledHalfUp(static_cast<int32_t>(px.width), fx), h = scaledHalfUp(static_cast<int32_t>(px.height), fy);
    RgbaImage resized = stretchImage(px, static_cast<uint32_t>(std::max(0, w)), static_cast<uint32_t>(std::max(0, h)), blocks);
    recyclePixels(std::move(px.pixels));
    px = std::move(resized);
    canvasW = scaledHalfUp(canvasW, fx), canvasH = scaledHalfUp(canvasH, fy);
    offsetX = scaledHalfUp(offsetX, fx), offsetY = scaledHalfUp(offsetY, fy);
    baseX = scaledHalfUp(baseX, fx), baseY = scaledHalfUp(baseY, fy);
    if (attributes) {
        for (auto& a : *attributes) {
            a.x = scaledDown(a.x, fx), a.y = scaledDown(a.y, fy);
            a.width = static_cast<uint32_t>(scaledDown(static_cast<int32_t>(a.width), fx));
            a.height = static_cast<uint32_t>(scaledDown(static_cast<int32_t>(a.height), fy));
        }
    }
}

namespace {

// One pass of the engine's blur (blurImage) over every row (or column) of a w x h picture.
// A window's sum, sum over k of c_k x weight_k, is the slow loop's exact integer, kept running
// along the line: the weights are q x (r + 1 - |d|) plus boxes of weight 1 (weight(d) =
// q(r + 1 - |d|) + floor((m(r + 1 - |d|) + r / 2) / (r + 1)) with 256 = q(r + 1) + m, the second
// term rising by at most 1 per step toward the middle, or the same from q + 1 down), and a triangle or a box moves along by
// adding the pixels it takes in and taking off those it leaves (mod 2^32: the sums fit 32 bits,
// so the wrapped differences are the same numbers). A clear pixel counts as the window's average
// colour, the opaque ones' sum over their count; a window with a see-through (not clear, not
// opaque) pixel takes the slow loop, its colour mixed per pixel. Columns are read 32 at a time, a
// row's run of them together.
void blurPass(std::vector<uint8_t>& px, int32_t w, int32_t h, int32_t r, bool vertical) {
    if (r <= 0 || w <= 0 || h <= 0) return;
    r = std::min(r, 255);
    std::vector<uint32_t> weight(2 * static_cast<size_t>(r) + 1);
    for (int32_t d = -r; d <= r; ++d) weight[static_cast<size_t>(d + r)] = static_cast<uint32_t>(((r + 1 - std::abs(d)) * 256 + r / 2) / (r + 1));
    const uint32_t scale = 0x10000u / static_cast<uint32_t>(r + 1);
    auto round24 = [](uint32_t v) { return static_cast<uint8_t>((v >> 24) + ((v >> 23) & 1)); };
    // weight(d) = q x (r + 1 - |d|) + the number of boxes whose half-width is >= |d|; or with q one
    // more, less such a number: whichever has fewer boxes (256 mod (r + 1) of them, or the rest).
    const uint32_t less = 256u / static_cast<uint32_t>(r + 1), over = 256u % static_cast<uint32_t>(r + 1);
    const bool minus = over > static_cast<uint32_t>(r + 1) - over;
    const uint32_t q = minus ? less + 1 : less;
    std::vector<size_t> boxWidth;
    bool split = true;
    for (int32_t d = 0; d <= r; ++d) {
        const int64_t sign = minus ? -1 : 1;
        const int64_t res = sign * (static_cast<int64_t>(weight[static_cast<size_t>(r + d)]) - static_cast<int64_t>(q) * (r + 1 - d));
        const int64_t next = d < r ? sign * (static_cast<int64_t>(weight[static_cast<size_t>(r + d + 1)]) - static_cast<int64_t>(q) * (r - d)) : 0;
        if (res - next == 1) boxWidth.push_back(static_cast<size_t>(d));
        else if (res != next) split = false;
    }
    // A pixel on, a box gains the pixel past its right end and loses its leftmost (from the middle);
    // the other way round when the boxes are taken off.
    std::vector<ptrdiff_t> gain, lose;
    for (const size_t b : boxWidth) {
        gain.push_back(static_cast<ptrdiff_t>(b) + 1), lose.push_back(-static_cast<ptrdiff_t>(b));
        if (minus) std::swap(gain.back(), lose.back());
    }
    const int32_t len = vertical ? h : w, lines = vertical ? w : h, padded = len + 2 * r;
    const int32_t group = vertical ? 32 : 1;
    const size_t R = static_cast<size_t>(r);
    const int32_t groups = (lines + group - 1) / group;
    parallelRows(groups, static_cast<size_t>(w) * static_cast<size_t>(h) * (R + 1) / 4, [&](int32_t fromGroup, int32_t toGroup) {
        std::vector<uint8_t> buf(static_cast<size_t>(padded) * 4 * static_cast<size_t>(group)),
            out(static_cast<size_t>(len) * 4 * static_cast<size_t>(group));
        // The line's pixels as summed: the colour only where opaque, alpha always (x); whether
        // clear (cl) or see-through (sp). Two spare entries past the end (zero) for the moves
        // after the last pixel, whose sums go unused.
        const size_t n = static_cast<size_t>(padded) + 2;
        std::vector<V4> xs(n, V4{0, 0, 0, 0});
        std::vector<uint32_t> cls(n, 0), sps(n, 0);
        const size_t nBoxes = boxWidth.size();
        std::vector<V4> boxV(nBoxes);
        std::vector<uint32_t> boxC(nBoxes);
        const size_t* const bw = boxWidth.data();
        const ptrdiff_t* const in = gain.data();
        const ptrdiff_t* const gone = lose.data();
        const bool fast = split;
        // The opaque columns' pixels row by row, and their sums (vertical only).
        std::vector<V4> xgs(vertical ? (static_cast<size_t>(padded) + 2) * static_cast<size_t>(group) : 0), xqgs(xgs.size()),
            sums(static_cast<size_t>(group)), diffs(static_cast<size_t>(group));
        // A plain line's pixels times q x scale (xs then holds them times scale).
        std::vector<V4> xqs(n, V4{0, 0, 0, 0});
        auto row = [&](int32_t i) { return &px[static_cast<size_t>(i) * static_cast<size_t>(w) * 4]; };
        for (int32_t gi = fromGroup; gi < toGroup; ++gi) {
            const int32_t l0 = gi * group, count = std::min(group, lines - l0);
            if (vertical && fast) {
                // Columns all opaque: the 32 go along together, a row's run of them side by side.
                uint32_t all = ~0u;
                for (int32_t i = 0; i < len; ++i) {
                    const uint8_t* src = row(i) + static_cast<size_t>(l0) * 4;
                    for (int32_t g = 0; g < count; ++g) {
                        uint32_t word;
                        std::memcpy(&word, src + static_cast<size_t>(g) * 4, 4);
                        all &= word;
                    }
                }
                uint8_t allBytes[4];
                std::memcpy(allBytes, &all, 4);
                if (allBytes[3] == 255) {
                    const size_t G = static_cast<size_t>(count);
                    V4* const xg = xgs.data();
                    V4* const xq = xqgs.data();
                    for (int32_t i = 0; i < padded; ++i) {
                        widenScaled(row(std::clamp(i - r, 0, len - 1)) + static_cast<size_t>(l0) * 4, xg + static_cast<size_t>(i) * G,
                                    xq + static_cast<size_t>(i) * G, G, scale, q);
                    }
                    std::fill(xg + static_cast<size_t>(padded) * G, xg + static_cast<size_t>(padded + 2) * G, V4{0, 0, 0, 0});
                    std::fill(xq + static_cast<size_t>(padded) * G, xq + static_cast<size_t>(padded + 2) * G, V4{0, 0, 0, 0});
                    V4* const sum = sums.data();
                    V4* const diff = diffs.data();
                    // Everything times scale (mod 2^32, as the slow loop's product): the window's
                    // sum then moves by q x (right - left) and each box's change (see plainLine).
                    for (size_t g = 0; g < G; ++g) {
                        V4 v = {0, 0, 0, 0}, d = v;
                        for (size_t k = 0; k <= 2 * R; ++k) v += static_cast<uint32_t>(R + 1 - (k > R ? k - R : R - k)) * xq[k * G + g];
                        for (size_t b = 0; b < nBoxes; ++b) {
                            for (size_t k = R - bw[b]; k <= R + bw[b]; ++k) v = minus ? v - xg[k * G + g] : v + xg[k * G + g];
                        }
                        for (size_t k = 0; k <= R; ++k) d -= xq[k * G + g];
                        for (size_t k = R + 1; k <= 2 * R + 1; ++k) d += xq[k * G + g];
                        sum[g] = v, diff[g] = d;
                    }
                    for (size_t i = 0; i < static_cast<size_t>(len); ++i) {
                        const size_t c = i + R;
                        uint8_t* dst = row(static_cast<int32_t>(i)) + static_cast<size_t>(l0) * 4;
                        const V4* right = xq + (c + R + 2) * G;
                        const V4* mid = xq + (c + 1) * G;
                        const V4* left = xq + (c - R) * G;
                        for (size_t g = 0; g < G; ++g) {
                            const V4 v = sum[g];
                            store4(dst + g * 4, (v >> 24) + ((v >> 23) & 1u));
                            sum[g] += diff[g];
                            diff[g] += right[g] + left[g] - mid[g] - mid[g];
                        }
                        for (size_t b = 0; b < nBoxes; ++b) {
                            const V4* add = xg + static_cast<size_t>(static_cast<ptrdiff_t>(c) + in[b]) * G;
                            const V4* sub = xg + static_cast<size_t>(static_cast<ptrdiff_t>(c) + gone[b]) * G;
                            for (size_t g = 0; g < G; ++g) sum[g] += add[g] - sub[g];
                        }
                    }
                    continue;
                }
            }
            // Gather: buf holds `count` padded lines one after another.
            if (vertical) {
                for (int32_t i = 0; i < padded; ++i) {
                    const uint8_t* src = row(std::clamp(i - r, 0, len - 1)) + static_cast<size_t>(l0) * 4;
                    for (int32_t g = 0; g < count; ++g) {
                        std::memcpy(&buf[(static_cast<size_t>(g) * static_cast<size_t>(padded) + static_cast<size_t>(i)) * 4], src + static_cast<size_t>(g) * 4, 4);
                    }
                }
            } else {
                const uint8_t* src = row(l0);
                for (int32_t i = 0; i < r; ++i) std::memcpy(&buf[static_cast<size_t>(i) * 4], src, 4);
                std::memcpy(&buf[R * 4], src, static_cast<size_t>(len) * 4);
                for (int32_t i = r + len; i < padded; ++i) std::memcpy(&buf[static_cast<size_t>(i) * 4], src + static_cast<size_t>(len - 1) * 4, 4);
            }
            for (int32_t g = 0; g < count; ++g) {
                const uint8_t* line = &buf[static_cast<size_t>(g) * static_cast<size_t>(padded) * 4];
                // Plain pointers: the byte stores below could otherwise alias every vector's insides.
                V4* const x = xs.data();
                uint32_t* const cl = cls.data();
                uint32_t* const sp = sps.data();
                V4* const bv = boxV.data();
                uint32_t* const bc = boxC.data();
                // Every alpha 255 when the pixels ANDed together keep alpha at 255.
                uint32_t all = ~0u;
                for (size_t j = 0; j < static_cast<size_t>(padded); ++j) {
                    uint32_t word;
                    std::memcpy(&word, line + j * 4, 4);
                    all &= word;
                }
                uint8_t allBytes[4];
                std::memcpy(allBytes, &all, 4);
                const bool plain = fast && allBytes[3] == 255;
                if (plain) {
                    // plainLine: everything times scale (mod 2^32, as the slow loop's product); the
                    // window's sum moves by q x (right - left) and each box's change, and
                    // right - left by in - 2 mid + gone.
                    V4* const xq = xqs.data();
                    widenScaled(line, x, xq, static_cast<size_t>(padded), scale, q);
                    V4 sum = {0, 0, 0, 0}, diff = sum;
                    for (size_t k = 0; k <= 2 * R; ++k) sum += static_cast<uint32_t>(R + 1 - (k > R ? k - R : R - k)) * xq[k];
                    for (size_t b = 0; b < nBoxes; ++b) {
                        for (size_t k = R - bw[b]; k <= R + bw[b]; ++k) sum = minus ? sum - x[k] : sum + x[k];
                    }
                    for (size_t k = 0; k <= R; ++k) diff -= xq[k];
                    for (size_t k = R + 1; k <= 2 * R + 1; ++k) diff += xq[k];
                    uint8_t* o = &out[static_cast<size_t>(g) * static_cast<size_t>(len) * 4];
                    for (size_t i = 0; i < static_cast<size_t>(len); ++i, o += 4) {
                        const size_t c = i + R;
                        const V4* const at = x + c;
                        store4(o, (sum >> 24) + ((sum >> 23) & 1u));
                        sum += diff;
                        for (size_t b = 0; b < nBoxes; ++b) sum += at[in[b]] - at[gone[b]];
                        diff += xq[c + R + 2] + xq[c - R] - xq[c + 1] - xq[c + 1];
                    }
                    continue;
                }
                widen(line, x, static_cast<size_t>(padded));
                {
                    for (size_t j = 0; j < static_cast<size_t>(padded); ++j) {
                        const uint32_t a = line[j * 4 + 3], keep = a == 255 ? ~0u : 0u;
                        x[j] &= V4{keep, keep, keep, ~0u};
                        cl[j] = a == 0, sp[j] = a != 0 && a != 255;
                    }
                }
                // The sums at the first pixel (the middle at R): the triangle T, its halves left
                // (R - r .. R) and right (R + 1 .. R + r + 1), the boxes, the whole window; the
                // same counts of clear pixels; the see-through count.
                V4 T = {0, 0, 0, 0}, left = T, right = T, whole = T;
                uint32_t tc = 0, lc = 0, rc = 0, clears = 0, see = 0;
                for (size_t k = 0; k <= 2 * R; ++k) {
                    const uint32_t f = static_cast<uint32_t>(R + 1 - (k > R ? k - R : R - k));
                    T += f * x[k], tc += f * cl[k];
                    whole += x[k], clears += cl[k], see += sp[k];
                    if (k <= R) left += x[k], lc += cl[k];
                    else right += x[k], rc += cl[k];
                }
                right += x[2 * R + 1], rc += cl[2 * R + 1];
                for (size_t b = 0; b < nBoxes; ++b) {
                    bv[b] = V4{0, 0, 0, 0}, bc[b] = 0;
                    for (size_t k = R - bw[b]; k <= R + bw[b]; ++k) bv[b] += x[k], bc[b] += cl[k];
                }
                uint8_t* o = &out[static_cast<size_t>(g) * static_cast<size_t>(len) * 4];
                for (size_t i = 0; i < static_cast<size_t>(len); ++i, o += 4) {
                    const size_t c = i + R;  // the middle; the window is [i, i + 2r]
                    if (fast && see == 0 && clears < 2 * R + 1) {
                        V4 v = q * T;
                        for (size_t b = 0; b < nBoxes; ++b) v = minus ? v - bv[b] : v + bv[b];
                        if (clears) {
                            uint32_t cw = q * tc;
                            for (size_t b = 0; b < nBoxes; ++b) cw = minus ? cw - bc[b] : cw + bc[b];
                            const uint32_t m = 2 * static_cast<uint32_t>(R) + 1 - clears;
                            for (int ch = 0; ch < 3; ++ch) v[ch] += whole[ch] / m * cw;
                        }
                        v *= scale;
                        store4(o, (v >> 24) + ((v >> 23) & 1u));
                    } else if (clears == 2 * R + 1) {
                        std::memset(o, 0, 4);
                    } else {
                        uint32_t cnt = 0, tot[3] = {0, 0, 0};
                        for (size_t k = 0; k <= 2 * R; ++k) {
                            const uint8_t* p = line + (i + k) * 4;
                            if (!p[3]) continue;
                            ++cnt, tot[0] += p[0], tot[1] += p[1], tot[2] += p[2];
                        }
                        const uint32_t ar = tot[0] / cnt, ag = tot[1] / cnt, ab = tot[2] / cnt;
                        uint32_t sum[4] = {0, 0, 0, 0};
                        for (size_t k = 0; k <= 2 * R; ++k) {
                            const uint8_t* p = line + (i + k) * 4;
                            uint32_t a = p[3], c0 = ar, c1 = ag, c2 = ab;
                            if (a == 255) c0 = p[0], c1 = p[1], c2 = p[2];
                            else if (a) c0 = (p[0] * a + ar * (255 - a)) >> 8, c1 = (p[1] * a + ag * (255 - a)) >> 8, c2 = (p[2] * a + ab * (255 - a)) >> 8;
                            const uint32_t wk = weight[k];
                            sum[0] += c0 * wk, sum[1] += c1 * wk, sum[2] += c2 * wk, sum[3] += a * wk;
                        }
                        uint8_t res[4];
                        for (int ch = 0; ch < 4; ++ch) res[ch] = round24(sum[ch] * scale);
                        std::memcpy(o, res, 4);
                    }
                    // Move every sum one pixel on.
                    T += right - left;
                    right += x[c + R + 2] - x[c + 1];
                    left += x[c + 1] - x[c - R];
                    for (size_t b = 0; b < nBoxes; ++b) bv[b] += x[c + bw[b] + 1] - x[c - bw[b]];
                    {
                        tc += rc - lc;
                        rc += cl[c + R + 2] - cl[c + 1];
                        lc += cl[c + 1] - cl[c - R];
                        for (size_t b = 0; b < nBoxes; ++b) bc[b] += cl[c + bw[b] + 1] - cl[c - bw[b]];
                        whole += x[c + R + 1] - x[c - R];
                        clears += cl[c + R + 1] - cl[c - R];
                        see += sp[c + R + 1] - sp[c - R];
                    }
                }
            }
            // Scatter back.
            if (vertical) {
                for (int32_t i = 0; i < len; ++i) {
                    uint8_t* dst = row(i) + static_cast<size_t>(l0) * 4;
                    for (int32_t g = 0; g < count; ++g) {
                        std::memcpy(dst + static_cast<size_t>(g) * 4, &out[(static_cast<size_t>(g) * static_cast<size_t>(len) + static_cast<size_t>(i)) * 4], 4);
                    }
                }
            } else {
                std::memcpy(row(l0), out.data(), static_cast<size_t>(len) * 4);
            }
        }
    });
}

}  // namespace

void blurImage(RgbaImage& img, int32_t& offX, int32_t& offY, int32_t canvasW, int32_t canvasH, int32_t rx, int32_t ry) {
    rx = std::clamp(rx, 0, 255), ry = std::clamp(ry, 0, 255);
    const int32_t w = static_cast<int32_t>(img.width), h = static_cast<int32_t>(img.height);
    const int32_t left = std::min(rx, offX), top = std::min(ry, offY);
    const int32_t right = std::max(0, std::min(rx, canvasW - w - offX)), bottom = std::max(0, std::min(ry, canvasH - h - offY));
    const int32_t nw = w + left + right, nh = h + top + bottom;
    std::vector<uint8_t> px;
    if (nw == w && nh == h && img.pixels.size() == static_cast<size_t>(w) * static_cast<size_t>(h) * 4) {
        px = std::move(img.pixels);
    } else {
        px = takePixels(static_cast<size_t>(nw) * static_cast<size_t>(nh) * 4);
        std::memset(px.data(), 0, px.size());
        for (int32_t y = 0; w > 0 && y < h; ++y) {
            std::memcpy(&px[(static_cast<size_t>(y + top) * static_cast<size_t>(nw) + static_cast<size_t>(left)) * 4],
                        &img.pixels[static_cast<size_t>(y) * static_cast<size_t>(w) * 4], static_cast<size_t>(w) * 4);
        }
    }
    blurPass(px, nw, nh, rx, false);
    blurPass(px, nw, nh, ry, true);
    if (!img.pixels.empty()) recyclePixels(std::move(img.pixels));
    img.pixels = std::move(px);
    img.width = static_cast<uint32_t>(nw), img.height = static_cast<uint32_t>(nh);
    offX -= left, offY -= top;
}

}  // namespace nyan::cs2
