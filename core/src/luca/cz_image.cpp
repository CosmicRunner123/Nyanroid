#include "nyan/luca/cz_image.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#include "nyan/common/error.hpp"
#include "nyan/luca/lzw.hpp"

namespace nyan::luca {

namespace {

// Below this many unpacked bytes, starting threads costs more than they save.
constexpr size_t kWorthThreads = size_t{1} << 18;

// Calls work(i, scratch) for every i in [0, count), on up to `threads` threads; `scratch` belongs to the thread. The
// first exception comes out here, when all of them have stopped.
template <class Work>
void inParallel(size_t count, unsigned threads, Work&& work) {
    std::atomic<size_t> next{0};
    std::exception_ptr error;
    std::mutex errorMutex;
    const auto run = [&] {
        try {
            std::vector<uint32_t> scratch;
            for (size_t i; (i = next.fetch_add(1)) < count;) work(i, scratch);
        } catch (...) {
            next = count;
            const std::lock_guard lock(errorMutex);
            if (!error) error = std::current_exception();
        }
    };
    std::vector<std::thread> others;
    const size_t wanted = std::min<size_t>(threads, count);
    for (size_t t = 1; t < wanted; ++t) {
        try {
            others.emplace_back(run);
        } catch (const std::system_error&) {
            break;  // no thread to be had: the others do its part
        }
    }
    run();
    for (std::thread& t : others) t.join();
    if (error) std::rethrow_exception(error);
}

// The exe filters the rows in three parts, one per thread (Kanon.exe 0x140262520), and the files are made for that:
// each part starts with a row of its own.
struct Part {
    int firstRow = 0;
    int rows = 0;
};

Part part(int height, size_t index) {
    const int most = (height + 2) / 3;
    const int first = static_cast<int>(index) * most;
    return {first, std::clamp(height - first, 0, most)};
}

// row[i] += above[i], mod 256.
void addRow(uint8_t* __restrict row, const uint8_t* __restrict above, size_t n) {
    for (size_t i = 0; i < n; ++i) row[i] = static_cast<uint8_t>(row[i] + above[i]);
}

// LITBUS_WIN32.exe 0x4e5780, the filter of its CZ2: every number of 32 bits gets the one a row above added, `rows` rows from
// the second on. How many numbers it does at a time goes by a row's length, and what is left over at the end stays as it is.
void addRowsAsNumbers(uint8_t* first, size_t rowBytes, size_t rows) {
    const size_t inRow = rowBytes / 4;
    const size_t atOnce = inRow % 16 == 0 ? 16 : inRow % 8 == 0 ? 8 : inRow % 4 == 0 ? 4 : inRow % 2 == 0 ? 2 : 1;
    const size_t count = rows * rowBytes / 4 / atOnce * atOnce;
    for (size_t i = 0; i < count; ++i) {
        uint8_t* const to = first + rowBytes + 4 * i;
        const uint32_t sum = readLE32(to) + readLE32(first + 4 * i);
        for (int b = 0; b < 4; ++b) to[b] = static_cast<uint8_t>(sum >> (8 * b));
    }
}

// One row of the colour plane and the alpha plane put together as R G B A.
void joinRow(uint8_t* __restrict out, const uint8_t* __restrict rgb, const uint8_t* __restrict alpha, int width) {
    int x = 0;
#if defined(__ARM_NEON)
    for (; x + 16 <= width; x += 16) {
        const uint8x16x3_t c = vld3q_u8(rgb + 3 * x);
        const uint8x16x4_t p = {{c.val[0], c.val[1], c.val[2], vld1q_u8(alpha + x)}};
        vst4q_u8(out + 4 * x, p);
    }
#endif
    // Four bytes at a time, of which the next pixel's R is thrown away; the last pixel has none after it.
    for (; x + 1 < width; ++x) {
        uint8_t p[4];
        std::memcpy(p, rgb + 3 * x, 4);
        p[3] = alpha[x];
        std::memcpy(out + 4 * x, p, 4);
    }
    for (; x < width; ++x) {
        out[4 * x] = rgb[3 * x];
        out[4 * x + 1] = rgb[3 * x + 1];
        out[4 * x + 2] = rgb[3 * x + 2];
        out[4 * x + 3] = alpha[x];
    }
}

void unpackBlocks(const LzwBlocks& list, uint8_t* out, unsigned threads) {
    inParallel(list.blocks.size(), threads, [&](size_t i, std::vector<uint32_t>& starts) {
        const LzwBlock& b = list.blocks[i];
        // The exe leaves what a short block does not fill as it was in memory.
        if (lzwUnpackBlock(b, list.codes, out + b.offset, starts) < b.size) fail("CZ: a block of pixels is too short");
    });
}

LzwCodes codesOf(int version, CzRules rules) { return (version == 2 && !rules.early) || version == 5 ? LzwCodes::Bits : LzwCodes::U16; }

// The stored pixels, unpacked: `size` bytes, with the row filter undone. Kanon.exe 0x140262520, CARTAGRA.exe
// 0x1402c64b0; the filter threads' work Kanon.exe 0x140263b20, CARTAGRA.exe 0x1402c7970. (Opened in the background the
// exe decodes the same but for CZ2, which it leaves undone there: Kanon.exe 0x140262f90, CARTAGRA.exe 0x1402c6e40.)
void unpackPixels(const CzHeader& h, ByteSpan packed, size_t size, Bytes& out, size_t& consumed, unsigned threads, CzRules rules) {
    out.resize(size);
    if (h.version == 0) {
        if (packed.size() < size) fail("CZ0: the pixels are cut off");
        std::memcpy(out.data(), packed.data(), size);
        consumed = packed.size();  // the exe takes the rest of the file for pixels
        return;
    }
    const LzwBlocks list = lzwReadBlocks(packed, codesOf(h.version, rules));
    consumed = list.consumed;
    if (list.size < size) fail("CZ: the blocks don't fill the picture");
    if (size < kWorthThreads) threads = 1;

    const size_t rowBytes = static_cast<size_t>(h.width) * static_cast<size_t>(h.bitsPerPixel() >> 3);
    const bool planes = h.version >= 4;
    std::unique_ptr<uint8_t[]> apart;  // not filled with zeros first, unlike a vector
    if (planes || list.size > size) apart.reset(new uint8_t[list.size]);
    uint8_t* const unpacked = apart ? apart.get() : out.data();
    unpackBlocks(list, unpacked, threads);
    if (!planes && apart) std::memcpy(out.data(), unpacked, size);
    if (h.version == 2 && rules.early) {
        inParallel(3, threads, [&](size_t i, std::vector<uint32_t>&) {
            const Part p = part(h.height, i);
            if (p.rows > 1) addRowsAsNumbers(out.data() + static_cast<size_t>(p.firstRow) * rowBytes, rowBytes, static_cast<size_t>(p.rows - 1));
        });
        return;
    }
    if (h.version < 3) return;

    inParallel(3, threads, [&](size_t i, std::vector<uint32_t>&) {
        const Part p = part(h.height, i);
        const size_t width = static_cast<size_t>(h.width);
        const uint8_t* const alpha = unpacked + 3 * width * static_cast<size_t>(h.height);
        for (int y = p.firstRow; y < p.firstRow + p.rows; ++y) {
            const size_t row = static_cast<size_t>(y);
            uint8_t* const to = out.data() + row * rowBytes;
            if (planes) joinRow(to, unpacked + 3 * width * row, alpha + width * row, h.width);
            if (y != p.firstRow) addRow(to, to - rowBytes, rowBytes);
        }
    });
}

// The 8-bit palette (Kanon.exe 0x14029f016, CARTAGRA.exe 0x14030387b). In kind 2 red and blue are the other way round.
void copyPalette(CzImage& image, const uint8_t* from) {
    for (size_t i = 0; i < 256; ++i, from += 4) {
        uint8_t* const to = image.palette.data() + 4 * i;
        std::memcpy(to, from, 4);
        if (image.header.kind == 2) std::swap(to[0], to[2]);
    }
}

// LITBUS_WIN32.exe 0x4f8860: the palettes of kinds 0 and 3.
void copyEarlyPalette(CzImage& image, const uint8_t* from) {
    if (image.header.kind == 0) {
        bool clear = true;
        for (size_t i = 0; i < 256; ++i) clear = clear && from[4 * i + 3] == 0;
        for (size_t i = 0; i < 256; ++i, from += 4) {
            uint8_t* const to = image.palette.data() + 4 * i;
            to[0] = from[2], to[1] = from[1], to[2] = from[0], to[3] = clear ? 0xff : from[3];
        }
        return;
    }
    std::memcpy(image.palette.data(), from, 0x400);
    bool black = true, white = true, ramp = true;
    for (size_t i = 0; i < 256; ++i, from += 4) {
        const auto all = [&](size_t v) { return from[0] == v && from[1] == v && from[2] == v; };
        black = black && all(0);
        white = white && all(255);
        ramp = ramp && all(i) && from[3] != 0xff;
    }
    if (black || white || ramp) image.format = CzFormat::Alpha;
}

// 4-bit pictures (pixels Kanon.exe 0x14029ee77, CARTAGRA.exe 0x1403036ca; palette 0x14029f2b7, 0x140303b27); no game
// has one. `palette` points to the 16 colours in the file, which has `bytes` bytes from there on. The low half of a byte
// is the left pixel. With an odd width the last pixel of a row is left unset in the exe; here it is 0.
//
// LITBUS_WIN32.exe 0x4f8860 does the same but for two things: a white palette's ramp takes its colours from the file as if it
// had 256 of them, and in kind 0 without any alpha red is the third byte, green and blue the second.
void expand4Bits(CzImage& image, const Bytes& stored, const uint8_t* palette, size_t bytes, CzRules rules) {
    const CzHeader& h = image.header;
    bool white = true;
    int alphas = 0;
    for (size_t i = 0; i < 16; ++i) {
        const uint8_t* const c = palette + 4 * i;
        white = white && c[0] == 0xff && c[1] == 0xff && c[2] == 0xff;
        alphas += c[3];
    }
    const size_t rowBytes = static_cast<size_t>(h.width / 2);
    const size_t width = static_cast<size_t>(h.width), height = static_cast<size_t>(h.height);
    // A white palette is turned into alpha at once, which leaves a plain ramp to look up. For any other the exe forgets
    // to go to the pixels: what it takes for them starts with the palette itself.
    const uint8_t* const from = white ? stored.data() : palette;
    if (!white && rowBytes * height > bytes) fail("CZ: the exe would read past the end of this 4-bit picture");
    image.pixels.assign(width * height, 0);
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < rowBytes; ++x) {
            const uint8_t two = from[y * rowBytes + x];
            uint8_t* const to = image.pixels.data() + y * width + 2 * x;
            to[0] = two & 0xf;
            to[1] = two >> 4;
            if (white) to[0] = palette[4 * to[0] + 3], to[1] = palette[4 * to[1] + 3];
        }
    }
    if (white) {
        for (size_t i = 0; i < 256; ++i) {
            uint8_t* const to = image.palette.data() + 4 * i;
            to[0] = to[1] = to[2] = 0xff;
            if (rules.early && 4 * i + 3 <= bytes) std::memcpy(to, palette + 4 * i, 3);
            to[3] = static_cast<uint8_t>(i);
        }
        image.format = CzFormat::Alpha;
        return;
    }
    std::memcpy(image.palette.data(), palette, 0x40);
    if (alphas == 0) {
        for (size_t i = 0; i < 16; ++i) {
            uint8_t* const to = &image.palette[4 * i];
            if (rules.early && h.kind == 0) to[0] = to[2], to[2] = to[1];
            to[3] = 0xff;
        }
    }
    image.format = CzFormat::Indexed4;
}

}  // namespace

// The six strings: Kanon.exe 0x140490ac4, compared at 0x1402623b0; CARTAGRA.exe 0x1402c6340.
bool isCz(ByteSpan data) {
    return data.size() >= 4 && (data[0] | 0x20) == 'c' && (data[1] | 0x20) == 'z' && data[2] >= '0' && data[2] <= '5' &&
           data[3] == 0;
}

CzHeader readCzHeader(ByteSpan data) {
    if (!isCz(data)) fail("Not a CZ picture");
    ByteReader in(data, "CZ header");
    in.skip(4);
    CzHeader h;
    h.version = data[2] - '0';
    const int32_t length = in.i32();
    if (length < 0) fail("CZ: bad header length");
    h.length = static_cast<uint32_t>(length);
    // Fields past the header's end are 0. Those inside must be there.
    const auto field16 = [&](size_t at) -> int {
        if (at + 2 > h.length) return 0;
        in.seek(at);
        return static_cast<int16_t>(in.u16());
    };
    const auto field8 = [&](size_t at) -> int {
        if (at + 1 > h.length) return 0;
        in.seek(at);
        return static_cast<int8_t>(in.u8());
    };
    h.width = field16(0x08), h.height = field16(0x0a);
    h.depth = field8(0x0c);
    h.kind = field8(0x0e);
    h.left = field16(0x10), h.top = field16(0x12);
    h.shownWidth = field16(0x14), h.shownHeight = field16(0x16);
    h.canvasWidth = field16(0x18), h.canvasHeight = field16(0x1a);
    h.anchorX = field16(0x1c), h.anchorY = field16(0x1e);
    return h;
}

void decodeCz(ByteSpan data, CzImage& into, unsigned threads, CzRules rules) {
    into.header = readCzHeader(data);
    into.format = CzFormat::Color;
    into.palette.fill(0);
    into.consumed = 0;
    const CzHeader& h = into.header;
    if (h.width <= 0 || h.height <= 0) fail("CZ: the picture has no pixels");
    const int bits = h.bitsPerPixel();
    const size_t width = static_cast<size_t>(h.width), height = static_cast<size_t>(h.height);
    if (bits != 32 && bits != 24 && bits != 8 && bits != 4) fail("CZ: unknown number of bits per pixel");
    // Only pictures with alpha are split into planes; the exe would write four bytes for each pixel of any.
    if (h.version >= 4 && bits != 32) fail("CZ: a picture in planes must have 32 bits per pixel");
    // The exe makes an empty texture of the others.
    if (rules.early) {
        if (h.version > 3) fail("CZ: this version of the engine has no such picture");
        if (bits <= 8 && h.kind != 0 && h.kind != 3) fail("CZ: unknown kind of palette picture");
    }
    if (!rules.early && bits == 8 && !(h.kind >= 2 && h.kind <= 4) && h.kind != 6) fail("CZ: unknown kind of palette picture");
    if (!rules.early && bits == 4 && h.kind != 4 && h.kind != 6) fail("CZ: unknown kind of 4-bit picture");

    const size_t paletteBytes = bits == 8 ? 0x400 : bits == 4 ? 0x40 : 0;
    if (data.size() < h.length || data.size() - h.length < paletteBytes) fail("CZ: the picture ends in its header");
    const uint8_t* const palette = data.data() + h.length;
    const size_t start = h.length + paletteBytes;
    const ByteSpan packed = data.subspan(start);
    size_t consumed = 0;
    if (bits == 32 || bits == 8) {
        unpackPixels(h, packed, width * height * static_cast<size_t>(bits / 8), into.pixels, consumed, threads, rules);
        if (bits == 8) {
            into.format = CzFormat::Indexed;
            if (rules.early) copyEarlyPalette(into, palette);
            else copyPalette(into, palette);
        }
    } else {
        Bytes stored;
        const size_t rowBytes = bits == 24 ? width * 3 : width / 2;
        unpackPixels(h, packed, rowBytes * height, stored, consumed, threads, rules);
        if (bits == 4) {
            expand4Bits(into, stored, palette, data.size() - h.length, rules);
        } else {
            into.pixels.resize(width * height * 4);
            for (size_t i = 0; i < width * height; ++i) {
                std::memcpy(into.pixels.data() + 4 * i, stored.data() + 3 * i, 3);
                into.pixels[4 * i + 3] = 0xff;
            }
        }
    }
    into.consumed = start + consumed;
}

CzImage decodeCz(ByteSpan data, unsigned threads, CzRules rules) {
    CzImage image;
    decodeCz(data, image, threads, rules);
    return image;
}

}  // namespace nyan::luca
