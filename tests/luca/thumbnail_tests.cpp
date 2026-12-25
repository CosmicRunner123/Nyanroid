// The pictures of saves: the scaler and the PNG writer and reader. The numbers expected are the exe's own results for
// the same made-up pictures: Kanon.exe's scaler (0x14025dbe0), encoder (0x140289ce0) and decoder (0x140286f00), run
// in an interpreter of its machine code; CARTAGRA.exe, LUNARiA.exe and AIR.exe give the same.

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "nyan/luca/thumbnail.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

ThumbnailImage madeUp(int width, int height, int channels = 3) {
    ThumbnailImage image;
    image.width = width;
    image.height = height;
    image.channels = channels;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int c = 0; c < channels; ++c)
                image.pixels.push_back(static_cast<uint8_t>(((x * x * 3 + y * 7 * x + c * 61) >> 3) ^ ((x / 9 + y / 6) % 2 * 170)));
    return image;
}

uint32_t check(const Bytes& data) { return static_cast<uint32_t>(crc32(0, data.data(), static_cast<uInt>(data.size()))); }

struct Scaling {
    int width, height, toWidth, toHeight;
    uint32_t expected;
};
const Scaling kScalings[] = {
    {64, 36, 22, 13, 0x5994b3b9}, {40, 30, 20, 15, 0x01758438}, {7, 90, 3, 11, 0x44ba147c},   // smaller
    {30, 20, 45, 50, 0x4fcce37d}, {1, 1, 4, 3, 0xba6b8bd1},                                   // larger
    {30, 40, 60, 10, 0x875e7a9c}, {60, 10, 30, 40, 0x35a3558a},                               // one of each: the width decides
    {50, 40, 50, 20, 0x20c78ad4}, {50, 40, 25, 40, 0x9201095a}, {20, 20, 30, 20, 0xb9db7c1b}, // one stays as it is
    {320, 180, 222, 125, 0xeebdaba6}, {480, 270, 408, 230, 0xf7344548},
};

void scalerTests() {
    for (const Scaling& s : kScalings) {
        const ThumbnailImage out = scaleThumbnail(madeUp(s.width, s.height), s.toWidth, s.toHeight);
        CHECK(out.width == s.toWidth && out.height == s.toHeight && out.channels == 3);
        CHECK_EQ(check(out.pixels), s.expected);
    }
    const ThumbnailImage same = madeUp(9, 5);
    CHECK(scaleThumbnail(same, 9, 5).pixels == same.pixels);
    // A width that stays as it is comes out white if anything is scaled at all.
    const Bytes white = scaleThumbnail(madeUp(50, 40), 50, 20).pixels;
    CHECK(std::count(white.begin(), white.end(), 255) == 50 * 20 * 3);
    CHECK(throws([&] { scaleThumbnail(madeUp(4, 4, 4), 2, 2); }));
    CHECK(throws([&] { scaleThumbnail(madeUp(4, 4), 0, 2); }));
}

void bitmapTests() {
    // Two rows of two pixels, B G R, the lower one first, each filled up to 8 bytes.
    const Bytes rows = {1, 2, 3, 4, 5, 6, 0, 0, 7, 8, 9, 10, 11, 12, 0, 0};
    const ThumbnailImage image = fromDib24(rows, 2, 2);
    CHECK(image.pixels == Bytes({9, 8, 7, 12, 11, 10, 3, 2, 1, 6, 5, 4}));
    CHECK(throws([&] { fromDib24(ByteSpan(rows).first(15), 2, 2); }));
}

struct Chunk {
    std::string type;
    Bytes data;
};
std::vector<Chunk> chunksOf(const Bytes& png) {
    std::vector<Chunk> chunks;
    for (size_t at = 8; at + 12 <= png.size();) {
        const size_t size = static_cast<size_t>(png[at]) << 24 | static_cast<size_t>(png[at + 1]) << 16 | static_cast<size_t>(png[at + 2]) << 8 | png[at + 3];
        const auto data = png.begin() + static_cast<std::ptrdiff_t>(at) + 8;
        chunks.push_back({std::string(data - 4, data), Bytes(data, data + static_cast<std::ptrdiff_t>(size))});
        at += size + 12;
    }
    return chunks;
}
Bytes pngOf(const std::vector<Chunk>& chunks) {
    Bytes png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    const auto put = [&](uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8) png.push_back(static_cast<uint8_t>(v >> shift));
    };
    for (const Chunk& chunk : chunks) {
        put(static_cast<uint32_t>(chunk.data.size()));
        const size_t start = png.size();
        png.insert(png.end(), chunk.type.begin(), chunk.type.end());
        png.insert(png.end(), chunk.data.begin(), chunk.data.end());
        put(static_cast<uint32_t>(crc32(0, &png[start], static_cast<uInt>(png.size() - start))));
    }
    return png;
}
// The rows of the PNG with their filters, unpacked: these don't depend on the zlib at hand.
Bytes filteredRows(const Bytes& png, size_t size) {
    Bytes packed, rows(size);
    for (const Chunk& chunk : chunksOf(png))
        if (chunk.type == "IDAT") packed.insert(packed.end(), chunk.data.begin(), chunk.data.end());
    uLongf length = static_cast<uLongf>(size);
    CHECK_EQ(uncompress(rows.data(), &length, packed.data(), static_cast<uLong>(packed.size())), Z_OK);
    CHECK_EQ(length, size);
    return rows;
}

struct Writing {
    int width, height, channels;
    uint32_t rows;  // check value of the rows with their filters
    uint32_t file;  // and of the file as the exe writes it
};
const Writing kWritings[] = {
    {40, 25, 3, 0x8e50dcd3, 0x771d0f7c}, {1, 30, 3, 0x8e9020bc, 0x70701fd9}, {30, 1, 3, 0x44bf6cc6, 0xe371b48e},
    {33, 20, 4, 0xd2ec42ed, 0x5403a8c1}, {222, 125, 3, 0xe1c86e86, 0x569301e0},
};

void pngTests() {
    for (const Writing& w : kWritings) {
        const ThumbnailImage image = madeUp(w.width, w.height, w.channels);
        const Bytes png = writeThumbnail(image);
        CHECK_EQ(check(filteredRows(png, static_cast<size_t>((w.width * w.channels + 1) * w.height))), w.rows);
        // This zlib is known to pack just as the one in the exes; others may do it in another way.
        if (std::string(zlibVersion()) == "1.3.1") CHECK_EQ(check(png), w.file);
        const std::vector<Chunk> chunks = chunksOf(png);
        CHECK(chunks.front().type == "IHDR" && chunks.back().type == "IEND" && pngOf(chunks) == png);
        for (size_t i = 1; i + 1 < chunks.size(); ++i) CHECK(chunks[i].type == "IDAT" && (chunks[i].data.size() == 8192 || i + 2 == chunks.size()));
        const ThumbnailImage back = readThumbnail(png);
        CHECK(back.width == w.width && back.height == w.height && back.channels == w.channels && back.pixels == image.pixels);
    }
    ThumbnailImage indexed = madeUp(20, 20, 1);
    CHECK(throws([&] { writeThumbnail(indexed); }));  // no palette
    for (int i = 0; i < 256; ++i) indexed.palette.push_back({static_cast<uint8_t>(i), 1, 2, static_cast<uint8_t>(255 - i)});
    const ThumbnailImage back = readThumbnail(writeThumbnail(indexed));
    CHECK(back.pixels == indexed.pixels && back.palette == indexed.palette);
}

// Files that are damaged in some way, and whether the exe still has a picture then.
struct Damaged {
    const char* what;
    Bytes png;
    bool readable;
};
std::vector<Damaged> damagedFiles() {
    const Bytes png = writeThumbnail(madeUp(40, 25));
    const std::vector<Chunk> whole = chunksOf(png);
    std::vector<Damaged> all;
    const auto add = [&](const char* what, bool readable, Bytes bytes) { all.push_back({what, std::move(bytes), readable}); };
    const auto cut = [&](size_t size) { return Bytes(png.begin(), png.begin() + static_cast<std::ptrdiff_t>(size)); };
    const auto changed = [&](auto change) {
        std::vector<Chunk> chunks = whole;
        change(chunks);
        return pngOf(chunks);
    };
    const auto flipped = [&](size_t at) {
        Bytes bytes = png;
        bytes[at] ^= 1;
        return bytes;
    };
    add("whole", true, png);
    add("no end", true, cut(png.size() - 12));
    add("cut in the last check value", false, cut(png.size() - 13));
    add("cut in the pixels", false, cut(png.size() / 2));
    add("the signature alone", false, cut(8));
    add("less than that", false, cut(5));
    add("another signature", false, flipped(1));
    add("the header's check value", true, flipped(8 + 8 + 13));
    add("the pixels' check value", true, flipped(png.size() - 13));
    add("a pixel", false, flipped(8 + 25 + 8 + 100));
    add("zlib's check value", false, changed([](auto& c) { c[1].data.back() ^= 1; }));
    add("pixels in two chunks", true, changed([](auto& c) {
            Chunk second{"IDAT", Bytes(c[1].data.begin() + 50, c[1].data.end())};
            c[1].data.resize(50);
            c.insert(c.begin() + 2, second);
        }));
    add("something between them", false, changed([](auto& c) {
            Chunk second{"IDAT", Bytes(c[1].data.begin() + 50, c[1].data.end())};
            c[1].data.resize(50);
            c.insert(c.begin() + 2, second);
            c.insert(c.begin() + 2, Chunk{"abCd", {1}});
        }));
    add("more behind the pixels", true, changed([](auto& c) { c[1].data.push_back(1); }));
    add("one row too few", false, changed([](auto& c) { c[0].data[7] = 26; }));
    add("one row too many", true, changed([](auto& c) { c[0].data[7] = 24; }));
    add("no pixels", false, changed([](auto& c) { c.erase(c.begin() + 1); }));
    add("no header", false, changed([](auto& c) { c.erase(c.begin()); }));
    add("an unknown chunk before the header", true, changed([](auto& c) { c.insert(c.begin(), Chunk{"abCd", {1, 2}}); }));
    add("a text before the header", false, changed([](auto& c) { c.insert(c.begin(), Chunk{"tEXt", {'a', 0, 'b'}}); }));
    add("a text behind it", true, changed([](auto& c) { c.insert(c.begin() + 1, Chunk{"tEXt", {'a', 0, 'b'}}); }));
    add("an unknown chunk that is needed", false, changed([](auto& c) { c.insert(c.begin() + 1, Chunk{"ABCD", {1}}); }));
    return all;
}

void damageTests() {
    for (const Damaged& file : damagedFiles()) {
        bool read = true;
        try {
            const ThumbnailImage image = readThumbnail(file.png);
            CHECK(image.width == 40 && image.pixels.size() == static_cast<size_t>(image.height) * 120);
        } catch (const Error&) {
            read = false;
        }
        if (read != file.readable) std::printf("  %s\n", file.what);
        CHECK_EQ(read, file.readable);
    }
}

void rulesTests() {
    const auto is = [](LucaGame game, int width, int height) {
        const ThumbnailRules rules = thumbnailRulesFor(game);
        return rules.width == width && rules.height == height;
    };
    CHECK(is(LucaGame::Kanon, 222, 125) && is(LucaGame::Air, 222, 125) && is(LucaGame::Cartagra, 328, 184));
    CHECK(is(LucaGame::Lunaria, 408, 230) && is(LucaGame::SummerPocketsRB, 320, 180) && is(LucaGame::Unknown, 222, 125));
}

}  // namespace

void thumbnailTests() {
    scalerTests();
    bitmapTests();
    pngTests();
    damageTests();
    rulesTests();
}

}  // namespace luca_tests
