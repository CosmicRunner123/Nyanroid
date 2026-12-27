// LZW, CZ pictures, font info files and moving pictures, on data made up here.

#include <functional>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "check.hpp"
#include "nyan/luca/bgmovie.hpp"
#include "nyan/luca/cz_image.hpp"
#include "nyan/luca/font_info.hpp"
#include "nyan/luca/lzw.hpp"

using namespace nyan;
using namespace nyan::luca;
using luca_tests::throws;

namespace {

void put16(Bytes& out, int v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}

void put32(Bytes& out, uint32_t v) {
    put16(out, static_cast<int>(v & 0xffff));
    put16(out, static_cast<int>(v >> 16));
}

void append(Bytes& out, const Bytes& more) { out.insert(out.end(), more.begin(), more.end()); }

Bytes text(const char* s) { return Bytes(s, s + std::strlen(s)); }

// Bytes that repeat enough to give long phrases, and don't enough to fill the dictionary.
Bytes noise(size_t n, uint32_t seed) {
    Bytes out(n);
    for (uint8_t& b : out) {
        seed = seed * 1103515245 + 12345;
        b = static_cast<uint8_t>((seed >> 16) & ((seed >> 28) ? 0x3f : 0xff));
    }
    return out;
}

// The block list lzwPack() writes, without the string and the size in front.
Bytes blockList(const Bytes& data) {
    const Bytes packed = lzwPack(data);
    return Bytes(packed.begin() + 8, packed.end());
}

// The same list with its codes as bits: a flag and 15 bits, or 18 bits for codes that need them.
Bytes bitList(const Bytes& data, bool wide) {
    const Bytes list = blockList(data);
    const LzwBlocks blocks = lzwReadBlocks(list, LzwCodes::U16);
    Bytes table, streams;
    put32(table, static_cast<uint32_t>(blocks.blocks.size()));
    for (const LzwBlock& b : blocks.blocks) {
        Bytes stream;
        uint32_t held = 0;
        int count = 0;
        const auto bits = [&](uint32_t v, int n) {
            for (int i = 0; i < n; ++i) {
                held |= (v >> i & 1) << count;
                if (++count == 8) stream.push_back(static_cast<uint8_t>(held)), held = 0, count = 0;
            }
        };
        for (size_t i = 0; i + 1 < b.codes.size(); i += 2) {
            const uint32_t code = readLE16(&b.codes[i]);
            const bool w = wide || code >= 0x8000;
            bits(w, 1);
            bits(code, w ? 18 : 15);
        }
        if (count) stream.push_back(static_cast<uint8_t>(held));
        put32(table, static_cast<uint32_t>(stream.size()));
        put32(table, static_cast<uint32_t>(b.size));
        append(streams, stream);
    }
    append(table, streams);
    return table;
}

void lzwTests() {
    // By hand: "A", "B", then code number 0 and the byte after it, then code number 2 and the first byte of itself.
    const Bytes packed = lzwPack(text("ABABABA"));
    Bytes expected = text("LZW");
    expected.push_back(0);
    for (const uint32_t v : {7u, 1u, 4u, 7u}) put32(expected, v);
    for (const int code : {0x41, 0x42, 0x101, 0x103}) put16(expected, code);
    CHECK_EQ(packed, expected);
    CHECK_EQ(lzwUnpack(packed), text("ABABABA"));

    CHECK(isLzw(packed));
    CHECK(isLzw(text("lzw2")));
    CHECK(!isLzw(text("LZW3")));
    CHECK(!isLzw(text("LZ")));

    // More codes than one dictionary holds: a full block has 65,277.
    const Bytes big = noise(300000, 1);
    const Bytes bigPacked = lzwPack(big);
    CHECK_EQ(lzwUnpack(bigPacked), big);
    const LzwBlocks blocks = lzwReadBlocks(ByteSpan(bigPacked).subspan(8), LzwCodes::U16);
    CHECK(blocks.blocks.size() > 1);
    CHECK_EQ(blocks.blocks.front().codes.size(), size_t{65277 * 2});
    CHECK_EQ(blocks.size, big.size());
    CHECK_EQ(blocks.consumed, bigPacked.size() - 8);
    for (const size_t n : {1u, 2u, 3u, 17u, 256u, 5000u}) {
        const Bytes run(n, 7), mixed = noise(n, static_cast<uint32_t>(n));
        CHECK_EQ(lzwUnpack(lzwPack(run)), run);
        CHECK_EQ(lzwUnpack(lzwPack(mixed)), mixed);
    }

    // "LZW2": the same codes as bits.
    for (const bool wide : {false, true}) {
        Bytes two = text("LZW2");
        two.push_back(0);
        put32(two, static_cast<uint32_t>(big.size()));
        append(two, bitList(big, wide));
        CHECK_EQ(lzwUnpack(two), big);
    }

    Bytes cut = packed;
    cut.pop_back();
    CHECK(throws([&] { lzwUnpack(cut); }));
    Bytes wrong = packed;
    wrong[packed.size() - 1] = 0x7f;  // a phrase that comes much later
    CHECK(throws([&] { lzwUnpack(wrong); }));
    CHECK(throws([&] { lzwUnpack(text("something else")); }));
}

struct Picture {
    int version, width, height, depth, kind;
    uint32_t headerLength = 0x24;
};

Bytes czHeader(const Picture& p) {
    Bytes out = text("CZ");
    out.push_back(static_cast<uint8_t>('0' + p.version));
    out.push_back(0);
    put32(out, p.headerLength);
    put16(out, p.width), put16(out, p.height);
    out.push_back(static_cast<uint8_t>(p.depth));
    out.push_back(0);
    out.push_back(static_cast<uint8_t>(p.kind));
    out.push_back(0);
    for (const int v : {-3, 4, p.width - 1, p.height, 640, 480, 320, -240, 0, 0}) put16(out, v);
    out.resize(p.headerLength);
    return out;
}

// Packs the stored bytes the way version `v` keeps them; `rowBytes` for those that keep the differences of rows.
Bytes czBody(const Picture& p, const Bytes& stored) {
    if (p.version == 0) return stored;
    Bytes data = stored;
    if (p.version >= 3) {
        const int most = (p.height + 2) / 3;
        const size_t rowBytes = stored.size() / static_cast<size_t>(p.height);
        for (int y = p.height - 1; y > 0; --y) {
            if (y % most == 0) continue;
            for (size_t x = 0; x < rowBytes; ++x) {
                const size_t at = static_cast<size_t>(y) * rowBytes + x;
                data[at] = static_cast<uint8_t>(stored[at] - stored[at - rowBytes]);
            }
        }
    }
    if (p.version >= 4) {
        const size_t pixels = data.size() / 4;
        Bytes planes(data.size());
        for (size_t i = 0; i < pixels; ++i) {
            std::memcpy(&planes[3 * i], &data[4 * i], 3);
            planes[3 * pixels + i] = data[4 * i + 3];
        }
        data = planes;
    }
    return p.version == 2 || p.version == 5 ? bitList(data, false) : blockList(data);
}

void czTests() {
    for (int version = 0; version <= 5; ++version) {
        for (const int height : {1, 2, 3, 4, 5, 7, 100}) {
            const Picture p{version, 37, height, 32, 4};
            const Bytes pixels = noise(static_cast<size_t>(37 * height * 4), static_cast<uint32_t>(version * 100 + height));
            Bytes file = czHeader(p);
            append(file, czBody(p, pixels));
            const CzImage image = decodeCz(file);
            CHECK_EQ(image.pixels, pixels);
            CHECK_EQ(image.consumed, file.size());
            CHECK(image.format == CzFormat::Color);
        }
    }
    // Large enough for several blocks and threads.
    {
        const Picture p{4, 500, 301, 32, 4};
        const Bytes pixels = noise(500 * 301 * 4, 99);
        Bytes file = czHeader(p);
        append(file, czBody(p, pixels));
        CzImage image;
        decodeCz(file, image, 4);
        CHECK_EQ(image.pixels, pixels);
        const uint8_t* const memory = image.pixels.data();
        decodeCz(file, image, 4);  // the same memory again
        CHECK_EQ(image.pixels.data(), memory);
        CHECK_EQ(image.pixels, pixels);
        const CzHeader h = readCzHeader(ByteSpan(file).first(0x24));
        CHECK_EQ(h.version, 4);
        CHECK_EQ(h.width, 500);
        CHECK_EQ(h.height, 301);
        CHECK_EQ(h.left, -3);
        CHECK_EQ(h.top, 4);
        CHECK_EQ(h.shownWidth, 499);
        CHECK_EQ(h.canvasWidth, 640);
        CHECK_EQ(h.canvasHeight, 480);
        CHECK_EQ(h.anchorX, 320);
        CHECK_EQ(h.anchorY, -240);
        file.pop_back();
        CHECK(throws([&] { decodeCz(file, 4); }));
    }

    // 8 bits: numbers and a palette. Kind 2 has it as B G R A.
    Bytes palette(0x400);
    for (size_t i = 0; i < palette.size(); ++i) palette[i] = static_cast<uint8_t>(i * 7 + i / 4);
    for (const int version : {0, 1, 2, 3}) {
        for (const int kind : {2, 3, 4, 6}) {
            const Picture p{version, 16, 9, kind == 6 ? -8 : 8, kind, 0x12};
            const Bytes pixels = noise(16 * 9, static_cast<uint32_t>(kind));
            Bytes file = czHeader(p);
            append(file, palette);
            append(file, czBody(p, pixels));
            const CzImage image = decodeCz(file);
            CHECK_EQ(image.pixels, pixels);
            CHECK(image.format == CzFormat::Indexed);
            CHECK_EQ(image.palette[4 * 50], palette[4 * 50 + (kind == 2 ? 2 : 0)]);
            CHECK_EQ(image.palette[4 * 50 + 1], palette[4 * 50 + 1]);
            CHECK_EQ(image.palette[4 * 50 + 2], palette[4 * 50 + (kind == 2 ? 0 : 2)]);
            CHECK_EQ(image.palette[4 * 50 + 3], palette[4 * 50 + 3]);
            // Fields that would end after a short header are 0.
            CHECK_EQ(image.header.left, -3);
            CHECK_EQ(image.header.top, 0);
            CHECK_EQ(image.header.shownWidth, 0);
            CHECK_EQ(image.header.canvasWidth, 0);
            CHECK_EQ(image.header.bitsPerPixel(), 8);
        }
    }

    // 24 bits become opaque.
    for (const int version : {0, 1, 3}) {
        const Picture p{version, 5, 7, 24, 4};
        const Bytes pixels = noise(5 * 7 * 3, 5);
        Bytes file = czHeader(p);
        append(file, czBody(p, pixels));
        const CzImage image = decodeCz(file);
        CHECK_EQ(image.pixels.size(), size_t{5 * 7 * 4});
        for (size_t i = 0; i < 5 * 7; ++i) {
            CHECK(std::equal(&pixels[3 * i], &pixels[3 * i] + 3, &image.pixels[4 * i]));
            CHECK_EQ(image.pixels[4 * i + 3], 0xff);
        }
    }

    // 4 bits, white: turned into alpha.
    {
        const Picture p{0, 4, 2, 4, 4, 0x1c};
        Bytes file = czHeader(p);
        for (int i = 0; i < 16; ++i) put32(file, 0xffffffu | static_cast<uint32_t>(i * 16) << 24);
        append(file, Bytes{0x21, 0x43, 0x65, 0xf7});
        const CzImage image = decodeCz(file);
        CHECK_EQ(image.pixels, (Bytes{0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0xf0}));
        CHECK(image.format == CzFormat::Alpha);
        CHECK_EQ(image.palette[4 * 200 + 1], 0xff);
        CHECK_EQ(image.palette[4 * 200 + 3], 200);
    }
    // 4 bits, coloured: the exe takes the palette for the pixels. Without any alpha the colours are opaque.
    {
        const Picture p{0, 4, 2, 4, 6, 0x1c};
        Bytes file = czHeader(p);
        for (int i = 0; i < 16; ++i) put32(file, 0x030201u * static_cast<uint32_t>(i + 1));
        append(file, Bytes{0x21, 0x43, 0x65, 0xf7});
        const CzImage image = decodeCz(file);
        CHECK_EQ(image.pixels, (Bytes{1, 0, 2, 0, 3, 0, 0, 0}));
        CHECK(image.format == CzFormat::Indexed4);
        CHECK_EQ(image.palette[4 * 15 + 2], 48);
        CHECK_EQ(image.palette[4 * 15 + 3], 0xff);
        CHECK_EQ(image.palette[4 * 16 + 3], 0);
    }

    // LITBUS_WIN32.exe: its CZ2 keeps the differences of whole numbers, and its palettes are of kinds 0 and 3.
    const CzRules early{true};
    for (const int height : {1, 5, 8}) {
        for (const int width : {3, 4, 8, 16, 32}) {
            const Picture p{2, width, height, 32, 0};
            const size_t rowBytes = static_cast<size_t>(width) * 4;
            const Bytes pixels = noise(rowBytes * static_cast<size_t>(height), static_cast<uint32_t>(width + height));
            Bytes stored = pixels;
            for (int y = 1; y < height; ++y) {
                if (y % ((height + 2) / 3) == 0) continue;
                for (size_t x = 0; x < rowBytes; x += 4) {
                    const size_t at = static_cast<size_t>(y) * rowBytes + x;
                    const uint32_t less = readLE32(&pixels[at]) - readLE32(&pixels[at - rowBytes]);
                    for (int b = 0; b < 4; ++b) stored[at + static_cast<size_t>(b)] = static_cast<uint8_t>(less >> (8 * b));
                }
            }
            Bytes file = czHeader(p);
            append(file, blockList(stored));
            CHECK_EQ(decodeCz(file, 2, early).pixels, pixels);
        }
    }
    const auto earlyPalette = [&](int kind, const std::function<uint32_t(uint32_t)>& color) {
        Bytes file = czHeader({0, 4, 1, 8, kind, 0x12});
        for (uint32_t i = 0; i < 256; ++i) put32(file, color(i));
        append(file, Bytes{0, 1, 2, 200});
        return decodeCz(file, 1, early);
    };
    const auto mixed = [](uint32_t i) { return 0x010203u * (i % 80) | i << 24; };
    CHECK_EQ(earlyPalette(0, mixed).palette[4 * 2], 2);  // red is the third byte
    CHECK_EQ(earlyPalette(0, mixed).palette[4 * 2 + 2], 6);
    CHECK_EQ(earlyPalette(0, mixed).palette[4 * 2 + 3], 2);
    CHECK_EQ(earlyPalette(0, [&](uint32_t i) { return mixed(i) & 0xffffff; }).palette[4 * 2 + 3], 0xff);
    CHECK(earlyPalette(0, [](uint32_t) { return 0xffffffu; }).format == CzFormat::Indexed);
    CHECK_EQ(earlyPalette(3, mixed).palette[4 * 2], 6);
    CHECK(earlyPalette(3, mixed).format == CzFormat::Indexed);
    CHECK(earlyPalette(3, [](uint32_t i) { return i << 24; }).format == CzFormat::Alpha);
    CHECK(earlyPalette(3, [](uint32_t i) { return i << 24 | 0xffffff; }).format == CzFormat::Alpha);
    CHECK(earlyPalette(3, [](uint32_t i) { return i * 0x010101; }).format == CzFormat::Alpha);
    CHECK(earlyPalette(3, [](uint32_t i) { return i * 0x01010101; }).format == CzFormat::Indexed);  // one alpha is full
    CHECK(throws([&] { earlyPalette(4, mixed); }));
    {
        Bytes file = czHeader({0, 4, 2, 4, 0, 0x1c});
        for (int i = 0; i < 16; ++i) put32(file, 0x030201u * static_cast<uint32_t>(i + 1));
        append(file, Bytes{0x21, 0x43, 0x65, 0xf7});
        const CzImage image = decodeCz(file, 1, early);
        CHECK_EQ(image.palette[4 * 1], 6);
        CHECK_EQ(image.palette[4 * 1 + 1], 4);
        CHECK_EQ(image.palette[4 * 1 + 2], 4);
        CHECK_EQ(image.palette[4 * 1 + 3], 0xff);
        CHECK(throws([&] { decodeCz(file); }));
    }
    CHECK(throws([&] { decodeCz(czHeader({4, 4, 4, 32, 4}), 1, early); }));

    CHECK(isCz(Bytes{'c', 'Z', '3', 0}));
    CHECK(!isCz(Bytes{'C', 'Z', '6', 0}));
    CHECK(!isCz(Bytes{'C', 'Z', '3', '3'}));
    CHECK(!isCz(Bytes{'C', 'Z', '3'}));
    const auto bad = [](const Picture& p, size_t bytes) {
        return throws([&] {
            Bytes file = czHeader(p);
            append(file, Bytes(bytes));
            decodeCz(file);
        });
    };
    CHECK(!bad({0, 4, 4, 32, 4}, 64));
    CHECK(bad({0, 4, 4, 32, 4}, 63));          // pixels cut off
    CHECK(bad({0, 0, 4, 32, 4}, 64));          // no pixels
    CHECK(bad({0, 4, 4, 16, 4}, 64));          // 16 bits
    CHECK(bad({0, 4, 4, 8, 5}, 0x400 + 16));   // a kind the exe makes nothing of
    CHECK(bad({4, 4, 4, 24, 4}, 64));          // planes without alpha
    CHECK(bad({1, 4, 4, 32, 4}, 64));          // no blocks
}

void fontTests() {
    Bytes file;
    for (const int v : {20, 21, 10, 3}) put16(file, v);
    append(file, Bytes{0, 0, 0});
    append(file, Bytes{0xfe, 22, 1});  // advance: at most 20 + (20 * 4 + 17) / 35 = 22
    append(file, Bytes{3, 23, 0xff});
    Bytes map(0x20000);
    map[2 * 'A'] = 1;
    map[2 * 0x2212] = 2;
    append(file, map);
    append(file, Bytes(0x20000, 9));  // what no exe reads
    const FontInfo font(file);
    CHECK_EQ(font.size(), 20);
    CHECK_EQ(font.cell(), 21);
    CHECK_EQ(font.glyphCount(), size_t{3});
    CHECK_EQ(font.glyphIndex(u'A'), 1);
    CHECK_EQ(font.glyphIndex(u'B'), 0);
    CHECK_EQ(font.glyphIndex(0xff0d), 2);  // the mathematical minus stands in
    CHECK_EQ(font.glyph(1).bearing, -2);
    CHECK_EQ(font.glyph(1).advance, 22);
    CHECK_EQ(font.glyph(1).shift, 1);
    CHECK_EQ(font.glyph(2).advance, 22);
    CHECK_EQ(font.glyph(2).shift, -1);
    CHECK_EQ(font.glyph(3).advance, 0);
    CHECK_EQ(font.sheetX(13), 3 * 21);
    CHECK_EQ(font.sheetY(13), 21);
    CHECK_EQ(font.consumed(), size_t{8 + 9 + 0x20000});
    // What is missing at the end is 0.
    const FontInfo part(ByteSpan(file).first(8 + 3 + 2));
    CHECK_EQ(part.glyph(1).advance, 22);
    CHECK_EQ(part.glyph(1).shift, 0);
    CHECK_EQ(part.glyphIndex(u'A'), 0);
    CHECK(throws([&] { FontInfo(ByteSpan(file).first(7)); }));
}

void movieTests() {
    const auto header = [](uint32_t inFront) {
        Bytes f{'M', 'V', 'T', 0};
        for (const int v : {640, 360, 1280, 720, 1, 2, 3, 4, 30}) put16(f, v);
        append(f, Bytes{1, 2, 0, 1});
        put32(f, inFront);
        return f;
    };
    Bytes file = header(0);
    put32(file, 5);
    append(file, text("movie"));
    BgMovie m = readBgMovie(file);
    CHECK_EQ(m.width, 640);
    CHECK_EQ(m.height, 360);
    CHECK_EQ(m.shownWidth, 1280);
    CHECK_EQ(m.anchorY, 2);
    CHECK_EQ(m.statedRate, 30);
    CHECK(m.loop);
    CHECK(m.layout == BgMovieLayout::AlphaTop);
    CHECK(m.keepLast);
    CHECK_EQ(m.movieOffset, uint64_t{0x22});
    CHECK_EQ(m.movieSize, uint64_t{5});
    CHECK_EQ(m.smallSize, uint64_t{0});
    CHECK_EQ(m.consumed, uint64_t{file.size()});

    // Something in front, from the next multiple of 512 on, and a small movie behind.
    file = header(10);
    file.resize(512 + 10);
    put32(file, 600);
    file.resize(file.size() + 600, 1);
    put32(file, 3);
    append(file, text("low"));
    put16(file, 320), put16(file, 180);
    m = readBgMovie(file);
    CHECK_EQ(m.movieOffset, uint64_t{512 + 10 + 4});
    CHECK_EQ(m.movieSize, uint64_t{600});
    CHECK_EQ(m.smallOffset, uint64_t{512 + 10 + 4 + 600 + 4});
    CHECK_EQ(m.smallSize, uint64_t{3});
    CHECK_EQ(m.smallWidth, 320);
    CHECK_EQ(m.smallHeight, 180);
    CHECK_EQ(m.consumed, uint64_t{file.size()});

    // A movie that would end after the file is none.
    file = header(0);
    put32(file, 5);
    append(file, text("movi"));
    CHECK_EQ(readBgMovie(file).movieSize, uint64_t{0});
    CHECK(throws([] { readBgMovie(text("something else")); }));
    CHECK(isBgMovie(file));

    using enum MovieRateRule;
    CHECK_EQ(bgMovieFrameRate(29.97, 0, Thirty), 30.0);
    CHECK_EQ(bgMovieFrameRate(23.976, 0, FrameDuration), 24.0);
    CHECK_EQ(bgMovieFrameRate(0, 16666666, Thirty), 30.0);
    CHECK_EQ(bgMovieFrameRate(0, 16666666, FrameDuration), 60.0);
    CHECK_EQ(bgMovieFrameRate(0, 41708333, FrameDuration), 24.0);
    CHECK_EQ(bgMovieDueTime(1, 30), 0.0);
    CHECK_EQ(bgMovieDueTime(4, 30), 100.0);
}

}  // namespace

namespace luca_tests {

void imagesTests() {
    lzwTests();
    czTests();
    fontTests();
    movieTests();
}

}  // namespace luca_tests
