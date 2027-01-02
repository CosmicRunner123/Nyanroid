// Unit tests for nyan_core that don't need game data. Run via `ctest`.

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numeric>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <zlib.h>
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>

#include "../core/src/cs2/emote_points.hpp"
#include "emote_file.hpp"
#include "tone_ogg.hpp"
#include "nyan/audio/mixer.hpp"
#include "nyan/common/engine.hpp"
#include "nyan/common/load_ahead.hpp"
#include "nyan/common/sjis.hpp"
#include "nyan/cs2/anm.hpp"
#include "nyan/cs2/blowfish.hpp"
#include "nyan/cs2/cursor_image.hpp"
#include "nyan/cs2/asset_index.hpp"
#include "nyan/cs2/expr.hpp"
#include "nyan/cs2/fes_ahead.hpp"
#include "nyan/cs2/fes_runtime.hpp"
#include "nyan/cs2/fes_script.hpp"
#include "nyan/cs2/game.hpp"
#include "nyan/cs2/pe_resources.hpp"
#include "nyan/cs2/hg_image.hpp"
#include "nyan/cs2/kcs_code.hpp"
#include "nyan/cs2/key_map.hpp"
#include "nyan/cs2/font_select.hpp"
#include "nyan/cs2/message_text.hpp"
#include "nyan/cs2/kif_archive.hpp"
#include "nyan/cs2/kif_seed_search.hpp"
#include "nyan/cs2/mersenne_twister.hpp"
#include "nyan/cs2/particle.hpp"
#include "nyan/cs2/save_data.hpp"
#include "nyan/cs2/scene_player.hpp"
#include "nyan/cs2/scene_text.hpp"
#include "nyan/cs2/text_ids.hpp"
#include "nyan/cs2/vars.hpp"
#include "nyan/cs2/vcodes.hpp"
#include "nyan/common/xml.hpp"

// stb_truetype, a private copy for this file (the renderer and the Diesel fonts build their own).
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#pragma GCC diagnostic pop

namespace {

// The Confirm key pressed on a screen alone (GameSession::key).
void pressConfirm(nyan::cs2::FesInstance& fes) {
    std::vector<nyan::cs2::FesInstance::KeyEntry> entries;
    fes.keyEntries(entries);
    nyan::cs2::FesInstance::keyPress(std::move(entries));
}

int failures = 0;

#define CHECK_EQ(actual, expected)                                                                     \
    do {                                                                                               \
        auto a_ = (actual);                                                                            \
        auto e_ = (expected);                                                                          \
        if (!(a_ == e_)) {                                                                             \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #actual " == " #expected);              \
            ++failures;                                                                                \
        }                                                                                              \
    } while (0)

// A font of just a name table and an OS/2 table (big-endian), named `family` / `sub` in US English.
nyan::Bytes testFont(const std::string& family, const std::string& sub, uint16_t weight, uint16_t fsSelection) {
    nyan::Bytes d;
    auto u16 = [](nyan::Bytes& b, uint32_t v) { b.push_back(static_cast<uint8_t>(v >> 8)), b.push_back(static_cast<uint8_t>(v)); };
    auto u32 = [&](nyan::Bytes& b, uint32_t v) { u16(b, v >> 16), u16(b, v & 0xFFFF); };
    // name: format 0, records for IDs 1, 2, 4 (platform 3, encoding 1, language 0x409), UTF-16BE.
    const std::string full = family + " " + sub;
    const std::string strs[3] = {family, sub, full};
    const uint16_t ids[3] = {1, 2, 4};
    nyan::Bytes name, text;
    u16(name, 0), u16(name, 3), u16(name, 6 + 12 * 3);
    for (int i = 0; i < 3; ++i) {
        u16(name, 3), u16(name, 1), u16(name, 0x409), u16(name, ids[i]);
        u16(name, static_cast<uint32_t>(strs[i].size() * 2)), u16(name, static_cast<uint32_t>(text.size()));
        for (char c : strs[i]) u16(text, static_cast<uint8_t>(c));
    }
    name.insert(name.end(), text.begin(), text.end());
    nyan::Bytes os2(86, 0);
    os2[1] = 1;  // version 1
    os2[4] = static_cast<uint8_t>(weight >> 8), os2[5] = static_cast<uint8_t>(weight);
    os2[62] = static_cast<uint8_t>(fsSelection >> 8), os2[63] = static_cast<uint8_t>(fsSelection);
    os2[79] = 0x02;  // ulCodePageRange1 (bytes 78-81) bit 17: Japanese 932
    // sfnt header and two table records (sorted tags: OS/2, name).
    u32(d, 0x00010000), u16(d, 2), u16(d, 32), u16(d, 1), u16(d, 0);
    const uint32_t os2At = 12 + 32, nameAt = os2At + static_cast<uint32_t>(os2.size());
    u32(d, 0x4F532F32), u32(d, 0), u32(d, os2At), u32(d, static_cast<uint32_t>(os2.size()));
    u32(d, 0x6E616D65), u32(d, 0), u32(d, nameAt), u32(d, static_cast<uint32_t>(name.size()));
    d.insert(d.end(), os2.begin(), os2.end());
    d.insert(d.end(), name.begin(), name.end());
    return d;
}

void testFontStyle() {
    using namespace nyan::cs2;
    // Windows' font mapper tells a family's faces apart by weight and style (meiryo.ttc's regular
    // and meiryob.ttc's bold メイリオ share their family name).
    const nyan::Bytes bold = testFont("Test", "Bold", 700, 0x20), regular = testFont("Test", "Regular", 400, 0x40);
    const nyan::Bytes italic = testFont("Test", "Italic", 400, 0x01);
    CHECK_EQ(fontFaceCount(bold), 1);
    const FontFamilyInfo b = fontFamilyInfo(bold, 0), r = fontFamilyInfo(regular, 0), i = fontFamilyInfo(italic, 0);
    CHECK_EQ(b.family, std::string("Test"));
    CHECK_EQ(b.weight, 700);
    CHECK_EQ(b.bold, true);
    CHECK_EQ(b.italic, false);
    CHECK_EQ(r.weight, 400);
    CHECK_EQ(r.bold, false);
    CHECK_EQ(i.italic, true);
    CHECK_EQ(b.codePages, 1u << 17);
    // The family names alone: "Test", not the full name "Test Bold" (which fontFaceNames has).
    const auto families = fontFamilyNames(bold, 0);
    CHECK_EQ(families.size(), size_t{1});
    CHECK_EQ(families.empty() ? std::string() : families[0], std::string("Test"));
    // Read from a file a page at a time: the same.
    const auto faces = fontFaces(nyan::SpanFile(nyan::ByteSpan(bold)));
    CHECK_EQ(faces.size(), size_t{1});
    CHECK_EQ(!faces.empty() && faces[0].families == families && faces[0].names == fontFaceNames(bold, 0) && faces[0].info.weight == 700 &&
                 faces[0].renderable == fontRenderable(bold, 0),
             true);
    CHECK_EQ(fontFaces(nyan::SpanFile(nyan::ByteSpan(bold).first(20))).empty() || !fontRenderable(bold, 0), true);
    const auto names = fontFaceNames(bold, 0);
    CHECK_EQ(std::find(names.begin(), names.end(), std::string("Test Bold")) != names.end(), true);
}

// A CFF2 (variable) font, as recent Android versions' Noto Sans CJK is: tools/gen/cff2_test_font.py's
// square "A", (100,0)-(500,400) at the default weight, each edge's move a blend with one region.
const char kCff2Font[] =
    "\x4f\x54\x54\x4f\x00\x0a\x00\x80\x00\x03\x00\x20\x43\x46\x46\x32\x42\xb4\x5b\x2d"
    "\x00\x00\x02\x68\x00\x00\x00\x5a\x4f\x53\x2f\x32\x45\x20\x44\xcb\x00\x00\x01\x10"
    "\x00\x00\x00\x60\x63\x6d\x61\x70\x00\x0c\x00\x94\x00\x00\x01\x78\x00\x00\x00\x34"
    "\x66\x76\x61\x72\x7e\x1d\x69\x92\x00\x00\x02\xc4\x00\x00\x00\x24\x68\x65\x61\x64"
    "\x61\x6e\x42\x70\x00\x00\x00\xac\x00\x00\x00\x36\x68\x68\x65\x61\x05\x7a\x01\xf7"
    "\x00\x00\x00\xe4\x00\x00\x00\x24\x68\x6d\x74\x78\x04\x4c\x00\x64\x00\x00\x01\x70"
    "\x00\x00\x00\x08\x6d\x61\x78\x70\x00\x02\x50\x00\x00\x00\x01\x08\x00\x00\x00\x06"
    "\x6e\x61\x6d\x65\x36\x60\xfe\x94\x00\x00\x01\xac\x00\x00\x00\x99\x70\x6f\x73\x74"
    "\x00\x03\x00\x00\x00\x00\x02\x48\x00\x00\x00\x20\x00\x01\x00\x00\x00\x01\x00\x00"
    "\x31\x33\x41\x22\x5f\x0f\x3c\xf5\x00\x03\x03\xe8\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x64\x00\x00\x01\xf4\x01\x90\x00\x00\x00\x03"
    "\x00\x02\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x03\x20\xff\x38\x00\x00\x02\x58"
    "\x00\x64\x00\x64\x01\xf4\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x02\x00\x00\x50\x00\x00\x02\x00\x00\x00\x03\x02\x26\x01\x90\x00\x05"
    "\x00\x04\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x3f\x3f\x3f\x3f\x00\x00\x00\x41\x00\x41"
    "\x03\x20\x00\x00\x00\x00\x03\x20\x00\xc8\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x20\x00\x00\x01\xf4\x00\x00\x02\x58\x00\x64\x00\x00\x00\x02"
    "\x00\x00\x00\x03\x00\x00\x00\x14\x00\x03\x00\x01\x00\x00\x00\x14\x00\x04\x00\x20"
    "\x00\x00\x00\x04\x00\x04\x00\x01\x00\x00\x00\x41\xff\xff\x00\x00\x00\x41\xff\xff"
    "\xff\xc0\x00\x01\x00\x00\x00\x00\x00\x00\x00\x06\x00\x4e\x00\x01\x00\x00\x00\x00"
    "\x00\x01\x00\x0c\x00\x00\x00\x01\x00\x00\x00\x00\x00\x02\x00\x07\x00\x0c\x00\x01"
    "\x00\x00\x00\x00\x01\x00\x00\x06\x00\x13\x00\x03\x00\x01\x04\x09\x00\x01\x00\x18"
    "\x00\x19\x00\x03\x00\x01\x04\x09\x00\x02\x00\x0e\x00\x31\x00\x03\x00\x01\x04\x09"
    "\x01\x00\x00\x0c\x00\x3f\x4e\x79\x61\x6e\x20\x54\x65\x73\x74\x20\x56\x46\x52\x65"
    "\x67\x75\x6c\x61\x72\x57\x65\x69\x67\x68\x74\x00\x4e\x00\x79\x00\x61\x00\x6e\x00"
    "\x20\x00\x54\x00\x65\x00\x73\x00\x74\x00\x20\x00\x56\x00\x46\x00\x52\x00\x65\x00"
    "\x67\x00\x75\x00\x6c\x00\x61\x00\x72\x00\x57\x00\x65\x00\x69\x00\x67\x00\x68\x00"
    "\x74\x00\x00\x00\x00\x03\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\x05\x00"
    "\x07\xdb\x0c\x24\xbb\x11\x9b\x18\x00\x00\x00\x00\x00\x1e\x00\x01\x00\x00\x00\x0c"
    "\x00\x01\x00\x00\x00\x16\x00\x01\x00\x01\x00\x00\x40\x00\x40\x00\x00\x00\x00\x00"
    "\x00\x01\x00\x00\x00\x00\x00\x02\x01\x01\x01\x19\xef\x8b\x15\xf8\x24\xef\x8c\x10"
    "\x8b\x05\x8b\xf8\x24\xef\x8c\x10\x05\xfc\x24\x27\x8c\x10\x8b\x05\x00\x00\x00\x01"
    "\x01\x01\x04\x8b\xe5\x12\x00\x00\x00\x01\x00\x00\x00\x10\x00\x02\x00\x01\x00\x14"
    "\x00\x00\x00\x08\x77\x67\x68\x74\x01\x90\x00\x00\x01\x90\x00\x00\x03\x84\x00\x00"
    "\x00\x00\x01\x00";

void testCff2Font() {
    const auto* data = reinterpret_cast<const unsigned char*>(kCff2Font);
    const nyan::Bytes bytes(data, data + sizeof(kCff2Font) - 1);
    CHECK_EQ(nyan::cs2::fontRenderable(bytes, 0), true);
    stbtt_fontinfo info;
    CHECK_EQ(stbtt_InitFont(&info, data, 0), 1);
    const int glyph = stbtt_FindGlyphIndex(&info, 'A');
    CHECK_EQ(glyph, 1);
    // At the default instance a blend keeps its defaults and drops the deltas.
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBox(&info, glyph, &x0, &y0, &x1, &y1);
    CHECK_EQ(x0, 100);
    CHECK_EQ(y0, 0);
    CHECK_EQ(x1, 500);
    CHECK_EQ(y1, 400);
    // The outline ends with the charstring (CFF2 has no endchar): a closed square.
    stbtt_vertex* v = nullptr;
    const int n = stbtt_GetGlyphShape(&info, glyph, &v);
    CHECK_EQ(n, 5);
    if (n == 5) {
        const int want[5][2] = {{100, 0}, {500, 0}, {500, 400}, {100, 400}, {100, 0}};
        for (int i = 0; i < 5; ++i) {
            CHECK_EQ(static_cast<int>(v[i].x), want[i][0]);
            CHECK_EQ(static_cast<int>(v[i].y), want[i][1]);
        }
    }
    stbtt_FreeShape(&info, v);
    int advance = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(&info, glyph, &advance, &lsb);
    CHECK_EQ(advance, 600);
}

void testCgKey() {
    using nyan::cs2::ScenePlayer;
    // cs2.exe 0x790750: first and second token joined by "_", then the later tokens' first letters.
    CHECK_EQ(ScenePlayer::cgKey("CG9_01a"), std::string("CG9_01a"));
    CHECK_EQ(ScenePlayer::cgKey("e_abc01MN,1,1"), std::string("e_abc01MN_1,1"));
    CHECK_EQ(ScenePlayer::cgKey("evx04m,a,a,b,b,a"), std::string("evx04m_a,abba"));
    CHECK_EQ(ScenePlayer::cgKey("Txyz01l,2,10,cc"), std::string("Txyz01l_2,1c"));
    CHECK_EQ(ScenePlayer::cgKey(""), std::string());
}

void testMersenneTwister() {
    // Reference values from Trigger's Python implementation (catsys/mt19937.py).
    CHECK_EQ(nyan::cs2::MersenneTwister::first(0), 0x1C75C7C9u);
    CHECK_EQ(nyan::cs2::MersenneTwister::first(4357), 0xAAE64AC3u);
    CHECK_EQ(nyan::cs2::MersenneTwister::first(0xDEADBEEF), 0x563B95F8u);

    for (uint32_t i = 0; i < 200; ++i) {  // the closed form is the generator's first number
        const uint32_t seed = i * 0x9E3779B9u;
        CHECK_EQ(nyan::cs2::MersenneTwister::first(seed), nyan::cs2::MersenneTwister(seed).next());
    }

    // `rand`: lo + genrand % (hi - lo + 1), unsigned; a reversed range wraps as the exe's does.
    nyan::cs2::seedRandom(4357);
    CHECK_EQ(nyan::cs2::randomBetween(0, 255), 0xC3);
    nyan::cs2::seedRandom(4357);
    CHECK_EQ(nyan::cs2::randomBetween(10, 19), 19);
    nyan::cs2::seedRandom(4357);
    CHECK_EQ(nyan::cs2::randomBetween(3, 1), static_cast<int32_t>(0xAAE64AC3u + 3u));
    // A fixed seed outlasts the clock's seeding (a new game).
    nyan::cs2::fixRandomSeed(4357);
    nyan::cs2::randomBetween(0, 9);
    nyan::cs2::seedRandomFromClock();
    CHECK_EQ(nyan::cs2::randomBetween(0, 255), 0xC3);
}

// A .cur of one w x h DIB: `bpp` bits (palette of two for 1 bit), rows bottom-up, then the AND mask.
nyan::Bytes testCursor(int w, int h, int bpp, int hotX, int hotY, const std::vector<uint32_t>& top, const std::vector<bool>& clear) {
    nyan::Bytes d;
    auto u16 = [&](uint32_t v) { d.push_back(static_cast<uint8_t>(v)), d.push_back(static_cast<uint8_t>(v >> 8)); };
    auto u32 = [&](uint32_t v) { u16(v & 0xFFFF), u16(v >> 16); };
    const size_t stride = (static_cast<size_t>(w) * bpp + 31) / 32 * 4, maskStride = (static_cast<size_t>(w) + 31) / 32 * 4;
    const size_t palette = bpp == 1 ? 8 : 0, size = 40 + palette + (stride + maskStride) * static_cast<size_t>(h);
    u16(0), u16(2), u16(1);
    d.push_back(static_cast<uint8_t>(w)), d.push_back(static_cast<uint8_t>(h)), d.push_back(0), d.push_back(0);
    u16(static_cast<uint32_t>(hotX)), u16(static_cast<uint32_t>(hotY)), u32(static_cast<uint32_t>(size)), u32(22);
    u32(40), u32(static_cast<uint32_t>(w)), u32(static_cast<uint32_t>(h * 2)), u16(1), u16(static_cast<uint32_t>(bpp));
    for (int i = 0; i < 6; ++i) u32(0);
    if (bpp == 1) u32(0x00000000), u32(0x00FFFFFF);  // black, white
    for (int y = h - 1; y >= 0; --y) {
        std::vector<uint8_t> row(stride, 0);
        for (int x = 0; x < w; ++x) {
            const uint32_t c = top[static_cast<size_t>(y) * w + x];
            if (bpp == 32) {
                for (int k = 0; k < 4; ++k) row[static_cast<size_t>(x) * 4 + k] = static_cast<uint8_t>(c >> (8 * k));
            } else if ((c & 0xFFFFFF) != 0) {
                row[static_cast<size_t>(x) / 8] |= static_cast<uint8_t>(0x80 >> (x % 8));
            }
        }
        d.insert(d.end(), row.begin(), row.end());
    }
    for (int y = h - 1; y >= 0; --y) {
        std::vector<uint8_t> row(maskStride, 0);
        for (int x = 0; x < w; ++x) {
            if (clear[static_cast<size_t>(y) * w + x]) row[static_cast<size_t>(x) / 8] |= static_cast<uint8_t>(0x80 >> (x % 8));
        }
        d.insert(d.end(), row.begin(), row.end());
    }
    return d;
}

void testCursorFile() {
    // 1 bit: white over black, the mask clearing the right column; rows come out top-down.
    std::vector<uint32_t> px = {0xFFFFFFFF, 0xFF000000, 0xFF000000, 0xFFFFFFFF};
    auto c = nyan::cs2::decodeCursorFile(testCursor(2, 2, 1, 1, 0, px, {false, true, false, true}));
    CHECK_EQ(c.has_value(), true);
    if (c) {
        CHECK_EQ(c->width, 2);
        CHECK_EQ(c->hotX, 1);
        CHECK_EQ(c->argb[0], 0xFFFFFFFFu);
        CHECK_EQ(c->argb[1], 0u);
        CHECK_EQ(c->argb[2], 0xFF000000u);
        CHECK_EQ(c->argb[3], 0u);
    }
    // 32 bits with alpha: the alpha stands, the mask is not used.
    std::vector<uint32_t> argb = {0x80FF0000, 0xFF00FF00, 0x00000000, 0xFF0000FF};
    c = nyan::cs2::decodeCursorFile(testCursor(2, 2, 32, 0, 1, argb, {true, true, true, true}));
    CHECK_EQ(c.has_value(), true);
    if (c) {
        CHECK_EQ(c->argb[0], 0x80FF0000u);
        CHECK_EQ(c->argb[3], 0xFF0000FFu);
        CHECK_EQ(c->hotY, 1);
    }
    CHECK_EQ(nyan::cs2::decodeCursorFile(nyan::Bytes{'R', 'I', 'F', 'F', 0, 0}).has_value(), false);
}

void testConcent() {
    using namespace nyan::cs2;
    // 4 groups of a head and 9 trail pieces; the point mid-screen, the box 1500 x 900.
    ParticleParams p;
    p.count = 40, p.texW = 256, p.texH = 256;
    p.f[0] = 10, p.f[1] = 50, p.f[2] = 15, p.f[3] = 640, p.f[4] = 360, p.f[5] = 1500, p.f[6] = 900;
    const uint32_t seed = 7;
    auto e = ParticleEffect::create("CONCENT", p, seed);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->globals() != nullptr, true);
    const auto& r = e->records();
    CHECK_EQ(r[0].v[0].alpha, 0);  // heads stay clear
    CHECK_EQ(r[0].pos[2], 500.0f);
    CHECK_EQ(r[0].pivot[0], 128.0f);
    // Init takes two integers a head (x, y; the floats have their own generator); the update's
    // first is the join test.
    ParticleRandom rng(seed);
    for (int i = 0; i < 2 * 4; ++i) rng.next();
    const bool joined = rng.next() % 10 == 0;
    e->step(1);
    // The first update's step is 0: a piece at the head, at its scale, at full alpha.
    CHECK_EQ(r[4].v[0].alpha, 255);
    CHECK_EQ(r[4].pos == r[0].pos, true);
    CHECK_EQ(r[4].scale == r[0].scale, true);
    // One group runs at first (the DLL's global starts at 1).
    CHECK_EQ(r[4 + 9].v[0].alpha, joined ? 255 : 0);
    const auto before = r[0].pos;
    e->step(1);
    // The next piece halfway along the step, stretched to 0.7 of it; the first fading.
    const float dx = r[0].pos[0] - before[0], dy = r[0].pos[1] - before[1];
    const float dist = std::sqrt(dx * dx + dy * dy);
    CHECK_EQ(dist > 0, true);
    CHECK_EQ(std::fabs(r[5].pos[0] - (before[0] + r[0].pos[0]) * 0.5f) < 1e-3f, true);
    CHECK_EQ(std::fabs(r[5].scale[1] - dist * 0.7f * r[0].scale[1]) < 1e-4f, true);
    CHECK_EQ(r[5].scale[0], r[0].scale[0]);
    CHECK_EQ(r[5].v[0].alpha, 255);
    CHECK_EQ(r[4].v[0].alpha, 226);  // 255 over 9 frames, one in
    // Turned so its y runs along the step (D3DX's z rotation takes y to (-sin, cos)).
    const float t = r[5].rot[2];
    CHECK_EQ(std::fabs(-std::sin(t) - dx / dist) < 1e-3f && std::fabs(std::cos(t) - dy / dist) < 1e-3f, true);
    // A second layer running it shares the DLL's globals; a fresh load has its own.
    auto shared = ParticleEffect::create("concent", p, seed + 1, e->globals());
    auto fresh = ParticleEffect::create("concent", p, seed + 1);
    CHECK_EQ(shared->globals() == e->globals(), true);
    CHECK_EQ(fresh->globals() != e->globals(), true);
    CHECK_EQ(ParticleEffect::create("kirakira", p, seed)->globals() == nullptr, true);
    // The layer's blend, as each DLL's Init sets its +0x10: concent and kirakira additive,
    // warukira not.
    CHECK_EQ(e->blend(), 1);
    CHECK_EQ(ParticleEffect::create("kirakira", p, seed)->blend(), 1);
    CHECK_EQ(ParticleEffect::create("warukira", p, seed)->blend(), 0);
}

void testDigi() {
    using namespace nyan::cs2;
    // A digi layer: the sweep 640,730 -> 640,-50 over 42 frames; f13 1 (additive).
    ParticleParams p;
    p.count = 50, p.texW = 512, p.texH = 512;
    p.planePos = {640, 360};  // its plane at rest
    const float f[] = {640, 730, 640, -50, 42, 50, 50, 100, 50, 250, 5, 20, 200, 1};
    for (size_t i = 0; i < 14; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("digi", p, 3);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    e->step(1);
    int lit = 0;
    bool tinted = true, quarters = true;
    for (const auto& r : e->records()) {
        lit += r.v[0].alpha != 0;
        tinted = tinted && r.v[0].r >= 225 && r.v[0].g >= 225 && r.v[0].b >= 225 && r.v[3].r == r.v[0].r;
        quarters = quarters && (r.v[0].u == 0.0f || r.v[0].u == 0.5f) && r.v[3].u == r.v[0].u + 0.5f;
        // Placed round the emitter's start (+-250, +-5), one step of at most 1 on.
        tinted = tinted && std::fabs(r.pos[1] - 730.0f) <= 6.0f;
    }
    CHECK_EQ(lit > 0, true);
    CHECK_EQ(tinted, true);
    CHECK_EQ(quarters, true);
    p.f[13] = 0;
    CHECK_EQ(ParticleEffect::create("digi", p, 3)->blend(), 0);
    // A plane moved 100 right follows as the DLL does: + (position - half the screen) a frame.
    auto a = ParticleEffect::create("digi", p, 3), b = ParticleEffect::create("digi", p, 3);
    b->setPlanePos(740, 360);
    a->step(1), b->step(1);
    CHECK_EQ(std::fabs(b->records()[0].pos[0] - a->records()[0].pos[0] - 100.0f) < 0.01f, true);
}

void testFilmNoise() {
    using namespace nyan::cs2;
    // A layer of eight records and no floats, as Happiness 2 loads it.
    ParticleParams p;
    p.count = 8, p.texW = 1024, p.texH = 1024;
    auto e = ParticleEffect::create("filmnoise", p, 7);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 0);
    const auto& rs = e->records();
    // The grain patches: over the screen, alpha 5, hidden until their first turn.
    CHECK_EQ(rs[0].pos[0] == 640.0f && rs[0].pos[1] == 360.0f && rs[0].pos[2] == 20.0f, true);
    CHECK_EQ(rs[0].scale[0] == 1.25f && rs[0].scale[1] == 0.8f, true);
    CHECK_EQ(static_cast<int>(rs[1].v[0].alpha), 5);
    CHECK_EQ(rs[1].v[0].v == 0.5f && rs[1].v[3].u == 0.625f && rs[1].v[3].v == 0.8125f, true);
    // Only the scratch shows at first.
    CHECK_EQ(projectParticles(*e, 1280, 720, 256).size(), static_cast<size_t>(1));
    CHECK_EQ(particleLayerOpacity(255), 256);  // a full layer keeps its records' alpha
    CHECK_EQ(particleLayerOpacity(254), 254);
    CHECK_EQ(particleLayerOpacity(-3), 0);
    CHECK_EQ(rs[2].pos[1] == 200.0f && rs[2].scale[0] >= 0.1f && rs[2].scale[0] <= 0.2f, true);
    for (int k = 3; k < 8; ++k) CHECK_EQ(rs[k].draw == 0 && rs[k].pos[2] == static_cast<float>(k - 2), true);
    // Both patches show in updates 4-5, 8-9, ... (a turn after more than one frame).
    std::string seen;
    for (int k = 0; k < 9; ++k) {
        e->step(1);
        seen += static_cast<char>('0' + rs[0].draw);
        CHECK_EQ(rs[0].draw, rs[1].draw);
    }
    CHECK_EQ(seen, std::string("000110011"));
    // The specks join one by one (one more when a random number % 30 is 0), all of them in time.
    int first[8] = {};
    for (int k = 1; k <= 2000; ++k) {
        e->step(1);
        for (int j = 3; j < 8; ++j)
            if (!first[j] && rs[j].draw) first[j] = k;
    }
    for (int j = 3; j < 8; ++j) CHECK_EQ(first[j] > 0 && (j == 3 || first[j] >= first[j - 1]), true);
    CHECK_EQ(rs[7].scale[0] >= 0.005f && rs[7].scale[0] <= 0.015f && rs[7].v[0].alpha < 200, true);
}

void testEnergy() {
    using namespace nyan::cs2;
    // `particle3 2 energy <texture> 80 18500 7 -40 390 640 780 90 30 600 120 1 20 30`.
    ParticleParams p;
    p.count = 80, p.texW = 256, p.texH = 256;
    const float f[] = {-40, 390, 640, 780, 90, 30, 600, 120, 1, 20, 30};
    for (size_t i = 0; i < 11; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("energy", p, 9);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    CHECK_EQ(rs[0].pos[0] == -40.0f && rs[0].pos[1] == 390.0f && rs[0].v[0].alpha == 0, true);
    for (const auto& r : rs) CHECK_EQ(r.scale[0] >= 0.6f && r.scale[0] <= 1.2f, true);
    // Two updates waiting (unseen, colours changing), then the fade-in from the third.
    e->step(1);
    e->step(1);
    CHECK_EQ(static_cast<int>(rs[5].v[0].alpha), 0);
    CHECK_EQ(rs[5].v[0].r >= 56 && rs[5].v[0].g >= 56 && rs[5].v[0].b >= 56, true);
    e->step(1);
    CHECK_EQ(rs[5].v[0].alpha > 0, true);
    for (int k = 0; k < 20; ++k) e->step(1);
    CHECK_EQ(static_cast<int>(rs[5].v[0].alpha), 255);  // in for 21 updates, then out
    const float before = rs[5].scale[0];
    e->step(1);
    CHECK_EQ(rs[5].scale[0] < before, true);
    // By then the path's 51 frames are over: every spark ends at the end point, out.
    for (int k = 0; k < 40; ++k) e->step(1);
    for (const auto& r : rs) CHECK_EQ(r.pos[0] == 640.0f && r.pos[1] == 780.0f && r.v[0].alpha == 0, true);
}

void testSteam() {
    using namespace nyan::cs2;
    // `particle3 7 steam <texture> 50 15500 0 120 80 80 90 100 70 60 50 40 10 60 0 720
    // 1250 720 55 1 1`: sand along the bottom edge, half of it under way at once.
    ParticleParams p;
    p.count = 50, p.texW = 256, p.texH = 256;
    const float f[] = {120, 80, 80, 90, 100, 70, 60, 50, 40, 10, 60, 0, 720, 1250, 720, 55, 1, 1};
    for (size_t i = 0; i < 18; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("steam", p, 11);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    // Every puff starts on the line (y 720, x 0-1250).
    for (const auto& r : rs) CHECK_EQ(std::fabs(r.pos[1] - 720.0f) < 0.01f && r.pos[0] >= -0.01f && r.pos[0] <= 1250.01f, true);
    for (int k = 0; k < 30; ++k) e->step(1);
    // The started ones rise (the line's start less its end, turned a quarter: up the screen).
    int up = 0, lit = 0;
    for (size_t i = 0; i < 25; ++i) {
        up += rs[i].pos[1] < 700.0f;
        lit += rs[i].v[0].alpha > 0;
    }
    CHECK_EQ(up >= 20 && lit >= 20, true);
    for (const auto& r : rs) CHECK_EQ(r.v[0].alpha <= 85, true);  // alpha 60 +- 25
}

void testDash() {
    using namespace nyan::cs2;
    // `particle3 0 dash <texture> 300 37500 0 1 100 40 -90 1280 360 50`.
    ParticleParams p;
    p.count = 300, p.texW = 256, p.texH = 64;
    const float f[] = {1, 100, 40, -90, 1280, 360, 50};
    for (size_t i = 0; i < 7; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("dash", p, 13);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    // The count is the DLL's global (1 in the file), up one an update: a second layer loaded
    // while this one runs shares it.
    auto e2 = ParticleEffect::create("dash", p, 14, e->globals());
    const auto& rs = e->records();
    for (int k = 0; k < 3; ++k) e->step(1);
    e2->step(1);  // 5 now
    int moving = 0;
    for (size_t i = 0; i < 6; ++i) moving += rs[i].v[0].alpha == 50;
    CHECK_EQ(moving, 4);  // heads 0-3 by the fourth update of the shared count (2, 3, 4, then 5)
    // Lines run left to right (-90 degrees), out of the band y 260-460 round the middle, even
    // ones above it and odd ones below.
    for (int k = 0; k < 3; ++k) e->step(1);
    for (size_t i = 0; i < 6; ++i) {
        CHECK_EQ(rs[i].pos[0] > -700.0f && rs[i].pos[0] < 0.0f, true);
        CHECK_EQ(i % 2 == 0 ? rs[i].pos[1] < 261.0f : rs[i].pos[1] > 459.0f, true);
        CHECK_EQ(std::fabs(rs[i].rot[2] + 1.5707964f) < 1e-6f, true);
    }
}

void testRising4() {
    using namespace nyan::cs2;
    // `particle3 0 rising4 <texture> 50 #259 3 580 500 0 40 0 0 580 -40 0`.
    ParticleParams p;
    p.count = 50, p.texW = 256, p.texH = 256;
    const float f[] = {580, 500, 0, 40, 0, 0, 580, -40, 0};
    for (size_t i = 0; i < 9; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("rising4", p, 15);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    CHECK_EQ(rs[0].pos[0] == 580.0f && rs[0].pos[1] == 500.0f && rs[0].v[0].alpha == 255 && rs[0].scale[0] == 0.4f, true);
    for (int k = 1; k <= 10; ++k) e->step(1);
    // One piece thrown an update; the head stays put (its second phase never starts).
    int lit = 0;
    for (size_t i = 1; i < 50; ++i) lit += rs[i].v[0].alpha > 0;
    CHECK_EQ(lit, 10);
    for (int k = 0; k < 100; ++k) e->step(1);
    CHECK_EQ(rs[0].pos[0] == 580.0f && rs[0].pos[1] == 500.0f, true);
    for (size_t i = 1; i < 50; ++i) {
        CHECK_EQ(std::fabs(rs[i].pos[0] - 580.0f) <= 250.5f && std::fabs(rs[i].pos[1] - 500.0f) <= 250.5f, true);
        CHECK_EQ(rs[i].scale[0] < 0.4f, true);
    }
    // rising3 (640 360 0, size 80, wait 1, 15 frames to 640 -80 0): the head goes.
    const float g[] = {640, 360, 0, 80, 1, 15, 640, -80, 0};
    for (size_t i = 0; i < 9; ++i) p.f[i] = g[i];
    auto r3 = ParticleEffect::create("rising3", p, 15);
    const auto& hs = r3->records();
    for (int k = 0; k < 3; ++k) r3->step(1);  // the wait ends at update 3 (clock 2 > 1)
    CHECK_EQ(hs[0].pos[1], 360.0f);
    for (int k = 0; k < 8; ++k) r3->step(1);
    CHECK_EQ(hs[0].pos[1] < 200.0f && hs[0].pos[1] > -80.0f, true);
    for (int k = 0; k < 20; ++k) r3->step(1);
    CHECK_EQ(hs[0].pos[0] == 640.0f && hs[0].pos[1] == -80.0f, true);
}

void testRingWave() {
    using namespace nyan::cs2;
    // `particle3 0 ring <texture> 20 22500 7 5 640 360 1 500 5 1 25`: four rings of
    // five records, one every five updates.
    ParticleParams p;
    p.count = 20, p.texW = 512, p.texH = 512;
    const float f[] = {5, 640, 360, 1, 500, 5, 1, 25};
    for (size_t i = 0; i < 8; ++i) p.f[i] = f[i];
    p.planePos = {640, 360};
    auto e = ParticleEffect::create("ring", p, 1);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    e->step(1);  // head 0: fades in to 200 in one frame's time, at 0.01
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 0);
    CHECK_EQ(rs[4].pos[2] == 1.0f && rs[4].v[0].alpha == 10, true);  // its first copy, alpha 10
    e->step(1);
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 200);
    for (int k = 0; k < 13; ++k) e->step(1);  // update 15: head 0 is halfway (13 + 1 + 1 frames)
    CHECK_EQ(rs[0].scale[0] > 2.0f && rs[0].scale[0] < 3.0f && rs[0].v[0].alpha > 0, true);
    CHECK_EQ(rs[3].scale[0] == 0.01f && rs[3].v[0].alpha == 0, true);  // head 3 starts at update 16
    for (int k = 0; k < 30; ++k) e->step(1);
    CHECK_EQ(rs[0].scale[0] == 5.0f && rs[0].v[0].alpha == 0, true);  // done, and stays so
    // Heads follow their plane's move; their copies stay at the centre.
    e->setPlanePos(740, 360);
    e->step(1);
    CHECK_EQ(rs[3].pos[0] == 740.0f && rs[4].pos[0] == 640.0f, true);
    // hadou (640 360, 1-800 percent, every 50, alpha 50 over 20 in, 120 out, 220 wait)
    // is 1.1 times wider than high and starts again after its wait.
    ParticleParams q;
    q.count = 20, q.texW = 512, q.texH = 512;
    const float g[] = {5, 640, 360, 1, 800, 50, 50, 20, 120, 220};
    for (size_t i = 0; i < 10; ++i) q.f[i] = g[i];
    auto h = ParticleEffect::create("hadou", q, 2);
    const auto& hs = h->records();
    for (int k = 0; k < 60; ++k) h->step(1);
    CHECK_EQ(std::fabs(hs[0].scale[0] - hs[0].scale[1] * 1.1f) < 1e-5f && hs[0].v[0].alpha > 0 && hs[0].v[0].alpha <= 50, true);
    // Each phase turns once its count passes its frames: in at update 22, out at 143, the wait
    // at 364; update 365 starts the ring again at its first scale.
    for (int k = 0; k < 304; ++k) h->step(1);
    CHECK_EQ(hs[0].scale[1] == 8.0f, true);
    h->step(1);
    CHECK_EQ(hs[0].scale[1] == 0.01f && hs[0].scale[0] == 0.01f, true);
}

void testWcMirror() {
    using namespace nyan::cs2;
    // `particle3 3 wc_mirror <texture> 40 15500 0 640 360 90 30 2 1 400 40 100 120 30
    // 10 30 1`.
    ParticleParams p;
    p.count = 40, p.texW = 64, p.texH = 64;
    const float f[] = {640, 360, 90, 30, 2, 1, 400, 40, 100, 120, 30, 10, 30, 1};
    for (size_t i = 0; i < 14; ++i) p.f[i] = f[i];
    p.planePos = {640, 360};
    auto e = ParticleEffect::create("wc_mirror", p, 3);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    // Top corners coloured (one channel 225-255), bottom ones white; pivot on the bottom edge.
    const auto& v = rs[0].v;
    CHECK_EQ(std::max({v[0].r, v[0].g, v[0].b}) >= 225 && std::min({v[0].r, v[0].g, v[0].b}) < 30, true);
    CHECK_EQ(v[2].r == 255 && v[3].b == 255 && rs[0].pivot[1] == 64.0f, true);
    CHECK_EQ(std::fabs(rs[0].scale[1] - rs[0].scale[0] * 6.0f) < 1e-5f, true);
    for (int k = 0; k < 20; ++k) e->step(1);
    // Shards on their circles round the axis (radius 50-150), tilted by -30 degrees, facing it.
    for (size_t i = 0; i < 20; ++i) {
        const float dx = rs[i].pos[0] - 640.0f, dz = rs[i].pos[2];
        const float d = std::sqrt(dx * dx + dz * dz);
        CHECK_EQ(d >= 49.0f && d <= 151.0f && rs[i].pos[1] == 360.0f, true);
        CHECK_EQ(std::fabs(rs[i].rot[0] + 0.5235988f) < 1e-5f, true);
    }
    CHECK_EQ(rs[25].v[0].alpha, 0);  // not started yet
    // wc_prism: the same, every corner coloured.
    auto q = ParticleEffect::create("wc_prism", p, 3);
    const auto& w = q->records()[0].v;
    CHECK_EQ(std::max({w[3].r, w[3].g, w[3].b}) >= 225 && std::min({w[3].r, w[3].g, w[3].b}) < 30, true);
}

void testPaper() {
    using namespace nyan::cs2;
    // `particle3 0 paper <texture> #250 #259 5 1 1000 10 50 1 1 1`.
    ParticleParams p;
    p.count = 40, p.texW = 128, p.texH = 128;
    const float f[] = {1, 1000, 10, 50, 1, 1, 1};
    for (size_t i = 0; i < 7; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("paper", p, 21);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 0);
    const auto& rs = e->records();
    // Colours from the DLL's table of seven; a line above the screen; 0.1-0.15 of the texture.
    for (const auto& r : rs) {
        const int b = r.v[0].b, g = r.v[0].g, red = r.v[0].r;
        CHECK_EQ((b == 240 && g == 240 && red == 240) || ((b == 110 || b == 255) && (g == 110 || g == 255) && (red == 110 || red == 255)), true);
        CHECK_EQ(r.pos[1] == -50.0f && r.scale[0] >= 0.1f && r.scale[0] <= 0.15f, true);
    }
    // Half start part-way (f5): those show at once, below the line.
    e->step(1);
    int shown = 0;
    for (size_t i = 0; i < 20; ++i) shown += rs[i].v[0].alpha == 255 && rs[i].pos[1] > -50.0f;
    CHECK_EQ(shown >= 15, true);
    // The CRT rand() (the first step's length) is the DLL's: a fresh load starts it again, a load
    // while another layer runs paper carries on its sequence.
    auto fresh = ParticleEffect::create("paper", p, 21);
    auto again = ParticleEffect::create("paper", p, 21);
    auto shared = ParticleEffect::create("paper", p, 21, e->globals());
    for (int k = 0; k < 30; ++k) fresh->step(1), again->step(1), shared->step(1);
    CHECK_EQ(fresh->records()[3].pos[1], again->records()[3].pos[1]);
    CHECK_EQ(fresh->records()[3].pos[1] != shared->records()[3].pos[1], true);
}

void testWcSlash() {
    using namespace nyan::cs2;
    // `particle3 4 wc_slash <texture> 100 17500 0 1200 920 1000 640 300 0 -1000 720
    // -1000 110 60 0 50 130 200 1`.
    ParticleParams p;
    p.count = 100, p.texW = 256, p.texH = 256;
    const float f[] = {1200, 920, 1000, 640, 300, 0, -1000, 720, -1000, 110, 60, 0, 50, 130, 200, 1};
    for (size_t i = 0; i < 16; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("wc_slash", p, 4);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    e->step(1);  // clock 0: no step yet, one piece from the start to itself
    CHECK_EQ(rs[0].v[0].x == 1200.0f && rs[0].v[1].x == 1200.0f, true);
    // The fan's point: the ends' middle (100, 820, 0) pushed half as far again from (640, 300, 0).
    CHECK_EQ(rs[0].v[2].x == -170.0f && rs[0].v[2].y == 1080.0f && rs[0].v[3].z == 0.0f, true);
    CHECK_EQ(rs[0].scale[0] == 1.3f && rs[0].pivot[0] == 128.0f, true);
    for (int k = 0; k < 10; ++k) e->step(1);
    // Pieces chain along the path: each starts where the one before ends.
    int chained = 0;
    for (size_t i = 2; i < 20; ++i) chained += rs[i].v[0].x == rs[i - 1].v[1].x || rs[i].v[3].alpha == 0;
    CHECK_EQ(chained, 18);
    CHECK_EQ(rs[1].v[0].alpha > 0, true);  // fading in towards 200
}

void testRubble() {
    using namespace nyan::cs2;
    // `particle3 0 rubble <texture> 500 8600 5 1080 230 0 280 510 1000 10 600 50`.
    ParticleParams p;
    p.count = 500, p.texW = 64, p.texH = 64;
    const float f[] = {1080, 230, 0, 280, 510, 1000, 10, 600, 50};
    for (size_t i = 0; i < 9; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("rubble", p, 5);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 0);
    const auto& rs = e->records();
    CHECK_EQ(rs[0].pos[0] == 1080.0f && rs[0].pos[1] == 230.0f, true);  // piece 0 at the line's start
    CHECK_EQ(rs[250].pos[2] > 300.0f && rs[250].pos[2] < 700.0f, true);   // piece 250 about halfway
    e->step(1);  // 50 a update
    CHECK_EQ(rs[49].v[0].alpha == 0 && rs[50].v[0].alpha == 0, true);  // in from 0 over a tenth of life
    for (int k = 0; k < 40; ++k) e->step(1);
    CHECK_EQ(rs[0].v[0].alpha > 0 && rs[0].pos[1] < 230.0f, true);  // rising, fading in
    for (int k = 0; k < 700; ++k) e->step(1);
    const float y = rs[0].pos[1];
    e->step(1);
    CHECK_EQ(rs[0].pos[1] == y && rs[0].v[0].alpha == 255, true);  // done: it stays
}

void testWcThunder() {
    using namespace nyan::cs2;
    // `particle3 7 wc_thunder <texture> 4 37500 0 1 400 360 150 1 1 60`.
    ParticleParams p;
    p.count = 4, p.texW = 256, p.texH = 512;
    const float f[] = {1, 400, 360, 150, 1, 1, 60};
    for (size_t i = 0; i < 7; ++i) p.f[i] = f[i];
    p.planePos = {640, 360};
    auto e = ParticleEffect::create("wc_thunder", p, 6);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    // The CRT's first rand() (41) & 3 = 1: column 0.25-0.5; 1.05-1.8 wide, 4.5 tall.
    CHECK_EQ(rs[0].v[0].u == 0.25f && rs[0].v[3].u == 0.5f && rs[0].v[3].v == 1.0f, true);
    CHECK_EQ(rs[0].scale[0] >= 1.05f && rs[0].scale[0] <= 1.8f && rs[0].scale[1] == 4.5f, true);
    e->step(1);
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 0);  // the first bolt starts at the second update
    e->step(1);
    e->step(1);
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 255);
    for (int k = 0; k < 80; ++k) e->step(1);
    for (const auto& r : rs) CHECK_EQ(r.v[0].alpha, 0);  // all done; the layer stops updating
}

void testProtect() {
    using namespace nyan::cs2;
    // `particle3 1 protect <texture> 26 7600 1 390 360 170 430 400` (f5 0: alpha blend
    // until the fade-out).
    ParticleParams p;
    p.count = 26, p.texW = 512, p.texH = 512;
    const float f[] = {390, 360, 170, 430, 400};
    for (size_t i = 0; i < 5; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("protect", p, 3);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    const auto& rs = e->records();
    CHECK_EQ(e->blend(), 0);
    CHECK_EQ(rs[0].v[0].alpha == 0 && rs[0].v[3].alpha == 0, true);  // the head is not drawn
    CHECK_EQ(rs[13].v[0].x == 0 && rs[13].v[3].y == 0, true);  // the faces start collapsed
    e->step(1);
    CHECK_EQ(e->samplerStates().size(), size_t{2});
    CHECK_EQ(e->samplerStates()[0].type == 1 && e->samplerStates()[0].value == 1, true);  // ADDRESSU WRAP
    CHECK_EQ(e->samplerStates()[1].type == 2 && e->samplerStates()[1].value == 1, true);  // ADDRESSV WRAP
    // Face 12 (record 13), the middle: (-50, -50, 0) x 1.7 about (390, 360); facing the camera,
    // full light; alpha 0 at the first update.
    CHECK_EQ(rs[13].v[0].x == 305.0f && rs[13].v[0].y == 275.0f && rs[13].v[3].x == 475.0f, true);
    CHECK_EQ(static_cast<int>(rs[13].v[0].r), 255);
    CHECK_EQ(static_cast<int>(rs[13].v[0].alpha), 0);
    // Face 4 (record 5), top right, turned 8.4 degrees away: (0.1455 - 0.9894) onto 255-60.
    CHECK_EQ(static_cast<int>(rs[5].v[0].g), 239);
    // The scroll: 0.043 eased by (1 - sin(90 / 65 degrees)) at the first update.
    CHECK_EQ(std::fabs(rs[13].v[0].u - (0.4f + 0.043f * 0.97584f)) < 1e-5f, true);
    CHECK_EQ(std::fabs(rs[13].v[1].u - rs[13].v[0].u - 0.2f) < 1e-6f, true);
    for (int k = 1; k <= 60; ++k) e->step(1);  // updates 1-60: fading in
    CHECK_EQ(static_cast<int>(rs[13].v[0].alpha), 255);
    CHECK_EQ(static_cast<int>(rs[5].v[2].alpha), 32);  // the table's 32
    CHECK_EQ(rs[13].v[0].u > 1.0f, true);  // past the texture: it wraps
    for (int k = 61; k <= 64; ++k) e->step(1);  // the hold; the scroll's last updates
    const float u = rs[13].v[0].u;
    e->step(1);
    e->step(1);
    CHECK_EQ(e->blend(), 0);
    CHECK_EQ(rs[13].v[0].u, u);  // the scroll has stopped (the head's clock at 65)
    e->step(1);  // update 67: the fade-out starts, additive
    CHECK_EQ(e->blend(), 1);
    e->step(1);
    CHECK_EQ(static_cast<int>(rs[13].v[0].alpha), 250);
    for (int k = 69; k <= 140; ++k) e->step(1);
    for (const auto& r : rs) CHECK_EQ(r.v[0].alpha, 0);
}

void testStar() {
    using namespace nyan::cs2;
    // 560 records and six floats, as Happiness 2 loads it: seven groups of 80 (a head, 79 sparks).
    ParticleParams p;
    p.count = 560, p.texW = 512, p.texH = 512;
    const float f[] = {210, 560, 900, -800, 15, 10};
    for (size_t i = 0; i < 6; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("o_150102", p, 9);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    auto sparkOf = [&](size_t g, size_t k) -> const ParticleRecord& { return rs[7 + g * 79 + k]; };
    for (size_t g = 0; g < 7; ++g) CHECK_EQ(rs[g].v[0].alpha == 0 && rs[g].v[3].alpha == 0, true);  // heads: not drawn
    // Group 1's colour (.data 0x10012d30: b 10, g 255, r 255); a lower quarter of the texture.
    const auto& s1 = sparkOf(1, 0);
    CHECK_EQ(s1.v[0].b == 10 && s1.v[0].g == 255 && s1.v[0].r == 255 && s1.v[0].alpha == 0, true);
    CHECK_EQ((s1.v[0].u == 0.0f || s1.v[0].u == 0.5f) && s1.v[0].v == 0.5f && s1.v[3].v == 1.0f, true);
    CHECK_EQ(s1.pivot[0] == 256.0f && s1.pivot[1] == 256.0f, true);
    e->step(1);
    // Each head starts 17 sparks in its first update (o_150102's limit 16, plus one).
    for (size_t g = 0; g < 7; ++g) {
        int started = 0;
        for (size_t k = 0; k < 79; ++k) started += sparkOf(g, k).pos[0] != 0 || sparkOf(g, k).pos[1] != 0;
        CHECK_EQ(started, 17);
    }
    // At the start, within +-100 x the head's size (0.15 x 0.94: +-14.1 units).
    const auto& s0 = sparkOf(3, 0);
    CHECK_EQ(std::fabs(s0.pos[0] - 210.0f) < 14.2f && std::fabs(s0.pos[1] - 560.0f) < 14.2f, true);
    // The head's size as it starts it (0.15 x 0.94), 0.7 of that for the right quarter, then the
    // update's 0.99.
    const float want = 0.15f * 0.94f * (s0.v[0].u > 0.4f ? 0.7f : 1.0f) * 0.99f;
    CHECK_EQ(std::fabs(s0.scale[0] - want) < 1e-6f && s0.scale[1] == s0.scale[0], true);
    // Group 3 is the fan's middle (0 degrees): its head runs straight at the end, 10 frames, and
    // stops just past it (x 1.01^3).
    for (int k = 0; k < 11; ++k) e->step(1);
    const float dx = 690, dy = -1360, len = std::sqrt(dx * dx + dy * dy);
    const float hx = rs[3].pos[0], hy = rs[3].pos[1];
    CHECK_EQ(std::fabs((hx - 210) * dy - (hy - 560) * dx) / len < 0.5f, true);  // on the line
    CHECK_EQ(std::fabs(std::sqrt((hx - 210) * (hx - 210) + (hy - 560) * (hy - 560)) - len * 1.030301f) < 1.0f, true);
    // Group 0 is the fan's edge, 70 degrees anticlockwise of it (y down: turned towards -x).
    const float ax = rs[0].pos[0] - 210, ay = rs[0].pos[1] - 560;
    const float turn = std::atan2(ay, ax) - std::atan2(dy, dx);
    CHECK_EQ(std::fabs(turn + 70.0f * 3.14159265f / 180.0f) < 0.01f, true);
    // Arrived: no more sparks; after 120 frames all are done.
    for (int k = 0; k < 130; ++k) e->step(1);
    for (size_t i = 7; i < rs.size(); ++i) CHECK_EQ(rs[i].v[0].alpha, 0);
}

void testExprode() {
    using namespace nyan::cs2;
    // `particle3 0 exprode <texture> 50 #259 5 640 300 100 50 5 20 15`.
    ParticleParams p;
    p.count = 50, p.texW = 512, p.texH = 512;
    const float f[] = {640, 300, 100, 50, 5, 20, 15};
    for (size_t i = 0; i < 7; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("exprode", p, 4);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 0);
    const auto& rs = e->records();
    for (const auto& r : rs) {
        CHECK_EQ(r.pos[0] >= 590 && r.pos[0] <= 690 && r.pos[1] >= 250 && r.pos[1] <= 350, true);
        CHECK_EQ(r.scale[0] >= 0.5f && r.scale[0] <= 1.0f && r.scale[1] == r.scale[0], true);
        CHECK_EQ(r.v[0].alpha == 0 && r.v[3].u == 0.2f && r.v[3].v == 0.2f, true);
    }
    const float y11 = rs[11].pos[1];
    e->step(1);  // the DLL's count: 1 + 10 puffs move
    CHECK_EQ(rs[10].pos[1] < 350.0f && rs[11].pos[1] == y11, true);
    for (int k = 1; k <= 5; ++k) e->step(1);
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 255);  // faded in at its clock's 5
    CHECK_EQ(rs[0].v[0].u == 0.6f && rs[0].v[0].v == 0.0f, true);  // cell round(5 / 40 x 24) = 3
    for (int k = 6; k <= 30; ++k) e->step(1);  // the hold ends at 27; fading out, spinning
    CHECK_EQ(rs[0].v[0].alpha < 255 && rs[0].rot[2] > 0.0f && rs[0].scale[0] < rs[1].scale[0] * 2.0f, true);
    for (int k = 31; k <= 60; ++k) e->step(1);
    for (const auto& r : rs) CHECK_EQ(r.v[0].alpha, 0);
    // A second layer loaded while this one runs shares the count (50 already): all of its puffs
    // move from its first update.
    auto e2 = ParticleEffect::create("exprode", p, 5, e->globals());
    const float y49 = e2->records()[49].pos[1];
    e2->step(1);
    CHECK_EQ(e2->records()[49].pos[1] < y49, true);
}

void testCmnptcl() {
    using namespace nyan::cs2;
    // A Particle Designer file as cmnptcl reads it (ptcl<f0><f1>.plist through the host): one
    // particle a 6 frames (10 records over a 1 s life), straight up at 60 px/s, no variance.
    auto plist = [](const char* duration) {
        std::string s = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>angle</key><real>90</real><key>angleVariance</key><real>0</real>
<key>blendFuncDestination</key><integer>1</integer><key>blendFuncSource</key><integer>770</integer>
<key>duration</key><real>)";
        s += duration;
        s += R"(</real><key>emitterType</key><real>0</real>
<key>finishColorAlpha</key><real>1</real><key>finishColorBlue</key><real>0.25</real>
<key>finishColorGreen</key><real>0.5</real><key>finishColorRed</key><real>1</real>
<key>finishParticleSize</key><real>60</real><key>gravityx</key><real>0</real><key>gravityy</key><real>0</real>
<key>maxParticles</key><real>150</real><key>particleLifespan</key><real>1</real>
<key>particleLifespanVariance</key><real>0</real><key>radialAcceleration</key><real>0</real>
<key>rotationStart</key><real>0</real><key>sourcePositionx</key><real>640</real>
<key>sourcePositiony</key><real>360</real><key>speed</key><real>60</real><key>speedVariance</key><real>0</real>
<key>startColorAlpha</key><real>1</real><key>startColorBlue</key><real>0.25</real>
<key>startColorGreen</key><real>0.5</real><key>startColorRed</key><real>1</real>
<key>startParticleSize</key><real>60</real><key>tangentialAcceleration</key><real>0</real>
<key>textureFileName</key><string>particle_texture.png</string><key>textureImageData</key><string></string>
</dict></plist>)";
        return s;
    };
    ParticleParams p;
    p.count = 10, p.texW = 64, p.texH = 64;
    p.f[0] = 3, p.f[1] = 0;
    p.planePos = {640, 360};
    std::string asked;
    p.readFile = [&](const std::string& name) { asked = name; return plist("-1"); };
    auto e = ParticleEffect::create("cmnptcl", p, 2);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(asked, std::string("ptcl3000.plist"));
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    for (const auto& r : rs) CHECK_EQ(r.draw == 0 && r.pivot[0] == 32.0f, true);
    for (int k = 0; k < 6; ++k) e->step(1);
    CHECK_EQ(rs[0].draw, 0);  // 6 frames: not yet past one particle's 6
    e->step(1);
    CHECK_EQ(rs[0].draw == 1 && rs[1].draw == 0, true);
    // Up the screen (the angle negated), 1 px a frame; colours b g r a = 63 127 255 255; 60 / 30.
    CHECK_EQ(std::fabs(rs[0].pos[0] - 640.0f) < 1e-3f && std::fabs(rs[0].pos[1] - 359.0f) < 1e-4f, true);
    CHECK_EQ(rs[0].v[0].b == 63 && rs[0].v[0].g == 127 && rs[0].v[0].r == 255 && rs[0].v[0].alpha == 255, true);
    CHECK_EQ(rs[0].scale[0] == 2.0f && rs[0].scale[1] == 2.0f, true);
    for (int k = 0; k < 6; ++k) e->step(1);
    CHECK_EQ(rs[1].draw == 1 && std::fabs(rs[0].pos[1] - 353.0f) < 1e-3f, true);
    // f2 set: every particle at the first emission; a 0.1 s duration (6 frames) then stops them:
    // each is hidden as its life runs out and the layer then stops.
    p.f[2] = 1;
    p.readFile = [&](const std::string&) { return plist("0.1"); };
    auto all = ParticleEffect::create("cmnptcl", p, 2);
    for (int k = 0; k < 7; ++k) all->step(1);
    for (const auto& r : all->records()) CHECK_EQ(r.draw, 1);
    for (int k = 0; k < 60; ++k) all->step(1);
    for (const auto& r : all->records()) CHECK_EQ(r.draw, 0);
    // No file: Init stops there, the records keep the engine's defaults.
    p.readFile = [](const std::string&) { return std::string(); };
    auto none = ParticleEffect::create("cmnptcl", p, 2);
    none->step(1);
    CHECK_EQ(none->records()[0].draw == 1 && none->records()[0].v[0].alpha == 255, true);
}

void testWcDark() {
    using namespace nyan::cs2;
    // `particle3 6 wc_dark <texture> 30 16500 0 570 220 20 40 50`: dark_tri's
    // older build with one emitter (f0 f1), fall f2 / 1000, alpha f3, size f4 %.
    ParticleParams p;
    p.count = 30, p.texW = 256, p.texH = 256;
    const float f[] = {570, 220, 20, 40, 50};
    for (size_t i = 0; i < 5; ++i) p.f[i] = f[i];
    p.planePos = {640, 360};  // at rest: no move
    auto e = ParticleEffect::create("wc_dark", p, 8);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 0);
    const auto& rs = e->records();
    CHECK_EQ(rs[0].scale[0] == 0.5f && rs[0].v[0].alpha == 0, true);
    e->step(1);
    // One step off the emitter (0.75-0.775 a frame, y also falling 0.02).
    const float dx = rs[0].pos[0] - 570.0f, dy = rs[0].pos[1] - 220.0f;
    CHECK_EQ(std::sqrt(dx * dx + dy * dy) < 0.8f && std::sqrt(dx * dx + dy * dy) > 0.7f, true);
    CHECK_EQ(rs[1].pos[0] == 0 && rs[1].pos[1] == 0, true);  // not started yet
    for (int k = 0; k < 4; ++k) e->step(1);  // a second one from the fifth update
    CHECK_EQ(rs[1].pos[0] != 0, true);
    for (int k = 0; k < 40; ++k) e->step(1);
    CHECK_EQ(rs[0].v[0].alpha > 0 && rs[0].v[0].alpha <= 40, true);
    // The plane's move is added (dark_tri adds the plane's position as it is).
    p.planePos = {700, 360};
    auto moved = ParticleEffect::create("wc_dark", p, 8);
    moved->setPlanePos(700, 360);
    moved->step(1);
    CHECK_EQ(std::fabs(moved->records()[0].pos[0] - 630.0f) < 0.8f, true);  // 570 + 60
}

void testRadiate() {
    using namespace nyan::cs2;
    // `particle3 0 radiate <texture> 400 37500 1 10 10 700 50 10 100 1500`: 40 groups of 10 (a
    // head, 9 streaks).
    ParticleParams p;
    p.count = 400, p.texW = 32, p.texH = 32;
    const float f[] = {10, 10, 700, 50, 10, 100, 1500};
    for (size_t i = 0; i < 7; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("radiate", p, 12);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    CHECK_EQ(std::fabs(rs[0].pos[0] - 700.0f) <= 100.0f && std::fabs(rs[0].pos[1] - 50.0f) <= 100.0f, true);
    CHECK_EQ(rs[0].v[0].alpha == 0 && rs[0].scale[0] == 0.01f, true);  // the head is not drawn
    const std::array<float, 3> start = rs[0].pos;
    e->step(1);  // the first update: no move yet, the streak sits on the head
    CHECK_EQ(rs[40].pos == start && rs[40].v[0].alpha == 255, true);
    e->step(1);
    e->step(1);
    // The head moves straight out from the centre; the second streak lies halfway along its step,
    // turned along it.
    const float hx = rs[0].pos[0] - 700.0f, hy = rs[0].pos[1] - 50.0f;
    const float sx = start[0] - 700.0f, sy = start[1] - 50.0f;
    CHECK_EQ(std::fabs(hx * sy - hy * sx) < 1e-2f * std::sqrt(hx * hx + hy * hy) * std::sqrt(sx * sx + sy * sy), true);
    CHECK_EQ(std::sqrt(hx * hx + hy * hy) > std::sqrt(sx * sx + sy * sy), true);
    CHECK_EQ(rs[41].v[0].alpha > 200 && rs[41].scale[1] > rs[41].scale[0], true);
    for (int k = 0; k < 12; ++k) e->step(1);
    int fading = 0;  // streaks fade over 9 frames, then are free again
    for (size_t k = 40; k < 49; ++k) fading += rs[k].v[0].alpha > 0 && rs[k].v[0].alpha < 255;
    CHECK_EQ(fading > 0, true);
}

void testRain() {
    using namespace nyan::cs2;
    // `particle3 7 rain <texture> 100 22600 0 20 10 5 10 60 5 0`: 20-30 frames to fall
    // 1020, a slant of 0.05 +- 0.05, five more drops every update (61 - 60 = 1).
    ParticleParams p;
    p.count = 100, p.texW = 64, p.texH = 512;
    const float f[] = {20, 10, 5, 10, 60, 5, 0};
    for (size_t i = 0; i < 7; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("rain", p, 21);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 0);
    const auto& rs = e->records();
    for (const auto& r : rs) {
        CHECK_EQ(r.pos[1] == -100.0f && r.pos[0] >= -1152.0f && r.pos[0] <= 2432.0f, true);
        CHECK_EQ(r.rot[2] >= 0.0f && r.rot[2] <= 0.1f && r.v[0].alpha == 0, true);
    }
    const float x0 = rs[0].pos[0];
    e->step(1);  // five drops move: down 34-51 a frame, a little to the left (the slant)
    CHECK_EQ(rs[0].pos[1] > -100.0f + 33.0f && rs[0].pos[1] < -100.0f + 52.0f && rs[0].pos[0] < x0, true);
    CHECK_EQ(rs[5].pos[1], -100.0f);
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 0);  // fading in over 2 frames
    e->step(1);
    e->step(1);
    CHECK_EQ(rs[0].v[0].alpha >= 100 && rs[0].v[0].alpha < 170, true);
    for (int k = 0; k < 40; ++k) e->step(1);  // past 200 below the screen: started again
    CHECK_EQ(rs[0].pos[1] < 720.0f + 200.0f + 52.0f, true);
}

void testSpark2() {
    using namespace nyan::cs2;
    // `particle3 1 spark2 <texture> 800 22600 0 1920 -900 200 100 32 120 20 30 40
    // 300 10 1 -550 60 60 0 1 5 10`: petals from the line (1920, -900) -> (200, 100), each its own
    // record (the memset's ECX of 0 as the group size).
    ParticleParams p;
    p.count = 800, p.texW = 256, p.texH = 256;
    const float f[] = {1920, -900, 200, 100, 32, 120, 20, 30, 40, 300, 10, 1, -550, 60, 60, 0, 1, 5, 10};
    for (size_t i = 0; i < 19; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("spark2", p, 13);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    for (size_t i = 0; i < 20; ++i) {
        const auto& r = rs[i];
        // On the line (a straight two-point path): (x - 200) / -1720 == (y - 100) / 1000.
        CHECK_EQ(std::fabs((r.pos[0] - 200.0f) * 1000.0f + (r.pos[1] - 100.0f) * 1720.0f) < 1.0f * 1720.0f, true);
        CHECK_EQ(r.scale[0] >= 0.32f && r.scale[0] <= 0.64f && r.v[0].alpha == 0, true);
    }
    const std::array<float, 3> p0 = rs[0].pos, p70 = rs[70].pos;
    e->step(1);  // 1 + 60 petals run
    e->step(1);
    // Petal 0 sets off down and to the left (x -3..-2.9, y -(-5.5 rand + 0.05) hundredths: down).
    CHECK_EQ(rs[0].pos[0] < p0[0] && rs[0].pos[1] > p0[1], true);
    CHECK_EQ(rs[70].pos == p70, true);  // not started yet
    CHECK_EQ(rs[0].v[0].alpha > 0 && rs[0].v[0].alpha < 255, true);
    for (int k = 0; k < 25; ++k) e->step(1);
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 255);  // faded in over 20, holding
}

void testDispMotion() {
    using namespace nyan::cs2;
    // `pl 3 mcdisp 48 48` (mot.int mcDisp): shown for 48 frames, hidden for 48, over and over;
    // `mcdisp 10 20 30`: shown 10, hidden 20, shown 30.
    Motion m;
    m.kind = Motion::Kind::Disp;
    m.loop = true;
    m.start = 5;
    m.period = 96;
    m.keys = {{48, 0, 0}, {48, 0, 0}};
    std::vector<Motion> ms{m};
    auto at = [&](uint64_t t) { return evaluate(ms, 5 + t).setVisible; };
    CHECK_EQ(at(0), 1);
    CHECK_EQ(at(47), 1);
    CHECK_EQ(at(48), 0);
    CHECK_EQ(at(95), 0);
    CHECK_EQ(at(96), 1);
    ms[0].period = 60;
    ms[0].keys = {{10, 0, 0}, {20, 0, 0}, {30, 0, 0}};
    CHECK_EQ(at(9), 1);
    CHECK_EQ(at(10), 0);
    CHECK_EQ(at(29), 0);
    CHECK_EQ(at(30), 1);
    CHECK_EQ(at(59), 1);
    CHECK_EQ(evaluate({}, 0).setVisible, -1);
}

void testCFadeMotion() {
    using namespace nyan::cs2;
    // `pl 4 mccfade 120 $99ffffff $6484eeff` (mot.int mcCFade): every byte from the
    // first colour to the second and back over 120 frames; its alpha is the opacity.
    Motion m;
    m.kind = Motion::Kind::CFade;
    m.loop = true;
    m.start = 10;
    m.period = 120;
    const uint32_t from = 0x99ffffff, to = 0x6484eeff;
    for (int b = 0; b < 4; ++b)
        m.keys.push_back({static_cast<float>((from >> (8 * b)) & 0xFF), static_cast<float>((to >> (8 * b)) & 0xFF), 0});
    const std::vector<Motion> ms{m};
    auto at = [&](uint64_t t) { return evaluate(ms, 10 + t); };
    CHECK_EQ(at(0).hasColor && at(0).color == from, true);
    CHECK_EQ(at(0).setAlpha, 0x99);
    CHECK_EQ(at(60).color, to);  // the turn, half way through the cycle
    CHECK_EQ(at(60).setAlpha, 0x64);
    // A quarter through: half way, each byte rounded (127, 194, 247, 255).
    CHECK_EQ(at(30).color, 0x7fc2f7ffu);
    CHECK_EQ(at(90).color, at(30).color);
    CHECK_EQ(at(120).color, from);  // and again
    CHECK_EQ(at(150).color, at(30).color);
}

void testImageMode() {
    using namespace nyan::cs2;
    StageImage img;
    img.parts = {"bgtest_19"};
    loadImageMode(img);
    // Happiness 2: `bg 0 mode mono` greys the loaded backdrop on the next frame; the bare `bg 0 mode`
    // loads it again from its file, in colour.
    setImageMode(img, 1, true);
    CHECK_EQ(img.filterApplied, std::string());  // nothing until the frame's step
    stepImageMode(img);
    CHECK_EQ(img.filterApplied, std::string("1"));
    stepImageMode(img);  // once only
    CHECK_EQ(img.filterApplied, std::string("1"));
    setImageMode(img, 0, true);
    stepImageMode(img);
    CHECK_EQ(img.filterApplied, std::string());
    // Each `mode` converts the pixels as they are: sepia twice is sepia of sepia, np twice undoes it.
    setImageMode(img, 2, true);
    stepImageMode(img);
    setImageMode(img, 2, true);
    stepImageMode(img);
    CHECK_EQ(img.filterApplied, std::string("22"));
    setImageMode(img, 3, true);
    stepImageMode(img);
    CHECK_EQ(img.filterApplied, std::string("223"));
    // `mode` then a load in one frame (a pattern Fruit uses): converted once, by the load.
    setImageMode(img, 3, true);
    loadImageMode(img);
    stepImageMode(img);
    CHECK_EQ(img.filterApplied, std::string("3"));
    // An empty slot keeps the mode for its next load and marks nothing.
    StageImage empty;
    setImageMode(empty, 2, true);
    CHECK_EQ(empty.filterPending, false);
    empty.parts = {"BGTEST1n"};
    loadImageMode(empty);
    CHECK_EQ(empty.filterApplied, std::string("2"));
    // Fruit's sscript: `mode` changes nothing shown until the next load.
    StageImage fruit;
    fruit.parts = {"BGTEST2"};
    loadImageMode(fruit);
    setImageMode(fruit, 2, false);
    stepImageMode(fruit);
    CHECK_EQ(fruit.filterApplied, std::string());
    loadImageMode(fruit);
    CHECK_EQ(fruit.filterApplied, std::string("2"));
}

void testKcsNativeCalls() {
    using namespace nyan::cs2;
    // `callidx 737, 8` at the image load and in the per-frame step, a `push 737` that is not a call,
    // and a byte the interpreter does not know (stepped over alone).
    std::vector<uint8_t> code;
    auto ins = [&](uint8_t op, std::initializer_list<uint32_t> args) {
        code.push_back(op);
        for (uint32_t v : args) {
            code.push_back(3);
            for (int b = 0; b < 4; ++b) code.push_back(static_cast<uint8_t>(v >> (8 * b)));
        }
    };
    ins(0x25, {737});
    ins(0x2b, {737, 8});
    ins(0x3c, {});
    code.push_back(0x40);
    ins(0x2b, {736, 24});
    ins(0x2b, {737, 8});
    ins(0x2c, {0, 4});
    std::vector<uint8_t> kcs(0x34, 0);
    std::copy_n("KCS", 4, kcs.begin());
    kcs[4 + 2 * 4] = 0x34;
    kcs[4 + 3 * 4] = static_cast<uint8_t>(code.size());
    uLongf size = compressBound(static_cast<uLong>(code.size()));
    std::vector<uint8_t> z(size);
    CHECK_EQ(compress(z.data(), &size, code.data(), static_cast<uLong>(code.size())), Z_OK);
    kcs.insert(kcs.end(), z.begin(), z.begin() + static_cast<std::ptrdiff_t>(size));
    CHECK_EQ(kcsNativeCallSites(kcs, 737), size_t{2});
    CHECK_EQ(kcsNativeCallSites(kcs, 736), size_t{1});
    CHECK_EQ(kcsNativeCallSites(kcs, 13), size_t{0});
    CHECK_EQ(kcsNativeCallSites(std::vector<uint8_t>(8, 0), 737), size_t{0});  // not a .kcs

    // The string constants after the code, whole ones only (the header's tenth word is their end).
    std::vector<uint8_t> all = code;
    for (char c : std::string("\0a/one\0a/two/three\0", 19)) all.push_back(static_cast<uint8_t>(c));
    size = compressBound(static_cast<uLong>(all.size()));
    z.assign(size, 0);
    CHECK_EQ(compress(z.data(), &size, all.data(), static_cast<uLong>(all.size())), Z_OK);
    kcs.resize(0x34);
    const uint32_t end = 0x34 + static_cast<uint32_t>(all.size());
    for (int b = 0; b < 4; ++b) kcs[4 + 9 * 4 + static_cast<size_t>(b)] = static_cast<uint8_t>(end >> (8 * b));
    kcs.insert(kcs.end(), z.begin(), z.begin() + static_cast<std::ptrdiff_t>(size));
    CHECK_EQ(kcsHasString(kcs, "a/one"), true);
    CHECK_EQ(kcsHasString(kcs, "a/two/three"), true);
    CHECK_EQ(kcsHasString(kcs, "a/two"), false);
    CHECK_EQ(kcsHasString(std::vector<uint8_t>(8, 0), "a/one"), false);

    // String constants the code pushes: the data's table of (offset, VM address) pairs, then the
    // strings; `push 0x20000` twice, `push 0x20010` once, a `callidx` with the number not a push.
    {
        std::vector<uint8_t> c;
        auto in2 = [&](uint8_t op, std::initializer_list<uint32_t> args) {
            c.push_back(op);
            for (uint32_t v : args) {
                c.push_back(3);
                for (int b = 0; b < 4; ++b) c.push_back(static_cast<uint8_t>(v >> (8 * b)));
            }
        };
        in2(0x25, {0x20000});
        in2(0x25, {0x20010});
        in2(0x2b, {0x20000, 4});
        in2(0x25, {0x20000});
        std::vector<uint8_t> data;
        auto le = [&](uint32_t v) {
            for (int b = 0; b < 4; ++b) data.push_back(static_cast<uint8_t>(v >> (8 * b)));
        };
        le(24), le(0x20000), le(35), le(0x20010), le(0xffffffffu), le(0);
        for (char ch : std::string("SEL_ENABLE\0SEL_RESET\0", 21)) data.push_back(static_cast<uint8_t>(ch));
        std::vector<uint8_t> whole = c;
        whole.insert(whole.end(), data.begin(), data.end());
        uLongf zs = compressBound(static_cast<uLong>(whole.size()));
        std::vector<uint8_t> zz(zs);
        CHECK_EQ(compress(zz.data(), &zs, whole.data(), static_cast<uLong>(whole.size())), Z_OK);
        std::vector<uint8_t> k(0x34, 0);
        std::copy_n("KCS", 4, k.begin());
        k[4 + 2 * 4] = 0x34;
        k[4 + 3 * 4] = static_cast<uint8_t>(c.size());
        const uint32_t e = 0x34 + static_cast<uint32_t>(whole.size());
        for (int b = 0; b < 4; ++b) k[4 + 9 * 4 + static_cast<size_t>(b)] = static_cast<uint8_t>(e >> (8 * b));
        k.insert(k.end(), zz.begin(), zz.begin() + static_cast<std::ptrdiff_t>(zs));
        CHECK_EQ(kcsStringPushSites(k, "SEL_ENABLE"), size_t{2});
        CHECK_EQ(kcsStringPushSites(k, "SEL_RESET"), size_t{1});
        CHECK_EQ(kcsStringPushSites(k, "SEL_ENTER_HIST"), size_t{0});
        CHECK_EQ(kcsStringPushSites(std::vector<uint8_t>(8, 0), "SEL_RESET"), size_t{0});
    }

    // A motion script's parameters: `mul 4, k` then `index` into the block at m[0x8000009c]; a
    // product that goes elsewhere does not count.
    code.clear();
    ins(0x03, {4, 0});
    ins(0x3e, {0x8000009cu, 0});
    ins(0x03, {4, 5});
    ins(0x3e, {0x8000009cu, 0});
    ins(0x03, {4, 7});
    ins(0x25, {1});
    kcs.assign(0x34, 0);
    std::copy_n("KCS", 4, kcs.begin());
    kcs[4 + 2 * 4] = 0x34;
    kcs[4 + 3 * 4] = static_cast<uint8_t>(code.size());
    size = compressBound(static_cast<uLong>(code.size()));
    z.assign(size, 0);
    CHECK_EQ(compress(z.data(), &size, code.data(), static_cast<uLong>(code.size())), Z_OK);
    kcs.insert(kcs.end(), z.begin(), z.begin() + static_cast<std::ptrdiff_t>(size));
    CHECK_EQ(kcsMotionParameters(kcs), 6);
    CHECK_EQ(kcsMotionParameters(std::vector<uint8_t>(8, 0)), 0);
}

void testSArrow() {
    using namespace nyan::cs2;
    // `particle3 0 s_arrow <texture> #258 #259 5 #258 0 360 1600 360 60 48`
    // (#258 150): one group, a head and 149 sparkles.
    ParticleParams p;
    p.count = 150, p.texW = 256, p.texH = 256;
    const float f[] = {150, 0, 360, 1600, 360, 60, 48};
    for (size_t i = 0; i < 7; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("s_arrow", p, 6);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    const auto& h = rs[0];
    // The head: the texture's top half about its centre, 1.2 x 0.06, alpha 0x80, heading right
    // (acos 0 negated, plus pi/2: 0).
    CHECK_EQ(h.v[3].u == 1.0f && h.v[3].v == 0.5f && h.pivot[0] == 128.0f && h.pivot[1] == 128.0f, true);
    CHECK_EQ(h.scale[0] == 1.2f && std::fabs(h.scale[1] - 0.06f) < 1e-7f && h.rot[2] == 0.0f, true);
    CHECK_EQ(static_cast<int>(h.v[0].alpha), 128);
    for (size_t i = 1; i < rs.size(); ++i) {
        const auto& r = rs[i];
        CHECK_EQ(r.v[0].alpha == 0 && r.v[3].u - r.v[0].u == 0.25f && r.v[0].v >= 0.5f, true);  // a bottom-left cell
    }
    e->step(1);
    CHECK_EQ(h.pos[0] == 0.0f && h.pos[1] == 360.0f, true);
    int started = 0;
    for (size_t i = 1; i < rs.size(); ++i) {
        if (rs[i].v[0].alpha == 0) continue;
        ++started;
        CHECK_EQ(static_cast<int>(rs[i].v[0].alpha), 255);
        CHECK_EQ(rs[i].pos[0] == 0.0f && rs[i].pos[1] == 360.0f, true);  // at the head
        CHECK_EQ(std::fabs(rs[i].scale[0] - 0.06f * 0.99f) < 1e-6f, true);
    }
    CHECK_EQ(started >= 1, true);
    for (int k = 1; k <= 24; ++k) e->step(1);
    CHECK_EQ(h.pos[0], 800.0f);  // mapRange(0, 1600, 0, 48, 24)
    for (size_t i = 1; i < rs.size(); ++i) {
        if (rs[i].v[0].alpha == 0) continue;
        // On ahead of and below where the head was (the curve bows a few pixels past its points).
        CHECK_EQ(rs[i].pos[0] >= -5.0f && rs[i].pos[0] <= 800.0f + 60 + 160 + 5 && rs[i].pos[1] >= 355.0f, true);
    }
    for (int k = 25; k <= 49; ++k) e->step(1);
    CHECK_EQ(h.pos[0], 1600.0f);
    for (int k = 50; k <= 230; ++k) e->step(1);  // none start once the head has arrived
    for (size_t i = 1; i < rs.size(); ++i) CHECK_EQ(rs[i].v[0].alpha, 0);
    CHECK_EQ(static_cast<int>(h.v[0].alpha), 128);  // the head stays, off the screen's right edge
}

void testSwordSpark() {
    using namespace nyan::cs2;
    // `particle3 0 swordspark <texture> 150 #259 5 640 360 15 18 1 1 10 80 110`.
    ParticleParams p;
    p.count = 150, p.texW = 64, p.texH = 32;
    const float f[] = {640, 360, 15, 18, 1, 1, 10, 80, 110};
    for (size_t i = 0; i < 9; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("swordspark", p, 4);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 0);  // f4 1: alpha-blended
    const auto& rs = e->records();
    for (const auto& r : rs) CHECK_EQ(r.v[0].alpha == 0 && r.v[3].u == 0.5f && r.v[3].v == 0.5f, true);  // the top-left quarter
    e->step(1);
    auto centre = [&](size_t i) {
        const auto& r = rs[i];
        return std::array<float, 3>{(r.v[0].x + r.v[3].x) / 2 - 640, (r.v[0].y + r.v[3].y) / 2 - 360, (r.v[0].z + r.v[3].z) / 2};
    };
    for (size_t i = 0; i < rs.size(); ++i) {
        const auto& r = rs[i];
        CHECK_EQ(static_cast<int>(r.v[0].alpha), 255);
        CHECK_EQ(r.v[0].r >= 128 && r.v[0].r == r.v[2].b, true);
        // The size (1 to 2) x 15 / 1000 of the texture, x and y alike, turned any way.
        auto d = [](const auto& a, const auto& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); };
        const float sx = d(r.v[0], r.v[1]) / 64, sy = d(r.v[0], r.v[2]) / 32;
        CHECK_EQ(sx >= 0.0149f && sx <= 0.0301f && std::fabs(sx - sy) < 1e-4f, true);
        // Out from the centre at i x 2.4 degrees from straight down, z 1.5 times the move across.
        const auto c = centre(i);
        const float across = std::sqrt(c[0] * c[0] + c[1] * c[1]);
        CHECK_EQ(across >= 9 / 1.118034f - 0.01f && across <= 27 / 1.118034f + 0.01f, true);
        CHECK_EQ(std::fabs(c[2] / across - 1.5f) < 1e-3f, true);
        const float a = std::atan2(-c[0], c[1]), want = static_cast<float>(i) * 2.4f * 3.14159265f / 180.0f;
        CHECK_EQ(std::fabs(std::remainder(a - want, 6.2831853f)) < 0.012f, true);
    }
    const auto c1 = centre(0);
    for (int k = 1; k <= 11; ++k) e->step(1);  // updates 1-11 at full speed (the clock past f6 at 11)
    const auto c12 = centre(0);
    e->step(1);  // then 0.3 of it
    const auto c13 = centre(0);
    CHECK_EQ(std::fabs((c12[1] - c1[1]) / 11 - c1[1]) < 1e-3f, true);
    CHECK_EQ(std::fabs((c13[1] - c12[1]) - c1[1] * 0.3f) < 1e-3f, true);
    for (int k = 13; k <= 95; ++k) e->step(1);  // the fade from f7 (80): 255 x (1 - 15 / 30) at 95
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 127);
    for (int k = 96; k <= 200; ++k) e->step(1);
    for (const auto& r : rs) CHECK_EQ(r.v[0].alpha, 0);  // and nothing starts again
    p.f[4] = 0.5f;
    auto g = ParticleEffect::create("swordspark", p, 4);
    CHECK_EQ(g->blend(), 1);
    g->step(1);
    CHECK_EQ(static_cast<int>(g->records()[0].v[0].alpha), 223);  // 64 x 0.5 + 191
}

void testWcSteam() {
    using namespace nyan::cs2;
    // `particle3 ... wc_steam <texture> 50 15500 0 30 60 60 80 100 50 200 50 40
    // 260 180 0 570 1050 640 50 1 0`.
    ParticleParams p;
    p.count = 50, p.texW = 256, p.texH = 256;
    const float f[] = {30, 60, 60, 80, 100, 50, 200, 50, 40, 260, 180, 0, 570, 1050, 640, 50, 1, 0};
    for (size_t i = 0; i < 18; ++i) p.f[i] = f[i];
    auto w = ParticleEffect::create("wc_steam", p, 9);
    auto s = ParticleEffect::create("steam", p, 9);
    CHECK_EQ(w != nullptr && s != nullptr, true);
    if (!w || !s) return;
    CHECK_EQ(w->blend(), 0);  // alpha-blended unless f18
    CHECK_EQ(s->blend(), 1);
    // The same puffs (the same draws) on paths with other tangents: the same ends, other middles.
    const auto& rw = w->records();
    const auto& rs = s->records();
    bool differ = false;
    for (int k = 0; k <= 481; ++k) {  // record 0's clock at k - 1: the end at 480
        if (k == 0 || k == 481) CHECK_EQ(rw[0].pos == rs[0].pos, true);
        if (k == 240 && rw[0].pos != rs[0].pos) differ = true;
        if (k == 240) CHECK_EQ(rw[0].v[0].alpha, rs[0].v[0].alpha);
        w->step(1), s->step(1);
    }
    CHECK_EQ(differ, true);
    for (const auto& r : rw) CHECK_EQ(r.rot[2], 0.0f);  // not turned without f19
    // f18 and f19: additive, each puff turned to its way: acos of -y of (last - now), negated
    // when x is under 0 (heading right).
    p.f[18] = 1, p.f[19] = 1;
    auto t = ParticleEffect::create("wc_steam", p, 9);
    CHECK_EQ(t->blend(), 1);
    const auto& rt = t->records();
    for (int k = 0; k < 100; ++k) t->step(1);
    const auto before = rt[0].pos;
    t->step(1);
    const auto now = rt[0].pos;
    float x = before[0] - now[0], y = before[1] - now[1];
    const float len = std::sqrt(x * x + y * y);
    x /= len, y /= len;
    float a = std::acos(-y);
    if (x < 0) a = -a;
    CHECK_EQ(std::fabs(rt[0].rot[2] - a) < 1e-5f, true);
}

void testWcRound() {
    using namespace nyan::cs2;
    // `particle3 7 wc_roundz <texture> 120 20500 0 640 1600 1600`, and 2712:
    // `particle3 6 wc_roundy <texture> 150 10500 0 640 1010 1200`.
    for (int y = 0; y < 2; ++y) {
        ParticleParams p;
        p.count = y ? 150 : 120, p.texW = 512, p.texH = 512;
        const float f[] = {640, y ? 1010.0f : 1600.0f, y ? 1200.0f : 1600.0f};
        for (size_t i = 0; i < 3; ++i) p.f[i] = f[i];
        auto e = ParticleEffect::create(y ? "wc_roundy" : "wc_roundz", p, 5);
        CHECK_EQ(e != nullptr, true);
        if (!e) return;
        const auto& rs = e->records();
        const size_t groups = y ? 30 : 20, faces = y ? 4 : 5;
        CHECK_EQ(e->blend(), 1);
        int peak = 0;
        for (int k = 0; k < 300; ++k) {
            e->step(1);
            for (size_t g = 0; g < groups; ++g) {
                CHECK_EQ(static_cast<int>(rs[g].v[0].alpha), 0);  // the heads are not drawn
                const auto& r0 = rs[groups + g * faces];
                for (size_t q = 0; q < faces; ++q) {
                    const auto& r = rs[groups + g * faces + q];
                    for (const auto& v : r.v) {
                        CHECK_EQ(v.alpha == r0.v[0].alpha && v.r == r.v[0].r && v.g == v.r && v.b == v.r, true);
                        CHECK_EQ(v.r >= 60, true);
                    }
                    peak = std::max(peak, static_cast<int>(r.v[0].alpha));
                }
            }
            if (y == 0 && k == 0) {
                // The middle face of each strip, 30 x 50 by its head (x 0.6, turned onto its
                // side), centred at the head's (0, -u x 1.005, u). The layer turns it about y by
                // the head's spin and then scales x and y by 16 (0x100012a0 multiplies the turn
                // in before the scale), so the whirl is an ellipse 16 times as wide as it is deep.
                for (size_t g = 0; g < groups; ++g) {
                    const auto& r = rs[groups + g * faces + 2];
                    const float e1x = r.v[1].x - r.v[0].x, e1z = r.v[1].z - r.v[0].z;
                    const float e2x = r.v[2].x - r.v[0].x, e2z = r.v[2].z - r.v[0].z;
                    CHECK_EQ(std::fabs((e1x / 480) * (e1x / 480) + (e1z / 30) * (e1z / 30) - 1) < 1e-4f, true);
                    CHECK_EQ(std::fabs((e2x / 800) * (e2x / 800) + (e2z / 50) * (e2z / 50) - 1) < 1e-4f, true);
                    CHECK_EQ(std::fabs(r.v[1].y - r.v[0].y) < 1e-3f && std::fabs(r.v[2].y - r.v[0].y) < 0.7f, true);
                    const float cx = ((r.v[0].x + r.v[3].x) / 2 - 640) / 16, cz = (r.v[0].z + r.v[3].z) / 2;
                    const float cy = (r.v[0].y + r.v[3].y) / 2;
                    const float u = std::sqrt(cx * cx + cz * cz);
                    CHECK_EQ(u <= 100.01f && std::fabs(cy - (1600 - 16 * u * 1.005f)) < 0.05f, true);
                }
            }
        }
        CHECK_EQ(peak, y ? 100 : 200);
    }
}

void testS040101() {
    using namespace nyan::cs2;
    // `particle3 0 s_040101 <texture> 300 15100 1 1 834 388 795 521 731 709 834 385
    // 795 521 731 709 5 6 5 5 30 12 0`: every twinkle runs at once, peaking at alpha 128, once.
    ParticleParams p;
    p.count = 300, p.texW = 128, p.texH = 128;
    const float f[] = {1, 834, 388, 795, 521, 731, 709, 834, 385, 795, 521, 731, 709, 5, 6, 5, 5, 30, 12, 0};
    for (size_t i = 0; i < 20; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("s_040101", p, 14);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 1);
    const auto& rs = e->records();
    for (const auto& r : rs) CHECK_EQ(r.pos[0] >= 700 && r.pos[0] <= 840 && r.pos[1] >= 380 && r.pos[1] <= 720, true);
    const std::array<float, 3> p299 = rs[299].pos;
    for (int k = 0; k < 7; ++k) e->step(1);
    CHECK_EQ(rs[299].pos != p299, true);  // the last one moves from the start too
    CHECK_EQ(static_cast<int>(rs[0].v[0].alpha), 128);
    for (int k = 0; k < 40; ++k) e->step(1);
    for (const auto& r : rs) CHECK_EQ(r.v[0].alpha, 0);
    const std::array<float, 3> done = rs[0].pos;
    e->step(1);
    CHECK_EQ(rs[0].pos == done, true);  // done: it stays
}

void testParticleOrder() {
    using namespace nyan::cs2;
    // Five records at one depth: the engine's quicksort leaves them as 2, 0, 3, 1, 4; a deeper one
    // (z -10, farther away) goes first.
    struct Fixed : ParticleEffect {
        explicit Fixed(const ParticleParams& p) : ParticleEffect(p, 1) {
            for (size_t i = 0; i < records_.size(); ++i) records_[i].v[0].u = static_cast<float>(i);
        }
        void step(int32_t) override {}
        std::unique_ptr<ParticleEffect> copy() const override { return std::make_unique<Fixed>(*this); }
        void take(const ParticleEffect& e) override { *this = static_cast<const Fixed&>(e); }
        void sink(size_t i, float by = 10) { records_[i].pos[2] = -by; }
    };
    ParticleParams p;
    p.count = 5, p.texW = 16, p.texH = 16;
    Fixed e(p);
    auto order = [&] {
        std::string s;
        for (const auto& q : projectParticles(e, 1280, 720, 256)) s += static_cast<char>('0' + static_cast<int>(q.u0));
        return s;
    };
    CHECK_EQ(order(), std::string("20314"));
    e.sink(3);
    CHECK_EQ(order().substr(0, 1), std::string("3"));
    // The walks left out for equal depths change no order: against the engine's sort as it is, over few and many
    // depths, among them one that is no number.
    std::mt19937 dice(5);
    for (int round = 0; round < 400; ++round) {
        p.count = 1 + static_cast<int32_t>(dice() % 90);
        Fixed many(p);
        std::vector<float> key(static_cast<size_t>(p.count));
        const uint32_t depths = 1 + dice() % (round % 2 ? 4 : 60);
        for (size_t i = 0; i < key.size(); ++i) {
            key[i] = -static_cast<float>(dice() % depths);
            if (round % 10 == 9 && dice() % 8 == 0) key[i] = std::nanf("");
            many.sink(i, -key[i]);
        }
        std::vector<size_t> want(key.size());
        std::iota(want.begin(), want.end(), 0);
        const std::function<void(int, int)> sort = [&](int lo, int hi) {
            if (lo >= hi) return;
            std::swap(want[static_cast<size_t>(lo)], want[static_cast<size_t>((lo + hi) / 2)]);
            int last = lo;
            for (int i = lo + 1; i <= hi; ++i) {
                if (key[want[static_cast<size_t>(i)]] - key[want[static_cast<size_t>(lo)]] < 0) std::swap(want[static_cast<size_t>(++last)], want[static_cast<size_t>(i)]);
            }
            std::swap(want[static_cast<size_t>(lo)], want[static_cast<size_t>(last)]);
            sort(lo, last - 1);
            sort(last + 1, hi);
        };
        sort(0, static_cast<int>(want.size()) - 1);
        std::vector<size_t> got;
        for (const auto& q : projectParticles(many, 1280, 720, 256)) got.push_back(static_cast<size_t>(q.u0));
        CHECK_EQ(got == want, true);
    }
}

// Smooth motion of the particles (ParticleEffect::foresee), over every effect there is, with made-up floats and many
// seeds: the copy's next update is the one the effect then makes, the effect goes on as one that was never copied, a
// record that is not held stays between its two places and one that jumps is held.
void testParticlesAhead() {
    using namespace nyan::cs2;
    struct Case {
        const char* name;
        int32_t count;
        std::vector<float> f;
        bool script = false;
    };
    const std::vector<Case> cases = {
        {"matrix_rain", 60, {640, 360, 100, 100, 6, 4, 900, 500, 20, 30, 0, 1, 1}},
        {"sakura", 60, {6, 60, 90, 200, 1}},
        {"em_note", 6, {2, 600, 200, 0, 80, 20, 30, 20}},
        {"em_sweat", 3, {600, 200, 80, 10, 30}},
        {"em_question", 1, {600, 200, 0, 80}},
        {"em_question_a", 1, {600, 200, 1, 80}},
        {"em_double", 2, {600, 200, 0, 80, 10, 40, 50}},
        {"em_angry", 1, {600, 200, 80}},
        {"em_notice", 3, {600, 200, 0, 80}},
        {"em_oko", 1, {600, 200, 80, 10, 40, 20}},
        {"em_common", 1, {600, 200, 0, 80, 12, 8}},
        {"em_dis", 2, {600, 200, 0, 80, 12, 8, 0, 6}},
        {"em_suprise", 2, {600, 200, 1, 80, 10, 20}},
        {"em_sigh", 1, {600, 200, 0, 80, 10, 30}},
        {"em_down", 3, {600, 200, 80, 10, 20, 15, 10}},
        {"em_silent", 3, {600, 200, 0, 80, 12, 8}},
        {"em_exclamation", 1, {600, 200, 0, 80}},
        {"em_kyupin", 1, {600, 200, 0, 80}},
        {"em_shy", 30, {60, 20, 30, 40, 80, 30, 200, 40, 15, 20, 15, 500, 300, 700, 320, 50, 2}},
        {"asease", 3, {600, 200, 80, 90, 60, 12, 8}},
        {"ohanaburst", 40, {640, 360, 80, 300, 200, 30, 40}},
        {"kirakira", 40, {500, 300, 60, 90, 40, 5, 10, 15}},
        {"warukira", 40, {500, 300, 60, 90, 40, 5, 10, 15}},
        {"concent", 40, {10, 50, 15, 640, 360, 1500, 900}},
        {"digi", 60, {640, 730, 640, -50, 42, 50, 50, 100, 50, 250, 5, 20, 200, 1}},
        {"digiring", 60, {640, 700, 600, 60, 200, 0, 0, 90, 30, 0, 20, 160, 30, 90, 1}},
        {"dark_tri", 36, {640, 250, 550, 425, 730, 425, 20, 40, 50}},
        {"wc_dark", 30, {570, 220, 20, 40, 50}},
        {"filmnoise", 8, {}},
        {"wc_filmnoise", 8, {}},
        {"energy", 40, {-40, 390, 640, 780, 90, 30, 600, 120, 1, 20, 30}},
        {"steam", 50, {120, 80, 80, 90, 100, 70, 60, 50, 40, 10, 60, 0, 720, 1250, 720, 55, 1, 1}},
        {"wc_steam", 50, {30, 60, 60, 80, 100, 50, 200, 50, 40, 260, 180, 0, 570, 1050, 640, 50, 1, 0, 1, 1}},
        {"dash", 60, {1, 100, 40, -90, 1280, 360, 50}},
        {"rising4", 50, {580, 500, 0, 40, 0, 0, 580, -40, 0}},
        {"rising3", 50, {580, 500, 0, 40, 30, 40, 580, -40, 0}},
        {"ring", 20, {5, 640, 360, 1, 500, 5, 10, 25}},
        {"wc_aoi", 20, {5, 640, 360, 1, 500, 5, 10, 25}},
        {"hadou", 20, {5, 640, 360, 1, 500, 5, 200, 10, 25, 5}},
        {"wc_hadou", 20, {5, 640, 360, 1, 500, 5, 200, 10, 25, 5}},
        {"wc_mirror", 40, {640, 360, 90, 30, 2, 1, 400, 40, 100, 120, 30, 10, 30, 1}},
        {"wc_prism", 40, {640, 360, 90, 30, 2, 1, 400, 40, 100, 120, 30, 10, 30, 1}},
        {"paper", 60, {1, 90, 10, 50, 1, 1, 1}},
        {"wc_paper", 60, {1, 90, 10, 50, 1, 1, 1}},
        {"wc_slash", 60, {1200, 920, 1000, 640, 300, 0, -1000, 720, -1000, 110, 60, 0, 50, 130, 200, 1}},
        {"rubble", 60, {1080, 230, 0, 280, 510, 1000, 10, 120, 50}},
        {"wc_thunder", 8, {4, 400, 360, 150, 1, 10, 20}},
        {"protect", 52, {390, 360, 170, 430, 400}},
        {"star", 42, {100, 200, 900, 600, 80, 60, 90, 4}},
        {"o_150102", 237, {210, 560, 900, -800, 15, 40}},
        {"exprode", 50, {640, 300, 100, 50, 5, 20, 15}},
        {"cmnptcl", 40, {3, 0}},
        {"radiate", 60, {10, 10, 700, 50, 10, 100, 1500}},
        {"rain", 60, {20, 10, 5, 10, 60, 5, 0}},
        {"spark2", 60, {1920, -900, 200, 100, 32, 120, 20, 30, 40, 300, 10, 1, -550, 60, 60, 0, 1, 5, 10}},
        {"s_040101", 60, {1, 834, 388, 795, 521, 731, 709, 834, 385, 795, 521, 731, 709, 5, 6, 5, 5, 30, 12, 0}},
        {"wc_roundz", 60, {640, 1600, 1600}},
        {"wc_roundy", 60, {640, 1010, 1200}},
        {"swordspark", 60, {640, 360, 15, 18, 1, 1, 10, 80, 110}},
        {"s_arrow", 60, {30, 0, 360, 1600, 360, 60, 48}},
        {"p_fall2", 40, {67, 60, 5}, true},
        {"burst03", 40, {340, 60, 10, 50, 95, 1, 2, 200, 360, 360}, true},
        {"wind2", 40, {10, 30, 5}, true},
        {"snow", 40, {-1500, 300, 10, 40, 5, 20, 40, 80, 20, 300, 100, 60, 1}, true},
        {"rain", 40, {-850, -50, 0, 0, 0, 0, 600, 900, -30, 300, 100, 60, 1}, true},
        {"spark", 40, {0, 300, 60, 90}, true},
        {"flame2", 40, {40, 640, 760, 20, 60, 1000, 20, 60, 10, 30, 40, 500, 0, 1}, true},
    };
    const std::string plist = R"(<plist version="1.0"><dict>
<key>angle</key><real>80</real><key>angleVariance</key><real>120</real><key>blendFuncDestination</key><integer>1</integer>
<key>blendFuncSource</key><integer>770</integer><key>duration</key><real>-1</real><key>emitterType</key><real>0</real>
<key>finishColorAlpha</key><real>0</real><key>finishColorBlue</key><real>0.25</real><key>finishColorGreen</key><real>0.5</real>
<key>finishColorRed</key><real>1</real><key>finishParticleSize</key><real>20</real><key>gravityx</key><real>30</real>
<key>gravityy</key><real>-60</real><key>maxParticles</key><real>90</real><key>particleLifespan</key><real>0.5</real>
<key>particleLifespanVariance</key><real>0.3</real><key>rotationStart</key><real>0</real><key>sourcePositionx</key><real>640</real>
<key>sourcePositiony</key><real>360</real><key>speed</key><real>200</real><key>speedVariance</key><real>100</real>
<key>startColorAlpha</key><real>1</real><key>startColorBlue</key><real>0.9</real><key>startColorGreen</key><real>0.5</real>
<key>startColorRed</key><real>1</real><key>startParticleSize</key><real>60</real><key>startColorVarianceRed</key><real>0.3</real>
</dict></plist>)";
    const auto bits = [](float a, float b) { return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b); };
    const auto like = [&](const ParticleRecord& a, const ParticleRecord& b) {
        for (size_t k = 0; k < 4; ++k) {
            const auto &x = a.v[k], &y = b.v[k];
            if (!bits(x.x, y.x) || !bits(x.y, y.y) || !bits(x.z, y.z) || !bits(x.u, y.u) || !bits(x.v, y.v)) return false;
            if (x.alpha != y.alpha || x.r != y.r || x.g != y.g || x.b != y.b) return false;
        }
        for (size_t k = 0; k < 3; ++k) {
            if (!bits(a.pivot[k], b.pivot[k]) || !bits(a.pos[k], b.pos[k]) || !bits(a.rot[k], b.rot[k]) || !bits(a.scale[k], b.scale[k])) return false;
        }
        return a.draw == b.draw && a.cut == b.cut;
    };
    const auto alike = [&](const ParticleEffect& a, const ParticleEffect& b) {
        return a.blend() == b.blend() && std::equal(a.records().begin(), a.records().end(), b.records().begin(), b.records().end(), like);
    };
    const auto same = [&](const std::vector<ParticleQuad>& a, const std::vector<ParticleQuad>& b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](const ParticleQuad& x, const ParticleQuad& y) {
            for (size_t k = 0; k < 4; ++k) {
                if (!bits(x.c[k][0], y.c[k][0]) || !bits(x.c[k][1], y.c[k][1]) || x.alpha[k] != y.alpha[k] || x.rgb[k] != y.rgb[k]) return false;
            }
            return bits(x.u0, y.u0) && bits(x.v0, y.v0) && bits(x.u1, y.u1) && bits(x.v1, y.v1);
        });
    };
    const bool print = std::getenv("NYAN_PARTICLES_AHEAD") != nullptr;
    const int seeds = print ? 24 : 5;
    for (const Case& c : cases) {
        CHECK_EQ(c.script ? ParticleEffect::knownScript(c.name) : ParticleEffect::known(c.name), true);
        int unlike = 0, touched = 0, outside = 0, whole = 0, astray = 0, streaks = 0;
        uint64_t moves = 0, held = 0, between = 0;
        for (int seed = 1; seed <= seeds; ++seed) {
            std::mt19937 dice(static_cast<uint32_t>(seed) * 977);
            ParticleParams p;
            p.count = c.count, p.texW = 64, p.texH = 64, p.planePos = {640, 360};
            p.readFile = [&](const std::string&) { return plist; };
            for (size_t i = 0; i < c.f.size(); ++i) p.f[i] = c.f[i];
            const auto vary = [&](std::array<float, 32>& f) {
                for (size_t i = 0; i < c.f.size(); ++i) f[i] = std::round(c.f[i] * (0.5f + static_cast<float>(dice() % 100) / 100));
            };
            if (seed > 1 && std::string_view(c.name) != "cmnptcl") vary(p.f);
            // Two layers of it, the second on the first's globals, and two that are never looked ahead of.
            std::vector<std::unique_ptr<ParticleEffect>> e, plain;
            for (auto* v : {&e, &plain}) {
                for (uint32_t k = 0; k < 2; ++k) {
                    v->push_back(c.script ? ParticleEffect::createScript(c.name, p, static_cast<uint32_t>(seed) + k)
                                          : ParticleEffect::create(c.name, p, static_cast<uint32_t>(seed) + k, k ? (*v)[0]->globals() : nullptr));
                }
            }
            std::array<float, 2> plane{640, 360};
            std::vector<std::vector<std::array<float, 3>>> steps(2);
            for (uint64_t f = 0; f < 240; ++f) {
                plane = {640 + 2 * static_cast<float>(f % 50), 360 - static_cast<float>(f % 30)};
                ParticleEffect::GlobalsAhead globals;
                std::vector<bool> twin;
                const bool leaps = f % 41 == 40;
                for (size_t k = 0; k < 2; ++k) {
                    ParticleEffect& x = *e[k];
                    const auto frame = projectParticles(x, 1280, 720, 256);
                    const ParticleAhead& way = x.foresee(f, plane, leaps, globals);
                    touched += !alike(x, *plain[k]) || !same(frame, projectParticles(x, 1280, 720, 256));
                    whole += !same(frame, projectParticles(x, 1280, 720, 256, &way, 0));
                    CHECK_EQ(x.ahead(f) == &way && !x.ahead(f + 1), true);
                    moves += way.moves;
                    const auto &from = x.records(), &to = way.next->records();
                    // The quads come in the order of the frame's own, those not drawn left out: its record by a mark in one.
                    const auto end = projectParticles(x, 1280, 720, 256, &way, 1);
                    const auto far = projectParticles(*way.next, 1280, 720, 256);
                    if (!way.moves) whole += !same(frame, projectParticles(x, 1280, 720, 256, &way, 0.5f));
                    size_t loose = 0, comes = 0;
                    for (size_t i = 0; i < from.size(); ++i) {
                        comes += way.hold[i] == ParticleAhead::Comes;
                        held += way.hold[i], between += !way.hold[i], loose += !way.hold[i];
                        if (way.hold[i]) continue;
                        outside += from[i].draw == 0 || to[i].draw == 0 || from[i].cut != to[i].cut;
                        // One that is not marked goes on as it went: a lone long step among short ones is a jump.
                        if (steps[k].size() == from.size()) {
                            const auto& was = steps[k][i];
                            const std::array<float, 3> by{to[i].pos[0] - from[i].pos[0], to[i].pos[1] - from[i].pos[1], to[i].pos[2] - from[i].pos[2]};
                            const float now = std::hypot(by[0], by[1], by[2]), last = std::hypot(was[0], was[1], was[2]);
                            if (was[0] != 1e9f && now > 120 && now > 6 * (last + 5)) {
                                ++streaks;
                                if (print) std::printf("  %s seed %d frame %d record %zu: %g after %g\n", c.name, seed, static_cast<int>(f), i,
                                                       static_cast<double>(now), static_cast<double>(last));
                            }
                        }
                    }
                    steps[k].assign(from.size(), {1e9f, 0, 0});
                    for (size_t i = 0; i < from.size(); ++i) {
                        if (!way.hold[i]) steps[k][i] = {to[i].pos[0] - from[i].pos[0], to[i].pos[1] - from[i].pos[1], to[i].pos[2] - from[i].pos[2]};
                    }
                    CHECK_EQ(end.size(), frame.size() + comes);  // (what comes up is drawn beside what goes)
                    // All the way there is the next update's own quad (its corners; the turns that go the short way
                    // end at the same one).
                    size_t there = 0;
                    if (f % 8 == 0 && way.moves) {
                        std::vector<bool> used(far.size());
                        for (size_t q = 0; q < end.size(); ++q) {
                            for (size_t r = 0; r < far.size(); ++r) {
                                bool on = !used[r];
                                for (size_t n = 0; n < 4 && on; ++n) {
                                    for (size_t a = 0; a < 2; ++a) on = on && std::fabs(end[q].c[n][a] - far[r].c[n][a]) <= 0.02f + 1e-4f * std::fabs(far[r].c[n][a]);
                                }
                                if (!on) continue;
                                used[r] = true, ++there;
                                break;
                            }
                        }
                        astray += there + (x.mixing().stillTurn >= 0) < loose;  // (a turn that waits)
                    }
                    std::vector<std::vector<ParticleQuad>> parts;
                    for (const float t : {0.25f, 0.5f, 0.75f, 0.999f}) parts.push_back(projectParticles(x, 1280, 720, 256, &way, t));
                    for (size_t q = 0; q < frame.size(); ++q) {
                        const auto middle = [](const ParticleQuad& s) {
                            return std::array<float, 2>{(s.c[0][0] + s.c[1][0] + s.c[2][0] + s.c[3][0]) / 4, (s.c[0][1] + s.c[1][1] + s.c[2][1] + s.c[3][1]) / 4};
                        };
                        const auto wide = [&](const ParticleQuad& s) {
                            float most = 0;
                            for (const auto& corner : s.c) most = std::max(most, std::hypot(corner[0] - middle(s)[0], corner[1] - middle(s)[1]));
                            return most;
                        };
                        const auto a = middle(frame[q]), b = middle(end[q]);
                        // (The middle of a quad that turns toward the eye moves by a little of its size.)
                        const float room = 0.05f + 0.35f * std::max(wide(frame[q]), wide(end[q]));
                        for (const auto& part : parts) {
                            const auto m = middle(part[q]);
                            for (size_t n = 0; n < 2; ++n) {
                                if (!std::isfinite(a[n]) || !std::isfinite(b[n])) continue;
                                const bool in = m[n] >= std::min(a[n], b[n]) - room && m[n] <= std::max(a[n], b[n]) + room;
                                outside += !in;
                                if (!in && print) std::printf("  %s seed %d frame %d quad %zu: %g not in %g..%g\n", c.name, seed, static_cast<int>(f), q,
                                                              static_cast<double>(m[n]), static_cast<double>(a[n]), static_cast<double>(b[n]));
                            }
                        }
                    }
                }
                for (size_t k = 0; k < 2; ++k) {
                    for (auto* v : {&e, &plain}) {
                        (*v)[k]->setPlanePos(plane[0], plane[1]);
                        (*v)[k]->advance(1);
                    }
                    unlike += !alike(*e[k], *e[k]->ahead(f)->next);
                    touched += !alike(*e[k], *plain[k]);
                }
                if (f % 60 == 59 && std::string_view(c.name) != "cmnptcl") {
                    // New floats from a line: the frame it runs in is held, the next goes on.
                    auto g = p.f;
                    vary(g);
                    g[0] = p.f[0] + 1 + static_cast<float>(f);
                    for (auto* v : {&e, &plain}) (*v)[0]->setFloats(g);
                    ParticleEffect::GlobalsAhead none;
                    CHECK_EQ(e[0]->foresee(f + 1, plane, false, none).moves, false);
                }
            }
        }
        if (print || unlike || touched || outside || whole || astray || streaks)
            std::printf("%-15s%s unlike %d touched %d outside %d whole %d astray %d streaks %d; moves %llu held %llu between %llu\n", c.name, c.script ? "*" : " ",
                        unlike, touched, outside, whole, astray, streaks, static_cast<unsigned long long>(moves), static_cast<unsigned long long>(held),
                        static_cast<unsigned long long>(between));
        CHECK_EQ(unlike, 0);
        CHECK_EQ(touched, 0);
        CHECK_EQ(outside, 0);
        CHECK_EQ(whole, 0);
        CHECK_EQ(astray, 0);
        CHECK_EQ(streaks, 0);
        CHECK_EQ(moves > 0, std::string_view(c.name).find("filmnoise") == std::string_view::npos);  // (it only flickers)
    }
}

// Smooth motion of an effect that throws off a piece with each update: what is on the screen, by its size and alpha,
// is no less between two updates than at them, and the new piece is seen only where it is thrown.
void testParticlesThrown() {
    using namespace nyan::cs2;
    const auto light = [](const std::vector<ParticleQuad>& quads) {
        double sum = 0;
        for (const auto& q : quads) {
            const double wide = std::hypot(q.c[1][0] - q.c[0][0], q.c[1][1] - q.c[0][1]), high = std::hypot(q.c[2][0] - q.c[0][0], q.c[2][1] - q.c[0][1]);
            sum += wide * high * q.alpha[0];
        }
        return sum;
    };
    for (const char* name : {"rising4", "rising3"}) {
        for (uint32_t seed = 1; seed <= 5; ++seed) {
            ParticleParams p;
            p.count = 8 + static_cast<int32_t>(seed) * 9, p.texW = 64, p.texH = 64, p.planePos = {640, 360};
            p.f = {640, 360, 0, 80, 200, 40, 640, 200, 0};
            const auto e = ParticleEffect::create(name, p, seed);
            const std::array<float, 2> plane{640, 360};
            int dim = 0, strays = 0, comes = 0;
            for (uint64_t f = 0; f < 160; ++f) {
                ParticleEffect::GlobalsAhead globals;
                const ParticleAhead& way = e->foresee(f, plane, false, globals);
                if (f > 60) {
                    const double a = light(projectParticles(*e, 1280, 720, 256)), b = light(projectParticles(*way.next, 1280, 720, 256));
                    for (const float t : {0.1f, 0.5f, 0.9f}) {
                        const double m = light(projectParticles(*e, 1280, 720, 256, &way, t));
                        dim += std::fabs(m - (a + (b - a) * static_cast<double>(t))) > 0.03 * a;
                    }
                }
                // The old piece where it was, the new one where it comes up, each by its part of the alpha.
                const auto half = projectParticles(*e, 1280, 720, 256, &way, 0.5f), next = projectParticles(*way.next, 1280, 720, 256);
                for (size_t q = e->records().size(); q < half.size(); ++q, ++comes) {
                    strays += std::none_of(next.begin(), next.end(), [&](const ParticleQuad& n) {
                        return std::equal(n.c, n.c + 4, half[q].c) && std::abs(n.alpha[0] - 2 * half[q].alpha[0]) <= 1;
                    });
                }
                e->advance(1);
            }
            CHECK_EQ(dim, 0);
            CHECK_EQ(strays, 0);
            CHECK_EQ(comes > 120, true);
        }
    }
    // rising3's head sets out from where its floats are by then: set while it waited, it jumps there.
    ParticleParams p;
    p.count = 20, p.texW = 64, p.texH = 64, p.planePos = {640, 360};
    p.f = {640, 360, 0, 80, 30, 40, 640, 100, 0};
    for (const bool set : {false, true}) {
        const auto e = ParticleEffect::create("rising3", p, 1);
        int jumps = 0, streaks = 0;
        for (uint64_t f = 0; f < 90; ++f) {
            if (set && f == 10) {
                auto g = p.f;
                g[0] = g[6] = 300;
                e->setFloats(g);
            }
            ParticleEffect::GlobalsAhead globals;
            const ParticleAhead& way = e->foresee(f, {640, 360}, false, globals);
            const auto &a = e->records()[0], &b = way.next->records()[0];
            jumps += a.cut != b.cut;
            streaks += !way.hold[0] && std::fabs(a.pos[0] - b.pos[0]) > 20;
            e->advance(1);
        }
        CHECK_EQ(jumps, set ? 1 : 0);
        CHECK_EQ(streaks, 0);
    }
}

// Smooth motion of swordspark's sparks, whose corners it turns itself: they keep their size on the way.
void testParticlesTumble() {
    using namespace nyan::cs2;
    ParticleParams p;
    p.count = 60, p.texW = 64, p.texH = 32, p.planePos = {640, 360};
    p.f = {640, 360, 400, 6, 1, 1, 10, 80, 110};
    const auto side = [](const ParticleRecord& r, size_t a, size_t b) { return std::hypot(r.v[a].x - r.v[b].x, r.v[a].y - r.v[b].y, r.v[a].z - r.v[b].z); };
    int bent = 0, turned = 0, off = 0;
    for (uint32_t seed = 1; seed <= 4; ++seed) {
        const auto e = ParticleEffect::create("swordspark", p, seed);
        e->advance(1);
        for (uint64_t f = 0; f < 100; ++f) {
            ParticleEffect::GlobalsAhead globals;
            const ParticleAhead& way = e->foresee(f, {640, 360}, false, globals);
            for (size_t i = 0; i < e->records().size(); ++i) {
                if (way.hold[i]) continue;
                const ParticleRecord &a = e->records()[i], &b = way.next->records()[i];
                for (const float t : {0.25f, 0.5f, 0.75f}) {
                    const ParticleRecord m = e->between(way, i, t);
                    for (const auto& [x, y] : {std::pair<size_t, size_t>{0, 1}, {0, 2}, {0, 3}, {1, 2}})
                        bent += std::fabs(side(m, x, y) - side(a, x, y)) > 0.002f * side(a, x, y);
                }
                const ParticleRecord end = e->between(way, i, 1);
                for (size_t k = 0; k < 4; ++k) off += std::hypot(end.v[k].x - b.v[k].x, end.v[k].y - b.v[k].y, end.v[k].z - b.v[k].z) > 0.01f;
                ++turned;
            }
            e->advance(1);
        }
    }
    CHECK_EQ(bent, 0);
    CHECK_EQ(off, 0);
    CHECK_EQ(turned > 4000, true);
}

void testDarkTri() {
    using namespace nyan::cs2;
    // A dark_tri layer: emitters 640,250 / 550,425 / 730,425, fall 20, alpha 40, size 50.
    ParticleParams p;
    p.count = 36, p.texW = 512, p.texH = 512;
    const float f[] = {640, 250, 550, 425, 730, 425, 20, 40, 50};
    for (size_t i = 0; i < 9; ++i) p.f[i] = f[i];
    auto e = ParticleEffect::create("dark_tri", p, 5);
    CHECK_EQ(e != nullptr, true);
    if (!e) return;
    CHECK_EQ(e->blend(), 0);
    auto lit = [&] {
        int n = 0;
        for (const auto& r : e->records()) n += r.v[0].alpha != 0;
        return n;
    };
    CHECK_EQ(lit(), 0);  // all start white at alpha 0
    e->step(1);
    // Particle 0 is the only one moving: off its emitter by one step (speed under 0.8).
    const auto& r0 = e->records()[0];
    CHECK_EQ(std::fabs(r0.pos[0] - 640.0f) < 1.0f && std::fabs(r0.pos[1] - 250.0f) < 1.1f, true);
    CHECK_EQ(e->records()[1].pos[0], 0.0f);
    CHECK_EQ(r0.scale[0] >= 0.5f && r0.scale[0] < 0.51f, true);
    for (int k = 0; k < 4; ++k) e->step(1);
    // The fifth update starts particle 1, at emitter 1; by now particle 0 is fading in.
    const auto& r1 = e->records()[1];
    CHECK_EQ(std::fabs(r1.pos[0] - 550.0f) < 1.0f && std::fabs(r1.pos[1] - 425.0f) < 1.1f, true);
    CHECK_EQ(lit() >= 1, true);
    // At update 47 particle 0 has faded in fully (over 15-45) and holds (30) at alpha 40.
    for (int k = 0; k < 42; ++k) e->step(1);
    CHECK_EQ(static_cast<int>(e->records()[0].v[0].alpha), 40);
    // `particle3 <n> set` with a new size moves the emitters (Update reads f8 against its own).
    std::array<float, 32> g = p.f;
    g[0] = 100, g[1] = 100, g[8] = 80;
    e->setFloats(g);
    // Particle k (k >= 1) starts at update 4k + 1: update 49 starts particle 12, on emitter 0,
    // now at 100,100, and particle 13 waits for update 53.
    for (int k = 0; k < 2; ++k) e->step(1);
    const auto& r12 = e->records()[12];
    CHECK_EQ(std::fabs(r12.pos[0] - 100.0f) < 1.0f && std::fabs(r12.pos[1] - 100.0f) < 1.1f, true);
    CHECK_EQ(r12.scale[0] >= 0.8f && r12.scale[0] < 0.81f, true);
    CHECK_EQ(e->records()[13].pos[0], 0.0f);  // not started yet
    p.f[9] = 1;
    CHECK_EQ(ParticleEffect::create("dark_tri", p, 5)->blend(), 1);
    // dark_tri adds the plane's position as it is (not less the screen's centre).
    p.f[9] = 0;
    auto c = ParticleEffect::create("dark_tri", p, 5);
    c->setPlanePos(10, 20);
    c->step(1);
    CHECK_EQ(std::fabs(c->records()[0].pos[0] - 650.0f) < 1.0f && std::fabs(c->records()[0].pos[1] - 270.0f) < 1.1f, true);
}

void testVCodeSeed() {
    // A made-up V_CODE2 (CRC-32 bit order, each byte's result inverted).
    CHECK_EQ(nyan::cs2::vcodeSeed("NY-TESTCODE1"), 0x9534D489u);
}

void testBlowfish() {
    // Standard Eric Young test vector: all-zero key and block.
    uint8_t key[8] = {};
    nyan::cs2::Blowfish bf(nyan::ByteSpan(key, 8));
    uint32_t l = 0, r = 0;
    bf.encryptBlock(l, r);
    CHECK_EQ(l, 0x4EF99745u);
    CHECK_EQ(r, 0x6198DD78u);
    bf.decryptBlock(l, r);
    CHECK_EQ(l, 0u);
    CHECK_EQ(r, 0u);

    // Byte-level API round trip, including an unencrypted 3-byte tail.
    std::string text = "CatSystem2 rocks!!!";
    nyan::Bytes buf(text.begin(), text.end());
    bf.encrypt(buf.data(), buf.size());
    CHECK_EQ(std::string(buf.end() - 3, buf.end()), std::string("!!!"));
    bf.decrypt(buf.data(), buf.size());
    CHECK_EQ(std::string(buf.begin(), buf.end()), text);
    // Blocks deciphered several at a time are each block's own.
    for (size_t n : {8u, 24u, 32u, 40u, 77u, 200u}) {
        nyan::Bytes all(n), one;
        for (size_t i = 0; i < n; ++i) all[i] = static_cast<uint8_t>(i * 37 + n);
        one = all;
        bf.decrypt(all.data(), n);
        for (size_t i = 0; i + 8 <= n; i += 8) bf.decrypt(&one[i], 8);
        CHECK_EQ(all == one, true);
    }
}

// The HG encoding undone, against the plain way of each step: runs of zero and other bytes (Elias
// gamma lengths), four streams of 2-bit parts, signs folded, differences from the left and above.
void testHgDecode() {
    uint32_t seed = 7;
    auto random = [&](uint32_t n) { return (seed = seed * 1103515245u + 12345u) / 65536 % n; };
    for (uint32_t depth : {3u, 4u}) {
        for (uint32_t w : {1u, 5u, 16u, 33u, 64u}) {
            const uint32_t h = 1 + random(9), stride = (w * depth + 3) & ~3u;
            std::vector<uint8_t> plain, data, cmd;
            size_t bits = 0;
            auto bit = [&](uint32_t b) {
                if (bits % 8 == 0) cmd.push_back(0);
                cmd.back() = static_cast<uint8_t>(cmd.back() | b << (bits % 8));
                ++bits;
            };
            auto gamma = [&](uint32_t v) {
                int digits = 0;
                while (v >> (digits + 1)) ++digits;
                for (int i = 0; i < digits; ++i) bit(0);
                bit(1);
                for (int i = digits; i-- > 0;) bit(v >> i & 1);
            };
            const uint32_t total = stride * h;
            bool copy = random(2) != 0;
            bit(copy);
            gamma(total);
            while (plain.size() < total) {
                const uint32_t n = std::min<uint32_t>(1 + random(random(4) ? 6 : 90), total - static_cast<uint32_t>(plain.size()));
                gamma(n);
                for (uint32_t i = 0; i < n; ++i) {
                    plain.push_back(copy ? static_cast<uint8_t>(random(256)) : uint8_t{0});
                    if (copy) data.push_back(plain.back());
                }
                copy = !copy;
            }
            std::vector<uint8_t> want;
            const size_t quarter = total / 4;
            for (size_t i = 0; i < quarter; ++i) {
                for (int k = 0; k < 4; ++k) {
                    int v = 0;
                    for (size_t s = 0; s < 4; ++s) v = v << 2 | (plain[s * quarter + i] >> 2 * k & 3);
                    want.push_back(static_cast<uint8_t>(v & 1 ? (v >> 1) ^ 0xFF : v >> 1));
                }
            }
            for (size_t i = depth; i < want.size(); ++i) {
                if (i < stride) want[i] = static_cast<uint8_t>(want[i] + want[i - depth]);
                else want[i] = static_cast<uint8_t>(want[i] + want[i - stride]);
            }
            CHECK_EQ(nyan::cs2::hgProcessImage(data, cmd, w, h, depth) == want, true);
        }
    }
}

void testKifNameCipher() {
    // The cipher is its own inverse.
    std::string name = "Hello_World.hg3";
    nyan::cs2::unobfuscateKifName(name, 1234);
    CHECK_EQ(name == "Hello_World.hg3", false);
    nyan::cs2::unobfuscateKifName(name, 1234);
    CHECK_EQ(name, std::string("Hello_World.hg3"));
}

// A protected exe hides its V_CODE2: the names' seed is found from the names (a made-up table).
void testKifSeedSearch() {
    const uint32_t seed = 0x00012345;
    std::vector<std::string> raw = {"__key__.dat"};
    for (int i = 1; i <= 20; ++i) {
        char n[32];
        std::snprintf(n, sizeof n, i % 2 ? "bgm%03d.ogg" : "ev%03da.hg3", i);
        raw.emplace_back(n);
        nyan::cs2::unobfuscateKifName(raw.back(), seed + static_cast<uint32_t>(i));  // its own inverse
    }
    CHECK_EQ(nyan::cs2::kifSeedFits(raw, seed), true);
    CHECK_EQ(nyan::cs2::kifSeedFits(raw, seed + 1), false);
    CHECK_EQ(nyan::cs2::kifSeedCached(raw), false);
    CHECK_EQ(nyan::cs2::findKifSeed(raw), std::optional<uint32_t>(seed));
    CHECK_EQ(nyan::cs2::kifSeedCached(raw), true);
}

// Files in a type's folder (startup.xml INT/intNN/dir) override its archive but not the update
// patches (cs2.exe 0x566490: the patches first, then the folder, then the archive).
void testLooseFolders() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-loose-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir / "config");
    fs::create_directories(dir / "image");
    auto write = [](const fs::path& path, const std::string& data) {
        std::ofstream(path, std::ios::binary).write(data.data(), static_cast<std::streamsize>(data.size()));
    };
    // A plain KIF: "KIF\0", the count, 72-byte entries (name, offset, length), the data.
    auto kif = [](const std::vector<std::pair<std::string, std::string>>& files) {
        std::string out = std::string("KIF\0", 4);
        auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i))); };
        u32(static_cast<uint32_t>(files.size()));
        uint32_t offset = 8 + 72 * static_cast<uint32_t>(files.size());
        for (const auto& [name, data] : files) {
            std::string n = name;
            n.resize(64, '\0');
            out += n;
            u32(offset);
            u32(static_cast<uint32_t>(data.size()));
            offset += static_cast<uint32_t>(data.size());
        }
        for (const auto& f : files) out += f.second;
        return out;
    };
    write(dir / "image.int", kif({{"a.hg3", "BASE-A"}, {"b.hg3", "BASE-B"}, {"c.hg3", "BASE-C"}}));
    write(dir / "update00.int", kif({{"b.hg3", "PATCH-B"}}));
    write(dir / "config" / "startup.xml",
          "<?xml version=\"1.0\" encoding=\"Shift_JIS\"?><document><INT><int00><name>image</name>"
          "<int>image.int</int><ext>hg3</ext><dir>image</dir></int00></INT></document>");
    write(dir / "image" / "a.hg3", "LOOSE-A");
    write(dir / "image" / "b.hg3", "LOOSE-B");
    write(dir / "image" / "notes.txt", "not an hg3");
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const auto index = nyan::cs2::AssetIndex::load(folder);
        auto text = [&](const char* name) {
            nyan::Bytes b = index.read(name);
            return std::string(b.begin(), b.end());
        };
        CHECK_EQ(text("a.hg3"), std::string("LOOSE-A"));
        CHECK_EQ(text("b.hg3"), std::string("PATCH-B"));
        CHECK_EQ(text("c.hg3"), std::string("BASE-C"));
        CHECK_EQ(index.find("notes.txt").has_value(), false);
    }
    fs::remove_all(dir);
}

// A voice's startup.xml <VOICE> entry as native 844 finds it (amakanoPlus.exe 0x6d1aa0, Nekopara's
// cs2.exe 0x712d70): a folder part names the entry's <int>, else the first entry whose <head> starts
// the name in lower case, wherever the file is (an update archive's voice is its character's). The
// config's `play 3 <character>` then mutes it.
void testVoiceEntries() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-voices-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir / "config");
    std::ofstream(dir / "config" / "startup.xml", std::ios::binary)
        << "<?xml version=\"1.0\" encoding=\"Shift_JIS\"?><document><VOICE>"
           "<v00><head>bgm</head><group>0</group><int>bgm</int></v00>"
           "<v01><head>p</head><group>2</group><int>pcm_p</int></v01>"
           "<v02><head>q</head><group>2</group><int>pcm_q</int></v02>"
           "<v03><head>q</head><group>2</group><int>pcm_r</int></v03>"
           "<v04><head></head><group>2</group><int>pcm_s</int></v04>"
           "</VOICE></document>";
    std::ofstream(dir / "scene.int", std::ios::binary) << std::string("KIF\0\0\0\0\0", 8);
    {
        nyan::cs2::Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        auto& conf = game.config_store();
        auto audible = [&](const std::string& voice) { return game.player().voiceAllowed(voice); };
        CHECK_EQ(audible("P_x001"), true);
        conf["play 3 0"] = 0;  // the first character, v01
        CHECK_EQ(audible("P_x001"), false);
        CHECK_EQ(audible("p_extra_002"), false);
        CHECK_EQ(audible("Z_x001"), true);  // no entry
        conf["play 3 0"] = 1;
        conf["play 3 2"] = 0;  // v03: its head is v02's, so only its folder reaches it
        CHECK_EQ(audible("Q_x001"), true);
        CHECK_EQ(audible("pcm_r\\Q_x001"), false);
        CHECK_EQ(audible("PCM_R.int/Q_x001"), false);
        CHECK_EQ(audible("pcm_t\\R_x001"), true);  // an unknown folder: by head, none
    }
    fs::remove_all(dir);
}

// The stand viewers' table objects as Amakano 2's cs2.exe has them: a BGTABLE2's CSV (0x727d90:
// backgrounds are the rows marked "○", pictures their fields from the third), its tone table
// (0x728fb0: comments, spaces and empty lines dropped, `#name(r,g,b)` then its pictures, the first
// of a name counting) and a CHTABLE3's sections (0x729c50), whose choices build a name part by part
// (0x72a230). The lists here are made up.
// A plane's `draw` as grisaia.exe, amakanoPE.exe and cs2.exe have it: one DRAW object per script at a
// time (a `draw` while it lives does nothing), living the `draw`'s update + frames + 3, or + frames +
// 2 when it follows the last one at once (stepped twice); a bare `wait` holds until it is deleted;
// a skip lets the wait go on as for any motion. Fruit's load screen draws a plane with 0 frames
// every frame.
void testFesPlaneDraw() {
    struct TestHost final : nyan::cs2::FesInstance::Host {
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return -1; }
    } host;
    const nyan::cs2::AssetIndex assets;
    auto wipeStart = [](const std::vector<nyan::cs2::FesQuad>& quads) -> long long {
        for (const auto& q : quads) {
            if (q.texture.rfind("@wipe:", 0) == 0) return std::stoll(q.texture.substr(6));
        }
        return -1;
    };
    {
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl 64,64 100 1 0,0\n"
            "#START\n"
            "pl draw 30\n"
            "wait\n"
            "$1 = _FRAME_\n"
            "pl draw 5\n"
            "next WAIT\n"
            "#WAIT\n"
            "pl draw 0\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        std::map<uint64_t, long long> starts;
        for (uint64_t f = 1; f <= 60; ++f) {
            fes->tick(f);
            starts[f] = wipeStart(fes->draw(f));
        }
        CHECK_EQ(vars.get(1), 36);  // deleted at 34: the wait sees it gone at 35, goes on at 36
        for (uint64_t f = 1; f <= 30; ++f) CHECK_EQ(starts[f], 1LL);
        for (uint64_t f = 31; f <= 35; ++f) CHECK_EQ(starts[f], -1LL);
        for (uint64_t f = 36; f <= 40; ++f) CHECK_EQ(starts[f], 36LL);
        for (uint64_t f = 41; f <= 44; ++f) CHECK_EQ(starts[f], -1LL);  // ignored until 44
        // Then one every 4 frames: each follows the last at once.
        for (uint64_t f : {45, 49, 53, 57}) CHECK_EQ(starts[f], static_cast<long long>(f));
        for (uint64_t f : {46, 47, 48, 50, 51, 52, 54, 55, 56}) CHECK_EQ(starts[f], -1LL);
    }
    {
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl 64,64 100 1 0,0\n"
            "#START\n"
            "pl draw 120\n"
            "wait\n"
            "$2 = _FRAME_\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        uint64_t f = 1;
        for (; f <= 9; ++f) fes->tick(f);
        pressConfirm(*fes);
        for (; f <= 13; ++f) fes->tick(f);
        CHECK_EQ(vars.get(2), 12);  // skipped at 10: still at 11, on at 12
    }
}

// Whether a script may begin a wipe in the next update (FesInstance::mayWipeNext): never without a statement that
// does, and a flow script not while it only waits for the story it started to end.
void testFesMayWipe() {
    using namespace nyan::cs2;
    struct TestHost final : FesInstance::Host {
        int32_t code = -1;
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return code; }
    } host;
    const AssetIndex assets;
    VarStore vars;
    const auto may = [&](const std::string& code, int32_t exit = -1) {
        host.code = exit;
        auto fes = FesInstance::create(assets, vars, "t", FesScript::parse("#DEFINE\nPLANE pl\n#OBJECT SIZE PRI DISP VRAM\npl 64,64 100 1 0,0\n" + code + "#END\n"),
                                       0, nullptr, &host);
        for (uint64_t f = 1; f <= 5; ++f) fes->tick(f);
        return fes->mayWipeNext();
    };
    CHECK_EQ(may("#START\nnext A\n#A\npl move 10 5 5\nwait 3\n"), false);
    for (const char* line : {"rwipe 10", "rdraw 5", "pl draw 5", "pl wipe 5", "execfes other"}) {
        const std::string l = std::string(line) + "\n";
        CHECK_EQ(may("#START\nnext A\n#A\nwait 3\n#B\n" + l), true);
        // The story runs: what follows its end does not come next, unless the script asks for something else too.
        const std::string start = "#START\nexeckcs sscript\nnext A\n", ended = "if (_EXITCODE_!=-1)\nif ($1==2)\n" + l + "else\nnext B\nendif\n";
        CHECK_EQ(may(start + "#A\n" + ended + "endif\n#B\n" + l), false);
        CHECK_EQ(may(start + "#A\nif (_EXITCODE_==0)\n" + l + "endif\nif (_EXITCODE_==-5)\n" + l + "endif\n$3 = 1\n#B\n" + l), false);
        CHECK_EQ(may(start + "#A\n" + ended + "else\nif ($2==1)\n" + l + "endif\nendif\n#B\n" + l), true);
        CHECK_EQ(may(start + "#A\nif (_EXITCODE_==-1)\nif ($2==1)\n" + l + "endif\nendif\n"), true);
        CHECK_EQ(may(start + "#A\n" + ended + "endif\nif ($2==1)\nnext B\nendif\n#B\n" + l), true);
        CHECK_EQ(may(start + "#A\nif (_EXITCODE_!=-1)\nwait 60\n" + l + "endif\n", 0), true);
        CHECK_EQ(may("#START\nnext A\n#A\n" + ended + "endif\n#B\n" + l), true);  // it started none
    }
}

// The message window's name, faces and text among the window script's planes: by the face plane's,
// the name string's and the text string's PRI (one depth list, Nekopara cs2.exe 0x65cca0 /
// 0x67b800 / 0x678ee0), equal ones in the script's order.
void testWindowOrder() {
    using nyan::cs2::WindowStep;
    auto order = [](const nyan::cs2::WindowOrder& o) {
        std::string out;
        for (const WindowStep& st : nyan::cs2::windowSteps(o)) {
            out += st.kind == WindowStep::Name ? 'N' : st.kind == WindowStep::Faces ? 'F' : 'T';
            out += std::to_string(st.pri) + " ";
        }
        return out;
    };
    struct TestHost final : nyan::cs2::FesInstance::Host {
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return -1; }
    } host;
    const nyan::cs2::AssetIndex assets;
    nyan::cs2::VarStore vars;
    // A window laid out as Hatsumira's, Fruit's and the other Grisaia-engine windows: the face plane
    // 60100 under the text 60200 and the name 60300.
    auto script = nyan::cs2::FesScript::parse(
        "#DEFINE\n"
        "PLANE pl\n"
        "PLANE fpl\n"
        "STRING str\n"
        "STRING name\n"
        "#OBJECT SIZE PRI DISP VRAM\n"
        "pl 64,64 60000 1 0,0\n"
        "#OBJECT SIZE PRI DISP VRAM PARENT\n"
        "fpl 64,64 60100 1 0,64 pl\n"
        "str 64,64 60200 1 0,128 pl\n"
        "name 64,64 60300 1 0,192 pl\n"
        "#START\n"
        "#END\n");
    auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
    CHECK_EQ(fes->objectIndex("fpl"), 1);
    CHECK_EQ(fes->objectIndex("nothing"), -1);
    nyan::cs2::WindowLayout L;
    L.facePlane = "fpl", L.nameText = true;
    nyan::cs2::WindowOrder o = nyan::cs2::windowOrder(*fes, L, "str");
    CHECK_EQ(o.faceIndex, 1);
    CHECK_EQ(o.nameIndex, 3);
    CHECK_EQ(order(o), std::string("F60100 T60200 N60300 "));  // the name over the face
    // A text object the script lacks falls back to `str`.
    CHECK_EQ(order(nyan::cs2::windowOrder(*fes, L, "nvstr")), std::string("F60100 T60200 N60300 "));
    // A name the script draws itself (Happiness 2's `str_name`; no `STRING name`): the name step
    // takes no priority and goes in the old place, just under the text.
    L.nameText = false;
    CHECK_EQ(order(nyan::cs2::windowOrder(*fes, L, "str")), std::string("F60100 N60200 T60200 "));
    // No `face` DIFIMAGE (Ikinari's window): no face plane, the faces under the text.
    L.nameText = true, L.facePlane.clear();
    CHECK_EQ(order(nyan::cs2::windowOrder(*fes, L, "str")), std::string("F60200 T60200 N60300 "));
    // Amakano 1, Amakano+, LSG, Cyanotype: text 60300, name 60400, face plane 61000.
    CHECK_EQ(order({61000, 60400, 60300, 5, 3, 2}), std::string("T60300 N60400 F61000 "));
    // Amakano 2: text and name both 58000 (text declared first), the face plane 59000 over both.
    CHECK_EQ(order({59000, 58000, 58000, 7, 4, 2}), std::string("T58000 N58000 F59000 "));
    // No face plane or name string: the old place, under the text, name then faces.
    const int32_t none = std::numeric_limits<int32_t>::max();
    CHECK_EQ(order({none, none, 60300, -1, -1, 6}), std::string("N60300 F60300 T60300 "));
    CHECK_EQ(order({}), std::string("N2147483647 F2147483647 T2147483647 "));
}

// Amakano player reports (2026-11-29): rules read from the exes, on made-up scripts.
void testFesEngineRules() {
    struct TestHost final : nyan::cs2::FesInstance::Host {
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return -1; }
    } host;
    const nyan::cs2::AssetIndex assets;
    // The corner of the first solid quad with this colour.
    auto corner = [](const std::vector<nyan::cs2::FesQuad>& quads, uint32_t color, float& x, float& y) {
        for (const auto& q : quads) {
            if (q.texture.empty() && q.text.empty() && q.color == color) {
                x = q.x[0], y = q.y[0];
                return true;
            }
        }
        return false;
    };
    {
        // Two arcs started together add up (each its own motion); a `pos` while an arc runs
        // overwrites what it adds. `@` in `pos` is the event's index, 0 here, not where the object is.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl\n"
            "CIMAGE a\n"
            "CIMAGE b\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl 1024,768 100 1 0,0\n"
            "#OBJECT COLOR SIZE POS DISP PRI PL\n"
            "a 0xffff0000 4,4 100,100 1 10 pl\n"
            "b 0xff00ff00 4,4 200,200 1 11 pl\n"
            "#START\n"
            "a pos @+60 @+90\n"
            "a arc 10 90 0 40 0\n"
            "a arc 10 180 270 0 10\n"
            "b arc 20 90 0 50 0\n"
            "wait 5\n"
            "b pos 300 300\n"
            "next HOLD\n"
            "#HOLD\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        float x = -1, y = -1;
        for (uint64_t f = 1; f <= 4; ++f) fes->tick(f);
        CHECK_EQ(corner(fes->draw(4), 0xffff0000, x, y), true);
        CHECK_EQ(x > 60.5f && x < 99.5f, true);  // under way on both axes
        CHECK_EQ(y > 90.5f && y < 99.5f, true);
        for (uint64_t f = 5; f <= 30; ++f) fes->tick(f);
        CHECK_EQ(corner(fes->draw(30), 0xffff0000, x, y), true);
        CHECK_EQ(static_cast<int>(std::lround(x)), 100);
        CHECK_EQ(static_cast<int>(std::lround(y)), 100);
        CHECK_EQ(corner(fes->draw(30), 0xff00ff00, x, y), true);
        CHECK_EQ(static_cast<int>(std::lround(x)), 300);
        CHECK_EQ(static_cast<int>(std::lround(y)), 300);
    }
    {
        // `next` in a called block does not come back to the caller; `\NAME` never defined is \0.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#START\n"
            "\\UNDEFINED = 7\n"
            "$6 = \\0\n"
            "call A\n"
            "$3 = 1\n"
            "next B\n"
            "#A\n"
            "next C\n"
            "#C\n"
            "$4 += 1\n"
            "#B\n"
            "$5 = 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        for (uint64_t f = 1; f <= 5; ++f) fes->tick(f);
        CHECK_EQ(vars.get(6), 7);
        CHECK_EQ(vars.get(3), 0);
        CHECK_EQ(vars.get(5), 0);
        CHECK_EQ(vars.get(4) >= 3, true);  // C polls
        // Asleep, the script does nothing and takes no input; awake, it goes on.
        const int32_t before = vars.get(4);
        fes->setAsleep(true);
        for (uint64_t f = 6; f <= 9; ++f) fes->tick(f);
        CHECK_EQ(vars.get(4), before);
        CHECK_EQ(!fes->mouseDown(10, 10), true);
        fes->setAsleep(false);
        fes->tick(10);
        CHECK_EQ(vars.get(4), before + 1);
    }
    {
        // A bare name nothing defines is 0 (so `getsize` with undefined names fills variable 0, the
        // third word's 0 last); `\\N` is the local numbered by local N; `$$N` is local N; a call to a
        // label the script lacks comes straight back, and a `next` to one idles.
        nyan::cs2::VarStore vars;
        vars.set(0, 99);
        auto script = nyan::cs2::FesScript::parse(
            "#MACRO\n"
            "SLOT 8\n"
            "#DEFINE\n"
            "CIMAGE c\n"
            "#OBJECT COLOR SIZE\n"
            "c 0xffffffff 40,20\n"
            "#START\n"
            "$1 = NOTHING + 5\n"
            "c getsize W H Z\n"
            "$2 = $W\n"
            "c getsize 10 11 12\n"
            "\\SLOT = 3\n"
            "\\\\SLOT = 42\n"
            "$13 = \\3\n"
            "$$4 = 6\n"
            "$14 = \\4\n"
            "if (#1)\n"  // `#N` is the global `$N`
            "$17 = #14 + 1\n"
            "endif\n"
            "call MISSING\n"
            "$15 = 1\n"
            "next NOWHERE\n"
            "$16 = 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        for (uint64_t f = 1; f <= 3; ++f) fes->tick(f);
        CHECK_EQ(vars.get(1), 5);
        CHECK_EQ(vars.get(2), 0);
        CHECK_EQ(vars.get(10), 40);
        CHECK_EQ(vars.get(11), 20);
        CHECK_EQ(vars.get(12), 0);
        CHECK_EQ(vars.get(13), 42);
        CHECK_EQ(vars.get(14), 6);
        CHECK_EQ(vars.get(17), 7);
        CHECK_EQ(vars.get(15), 1);
        CHECK_EQ(vars.get(16), 0);  // a `next` to a missing label leaves the script idle there
    }
    {
        // A position of one number is the x; the y stays. `getweek` as the scenes' `week`.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\nBUTTON b\n#OBJECT SIZE POS\nb 10,10 20\n#START\ngetweek 3 2012 4 21\nnext WAIT\n#WAIT\n#b.FOCUS\n$1 += 1\n#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->pointerMove(5, 5);
        CHECK_EQ(vars.get(1), 0);
        fes->pointerMove(25, 5);
        CHECK_EQ(vars.get(1), 1);
        CHECK_EQ(vars.get(3), 6);
    }
    {
        // A focused button that is disabled loses the focus without UNFOCUS, and the pointer
        // leaving it does nothing; re-enabled under the resting pointer it gets FOCUS at the next
        // update; `enable 0` then `enable 1` in one run changes nothing.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "BUTTON b\n"
            "#OBJECT SIZE POS\n"
            "b 10,10 0,0\n"
            "#START\n"
            "next WAIT\n"
            "#WAIT\n"
            "#DIS\n"
            "b enable 0\n"
            "next WAIT\n"
            "#EN\n"
            "b enable 1\n"
            "next WAIT\n"
            "#FLIP\n"
            "b enable 0\n"
            "b enable 1\n"
            "next WAIT\n"
            "#b.FOCUS\n"
            "$1 += 1\n"
            "#b.UNFOCUS\n"
            "$2 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->pointerMove(5, 5);
        CHECK_EQ(vars.get(1), 1);
        fes->invoke("DIS");
        fes->tick(2);
        fes->pointerMove(50, 50);  // leaves the disabled button: nothing
        fes->pointerMove(5, 5);    // back over it: nothing either
        fes->tick(3);
        CHECK_EQ(vars.get(1), 1);
        CHECK_EQ(vars.get(2), 0);
        // A label the host runs syncs when it ends: the re-test comes at the next update.
        fes->invoke("EN");
        CHECK_EQ(vars.get(1), 1);
        fes->tick(4);  // the re-test, the pointer resting on it
        CHECK_EQ(vars.get(1), 2);
        fes->tick(5);
        fes->invoke("FLIP");
        fes->tick(6);
        fes->tick(7);
        CHECK_EQ(vars.get(1), 2);  // still focused: no new FOCUS
        fes->pointerMove(50, 50);
        CHECK_EQ(vars.get(2), 1);  // and its UNFOCUS when the pointer leaves
        // While another screen takes the input, the re-test waits.
        fes->invoke("DIS");
        fes->pointerMove(5, 5);  // over it while disabled: nothing
        CHECK_EQ(vars.get(1), 2);
        fes->setInputOff(true);
        fes->invoke("EN");
        fes->tick(8);
        CHECK_EQ(vars.get(1), 2);
        fes->setInputOff(false);
        fes->tick(9);
        CHECK_EQ(vars.get(1), 3);
    }
    {
        // The engine's one pointer comes from the host. A script that takes the input again (the
        // window shown after a hide, a screen closed over it) tests the hover where it is now: the
        // button it had focused before hears the pointer has gone.
        struct PointerHost final : nyan::cs2::FesInstance::Host {
            float px = 5, py = 5;
            void execKcs(const std::string&) override {}
            void endKcs(const std::string&) override {}
            int32_t kcsExitCode(const std::string&) override { return -1; }
            bool pointer(float& x, float& y) override { return x = px, y = py, true; }
        } phost;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "BUTTON b\n"
            "#OBJECT SIZE POS\n"
            "b 10,10 0,0\n"
            "#START\n"
            "next WAIT\n"
            "#WAIT\n"
            "#b.FOCUS\n"
            "$1 += 1\n"
            "#b.UNFOCUS\n"
            "$2 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &phost);
        fes->tick(1);
        fes->pointerMove(5, 5);
        CHECK_EQ(vars.get(1), 1);
        fes->setInputOff(true);
        phost.px = 50;  // moved while another screen had the input: not heard
        fes->tick(2);
        CHECK_EQ(vars.get(2), 0);
        fes->setInputOff(false);
        fes->tick(3);
        CHECK_EQ(vars.get(2), 1);
    }
    {
        // Two buttons at one entry priority: the older entry takes the pointer, whatever their
        // planes' priorities; a `pri` re-sends an entry, behind its equals. A whole-array row adds
        // the element's index, a later `pri` does not.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#SUBCOMMAND\n"
            "oneshot pri pDepth BZ[5000] : [0]\n"
            "#DEFINE\n"
            "PLANE lo\n"
            "PLANE hi\n"
            "BUTTON a\n"
            "BUTTON b\n"
            "BUTTON c[2]\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "lo 1024,768 100 1 0,0\n"
            "hi 1024,768 200 1 0,0\n"
            "#OBJECT SIZE POS PRI PL\n"
            "a 10,10 0,0 50 lo\n"
            "b 10,10 0,0 50 hi\n"
            "c 10,10 100,0 60 lo\n"
            "#START\n"
            "next WAIT\n"
            "#WAIT\n"
            "#REPRI\n"
            "a pri 50\n"
            "c[0] pri 61\n"
            "next WAIT\n"
            "#a.FOCUS\n"
            "$1 += 1\n"
            "#b.FOCUS\n"
            "$2 += 1\n"
            "#c.FOCUS\n"
            "$3 = @ + 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->pointerMove(5, 5);
        CHECK_EQ(vars.get(1), 1);  // a: added first, though b's plane is higher
        CHECK_EQ(vars.get(2), 0);
        fes->pointerMove(105, 5);
        CHECK_EQ(vars.get(3), 2);  // c[1] at 61 over c[0] at 60
        fes->pointerMove(500, 500);
        fes->invoke("REPRI");
        fes->tick(2);
        fes->pointerMove(5, 5);
        CHECK_EQ(vars.get(2), 1);  // a re-sent behind b
        fes->pointerMove(105, 5);
        CHECK_EQ(vars.get(3), 2);  // c[0] at 61 is c[1]'s equal now, and the newer: c[1] still
    }
    {
        // `automove` moves the pointer onto the object's key point (its size less 16, 8 from its
        // top left, or `keypos`) and fires nothing: the next update's hover test focuses it, once
        // it is enabled.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "BUTTON a\n"
            "BUTTON b\n"
            "#OBJECT SIZE POS ENABLE\n"
            "a 100,40 0,0 1\n"
            "b 100,40 0,100 0\n"
            "#START\n"
            "automove b\n"
            "$5 = _MOUSE_X_\n"
            "$6 = _MOUSE_Y_\n"
            "next WAIT\n"
            "#WAIT\n"
            "#EN\n"
            "b enable 1\n"
            "next WAIT\n"
            "#KEY\n"
            "a keypos 1 10 10\n"
            "automove a\n"
            "next WAIT\n"
            "#a.FOCUS\n"
            "$1 += 1\n"
            "#b.FOCUS\n"
            "$2 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        CHECK_EQ(vars.get(5), 84);   // 0 + 100 - 16
        CHECK_EQ(vars.get(6), 132);  // 100 + 40 - 8
        fes->tick(2);
        CHECK_EQ(vars.get(2), 0);  // b is disabled: no FOCUS
        fes->invoke("EN");
        fes->tick(3);
        CHECK_EQ(vars.get(2), 1);  // enabled under the moved pointer
        fes->invoke("KEY");
        CHECK_EQ(vars.get(1), 0);  // nothing at once
        fes->tick(4);
        CHECK_EQ(vars.get(1), 1);
    }
    {
        // `automoveex <x> <y>`: the pointer to a point on the screen.
        nyan::cs2::VarStore vars;
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", nyan::cs2::FesScript::parse(
            "#DEFINE\nBUTTON a\n#OBJECT SIZE POS ENABLE\na 100,40 0,0 1\n#START\nautomoveex 50 20 60\n"
            "$5 = _MOUSE_X_\n$6 = _MOUSE_Y_\nnext WAIT\n#WAIT\n#a.FOCUS\n$1 += 1\n#END\n"), 0, nullptr, &host);
        fes->tick(1);
        CHECK_EQ(vars.get(5), 50);
        CHECK_EQ(vars.get(6), 20);
        fes->tick(2);
        CHECK_EQ(vars.get(1), 1);
    }
    {
        // `strid`: the numbers a string's text gives, those of the message for the host's string, and
        // a backlog entry's. `sortsave` / `sortsave2`: slots by time, the newest first.
        struct IdHost final : nyan::cs2::FesInstance::Host {
            std::vector<nyan::cs2::ScenePlayer::LogEntry> log;
            nyan::cs2::SaveStore store;
            void execKcs(const std::string&) override {}
            void endKcs(const std::string&) override {}
            int32_t kcsExitCode(const std::string&) override { return -1; }
            const std::vector<nyan::cs2::ScenePlayer::LogEntry>* backlog() override { return &log; }
            nyan::cs2::SaveStore* saveStore() override { return &store; }
        } ids;
        for (int i = 0; i < 3; ++i) {
            nyan::cs2::ScenePlayer::LogEntry e;
            e.text = "x";
            if (i == 1) e.styled = std::make_shared<const nyan::cs2::MessageText>(nyan::cs2::parseMessage("\\id0:77;x"));
            ids.log.push_back(std::move(e));
        }
        for (const auto& [slot, time] : std::vector<std::pair<int32_t, int64_t>>{{10, 500}, {11, 900}, {13, 700}}) {
            nyan::cs2::SaveFile f;
            f.time = time;
            ids.store.put(slot, f, 0);
        }
        nyan::cs2::VarStore vars;
        for (int32_t v = 1; v <= 7; ++v) vars.set(v, -9);
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", nyan::cs2::FesScript::parse(
            "#DEFINE\nSTRING own\nSTRING msg\nLOGSTRING log\n#OBJECT SIZE POS COUNT\nown 10,10 0,0 0\nmsg 10,10 0,0 0\nlog 10,10 0,0 2\n"
            "#START\nnext A\n#A\nown str \\id0:12;\\id1:13;t\nown strid 1 1\nown strid 5 2\nmsg strid 0 3\nmsg strid 1 4\n"
            "log setlog\nlog strid 0 0 5\nlog strid 1 0 6\nlog strid 2 0 7\n"
            "sortsave 20 10 13\nsortsave 30 10 10\nsortsave2 40 13 11\n#END\n"), 0, nullptr, &ids);
        fes->setHostStrings({"msg"});
        fes->setHostIds({{0, 431}});
        for (uint64_t f = 1; f <= 3; ++f) fes->tick(f);
        CHECK_EQ(vars.get(1), 13);
        CHECK_EQ(vars.get(2), 0);
        CHECK_EQ(vars.get(3), 431);
        CHECK_EQ(vars.get(4), 0);
        CHECK_EQ(vars.get(5), 77);  // the page's first line is the second entry
        CHECK_EQ(vars.get(6), 0);
        CHECK_EQ(vars.get(7), 0);  // past the page
        const std::vector<int32_t> order{vars.get(20), vars.get(21), vars.get(22), vars.get(23)};
        CHECK_EQ(order == (std::vector<int32_t>{11, 13, 10, 12}), true);
        CHECK_EQ(vars.get(30), 0);  // the last must be above the first
        CHECK_EQ(vars.get(40), 11);
        CHECK_EQ(vars.get(41), 13);
    }
    {
        // A SOUND object's sound that ended by itself runs its STOP; `stop` does not.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SOUND se\n"
            "SOUND se2\n"
            "#OBJECT CHANNEL STYPE FILE\n"
            "se 20 1 SE_TEST\n"
            "se2 21 1 SE_TEST\n"
            "#START\n"
            "se play 1\n"
            "se2 play 1\n"
            "se2 stop\n"
            "next W\n"
            "#W\n"
            "#se.STOP\n"
            "$8 += 1\n"
            "#se2.STOP\n"
            "$9 = 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        for (uint64_t f = 1; f <= 5; ++f) fes->tick(f);
        CHECK_EQ(vars.get(8), 1);
        CHECK_EQ(vars.get(9), 0);
    }
    {
        // `cursormove <x> <y>` puts the pointer there.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#START\n"
            "cursormove 190+10 35\n"
            "$1 = _MOUSE_X_\n"
            "$2 = _MOUSE_Y_\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        CHECK_EQ(vars.get(1), 200);
        CHECK_EQ(vars.get(2), 35);
    }
    {
        // `fontind 1` (a FreeType font image) measures plain advances with fixed pitch too.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "CPLANE pl\n"
            "STRING a\n"
            "STRING b\n"
            "#OBJECT POS SIZE PRI DISP PL\n"
            "pl 0,0 400,100 10 1\n"
            "a 0,0 200,20 20 1 pl\n"
            "b 0,20 200,20 20 1 pl\n"
            "#START\n"
            "a layout fontind 1 some.ttf\n"
            "b layout fontind 1 some.ttf\n"
            "b layout font Other\n"
            "a str one\n"
            "b str two\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        int seen = 0;
        for (const auto& q : fes->draw(1)) {
            if (q.text != "one" && q.text != "two") continue;
            CHECK_EQ(q.proportional, q.text == "one");
            ++seen;
        }
        CHECK_EQ(seen, 2);
    }
    {
        // A screen's sound carries its GROUP, TYPE, STYPE and `play`'s third word for its level.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SOUND a\n"
            "SOUND b\n"
            "#OBJECT GROUP STYPE TYPE FILE\n"
            "a chime 2 0 SE_TEST\n"
            "b bgm 0 1 SE_TEST\n"
            "#START\n"
            "a play 1 0 1\n"
            "b play 0\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        const auto media = fes->takeMedia();
        CHECK_EQ(media.size(), size_t{2});
        if (media.size() == 2) {
            CHECK_EQ(media[0].fe.on && media[0].fe.sysPlay && media[0].fe.force && !media[0].fe.masterOnly, true);
            CHECK_EQ(media[0].fe.group, std::string("chime"));
            CHECK_EQ(media[1].fe.on && media[1].fe.masterOnly && !media[1].fe.sysPlay && !media[1].fe.force, true);
        }
    }
    {
        // `play <g> [c]` is <VOICE> entry g + c however it is written; a table keeps its `blend`, and
        // a `fade` takes its frames.
        nyan::cs2::VarStore vars;
        nyan::cs2::FesInstance::Config config;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SNDTABLE t\n"
            "#OBJECT GROUP STYPE TYPE SIZE\n"
            "t bgm 0 1 2\n"
            "#START\n"
            "setconf 0 play 3+2\n"
            "getconf 5 play 3 2\n"
            "getconf 6 play 3 1\n"
            "setconf 0 play 1\n"
            "t sndtbl 0 TUNE 1\n"
            "t setid 0\n"
            "t blend 40\n"
            "t play\n"
            "t fade 30 40 0\n"
            "config 7 vol_bgm\n"
            "config 8 vol_pcm\n"
            "config 9 other\n"
            "t blend $7\n"
            "t play\n"
            "#END\n");
        config["vol_bgm"] = 65;
        config["vol_voice"] = 85;
        vars.set(9, 3);
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, &config, &host);
        fes->tick(1);
        CHECK_EQ(vars.get(7), 65);
        CHECK_EQ(vars.get(8), 85);
        CHECK_EQ(vars.get(9), 3);
        CHECK_EQ(vars.get(5), 0);
        CHECK_EQ(vars.get(6), 1);
        CHECK_EQ(config.count("play 3 2") && config.count("play 1") && !config.count("play 5"), true);
        const auto media = fes->takeMedia();
        CHECK_EQ(media.size(), size_t{5});
        if (media.size() == 5) {
            CHECK_EQ(media[4].volume, 65);
            CHECK_EQ(media[1].volume, 40);
            CHECK_EQ(media[2].fadeFrames, 30u);
            CHECK_EQ(media[2].fromVolume, 40);
            CHECK_EQ(media[2].volume, 0);
        }
    }
}

void testFesTables() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-tables-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto kif = [](const std::vector<std::pair<std::string, std::string>>& files) {
        std::string out = std::string("KIF\0", 4);
        auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i))); };
        u32(static_cast<uint32_t>(files.size()));
        uint32_t offset = 8 + 72 * static_cast<uint32_t>(files.size());
        for (const auto& [name, data] : files) {
            std::string n = name;
            n.resize(64, '\0');
            out += n;
            u32(offset);
            u32(static_cast<uint32_t>(data.size()));
            offset += static_cast<uint32_t>(data.size());
        }
        for (const auto& f : files) out += f.second;
        return out;
    };
    const std::string mark = "\x81\x9b";  // "○" in Shift-JIS
    const std::string csv = mark + ",bgA,bgA1,bgA2\r\nx,skip,no\r\n" + mark + ",bgB,\"bgB,1\",,bgB3,\r\n\r\n" + mark +
                            ",bgC\r\n";
    const std::string tone = "/* a\r\n comment */#t1 ( 100, 90 ,80 ) // day\r\nbgA1\r\n\r\n#t2(50,60,70)\r\nBGB3\r\nbga1\r\n";
    const std::string cl = "#_TOP_\r\n@ p1\r\n@ p2\r\n#p1\r\nbase1 w1\r\nbase2  w1 \r\n#w1\r\n@,a f1\r\n@,b\r\n"
                           "#f1\r\n@,@,@\r\n@,@,c x\r\n#p2\r\nother\r\n";
    std::ofstream(dir / "config.int", std::ios::binary)
        << kif({{"bg.csv", csv}, {"tone.tbl", tone}, {"ch.cl", cl}, {"q.csv", "001\tQ1\tA\r\n002\t\"Q2\tx\"\tB,c\r\n001\tdup\r\n"}});
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const auto assets = nyan::cs2::AssetIndex::load(folder);
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "BGTABLE2 bg\n"
            "CHTABLE3 ch\n"
            "#OBJECT POS PRI BTYPE TABLE\n"
            "bg 0,0 1 0 config.int/bg.csv\n"
            "ch 0,0 2 1 config.int/ch.cl\n"
            "#START\n"
            "bg max 1\n"
            "bg exist 1 0 2\n"
            "bg exist 1 1 3\n"
            "bg exist 1 2 4\n"
            "bg exist 1 3 5\n"
            "bg exist 3 0 6\n"
            "bg gettonetbl 7 8 9\n"
            "bg tonetbl config.int/tone.tbl\n"
            "bg load 0 0\n"
            "bg gettonetbl 10 11 12\n"
            "bg load 1 2\n"
            "bg gettonetbl 13 14 15\n"
            "bg load 2 0\n"
            "ch max 20\n"
            "ch max 21 0\n"
            "ch max 22 0 1\n"
            "ch max 23 0 0 1\n"
            "ch max 24 5\n"
            "ch max 25 1\n"
            "ch load 0 0 0 0\n"
            "wait 1\n"
            "ch baseopt L\n"
            "ch load 0 1 0 1\n"
            "wait 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0);
        fes->tick(1);
        CHECK_EQ(vars.get(1), 3);
        CHECK_EQ(vars.get(2), 1);  // "bgB,1": quoted, its comma kept
        CHECK_EQ(vars.get(3), 0);  // an empty field
        CHECK_EQ(vars.get(4), 1);
        CHECK_EQ(vars.get(5), 0);  // past the row's last field (a trailing comma adds none)
        CHECK_EQ(vars.get(6), 0);  // only three backgrounds
        CHECK_EQ(vars.get(7), 100);  // no tone table yet
        CHECK_EQ(vars.get(10), 100);
        CHECK_EQ(vars.get(11), 90);
        CHECK_EQ(vars.get(12), 80);
        CHECK_EQ(vars.get(13), 50);
        CHECK_EQ(vars.get(14), 60);
        CHECK_EQ(vars.get(15), 70);
        CHECK_EQ(fes->objectFile("bg"), std::string("bgB3"));  // bgC has no pictures: kept
        CHECK_EQ(vars.get(20), 2);
        CHECK_EQ(vars.get(21), 2);
        CHECK_EQ(vars.get(22), 2);
        CHECK_EQ(vars.get(23), 0);  // "@,b" leads nowhere
        CHECK_EQ(vars.get(24), 0);  // out of range
        CHECK_EQ(vars.get(25), 1);
        CHECK_EQ(fes->objectFile("ch"), std::string("base1,a,0"));
        fes->tick(2);
        CHECK_EQ(fes->objectFile("ch"), std::string("base2L,a,c"));
    }
    {
        // STRTABLE: tab-separated rows by their first field (the first of a key kept; a quoted field
        // keeps its tab, a comma is a character), `get <key> <column> <string> [<flag>]`.
        nyan::DirectoryGameFolder folder(dir.string());
        const auto assets = nyan::cs2::AssetIndex::load(folder);
        nyan::cs2::VarStore vars;
        vars.setStr(33, "kept");
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "STRTABLE tbl\n"
            "#OBJECT FILE\n"
            "tbl q.csv\n"
            "#START\n"
            "tbl get 1 0 30 40\n"
            "tbl get 2 0 31\n"
            "tbl get 2 1 32 41\n"
            "tbl get 3 0 33 42\n"
            "tbl get 1 1 34 43\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0);
        fes->tick(1);
        CHECK_EQ(vars.str(30), std::string("Q1"));
        CHECK_EQ(vars.get(40), 1);
        CHECK_EQ(vars.str(31), std::string("Q2\tx"));
        CHECK_EQ(vars.str(32), std::string("B,c"));
        CHECK_EQ(vars.get(41), 1);
        CHECK_EQ(vars.str(33), std::string("kept"));  // no row 3
        CHECK_EQ(vars.get(42), 0);
        CHECK_EQ(vars.str(34), std::string("A"));  // the first row 001, not "dup"
        CHECK_EQ(vars.get(43), 1);
    }
    fs::remove_all(dir);
}

// Pictures in FE screens: names with commas (parts; commas in a row count once), `attr`, a plane's
// MASK object, BTYPE 1 with a `base` after the load, and a button whose index has no frame.
void testFesPictures() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-pictures-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto put = [](std::string& out, uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i))); };
    struct Frame {
        uint32_t id;
        int32_t x, y;
        uint32_t w, h;
        int32_t bx, by;
        std::vector<std::array<int32_t, 6>> ats;  // id x y w h colour
    };
    // An HG-3 file of frame headers only (stdinfo, ats): enough for the FE runtime's frame data.
    auto hg3 = [&](const std::vector<Frame>& frames) {
        std::string out = "HG-3";
        put(out, 12);
        put(out, 0x300);
        for (size_t i = 0; i < frames.size(); ++i) {
            const Frame& f = frames[i];
            std::string tags;
            auto tag = [&](std::string name, const std::string& body, bool last) {
                name.resize(8, '\0');
                tags += name;
                put(tags, last ? 0 : static_cast<uint32_t>(16 + body.size()));
                put(tags, static_cast<uint32_t>(body.size()));
                tags += body;
            };
            std::string info;
            for (uint32_t v : {f.w, f.h, 32u, static_cast<uint32_t>(f.x), static_cast<uint32_t>(f.y), 1280u, 720u, 1u,
                               static_cast<uint32_t>(f.bx), static_cast<uint32_t>(f.by)}) {
                put(info, v);
            }
            tag("stdinfo", info, f.ats.empty());
            for (size_t k = 0; k < f.ats.size(); ++k) {
                char name[16];
                std::snprintf(name, sizeof name, "ats%04d", f.ats[k][0]);
                std::string body;
                for (int j = 1; j < 6; ++j) put(body, static_cast<uint32_t>(f.ats[k][j]));
                tag(name, body, k + 1 == f.ats.size());
            }
            put(out, i + 1 == frames.size() ? 0 : static_cast<uint32_t>(8 + tags.size()));
            put(out, f.id);
            out += tags;
        }
        return out;
    };
    auto kif = [&](const std::vector<std::pair<std::string, std::string>>& files) {
        std::string out = std::string("KIF\0", 4);
        put(out, static_cast<uint32_t>(files.size()));
        uint32_t offset = 8 + 72 * static_cast<uint32_t>(files.size());
        for (const auto& [name, data] : files) {
            std::string n = name;
            n.resize(64, '\0');
            out += n;
            put(out, offset);
            put(out, static_cast<uint32_t>(data.size()));
            offset += static_cast<uint32_t>(data.size());
        }
        for (const auto& f : files) out += f.second;
        return out;
    };
    std::ofstream(dir / "image.int", std::ios::binary) << kif({
        {"pc_1.hg3", hg3({{0, 5, 5, 10, 10, 50, 60, {{100, 30, 40, 2, 2, 0x7f00ff00}}}})},
        {"pc_01.hg3", hg3({{0, 40, 2, 20, 8, 0, 0, {}}})},
        {"pc_000.hg3", hg3({{0, 0, 0, 1, 1, 0, 0, {}}})},
        {"pc_2.hg3", hg3({{0, 0, 0, 1, 1, 0, 0, {}}})},
        {"pc_23.hg3", hg3({{0, 0, 0, 1, 1, 0, 0, {}}})},
        {"pc_002.hg3", hg3({{0, 0, 0, 1, 1, 0, 0, {}}})},
        {"pm.hg3", hg3({{0, 100, 200, 40, 30, 0, 0, {}}})},
        {"pb.hg3", hg3({{0, 100, 100, 10, 10, 5, 5, {}}})},
        {"pg.hg3", hg3({{0, 400, 100, 10, 10, 0, 0, {}}, {1, 395, 95, 20, 20, 0, 0, {}}})},
    });
    struct TestHost final : nyan::cs2::FesInstance::Host {
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return -1; }
    } host;
    nyan::DirectoryGameFolder folder(dir.string());
    const auto assets = nyan::cs2::AssetIndex::load(folder);
    // The composite builder keeps each word's first character only (amakano2SPlus.exe 0x736670,
    // grisaia.exe 0x6028e0: MOVSX of the word's first byte): `pc,23` is pc_2, never pc_23; a word
    // starting with '0' is skipped but keeps its position, so `pc,1,05,2` is pc_1 and pc_002.
    auto joined = [&](const std::string& spec) {
        std::string out;
        for (const auto& n : nyan::cs2::ScenePlayer::spriteParts(assets, spec)) out += n + " ";
        return out;
    };
    CHECK_EQ(joined("pc,23"), std::string("pc_2 "));
    CHECK_EQ(joined("pc,1,05,2"), std::string("pc_1 pc_002 "));
    CHECK_EQ(joined("pc,,1,1"), std::string("pc_1 pc_01 "));
    CHECK_EQ(joined("pc,0,0"), std::string());
    nyan::cs2::VarStore vars;
    auto script = nyan::cs2::FesScript::parse(
        "#SUBCOMMAND\n"
        "oneshot base pBase BX[0] BY[0] BZ[0] : [0] [1] [2]\n"
        "#DEFINE\n"
        "PLANE pl\n"
        "PLANE pl2\n"
        "IMAGE img\n"
        "IMAGE ch\n"
        "IMAGE m\n"
        "BUTTON btn\n"
        "BUTTON grow\n"
        "BUTTON sized\n"
        "BUTTON s2\n"
        "#OBJECT SIZE PRI DISP VRAM POS\n"
        "pl 1280,720 100 1 0,0 0,0\n"
        "pl2 1280,720 200 1 0,0 0,0\n"
        "#OBJECT DISP PRI PL\n"
        "img 1 10 pl\n"
        "#OBJECT DISP PRI PL BTYPE POS\n"
        "ch 1 11 pl2 1 300,300\n"
        "#OBJECT FILE ID.0 DISP PL PRI MASK\n"
        "m pm 0 1 pl2 160 4\n"
        "#OBJECT FILE PRI DISP BTYPE\n"
        "btn pb 50 1 1\n"
        "#OBJECT FILE PRI DISP POS\n"
        "grow pg 60 1 0,0\n"
        "#OBJECT FILE PRI DISP POS SIZE\n"
        "sized pg 61 1 0,200 4,4\n"
        "#OBJECT FILE PRI DISP POS SIZE2\n"
        "s2 pg 62 1 0,400 pg:1\n"
        "#START\n"
        "$32 = -5\n"
        "img load pc,1,,1,0\n"
        "img getsize 20 21\n"
        "ch load pc_1\n"
        "ch attr 100 30 31\n"
        "ch attr 7 32 33\n"
        "s2 size 4 4\n"
        "next HOLD\n"
        "#HOLD\n"
        "#BASE\n"
        "ch base $30 $31\n"
        "next HOLD\n"
        "#RELOAD\n"
        "ch load pc_1\n"
        "next HOLD\n"
        "#btn.FOCUS\n"
        "$40 += 1\n"
        "@ setid 1\n"
        "#btn.UNFOCUS\n"
        "$41 += 1\n"
        "#btn.PUSH_L\n"
        "$42 = 1\n"
        "#grow.FOCUS\n"
        "$43 += 1\n"
        "@ setid 1\n"
        "#grow.UNFOCUS\n"
        "$44 += 1\n"
        "@ setid 0\n"
        "#sized.FOCUS\n"
        "$45 += 1\n"
        "#sized.UNFOCUS\n"
        "$46 += 1\n"
        "#s2.FOCUS\n"
        "$47 += 1\n"
        "#END\n");
    auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
    fes->tick(1);
    auto quad = [](const std::vector<nyan::cs2::FesQuad>& quads, const std::string& texture) -> const nyan::cs2::FesQuad* {
        for (const auto& q : quads) {
            if (q.texture == texture) return &q;
        }
        return nullptr;
    };
    // `pc,1,,1,0`: pc_1 and pc_01 (the doubled comma one, the "0" none: not pc_000), the size their
    // union's.
    auto quads = fes->draw(1);
    CHECK_EQ(quad(quads, "pc_1#0") != nullptr, true);
    CHECK_EQ(quad(quads, "pc_01#0") != nullptr, true);
    CHECK_EQ(quad(quads, "pc_000#0") == nullptr, true);
    // The MASK object masks only its own plane's images.
    int unmasked = 0;
    for (const auto& q : quads) unmasked += (q.texture == "pc_1#0" || q.texture == "pc_01#0") && q.mask.empty();
    CHECK_EQ(unmasked, 2);
    CHECK_EQ(vars.get(20), 55);  // x 5..60
    CHECK_EQ(vars.get(21), 13);  // y 2..15
    // `attr`: the point's x y; a point the picture lacks leaves the variables alone.
    CHECK_EQ(vars.get(30), 30);
    CHECK_EQ(vars.get(31), 40);
    CHECK_EQ(vars.get(32), -5);
    // BTYPE 1 places the picture by its HG base; the plane's MASK object is not drawn but cuts what
    // the plane shows to its picture's rectangle.
    const nyan::cs2::FesQuad* c = nullptr;
    for (const auto& q : quads) {
        if (q.texture == "pc_1#0" && !q.mask.empty()) c = &q;
    }
    CHECK_EQ(c != nullptr, true);
    if (c) {
        CHECK_EQ(static_cast<int>(std::lround(c->x[0])), 300 - 50 + 5);
        CHECK_EQ(static_cast<int>(std::lround(c->y[0])), 300 - 60 + 5);
        CHECK_EQ(c->mask, std::string("pm#0"));
        CHECK_EQ(static_cast<int>(std::lround(c->maskX)), 100);
        CHECK_EQ(static_cast<int>(std::lround(c->maskY)), 200);
        CHECK_EQ(static_cast<int>(std::lround(c->maskW)), 40);
        CHECK_EQ(static_cast<int>(std::lround(c->maskH)), 30);
    }
    CHECK_EQ(quad(quads, "pm#0") == nullptr, true);
    // A `base` after the load moves BTYPE 1's base: the attribute point now sits at the position.
    fes->invoke("BASE");
    fes->tick(2);
    quads = fes->draw(2);
    c = nullptr;
    for (const auto& q : quads) {
        if (q.texture == "pc_1#0" && !q.mask.empty()) c = &q;
    }
    CHECK_EQ(c != nullptr, true);
    if (c) {
        CHECK_EQ(static_cast<int>(std::lround(c->x[0])), 300 - 30 + 5);
        CHECK_EQ(static_cast<int>(std::lround(c->y[0])), 300 - 40 + 5);
    }
    // A later `load` takes the HG base again.
    fes->invoke("RELOAD");
    fes->tick(3);
    quads = fes->draw(3);
    c = nullptr;
    for (const auto& q : quads) {
        if (q.texture == "pc_1#0" && !q.mask.empty()) c = &q;
    }
    CHECK_EQ(c != nullptr, true);
    if (c) CHECK_EQ(static_cast<int>(std::lround(c->x[0])), 300 - 50 + 5);
    // A hover's `setid 1` on a one-frame BTYPE 1 button: the picture goes, the rectangle of frame 0
    // stays (95..105: its HG base 5,5 kept too), so the pointer stays on it and a click lands.
    fes->pointerMove(100, 100);
    fes->tick(4);
    fes->pointerMove(97, 97);
    fes->tick(5);
    fes->pointerMove(95.5f, 95.5f);
    fes->tick(6);
    CHECK_EQ(vars.get(40), 1);
    CHECK_EQ(vars.get(41), 0);
    fes->mouseDown(95.5f, 95.5f);
    fes->tick(7);
    fes->mouseUp(95.5f, 95.5f);
    fes->tick(8);
    CHECK_EQ(vars.get(42), 1);
    fes->pointerMove(105.5f, 100);  // past the right edge
    fes->tick(9);
    CHECK_EQ(vars.get(41), 1);
    // The hit size is the first frame's (amakano2SPlus.exe 0x6431b7, grisaia.exe 0x52072a): the
    // hover's larger frame 1 (395..415) is hit at its own corner in frame 0's size, 395..405.
    fes->pointerMove(405, 105);
    fes->tick(10);
    fes->tick(11);
    CHECK_EQ(vars.get(43), 1);
    fes->pointerMove(397, 97);  // in both the drawn frame and the kept size
    fes->tick(12);
    CHECK_EQ(vars.get(44), 0);
    fes->pointerMove(408, 108);  // in the drawn frame 1, outside the kept size
    fes->tick(13);
    CHECK_EQ(vars.get(44), 1);
    // SIZE sets the hit size before any picture loads: 4 by 4 from frame 0's corner (400, 300).
    fes->pointerMove(403, 303);
    fes->tick(14);
    CHECK_EQ(vars.get(45), 1);
    fes->pointerMove(406, 303);
    fes->tick(15);
    CHECK_EQ(vars.get(46), 1);
    // SIZE2 sets a button's size to that frame's on every update (amakano2SPlus.exe 0x641031,
    // grisaia.exe 0x51ea51): frame 1's 20 by 20 from frame 0's corner (400, 500), past `size 4 4`.
    fes->pointerMove(415, 515);
    fes->tick(16);
    CHECK_EQ(vars.get(47), 1);
    fs::remove_all(dir);
}

void testSjis() {
    CHECK_EQ(nyan::sjisToUtf8("abc\\x"), std::string("abc\\x"));
    // "あ" (0x82A0) and half-width katakana "ｱ" (0xB1).
    CHECK_EQ(nyan::sjisToUtf8("\x82\xA0\xB1"), std::string("\xE3\x81\x82\xEF\xBD\xB1"));
    // Windows code page 932, not JIS X 0208: "～" is U+FF5E (0x8160), NEC "①" (0x8740) and IBM
    // extension "纊" (0xFA5C) decode.
    CHECK_EQ(nyan::sjisToUtf8("\x81\x60"), std::string("\xEF\xBD\x9E"));
    CHECK_EQ(nyan::sjisToUtf8("\x87\x40"), std::string("\xE2\x91\xA0"));
    CHECK_EQ(nyan::sjisToUtf8("\xFA\x5C"), std::string("\xE7\xBA\x8A"));
}

void testExpr() {
    // The tree the engine's calculator runs: a well-formed line is the whole line; a line
    // `!= 0) \(10+\0) = 1` (as one of Yukikoi's scripts has) leaves `)` (over `!=` and its missing operand), then
    // the assignment, which runs.
    using nyan::cs2::lastExpressionTree;
    CHECK_EQ(std::string(lastExpressionTree("!= 0) \\(10+\\0) = 1")), std::string("\\(10+\\0) = 1"));
    CHECK_EQ(std::string(lastExpressionTree("$(50+\\0) = 1")), std::string("$(50+\\0) = 1"));
    CHECK_EQ(std::string(lastExpressionTree("(1+2)*3")), std::string("(1+2)*3"));
    CHECK_EQ(std::string(lastExpressionTree("-1 + $2 * (3 - -4)")), std::string("-1 + $2 * (3 - -4)"));
    CHECK_EQ(std::string(lastExpressionTree("$5++")), std::string("$5++"));
    CHECK_EQ(std::string(lastExpressionTree("$1 = $2 = 0")), std::string("$1 = $2 = 0"));
    CHECK_EQ(std::string(lastExpressionTree("")), std::string());

    nyan::cs2::VarStore vars;
    nyan::cs2::ExprEvaluator e(vars);
    CHECK_EQ(e.eval("512-256"), 256);
    CHECK_EQ(e.eval("1+2*3"), 7);
    CHECK_EQ(e.eval("(1+2)*3"), 9);
    CHECK_EQ(e.eval("0x10 | 1"), 17);
    CHECK_EQ(e.eval("5 > 3 && 2 >= 2"), 1);
    CHECK_EQ(e.eval("1 << 4 >> 2"), 4);
    CHECK_EQ(e.eval("-3 + 1"), -2);
    CHECK_EQ(e.eval("7 / 0"), 0);
    CHECK_EQ(e.eval("@+5", 10), 15);

    CHECK_EQ(e.assign("#300=3"), true);
    CHECK_EQ(vars.get(300), 3);
    CHECK_EQ(e.assign("#(950+#300)=512+192"), true);
    CHECK_EQ(vars.get(953), 704);
    CHECK_EQ(e.eval("#(950+#300)+#300"), 707);
    CHECK_EQ(e.assign("#300+=2"), true);
    CHECK_EQ(vars.get(300), 5);
    CHECK_EQ(e.assign("#300++"), true);
    CHECK_EQ(vars.get(300), 6);
    CHECK_EQ(e.assign("#300==6"), false);  // comparison, not assignment
    CHECK_EQ(e.eval("#300==6"), 1);
    CHECK_EQ(*e.variableIndex("#(70+4)"), 74);
    // A scene's `#` line takes `@` from the calculator (0 after a frame break, as the original
    // showed), not from the variable: as in Happiness 2.
    CHECK_EQ(e.assign("#196 = @+520", 0), true);
    CHECK_EQ(vars.get(196), 520);
    CHECK_EQ(e.assign("#196 = @-700", 0), true);
    CHECK_EQ(vars.get(196), -700);
    CHECK_EQ(e.assign("#197 = @", 0), true);
    CHECK_EQ(vars.get(197), 0);

    // The FE scripts' evaluator returns 0 for a root unary plus (cs2.exe 0x5f40dc leaves the
    // returned register alone): Amakano 1's logo screen's `move 120 +900` moves to 0. Under an operator
    // the plus keeps its value; the scenes' evaluator is not so.
    CHECK_EQ(e.eval("+900"), 900);
    nyan::cs2::ExprEvaluator fe(vars, '$');
    fe.setPlusRootIsZero(true);
    CHECK_EQ(fe.eval("+900"), 0);
    CHECK_EQ(fe.eval(" ( +5 ) "), 0);
    CHECK_EQ(fe.eval("+(5)"), 0);
    CHECK_EQ(fe.eval("+-5"), 0);
    CHECK_EQ(fe.eval("+5*2"), 10);
    CHECK_EQ(fe.eval("(+5)*2"), 10);
    CHECK_EQ(fe.eval("3 + +5"), 8);
    CHECK_EQ(fe.eval("-900"), -900);
    CHECK_EQ(fe.eval("900"), 900);
    CHECK_EQ(fe.eval("@+5", 10), 15);

    // Slot words as native 539 reads them (Happiness 2's cs2.exe 0x54ce20).
    std::array<int32_t, 512> priv{};
    auto slots = [&](const char* w) {
        std::string out;
        for (int32_t v : nyan::cs2::slotList(w, vars, priv)) out += std::to_string(v) + " ";
        return out;
    };
    CHECK_EQ(slots("3"), std::string("3 "));
    CHECK_EQ(slots("[0-3]"), std::string("0 1 2 3 "));
    CHECK_EQ(slots("[2,5]"), std::string("2 5 "));
    CHECK_EQ(slots("[2,5"), std::string("2 5 "));  // no `]`: the word's end closes the list
    CHECK_EQ(slots("[1,]"), std::string("1 "));
    CHECK_EQ(slots("[0]"), std::string("0 "));  // a range to an empty second part: to 0
    CHECK_EQ(slots("[7]"), std::string());
    CHECK_EQ(slots("[0,2-3]"), std::string("0 -1 "));  // with a `,` each item is calculated
    CHECK_EQ(nyan::cs2::slotList("[0-99]", vars, priv, 64).size(), size_t{64});
}

void testMessage() {
    auto m = nyan::cs2::parseMessage("\\fnI [don`t] [know.]\\fn\\@");
    CHECK_EQ(m.plain(), std::string("I don`t know."));
    CHECK_EQ(m.continues, true);

    m = nyan::cs2::parseMessage("\\fn[A]\\n\\w0[B]\\fss[c]\\fn");
    CHECK_EQ(m.plain(), std::string("A\nBc"));
    CHECK_EQ(m.spans.size(), size_t{4});  // [A], \n, [B], [c]: one span per word group
    CHECK_EQ(m.spans[3].size == nyan::cs2::TextSize::Smaller, true);
    CHECK_EQ(m.spans[0].group, int16_t{0});
    CHECK_EQ(m.spans[1].group, int16_t{-1});
    CHECK_EQ(m.spans[3].group, int16_t{2});
    CHECK_EQ(m.groups, int16_t{3});

    // \c<n> has red in its low byte; \fn changes only the size (cs2.exe 0x6937a0).
    m = nyan::cs2::parseMessage("\\c0xff78b6ff;Note\\fn x");
    CHECK_EQ(m.spans.size(), size_t{1});
    CHECK_EQ(m.spans[0].color, 0xffffb678u);
    CHECK_EQ(m.plain(), std::string("Note x"));

    m = nyan::cs2::parseMessage("\\n\\fn\\c0x0000ff;\\pc[The] [End!]\\c\\fn x");
    CHECK_EQ(m.plain(), std::string("\nThe End! x"));
    CHECK_EQ(m.spans[0].align, uint8_t{0});
    CHECK_EQ(m.spans[1].text, std::string("The"));
    CHECK_EQ(m.spans[3].text, std::string("End!"));
    CHECK_EQ(m.spans[3].color, 0xffff0000u);
    CHECK_EQ(m.spans[3].align, uint8_t{1});
    CHECK_EQ(m.spans.back().color, 0u);
    CHECK_EQ(m.spans.back().align, uint8_t{1});  // \pc holds until \pl or \pr

    // Lines joined before a click are one string: the next goes on in the last one's style.
    auto first = nyan::cs2::parseMessage("\\pc\\c0xff;\\fl");
    m = nyan::cs2::parseMessage("A\\plB", false, &first);
    CHECK_EQ(m.spans[0].align, uint8_t{1});
    CHECK_EQ(m.spans[0].color, 0xffff0000u);
    CHECK_EQ(m.spans[0].size == nyan::cs2::TextSize::Large, true);
    CHECK_EQ(m.spans[1].align, uint8_t{0});

    // Numbers: decimal or 0x hex, one ';' after them is part of the escape.
    m = nyan::cs2::parseMessage("a\\f10...it\\fn b\\w0;c\\f+4;d\\f-2e");
    CHECK_EQ(m.plain(), std::string("a...it bcde"));
    CHECK_EQ(m.spans[1].px, int16_t{10});
    CHECK_EQ(m.spans[2].px, int16_t{-1});
    CHECK_EQ(m.spans[3].clockAt, 0);
    CHECK_EQ(m.spans[4].dpx, int16_t{4});
    CHECK_EQ(m.spans[5].dpx, int16_t{2});

    // `\id<key>:<value>;` gives the text numbers and draws nothing; a key's first value stays, also
    // over the lines joined to it. `\i` alone is a glyph code that draws nothing.
    m = nyan::cs2::parseMessage("\\f20A\\id0:431;b\\ID1:0x10c\\id0:7;\\id2;d\\i[e]");
    CHECK_EQ(m.plain(), std::string("Abde"));
    CHECK_EQ(m.id(0), 431);
    CHECK_EQ(m.id(1), 0x10c);
    CHECK_EQ(m.id(2), 0);
    CHECK_EQ(m.id(3), 0);
    CHECK_EQ(m.ids.size(), size_t{3});
    m.append(nyan::cs2::parseMessage("\\id0:5;\\id4:6;"));
    CHECK_EQ(m.id(0), 431);
    CHECK_EQ(m.id(4), 6);

    // The reveal clock (cs2.exe 0x694430 / 0x6937a0): strframe 5 tenths, frame 4: a character takes 2
    // frames, a line break none; `\w0` starts again with the text, `\w<n>` at n characters' 4
    // frames, `\wf<n>` n on (the clock's units, half a frame each here).
    using Times = std::vector<uint32_t>;
    m = nyan::cs2::parseMessage("abc\\n\\w0;de");
    CHECK_EQ(m.dueTimes(0, 4, 5) == (Times{0, 2, 4, 0, 0, 2}), true);
    m = nyan::cs2::parseMessage("a\\nb\\w3c\\wf4;d\\w9\\wre");
    CHECK_EQ(m.dueTimes(0, 4, 5) == (Times{0, 0, 2, 12, 16, 0}), true);
    CHECK_EQ(m.spans.back().codes, uint8_t{1});
    CHECK_EQ(m.dueTimes(2, 4, 5) == (Times{0, 12, 16, 0}), true);  // a continuation counts from its own start
    // How the backlog keeps readings: marked after their base, and taken apart again.
    {
        // The log's text (GAME/log/escape 1: `\@`, `\r` and a whole `\r\n` go; 0: every code).
        using nyan::cs2::logText;
        const std::string raw = "\\fsab\\r\\nc\\c0xff;d\\re[f/g]\\nh\\w12;\\pci\\[\\f+4j\\@";
        CHECK_EQ(logText(raw, true, true), std::string("\\fsabc\\c0xff;de[f/g]\\nh\\w12;\\pci\\[\\f+4j"));
        CHECK_EQ(logText(raw, true, false), std::string("ab\\rcd\\re[f/g]hi\\[j"));
    }
    {
        const auto r = nyan::cs2::parseMessage("ab[cd/xyz]e[f\\g] [/q]h").annotated();
        CHECK_EQ(r, std::string("ab\xEF\xBF\xB9" "cd\xEF\xBF\xBA" "xyz\xEF\xBF\xBB" "efg h"));
        std::vector<nyan::cs2::RubySpan> ruby;
        CHECK_EQ(nyan::cs2::splitRuby(r, ruby), std::string("abcdefg h"));
        CHECK_EQ(ruby.size(), size_t{1});
        CHECK_EQ(ruby.at(0).at, size_t{2});
        CHECK_EQ(ruby.at(0).count, size_t{2});
        CHECK_EQ(ruby.at(0).text, std::string("xyz"));
        CHECK_EQ(nyan::cs2::splitRuby("plain", ruby), std::string("plain"));
    }
    // An escape at a line's end holds for the line joined to it; a reading takes no time.
    auto timed = nyan::cs2::parseMessage("ab\\n\\w0");
    timed.append(nyan::cs2::parseMessage("[c/xyz]d", false, &timed));
    CHECK_EQ(timed.dueTimes(0, 4, 5) == (Times{0, 2, 0, 0, 2}), true);

    // `\_` is a space (the string's text processing); any other escaped character is itself.
    m = nyan::cs2::parseMessage("\\'x\\_\\\\");
    CHECK_EQ(m.plain(), std::string("'x \\"));
    CHECK_EQ(nyan::cs2::cleanLabel("Youichi\\_"), std::string("Youichi "));

    // Shift-JIS "―" (0x815C) has a backslash trail byte that must not start an escape.
    m = nyan::cs2::parseMessage("a\x81\x5Cn");
    CHECK_EQ(m.plain(), std::string("a\xE2\x80\x95n"));

    // `\$<n>;`: the UTF-16 character n (cs2.exe 0x6937a0, amakanoPE.exe 0x581b60's GetGlyphOutlineW).
    m = nyan::cs2::parseMessage("it\\$39;s\\$8212;\\$0x41;\\$1.5;\\$233");
    CHECK_EQ(m.plain(), std::string("it's\xE2\x80\x94" "A\xC3\xA9"));

    // Ruby: a `/` in a group starts its reading (amakanoPlus.exe 0x67a600), drawn as ruby in the
    // ruby size and colour; the plain text and the reveal's count leave it out.
    m = nyan::cs2::parseMessage("x[AB/cd]y/z");
    CHECK_EQ(m.plain(), std::string("xABy/z"));
    CHECK_EQ(m.length(), size_t{6});
    CHECK_EQ(m.spans.size(), size_t{4});
    CHECK_EQ(m.spans[2].text, std::string("cd"));
    CHECK_EQ(m.spans[2].ruby, true);
    CHECK_EQ(m.spans[2].group, m.spans[1].group);
    CHECK_EQ(m.spans[1].ruby, false);
    // `\fr<n>` / `\cr<n>` style the reading alone; a size level sets both sizes, `\f<n>` the text's.
    m = nyan::cs2::parseMessage("\\fr7;\\cr0xff;\\c0xff00;[A/b]\\fl[C/d]\\f30[E/f]\\fr\\cr[G/h]");
    CHECK_EQ(m.spans[1].px, int16_t{7});
    CHECK_EQ(m.spans[1].color, 0xffff0000u);
    CHECK_EQ(m.spans[0].color, 0xff00ff00u);
    CHECK_EQ(m.spans[3].px, int16_t{-1});
    CHECK_EQ(m.spans[3].size == nyan::cs2::TextSize::Large, true);
    CHECK_EQ(m.spans[4].px, int16_t{30});
    CHECK_EQ(m.spans[5].size == nyan::cs2::TextSize::Large, true);
    CHECK_EQ(m.spans[5].px, int16_t{-1});
    CHECK_EQ(m.spans[7].size == nyan::cs2::TextSize::Normal, true);
    CHECK_EQ(m.spans[7].color, 0u);
    // A reading goes on into a joined line.
    auto half = nyan::cs2::parseMessage("[A/b");
    m = nyan::cs2::parseMessage("c]d", false, &half);
    CHECK_EQ(m.spans[0].ruby, true);
    CHECK_EQ(m.spans[1].ruby, false);

    // A `]` outside a group and a `[` inside one are drawn; groups go on into a joined line.
    m = nyan::cs2::parseMessage("a] [b [c] d");
    CHECK_EQ(m.plain(), std::string("a] b [c d"));
    CHECK_EQ(m.spans.back().group, int16_t{-1});
    auto open = nyan::cs2::parseMessage("[one ");
    m = nyan::cs2::parseMessage("two] [x]", false, &open);
    CHECK_EQ(m.spans[0].group, int16_t{0});
    CHECK_EQ(m.spans[2].group, int16_t{1});
    open.append(m);
    CHECK_EQ(open.groups, int16_t{2});

    // Only a trailing `\@` continues the page (Amakano 1's narration opens with `\fs\@`).
    CHECK_EQ(nyan::cs2::parseMessage("\\fs\\@[Snow] [country.]").continues, false);
    CHECK_EQ(nyan::cs2::parseMessage("[it.]\\@").continues, true);

    // `\t` text styles (the 2.6.1.90 readers): `\ti;` italic on, `\t;` off (Yukikoi OP02).
    m = nyan::cs2::parseMessage("It might \\ti;look\\t; the same", true, nullptr, true);
    CHECK_EQ(m.spans.size(), size_t{3});
    if (m.spans.size() == 3) {
        CHECK_EQ(m.spans[0].text + "|" + m.spans[1].text + "|" + m.spans[2].text, std::string("It might |look| the same"));
        CHECK_EQ(m.spans[0].italic || m.spans[2].italic, false);
        CHECK_EQ(m.spans[1].italic && !m.spans[1].bold, true);
    }
    // Letters up to `;` (either case); another character ends the list and is text. A joined line
    // goes on in the style the last one ended in.
    m = nyan::cs2::parseMessage("\\tBi;a\\tbx", true, nullptr, true);
    CHECK_EQ(m.plain(), std::string("ax"));
    CHECK_EQ(m.spans.size() == 2 && m.spans[0].bold && m.spans[0].italic && m.spans[1].bold && !m.spans[1].italic, true);
    auto styled = nyan::cs2::parseMessage("\\ti;one", true, nullptr, true);
    CHECK_EQ(nyan::cs2::parseMessage("two", true, &styled, true).spans.front().italic, true);
    // Older readers (Nekopara 2.6.1.76, Amakano 1) draw the `t`.
    CHECK_EQ(nyan::cs2::parseMessage("\\ti;look\\t;", true).plain(), std::string("ti;lookt;"));
}

}  // namespace

void testSaveRoundTrip() {
    using namespace nyan::cs2;
    SaveFile s;
    s.time = 1760000000;
    s.strings[0x200] = "Hello";
    s.thumbWidth = 2;
    s.thumbHeight = 1;
    s.thumbnail = {1, 2, 3, 4, 5, 6, 7, 8};
    s.resume.scene = "op";
    s.resume.pc = 42;
    s.resume.state = ScenePlayer::State::Choice;
    s.resume.bgm[0] = "bgm01";
    s.resume.se[2] = "se_rain";
    s.resume.channelVolume[{1, 2}] = 40;
    s.resume.transitionDefaults = {15, 0, 40, 2};
    s.resume.vars.set(5, -7);
    s.resume.vars.setStr(200, "start");
    StageImage img;
    img.parts = {"a", "b"};
    img.x = {0, 100, 1000, 30};  // started 10 frames before the save frame
    Motion m;
    m.kind = Motion::Kind::Rotate;
    m.loop = true;
    m.start = 990;
    m.a[2] = 1.5f;
    img.motions.push_back(m);
    Motion oneShot;  // an m2* one-shot: engine group 1
    oneShot.kind = Motion::Kind::Shake;
    oneShot.start = 1000;
    oneShot.period = 300;
    oneShot.group = 1;
    oneShot.marked = true;
    img.motions.push_back(oneShot);
    img.alphaGroup = 1;  // an m2fade
    s.resume.shown.layer(Layer::Cg)[3] = img;
    Plane pl;
    pl.valueMotions[0] = {true, 1, 1030, true};   // an m2move, 20 frames to go
    pl.valueMotions[1] = {true, 0, 1010, false};  // a `blend` given on the save frame
    pl.z = {-3, 40, 1000, 30};
    s.resume.shown.planes[2] = pl;
    s.resume.shown.window.text.spans.push_back({"line", TextSize::Large, 0xFF00FF00, 12, 0, 1});
    s.resume.shown.choices.push_back({"next", "Go"});

    auto data = encodeSave(s, 1010);
    SaveFile d = decodeSave(data, 10);  // restored into a player at frame 10
    CHECK_EQ(d.time, s.time);
    CHECK_EQ(d.strings[0x200], std::string("Hello"));
    CHECK_EQ(d.thumbnail.size(), size_t{8});
    CHECK_EQ(d.resume.scene, std::string("op"));
    CHECK_EQ(d.resume.pc, size_t{42});
    CHECK_EQ(d.resume.state, ScenePlayer::State::Choice);
    CHECK_EQ(d.resume.bgm[0], std::string("bgm01"));
    CHECK_EQ(d.resume.se[2], std::string("se_rain"));
    CHECK_EQ((d.resume.channelVolume[{1, 2}]), 40);
    CHECK_EQ(d.resume.transitionDefaults[2], 40);
    CHECK_EQ(d.resume.transitionDefaults[3], 2);
    CHECK_EQ(d.resume.vars.get(5), -7);
    CHECK_EQ(d.resume.vars.str(200), std::string("start"));
    const auto& di = d.resume.shown.layer(Layer::Cg).at(3);
    CHECK_EQ(di.parts.size(), size_t{2});
    CHECK_EQ(di.x.to, 100);
    CHECK_EQ(di.x.start, uint64_t{0});  // 1000 - 1010 + 10
    CHECK_EQ(di.motions.at(0).start, uint64_t{0});  // 990 - 1010 + 10 clamps at 0
    CHECK_EQ(di.motions.at(0).a[2], 1.5f);
    // The engine motion groups come back (version 39), so the next advance leaves the m2* one-shot
    // running and the next image load stops it.
    CHECK_EQ(di.motions.at(0).group, uint8_t{0});
    CHECK_EQ(di.motions.at(1).group, uint8_t{1});
    CHECK_EQ(di.motions.at(1).marked, true);
    CHECK_EQ(di.motions.at(1).start, uint64_t{0});  // 1000 - 1010 + 10
    CHECK_EQ(di.alphaGroup, uint8_t{1});
    CHECK_EQ(di.posGroup, uint8_t{0});
    const auto& dp = d.resume.shown.planes.at(2);
    CHECK_EQ(dp.valueMotions[0].group, uint8_t{1});
    CHECK_EQ(dp.valueMotions[0].until, uint64_t{30});  // 1030 - 1010 + 10
    CHECK_EQ(dp.valueMotions[0].running(29), true);
    CHECK_EQ(dp.valueMotions[1].running(10), true);  // still to be applied, as on the save frame
    CHECK_EQ(dp.valueMotions[1].running(11), false);
    CHECK_EQ(dp.valueMotions[2].set, false);
    CHECK_EQ(dp.z.from, -3);
    CHECK_EQ(dp.z.to, 40);
    CHECK_EQ(dp.z.frames, uint32_t{30});
    CHECK_EQ(d.resume.shown.window.text.spans.at(0).text, std::string("line"));
    CHECK_EQ(d.resume.shown.window.text.spans.at(0).size, TextSize::Large);
    CHECK_EQ(d.resume.shown.window.text.spans.at(0).px, int16_t{12});
    CHECK_EQ(d.resume.shown.window.text.spans.at(0).align, uint8_t{1});
    CHECK_EQ(d.resume.shown.choices.at(0).prompt, std::string("Go"));

    // A version 38 save (no groups) still loads, every motion and value in group 0: the same save
    // with the new bytes taken out (after a motion's last key, the image's rotation and the plane's
    // video start, their fields before the groups).
    {
        SaveFile o;
        StageImage oi;
        oi.rotation = 12.375f;
        Motion om;
        om.kind = Motion::Kind::Shake;
        om.keys.push_back({1.25f, 2.5f, 7.625f});
        om.group = 1;
        om.marked = true;
        oi.motions.push_back(om);
        oi.posGroup = 1;
        o.resume.shown.layer(Layer::Cg)[0] = oi;
        Plane op;
        op.videoStart = 0x0123456789abcdefull;
        op.valueMotions[0] = {true, 1, 1020, true};
        o.resume.shown.planes[2] = op;
        o.resume.shown.choices.push_back({"next", "Go"});
        o.resume.voiceMuted = 0x1122334455667788ull;  // marks where version 39's slot records start
        nyan::Bytes b = encodeSave(o, 1000);
        auto le = [](uint64_t v, size_t n) {
            nyan::Bytes out;
            for (size_t k = 0; k < n; ++k) out.push_back(static_cast<uint8_t>(v >> (8 * k)));
            return out;
        };
        auto bits = [](float f) {
            uint32_t u;
            std::memcpy(&u, &f, 4);
            return uint64_t{u};
        };
        auto cut = [&](const nyan::Bytes& marker, size_t n) {
            auto at = std::search(b.begin(), b.end(), marker.begin(), marker.end());
            CHECK_EQ(at != b.end(), true);
            if (at == b.end()) return;
            at += static_cast<std::ptrdiff_t>(marker.size());
            b.erase(at, at + static_cast<std::ptrdiff_t>(n));
        };
        cut(le(bits(7.625f), 4), 2);                // group, marked
        cut(le(bits(12.375f), 4), 3 + 4 + 1 + 4);   // position, opacity and scale groups; the default plane (45); the
                                                    // bank's effects and the length of its course's name (46)
        cut(le(0x0123456789abcdefull, 8), 7 * 11 + 4 + 21);  // 7 x (set, group, until, timed); the afterimage's dz (41), the plane's z (44)
        cut(le(0x1122334455667788ull, 8), 16);      // the counts of `fesds` slot records, loop positions and delays (0; 40),
                                                    // once-played sounds (42)
        b[4] = 38;  // the version word's low byte (a later version's own fields must be cut too)
        SaveFile od = decodeSave(b, 1000);
        const auto& odi = od.resume.shown.layer(Layer::Cg).at(0);
        CHECK_EQ(odi.rotation, 12.375f);
        CHECK_EQ(odi.motions.at(0).keys.at(0)[2], 7.625f);
        CHECK_EQ(odi.motions.at(0).group, uint8_t{0});
        CHECK_EQ(odi.motions.at(0).marked, false);
        CHECK_EQ(odi.posGroup, uint8_t{0});
        CHECK_EQ(od.resume.shown.planes.at(2).videoStart, op.videoStart);
        CHECK_EQ(od.resume.shown.planes.at(2).valueMotions[0].set, false);
        CHECK_EQ(od.resume.shown.choices.at(0).prompt, std::string("Go"));
    }

    GlobalData g;
    g.flags[517] = 3;
    g.config["play 3 1"] = 0;
    auto gd = decodeGlobal(encodeGlobal(g));
    CHECK_EQ(gd.flags[517], 3);
    CHECK_EQ(gd.config["play 3 1"], 0);
    CHECK_EQ(gd.choicePicked, false);
    g.choicePicked = true;  // the pick map's one entry (version 39)
    CHECK_EQ(decodeGlobal(encodeGlobal(g)).choicePicked, true);
}

// An ANM script as cs2.exe runs it (0x849840): a mouth that opens while variable 0 is set.
void testAnm() {
    using namespace nyan::cs2;
    auto line = [](int32_t op, std::vector<std::pair<int32_t, int32_t>> p) {
        AnmScript::Line l;
        l.op = op;
        for (size_t k = 0; k < p.size(); ++k) l.p[k] = {p[k].first, p[k].second};
        return l;
    };
    auto s = std::make_shared<AnmScript>();
    s->lines = {line(0, {{0, 0}, {0, 1}, {0, 1}}),    // 0: ID 0 1 1
                line(4, {{1, 0}, {0, 3}}),            // 1: IF $0 3
                line(3, {{0, 0}}),                    // 2: JUMP 0
                line(1, {{0, 5}, {0, 4}, {0, 4}}),    // 3: SET 5 4 4
                line(0, {{0, 1}, {1, 5}, {1, 5}}),    // 4: ID 1 $5 $5
                line(0, {{0, 2}, {0, 2}, {0, 2}}),    // 5: ID 2 2 2
                line(3, {{0, 0}})};                   // 6: JUMP 0
    AnmPlayer p(s, 1);
    p.advance(100);
    CHECK_EQ(p.frame(), 0);
    p.advance(110);
    CHECK_EQ(p.frame(), 0);  // waits for the variable
    p.setVar(0, 1);
    p.advance(111);
    CHECK_EQ(p.frame(), 1);  // frame 1 for $5 = 4 ticks
    p.advance(114);
    CHECK_EQ(p.frame(), 1);
    p.advance(115);
    CHECK_EQ(p.frame(), 2);
    p.setVar(0, 0);
    p.advance(117);
    CHECK_EQ(p.frame(), 0);
    CHECK_EQ(p.history().front(), 0);
    CHECK_EQ(p.history().at(1), 2);
}

void testUtf8ToSjis() {
    // 【Policeman】 round-trips through Shift-JIS.
    std::string u = "\xE3\x80\x90Policeman\xE3\x80\x91";
    CHECK_EQ(nyan::sjisToUtf8(nyan::utf8ToSjis(u)), u);
    CHECK_EQ(nyan::utf8ToSjis("abc"), std::string("abc"));
}

void testSceneTranslation() {
    using namespace nyan::cs2;
    // CSTL: "CSTL", 4 reserved bytes, FF-encoded counts and length-prefixed UTF-8 strings.
    nyan::Bytes file = {'C', 'S', 'T', 'L', 0, 0, 0, 0};
    auto str = [&](const std::string& s) {
        file.push_back(static_cast<uint8_t>(s.size()));
        file.insert(file.end(), s.begin(), s.end());
    };
    file.push_back(2);
    str("en");
    str("jp");
    file.push_back(4);
    const char* rows[4][4] = {{"Yo", "Okay.", "Y", "j0"},
                              {"Yo", "\\r\x1FShe nods.", "Y", "j1"},
                              {"", "A novel.\x1F(Two lines)", "Y", "j2"},
                              {"", "Choice", "", "j3"}};
    for (auto& r : rows)
        for (const char* s : r) str(s);
    SceneTranslations t = SceneTranslations::parse(file);
    CHECK_EQ(t.languageIndex("EN"), 0);
    CHECK_EQ(t.entries.size(), size_t{4});

    // An entry is a step, the lines up to an input wait: a `\@` message continued by an empty line, a
    // name after text that is already up, a name whose entry has none (cleared). Choice prompts follow
    // from the last step's on, a repeated one sharing its entry.
    CstScene scene;
    auto& L = scene.lines();
    using T = CstLineType;
    L = {{T::Name, "Y"}, {T::Message, "a\\@"}, {T::Command, "wait"}, {T::Message, ""}, {T::Input, ""},
         {T::Message, "\\r"}, {T::Name, "Y"}, {T::Message, "b"}, {T::Input, ""},
         {T::Name, "Y"}, {T::Message, "c"}, {T::Message, "\\nd"}, {T::Input, ""},
         {T::Command, "fselect"}, {T::Command, "if (#1 == 0) 1 next1 X"}, {T::Command, "if (#1 != 0) 999 next1 X"}};
    CHECK_EQ(localizeScene(scene, t, 0), true);
    CHECK_EQ(L[0].text, std::string("Yo"));
    CHECK_EQ(L[1].text, std::string("Okay.\\@"));
    CHECK_EQ(L[3].text, std::string(""));
    CHECK_EQ(L[5].text, std::string("\\r\\nShe nods."));
    CHECK_EQ(L[6].text, std::string("Yo"));
    CHECK_EQ(L[7].text, std::string(""));
    CHECK_EQ(L[9].text, std::string(""));
    CHECK_EQ(L[9].own, std::string("Y"));
    CHECK_EQ(L[10].text, std::string("A novel.\\n(Two lines)"));
    CHECK_EQ(L[11].text, std::string(""));
    CHECK_EQ(L[14].text, std::string("if (#1 == 0) 1 next1 Choice"));
    CHECK_EQ(L[15].text, std::string("if (#1 != 0) 999 next1 Choice"));
    CHECK_EQ(L[10].utf8, true);
    CHECK_EQ(L[0].own, std::string("Y"));  // the name table's key

    // The scene's own language: left as written.
    CstScene own;
    own.lines() = {{T::Message, "j0"}, {T::Input, ""}, {T::Message, "j1"}, {T::Input, ""}};
    CHECK_EQ(localizeScene(own, t, 1), false);
    CHECK_EQ(own.lines()[0].text, std::string("j0"));
}

// How a message's parts go back together (CstlJoin), and where an option list ends.
void testSceneTranslationJoins() {
    using namespace nyan::cs2;
    using T = CstLineType;
    SceneTranslations t;
    t.languages = {"en"};
    auto row = [&](const std::string& text) { t.entries.push_back({{"", text}}); };
    row("One\x1F\\nTwo");           // the second message line follows the first at once
    row("Three \x1F" "four");        // a command between the two lines
    row("Five\x1F\x1FSix");          // an empty part
    auto make = [] {
        CstScene scene;
        scene.lines() = {{T::Message, "a"}, {T::Message, "b"}, {T::Input, ""},
                         {T::Message, "c\\@"}, {T::Command, "wait"}, {T::Message, "d"}, {T::Input, ""},
                         {T::Message, "e"}, {T::Message, "f"}, {T::Message, "g"}, {T::Input, ""}};
        return scene;
    };
    auto texts = [&](CstlJoin join) {
        CstScene scene = make();
        CHECK_EQ(localizeScene(scene, t, 0, -1, join), true);
        return std::vector<std::string>{scene.lines()[0].text, scene.lines()[3].text, scene.lines()[7].text};
    };
    CHECK_EQ(texts(CstlJoin::Together), (std::vector<std::string>{"One\\nTwo", "Three four\\@", "Five"}));
    CHECK_EQ(texts(CstlJoin::ByLine), (std::vector<std::string>{"One\\nTwo", "Three four\\@", "FiveSix"}));
    CHECK_EQ(texts(CstlJoin::ByLineBreaks), (std::vector<std::string>{"One\\n\\nTwo", "Three four\\@", "Five\\nSix"}));
    CHECK_EQ(texts(CstlJoin::Breaks), (std::vector<std::string>{"One\\n\\nTwo", "Three \\nfour\\@", "Five\\n\\nSix"}));

    // Options take a row each whatever their id (the two of a pair share one); the first line that
    // is none ends them, so an assignment further on takes no row.
    SceneTranslations o;
    o.languages = {"en"};
    for (const char* text : {"First", "Second", "Third"}) o.entries.push_back({{"", text}});
    CstScene scene;
    scene.lines() = {{T::Command, "fselect"},           {T::Command, "#150 s1 A"},
                     {T::Command, "if (#1 == 0) 2 s2 B"}, {T::Command, "if (#1 != 0) 999 s2 B"},
                     {T::Command, "q s3 C"},            {T::Command, "wait"},
                     {T::Command, "#150 = 1"}};
    CHECK_EQ(localizeScene(scene, o, 0), true);
    CHECK_EQ(scene.lines()[1].text, std::string("#150 s1 First"));
    CHECK_EQ(scene.lines()[2].text, std::string("if (#1 == 0) 2 s2 Second"));
    CHECK_EQ(scene.lines()[3].text, std::string("if (#1 != 0) 999 s2 Second"));
    CHECK_EQ(scene.lines()[4].text, std::string("q s3 Third"));
    CHECK_EQ(scene.lines()[6].text, std::string("#150 = 1"));
}

// The bytes of a KIF archive (not encrypted) and of a .cst scene (not compressed).
void putLE32(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i)));
}

std::string kifFile(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string out("KIF\0", 4);
    putLE32(out, static_cast<uint32_t>(files.size()));
    uint32_t offset = 8 + 72 * static_cast<uint32_t>(files.size());
    for (const auto& [name, data] : files) {
        std::string n = name;
        n.resize(64, '\0');
        out += n;
        putLE32(out, offset);
        putLE32(out, static_cast<uint32_t>(data.size()));
        offset += static_cast<uint32_t>(data.size());
    }
    for (const auto& f : files) out += f.second;
    return out;
}

std::string cstFile(const std::vector<std::pair<nyan::cs2::CstLineType, std::string>>& lines) {
    std::string offsets, strings;
    for (const auto& [type, text] : lines) {
        putLE32(offsets, static_cast<uint32_t>(strings.size()));
        strings += '\x01';
        strings += static_cast<char>(type);
        strings += text;
        strings += '\0';
    }
    std::string body;
    putLE32(body, static_cast<uint32_t>(12 + offsets.size() + strings.size()));
    putLE32(body, 0);  // no inputs listed
    putLE32(body, 0);
    putLE32(body, static_cast<uint32_t>(offsets.size()));
    body += offsets + strings;
    std::string out = "CatScene";
    putLE32(out, 0);
    putLE32(out, static_cast<uint32_t>(body.size()));
    return out + body;
}

// Lines whose first word sscript does not know, and plane commands Happiness 2 has: the dispatcher's
// default runs the line through the calculator and nothing else; `pl [a,b` lists planes a and b;
// a plane's `mode` and the camera's unknown word do nothing; afterimage mode 3 turns its copies at
// an interval of 1.
void testUnknownWordsAndPlaneLists() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-unknown-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"uw.cst", cstFile({{T::Command, "wait45"},
                            {T::Command, "pl7 stop"},
                            {T::Command, "&abc 1 2 3"},
                            {T::Command, "@x_on"},
                            {T::Command, "zz01,1,1,1,1,0,1,0,a"},
                            {T::Command, "++#10"},
                            {T::Command, "pl [2,5 bmode 1"},
                            {T::Command, "pl [7] bmode 2"},
                            {T::Command, "pl 5 mode mono"},
                            {T::Command, "cam 0 sclae 10 90% 90%"},
                            {T::Command, "pl 6 after 8 30 1 0 0 60 90% 90% 100 3"},
                            {T::Message, "x"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("uw");
        p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);  // nothing stopped the scene
        CHECK_EQ(vars.get(10), 1);                        // the calculator ran the unknown line
        CHECK_EQ(p.unhandledCommands().count("wait45"), size_t{1});
        CHECK_EQ(p.unhandledCommands().count("pl [2,5"), size_t{0});
        CHECK_EQ(p.unhandledCommands().count("pl mode"), size_t{0});
        CHECK_EQ(p.unhandledCommands().count("pl sclae"), size_t{0});
        CHECK_EQ(p.unhandledCommands().count("pl after <mode 3>"), size_t{0});
        const auto& planes = p.stage().planes;
        CHECK_EQ(planes.at(2).blendMode, uint8_t{1});
        CHECK_EQ(planes.at(5).blendMode, uint8_t{1});
        CHECK_EQ(planes.count(7), size_t{0});
        const AfterImage& a = planes.at(6).after;
        CHECK_EQ(a.every(), 1);
        CHECK_EQ(a.steps(), 8);
    }
    fs::remove_all(dir);
}

// Where a screen's area of the scene's video memory shows: through the topmost plane that holds it,
// turned, scaled and faded with it.
void testSceneWindow() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-window-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"w.cst", cstFile({{T::Command, "pl 1 scale 200% 50%"},
                           {T::Command, "pl 1 rot 0 0 90"},
                           {T::Command, "pl 1 blend 51"},
                           {T::Command, "pl 3 pri 5500"},
                           {T::Command, "draw"},
                           {T::Message, "x"},
                           {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        ScenePlayer::Layout layout;
        layout.planes[1] = {50, 40, 100, 80, 200, 100, 300, 0, true};
        layout.planes[2] = {0, 0, 7, 9, 100, 100, 0, 0, true};
        layout.planes[3] = {0, 0, 0, 0, 400, 100, 200, 0, true};  // holds the area too, under plane 1
        p.setLayout(layout);
        p.start("w");
        for (int i = 0; i < 5; ++i) p.tick();
        const auto flat = p.sceneWindow(10, 20, 30, 30, p.frame());
        CHECK_EQ(flat.has_value(), true);
        if (flat) {
            CHECK_EQ(std::lround(flat->dx), 17L);
            CHECK_EQ(std::lround(flat->dy), 29L);
            CHECK_EQ(std::lround(flat->a), 1L);
        }
        const auto turned = p.sceneWindow(310, 20, 30, 30, p.frame());
        CHECK_EQ(turned.has_value(), true);
        if (turned) {
            // (10, 20) from the base (50, 40): (-40, -20), scaled (-80, -10), turned (10, -80).
            CHECK_EQ(std::lround(turned->dx), 110L);
            CHECK_EQ(std::lround(turned->dy), 0L);
            CHECK_EQ(std::lround(turned->b), 2L);
            CHECK_EQ(std::lround(turned->c * 10), -5L);
            CHECK_EQ(std::lround(turned->alpha * 10), 2L);
        }
        CHECK_EQ(p.sceneWindow(90, 90, 30, 30, p.frame()).has_value(), false);  // partly in one
    }
    fs::remove_all(dir);
}

// The reveal glyph by glyph: each at its time (cs2.exe 0x696cf0), a line after `\w0` along with the
// first one, and a change of the text's mag counting on from the last glyph shown (0x69d380).
void testRevealClock() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-reveal-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"rv.cst", cstFile({{T::Message, "abcd\\n\\w0;efghij"}, {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.setTextTiming(4, 5, false);  // 2 frames a character
        p.start("rv");
        const auto& w = p.stage().window;
        auto shown = [&] {
            const TextReveal r{w.revealed, w.wipeFrom, &w.due, w.dueNow};
            std::string s;
            const std::string text = w.text.plain();
            for (size_t i = 0; i < text.size(); ++i) s += text[i] == '\n' ? '/' : r.shows(i) ? text[i] : '.';
            return s;
        };
        while (p.state() != ScenePlayer::State::Input) p.tick();
        CHECK_EQ(shown(), std::string("a.../e....."));
        CHECK_EQ(w.revealed, size_t{1});
        for (int k = 0; k < 4; ++k) p.tick();
        CHECK_EQ(shown(), std::string("abc./efg..."));
        p.setTextMag(20);  // twice as fast from here, not for the time before
        p.tick();
        CHECK_EQ(shown(), std::string("abcd/efgh.."));
        CHECK_EQ(w.revealed, size_t{9});
        p.tick();
        p.tick();
        CHECK_EQ(w.revealed, w.revealTotal());
    }
    fs::remove_all(dir);
}

// Afterimage copies per mode (cs2.exe 0x4e9bb0 / 0x4e9e60 / 0x4e8dd0 / 0x4e9140 / 0x4e94b0, split
// 0x4e6c90), and sscript's argument reading (sizes from the plane's surface; `after` on an image slot
// does nothing).
void testAfterImageModes() {
    using namespace nyan::cs2;
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    // A plane going left 10 pixels a frame: snapshot k (k frames ago) 10k to the right.
    std::vector<AfterSnap> left(6), right(6);
    for (int k = 0; k < 6; ++k) {
        left[static_cast<size_t>(k)].x = 100.0f + 10.0f * static_cast<float>(k);
        right[static_cast<size_t>(k)].x = 100.0f - 10.0f * static_cast<float>(k);
    }
    auto copy = [&](const AfterImage& a, int k, const std::vector<AfterSnap>& s, float w, float h, AfterDraw& d) {
        return afterCopy(a, k, s[static_cast<size_t>(k - 1)], s[static_cast<size_t>(k)],
                         s[static_cast<size_t>(std::min(k + 1, a.steps()))], w, h, d);
    };
    AfterImage a;
    a.count = 4, a.alpha = 50, a.scaleX = 0.8f, a.scaleY = 0.8f;
    AfterDraw d;
    // Copy k shows once k updates have filled its snapshot (cs2.exe 0x4ea3c0 / 0x4e70c0, record +8).
    CHECK_EQ(AfterImage::shows(1, 0), false);
    CHECK_EQ(AfterImage::shows(1, 1), true);
    CHECK_EQ(AfterImage::shows(4, 3), false);
    CHECK_EQ(AfterImage::shows(4, 4), true);
    // Mode 3: copies 1..N-1, unturned going left, x stretched by the neighbours' distance (20) over
    // the surface width, y scale and opacity linear (cut to whole numbers); copy N none.
    a.mode = 3;
    CHECK_EQ(copy(a, 1, left, 1000, 500, d), true);
    CHECK_EQ(near(d.xf.scaleX, 1.02f) && near(d.xf.scaleY, 0.95f) && near(d.xf.m00, 1) && near(d.xf.m01, 0), true);
    CHECK_EQ(d.xf.alpha, 203.0f);  // 255 + (50 - 255) / 4 = 203.75
    CHECK_EQ(copy(a, 4, left, 1000, 500, d), false);
    // Going right the copies are turned half round.
    CHECK_EQ(copy(a, 2, right, 1000, 500, d), true);
    CHECK_EQ(near(d.xf.m00, -1) && near(d.xf.m11, -1), true);
    // Mode 2: half the distance.
    a.mode = 2;
    CHECK_EQ(copy(a, 1, left, 1000, 500, d), true);
    CHECK_EQ(near(d.xf.scaleX, 1.01f), true);
    // Mode 1 (interval 2): every copy; the even ones plain, the scale going to S itself.
    a.mode = 1, a.count = 2;
    CHECK_EQ(a.steps(), 4);
    CHECK_EQ(copy(a, 2, left, 1000, 500, d), true);
    CHECK_EQ(near(d.xf.scaleX, 0.9f) && near(d.xf.scaleY, 0.9f), true);
    CHECK_EQ(copy(a, 3, left, 1000, 500, d), true);
    CHECK_EQ(near(d.xf.scaleX, 1.02f), true);
    CHECK_EQ(copy(a, 4, left, 1000, 500, d), true);
    // Mode 0, interval 2: copies 2 and 4 only, the scale going to S times the snapshot's.
    a.mode = 0, a.interval = 2;
    for (auto& s : left) s.scaleX = s.scaleY = 2.0f;
    CHECK_EQ(copy(a, 1, left, 1000, 500, d), false);
    CHECK_EQ(copy(a, 2, left, 1000, 500, d), true);
    CHECK_EQ(near(d.xf.scaleX, 1.8f), true);
    for (auto& s : left) s.scaleX = s.scaleY = 1.0f;
    // Mode 4 on a surface 830 high: the plane shows rows 0-413, copies 1..N-1 rows 414-415 based on
    // their middle, the last the rest (from 416, 418 rows, past the end), all turned a quarter back.
    a.mode = 4, a.count = 4, a.interval = 1;
    AfterDraw head = afterHead(a, left[0], left[1], 1000, 830);
    CHECK_EQ(head.crop && near(head.y0, 0) && near(head.y1, 414) && near(head.oy, 0), true);
    CHECK_EQ(near(head.xf.m00, 0) && near(head.xf.m01, -1), true);  // atan2(0, 10) - 90 degrees
    CHECK_EQ(copy(a, 1, left, 1000, 830, d), true);
    CHECK_EQ(d.crop && near(d.y0, 414) && near(d.y1, 416) && near(d.oy, 414) && near(d.ox, 0), true);
    CHECK_EQ(near(d.xf.baseY, 1) && near(d.xf.scaleY, 11.0f) && near(d.xf.scaleX, 0.95f), true);  // (2 + 20) / 2
    CHECK_EQ(copy(a, 4, left, 1000, 830, d), true);
    CHECK_EQ(d.crop && near(d.y0, 416) && near(d.y1, 834) && near(d.xf.baseY, 0) && near(d.xf.scaleY, 0.8f), true);
    // An odd size splits n / 2 and 1; mode 5 splits the columns.
    a.mode = 5;
    head = afterHead(a, left[0], left[1], 831, 500);
    CHECK_EQ(near(head.x1, 415) && head.y0 < -1000, true);
    CHECK_EQ(copy(a, 2, left, 831, 500, d), true);
    CHECK_EQ(near(d.x0, 415) && near(d.x1, 416) && near(d.ox, 415) && near(d.xf.scaleY, 21.0f), true);  // (1 + 20) / 1
    // Another mode: no update shows its copies.
    a.mode = 6;
    CHECK_EQ(copy(a, 1, left, 1000, 500, d), false);

    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-after-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"af.cst", cstFile({{T::Command, "pl 6 1536 830"},
                            {T::Command, "pl 6 after 7 20 2 0 3 60 80% 80% 100 3"},
                            {T::Command, "pl 7 after 3 1 0 0 0 0 33% 50% 100%"},
                            {T::Command, "eg 2 after 4 3 1 1 0 90 70% 70% 100 2"},
                            {T::Message, "x"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("af");
        p.tick();
        const AfterImage& six = p.stage().planes.at(6).after;
        CHECK_EQ(six.count, 7);
        CHECK_EQ(six.dz, 3.0f);
        CHECK_EQ(six.scaleX, 1228.0f / 1536.0f);  // trunc(80 x 1536 / 100) / 1536
        CHECK_EQ(six.scaleY, 664.0f / 830.0f);
        // A plane without a size keeps the percentage (fitted).
        CHECK_EQ(p.stage().planes.at(7).after.scaleX, 0.33f);
        CHECK_EQ(p.unhandledCommands().count("eg after"), size_t{0});
    }
    fs::remove_all(dir);
}

void testVoicesAndShake() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-voices-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"va.ogg", std::string("x")},
        {"vb.ogg", std::string("x")},
        {"vc.ogg", std::string("x")},
        {"vo.cst", cstFile({{T::Command, "pcm va"},
                            {T::Command, "pcm vb"},
                            {T::Command, "pcm vc"},
                            {T::Command, "pcm vmissing"},
                            {T::Name, "ABC"},
                            {T::Message, "Three"},
                            {T::Input, ""},
                            {T::Command, "pcm 7 vol 35%"},
                            {T::Command, "pcm 7 va"},
                            {T::Command, "pcm 7 vb"},
                            {T::Message, "Two"},
                            {T::Input, ""},
                            {T::Message, "None"},
                            {T::Input, ""},
                            {T::Command, "pcm va"},
                            {T::Name, "ABC"},
                            {T::Message, "Same"},
                            {T::Input, ""},
                            {T::Command, "pcm vb"},
                            {T::Name, "ABC"},
                            {T::Message, "Same!"},
                            {T::Input, ""},
                            {T::Command, "pcm vc"},
                            {T::Message, "Go\\@"},
                            {T::Input, ""},
                            {T::Command, "pcm va"},
                            {T::Message, " on"},
                            {T::Input, ""}})},
        {"jo.cst", cstFile({{T::Message, "One\\@"}, {T::Input, ""}, {T::Message, "Two\\@"}, {T::Input, ""},
                            {T::Message, "Three"}, {T::Input, ""}, {T::Message, "Four"}, {T::Input, ""}})},
        {"sb.cst", cstFile({{T::Command, "sysbtn 2 0"}, {T::Message, "Off"}, {T::Input, ""}})},
        {"sh.cst", cstFile({{T::Command, "cg 0 $ff0000ff 10 10 0 0"}, {T::Command, "cg 0 mcshake 10 1 5 0 0 20"}, {T::Input, ""}})},
        // `def`: a slot's default plane, where it goes at once; a load with coordinates and no plane
        // goes there from another one, a clear brings back the game's own.
        {"df.cst", cstFile({{T::Command, "autostop"},
                            {T::Command, "cg def 4"},
                            {T::Command, "cg 1 def @+1"},
                            {T::Command, "cg 1 $ff0000ff 10 10 0 7"},
                            {T::Command, "cg 2 $ff0000ff 10 10 0 7"},
                            {T::Command, "cg 2 $ff0000ff 10 10"},
                            {T::Command, "cg 3 $ff0000ff 10 10 7"},
                            {T::Command, "cg 3 $ff0000ff"},
                            {T::Command, "cg 4"},
                            {T::Command, "cg 4 $ff0000ff 10 10"},
                            {T::Command, "cg 5 def"},
                            {T::Input, ""},
                            {T::Command, "cg 1 pl"},
                            {T::Input, ""}})},
        // Amakano 2+'s motions: an angle spline on a plane, a looping scale spline, a slot's plane.
        {"sr.cst", cstFile({{T::Command, "pl 1 rot 0 0 10"},
                            {T::Command, "pl 1 m2spline_r 10,0,0,30 10,0,0,40"},
                            {T::Command, "cg 0 $ff0000ff 10 10 0 0"},
                            {T::Command, "cg 0 mcspline_s 10,100%,100% 10,150%,150%"},
                            {T::Command, "cg 0 pl 2"},
                            {T::Command, "cg 1 $ff0000ff 10 10 0 0"},
                            {T::Command, "cg 1 pl 3"},
                            {T::Command, "cg 1 pl"},
                            // On an empty slot `pl` waits in the record for the next load; a clear
                            // puts the default back.
                            {T::Command, "cg 2 pl 4"},
                            {T::Command, "cg 2 $ff0000ff"},
                            {T::Command, "cg 3 pl 5"},
                            {T::Command, "cg 3"},
                            {T::Command, "cg 3 $ff0000ff 10 10"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        auto names = [](const auto& list) {
            std::string out;
            for (const auto& [ch, name] : list) out += name + " ";
            return out;
        };
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("vo");
        p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        // Every voice of the message, by channel (one missing file is not listed), for the window's
        // button; the backlog entry keeps them all.
        CHECK_EQ(names(p.messageVoices()), std::string("va vb vc "));
        CHECK_EQ(p.messageVoices().size(), size_t{3});
        CHECK_EQ(names(p.backlog().back().voices), std::string("va vb vc "));
        // A load, and the backlog's return, run the message's step again: its voices are heard, the
        // button has them, and the log the message.
        auto started = [](ScenePlayer& s) {
            std::string out;
            for (const auto& m : s.takeMedia())
                if (m.kind == MediaCommand::Kind::PlayVoice) out += m.name + " ";
            return out;
        };
        {
            const auto saved = p.capture();
            CHECK_EQ(saved.has_value(), true);
            VarStore vars2;
            ScenePlayer q(assets, vars2);
            q.load(*saved, 0, 0);
            CHECK_EQ(started(q), std::string("va vb vc "));
            CHECK_EQ(names(q.messageVoices()), std::string("va vb vc "));
            CHECK_EQ(q.backlog().size(), size_t{1});
            CHECK_EQ(names(q.backlog().back().voices), std::string("va vb vc "));
            q.tick();
            q.revealAll();
            q.advance();
            q.tick();
            CHECK_EQ(names(q.backlog().back().voices), std::string("va vb "));
            started(q);
            const uint32_t id = q.backlog().front().id;
            CHECK_EQ(q.returnToLog(id, 0, 0), true);
            CHECK_EQ(started(q), std::string("va vb vc "));
            CHECK_EQ(names(q.messageVoices()), std::string("va vb vc "));
            CHECK_EQ(q.backlog().size(), size_t{1});
            // The window's voice button starts the story's record of them again, the log's ends it.
            q.tick();
            q.replayMessageVoices();
            CHECK_EQ(started(q), std::string());
            CHECK_EQ(names(q.messageVoices()), std::string("va vb vc "));
            q.stopSceneVoices();
            CHECK_EQ(names(q.messageVoices()), std::string("va vb vc "));
        }
        {
            // The step's text is typed out again, from its start; behind a fade it waits, hidden, for
            // the fade's end. Only what the page held before the step comes back whole.
            const auto saved = p.capture();
            VarStore vars2;
            ScenePlayer q(assets, vars2);
            const size_t all = saved->shown.window.revealTotal();
            CHECK_EQ(saved->shown.window.revealed, all);
            q.holdRerun(true);
            q.load(*saved, 0, 0);
            q.holdRerun(false);
            CHECK_EQ(q.rerunPending(), true);
            q.tick();
            CHECK_EQ(q.stage().window.revealed, size_t{0});
            CHECK_EQ(q.inputReady(), false);
            for (int i = 0; i < 5; ++i) q.advance();  // the step has yet to run
            CHECK_EQ(q.rerunPending(), true);
            CHECK_EQ(q.stage().window.text.plain(), saved->shown.window.text.plain());
            q.rerunStep();
            CHECK_EQ(q.backlog().size(), size_t{1});
            CHECK_EQ(q.rerunPending(), false);
            CHECK_EQ(q.stage().window.revealed < all, true);
            for (int i = 0; i < 200; ++i) q.tick();
            CHECK_EQ(q.stage().window.revealed, all);
            CHECK_EQ(q.inputReady(), true);
            for (int i = 0; i < 6; ++i) q.revealAll(), q.advance(), q.tick();
            CHECK_EQ(q.stage().window.text.plain(), std::string("Go on"));
            // Another story starts while a step's text has not reached its wait: its log is its own.
            const auto page = q.capture();
            {
                ScenePlayer t(assets, vars2);
                t.holdRerun(true);
                t.load(*saved, 0, 0);
                t.start("vo");
                CHECK_EQ(t.rerunPending(), false);
                t.tick();
                CHECK_EQ(t.backlog().size(), size_t{1});
                CHECK_EQ(t.backlog().front().styled && t.backlog().front().styled->plain() == t.stage().window.text.plain(), true);
            }
            ScenePlayer r(assets, vars2);
            r.load(*page, 0, 0);
            CHECK_EQ(r.stage().window.wipeFrom, size_t{2});
            CHECK_EQ(r.stage().window.revealed >= 2 && r.stage().window.revealed < 5, true);
        }
        {
            // A return to an entry several steps grew: it is its first step's again, and they add to it
            // as they did, its text with its codes too.
            // A message read before starts in the read colour, each message on a page in its own.
            {
                VarStore vars2;
                ScenePlayer q(assets, vars2);
                std::vector<std::string> asked;
                q.readColor = [&](const std::string& key) {
                    asked.push_back(key);
                    return key == "jo:1" || key == "jo:7" ? 0xFF66DDFFu : 0u;
                };
                q.start("jo");
                q.tick();
                CHECK_EQ(q.messageKey(), std::string("jo:1"));
                const auto colours = [&] {
                    std::string out;
                    for (const auto& sp : q.stage().window.text.spans) out += sp.text + (sp.color == 0xFF66DDFFu ? "+ " : sp.color ? "? " : "- ");
                    return out;
                };
                CHECK_EQ(colours(), std::string("One+ "));
                for (const char* want : {"One+ Two- ", "One+ Two- Three- ", "Four+ "}) {
                    q.revealAll(), q.advance(), q.tick();
                    CHECK_EQ(colours(), std::string(want));
                }
                CHECK_EQ(asked.size(), size_t{4});
            }
            for (int seen : {2, 3}) {
                VarStore vars2;
                ScenePlayer q(assets, vars2);
                q.start("jo");
                q.tick();
                auto next = [&] { q.revealAll(), q.advance(), q.tick(); };
                auto entry = [&] {
                    const auto& e = q.backlog().front();
                    return e.text + "/" + (e.styled ? e.styled->plain() : std::string("-"));
                };
                for (int i = 1; i < seen; ++i) next();
                CHECK_EQ(q.backlog().size(), size_t{1});
                CHECK_EQ(entry(), std::string(seen == 2 ? "OneTwo/OneTwo" : "OneTwoThree/OneTwoThree"));
                CHECK_EQ(q.returnToLog(q.backlog().front().id, 0, 0), true);
                CHECK_EQ(entry(), std::string("One/One"));
                next();
                next();
                CHECK_EQ(q.backlog().size(), size_t{1});
                CHECK_EQ(entry(), std::string("OneTwoThree/OneTwoThree"));
                next();
                CHECK_EQ(q.backlog().size(), size_t{2});
            }
        }
        p.revealAll();
        p.advance();
        p.tick();
        // The advance clears the list; two voices on one channel leave the second for the button,
        // both for the backlog. `vol 35%` is 35.
        CHECK_EQ(names(p.messageVoices()), std::string("vb "));
        CHECK_EQ(p.messageVoices().begin()->first, 7);
        CHECK_EQ(names(p.backlog().back().voices), std::string("va vb "));
        // The start's own motion has lowered the channel's flag at its update, so the voice
        // button's start replays at 100 (the start resets +164 while the flag is down).
        CHECK_EQ(p.channelLevel(2, 7), 100);
        p.revealAll();
        p.advance();
        p.tick();
        CHECK_EQ(p.messageVoices().empty(), true);
        CHECK_EQ(p.backlog().back().voices.empty(), true);
        // A line that repeats the last one after a cleared window is an entry of its own, with its
        // own voice; text the input leaves on screen grows the entry, which keeps its first step's.
        const size_t before = p.backlog().size();
        for (int i = 0; i < 4; ++i) {
            p.revealAll();
            p.advance();
            p.tick();
        }
        CHECK_EQ(p.backlog().size(), before + 3);
        CHECK_EQ(names(p.backlog()[before].voices), std::string("va "));
        CHECK_EQ(names(p.backlog()[before + 1].voices), std::string("vb "));
        CHECK_EQ(names(p.backlog()[before + 2].voices), std::string("vc "));
        CHECK_EQ(names(p.messageVoices()), std::string("va "));

        // `sysbtn 2 0` lasts until a load or a new start, which set every switch again.
        {
            ScenePlayer q(assets, vars);
            q.start("sb");
            q.tick();
            CHECK_EQ(q.systemButtons()[2], false);
            auto r = q.capture();
            CHECK_EQ(r.has_value(), true);
            if (r) q.load(*r, 0, 0);
            CHECK_EQ(q.systemButtons()[2], true);
        }

        // mcshake's hold: 10 frames of sway, then 20 still, over and over; without the hold (the
        // five-parameter mcShake.kcs) the sway never pauses.
        for (const bool hold : {true, false}) {
            ScenePlayer q(assets, vars);
            q.setShakeHold(hold);
            q.start("sh");
            q.tick();
            const auto& img = q.stage().layer(Layer::Cg).at(0);
            CHECK_EQ(img.motions.size(), size_t{1});
            const uint64_t at = img.motions.front().start;
            CHECK_EQ(evaluate(img.motions, at + 5).dx, 5.0f);
            CHECK_EQ(evaluate(img.motions, at + 15).dx, hold ? 0.0f : 5.0f);
            CHECK_EQ(evaluate(img.motions, at + 35).dx, 5.0f);
            // A save from before the hold was kept: the load takes it from the scene's line.
            auto r = q.capture();
            CHECK_EQ(r.has_value(), true);
            for (Stage* st : {&r->pending, &r->shown}) {
                Motion& m = st->layer(Layer::Cg).at(0).motions.front();
                m.period = 10, m.a[3] = 0;
            }
            q.load(*r, 512, 1024);
            const auto& back = q.stage().layer(Layer::Cg).at(0);
            CHECK_EQ(back.motions.front().period, hold ? 30u : 10u);
            CHECK_EQ(evaluate(back.motions, back.motions.front().start + 15).dx, hold ? 0.0f : 5.0f);
        }

        // `spline_r` (motSpline_r): from the plane's angle (10) through 30 and 40 degrees on z; the
        // end goes into the plane's own angle, the motion adds the rest of the curve.
        {
            ScenePlayer q(assets, vars);
            q.start("sr");
            q.tick();
            const auto& pl = q.stage().planes.at(1);
            CHECK_EQ(pl.rotation, 40.0f);
            CHECK_EQ(pl.motions.size(), size_t{1});
            const uint64_t at = pl.motions.front().start;
            CHECK_EQ(evaluate(pl.motions, at).rotation, -30.0f);
            CHECK_EQ(evaluate(pl.motions, at + 10).rotation, -10.0f);
            CHECK_EQ(evaluate(pl.motions, at + 20).rotation, 0.0f);
            CHECK_EQ(evaluate(pl.motions, at + 50).rotation, 0.0f);
            CHECK_EQ(evaluate(pl.motions, at + 10).rotX, 0.0f);
            // `mcspline_s`: round the keys (150% at time 0, then 100%, 150%, ...), again and again.
            const auto& img = q.stage().layer(Layer::Cg).at(0);
            const uint64_t s0 = img.motions.front().start;
            CHECK_EQ(img.motions.front().loop, true);
            CHECK_EQ(evaluate(img.motions, s0 + 10).setScaleX, 1.0f);
            CHECK_EQ(evaluate(img.motions, s0 + 20).setScaleX, 1.5f);
            CHECK_EQ(evaluate(img.motions, s0 + 50).setScaleY, 1.0f);
            // `<type> <n> pl [<plane>]`: the slot's plane, or without a number its default.
            CHECK_EQ(img.plane, 2);
            CHECK_EQ(q.stage().layer(Layer::Cg).at(1).plane, 0);
            CHECK_EQ(q.stage().layer(Layer::Cg).at(2).plane, 4);
            CHECK_EQ(q.stage().layer(Layer::Cg).at(3).plane, 0);
        }
        {
            VarStore vars4;
            ScenePlayer q(assets, vars4);
            ScenePlayer::Layout layout;
            for (int32_t i = 0; i < 6; ++i) layout.imagePlane[{Layer::Cg, i}] = 1;
            q.setLayout(layout);
            q.start("df");
            q.tick();
            CHECK_EQ(q.takeAutoStop(), true);
            CHECK_EQ(q.takeAutoStop(), false);
            const auto planeOf = [](const ScenePlayer& s, int32_t i) { return s.stage().layer(Layer::Cg).at(i).plane; };
            CHECK_EQ(planeOf(q, 0), 4);  // every slot of the type, empty ones too
            CHECK_EQ(planeOf(q, 1), 7);
            CHECK_EQ(planeOf(q, 2), 4);
            CHECK_EQ(planeOf(q, 3), 7);  // no numbers: it stays
            CHECK_EQ(planeOf(q, 4), 1);
            CHECK_EQ(planeOf(q, 5), 1);
            // The default stays through a save.
            nyan::cs2::SaveFile f;
            f.resume = *q.capture();
            ScenePlayer r(assets, vars4);
            r.setLayout(layout);
            r.load(nyan::cs2::decodeSave(nyan::cs2::encodeSave(f, q.frame()), r.frame()).resume, 0, 0);
            CHECK_EQ(r.stage().layer(Layer::Cg).at(1).planeDef, 5);
            CHECK_EQ(planeOf(r, 1), 7);
        }
    }
    fs::remove_all(dir);
}

// A one-shot spline leaves its last key in the position once it ends, and a stop (`stop`, a load's
// stop of the group 1 motions, the skip's of group 0) takes it there at once (motSpline.kcs); one
// from `m2splinep` (motSplinep.kcs) stops where it is. `<slot> clone <kind> <n>` copies the other
// slot's record and loads its picture, keeping the slot's own depth, plane and motions.
void testSplineStopAndClone() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-splinestop-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"sp.cst", cstFile({{T::Command, "cg 0 $ff0000ff 10 10 0 0"},
                            {T::Command, "cg 1 $ff0000ff 10 10 0 0"},
                            {T::Command, "cg 2 $ff0000ff 10 10 0 0"},
                            {T::Command, "pl 3 $ff0000ff 10 10"},
                            {T::Command, "pl 3 pos 0 0"},
                            {T::Command, "cg 0 m2spline 20,100,0"},
                            {T::Command, "cg 1 m2splinep 20,100,0"},
                            {T::Command, "cg 2 spline 20,100,0"},
                            {T::Command, "pl 3 m2splinep 20,100,0"},
                            {T::Command, "wait 10"},
                            {T::Command, "cg 0 stop"},
                            {T::Command, "cg 1 stop"},
                            {T::Command, "pl 3 stop"},
                            {T::Command, "wait 20"},
                            {T::Input, ""}})},
        {"cl.cst", cstFile({{T::Command, "cg 2 $ff00ff00 30 20 0 0"},
                            {T::Command, "cg 2 pos 40 50"},
                            {T::Command, "cg 2 blend 128"},
                            {T::Command, "bg 1 pri 7"},
                            {T::Command, "bg 1 mcshake 10 1 5 0 0"},
                            {T::Command, "wait 2"},
                            {T::Command, "bg 1 clone cg 2"},
                            {T::Command, "eg 0 $ff0000ff 10 10 0 0"},
                            {T::Command, "eg 0 clone cg 5"},
                            {T::Command, "mpl 0 clone cg 2"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("sp");
        for (int i = 0; i < 100 && p.state() != ScenePlayer::State::Input; ++i) p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        const auto& cg = p.stage().layer(Layer::Cg);
        const uint64_t now = p.frame();
        // Stopped half way: m2spline at its end, m2splinep where it was; the plain one ran out and
        // left its end. None is left running.
        CHECK_EQ(cg.at(0).x.value(now), 100);
        CHECK_EQ(cg.at(1).x.value(now), 50);
        CHECK_EQ(cg.at(2).x.value(now), 100);
        CHECK_EQ(cg.at(0).motions.empty(), true);
        CHECK_EQ(cg.at(1).motions.empty(), true);
        CHECK_EQ(cg.at(2).motions.empty(), true);
        const Plane& pl = p.stage().planes.at(3);
        CHECK_EQ(pl.x.value(now), 50);
        CHECK_EQ(pl.motions.empty(), true);
    }
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("cl");
        for (int i = 0; i < 100 && p.state() != ScenePlayer::State::Input; ++i) p.tick();
        const uint64_t now = p.frame();
        const auto& bg = p.stage().layer(Layer::Bg);
        CHECK_EQ(bg.count(1), size_t{1});
        if (bg.count(1)) {
            const StageImage& b = bg.at(1);
            CHECK_EQ(b.solid, true);
            CHECK_EQ(b.solidColor, 0xff00ff00u);
            CHECK_EQ(b.x.value(now), 40);
            CHECK_EQ(b.y.value(now), 50);
            CHECK_EQ(b.alpha.value(now), 128);
            CHECK_EQ(b.depth, 7.0f);                  // its own depth
            CHECK_EQ(b.motions.size(), size_t{1});    // and its own motions
            CHECK_EQ(b.loadCanvasW, 30);              // the picture loaded afresh
        }
        // A source the scene never loaded: an empty record, the slot's picture gone.
        const auto& eg = p.stage().layer(Layer::Eg);
        CHECK_EQ(eg.count(0) && !eg.at(0).solid && eg.at(0).parts.empty(), true);
        CHECK_EQ(p.stage().layer(Layer::Mpl).count(0), size_t{0});  // banks have no image clone
        CHECK_EQ(p.unhandledCommands().count("mpl clone"), size_t{0});
    }
    fs::remove_all(dir);
}

// A load resizes an image slot's picture by its record's scale and then blurs it; `scale` and `blur`
// on a shown picture wait for the next load (StageImage::loadScaleX), and the engine's stretch.
void testImageLoadScale() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    {
        // The stretch (grisaia.exe 0x53d270): a 2 x 1 picture to 4 x 1, the right edge repeated.
        RgbaImage s;
        s.width = 2, s.height = 1;
        s.pixels = {10, 20, 30, 255, 21, 40, 61, 255};
        RgbaImage d = stretchImage(s, 4, 1, false);
        CHECK_EQ(d.pixels.size(), size_t{16});
        if (d.pixels.size() == 16) {
            CHECK_EQ(int{d.pixels[0]}, 10);
            CHECK_EQ(int{d.pixels[4]}, 15);
            CHECK_EQ(int{d.pixels[6]}, 45);
            CHECK_EQ(int{d.pixels[7]}, 255);
            CHECK_EQ(int{d.pixels[8]}, 21);
            CHECK_EQ(int{d.pixels[12]}, 21);
        }
        // Shrinking more than 4 times: spans (grisaia.exe 0x53d810) or fixed blocks (Cyanotype 0x58d700).
        RgbaImage w;
        w.width = 11, w.height = 1;
        for (int i = 0; i < 11; ++i) w.pixels.insert(w.pixels.end(), {static_cast<uint8_t>(i * 10), 0, 0, 255});
        RgbaImage spans = stretchImage(w, 2, 1, false), blocks = stretchImage(w, 2, 1, true);
        CHECK_EQ(spans.pixels.size() == 8 ? int{spans.pixels[0]} : -1, 20);
        CHECK_EQ(spans.pixels.size() == 8 ? int{spans.pixels[4]} : -1, 75);
        CHECK_EQ(blocks.pixels.size() == 8 ? int{blocks.pixels[4]} : -1, 70);
        // The resize: frame, offset, canvas and base by f = 150 / 100, + 0.5, truncated.
        RgbaImage f;
        f.width = f.height = 10;
        f.pixels.assign(400, 255);
        int32_t ox = 20, oy = 10, bx = 50, by = 25, cw = 100, ch = 50;
        resizeAtLoad(f, ox, oy, bx, by, cw, ch, nullptr, 150, 75, false);
        CHECK_EQ(f.width, 15u);
        CHECK_EQ(f.height, 15u);
        CHECK_EQ(ox, 30);
        CHECK_EQ(oy, 15);
        CHECK_EQ(bx, 75);
        CHECK_EQ(by, 38);
        CHECK_EQ(cw, 150);
        CHECK_EQ(loadSide(1818, 1.5f), 2727);
        // Resized to nothing on an axis: an empty picture.
        StageImage e;
        e.loadPending = true, e.loadCanvasW = 100, e.loadCanvasH = 50;
        e.scaleY = Tween::constant(0);
        CHECK_EQ(imageLoad(e, 0, false).empty, true);
        e.scaleY = Tween::constant(1);  // 0.5 px: floor(0.5 + 0.5) = 1
        CHECK_EQ(imageLoad(e, 0, false).empty, false);
        CHECK_EQ(imageLoad(e, 0, false).height, 1);
    }
    const fs::path dir = fs::temp_directory_path() / ("nyan-loadscale-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"ls.cst", cstFile({{T::Command, "bg 0 $ff0000ff 100 50 0 0"},
                            {T::Command, "bg 0 scale 150% 150%"},
                            {T::Command, "bg 0 blur 2 2"},
                            {T::Input, ""},
                            {T::Command, "bg 0 scale 50% 50%"},
                            {T::Command, "bg 0 blur 7 7"},
                            {T::Input, ""},
                            {T::Command, "bg 0 $ff00ff00 100 50 0 0"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("ls");
        p.tick();
        const auto& bg = p.stage().layer(Layer::Bg);
        auto load = [&] { return bg.count(0) ? imageLoad(bg.at(0), p.frame(), false) : ImageLoad{}; };
        // The frame of the load: the record as its lines leave it.
        CHECK_EQ(load().width, 150);
        CHECK_EQ(load().height, 75);
        CHECK_EQ(load().blurX, int16_t{2});
        // REBELLIONS' second resize after the blur: the resized canvas by the scale again.
        CHECK_EQ(bg.count(0) ? imageLoad(bg.at(0), p.frame(), true).width2 : 0, 225);
        CHECK_EQ(bg.count(0) ? imageLoad(bg.at(0), p.frame(), true).height2 : 0, 113);
        p.tick();
        CHECK_EQ(bg.count(0) ? bg.at(0).loadPending : true, false);
        CHECK_EQ(load().width, 150);
        // On the picture shown: the record only.
        p.revealAll();
        p.advance();
        p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        p.tick();
        CHECK_EQ(bg.count(0) ? bg.at(0).scaleX.value(p.frame()) : 0, 50);
        CHECK_EQ(load().width, 150);
        CHECK_EQ(load().blurX, int16_t{2});
        // The next load takes them.
        p.revealAll();
        p.advance();
        p.tick();
        p.tick();
        CHECK_EQ(load().width, 50);
        CHECK_EQ(load().height, 25);
        CHECK_EQ(load().blurY, int16_t{7});
        // A save loads every picture again from its record.
        auto r = p.capture();
        CHECK_EQ(r.has_value(), true);
        if (r) {
            SaveFile sf;
            sf.resume = *r;
            ScenePlayer q(assets, vars);
            q.load(decodeSave(encodeSave(sf, p.frame()), q.frame()).resume, 0, 0);
            const auto& qbg = q.stage().layer(Layer::Bg);
            CHECK_EQ(qbg.count(0) ? imageLoad(qbg.at(0), q.frame(), false).width : 0, 50);
        }
    }
    fs::remove_all(dir);
    // A scale motion reaches the record (and so a load) only once it has settled.
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"ms.cst", cstFile({{T::Command, "bg 0 $ff0000ff 100 50 0 0"},
                            {T::Input, ""},
                            {T::Command, "bg 0 mscale 10 200 200"},
                            {T::Command, "bg 0 $ff00ff00 100 50 0 0"},
                            {T::Input, ""},
                            {T::Command, "bg 0 $ff0000ff 100 50 0 0"},
                            {T::Input, ""}})},
        {"ck.cst", cstFile({{T::Command, "bg 0 $ff0000ff 100 50 0 0"},
                            {T::Command, "bg 0 scale 150% 150%"},
                            {T::Input, ""},
                            {T::Command, "bg 0 scale 50% 50%"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("ms");
        p.tick();
        const auto& bg = p.stage().layer(Layer::Bg);
        auto load = [&] { return bg.count(0) ? imageLoad(bg.at(0), p.frame(), false) : ImageLoad{}; };
        p.revealAll();
        p.advance();
        p.tick();
        // Loaded in the frame the motion began: the record's 100%.
        CHECK_EQ(load().width, 0);
        for (int i = 0; i < 20; ++i) p.tick();
        CHECK_EQ(load().width, 0);
        p.revealAll();
        p.advance();
        p.tick();
        p.tick();
        CHECK_EQ(load().width, 200);
        CHECK_EQ(load().height, 100);
    }
    {
        // A click before the next tick: its lines come after the load's frame.
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("ck");
        p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        p.revealAll();
        p.advance();
        p.tick();
        const auto& bg = p.stage().layer(Layer::Bg);
        CHECK_EQ(bg.count(0) ? imageLoad(bg.at(0), p.frame(), false).width : 0, 150);
    }
    fs::remove_all(dir);
}

// The engine's blur as it was first written here, one window at a time: the reference blurImage
// must match bit for bit.
void referenceBlurPass(std::vector<uint8_t>& px, int w, int h, int r, bool vertical) {
    if (r <= 0) return;
    r = std::min(r, 255);
    std::vector<uint32_t> weight(2 * static_cast<size_t>(r) + 1);
    for (int d = -r; d <= r; ++d) weight[static_cast<size_t>(d + r)] = static_cast<uint32_t>(((r + 1 - std::abs(d)) * 256 + r / 2) / (r + 1));
    const uint32_t scale = 0x10000u / static_cast<uint32_t>(r + 1);
    const int len = vertical ? h : w, lines = vertical ? w : h;
    std::vector<uint8_t> line(static_cast<size_t>(len + 2 * r) * 4), out(static_cast<size_t>(len) * 4);
    auto at = [&](int l, int i) -> uint8_t* { return &px[(static_cast<size_t>(vertical ? i : l) * w + (vertical ? l : i)) * 4]; };
    auto round24 = [](uint32_t v) { return static_cast<uint8_t>((v >> 24) + ((v >> 23) & 1)); };
    for (int l = 0; l < lines; ++l) {
        for (int i = 0; i < len + 2 * r; ++i) std::memcpy(&line[static_cast<size_t>(i) * 4], at(l, std::clamp(i - r, 0, len - 1)), 4);
        uint32_t n = 0, tr = 0, tg = 0, tb = 0;
        auto add = [&](const uint8_t* p, int sign) {
            if (!p[3]) return;
            n += sign, tr += sign * p[0], tg += sign * p[1], tb += sign * p[2];
        };
        for (int k = 0; k < 2 * r; ++k) add(&line[static_cast<size_t>(k) * 4], 1);
        for (int i = 0; i < len; ++i) {
            const uint8_t* win = &line[static_cast<size_t>(i) * 4];
            add(win + 2 * r * 4, 1);
            if (i > 0) add(win - 4, -1);
            uint8_t* o = &out[static_cast<size_t>(i) * 4];
            if (!n) {
                std::memset(o, 0, 4);
                continue;
            }
            uint32_t ar = tr / n, ag = tg / n, ab = tb / n;
            uint32_t sr = 0, sg = 0, sb = 0, sa = 0;
            for (int k = 0; k <= 2 * r; ++k) {
                const uint8_t* p = win + k * 4;
                uint32_t a = p[3], c0 = ar, c1 = ag, c2 = ab;
                if (a == 255) c0 = p[0], c1 = p[1], c2 = p[2];
                else if (a) c0 = (p[0] * a + ar * (255 - a)) >> 8, c1 = (p[1] * a + ag * (255 - a)) >> 8, c2 = (p[2] * a + ab * (255 - a)) >> 8;
                uint32_t wk = weight[static_cast<size_t>(k)];
                sr += c0 * wk, sg += c1 * wk, sb += c2 * wk, sa += a * wk;
            }
            o[0] = round24(sr * scale), o[1] = round24(sg * scale), o[2] = round24(sb * scale), o[3] = round24(sa * scale);
        }
        for (int i = 0; i < len; ++i) std::memcpy(at(l, i), &out[static_cast<size_t>(i) * 4], 4);
    }
}

void referenceBlur(nyan::cs2::RgbaImage& img, int& offX, int& offY, int canvasW, int canvasH, int rx, int ry) {
    rx = std::clamp(rx, 0, 255), ry = std::clamp(ry, 0, 255);
    const int w = static_cast<int>(img.width), h = static_cast<int>(img.height);
    int left = std::min(rx, offX), top = std::min(ry, offY);
    int right = std::max(0, std::min(rx, canvasW - w - offX)), bottom = std::max(0, std::min(ry, canvasH - h - offY));
    const int nw = w + left + right, nh = h + top + bottom;
    std::vector<uint8_t> px(static_cast<size_t>(nw) * nh * 4, 0);
    for (int y = 0; y < h; ++y) {
        std::memcpy(&px[(static_cast<size_t>(y + top) * nw + left) * 4], &img.pixels[static_cast<size_t>(y) * w * 4], static_cast<size_t>(w) * 4);
    }
    referenceBlurPass(px, nw, nh, rx, false);
    referenceBlurPass(px, nw, nh, ry, true);
    img.pixels.assign(px.begin(), px.end());
    img.width = static_cast<uint32_t>(nw), img.height = static_cast<uint32_t>(nh);
    offX -= left, offY -= top;
}

// The engine's stretch as it was first written here, one pixel at a time: stretchImage's
// bilinear (by columns worked out once, rows split between threads) must match it bit for bit.
nyan::cs2::RgbaImage referenceBilinear(const nyan::cs2::RgbaImage& s, uint32_t w, uint32_t h) {
    nyan::cs2::RgbaImage d;
    d.width = w, d.height = h;
    d.pixels.assign(static_cast<size_t>(w) * h * 4, 0);
    const int32_t sw = static_cast<int32_t>(s.width), sh = static_cast<int32_t>(s.height);
    const int32_t stepX = (sw << 15) / static_cast<int32_t>(w), stepY = (sh << 15) / static_cast<int32_t>(h);
    auto at = [&](int32_t x, int32_t y) { return &s.pixels[(static_cast<size_t>(y) * s.width + static_cast<size_t>(x)) * 4]; };
    for (uint32_t dy = 0; dy < h; ++dy) {
        const int32_t sy = static_cast<int32_t>(dy) * stepY, y = sy >> 15;
        if (y >= sh) continue;
        for (uint32_t dx = 0; dx < w; ++dx) {
            const int32_t sx = static_cast<int32_t>(dx) * stepX, x = sx >> 15;
            if (x >= sw) continue;
            const uint8_t* p00 = at(x, y);
            const uint8_t* p10 = x < sw - 1 ? at(x + 1, y) : p00;
            const uint8_t *p01 = p00, *p11 = p00;
            if (y < sh - 1) {
                p01 = at(x, y + 1);
                p11 = x < sw - 1 ? at(x + 1, y + 1) : p00;
            }
            const int32_t alpha = p00[3] + p10[3] + p01[3] + p11[3];
            if (alpha == 0) continue;
            const int32_t fx = sx & 0x7fff, fy = sy & 0x7fff;
            const int32_t w00 = ((0x8000 - fy) * (0x8000 - fx)) >> 15, w10 = ((0x8000 - fy) * fx) >> 15;
            const int32_t w01 = ((0x8000 - fx) * fy) >> 15, w11 = (fy * fx) >> 15;
            uint8_t* o = &d.pixels[(static_cast<size_t>(dy) * w + dx) * 4];
            for (int c = 0; c < 4; ++c) o[c] = static_cast<uint8_t>((p00[c] * w00 + p10[c] * w10 + p01[c] * w01 + p11[c] * w11) >> 15);
            if (alpha == 4 * 255) o[3] = 255;
        }
    }
    return d;
}

void testStretchMatchesReference() {
    using namespace nyan::cs2;
    uint64_t seed = 0x2545f4914f6cdd1dull;
    auto rnd = [&](uint32_t n) {
        seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
        return static_cast<uint32_t>(seed % n);
    };
    int mismatches = 0, cases = 0;
    for (int i = 0; i < 1500; ++i) {
        const bool big = i % 100 == 0;
        RgbaImage s;
        s.width = 1 + rnd(big ? 600 : 40), s.height = 1 + rnd(big ? 400 : 40);
        s.pixels.resize(static_cast<size_t>(s.width) * s.height * 4);
        const int kind = static_cast<int>(rnd(3));
        for (size_t k = 0; k < s.pixels.size(); ++k) {
            s.pixels[k] = static_cast<uint8_t>(rnd(256));
            if (k % 4 == 3 && kind == 0) s.pixels[k] = 255;
            if (k % 4 == 3 && kind == 1) s.pixels[k] = rnd(2) ? 255 : 0;
        }
        // Growing on either axis or shrinking by up to 4 times (the bilinear range).
        auto side = [&](uint32_t v) { return std::max(1u, (v + 3) / 4 + rnd(v * 3)); };
        const uint32_t w = side(s.width), h = side(s.height);
        if (w * 4 < s.width || h * 4 < s.height || (w >= s.width && h >= s.height && w == s.width && h == s.height)) continue;
        // A buffer given back first, so the stretch's reused (unspecified) memory is covered.
        if (big) recyclePixels(nyan::Bytes(std::max<size_t>(static_cast<size_t>(w) * h * 4, size_t{8} << 20), 0xAB));
        ++cases;
        if (stretchImage(s, w, h, false).pixels != referenceBilinear(s, w, h).pixels) ++mismatches;
    }
    CHECK_EQ(cases > 1000, true);
    CHECK_EQ(mismatches, 0);
}

// blurImage's running sums give the reference's pixels exactly: every radius 1..255 on small
// pictures and many random pictures (opaque, clear and opaque in blocks, see-through), sizes,
// offsets and radii, some large enough to be split between threads.
void testBlurMatchesReference() {
    using namespace nyan::cs2;
    uint64_t seed = 0x9e3779b97f4a7c15ull;
    auto rnd = [&](uint32_t n) {
        seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
        return static_cast<uint32_t>(seed % n);
    };
    int mismatches = 0, cases = 0;
    auto check = [&](int w, int h, int alphaKind, int ox, int oy, int cw, int ch, int rx, int ry) {
        RgbaImage img;
        img.width = static_cast<uint32_t>(w), img.height = static_cast<uint32_t>(h);
        img.pixels.resize(static_cast<size_t>(w) * h * 4);
        const int bx = 1 + static_cast<int>(rnd(8)), by = 1 + static_cast<int>(rnd(8));
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                uint8_t* p = &img.pixels[(static_cast<size_t>(y) * w + x) * 4];
                for (int c = 0; c < 3; ++c) p[c] = static_cast<uint8_t>(rnd(256));
                switch (alphaKind) {
                case 0: p[3] = 255; break;
                case 1: p[3] = ((x / bx + y / by) & 1) ? 255 : 0; break;
                case 2: p[3] = static_cast<uint8_t>(rnd(256)); break;
                case 3: p[3] = rnd(40) == 0 ? static_cast<uint8_t>(rnd(256)) : 255; break;
                default: p[3] = rnd(3) == 0 ? 0 : (rnd(30) == 0 ? static_cast<uint8_t>(1 + rnd(254)) : 255); break;
                }
            }
        }
        RgbaImage a = img, b = img;
        int ax = ox, ay = oy, bxo = ox, byo = oy;
        referenceBlur(a, ax, ay, cw, ch, rx, ry);
        blurImage(b, bxo, byo, cw, ch, rx, ry);
        ++cases;
        if (a.width != b.width || a.height != b.height || a.pixels != b.pixels || ax != bxo || ay != byo) ++mismatches;
    };
    for (int r = 1; r <= 255; ++r) check(7 + static_cast<int>(rnd(30)), 5 + static_cast<int>(rnd(20)), r % 5, 0, 0, 0, 0, r, 256 - r);
    for (int i = 0; i < 3000; ++i) {
        const int w = 1 + static_cast<int>(rnd(48)), h = 1 + static_cast<int>(rnd(48));
        const int ox = static_cast<int>(rnd(12)), oy = static_cast<int>(rnd(12));
        const int cw = w + ox + static_cast<int>(rnd(12)), ch = h + oy + static_cast<int>(rnd(12));
        const int rx = rnd(4) == 0 ? 0 : static_cast<int>(rnd(i % 10 == 0 ? 300 : 24));
        const int ry = rnd(4) == 0 ? 0 : static_cast<int>(rnd(i % 10 == 1 ? 300 : 24));
        check(w, h, static_cast<int>(rnd(5)), ox, oy, cw, ch, rx, ry);
    }
    for (int i = 0; i < 10; ++i) check(500 + static_cast<int>(rnd(300)), 300 + static_cast<int>(rnd(200)), i % 5, 5, 5, 1000, 800, 1 + static_cast<int>(rnd(12)), 1 + static_cast<int>(rnd(12)));
    CHECK_EQ(cases, 3265);
    CHECK_EQ(mismatches, 0);
}

// Image slot commands as every sscript runs them: `<slot> <n> 0 ...` loads a picture named "0",
// which no game has, so the picture goes and the slot's properties stay; `blur` with one number
// blurs across only; and the motion groups come through a save.
void testImageSlotLoads() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-slots-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"zl.cst", cstFile({{T::Command, "bg 0 $ff0000ff 10 10 0 0"},
                            {T::Command, "bg 0 blur 5 5"},
                            {T::Command, "bg 0 blend 100"},
                            {T::Command, "bg 0 0 0 0"},
                            {T::Command, "eg 1 blur 3"},
                            {T::Command, "eg 2 blur 4 6"},
                            {T::Command, "cg 2 $ff00ff00 10 10 0 0"},
                            {T::Command, "cg 2 pos 30 40"},
                            {T::Command, "cg 2 0"},
                            {T::Command, "fg 3 $ff00ff00 10 10 0 0"},
                            {T::Command, "fg 3 blur 2 2"},
                            {T::Command, "fg 3"},
                            {T::Input, ""},
                            {T::Command, "bg 0 0xff00ff00"},
                            {T::Input, ""}})},
        {"mg.cst", cstFile({{T::Command, "cg 0 $ff0000ff 10 10 0 0"},
                            {T::Command, "cg 0 m2shake 300 1 5 0 0"},
                            {T::Command, "cg 0 m2fade 300 255 0"},
                            {T::Command, "cg 1 $ff0000ff 10 10 0 0"},
                            {T::Command, "cg 1 shake 300 1 5 0 0"},
                            {T::Input, ""},
                            {T::Input, ""},
                            {T::Command, "cg 0 $ff00ff00 10 10 0 0"},
                            {T::Input, ""}})},
        {"pic.hg3", std::string("x")},
        {"an.cst", cstFile({{T::Command, "bg 0 pic 0 0"},
                            {T::Input, ""},
                            {T::Command, "bg 0 0 0 0"},
                            {T::Input, ""},
                            {T::Command, "bg 0 pic 0 0"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;

        // A load of "0" takes the picture's ANM scripts with it: the same picture loaded after it
        // starts its own.
        ScenePlayer n(assets, vars);
        n.start("an");
        n.tick();
        const auto& nbg = n.stage().layer(Layer::Bg);
        const std::shared_ptr<StageAnm> first = nbg.count(0) ? nbg.at(0).anm : nullptr;
        CHECK_EQ(first != nullptr, true);
        for (int k = 0; k < 2; ++k) {
            n.revealAll();
            n.advance();
            n.tick();
            CHECK_EQ(n.state(), ScenePlayer::State::Input);
            CHECK_EQ(nbg.count(0) ? nbg.at(0).parts.size() : size_t{9}, k == 0 ? size_t{0} : size_t{1});
        }
        CHECK_EQ(nbg.count(0) && nbg.at(0).anm && nbg.at(0).anm != first, true);

        ScenePlayer p(assets, vars);
        std::string logged;
        p.log = [&](const std::string& s) { logged += s + "\n"; };
        p.start("zl");
        p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        const auto& bg = p.stage().layer(Layer::Bg);
        CHECK_EQ(bg.count(0), size_t{1});
        if (bg.count(0)) {
            // The colour is gone; its blur and opacity wait for the next picture; the load's
            // coordinates place the slot.
            const StageImage& b = bg.at(0);
            CHECK_EQ(b.solid, false);
            CHECK_EQ(b.parts.empty(), true);
            CHECK_EQ(b.blurX, int16_t{5});
            CHECK_EQ(b.blurY, int16_t{5});
            CHECK_EQ(b.alpha.value(p.frame()), 100);
            CHECK_EQ(b.x.value(p.frame()), 0);
        }
        CHECK_EQ(logged.find("0.hg3"), std::string::npos);  // not reported as a missing file
        const auto& eg = p.stage().layer(Layer::Eg);
        CHECK_EQ(eg.count(1) ? eg.at(1).blurX : int16_t{-1}, int16_t{3});
        CHECK_EQ(eg.count(1) ? eg.at(1).blurY : int16_t{-1}, int16_t{0});
        CHECK_EQ(eg.count(2) ? eg.at(2).blurY : int16_t{-1}, int16_t{6});
        // Without coordinates the slot stays where it was.
        const auto& cg = p.stage().layer(Layer::Cg);
        CHECK_EQ(cg.count(2) ? cg.at(2).x.value(p.frame()) : -1, 30);
        CHECK_EQ(cg.count(2) ? cg.at(2).solid : true, false);
        CHECK_EQ(p.stage().layer(Layer::Fg).count(3), size_t{0});  // a bare slot number clears
        p.revealAll();
        p.advance();
        p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        CHECK_EQ(bg.count(0) ? bg.at(0).solid : false, true);  // the next picture, still blurred
        CHECK_EQ(bg.count(0) ? bg.at(0).blurX : int16_t{-1}, int16_t{5});

        // Saved and loaded at an input, an m2* one-shot (group 1) runs on through the next advance,
        // which ends the classic one (group 0); the next image load stops it.
        ScenePlayer a(assets, vars);
        a.start("mg");
        a.tick();
        CHECK_EQ(a.state(), ScenePlayer::State::Input);
        auto r = a.capture();
        CHECK_EQ(r.has_value(), true);
        if (r) {
            SaveFile f;
            f.resume = *r;
            ScenePlayer q(assets, vars);
            for (int i = 0; i < 5; ++i) q.tick();
            q.load(decodeSave(encodeSave(f, a.frame()), q.frame()).resume, 0, 0);
            q.tick();
            CHECK_EQ(q.state(), ScenePlayer::State::Input);
            q.revealAll();
            q.advance();
            q.tick();
            CHECK_EQ(q.state(), ScenePlayer::State::Input);
            const auto& qcg = q.stage().layer(Layer::Cg);
            CHECK_EQ(qcg.count(0) ? qcg.at(0).motions.size() : size_t{0}, size_t{1});
            CHECK_EQ(qcg.count(0) ? qcg.at(0).alpha.done(q.frame()) : true, false);
            CHECK_EQ(qcg.count(1) ? qcg.at(1).motions.size() : size_t{1}, size_t{0});
            q.revealAll();
            q.advance();
            q.tick();
            CHECK_EQ(qcg.count(0) ? qcg.at(0).motions.size() : size_t{1}, size_t{0});
        }
    }
    fs::remove_all(dir);
}

// The counter for sounds without a channel and the channels' `vol` levels (sscript's sound command,
// its advance, its load and its line runner).
void testSoundChannels() {
    using namespace nyan::cs2;
    using T = CstLineType;
    using K = MediaCommand::Kind;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-sounds-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"va.ogg", std::string("x")},
        {"vb.ogg", std::string("x")},
        {"sa.ogg", std::string("x")},
        {"ba.ogg", std::string("x")},
        {"bb.ogg", std::string("x")},
        {"sn.cst", cstFile({{T::Command, "pcm va"},
                            {T::Command, "se 4 sa"},
                            {T::Command, "se sa"},
                            {T::Command, "pcm 5 vb"},
                            {T::Command, "pcm vmissing"},
                            {T::Command, "pcm va"},
                            {T::Command, "pcm 8 vb"},
                            {T::Command, "pcm va"},
                            {T::Command, "pcm vb"},
                            {T::Message, "One"},
                            {T::Input, ""},
                            {T::Command, "pcm vb"},
                            {T::Command, "pcm 0 vol 50"},
                            {T::Command, "pcm 0 va"},
                            {T::Command, "bgm 0 vol 40"},
                            {T::Command, "bgm 0 ba"},
                            {T::Command, "se 1 vol 30"},
                            {T::Command, "se 1 loop sa"},
                            {T::Command, "se 2 vol 20"},
                            {T::Command, "se 2 sa"},
                            {T::Command, "wait 1"},
                            {T::Command, "se sa"},
                            {T::Command, "pcm 0 va"},
                            {T::Command, "bgm 0 bb"},
                            {T::Command, "se 2 sa"},
                            {T::Command, "wait 1"},
                            {T::Command, "se 1 sa"},
                            {T::Command, "bgm 0"},
                            {T::Command, "wait 1"},
                            {T::Command, "bgm 0 ba"},
                            {T::Message, "Two"},
                            {T::Input, ""}})},
        {"ch.cst", cstFile({{T::Command, "pcm va"},
                            {T::Command, "pcm vb"},
                            {T::Command, "fselect scr 0"},
                            {T::Command, "1 ca First"},
                            {T::Command, "2 ca Second"}})},
        {"ca.cst", cstFile({{T::Command, "pcm va"}, {T::Message, "After"}, {T::Input, ""}})},
        {"fd.cst", cstFile({{T::Command, "se 0 vol 0"},
                            {T::Command, "se 0 loop sa"},
                            {T::Command, "se 0 fade 30 0 30"},
                            {T::Command, "bgm 0 ba"},
                            {T::Command, "bgm 0 vol 60"},
                            {T::Command, "pcm 0 vol 40"},
                            {T::Command, "pcm va"},
                            {T::Message, "One"},
                            {T::Input, ""},
                            {T::Command, "se 0 loop sa"},
                            {T::Message, "Two"},
                            {T::Input, ""},
                            {T::Command, "se 0 sa"},
                            {T::Command, "bgm 0 bb"},
                            {T::Message, "Three"},
                            {T::Input, ""}})},
        {"vf.cst", cstFile({{T::Command, "se 3 vol 20"},
                            {T::Command, "se 3 loop sa"},
                            {T::Command, "se 3 fade 50 10 70"},
                            {T::Message, "One"},
                            {T::Input, ""},
                            {T::Command, "se 3 vol 45"},
                            {T::Message, "Two"},
                            {T::Input, ""},
                            {T::Command, "se 3 loop sa"},
                            {T::Message, "Three"},
                            {T::Input, ""}})},
        {"ps.cst", cstFile({{T::Command, "se 1 loop sa"},
                            {T::Command, "se 1 pos -80"},
                            {T::Command, "se 1 move 200 40"},
                            {T::Message, "One"},
                            {T::Input, ""},
                            {T::Command, "se 1 move 300 100"},
                            {T::Command, "se 1 pause"},
                            {T::Message, "Two"},
                            {T::Input, ""},
                            {T::Command, "se 1 replay"},
                            {T::Command, "se 1 pos 20"},
                            {T::Command, "se 2 pos -60"},
                            {T::Message, "Three"},
                            {T::Input, ""},
                            {T::Command, "se pos"},
                            {T::Command, "se 3 move"},
                            {T::Message, "Four"},
                            {T::Input, ""}})},
        {"sf.cst", cstFile({{T::Command, "bgm 0 ba"},
                            {T::Command, "bgm 0 vol 60"},
                            {T::Message, "One"},
                            {T::Input, ""},
                            {T::Command, "bgm 0 bb"},
                            {T::Message, "Two"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        auto plays = [](const std::vector<MediaCommand>& media) {
            std::string out;
            for (const auto& m : media) {
                if (m.kind != K::PlayBgm && m.kind != K::PlaySe && m.kind != K::PlayVoice) continue;
                out += std::string(m.kind == K::PlayBgm ? "b" : m.kind == K::PlaySe ? "s" : "p") + std::to_string(m.channel) + ":" +
                       std::to_string(m.volume) + " ";
            }
            return out;
        };
        for (const bool older : {false, true}) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setOlderSoundCommand(older);
            p.start("sn");
            p.tick();
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            // One counter for the three kinds. A given channel moves it only for a voice, to the
            // channel after it (`pcm 8` sends the next one to 9, from where it goes back to 0); the
            // missing voice takes channel 6 without playing.
            CHECK_EQ(plays(p.takeMedia()), std::string("p0:100 s4:100 s1:100 p5:100 p7:100 p8:100 p9:100 p0:100 "));
            p.revealAll();
            p.advance();
            // The advance sets the counter back to 0; a `vol` level holds for the sounds of its batch.
            CHECK_EQ(plays(p.takeMedia()), std::string("p0:100 p0:50 b0:40 s1:30 s2:20 "));
            // After a wait the levels are gone: the sscripts before 2.6.1.72 drop every one at each
            // batch; in the later ones each start's own motion has lowered its channel's flag at the
            // frame's update (the line runner would keep a looping channel's). The wait leaves the
            // counter: `se sa` takes SE channel 1 and ends its loop.
            p.tick();
            CHECK_EQ(plays(p.takeMedia()), std::string("s1:100 p0:100 b0:100 s2:100 "));
            p.tick();
            CHECK_EQ(plays(p.takeMedia()), std::string("s1:100 "));
            // A stopped BGM channel loses its level too.
            p.tick();
            CHECK_EQ(plays(p.takeMedia()), std::string("b0:100 "));
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
        }
        // A choice keeps the counter; a load (its jump, state 2) sets it back to 0, and so does the
        // return to the Previous Option (state 25: Game::returnToLastChoice restores the choice).
        for (const int how : {0, 1, 2}) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("ch");
            p.tick();
            CHECK_EQ(p.state(), ScenePlayer::State::Choice);
            CHECK_EQ(plays(p.takeMedia()), std::string("p0:100 p1:100 "));
            if (how == 1) {
                auto r = p.capture();
                CHECK_EQ(r.has_value(), true);
                p.load(*r, 512, 1024);
                // The step the save waits in runs again, from the counter's 0.
                CHECK_EQ(plays(p.takeMedia()), std::string("p0:100 p1:100 "));
            }
            p.choose(0);
            CHECK_EQ(plays(p.takeMedia()), std::string("p2:100 "));
            if (how == 2) {
                p.tick();
                CHECK_EQ(p.lastChoice().has_value(), true);
                const ScenePlayer::Resume r = *p.lastChoice();
                p.returnTo(r, 512, 1024);
                CHECK_EQ(p.state(), ScenePlayer::State::Choice);
                CHECK_EQ(plays(p.takeMedia()), std::string("p0:100 p1:100 "));
                p.choose(0);
                CHECK_EQ(plays(p.takeMedia()), std::string("p2:100 "));
            }
        }
        // The end of a channel's motions drops its `vol` level in the newer sscripts: `vol` and a
        // start are instant motions over at their frame's sound update (the BGM and the voice here:
        // their next sounds start at 100); `fade` is over when its frames are. A `loop` before then
        // drops the fade without writing it back: the new sound takes the level stored before the
        // fade (the `vol` 0), and its own motion lowers the flag at its update, so the next sound
        // is at 100. The older sscripts keep a level to the next batch of lines (their `fade` does
        // not set it).
        for (const bool older : {false, true}) {
            for (const bool early : {false, true}) {
                VarStore vars;
                ScenePlayer p(assets, vars);
                p.setOlderSoundCommand(older);
                p.start("fd");
                p.tick();
                CHECK_EQ(p.state(), ScenePlayer::State::Input);
                CHECK_EQ(plays(p.takeMedia()), std::string("s0:0 b0:100 p0:40 "));
                p.tick();
                CHECK_EQ(p.channelLevel(0, 0), older ? 60 : 100);
                CHECK_EQ(p.channelLevel(2, 0), older ? 40 : 100);
                CHECK_EQ(p.channelLevel(1, 0), 0);  // the fade runs on
                for (int i = 0; i < (early ? 5 : 40); ++i) p.tick();
                // Fruit's update writes the fade's end back (0x0677d2) and keeps the flag to the batch.
                CHECK_EQ(p.channelLevel(1, 0), early ? 0 : older ? 30 : 100);
                p.revealAll();
                p.advance();
                CHECK_EQ(plays(p.takeMedia()), std::string(early && !older ? "s0:0 " : "s0:100 "));
                for (int i = 0; i < 40; ++i) p.tick();
                p.revealAll();
                p.advance();
                CHECK_EQ(plays(p.takeMedia()), std::string("s0:100 b0:100 "));
            }
        }
        // `pos` and `move` are sub-commands of their own (Happiness 2's sscript 0x058a4d / 0x05a494,
        // the same in every sscript). Both are motions and `move` starts from the record's stored
        // position, so the `move` of the `pos`'s frame starts from the centre the `loop` left and,
        // made last, has the last word: 0 -> 40. Once it is over its end is stored; the next `move`
        // reads the pan off it (100 atan2(|x|, |z|) / 1.5708: 26 at pan 40) and goes on to 100;
        // `pause` / `replay` leave the position alone; `se pos` centres every SE channel.
        {
            VarStore vars;
            ScenePlayer p(assets, vars);
            std::map<int32_t, std::vector<int32_t>> pans;
            auto collect = [&](int frames) {
                for (int i = 0; i < frames; ++i) {
                    p.tick();
                    for (const auto& m : p.takeMedia())
                        if (m.kind == K::SePan) pans[m.channel].push_back(m.volume);
                }
            };
            p.start("ps");
            collect(1);
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            collect(260);
            CHECK_EQ(pans[1].empty(), false);
            CHECK_EQ(std::count(pans[1].begin(), pans[1].end(), -80), 0);
            CHECK_EQ(pans[1].front() >= 0 && pans[1].front() <= 1, true);
            CHECK_EQ(pans[1].back() >= 39 && pans[1].back() <= 40, true);
            pans.clear();
            p.revealAll();
            p.advance();
            p.takeMedia();
            collect(2);
            CHECK_EQ(pans[1].size(), size_t(1));
            CHECK_EQ(pans[1].front() >= 25 && pans[1].front() <= 27, true);
            collect(400);
            CHECK_EQ(pans[1].back(), 100);
            pans.clear();
            p.revealAll();
            p.advance();
            p.takeMedia();
            collect(3);
            CHECK_EQ(pans[1].size(), size_t(1));
            CHECK_EQ(pans[1].front() >= 19 && pans[1].front() <= 20, true);
            CHECK_EQ(pans[2].size(), size_t(1));
            CHECK_EQ(pans[2].front() >= -60 && pans[2].front() <= -59, true);
            pans.clear();
            p.revealAll();
            p.advance();
            p.takeMedia();
            collect(40);
            CHECK_EQ(pans[1].size(), size_t(1));
            CHECK_EQ(pans[1].front(), 0);
            CHECK_EQ(pans[2].size(), size_t(1));
            CHECK_EQ(pans[2].front(), 0);
            CHECK_EQ(pans[3].empty(), true);  // `move` with no numbers: to pan 0, where it is
        }
        // A `vol` during a `fade`: its pColor, made last, has the last word while the fade runs on and
        // holds the flag; a save then keeps the flag at the level the last level motion ends at
        // (the `vol`'s), and a `loop` before the fade is over starts at the stored `vol` level.
        // Without the `vol` the save keeps the fade's end level.
        for (const bool withVol : {false, true}) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("vf");
            p.tick();
            CHECK_EQ(plays(p.takeMedia()), std::string("s3:20 "));
            CHECK_EQ(p.channelLevel(1, 3), 20);
            if (!withVol) {
                auto r = p.capture();
                CHECK_EQ(r.has_value(), true);
                CHECK_EQ((r->channelVolume[{1, 3}]), 70);
                continue;
            }
            for (int i = 0; i < 5; ++i) p.tick();
            p.revealAll();
            p.advance();
            p.takeMedia();
            p.tick();
            CHECK_EQ(p.channelLevel(1, 3), 45);
            auto r = p.capture();
            CHECK_EQ(r.has_value(), true);
            CHECK_EQ((r->channelVolume[{1, 3}]), 45);
            p.revealAll();
            p.advance();
            CHECK_EQ(plays(p.takeMedia()), std::string("s3:45 "));
        }
        // An advance in the frame of the last batch still comes after that frame's sound update.
        {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("sf");
            p.tick();
            CHECK_EQ(plays(p.takeMedia()), std::string("b0:100 "));
            p.revealAll();
            p.advance();
            CHECK_EQ(plays(p.takeMedia()), std::string("b0:100 "));
        }
    }
    fs::remove_all(dir);
}

// The sound records' start delay (+240), what a save keeps of a loop (its position and delay; the
// load starts it again from the top) and `end`'s fade-out.
void testSoundDelayAndSave() {
    using namespace nyan::cs2;
    using T = CstLineType;
    using K = MediaCommand::Kind;
    namespace fs = std::filesystem;
    // The mixer plays the delay as silence first.
    {
        nyan::audio::Mixer mixer(8000);
        mixer.play(nyan::audio::Mixer::Bus::Se, 0, toneOgg(), false, 0, 1.0f, 0, 50);
        std::vector<float> out(2 * 1200);
        mixer.render(out.data(), 1200);
        float before = 0, after = 0;
        for (size_t i = 0; i < 400; ++i) before = std::max(before, std::fabs(out[i * 2]));
        for (size_t i = 400; i < 1200; ++i) after = std::max(after, std::fabs(out[i * 2]));
        CHECK_EQ(before, 0.0f);
        CHECK_EQ(after > 0.1f, true);
        nyan::audio::Mixer plain(8000);
        plain.play(nyan::audio::Mixer::Bus::Se, 0, toneOgg(), false, 0, 1.0f);
        plain.render(out.data(), 400);
        float first = 0;
        for (size_t i = 0; i < 400; ++i) first = std::max(first, std::fabs(out[i * 2]));
        CHECK_EQ(first > 0.1f, true);
        // A gain that stands alone leaves the bus's volume out.
        const auto loudest = [&](bool alone) {
            nyan::audio::Mixer m(8000);
            m.play(nyan::audio::Mixer::Bus::Se, 0, toneOgg(), false, 0, 1.0f);
            m.setBusVolume(nyan::audio::Mixer::Bus::Se, 0.0f);
            m.setGain(nyan::audio::Mixer::Bus::Se, 0, 1.0f, 0, alone);
            m.render(out.data(), 400);
            float top = 0;
            for (size_t i = 0; i < 400; ++i) top = std::max(top, std::fabs(out[i * 2]));
            return top;
        };
        CHECK_EQ(loudest(false), 0.0f);
        CHECK_EQ(loudest(true) > 0.1f, true);
    }
    const fs::path dir = fs::temp_directory_path() / ("nyan-sounddelay-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const nyan::Bytes toneBytes = toneOgg();
    const std::string tone(toneBytes.begin(), toneBytes.end());
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"va.ogg", std::string("x")},
        {"sa.ogg", std::string("x")},
        {"ba.ogg", std::string("x")},
        {"ta.ogg", tone},
        {"tv.ogg", tone},
        {"dl.cst", cstFile({{T::Command, "bgm 0 ba 0 60"},
                            {T::Command, "se 2 sa -20 30"},
                            {T::Command, "pcm 1 va 0 45"},
                            {T::Command, "se 3 sa"},
                            {T::Command, "se 4 loop sa 0 60"},
                            {T::Message, "One"},
                            {T::Input, ""}})},
        {"os.cst", cstFile({{T::Command, "se 2 ta -60"},
                            {T::Command, "se 3 loop sa"},
                            {T::Command, "se 4 ta"},
                            {T::Command, "se 4 end"},
                            {T::Command, "se 5 ta"},
                            {T::Command, "se 6 sa"},
                            {T::Command, "se 5"},
                            {T::Command, "pcm 1 tv"},
                            {T::Input, ""},
                            {T::Message, "One"},
                            {T::Input, ""},
                            {T::Message, "Two"},
                            {T::Input, ""}})},
        {"sv.cst", cstFile({{T::Command, "bgm 0 ba -50 60"},
                            {T::Command, "se 4 loop sa"},
                            {T::Command, "se 4 pos 30"},
                            {T::Command, "se 4 move 100 -40"},
                            {T::Command, "se 5 loop sa"},
                            {T::Command, "se 6 sa"},
                            {T::Input, ""},
                            {T::Message, "One"},
                            {T::Input, ""},
                            {T::Command, "bgm 0 end"},
                            {T::Command, "se 4 end 90"},
                            {T::Command, "se end 60"},
                            {T::Command, "se 5 end 0"},
                            {T::Message, "Two"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        auto delays = [](const std::vector<MediaCommand>& media) {
            std::string out;
            for (const auto& m : media) {
                if (m.kind != K::PlayBgm && m.kind != K::PlaySe && m.kind != K::PlayVoice) continue;
                out += std::string(m.kind == K::PlayBgm ? "b" : m.kind == K::PlaySe ? "s" : "p") + std::to_string(m.channel) + ":" +
                       std::to_string(m.delayFrames) + " ";
            }
            return out;
        };
        // The second number after the name is the delay in the newer sscripts (a `loop` has none);
        // Fruit's reads the numbers as the position.
        for (const bool older : {false, true}) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setOlderSoundCommand(older);
            p.start("dl");
            p.tick();
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            CHECK_EQ(delays(p.takeMedia()), std::string(older ? "b0:0 s2:0 p1:0 s3:0 s4:0 " : "b0:60 s2:30 p1:45 s3:0 s4:0 "));
        }
        // A save keeps the loops' positions (a running `move` at its end) and delays; the load
        // stops the scene's music at once and starts the loops again from the top.
        {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("sv");
            p.tick();
            p.advance();
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            p.takeMedia();
            auto r = p.capture();
            CHECK_EQ(r.has_value(), true);
            if (!r) return;
            CHECK_EQ(r->bgm.size(), size_t(1));
            CHECK_EQ(r->se.size(), size_t(2));  // the loops, not the one-shot on 6
            CHECK_EQ((r->soundDelay[{0, 0}]), 60);
            CHECK_EQ(r->soundDelay.count({1, 4}), size_t(0));
            CHECK_EQ(std::fabs(r->soundPosition[{0, 0}][0] + 0.5f) < 1e-4f, true);
            CHECK_EQ(std::fabs(r->soundPosition[{1, 4}][0] + 0.4f) < 1e-4f, true);
            CHECK_EQ(r->soundPosition.count({1, 5}), size_t(1));  // centred, kept as it is
            SaveFile f;
            f.resume = *r;
            SaveFile d = decodeSave(encodeSave(f, p.frame()), 5);
            CHECK_EQ((d.resume.soundDelay[{0, 0}]), 60);
            CHECK_EQ(std::fabs(d.resume.soundPosition[{1, 4}][0] + 0.4f) < 1e-4f, true);
            VarStore vars2;
            ScenePlayer q(assets, vars2);
            q.load(d.resume, 0, 0);
            std::string stops;
            std::string plays;
            for (const auto& m : q.takeMedia()) {
                if (m.kind == K::StopBgm) stops += std::to_string(m.channel) + ":" + std::to_string(m.fadeFrames) + " ";
                if (m.kind == K::PlayBgm || m.kind == K::PlaySe)
                    plays += std::string(m.kind == K::PlayBgm ? "b" : "s") + std::to_string(m.channel) + ":" + std::to_string(m.delayFrames) +
                             (m.loop ? "L " : " ");
            }
            CHECK_EQ(stops, std::string("-1:30 0:0 1:0 -1:30 0:0 1:0 "));  // the load's, then the restore's
            CHECK_EQ(plays, std::string("s4:0L s5:0L b0:60L "));
            std::map<std::pair<int, int32_t>, int32_t> pans;
            q.tick();
            for (const auto& m : q.takeMedia()) {
                if (m.kind == K::BgmPan) pans[{0, m.channel}] = m.volume;
                if (m.kind == K::SePan) pans[{1, m.channel}] = m.volume;
            }
            CHECK_EQ((pans[{0, 0}]), -50);
            CHECK_EQ((pans[{1, 4}]) >= -40 && (pans[{1, 4}]) <= -39, true);  // truncated, as `move` sends it
            CHECK_EQ((pans.count({1, 5})), size_t(1));
            CHECK_EQ((pans[{1, 5}]), 0);
            // `end`: the channel fades out over its frames (30 without), the line does not wait,
            // without a channel nothing happens; a save made during the fade-out has no such loop.
            p.revealAll();
            p.advance();
            std::string ends;
            for (const auto& m : p.takeMedia())
                if (m.kind == K::StopBgm || m.kind == K::StopSe)
                    ends += std::string(m.kind == K::StopBgm ? "b" : "s") + std::to_string(m.channel) + ":" + std::to_string(m.fadeFrames) + " ";
            CHECK_EQ(ends, std::string("b0:30 s4:90 s5:0 "));
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            auto r2 = p.capture();
            CHECK_EQ(r2.has_value(), true);
            if (r2) {
                CHECK_EQ(r2->bgm.empty(), true);
                CHECK_EQ(r2->se.empty(), true);
                CHECK_EQ(r2->soundPosition.empty(), true);
            }
        }
        // The sscripts before 2.6.1.72 start every SE and voice record that still has a name again at
        // a load, a sound played once too, while it plays: a stop, `end`, a later sound on the channel,
        // the advance with contvoice off and the sound's end empty it (`sa`, one byte, plays for no
        // time).
        for (const bool older : {false, true}) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setOlderSoundCommand(older);
            p.start("os");
            p.tick();
            p.advance();
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            p.takeMedia();
            auto r = p.capture();
            CHECK_EQ(r.has_value(), true);
            if (!r) return;
            CHECK_EQ(r->se.size(), size_t(1));
            if (!older) {
                CHECK_EQ(r->onceSounds.empty(), true);
                continue;
            }
            CHECK_EQ(r->onceSounds.size(), size_t(2));
            CHECK_EQ((r->onceSounds[{1, 2}]), std::string("ta"));
            CHECK_EQ((r->onceSounds[{2, 1}]), std::string("tv"));
            SaveFile f;
            f.resume = *r;
            SaveFile d = decodeSave(encodeSave(f, p.frame()), 5);
            CHECK_EQ(d.resume.onceSounds == r->onceSounds, true);
            VarStore vars2;
            ScenePlayer q(assets, vars2);
            q.setOlderSoundCommand(true);
            q.load(d.resume, 0, 0);
            std::string plays;
            for (const auto& m : q.takeMedia()) {
                if (m.kind == K::PlaySe || m.kind == K::PlayVoice)
                    plays += std::string(m.kind == K::PlaySe ? "s" : "p") + std::to_string(m.channel) + (m.loop ? "L " : " ");
            }
            CHECK_EQ(plays, std::string("s3L s2 p1 "));
            // Where it stood: the pan of the start.
            int32_t pan = 0;
            q.tick();
            for (const auto& m : q.takeMedia())
                if (m.kind == K::SePan && m.channel == 2) pan = m.volume;
            CHECK_EQ(pan >= -60 && pan <= -59, true);  // truncated
            p.setContVoice(false);
            p.revealAll();
            p.advance();
            auto r3 = p.capture();
            CHECK_EQ(r3.has_value(), true);
            if (r3) CHECK_EQ(r3->onceSounds.size(), size_t(1));
            for (int i = 0; i < 600; ++i) p.tick();  // the tone is over
            auto r4 = p.capture();
            CHECK_EQ(r4.has_value(), true);
            if (r4) CHECK_EQ(r4->onceSounds.empty(), true);
        }
    }
    fs::remove_all(dir);
}

// How long the transitions of the whole screen run (every sscript, Cyanotype's `rdraw` 0x07adc2): `drawdef`'s 20
// frames without a number of their own (the wipes `wipedef`'s), the length less 2, none at 2 or fewer; a word is 0.
void testRenderTransitionFrames() {
    using namespace nyan::cs2;
    using T = CstLineType;
    struct Case {
        const char* line;
        uint32_t frames;  // 0: none starts
        const char* before = "";
    };
    const std::vector<Case> cases = {
        {"rdraw", 18}, {"rdraw 30", 28}, {"rdraw 3", 1}, {"rdraw 2", 0}, {"rdraw 0", 0}, {"rdraw name 30", 0},
        {"rdraw", 38, "drawdef 40"}, {"rdraw 10", 8, "drawdef 40"}, {"rdraw", 0, "drawdef 2"}, {"rdraw", 18, "wipedef 40"},
        {"rwmos", 18}, {"rwmos 60 50 1", 58}, {"rwmos 2", 0}, {"rfmos", 18}, {"wbreak", 18}, {"rpflip", 18},
        {"rpflip 60 290 256 180", 58}, {"rcflip", 18}, {"rwipe mask", 18}, {"rwipe mask", 38, "wipedef 40"},
        {"rwipe mask 60", 58}, {"rwipe mask 2", 0}, {"rwipe mask name", 0},
    };
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-transitions-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::vector<std::pair<std::string, std::string>> scenes;
    for (size_t i = 0; i < cases.size(); ++i) {
        const Case& c = cases[i];
        scenes.push_back({"t" + std::to_string(i) + ".cst", cstFile({{T::Command, c.before[0] ? c.before : "wait 1"},
                                                                    {T::Command, "eg 0 $ff0000ff 10 10 0 0"},
                                                                    {T::Command, c.line},
                                                                    {T::Command, "wait"},
                                                                    {T::Input, ""}})});
    }
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(scenes);
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        for (size_t i = 0; i < cases.size(); ++i) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("t" + std::to_string(i));
            uint32_t frames = 0;
            for (int k = 0; k < 100 && p.state() != ScenePlayer::State::Input; ++k) {
                p.tick();
                const Transition& t = p.stage().transition;
                if (t.kind != Transition::Kind::Cut && t.render) frames = std::max(frames, t.frames);
            }
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            if (frames != cases[i].frames) std::fprintf(stderr, "%s after '%s'\n", cases[i].line, cases[i].before);
            CHECK_EQ(frames, cases[i].frames);
        }
    }
    fs::remove_all(dir);
}

// When a render transition's time counts, how long the scene finds it up, and what a click, skipping and auto mode
// do with it and with the planes' effects.
void testTransitionsLeft() {
    using namespace nyan::cs2;
    using T = CstLineType;
    using State = ScenePlayer::State;
    using Kind = Transition::Kind;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-left-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::vector<std::string> keywords = {"rdraw 30", "rwipe mask 30", "rwmos 30", "rfmos 30", "wbreak 30", "rpflip 30", "rcflip 30"};
    std::vector<std::pair<std::string, std::string>> files;
    auto scene = [&](const std::string& name, const std::vector<std::string>& lines) {
        std::vector<std::pair<T, std::string>> all;
        for (const auto& l : lines) {
            if (l.empty()) all.push_back({T::Message, "One"}), all.push_back({T::Input, ""});
            else if (l == "\x01") all.push_back({T::Message, "A line that takes its time"});
            else all.push_back({T::Command, l});
        }
        files.push_back({name + ".cst", cstFile(all)});
    };
    for (size_t i = 0; i < keywords.size(); ++i) {
        const std::string n = std::to_string(i);
        scene("bare" + n, {"eg 0 $ff0000ff 10 10 0 0", keywords[i], "wait", "#1 = 1", ""});
        scene("page" + n, {"wait 1", "eg 0 $ff0000ff 10 10 0 0", keywords[i], "", "eg 1 $ff00ff00 10 10 0 0", "rdraw 20", ""});
        scene("skip" + n, {"wait 1", "eg 0 $ff0000ff 10 10 0 0", keywords[i], "wait 60", ""});
    }
    scene("effects", {"pl 1 $ff0000ff 10 10", "wait 1", "pl 1 $ff00ff00 10 10", "draw 60 1", "pl 2 $ff0000ff 10 10", "pl 2 pos 0 0", "pl 2 move 60 100 0", "",
                      "pl 3 $ff0000ff 10 10", "rdraw 30", ""});
    const std::string text = "\x01";  // a line of text without a stop
    for (const std::string wait : {"wait", "wait 100"})
        scene("typing" + wait, {"wait 1", "pl 1 $ff0000ff 10 10", "pl 1 move 60 100 0", "eg 0 $ff0000ff 10 10 0 0", "rdraw 40", text, wait, "#1 = 1", "wait 30", ""});
    scene("auto", {"auto on 0 0", "eg 0 $ff0000ff 10 10 0 0", "rdraw 200", "", ""});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(files);
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        for (size_t i = 0; i < keywords.size(); ++i) {
            const std::string n = std::to_string(i);
            const uint64_t longer = i == 2 || i == 6 ? 2 : 0;
            for (const uint32_t draw : {1u, 3u}) {
                VarStore vars;
                ScenePlayer p(assets, vars);
                p.setDrawDelay(draw);
                p.start("bare" + n);
                while (p.stage().transition.kind == Kind::Cut && p.frame() < 20) p.tick();
                const Transition t = p.stage().transition;
                CHECK_EQ(t.delay, i == 0 ? draw : static_cast<uint32_t>(1 + longer));
                while (vars.get(1) == 0 && p.frame() < 200) p.tick();
                CHECK_EQ(p.frame() - t.start, 30 + (i == 0 ? draw : 1 + longer));
            }
            // A click ends it, but in the frames it is set up in, and the page's own then starts.
            for (uint64_t age = 0; age < 5; ++age) {
                VarStore vars;
                ScenePlayer p(assets, vars);
                p.start("page" + n);
                while (p.stage().transition.kind == Kind::Cut && p.frame() < 20) p.tick();
                const uint64_t start = p.stage().transition.start;
                while (p.frame() < start + age) p.tick();
                CHECK_EQ(p.state(), State::Input);
                p.revealAll();
                p.advance();
                p.tick();
                const Transition& t = p.stage().transition;
                const bool held = (i == 1 && age < 1) || (i == 2 && age < 2);
                CHECK_EQ(t.frames, held ? 28u : 18u);
                CHECK_EQ(t.kind, held ? (i == 1 ? Kind::Wipe : Kind::Mosaic) : Kind::Fade);
                if (!held) CHECK_EQ((t.redrawn && t.from && t.from->layer(Layer::Eg).count(0) == 1 && t.from->layer(Layer::Eg).count(1) == 0), true);
            }
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("skip" + n);
            while (p.stage().transition.kind == Kind::Cut && p.frame() < 20) p.tick();
            const uint64_t start = p.stage().transition.start;
            p.setSkipping(true);
            while (p.stage().transition.active(p.frame()) && p.frame() < start + 40) p.tick();
            CHECK_EQ(p.frame() - start, i == 1 ? uint64_t{2} : i == 2 ? uint64_t{3} : uint64_t{1});
        }
        {
            // The planes' effects and moves end with the click, and the next old picture has them ended.
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("effects");
            for (int k = 0; k < 10; ++k) p.tick();
            CHECK_EQ(p.state(), State::Input);
            CHECK_EQ(p.stage().planeFades.size(), size_t{1});
            const auto end = p.stage().planes.at(2).x.to;
            CHECK_EQ(p.stage().planes.at(2).x.done(p.frame()), false);
            p.revealAll();
            p.advance();
            CHECK_EQ(p.stage().planeFades.empty(), true);
            p.tick();
            const Transition& t = p.stage().transition;
            CHECK_EQ(t.kind, Kind::Fade);
            CHECK_EQ((t.redrawn && t.from && t.from->planeFades.empty() && t.from->planes.count(3) == 0), true);
            CHECK_EQ((t.from && t.from->planes.at(2).x.done(0) && t.from->planes.at(2).x.value(0) == end), true);
        }
    }
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        // A click in a wait while the text comes in ends the text alone: a bare `wait` goes on waiting for the transition,
        // the lines after `wait N` run with it up. The next click ends what runs; the lines go on in the frame after.
        for (const std::string wait : {"wait", "wait 100"}) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setTextTiming(4, 5, false);
            p.start("typing" + wait);
            while (!p.stage().transition.render && p.frame() < 20) p.tick();
            for (int k = 0; k < 8; ++k) p.tick();
            const auto& w = p.stage().window;
            CHECK_EQ((w.revealed > 0 && w.revealed < w.revealTotal()), true);
            p.advance();
            p.tick();
            CHECK_EQ(w.revealed, w.revealTotal());
            CHECK_EQ(p.stage().transition.up(p.frame()), true);
            CHECK_EQ(p.stage().planes.at(1).x.done(p.frame()), false);
            CHECK_EQ(vars.get(1), wait == "wait" ? 0 : 1);
            p.tick();
            CHECK_EQ(p.stage().transition.up(p.frame()), true);
            CHECK_EQ(vars.get(1), wait == "wait" ? 0 : 1);
            p.advance();
            p.tick();
            CHECK_EQ(p.stage().transition.up(p.frame()), false);
            CHECK_EQ(p.stage().planes.at(1).x.done(p.frame()), true);
            CHECK_EQ(p.state(), wait == "wait" ? State::WaitAnimation : State::WaitFrames);
            p.tick();
            CHECK_EQ(vars.get(1), 1);
            CHECK_EQ(p.state(), wait == "wait" ? State::WaitFrames : State::Input);
        }
        // Fruit's `rwipe` can be ended from the frame after its keyword.
        for (const uint32_t setup : {1u, 0u}) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setWipeSetup(setup);
            p.start("page1");
            while (p.stage().transition.kind == Kind::Cut && p.frame() < 20) p.tick();
            p.revealAll();
            p.advance();
            p.tick();
            CHECK_EQ(p.stage().transition.kind, setup ? Kind::Wipe : Kind::Fade);
        }
        // `motcut`: what a line starts is over in its frame.
        for (size_t i = 0; i < keywords.size(); ++i) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setMotionCut(true);
            p.start("bare" + std::to_string(i));
            while (p.stage().layer(Layer::Eg).empty() && p.frame() < 20) p.tick();
            const uint64_t start = p.frame();
            CHECK_EQ(p.stage().transition.up(start), false);
            while (vars.get(1) == 0 && p.frame() < 200) p.tick();
            CHECK_EQ(p.frame() - start, uint64_t{1});
        }
        {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setMotionCut(true);
            p.start("effects");
            for (int k = 0; k < 10; ++k) {
                p.tick();
                CHECK_EQ(p.stage().planeFades.empty(), true);
            }
            CHECK_EQ(p.stage().planes.at(2).x.done(p.frame()), true);
        }
    }
    // The config and save screens and a quick save end what runs, one just begun too.
    fs::create_directories(dir / "config");
    std::ofstream(dir / "config/adv.xml") << "<document><save><quicksave><start>10</start><count>2</count></quicksave></save></document>";
    for (const int how : {0, 1, 2}) {
        for (const char* name : {"page2", "page0", "effects"}) {
            Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
            auto& p = game.player();
            game.playScene(name);
            while (p.state() != State::Input && p.framesRun() < 20) game.tick();
            CHECK_EQ(p.busy(), true);
            if (how == 2) CHECK_EQ(game.quickSave(), true);
            else if (how) game.openSaveMenu(false);
            else game.openMenu("config");
            CHECK_EQ(p.busy(), false);
        }
    }
    {
        // Under the menu no line runs, though what the `wait` waited for is over.
        Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        auto& p = game.player();
        game.playScene("bare0");
        while (p.state() != State::WaitAnimation && p.framesRun() < 20) game.tick();
        const size_t line = p.lineIndex();
        game.openMenu("config");
        int held = 0;
        for (; game.menuFading() && held < 100; ++held) {
            CHECK_EQ(p.lineIndex(), line);
            game.tick();
        }
        CHECK_EQ(held, 16 + 2 + 30);  // (no such script here: the way back at once)
        for (int k = 0; k < 40; ++k) game.tick();
        CHECK_EQ(p.lineIndex() > line, true);
    }
    {
        // Auto mode leaves the page when the transition is over, not before.
        Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        auto& p = game.player();
        game.playScene("auto");
        game.tick();
        const uint64_t start = p.frame();
        const int input = p.inputIndex();
        CHECK_EQ(p.state(), State::Input);
        CHECK_EQ(p.stage().transition.up(start), true);
        while (p.inputIndex() == input && p.frame() < start + 400) p.revealAll(), game.tick();
        CHECK_EQ((p.frame() >= start + 200 && p.frame() < start + 210), true);
    }
    fs::remove_all(dir);
}

// A save given its comment later keeps how long its motions have run, also in a player just started; what can't be read
// is put aside, not written over.
void testSavesKept() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-kept-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto bytes = [](const fs::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    SaveFile s;
    Plane pl;
    pl.x = {0, 100, 1000, 400};
    s.resume.shown.planes[1] = pl;
    {
        SaveStore store(dir);
        store.put(1, s, 1300);
        store.appendString(1, 0x400, "words");
        const auto r = store.resume(1, 5000);
        CHECK_EQ((r && r->shown.planes.at(1).x.start == 4700), true);
        CHECK_EQ((r ? r->shown.planes.at(1).x.value(5000) : 0), pl.x.value(1300));
        CHECK_EQ(store.get(1)->strings.at(0x400), std::string("words"));
    }
    {
        // A Game's clock has room behind it from the start.
        std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({{"a.cst", cstFile({{CstLineType::Input, ""}})}});
        Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        CHECK_EQ(game.player().framesRun(), uint64_t{0});
        SaveStore store(dir);
        const auto r = store.resume(1, game.player().frame());
        CHECK_EQ((r && r->shown.planes.at(1).x.start + 300 == game.player().frame()), true);
    }
    // A newer version's save: kept beside the one that takes its place.
    fs::path file;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() == ".nsv") file = e.path();
    }
    std::string data = bytes(file);
    data[4] = 120;
    std::ofstream(file, std::ios::binary) << data;
    {
        SaveStore store(dir);
        CHECK_EQ(store.exists(1), false);
        CHECK_EQ(store.unread(1), true);
        CHECK_EQ(store.unread(2), false);
        store.put(1, s, 1300);
        CHECK_EQ((store.exists(1) && !store.unread(1)), true);
        CHECK_EQ((bytes(file.string() + ".unread") == data), true);
    }
    // The global data, likewise; its number is its own.
    GlobalData g;
    g.flags[3] = 4;
    nyan::Bytes b = encodeGlobal(g);
    CHECK_EQ(b[4], uint8_t{43});
    b[4] = 44;
    CHECK_EQ(decodeGlobal(b).flags[3], 4);
    b[4] = 45;
    std::ofstream(dir / "global.nsv", std::ios::binary) << std::string(b.begin(), b.end());
    {
        SaveStore store(dir);
        CHECK_EQ(store.loadGlobal().has_value(), false);
        store.saveGlobal(g);
        CHECK_EQ((bytes(dir / "global.nsv.unread") == std::string(b.begin(), b.end())), true);
        CHECK_EQ(store.loadGlobal().has_value(), true);
    }
    // A write cut short, by its last bytes or sooner, leaves the good file.
    {
        SaveStore store(dir);
        const std::string slot = bytes(file), global = bytes(dir / "global.nsv");
        rlimit was{};
        getrlimit(RLIMIT_FSIZE, &was);
        const auto handler = std::signal(SIGXFSZ, SIG_IGN);
        g.flags[5] = 6;
        s.strings[0x400] = "other words";
        int said = 0;
        store.log = [&](const std::string&) { ++said; };
        for (const size_t size : {size_t{0}, size_t{20}, global.size() - 1}) {
            rlimit now = was;
            now.rlim_cur = size;
            setrlimit(RLIMIT_FSIZE, &now);
            store.saveGlobal(g);
            store.put(1, s, 1300);
            setrlimit(RLIMIT_FSIZE, &was);
            CHECK_EQ((bytes(file) == slot), true);
            CHECK_EQ((bytes(dir / "global.nsv") == global), true);
            CHECK_EQ((fs::exists(file.string() + ".tmp") || fs::exists(dir / "global.nsv.tmp")), false);
        }
        std::signal(SIGXFSZ, handler);
        CHECK_EQ(said, 6);
        store.saveGlobal(g);
        CHECK_EQ(store.loadGlobal()->flags[5], 6);
    }
    // One that can't be put aside, every name taken, stays as it is.
    std::ofstream(file, std::ios::binary) << data;
    std::ofstream(dir / "global.nsv", std::ios::binary) << std::string(b.begin(), b.end());
    for (int n = 0; n < 1000; ++n) {
        for (const std::string& name : {file.string(), (dir / "global.nsv").string()})
            std::ofstream(name + ".unread" + (n ? std::to_string(n) : ""), std::ios::app) << "";
    }
    {
        SaveStore store(dir);
        store.put(2, s, 1300);
        CHECK_EQ(store.loadGlobal().has_value(), false);
        store.saveGlobal(g);
        store.put(1, s, 1300);
        store.copy(2, 1);
        store.exchange(1, 2);
        store.remove(1);
        CHECK_EQ((store.unread(1) && !store.exists(1) && store.exists(2)), true);
        CHECK_EQ((bytes(file) == data), true);
        CHECK_EQ((bytes(dir / "global.nsv") == std::string(b.begin(), b.end())), true);
        fs::remove(file.string() + ".unread7");
        store.exchange(1, 2);
        CHECK_EQ((bytes(file.string() + ".unread7") == data), true);
        CHECK_EQ((store.exists(1) && !store.exists(2) && !store.unread(1)), true);
    }
    fs::remove_all(dir);
}

// Rules of the scene commands on made-up lines, frame by frame.
void testSceneCommandRules() {
    using namespace nyan::cs2;
    using T = CstLineType;
    using State = ScenePlayer::State;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-rules-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::vector<std::pair<std::string, std::vector<const char*>>> scenes = {
        {"run", {"eg 0 $ff0000ff 10 10 0 0", "rdraw 40", "wait 5", "eg 1 $ff00ff00 10 10 0 0", "wait 5", "eg 4 $ff00ffff 10 10 0 0",
                 "rwipe mask 90", "wait 5", "eg 2 $ff00ff00 10 10 0 0", "rwmos 90", "wait 5", "eg 3 $ffff0000 10 10 0 0"}},
        {"wiped", {"eg 0 $ff0000ff 10 10 0 0", "rwipe mask 40", "wait 5", "eg 1 $ff00ff00 10 10 0 0", "rdraw 40", "wait 5"}},
        {"depth", {"pl 3 $ff0000ff 10 10", "pl 3 pri 9000", "wait 1", "rdraw 20 0 8100", "wait 30", "rdraw 20 0 9100", "wait 30"}},
        {"planes", {"pl 1 $ff0000ff 10 10", "draw 30 1", "wait 4", "pl 2 $ff0000ff 10 10", "draw 30 2", "draw 60 2", "wait 4",
                    "pl 1 $ff00ffff 10 10", "draw 60 1", "wipe mask 50 2", "wait", "#1 = 1"}},
        {"off", {"frameon", "wait 1", "frameoff fade 10", "#1 = 1", "wait 5", "frameon fade", "#2 = 1", "frameoff name 10", "#3 = 1", "wait 9"}},
        {"video", {"pl 1 $ff0000ff 10 10", "pl 1 pos 0 0", "pl 1 move 500 100 0", "wait 3", "movie nothing", "#1 = 1", "wait 3", "movie", "#2 = 1"}},
        {"film", {"wait 1", "movie clip 1 40", "#1 = 1"}},
        {"swing", {"pl 1 $ff0000ff 100 100", "pl 1 mcscalecos 20 40 0 0 0 0 200% 50% 0", "pl 2 $ff0000ff 100 100", "pl 2 mcscalesin 20 20 0 100% 100% 0 200% 200% 0",
                   "eg 1 $ff0000ff 10 10 0 0", "wait 200"}},
        {"fades", {"pl 1 $ff0000ff 10 10", "pl 1 fade", "eg 1 $ff0000ff 10 10 0 0", "eg 1 fade 10", "eg 2 $ff0000ff 10 10 0 0", "eg 2 fade 10 @ 40", "wait 1"}},
        {"arc", {"pl 1 $ff0000ff 10 10", "pl 1 pos 0 0", "pl 1 arc 10 0 180 0 0 50", "wait 40"}},
        {"tile", {"eg 1 $ff0000ff 10 10 0 0", "wait 2", "eg 1 move 0 100 0", "eg 1 mcmove 50 300", "pl 1 $ff0000ff 10 10", "pl 1 pos 10 20", "wait 2",
                  "pl 1 move 0 110", "pl 1 mcmove 50 -190 @", "wait 60"}},
        {"plus", {"pl 1 $ff0000ff 10 10", "pl 1 pos 100 100", "wait 1", "pl 1 move 10 @-80 +360*3", "wait 20"}},
        {"words", {"str 5 (:Two words (and more) here) rest", "str 6 One two", "str 7", "scene (:A title) more", "#1 = 1", "wait 1", "scene Plain title", "wait 1",
                   "str 8 (1 + 2)", "wait 1"}},
        {"view", {"frameon", "wait 1", "view name", "#1 = 1"}},
        {"held", {"pl 1 $ff0000ff 10 10", "pl 1 delay 50", "pl 1 stop", "pl 1 pos 0 0", "wait 1", "pl 1 move 10 100 0", "wait 5"}},
        {"level", {"bgm 0 vol 60", "bgm 0 fade 10 @ 20", "wait 1"}},
        {"loops", {"pl 1 $ff0000ff 10 10", "pl 1 rot 0 0 10", "pl 1 mcrot 0 0 40", "pl 2 $ff0000ff 10 10", "pl 2 mcscalecos 40 40 0 100% 100% 0 200% 200% 0",
                   "pl 3 $ff0000ff 10 10", "pl 3 pos 5 5", "pl 3 mcarc 40 0 360 50 50", "pl 4 $ff0000ff 10 10", "pl 4 mcrot 0 0 40",
                   "pl 5 $ff0000ff 10 10", "pl 5 mcrot 0 0 40", "wait 10", "pl [1-3] stop", "pl 4 move 100 50 0", "pl 4 $ff00ff00 10 10", "pl 5 $ff00ff00 10 10",
                   "wait 5"}},
        {"skipped", {"pl 1 $ff0000ff 10 10", "draw 60 1", "wait 5", "pl 2 $ff0000ff 10 10", "draw 60 2", "wait mpl", "wait 5"}},
        {"saved", {"pl 1 $ff0000ff 10 10", "wait 1", "pl 1 $ff00ff00 10 10", "draw 60 1"}},
        {"nowhere", {"draw 60 40", "pl 1 $ff0000ff 10 10", "draw name 1", "wait 3"}},
        {"spaces", {"#1 = 5", "wait (#1 * 2)", "pl 1 $ff0000ff 10 10", "pl 1 pos -(20 / 2) 0", "#2 = 1"}},
    };
    std::vector<std::pair<std::string, std::string>> files;
    for (const auto& [name, lines] : scenes) {
        std::vector<std::pair<T, std::string>> all;
        for (const char* l : lines) all.push_back({T::Command, l});
        all.push_back({T::Input, ""});
        files.push_back({name + ".cst", cstFile(all)});
    }
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(files);
    std::ofstream(dir / "movie.int", std::ios::binary) << kifFile({{"clip.mpg", "x"}});
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        struct Run {
            VarStore vars;
            ScenePlayer p;
            Run(const AssetIndex& a, const char* scene) : p(a, vars) { p.start(scene); }
            void ticks(int n) {
                while (n-- > 0) p.tick();
            }
            // Ticks until the variable is set.
            int until(int32_t var, int most = 300) {
                int n = 0;
                while (vars.get(var) == 0 && n < most) p.tick(), ++n;
                return n;
            }
        };
        {
            // A render transition goes on over later commits; `rdraw`'s old picture is drawn again when a later run
            // of lines has another transition keyword (which itself does nothing).
            Run r(assets, "run");
            uint64_t start = 0, first = 0, again = 0;
            bool redrawn[3] = {};
            size_t commits = 0;
            uint64_t last = 0;
            for (int k = 0; k < 30; ++k) {
                r.p.tick();
                const Transition& t = r.p.stage().transition;
                if (t.kind == Transition::Kind::Cut) continue;
                CHECK_EQ(t.kind, Transition::Kind::Fade);
                CHECK_EQ(t.frames, uint32_t{38});
                if (!start) start = t.start, first = t.pictured, last = 0;
                CHECK_EQ(t.start, start);
                if (t.id == last) continue;
                last = t.id;
                if (commits < 3) redrawn[commits] = t.redrawn;
                if (commits == 1) CHECK_EQ(t.pictured, first);
                if (commits == 2) {
                    again = t.pictured;
                    CHECK_EQ(again, t.id);
                    CHECK_EQ((t.from && t.from->transition.kind == Transition::Kind::Cut), true);
                    CHECK_EQ((t.from && t.from->layer(Layer::Eg).count(4) == 0 && r.p.stage().layer(Layer::Eg).count(4) == 1), true);
                }
                ++commits;
            }
            CHECK_EQ((commits >= 3), true);
            CHECK_EQ((!redrawn[0] && !redrawn[1] && redrawn[2]), true);
            // `rwipe` keeps the copy it made.
            Run w(assets, "wiped");
            w.ticks(12);
            CHECK_EQ(w.p.stage().transition.kind, Transition::Kind::Wipe);
            CHECK_EQ(w.p.stage().transition.redrawn, false);
            CHECK_EQ(w.p.stage().layer(Layer::Eg).count(1), size_t{1});
        }
        {
            // Skip mode ends it as the click's flag does.
            Run r(assets, "run");
            r.ticks(4);
            CHECK_EQ((r.p.stage().transition.kind == Transition::Kind::Fade && r.p.stage().transition.frames > 0), true);
            r.p.setSkipping(true);
            r.ticks(1);
            CHECK_EQ((r.p.stage().transition.kind == Transition::Kind::Cut || r.p.stage().transition.frames == 0), true);
        }
        {
            Run r(assets, "depth");
            r.ticks(4);
            const Transition t = r.p.stage().transition;
            CHECK_EQ(t.depthTo, 8100.0f);
            CHECK_EQ(t.redrawn, true);  // the old picture without the plane at 9000
            CHECK_EQ((drawsOutside(r.p.stage(), 0, 8100, 256) && drawsOutside(r.p.stage(), 9001, 45000, 256) && !drawsOutside(r.p.stage(), 0, 9001, 256)), true);
            r.ticks(31);
            CHECK_EQ(r.p.stage().transition.depthTo, 9100.0f);
            CHECK_EQ(r.p.stage().transition.redrawn, false);
        }
        {
            // Each plane's effect runs beside the others; a second on a plane that has one does nothing; a bare
            // `wait` waits for the last.
            Run r(assets, "planes");
            r.ticks(3);
            CHECK_EQ(r.p.stage().planeFades.size(), size_t{1});
            CHECK_EQ(r.p.stage().transition.kind, Transition::Kind::Cut);
            r.ticks(4);
            CHECK_EQ(r.p.stage().planeFades.size(), size_t{2});
            for (const auto& f : r.p.stage().planeFades) CHECK_EQ(f.frames, uint32_t{28});
            CHECK_EQ(r.p.stage().planeFades.at(0).from->planes.count(1), size_t{0});
            const uint64_t start = r.p.stage().planeFades.at(0).start;
            r.ticks(5);
            uint32_t wipe = 0;
            for (const auto& f : r.p.stage().planeFades) {
                if (f.plane == 1) CHECK_EQ(f.start, start);
                if (f.kind == Transition::Kind::Wipe) wipe = f.frames;
            }
            CHECK_EQ(wipe, uint32_t{48});  // `wipe` asks for the wipes only, not the `draw`
            const int n = r.until(1);
            CHECK_EQ((n > 40 && n < 55), true);
            CHECK_EQ(r.p.stage().planeFades.empty(), true);
        }
        {
            Run r(assets, "off");
            while (r.p.state() != State::FrameFade) r.ticks(1);
            CHECK_EQ(r.until(1), 13);  // 10 + 3
            CHECK_EQ(r.p.stage().window.visible, false);
            while (r.p.state() != State::FrameFade) r.ticks(1);
            const uint64_t from = r.p.frame();
            r.ticks(16);
            const int32_t alpha = r.p.stage().window.alpha.value(r.p.frame());
            CHECK_EQ(alpha, 127);  // 15 of 30 frames
            CHECK_EQ(r.until(2), 33 - 16);
            CHECK_EQ(r.p.frame() - from, uint64_t{33});
            CHECK_EQ(r.vars.get(3), 1);  // any other word: at once
            // A click ends it.
            Run c(assets, "off");
            while (c.p.state() != State::FrameFade) c.ticks(1);
            c.ticks(3);
            c.p.advance();
            CHECK_EQ((c.until(1) <= 4), true);
        }
        {
            Run r(assets, "video");
            while (r.p.state() != State::MovieOpen) r.ticks(1);
            r.ticks(1);
            CHECK_EQ(r.p.stage().planes.at(1).x.done(r.p.frame()), true);  // every motion ended
            CHECK_EQ(r.until(1), 62);
            r.p.takeMedia();
            while (r.p.state() != State::MovieOpen) r.ticks(1);
            CHECK_EQ(r.until(2), 63);  // without a name too
            for (const auto& m : r.p.takeMedia()) CHECK_EQ((m.kind != MediaCommand::Kind::PlayMovie), true);
            Run f(assets, "film");
            while (f.p.state() != State::MovieOpen) f.ticks(1);
            f.p.takeMedia();
            int n = 0;
            while (f.p.state() == State::MovieOpen && n < 200) f.ticks(1), ++n;
            CHECK_EQ(n, 64);
            CHECK_EQ(f.p.state(), State::Movie);
            const auto media = f.p.takeMedia();
            CHECK_EQ(media.empty(), false);
            CHECK_EQ(media.back().name, std::string("clip"));
            CHECK_EQ(media.back().channel, 1);
            CHECK_EQ(media.back().volume, 40);
            f.p.movieFinished();
            CHECK_EQ((f.until(1) <= 1), true);
        }
        {
            Run r(assets, "swing");
            r.ticks(3);
            const auto& c = r.p.stage().planes.at(1).motions.at(0);
            const auto& n = r.p.stage().planes.at(2).motions.at(0);
            auto at = [](const Motion& m, uint64_t f) { return evaluate(std::vector<Motion>{m}, m.start + f); };
            auto near = [](float a, float b) { return std::abs(a - b) < 1e-4f; };
            CHECK_EQ((near(1 + at(c, 0).addScaleX, 0) && near(1 + at(c, 10).addScaleX, 2) && near(1 + at(c, 20).addScaleX, 0)), true);
            CHECK_EQ((near(1 + at(c, 0).addScaleY, 0) && near(1 + at(c, 20).addScaleY, 0.5f) && near(1 + at(c, 10).addScaleY, 0.25f)), true);
            CHECK_EQ((near(1 + at(n, 0).addScaleX, 1.5f) && near(1 + at(n, 5).addScaleX, 2) && near(1 + at(n, 15).addScaleX, 1)), true);
        }
        {
            Run r(assets, "fades");
            r.ticks(1);
            const Tween& p = r.p.stage().planes.at(1).alpha;
            CHECK_EQ((p.from == 0 && p.to == 0 && p.frames == 30), true);
            const Tween& i = r.p.stage().layer(Layer::Eg).at(1).alpha;
            CHECK_EQ((i.from == 0 && i.to == 0 && i.frames == 10), true);
            const Tween& j = r.p.stage().layer(Layer::Eg).at(2).alpha;
            CHECK_EQ((j.from == 255 && j.to == 40), true);
        }
        {
            Run r(assets, "arc");
            r.ticks(1);
            const Plane p = r.p.stage().planes.at(1);
            const uint64_t t = p.motions.at(0).start;
            CHECK_EQ((std::abs(evaluate(p.motions, t + 5).dz + 50) < 1e-3f), true);
            CHECK_EQ(p.z.value(t + 5), 0);
            r.ticks(30);
            const Plane q = r.p.stage().planes.at(1);
            CHECK_EQ(q.z.value(r.p.frame()), -100);  // left where it ended
            CHECK_EQ((std::abs(evaluate(q.motions, r.p.frame()).dz) < 1e-3f), true);
        }
        {
            Run r(assets, "tile");
            r.ticks(3);
            const auto& m = r.p.stage().layer(Layer::Eg).at(1).motions.back();
            // 0 to 300 a cycle, from where `move 0` put it; no y: none of it.
            CHECK_EQ((m.kind == Motion::Kind::Move && m.loop && m.period == 50), true);
            CHECK_EQ((m.a[0] == 100 && m.a[2] == 400 && m.a[1] == m.a[3]), true);
            r.ticks(2);
            const auto& q = r.p.stage().planes.at(1).motions.back();
            CHECK_EQ((q.a[0] == 110 && q.a[2] == 110 - 200 && q.a[1] == 20 && q.a[3] == 20), true);
        }
        {
            Run r(assets, "plus");
            r.ticks(18);
            const Plane& p = r.p.stage().planes.at(1);
            CHECK_EQ(p.x.value(r.p.frame()), 20);
            CHECK_EQ(p.y.value(r.p.frame()), 1080);
        }
        {
            Run r(assets, "words");
            r.until(1);
            CHECK_EQ(r.vars.str(5), std::string("Two words (and more) here"));
            CHECK_EQ(r.vars.str(6), std::string("One"));
            CHECK_EQ(r.vars.str(7), std::string());
            CHECK_EQ(r.p.sceneTitle(), std::string("A title"));
            r.ticks(4);
            CHECK_EQ(r.p.sceneTitle(), std::string("Plain"));
            CHECK_EQ(r.vars.str(8), std::string("(1 + 2)"));
        }
        {
            Run r(assets, "view");
            while (r.p.state() != State::View && r.p.state() != State::Input) r.ticks(1);
            CHECK_EQ(r.p.state(), State::View);  // a word is 0: it fades
        }
        {
            Run r(assets, "held");
            r.ticks(2);
            const Tween& x = r.p.stage().planes.at(1).x;
            CHECK_EQ(x.to, 100);
            CHECK_EQ(x.start, uint64_t{2});  // `stop` takes the delay too
        }
        {
            // `stop` leaves a turn or a size where the loop had it, a circle back at its start; a load the same, unless a
            // classic motion still runs on the object.
            Run r(assets, "loops");
            const float angle = [&] {
                float a = 0;
                while (r.p.stage().planes.count(5) == 0 || !r.p.stage().planes.at(5).motions.empty()) {
                    r.ticks(1);
                    if (!r.p.stage().planes.at(5).motions.empty()) a = evaluate(r.p.stage().planes.at(5).motions, r.p.frame() + 1).rotation;
                }
                return a;
            }();
            auto near = [](float a, float b) { return std::abs(a - b) < 1e-3f; };
            const auto& planes = r.p.stage().planes;
            CHECK_EQ(near(angle, 90), true);
            CHECK_EQ((near(planes.at(1).rotation, 100) && planes.at(1).motions.empty()), true);
            CHECK_EQ((near(planes.at(2).scaleX, 1.5f) && near(planes.at(2).scaleY, 1.5f)), true);
            CHECK_EQ((planes.at(3).x.value(r.p.frame()) == 5 && planes.at(3).y.value(r.p.frame()) == 5), true);
            CHECK_EQ(near(planes.at(4).rotation, 0), true);
            CHECK_EQ(near(planes.at(5).rotation, 90), true);
        }
        {
            // The skip flag up: a 2D effect that would start is dropped, one that runs goes on.
            Run r(assets, "skipped");
            r.ticks(3);
            CHECK_EQ(r.p.stage().planeFades.size(), size_t{1});
            r.p.setSkipping(true);
            for (int k = 0; k < 20 && r.p.stage().planes.count(2) == 0; ++k) r.ticks(1);
            CHECK_EQ(r.p.stage().planes.count(2), size_t{1});
            for (const auto& f : r.p.stage().planeFades) CHECK_EQ(f.plane, 1);
        }
        {
            // Skip mode ends the window's fades at once; a movie's opening frames it leaves alone.
            Run r(assets, "off");
            r.p.setSkipping(true);
            CHECK_EQ((r.until(3) < 25), true);
            Run m(assets, "video");
            m.p.setSkipping(true);
            CHECK_EQ((m.until(2) < 150), true);
        }
        {
            // A save while a plane fades keeps neither the fade nor the old stage.
            Run r(assets, "saved");
            for (int k = 0; k < 20 && r.p.state() != State::Input; ++k) r.ticks(1);
            CHECK_EQ(r.p.stage().planeFades.size(), size_t{1});
            const auto kept = r.p.capture();
            CHECK_EQ(kept.has_value(), true);
            if (kept) CHECK_EQ((kept->shown.planeFades.empty() && !kept->shown.transition.from && kept->shown.planes.count(1) == 1), true);
            CHECK_EQ(r.p.stage().planeFades.size(), size_t{1});
        }
        {
            Run r(assets, "nowhere");  // no such plane; a word for the length
            for (int k = 0; k < 4; ++k) {
                r.ticks(1);
                CHECK_EQ(r.p.stage().planeFades.empty(), true);
            }
        }
        {
            Run r(assets, "spaces");
            CHECK_EQ(r.until(2), 11);
            r.ticks(1);
            CHECK_EQ(r.p.stage().planes.at(1).x.value(r.p.frame()), -10);
        }
        {
            Run r(assets, "level");
            r.ticks(1);
            bool seen = false;
            for (const auto& m : r.p.takeMedia()) {
                if (m.fadeFrames != 10) continue;
                seen = true;
                CHECK_EQ(m.fromVolume, 60);
                CHECK_EQ(m.volume, 20);
            }
            CHECK_EQ(seen, true);
        }
    }
    fs::remove_all(dir);
}

void testMosaicLevels() {
    using namespace nyan::cs2;
    Transition t;
    t.kind = Transition::Kind::Mosaic;
    t.frames = 8, t.mosaic = 5;
    // (int)(i / 4 x 4 + 1): 1, 2, 3, 4; back at 4 + 1, + 2, + 3, and the screen itself, which never comes.
    auto l = mosaicLevels(t, 100, 50);
    CHECK_EQ(l.size(), size_t{8});
    const int32_t blocks[] = {1, 2, 3, 4, 4, 3, 2, 1};
    const uint32_t times[] = {0, 1, 2, 3, 4, 5, 6, 7};
    for (size_t k = 0; k < l.size() && k < 8; ++k) {
        CHECK_EQ(l[k].block, blocks[k]);
        CHECK_EQ(l[k].time, times[k]);
        CHECK_EQ(l[k].picture, k < 4 ? 0 : 1);
    }
    CHECK_EQ((l[1].w == (99 + 2) / 2 + 1 && l[1].h == (49 + 2) / 2 + 1), true);
    CHECK_EQ(mosaicLevelAt(l, 0), 0);
    CHECK_EQ(mosaicLevelAt(l, 3), 3);
    CHECK_EQ(mosaicLevelAt(l, 6), 6);
    CHECK_EQ(mosaicLevelAt(l, 7), 6);
    // An odd count of levels: the middle one keeps its first time.
    t.frames = 6, t.mosaic = 4;
    l = mosaicLevels(t, 100, 50);
    CHECK_EQ(l.size(), size_t{6});
    CHECK_EQ(l[4].time, uint32_t{1});
    t.kind = Transition::Kind::FadeMosaic;
    t.frames = 4, t.mosaic = 5;
    l = mosaicLevels(t, 100, 50);
    CHECK_EQ(l.size(), size_t{4});
    CHECK_EQ(l[2].alpha, 255 - 127);
    CHECK_EQ(mosaicLevelAt(l, 2), 2);
    CHECK_EQ(mosaicLevelAt(l, 3), -1);
}

void testSceneFlow() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-scenes-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"opt.cst", cstFile({{T::Command, "#150 = 99"},
                             {T::Command, "fselect scr 0"},
                             {T::Command, "#150 s1 First"},
                             {T::Command, "if (#1 == 0) 10 s2 Second"},
                             {T::Command, "if (#1 != 0) 999 s2 Second"},
                             {T::Command, "q s3 Third"},
                             {T::Command, "(4+3) s4 Fourth"},
                             {T::Command, "wait"},
                             {T::Command, "#9 = 1"}})},
        // `fselect`'s third word: the calculator's 0 turns the choice's autosave off.
        {"as.cst", cstFile({{T::Command, "fselect scr #20"}, {T::Command, "1 s3 A"}, {T::Command, "2 s3 B"}, {T::Command, "wait"}})},
        {"an.cst", cstFile({{T::Command, "fselect"}, {T::Command, "1 s3 A"}, {T::Command, "wait"}})},
        {"s3.cst", cstFile({{T::Command, "#7 = 1"}, {T::Command, "next"}, {T::Command, "#7 = 2"}, {T::Command, "next s3"}})},
        {"ec.cst", cstFile({{T::Message, "Hello"},
                            {T::Input, ""},
                            {T::Command, "eg 5 $80000000 100 100 0 0"},
                            {T::Command, "cg 2 $ff0000ff 10 10 0 0"},
                            {T::Command, "fg 1 tone 50 60 70"},
                            {T::Command, "pl 3 scale 50% 50%"},
                            {T::Command, "pcm 2"},
                            {T::Command, "fesjs card"},
                            {T::Command, "eg 1 $ffffffff 5 5 0 0"},
                            {T::Input, ""}})},
        {"fx.cst", cstFile({{T::Command, "eg 5 $80000000 100 100 0 0"}, {T::Command, "fex 0 card"}, {T::Input, ""}})},
        {"vw.cst", cstFile({{T::Message, "Hi"},
                            {T::Input, ""},
                            {T::Command, "baseimg 0"},
                            {T::Command, "fesjs card"},
                            {T::Command, "view 0 meswnd"},
                            {T::Command, "baseimg"},
                            {T::Input, ""}})},
        // A novel page's `\r`s (see below).
        {"nr.cst", cstFile({{T::Command, "novel on"},
                            {T::Message, "\\r\\r\\r"}, {T::Message, "\\nA\\rB"}, {T::Page, ""},
                            {T::Message, "\\r\\r\\fn"}, {T::Name, "N"}, {T::Message, "C"}, {T::Page, ""},
                            {T::Message, "D"}, {T::Input, ""},
                            {T::Message, "\\r"}, {T::Name, "N"}, {T::Message, "E"}, {T::Input, ""}})},
        // `view` changes only the style, `novel` only the flag (a novel window need not be
        // called "novel").
        {"nv.cst", cstFile({{T::Command, "novel on"},
                            {T::Command, "view 1 nv1"},
                            {T::Message, "A"},
                            {T::Input, ""},
                            {T::Command, "view 1 novel"},
                            {T::Command, "novel off"},
                            {T::Message, "B"},
                            {T::Input, ""},
                            {T::Command, "novel 1+1"},
                            {T::Message, "C"},
                            {T::Input, ""},
                            {T::Command, "novel"},
                            {T::Message, "D"},
                            {T::Input, ""}})},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        auto ids = [](const ScenePlayer& p) {
            std::string out;
            for (const auto& c : p.stage().choices) out += c.target + "=" + std::to_string(c.id) + " ";
            return out;
        };
        {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("opt");
            p.tick();
            CHECK_EQ(p.state(), ScenePlayer::State::Choice);
            CHECK_EQ(p.choiceAutosave(), false);  // `fselect scr 0`
            CHECK_EQ(ids(p), std::string("s1=99 s2=10 s3=0 s4=7 "));  // a variable, a number, a name, a sum
            CHECK_EQ(vars.get(9), 0);                                // the line after them waits
            vars.set(1, 1);  // 999: left out, as the line under the other `if`
            p.start("opt");
            p.tick();
            CHECK_EQ(ids(p), std::string("s1=99 s3=0 s4=7 "));

            // A save made at a choice has no ids (nor, from an older version, the right options):
            // the load reads the lines again.
            auto r = p.capture();
            CHECK_EQ(r.has_value(), true);
            r->pending.choices = {{"s2", "Second"}};
            r->shown.choices = r->pending.choices;
            p.start("an");  // a choice that autosaves
            p.tick();
            CHECK_EQ(p.choiceAutosave(), true);
            p.load(*r, 512, 1024);
            CHECK_EQ(p.state(), ScenePlayer::State::Choice);
            CHECK_EQ(ids(p), std::string("s1=99 s3=0 s4=7 "));
            CHECK_EQ(p.choiceAutosave(), false);  // the load reads the fselect line again
            // A pick is told once (the pick map, Game::openChoiceScreen); a load is none.
            CHECK_EQ(p.takeChoicePicked(), false);
            // A `next` without a target ends the story; the lines after it don't run.
            p.choose(1);
            CHECK_EQ(p.takeChoicePicked(), true);
            CHECK_EQ(p.takeChoicePicked(), false);
            p.tick();
            CHECK_EQ(p.state(), ScenePlayer::State::Ended);
            CHECK_EQ(p.sceneName(), std::string("s3"));
            CHECK_EQ(vars.get(7), 1);
            // The third word is calculated: a variable's value; any value but 0 keeps the autosave.
            for (const int32_t v : {0, 1, 5}) {
                vars.set(20, v);
                p.start("as");
                p.tick();
                CHECK_EQ(p.state(), ScenePlayer::State::Choice);
                CHECK_EQ(p.choiceAutosave(), v != 0);
            }
        }
        for (const bool fex : {false, true}) {
            // `fesjs`: the window goes, the story is hidden; then the stage is reset, for one update
            // with nothing else, before the scene goes on. `fex` does none of it.
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setFesLoader([&](const std::string& name, uint64_t frame) {
                return FesInstance::create(assets, vars, name, FesScript::parse("#START\nwait 3\nexit 0\n#END\n"), frame);
            });
            p.start(fex ? "fx" : "ec");
            p.tick();
            if (!fex) {
                CHECK_EQ(p.state(), ScenePlayer::State::Input);
                CHECK_EQ(p.stage().window.visible, true);
                p.revealAll();  // a first click would only show the whole text
                p.advance();
                p.tick();
            }
            CHECK_EQ(p.overlay() != nullptr, true);
            CHECK_EQ(p.screenHidesStory(), !fex);
            CHECK_EQ(p.stage().layer(Layer::Eg).count(5), size_t{1});
            if (!fex) CHECK_EQ(p.stage().window.visible, false);
            if (!fex) {
                // Every voice stops (after the channel's own stop here).
                std::string stops;
                for (const auto& m : p.takeMedia())
                    if (m.kind == MediaCommand::Kind::StopVoice) stops += std::to_string(m.channel) + " ";
                CHECK_EQ(stops, std::string("2 -1 "));
            }
            const Stage bare = p.stage().withoutPictures();
            CHECK_EQ(bare.layer(Layer::Eg).empty() && bare.planes.empty() && bare.transition.id == p.stage().transition.id, true);
            for (int k = 0; k < 20 && p.overlay(); ++k) p.tick();
            CHECK_EQ(p.overlay() == nullptr, true);
            CHECK_EQ(p.stage().layer(Layer::Eg).count(5), size_t(fex ? 1 : 0));
            if (fex) {
                CHECK_EQ(p.state(), ScenePlayer::State::Input);
                continue;
            }
            CHECK_EQ(p.state(), ScenePlayer::State::Fes);
            CHECK_EQ(p.stage().layer(Layer::Cg).empty() && p.stage().planes.empty() && p.stage().slotTones.empty(), true);
            p.tick();
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            CHECK_EQ(p.stage().layer(Layer::Eg).count(1), size_t{1});
            CHECK_EQ(p.stage().window.visible, false);  // until a message or `frameon`
        }
        {
            // After the screen, `view` shows the window again as it fades in (MES_SHOW 1, unless
            // `frameoff` put it away), and `baseimg` asks for the base image and clears it.
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.setFesLoader([&](const std::string& name, uint64_t frame) {
                return FesInstance::create(assets, vars, name, FesScript::parse("#START\nwait 2\nexit 0\n#END\n"), frame);
            });
            p.start("vw");
            p.tick();
            p.revealAll();
            p.advance();
            const auto base = p.takeBaseImageRequest();
            CHECK_EQ(base.has_value() && base->plane == 0, true);
            CHECK_EQ(p.takeBaseImageRequest().has_value(), false);
            bool seen = false, shownAgain = false;
            for (int k = 0; k < 120 && p.state() != ScenePlayer::State::Input; ++k) {
                p.tick();
                seen = seen || p.overlay() != nullptr;
                shownAgain = shownAgain || (seen && !p.overlay() && p.stage().window.visible);
            }
            CHECK_EQ(seen, true);
            CHECK_EQ(shownAgain, true);
            CHECK_EQ(p.state(), ScenePlayer::State::Input);
            const auto clear = p.takeBaseImageRequest();
            CHECK_EQ(clear.has_value() && clear->plane == -1, true);
        }
        // An NVSTRING8 ends a line at each `\r` (the break after a leading run is one of them); an
        // NVSTRING only puts the run's count of breaks before a name's message.
        for (const bool breaks : {true, false}) {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.novelReturnBreaks = [&](const std::string&) { return breaks; };
            p.start("nr");
            for (const int32_t want : {breaks ? 4 : 1, 2, 0, 2}) {
                for (int k = 0; k < 10 && p.state() != ScenePlayer::State::Input; ++k) p.tick();
                CHECK_EQ(p.state(), ScenePlayer::State::Input);
                const std::string text = p.stage().window.text.plain();
                CHECK_EQ(static_cast<int32_t>(std::count(text.begin(), text.end(), '\n')), want);
                // A name after the run is the paragraph's, on the line its text starts.
                const auto& w = p.stage().window;
                if (want == 2) CHECK_EQ(w.name + "|" + w.novelLines.back().name,
                                        text == "\n\nC" ? std::string(breaks ? "N|N" : "N|\n\nN") : std::string(breaks ? "N|N" : "N|\nN"));
                p.revealAll();
                p.advance();
            }
        }
        {
            VarStore vars;
            ScenePlayer p(assets, vars);
            p.start("nv");
            const std::pair<const char*, bool> expect[] = {{"nv1", true}, {"novel", false}, {"novel", true}, {"novel", false}};
            for (const auto& [style, novel] : expect) {
                for (int k = 0; k < 10 && p.state() != ScenePlayer::State::Input; ++k) p.tick();
                CHECK_EQ(p.state(), ScenePlayer::State::Input);
                CHECK_EQ(p.stage().window.style, std::string(style));
                CHECK_EQ(p.stage().window.novel, novel);
                p.revealAll();
                p.advance();
            }
        }
    }
    fs::remove_all(dir);

    VarStore vars;
    for (int32_t i : {0, 511, 512, 1024}) vars.set(i, 5);
    vars.clearRange(0, 512);
    CHECK_EQ(vars.get(0) + vars.get(511), 0);
    CHECK_EQ(vars.get(512) + vars.get(1024), 10);
}

// An FE script file as the archives keep it: "FES", the two sizes, then the zlib text.
std::string fesFile(const std::string& text) {
    uLongf size = compressBound(static_cast<uLong>(text.size()));
    std::string z(size, '\0');
    compress(reinterpret_cast<Bytef*>(z.data()), &size, reinterpret_cast<const Bytef*>(text.data()), static_cast<uLong>(text.size()));
    z.resize(size);
    std::string out("FES\0", 4);
    putLE32(out, static_cast<uint32_t>(z.size()));
    putLE32(out, static_cast<uint32_t>(text.size()));
    putLE32(out, 0);
    return out + z;
}

// An image is drawn once a DISP column or `disp` shows it and only when a row gave it a PRI (`pri`
// does not count): an array element no such row reaches is never drawn. A button without a PRI is
// still hit, under every button that has one.
void testUndrawnObjects() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-undrawn-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "fes.int", std::ios::binary) << kifFile({
        {"shown.fes", fesFile("#DEFINE\nPLANE pl\nCIMAGE late\nCIMAGE never\nCIMAGE row[3]\nCIMAGE raised\nBUTTON low\nBUTTON high\n"
                              "#OBJECT SIZE PRI DISP\npl 640,480 10 1\n"
                              "#OBJECT COLOR SIZE PL PRI\nlate 0xFF000001 8,8 pl 1\nnever 0xFF000002 8,8 pl 1\n"
                              "#OBJECT COLOR SIZE PL DISP\nrow 0xFF000003 8,8 pl 1\nraised 0xFF000004 8,8 pl 1\n"
                              "#OBJECT PRI\nrow[0] 2\nrow[2] 3\n"
                              "#OBJECT SIZE PL ENABLE\nlow 100,100 pl 1\nhigh 10,10 pl 1\n"
                              "#OBJECT PRI\nhigh 0\n"
                              "#START\nraised pri 5\nwait 5\nlate disp 1\nnext WAIT\n#WAIT\n"
                              "nothing\n#low.RELEASE_L\n$1 = 1\n#high.RELEASE_L\n$1 = 2\n#END\n")},
        // Without a PL they lie at the origin of video memory, where only the plane over it shows them.
        {"origin.fes", fesFile("#DEFINE\nPLANE pl\nPLANE far\nCIMAGE own\nCIMAGE off\nCIMAGE loose\nBUTTON hit\n"
                               "#OBJECT SIZE PRI DISP VRAM\npl 64,64 10 0 0,0\nfar 64,64 20 1 640,0\n"
                               "#OBJECT COLOR SIZE PL PRI DISP\nown 0xFF000001 8,8 pl 1 1\noff 0xFF000002 8,8 far 1 1\n"
                               "#OBJECT COLOR SIZE PRI DISP\nloose 0xFF000003 8,8 2 1\n"
                               "#OBJECT SIZE PRI ENABLE\nhit 20,20 3 1\n"
                               "#START\nwait 5\npl disp 1\nnext WAIT\n#WAIT\nnothing\n#hit.RELEASE_L\n$2 = 1\n#END\n")},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        auto fes = FesInstance::load(assets, vars, "shown", 0, nullptr, nullptr);
        CHECK_EQ(fes != nullptr, true);
        if (fes) {
            auto count = [&](uint64_t f, uint32_t color) {
                int n = 0;
                for (const auto& q : fes->draw(f)) n += (q.color & 0xFFFFFF) == color;
                return n;
            };
            fes->tick(1);
            CHECK_EQ(count(1, 1), 0);  // hidden until its `disp 1`
            for (uint64_t f = 2; f <= 12; ++f) fes->tick(f);
            CHECK_EQ(count(12, 1), 1);
            CHECK_EQ(count(12, 2), 0);
            CHECK_EQ(count(12, 3), 2);
            CHECK_EQ(count(12, 4), 0);
            fes->click(5, 5);
            CHECK_EQ(vars.get(1), 2);
            fes->click(50, 50);
            CHECK_EQ(vars.get(1), 1);
        }
        auto origin = FesInstance::load(assets, vars, "origin", 0, nullptr, nullptr);
        CHECK_EQ(origin != nullptr, true);
        if (origin) {
            auto count = [&](uint64_t f) {
                int n = 0;
                for (const auto& q : origin->draw(f)) n += (q.color & 0xFFFFFF) == 3;
                return n;
            };
            origin->tick(1);
            CHECK_EQ(count(1), 0);
            for (uint64_t f = 2; f <= 12; ++f) origin->tick(f);
            CHECK_EQ(count(12), 1);
            origin->click(15, 15);
            CHECK_EQ(vars.get(2), 1);
        }
    }
    fs::remove_all(dir);
}

// A made-up executable whose version resource lies outside .rsrc: the directory is followed there;
// with no directory .rsrc is searched.
void testPeFileVersion() {
    auto build = [](bool directory) {
        nyan::Bytes b(0x800);
        auto w32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) b[at + i] = static_cast<uint8_t>(v >> (8 * i)); };
        b[0] = 'M', b[1] = 'Z';
        w32(0x3C, 0x40);
        w32(0x40, 0x4550);
        b[0x46] = 2;                    // two sections
        b[0x54] = 0xE0;                 // the optional header's size
        b[0x58] = 0x0B, b[0x59] = 0x01;  // PE32
        if (directory) w32(0x58 + 96 + 16, 0x1000);
        auto section = [&](size_t i, const char* name, uint32_t va, uint32_t off) {
            const size_t at = 0x58 + 0xE0 + i * 40;
            std::copy_n(name, std::strlen(name), b.begin() + at);
            w32(at + 12, va), w32(at + 16, 0x200), w32(at + 20, off);
        };
        section(0, "first", 0x1000, 0x200);
        section(1, ".rsrc", 0x2000, 0x400);
        // Directory: type 3 (skipped) and 16, one name, one language, its data entry.
        b[0x200 + 14] = 2;
        w32(0x210, 3), w32(0x214, 0x80000180);
        w32(0x218, 16), w32(0x21C, 0x80000040);
        b[0x240 + 14] = 1, w32(0x250, 1), w32(0x254, 0x80000060);
        b[0x260 + 14] = 1, w32(0x270, 0), w32(0x274, 0x80);
        w32(0x280, 0x1100), w32(0x284, 0x40);
        w32(0x308, 0xFEEF04BD), w32(0x310, 0x00020006), w32(0x314, 0x0001001E);
        w32(0x420, 0xFEEF04BD), w32(0x428, 0x00010000), w32(0x42C, 0x00010000);
        return b;
    };
    struct File final : nyan::RandomAccessFile {
        nyan::Bytes data;
        uint64_t size() const override { return data.size(); }
        using RandomAccessFile::readAt;
        void readAt(uint64_t offset, void* dst, size_t length) const override {
            if (offset + length > data.size()) throw std::runtime_error("read past the end");
            std::memcpy(dst, data.data() + offset, length);
        }
    } file;
    file.data = build(true);
    CHECK_EQ(nyan::cs2::peFileVersion(file), uint64_t{0x000200060001001E});
    file.data = build(false);
    CHECK_EQ(nyan::cs2::peFileVersion(file), uint64_t{0x0001000000010000});
}

// What a script started with `execfes` holds in a hidden plane shows through its parent's shown plane
// on the same VRAM place, at that plane's place and opacity (they share the FE layer's memory); a
// plane elsewhere in it stays hidden, and a `draw` shows neither.
void testHiddenPlaneThroughParent() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-through-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "fes.int", std::ios::binary) << kifFile({
        {"under.fes", fesFile("#DEFINE\nPLANE pl\n#OBJECT POS SIZE PRI DISP VRAM\npl 7,9 64,64 100 1 640,0\n"
                              "#START\npl blend 51\nexecfes over\nnext WAIT\n#WAIT\nnothing\n#END\n")},
        {"over.fes", fesFile("#DEFINE\nPLANE pl[3]\nCIMAGE c\nCIMAGE d\nCIMAGE e\n#OBJECT SIZE PRI DISP VRAM\n"
                             "pl[0] 64,64 100 0 640,0\npl[1] 64,64 100 0 0,640\npl[2] 64,64 100 0 640,0\n#OBJECT COLOR SIZE PRI DISP PL\n"
                             "c 0xFF102030 8,8 1 1 pl[0]\nd 0xFF405060 8,8 2 1 pl[1]\ne 0xFF708090 8,8 3 1 pl[2]\n"
                             "#START\nnext WAIT\n#WAIT\npl[0] draw 0\npl[1] draw 0\n#END\n")},
        {"inscene.fes", fesFile("#DEFINE\nPLANE pl\nCIMAGE c\n#OBJECT SIZE PRI DISP VRAM\npl 64,64 100 0 640+20,12\n"
                                "#OBJECT COLOR SIZE PRI DISP PL\nc 0xFF102030 8,8 1 1 pl\n#START\npl draw 2\nnext WAIT\n#WAIT\nnothing\n#END\n")},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        auto fes = FesInstance::load(assets, vars, "under", 0, nullptr, nullptr);
        CHECK_EQ(fes != nullptr, true);
        if (fes) {
            for (uint64_t f = 1; f <= 10; ++f) fes->tick(f);
            int shown = 0, other = 0;
            for (const auto& q : fes->draw(10)) {
                if ((q.color & 0xFFFFFF) == 0x405060 || (q.color & 0xFFFFFF) == 0x708090) ++other;  // no place shown, or no `draw`
                if ((q.color & 0xFFFFFF) != 0x102030) continue;
                ++shown;
                CHECK_EQ(std::lround(q.alpha * 255), 51L);
                CHECK_EQ(std::lround(q.x[0]), 7L);
                CHECK_EQ(std::lround(q.y[0]), 9L);
            }
            CHECK_EQ(shown, 1);
            CHECK_EQ(other, 0);
        }
        // A screen a scene runs shares the scene's memory: its hidden plane, once given `draw`, shows
        // where a scene plane brings its place (an area written as sums).
        auto screen = FesInstance::load(assets, vars, "inscene", 0, nullptr, nullptr);
        CHECK_EQ(screen != nullptr, true);
        if (screen) {
            screen->sceneWindow = [](int32_t x, int32_t y, int32_t w, int32_t h, uint64_t) -> std::optional<VramView> {
                if (x != 660 || y != 12 || w != 64 || h != 64) return std::nullopt;
                return VramView{30, 40, 0.5f};
            };
            for (uint64_t f = 1; f <= 10; ++f) screen->tick(f);
            int shown = 0;
            for (const auto& q : screen->draw(10)) {
                if ((q.color & 0xFFFFFF) != 0x102030) continue;
                ++shown;
                CHECK_EQ(std::lround(q.x[0]), 30L);
                CHECK_EQ(std::lround(q.y[0]), 40L);
                CHECK_EQ(std::lround(q.alpha * 10), 5L);
            }
            CHECK_EQ(shown, 1);
        }
    }
    fs::remove_all(dir);
}

// The choice screen beside the menus, the log and the hidden window: sscript's choice state and
// the states it goes to tell it SEL_ENABLE (\0 on / off), SEL_RESET, SEL_ENTER_HIST and its sleep.
void testChoiceScreenRequests() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-selreq-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    // The select script counts its starts ($700), its SEL_RESETs ($701), and writes each SEL_ENABLE's
    // \0 as a digit after the last ($702); SEL_ENTER_HIST sets $703; it picks $720 - 1 once set.
    const std::string sel = "#START\n$700 = $700 + 1\nnext WAIT\n#WAIT\nif ($720>0)\nexit $720-1\nendif\nwait 1\nnext WAIT\n"
                            "#SEL_RESET\n$701 = $701 + 1\nnext WAIT\n#SEL_ENABLE\n$702 = $702 * 10 + 1 + \\0\n"
                            "#SEL_ENTER_HIST\n$703 = 1\n#END\n";
    // Menus and the log close when their variable is set.
    auto closes = [](int var) {
        return fesFile("#START\nnext WAIT\n#WAIT\nif ($" + std::to_string(var) + "==1)\nexit -1\nendif\nwait 1\nnext WAIT\n#END\n");
    };
    // The window image (the theme takes a style only with one): an HG-3 file of one frame header.
    std::string wimg = "HG-3";
    putLE32(wimg, 12);
    putLE32(wimg, 0x300);
    putLE32(wimg, 0);
    putLE32(wimg, 0);
    wimg += std::string("stdinfo", 7) + '\0';
    putLE32(wimg, 0);
    putLE32(wimg, 40);
    for (int32_t x : {1280, 200, 32, 0, 0, 1280, 720, 1, 0, 0}) putLE32(wimg, static_cast<uint32_t>(x));
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"wimg.hg3", wimg},
        {"wnd.xml", "<document><default><mes><script>w.fes</script><img00>wimg</img00></mes>"
                    "<fselect><script>sel.fes</script></fselect><log><script>lg.fes</script></log></default></document>"},
        {"w.fes", fesFile("#DEFINE\nSTRING str\n#OBJECT SIZE POS\nstr 800,100 100,50\n#START\n#END\n")},
        {"sel.fes", fesFile(sel)},
        {"lg.fes", closes(710)},
        {"saveload.fes", closes(711)},
        {"config.fes", closes(712)},
        {"c.cst", cstFile({{T::Message, "One"}, {T::Input, ""}, {T::Command, "fselect"}, {T::Command, "1 d A"},
                           {T::Command, "2 d B"}})},
        {"d.cst", cstFile({{T::Message, "Two"}, {T::Input, ""}})},
    });
    {
        Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        auto& p = game.player();
        VarStore& v = game.vars();
        game.playScene("c");
        game.tick();
        p.revealAll();
        p.advance();
        for (int k = 0; k < 3; ++k) game.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Choice);
        CHECK_EQ(game.choiceScreenOpen(), true);
        CHECK_EQ(game.systemScreen() == nullptr, true);
        CHECK_EQ(v.get(700), 1);
        FesInstance* s = game.selectScreen();

        // The menus open after their fade out and are over once they faded back in.
        auto screenUp = [&] {
            for (int k = 0; k < 40 && !game.systemScreen(); ++k) game.tick();
            return game.systemScreen() != nullptr;
        };
        auto menuOver = [&] {
            for (int k = 0; k < 80 && (game.systemScreen() || game.menuFading()); ++k) game.tick();
            return !game.systemScreen() && !game.menuFading();
        };
        // Save (19): its buttons off, awake; back: awake, SEL_RESET, SEL_ENABLE with 1.
        game.openSaveMenu(false);
        CHECK_EQ(v.get(702), 1);
        CHECK_EQ(screenUp(), true);
        CHECK_EQ(s->asleep(), false);
        CHECK_EQ(v.get(701), 0);
        v.set(711, 1);
        CHECK_EQ(menuOver(), true);
        CHECK_EQ(game.selectScreen() == s, true);
        CHECK_EQ(v.get(701), 1);
        CHECK_EQ(v.get(702), 12);

        // Config (23): asleep; back: awake and SEL_RESET alone.
        game.openMenu("config");
        CHECK_EQ(s->asleep(), true);
        CHECK_EQ(screenUp(), true);
        v.set(712, 1);
        CHECK_EQ(menuOver(), true);
        CHECK_EQ(s->asleep(), false);
        CHECK_EQ(v.get(701), 2);
        CHECK_EQ(v.get(702), 12);

        // The log with the window up: asleep and SEL_ENTER_HIST; back: awake, SEL_RESET.
        CHECK_EQ(game.openLog(true), true);
        CHECK_EQ(s->asleep(), true);
        CHECK_EQ(v.get(703), 1);
        v.set(710, 1);
        for (int k = 0; k < 3; ++k) game.tick();
        CHECK_EQ(s->asleep(), false);
        CHECK_EQ(v.get(701), 3);
        // With the window hidden it stays as it was (asleep from the hide) after the log.
        v.set(710, 0);
        game.selectWindowShown(false);
        CHECK_EQ(s->asleep(), true);
        CHECK_EQ(game.openLog(false), true);
        v.set(710, 1);
        for (int k = 0; k < 3; ++k) game.tick();
        CHECK_EQ(s->asleep(), true);
        CHECK_EQ(v.get(701), 3);
        // Shown again (request 0): awake, SEL_RESET, SEL_ENABLE with 1.
        game.selectWindowShown(true, true);
        CHECK_EQ(s->asleep(), false);
        CHECK_EQ(v.get(701), 4);
        CHECK_EQ(v.get(702), 122);

        // The pick still ends it.
        v.set(720, 2);
        for (int k = 0; k < 3 && game.choiceScreenOpen(); ++k) game.tick();
        CHECK_EQ(game.choiceScreenOpen(), false);
        CHECK_EQ(game.takeChoice(), 1);
    }
    // An exit code outside the options picks the first one.
    for (const int code : {50, 2}) {
        Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        game.playScene("c");
        game.tick();
        game.player().revealAll();
        game.player().advance();
        for (int k = 0; k < 3; ++k) game.tick();
        CHECK_EQ(game.choiceScreenOpen(), true);
        game.vars().set(720, 1 + code);
        for (int k = 0; k < 3 && game.choiceScreenOpen(); ++k) game.tick();
        CHECK_EQ(game.choiceScreenOpen(), false);
        CHECK_EQ(game.takeChoice(), 0);
    }
    fs::remove_all(dir);
}

// A compiled script (.kcs) of the given code and string constants: "KCS\0", the header words (the
// code at 0x34, its size, the data's end), then zlib of the code and the data, whose table of
// (offset in the data, VM address) pairs comes before the strings.
std::string kcsFile(const std::string& code, const std::vector<std::pair<uint32_t, std::string>>& strings) {
    std::string table, text;
    const uint32_t first = 8 * static_cast<uint32_t>(strings.size());
    for (const auto& [vm, s] : strings) {
        putLE32(table, first + static_cast<uint32_t>(text.size()));
        putLE32(table, vm);
        text += s;
        text += '\0';
    }
    const std::string all = code + table + text;
    uLongf size = compressBound(static_cast<uLong>(all.size()));
    std::string z(size, '\0');
    compress(reinterpret_cast<Bytef*>(z.data()), &size, reinterpret_cast<const Bytef*>(all.data()), static_cast<uLong>(all.size()));
    z.resize(size);
    std::string out("KCS\0", 4);
    for (uint32_t w : {2u, 0u, 0x34u, static_cast<uint32_t>(code.size()), 0u, static_cast<uint32_t>(strings.size()), 0u, 0u, 0u,
                       0x34u + static_cast<uint32_t>(all.size()), 0u, 0u}) {
        putLE32(out, w);
    }
    return out + z;
}

// One kcs instruction: the opcode, then each operand's type (3 a number, 0x13 memory) and value.
std::string kcsOp(uint8_t op, std::initializer_list<std::pair<uint8_t, uint32_t>> args) {
    std::string out(1, static_cast<char>(op));
    for (const auto& [type, v] : args) {
        out += static_cast<char>(type);
        putLE32(out, v);
    }
    return out;
}

// What a save made at a choice says (its message and the comment), the option texts set again on a
// settings change, and the window's hide / show choice screen messages (0x406 / 0x407).
void testChoiceScreenSaveAndTexts() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    // The script helpers: the comment as sscript's constant after the choice-state test, and a
    // main.kcs's default for a string setting.
    const std::string choiceTest = kcsOp(0x13, {{0x13, 0x28000}, {3, 15}}) + kcsOp(0x13, {{0x13, 0x28000}, {3, 3}}) +
                                   kcsOp(0x0e, {{0x40, 0}, {0x40, 0}}) + kcsOp(0x0e, {{0x40, 0}, {0x40, 0}}) +
                                   kcsOp(0x27, {{3, 0}}) + kcsOp(0x25, {{0xa1, 0x30000}});
    {
        const std::string withConst = choiceTest + kcsOp(0x25, {{3, 0x20010}}) + kcsOp(0x2b, {{3, 14}, {3, 8}});
        const std::string s = kcsFile(withConst, {{0x20000, "other"}, {0x20010, "(pick)"}});
        const auto c = kcsChoiceSaveComment(std::vector<uint8_t>(s.begin(), s.end()));
        CHECK_EQ(c.value_or("none"), std::string("(pick)"));
        // The later sscripts append a setting (pushed from the stack): no constant.
        const std::string fromSetting = choiceTest + kcsOp(0x25, {{0xe1, 0}}) + kcsOp(0x2b, {{3, 14}, {3, 8}});
        const std::string s2 = kcsFile(fromSetting, {{0x20010, "(pick)"}});
        CHECK_EQ(kcsChoiceSaveComment(std::vector<uint8_t>(s2.begin(), s2.end())).has_value(), false);
        // main.kcs: the text copied last before the setting's path is pushed.
        const std::string mainCode = kcsOp(0x25, {{3, 0xb8}}) + kcsOp(0x2b, {{3, 13}, {3, 8}}) + kcsOp(0x25, {{3, 0xc0}}) +
                                     kcsOp(0x2b, {{3, 13}, {3, 8}}) + kcsOp(0x25, {{3, 0xd0}}) + kcsOp(0x2b, {{3, 593}, {3, 12}});
        const std::string m = kcsFile(mainCode, {{0xb8, "first"}, {0xc0, "(default)"}, {0xd0, "a/setting"}});
        const std::vector<uint8_t> mv(m.begin(), m.end());
        CHECK_EQ(kcsStringSettingDefault(mv, "a/setting").value_or("none"), std::string("(default)"));
        CHECK_EQ(kcsStringSettingDefault(mv, "b/setting").has_value(), false);
    }

    const fs::path dir = fs::temp_directory_path() / ("nyan-selsave-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    // The select script counts its SEL_RESETs ($701) and SEL_ENABLEs ($702).
    const std::string sel = "#START\nnext WAIT\n#WAIT\nwait 1\nnext WAIT\n#SEL_RESET\n$701 = $701 + 1\nnext WAIT\n"
                            "#SEL_ENABLE\n$702 = $702 + 1\n#END\n";
    std::string wimg = "HG-3";
    putLE32(wimg, 12);
    putLE32(wimg, 0x300);
    putLE32(wimg, 0);
    putLE32(wimg, 0);
    wimg += std::string("stdinfo", 7) + '\0';
    putLE32(wimg, 0);
    putLE32(wimg, 40);
    for (int32_t x : {1280, 200, 32, 0, 0, 1280, 720, 1, 0, 0}) putLE32(wimg, static_cast<uint32_t>(x));
    // An sscript with the option texts' refresh (native 1064 twice) and its comment as a constant.
    const std::string ss = kcsFile(choiceTest + kcsOp(0x25, {{3, 0x20010}}) + kcsOp(0x2b, {{3, 14}, {3, 8}}) +
                                       kcsOp(0x2b, {{3, 1064}, {3, 16}}) + kcsOp(0x2b, {{3, 1064}, {3, 16}}),
                                   {{0x20010, "(pick)"}});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"wimg.hg3", wimg},
        {"wnd.xml", "<document><default><mes><script>w.fes</script><img00>wimg</img00></mes>"
                    "<fselect><script>sel.fes</script></fselect></default></document>"},
        {"adv.xml", "<document><save><quicksave><start>10</start><count>1</count></quicksave></save></document>"},
        {"sscript.kcs", ss},
        {"w.fes", fesFile("#DEFINE\nSTRING str\n#OBJECT SIZE POS\nstr 800,100 100,50\n#START\n#END\n")},
        {"sel.fes", fesFile(sel)},
        {"config.fes", fesFile("#START\nnext WAIT\n#WAIT\nif ($712==1)\nexit -1\nendif\nwait 1\nnext WAIT\n#END\n")},
        {"saveload.fes", fesFile("#START\nnext WAIT\n#WAIT\nif ($711==1)\nexit -1\nendif\nwait 1\nnext WAIT\n#END\n")},
        // A 999 option is left out but counted by the reader; a failed `if` is not read.
        {"c.cst", cstFile({{T::Message, "One"}, {T::Input, ""}, {T::Command, "fselect"}, {T::Command, "1 d A"},
                           {T::Command, "999 d X"}, {T::Command, "if (0) 3 d Y"}, {T::Command, "2 d B_|\x81\x40" "C"}})},
        {"d.cst", cstFile({{T::Message, "Two"}, {T::Input, ""}})},
    });
    {
        Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        auto& p = game.player();
        VarStore& v = game.vars();
        // No save at a message has the comment.
        game.playScene("c");
        game.tick();
        CHECK_EQ(game.quickSave(), true);
        CHECK_EQ(game.saveStore()->get(10)->strings.at(0x200), std::string("One"));
        p.revealAll();
        p.advance();
        for (int k = 0; k < 3; ++k) game.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Choice);
        CHECK_EQ(game.choiceScreenOpen(), true);
        CHECK_EQ(p.stage().choices.size(), size_t{2});
        FesInstance* s = game.selectScreen();

        // The reader's order: A, the 999 line, B; the characters as written.
        const auto texts = p.choiceSourceTexts();
        CHECK_EQ(texts.size(), size_t{3});
        if (texts.size() == 3) {
            CHECK_EQ(texts[0], std::string("A"));
            CHECK_EQ(texts[1], std::string("X"));
            CHECK_EQ(texts[2], std::string("B_|\xE3\x80\x80" "C"));
        }
        CHECK_EQ(p.stage().choices.size(), size_t{2});

        // A quick save at the choice: the message (the click took it away) and the comment.
        CHECK_EQ(game.quickSave(), true);
        CHECK_EQ(game.saveStore()->get(10)->strings.at(0x200), std::string("(pick)"));
        // From the save screen too (`datasave` writes the game as the menu found it).
        game.openSaveMenu(false);
        for (int k = 0; k < 40 && !game.systemScreen(); ++k) game.tick();
        CHECK_EQ(game.dataSave(11, 1), true);
        CHECK_EQ(game.saveStore()->get(11)->strings.at(0x200), std::string("(pick)"));
        v.set(711, 1);
        for (int k = 0; k < 80 && (game.systemScreen() || game.menuFading()); ++k) game.tick();
        CHECK_EQ(game.systemScreen() == nullptr, true);
        CHECK_EQ(v.get(701), 1);  // the save / load state's way back: SEL_RESET
        v.set(701, 0);
        v.set(702, 0);

        // 0x406 / 0x407: the screen sleeps and wakes, nothing else.
        CHECK_EQ(game.request(0x406, 0, 0), true);
        CHECK_EQ(s->asleep(), true);
        CHECK_EQ(game.request(0x407, 0, 0), true);
        CHECK_EQ(s->asleep(), false);
        CHECK_EQ(v.get(701), 0);
        CHECK_EQ(v.get(702), 0);

        // Config's way back: SEL_RESET, then the texts set again by the shown index (the second
        // shown option takes the 999 line's text, as the engine does) and SEL_RESET again.
        v.setStr(0, "old");
        v.setStr(1, "old");
        game.openMenu("config");
        for (int k = 0; k < 40 && !game.systemScreen(); ++k) game.tick();
        CHECK_EQ(game.systemScreen() != nullptr, true);
        v.set(712, 1);
        for (int k = 0; k < 80 && (game.systemScreen() || game.menuFading()); ++k) game.tick();
        CHECK_EQ(game.systemScreen() == nullptr, true);
        CHECK_EQ(v.get(701), 2);
        CHECK_EQ(v.str(0), std::string("A"));
        CHECK_EQ(v.str(1), std::string("X"));
    }
    fs::remove_all(dir);
}

// A screen started with `execfes` runs its start in the same update, also where it takes the place of one that
// `endfes` has just ended (the new one may then lie at the very address of the old).
void testExecfesInPlace() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-execfes-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "fes.int", std::ios::binary) << kifFile({
        {"top.fes", fesFile("#DEFINE\nPLANE pl\n#START\nnext A\n#A\nendfes\nexecfes sub\nwait 1\nnext A\n#END\n")},
        {"sub.fes", fesFile("#DEFINE\nPLANE pl\n#START\n$5 += 1\nnext A\n#A\nwait 1000\n#END\n")},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const auto assets = AssetIndex::load(folder);
        VarStore vars;
        auto fes = FesInstance::load(assets, vars, "top", 0);
        CHECK_EQ(fes != nullptr, true);
        for (uint64_t f = 1; fes && f <= 40; ++f) {
            fes->tick(f);
            CHECK_EQ(vars.get(5), static_cast<int32_t>(f));
        }
    }
    fs::remove_all(dir);
}

// Smooth motion of what the scripts draw (fes_ahead.hpp): each frame's way to the next, foreseen by a copy, ends where
// the next one really is, its middle lies between, and what jumps, changes or is moved by statements waits. The script
// that was copied, its variables and the random numbers are those of one that never was.
void testFesAhead() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-fesahead-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string kMotions = "#SUBCOMMAND\noneshot move motMove p[30] px[0] py[0] pz[0] : [0] 0 0 0 [1] [2] [3]\n"
                                 "oneshot fade motFade p[30] p[0] p[0] : [0] [1] [2]\n"
                                 "continue mcmove mcMove p[30] px[0] py[0] pz[0] : [0] 0 0 0 [1] [2] [3]\n";
    std::ofstream(dir / "fes.int", std::ios::binary) << kifFile({
        {"top.fes", fesFile(kMotions + "#DEFINE\nCPLANE slide\nCPLANE loop\nCPLANE fade\nCPLANE hand\nCPLANE tint\nCPLANE jump\nCPLANE rand\nPLANE pl\nCIMAGE on\n"
                            "#OBJECT POS SIZE COLOR PRI DISP\nslide 10,10 50,50 0xffff0000 10 1\nloop 0,100 50,50 0xff00ff00 20 1\n"
                            "fade 0,200 50,50 0x000000ff 30 1\nhand 0,300 50,50 0xffffffff 40 1\ntint 0,400 50,50 0xff101010 50 1\n"
                            "jump 0,500 50,50 0xff202020 60 1\nrand 0,600 50,50 0xff303030 65 1\npl 500,0 100,100 0xff505050 70 1\n"
                            "#OBJECT PL POS SIZE COLOR PRI DISP\non pl 5,5 20,20 0xff404040 1 1\n"
                            "#START\nslide move 40 410 90\nloop mcmove 10 200 100\nfade fade 30 0 255\ntint move 60 300 400\n"
                            "pl move 50 800 100\nexecfes sub\n\\1 = 0\nnext A\n"
                            "#A\n\\1 += 1\nhand pos \\1*7 300\nif (\\1 == 15)\ntint color 0xff909090\nendif\n"
                            "if (\\1 == 20)\njump pos 700 500\nendif\nif (\\1 == 25)\nrand 9 1 1000\nendif\nif (\\1 == 30)\nse stop\nendif\n"
                            "$7 += \\1\nwait 1\nnext A\n#END\n")},
        {"sub.fes", fesFile(kMotions + "#DEFINE\nCPLANE under\n#OBJECT POS SIZE COLOR PRI DISP\nunder 900,0 50,50 0xff0000ff 15 1\n"
                            "#START\nunder move 35 300 50\n$8 = 3\nwait 1000\n#END\n")},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const auto assets = AssetIndex::load(folder);
        struct Quiet final : FesInstance::Host {
            void execKcs(const std::string&) override {}
            void endKcs(const std::string&) override {}
            int32_t kcsExitCode(const std::string&) override { return -1; }
            void retTitle() override {}
            void changeCursor(const std::string&) override {}
            void baseImage(std::vector<FesQuad>) override {}
        };
        Quiet host;
        VarStore vars, plainVars;
        auto fes = FesInstance::load(assets, vars, "top", 0, nullptr, &host);
        auto plain = FesInstance::load(assets, plainVars, "top", 0, nullptr, &host);
        CHECK_EQ(fes != nullptr && plain != nullptr, true);
        DryHost dry(host);
        const auto close = [](float a, float b) { return std::fabs(a - b) <= 0.02f; };
        const auto place = [](const FesQuad& q) { return std::array<float, 9>{q.x[0], q.x[1], q.x[2], q.x[3], q.y[0], q.y[1], q.y[2], q.y[3], q.alpha}; };
        const auto sameList = [&](const std::vector<FesQuad>& a, const std::vector<FesQuad>& b) {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); ++i) {
                if (place(a[i]) != place(b[i]) || a[i].color != b[i].color || a[i].layer != b[i].layer) return false;
            }
            return true;
        };
        // Which quad it is: its plane's PRI, 71 for what is on the last plane.
        const auto which = [](const FesQuad& q) { return q.color == 0xff404040 ? 71 : q.layer; };
        const auto find = [&](const std::vector<FesQuad>& l, int n) {
            for (const auto& q : l) {
                if (which(q) == n) return &q;
            }
            return static_cast<const FesQuad*>(nullptr);
        };
        int stops = 0;
        std::map<int, int> goes;  // frames the middle picture had it on its way
        for (uint64_t f = 1; f <= 70; ++f) {
            fixRandomSeed(static_cast<uint32_t>(f));
            fes->tick(f);
            const int32_t drawn = randomBetween(0, 1 << 20);
            fixRandomSeed(static_cast<uint32_t>(f));
            plain->tick(f);
            CHECK_EQ(randomBetween(0, 1 << 20), drawn);
            const auto now = fes->draw(f);
            CHECK_EQ((sameList(now, plain->draw(f))), true);
            for (int32_t v : {7, 8, 9}) CHECK_EQ(vars.get(v), plainVars.get(v));
            CHECK_EQ(fes->local(1), plain->local(1));

            // The next update foreseen, on a copy of the variables.
            fixRandomSeed(77);
            const int32_t next = randomBetween(0, 1 << 20);
            fixRandomSeed(77);
            const bool on = fes->goesOn(f);
            FesWay way(*fes, f);
            VarStore kept = vars;
            bool stopped = false;
            {
                const auto copy = fes->lookAhead(dry);
                try {
                    copy->tick(f + 1);
                } catch (const FesInstance::Unforeseen&) {
                    stopped = true;
                }
                ParticleEffect::GlobalsAhead particles;
                if (!stopped) way.meet(*copy, particles);
            }
            vars = kept;
            CHECK_EQ(randomBetween(0, 1 << 20), next);  // no number drawn
            CHECK_EQ((sameList(fes->draw(f), now)), true);
            CHECK_EQ((sameList(way.at(0), now)), true);
            stops += stopped;
            CHECK_EQ(stopped, f == 24);  // the random number of the 25th update
            CHECK_EQ(way.moves() && !on, false);

            // (The plain one is a frame ahead for a look, then the same again next time round.)
            const auto half = way.at(0.5f);
            auto real = FesInstance::load(assets, kept, "top", 0, nullptr, &host);
            for (uint64_t k = 1; k <= f + 1; ++k) real->tick(k);
            const auto then = real->draw(f + 1);
            for (const FesQuad& q : half) {
                const FesQuad *a = find(now, which(q)), *b = find(then, which(q));
                if (!a) {  // the first step of a fade in
                    CHECK_EQ((b && q.alpha > 0 && q.alpha < b->alpha), true);
                    continue;
                }
                if (place(q) == place(*a)) continue;
                CHECK_EQ((b != nullptr), true);
                if (!b) continue;
                ++goes[which(q)];
                const auto pa = place(*a), pb = place(*b), pq = place(q);
                for (size_t k = 0; k < 8; ++k) CHECK_EQ((close(pq[k], (pa[k] + pb[k]) / 2)), true);
                CHECK_EQ((std::fabs(pq[8] - (pa[8] + pb[8]) / 2) < 0.002f), true);
            }
        }
        CHECK_EQ(stops, 1);
        // Each on all its steps but the one a copy could not tell.
        CHECK_EQ(goes[10], 39);  // the slide of 40
        CHECK_EQ(goes[15], 34);  // the screen it started, 35
        CHECK_EQ(goes[30], 28);  // the fade of 30 (its first step is looked at above)
        CHECK_EQ(goes[70], 49);  // a plane of 50, and what is on it
        CHECK_EQ(goes[71], 49);
        CHECK_EQ(goes[50], 58);  // 60, not where its colour changes
        CHECK_EQ(goes[20], 62);  // a loop of ten: not the way back
        CHECK_EQ(goes[40], 0);   // set by a statement each frame: no motion of its own
        CHECK_EQ(goes[60], 0);   // a jump
        CHECK_EQ(goes[65], 0);
    }
    fs::remove_all(dir);
}

// What waits and what goes on (FesWay): a piece whose opacity jumps keeps its place on the way, one an input has not
// touched goes on where its script's next update can no longer be told. Looking asks for the config's font without the
// engine's side of it changing (it is saved once a string has it), and knows a sound whose end the script acts on.
void testFesAheadHolds() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-fesholds-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "fes.int", std::ios::binary) << kifFile({
        {"top.fes", fesFile("#SUBCOMMAND\noneshot move motMove p[30] px[0] py[0] pz[0] : [0] 0 0 0 [1] [2] [3]\n"
                            "oneshot fade motFade p[30] p[0] p[0] : [0] [1] [2]\n"
                            "#DEFINE\nCPLANE rows\nCPLANE last\nCPLANE lit\nCPLANE calm\nPLANE pl\nBUTTON go\nSTRING say\n"
                            "SOUND ends\nSOUND told\nSOUND plain\n"
                            "#OBJECT POS SIZE COLOR PRI DISP\nrows 0,100 50,50 0xffff0000 10 1\nlast 0,0 50,50 0xff00ff00 20 1\n"
                            "lit 0,200 50,50 0xff0000ff 30 1\ncalm 0,300 50,50 0xff00ffff 35 1\n#OBJECT POS SIZE PRI DISP\npl 600,0 100,100 40 1\nsay 0,400 600,80 50 1\n"
                            "#OBJECT PL POS SIZE PRI DISP ENABLE\ngo pl 0,0 100,100 5 1 1\n"
                            "#OBJECT GROUP STYPE CHANNEL\nends se 1 1\ntold se 1 2\nplain se 1 3\n"
                            "#START\nsay str Text\nsay draw\nsay fade 1 0 0\nrows move 60 600 100\nlast move 60 600 0\nlit move 60 600 200\ncalm move 60 600 300\n\\1 = 0\nnext A\n"
                            "#A\n\\1 += 1\nif (\\1 == 10)\nlast fade 1 255 0\nendif\nif (\\2 == 1)\nrand 9 1 1000\nendif\nif (\\1 == 40)\nsay fade 1 255 255\nendif\n"
                            "if (\\1 == 50)\nplain load a\nplain play 1\nendif\nif (\\1 == 51)\ntold load a\ntold play 1\nendif\n"
                            "if (\\1 == 52)\ntold stop\nends load a\nends play 1\nendif\nif (\\1 == 100)\nwait told\nendif\nwait 1\nnext A\n"
                            "#go.FOCUS\nlit color 0xffffffff\nrows stop\n\\2 = 1\n#ends.STOP\n$3 = 1\n#END\n")},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const auto assets = AssetIndex::load(folder);
        struct Asked final : FesInstance::Host {
            void execKcs(const std::string&) override {}
            void endKcs(const std::string&) override {}
            int32_t kcsExitCode(const std::string&) override { return -1; }
            void retTitle() override {}
            void changeCursor(const std::string&) override {}
            void baseImage(std::vector<FesQuad>) override {}
            bool soundPlaying(int, int32_t) override { return true; }
            std::string configFont() override { return ++asked, "Face"; }
            std::string configFontNow() override { return "Face"; }
            int asked = 0;
        };
        Asked host;
        DryHost dry(host);
        VarStore vars;
        auto fes = FesInstance::load(assets, vars, "top", 0, nullptr, &host);
        CHECK_EQ(fes != nullptr, true);
        const auto told = [&](FesWay& way, uint64_t f) {
            const VarStore kept = vars;
            const auto copy = fes->lookAhead(dry);
            bool stopped = false;
            try {
                copy->tick(f + 1);
            } catch (const FesInstance::Unforeseen&) {
                stopped = true;
            }
            ParticleEffect::GlobalsAhead particles;
            if (!stopped) way.meet(*copy, particles);
            vars = kept;
            return !stopped;
        };
        const auto find = [](const std::vector<FesQuad>& l, int32_t layer) {
            for (const auto& q : l) {
                if (q.layer == layer) return q;
            }
            return FesQuad{};
        };
        for (uint64_t f = 1; f <= 55; ++f) {
            fes->tick(f);
            CHECK_EQ(fes->actsOnSoundEnd(), f >= 51);  // not the one it neither waits for nor has a `.STOP` of
            fes->goesOn(f);
            FesWay way(*fes, f);
            const bool loads = f >= 49 && f <= 51;  // (a file: no copy reads one)
            CHECK_EQ(told(way, f), !loads);
            CHECK_EQ(host.asked > 0, f >= 40);  // the text is seen from then on
            const auto now = fes->draw(f), half = way.at(0.5f);
            const FesQuad row = find(half, 10), last = find(half, 20);
            if (!loads) CHECK_EQ((std::fabs(row.x[0] - find(now, 10).x[0] - 5) <= 0.51f), true);  // (whole pixels)
            if (f <= 10) {
                // (In the tenth frame it is there, in the next it is not.)
                CHECK_EQ(last.alpha, 1.0f);
                CHECK_EQ(last.x[0], row.x[0]);
            } else {
                CHECK_EQ(last.layer, 0);  // not in the list
            }
        }
        // The pointer comes over the button: one piece has another colour, one stops, the next update cannot be told.
        FesWay before(*fes, 55);
        CHECK_EQ(told(before, 55), true);
        const auto was = before.at(0.4f);
        CHECK_EQ((find(was, 30).x[0] > find(fes->draw(55), 30).x[0]), true);
        FesWay same(*fes, 55);
        same.keep(before);
        CHECK_EQ(same.moves(), true);
        CHECK_EQ(find(same.at(0.4f), 10).x[0], find(was, 10).x[0]);
        CHECK_EQ(find(same.at(0.4f), 30).x[0], find(was, 30).x[0]);
        fes->pointerMove(650, 50);
        FesWay after(*fes, 55);
        CHECK_EQ(told(after, 55), false);
        after.keep(before);
        const auto now = fes->draw(55), then = after.at(0.4f);
        for (int32_t layer : {10, 30}) CHECK_EQ(find(then, layer).x[0], find(now, layer).x[0]);
        CHECK_EQ(find(then, 30).color, 0xffffffffu);
        CHECK_EQ(find(then, 35).x[0], find(was, 35).x[0]);
        CHECK_EQ((find(then, 35).x[0] > find(now, 35).x[0]), true);
        fes->pointerMove(0, 700);
    }
    fs::remove_all(dir);
}

// At a choice the choice screen and the window script are two scripts side by side, ranked in the
// engine's one input list (kcTaskInput): a confirm dialog the window starts, its low button at
// `basebtnpri 50000`, is over the options' buttons (PRI 10000), so the press goes to the window and
// its dialog, not to the option under it; with no dialog the option is the only entry there.
void testChoiceWindowDialogRank() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-seldlg-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "fes.int", std::ios::binary) << kifFile({
        {"sel.fes", fesFile("#DEFINE\nBUTTON opt\n#OBJECT SIZE POS PRI\nopt 400,60 400,400 10000\n"
                            "#START\nnext WAIT\n#WAIT\n$3 = _CLICK_L_\nnext WAIT\n#opt.PUSH_L\n$1 += 1\n#opt.RELEASE_L\n$4 += 1\n#END\n")},
        {"win.fes", fesFile("#DEFINE\nBUTTON qs\n#OBJECT SIZE POS PRI\nqs 40,20 600,680 209\n"
                            "#START\nnext WAIT\n#WAIT\n#OPEN\nexecfes dlg\nnext WAIT\n#END\n")},
        {"dlg.fes", fesFile("#DEFINE\nBUTTON no\n#OBJECT SIZE POS PRI\nno 100,40 700,410 51500\n"
                            "#START\nbasebtnpri 50000\nsendbtn 0\nnext WAIT\n#WAIT\n#no.PUSH_L\n$2 += 1\n#END\n")},
    });
    nyan::DirectoryGameFolder folder(dir.string());
    const auto assets = AssetIndex::load(folder);
    VarStore vars;
    auto sel = FesInstance::load(assets, vars, "sel", 0);
    auto win = FesInstance::load(assets, vars, "win", 0);
    CHECK_EQ(sel && win, true);
    if (sel && win) {
        sel->tick(1), win->tick(1);
        sel->tick(2), win->tick(2);
        auto over = [&](float x, float y) {
            auto w = win->inputRankAt(x, y, true);
            auto s = sel->inputRankAt(x, y, true);
            return w && s && w->above(*s);
        };
        // No dialog: the option alone at its place, the window's button alone at its own.
        CHECK_EQ(over(500, 420), false);
        CHECK_EQ(win->inputRankAt(500, 420, true).has_value(), false);
        CHECK_EQ(sel->inputRankAt(610, 685, true).has_value(), false);
        CHECK_EQ(win->inputRankAt(610, 685, true).has_value(), true);
        // The Confirm key: offered to both scripts by priority, whose press is the button's with the
        // focus. None: neither takes it, and each script hears `_CLICK_L_` -1.
        auto confirm = [&] {
            std::vector<FesInstance::KeyEntry> entries;
            win->keyEntries(entries), sel->keyEntries(entries);
            return FesInstance::keyPress(std::move(entries));
        };
        CHECK_EQ(confirm(), false);
        sel->tick(3), win->tick(3);
        CHECK_EQ(vars.get(3), -1);
        CHECK_EQ(vars.get(1), 0);
        sel->pointerMove(500, 420);
        CHECK_EQ(confirm(), true);
        CHECK_EQ(vars.get(1), 1);
        CHECK_EQ(vars.get(4), 0);
        sel->keyRelease(), win->keyRelease();
        sel->keyRelease();
        CHECK_EQ(vars.get(4), 1);
        vars.set(1, 0);
        // The window's dialog: over the option, both where its "no" is and where nothing of it is.
        win->invoke("OPEN");
        win->tick(4), sel->tick(4);
        // It keeps the key from the option, which still has the focus here.
        CHECK_EQ(confirm(), true);
        CHECK_EQ(vars.get(1), 0);
        CHECK_EQ(vars.get(2), 0);
        CHECK_EQ(win->childRunning(), true);
        CHECK_EQ(over(720, 420), true);
        CHECK_EQ(over(500, 420), true);
        CHECK_EQ(win->click(720, 420, false), true);
        CHECK_EQ(vars.get(2), 1);
        CHECK_EQ(vars.get(1), 0);
        // A sleeping script has no entry.
        sel->setAsleep(true);
        CHECK_EQ(sel->inputRankAt(500, 420, true).has_value(), false);
    }
    fs::remove_all(dir);
}

// Window styles the engine finds wanting. sscript makes the window from the style's own record and
// script (no stand-in style); a POS2 / SIZE2 reference to a picture or frame that is not there reads
// 0, 0 (cs2.exe 0x62b080 / 0x62b310), so the text and name strings have no size; a script that is
// not there leaves the window task empty (0x62cc29); a script without a text object has no layout.
// A plane cut to its own size shows only what lies in it (0x65c810: the plane is a surface of its
// size, none when 0 x 0). A save from before version 43 started the window with the old built-in
// name, now "default".
void testWindowThemeMissingParts() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-wndmiss-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    // An HG-3 file of frame headers only: id, x, y, w, h (canvas 1280 x 720).
    auto hg3 = [](const std::vector<std::array<int32_t, 5>>& frames) {
        std::string out = "HG-3";
        putLE32(out, 12);
        putLE32(out, 0x300);
        for (size_t i = 0; i < frames.size(); ++i) {
            const auto& f = frames[i];
            std::string tag = std::string("stdinfo", 7) + '\0';
            putLE32(tag, 0);
            putLE32(tag, 40);
            for (int32_t v : {f[3], f[4], 32, f[1], f[2], 1280, 720, 1, f[1], f[2]}) putLE32(tag, static_cast<uint32_t>(v));
            putLE32(out, i + 1 == frames.size() ? 0 : static_cast<uint32_t>(8 + tag.size()));
            putLE32(out, static_cast<uint32_t>(f[0]));
            out += tag;
        }
        return out;
    };
    const std::string window = "#DEFINE\nPLANE pl\nSTRING str\nSTRING name\n"
                               "#OBJECT SIZE2 POS\npl $str900:0 0,0\n"
                               "#OBJECT POS2 SIZE2 PL\nstr $str900:1 $str900:1 pl\nname $str900:2 $str900:2 pl\n"
                               "#START\nnext WAIT\n#WAIT\n#MES_SETSTRING\nstr apend $str1000\n#END\n";
    std::ofstream(dir / "fes.int", std::ios::binary) << kifFile({
        {"wnd.fes", fesFile(window)},
        // Faces placed at an object outside any plane, a frame of another picture than the window's, on a
        // plane whose own frame the picture lacks (0,0).
        {"face.fes", fesFile("#DEFINE\nPLANE pl\nPLANE fpl\nSTRING str\nIMAGE fbase\nDIFIMAGE face[2]\n"
                             "#OBJECT SIZE2 POS\npl $str900:0 0,0\n"
                             "#OBJECT POS2 SIZE2\nfpl $str900:9 base:5\n"
                             "#OBJECT POS2 SIZE2 PL\nstr $str900:1 $str900:1 pl\n"
                             "#OBJECT FILE ID.0 DISP\nfbase base 6 0\n"
                             "#OBJECT PL DISP\nface fpl 0\n"
                             "#START\nfbase getpos2 850 851\n\\120 = $850\n\\121 = $851\nnext WAIT\n#WAIT\n"
                             "#MES_SETSTRING\nstr apend $str1000\n#MES_SETFACE\nface[\\0] pos \\120+\\2 \\121+\\3\n#END\n")},
        {"bare.fes", fesFile("#DEFINE\nPLANE pl\n#OBJECT SIZE2 POS\npl $str900:0 0,0\n#START\nnext WAIT\n#WAIT\n#END\n")},
        {"clip.fes", fesFile("#DEFINE\nPLANE a\nPLANE z\nIMAGE in\nIMAGE out\nIMAGE gone\n"
                             "#OBJECT SIZE POS PRI\na 10,10 100,100 10\nz 0,0 300,300 20\n"
                             "#OBJECT FILE ID.0 PL POS PRI DISP\nin pic 0 a 0,0 1 1\nout pic 0 a 50,50 2 1\ngone pic 0 z 0,0 3 1\n"
                             "#START\nnext WAIT\n#WAIT\n#END\n")},
    });
    std::ofstream(dir / "image.int", std::ios::binary) << kifFile({
        {"full.hg3", hg3({{0, 0, 420, 1280, 300}, {1, 300, 560, 800, 120}, {2, 300, 520, 200, 30}})},
        {"tiny.hg3", hg3({{0, 0, 0, 2, 2}})},
        {"base.hg3", hg3({{5, 0, 430, 250, 290}, {6, 12, 284, 8, 8}})},
        {"pic.hg3", hg3({{0, 0, 0, 40, 40}})},
    });
    std::ofstream(dir / "theme.int", std::ios::binary) << kifFile({
        {"theme.xml", "<document>"
                      "<plain><mes><script>wnd.fes</script><img00>full.hg3</img00></mes></plain>"
                      "<faced><mes><script>face.fes</script><img00>full.hg3</img00></mes></faced>"
                      "<frameless><mes><script>wnd.fes</script><img00>tiny.hg3</img00></mes></frameless>"
                      "<pictureless><mes><script>wnd.fes</script><img00>lost.hg3</img00></mes></pictureless>"
                      "<scriptless><mes><script>lost.fes</script><img00>full.hg3</img00></mes></scriptless>"
                      "<textless><mes><script>bare.fes</script><img00>full.hg3</img00></mes></textless>"
                      "</document>"},
        // A picture named through a variable with its extension: found as without, whole to a `strcmp`.
        {"named.fes", fesFile("#DEFINE\nPLANE pl\n#OBJECT SIZE2 PRI DISP\npl $str900:1 10 1\n"
                              "#START\nstrcmp 10 $str900 full.hg3\nstrcmp 11 $str900 full\npl getsize 12 13\nnext WAIT\n#WAIT\nnothing\n#END\n")},
        {"placed.fes", fesFile("#DEFINE\nPLANE q\n#OBJECT SIZE2 POS2 PRI DISP\nq full:1 full:2 11 1\n"
                               "#START\ndecode\nnext WAIT\n#WAIT\nnothing\n#MES_POS\nq pos \\0 \\1\n#END\n")},
        {"noted.fes", fesFile("#DEFINE\nPLANE pl\nPLANE q\n#OBJECT SIZE2 POS2 PRI DISP\npl full:1 full:2 10 1\nq full:1 full:2 11 1\n"
                              "#START\nq getpos 20 21\npl pos 7 7\ndecode\npl getpos 22 23\npl pos 9 9\nq pos 3 3\nnext WAIT\n#WAIT\n"
                              "pl getpos 24 25\n#END\n")},
        {"theme2.xml", "<document><plain><mes><script>wnd.fes</script><img00>tiny.hg3</img00><img01>base</img01></mes></plain></document>"},
    });
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const auto assets = AssetIndex::load(folder);
        const WindowTheme theme = loadWindowTheme(assets, 1280, 720);
        {
            VarStore vars;
            vars.setStr(900, "full.hg3");
            auto fes = FesInstance::load(assets, vars, "named", 0, nullptr, nullptr);
            CHECK_EQ(fes != nullptr, true);
            for (uint64_t f = 1; fes && f < 5; ++f) fes->tick(f);
            CHECK_EQ(vars.get(10), 0);
            CHECK_EQ(vars.get(11) != 0, true);
            CHECK_EQ(vars.get(12), 800);
            CHECK_EQ(vars.get(13), 120);
        }
        {
            // A noted POS2 counts from the `decode`: over the `pos` before it, not the one after.
            VarStore vars;
            for (int i = 20; i < 26; ++i) vars.set(i, -1);
            auto fes = FesInstance::load(assets, vars, "noted", 0, nullptr, nullptr);
            CHECK_EQ(fes != nullptr, true);
            for (uint64_t f = 1; fes && f < 5; ++f) fes->tick(f);
            const int want[6] = {0, 0, 300, 520, 9, 9};
            for (int i = 0; i < 6; ++i) CHECK_EQ(vars.get(20 + i), want[i]);
            // The host's place before START stands.
            fes = FesInstance::load(assets, vars, "placed", 0, nullptr, nullptr);
            CHECK_EQ(fes != nullptr, true);
            if (fes) {
                fes->invoke("MES_POS", {30, 40});
                for (uint64_t f = 1; f < 5; ++f) fes->tick(f);
                int32_t x = 0, y = 0;
                CHECK_EQ(fes->objectPosition("q", 4, x, y), true);
                CHECK_EQ(x, 30);
                CHECK_EQ(y, 40);
            }
        }
        // The theme asked for by name, the first one without; what a script gets keeps the name as written.
        for (const auto& [file, name] : std::map<std::string, std::string>{{"", "full.hg3"}, {"theme2.xml", "tiny.hg3"}, {"theme.xml", "full.hg3"}, {"none.xml", "full.hg3"}, {"wnd.fes", "full.hg3"}}) {
            const WindowTheme named = loadWindowTheme(assets, 1280, 720, file);
            const WindowLayout* p = named.find("plain");
            CHECK_EQ(p ? p->imageNames[0] : "", name);
            CHECK_EQ(p ? p->images[0] : "", name.substr(0, 4));
            CHECK_EQ(p ? p->imageNames[1] : "", std::string(name == "tiny.hg3" ? "base" : ""));
        }
        const WindowLayout* plain = theme.find("plain");
        CHECK_EQ(plain != nullptr, true);
        if (plain) {
            CHECK_EQ(plain->script, std::string("wnd"));
            CHECK_EQ(plain->text.x == 300 && plain->text.y == 560 && plain->text.w == 800 && plain->text.h == 120, true);
            CHECK_EQ(plain->name.w == 200 && plain->name.h == 30, true);
            CHECK_EQ(plain->nameHidden, false);
        }
        const WindowLayout* faced = theme.find("faced");
        CHECK_EQ(faced != nullptr, true);
        if (faced) {
            CHECK_EQ(faced->faceClip.x == 0 && faced->faceClip.y == 0 && faced->faceClip.w == 250 && faced->faceClip.h == 290, true);
            CHECK_EQ(faced->faceX, 12);
            CHECK_EQ(faced->faceY, 284);
        }
        // Frames the picture lacks, or no picture: the script still runs, its strings of no size.
        for (const char* style : {"frameless", "pictureless"}) {
            const WindowLayout* L = theme.find(style);
            CHECK_EQ(L != nullptr, true);
            if (!L) continue;
            CHECK_EQ(L->script, std::string("wnd"));
            CHECK_EQ(L->text.w == 0 && L->text.h == 0, true);
            CHECK_EQ(L->nameHidden, true);
            CHECK_EQ(L->name.w == 0 && L->name.h == 0, true);
        }
        // No script: the style is there, its window task empty.
        const WindowLayout* scriptless = theme.find("scriptless");
        CHECK_EQ(scriptless != nullptr && scriptless->script.empty(), true);
        CHECK_EQ(scriptless != nullptr && scriptless->image == "full", true);
        // A script without a text object, and a style the XML lacks: no layout, no stand-in.
        CHECK_EQ(theme.find("textless") == nullptr, true);
        CHECK_EQ(theme.find("absent") == nullptr, true);
        CHECK_EQ(theme.find("default") == nullptr, true);

        // A plane cut to its size: the image in it clipped to its 10 x 10, the one past it dropped,
        // and nothing of a plane of no size; uncut, all three as they are.
        VarStore vars;
        auto count = [](const std::vector<FesQuad>& quads) {
            int n = 0;
            for (const auto& q : quads) n += q.texture == "pic#0";
            return n;
        };
        auto fes = FesInstance::load(assets, vars, "clip", 0);
        CHECK_EQ(fes != nullptr, true);
        if (fes) {
            fes->tick(1);
            auto quads = fes->draw(1);
            CHECK_EQ(count(quads), 3);
            fes->setSizeClip({"a", "z"});
            quads = fes->draw(1);
            CHECK_EQ(count(quads), 1);
            for (const auto& q : quads) {
                if (q.texture != "pic#0") continue;
                CHECK_EQ(q.clip, true);
                CHECK_EQ(q.clipX == 100 && q.clipY == 100 && q.clipW == 10 && q.clipH == 10, true);
            }
            fes->setSizeClip({});
            CHECK_EQ(count(fes->draw(1)), 3);
        }
    }
    fs::remove_all(dir);

    // A save from before version 43: the old built-in first style is "default"; from 43 on a style
    // is kept as named.
    SaveFile s;
    s.resume.pending.window.style = "meswnd";
    auto data = encodeSave(s, 0);
    CHECK_EQ(decodeSave(data, 0).resume.pending.window.style, std::string("meswnd"));
    data[4] = 42;
    CHECK_EQ(decodeSave(data, 0).resume.pending.window.style, std::string("default"));
    s.resume.pending.window.style = "other";
    data = encodeSave(s, 0);
    data[4] = 42;
    CHECK_EQ(decodeSave(data, 0).resume.pending.window.style, std::string("other"));
}

// The window theme: adv.xml's etc/defwnd until the player picks another, kept in the global data and in
// each save, whose load brings its own back.
void testWindowTheme() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-theme-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir / "save");
    auto theme = [](const char* script) {
        return std::string("<document><default><mes><script>") + script + "</script><img00>wimg</img00></mes></default></document>";
    };
    std::string picture = "HG-3";
    putLE32(picture, 12);
    putLE32(picture, 0x300);
    putLE32(picture, 0);
    putLE32(picture, 0);
    picture += std::string("stdinfo", 7) + '\0';
    putLE32(picture, 0);
    putLE32(picture, 40);
    for (int32_t x : {1280, 200, 32, 0, 0, 1280, 720, 1, 0, 0}) putLE32(picture, static_cast<uint32_t>(x));
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"adv.xml", "<document><sysstr><wndtheme>800</wndtheme></sysstr><etc><defwnd>wb.xml</defwnd></etc>"
                    "<save><quicksave><start>10</start><count>1</count></quicksave></save></document>"},
        {"wimg.hg3", picture},
        {"wa.xml", theme("a.fes")},
        {"wb.xml", theme("b.fes")},
        {"a.fes", fesFile("#DEFINE\nSTRING str\n#OBJECT SIZE POS\nstr 800,100 100,50\n#START\n$700 = 1\n#END\n")},
        {"b.fes", fesFile("#DEFINE\nSTRING str\n#OBJECT SIZE POS\nstr 800,100 100,50\n#START\n$700 = 2\n#END\n")},
        {"c.cst", cstFile({{T::Message, "One"}, {T::Input, ""}})},
    });
    auto open = [&] {
        auto g = std::make_unique<Game>(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        g->setSaveDirectory((dir / "save").string());
        return g;
    };
    auto run = [](Game& g, int frames = 60) {
        for (int i = 0; i < frames; ++i) g.tick();
    };
    {
        auto g = open();
        g->playScene("c");
        run(*g);
        CHECK_EQ(g->vars().str(800), std::string("wb.xml"));
        CHECK_EQ(g->vars().get(700), 2);
        CHECK_EQ(g->quickSave(), true);
        g->vars().setStr(800, "wa.xml");  // picked in the settings
        run(*g);
        CHECK_EQ(g->vars().get(700), 1);
        g->saveGlobal();
    }
    auto g = open();
    g->playScene("c");
    run(*g);
    CHECK_EQ(g->vars().str(800), std::string("wa.xml"));
    CHECK_EQ(g->vars().get(700), 1);
    CHECK_EQ(g->quickLoad(), true);
    run(*g, 200);
    CHECK_EQ(g->vars().str(800), std::string("wb.xml"));
    CHECK_EQ(g->vars().get(700), 2);
    fs::remove_all(dir);
}

// `fesds` slots: sscript's `_SYS_SHOW` around the screens, the slot records a save keeps and what a
// load does with them (slots 0 and 1 again where a != 0, 2 and 3 untouched).
void testDisplaySlots() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-fesds-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    // The card adds its \0 to $600 as it starts; each `_SYS_SHOW` adds 1 to $601, and 100 more for 1
    // (flags the loads below keep: 512-1023).
    const std::string card = "#START\n$600 = $600 + \\0\nnext WAIT\n#WAIT\n#_SYS_SHOW\n$601 = $601 + 1 + \\0 * 100\n#END\n";
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
        {"card.fes", fesFile(card)},
        {"quick.fes", fesFile("#START\n$602 = $602 + 1\nexit 0\n#END\n")},
        // As Happiness 2's place card: hidden, it goes out (its `next` takes the script's flow).
        {"goes.fes", fesFile("#START\nnext WAIT\n#WAIT\n#OUT\n$603 = 1\nexit 0\n#_SYS_SHOW\nif (\\0==0)\nnext OUT\nendif\n#END\n")},
        {"go.cst", cstFile({{T::Command, "fesds 0 0 1 goes"}, {T::Message, "Go"}, {T::Input, ""}})},
        {"told.fes", fesFile("#START\n$610 = $610 * 10 + \\0\n$611 = $611 * 10 + \\1\nexit 5\n#END\n")},
        {"told.cst", cstFile({{T::Command, "#100 = 3"},
                              {T::Command, "fex sel told 612 #100 4"},
                              {T::Command, "fex end"},
                              {T::Command, "fex inf told 6 7"},
                              {T::Message, "Go"},
                              {T::Input, ""}})},
        {"ds.cst", cstFile({{T::Command, "fesds 0 1 1 card 7"},
                            {T::Command, "fesds 1 0 1 card 8 3"},
                            {T::Command, "fesds 2 1 0 card 9"},
                            {T::Command, "fesds 3 1 0 quick"},
                            {T::Message, "One"},
                            {T::Input, ""},
                            {T::Command, "fesjs scr"},
                            {T::Message, "Two"},
                            {T::Input, ""}})},
    });
    {
        // The numbers after `fex sel <script> <var>` and `fex inf <script>` are the screen's \0, \1.
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("told");
        for (int i = 0; i < 20 && p.state() != ScenePlayer::State::Input; ++i) p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        CHECK_EQ(vars.get(610), 36);
        CHECK_EQ(vars.get(611), 47);
        CHECK_EQ(vars.get(612), 5);
    }
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.setFesLoader([&](const std::string& name, uint64_t frame) {
            return FesInstance::create(assets, vars, name, FesScript::parse("#START\nwait 3\nexit 0\n#END\n"), frame);
        });
        p.start("ds");
        p.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        CHECK_EQ(vars.get(600), 7 + 8 + 9);
        CHECK_EQ(vars.get(602), 1);  // its start ran; it exited, so the slot is empty
        const auto& ds = p.displayScripts();
        CHECK_EQ(ds[0] && ds[1] && ds[2] && !ds[3], true);

        // Every running script hears it (\0 = 0, then 1).
        p.showDisplayScripts(false);
        CHECK_EQ(vars.get(601), 3);
        p.showDisplayScripts(true);
        CHECK_EQ(vars.get(601), 3 + 303);

        // The save keeps slots 0 and 1, as started.
        auto r = p.capture();
        CHECK_EQ(r.has_value(), true);
        CHECK_EQ(r->displaySlots.size(), size_t{2});
        const auto& s1 = r->displaySlots.at(1);
        CHECK_EQ(s1.script, std::string("card"));
        CHECK_EQ(s1.a, 0);
        CHECK_EQ(s1.b, 1);
        CHECK_EQ(s1.numbers[0], 8);
        CHECK_EQ(s1.numbers[1], 3);
        CHECK_EQ(s1.numbers[2], 0);
        SaveFile f;
        f.resume = *r;
        SaveFile g = decodeSave(encodeSave(f, p.frame()), p.frame());
        CHECK_EQ(g.resume.displaySlots == r->displaySlots, true);

        // A load: slot 0 (a = 1) starts again, slot 1 (a = 0) stays empty, slot 2 runs on.
        const FesInstance* third = ds[2].get();
        vars.set(600, 0);
        p.load(g.resume, 512, 1024);
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        CHECK_EQ(vars.get(600), 7);
        CHECK_EQ(ds[0] != nullptr && !ds[1] && ds[2].get() == third, true);

        // A `fes` / `fesjs` screen hides them as it opens and shows them as it closes.
        vars.set(601, 0);
        p.revealAll();
        p.advance();
        p.tick();
        CHECK_EQ(p.overlay() != nullptr, true);
        CHECK_EQ(vars.get(601), 2);
        for (int k = 0; k < 20 && p.overlay(); ++k) p.tick();
        CHECK_EQ(p.overlay() == nullptr, true);
        CHECK_EQ(vars.get(601), 2 + 202);

        // The log's jump ends them all; the story's end too.
        p.endDisplayScripts();
        CHECK_EQ(!ds[0] && !ds[1] && !ds[2] && !ds[3], true);
        p.start("ds");
        p.tick();
        p.stop();
        CHECK_EQ(!ds[0] && !ds[1] && !ds[2] && !ds[3], true);

        p.start("go");
        p.tick();
        CHECK_EQ(ds[0] != nullptr, true);
        p.showDisplayScripts(true);
        p.tick();
        CHECK_EQ(ds[0] != nullptr && vars.get(603) == 0, true);
        p.showDisplayScripts(false);
        p.tick();
        CHECK_EQ(ds[0] == nullptr && vars.get(603) == 1, true);
    }
    fs::remove_all(dir);

    // A save from before version 39 has no slot records.
    SaveFile s;
    s.resume.scene = "op";
    s.resume.voiceMuted = 0x1122334455667788ull;
    auto data = encodeSave(s, 0);
    const uint8_t mark[8] = {0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
    auto at = std::search(data.begin(), data.end(), std::begin(mark), std::end(mark));
    CHECK_EQ(at != data.end(), true);
    if (at != data.end()) {
        data.erase(at + 8, at + 24);  // the counts of slot records, loop positions and delays (0 each; 40)
                                      // and once-played sounds (42)
        data[4] = 38;
        SaveFile old = decodeSave(data, 0);
        CHECK_EQ(old.resume.voiceMuted, 0x1122334455667788ull);
        CHECK_EQ(old.resume.displaySlots.empty(), true);
        CHECK_EQ(old.resume.scene, std::string("op"));
    }
}

void testKeyOrder() {
    using nyan::cs2::KeyMap;
    // The first slot's bindings by action number, then the second's: a right click is the save menu,
    // then the settings, then hiding the window (the order the Grisaia games' keys give).
    auto doc = nyan::parseXml(
        "<document><KEYCUSTOMIZE>"
        "<key01><keyboard1>27</keyboard1><mouse1>3</mouse1></key01>"
        "<key03><keyboard1>32</keyboard1><keyboard2>27</keyboard2><mouse1>0</mouse1><mouse2>3</mouse2></key03>"
        "<key19><keyboard1>27</keyboard1><mouse1>3</mouse1></key19>"
        "<key23><keyboard1>27</keyboard1><mouse1>3</mouse1></key23>"
        "<key29><keyboard1>119</keyboard1></key29>"
        "<key15><keyboard1>9</keyboard1><keyboard2>0</keyboard2><keyboard3>119</keyboard3></key15>"
        "</KEYCUSTOMIZE></document>");
    const KeyMap m = KeyMap::parse(doc->child("document"));
    CHECK_EQ(m.actions(KeyMap::RightButton, true), (std::vector<int>{1, 19, 23, 3}));
    CHECK_EQ(m.actions(27, false), (std::vector<int>{1, 19, 23, 3}));
    CHECK_EQ(m.actions(32, false), (std::vector<int>{3}));
    CHECK_EQ(m.actions(119, false), (std::vector<int>{29, 15}));
    CHECK_EQ(m.actions(0, true).empty(), true);
}

// The story's reading modes as each sscript has them: the held Force Skip key under `keyskip`,
// ctrlmode, auto and the scene's `auto on`; the focus loss; key skip off with `frameoff` turning every
// window command off.
void testStoryInputModes() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    // A made-up sscript: the skip test (a switch on `keyskip` with cases 0, 1, 2, two asks for key 12,
    // then the auto tests up to `ret 0, 0`), and a message case. Operand types: 3 a number, 0x33 memory.
    auto kcs = [](bool autoNumber, bool focusCase) {
        std::string code;
        auto ins = [&](uint8_t op, std::initializer_list<std::pair<uint8_t, uint32_t>> args) {
            code.push_back(static_cast<char>(op));
            for (auto [type, v] : args) {
                code.push_back(static_cast<char>(type));
                putLE32(code, v);
            }
        };
        const uint8_t num = 3, mem = 0x33, sp = 0x63;
        ins(0x25, {{mem, 0x28708}});
        ins(0x33, {});
        for (uint32_t k = 0; k < 3; ++k) ins(0x34, {{num, k}, {num, 100}});
        ins(0x29, {{num, 100}});
        for (int k = 0; k < 2; ++k) ins(0x25, {{num, 12}}), ins(0x2b, {{num, 285}, {num, 4}});
        ins(0x25, {{mem, 0x800059b0u}});
        ins(0x27, {{num, 100}});
        if (autoNumber) {
            ins(0x0c, {{mem, 0x28860}});
            ins(0x0d, {{mem, 0x28854}, {sp, 0}});
        } else {
            ins(0x0e, {{mem, 0x20b70}, {mem, 0x8000009cu}});
        }
        ins(0x2c, {{num, 4}, {num, 0}});
        ins(0x2c, {{num, 0}, {num, 0}});
        // After the function's end: not its tests.
        ins(0x0c, {{mem, 0x28860}});
        ins(0x0d, {{mem, 0x28854}, {sp, 0}});
        ins(0x25, {{num, 0xffff0019u}});  // a push, not a case
        if (focusCase) ins(0x34, {{num, 0xffff0019u}, {num, 100}});
        std::string out(0x34, '\0');
        std::copy_n("KCS", 4, out.begin());
        out[4 + 2 * 4] = 0x34;
        for (int b = 0; b < 4; ++b) out[4 + 3 * 4 + static_cast<size_t>(b)] = static_cast<char>(code.size() >> (8 * b));
        uLongf size = compressBound(static_cast<uLong>(code.size()));
        std::string z(size, '\0');
        compress(reinterpret_cast<Bytef*>(z.data()), &size, reinterpret_cast<const Bytef*>(code.data()), static_cast<uLong>(code.size()));
        return out + z.substr(0, size);
    };
    auto bytes = [](const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); };
    CHECK_EQ(kcsSkipTestReadsAutoNumber(bytes(kcs(true, true))), true);
    CHECK_EQ(kcsSkipTestReadsAutoNumber(bytes(kcs(false, true))), false);  // the later lnot / land are past its end
    CHECK_EQ(kcsSkipTestReadsAutoNumber(std::vector<uint8_t>(8, 0)), false);
    CHECK_EQ(kcsCaseSites(bytes(kcs(true, true)), static_cast<int32_t>(0xffff0019u)), size_t{1});
    CHECK_EQ(kcsCaseSites(bytes(kcs(true, false)), static_cast<int32_t>(0xffff0019u)), size_t{0});

    // A style the theme lacks has no layout: the engine's style reader clears the style and fills it
    // only from the theme's own entry (no substitute), so no "default" window stands in for it.
    {
        WindowTheme theme;
        theme.styles["default"].script = "plainwnd";
        theme.styles["quiet"].script = "plainwnd";  // its text box of no size
        CHECK_EQ(theme.find("default") != nullptr, true);
        CHECK_EQ(theme.find("quiet") != nullptr && theme.find("quiet")->text.w <= 0, true);
        CHECK_EQ(theme.find("absent") == nullptr, true);
        CHECK_EQ(theme.find("") == nullptr, true);
    }

    // Window commands: key skip off with `frameoff` turns them all off, after the skip, auto and
    // Skip to Next Option rules and not at a choice; with btnmode those two rules are not there.
    {
        const AssetIndex assets;
        VarStore vars;
        WindowTheme theme;
        FesInstance::Config config;
        WindowScript w(assets, vars, theme, config);
        auto on = [&] {
            std::string s;
            for (int k = 0; k < 12; ++k) s += w.slotOn(k) ? '1' : '0';
            return s;
        };
        WindowScript::Availability a;
        a.keySkipOff = true;
        w.setAvailability(a);
        CHECK_EQ(on(), std::string("111101111010"));  // the window up: as usual (no previous choice, voice, quick save)
        a.frameOff = true;
        w.setAvailability(a);
        CHECK_EQ(on(), std::string("000000000000"));
        w.setMode(1);
        CHECK_EQ(on(), std::string("010000000000"));  // auto's rule comes first
        w.setMode(2);
        CHECK_EQ(on(), std::string("100000000000"));
        w.setButtonMode(true);
        CHECK_EQ(on(), std::string("000000000000"));
        w.setButtonMode(false);
        w.setMode(0);
        a.choice = true;
        w.setAvailability(a);
        CHECK_EQ(on(), std::string("001001111010"));  // the choice's rule
        a.choice = false;
        a.jumping = true;
        w.setAvailability(a);
        CHECK_EQ(on(), std::string("000100000000"));
        a.jumping = false;
        a.keySkipOff = a.frameOff = false;
        // The Force Skip key held (counted or not): every command off, after the other rules.
        a.forceKeyHeld = true;
        w.setAvailability(a);
        CHECK_EQ(on(), std::string("000000000000"));
        w.setMode(1);
        CHECK_EQ(on(), std::string("010000000000"));  // auto's rule first
        w.setMode(2);
        CHECK_EQ(on(), std::string("100000000000"));  // skip mode's
        w.setMode(0);
        w.setButtonMode(true);
        CHECK_EQ(on(), std::string("111101111010"));  // no such rule with btnmode
        w.setButtonMode(false);
        a.choice = true;
        w.setAvailability(a);
        CHECK_EQ(on(), std::string("001001111010"));  // the choice's rule first
        a.choice = false;
        a.forceKeyHeld = false;
        // The scene's `auto on`: auto's rule, whose own button is off too.
        a.sceneAuto = true;
        w.setAvailability(a);
        CHECK_EQ(on(), std::string("000000000000"));
        w.setMode(1);
        CHECK_EQ(on(), std::string("000000000000"));  // the player's auto as well
        w.setMode(2);
        CHECK_EQ(on(), std::string("100000000000"));  // skip mode's rule comes before
        w.setMode(0);
        w.setButtonMode(true);
        CHECK_EQ(on(), std::string("111101111010"));
        w.setButtonMode(false);
        a.choice = true;
        w.setAvailability(a);
        CHECK_EQ(on(), std::string("001001111010"));
        a.choice = a.sceneAuto = false;
        w.setAvailability(a);
        w.setMode(1);
        CHECK_EQ(on(), std::string("010000000000"));  // the player's auto alone keeps its button
        w.setMode(0);
        CHECK_EQ(on(), std::string("111101111010"));
    }

    const fs::path dir = fs::temp_directory_path() / ("nyan-modes-" + std::to_string(::getpid()));
    for (const bool newer : {true, false}) {
        fs::remove_all(dir);
        fs::create_directories(dir);
        std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
            {"sscript.kcs", kcs(newer, newer)},
            {"fs.cst", cstFile({{T::Message, "One"},
                                {T::Input, ""},
                                {T::Command, "keyskip off"},
                                {T::Command, "frameoff"},
                                {T::Message, "Two"},
                                {T::Input, ""},
                                {T::Command, "keyskip ctrl"},
                                {T::Message, "Three"},
                                {T::Input, ""},
                                {T::Command, "keyskip"},
                                {T::Command, "auto on"},
                                {T::Message, "Four"},
                                {T::Input, ""},
                                {T::Command, "auto off"},
                                {T::Message, "Five"},
                                {T::Input, ""},
                                {T::Command, "keyskip ctrl"},
                                {T::Message, "Six"},
                                {T::Input, ""},
                                {T::Command, "keyskip"},
                                {T::Command, "auto on 3 2 -1 0"},
                                {T::Message, "Seven"},
                                {T::Input, ""},
                                {T::Command, "auto on 3 2 -1 1"},
                                {T::Message, "Eight"},
                                {T::Input, ""}})},
        });
        Game game(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr);
        auto& p = game.player();
        auto& conf = game.config_store();
        auto next = [&] {
            p.revealAll();
            p.advance();
            game.tick();
        };
        game.playScene("fs");
        game.tick();
        CHECK_EQ(p.state(), ScenePlayer::State::Input);
        CHECK_EQ(p.keySkip(), 1);
        CHECK_EQ(game.forceSkipCounts(false), true);
        // The window's FORCESKIP flag (`send 0x300 0 <0/1>`): off, the key counts nowhere; skip
        // mode still does.
        CHECK_EQ(game.forceSkipEnabled(), true);  // on from the boot
        CHECK_EQ(game.request(0x300, 0, 0), true);
        CHECK_EQ(game.forceSkipEnabled(), false);
        CHECK_EQ(game.forceSkipCounts(false), false);
        CHECK_EQ(game.skipModeCounts(false), true);
        CHECK_EQ(game.request(0x300, 0, 1), true);
        CHECK_EQ(game.forceSkipCounts(false), true);
        CHECK_EQ(game.forceSkipCounts(true), false);  // in auto with autoleft off
        conf["autoleft"] = 1;
        CHECK_EQ(game.forceSkipCounts(true), true);
        conf["autoleft"] = 0;
        conf["ctrlmode"] = 1;
        CHECK_EQ(game.forceSkipCounts(false), false);  // unread text
        conf["ctrlmode"] = 0;
        CHECK_EQ(game.focusLossStopsModes(), false);  // activewindow 1
        conf["activewindow"] = 0;
        CHECK_EQ(game.focusLossStopsModes(), newer);  // only where sscript takes the message
        conf["activewindow"] = 1;
        // Skip mode counts under `keyskip` on, out of auto (or with autoleft), and not by ctrlmode.
        CHECK_EQ(game.skipModeCounts(false), true);
        CHECK_EQ(game.skipModeCounts(true), false);
        conf["autoleft"] = 1;
        CHECK_EQ(game.skipModeCounts(true), true);
        conf["autoleft"] = 0;
        conf["ctrlmode"] = 1;
        CHECK_EQ(game.skipModeCounts(false), true);
        conf["ctrlmode"] = 0;
        next();
        CHECK_EQ(p.keySkip(), 0);
        CHECK_EQ(p.frameoffHidden(), false);  // the message brought the window back
        CHECK_EQ(game.forceSkipCounts(false), false);  // keyskip off
        CHECK_EQ(game.skipModeCounts(false), false);
        next();
        CHECK_EQ(p.keySkip(), 2);
        CHECK_EQ(game.forceSkipCounts(false), true);
        CHECK_EQ(game.skipModeCounts(false), false);  // keyskip ctrl: the key alone
        // Skipping by the key alone: the scene's `auto on` run on the way takes it back at once (where
        // it holds the key back), so the next message is not shown at once.
        game.setModes(false, false, true, true);
        p.setSkipping(true);
        p.setTextTiming(4, 10, true);
        p.setSkipTested(true);
        next();
        CHECK_EQ(p.sceneAuto(), true);
        CHECK_EQ(game.forceSkipCounts(false), newer);  // the scene's auto: only with the fifth number's test
        CHECK_EQ(game.skipModeCounts(false), newer);
        CHECK_EQ(p.stage().window.revealed == p.stage().window.revealTotal(), newer);
        // Skip mode alone, the same way: `auto off` leaves it skipping, `keyskip ctrl` (the key's
        // alone) takes it back.
        game.setModes(true, false, true, false);
        p.setSkipTested(true);
        next();
        CHECK_EQ(p.stage().window.revealed == p.stage().window.revealTotal(), true);
        next();
        CHECK_EQ(p.keySkip(), 2);
        CHECK_EQ(p.stage().window.revealed == p.stage().window.revealTotal(), false);
        p.setSkipTested(false);
        p.setSkipping(false);
        game.setModes(false, false, false, false);
        // The scene's auto whose fifth number is 0 holds both back with the newer test too.
        next();
        CHECK_EQ(p.sceneAutoNumber(), 0);
        CHECK_EQ(game.forceSkipCounts(false), false);
        CHECK_EQ(game.skipModeCounts(false), false);
        next();
        CHECK_EQ(p.sceneAutoNumber(), 1);
        CHECK_EQ(game.forceSkipCounts(false), newer);
        CHECK_EQ(game.skipModeCounts(false), newer);
        // Read text: the first message, seen before.
        game.playScene("fs");
        game.tick();
        CHECK_EQ(game.messageRead(), true);
        conf["ctrlmode"] = 1;
        CHECK_EQ(game.forceSkipCounts(false), true);
    }
    fs::remove_all(dir);
    {
        // `frameoff` puts the window away until a message or `frameon`.
        fs::create_directories(dir);
        std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
            {"fo.cst", cstFile({{T::Command, "keyskip off"}, {T::Command, "frameoff"}, {T::Command, "wait 5"}, {T::Command, "frameon"}, {T::Command, "wait 5"}})},
        });
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer p(assets, vars);
        p.start("fo");
        p.tick();
        CHECK_EQ(p.keySkip(), 0);
        CHECK_EQ(p.frameoffHidden(), true);
        for (int k = 0; k < 8; ++k) p.tick();
        CHECK_EQ(p.frameoffHidden(), false);
        fs::remove_all(dir);
    }
}

// An image opened from a file reads the same frame headers as one parsed whole.
void testHgImageOpen() {
    using namespace nyan::cs2;
    struct Memory final : nyan::RandomAccessFile {
        explicit Memory(std::string d) : data(std::move(d)) {}
        uint64_t size() const override { return data.size(); }
        void readAt(uint64_t offset, void* dst, size_t length) const override {
            if (offset + length > data.size()) throw nyan::Error("past the end");
            std::copy_n(data.data() + offset, length, static_cast<char*>(dst));
            read += length;
        }
        std::string data;
        mutable size_t read = 0;
    };
    std::string file = "HG-3";
    putLE32(file, 12);
    putLE32(file, 0x300);
    for (uint32_t i = 0; i < 3; ++i) {
        std::string tags;
        auto tag = [&](std::string name, const std::string& body, bool last) {
            name.resize(8, '\0');
            tags += name;
            putLE32(tags, last ? 0 : static_cast<uint32_t>(16 + body.size()));
            putLE32(tags, static_cast<uint32_t>(body.size()));
            tags += body;
        };
        std::string info, at;
        for (uint32_t v : {64u, 32u, 32u, i, 2 * i, 100u, 50u, 1u, 7u, 8u}) putLE32(info, v);
        for (uint32_t v : {i, 9u, 1u, 1u, 0xff00ff00u}) putLE32(at, v);
        tag("stdinfo", info, false);
        tag("img_jpg", std::string(200 * 1024, 'x'), false);
        tag("ats0100", at, true);
        putLE32(file, i == 2 ? 0 : static_cast<uint32_t>(8 + tags.size()));
        putLE32(file, 10 + i);
        file += tags;
    }
    const HgImage whole = HgImage::parse(nyan::Bytes(file.begin(), file.end()));
    auto memory = std::make_shared<Memory>(file);
    const HgImage opened = HgImage::open(memory);
    CHECK_EQ(memory->read < 8192, true);  // not the 600 KB of pictures
    CHECK_EQ(opened.frames().size(), size_t{3});
    for (size_t i = 0; i < 3 && i < whole.frames().size() && i < opened.frames().size(); ++i) {
        const HgFrame &a = whole.frames()[i], &b = opened.frames()[i];
        CHECK_EQ(a.id == b.id && a.offsetX == b.offsetX && a.offsetY == b.offsetY && a.baseX == b.baseX, true);
        CHECK_EQ(a.blobOffset == b.blobOffset && a.blobLength == b.blobLength && a.encoding == b.encoding, true);
        CHECK_EQ(a.attributes.size() == 1 && b.attributes.size() == 1 && a.attributes[0].x == b.attributes[0].x, true);
    }
    file.resize(file.size() - 10);  // cut off: refused either way
    bool refused = false;
    try {
        HgImage::open(std::make_shared<Memory>(file));
    } catch (const nyan::Error&) {
        refused = true;
    }
    CHECK_EQ(refused, true);
}

void testFesEmptyLabels() {
    // Labels one after another are separate empty blocks, not aliases of the code below.
    auto s = nyan::cs2::FesScript::parse("#START\n#SLEEP\n#btn.FOCUS\n$1 = 1\n#END\n");
    size_t start = 0, end = 0;
    CHECK_EQ(s.block("SLEEP", start, end), true);
    CHECK_EQ(end - start, size_t{0});
    CHECK_EQ(s.block("btn.FOCUS", start, end), true);
    CHECK_EQ(end - start, size_t{1});
}

// Text-id tables and their lookup as Love's Sweet Garnish's KoiniKanmiwoSoete.exe has them (parser
// 0x56db00 with the line reader 0x753670 / 0x753bb0; lookup 0x56e440), and the FE `str` / `apend`
// that use the lookup (0x7416d0 / 0x742320) and keep the raw text whole (STRING8 0x71ec00 /
// 0x71ecd0): `str \pc` then `apend <text>` centres the text. The table here is made up.
void testTextIds() {
    using nyan::cs2::TextIdTable;
    using nyan::cs2::resolveTextId;
    const TextIdTable t = TextIdTable::parse(
        "\xEF\xBB\xBF// header: $empty$\r\n"
        "\r\n"
        "//(title)\r\n"
        "#1234-0100#\r\n"
        "Game\t\t\r\n"
        "\r\n"
        "#1234-0000#// the first option\r\n"
        "  Take a break \r\n"
        "/* a block\r\n"
        "   over lines */#1234-0001#\r\n"
        "Later\r\n"
        "#1234-0000#\r\n"
        "Again\r\n"
        "#1234-0002#\r\n"
        "$nr$\r\n"
        "#1234-0003#\r\n"
        "$empty$\r\n"
        "#1234-0004#\n");
    CHECK_EQ(t.size(), size_t{4});
    CHECK_EQ(*t.find("#1234-0100#"), std::string("Game "));  // the tabs became spaces; one space off each end
    CHECK_EQ(*t.find("#1234-0000#"), std::string(" Take a break"));  // the first entry counts
    CHECK_EQ(*t.find("#1234-0001#"), std::string("Later"));
    CHECK_EQ(t.find("#1234-0002#") == nullptr, true);  // $nr$: none
    CHECK_EQ(*t.find("#1234-0003#"), std::string());
    CHECK_EQ(t.find("#1234-0004#") == nullptr, true);  // no partner
    const TextIdTable lang = TextIdTable::parse("$1234-0101$\nTitle\n");
    const std::vector<const TextIdTable*> tables{&lang, &t};
    CHECK_EQ(resolveTextId("#1234-0001#\x93\xfa\x96\x7b", tables), std::string("Later"));
    CHECK_EQ(resolveTextId("$1234-0101$Japanese", tables), std::string("Title"));
    CHECK_EQ(resolveTextId("#1234-0002#Original", tables), std::string("Original"));  // not in a table: the rest
    CHECK_EQ(resolveTextId("#1234-0003#Original", tables), std::string());
    CHECK_EQ(resolveTextId("#no close", tables), std::string("#no close"));
    CHECK_EQ(resolveTextId("Plain #1234-0001#", tables), std::string("Plain #1234-0001#"));
    CHECK_EQ(resolveTextId("#1234-0001#", {}), std::string());

    struct TestHost final : nyan::cs2::FesInstance::Host {
        const std::vector<const TextIdTable*>* tables = nullptr;
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return -1; }
        std::string textId(const std::string& text) override { return resolveTextId(text, *tables); }
    } host;
    host.tables = &tables;
    const nyan::cs2::AssetIndex assets;
    nyan::cs2::VarStore vars;
    vars.setStr(5, "#1234-0001#\x93\xfa\x96\x7b");
    auto script = nyan::cs2::FesScript::parse(
        "#DEFINE\n"
        "STRING8 a\n"
        "STRING8 b\n"
        "STRING8 c\n"
        "STRING8 d\n"
        "#OBJECT SIZE PRI DISP VRAM\n"
        "a 400,40 100 1 0,0\n"
        "b 400,40 100 1 0,40\n"
        "c 400,40 100 1 0,80\n"
        "d 400,40 100 1 0,120\n"
        "#START\n"
        "a str \\pc\n"
        "a apend $str5\n"
        "b str $str5\n"
        "c apend \\pc$str5\n"
        "d str \\pc\n"
        "d clear\n"
        "d apend $str5\n"
        "#END\n");
    auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
    fes->tick(1);
    CHECK_EQ(fes->objectText("a"), std::string("Later"));
    CHECK_EQ(fes->objectAlign("a"), 2);  // the prefix at the start of the whole text
    CHECK_EQ(fes->objectText("b"), std::string("Later"));
    CHECK_EQ(fes->objectAlign("b"), 0);
    CHECK_EQ(fes->objectText("c"), std::string("#1234-0001#\xe6\x97\xa5\xe6\x9c\xac"));  // starts with its prefix: no id
    CHECK_EQ(fes->objectAlign("c"), 2);
    CHECK_EQ(fes->objectText("d"), std::string("Later"));
    CHECK_EQ(fes->objectAlign("d"), 0);  // `clear` empties the raw text, its prefix too
}

// A string's text from a font file (`layout fontind 1 <file>`) has each character's own advance, also
// with `fontfix 1`: the engine's FreeType measure never reads the fixed flag (Nekopara's cs2.exe
// 0x6a3690). Number 0, `font` and `reset` go back to the fixed cells.
void testFesFileFont() {
    struct TestHost final : nyan::cs2::FesInstance::Host {
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return -1; }
    } host;
    const nyan::cs2::AssetIndex assets;
    nyan::cs2::VarStore vars;
    auto script = nyan::cs2::FesScript::parse(
        "#DEFINE\n"
        "STRING a\n"
        "STRING b\n"
        "STRING c\n"
        "STRING d\n"
        "STRING e\n"
        "#START\n"
        "a layout fontind 1 Made-Up.ttf\n"
        "a layout fontfix 1\n"
        "b layout fontind 0 Made-Up\n"
        "c layout fontind 1 Made-Up.ttf\n"
        "c layout font Made Up\n"
        "d layout fontind 1 Made-Up.ttf\n"
        "d reset\n"
        "e layout fontfix 0\n"
        "#END\n");
    auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
    fes->tick(1);
    CHECK_EQ(fes->stringLayout("a").proportional, true);
    CHECK_EQ(fes->stringLayout("b").proportional, false);
    CHECK_EQ(fes->stringLayout("c").proportional, false);
    CHECK_EQ(fes->stringLayout("d").proportional, false);
    CHECK_EQ(fes->stringLayout("e").proportional, true);
}

// A game folder that only lists file names (all engine detection looks at so far).
class ListedFolder final : public nyan::GameFolder {
public:
    explicit ListedFolder(std::vector<std::string> names) : names_(std::move(names)) {}
    std::vector<std::string> list() const override { return names_; }
    std::unique_ptr<nyan::RandomAccessFile> open(const std::string&) const override { return nullptr; }
    std::string displayName() const override { return "test"; }

private:
    std::vector<std::string> names_;
};

// The FE update's waits and skips as Amakano 1's cs2.exe has them (0x60de30): the checks see the
// motions as the update before left them, a bare `wait` runs no statements in the update that finds
// nothing moving, loops count as moving until stopped, and a held Force Skip key is events 0x13 /
// 0x14 (0x52eb08).
void testFesWaitTiming() {
    struct TestHost final : nyan::cs2::FesInstance::Host {
        bool held = false;
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return -1; }
        bool forceSkipHeld() override { return held; }
    } host;
    const nyan::cs2::AssetIndex assets;  // no archives: the objects have no images
    nyan::cs2::VarStore vars;
    auto script = nyan::cs2::FesScript::parse(
        "#SUBCOMMAND\n"
        "oneshot move motMove p[30] px[0] py[0] pz[0] : [0] 0 0 0 [1] [2] [3]\n"
        "continue mcrot mcRot p[0] p[0] p[0] : [0] [1] [2]\n"
        "#DEFINE\n"
        "IMAGE a\n"
        "IMAGE b\n"
        "#START\n"
        "a move 10 100 0\n"
        "wait\n"
        "$1 = _FRAME_\n"
        "b mcrot 120 0 360\n"
        "wait 1\n"
        "b ismot 2\n"
        "a ismot 3\n"
        "wait\n"
        "$4 = _FRAME_\n"
        "a move 10 0 0\n"
        "wait a\n"
        "$5 = _FRAME_\n"
        "keyskip ctrl\n"
        "a move 100 100 0\n"
        "wait\n"
        "$6 = _FRAME_\n"
        "$7 = _CLICK_L_\n"
        "wait 1\n"
        "$8 = _CLICK_L_\n"
        "wait 1\n"
        "$9 = _CLICK_L_\n"
        "#END\n");
    auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
    uint64_t f = 1;
    auto runTo = [&](uint64_t last) {
        for (; f <= last; ++f) fes->tick(f);
    };
    // Frame 1: the move (ends at its update in frame 11), then `wait`. Frame 12 finds nothing
    // moving; the statements go on in frame 13.
    runTo(12);
    CHECK_EQ(vars.get(1), 0);
    runTo(13);
    CHECK_EQ(vars.get(1), 13);
    // The loop counts as moving; the bare `wait` holds until a click stops it (frame 30: the skip;
    // 31 finds nothing moving; 32 goes on).
    runTo(29);
    CHECK_EQ(vars.get(2), 1);
    CHECK_EQ(vars.get(3), 0);
    CHECK_EQ(vars.get(4), 0);
    pressConfirm(*fes);
    runTo(31);
    CHECK_EQ(vars.get(4), 0);
    runTo(32);
    CHECK_EQ(vars.get(4), 32);
    // `wait <object>` goes on in the update that finds it still: the move from 32 ends at 42.
    runTo(43);
    CHECK_EQ(vars.get(5), 43);
    // The held key at frame 50 skips the move; `_CLICK_L_` is the hold's -1 and stays while held
    // under `keyskip ctrl`; letting go clears it.
    runTo(49);
    CHECK_EQ(vars.get(6), 0);
    host.held = true;
    runTo(52);
    CHECK_EQ(vars.get(6), 52);
    CHECK_EQ(vars.get(7), -1);
    runTo(53);
    CHECK_EQ(vars.get(8), -1);
    host.held = false;
    runTo(54);
    CHECK_EQ(vars.get(9), 0);
}

void testEngineDetection() {
    using nyan::Engine;
    CHECK_EQ(nyan::detectEngine(ListedFolder({"grisaia.exe", "scene.int", "image.int"})),
             std::optional{Engine::CatSystem2});
    CHECK_EQ(nyan::detectEngine(ListedFolder({"UPDATE00.INT"})), std::optional{Engine::CatSystem2});
    CHECK_EQ(nyan::detectEngine(ListedFolder({"game.exe", "data.arc", "readme.txt"})).has_value(), false);
    CHECK_EQ(nyan::detectEngine(ListedFolder({})).has_value(), false);
    CHECK_EQ(std::string(nyan::engineName(Engine::CatSystem2)), std::string("CatSystem2"));
}

// The input side's one list: a dialog started by a dialog blocks every script under it; a button
// that is made, moves or comes into view under a resting pointer is tested again; a scroll bar's
// press goes by its parts and priorities.
void testFesFocusRules() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-focus-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    // An FE script file as the archives hold it (zlib).
    auto fesFile = [](const std::string& text) {
        std::string z(compressBound(static_cast<uLong>(text.size())), '\0');
        uLongf size = static_cast<uLongf>(z.size());
        compress(reinterpret_cast<Bytef*>(z.data()), &size, reinterpret_cast<const Bytef*>(text.data()),
                 static_cast<uLong>(text.size()));
        z.resize(size);
        std::string out("FES\0", 4);
        putLE32(out, static_cast<uint32_t>(z.size()));
        putLE32(out, static_cast<uint32_t>(text.size()));
        putLE32(out, 0);
        return out + z;
    };
    // An HG-3 file of frame headers only: id, x, y, w, h.
    auto hg3 = [](const std::vector<std::array<int32_t, 5>>& frames) {
        std::string out = "HG-3";
        putLE32(out, 12);
        putLE32(out, 0x300);
        for (size_t i = 0; i < frames.size(); ++i) {
            const auto& f = frames[i];
            std::string tag = std::string("stdinfo", 7) + '\0';
            putLE32(tag, 0);
            putLE32(tag, 40);
            for (int32_t v : {f[3], f[4], 32, f[1], f[2], 1280, 720, 1, f[1], f[2]}) putLE32(tag, static_cast<uint32_t>(v));
            putLE32(out, i + 1 == frames.size() ? 0 : static_cast<uint32_t>(8 + tag.size()));
            putLE32(out, static_cast<uint32_t>(f[0]));
            out += tag;
        }
        return out;
    };
    struct PointerHost final : nyan::cs2::FesInstance::Host {
        float px = 5, py = 5;
        void execKcs(const std::string&) override {}
        void endKcs(const std::string&) override {}
        int32_t kcsExitCode(const std::string&) override { return -1; }
        bool pointer(float& x, float& y) override { return x = px, y = py, true; }
    };
    std::ofstream(dir / "fes.int", std::ios::binary) << kifFile({
        {"p.fes", fesFile("#DEFINE\n"
                          "BUTTON b\n"
                          "#OBJECT SIZE POS\n"
                          "b 100,100 0,0\n"
                          "#START\n"
                          "execfes c\n"
                          "next WAIT\n"
                          "#WAIT\n"
                          "#b.FOCUS\n"
                          "$1 += 1\n"
                          "#b.PUSH_L\n"
                          "$3 += 1\n"
                          "#END\n")},
        {"c.fes", fesFile("#DEFINE\n"
                          "BUTTON n\n"
                          "#OBJECT SIZE POS\n"
                          "n 10,10 600,600\n"
                          "#START\n"
                          "execfes g\n"
                          "next WAIT\n"
                          "#WAIT\n"
                          "#END\n")},
        {"g.fes", fesFile("#DEFINE\n"
                          "BUTTON y\n"
                          "#OBJECT SIZE POS PRI\n"
                          "y 10,10 500,500 65100\n"
                          "#START\n"
                          "basebtnpri 65000\n"
                          "sendbtn 0\n"
                          "next WAIT\n"
                          "#WAIT\n"
                          "#END\n")},
    });
    std::ofstream(dir / "image.int", std::ios::binary) << kifFile({
        {"lay.hg3", hg3({{5, 100, 100, 20, 410}, {6, 200, 100, 20, 400}, {7, 100, 300, 410, 20}})},
        {"sk.hg3", hg3({{0, 4, 4, 12, 401}, {1000, 4, 8, 12, 5}, {1001, 4, 12, 12, 388}, {1002, 4, 401, 12, 5},
                        {100, 4, 14, 12, 386}, {102, 0, 10, 20, 394}, {103, 0, 10, 20, 394}})},
        // A kit without the held picture (Yukikoi's, Eden's, Himawari's, Hatsumira's thumbs).
        {"sk2.hg3", hg3({{0, 4, 4, 12, 401}, {1000, 4, 8, 12, 5}, {1001, 4, 12, 12, 388}, {1002, 4, 401, 12, 5},
                         {100, 4, 14, 12, 386}, {102, 0, 10, 20, 394}})},
        // A kit with real arrows (frames 10 / 12 / 13 and 20 / 22 / 23: 20 x 8 at the top and bottom).
        {"ska.hg3", hg3({{0, 4, 4, 12, 401}, {1000, 4, 8, 12, 5}, {1001, 4, 12, 12, 388}, {1002, 4, 401, 12, 5},
                         {100, 4, 14, 12, 386}, {102, 0, 10, 20, 394}, {103, 0, 10, 20, 394},
                         {10, 0, 0, 20, 8}, {12, 0, 0, 20, 8}, {13, 0, 0, 20, 8},
                         {20, 0, 406, 20, 8}, {22, 0, 406, 20, 8}, {23, 0, 406, 20, 8}})},
        // The same kit across (a SCROLL of TYPE 1).
        {"skx.hg3", hg3({{0, 4, 4, 401, 12}, {1000, 8, 4, 5, 12}, {1001, 12, 4, 388, 12}, {1002, 401, 4, 5, 12},
                         {100, 14, 4, 386, 12}, {102, 10, 0, 394, 20}, {103, 10, 0, 394, 20}})},
        // A SCROLL2 thumb: an end, the middle, the other end, plain / under the pointer / held.
        {"s2.hg3", hg3({{1, 0, 0, 20, 5}, {0, 0, 5, 20, 10}, {2, 0, 15, 20, 5}, {201, 0, 0, 20, 5},
                        {200, 0, 5, 20, 10}, {202, 0, 15, 20, 5}, {301, 0, 0, 20, 5}, {300, 0, 5, 20, 10},
                        {302, 0, 15, 20, 5}})},
    });
    nyan::DirectoryGameFolder folder(dir.string());
    const auto assets = nyan::cs2::AssetIndex::load(folder);
    {
        // A modal dialog (its low button at `basebtnpri` keeping clicks) two levels down: the first
        // script's button under it hears neither the pointer nor the press.
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto fes = nyan::cs2::FesInstance::load(assets, vars, "p", 0, nullptr, &host);
        CHECK_EQ(fes != nullptr, true);
        if (fes) {
            fes->tick(1);
            fes->tick(2);
            fes->pointerMove(5, 5);
            CHECK_EQ(vars.get(1), 0);
            CHECK_EQ(fes->click(5, 5, false), true);  // the dialog took it
            CHECK_EQ(vars.get(3), 0);
        }
    }
    {
        // A button made under the resting pointer gets FOCUS at the next update, one that moves
        // away its UNFOCUS, one that comes back FOCUS again; one in a plane that shows FOCUS too.
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl\n"
            "BUTTON b\n"
            "BUTTON q\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl 1024,768 100 0 0,0\n"
            "#OBJECT SIZE POS\n"
            "b 10,10 0,0\n"
            "#OBJECT SIZE POS PL\n"
            "q 10,10 200,200 pl\n"
            "#START\n"
            "next WAIT\n"
            "#WAIT\n"
            "#AWAY\n"
            "b pos 100 100\n"
            "next WAIT\n"
            "#BACK\n"
            "b pos 0 0\n"
            "next WAIT\n"
            "#SHOW\n"
            "pl disp 1\n"
            "next WAIT\n"
            "#b.FOCUS\n"
            "$1 += 1\n"
            "#b.UNFOCUS\n"
            "$2 += 1\n"
            "#q.FOCUS\n"
            "$4 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        CHECK_EQ(vars.get(1), 0);
        fes->tick(2);  // the re-test after the registration
        CHECK_EQ(vars.get(1), 1);
        fes->invoke("AWAY");
        fes->tick(3);
        CHECK_EQ(vars.get(2), 1);
        fes->invoke("BACK");
        fes->tick(4);
        CHECK_EQ(vars.get(1), 2);
        host.px = host.py = 205;
        fes->pointerMove(205, 205);  // over q while its plane is hidden: nothing
        CHECK_EQ(vars.get(4), 0);
        fes->invoke("SHOW");
        fes->tick(5);
        CHECK_EQ(vars.get(4), 1);
        fes->tick(6);
        CHECK_EQ(vars.get(4), 1);  // nothing changed: no new FOCUS
    }
    {
        // A move made by an event the input side raised is heard in its own update and lost: the
        // button its FOCUS moves away keeps the focus until the pointer moves.
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "BUTTON b\n"
            "#OBJECT SIZE POS\n"
            "b 10,10 0,0\n"
            "#START\n"
            "next WAIT\n"
            "#WAIT\n"
            "#b.FOCUS\n"
            "$1 += 1\n"
            "b pos 100 100\n"
            "#b.UNFOCUS\n"
            "$2 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->tick(2);
        CHECK_EQ(vars.get(1), 1);
        fes->tick(3);
        fes->tick(4);
        CHECK_EQ(vars.get(2), 0);
        fes->pointerMove(6, 6);
        CHECK_EQ(vars.get(2), 1);
    }
    {
        // A scroll bar's press: on its track (frame 1000's top, frames 1000-1002 long) unless a
        // button with a higher priority is there; the rest of its picture passes it on.
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SCROLL s\n"
            "BUTTON up\n"
            "BUTTON hi\n"
            "BUTTON lo\n"
            "#OBJECT FILE PRI PRI_P DISP POS2\n"
            "s sk 500 41000 1 lay:5\n"
            "#OBJECT SIZE POS PRI\n"
            "up 20,25 100,83 100\n"
            "hi 20,20 100,200 450\n"
            "lo 20,20 100,300 300\n"
            "#START\n"
            "s page 0 100 10\n"
            "s pos 50\n"
            "next WAIT\n"
            "#WAIT\n"
            "#up.PUSH_L\n"
            "$1 += 1\n"
            "#s.SCRL_P\n"
            "$2 += 1\n"
            "#hi.PUSH_L\n"
            "$3 += 1\n"
            "#lo.PUSH_L\n"
            "$4 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0);
        fes->tick(1);
        fes->click(110, 100, false);  // the arrow's lower part, over the picture's top
        CHECK_EQ(vars.get(1), 1);
        CHECK_EQ(vars.get(2), 0);
        fes->click(110, 150, false);  // the track
        CHECK_EQ(vars.get(2), 1);
        fes->click(110, 210, false);  // a button above the scroll's priority
        CHECK_EQ(vars.get(3), 1);
        fes->click(110, 310, false);  // one under it
        CHECK_EQ(vars.get(4), 0);
        CHECK_EQ(vars.get(2), 2);
    }
    // The scroll bars' thumbs as the input side's entries: lit under the pointer, held, released.
    auto drawn = [](const nyan::cs2::FesInstance& f, uint64_t frame, const std::string& texture) {
        for (const auto& q : f.draw(frame)) {
            if (q.texture == texture) return true;
        }
        return false;
    };
    {
        // SCROLL (grisaia.exe 0x4fd8f0): the thumb's picture 100, + 2 under the pointer, + 3 held,
        // + 0 on the release; a button above the bar's priority keeps the hover; the thumb moving
        // under the resting pointer is tested again.
        PointerHost host;
        host.px = host.py = 0;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SCROLL s\n"
            "BUTTON hi\n"
            "BUTTON lo\n"
            "#OBJECT FILE PRI PRI_P DISP POS2\n"
            "s sk 500 41000 1 lay:5\n"
            "#OBJECT SIZE POS PRI\n"
            "hi 20,10 100,300 450\n"
            "lo 20,20 100,320 300\n"
            "#START\n"
            "s page 0 100 10\n"
            "s pos 50\n"
            "next WAIT\n"
            "#WAIT\n"
            "#TOP\n"
            "s pos 0\n"
            "next WAIT\n"
            "#lo.FOCUS\n"
            "$1 += 1\n"
            "#hi.FOCUS\n"
            "$2 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->tick(2);
        CHECK_EQ(drawn(*fes, 2, "sk#100"), true);
        // The thumb is at y 307..347 (frame 1001 across: x 104..116).
        host.px = 110, host.py = 330;
        fes->pointerMove(110, 330);  // over the thumb and the low button: the thumb's
        CHECK_EQ(drawn(*fes, 2, "sk#102"), true);
        CHECK_EQ(vars.get(1), 0);
        host.py = 305;
        fes->pointerMove(110, 305);  // the higher button over the thumb's top
        CHECK_EQ(drawn(*fes, 2, "sk#100"), true);
        CHECK_EQ(vars.get(2), 1);
        host.py = 330;
        fes->pointerMove(110, 330);
        fes->mouseDown(110, 330, false);
        CHECK_EQ(drawn(*fes, 2, "sk#103"), true);
        fes->mouseUp(110, 330, false);
        CHECK_EQ(drawn(*fes, 2, "sk#100"), true);  // released: plain until the hover changes
        fes->tick(3);
        CHECK_EQ(drawn(*fes, 3, "sk#100"), true);
        fes->pointerMove(110, 331);  // the flag still up: no FOCUS again
        CHECK_EQ(drawn(*fes, 3, "sk#100"), true);
        // Away, then the thumb comes to the resting pointer.
        host.px = 110, host.py = 120;
        fes->pointerMove(110, 120);
        CHECK_EQ(drawn(*fes, 3, "sk#100"), true);
        fes->invoke("TOP");
        fes->tick(4);  // the thumb's new rectangle is heard at the end of the update
        fes->tick(5);  // and the hover tested at the next one
        CHECK_EQ(drawn(*fes, 5, "sk#102"), true);
    }
    {
        // A kit without frame 103 draws no thumb while it is held (0x5418a0 empties the sprite).
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SCROLL s\n"
            "#OBJECT FILE PRI PRI_P DISP POS2\n"
            "s sk2 500 41000 1 lay:5\n"
            "#START\n"
            "s page 0 100 10\n"
            "s pos 50\n"
            "next WAIT\n"
            "#WAIT\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0);
        fes->tick(1);
        fes->pointerMove(110, 330);
        CHECK_EQ(drawn(*fes, 1, "sk2#102"), true);
        fes->mouseDown(110, 330, false);
        CHECK_EQ(drawn(*fes, 1, "sk2#100") || drawn(*fes, 1, "sk2#102"), false);
        fes->mouseUp(110, 330, false);
        CHECK_EQ(drawn(*fes, 1, "sk2#100"), true);
    }
    {
        // SCROLL's track and thumb (grisaia.exe 0x4fd8f0 messages 9 / 6 / 10): a press on the track
        // moves the value a view towards it, once, and tells the script; the
        // thumb (frame 1001's place: track y 112..500 on the screen, middle 388 * 10 / 100 = 38
        // long, travel 350, from frame 1000's top to the middle's end + frame 1002's height) is
        // dragged from where it was held and the value is the nearest step; a thumb that fills
        // the track shows its held picture and does not move.
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SCROLL s\n"
            "#OBJECT FILE PRI PRI_P DISP POS2\n"
            "s sk 500 41000 1 lay:5\n"
            "#START\n"
            "s page 0 100 10\n"
            "s pos 0\n"
            "next WAIT\n"
            "#WAIT\n"
            "#FULL\n"
            "s page 0 5 10\n"
            "s pos 0\n"
            "next WAIT\n"
            "#s.SCRL_P\n"
            "$1 += 1\n"
            "s getpos 2\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        auto thumbTop = [&](uint64_t frame) {
            for (const auto& q : fes->draw(frame)) {
                if (q.texture.rfind("sk#10", 0) == 0) return static_cast<int>(std::lround(std::min(q.y[0], q.y[2])));
            }
            return -1;
        };
        CHECK_EQ(thumbTop(1), 108);  // value 0: frame 1000's top
        fes->mouseDown(110, 400, false);  // below the thumb: a view down
        CHECK_EQ(vars.get(1), 1);
        CHECK_EQ(vars.get(2), 10);
        fes->tick(2);
        fes->tick(3);  // held: no repeat
        fes->mouseUp(110, 400, false);
        CHECK_EQ(vars.get(1), 1);
        CHECK_EQ(thumbTop(3), 108 + 38);  // (388 - 38) * 100 / 90 * 10 / 100
        fes->click(110, 120, false);  // above the middle's top: a view up
        CHECK_EQ(vars.get(1), 2);
        CHECK_EQ(vars.get(2), 0);
        // Held 10 px under the thumb's top and moved 70 px down: the middle moves 70 (thumb 70,
        // the nearest step of 350 / 90 per value: 18).
        fes->mouseDown(110, 118, false);
        CHECK_EQ(drawn(*fes, 3, "sk#103"), true);
        host.py = 188;
        fes->pointerMove(110, 188);
        CHECK_EQ(vars.get(2), 18);
        CHECK_EQ(thumbTop(3), 108 + 70);  // where it is dragged, not yet on the step
        fes->mouseUp(110, 188, false);
        CHECK_EQ(thumbTop(3), 108 + 388 * 18 / 100);  // on the value's place
        CHECK_EQ(drawn(*fes, 3, "sk#100"), true);
        fes->invoke("FULL");
        fes->tick(4);
        const int32_t calls = vars.get(1);
        fes->mouseDown(110, 300, false);  // the thumb fills the track: held, not dragged
        CHECK_EQ(drawn(*fes, 4, "sk#103"), true);
        fes->pointerMove(110, 350);
        CHECK_EQ(vars.get(1), calls);
        fes->mouseUp(110, 350, false);
        CHECK_EQ(drawn(*fes, 4, "sk#100"), true);
    }
    {
        // A SCROLL of TYPE 1 runs across (grisaia.exe 0x5e0be0 -> kcTaskCtrlScroll +0x68): the same
        // kit turned, track x 112..500 on the screen; a press right of the middle pages forward, one
        // left of it back, and the thumb is dragged along x.
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SCROLL s\n"
            "#OBJECT FILE PRI PRI_P DISP TYPE POS2\n"
            "s skx 500 41000 1 1 lay:7\n"
            "#START\n"
            "s page 0 100 10\n"
            "s pos 0\n"
            "next WAIT\n"
            "#WAIT\n"
            "#s.SCRL_P\n"
            "$1 += 1\n"
            "s getpos 2\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        auto thumbLeft = [&](uint64_t frame) {
            for (const auto& q : fes->draw(frame)) {
                if (q.texture.rfind("skx#10", 0) == 0) return static_cast<int>(std::lround(std::min(q.x[0], q.x[1])));
            }
            return -1;
        };
        CHECK_EQ(thumbLeft(1), 108);
        fes->click(400, 310, false);  // right of the thumb: a view on
        CHECK_EQ(vars.get(1), 1);
        CHECK_EQ(vars.get(2), 10);
        CHECK_EQ(thumbLeft(2), 108 + 38);
        fes->click(120, 310, false);  // left of the middle: a view back
        CHECK_EQ(vars.get(2), 0);
        fes->mouseDown(118, 310, false);  // on the thumb: dragged 70 px right
        CHECK_EQ(drawn(*fes, 3, "skx#103"), true);
        host.px = 188;
        fes->pointerMove(188, 310);
        CHECK_EQ(vars.get(2), 18);
        fes->mouseUp(188, 310, false);
        CHECK_EQ(thumbLeft(3), 108 + 388 * 18 / 100);
    }
    {
        // A button with an empty rectangle (no FILE, SIZE or SIZE2, or SIZE 0,0) is offered every
        // press (grisaia.exe 0x4b8e70 IsRectEmpty) but never hovered (0x4b9150), and its script acts
        // on the object it heard FOCUS for (0x4fa0f0 case 9): it takes no press, and the buttons
        // under it keep theirs.
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "BUTTON any\n"
            "BUTTON zero\n"
            "BUTTON hi\n"
            "BUTTON lo\n"
            "#OBJECT PRI\n"
            "any 200\n"
            "#OBJECT SIZE POS PRI ENABLE\n"
            "zero 0,0 0,0 300 0\n"
            "hi 20,20 100,100 400 1\n"
            "lo 20,20 200,200 100 1\n"
            "#START\n"
            "next WAIT\n"
            "#WAIT\n"
            "#ZERO\n"
            "any enable 0\n"
            "zero enable 1\n"
            "next WAIT\n"
            "#any.FOCUS\n"
            "$1 += 1\n"
            "#any.PUSH_L\n"
            "$2 += 1\n"
            "#hi.PUSH_L\n"
            "$3 += 1\n"
            "#lo.PUSH_L\n"
            "$4 += 1\n"
            "#zero.PUSH_L\n"
            "$5 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->tick(2);
        host.px = host.py = 600;
        fes->pointerMove(600, 600);
        CHECK_EQ(vars.get(1), 0);
        CHECK_EQ(fes->click(600, 600, false), false);
        CHECK_EQ(vars.get(2), 0);
        fes->click(110, 110, false);
        CHECK_EQ(vars.get(3), 1);
        fes->click(210, 210, false);
        CHECK_EQ(vars.get(4), 1);
        CHECK_EQ(vars.get(2), 0);
        fes->invoke("ZERO");
        fes->tick(3);
        CHECK_EQ(fes->click(5, 700, false), false);
        CHECK_EQ(vars.get(5), 0);
    }
    {
        // A press a scroll bar takes on its track (grisaia.exe 0x4fd8f0 / Nekopara's cs2.exe
        // 0x631860 message 9) has its release taken by the bar too (message 10): the script sees no
        // click on nothing (a CG viewer's next-picture test), while one on empty space does.
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl\n"
            "SCROLL s\n"
            "SCROLL2 t\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl 1024,768 100 1 0,0\n"
            "#OBJECT FILE PRI PRI_P DISP POS2\n"
            "s sk 500 41000 1 lay:5\n"
            "#OBJECT FILE PRI DISP POS2 PL\n"
            "t s2 500 1 lay:6 pl\n"
            "#START\n"
            "s page 0 100 10\n"
            "s pos 0\n"
            "t page 0 100 10\n"
            "t pos 0\n"
            "next WAIT\n"
            "#WAIT\n"
            "if (_CLICK_L_!=0)\n"
            "$9 += 1\n"
            "endif\n"
            "wait 1\n"
            "next WAIT\n"
            "#s.SCRL_P\n"
            "$1 += 1\n"
            "#t.SCRL_P\n"
            "$2 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        uint64_t f = 1;
        auto run = [&](int n) {
            for (int i = 0; i < n; ++i, ++f) fes->tick(f);
        };
        run(2);
        host.px = 110, host.py = 400;
        fes->pointerMove(110, 400);
        CHECK_EQ(fes->click(110, 400, false), true);  // SCROLL's track: a view down
        run(3);
        CHECK_EQ(vars.get(1), 1);
        CHECK_EQ(vars.get(9), 0);
        host.px = 210, host.py = 400;
        fes->pointerMove(210, 400);
        CHECK_EQ(fes->click(210, 400, false), true);  // SCROLL2's track
        run(3);
        CHECK_EQ(vars.get(2), 1);
        CHECK_EQ(vars.get(9), 0);
        host.px = 600, host.py = 600;
        fes->pointerMove(600, 600);
        CHECK_EQ(fes->click(600, 600, false), false);  // nothing: the script sees -1
        run(3);
        CHECK_EQ(vars.get(9) > 0, true);
    }
    {
        // SCROLL's arrows (grisaia.exe 0x4fc9c0 parts 1 / 2, 0x4fd8f0 messages 9 / 10 / 0x3e,
        // 0x4fc8d0): frames 10 / 20 + state at their places, + 2 under the pointer, + 3 held; a
        // press steps the value by one if it can and tells the script; held, it steps again 30
        // frames after the press, then every 5, until the release or the pointer leaves it; the
        // release is the bar's (no click).
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "SCROLL s\n"
            "#OBJECT FILE PRI PRI_P DISP POS2\n"
            "s ska 500 41000 1 lay:5\n"
            "#START\n"
            "s page 0 100 10\n"
            "s pos 0\n"
            "next WAIT\n"
            "#WAIT\n"
            "if (_CLICK_L_!=0)\n"
            "$9 += 1\n"
            "endif\n"
            "wait 1\n"
            "next WAIT\n"
            "#s.SCRL_P\n"
            "$1 += 1\n"
            "s getpos 2\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        uint64_t f = 1;
        auto run = [&](int n) {
            for (int i = 0; i < n; ++i, ++f) fes->tick(f);
        };
        run(2);
        CHECK_EQ(drawn(*fes, f, "ska#10"), true);
        CHECK_EQ(drawn(*fes, f, "ska#20"), true);
        host.px = 110, host.py = 104;  // the top arrow: y 100..108
        fes->pointerMove(110, 104);
        CHECK_EQ(drawn(*fes, f, "ska#12"), true);
        fes->mouseDown(110, 104, false);  // at 0: no step, nothing told
        CHECK_EQ(drawn(*fes, f, "ska#13"), true);
        run(40);
        CHECK_EQ(vars.get(1), 0);
        CHECK_EQ(fes->mouseUp(110, 104, false), true);
        CHECK_EQ(drawn(*fes, f, "ska#10"), true);
        host.py = 510;  // the bottom arrow: y 506..514
        fes->pointerMove(110, 510);
        CHECK_EQ(drawn(*fes, f, "ska#22"), true);
        CHECK_EQ(drawn(*fes, f, "ska#10"), true);
        const uint64_t at = f - 1;  // the frame the press is in
        fes->mouseDown(110, 510, false);
        CHECK_EQ(vars.get(2), 1);
        CHECK_EQ(drawn(*fes, f, "ska#23"), true);
        while (f <= at + 29) run(1);
        CHECK_EQ(vars.get(2), 1);
        run(1);  // at + 30
        CHECK_EQ(vars.get(2), 2);
        run(4);
        CHECK_EQ(vars.get(2), 2);
        run(1);  // at + 35
        CHECK_EQ(vars.get(2), 3);
        fes->mouseUp(110, 510, false);
        CHECK_EQ(drawn(*fes, f, "ska#20"), true);
        run(20);
        CHECK_EQ(vars.get(2), 3);
        CHECK_EQ(vars.get(1), 3);
        CHECK_EQ(vars.get(9), 0);  // no click on nothing
        // Held, then the pointer leaves it: + 0, no more steps; the release is still the bar's.
        fes->mouseDown(110, 510, false);
        CHECK_EQ(vars.get(2), 4);
        host.px = host.py = 600;
        fes->pointerMove(600, 600);
        CHECK_EQ(drawn(*fes, f, "ska#20"), true);
        run(60);
        CHECK_EQ(vars.get(2), 4);
        CHECK_EQ(fes->mouseUp(600, 600, false), true);
        run(3);
        CHECK_EQ(vars.get(9), 0);
    }
    {
        // SCROLL2 (Nekopara's cs2.exe 0x631860): pieces + 200 under the pointer, + 300 held (the
        // hover changes nothing while it is dragged), plain on the release.
        PointerHost host;
        host.px = host.py = 0;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl\n"
            "SCROLL2 t\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl 1024,768 100 1 0,0\n"
            "#OBJECT FILE PRI DISP POS2 PL\n"
            "t s2 500 1 lay:6 pl\n"
            "#START\n"
            "t page 0 100 10\n"
            "t pos 0\n"
            "next WAIT\n"
            "#WAIT\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->tick(2);
        CHECK_EQ(drawn(*fes, 2, "s2#0"), true);
        host.px = 210, host.py = 120;  // the thumb: x 200..220, y 100..140
        fes->pointerMove(210, 120);
        CHECK_EQ(drawn(*fes, 2, "s2#200"), true);
        fes->mouseDown(210, 120, false);
        CHECK_EQ(drawn(*fes, 2, "s2#300"), true);
        host.py = 300;
        fes->pointerMove(210, 300);  // dragged down: still held
        CHECK_EQ(drawn(*fes, 2, "s2#300"), true);
        fes->mouseUp(210, 300, false);
        CHECK_EQ(drawn(*fes, 2, "s2#0"), true);
        // The release sends the thumb's rectangle again inside the input side's own update, so the
        // hover is not tested until the pointer moves; the drag's moves found no thumb (its entry
        // was empty) and put its flag down, so that move gives it FOCUS.
        fes->tick(3);
        fes->tick(4);
        CHECK_EQ(drawn(*fes, 4, "s2#0"), true);
        host.py = 301;
        fes->pointerMove(210, 301);
        CHECK_EQ(drawn(*fes, 4, "s2#200"), true);
    }
    {
        // A SCROLL2 hidden but enabled keeps its entries (amakanoPE.exe 0x5366f0 cases 0x16c / 0x170):
        // a press on its track is the bar's. At one PRI the bar is drawn over an image, and an
        // array row's elements count their index (see spriteUnder).
        PointerHost host;
        host.px = host.py = 0;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl\n"
            "SCROLL2 t\n"
            "IMAGE a[2]\n"
            "IMAGE b\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl 1024,768 100 1 0,0\n"
            "#OBJECT FILE PRI DISP POS2 PL\n"
            "t s2 500 1 lay:6 pl\n"
            "#OBJECT FILE IDN PRI DISP PL\n"
            "a s2 1 499 1 pl\n"
            "b s2 2 499 1 pl\n"
            "#START\n"
            "t page 0 100 10\n"
            "t pos 0\n"
            "next WAIT\n"
            "#WAIT\n"
            "#HIDE\n"
            "t disp 0\n"
            "next WAIT\n"
            "#t.SCRL_P\n"
            "$2 += 1\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->tick(2);
        std::string order;
        for (const auto& q : fes->draw(2)) {
            if (q.texture.starts_with("s2#")) order += q.texture.substr(3);
        }
        // b (a[0] shares its sprite, see syncSprites), a[1], then the bar's end, middle and other end
        CHECK_EQ(order, "21102");
        fes->invoke("HIDE");
        fes->tick(3);
        CHECK_EQ(drawn(*fes, 3, "s2#0"), false);
        host.px = 210, host.py = 400;
        fes->pointerMove(210, 400);
        CHECK_EQ(fes->click(210, 400, false), true);
        fes->tick(4);
        CHECK_EQ(vars.get(2), 1);
    }
    {
        // Pictures of one PRI are one sprite: the last one that changed has it, shown or hidden, in
        // whatever plane it is. An element row's PRI is as written, a later `pri` changes no key.
        PointerHost host;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl[2]\n"
            "IMAGE a\n"
            "IMAGE b\n"
            "IMAGE c[2]\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl[0] 1024,768 100 1 0,0\n"
            "pl[1] 1024,768 101 1 0,768\n"
            "#OBJECT FILE IDN PRI DISP PL\n"
            "a s2 1 10 1 pl[0]\n"
            "b s2 2 10 0 pl[1]\n"
            "c s2 0 30 1 pl[0]\n"
            "#START\n"
            "next WAIT\n"
            "#WAIT\n"
            "#A\n"
            "a pos 5 0\n"
            "next WAIT\n"
            "#B\n"
            "b disp 1\n"
            "b disp 1\n"
            "next WAIT\n"
            "#HIDE\n"
            "b disp 0\n"
            "next WAIT\n"
            "#MOVE\n"
            "c[0] pri 31\n"
            "c[1] pri 31\n"
            "next WAIT\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        uint64_t f = 1;
        auto order = [&](const char* label) {
            if (label) fes->invoke(label);
            fes->tick(++f);
            fes->tick(++f);
            std::string out;
            for (const auto& q : fes->draw(f)) {
                if (q.texture.starts_with("s2#")) out += q.texture.substr(3);
            }
            return out;
        };
        CHECK_EQ(order(nullptr), "00");  // b, hidden, was sent last
        CHECK_EQ(order("A"), "100");
        CHECK_EQ(order("B"), "002");
        CHECK_EQ(order("A"), "002");  // the same place again: not sent
        CHECK_EQ(order("HIDE"), "00");
        CHECK_EQ(order("MOVE"), "00");
    }
    {
        // A bar turned off hears neither FOCUS nor UNFOCUS; its entries' hover flag is cleared
        // silently (cs2.exe 0x631c53 -> entry 0x5de8d0: 0x86, 0x84(0)), so the thumb keeps its
        // picture, and turned on again under the pointer it hears FOCUS at the re-test; turned on
        // with the pointer elsewhere it hears nothing and stays lit until the hover comes and goes.
        PointerHost host;
        host.px = host.py = 0;
        nyan::cs2::VarStore vars;
        auto script = nyan::cs2::FesScript::parse(
            "#DEFINE\n"
            "PLANE pl\n"
            "SCROLL2 t\n"
            "#OBJECT SIZE PRI DISP VRAM\n"
            "pl 1024,768 100 1 0,0\n"
            "#OBJECT FILE PRI DISP POS2 PL\n"
            "t s2 500 1 lay:6 pl\n"
            "#START\n"
            "t page 0 100 10\n"
            "t pos 0\n"
            "next WAIT\n"
            "#WAIT\n"
            "#OFF\n"
            "t enable 0\n"
            "next WAIT\n"
            "#ON\n"
            "t enable 1\n"
            "next WAIT\n"
            "#END\n");
        auto fes = nyan::cs2::FesInstance::create(assets, vars, "t", std::move(script), 0, nullptr, &host);
        fes->tick(1);
        fes->tick(2);
        host.px = 210, host.py = 120;  // the thumb
        fes->pointerMove(210, 120);
        CHECK_EQ(drawn(*fes, 2, "s2#200"), true);
        fes->invoke("OFF");
        fes->tick(3);
        CHECK_EQ(drawn(*fes, 3, "s2#200"), true);  // no UNFOCUS
        host.px = 600, host.py = 600;
        fes->pointerMove(600, 600);  // off: the move changes nothing
        CHECK_EQ(drawn(*fes, 3, "s2#200"), true);
        host.px = 210, host.py = 120;
        fes->pointerMove(210, 120);
        fes->invoke("ON");
        fes->tick(4);
        fes->tick(5);
        CHECK_EQ(drawn(*fes, 5, "s2#200"), true);  // FOCUS again at the re-test
        fes->invoke("OFF");
        fes->tick(6);
        host.px = 600, host.py = 600;
        fes->pointerMove(600, 600);
        fes->invoke("ON");
        fes->tick(7);
        fes->tick(8);
        CHECK_EQ(drawn(*fes, 8, "s2#200"), true);  // the flag down: no UNFOCUS
        host.px = 210, host.py = 120;
        fes->pointerMove(210, 120);
        CHECK_EQ(drawn(*fes, 8, "s2#200"), true);
        host.px = 600, host.py = 600;
        fes->pointerMove(600, 600);
        CHECK_EQ(drawn(*fes, 8, "s2#0"), true);
    }
    fs::remove_all(dir);
}

// E-mote's point arithmetic: four points at once give the very same floats as one at a time, through
// meshes that bend, meshes that only move and turned layers.
void testEmotePoints() {
    struct Step {
        enum class Kind { Affine, Mesh, Rigid } kind = Kind::Affine;
        const Step* up = nullptr;
        float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
        float w = 1, h = 1, ox = 0, oy = 0;
        const float* mesh = nullptr;
    };
    float own[32], above[32];
    for (int k = 0; k < 16; ++k) {
        const float x = static_cast<float>(k % 4) / 3.0f, y = static_cast<float>(k / 4) / 3.0f;
        own[k * 2] = x + 0.07f * std::sin(static_cast<float>(k)), own[k * 2 + 1] = y - 0.05f * std::cos(static_cast<float>(k * 3));
        above[k * 2] = x * 1.1f + 0.03f * y * y, above[k * 2 + 1] = y + 0.11f * x * y;
    }
    Step top{.a = 0.8f, .b = -0.6f, .c = 0.6f, .d = 0.8f, .tx = 12.5f, .ty = -3.25f};
    Step mesh{.kind = Step::Kind::Mesh, .up = &top, .w = 310, .h = 270, .ox = 150, .oy = 99, .mesh = above};
    Step rigid{.kind = Step::Kind::Rigid, .up = &mesh};
    Step bend{.kind = Step::Kind::Mesh, .up = &rigid, .w = 200, .h = 180, .ox = 77, .oy = 81, .mesh = above};
    Step turn{.a = 0.96f, .b = -0.28f, .c = 0.28f, .d = 0.96f, .tx = 5, .ty = 7};
    turn.up = &bend;
    constexpr int kStride = nyan::cs2::EmoteModel::kStride, kPoints = nyan::cs2::EmoteModel::kPoints;
    for (const float* m : {static_cast<const float*>(nullptr), static_cast<const float*>(own)}) {
        float x1[kStride], y1[kStride], x4[kStride], y4[kStride];
        nyan::cs2::emote::gridPoints<float>(m, 123, 87, 60, 41, &turn, true, x1, y1);
        nyan::cs2::emote::gridPoints(m, 123, 87, 60, 41, &turn, true, x4, y4);
        CHECK_EQ((std::memcmp(x1, x4, sizeof x1) == 0 && std::memcmp(y1, y4, sizeof y1) == 0), true);
        CHECK_EQ((std::isfinite(x1[kPoints - 1]) && x1[0] != x1[kPoints - 1]), true);
    }
    // Without a mesh or a step: the rectangle itself.
    float x[kStride], y[kStride];
    nyan::cs2::emote::gridPoints(nullptr, 80, 40, 10, 4, static_cast<const Step*>(nullptr), false, x, y);
    CHECK_EQ((x[0] == -10 && y[0] == -4 && x[kPoints - 1] == 70 && y[kPoints - 1] == 36 && x[4] == 30), true);
}

// Results made ahead on a thread: each is the job's own or nothing, whatever was made in time.
void testLoadAhead() {
    nyan::LoadAhead<std::string> ahead;
    auto job = [](std::string v) { return [v]() -> std::optional<std::string> { return v; }; };
    CHECK_EQ(ahead.take("a").has_value(), false);
    ahead.want({{"a", job("1")}, {"b", job("2")}, {"bad", []() -> std::optional<std::string> { throw nyan::Error("no"); }}});
    for (int i = 0, n = 0; i < 2000 && n < 2; ++i) {  // both get ready
        n = 0;
        ahead.each([&](const std::string&, const std::string&) { ++n; });
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK_EQ(ahead.take("a").value_or(""), std::string("1"));
    CHECK_EQ(ahead.take("a").has_value(), false);  // taken once
    CHECK_EQ(ahead.take("bad").has_value(), false);
    ahead.want({{"c", job("3")}});  // "b" is no longer wanted
    CHECK_EQ(ahead.take("b").has_value(), false);
    const auto c = ahead.take("c");  // begun or not: its value or nothing
    CHECK_EQ(!c || *c == "3", true);
    // One being made when the list is dropped leaves nothing behind.
    std::atomic<bool> begun = false, go = false;
    ahead.want({{"slow", [&]() -> std::optional<std::string> {
                     begun = true;
                     while (!go) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                     return "6";
                 }}});
    while (!begun) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ahead.clear();
    std::atomic<int> made = 0;
    auto counted = [&]() -> std::optional<std::string> { return std::to_string(++made); };
    ahead.want({{"twice", counted}, {"twice", counted}, {"last", job("7")}});  // a name listed twice is made once
    go = true;
    for (int i = 0, n = 0; i < 2000 && n < 2; ++i) {
        n = 0;
        ahead.each([&](const std::string& name, const std::string&) {
            CHECK_EQ(name != "slow", true);
            ++n;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK_EQ(ahead.take("last").value_or(""), std::string("7"));
    CHECK_EQ(made.load(), 1);
    // Dropped, then asked for while it is still being made: the caller gets it.
    begun = go = false;
    ahead.want({{"slow", [&]() -> std::optional<std::string> {
                     begun = true;
                     while (!go) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                     return "8";
                 }}});
    while (!begun) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ahead.clear();
    std::thread later([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        go = true;
    });
    CHECK_EQ(ahead.take("slow").value_or(""), std::string("8"));
    later.join();
    ahead.want({{"d", job("4")}, {"e", job("5")}});  // ends with work left

    // On two threads: one long job does not hold up the next.
    nyan::LoadAhead<std::string> pair(2);
    std::atomic<bool> held = true;
    pair.want({{"long", [&]() -> std::optional<std::string> {
                    while (held) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    return "9";
                }},
               {"short", job("10")}});
    for (int i = 0, n = 0; i < 2000 && n < 1; ++i) {
        pair.each([&](const std::string&, const std::string&) { ++n; });
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK_EQ(pair.take("short").value_or(""), std::string("10"));
    held = false;
    const auto slow = pair.take("long");  // begun, surely, by now
    CHECK_EQ(slow.value_or(""), std::string("9"));
}

// Smooth motion: a motion between two frames (Moment). At part 0 it is the frame's own; past it, it is on the
// way to the next frame, evenly, and what jumps from one frame to the next stays.
void testMoments() {
    using namespace nyan::cs2;
    using K = Motion::Kind;
    auto motion = [](K kind, bool loop, uint32_t period, std::initializer_list<float> a, std::vector<std::array<float, 3>> keys = {}) {
        Motion m;
        m.kind = kind, m.loop = loop, m.start = 10, m.period = period, m.keys = std::move(keys);
        std::copy(a.begin(), a.end(), m.a);
        return m;
    };
    auto values = [](const Motion& m, Moment at) {
        const MotionState s = evaluate({m}, at);
        return std::array<float, 10>{s.hasPos ? s.x : s.dx, s.hasPos ? s.y : s.dy, s.scaleX, s.scaleY, s.addScaleX, s.rotation,
                                     s.rotX,                s.setScaleX,           s.setScaleY, s.alpha(Tween::constant(255), at)};
    };
    struct Case {
        const char* name;
        Motion m;
        float most;                     // the largest step from one frame to the next that is motion
        std::vector<uint64_t> jumps{};  // frames after which it jumps
        bool still = false;             // nothing between frames
    };
    const std::vector<Case> cases = {
        {"move", motion(K::Move, true, 40, {0, 0, 200, 100}), 6, {49, 89}},
        {"arc", motion(K::Arc, true, 60, {0, 360, 50, 80}), 9},
        {"scalecos", motion(K::ScaleCos, true, 60, {100, 100, 150, 130}), 0.1f},
        {"turn", motion(K::Rotate, true, 1, {60, 0, 0}), 7, {69}},
        {"flicker", motion(K::Rotate, true, 1, {6, 0, 0}), 0, {}, true},
        {"shake", motion(K::Shake, true, 40, {30, 0, 8, 0}), 13},
        {"jolt", motion(K::Shake, false, 7, {30, 10, 5, 0}), 60},
        {"settle", motion(K::Settle, false, 30, {1.5f, 1.5f, 30, 0, 0, 3}), 3},
        {"spline", motion(K::Path, false, 60, {1, 0, 0, 0, 0, 0}, {{20, 100, 0}, {40, 50, 90}, {60, 0, 0}}), 12},
        {"quake", motion(K::Path, true, 12, {0, 0, 0, 0}, {{4, 10, 0}, {4, -10, 0}, {4, 0, 0}}), 0, {}, true},
        {"pendulum", motion(K::Pendulum, true, 40, {40, 20}), 5},
        {"saw", motion(K::ScaleSaw, true, 40, {100, 100, 200, 200, 40, 40}), 0.03f, {49, 89}},
        {"fade", motion(K::Fade, true, 30, {0, 255, 10}), 18},
        {"addpos", motion(K::AddPos, false, 30, {90, -30, 0, 0, 0, 1}), 6},
        {"cfade", motion(K::CFade, true, 30, {}, {{0, 255, 0}, {0, 255, 0}, {0, 255, 0}, {40, 200, 0}}), 12},
        {"disp", motion(K::Disp, true, 20, {}, {{10, 0, 0}, {10, 0, 0}}), 0, {}, true},
    };
    for (const Case& c : cases) {
        int wrong = 0, moved = 0;
        for (uint64_t n = 10; n < 95; ++n) {
            const auto a = values(c.m, {n}), b = values(c.m, {n + 1}), mid = values(c.m, {n, 0.5f}), end = values(c.m, {n, 0.999f});
            const bool jump = std::find(c.jumps.begin(), c.jumps.end(), n) != c.jumps.end();
            for (size_t i = 0; i < a.size(); ++i) {
                moved += mid[i] != a[i];
                if (c.still) {
                    wrong += mid[i] != a[i] || end[i] != a[i];
                } else if (jump) {
                    // On the way it was going, not back to where the next lap starts.
                    const float before = values(c.m, {n - 1})[i];
                    wrong += std::fabs(end[i] - a[i]) > c.most || (end[i] - a[i]) * (a[i] - before) < 0;
                } else {
                    const float step = std::fabs(b[i] - a[i]);
                    wrong += step > c.most || std::fabs(end[i] - b[i]) > 0.02f * c.most + 0.6f * (i == 9);
                    wrong += std::fabs(mid[i] - 0.5f * (a[i] + b[i])) > 0.13f * c.most + 0.6f * (i == 9);
                }
            }
        }
        if (wrong) std::printf("moments: %s\n", c.name);
        CHECK_EQ(wrong, 0);
        CHECK_EQ(moved == 0, c.still);
    }
    // Tweens: the engine's whole numbers at the frames, the way itself between them; a change made at once
    // or in one frame jumps.
    const Tween slow{0, 10, 100, 40, 0};
    CHECK_EQ(slow.at({103}), 0.0f);
    CHECK_EQ(slow.at({103, 0.5f}), 0.875f);
    CHECK_EQ(slow.at({99, 0.5f}), 0.0f);
    CHECK_EQ(slow.at({140, 0.5f}), 10.0f);
    CHECK_EQ((Tween{0, 10, 100, 1, 0}.at({100, 0.5f})), static_cast<float>(Tween{0, 10, 100, 1, 0}.value(100)));
    CHECK_EQ((Tween{0, 10, 100, 0, 0}.at({99, 0.9f})), 0.0f + static_cast<float>(Tween{0, 10, 100, 0, 0}.value(99)));
    const Tween peak{0, 100, 0, 5, 4};  // there and back: no peak the frames do not have
    for (uint64_t n = 0; n < 5; ++n) CHECK_EQ(peak.at({n, 0.5f}) <= 81.0f, true);
    // Nor has a scale's wave: between the frames of a cycle of a few it stays between their sizes.
    for (const uint32_t cycle : {2u, 3u, 5u, 15u}) {
        const Motion m = motion(K::ScaleCos, true, cycle, {100, 100, 150, 50});
        int beyond = 0;
        for (uint64_t n = 10; n < 60; ++n) {
            const auto a = evaluate({m}, n), b = evaluate({m}, n + 1);
            for (const float part : {0.25f, 0.5f, 0.9f}) {
                const auto c = evaluate({m}, Moment{n, part});
                beyond += c.scaleX > std::max(a.scaleX, b.scaleX) + 1e-5f || c.scaleX < std::min(a.scaleX, b.scaleX) - 1e-5f;
                beyond += c.scaleY > std::max(a.scaleY, b.scaleY) + 1e-5f || c.scaleY < std::min(a.scaleY, b.scaleY) - 1e-5f;
            }
        }
        CHECK_EQ(beyond, 0);
    }
    // A `raster fade` that changes the wave's length keeps the wave still between frames.
    Raster wave;
    wave.dir = 0, wave.amplitude = 20, wave.fromAmplitude = 0, wave.cycle = wave.fromCycle = 100, wave.fadeStart = 0, wave.fadeFrames = 10;
    CHECK_EQ(wave.at(Moment{4, 0.5f}).amplitude, 9.0f);
    wave.cycle = 50;
    CHECK_EQ(wave.at(Moment{4, 0.5f}).amplitude, wave.at(4).amplitude);
    // One of a single frame is a jump.
    wave.cycle = 100, wave.fadeStart = 10, wave.fadeFrames = 1;
    CHECK_EQ(wave.at(Moment{10, 0.5f}).amplitude, 0.0f);
    CHECK_EQ(wave.at(Moment{11, 0.5f}).amplitude, 20.0f);
    // What makes a picture between worth drawing.
    Stage stage;
    CHECK_EQ(moves(stage, 50), false);
    Plane& p = stage.planes[1];
    p.x = {0, 100, 40, 20, 0};
    CHECK_EQ(moves(stage, 39), false);
    CHECK_EQ(moves(stage, 40), true);
    CHECK_EQ(moves(stage, 59), true);
    CHECK_EQ(moves(stage, 60), false);
    p.after.count = 3;
    CHECK_EQ(moves(stage, 60), true);
    CHECK_EQ(moves(stage, 60 + static_cast<uint64_t>(p.after.steps())), false);
    p = Plane{};
    p.motions = {motion(K::Disp, true, 20, {}, {{10, 0, 0}, {10, 0, 0}})};
    CHECK_EQ(moves(stage, 50), false);
    p.motions = {motion(K::Shake, true, 40, {30, 0, 8, 0})};
    CHECK_EQ(moves(stage, 50), true);
    p.motions.clear();
    // An E-mote bank is drawn at its scale, either way of it.
    StageImage& bank = stage.layer(Layer::Mpl)[0];
    bank.scaleY = {100, 150, 10, 30, 0};
    CHECK_EQ(moves(stage, 20), true);
    CHECK_EQ(moves(stage, 40), false);
    std::swap(bank.scaleX, bank.scaleY);
    CHECK_EQ(moves(stage, 20), true);
    stage.layer(Layer::Mpl).clear();
    stage.transition.kind = Transition::Kind::Fade;
    stage.transition.start = 100, stage.transition.frames = 10;
    CHECK_EQ(moves(stage, 109), true);
    CHECK_EQ(moves(stage, 110), false);
}

// Smooth motion of E-mote poses (ScenePlayer::foreseeEmotes) on a made-up character: what is foreseen is what the
// next frame has, the game itself does not notice, what goes on goes evenly and what jumps is held.
void testEmoteAhead() {
    using namespace nyan::cs2;
    using T = CstLineType;
    using Hold = EmoteAhead::Hold;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-emote-ahead-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto files = testdata::emoteFiles();
    std::vector<std::pair<T, std::string>> lines;
    for (const char* line : {"mpl 0 who,a,0,0,0", "mpl 0 pos 100 300"}) lines.push_back({T::Command, line});
    lines.push_back({T::Message, "Zero"});
    lines.push_back({T::Input, ""});
    for (const char* line : {
                             "mpl 0 move 40 500 300", "wait 60",       // a slide pushes the springs
                             "mpl 0 who,a,0,0,1", "wait 25",           // eased by the host
                             "mpl 0 who,a,1,2,1", "wait 90",           // at once, and the quick blink
                             "mpl 0 m2intmot nod", "wait 50",
                             "mpl 0 mcshake 6 40 0 4", "wait 30", "mpl 0 stop", "mpl 0 arc 30 0 180 40 40", "wait 45",
                             "mpl 0 who,b,0,0,0", "wait 60",           // another model: a crossfade
                             "mpl 1 who,a,0,2,0", "mpl 1 pos 800 300", "mpl 1 mcshake 1 60 9 9", "wait 90"})
        lines.push_back({T::Command, line});
    lines.push_back({T::Message, "One"});
    lines.push_back({T::Input, ""});
    files.push_back({"ch.cst", cstFile(lines)});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(files);
    std::ofstream(dir / "emotedriver.dll", std::ios::binary) << testdata::emoteLibrary();
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore varsOn, varsOff;
        ScenePlayer on(assets, varsOn), off(assets, varsOff);
        on.start("ch"), off.start("ch");
        struct Was {
            std::shared_ptr<EmotePlayer> player;
            EmoteAhead way;
        };
        std::map<int32_t, Was> was;
        size_t line = 0;
        int different = 0, exact = 0, missed = 0, cuts = 0, fading = 0, still = 0, passed = 0, strange = 0, uneven = 0, compared = 0;
        std::map<std::string, std::map<Hold, int>> held;
        std::map<std::string, int> moving;
        EmoteModel::Pose a, b, c, d;
        std::optional<ScenePlayer::Resume> point, other;
        for (int f = 0; f < 900; ++f) {
            on.tick(), off.tick();
            // Nothing of what was foreseen outlasts its players, which the load at 700 replaces.
            if (f == 700) CHECK_EQ(on.foreseenPlayers(), size_t{2});
            if (f == 701) CHECK_EQ(on.foreseenPlayers(), size_t{0});
            // A load brings new players, which are foreseen as soon as they have been stepped.
            if (f == 100) point = on.capture(), other = off.capture();
            const auto& banks = on.stage().layer(Layer::Mpl);
            const auto& others = off.stage().layer(Layer::Mpl);
            CHECK_EQ(banks.size(), others.size());
            for (const auto& [i, img] : banks) {
                const EmotePlayer& p = *img.emotePlayer;
                const EmoteModel& m = p.model();
                different += p.values() != others.at(i).emotePlayer->values();
                const auto w = was.find(i);
                if (w == was.end() || w->second.player != img.emotePlayer) continue;
                std::vector<float> now;
                m.inputs(p.values(), now);
                if (now == w->second.way.next) ++exact;
                else ++(on.lineIndex() != line ? cuts : missed);
            }
            line = on.lineIndex();
            was.clear();
            on.foreseeEmotes();
            on.foreseeEmotes();
            for (const auto& [i, img] : banks) {
                const EmoteAhead* way = img.emotePlayer->ahead(on.frame());
                if (img.emoteFading(on.frame())) {
                    CHECK_EQ((!way), true);
                    ++fading;
                    continue;
                }
                if (!way) {
                    ++still;
                    continue;
                }
                CHECK_EQ((moves(on.stage(), on.frame()) || !way->moves), true);
                CHECK_EQ((!img.emotePlayer->ahead(on.frame() + 1)), true);
                was[i] = {img.emotePlayer, *way};
                const EmoteModel& m = img.emotePlayer->model();
                std::vector<float> at;
                way->at(0, at);
                CHECK_EQ((at == way->from), true);
                for (size_t k = 0; k < at.size(); ++k) {
                    if (way->from[k] == way->next[k]) continue;
                    if (way->hold[k] == Hold::None) ++moving[m.inputNames()[k]];
                    else ++held[m.inputNames()[k]][way->hold[k]];
                }
                // On the way: no image that neither frame has, and each point goes evenly along its line.
                m.evaluate(way->from, 0, a);
                m.evaluate(way->next, 0, b);
                std::set<const void*> images;
                for (const auto* pose : {&a, &b}) {
                    for (const auto& x : pose->draws) images.insert(x.icon);
                }
                way->at(1, at);
                m.evaluate(at, 0, b);
                for (float part : {0.25f, 0.5f, 0.75f}) {
                    way->at(part, at);
                    m.evaluate(at, 0, c);
                    for (const auto& x : c.draws) strange += !images.count(x.icon);
                    CHECK_EQ(c.draws.size(), a.draws.size());
                    ++compared;
                    for (size_t v = 0; v < a.draws.size() * EmoteModel::kStride; ++v) {
                        if (v % EmoteModel::kStride >= static_cast<size_t>(EmoteModel::kPoints)) continue;
                        if (std::fabs(c.xs[v] - (a.xs[v] + (b.xs[v] - a.xs[v]) * part)) > 0.01f || std::fabs(c.ys[v] - (a.ys[v] + (b.ys[v] - a.ys[v]) * part)) > 0.01f) {
                            ++uneven;
                            break;
                        }
                    }
                }
                ++passed;
            }
            if (f == 130 || f == 830) on.advance(), off.advance();
            if (f == 700) {
                CHECK_EQ(point.has_value(), true);
                if (!point || !other) break;
                on.load(*point, 0, 0), off.load(*other, 0, 0);
            }
        }
        CHECK_EQ((on.foreseenPlayers() > 0), true);
        on.stop();
        CHECK_EQ(on.foreseenPlayers(), size_t{0});
        CHECK_EQ(different, 0);
        CHECK_EQ(missed, 0);
        CHECK_EQ((exact > 700), true);
        CHECK_EQ((cuts > 0 && cuts < 20), true);
        CHECK_EQ((fading > 10 && fading < 20), true);
        CHECK_EQ((still < 8), true);
        CHECK_EQ((passed > 700), true);
        CHECK_EQ(strange, 0);
        CHECK_EQ(uneven, 0);
        // The loop turns all the time, over its wrap too; the slow blink goes; the quick one is held, passing
        // two pictures on its way there and jumping back; a key without frames; the springs where the bank jolts.
        CHECK_EQ((moving["turn"] > 600), true);
        CHECK_EQ((held["turn"].empty()), true);
        CHECK_EQ((moving["eye"] > 40), true);
        CHECK_EQ((held["eye"][Hold::Swaps] > 0), true);
        CHECK_EQ((held["eye"][Hold::Set] > 0), true);
        CHECK_EQ((held["lean"][Hold::Set] > 0), true);
        // The brow runs past where it ends in a frame that changes its picture once; back it goes slowly.
        CHECK_EQ((held["brow"][Hold::Swaps] > 0), true);
        CHECK_EQ((moving["brow"] > 20), true);
        CHECK_EQ((moving["lean"] > 200), true);
        CHECK_EQ((moving["hair"] > 200), true);
        CHECK_EQ((moving["sway"] > 50), true);
        CHECK_EQ((held["sway"][Hold::Set] > 0), true);
        CHECK_EQ((held["hair"][Hold::Place] > 0), true);
    }
    fs::remove_all(dir);
}

// The parts of it: a variable set at once, moved in one frame, read out frame by frame; the pictures passed.
void testEmoteJumps() {
    using namespace nyan::cs2;
    const std::string file = testdata::emoteModel(255);
    auto loaded = EmoteModel::load({reinterpret_cast<const uint8_t*>(file.data()), file.size()}, 0);
    CHECK_EQ((loaded.has_value()), true);
    if (!loaded) return;
    const auto model = std::make_shared<const EmoteModel>(std::move(*loaded));
    const auto swaps = model->swaps();
    const auto input = [&](const char* name) { return static_cast<size_t>(model->input(name)); };
    CHECK_EQ(model->input("nothing"), -1);
    CHECK_EQ((swaps[input("turn")].empty()), true);
    CHECK_EQ(swaps[input("eye")].size(), size_t{1});
    CHECK_EQ(EmoteModel::swapsPassed(swaps[input("eye")], 0, 9.5f), 0);
    CHECK_EQ(EmoteModel::swapsPassed(swaps[input("eye")], 9.5f, 10), 1);
    CHECK_EQ(EmoteModel::swapsPassed(swaps[input("eye")], 10, 19), 0);
    CHECK_EQ(EmoteModel::swapsPassed(swaps[input("eye")], 25, 5), 2);
    CHECK_EQ(EmoteModel::swapsPassed(swaps[input("arm")], 0, 3), 3);
    {
        std::array<EmoteModel::Pose, 3> room;
        const auto strays = [&](const char* name, float a, float b, float distance) {
            std::vector<float> from(model->inputNames().size(), 0);
            from[input(name)] = a;
            return model->straysAtSwaps(from, input(name), b, swaps[input(name)], distance, room);
        };
        CHECK_EQ(EmoteModel::swapsPassed(swaps[input("brow")], 5, 10), 1);
        CHECK_EQ(strays("brow", 5, 10, 1.5f), true);   // from 25 over 30 to 0
        CHECK_EQ(strays("brow", 10, 5, 1.5f), true);
        CHECK_EQ(strays("brow", 5, 10, 6), false);
        CHECK_EQ(strays("brow", 5.75f, 6, 1.5f), false);  // (it gets there with the next frame)
        CHECK_EQ(strays("brow", 5.9f, 6.1f, 1.5f), false);
        CHECK_EQ(strays("brow", 0, 5, 0), false);
        CHECK_EQ(strays("eye", 9, 11, 0), false);  // another picture in the same place
    }
    const auto jumps = [&](auto&& before, auto&& then) {
        EmotePlayer p(model);
        before(p);
        p.step();
        EmotePlayer copy = p;
        std::set<std::string> out;
        copy.noteJumps(&out);
        then(copy);
        copy.step();
        copy.noteJumps(nullptr);
        return out;
    };
    using Names = std::set<std::string>;
    const auto nothing = [](EmotePlayer&) {};
    CHECK_EQ((jumps(nothing, nothing) == Names{}), true);
    CHECK_EQ((jumps(nothing, [](EmotePlayer& p) { p.setVariable("eye", 7); }) == Names{"eye"}), true);
    CHECK_EQ((jumps([](EmotePlayer& p) { p.setVariable("eye", 7); }, [](EmotePlayer& p) { p.setVariable("eye", 7); }) == Names{}), true);
    CHECK_EQ((jumps(nothing, [](EmotePlayer& p) { p.setSampled("eye", 7); }) == Names{}), true);
    CHECK_EQ((jumps(nothing, [](EmotePlayer& p) { p.setVariable("eye", 7, 5); }) == Names{}), true);
    CHECK_EQ((jumps(nothing, [](EmotePlayer& p) { p.setVariable("eye", 7, 1); }) == Names{"eye"}), true);
    CHECK_EQ((jumps([](EmotePlayer& p) { p.hostTween("eye", 7, 4, 1); }, nothing) == Names{}), true);
    CHECK_EQ((jumps([](EmotePlayer& p) { p.step(), p.hostTween("eye", 7, 2, 0); }, nothing) == Names{}), true);
    // Whatever touches the player ends what was foreseen of it.
    EmotePlayer p(model);
    p.step();
    auto way = std::make_shared<EmoteAhead>();
    way->frame = 5, way->changes = p.changes();
    p.setAhead(way);
    CHECK_EQ((p.ahead(5) == way.get()), true);
    CHECK_EQ((!p.ahead(6)), true);
    p.setVariable("eye", 0);
    CHECK_EQ((!p.ahead(5)), true);
}

// Witch's Garden's kind of model: older, its base motion named by the caller.
void testOldEmoteModel() {
    using namespace nyan::cs2;
    const auto load = [](const std::string& file, const char* start) {
        return EmoteModel::load({reinterpret_cast<const uint8_t*>(file.data()), file.size()}, 0, start);
    };
    const std::string file = testdata::oldEmoteModel(true);
    const auto m = load(file, "one|base"), full = load(testdata::oldEmoteModel(false), "one|base");
    CHECK_EQ((m.has_value() && full.has_value()), true);
    if (!m || !full) return;
    CHECK_EQ((m->rgba() == full->rgba()), true);  // whatever its header says of its length
    // The three textures the character needs, in a row; the other's is left out. Grey with alpha, and alpha alone.
    CHECK_EQ(m->textureHeight(), 16);
    CHECK_EQ((m->textureWidth() >= 48 && m->textureWidth() < 64), true);
    std::set<std::array<int, 4>> colours;
    for (size_t k = 0; k + 3 < m->rgba().size(); k += 4) colours.insert({m->rgba()[k], m->rgba()[k + 1], m->rgba()[k + 2], m->rgba()[k + 3]});
    CHECK_EQ((colours == std::set<std::array<int, 4>>{{0, 0, 0, 0}, {0x30, 0x20, 0x10, 0xFF}, {0x50, 0x50, 0x50, 0x60}, {0, 0, 0, 0x70}}), true);

    EmoteModel::Pose pose;
    using Box = std::array<int, 4>;  // the first corner, then the last
    const auto boxes = [&](const char* label) {
        std::vector<Box> out;
        for (const auto& d : pose.draws) {
            if (m->label(d.label) != label || d.maskOnly) continue;
            constexpr int last = EmoteModel::kPoints - 1;
            const auto whole = [](float v) { return static_cast<int>(std::lround(v)); };
            out.push_back({whole(pose.x(d)[0]), whole(pose.y(d)[0]), whole(pose.x(d)[last]), whole(pose.y(d)[last])});
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    using Boxes = std::vector<Box>;
    m->evaluate({{"way", 5}}, 0, pose);
    CHECK_EQ((boxes("big") == Boxes{{26, 12, -6, 28}}), true);
    CHECK_EQ((boxes("plain") == Boxes{{18, 12, -14, 28}}), true);
    CHECK_EQ((boxes("small") == Boxes{{10, 12, -6, 28}}), true);  // its place as the other's, its size its own
    for (const auto& d : pose.draws) CHECK_EQ((d.opacity > 0), (m->label(d.label) != "ghost" && m->label(d.label) != "white"));
    CHECK_EQ((boxes("kept") == Boxes{{-8, 32, 8, 48}}), true);
    CHECK_EQ((boxes("eased") == Boxes{{17, -8, 33, 8}}), true);  // 25, not 50
    CHECK_EQ((boxes("other").empty()), true);
    // An angle goes the short way round: from 350 to 10 through 0. Half a turn goes straight.
    for (const auto& [way, degrees] : std::vector<std::pair<float, float>>{{0, 350}, {2.5f, 355}, {5, 0}, {7.5f, 5}, {10, 10}, {15, 100}, {20, 190}}) {
        m->evaluate({{"way", way}}, 0, pose);
        int seen = 0;
        for (const auto& d : pose.draws) {
            if (m->label(d.label) != "nod") continue;
            ++seen;
            const float a = degrees * 3.14159265f / 180.0f;
            const float x = -8 * std::cos(a) + 8 * std::sin(a), y = -8 * std::sin(a) - 8 * std::cos(a);
            CHECK_EQ((std::fabs(pose.x(d)[0] - x) < 0.01f && std::fabs(pose.y(d)[0] - y) < 0.01f), true);
        }
        CHECK_EQ(seen, 1);
    }
    m->evaluate({{"way", 5}}, 0, pose);

    for (const auto& d : pose.draws) {
        const std::string& label = m->label(d.label);
        if (label == "seen") {
            CHECK_EQ(d.clip >= 0, true);
            if (d.clip >= 0) CHECK_EQ((pose.clips[static_cast<size_t>(d.clip)] == std::array<float, 4>{184, -16, 216, 16}), true);
        } else {
            CHECK_EQ(d.clip, -1);
        }
        if (label == "lash" || label == "iris") {
            CHECK_EQ(d.stencilCount, 1u);
            const auto& s = pose.stencils[d.stencilAt];
            CHECK_EQ(s.mode, label == "lash" ? 2 : 1);
            CHECK_EQ(s.maskCount, 1u);  // (not the other showing's too)
            const auto& mask = pose.draws[pose.masks[s.maskAt]];
            CHECK_EQ(m->label(mask.label), std::string(label == "lash" ? "hole" : "white"));
            CHECK_EQ(mask.opacity, label == "lash" ? 1.0f : 0.0f);  // unseen, it masks all the same
            if (label == "iris") CHECK_EQ(std::lround(pose.x(d)[0] - pose.x(mask)[0]), 2L);
        } else {
            CHECK_EQ(d.stencilCount, 0u);
        }
    }
    CHECK_EQ((boxes("iris") == Boxes{{-156, -8, -140, 8}, {144, -8, 160, 8}}), true);

    // The motion that runs by itself, by the clock the player keeps.
    CHECK_EQ(m->runs(), true);
    const std::string clock = EmoteModel::kClock;
    for (const auto& [frames, x] : std::vector<std::pair<float, int>>{{0, 0}, {10, 20}, {20, 0}, {35, 30}}) {
        m->evaluate({{"way", 0}, {clock, frames}}, 0, pose);
        CHECK_EQ((boxes("tip") == Boxes{{x - 8, -98, x + 8, -82}}), true);
    }
    EmotePlayer player(std::make_shared<const EmoteModel>(*m));
    for (int k = 0; k < 7; ++k) player.step();
    CHECK_EQ(player.values()[clock], 7.0f);

    // The other character; and no name or a wrong one: nothing to show.
    const auto other = load(file, "two|base");
    CHECK_EQ((other && other->textureWidth() == 64 && !other->runs()), true);
    for (const char* none : {"", "one", "one|nothing", "three|base"}) {
        if (const auto e = load(file, none)) {
            e->evaluate(std::map<std::string, float>{}, 0, pose);
            CHECK_EQ((pose.draws.empty()), true);
        }
    }
}

// A spec with the motion between the body and the first argument, and a mouth without #lip_variable: the engine before
// emotedriver.dll. With the DLL there the same files read the newer way.
void testOldEmoteSpec() {
    using namespace nyan::cs2;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-emote-spec-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string inc =
        "#defval\nlean 3\n#dif\n1 mouth\n2 lens\n#pattern\n%1 0\nlips 5\nchin 1\n%1 1\nlips 7\n%1 2\nlips 9\n%2 0\nglass 0\n%2 1\nglass 1\n"
        "#chain\n1 fade 12\n2 fade 30\n"
        "#lip_table\n1 0 fix 50 700 20 21 22\n1 1 linear 40 700 30 31 32\n#lip_flow\n1 0 1,8,1 2,8,0\n1 1 2,4,1\n";
    const std::vector<std::pair<std::string, std::string>> files{
        {"m2view.cnf", "#profile\nwho who.pfl\n"},
        {"who.pfl", "#charaname\na one m\n#motname\na 0 rest who.dif\na 1 walk other.dif\n"},
        {"who.dif", "#include\nwho.inc\n#position\n10 20\n"},
        {"other.dif", "#include\nwho.inc\n#position\n30 40\n"},
        {"who.inc", inc}};
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(files);
    for (const bool dll : {false, true}) {
        if (dll) std::ofstream(dir / "emotedriver.dll", std::ios::binary) << testdata::emoteLibrary();
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        const EmoteProfiles profiles = EmoteProfiles::load(assets);
        const auto r = profiles.resolve("who,a,0,1,1");
        CHECK_EQ(r.has_value(), true);
        if (!r) continue;
        CHECK_EQ(r->motionInSpec, !dll);
        CHECK_EQ(r->vars.at("lean"), 3.0f);
        CHECK_EQ(r->vars.at("lips"), dll ? 5.0f : 7.0f);
        CHECK_EQ(r->vars.at("glass"), 1.0f);
        // The mouth: the variable the value's own pattern sets, or none.
        CHECK_EQ(r->lipVariable, std::string(dll ? "" : "lips"));
        CHECK_EQ(r->lipRest, dll ? 20.0f : 30.0f);
        CHECK_EQ(r->lipLevelMin, dll ? 50.0f : 40.0f);
        CHECK_EQ(r->lipFlow.size(), size_t{dll ? 2u : 1u});
        if (!dll) {
            CHECK_EQ(profiles.resolve("who,a,0,0,0")->lipVariable, std::string("lips"));  // the first of its two
            CHECK_EQ(profiles.resolve("who,a,0,2,0")->lipVariable, std::string());       // no row of the table
            // The motion names the set and the display profile.
            const auto walk = profiles.resolve("who,a,1,1,1");
            CHECK_EQ((walk && walk->idle == "walk" && walk->posX == 30 && r->idle == "rest" && r->posX == 10), true);
            CHECK_EQ((profiles.resolve("who,a") && profiles.resolve("who,a")->idle == "rest"), true);
        }
        // Which argument changed, and so whose #chain row.
        CHECK_EQ(EmoteProfiles::chainFade(*r, "who,a,0,0,1", "who,a,0,1,1"), dll ? 30 : 12);
        CHECK_EQ(EmoteProfiles::chainFade(*r, "who,a,0,1,0", "who,a,0,1,1"), dll ? 0 : 30);
    }
    fs::remove_all(dir);
}

// `mpl <n> m2draw`, `m2eff` and `m2splay`, and a model that can't be read.
void testEmoteCommands() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-emote-commands-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto files = testdata::emoteFiles();
    for (auto& [name, text] : files) {
        if (name == "m2view.cnf") text = "#profile\nwho who.pfl\nbad bad.pfl\n#fade\n14\n";
    }
    files.push_back({"broken.psz", "no model"});
    files.push_back({"bad.pfl", "#charaname\na x broken\n#motname\na 0 idle who.dif\n"});
    // (1, 10) (2, 20) (4, 40): a straight line but for what goes before and after; then the same around.
    files.push_back({"spline.inf", "#up\nsway 1,10 2,10 4,20\nnothing 9,10 9,20\n#round loop // around\nsway 3,10 3,10 3,10\n#two\nsway 1,10 5,10\n"});
    std::vector<std::pair<T, std::string>> lines;
    const auto page = [&](std::initializer_list<const char*> commands) {
        for (const char* c : commands) lines.push_back({T::Command, c});
        lines.push_back({T::Message, "."});
        lines.push_back({T::Input, ""});
    };
    page({"mpl 0 who,a,0,0,0", "mpl 0 pos 100 300", "#101 = 4", "week 103 2012 #101 3", "week 104 2024 2 29", "week 105 2000 1 2"});
    page({"mpl 0 who,a,0,1,0", "mpl 0 m2draw 40"});   // 1: no fade of its own (the arm comes at once)
    page({"mpl 0 who,b,0,1,0", "mpl 0 m2draw 50"});   // 2: a model change's 14, made 50
    page({"mpl 0 who,a,0,1,0"});                      // 3: 14
    page({"mpl 0 m2draw"});                           // 4: 30
    page({"mpl 0 m2eff 0", "mpl 0 who,b,0,1,0"});     // 5: none
    page({"mpl 0 m2draw 20", "mpl 0 m2eff 1"});       // 6: none
    page({"mpl 0 who,a,0,1,0", "mpl 0 m2draw 0"});    // 7: none
    page({"mpl 0 m2splay up"});
    page({"mpl 0 m2splay"});
    page({"mpl 3 m2draw 9", "mpl 3 m2splay up", "mpl 2 bad,a,0,0,0"});
    files.push_back({"ch.cst", cstFile(lines)});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(files);
    std::ofstream(dir / "emotedriver.dll", std::ios::binary) << testdata::emoteLibrary();
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        const EmoteProfiles profiles = EmoteProfiles::load(assets);
        CHECK_EQ((profiles.course("none") == nullptr), true);
        const auto* up = profiles.course("up");
        const auto* round = profiles.course("round");
        const auto* two = profiles.course("two");
        CHECK_EQ((up && round && two && !up->loop && round->loop), true);
        if (up && round && two) {
            const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
            const auto& line = up->vars.at("sway");
            for (const auto& [t, v] : std::vector<std::pair<int, float>>{{0, 0}, {10, 1}, {15, 1.5f}, {30, 3}, {40, 4}, {900, 4}}) {
                CHECK_EQ(near(up->at(line, t), v), true);
            }
            CHECK_EQ(round->vars.at("sway").size(), size_t{6});
            for (int t : {0, 25, 49, 50, 1234}) CHECK_EQ(near(round->at(round->vars.at("sway"), t), 3), true);
            CHECK_EQ(two->at(two->vars.at("sway"), 15), 1.0f);  // two points: held
            CHECK_EQ(two->at(two->vars.at("sway"), 20), 5.0f);
        }

        VarStore vars;
        ScenePlayer scene(assets, vars);
        int complaints = 0;
        scene.log = [&](const std::string& s) { complaints += s.find("broken.psz") != std::string::npos; };
        scene.start("ch");
        const auto bank = [&]() -> const StageImage& { return scene.stage().layer(Layer::Mpl).at(0); };
        const auto next = [&] {  // the next page, then how long a crossfade it has
            scene.advance();
            int fading = 0;
            for (int k = 0; k < 5; ++k) scene.tick();
            for (int k = 0; k < 100; ++k) {
                fading = std::max(fading, bank().emoteFading(scene.frame()) ? bank().emoteFadeFrames : 0);
                scene.tick();
            }
            return fading;
        };
        for (int k = 0; k < 100; ++k) scene.tick();
        CHECK_EQ(vars.get(103), 2);  // `week`: a Tuesday, a Thursday and a Sunday
        CHECK_EQ(vars.get(104), 4);
        CHECK_EQ(vars.get(105), 0);
        for (int expected : {40, 50, 14, 30, 0, 0, 0}) CHECK_EQ(next(), expected);
        // The course on the spring's variable, times its scale (30); what the springs do besides is small.
        const auto sway = [&] { return bank().emotePlayer->values()["sway"]; };
        const float before = sway();
        next();
        CHECK_EQ((std::fabs(sway() - before - 120) < 20), true);
        // It is kept in a save, and begins again there.
        const auto saved = scene.capture();
        CHECK_EQ((saved.has_value()), true);
        next();
        CHECK_EQ((std::fabs(sway() - before) < 20), true);
        next();
        CHECK_EQ(complaints, 1);  // tried once, not every frame
        if (saved) {
            scene.load(*saved, 0, 0);
            for (int k = 0; k < 100; ++k) scene.tick();
            CHECK_EQ(bank().emoteCourse, std::string("up"));
            CHECK_EQ((std::fabs(sway() - before - 120) < 20), true);
        }
        scene.stop();
    }
    fs::remove_all(dir);
}

// #pattern_shift: what an argument adds to a variable that the body digits set.
void testEmoteShift() {
    using namespace nyan::cs2;
    using T = CstLineType;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("nyan-emote-shift-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto files = testdata::emoteFiles();
    for (auto& [name, text] : files) {
        if (name == "who.pfl") text = "#charaname\na x one\nb x two\n#motname\na 0 idle who.dif body.dif\nb 0 idle who.dif body.dif\n";
        if (name == "who.inc") text = "#dif\n1 eye\n2 arm\n#pattern\n%1 0\neye 0\n%1 1\neye 0\n%1 2\neye 0\n%2 0\narm 0\n%2 1\narm 1\n"
                                      "#chain\n1 linear 10\n2 fix 0\n#pattern_shift\n%1 1\nsway 20 linear 10\n%1 2\nsway -8 linear 4\n";
    }
    files.push_back({"body.dif", "#dif\n1 look\n#pattern\n%1 1 ahead default\nsway 0\n%1 2 left\nsway 10\n#chain\n1 linear 10\n"});
    std::vector<std::pair<T, std::string>> lines;
    for (const char* c : {"mpl 0 who,a,0,0", "mpl 0 who,a,1,0", "mpl 0 who,a,1,1", "mpl 0 m2body 2", "mpl 0 who,a,2,1", "mpl 0 who,a,0,1",
                          "mpl 0 who,b,1,1"}) {
        lines.push_back({T::Command, c});
        lines.push_back({T::Message, "."});
        lines.push_back({T::Input, ""});
    }
    files.push_back({"ch.cst", cstFile(lines)});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(files);
    std::ofstream(dir / "emotedriver.dll", std::ios::binary) << testdata::emoteLibrary();
    {
        nyan::DirectoryGameFolder folder(dir.string());
        const AssetIndex assets = AssetIndex::load(folder);
        VarStore vars;
        ScenePlayer scene(assets, vars);
        scene.start("ch");
        const auto sway = [&] { return scene.stage().layer(Layer::Mpl).at(0).emotePlayer->values()["sway"]; };
        const auto settle = [&] {
            for (int k = 0; k < 60; ++k) scene.tick();
            return sway();
        };
        CHECK_EQ(settle(), 0.0f);
        // Where each page ends, and how many frames its move takes: the shift's own; held through another
        // argument's change; under the body digit's move; to another shift; and back, always 20.
        std::optional<ScenePlayer::Resume> saved;
        for (const auto& [to, frames] : std::vector<std::pair<float, int>>{{20, 10}, {20, 0}, {30, 10}, {2, 4}, {10, 20}}) {
            scene.advance();
            float last = sway();
            int moved = 0;
            for (int k = 0; k < 60; ++k) {
                scene.tick();
                moved += sway() != last;
                last = sway();
            }
            CHECK_EQ((std::fabs(last - to) < 1e-3f), true);
            CHECK_EQ(moved, frames);
            if (to == 2) saved = scene.capture();
        }
        // Another model: there at once.
        scene.advance();
        CHECK_EQ(settle(), 30.0f);
        // A save takes it from the spec.
        CHECK_EQ(saved.has_value(), true);
        if (saved) {
            scene.load(*saved, 0, 0);
            CHECK_EQ((std::fabs(settle() - 2) < 1e-3f), true);
        }
        scene.stop();
    }
    fs::remove_all(dir);
}

// CatSystem2: the exchange of red and blue after the JPEG decoder, in the two forms that the engines
// have, whatever registers hold the pixel.
void testJpegColourOrder() {
    using nyan::Bytes;
    auto found = [](const Bytes& code, size_t cut = 0) {
        Bytes exe(4096, 0x90);
        std::copy(code.begin(), code.end(), exe.begin() + 1000);
        if (cut) exe.resize(1000 + code.size() - cut);
        return nyan::cs2::exchangesJpegColours(exe);
    };
    CHECK_EQ(found({}), false);
    // mov al, [ecx + 2]; xor [ecx], al; mov dl, [ecx]; xor [ecx + 2], dl; mov al, [ecx + 2]; xor [ecx], al
    const Bytes bytes = {0x8a, 0x41, 2, 0x30, 0x01, 0x8a, 0x11, 0x30, 0x51, 2, 0x8a, 0x41, 2, 0x30, 0x01};
    CHECK_EQ(found(bytes), true);
    CHECK_EQ(found(bytes, 1), false);  // cut short
    Bytes other = bytes;
    other[4] = 0x03;  // xor [ebx], al: not the same pixel
    CHECK_EQ(found(other), false);
    other = bytes;
    other[2] = 1;  // green
    CHECK_EQ(found(other), false);
    // movzx ebx, [esi + ecx + 2]; movzx edx, [ecx + esi]; xor edx, ebx; mov [esi + ecx], dl; movzx edx, dl;
    // xor edx, ebx; xor [esi + ecx], dl; mov [ecx + esi + 2], dl
    const Bytes wide = {0x0f, 0xb6, 0x5c, 0x0e, 2, 0x0f, 0xb6, 0x14, 0x31, 0x33, 0xd3, 0x88, 0x14, 0x0e,
                        0x0f, 0xb6, 0xd2, 0x33, 0xd3, 0x30, 0x14, 0x0e, 0x88, 0x54, 0x31, 2};
    CHECK_EQ(found(wide), true);
    CHECK_EQ(found(wide, 1), false);
    other = wide;
    other[25] = 1;
    CHECK_EQ(found(other), false);
}

int main() {
    testJpegColourOrder();
    testAnm();
    testFontStyle();
    testCff2Font();
    testCgKey();
    testSceneTranslation();
    testSceneTranslationJoins();
    testRenderTransitionFrames();
    testTransitionsLeft();
    testSavesKept();
    testSceneCommandRules();
    testMosaicLevels();
    testSceneFlow();
    testDisplaySlots();
    testWindowTheme();
    testChoiceScreenRequests();
    testChoiceWindowDialogRank();
    testWindowThemeMissingParts();
    testChoiceScreenSaveAndTexts();
    testVoicesAndShake();
    testUnknownWordsAndPlaneLists();
    testSceneWindow();
    testRevealClock();
    testAfterImageModes();
    testImageSlotLoads();
    testSplineStopAndClone();
    testImageLoadScale();
    testBlurMatchesReference();
    testStretchMatchesReference();
    testSoundChannels();
    testSoundDelayAndSave();
    testKeyOrder();
    testStoryInputModes();
    testHgImageOpen();
    testHgDecode();
    testFesEmptyLabels();
    testTextIds();
    testEmotePoints();
    testEmoteAhead();
    testEmoteJumps();
    testOldEmoteModel();
    testOldEmoteSpec();
    testEmoteCommands();
    testEmoteShift();
    testLoadAhead();
    testFesFileFont();
    testFesWaitTiming();
    testUtf8ToSjis();
    testSaveRoundTrip();
    testExpr();
    testMessage();
    testMersenneTwister();
    testCursorFile();
    testConcent();
    testDigi();
    testDarkTri();
    testFilmNoise();
    testEnergy();
    testSteam();
    testDash();
    testRising4();
    testRingWave();
    testWcMirror();
    testPaper();
    testWcSlash();
    testRubble();
    testWcThunder();
    testProtect();
    testStar();
    testExprode();
    testCmnptcl();
    testWcDark();
    testRadiate();
    testRain();
    testSpark2();
    testS040101();
    testWcRound();
    testWcSteam();
    testSwordSpark();
    testSArrow();
    testCFadeMotion();
    testDispMotion();
    testMoments();
    testImageMode();
    testKcsNativeCalls();
    testParticleOrder();
    testParticlesAhead();
    testParticlesThrown();
    testParticlesTumble();
    testVCodeSeed();
    testBlowfish();
    testKifNameCipher();
    testKifSeedSearch();
    testLooseFolders();
    testVoiceEntries();
    testFesTables();
    testFesPictures();
    testFesPlaneDraw();
    testFesMayWipe();
    testExecfesInPlace();
    testFesAhead();
    testFesAheadHolds();
    testUndrawnObjects();
    testPeFileVersion();
    testHiddenPlaneThroughParent();
    testWindowOrder();
    testFesEngineRules();
    testFesFocusRules();
    testSjis();
    testEngineDetection();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("All core tests passed");
    return 0;
}
