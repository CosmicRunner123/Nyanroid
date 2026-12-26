// Unit tests for the Innocent Grey (Flowers) core, on data made up here. Run via `ctest`.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "nyan/common/engine.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/ig/font.hpp"
#include "nyan/ig/fonts_wanted.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/host.hpp"
#include "nyan/ig/game_files.hpp"
#include "nyan/ig/iga_archive.hpp"
#include "nyan/ig/image.hpp"
#include "nyan/ig/interp_bytes.hpp"
#include "nyan/ig/natives.hpp"
#include "nyan/ig/pe_image.hpp"
#include "nyan/ig/save_store.hpp"
#include "nyan/ig/screens.hpp"
#include "nyan/ig/script.hpp"
#include "nyan/ig/smooth.hpp"

namespace {

using nyan::Bytes;
using nyan::ByteSpan;
using nyan::readLE32;
using namespace nyan::ig;

int failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

#define CHECK_EQ(a, b)                                                                   \
    do {                                                                                 \
        if (!((a) == (b))) {                                                             \
            std::printf("FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b);           \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

template <typename F>
bool throws(F f) {
    try {
        f();
    } catch (const nyan::Error&) {
        return true;
    }
    return false;
}

class MemoryFile final : public nyan::RandomAccessFile {
public:
    explicit MemoryFile(Bytes data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > data_.size() || length > data_.size() - offset) nyan::fail("read past the end");
        std::memcpy(dst, data_.data() + offset, length);
    }

private:
    Bytes data_;
};

// A folder of made-up files; "plugin/Script.dll" style names are files in subfolders.
class MemoryFolder final : public nyan::GameFolder {
public:
    explicit MemoryFolder(std::map<std::string, Bytes> files) : files_(std::move(files)) {}
    std::vector<std::string> list() const override { return listDir(""); }
    std::vector<std::string> listDir(const std::string& sub) const override {
        std::vector<std::string> out;
        const std::string prefix = sub.empty() ? "" : nyan::toLowerAscii(sub) + "/";
        for (const auto& [name, _] : files_) {
            std::string lower = nyan::toLowerAscii(name);
            if (lower.compare(0, prefix.size(), prefix) != 0) continue;
            std::string rest = name.substr(prefix.size());
            if (rest.find('/') == std::string::npos) out.push_back(rest);
        }
        return out;
    }
    std::unique_ptr<nyan::RandomAccessFile> open(const std::string& name) const override {
        for (const auto& [n, data] : files_) {
            if (nyan::toLowerAscii(n) == nyan::toLowerAscii(name)) return std::make_unique<MemoryFile>(data);
        }
        return nullptr;
    }
    std::string displayName() const override { return "memory"; }

private:
    std::map<std::string, Bytes> files_;
};

void putVarint(Bytes& out, uint32_t v) {
    // Big-endian groups of 7 bits, each in bits 1..7 of a byte; bit 0 set on the last byte.
    uint8_t groups[5];
    int n = 0;
    do {
        groups[n++] = static_cast<uint8_t>(v & 0x7f);
        v >>= 7;
    } while (v);
    for (int i = n - 1; i >= 0; --i) out.push_back(static_cast<uint8_t>((groups[i] << 1) | (i == 0 ? 1 : 0)));
}

struct MadeUpEntry {
    std::string name;
    Bytes data;
};

// Builds an IGA0 archive of `version` from the entries, scrambling data as version 2 does.
Bytes buildArchive(const std::vector<MadeUpEntry>& entries, uint16_t version = 2) {
    Bytes index, names, data;
    uint32_t nameAt = 0;
    for (const auto& e : entries) {
        putVarint(index, nameAt);
        putVarint(index, static_cast<uint32_t>(data.size()));
        putVarint(index, static_cast<uint32_t>(e.data.size()));
        for (unsigned char c : e.name) putVarint(names, c);
        nameAt += static_cast<uint32_t>(e.name.size());
        for (size_t i = 0; i < e.data.size(); ++i) {
            data.push_back(version == 2 ? static_cast<uint8_t>(e.data[i] ^ ((i + 2) & 0xff)) : e.data[i]);
        }
    }
    Bytes out = {'I', 'G', 'A', '0', 0x12, 0x34, 0x56, 0x78, static_cast<uint8_t>(version), 0, 0, 0, 2, 0, 0, 0};
    putVarint(out, static_cast<uint32_t>(index.size()));
    out.insert(out.end(), index.begin(), index.end());
    putVarint(out, static_cast<uint32_t>(names.size()));
    out.insert(out.end(), names.begin(), names.end());
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

Bytes counting(size_t n, uint8_t start) {
    Bytes b(n);
    for (size_t i = 0; i < n; ++i) b[i] = static_cast<uint8_t>(start + i * 7);
    return b;
}

void testVarint() {
    // 0x1001ae20: v = (v << 7) | byte until bit 0 is set; the value is v >> 1.
    const uint8_t one[] = {0x03};
    const uint8_t* p = one;
    CHECK_EQ(readVarint(p, one + 1), 1u);
    CHECK(p == one + 1);
    const uint8_t two[] = {0x02, 0x01};  // (0x02 << 7 | 0x01) >> 1 = 0x80
    p = two;
    CHECK_EQ(readVarint(p, two + 2), 0x80u);
    const uint8_t open[] = {0x02, 0x04};  // no closing byte
    p = open;
    CHECK(throws([&] { readVarint(p, open + 2); }));
    for (uint32_t v : {0u, 1u, 63u, 64u, 127u, 128u, 8191u, 8192u, 1000000u, 0x0fffffffu}) {
        Bytes b;
        putVarint(b, v);
        const uint8_t* q = b.data();
        CHECK_EQ(readVarint(q, b.data() + b.size()), v);
        CHECK(q == b.data() + b.size());
    }
}

void testArchive() {
    const std::vector<MadeUpEntry> made = {{"First.bmp", counting(300, 1)}, {"b.ogg", counting(5, 200)}, {"Zero.s", {}}};
    auto file = std::make_shared<MemoryFile>(buildArchive(made));
    IgaArchive a(file, "made.iga");
    CHECK_EQ(a.version(), 2);
    CHECK_EQ(a.entries().size(), 3u);
    CHECK_EQ(a.entries()[0].name, std::string("First.bmp"));
    CHECK_EQ(a.entries()[1].size, 5u);
    CHECK_EQ(a.entries()[2].size, 0u);
    // Lookups ignore ASCII case.
    CHECK(a.find("first.BMP") == &a.entries()[0]);
    CHECK(a.find("B.OGG") == &a.entries()[1]);
    CHECK(a.find("first") == nullptr);
    // Data comes back unscrambled, whole or in pieces (each piece knows its place in the entry).
    CHECK(a.read(a.entries()[0]) == made[0].data);
    CHECK(a.read(a.entries()[1]) == made[1].data);
    CHECK(a.read(a.entries()[2]).empty());
    uint8_t piece[10];
    a.readAt(a.entries()[0], 290, piece, 10);
    CHECK(std::memcmp(piece, made[0].data.data() + 290, 10) == 0);
    CHECK(throws([&] { a.readAt(a.entries()[0], 295, piece, 10); }));
    auto stream = a.open(a.entries()[0]);
    CHECK_EQ(stream->size(), 300u);
    CHECK(stream->readAt(257, 20) == Bytes(made[0].data.begin() + 257, made[0].data.begin() + 277));

    // Version 1: the same layout, data not scrambled.
    IgaArchive v1(std::make_shared<MemoryFile>(buildArchive(made, 1)), "v1.iga");
    CHECK_EQ(v1.version(), 1);
    CHECK(v1.read(v1.entries()[0]) == made[0].data);

    // Not an archive, another version, a truncated index, data past the end.
    Bytes notIga = buildArchive(made);
    notIga[3] = '1';
    CHECK(throws([&] { IgaArchive(std::make_shared<MemoryFile>(notIga), "x"); }));
    Bytes v3 = buildArchive(made);
    v3[8] = 3;
    CHECK(throws([&] { IgaArchive(std::make_shared<MemoryFile>(v3), "x"); }));
    Bytes cut = buildArchive(made);
    cut.resize(20);
    CHECK(throws([&] { IgaArchive(std::make_shared<MemoryFile>(cut), "x"); }));
    Bytes shortData = buildArchive(made);
    shortData.pop_back();
    CHECK(throws([&] { IgaArchive(std::make_shared<MemoryFile>(shortData), "x"); }));
}

void testUnscramble() {
    // Byte i of an entry is XORed with (i + 2) & 0xFF, wherever a read starts.
    Bytes b(600, 0);
    unscramble(b.data(), b.size(), 0);
    CHECK_EQ(b[0], 2);
    CHECK_EQ(b[253], 255);
    CHECK_EQ(b[254], 0);
    CHECK_EQ(b[599], static_cast<uint8_t>(601));
    Bytes c(3, 0);
    unscramble(c.data(), c.size(), 254);
    CHECK_EQ(c[0], 0);
    CHECK_EQ(c[1], 1);
}

// A minimal PE32 with one section and the given timestamp.
Bytes madeUpPe(uint32_t timestamp) {
    Bytes b(0x400, 0);
    b[0] = 'M';
    b[1] = 'Z';
    nyan::writeLE32(&b[0x3c], 0x80);
    std::memcpy(&b[0x80], "PE\0\0", 4);
    b[0x84] = 0x4c;
    b[0x85] = 0x01;
    b[0x86] = 1;  // one section
    nyan::writeLE32(&b[0x88], timestamp);
    b[0x94] = 0xe0;  // optional header size
    b[0x98] = 0x0b;
    b[0x99] = 0x01;  // PE32
    nyan::writeLE32(&b[0x98 + 28], 0x10000000);
    const size_t sec = 0x98 + 0xe0;
    std::memcpy(&b[sec], ".text", 5);
    nyan::writeLE32(&b[sec + 8], 0x100);
    nyan::writeLE32(&b[sec + 12], 0x1000);
    nyan::writeLE32(&b[sec + 16], 0x100);
    nyan::writeLE32(&b[sec + 20], 0x200);
    nyan::writeLE32(&b[0x210], 0xdeadbeef);
    return b;
}

// A made-up file the fan patch reader takes for the injector's build (fault.cpp notTheInjector): its size, a PE32 with
// its TimeDateStamp, and its two strings where its .rdata maps them. No code.
Bytes madeUpInjector() {
    Bytes b = madeUpPe(0x6295523b);
    b.resize(278528, 0);
    const size_t sec = 0x98 + 0xe0;
    std::memcpy(&b[sec], ".rdata\0\0", 8);
    nyan::writeLE32(&b[sec + 8], 0xb830);    // VirtualSize
    nyan::writeLE32(&b[sec + 12], 0x34000);  // VirtualAddress
    nyan::writeLE32(&b[sec + 16], 0xba00);   // SizeOfRawData
    nyan::writeLE32(&b[sec + 20], 0x33200);  // PointerToRawData
    std::memcpy(&b[0x33200 + 0x3b68], "[injector]", 11);
    std::memcpy(&b[0x33200 + 0x3c80], "Universal Injector", 19);
    return b;
}

// Hiver without d3d9.dll in its folder (most made-up Hiver games): the PC injects nothing, so readFanPatch's note
// that Nyanroid still runs the installed fan patch's text handling is the game's one warning (fault.hpp FanPatch).
bool noD3d9Note(const std::string& w) {
    return w.find("the game's folder has no d3d9.dll") != std::string::npos &&
           w.find("still runs the installed fan patch's text handling") != std::string::npos;
}

void testPe() {
    auto pe = PeImage::parse(madeUpPe(0x599f3338));
    CHECK(pe.has_value());
    if (!pe) return;
    CHECK_EQ(pe->timestamp(), 0x599f3338u);
    CHECK_EQ(pe->imageBase(), 0x10000000u);
    CHECK(pe->read32(0x10001010) == std::optional<uint32_t>(0xdeadbeef));
    CHECK(!pe->read32(0x10002000).has_value());
    CHECK(identifyScriptDll(*pe) == std::optional<Volume>(Volume::Hiver));
    CHECK(!identifyScriptDll(*PeImage::parse(madeUpPe(1))).has_value());
    CHECK(!PeImage::parse(Bytes(100, 0)).has_value());
}

void testDetection() {
    Bytes archive = buildArchive({{"a.s", counting(8, 0)}});
    MemoryFolder flowers({{"script.iga", archive}, {"Plugin/Script.dll", madeUpPe(0x53362fbc)}, {"FLOWERS.exe", {}}});
    CHECK(nyan::detectEngine(flowers) == std::optional{nyan::Engine::InnocentGrey});
    CHECK_EQ(std::string(nyan::engineName(nyan::Engine::InnocentGrey)), std::string("Innocent Grey"));
    // No Script.dll, or script.iga is not an IGA archive: not a Flowers folder.
    MemoryFolder noDll({{"script.iga", archive}});
    CHECK(nyan::detectEngine(noDll) != std::optional{nyan::Engine::InnocentGrey});
    Bytes junk = archive;
    junk[0] = 'X';
    MemoryFolder notIga({{"script.iga", junk}, {"plugin/Script.dll", madeUpPe(0)}});
    CHECK(nyan::detectEngine(notIga) != std::optional{nyan::Engine::InnocentGrey});

    // The game's files: archives mounted by the name before ".iga" (compared with case, as
    // Himorogi's mounts are), entries looked up ignoring A..Z case, loose files after the archives.
    GameFiles game(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", archive},
        {"system.IGA", buildArchive({{"NOTICE07.bmp", counting(4, 9)}})},
        {"system/notice07.bmp", counting(4, 77)},
        {"system/loose.bmp", counting(3, 5)},
        {"plugin/Script.dll", madeUpPe(0x57271576)}}));
    CHECK_EQ(game.archives().size(), 2u);
    CHECK(game.volume() == std::optional<Volume>(Volume::Automne));
    CHECK(game.archive("system") != nullptr);
    CHECK(game.archive("system.iga") != nullptr);
    CHECK(game.archive("SYSTEM") == nullptr);
    auto found = game.locate("system/notice07.bmp");
    CHECK(found.has_value());
    if (found) CHECK(found->archive->read(*found->entry) == counting(4, 9));
    CHECK(game.locate("\\system\\Notice07.BMP").has_value());
    CHECK(!game.locate("System/notice07.bmp").has_value());
    CHECK(!game.locate("system/missing.bmp").has_value());
    CHECK(!game.locate("bgm/notice07.bmp").has_value());
    CHECK(!game.locate("notice07.bmp").has_value());
    // The archive wins over a loose file of the same path; a path no archive holds comes from disk.
    auto f = game.open("system/notice07.bmp");
    CHECK(f && f->readAll() == counting(4, 9));
    auto loose = game.open("system/loose.bmp");
    CHECK(loose && loose->readAll() == counting(3, 5));
    CHECK(game.open("system/none.bmp") == nullptr);
}

Bytes madeUpBmp(int w, int h, int bits, bool bottomUp) {
    const size_t stride = (static_cast<size_t>(w) * bits / 8 + 3) & ~size_t{3};
    Bytes b(54 + stride * h, 0);
    b[0] = 'B';
    b[1] = 'M';
    nyan::writeLE32(&b[2], static_cast<uint32_t>(b.size()));
    nyan::writeLE32(&b[10], 54);
    nyan::writeLE32(&b[14], 40);
    nyan::writeLE32(&b[18], static_cast<uint32_t>(w));
    nyan::writeLE32(&b[22], static_cast<uint32_t>(bottomUp ? h : -h));
    b[26] = 1;
    b[28] = static_cast<uint8_t>(bits);
    for (int y = 0; y < h; ++y) {
        const int fileRow = bottomUp ? h - 1 - y : y;
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &b[54 + stride * fileRow + static_cast<size_t>(x) * (bits / 8)];
            p[0] = static_cast<uint8_t>(x);       // blue
            p[1] = static_cast<uint8_t>(y);       // green
            if (bits >= 24) p[2] = static_cast<uint8_t>(x + y);  // red
            if (bits == 32) p[3] = 0;             // as in the Flowers 32-bit BMPs
        }
    }
    return b;
}

void testImages() {
    for (int bits : {24, 32}) {
        for (bool bottomUp : {true, false}) {
            Image img = decodeImage(madeUpBmp(3, 2, bits, bottomUp));
            CHECK_EQ(img.width, 3);
            CHECK_EQ(img.height, 2);
            // Row 0 is the top row; BGR becomes RGB; alpha is opaque.
            const uint8_t* px = &img.rgba[(1 * 3 + 2) * 4];  // x 2, y 1
            CHECK_EQ(px[0], 3);
            CHECK_EQ(px[1], 1);
            CHECK_EQ(px[2], 2);
            CHECK_EQ(px[3], 255);
        }
    }
    Bytes eight = madeUpBmp(2, 2, 24, true);
    eight[28] = 8;
    CHECK(throws([&] { decodeImage(eight); }));
    Bytes cut = madeUpBmp(4, 4, 24, true);
    cut.resize(60);
    CHECK(throws([&] { decodeImage(cut); }));
    CHECK(throws([&] { decodeImage(Bytes{'G', 'I', 'F', '8'}); }));
}

void testScripts() {
    // A made-up script: text, a choice item, a jump, music, a conditional jump and a stall.
    Bytes s = {
        0x00, 0x04, 0x00, 0x08, 'H', 'e', 'l', 'l', 'o', 0, 0, 0,          // Text, 8-byte padded field
        0x1d, 0x08, 0x03, 0x00, 0x30, 0x00, 0x00, 0x00, 'Y', 'e', 's',     // ChoiceItem -> 0x30, text 3
        0x0d, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,                    // Jump -> 0
        0x22, 0x08, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 'b', '1',          // PlayBgm, name length in byte 7
        0x07, 0x10, 0x00, 0x00, 0x05, 0, 0, 0, 0x02, 0, 0, 0, 0x0c, 0, 0, 0,  // JumpIfNotEqual var 5, 2 -> 0x0c
        0x2e, 0x04, 0x00, 0x00,                                            // an empty case: stalls
    };
    const ByteSpan span(s);
    size_t pc = 0;
    std::vector<uint8_t> ops;
    while (pc < s.size()) {
        Instruction ins = decodeInstruction(Volume::Printemps, span, pc);
        ops.push_back(ins.op);
        pc = ins.next;
    }
    CHECK(pc == s.size());
    CHECK((ops == std::vector<uint8_t>{0x00, 0x1d, 0x0d, 0x22, 0x07, 0x2e}));
    Instruction text = decodeInstruction(Volume::Printemps, span, 0);
    CHECK_EQ(text.stringOffset, 4u);
    CHECK_EQ(text.stringLength, 8u);
    Instruction item = decodeInstruction(Volume::Printemps, span, 12);
    CHECK_EQ(item.stringOffset, 20u);
    CHECK_EQ(item.stringLength, 3u);
    CHECK((jumpTargets(item, span) == std::vector<uint32_t>{0x30}));
    CHECK((jumpTargets(decodeInstruction(Volume::Printemps, span, 23), span) == std::vector<uint32_t>{0}));
    Instruction bgm = decodeInstruction(Volume::Printemps, span, 31);
    CHECK_EQ(bgm.stringLength, 2u);
    CHECK_EQ(bgm.next, 41u);
    CHECK((jumpTargets(decodeInstruction(Volume::Printemps, span, 41), span) == std::vector<uint32_t>{0x0c}));
    CHECK(opcodeInfo(Volume::Printemps, 0x2e)->flow == Flow::Stall);

    // Hiver as installed measures op 00's text (the fan patch): the field is (strlen + 4) & ~3.
    Bytes long300(4 + 300, 'a');
    long300[0] = 0x00;
    long300[1] = 0x04;
    long300[2] = 0x00;
    long300[3] = 0x2c;  // 300 & 0xff: the length byte cannot hold it
    long300.back() = 0;  // 299 letters and a NUL: the field is 300 bytes
    Instruction h = decodeInstruction(Volume::Hiver, ByteSpan(long300), 0);
    CHECK_EQ(h.stringLength, 300u);
    CHECK_EQ(h.next, long300.size());
    CHECK_EQ(decodeInstruction(Volume::Ete, ByteSpan(long300), 0).stringLength, 0x2cu);

    // Opcodes a dispatcher lacks; the opcode set grows by volume.
    const Bytes bb = {0xbb, 0x08, 0, 0, 0, 0, 0, 0};
    CHECK(throws([&] { decodeInstruction(Volume::Printemps, ByteSpan(bb), 0); }));
    CHECK_EQ(decodeInstruction(Volume::Ete, ByteSpan(bb), 0).next, 8u);
    const Bytes c1 = {0xc1, 0x04, 0, 0};
    CHECK(throws([&] { decodeInstruction(Volume::Ete, ByteSpan(c1), 0); }));
    CHECK_EQ(decodeInstruction(Volume::Automne, ByteSpan(c1), 0).next, 4u);
    const Bytes three = {0x03, 0x04, 0, 0};
    CHECK(throws([&] { decodeInstruction(Volume::Hiver, ByteSpan(three), 0); }));
    // Running past the end.
    const Bytes cut = {0x10, 0x04, 0x01, 0x09, 'a', 'b'};
    CHECK(throws([&] { decodeInstruction(Volume::Hiver, ByteSpan(cut), 0); }));
    // The loader NOTs every byte.
    CHECK((decodeScript(Bytes{0xff, 0x00, 0x5a}) == Bytes{0x00, 0xff, 0xa5}));
    // Every handled opcode appears once, in order.
    const auto& all = allOpcodes();
    CHECK_EQ(all.size(), 113u);
    for (size_t i = 1; i < all.size(); ++i) CHECK(all[i - 1].op < all[i].op);
}


// A made-up folder whose script.iga holds the given scripts (stored NOTed, as the games do); Hiver unless
// another Script.dll timestamp is given (Automne 0x57271576).
std::shared_ptr<GameFiles> madeUpGame(const std::vector<std::pair<std::string, Bytes>>& scripts,
                                      uint32_t timestamp = 0x599f3338) {
    std::vector<MadeUpEntry> entries;
    for (const auto& [name, bytes] : scripts) {
        Bytes stored = bytes;
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        entries.push_back({name, stored});
    }
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive(entries)}, {"plugin/Script.dll", madeUpPe(timestamp)}}));
}

void put32le(Bytes& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

void testClock() {
    // Himorogi's pacer at 55 fps: 0x3E80000 / 55 = 1191563 (16.16), 18 or 19 ms a frame.
    FrameClock c(55, 1000);
    c.tick();
    CHECK_EQ(c.now(), 1018u);
    for (int i = 1; i < 55; ++i) c.tick();
    CHECK_EQ(c.now(), 1999u);  // 55 * 1191563 / 65536 = 999.99...
    FrameClock c60(60, 0);
    for (int i = 0; i < 60; ++i) c60.tick();
    CHECK_EQ(c60.now(), 999u);
}

void testSoundOutput() {
    // A Sound.dll stream as the decoder's open sets it up for a 44100 Hz stereo file of 44150 frames (all the
    // games' files are 44100 Hz stereo): 16-bit, blockAlign 4, 176400 bytes a second; the segment is
    // (44100 * 3 * 4) >> 4 = 33075 rounded up to 33076.
    SoundChannel c;
    c.rate = 44100;
    c.channels = 2;
    c.blockAlign = 4;
    c.bytesPerSecond = 176400;
    c.segmentBytes = 33076;
    // lengthMs = 44150 * 4 * 1000 / 176400 = 1001; dataBytes = 1001 * 176400 / 1000 = 176576 (whole frames):
    // a pass is 44144 frames, the file's last 6 are never heard.
    c.lengthMs = 1001;
    c.dataBytes = 176576;
    CHECK_EQ(c.passFrames(), 44144u);
    // Six segments hold stream bytes: the thread stops the buffer at the notification at the end of the sixth,
    // 198456 bytes in, once dsound's cursor is past it: the frame holding it and the 1323 frames (30 ms) the
    // cursor lags the voice. The 6794 frames after the last decoded one are silence.
    CHECK_EQ(c.stopByte(), 198456u);
    CHECK_EQ(c.stopFrames(), 49614u + 1 + 1323);
    // The stream ends on a segment's end: the notification is the next segment's first byte.
    c.dataBytes = 3 * 33076;
    CHECK_EQ(c.stopFrames(), c.passFrames() + 1 + 1323);
    // The 16th notification sits one byte early (16 * segment - 1): it is in the segment's last frame.
    c.dataBytes = 16 * 33076 - 400;
    CHECK_EQ(c.stopByte(), 16u * 33076 - 1);
    CHECK_EQ(c.stopFrames(), 16u * 33076 / 4 + 1323);
    c.dataBytes = 32 * 33076;
    CHECK_EQ(c.stopByte(), 32u * 33076 - 1);
    // An empty stream stops at the first notification.
    c.dataBytes = 0;
    CHECK_EQ(c.passFrames(), 0u);
    CHECK_EQ(c.stopFrames(), 33076u / 4 + 1 + 1323);
    // No format (never opened): nothing.
    SoundChannel none;
    CHECK_EQ(none.passFrames(), 0u);
    CHECK_EQ(none.stopFrames(), 0u);

    // SetVolume's hundredths of a decibel as a gain, as dsound.dll converts it: k = (att + 5) / 10 toward zero,
    // held to -964..-1, the factor floor(65536 * 10^(k / 200)) (0xffff from 0 up), times 1 / 65535.0f.
    const auto gain = [](uint32_t factor) { return static_cast<float>(factor) * (1.0f / 65535.0f); };
    c.attenuation = 0;
    CHECK(c.amplitude() == 1.0);
    c.attenuation = -1;  // k = 0 held to -1: already 0.1 dB down
    CHECK(c.amplitude() == gain(64785));
    CHECK(SoundChannel::gainOf(-14) == gain(64785));
    CHECK(SoundChannel::gainOf(-15) == gain(64785));
    CHECK(SoundChannel::gainOf(-25) == gain(64044));
    c.attenuation = -2000;  // k = -199: -19.9 dB
    CHECK(c.amplitude() == gain(6629));
    // Sound.dll's curve for volume 25 (the default voice: 50 * 50 / 100) is trunc(log10(0.25) * 2000) = -1204,
    // and for 50 -602: k = -119 and -59.
    c.attenuation = -1204;
    CHECK(c.amplitude() == gain(16652));
    c.attenuation = -602;
    CHECK(c.amplitude() == gain(33226));
    // The table's last steps: -9644 is k = -963, factor 1; -9645 and below are k = -964, silent.
    CHECK(SoundChannel::gainOf(-9644) == gain(1));
    CHECK(SoundChannel::gainOf(-9645) == 0.0f);
    c.attenuation = -10000;  // DSBVOLUME_MIN
    CHECK(c.amplitude() == 0.0);
}

void testInterpreter() {
    // a.s: var 3 = 5; var 3 += -2; jump to the end if var 3 == 3 (skipping a Jump back to 0); wait
    // 100 ms; load b.s.
    Bytes a = {0x04, 0x08, 0x03, 0x00};
    put32le(a, 5);
    a.insert(a.end(), {0x05, 0x08, 0x03, 0x00});
    put32le(a, static_cast<uint32_t>(-2));
    a.insert(a.end(), {0x06, 0x10, 0x00, 0x00});
    put32le(a, 3);
    put32le(a, 3);
    put32le(a, 0x28);  // -> the Wait at 0x28
    a.insert(a.end(), {0x0d, 0x08, 0x00, 0x00});
    put32le(a, 0);  // 0x20: Jump 0 (skipped)
    a.insert(a.end(), {0x0e, 0x08, 0x00, 0x00});
    put32le(a, 100);  // 0x28: Wait 100 ms
    a.insert(a.end(), {0x02, 0x04, 0x00, 0x03, 'b', '.', 's'});  // 0x30: LoadScript b.s
    const Bytes b = {0xb5, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00};  // Nop; Halt
    Game g(madeUpGame({{"a.s", a}, {"b.s", b}}));
    CHECK(g.volume() == Volume::Hiver);
    CHECK_EQ(g.state(), states::Logos);
    g.startScript("a.s");
    CHECK_EQ(g.state(), states::Run);
    CHECK_EQ(g.interp().script.size(), a.size() + 1);  // the loader's NUL
    // One instruction per frame.
    g.updateFrame();
    CHECK_EQ(g.var(3), 5);
    g.updateFrame();
    CHECK_EQ(g.var(3), 3);
    g.updateFrame();
    CHECK_EQ(g.interp().pc, 0x28u);
    g.updateFrame();  // Wait: state 5
    CHECK_EQ(g.state(), states::Wait);
    // State 5: the first frame stamps the start; the wait ends once (elapsed * 255) / 100 >= 255,
    // then one more frame puts state 2 back.
    int frames = 0;
    while (g.state() == states::Wait && frames < 100) {
        g.clock().tick();
        g.updateFrame();
        ++frames;
    }
    CHECK_EQ(frames, 8);  // 1 stamp + 6 frames until 18+18+18+18+18+19 >= 100 + 1 to leave
    g.updateFrame();  // LoadScript
    CHECK_EQ(g.interp().scriptName, std::string("b.s"));
    CHECK_EQ(g.interp().pc, 0u);
    g.updateFrame();
    g.updateFrame();
    CHECK_EQ(g.state(), states::Halt);
    CHECK(g.diagnostics().errors.empty());
    CHECK(g.diagnostics().unhandledOps.empty());

    // A click ends a wait early; the wait clears the input.
    Game w(madeUpGame({{"w.s", Bytes{0x0e, 0x08, 0, 0, 0x10, 0x27, 0, 0, 0x5a, 0x04, 0, 0}}}));
    w.startScript("w.s");
    w.updateFrame();
    w.updateFrame();  // stamps
    w.mouseButtons(1, 10, 10);
    w.updateFrame();  // the click ends it
    CHECK(!w.input().left);
    w.updateFrame();
    CHECK_EQ(w.state(), states::Run);

    // A missing script: an empty buffer, recorded as missing; running it is an error.
    Game m(madeUpGame({{"a.s", a}}));
    m.startScript("none.s");
    CHECK(m.diagnostics().missingAssets.count("script/none.s") == 1);
    m.updateFrame();
    CHECK(!m.diagnostics().errors.empty());
}

void testInputAndFlags() {
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    // The halt state reads no input (the boot logos would take the click and clear it).
    g.setState(states::Halt);
    // Enter presses the left button once per key press (Hiver OnKeyDown 0x1000c980).
    g.keyDown(0x0d);
    g.updateFrame();
    CHECK(g.input().left);
    g.clearInput();
    g.keyDown(0x0d);  // auto-repeat: still latched, no new press
    g.updateFrame();
    CHECK(!g.input().left);
    g.keyUp(0x0d);
    g.keyDown(0x0d);
    g.updateFrame();
    CHECK(g.input().left);
    // Ctrl comes from the MK_ word.
    g.mouseButtons(8, 0, 0);
    g.updateFrame();
    CHECK(g.input().ctrl);
    // The skip test: skip mode and either config + 3 == 1 or the current line read.
    g.interp().skip = true;
    g.setConfigByte(3, 0);
    g.interp().messageId = 42;
    CHECK(!g.skipping());
    g.setReadFlag(42, 1);
    CHECK(g.skipping());
    g.setReadFlag(42, 0);
    g.setConfigByte(3, 1);
    CHECK(g.skipping());
    // Config defaults (Hiver FUN_10008780).
    Game d(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    CHECK_EQ(readLE32(&d.config()[0x0c]), 30u);
    CHECK_EQ(readLE32(&d.config()[0xc8]), 60u);
    CHECK_EQ(d.config()[0xcd], 1);
    CHECK_EQ(d.config().size(), Game::kConfigSize);
    // A click turns skip off (the per-frame draw, Hiver FUN_1000b170).
    d.startScript("a.s");
    d.interp().skip = true;
    d.mouseButtons(1, 0, 0);
    d.updateFrame();
    CHECK(!d.interp().skip);
}

void testTransition() {
    // Himorogi's transition: BeginTransition is ignored while one is active, the frame end starts it,
    // EndTransition ends a started one, SetTransitionType is ignored while one is started.
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    CHECK(g.transitionDone());              // Himorogi's .data: done 1 before any BeginTransition
    CHECK_EQ(g.transition.type, 0x100);     // and type 0x100 (outside the table)
    g.setTransitionType(3);
    g.beginTransition(0);
    CHECK(!g.transitionDone());
    CHECK(g.transition.active);
    CHECK(!g.transition.started);
    CHECK_EQ(g.transition.duration, 1u);  // 0 becomes 1
    CHECK_EQ(g.transition.type, 3);
    g.beginTransition(500);                // ignored: one is active
    CHECK_EQ(g.transition.duration, 1u);
    g.endTransition();                     // not started yet: nothing
    CHECK(!g.transitionDone());
    g.updateFrame();                       // the frame end captures the screen
    CHECK(g.transition.started);
    CHECK_EQ(g.transition.start, g.now());
    g.setTransitionType(5);                // ignored while started
    CHECK_EQ(g.transition.type, 3);
    g.endTransition();
    CHECK(g.transitionDone());
    g.updateFrame();                       // done: active and started clear, done stays
    CHECK(!g.transition.active);
    CHECK(!g.transition.started);
    CHECK(g.transitionDone());
    // A transition runs to its end on the clock: done once now > start + duration.
    g.beginTransition(100);
    CHECK(!g.transitionDone());
    g.updateFrame();
    const uint32_t start = g.transition.start;
    while (g.now() <= start + 100) {
        CHECK(!g.transitionDone());
        g.clock().tick();
        g.updateFrame();
    }
    CHECK(g.transitionDone());
    CHECK(!g.transition.active);

    // A DLL fault in a state function (op 4d's fade over 0 ms divides by zero in state 0x29): the PC's
    // process ends, so the game does (UpdateFrame returns 0 and the host closes it).
    Game f(madeUpGame({{"f.s", Bytes{0x4d, 0x08, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00}}}));
    f.startScript("f.s");
    f.updateFrame();
    CHECK_EQ(f.state(), 0x29);
    CHECK(!f.updateFrame());
    CHECK(f.crashed());
    CHECK(!f.running());
    CHECK(f.diagnostics().crash.find("divide") != std::string::npos);
    CHECK_EQ(f.diagnostics().errors.size(), 1u);

    // The CRT rand: holdrand starts at 1 (MSVC's 41, 18467, 6334, ...).
    Game r(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    CHECK_EQ(r.rand(), 41u);
    CHECK_EQ(r.rand(), 18467u);
    CHECK_EQ(r.rand(), 6334u);
}

void testInterpreterReset() {
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    g.startScript("a.s");
    g.var(7) = 9;
    g.viewFlag1 = g.viewFlag2 = 1;
    g.logosAfterEnding = 1;
    g.interp().skip = true;
    g.interp().choiceDepth = 3;
    g.interp().windowShown = false;
    g.text.backlogCount = 5;
    g.text.backlog[2].text = "x";
    g.text.windowType = 1;
    g.text.windowVisible = 1;
    g.text.name = std::string("n");
    g.scene.background = "bg.bmp";
    g.scene.slotName[3] = "s.bmp";
    g.scene.slotX[3] = 40;
    g.scene.cgX = 12;
    g.scene.colourKind = 1;
    g.anim.tween[2].running = 1;
    g.anim.sprite[4].active = 1;
    g.sound.bgmPercent = 40;
    g.sound.names[0x80] = 'v';   // the voice name
    g.sound.names[0x100] = 's';  // SE slot 0's name
    g.sound.names[0] = 'b';      // the BGM name stays
    g.choice.count = 2;
    g.misc.search.number = 4;
    g.misc.movie.number = 2;
    g.resetInterpreter();
    CHECK_EQ(g.var(7), 0);
    CHECK_EQ(g.viewFlag1, 0);
    CHECK_EQ(g.viewFlag2, 0);
    CHECK_EQ(g.logosAfterEnding, 0);
    CHECK(!g.interp().skip);
    CHECK_EQ(g.interp().choiceDepth, 0);
    CHECK(g.interp().windowShown);
    CHECK_EQ(g.text.backlogCount, 0);
    CHECK(g.text.backlog[2].text.empty());
    CHECK_EQ(g.text.windowType, 0);
    CHECK_EQ(g.text.windowVisible, 0);
    CHECK(!g.text.name.has_value());
    CHECK(g.scene.background.empty());
    CHECK(g.scene.slotName[3].empty());
    CHECK_EQ(g.scene.slotX[3], 40);  // the positions stay
    CHECK_EQ(g.scene.cgX, 0);
    CHECK_EQ(g.scene.colourKind, 0);
    CHECK_EQ(g.anim.tween[2].running, 0);
    CHECK_EQ(g.anim.sprite[4].active, 0);
    CHECK_EQ(g.sound.bgmPercent, 100);
    CHECK_EQ(g.sound.names[0x80], 0);
    CHECK_EQ(g.sound.names[0x100], 0);
    CHECK_EQ(g.sound.names[0], 'b');
    CHECK_EQ(g.choice.count, 0);
    CHECK_EQ(g.misc.search.number, 0);
    CHECK_EQ(g.misc.movie.number, 0);
    CHECK(g.diagnostics().errors.empty());

    // Printemps' reset (FUN_10019db0) clears three of the four option slots; Hiver's clears all four.
    Game p(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, 0x53362fbc));
    CHECK(p.volume() == Volume::Printemps);
    for (Game* x : {&p, &g}) {
        x->choice.options[2].text = "c";
        x->choice.options[3].text = "d";
        x->choice.options[3].target = 0x40;
        x->resetInterpreter();
        CHECK(x->choice.options[2].text.empty());
    }
    CHECK_EQ(p.choice.options[3].text, std::string("d"));
    CHECK_EQ(p.choice.options[3].target, 0x40u);
    CHECK(g.choice.options[3].text.empty());
    CHECK_EQ(g.choice.options[3].target, 0u);
}

void testEndRouteReplay() {
    // Op 01 in an ending replay. Hiver: skip and auto off, a 1000 ms transition, the black fade layer, both
    // view flags, state 0x23, and no reset (I+0x1b0 stays 1).
    const Bytes end = {0x01, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00};
    Game h(madeUpGame({{"e.s", end}}));
    h.startScript("e.s");
    h.interp().replay = 1;
    h.interp().autoMode = true;
    h.var(1) = 5;
    h.fadeLayer.alpha = 0x77;  // no layer: FUN_1000bd30 still zeroes the alpha S+0x414 (0x1000bd64)
    h.updateFrame();
    CHECK_EQ(h.state(), 0x23);
    CHECK(!h.interp().autoMode);
    CHECK_EQ(h.interp().replay, 1);
    CHECK_EQ(h.var(1), 5);
    CHECK(h.fadeLayer.present);
    CHECK_EQ(h.fadeLayer.fill, 0xff000000u);
    CHECK_EQ(h.fadeLayer.alpha, 0);
    CHECK_EQ(h.viewFlag1, 1);
    CHECK_EQ(h.viewFlag2, 1);
    CHECK_EQ(h.transition.duration, 1000u);
    // Automne: the interpreter reset first (I+0x1b0 back to 0, the variables cleared), then the same layer.
    Game a(madeUpGame({{"e.s", end}}, 0x57271576));
    CHECK(a.volume() == Volume::Automne);
    a.startScript("e.s");
    a.interp().replay = 1;
    a.var(1) = 5;
    a.updateFrame();
    CHECK_EQ(a.state(), 0x23);
    CHECK_EQ(a.interp().replay, 0);
    CHECK_EQ(a.var(1), 0);
    CHECK(a.fadeLayer.present);
    CHECK_EQ(a.viewFlag2, 1);
}

void testSearchResume() {
    // Op 8b (Hiver): the cursor layer made again, the search screen back at sub-state 2, the window hidden,
    // state 0x25; the search number and flags kept.
    Game g(madeUpGame({{"s.s", Bytes{0x8b, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00}}}));
    g.startScript("s.s");
    g.misc.search.number = 1;
    g.misc.search.flags[3] = 1;
    g.misc.search.hover = 5;
    g.text.windowVisible = g.text.windowVisiblePending = 1;
    g.updateFrame();
    CHECK_EQ(g.state(), 0x25);
    CHECK_EQ(g.interp().pc, 4u);
    CHECK_EQ(g.misc.search.sub, 2);
    CHECK_EQ(g.misc.search.active, 1);
    CHECK_EQ(g.misc.search.hover, 0);
    CHECK(g.misc.search.cursor.exists);
    CHECK_EQ(g.misc.search.number, 1);
    CHECK_EQ(g.misc.search.flags[3], 1);
    CHECK_EQ(g.text.windowVisible, 0);
    CHECK_EQ(g.text.windowVisiblePending, 0);
    CHECK(g.diagnostics().errors.empty());
}

void testChoiceSnapshot() {
    // Op 1b takes the snapshot (Hiver FUN_10031050); back-to-previous-choice (FUN_10032390) copies the scene,
    // text and sound fields back before the rebuild.
    const Bytes c = {0x1b, 0x04, 0x07, 0x00, 0x5a, 0x04, 0x00, 0x00};
    Game g(madeUpGame({{"c.s", c}}));
    g.startScript("c.s");
    g.scene.background = "bg.bmp";
    g.scene.slotName[1] = "sp.bmp";
    g.scene.slotX[1] = 100;
    g.text.backlogCount = 3;
    g.text.backlog[2].text = "line";
    g.text.currentLine = "now";
    std::copy_n("bgm", 3, g.sound.names.begin());
    std::copy_n("se1", 3, g.sound.names.begin() + 0x180);
    g.var(2) = 6;
    g.updateFrame();
    CHECK_EQ(g.state(), states::Choice);
    CHECK_EQ(g.scene.snapshotMark[1], 0xff);
    CHECK_EQ(g.scene.snapshotMark[0], 0);
    // Things change after the choice; then window button 7 goes back.
    g.interp().choiceDepth = 1;
    g.scene.background = "other.bmp";
    g.scene.slotName[1].clear();
    g.text.backlogCount = 9;
    g.text.currentLine = "later";
    g.sound.names.fill(0);
    g.var(2) = 0;
    g.choice.backToPreviousChoice(g);
    CHECK(g.diagnostics().errors.empty());
    CHECK_EQ(g.state(), states::Choice);
    CHECK_EQ(g.interp().choiceDepth, 0);
    CHECK_EQ(g.interp().pc, 0u);
    CHECK_EQ(g.choice.id, 7);
    CHECK_EQ(g.choice.subState, 2);
    CHECK_EQ(g.scene.background, std::string("bg.bmp"));
    CHECK_EQ(g.scene.slotName[1], std::string("sp.bmp"));
    CHECK(g.scene.slots[1].exists);  // the rebuild made the layer again
    CHECK_EQ(g.text.backlogCount, 3);
    CHECK_EQ(g.text.backlog[2].text, std::string("line"));
    CHECK_EQ(g.text.currentLine, std::string("now"));
    CHECK_EQ(g.sound.bgmName(g), std::string("bgm"));
    CHECK_EQ(g.sound.seName(g, 1), std::string("se1"));
    CHECK_EQ(g.var(2), 6);
    // A speaker name in the snapshot: the DLL writes it through the pointer FUN_1001cf00 has just set to 0.
    Game f(madeUpGame({{"c.s", c}}));
    f.startScript("c.s");
    f.text.name = std::string("who");
    f.updateFrame();
    f.interp().choiceDepth = 1;
    bool ended = false;  // an access violation: the process ends (Game::updateFrame would catch it)
    try {
        f.choice.backToPreviousChoice(f);
    } catch (const ProcessEnd& e) {
        ended = std::string(e.what()).find("null pointer") != std::string::npos;
    }
    CHECK(ended);
}

// --- draw order (begin) ---
// The frame's draw list (Game::frame) as Himorogi receives the DrawLayer* calls: draw-scene.md.

bool sameRects(const DrawOp& op, std::array<int32_t, 8> r) {
    return op.dx == r[0] && op.dy == r[1] && op.dw == r[2] && op.dh == r[3] && op.sx == r[4] && op.sy == r[5] &&
           op.sw == r[6] && op.sh == r[7];
}

void testDrawOrder() {
    // Hiver's ADV window (FUN_10023d80): the background, the window block in the DLL's order, then the state
    // machine's draw (the click-wait cursor, FUN_10025270) after it.
    const Bytes s = {0x54, 0x04, 0x00, 0x01, 0x5a, 0x04, 0x00, 0x00};  // ClickWait (cursor); Halt
    Game g(madeUpGame({{"w.s", s}}));
    g.startScript("w.s");
    g.updateFrame();  // the first frame makes the interface layers; op 54: state 0x12
    CHECK_EQ(g.state(), states::ClickWait);
    CHECK(g.frame().ops.empty());  // no background, and the window switch I+0x1f1 is 0
    createLayer(g.scene.backgroundLayer, 0x500, 0x2d0);
    fillLayer(g.scene.backgroundLayer, 0xff102030u);
    g.text.windowVisible = 1;
    g.interp().skip = true;
    g.updateFrame();  // the click wait's sub-state 0
    g.updateFrame();  // sub-state 1: the cursor
    const auto& ops = g.frame().ops;
    CHECK_EQ(ops.size(), 21u);
    if (ops.size() != 21u) return;
    CHECK(ops[0].source.kind == LayerSource::Kind::Fill);
    CHECK_EQ(ops[0].source.fill, 0xff102030u);
    CHECK(sameRects(ops[0], {0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0}));
    CHECK(sameRects(ops[1], {0x3f, 0x21d, 0x47d, 0x9c, 0, 0, 0x47d, 0x9c}));  // the window
    CHECK_EQ(ops[1].alpha, 153);                                               // 60 % of 255
    CHECK(sameRects(ops[2], {0, 0x1a4, 0x500, 0x12c, 0, 0, 0x500, 0x12c}));  // the frame
    CHECK(sameRects(ops[3], {562, 701, 15, 18, 0, 0, 15, 18}));                // bar sprite 1 of 13
    CHECK(sameRects(ops[15], {1162, 701, 33, 18, 600, 0, 33, 18}));            // bar sprite 13
    CHECK(sameRects(ops[16], {0x484, 0x1b2, 0x54, 0x68, 0, 0, 0x54, 0x68}));  // the gauge, frame 0
    // The name and message layers where Hiver's fan patch moves them (d3d9 FUN_1001dcf0), their own sizes.
    CHECK(ops[17].source.kind == LayerSource::Kind::Text);
    CHECK(sameRects(ops[17], {0xe1, 0x22c, 0xfa, 0x30, 0, 0, 0xfa, 0x30}));
    CHECK(ops[18].source.kind == LayerSource::Kind::Text);
    CHECK(sameRects(ops[18], {0x16d, 0x232, 0x280, 200, 0, 0, 0x280, 200}));
    CHECK(sameRects(ops[19], {726, 701, 30, 18, 164, 40, 30, 18}));  // the skip indicator, row 2
    CHECK_EQ(ops[19].alpha, 0xff);
    CHECK(sameRects(ops[20], {0x424, 0x294, 0x20, 0x20, 0x20, 0, 0x20, 0x20}));  // the cursor, its frame 1
    CHECK(!g.frame().transition);
}

void testDrawStoredAlpha() {
    // Op 4d's fade draws the page window and the bar at I+0x634 and no text; the hover highlight (DrawLayerXYWH,
    // drawn by the click wait in mode 2 after the cursor) inherits the bar's stored alpha.
    const Bytes s = {0x54, 0x04, 0x00, 0x02, 0x5a, 0x04, 0x00, 0x00};
    Game g(madeUpGame({{"w.s", s}}));
    g.startScript("w.s");
    g.updateFrame();
    g.text.windowType = 1;
    g.text.windowVisible = 1;
    g.text.fadeActive = 1;
    g.text.fadeAlpha = 0x140;  // the layer keeps the low byte
    g.mouseMove(570, 705);     // over button 1
    g.updateFrame();
    g.updateFrame();
    const auto& ops = g.frame().ops;
    CHECK_EQ(ops.size(), 4u);
    if (ops.size() != 4u) return;
    CHECK(sameRects(ops[0], {0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0}));
    CHECK_EQ(ops[0].alpha, 0x40);
    CHECK(sameRects(ops[1], {0x232, 0x2bd, 0x27a, 0x14, 0, 0, 0x27a, 0x14}));
    CHECK_EQ(ops[1].alpha, 0x40);
    CHECK(sameRects(ops[2], {0x424, 0x294, 0x20, 0x20, 0x20, 0, 0x20, 0x20}));
    CHECK_EQ(ops[2].alpha, 0xff);
    CHECK(sameRects(ops[3], {562, 701, 15, 18, 0, 20, 15, 18}));
    CHECK_EQ(ops[3].alpha, 0x40);
    // Without the fade the bar is drawn at 0xff again, and the page text layer at (0, 0).
    g.text.fadeActive = 0;
    g.updateFrame();
    CHECK(g.frame().ops.size() >= 3u);
    if (g.frame().ops.size() < 3u) return;
    CHECK_EQ(g.frame().ops[1].alpha, 0xff);
    CHECK(g.frame().ops[2].source.kind == LayerSource::Kind::Text);
    CHECK_EQ(g.frame().ops[2].dx, 0);
}

void testDrawOverlaysAndFade() {
    // FUN_1000b170: the scene draw, the 16 overlay slots in order, the screen switch, the black fade layer
    // last (none in Printemps).
    for (uint32_t stamp : {0x599f3338u, 0x53362fbcu}) {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
        g.startScript("a.s");
        g.updateFrame();
        Overlay o;
        o.present = true;
        o.fill = 0xffffffffu;
        o.width = 0x500;
        o.height = 0x2d0;
        o.dstX = 3;
        o.alpha = 0x80;
        g.overlays[3] = o;
        o.image = "system/x.png";
        o.dstX = 1;
        g.overlays[1] = o;
        g.fadeLayer.present = true;
        g.fadeLayer.fill = 0xff000000u;
        g.fadeLayer.width = 0x500;
        g.fadeLayer.height = 0x2d0;
        g.fadeLayer.alpha = 0x120;
        g.updateFrame();
        const auto& ops = g.frame().ops;
        const bool sp = g.volume() == Volume::Printemps;
        CHECK_EQ(ops.size(), sp ? 2u : 3u);
        if (ops.size() < 2u) continue;
        CHECK(ops[0].source.kind == LayerSource::Kind::Image);
        CHECK_EQ(ops[0].source.path, std::string("system/x.png"));
        CHECK_EQ(ops[0].dx, 1);
        CHECK(ops[1].source.kind == LayerSource::Kind::Fill);
        CHECK_EQ(ops[1].dx, 3);
        CHECK_EQ(ops[1].alpha, 0x80);
        if (sp || ops.size() < 3u) continue;
        CHECK_EQ(ops[2].source.fill, 0xff000000u);
        CHECK(sameRects(ops[2], {0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0}));
        CHECK_EQ(ops[2].alpha, 0x20);
    }
}

void testScreenObjectPasses() {
    // The state switch's passes (Hiver FUN_1000b4f0 / FUN_1000b990): the movie object (0x1a) is made before the
    // state's function and destroyed once the state holds another value; the credits objects (Hiver 0x28 / 0x2a,
    // the others 0x27 / 0x29) likewise, one at a time.
    for (uint32_t stamp : {0x599f3338u, 0x53362fbcu}) {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
        g.startScript("a.s");
        g.misc.movie.number = 3;
        g.setState(states::Movie);
        g.updateFrame();
        CHECK(g.misc.movie.exists);
        CHECK_EQ(g.misc.movie.number, 3);
        g.setState(0x30);  // neither an object nor a function
        g.updateFrame();
        CHECK(!g.misc.movie.exists);
        CHECK_EQ(g.misc.movie.number, 3);
        CHECK_EQ(g.diagnostics().unhandledStates.at(0x30), 1u);
        const bool h = g.volume() == Volume::Hiver;
        const uint8_t a = h ? 0x28 : 0x27, b = h ? 0x2a : 0x29;
        CHECK_EQ(stateFor(g.volume(), StateKind::CreditsA), a);
        CHECK_EQ(stateFor(g.volume(), StateKind::CreditsB), b);
        g.setState(a);
        g.updateFrame();
        CHECK(g.misc.credits.kind != CreditsKind::None);
        CHECK_EQ(g.misc.credits.stateValue, a);
        g.setState(b);
        g.updateFrame();
        CHECK(g.misc.credits.kind != CreditsKind::None);
        CHECK_EQ(g.misc.credits.stateValue, b);
        g.setState(0x30);
        g.updateFrame();
        CHECK(g.misc.credits.kind == CreditsKind::None);
    }
    // The kinds whose numbers differ.
    CHECK_EQ(stateFor(Volume::Hiver, StateKind::Comic), 0x24);
    CHECK_EQ(stateFor(Volume::Ete, StateKind::Comic), 0x22);
    CHECK_EQ(stateFor(Volume::Hiver, StateKind::MovieView), 0x22);
    CHECK_EQ(stateFor(Volume::Automne, StateKind::MovieView), kNoState);
    CHECK_EQ(stateFor(Volume::Hiver, StateKind::SecondBootGf), 0x2d);
    CHECK_EQ(stateFor(Volume::Printemps, StateKind::SecondBootGf), kNoState);
    CHECK_EQ(stateFor(Volume::Hiver, StateKind::ReplayDead), 0x2b);
    CHECK_EQ(stateFor(Volume::Printemps, StateKind::ReplayDead), 0x2a);
    // The movie layer a front end plays: op b2's while its object exists, else Hiver's movie view's.
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    CHECK(&g.misc.liveMovie() == &g.misc.viewMovie);
    CHECK(!g.misc.moviePlaying());
    g.misc.viewMovie.exists = true;
    g.misc.viewMovie.playing = true;
    CHECK(g.misc.moviePlaying());
    g.misc.movieFinished(g);
    CHECK(g.misc.viewMovie.complete);
    g.misc.movie.exists = true;
    CHECK(&g.misc.liveMovie() == &g.misc.movie);
    CHECK(!g.misc.moviePlaying());
}

void testExitRequest() {
    // UpdateFrame while the exit is requested (Hiver 0x1000c1b0): the per-frame draw runs, the state switch and
    // its passes do not; with the request gone they run again. quit() clears the run flag.
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    g.startScript("a.s");
    g.updateFrame();
    g.fillOverlay(0, 0x500, 0x2d0, 0xff000000u, 0xff);
    g.setState(states::Movie);
    g.requestExit();
    CHECK(g.exitRequested());
    CHECK(g.updateFrame());
    CHECK_EQ(g.frame().ops.size(), 1u);
    CHECK(!g.misc.movie.exists);
    g.setState(0x30);
    g.updateFrame();
    CHECK_EQ(g.diagnostics().unhandledStates.count(0x30), 0u);
    g.setExitRequested(false);
    g.setState(states::Movie);
    g.updateFrame();
    CHECK(g.misc.movie.exists);
    g.quit();
    CHECK(!g.running());
    CHECK(!g.updateFrame());
    g.initialize();
    CHECK(g.running());
    CHECK_EQ(g.state(), states::Logos);
}

void testConfigBlock() {
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    const Bytes defaults = g.config();
    CHECK_EQ(defaults.size(), Game::kConfigSize);
    CHECK_EQ(g.configDword(0x0c), 30);
    CHECK_EQ(g.configDword(0x14), 50);
    // Read(stream, config, 0x10ad4): a short file replaces the bytes it has, a long one its first 0x10ad4.
    g.setConfig(Bytes{1, 2, 3});
    CHECK_EQ(g.config().size(), Game::kConfigSize);
    CHECK_EQ(g.config()[2], 3);
    CHECK_EQ(g.config()[3], defaults[3]);
    CHECK_EQ(g.configDword(0x0c), 30);
    g.setConfig(Bytes(Game::kConfigSize + 5, 7));
    CHECK_EQ(g.config().size(), Game::kConfigSize);
    CHECK_EQ(g.config().back(), 7);
    g.setConfigDword(0x10aa0, -2);
    CHECK_EQ(g.configDword(0x10aa0), -2);
    CHECK(throws([&] { (void)g.configDword(Game::kConfigSize - 3); }));
    // Ending flag i: Hiver config + 0x14c + i, the older games + 0x14b + i.
    setEndingFlagByte(g, 2, 9);
    CHECK_EQ(g.config()[0x14e], 9);
    Game p(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, 0x53362fbc));
    setEndingFlagByte(p, 2, 9);
    CHECK_EQ(p.config()[0x14d], 9);
    // Hiver's skip / auto stash is zeroed by the interpreter reset (1001d493 / 1001d499).
    g.interp().stashedSkip = g.interp().stashedAuto = true;
    g.resetInterpreter();
    CHECK(!g.interp().stashedSkip);
    CHECK(!g.interp().stashedAuto);
}

void testSaveStores() {
    // Initialize reads save/config.dat from the store over the defaults; writeConfig writes the whole block.
    auto store = std::make_shared<MemorySaveStore>();
    Bytes saved(0x18, 0);
    saved[0x14] = 77;  // the voice master
    CHECK(store->write("save/config.dat", saved));
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    g.setSaveStore(store);
    g.initialize();
    CHECK_EQ(g.configDword(0x14), 77);
    CHECK_EQ(g.configDword(0x18), 50);  // past the short file: the default
    g.setConfigByte(0, 5);
    g.writeConfig();
    const std::optional<Bytes> written = store->read("save/config.dat");
    CHECK(written.has_value());
    if (written) {
        CHECK_EQ(written->size(), Game::kConfigSize);
        CHECK_EQ((*written)[0], 0);  // config + 0 = (window mode == 1)
        CHECK_EQ((*written)[0x14], 77);
    }
    // "save/" names go to the store, without a missing-file record.
    CHECK(g.exists("save/config.dat"));
    CHECK(!g.exists("save/savedata01.dat"));
    auto f = g.open("save/config.dat");
    CHECK(f != nullptr && f->size() == Game::kConfigSize);
    CHECK(g.open("save/savedata01.dat") == nullptr);
    // (Initialize's quit dialog asks for its two pictures, which the made-up DLL does not name.)
    for (const std::string& m : g.diagnostics().missingAssets) CHECK(m.rfind("save/", 0) != 0);
    // The directory store: flat files, other names refused.
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("nyan_ig_saves_" + std::to_string(std::rand()));
    {
        DirectorySaveStore d(dir);
        CHECK(!d.exists("save/savedata03.dat"));
        CHECK(d.write("save/savedata03.dat", Bytes{1, 2, 3}));
        CHECK(std::filesystem::exists(dir / "savedata03.dat"));
        CHECK(d.exists("save/savedata03.dat"));
        CHECK((d.read("save/savedata03.dat") == Bytes{1, 2, 3}));
        CHECK(!d.write("save/../x.dat", Bytes{1}));
        CHECK(!d.write("other/x.dat", Bytes{1}));
        CHECK(!d.write("save/a/b.dat", Bytes{1}));
        CHECK(!d.read("save/missing.dat").has_value());
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    CHECK_EQ(saveFileName(7), std::string("save/savedata07.dat"));
    CHECK_EQ(saveBlobSize(Volume::Hiver), 0x76c44u);
    CHECK_EQ(saveBlobSize(Volume::Printemps), 0x32930u);
}

void testOverlayHelpers() {
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    g.startScript("a.s");
    g.fillOverlay(2, 0x500, 0x2d0, 0xff000000u, 0x80);
    g.loadOverlay(4, "system/none.png", 10, 20, 0xff);
    CHECK(g.overlays[4].present);
    CHECK(g.overlays[4].missing);
    CHECK_EQ(g.overlays[4].width, 0);
    CHECK_EQ(g.overlays[4].dstX, 10);
    CHECK_EQ(g.diagnostics().missingAssets.count("system/none.png"), 1u);
    g.updateFrame();
    CHECK_EQ(g.frame().ops.size(), 2u);
    if (g.frame().ops.size() == 2u) {
        CHECK(g.frame().ops[0].source.kind == LayerSource::Kind::Fill);
        CHECK_EQ(g.frame().ops[0].alpha, 0x80);
        CHECK(g.frame().ops[1].source.kind == LayerSource::Kind::None);
    }
    g.overlays[2].visible = false;  // SetVisible(0): not drawn
    g.updateFrame();
    CHECK_EQ(g.frame().ops.size(), 1u);
    g.clearOverlay(2);
    CHECK(!g.overlays[2].present);
    CHECK(g.overlays[2].visible);
    g.overlays[5].dstX = 9;  // a slot without a layer keeps its values (FUN_1000bcc0's test)
    g.clearOverlay(5);
    CHECK_EQ(g.overlays[5].dstX, 9);
    CHECK(throws([&] { g.clearOverlay(16); }));
    g.makeFadeLayer();
    CHECK(g.fadeLayer.present);
    CHECK_EQ(g.fadeLayer.fill, 0xff000000u);
    CHECK_EQ(g.fadeLayer.alpha, 0);
    g.clearFadeLayer();
    CHECK(!g.fadeLayer.present);
}

void testScreenSound() {
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    g.startScript("a.s");
    SoundState& s = g.sound;
    CHECK(!s.systemSeExists());
    CHECK(!s.systemSeFinished(g));
    // A voice whose file does not open: the object exists with its volume, without a handle (never finishes).
    s.playVoice(g, "zz000", 40);
    CHECK(s.voiceObjectExists());
    CHECK_EQ(s.voice().volume, 40u);
    CHECK(!s.voiceFinished(g));
    s.setVoiceVolume(g, 60);
    CHECK_EQ(s.voice().volume, 60u);
    s.stopVoice(g);
    s.setVoiceVolume(g, 70);  // no object: nothing
    CHECK(!s.voiceObjectExists());
    g.setConfigDword(0x14, 80);
    g.setConfigDword(0x18 + 8, 55);
    CHECK_EQ(s.characterVoiceVolume(g, 2), 44);
    CHECK_EQ(volumePercent(-7, 50), -3);  // truncated toward zero
}

// ===== Step 6 screen tests: each group's agent adds its helpers and checks only between its own two lines. =====

// ===== boot (screen_boot.cpp) begin =====
// The boot screens read every name from the player's Script.dll. This made-up one adds a section over
// 0x10060000..0x10080000 holding made-up names at the addresses the screens read (UTF-16 pictures, ASCII scripts
// and sounds, dword tables).
constexpr uint32_t kBootSp = 0x53362fbc, kBootSe = 0x55129944, kBootSa = 0x57271576, kBootSh = 0x599f3338;

struct BootDll {
    std::vector<std::pair<uint32_t, std::string>> ascii, wide;
    std::vector<std::pair<uint32_t, uint32_t>> dwords;
};

std::shared_ptr<GameFiles> bootGame(uint32_t timestamp, const BootDll& names = {},
                                    const std::vector<std::pair<std::string, Bytes>>& scripts = {}) {
    Bytes pe = madeUpPe(timestamp);
    pe[0x86] = 2;
    const size_t sec = 0x98 + 0xe0 + 40;
    std::memcpy(&pe[sec], ".data", 5);
    nyan::writeLE32(&pe[sec + 8], 0x20000);
    nyan::writeLE32(&pe[sec + 12], 0x60000);
    nyan::writeLE32(&pe[sec + 16], 0x20000);
    nyan::writeLE32(&pe[sec + 20], 0x400);
    pe.resize(0x400 + 0x20000, 0);
    auto at = [](uint32_t va) { return size_t{0x400} + (va - 0x10060000u); };
    for (const auto& [va, s] : names.ascii) std::memcpy(&pe[at(va)], s.data(), s.size());
    for (const auto& [va, s] : names.wide) {
        for (size_t i = 0; i < s.size(); ++i) pe[at(va) + 2 * i] = static_cast<uint8_t>(s[i]);
    }
    for (const auto& [va, v] : names.dwords) nyan::writeLE32(&pe[at(va)], v);
    std::vector<MadeUpEntry> entries;
    std::vector<std::pair<std::string, Bytes>> all = scripts;
    all.push_back({"a.s", Bytes{0x5a, 0x04, 0, 0}});
    for (const auto& [name, bytes] : all) {
        Bytes stored = bytes;
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        entries.push_back({name, stored});
    }
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive(entries)}, {"plugin/Script.dll", pe}}));
}

// `ms` on the clock, then one frame.
void bootStep(Game& g, uint32_t ms) {
    g.clock().advance(ms);
    g.updateFrame();
}

// A game running a script, then put in `state` with S+0x419 = `back`.
void bootIn(Game& g, uint8_t state, uint8_t back = states::Run) {
    g.initialize();
    g.startScript("a.s");
    g.updateFrame();
    g.setReturnState(back);
    g.setState(state);
}

void testBootLogos() {
    // State 0 (Hiver FUN_1000f2d0): three pictures in slots 1..3, 3000 ms in and 3000 ms held, then the black in
    // slot 5 over 2000 ms and the 5000 ms cross-fade to the title.
    BootDll n;
    n.wide = {{0x1006ecd8, "zl1.bmp"}, {0x1006ecfc, "zl2.bmp"}, {0x1006ed20, "zl3.bmp"}};
    Game g(bootGame(kBootSh, n));
    g.initialize();
    g.updateFrame();
    const BootLogos& o = g.boot.logos;
    CHECK(o.exists);
    CHECK_EQ(o.sub, 1);
    CHECK_EQ(g.overlays[1].image, std::string("zl1.bmp"));
    CHECK_EQ(g.overlays[1].alpha, 0);
    bootStep(g, 1500);
    CHECK_EQ(g.overlays[1].alpha, 127);
    bootStep(g, 1500);
    CHECK_EQ(o.sub, 2);
    CHECK_EQ(g.overlays[1].alpha, 255);
    bootStep(g, 2999);
    CHECK_EQ(o.sub, 2);
    bootStep(g, 1);
    CHECK_EQ(o.index, 2);
    CHECK_EQ(o.sub, 0);
    bootStep(g, 0);
    CHECK_EQ(g.overlays[2].image, std::string("zl2.bmp"));
    g.mouseButtons(1, 0, 0);  // a click ends the fade and is used up
    bootStep(g, 10);
    CHECK_EQ(o.sub, 2);
    CHECK_EQ(g.overlays[2].alpha, 255);
    CHECK(!g.input().left);
    bootStep(g, 3000);
    bootStep(g, 0);
    CHECK_EQ(g.overlays[3].image, std::string("zl3.bmp"));
    bootStep(g, 3000);
    bootStep(g, 3000);
    CHECK_EQ(o.index, 5);
    CHECK_EQ(o.sub, 3);
    CHECK_EQ(g.overlays[5].fill, 0xff000000u);
    CHECK_EQ(g.overlays[5].alpha, 0);
    bootStep(g, 1000);
    CHECK_EQ(g.overlays[5].alpha, 127);
    bootStep(g, 1000);
    CHECK_EQ(o.sub, 4);
    bootStep(g, 0);
    CHECK_EQ(g.state(), states::Title);
    CHECK(!g.boot.logos.exists);
    CHECK(g.transition.active);
    CHECK_EQ(g.transition.duration, 5000u);
    CHECK(g.overlays[1].present);  // the slots stay under the cross-fade
    g.updateFrame();
    CHECK(g.boot.title.exists);

    // With "skip effects" (config + 0xd0) every stage ends at once, but Printemps' black (sp FUN_1000e8f0) waits
    // for its 2000 ms or a click; Printemps then clears slots 0..9 and cross-fades over 3000 ms.
    for (uint32_t stamp : {kBootSp, kBootSh}) {
        Game q(bootGame(stamp));
        q.setConfigByte(0xd0, 1);
        q.writeConfig();  // the boot constructors read config.dat again
        q.initialize();
        for (int i = 0; i < 9; ++i) bootStep(q, 0);
        CHECK_EQ(q.boot.logos.sub, 3);
        const bool sp = stamp == kBootSp;
        bootStep(q, 0);
        CHECK_EQ(q.boot.logos.sub, sp ? 3 : 4);
        if (sp) bootStep(q, 2000);
        bootStep(q, 0);
        CHECK_EQ(q.state(), states::Title);
        CHECK_EQ(q.transition.duration, sp ? 3000u : 5000u);
        CHECK_EQ(q.overlays[5].present, !sp);
    }
}

void testBootSecond() {
    // The constructors' redirects (Hiver 1000f266 / 1000f27c, sp 1000e465, se 1000e815, sa 1000ea45): the second
    // sequence's object is made in the same pass.
    struct Case {
        uint32_t stamp;
        size_t offset;
        uint8_t value, state;
    };
    for (const Case& c : {Case{kBootSh, 0xd2, 1, 0x2c}, Case{kBootSh, 0xd2, 2, 0x2d}, Case{kBootSp, 0x14c, 1, 0x2b},
                          Case{kBootSe, 0xd2, 1, 0x2b}, Case{kBootSa, 0xd2, 3, 0x2b}}) {
        Game g(bootGame(c.stamp));
        g.setConfigByte(c.offset, c.value);
        g.writeConfig();
        g.initialize();
        g.updateFrame();
        CHECK_EQ(g.state(), c.state);
        CHECK(!g.boot.logos.exists);
        CHECK(g.boot.second.exists || g.boot.ge.exists || g.boot.gf.exists);
    }
    // se 0x2b: five pictures, then a white slot 6 and a bare white slot 0 (no size stored), then the title.
    BootDll n;
    n.wide = {{0x10067cec, "zs1.bmp"}, {0x10067d8c, "zs5.bmp"}};
    Game e(bootGame(kBootSe, n));
    e.setConfigByte(0xd2, 1);
    e.setConfigByte(0xd0, 1);
    e.writeConfig();
    e.initialize();
    e.updateFrame();
    CHECK_EQ(e.overlays[1].image, std::string("zs1.bmp"));
    for (int i = 0; i < 13; ++i) bootStep(e, 0);
    CHECK_EQ(e.overlays[5].image, std::string("zs5.bmp"));
    bootStep(e, 0);
    CHECK_EQ(e.boot.second.sub, 3);
    CHECK_EQ(e.overlays[6].fill, 0xffffffffu);
    bootStep(e, 0);
    CHECK_EQ(e.boot.second.sub, 4);
    CHECK(e.overlays[0].present);
    CHECK_EQ(e.overlays[0].fill, 0xffffffffu);
    CHECK_EQ(e.overlays[0].dstW, 0);
    bootStep(e, 0);
    CHECK_EQ(e.state(), states::Title);
    CHECK_EQ(e.transition.duration, 5000u);
    // After an ending, a held click skips the sequence (se 1000edcb).
    Game a(bootGame(kBootSe));
    a.setConfigByte(0xd2, 1);
    a.writeConfig();
    a.initialize();
    a.logosAfterEnding = 1;
    a.mouseButtons(1, 0, 0);
    a.updateFrame();
    CHECK_EQ(a.logosAfterEnding, 0);
    CHECK_EQ(a.boot.second.sub, 4);
    bootStep(a, 0);
    CHECK_EQ(a.state(), states::Title);

    // Hiver 0x2c: the logo on white, then the pictures; seen before (config + 0xd3 == 2), a click skips to the
    // title through sub 5 (FUN_10010880), which marks it seen again.
    BootDll hn;
    hn.wide = {{0x1006ed8c, "zg0.bmp"}, {0x1006edb4, "zg2.bmp"}};
    hn.ascii = {{0x10061000, "zv5"}};
    hn.dwords = {{0x100792dc + 4 * 5, 0x10061000}};
    Game h(bootGame(kBootSh, hn));
    h.setConfigByte(0xd2, 1);
    h.writeConfig();
    h.initialize();
    h.updateFrame();
    const BootSequence& s = h.boot.ge;
    CHECK_EQ(s.sub, 1);
    CHECK_EQ(h.overlays[0].fill, 0xffffffffu);
    CHECK_EQ(h.overlays[0].alpha, 255);
    CHECK_EQ(h.overlays[1].image, std::string("zg0.bmp"));
    h.mouseButtons(1, 0, 0);  // not seen yet: no skip, and the ramps take no click
    bootStep(h, 500);
    CHECK_EQ(s.phase, 0);
    bootStep(h, 500);
    CHECK_EQ(s.phase, 1);
    bootStep(h, 1000);
    CHECK_EQ(s.phase, 2);
    CHECK_EQ(h.overlays[2].fill, 0xffffffffu);
    CHECK_EQ(h.overlays[0].alpha, 0);
    bootStep(h, 4500);
    CHECK_EQ(s.sub, 2);
    bootStep(h, 1000);  // the veil in
    bootStep(h, 500);
    CHECK_EQ(s.index, 2);
    bootStep(h, 0);
    CHECK_EQ(h.overlays[1].image, std::string("zg2.bmp"));
    // To picture 5, whose voice it then waits for: a voice without a file never finishes (the DLL waits too).
    for (int i = 0; i < 40 && !(s.index == 5 && s.phase == 4); ++i) bootStep(h, 10000);
    CHECK_EQ(s.index, 5);
    CHECK(h.sound.systemSeExists());
    bool voiced = false;
    for (const auto& name : h.diagnostics().missingAssets) voiced = voiced || name.find("zv5") != std::string::npos;
    CHECK(voiced);
    bootStep(h, 100000);
    CHECK_EQ(s.index, 5);
    CHECK_EQ(s.phase, 4);
    Game k(bootGame(kBootSh));
    k.setConfigByte(0xd2, 1);
    k.setConfigByte(0xd3, 2);
    k.writeConfig();
    k.initialize();
    k.updateFrame();
    k.mouseButtons(1, 0, 0);
    bootStep(k, 0);
    CHECK_EQ(k.boot.ge.sub, 4);
    CHECK(!k.overlays[1].present);
    CHECK_EQ(k.overlays[0].alpha, 255);
    bootStep(k, 0);
    CHECK_EQ(k.state(), states::Title);
    CHECK_EQ(k.configByte(0xd3), 2);
}

BootDll bootTitleNames() {
    BootDll n;  // Hiver: the base, the intro flower and logo, the sheet and parts, the BGM and the first script
    n.wide = {{0x10070480, "zb.bmp"}, {0x1006dd60, "zf.bmp"}, {0x1006dd88, "zt.bmp"}, {0x100704ac, "zh.bmp"}, {0x100704dc, "zp.bmp"}};
    n.ascii = {{0x1006dd58, "zm"}, {0x100703c0, "zs.s"}};
    return n;
}

void testBootTitle() {
    Game g(bootGame(kBootSh, bootTitleNames(), {{"zs.s", Bytes{0x5a, 0x04, 0, 0}}}));
    g.initialize();
    g.setState(states::Title);
    g.updateFrame();
    const TitleScreen& t = g.boot.title;
    CHECK(t.exists);
    CHECK(g.configDirty());  // config.dat written on every entry
    CHECK_EQ(g.overlays[0].image, std::string("zb.bmp"));
    CHECK_EQ(g.overlays[0].alpha, 255);
    CHECK(g.sound.bgm().exists);
    CHECK_EQ(t.count, 5);
    CHECK_EQ(t.gallery, 0);
    CHECK_EQ(t.sub, 1);
    CHECK_EQ(t.phase, 1);  // no transition running: the intro's pictures at once
    CHECK_EQ(g.overlays[3].image, std::string("zf.bmp"));
    CHECK_EQ(g.overlays[3].dstX, 0xa0);
    CHECK_EQ(g.overlays[4].image, std::string("zt.bmp"));
    CHECK_EQ(g.overlays[4].dstY, 0xf0);
    bootStep(g, 1271);  // 1271 * 255 / 1800 = 180: the logo starts
    CHECK_EQ(g.overlays[3].alpha, 180);
    CHECK(t.introStarted[1]);
    bootStep(g, 1800);
    CHECK_EQ(g.overlays[3].alpha, 255);
    CHECK_EQ(g.overlays[4].alpha, 255);
    CHECK_EQ(t.phase, 1);  // the chain ends on the next frame
    bootStep(g, 0);
    CHECK_EQ(t.phase, 2);
    bootStep(g, 600);  // 0x500 - trunc(log10(sin(45) * 9 + 1) * 200)
    CHECK_EQ(t.sheetX, 0x500 - 173);
    bootStep(g, 614);  // t = 91 > 90
    CHECK_EQ(t.sheetX, 0x438);
    CHECK_EQ(t.phase, 3);
    bootStep(g, 0);
    CHECK_EQ(t.sub, 2);
    // Hover: GALLERY (item 4) is off without route flag 4.
    g.mouseMove(0x446, 0x7d);
    bootStep(g, 0);
    CHECK_EQ(t.hover, 1);
    g.mouseMove(0x446, 401);
    bootStep(g, 0);
    CHECK_EQ(t.hover, 0);
    g.mouseMove(0x446, 0xd9);
    bootStep(g, 0);
    bootStep(g, 0);  // the draw shows the last frame's hover
    const auto& ops = g.frame().ops;
    CHECK(ops.size() >= 7u);
    if (ops.size() >= 7u) {
        CHECK(sameRects(ops[ops.size() - 7], {0x438, 0, 200, 720, 0, 0, 200, 720}));
        CHECK(sameRects(ops[ops.size() - 6], {0x444, 0x7c, 0xa6, 0x36, 0, 0, 0xa6, 0x36}));
        CHECK(sameRects(ops.back(), {0x444, 2 * 0x5c + 0x20, 0xa6, 0x36, 0xa6, 0x36, 0xa6, 0x36}));
    }
    // R hides and shows the menu.
    g.mouseButtons(2, 0x446, 0xd9);
    bootStep(g, 0);
    CHECK_EQ(t.menuVisible, 0);
    g.mouseButtons(2, 0x446, 0xd9);
    bootStep(g, 0);
    CHECK_EQ(t.menuVisible, 1);
    // EXIT: the flash (800 ms), 300 ms, the menu out (500 ms), the black (2000 ms), then the quit.
    g.mouseButtons(1, 0x446, 0x1ed);
    bootStep(g, 0);
    CHECK_EQ(t.sub, 3);
    CHECK_EQ(t.hover, 5);
    CHECK(g.sound.bgm().fadeOut);
    bootStep(g, 400);
    CHECK_EQ(t.flash, 255);
    CHECK_EQ(t.hoverAlpha, 0);
    bootStep(g, 400);
    CHECK_EQ(t.phase, 1);
    bootStep(g, 300);
    CHECK_EQ(t.phase, 2);
    bootStep(g, 500);
    CHECK_EQ(t.sub, 10);
    CHECK_EQ(g.overlays[9].fill, 0xff000000u);
    bootStep(g, 2000);
    CHECK_EQ(t.sub, 4);
    bootStep(g, 0);
    CHECK(!g.running());
    CHECK(!g.overlays[0].present);

    // START (skip effects on): the BGM stopped, slots 0..9 cleared, the first script run.
    Game s(bootGame(kBootSh, bootTitleNames(), {{"zs.s", Bytes{0x5a, 0x04, 0, 0}}}));
    s.initialize();
    s.setState(states::Title);
    s.updateFrame();
    s.setConfigByte(0xd0, 1);
    for (int i = 0; i < 3; ++i) bootStep(s, 0);
    CHECK_EQ(s.boot.title.sub, 2);
    s.mouseButtons(1, 0x446, 0x7d);
    for (int i = 0; i < 5; ++i) bootStep(s, 0);
    CHECK_EQ(s.boot.title.sub, 4);
    bootStep(s, 0);
    CHECK_EQ(s.state(), states::Run);
    CHECK_EQ(s.interp().scriptName, std::string("zs.s"));
    CHECK(!s.sound.bgm().exists);
    CHECK(!s.overlays[0].present);
    // LOAD from the title: I+0x27b8 = 0, state 0xb; nothing cleared.
    Game l(bootGame(kBootSh, bootTitleNames()));
    l.initialize();
    l.setState(states::Title);
    l.updateFrame();
    l.setConfigByte(0xd0, 1);
    for (int i = 0; i < 3; ++i) bootStep(l, 0);
    l.interp().openedInGame = true;
    l.mouseButtons(1, 0x446, 0xd9);
    for (int i = 0; i < 4; ++i) bootStep(l, 0);
    CHECK_EQ(l.boot.title.sub, 4);
    bootStep(l, 0);
    CHECK_EQ(l.state(), states::Load);
    CHECK(!l.interp().openedInGame);
    CHECK(l.overlays[0].present);

    // The other games' items: se with config + 0xd2 has EXTRA (6 items) and the logo picture in slot 3 at (0, 0);
    // sa needs all four flags; Printemps' rectangles start at y 0x94.
    BootDll en;
    en.wide = {{0x10067920, "zl.bmp"}};
    Game e(bootGame(kBootSe, en));
    e.initialize();
    e.setConfigByte(0xd2, 1);
    e.setState(states::Title);
    e.updateFrame();
    CHECK_EQ(e.boot.title.count, 6);
    CHECK_EQ(e.overlays[3].image, std::string("zl.bmp"));
    CHECK_EQ(e.overlays[3].dstX, 0);
    Game a(bootGame(kBootSa));
    a.initialize();
    for (int i = 1; i <= 3; ++i) setEndingFlagByte(a, i, 1);
    a.setState(states::Title);
    a.updateFrame();
    CHECK_EQ(a.boot.title.count, 5);
    CHECK_EQ(a.boot.title.gallery, 1);
    CHECK_EQ(a.overlays[7].dstX, 0xea);  // its title logo
    Game p(bootGame(kBootSp));
    p.initialize();
    p.setState(states::Title);
    p.updateFrame();
    p.setConfigByte(0xd0, 1);
    for (int i = 0; i < 3; ++i) bootStep(p, 0);
    p.mouseMove(0x446, 0x95);
    bootStep(p, 0);
    CHECK_EQ(p.boot.title.hover, 1);
    CHECK(p.overlays[6].present);  // sp's intro: slots 3..6
}

void testBootReturnToTitle() {
    // Back from a menu (Hiver FUN_10007250): the intro's slots again at 255, the 1500 ms cross-fade, view flag 1,
    // then the title's 0x14 / 0x15 without the BGM or the intro.
    Game g(bootGame(kBootSh, bootTitleNames()));
    bootIn(g, states::Load);
    g.fillOverlay(10, 0x500, 0x2d0, 0xff000000u, 255);
    returnToTitle(g, TitleReturn::Menu);
    CHECK_EQ(g.state(), states::Title);
    CHECK_EQ(g.viewFlag1, 1);
    CHECK_EQ(g.overlays[3].image, std::string("zf.bmp"));
    CHECK_EQ(g.overlays[3].alpha, 255);
    CHECK_EQ(g.overlays[4].alpha, 255);
    CHECK(!g.overlays[10].present);
    CHECK(g.transition.active);
    CHECK_EQ(g.transition.duration, 1500u);
    g.updateFrame();
    const TitleScreen& t = g.boot.title;
    CHECK_EQ(t.sub, 0x14);
    CHECK(!g.sound.bgm().exists);
    bootStep(g, 0);
    CHECK_EQ(t.sub, 0x15);
    CHECK_EQ(t.sheetX, 0x438);
    bootStep(g, 1600);
    CHECK_EQ(t.sub, 0x15);
    bootStep(g, 0);
    CHECK_EQ(t.sub, 2);
    CHECK_EQ(g.viewFlag1, 0);
    // The ending view's way back (se FUN_10032830 + FUN_10032c70): the system SE freed, slots 10..13 cleared,
    // I+0x27b8 and I+0x1b0 = 1.
    Game e(bootGame(kBootSe));
    bootIn(e, states::Load);
    e.sound.playSystemSe(e, "zq");
    e.fillOverlay(13, 0x500, 0x2d0, 0xff000000u, 255);
    returnToTitle(e, TitleReturn::EndingView);
    CHECK(!e.sound.systemSeExists());
    CHECK(!e.overlays[13].present);
    CHECK_EQ(e.interp().replay, 1);
    CHECK(e.interp().openedInGame);
    CHECK_EQ(e.overlays[5].alpha, 255);
    CHECK_EQ(e.state(), states::Title);
    // Printemps: 1000 ms.
    Game p(bootGame(kBootSp));
    bootIn(p, states::Config);
    returnToTitle(p, TitleReturn::ExtrasMenu);
    CHECK_EQ(p.transition.duration, 1000u);
}

void testBootExitMenu() {
    // Ete, "Return to Title" and YES: the black fade layer over 800 ms, every slot cleared, the title with a
    // 1000 ms cross-fade.
    Game g(bootGame(kBootSe));
    bootIn(g, states::ExitMenu);
    g.updateFrame();
    const ExitMenu& m = g.boot.exitMenu;
    CHECK(m.exists);
    CHECK_EQ(m.sub, 1);
    CHECK(g.overlays[12].present);
    CHECK_EQ(g.overlays[12].alpha, 0);
    bootStep(g, 400);
    CHECK_EQ(g.overlays[12].alpha, 127);
    bootStep(g, 400);
    CHECK_EQ(m.sub, 2);
    g.mouseButtons(1, 0x1d5, 0x13e);
    bootStep(g, 0);
    CHECK_EQ(m.sub, 3);
    CHECK_EQ(m.choice, 1);
    bootStep(g, 800);
    CHECK_EQ(m.sub, 10);
    bootStep(g, 0);
    CHECK_EQ(m.sub, 11);
    bootStep(g, 800);
    CHECK_EQ(m.sub, 12);
    g.mouseButtons(1, 0x210, 0x17c);
    bootStep(g, 0);
    CHECK_EQ(m.sub, 14);
    CHECK(g.fadeLayer.present);
    bootStep(g, 400);
    CHECK_EQ(g.fadeLayer.alpha, 127);
    bootStep(g, 400);
    CHECK_EQ(g.state(), states::Title);
    CHECK(!g.fadeLayer.present);
    CHECK(!g.boot.exitMenu.exists);
    CHECK(!g.overlays[12].present);
    CHECK_EQ(g.transition.duration, 1000u);

    // Hiver waits for the OK sound to stop first (FUN_10009f60): without its file it waits for ever, as the DLL.
    Game h(bootGame(kBootSh));
    bootIn(h, states::ExitMenu);
    h.updateFrame();
    bootStep(h, 800);
    h.mouseButtons(1, 0x1d5, 0x13e);
    bootStep(h, 0);
    bootStep(h, 800);
    bootStep(h, 0);
    bootStep(h, 800);
    h.mouseButtons(1, 0x210, 0x17c);
    bootStep(h, 0);
    CHECK_EQ(h.boot.exitMenu.sub, 14);
    bootStep(h, 10000);
    CHECK_EQ(h.boot.exitMenu.sub, 14);

    // Hiver from a choice: skip and auto stashed and off; CANCEL (R) restores them on its first frame and goes back
    // to S+0x419.
    Game c(bootGame(kBootSh));
    bootIn(c, states::ExitMenu, states::Choice);
    c.interp().skip = true;
    c.updateFrame();
    CHECK(!c.interp().skip);
    CHECK(c.interp().stashedSkip);
    bootStep(c, 800);
    c.mouseButtons(2, 0, 0);
    bootStep(c, 0);
    CHECK_EQ(c.boot.exitMenu.sub, 4);
    CHECK_EQ(c.boot.exitMenu.choice, 3);
    bootStep(c, 400);
    CHECK(c.interp().skip);
    CHECK_EQ(c.overlays[12].alpha, 128);
    bootStep(c, 400);
    CHECK_EQ(c.state(), states::Choice);
    CHECK(!c.overlays[12].present);

    // Printemps "Quit Game" and YES: its tint is slot 10, its black slot 12 over 2000 ms, then the quit.
    Game p(bootGame(kBootSp));
    bootIn(p, states::ExitMenu);
    p.updateFrame();
    bootStep(p, 800);
    CHECK(p.overlays[10].present);
    p.mouseButtons(1, 0x1d5, 0x17e);
    bootStep(p, 0);
    CHECK_EQ(p.boot.exitMenu.choice, 2);
    bootStep(p, 800);
    bootStep(p, 0);
    bootStep(p, 800);
    p.mouseButtons(1, 0x210, 0x17c);
    bootStep(p, 0);
    CHECK_EQ(p.boot.exitMenu.sub, 0x14);
    CHECK_EQ(p.overlays[12].fill, 0xff000000u);
    bootStep(p, 1000);
    CHECK_EQ(p.overlays[12].alpha, 127);
    bootStep(p, 1000);
    CHECK(!p.running());
    CHECK(p.configDirty());
}

void testBootQuitDialog() {
    // OnExit's dialog (Hiver 1000c1d0..1000c878): the second button closes it after the 750 ms sine; the first
    // writes config.dat and quits.
    Game g(bootGame(kBootSh));
    bootIn(g, states::Run);
    const QuitDialog& q = g.boot.quit;
    CHECK(q.frame.exists);
    CHECK(!q.frame.visible);
    g.requestExit();
    g.updateFrame();
    CHECK_EQ(q.sub, 1);
    CHECK(q.frame.visible);
    g.mouseButtons(1, 0x2ab, 0x17c);
    g.updateFrame();
    CHECK_EQ(q.sub, 2);
    CHECK_EQ(q.chosen, 2);
    CHECK(!g.configDirty());
    bootStep(g, 375);
    CHECK_EQ(q.alpha, 255);
    bootStep(g, 375);
    CHECK(!g.exitRequested());
    CHECK_EQ(q.sub, 0);
    CHECK(g.running());
    g.updateFrame();
    CHECK(!q.frame.visible);
    g.requestExit();
    g.updateFrame();
    g.mouseButtons(1, 0x210, 0x17c);
    g.updateFrame();
    CHECK(g.configDirty());
    bootStep(g, 749);
    CHECK(g.running());
    bootStep(g, 1);
    CHECK(!g.running());
}

void testBootQuickLoad() {
    // Hiver (FUN_10030850): nothing until the card sets sub 1; slot 10 black in over 1000 ms, the load, out over
    // 1000 ms, back to S+0x419.
    Game h(bootGame(kBootSh));
    bootIn(h, states::QuickLoad);
    h.updateFrame();
    CHECK_EQ(h.text.quickLoadStep, 0);
    h.text.quickLoadStep = 1;
    h.updateFrame();
    CHECK_EQ(h.text.quickLoadStep, 2);
    CHECK_EQ(h.overlays[10].fill, 0xff000000u);
    CHECK_EQ(h.overlays[10].alpha, 0);
    bootStep(h, 1000);
    CHECK_EQ(h.text.quickLoadStep, 3);
    bootStep(h, 0);
    CHECK_EQ(h.text.quickLoadStep, 4);
    CHECK_EQ(h.overlays[10].alpha, 255);
    bootStep(h, 500);
    CHECK_EQ(h.overlays[10].alpha, 128);
    bootStep(h, 500);
    CHECK_EQ(h.text.quickLoadStep, 5);
    bootStep(h, 0);
    CHECK_EQ(h.state(), states::Run);
    CHECK(!h.overlays[10].present);
    CHECK_EQ(h.text.quickLoadStep, 0);
    // Automne (FUN_1002ba10): a 500 ms cross-fade over the load.
    Game a(bootGame(kBootSa));
    bootIn(a, states::QuickLoad);
    a.text.quickLoadStep = 1;
    a.updateFrame();
    CHECK(a.transition.active);
    CHECK_EQ(a.transition.duration, 500u);
    bootStep(a, 0);
    CHECK_EQ(a.text.quickLoadStep, 3);
    bootStep(a, 600);
    CHECK_EQ(a.text.quickLoadStep, 3);
    bootStep(a, 0);
    CHECK_EQ(a.text.quickLoadStep, 4);
    bootStep(a, 0);
    CHECK_EQ(a.state(), states::Run);
    // Printemps (FUN_1002aea0): the YES / NO dialog; R is NO.
    Game p(bootGame(kBootSp));
    bootIn(p, states::QuickLoad);
    p.text.quickLoadFlag = 1;
    p.updateFrame();
    CHECK_EQ(p.text.quickLoadStep, 1);
    CHECK_EQ(p.text.quickLoadRects[1][0], 0x2aa);
    bootStep(p, 250);
    CHECK_EQ(p.text.quickLoadA, 127);
    bootStep(p, 250);
    CHECK_EQ(p.text.quickLoadStep, 2);
    p.mouseButtons(2, 0, 0);
    bootStep(p, 0);
    CHECK_EQ(p.text.quickLoadStep, 3);
    CHECK_EQ(p.text.quickLoadHover, 2);
    bootStep(p, 750);
    CHECK_EQ(p.text.quickLoadStep, 4);
    bootStep(p, 250);
    CHECK_EQ(p.text.quickLoadA, 128);
    bootStep(p, 250);
    CHECK_EQ(p.state(), states::Run);
    CHECK_EQ(p.text.quickLoadFlag, 0);
    // Ete with the cursor glide (config + 0xce): 200 ms to the YES centre, then YES loads under a 500 ms fade.
    Game e(bootGame(kBootSe));
    bootIn(e, states::QuickLoad);
    e.setConfigByte(0xce, 1);
    e.text.quickLoadFlag = 1;
    e.updateFrame();
    bootStep(e, 500);
    CHECK_EQ(e.text.quickLoadStep, 10);
    bootStep(e, 200);
    CHECK_EQ(e.text.quickLoadStep, 2);
    CHECK_EQ(e.host.cursorX, 0x232);
    CHECK_EQ(e.host.cursorY, 0x18c);
    e.mouseButtons(1, 0x232, 0x18c);
    bootStep(e, 0);
    CHECK_EQ(e.text.quickLoadHover, 1);
    bootStep(e, 750);
    CHECK_EQ(e.text.quickLoadStep, 5);
    bootStep(e, 0);
    CHECK_EQ(e.text.quickLoadStep, 6);
    CHECK_EQ(e.transition.duration, 500u);
    bootStep(e, 0);
    CHECK_EQ(e.text.quickLoadStep, 7);
    bootStep(e, 600);
    bootStep(e, 0);
    CHECK_EQ(e.text.quickLoadStep, 8);
    bootStep(e, 0);
    CHECK_EQ(e.state(), states::Run);
}

// A game whose save/config.dat holds the defaults with `bytes` over them.
std::unique_ptr<Game> bootWithConfig(uint32_t stamp, std::initializer_list<std::pair<size_t, uint8_t>> bytes) {
    auto g = std::make_unique<Game>(bootGame(stamp));
    g->applyConfigDefaults();
    Bytes c = g->config();
    for (const auto& [offset, value] : bytes) c[offset] = value;
    auto store = std::make_shared<MemorySaveStore>();
    store->write("save/config.dat", c);
    g->setSaveStore(store);
    g->initialize();
    return g;
}

void testBootWindowMode() {
    // The boot constructors set the PC window mode from config.dat (Hiver 1000f287..1000f2b9, 0x2c 1000f936..,
    // 0x2d 10010af3..; sp 1000e470.. / 1000eb7d.., se 1000e820.. / 1000ee1d.., sa 1000ea50.. / 1000f02d..): with
    // config + 0 == 1, SetEnlargeMode(config + 0xcc ? 3 : 1), then SetWindowMode(GetWindowMode() == 0).
    for (uint32_t stamp : {kBootSp, kBootSe, kBootSa, kBootSh}) {
        auto g = bootWithConfig(stamp, {{0, 1}, {0xcc, 1}});
        g->updateFrame();
        CHECK(g->boot.logos.exists);
        CHECK_EQ(g->host.enlargeModeRequest, 3);
        CHECK_EQ(g->host.windowModeRequest, 1);
        auto w = bootWithConfig(stamp, {{0, 0}, {0xcc, 1}});  // windowed in config.dat: nothing asked
        w->updateFrame();
        CHECK_EQ(w->host.enlargeModeRequest, 1);
        CHECK_EQ(w->host.windowModeRequest, 0);
    }
    // Redirected, state 0 returns before it; the second sequence's constructor sets it, unless the run comes from an
    // ending (logosAfterEnding: both of its branches return first, Hiver 1000f908 / 10010ac5, sp 1000eb4f).
    struct Case {
        uint32_t stamp;
        size_t offset;
        uint8_t value;
    };
    for (const Case& c : {Case{kBootSh, 0xd2, 1}, Case{kBootSh, 0xd2, 2}, Case{kBootSp, 0x14c, 1},
                          Case{kBootSe, 0xd2, 1}, Case{kBootSa, 0xd2, 1}}) {
        auto g = bootWithConfig(c.stamp, {{0, 1}, {c.offset, c.value}});
        g->updateFrame();
        CHECK(!g->boot.logos.exists);
        CHECK_EQ(g->host.enlargeModeRequest, 1);
        // Printemps' fresh boot reads S+0x1876 before any store: a fresh page's 0 (testStop3_bools).
        CHECK_EQ(g->host.windowModeRequest, 1);
        auto e = bootWithConfig(c.stamp, {{0, 1}, {0xcc, 1}, {c.offset, c.value}});
        setStateByte(*e, c.stamp == kBootSp ? 0x1876 : c.stamp == kBootSe ? 0x1882 : 0x18ca, 1);  // an ending's store
        e->updateFrame();
        CHECK_EQ(e->logosAfterEnding, 0);
        CHECK_EQ(e->host.enlargeModeRequest, 1);
        CHECK_EQ(e->host.windowModeRequest, 0);
    }
}

void testBootExitMenuEnd() {
    // The black's end clears the input and sets the numbers before the choice test (Hiver 1000a054, sp 10009b77,
    // se 10009ae4, sa 10009cc4); a choice other than 1 then only draws the pressed sprite at +0x24's button.
    for (uint32_t stamp : {kBootSp, kBootSe, kBootSh}) {
        Game g(bootGame(stamp));
        bootIn(g, states::ExitMenu);
        g.updateFrame();
        ExitMenu& m = g.boot.exitMenu;
        m.choice = 2;
        m.confirm = 1;
        m.t = g.now();
        m.sub = stamp == kBootSh ? 15 : 14;
        g.makeFadeLayer();
        g.mouseButtons(1, 0, 0);
        bootStep(g, 100);
        CHECK_EQ(g.state(), states::ExitMenu);
        CHECK_EQ(m.sub, stamp == kBootSh ? 15 : 14);
        CHECK(!g.input().left);
        CHECK_EQ(m.confirmAlpha, 0);
        CHECK_EQ(m.progress, stamp == kBootSp ? 0 : 255);
        if (stamp != kBootSp) CHECK_EQ(g.fadeLayer.alpha, 255);
        CHECK(g.overlays[stamp == kBootSp ? 10 : 12].present);  // nothing cleared
    }
}

void testScreenBoot() {
    testBootWindowMode();
    testBootExitMenuEnd();
    for (uint32_t stamp : {kBootSp, kBootSe, kBootSa, kBootSh}) {
        Game g(bootGame(stamp));  // op 01's screens all run now (registerScreenBoot)
        CHECK_EQ(std::string(g.opcodeStatus(0x01)), std::string("Done (EXE)"));
    }
    testBootLogos();
    testBootSecond();
    testBootTitle();
    testBootReturnToTitle();
    testBootExitMenu();
    testBootQuitDialog();
    testBootQuickLoad();
}
// ===== boot end =====

// ===== saveload (screen_saveload.cpp) begin =====
// A made-up game (Hiver unless another Script.dll timestamp is given) halted at its first instruction; the tests move
// its clock themselves.
std::unique_ptr<Game> slGame(uint32_t stamp) {
    auto g = std::make_unique<Game>(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
    g->startScript("a.s");
    g->setConfigByte(0xce, 0);  // no cursor glide unless a test asks
    return g;
}

// One frame, `ms` after the last.
void slStep(Game& g, uint32_t ms) {
    g.clock().advance(ms);
    g.updateFrame();
}

// A left (or right) press at (x, y) seen by one frame `ms` after the last, released after it.
void slClick(Game& g, int x, int y, uint32_t ms, bool right = false) {
    g.mouseMove(x, y);
    g.mouseButtons(right ? 2u : 1u, x, y);
    slStep(g, ms);
    g.mouseButtons(0, x, y);
}

// The draw of this frame with this destination and source position (the made-up Script.dll names no picture).
const DrawOp* slDraw(const Game& g, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx, int32_t sy) {
    for (const DrawOp& op : g.frame().ops) {
        if (op.dx == dx && op.dy == dy && op.dw == dw && op.dh == dh && op.sx == sx && op.sy == sy) return &op;
    }
    return nullptr;
}

// Opens the save (0xa) or load (0xb) screen over state 3: the object and sub-state 0, then a click ends the fade-in.
SaveLoadScreen& slOpen(Game& g, uint8_t state) {
    g.setReturnState(states::Text);
    g.setState(state);
    slStep(g, 16);
    slClick(g, 2, 2, 16);
    return state == states::Save ? g.saveLoad.save : g.saveLoad.load;
}

void testScreenSaveLoad() {
    constexpr uint32_t kHiver = 0x599f3338, kPrintemps = 0x53362fbc;

    // --- The slot-text walk (made-up lines at a made-up offset) ---
    {
        auto line = [](const std::string& text) {
            Bytes b(0x10, 0);
            b.insert(b.end(), text.begin(), text.end());
            b.resize(b.size() + 0x200, 0);
            return b;
        };
        std::vector<std::string> units;
        auto collect = [&](std::string_view u) { units.emplace_back(u); };
        SaveLoadScreen s;
        // Two bytes a call until the position passes 0x26: 20 units.
        walkSlotText(s, line("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"), 0x10, collect);
        CHECK_EQ(units.size(), 20u);
        CHECK_EQ(units[0], "AB");
        CHECK_EQ(units[19], "mn");
        CHECK_EQ(s.drawn, 40);
        CHECK_EQ(s.pos, 40);
        CHECK_EQ(s.length, 52);
        // <base<reading>: the base drawn, the reading skipped, the window widened by what was skipped.
        units.clear();
        walkSlotText(s, line("AB<CD<ef>GHIJKLMNOPQRSTUVWXYZ0123456789abcdefghij"), 0x10, collect);
        CHECK_EQ(units.size(), 19u);
        CHECK_EQ(units[0], "AB");
        CHECK_EQ(units[1], "CD");
        CHECK_EQ(units[2], "GH");
        CHECK_EQ(s.walkSkip, 3);
        CHECK_EQ(s.tagCount, 0);
        // '<' counts only at a unit's start: one single byte before the second '<' and the reading is drawn.
        units.clear();
        walkSlotText(s, line("A<B<cd>EFGHIJKLMNOPQRSTUVWXYZ0123456789abcdef"), 0x10, collect);
        CHECK_EQ(units[0], "A<");
        CHECK_EQ(units[1], "B<");
        CHECK_EQ(units[2], "cd");
        CHECK_EQ(units[3], ">E");
        CHECK_EQ(s.tagCount, 0);
        // A line break (81 90) after a unit is skipped and widens the window.
        units.clear();
        walkSlotText(s, line(std::string("AB\x81\x90") + "CD" + std::string(60, 'x')), 0x10, collect);
        CHECK_EQ(units[1], "CD");
        CHECK_EQ(s.walkSkip, 2);
        // Past the line's end the units are empty, and the walk goes on; the '<' count it leaves (1) ...
        units.clear();
        walkSlotText(s, line("<AB"), 0x10, collect);
        CHECK_EQ(units.size(), 19u);
        CHECK_EQ(units[0], "AB");
        CHECK(units[1].empty());
        CHECK_EQ(s.tagCount, 1);
        // ... carries into the next walk: this line's first '<' counts as a second one.
        units.clear();
        walkSlotText(s, line("AB<cd>EFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmn"), 0x10, collect);
        CHECK_EQ(units[0], "AB");
        CHECK_EQ(units[1], "EF");
        CHECK_EQ(s.tagCount, 0);
        // The skip's result is a byte: a '>' 252 bytes on takes the walk back to the line's second byte.
        units.clear();
        walkSlotText(s, line("<XY<" + std::string(252, 'a') + ">Z"), 0x10, collect);
        CHECK_EQ(units[0], "XY");
        CHECK_EQ(units[1], "XY");
        CHECK_EQ(units[2], "aa");
        CHECK_EQ(s.walkSkip, -3);
        // A second '<' with no '>' in the 256 bytes after it: the DLL's scan never ends.
        s.tagCount = 0;
        CHECK(throws([&] { walkSlotText(s, line("<AB<cdef"), 0x10, collect); }));
        // The rest of the line longer than the skip's 0x180-byte buffer: 0x184 bytes or more replace the whole stack
        // cookie and the CRT's check ends the game (ProcessEnd); 0x181..0x183 replace part of it, which the random
        // cookie may match (the error and state 6); 0x180 bytes fill it up to the cookie and pass.
        auto endsProcess = [&](const std::string& text) {
            try {
                walkSlotText(s, line(text), 0x10, collect);
            } catch (const ProcessEnd&) {
                return true;
            } catch (const nyan::Error&) {
            }
            return false;
        };
        s.tagCount = 0;
        CHECK(endsProcess("<AB<cd>" + std::string(0x181, 'a')));
        s.tagCount = 0;
        CHECK(!endsProcess("<AB<cd>" + std::string(0x180, 'a')));
        s.tagCount = 0;
        CHECK(throws([&] { walkSlotText(s, line("<AB<cd>" + std::string(0x17e, 'a')), 0x10, collect); }));
        s.tagCount = 0;
        CHECK(!throws([&] { walkSlotText(s, line("<AB<cd>" + std::string(0x17d, 'a')), 0x10, collect); }));
    }

    // --- The save screen (Hiver): the set-up, the fade-in, the slot page ---
    {
        auto gp = slGame(kHiver);
        Game& g = *gp;
        g.setConfigDword(0x10aa0, 3);  // the page it opens on
        g.setReturnState(states::Text);
        g.setState(states::Save);
        g.updateFrame();
        SaveLoadScreen& s = g.saveLoad.save;
        CHECK(s.exists);
        CHECK_EQ(s.sub, 1);
        CHECK_EQ(s.page, 3);
        CHECK(s.capture != 0);
        CHECK(s.thumbnailLayer);
        CHECK(s.frames.exists && s.day.exists && s.file.exists && s.chapter.exists && s.panel.exists);
        CHECK(g.overlays[10].present);
        CHECK_EQ(g.overlays[10].alpha, 0);
        slStep(g, 500);
        CHECK_EQ(s.fade, 127);
        CHECK_EQ(g.overlays[10].alpha, 127);
        CHECK_EQ(s.sub, 1);
        slStep(g, 500);
        CHECK_EQ(s.fade, 255);
        CHECK_EQ(g.overlays[10].alpha, 255);
        CHECK_EQ(s.sub, 2);
        // Page 3: files 30..39 in the normal frame; the slots not hovered at the screen's alpha - 100.
        g.mouseMove(2, 2);
        slStep(g, 16);
        const DrawOp* first = slDraw(g, 0x56, 0x26, 0x229, 0x67, 0, 0x68);
        CHECK(first && first->alpha == 155);
        CHECK(slDraw(g, 0x56 + 0x12, 0x27, 0x24, 10, 0, 300));                         // NO.030
        CHECK(slDraw(g, 0x56 + 0x229 + 0x12, 0x26 + 4 * 0x67 + 1, 0x24, 10, 0, 390));  // NO.039
        CHECK(slDraw(g, 0x3b1 + 3 * 0x19, 0x245, 0x14, 0x14, 3 * 0x19, 0xd0));         // the current page
        g.mouseMove(0x60, 0x90);
        slStep(g, 16);
        CHECK_EQ(s.slot, 2);
        slStep(g, 16);
        const DrawOp* hovered = slDraw(g, 0x56, 0x8d, 0x229, 0x67, 0, 0x68);
        CHECK(hovered && hovered->alpha == 255);
        // A page button changes the page; the current page's button is no hover.
        slClick(g, 0x3b1 + 5, 0x24a, 16);
        CHECK_EQ(s.page, 0);
        CHECK_EQ(s.pageHover, 0);
        slStep(g, 16);
        CHECK_EQ(s.pageHover, 0);
        // Page 0: file 00 (the quick save) has its own frame and cannot be saved to.
        g.mouseMove(0x60, 0x30);
        slStep(g, 16);
        CHECK_EQ(s.slot, 0);
        slStep(g, 16);
        CHECK(slDraw(g, 0x56, 0x26, 0x229, 0x67, 0, 0));
        // A slot: the check SE, and the dialog waits for it to stop. This one did not open (no handle), so the wait
        // never ends, whatever the input.
        slClick(g, 0x60, 0x90, 16);
        CHECK_EQ(s.dialog, 1);
        CHECK_EQ(s.slot, 2);
        CHECK(g.sound.systemSeExists());
        for (int i = 0; i < 4; ++i) slClick(g, 0x232, 0x18c, 500);
        CHECK_EQ(s.dialog, 1);
        CHECK_EQ(s.dialogAlpha, 0);
        // With the SE object gone FUN_10015d90 reads [NULL + 0x18]: an access violation, and the game ends.
        g.sound.stopSystemSe(g);
        g.clock().advance(16);
        CHECK(!g.updateFrame());
        CHECK(g.crashed());
        CHECK(!g.running());
        CHECK(g.diagnostics().crash.find("0x10015d90") != std::string::npos);
    }

    // --- A page outside 0..9 (config.dat edited by hand): the current page's button at the rectangle the DLL reads
    // by index from its object (EXIT after the ten, NO and YES before them, then the slots), or not drawn ---
    {
        struct Case {
            int32_t page, x, y;
        };
        for (const Case c : {Case{10, 0x4b5, 0x289}, Case{-1, 0x2aa, 0x17b}, Case{-2, 0x20f, 0x17b},
                             Case{-3, 0x56 + 0x229, 0x26 + 4 * 0x67}, Case{-12, 0x56, 0x26}}) {
            auto gp = slGame(kHiver);
            Game& g = *gp;
            g.setConfigDword(0x10aa0, c.page);
            slOpen(g, states::Save);
            g.mouseMove(2, 2);
            slStep(g, 16);
            CHECK(slDraw(g, c.x, c.y, 0x14, 0x14, c.page * 0x19, 0xd0));
            // Only the no-d3d9.dll note (no fan patch in the made-up folder).
            CHECK(g.diagnostics().warnings.size() == 1 && noD3d9Note(g.diagnostics().warnings[0]));
        }
        auto gp = slGame(kPrintemps);
        Game& g = *gp;
        g.setConfigDword(0x10aa0, 11);
        SaveLoadScreen& s = slOpen(g, states::Load);
        slStep(g, 16);
        CHECK_EQ(s.page, 11);
        for (const DrawOp& op : g.frame().ops) CHECK(!(op.sx == 11 * 0x19 && op.sy == 0xd0));
        CHECK_EQ(g.diagnostics().warnings.size(), 1u);
        CHECK(g.diagnostics().errors.empty());
    }

    // --- The save screen (Printemps): no SE wait, the dialog's boxes, YES, NO, the NEW tag, EXIT ---
    {
        auto gp = slGame(kPrintemps);
        Game& g = *gp;
        SaveLoadScreen& s = slOpen(g, states::Save);
        CHECK_EQ(s.sub, 2);
        slClick(g, 0x60, 0x90, 16);
        CHECK_EQ(s.dialog, 1);  // straight to the fade-in, no sound
        CHECK(!g.sound.systemSeExists());
        slStep(g, 250);
        CHECK_EQ(s.dialogAlpha, 127);
        CHECK_EQ(s.dialogRamp, 32);
        g.mouseMove(0x232, 0x18c);
        slStep(g, 250);
        CHECK_EQ(s.dialog, 2);
        CHECK_EQ(s.dialogAlpha, 255);
        CHECK_EQ(s.dialogRamp, 0x40);
        CHECK_EQ(s.sub, 2);
        slStep(g, 16);
        CHECK_EQ(s.button, 1);
        slStep(g, 16);
        // The hovered button's plain box while open; the save panel.
        CHECK(slDraw(g, 0x20f - 7, 0x17b - 7, 0x55, 0x30, 0, 0x1a4));
        CHECK(!slDraw(g, 0x20f - 7, 0x17b - 7, 0x55, 0x30, 0x55, 0x1a4));
        CHECK(slDraw(g, 0x17c, 0x104, 0x208, 0xd0, 0, 0));
        CHECK(!g.configDirty());
        slClick(g, 0x232, 0x18c, 16);  // YES
        CHECK_EQ(s.dialog, 3);
        CHECK_EQ(g.configDword(0x10aa0), 0);
        CHECK_EQ(g.configDword(0x10aa4), 2);
        CHECK(g.configDirty());
        CHECK(g.sound.systemSeExists());  // the OK SE
        slStep(g, 100);
        // The glowing box on the choice while fading out; the NEW tag on file 01 at the screen's alpha.
        CHECK(slDraw(g, 0x20f - 7, 0x17b - 7, 0x55, 0x30, 0x55, 0x1a4));
        const DrawOp* tag = slDraw(g, 0x56, 0x8d + 0xc, 0xc, 0x50, 0x22a, 0);
        CHECK(tag && tag->alpha == 255);
        CHECK_EQ(s.dialogAlpha, 204);
        slStep(g, 400);
        CHECK_EQ(s.dialog, 0);
        CHECK_EQ(s.slot, 0);
        CHECK_EQ(s.button, 0);
        CHECK_EQ(s.dialogAlpha, 0);
        CHECK_EQ(s.dialogRamp, 0x80);
        CHECK_EQ(s.sub, 2);  // the screen stays open
        // A right click in the dialog chooses NO: its box glows during the fade-out.
        slClick(g, 0x60, 0x90, 16);
        slStep(g, 500);
        CHECK_EQ(s.dialog, 2);
        slClick(g, 0x60, 0x90, 16, true);
        CHECK_EQ(s.button, 2);
        CHECK_EQ(s.dialog, 3);
        slStep(g, 16);
        CHECK(slDraw(g, 0x2aa - 7, 0x17b - 7, 0x55, 0x30, 0x55, 0x1d4));
        slStep(g, 500);
        CHECK_EQ(s.dialog, 0);
        // EXIT: the pulse sin(min(t * 180 / 500, 180) degrees) * 255, the SE stopped at its end; the hover still
        // drawn while leaving (Hiver does not draw it).
        slClick(g, 0x4c0, 0x295, 16);
        CHECK_EQ(s.sub, 5);
        slStep(g, 125);
        CHECK_EQ(s.pulse, 180);
        slStep(g, 125);
        CHECK_EQ(s.pulse, 255);
        CHECK(slDraw(g, 0x4b5, 0x289, 0x25, 0x23, 0x12c, 0xd0));
        CHECK(slDraw(g, 0x4b5, 0x289, 0x25, 0x23, 0x104, 0xd0));
        CHECK(g.sound.systemSeExists());
        slStep(g, 250);
        CHECK_EQ(s.pulse, 0);
        CHECK_EQ(s.sub, 3);
        CHECK(!g.sound.systemSeExists());
        slStep(g, 500);
        CHECK_EQ(g.overlays[10].alpha, 128);
        slStep(g, 500);
        CHECK_EQ(s.sub, 4);
        CHECK_EQ(g.overlays[10].alpha, 0);
        slStep(g, 16);
        CHECK_EQ(g.state(), states::Text);
        CHECK(!s.exists);
        CHECK(g.overlays[10].present);  // the save screen leaves its base in slot 10
    }

    // --- Hiver opened over the choice: skip kept aside and put back on the way out; no EXIT hover once leaving ---
    {
        auto gp = slGame(kHiver);
        Game& g = *gp;
        g.interp().skip = true;
        g.setReturnState(states::Choice);
        g.setState(states::Save);
        slStep(g, 16);
        CHECK(!g.interp().skip);
        CHECK(g.interp().stashedSkip);
        SaveLoadScreen& s = g.saveLoad.save;
        slClick(g, 2, 2, 16);
        slClick(g, 0x4c0, 0x295, 16);
        CHECK_EQ(s.sub, 5);
        slStep(g, 16);
        CHECK(!slDraw(g, 0x4b5, 0x289, 0x25, 0x23, 0x104, 0xd0));
        CHECK(slDraw(g, 0x4b5, 0x289, 0x25, 0x23, 0x12c, 0xd0));
        slStep(g, 500);
        CHECK_EQ(s.sub, 3);
        CHECK_EQ(s.fade, 0);
        CHECK(!g.interp().skip);
        slStep(g, 16);
        CHECK(g.interp().skip);
        slStep(g, 1000);
        CHECK_EQ(s.sub, 4);
        slStep(g, 16);
        CHECK_EQ(g.state(), states::Choice);
    }

    // --- The slot draws: thumbnail, date digits, chapter strip (Hiver, slots filled in by hand) ---
    {
        auto gp = slGame(kHiver);
        Game& g = *gp;
        SaveLoadScreen& s = slOpen(g, states::Save);
        SaveLoadSlot& a = s.slots[2];
        a.thumbnail = true;
        a.thumbnailWidth = a.thumbnailHeight = 0x8e;
        const uint16_t date[6] = {2026, 7, 9, 13, 5, 59};
        std::copy(date, date + 6, a.date);
        a.chapter = 3;
        SaveLoadSlot& b = s.slots[7];
        b.thumbnail = true;
        b.pixels = std::make_shared<PixelImage>(PixelImage{0x8e, 0x50, std::vector<uint32_t>(0x8e * 0x50, 0xff102030u)});
        b.date[0] = 999;
        g.mouseMove(2, 2);
        slStep(g, 16);
        const int32_t x = 0x56, y = 0x26 + 2 * 0x67;
        const DrawOp* thumb = slDraw(g, x + 0x11, y + 0xc, 0x8e, 0x50, 0, 0);
        CHECK(thumb && thumb->source.kind == LayerSource::Kind::None && thumb->alpha == 155);
        CHECK(slDraw(g, x + 0x114, y + 0x29, 10, 0x13, 20, 0));
        CHECK(slDraw(g, x + 0x11d, y + 0x29, 10, 0x13, 0, 0));
        CHECK(slDraw(g, x + 0x126, y + 0x29, 10, 0x13, 20, 0));
        CHECK(slDraw(g, x + 0x12f, y + 0x29, 10, 0x13, 60, 0));
        CHECK(slDraw(g, x + 0x138, y + 0x29, 10, 0x13, 100, 0));
        CHECK(slDraw(g, x + 0x141, y + 0x29, 10, 0x13, 0, 0));  // month 07: its zero drawn
        CHECK(slDraw(g, x + 0x14a, y + 0x29, 10, 0x13, 70, 0));
        CHECK(slDraw(g, x + 0x190, y + 0x29, 10, 0x13, 0x6e, 0));
        CHECK(slDraw(g, x + 0x1bd, y + 0x29, 10, 0x13, 90, 0));
        CHECK(slDraw(g, x + 0xfc, y + 0xc, 0x122, 0x14, 0, 60));
        const int32_t x7 = 0x56 + 0x229, y7 = 0x26 + 2 * 0x67;
        const DrawOp* picture = slDraw(g, x7 + 0x11, y7 + 0xc, 0x8e, 0x50, 0, 0);
        CHECK(picture && picture->source.kind == LayerSource::Kind::Pixels);
        CHECK(!slDraw(g, x7 + 0x114, y7 + 0x29, 10, 0x13, 0, 0));  // no thousands digit for 999
        CHECK(slDraw(g, x7 + 0x11d, y7 + 0x29, 10, 0x13, 90, 0));
        // No text layer: no text draw.
        CHECK(!slDraw(g, x + 0xd2, y + 0x4a, 0x14a, 0x16, 0, 0));
    }

    // --- The load screen from the title (Hiver): the title's pictures hidden, EXIT straight to the title ---
    {
        auto gp = slGame(kHiver);
        Game& g = *gp;
        g.interp().openedInGame = false;
        g.fillOverlay(3, 16, 16, 0xff00ff00u, 255);
        SaveLoadScreen& s = slOpen(g, states::Load);
        CHECK_EQ(s.sub, 2);
        CHECK(!g.overlays[3].visible);
        // No good file: no slot can be picked (file 00 included on this screen when good).
        slClick(g, 0x60, 0x30, 16);
        CHECK_EQ(s.slot, 0);
        CHECK_EQ(s.dialog, 0);
        slClick(g, 2, 2, 16, true);
        CHECK_EQ(s.sub, 5);
        slStep(g, 500);
        CHECK_EQ(s.sub, 4);  // no fade-out from the title
        slStep(g, 16);
        // The title restore (screen_boot.cpp) goes to the title and the exit pass destroys the screen; with that
        // still a stub, sub-state 4 repeats.
        CHECK(!s.exists || (s.sub == 4 && g.state() == states::Load));
    }

    // --- The load screen in-game (Hiver): EXIT through the fade-out back to the state; slot 10 cleared ---
    {
        auto gp = slGame(kHiver);
        Game& g = *gp;
        g.interp().openedInGame = true;
        SaveLoadScreen& s = slOpen(g, states::Load);
        g.mouseMove(0x4c0, 0x295);
        slStep(g, 16);
        slStep(g, 16);
        CHECK(slDraw(g, 0x4b5, 0x289, 0x25, 0x23, 0x104, 0xd0));
        slClick(g, 0x4c0, 0x295, 16);
        CHECK_EQ(s.sub, 5);
        slStep(g, 500);
        CHECK_EQ(s.sub, 3);
        slStep(g, 1000);
        CHECK_EQ(s.sub, 4);
        slStep(g, 16);
        CHECK_EQ(g.state(), states::Text);
        CHECK(!s.exists);
        CHECK(!g.overlays[10].present);
    }

    // --- The load screen in-game (Printemps): a good slot picks; YES with no file to read retries every frame ---
    {
        auto gp = slGame(kPrintemps);
        Game& g = *gp;
        g.interp().openedInGame = true;
        SaveLoadScreen& s = slOpen(g, states::Load);
        s.valid[1] = 1;  // as if file 01 were good
        slClick(g, 0x60, 0x90, 16);
        CHECK_EQ(s.slot, 2);
        CHECK_EQ(s.dialog, 1);
        slStep(g, 500);
        CHECK_EQ(s.dialog, 2);
        slClick(g, 0x232, 0x18c, 16);
        CHECK_EQ(s.button, 1);
        CHECK_EQ(s.dialog, 3);
        slStep(g, 16);
        CHECK(slDraw(g, 0x17c, 0x104, 0x208, 0xd0, 0, 0xd0));  // the load panel
        slStep(g, 500);
        CHECK_EQ(s.dialog, 3);
        CHECK_EQ(s.sub, 2);
        CHECK_EQ(s.dialogAlpha, 0);
        CHECK_EQ(s.dialogRamp, 0x80);
        slStep(g, 16);
        CHECK_EQ(s.dialog, 3);
        CHECK_EQ(s.sub, 2);
    }

    // --- After a load: Hiver's black layer in and out; Printemps' screen fade-out (sub-state 10 set by hand) ---
    {
        auto gp = slGame(kHiver);
        Game& g = *gp;
        g.interp().openedInGame = true;
        SaveLoadScreen& s = slOpen(g, states::Load);
        createLayer(s.black, 0x500, 0x2d0);
        fillLayer(s.black, 0xff000000u);
        s.start = g.now();
        s.sub = 10;
        slStep(g, 500);
        CHECK_EQ(s.blackAlpha, 127);
        slStep(g, 16);
        const DrawOp& last = g.frame().ops.back();
        CHECK(last.dw == 0x500 && last.dh == 0x2d0 && last.alpha == 127);
        CHECK(last.source.kind == LayerSource::Kind::Fill && last.source.fill == 0xff000000u);
        slStep(g, 500);
        CHECK_EQ(s.sub, 0xb);
        CHECK_EQ(s.blackAlpha, 255);
        CHECK_EQ(s.fade, 0);
        CHECK_EQ(g.overlays[10].alpha, 0);
        slStep(g, 500);
        CHECK_EQ(s.blackAlpha, 128);
    }
    {
        auto gp = slGame(kPrintemps);
        Game& g = *gp;
        g.interp().openedInGame = true;
        SaveLoadScreen& s = slOpen(g, states::Load);
        s.start = g.now();
        s.sub = 10;
        slStep(g, 500);
        CHECK_EQ(g.overlays[10].alpha, 128);
        CHECK(!s.black.exists);
    }

    // --- The cursor glide to YES (config + 0xce; Printemps) ---
    {
        auto gp = slGame(kPrintemps);
        Game& g = *gp;
        g.setConfigByte(0xce, 1);
        SaveLoadScreen& s = slOpen(g, states::Save);
        slClick(g, 300, 180, 16);
        CHECK_EQ(s.dialog, 1);
        slStep(g, 500);
        CHECK_EQ(s.sub, 0x14);
        CHECK_EQ(s.dialog, 2);
        CHECK_EQ(s.glideX, 0x232);
        CHECK_EQ(s.glideY, 0x18c);
        CHECK_EQ(s.glideFromX, 300);
        CHECK_EQ(s.glideFromY, 180);
        slStep(g, 100);  // s = 45: sin(135 degrees)
        CHECK_EQ(g.host.cursorX, 0x232 - 185);
        CHECK_EQ(g.host.cursorY, 0x18c - 152);
        slStep(g, 100);
        CHECK_EQ(g.host.cursorX, 0x232);
        CHECK_EQ(g.host.cursorY, 0x18c);
        CHECK_EQ(s.sub, 2);
    }
}
// ===== saveload end =====

// ===== savedata (save_data.cpp, renderer_saves.cpp) begin =====
using nyan::readLE16;

namespace {

uint32_t sdStamp(Volume v) {
    switch (v) {
    case Volume::Printemps: return 0x53362fbc;
    case Volume::Ete: return 0x55129944;
    case Volume::Automne: return 0x57271576;
    case Volume::Hiver: break;
    }
    return 0x599f3338;
}

// A made-up game of volume `v` with one made-up script, its saves in memory.
std::unique_ptr<Game> sdGame(Volume v, std::shared_ptr<MemorySaveStore> store = nullptr) {
    auto g = std::make_unique<Game>(madeUpGame({{"zq.s", Bytes{0x5a, 0x04, 0, 0}}}, sdStamp(v)));
    g->setSaveStore(store ? store : std::make_shared<MemorySaveStore>());
    g->startScript("zq.s");
    return g;
}

// Made-up values in every saved field (names that no install has).
void sdFill(Game& g) {
    const bool sp = g.volume() == Volume::Printemps;
    const bool sh = g.volume() == Volume::Hiver;
    Interpreter& in = g.interp();
    in.resume = 0x123;
    in.byteB8 = 0x21;
    in.byte59 = 0x22;
    in.byteB7 = 0x23;
    if (!sp) in.choiceDepth = 2;
    g.setReturnState(states::Text);
    for (uint32_t i = 0; i < 256; ++i) g.var(i) = static_cast<int32_t>(i * 7919u) - 1000;
    SceneState& sc = g.scene;
    sc.background = "zqbg.bmp";
    sc.extraName = "zqex.bmp";
    for (size_t i = 0; i < 10; ++i) {
        sc.slotName[i] = i % 3 ? "zqsl" + std::to_string(i) + ".bmp" : "";
        sc.slotScale[i] = static_cast<uint8_t>(90 + i);
        sc.slotX[i] = -40 + static_cast<int32_t>(i);
        sc.slotY[i] = 300 - static_cast<int32_t>(i);
        sc.rect[i] = SlotRect{1, 2, 3, 4, 5, 6, 7, static_cast<int32_t>(i)};
        sc.snapshotMark[i] = static_cast<int32_t>(i) - 3;
    }
    sc.colourKind = 1;
    sc.byte1b8 = 0x31;
    sc.byte1b9 = 0x32;
    sc.pair[0] = 0x33;
    sc.pair[1] = 0x34;
    sc.pairPending[0] = 0x35;
    sc.pairPending[1] = 0x36;
    TextState& t = g.text;
    t.windowType = 0;
    t.currentLine = "zq line";
    t.name = std::string("zqnm");
    t.pageLines = 2;
    t.windowVisible = 1;
    t.windowVisiblePending = 1;
    t.plainBg = 1;
    t.plainBgPending = 0;
    t.backlogCount = 3;
    for (size_t i = 0; i < 3; ++i) {
        t.backlog[i].text = "zq bl " + std::to_string(i);
        t.backlog[i].name = i == 1 ? "zqnm" : "";
        t.backlog[i].voice = "zqvo" + std::to_string(i);
    }
    SoundState& so = g.sound;
    const size_t voice = sp ? 0x100 : 0x80, se = sp ? 0x200 : 0x100, seLen = sp ? 0x100 : 0x80;
    std::memcpy(so.names.data(), "zqbgm", 5);
    std::memcpy(so.names.data() + voice, "zqvo9", 5);
    std::memcpy(so.names.data() + se, "zqse0", 5);
    std::memcpy(so.names.data() + se + seLen, "zqse1", 5);
    if (sh) so.names[0x200] = 1;
    so.bgmLoop = 0;
    so.bgmPercent = 80;
    so.sePercent = 70;
    ChoiceState& c = g.choice;
    c.subState = 2;
    c.shown = 1;
    c.id = 5;
    c.count = 2;
    c.options[0].text = "zq one";
    c.options[0].target = 0x40;
    c.options[1].text = "zq two";
    c.options[1].target = 0x80;
    SearchState& s = g.misc.search;
    s.number = 3;
    s.selected = 4;
    s.byte178a = 5;
    s.flags[2] = 1;
    if (sp) {
        s.hover = 6;
        s.byte17a0 = 7;
        s.sub = 2;
        s.active = 1;
        s.byte17a4 = 8;
        s.dword17a8 = -9;
        s.dword17ac = 0x500;
        NotebookState& nb = g.misc.notebook;
        nb.name[7] = 1;
        nb.list[0] = 7;
        nb.count = 1;
        nb.proofVariant[3] = 2;
        nb.proofVariant[255] = 9;  // not saved: the copies run 0xff bytes
        nb.proofCount = 1;
        nb.diary[200] = 4;
        nb.mapFlags[0] = 1;
        nb.mapFlags[20] = 1;
        nb.correlation = 2;
        nb.relationship = 3;
        PanelState& p = g.misc.panel;
        p.dword17fc = 11;
        p.count = 2;
        p.results[4] = 6;
        p.byte181b = 1;
        g.saveData.byte813 = 0x5c;
        g.saveData.panel19e0 = {1, 2, 3};
        for (size_t i = 0; i < 10; ++i) {
            AnimatedSprite& a = g.anim.sprite[i];
            a.type = static_cast<uint8_t>(i);
            a.x = static_cast<int16_t>(-3 * static_cast<int>(i));
            a.sh = 40;
            a.frameTime = 100;
            a.alpha = 200;
            a.loop = 1;
            a.active = i == 2;
        }
    } else {
        SlotTween& w = g.anim.tween[4];
        w.running = 1;
        w.armed = 1;
        w.mode = 3;
        w.halfWidth = 100;
        w.elapsed = 50;
        w.angle = 90;
        w.x1 = -20;
        w.duration = 1000;
        w.alpha = 128;
        w.start = 0xfffffff0u;
        ChoiceSnapshot& n = c.snapshots[1];
        n.taken = true;
        n.resume = 0x77;
        n.scriptName = "zq.s";
        n.vars[255] = -1;
        n.texts[3] = "zq four";
        n.targets[3] = 0x99;
        n.id = 1;
        n.count = 4;
        n.byteB8 = 1;
        n.background = "zqbg2.bmp";
        n.extraName = "zqex2.bmp";
        n.slotName[9] = "zqsl9.bmp";
        n.colourKind = 2;
        n.slotX[0] = -1;
        n.slotY[9] = 2;
        n.slotScale[5] = 50;
        n.rect[2].sh = 33;
        n.snapshotMark[8] = 4;
        n.speakerName = "zqnm2";
        n.currentLine = "zq line 2";
        n.bgmName[0] = 'z';
        n.seNames[0x80] = 'q';
        n.seLoop[1] = 1;
    }
}

std::string sdStr(const Bytes& b, size_t at) { return std::string(reinterpret_cast<const char*>(&b[at])); }

// A blob restored into a fresh game and written again (B+0 and B+4 as the callers set them).
Bytes sdRoundTrip(Volume v, const Bytes& in) {
    auto h = sdGame(v);
    restoreSave(*h, in, LoadPath::Quick);
    h->setReturnState(in[4]);
    h->interp().resume = readLE32(&in[0]);
    return serializeState(*h);
}

// Every byte made-up and not zero, but for a 16-byte speaker name, a backlog count of 5 and a 16-byte voice name on
// the backlog's last line (the restore copies that one with no bound, so it needs its NUL).
Bytes sdNoiseBlob(Volume v) {
    const bool sp = v == Volume::Printemps;
    Bytes in(saveBlobSize(v), 0);
    uint32_t x = 0x9e3779b9u;
    for (auto& b : in) {
        x ^= x << 13, x ^= x >> 17, x ^= x << 5;
        b = static_cast<uint8_t>(x % 255 + 1);
    }
    in[(sp ? 0xd85 : 0x785) + 0x10] = 0;
    // The pictures' names (background, ten slots, extra) begin with a '.': the rebuild loads them, and
    // LoadImageLayer ends the PC's process on a name with no '.' (Himorogi 0x10005d91).
    const size_t field = sp ? 0x100 : 0x80;
    in[0x5] = '.';
    in[sp ? 0xb05 : 0x585] = '.';
    for (size_t i = 0; i < 10; ++i) in[0x5 + field * (i + 1)] = '.';
    nyan::writeLE32(&in[sp ? 0x14d4 : 0x1164], 5);
    in[(sp ? 0x14d4 : 0x1164) + 4 + 0x20000 + 4 * 0x100 + 0x10] = 0;
    return in;
}

}  // namespace

void testSaveData() {
    // Every byte the writers copy comes back through the restore (a blob of made-up bytes everywhere), the voice
    // column's bytes after a line's NUL included (the column is S's bytes, copied whole both ways; BacklogEntry::voice
    // keeps them). The bytes that do not: the speaker name's bytes after its NUL (the writer zeroes the name's 0x80
    // before copying strlen bytes, sh 1001a560), the date (written after the blob writer, sh 10030c62), and the gaps no writer
    // touches (zero from its memset, sh 1001a133 / sp 100176f2: after the name and the window type, the slot
    // tweens' byte pairs, sp's 0xff-byte notebook arrays, the alignment before dwords). The game's own bytes
    // there are always zero, so a save the DLL wrote comes back byte for byte (the second pass).
    for (Volume v : {Volume::Printemps, Volume::Ete, Volume::Automne, Volume::Hiver}) {
        using Run = std::pair<size_t, size_t>;
        std::vector<Run> runs;
        if (v == Volume::Printemps) {
            runs = {{0xd96, 0xe07},     {0x1209, 0x1209},   {0x144e, 0x144f},   {0x14d2, 0x14d3},
                    {0x314e0, 0x314e0}, {0x320e4, 0x320e4}, {0x321e4, 0x321e4},
                    {0x322e5, 0x322e5}, {0x323e5, 0x323e5}, {0x324e5, 0x324e5}, {0x325e5, 0x325e5},
                    {0x326ca, 0x326cb}, {0x32701, 0x32703}, {0x3290a, 0x3290b}, {0x32923, 0x3292f}};
        } else {
            runs = {{0x796, 0x807}, {0xc09, 0xc0b}, {0xc66, 0xc67}, {0xdda, 0xddb}, {0xe36, 0xe37},
                    {0xf82, 0xf83}, {0x31170, 0x31170}};
            const bool sh = v == Volume::Hiver;
            const size_t tail = sh ? 0x3130c : 0x312f4;
            runs.push_back({tail - (sh ? 2 : 3), tail - 1});
            runs.push_back({tail + 0x206, tail + 0x207});
            runs.push_back({tail + 0x21f, tail + 0x21f});
            runs.push_back({tail + 0x22a, tail + 0x22b});
            runs.push_back({saveBlobSize(v) - 12, saveBlobSize(v) - 1});
        }
        const Bytes in = sdNoiseBlob(v);
        const Bytes out = sdRoundTrip(v, in);
        CHECK_EQ(out.size(), in.size());
        size_t expected = 0, differ = 0, outside = 0;
        for (const Run& r : runs) expected += r.second - r.first + 1;
        for (size_t i = 0; i < in.size(); ++i) {
            if (in[i] == out[i]) continue;
            ++differ;
            bool listed = false;
            for (const Run& r : runs) listed = listed || (i >= r.first && i <= r.second);
            if (!listed || out[i] != 0) ++outside;
        }
        CHECK_EQ(outside, 0u);
        CHECK_EQ(differ, expected);
        CHECK(sdRoundTrip(v, out) == out);
    }
    CHECK_EQ(saveBlobSize(Volume::Hiver), 0x76c44u);
    CHECK_EQ(saveBlobSize(Volume::Ete), 0x76bacu);
    CHECK_EQ(saveBlobSize(Volume::Automne), 0x76bacu);
    CHECK_EQ(saveBlobSize(Volume::Printemps), 0x32930u);
    CHECK_EQ(saveFileName(0), std::string("save/savedata00.dat"));
    CHECK_EQ(saveFileName(17), std::string("save/savedata17.dat"));

    // Every layout: the writer's bytes at their offsets, then a load into a fresh game writes the same blob.
    for (Volume v : {Volume::Printemps, Volume::Ete, Volume::Automne, Volume::Hiver}) {
        const bool sp = v == Volume::Printemps, sh = v == Volume::Hiver;
        auto g = sdGame(v);
        sdFill(*g);
        const Bytes blob = serializeState(*g);
        CHECK_EQ(blob.size(), saveBlobSize(v));
        CHECK(g->saveData.liveBlob == blob);
        CHECK_EQ(readLE32(&blob[0]), 0x123u);
        CHECK_EQ(blob[4], states::Text);
        CHECK_EQ(sdStr(blob, 5), std::string("zqbg.bmp"));
        CHECK_EQ(sdStr(blob, sp ? 0xc05 : 0x605), std::string("zq.s"));
        CHECK_EQ(sdStr(blob, sp ? 0xc85 : 0x685), std::string("zq line"));
        CHECK_EQ(sdStr(blob, sp ? 0xd85 : 0x785), std::string("zqnm"));
        CHECK_EQ(sdStr(blob, sp ? 0xb05 : 0x585), std::string("zqex.bmp"));
        CHECK_EQ(sdStr(blob, sp ? 0x105 + 0x100 : 0x85 + 0x80), std::string("zqsl1.bmp"));
        CHECK_EQ(static_cast<int32_t>(readLE32(&blob[(sp ? 0xe08 : 0x808) + 4])), 7919 - 1000);
        CHECK_EQ(readLE32(&blob[sp ? 0x14d4 : 0x1164]), 3u);
        CHECK_EQ(sdStr(blob, (sp ? 0x14d8 : 0x1168) + 0x100), std::string("zq bl 1"));
        CHECK_EQ(sdStr(blob, (sp ? 0x114d8 : 0x11168) + 0x100), std::string("zqnm"));
        CHECK_EQ(sdStr(blob, (sp ? 0x214d8 : 0x21168) + 0x200), std::string("zqvo2"));
        CHECK_EQ(sdStr(blob, sp ? 0x314e1 : 0x31171), std::string("zqbgm"));
        CHECK_EQ(sdStr(blob, sp ? 0x315e1 : 0x311f1), std::string("zqse0"));
        CHECK_EQ(sdStr(blob, sp ? 0x316e1 : 0x31271), std::string("zqse1"));
        CHECK_EQ(blob[sp ? 0x314de : 0x3116e], 1);  // the colour kind
        CHECK_EQ(blob[sp ? 0x314df : 0x3116f], 0x21);  // op b8's byte
        // Every byte past the fields is zero, the date words too (the callers stamp them).
        for (size_t k = blob.size() - 12; k < blob.size(); ++k) CHECK_EQ(blob[k], 0);
        if (sp) {
            CHECK_EQ(readLE16(&blob[0x120a]), 0xffd8);  // -40 as a word
            CHECK_EQ(blob[0x317e3], 0x5c);
            CHECK_EQ(blob[0x31fe5 + 3], 2);
            CHECK_EQ(blob[0x320e4], 0);  // the proof table's entry 255 is not copied
            CHECK_EQ(blob[0x317e1], 1);
            CHECK_EQ(blob[0x326af + 19], 1);  // the map table's entry 20
            CHECK_EQ(blob[0x325e6 + 200], 4);
            CHECK_EQ(readLE32(&blob[0x326ec]), 11u);
            CHECK_EQ(blob[0x326fc + 2], 3);
            CHECK_EQ(readLE32(&blob[0x32704]), 2u);  // the page counter
            CHECK_EQ(readLE32(&blob[0x3290c + 4]), 0x80u);
            CHECK_EQ(sdStr(blob, 0x3270a + 0x80), std::string("zq two"));
            CHECK_EQ(blob[0x3291e], 1);
        } else {
            const size_t tail = sh ? 0x3130c : 0x312f4;
            CHECK_EQ(readLE32(&blob[tail]), 2u);
            CHECK_EQ(blob[tail + 4], 2);
            CHECK_EQ(sdStr(blob, tail + 6 + 0x80), std::string("zq two"));
            CHECK_EQ(readLE32(&blob[tail + 0x208 + 4]), 0x80u);
            CHECK_EQ(readLE32(&blob[tail + 0x220]), 80u);
            CHECK_EQ(readLE32(&blob[tail + 0x224]), 70u);
            CHECK_EQ(blob[tail + 0x228], 0);
            CHECK_EQ(blob[tail + 0x229], 2);
            CHECK_EQ(readLE32(&blob[0xf84 + 0x28 * 11 + 16]), 0xfffffff0u);  // tween 4's start
            const size_t p1 = tail + 0x22c, p2 = p1 + 0x33c40, line = sh ? 0xba80 : 0xba00;
            CHECK_EQ(readLE32(&blob[p1 + 4]), 0x77u);
            CHECK_EQ(sdStr(blob, p1 + 0x18100 + 0x80), std::string("zq.s"));
            CHECK_EQ(sdStr(blob, p1 + 0x2b7c0 + 0x200 + 0x180), std::string("zq four"));
            CHECK_EQ(readLE32(&blob[p2 + 0xa00 * 7 + 0x28 + 8]), 33u);
            CHECK_EQ(sdStr(blob, p2 + line + 0x4000 + 0x80), std::string("zqnm2"));
            CHECK_EQ(sdStr(blob, p2 + line + 0x100), std::string("zq line 2"));
            CHECK_EQ(blob[p2 + line + 0x6000 + 1], 1);
            if (sh) {
                CHECK_EQ(blob[0x312f1], 1);  // the SE loop flags
                CHECK_EQ(blob[0x312f3], 3);  // the search number
                CHECK_EQ(blob[p2 + 0xba00 + 3], 1);
                CHECK_EQ(blob[p2 - 0x33c40 + 0x33c40 - 1], 0);
            }
        }
        // The load into a fresh game: the quick load's sequence.
        auto h = sdGame(v);
        h->var(0) = 5;
        const uint8_t saved = restoreSave(*h, blob, LoadPath::Quick);
        CHECK_EQ(saved, states::Text);
        enterSavedScript(*h, blob, LoadPath::Quick);
        CHECK_EQ(h->interp().pc, 0x123u);
        CHECK_EQ(h->interp().resume, 0x123u);
        CHECK_EQ(h->interp().scriptName, std::string("zq.s"));
        CHECK_EQ(h->returnState(), states::Text);  // window type 0: the line redrawn
        CHECK(h->text.name.has_value() && *h->text.name == "zqnm");
        CHECK_EQ(h->var(0), -1000);
        CHECK_EQ(h->scene.slotX[0], -40);
        CHECK_EQ(h->choice.options[1].text, std::string("zq two"));
        // The voice name comes back from the last backlog line, not from the save.
        CHECK_EQ(std::string(reinterpret_cast<const char*>(h->sound.names.data() + (sp ? 0x100 : 0x80))), std::string("zqvo2"));
        h->setReturnState(states::Text);
        const Bytes again = serializeState(*h);
        CHECK(again == blob);
        if (sp) {
            CHECK_EQ(h->saveData.byte813, 0x5c);
            CHECK_EQ(h->misc.notebook.proofVariant[255], 0);
            CHECK_EQ(h->anim.sprite[3].x, -9);
        } else {
            CHECK_EQ(h->choice.snapshots[1].speakerName, std::string("zqnm2"));
            CHECK_EQ(h->anim.tween[4].start, 0xfffffff0u);
            bool all = true;
            for (const auto& s : h->choice.snapshots) all = all && s.taken;
            CHECK(all);
        }
        CHECK(h->diagnostics().errors.empty());
    }

    // Printemps keeps op 13's placement as words: the low 16 bits, sign-extended back.
    {
        auto g = sdGame(Volume::Printemps);
        g->scene.slotX[2] = 70000;
        const Bytes blob = serializeState(*g);
        auto h = sdGame(Volume::Printemps);
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK_EQ(h->scene.slotX[2], 70000 - 65536);
    }

    // A speaker name of 0x80 bytes or more runs on over the padding and the first variables, and is read back with
    // its strlen (Hiver; save-format.md 11 quirk 1).
    {
        auto g = sdGame(Volume::Hiver);
        g->text.name = std::string(0x90, 'n');
        g->var(3) = 0;
        g->var(4) = 0x1234;
        const Bytes blob = serializeState(*g);
        CHECK_EQ(readLE32(&blob[0x808]), 0x6e6e6e6eu);
        CHECK_EQ(blob[0x814], 'n');
        CHECK_EQ(blob[0x815], 0);
        auto h = sdGame(Volume::Hiver);
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK(h->text.name.has_value() && h->text.name->size() == 0x90u);
        CHECK_EQ(h->var(0), 0x6e6e6e6e);
        CHECK_EQ(h->var(3), static_cast<int32_t>('n'));
        CHECK_EQ(h->var(4), 0x1234);
        // No name: the pointer stays NULL.
        g->text.name.reset();
        const Bytes none = serializeState(*g);
        restoreSave(*h, none, LoadPath::Quick);
        CHECK(!h->text.name.has_value());
    }

    // The voice copy: from the voice column's line count - 1; a count of 0 reads the name column's line 255; not
    // for a saved state 7 in Ete, Automne and Hiver; always in Printemps.
    for (Volume v : {Volume::Hiver, Volume::Printemps}) {
        const size_t vo = v == Volume::Printemps ? 0x100 : 0x80;
        auto g = sdGame(v);
        g->text.backlogCount = 0;
        g->text.backlog[255].name = "zqnz";
        g->setReturnState(states::Text);
        auto h = sdGame(v);
        restoreSave(*h, serializeState(*g), LoadPath::Quick);
        CHECK_EQ(sdStr(Bytes(h->sound.names.begin(), h->sound.names.end()), vo), std::string("zqnz"));
        g->setReturnState(states::Choice);
        auto k = sdGame(v);
        restoreSave(*k, serializeState(*g), LoadPath::Quick);
        CHECK_EQ(k->sound.names[vo] != 0, v == Volume::Printemps);
    }

    // The date: GetLocalTime's six words at the blob's end.
    {
        auto g = sdGame(Volume::Ete);
        g->setLocalTime([] { return SaveDate{2031, 4, 9, 23, 58, 7}; });
        Bytes blob = serializeState(*g);
        stampSaveDate(*g, blob);
        CHECK_EQ(readLE16(&blob[0x76ba0]), 2031);
        CHECK_EQ(readLE16(&blob[0x76baa]), 7);
        CHECK(g->saveData.liveBlob == blob);
        const SaveDate d = saveDateOf(Volume::Ete, blob);
        CHECK_EQ(d.month, 4);
        CHECK_EQ(d.hour, 23);
        CHECK_EQ(d.minute, 58);
        CHECK_EQ(saveDateOf(Volume::Hiver, blob).year, 0);  // not this game's size
    }

    // The file: the two BMP headers, the 142 x 80 thumbnail bottom-up as B, G, R, A, then the blob.
    {
        auto store = std::make_shared<MemorySaveStore>();
        auto g = sdGame(Volume::Hiver, store);
        auto img = std::make_shared<PixelImage>();
        img->width = 0x8e;
        img->height = 0x50;
        for (int y = 0; y < img->height; ++y) {
            for (int x = 0; x < img->width; ++x) img->argb.push_back(0x80000000u | static_cast<uint32_t>(x) << 16 | static_cast<uint32_t>(y) << 8 | 0x5a);
        }
        const Bytes blob = serializeState(*g);
        CHECK(writeSaveFile(*g, 3, img, blob));
        const std::optional<Bytes> f = store->read("save/savedata03.dat");
        CHECK(f.has_value());
        if (f) {
            CHECK_EQ(f->size(), 0x81dfau);
            const uint8_t head[54] = {'B', 'M', 0xb6, 0xb1, 0, 0, 0, 0, 0, 0, 0x36, 0, 0, 0, 0x28, 0, 0, 0,
                                      0x8e, 0, 0, 0, 0x50, 0, 0, 0, 1, 0, 0x20, 0};
            CHECK(std::memcmp(f->data(), head, 54) == 0);
            // File row 0 is the picture's last row.
            CHECK_EQ((*f)[0x36], 0x5a);
            CHECK_EQ((*f)[0x36 + 1], 0x4f);
            CHECK_EQ((*f)[0x36 + 2], 0);
            CHECK_EQ((*f)[0x36 + 3], 0x80);
            CHECK_EQ((*f)[0x36 + 4 * 0x8e * 79 + 4 * 5 + 2], 5);
            CHECK(std::equal(blob.begin(), blob.end(), f->begin() + 0xb1b6));
        }
        CHECK(saveFileExists(*g, 3));
        CHECK(!saveFileExists(*g, 4));
        // GDI+'s reading: 32 bits BI_RGB, the fourth byte not read (opaque).
        const SaveSlot slot = readSaveSlot(*g, 3);
        CHECK(slot.opened && slot.valid);
        CHECK(slot.blob == blob);
        CHECK(slot.thumbnail != nullptr);
        if (slot.thumbnail) {
            CHECK_EQ(slot.thumbnail->width, 0x8e);
            CHECK_EQ(slot.thumbnail->argb[0], 0xff00005au);
            CHECK_EQ(slot.thumbnail->argb[79 * 0x8e + 5], 0xff054f5au);
        }
        const std::optional<Bytes> read = readSaveBlob(*g, 3);
        CHECK(read.has_value() && *read == blob);
        // No thumbnail: the layer's zeros.
        CHECK(writeSaveFile(*g, 4, nullptr, blob));
        const std::optional<Bytes> z = store->read("save/savedata04.dat");
        CHECK(z && std::all_of(z->begin() + 0x36, z->begin() + 0xb1b6, [](uint8_t b) { return b == 0; }));
        // A missing file: not opened; six bytes or fewer, or shorter than bfSize + the blob: opened, not valid,
        // the blob zero, nothing to load.
        CHECK(!readSaveSlot(*g, 9).opened);
        store->write("save/savedata05.dat", Bytes{'B', 'M', 0, 0, 0, 0});
        SaveSlot shortSlot = readSaveSlot(*g, 5);
        CHECK(shortSlot.opened && !shortSlot.valid);
        CHECK(shortSlot.blob.size() == 0x76c44u && shortSlot.blob[0] == 0);
        CHECK(!readSaveBlob(*g, 5).has_value());
        Bytes cut = *store->read("save/savedata03.dat");
        cut.pop_back();
        store->write("save/savedata06.dat", cut);
        CHECK(!readSaveSlot(*g, 6).valid);
        // bfSize near 2^32: the unsigned sum wraps, the test passes, and the Read past the end gets nothing (the
        // slot's blob stays zero, the live blob keeps what it held).
        Bytes wrap(0x40, 0);
        wrap[0] = 'B';
        wrap[1] = 'M';
        const uint32_t bf = 0u - 0x76c44u + 0x10u;
        wrap[2] = static_cast<uint8_t>(bf);
        wrap[3] = static_cast<uint8_t>(bf >> 8);
        wrap[4] = static_cast<uint8_t>(bf >> 16);
        wrap[5] = static_cast<uint8_t>(bf >> 24);
        store->write("save/savedata07.dat", wrap);
        const SaveSlot w = readSaveSlot(*g, 7);
        CHECK(w.valid && w.thumbnail == nullptr && w.blob[0] == 0);
        g->var(0) = 0x4321;
        const Bytes live = serializeState(*g);
        const std::optional<Bytes> kept = readSaveBlob(*g, 7);
        CHECK(kept.has_value() && *kept == live);
        // Other BMPs GDI+ reads: 24 bits, bottom-up, opaque.
        Bytes bmp24 = {'B', 'M', 0, 0, 0, 0, 0, 0, 0, 0, 0x36, 0, 0, 0, 0x28, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0};
        bmp24.resize(0x36, 0);
        const Bytes rows = {1, 2, 3, 4, 5, 6, 0, 0, 7, 8, 9, 10, 11, 12, 0, 0};
        bmp24.insert(bmp24.end(), rows.begin(), rows.end());
        const uint32_t size24 = static_cast<uint32_t>(bmp24.size());
        bmp24[2] = static_cast<uint8_t>(size24);
        bmp24.insert(bmp24.end(), blob.begin(), blob.end());
        store->write("save/savedata08.dat", bmp24);
        const SaveSlot s24 = readSaveSlot(*g, 8);
        CHECK(s24.valid && s24.blob == blob);
        CHECK(s24.thumbnail && s24.thumbnail->argb.size() == 4u && s24.thumbnail->argb[0] == 0xff090807u &&
              s24.thumbnail->argb[3] == 0xff060504u);
    }

    // The quick save: the capture drawn into the 0x8e x 0x50 layer, the blob dated, savedata00, the save screen's page
    // and slot zeroed and config.dat written; the quick load brings it back.
    {
        auto store = std::make_shared<MemorySaveStore>();
        auto g = sdGame(Volume::Hiver, store);
        // A frame that asks for its image (button 8's GetFrameImage) and ends: the frame layer holds it.
        const int id = g->getFrameImage();
        g->updateFrame();
        sdFill(*g);
        g->setLocalTime([] { return SaveDate{2030, 1, 2, 3, 4, 5}; });
        int asked = -1, askedW = 0, askedH = 0;
        g->setThumbnailSource([&](int c, int w, int h) {
            asked = c, askedW = w, askedH = h;
            auto p = std::make_shared<PixelImage>();
            p->width = w;
            p->height = h;
            p->argb.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0xff102030u);
            return std::shared_ptr<const PixelImage>(p);
        });
        g->choice.layers[4].thumbnail = true;  // button 8's thumbnail layer in I+0x27a8
        g->setConfigDword(0x10aa0, 3);
        g->setConfigDword(0x10aa4, 4);
        quickSave(*g);
        CHECK_EQ(asked, id);
        CHECK_EQ(askedW, 0x8e);
        CHECK_EQ(askedH, 0x50);
        CHECK_EQ(g->configDword(0x10aa0), 0);
        CHECK_EQ(g->configDword(0x10aa4), 0);
        const std::optional<Bytes> cfg = store->read("save/config.dat");
        CHECK(cfg && readLE32(&(*cfg)[0x10aa0]) == 0 && readLE32(&(*cfg)[0x10aa4]) == 0);
        const std::optional<Bytes> f = store->read("save/savedata00.dat");
        CHECK(f && f->size() == 0x81dfau);
        if (f) {
            CHECK_EQ(readLE32(&(*f)[0x36]), 0xff102030u);
            CHECK_EQ(readLE16(&(*f)[0xb1b6 + 0x76c38]), 2030);
            CHECK_EQ(readLE16(&(*f)[0xb1b6 + 0x76c42]), 5);
        }
        // The quick load: everything back, S+0x419 by the saved state (3, window type 0: the line, 3).
        g->var(9) = 0;
        g->scene.background = "zqother.bmp";
        g->setReturnState(0x1c);
        CHECK(quickLoad(*g));
        CHECK_EQ(g->var(9), static_cast<int32_t>(9 * 7919) - 1000);
        CHECK_EQ(g->scene.background, std::string("zqbg.bmp"));
        CHECK_EQ(g->returnState(), states::Text);
        // Window type 2: S+0x419 is not written.
        g->text.windowType = 2;
        g->setReturnState(states::Text);
        g->choice.layers[4].thumbnail = true;
        quickSave(*g);
        g->setReturnState(0x1c);
        CHECK(quickLoad(*g));
        CHECK_EQ(g->returnState(), 0x1c);
        // No file: nothing restored, S+0x419 kept.
        auto e = sdGame(Volume::Hiver);
        e->setReturnState(states::Text);
        CHECK(!quickLoad(*e));
        CHECK_EQ(e->returnState(), states::Text);
    }

    // The state the script is entered in after the load screen, from the saved state (vm.md 4.4).
    {
        struct Case {
            Volume v;
            uint8_t saved, type, expect;
        };
        const Case cases[] = {
            {Volume::Hiver, 0x25, 0, 0x25}, {Volume::Hiver, 0x27, 0, 0x27}, {Volume::Hiver, 7, 0, 7},
            {Volume::Hiver, 6, 0, 6},       {Volume::Hiver, 3, 1, 3},       {Volume::Hiver, 0x12, 0, 0x12},
            {Volume::Hiver, 5, 0, 2},       {Volume::Hiver, 0x24, 0, 2},    {Volume::Ete, 0x24, 0, 0x24},
            {Volume::Ete, 0x26, 0, 0x26},   {Volume::Ete, 0x12, 0, 2},      {Volume::Automne, 3, 0, 3},
            {Volume::Automne, 0x25, 0, 2},  {Volume::Printemps, 3, 2, 3},   {Volume::Printemps, 0x24, 0, 0x24},
            {Volume::Printemps, 0x12, 0, 2},
        };
        for (const Case& c : cases) {
            auto g = sdGame(c.v);
            g->setReturnState(c.saved);
            const Bytes blob = serializeState(*g);
            g->text.windowType = c.type;
            g->setState(0x55);
            enterSavedScript(*g, blob, LoadPath::Screen);
            CHECK_EQ(g->state(), c.expect);
        }
        // Window type 2 with a saved 3 (Ete, Automne, Hiver): no state is stored.
        auto g = sdGame(Volume::Ete);
        g->setReturnState(states::Text);
        const Bytes blob = serializeState(*g);
        g->text.windowType = 2;
        g->setState(0x55);
        enterSavedScript(*g, blob, LoadPath::Screen);
        CHECK_EQ(g->state(), 0x55);
        CHECK_EQ(g->diagnostics().warnings.size(), 1u);
    }
}
// ===== savedata end =====

// ===== config (screen_config.cpp) begin =====
// A made-up Script.dll for the config screen: one section over 0x10060000..0x1007ffff, where the screen's names
// and sample tables sit in the four games, filled with made-up names (none is a file of any install).
struct ConfigDll {
    Bytes pe;
    explicit ConfigDll(uint32_t timestamp) : pe(madeUpPe(timestamp)) {
        pe.resize(0x400 + 0x20000, 0);
        const size_t sec = 0x98 + 0xe0;
        nyan::writeLE32(&pe[sec + 8], 0x20000);    // VirtualSize
        nyan::writeLE32(&pe[sec + 12], 0x60000);   // VirtualAddress
        nyan::writeLE32(&pe[sec + 16], 0x20000);   // SizeOfRawData
        nyan::writeLE32(&pe[sec + 20], 0x400);     // PointerToRawData
    }
    uint8_t* at(uint32_t va) { return &pe[0x400 + (va - 0x10060000)]; }
    void ascii(uint32_t va, const std::string& s) { std::memcpy(at(va), s.c_str(), s.size() + 1); }
    void wide(uint32_t va, const std::string& s) {
        for (size_t i = 0; i <= s.size(); ++i) at(va)[2 * i] = i < s.size() ? static_cast<uint8_t>(s[i]) : 0;
    }
    // A char* at `va` to a new string in the section's last page.
    void pointer(uint32_t va, const std::string& s) {
        ascii(next, s);
        nyan::writeLE32(at(va), next);
        next += 0x10;
    }
    uint32_t next = 0x10061000;  // outside .data (its strings are in .rdata in the four)
};

std::shared_ptr<GameFiles> configGame(const ConfigDll& dll) {
    Bytes halt = {0x5a, 0x04, 0, 0};
    for (auto& b : halt) b = static_cast<uint8_t>(~b);
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive({{"a.s", halt}})}, {"plugin/Script.dll", dll.pe}}));
}

// The four system SE names and the screen's pictures at one game's addresses.
ConfigDll hiverConfigDll() {
    ConfigDll d(0x599f3338);
    d.wide(0x1006e8b0, "zq/cb.bmp");
    d.wide(0x1006e8e0, "zq/cp.bmp");
    d.wide(0x1006e9b0, "zq/v9.bmp");
    d.wide(0x1006e980, "zq/v11.bmp");
    d.ascii(0x1006dd44, "zq-ok");
    d.ascii(0x1006dd4c, "zq-cancel");
    d.ascii(0x1006e908, "zq-check");
    d.ascii(0x1006e914, "zq-default");
    for (int k = 1; k <= 11; ++k) {
        d.pointer(0x10079340 + 4 * k, "zq-r" + std::to_string(k));
        d.pointer(0x10079378 + 4 * k, "zq-a" + std::to_string(k));
    }
    for (int e = 0; e < 3; ++e) {
        d.pointer(0x10079370 + 4 * e, "zq-e" + std::to_string(e));
        d.pointer(0x100793a8 + 4 * e, "zq-f" + std::to_string(e));
    }
    return d;
}

ConfigDll printempsConfigDll() {
    ConfigDll d(0x53362fbc);
    d.wide(0x100637a0, "zq/cb.bmp");
    d.wide(0x100637d0, "zq/cp.bmp");
    d.wide(0x10063840, "zq/v10.bmp");
    d.wide(0x1006386c, "zq/lb.bmp");
    d.ascii(0x10062d4c, "zq-ok");
    d.ascii(0x10062d54, "zq-cancel");
    d.ascii(0x100637f8, "zq-check");
    d.ascii(0x10063804, "zq-default");
    for (int k = 1; k <= 11; ++k) d.pointer(0x1006e124 + 4 * k, "zq-r" + std::to_string(k));
    return d;
}

// One frame on the virtual clock.
void configStep(Game& g) {
    g.clock().tick();
    g.updateFrame();
}

// A press at (x, y) for one frame, released after it.
void configClick(Game& g, int x, int y) {
    g.mouseButtons(1, x, y);
    configStep(g);
    g.mouseButtons(0, x, y);
}

// The draw ops of the last frame whose destination starts at (x, y).
size_t opsAt(const Game& g, int32_t x, int32_t y) {
    size_t n = 0;
    for (const DrawOp& op : g.frame().ops) n += op.dx == x && op.dy == y;
    return n;
}
const DrawOp* opAt(const Game& g, int32_t x, int32_t y) {
    for (const DrawOp& op : g.frame().ops) {
        if (op.dx == x && op.dy == y) return &op;
    }
    return nullptr;
}

// Opens the config screen and runs its opening fade to the main page.
void openConfig(Game& g, bool inGame) {
    g.startScript("a.s");
    g.updateFrame();
    g.interp().openedInGame = inGame;
    g.setState(states::Config);
    configStep(g);
    for (int i = 0; i < 200 && g.configScreen.sub != 2; ++i) configStep(g);
}

void testScreenConfigMainPage() {
    const ConfigDll dll = hiverConfigDll();
    Game g(configGame(dll));
    g.startScript("a.s");
    g.updateFrame();
    // Opened in game from a choice with skip and auto on: Hiver's ctor stashes and clears them (10005aa5..10005acc).
    g.interp().openedInGame = true;
    g.setReturnState(states::Choice);
    g.interp().skip = g.interp().autoMode = true;
    g.overlays[10].dstX = 5;  // an empty slot keeps its x (sub 0 writes no position)
    g.setState(states::Config);
    configStep(g);
    ConfigScreen& c = g.configScreen;
    CHECK(c.exists);
    CHECK(!g.interp().skip && !g.interp().autoMode);
    CHECK(g.interp().stashedSkip && g.interp().stashedAuto);
    // The first frame: sub 0 and sub 1 (p = 0); slot 10 and L1 from the DLL's names.
    CHECK_EQ(c.sub, 1);
    CHECK(g.overlays[10].present);
    CHECK_EQ(g.overlays[10].image, std::string("zq/cb.bmp"));
    CHECK_EQ(g.overlays[10].dstX, 5);
    CHECK_EQ(g.overlays[10].alpha, 0);
    CHECK_EQ(c.page.image, std::string("zq/cp.bmp"));
    CHECK(c.sliders[1].left == 0x240 && c.controls[23].left == 0x41c && c.controls[11].right == 0);
    // The fade: elapsed * 255 / 1500, signed.
    const uint32_t t0 = c.start;
    configStep(g);
    CHECK_EQ(g.overlays[10].alpha, static_cast<int32_t>((g.now() - t0) * 255) / 1500);
    CHECK_EQ(c.alpha, g.overlays[10].alpha);
    while (c.sub == 1) {
        configStep(g);
        CHECK(c.sub == 2 || (g.now() - t0) * 255 / 1500 < 255);
    }
    CHECK_EQ(c.sub, 2);
    CHECK(g.now() - t0 >= 1500);
    CHECK_EQ(g.overlays[10].alpha, 255);
    CHECK_EQ(c.alpha, 255);
    // The main page's draw: 7 marks, then 6 slider fills at +0x2c.
    g.setConfigByte(0xcd, 1);
    g.setConfigByte(3, 0);
    g.setConfigDword(0xc, 50);
    g.mouseMove(0, 0);
    configStep(g);
    const DrawOp* mark = opAt(g, 0x35f, 0x12e);  // control 6: +0xcd = 1
    CHECK(mark && mark->dw == 0x14 && mark->sx == 0 && mark->sy == 0x28 && mark->alpha == 255);
    const DrawOp* fill = opAt(g, 0x240, 0x70);  // slider 1: (50 / 10 + 1) * 11
    CHECK(fill && fill->dw == 66 && fill->sw == 66 && fill->sy == 0);
    // Hover: the box of the current value (control 7, read skip) cannot be hovered; control 8 is lit after the
    // draw with L1's stored alpha.
    g.mouseMove(0x24b + 5, 0xd4 + 5);
    configStep(g);
    CHECK_EQ(c.hover, 0);
    CHECK_EQ(opsAt(g, 0x24b, 0xd4), 1u);  // the mark only
    g.mouseMove(0x35f + 5, 0xd4 + 5);
    configStep(g);
    CHECK_EQ(c.hover, 8);
    CHECK_EQ(opsAt(g, 0x35f, 0xd4), 1u);
    CHECK(sameRects(g.frame().ops.back(), {0x35f, 0xd4, 0x14, 0x14, 0x14, 0x28, 0x14, 0x14}));
    // A click on the current value's box does nothing; on the other one, the check sound and the byte.
    g.diagnostics().missingAssets.clear();
    configClick(g, 0x24b + 5, 0xd4 + 5);
    CHECK(g.diagnostics().missingAssets.empty());
    configClick(g, 0x35f + 5, 0xd4 + 5);
    CHECK(g.diagnostics().missingAssets.count("zq-check"));
    CHECK_EQ(g.configByte(3), 1);
    // Window mode: config + 0 = 1 and a request for the opposite of the actual mode; it lands after one more frame,
    // whose draw writes the old mode back into config + 0 (the mark flicks for a frame).
    configClick(g, 0x35f + 5, 0x1a4 + 5);
    CHECK_EQ(g.configByte(0), 1);
    CHECK_EQ(g.host.windowModeRequest, 1);
    CHECK_EQ(g.windowMode(), 0);
    configStep(g);
    CHECK_EQ(g.configByte(0), 0);
    CHECK_EQ(g.windowMode(), 1);
    configStep(g);
    CHECK_EQ(g.configByte(0), 1);
    // Aspect: config + 0xcc and SetEnlargeMode(3); back to 1.
    configClick(g, 0x35f + 5, 0x1d9 + 5);
    CHECK_EQ(g.configByte(0xcc), 1);
    CHECK_EQ(g.host.enlargeModeRequest, 3);
    configClick(g, 0x2f6 + 5, 0x1d9 + 5);
    CHECK_EQ(g.configByte(0xcc), 0);
    CHECK_EQ(g.host.enlargeModeRequest, 1);
    configStep(g);
    CHECK_EQ(g.host.enlargeMode, 1);
    // A slider while held: ((x - left) / 11) * 10; the BGM at I+0x1bc percent of it (Hiver).
    g.sound.bgm().exists = true;
    g.sound.bgmPercent = 80;
    g.mouseButtons(1, 0x240 + 57, 0x75);
    configStep(g);
    CHECK_EQ(g.configDword(0xc), 50);
    CHECK_EQ(g.sound.bgm().volume, 40u);
    CHECK_EQ(c.clicked, 0);
    g.mouseButtons(1, 0x240 + 119, 0x75);  // dragged to the end: 100
    configStep(g);
    CHECK_EQ(g.configDword(0xc), 100);
    CHECK_EQ(g.sound.bgm().volume, 80u);
    const DrawOp* lit = opAt(g, 0x240, 0x70);  // drawn hovered (source row 0x14), last frame's value
    CHECK(lit && lit->sy == 0x14 && lit->dw == 66);
    // Dragged off the slider with the button held: a click on what lies under the cursor (here nothing).
    g.mouseButtons(1, 0x240 + 200, 0x75);
    configStep(g);
    CHECK_EQ(g.configDword(0xc), 100);
    CHECK(!g.input().left);
    g.sound.bgm().exists = false;
    // SETUP DEFAULT: the default sound, then its own list (+0, +0xcc, the voice rows and +0xd2 untouched).
    g.setConfigByte(1, 7);
    g.setConfigByte(0xcc, 1);
    g.setConfigByte(0xce, 1);
    g.setConfigByte(0xcf, 1);
    g.setConfigByte(0xd1, 1);
    g.setConfigByte(0xd2, 2);
    g.setConfigDword(0x18, 77);
    g.setConfigDword(0x10, 99);
    g.diagnostics().missingAssets.clear();
    configClick(g, 0x45b + 5, 0x289 + 5);
    CHECK(g.diagnostics().missingAssets.count("zq-default"));
    CHECK_EQ(g.configByte(1), 0);
    CHECK_EQ(g.configDword(4), 50);
    CHECK_EQ(g.configDword(8), 50);
    CHECK_EQ(g.configDword(0xc), 30);
    CHECK_EQ(g.configDword(0x10), 50);
    CHECK_EQ(g.configDword(0x14), 50);
    CHECK_EQ(g.configDword(0xc8), 60);
    CHECK_EQ(g.configByte(0xcd), 1);
    CHECK(g.configByte(3) == 0 && g.configByte(0xce) == 0 && g.configByte(0xcf) == 0 && g.configByte(0xd0) == 0 &&
          g.configByte(0xd1) == 0);
    CHECK_EQ(g.configByte(0xcc), 1);
    CHECK_EQ(g.configByte(0xd2), 2);
    CHECK_EQ(g.configDword(0x18), 77);
    // R: the cancel sound and the EXIT flash: trunc(sin(p * pi / 180) * 255), p = elapsed * 180 / 500.
    g.mouseButtons(2, 0, 0);
    configStep(g);
    CHECK_EQ(c.sub, 5);
    CHECK_EQ(c.hover, 0x17);
    g.clock().tick();
    c.start = g.now() - 167;  // 167 ms in: p = 167 * 180 / 500 = 60
    g.updateFrame();
    CHECK_EQ(c.flash, 220);  // 220.83, truncated
    while (c.sub == 5) configStep(g);
    // Hiver keeps the system SE playing; the fade out starts with +0x34 = 0 and brings skip and auto back.
    CHECK(g.sound.systemSeExists());
    CHECK_EQ(c.sub, 3);
    configStep(g);
    CHECK(g.interp().skip && g.interp().autoMode);
    const uint32_t t3 = c.start;
    CHECK_EQ(c.alpha, 255 - static_cast<int32_t>((g.now() - t3) * 255) / 1000);
    while (c.sub == 3) configStep(g);
    CHECK_EQ(c.sub, 4);
    CHECK_EQ(g.overlays[10].alpha, 0);
    // Sub 4 in game: back to S+0x419, the object gone at that frame's exit pass, slot 10 left at alpha 0.
    configStep(g);
    CHECK_EQ(g.state(), states::Choice);
    CHECK(!c.exists);
    CHECK(g.overlays[10].present);
}

void testScreenConfigVoicePage() {
    const ConfigDll dll = hiverConfigDll();
    Game g(configGame(dll));
    openConfig(g, true);
    ConfigScreen& c = g.configScreen;
    CHECK_EQ(c.sub, 2);
    // The voice page button: the OK sound, sub 10 on the next frame (9 rows before op 36's table[0]).
    g.diagnostics().missingAssets.clear();
    configClick(g, 0x330 + 5, 0x105 + 5);
    CHECK(g.diagnostics().missingAssets.count("zq-ok"));
    CHECK_EQ(c.sub, 10);
    g.setConfigByte(0x10aa8, 0);
    configStep(g);
    CHECK_EQ(c.sub, 0xb);
    CHECK_EQ(c.rows, 9);
    CHECK_EQ(g.overlays[11].image, std::string("zq/v9.bmp"));
    CHECK_EQ(g.overlays[11].alpha, 0);
    CHECK_EQ(c.voice.image, std::string("zq/cp.bmp"));
    CHECK(c.etcSample < 3);
    // Row by row in two columns; row 11 always at its own place.
    CHECK(c.voiceSliders[3].left == 0x1dd && c.voiceSliders[3].top == 99 + 0xa1);
    CHECK(c.voiceSliders[4].left == 0x153 + 0x1dd && c.tests[4].top == 99 + 0x5a);
    CHECK(c.voiceSliders[9].left == 0x1dd && c.voiceSliders[9].top == 4 * 99 + 0xa1);
    CHECK(c.voiceSliders[11].left == 0x330 && c.tests[11].bottom == 0x266);
    while (c.sub == 0xb) configStep(g);
    CHECK_EQ(c.sub, 0xc);
    CHECK_EQ(c.alpha, 0);
    CHECK_EQ(c.voiceAlpha, 255);
    // A test button: the row's sample at row * master / 100.
    g.setConfigDword(0x14, 50);
    g.setConfigDword(0x20, 80);  // row 3
    g.diagnostics().missingAssets.clear();
    configClick(g, c.tests[3].left + 2, c.tests[3].top + 2);
    CHECK(g.diagnostics().missingAssets.count("zq-r3"));
    CHECK(g.sound.voiceObjectExists());
    CHECK_EQ(g.sound.voice().volume, 40u);
    CHECK_EQ(c.selected, 3);
    // Dragging row 3 sets its value and the held sample's volume.
    g.mouseButtons(1, c.voiceSliders[3].left + 22, c.voiceSliders[3].top + 2);
    configStep(g);
    g.mouseButtons(0, 0, 0);
    CHECK_EQ(g.configDword(0x20), 20);
    CHECK_EQ(g.sound.voice().volume, 10u);
    // Row 9 is the ETC row: one of three samples, config + 0x40; its slider writes + 0x40, not row 9's + 0x38.
    g.setConfigDword(0x38, 33);
    g.setConfigDword(0x40, 60);
    g.diagnostics().missingAssets.clear();
    configClick(g, c.tests[9].left + 2, c.tests[9].top + 2);
    CHECK(g.diagnostics().missingAssets.count("zq-e" + std::to_string(c.etcSample)));
    CHECK_EQ(g.sound.voice().volume, 30u);
    g.mouseButtons(1, c.voiceSliders[9].left + 110, c.voiceSliders[9].top + 2);
    configStep(g);
    g.mouseButtons(0, 0, 0);
    CHECK_EQ(g.configDword(0x40), 100);
    CHECK_EQ(g.configDword(0x38), 33);
    CHECK_EQ(g.sound.voice().volume, 50u);
    // After ending 1 the other table.
    setEndingFlagByte(g, 1, 1);
    g.diagnostics().missingAssets.clear();
    configClick(g, c.tests[2].left + 2, c.tests[2].top + 2);
    CHECK(g.diagnostics().missingAssets.count("zq-a2"));
    setEndingFlagByte(g, 1, 0);
    // A finished sample is freed on a click frame, and sel = 0.
    g.sound.channels.push_back(SoundChannel{});
    g.sound.channels.back().created = true;
    g.sound.voice().channel = static_cast<int>(g.sound.channels.size() - 1);
    configStep(g);
    CHECK(g.sound.voiceObjectExists());  // not without a click
    configClick(g, 5, 5);
    CHECK(!g.sound.voiceObjectExists());
    CHECK_EQ(c.selected, 0);
    // SETUP DEFAULT with sel 0 and a voice held: every row 50, then the voice at row[0] (the master) * master / 100.
    g.sound.voice().exists = true;
    g.setConfigDword(0x14, 60);
    configClick(g, 0x45b + 5, 0x289 + 5);
    for (size_t at = 0x18; at <= 0x40; at += 4) CHECK_EQ(g.configDword(at), 50);
    CHECK_EQ(g.sound.voice().volume, 36u);
    // R: the cancel sound, the flash; the fade out stops the voice; sub 0xe clears slot 11 and goes back to the main page.
    g.mouseButtons(2, 0, 0);
    configStep(g);
    CHECK_EQ(c.sub, 0xf);
    CHECK_EQ(c.button, 2);
    while (c.sub == 0xf) configStep(g);
    CHECK_EQ(c.sub, 0xd);
    configStep(g);
    CHECK(!g.sound.voiceObjectExists());
    while (c.sub == 0xd) configStep(g);
    CHECK_EQ(c.sub, 0xe);
    CHECK_EQ(c.alpha, 255);
    configStep(g);
    CHECK_EQ(c.sub, 2);
    CHECK(!g.overlays[11].present);
    CHECK(!c.voice.exists);
    // With op 36's table[0] set: 11 rows, the other picture, row 11 the ETC row at config + 0x40.
    g.setConfigByte(0x10aa8, 1);
    configClick(g, 0x330 + 5, 0x105 + 5);
    configStep(g);
    CHECK_EQ(c.rows, 11);
    CHECK_EQ(g.overlays[11].image, std::string("zq/v11.bmp"));
    while (c.sub == 0xb) configStep(g);
    g.diagnostics().missingAssets.clear();
    configClick(g, c.tests[11].left + 2, c.tests[11].top + 2);
    CHECK(g.diagnostics().missingAssets.count("zq-e" + std::to_string(c.etcSample)));
    configClick(g, c.tests[9].left + 2, c.tests[9].top + 2);
    CHECK(g.diagnostics().missingAssets.count("zq-r9"));
}

void testScreenConfigPrintemps() {
    const ConfigDll dll = printempsConfigDll();
    Game g(configGame(dll));
    // From the title: the title's slots 0..9 are hidden when the fade ends.
    g.overlays[2].present = true;
    openConfig(g, false);
    ConfigScreen& c = g.configScreen;
    CHECK_EQ(c.sub, 2);
    CHECK(!g.overlays[2].visible);
    // The BGM slider writes its value as is.
    g.sound.bgm().exists = true;
    g.sound.bgmPercent = 80;
    g.mouseButtons(1, 0x240 + 57, 0x75);
    configStep(g);
    g.mouseButtons(0, 0, 0);
    CHECK_EQ(g.sound.bgm().volume, 50u);
    g.sound.bgm().exists = false;
    // The voice page: 10 rows column by column, the name label.
    configClick(g, 0x330 + 5, 0x105 + 5);
    configStep(g);
    CHECK_EQ(c.label.image, std::string("zq/lb.bmp"));
    CHECK(c.voiceSliders[6].left == 0x153 + 0x1dd && c.voiceSliders[6].top == 0xa1);
    CHECK(c.voiceSliders[5].left == 0x1dd && c.voiceSliders[5].top == 4 * 99 + 0xa1);
    while (c.sub == 0xb) configStep(g);
    configStep(g);
    const DrawOp* label = opAt(g, 0x303, 0x1a2);
    CHECK(label && label->sy == 0 && label->dw == 0x8c);
    // Row 9's sample by op 36's table[0].
    g.diagnostics().missingAssets.clear();
    configClick(g, c.tests[9].left + 2, c.tests[9].top + 2);
    CHECK(g.diagnostics().missingAssets.count("zq-r9"));
    g.setConfigByte(0x10aa8, 1);
    configClick(g, c.tests[9].left + 2, c.tests[9].top + 2);
    CHECK(g.diagnostics().missingAssets.count("zq-r11"));
    // SETUP DEFAULT sets a held voice to row[sel] as is.
    g.setConfigDword(0x14, 60);
    configClick(g, 0x45b + 5, 0x289 + 5);
    CHECK_EQ(g.sound.voice().volume, 50u);
    // EXIT (the OK sound), back to the main page; the main EXIT's flash end frees the system SE in Printemps.
    configClick(g, 0x41c + 5, 0x289 + 5);
    for (int i = 0; i < 200 && c.sub != 2; ++i) configStep(g);
    CHECK_EQ(c.sub, 2);
    configClick(g, 0x41c + 5, 0x289 + 5);
    CHECK_EQ(c.sub, 5);
    CHECK(g.sound.systemSeExists());
    while (c.sub == 5) configStep(g);
    CHECK(!g.sound.systemSeExists());
    // From the title no fade out: sub 4 hands over to the title restore (the boot agent's).
    CHECK_EQ(c.sub, 4);
}

// The ops whose only gap was config.dat in memory, and op 36 once all its table's readers exist.
void testScreenConfigStatuses() {
    for (const ConfigDll& dll : {hiverConfigDll(), printempsConfigDll()}) {
        Game g(configGame(dll));
        for (uint8_t op : {0x01, 0x0f, 0x9c, 0xae, 0x21, 0x57, 0x36, 0x3a}) {
            CHECK_EQ(std::string(g.opcodeStatus(op)), "Done (EXE)");
        }
    }
    // The window mode request lands at the end of the frame after the one that made it, whatever comes after the
    // config screen's hooks (UpdateFrameBuffer runs last, 10009982).
    const ConfigDll dll = hiverConfigDll();
    Game g(configGame(dll));
    g.startScript("a.s");
    g.updateFrame();
    g.setWindowMode(1);
    g.setEnlargeMode(3);
    g.setWindowMode(2);  // out of range: ignored (0x10003630 takes 0..1)
    configStep(g);
    CHECK(g.host.modePosted && g.windowMode() == 0 && g.host.enlargeMode == 1);
    configStep(g);
    CHECK(!g.host.modePosted && g.windowMode() == 1 && g.host.enlargeMode == 3);
}

void testScreenConfig() {
    testScreenConfigStatuses();
    testScreenConfigMainPage();
    testScreenConfigVoicePage();
    testScreenConfigPrintemps();
}
// ===== config end =====

// ===== backlog (screen_backlog.cpp) begin =====
// Made-up backlog lines: every odd one has a name, every third one a voice.
void fillBacklog(Game& g, int count) {
    g.text.backlogCount = count;
    for (int i = 0; i < count; ++i) {
        BacklogEntry& e = g.text.backlog[static_cast<size_t>(i)];
        e.text = "line " + std::to_string(i);
        e.name = i % 2 != 0 ? "who" : "";
        e.voice = i % 3 == 0 ? "v" + std::to_string(i) : "";
    }
}

// Opens the backlog as every entry site does (S+0x419 = the state, then 0xe) and runs the frame whose enter pass
// makes the object and whose sub-states 0 and 1 run.
void openBacklog(Game& g, uint8_t from) {
    g.setReturnState(from);
    g.setState(states::Backlog);
    g.updateFrame();
}

const DrawOp* findOp(const Game& g, std::array<int32_t, 8> r) {
    for (const DrawOp& op : g.frame().ops)
        if (sameRects(op, r)) return &op;
    return nullptr;
}

// A left click at (x, y) for one frame, then the button up.
void clickAt(Game& g, int x, int y) {
    g.mouseButtons(1, x, y);
    g.updateFrame();
    g.mouseButtons(0, x, y);
}

// The backlog open in sub-state 2 (the fade in skipped by a click).
void openToPage(Game& g, uint8_t from) {
    openBacklog(g, from);
    clickAt(g, 10, 10);
}

void testScreenBacklog() {
    constexpr int kPageUp[2] = {1220, 470}, kLineUp[2] = {1220, 510}, kLineDown[2] = {1220, 550},
                  kPageDown[2] = {1220, 590}, kExit[2] = {1220, 660};
    for (uint32_t stamp : {0x599f3338u, 0x53362fbcu, 0x55129944u, 0x57271576u}) {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
        g.startScript("a.s");
        const bool h = g.volume() == Volume::Hiver;
        const int32_t width = h ? 0x2d0 : 0x384;
        BacklogScreen& b = g.backlogScreen;
        fillBacklog(g, 10);
        g.setConfigByte(1, 0);
        g.sound.playVoice(g, "x", 100);  // the current line's voice: sub-state 0 stops it
        CHECK(g.sound.voice().exists);

        // Sub-states 0 and 1 in the frame that makes the object; the draw ran before it, so nothing is drawn yet.
        openBacklog(g, states::Text);
        CHECK(b.exists);
        CHECK_EQ(g.state(), states::Backlog);
        CHECK_EQ(b.sub, 1);
        CHECK_EQ(b.top, 6);  // count - 4: the newest line is never shown
        CHECK(!g.sound.voice().exists);
        CHECK(g.overlays[10].present);
        CHECK_EQ(g.overlays[10].alpha, 0);
        CHECK(findOp(g, {0x118, 0x2d, width, 0xbb, 0, 0, width, 0xbb}) == nullptr);
        CHECK_EQ(b.voiceShown[0], 1);  // entries 6, 7, 8: only 6 has a voice
        CHECK_EQ(b.voiceShown[1], 0);
        CHECK_EQ(b.voiceShown[2], 0);
        // The fade in: A = dt * 255 / 1000 truncated; each draw uses the previous frame's A.
        g.clock().advance(4);
        g.updateFrame();
        CHECK_EQ(g.overlays[10].alpha, 1);
        for (int k = 0; k < 3; ++k) {
            const DrawOp* row = findOp(g, {0x118, 0x2d + 0xbb * k, width, 0xbb, 0, 0, width, 0xbb});
            CHECK(row != nullptr && row->source.kind == LayerSource::Kind::Text && row->alpha == 0);
        }
        CHECK(findOp(g, {0xd8, 0x37, 0x1e, 0x1e, 0x1e, 0, 0x1e, 0x1e}) != nullptr);   // row 0's voice icon
        CHECK(findOp(g, {0xd8, 0xf2, 0x1e, 0x1e, 0x1e, 0, 0x1e, 0x1e}) == nullptr);   // row 1 has none
        g.clock().advance(995);
        g.updateFrame();
        CHECK_EQ(g.overlays[10].alpha, 254);
        CHECK_EQ(b.sub, 1);
        g.clock().advance(1);
        g.updateFrame();
        CHECK_EQ(g.overlays[10].alpha, 255);
        CHECK_EQ(b.sub, 2);

        // The hover: the arrow lit from the parts sheet, at A; PtInRect leaves out the right edge.
        g.mouseMove(kPageUp[0], kPageUp[1]);
        g.updateFrame();
        CHECK_EQ(b.hovered, 1);
        g.updateFrame();
        const DrawOp* lit = findOp(g, {0x4ba, 0x1ca, 0x1b, 0x1b, 0, 0, 0x1b, 0x1b});
        CHECK(lit != nullptr && lit->alpha == 0xff);
        g.mouseMove(0x4d5, kPageUp[1]);
        g.updateFrame();
        CHECK_EQ(b.hovered, 0);

        // Page and line moves: the OK sound on each move and on the first bump at an end only.
        auto moved = [&](const int (&at)[2], int top, bool sound) {
            g.sound.stopSystemSe(g);
            clickAt(g, at[0], at[1]);
            CHECK_EQ(b.top, top);
            CHECK_EQ(g.sound.systemSeExists(), sound);
            CHECK(!g.input().left);
        };
        moved(kPageUp, 3, true);
        moved(kPageUp, 0, true);
        moved(kPageUp, 0, true);   // the first bump
        moved(kPageUp, 0, false);  // the next
        CHECK_EQ(b.topBumped, 1);
        moved(kLineUp, 0, false);  // a clamped line move never sounds
        moved(kLineDown, 1, true);
        CHECK_EQ(b.topBumped, 0);
        moved(kPageDown, 4, true);
        moved(kPageDown, 6, true);  // clamped: the first bump
        moved(kPageDown, 6, false);
        moved(kLineDown, 6, false);
        // The wheel: any amount, one line.
        g.sound.stopSystemSe(g);
        g.mouseWheel(360);
        g.updateFrame();
        CHECK_EQ(b.top, 5);
        CHECK(g.sound.systemSeExists());
        CHECK_EQ(b.bottomBumped, 0);
        g.mouseWheel(-120);
        g.updateFrame();
        CHECK_EQ(b.top, 6);
        CHECK_EQ(g.input().wheel, 0);

        // The voice icons: a voiced row replays its voice; a click on a row without one is eaten.
        g.mouseMove(230, 70);
        g.updateFrame();
        CHECK_EQ(b.hoveredVoice, 1);
        g.updateFrame();
        CHECK(findOp(g, {0xd8, 0x37, 0x1e, 0x1e, 0x1e, 0x1e, 0x1e, 0x1e}) != nullptr);
        clickAt(g, 230, 70);
        CHECK(g.sound.voice().exists);
        g.sound.stopVoice(g);
        clickAt(g, 230, 255);
        CHECK(!g.sound.voice().exists);
        CHECK(!g.input().left);
        g.setConfigByte(1, 1);  // config + 1 == 1: the voice is stopped and not started
        g.sound.playVoice(g, "x", 100);
        clickAt(g, 230, 70);
        CHECK(!g.sound.voice().exists);
        g.setConfigByte(1, 0);

        // EXIT: the cancel sound, the voice stopped, the pulse sin(p) * 255 truncated, p = dt * 180 / 500.
        g.sound.stopSystemSe(g);
        g.sound.playVoice(g, "x", 100);
        clickAt(g, kExit[0], kExit[1]);
        CHECK_EQ(b.sub, 5);
        CHECK(g.sound.systemSeExists());
        CHECK(!g.sound.voice().exists);
        g.mouseMove(10, 10);
        g.clock().advance(42);  // p 15: 65.9989
        g.updateFrame();
        CHECK_EQ(b.pressAlpha, 65);
        g.clock().advance(83);  // p 45: 180.31
        g.updateFrame();
        CHECK_EQ(b.pressAlpha, 180);
        const DrawOp* pressed = findOp(g, {0x4b5, 0x289, 0x25, 0x23, 0x1e, 0x60, 0x25, 0x23});
        CHECK(pressed != nullptr && pressed->alpha == 65);
        g.clock().advance(125);  // p 90
        g.updateFrame();
        CHECK_EQ(b.pressAlpha, 255);
        g.clock().advance(250);  // p 180: the end
        g.updateFrame();
        CHECK_EQ(b.pressAlpha, 0);
        CHECK_EQ(b.sub, 3);
        // Hiver lets the cancel sound play on and zeroes +0x170; the others stop the system SE and keep their +0x178.
        CHECK_EQ(g.sound.systemSeExists(), h);
        CHECK_EQ(b.fade, h ? 0 : 255);
        // The fade out: A = 255 - dt * 255 / 1000.
        g.clock().advance(500);
        g.updateFrame();
        CHECK_EQ(g.overlays[10].alpha, 128);
        g.clock().advance(500);
        g.updateFrame();
        CHECK_EQ(g.overlays[10].alpha, 0);
        CHECK_EQ(b.sub, 4);
        CHECK(b.exists);
        // Sub-state 4: back to S+0x419; the exit pass drops the object in the same frame. Hiver's destructor clears
        // slot 10; the others leave the picture there at alpha 0.
        g.updateFrame();
        CHECK_EQ(g.state(), states::Text);
        CHECK(!b.exists);
        CHECK_EQ(g.overlays[10].present, !h);
        CHECK_EQ(g.overlays[10].alpha, 0);

        // A right click ends the page the same way; Ctrl ends the pulse and L the fade out.
        openToPage(g, states::Text);
        CHECK_EQ(b.sub, 2);
        CHECK_EQ(g.overlays[10].alpha, 255);
        g.mouseButtons(2, 10, 10);
        g.updateFrame();
        CHECK_EQ(b.sub, 5);
        CHECK(!g.input().right);
        g.mouseButtons(8, 10, 10);
        g.updateFrame();
        CHECK_EQ(b.sub, 3);
        g.mouseButtons(0, 10, 10);
        g.updateFrame();
        CHECK_EQ(b.sub, 3);
        clickAt(g, 10, 10);
        CHECK_EQ(b.sub, 4);
        g.updateFrame();
        CHECK(!b.exists);
        // Ctrl and config + 0xd0 skip the fade in too.
        g.mouseButtons(8, 10, 10);
        openBacklog(g, states::Text);
        CHECK_EQ(b.sub, 2);
        g.mouseButtons(0, 10, 10);
        g.setState(0x30);  // a state with neither object nor function: the object goes
        g.updateFrame();
        g.setConfigByte(0xd0, 1);
        openBacklog(g, states::Text);
        CHECK_EQ(b.sub, 2);
        CHECK_EQ(g.overlays[10].alpha, 255);
        g.setConfigByte(0xd0, 0);
        // A sub-state above 5 does nothing.
        b.sub = 6;
        g.updateFrame();
        CHECK_EQ(g.state(), states::Backlog);
        g.setState(0x30);
        g.updateFrame();

        // With 4 entries or fewer the arrows neither light nor act (EXIT still lights); with more than 3 the wheel
        // still moves (clamped, silent); with 3 or fewer it is not even read.
        fillBacklog(g, 4);
        openToPage(g, states::Text);
        CHECK_EQ(b.top, 0);
        g.mouseButtons(1, kPageDown[0], kPageDown[1]);
        g.updateFrame();
        CHECK_EQ(b.hovered, 0);
        CHECK(g.input().left);  // neither used nor cleared
        g.mouseButtons(0, kExit[0], kExit[1]);
        g.updateFrame();
        CHECK_EQ(b.hovered, 5);
        g.sound.stopSystemSe(g);
        g.mouseWheel(-120);
        g.updateFrame();
        CHECK_EQ(b.top, 0);
        CHECK(!g.sound.systemSeExists());
        CHECK_EQ(g.input().wheel, 0);
        g.setState(0x30);
        g.updateFrame();
        fillBacklog(g, 3);
        openToPage(g, states::Text);
        g.mouseWheel(120);
        g.updateFrame();
        CHECK_EQ(g.input().wheel, 120);
        g.mouseWheel(0);
        g.setState(0x30);
        g.updateFrame();

        // A click in the backlog while skip is on only turns skip off (the per-frame draw's rule).
        fillBacklog(g, 10);
        openToPage(g, states::Text);
        g.interp().skip = true;
        g.sound.stopSystemSe(g);
        clickAt(g, kPageUp[0], kPageUp[1]);
        CHECK(!g.interp().skip);
        CHECK_EQ(b.top, 6);
        CHECK(!g.sound.systemSeExists());
        g.setState(0x30);
        g.updateFrame();
    }

    // Hiver's stash: opened from the choice (7) or the search (0x25), skip and auto are put away and off, and come
    // back on the fade out's first frame. The other games keep them as they are.
    for (uint32_t stamp : {0x599f3338u, 0x57271576u}) {
        for (uint8_t from : {states::Choice, uint8_t{0x25}}) {
            Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
            g.startScript("a.s");
            const bool h = g.volume() == Volume::Hiver;
            if (!h && from != states::Choice) continue;
            fillBacklog(g, 6);
            g.setConfigByte(0xd0, 1);  // the fades and the pulse end at once
            g.interp().skip = true;
            g.interp().autoMode = true;
            openBacklog(g, from);
            CHECK_EQ(g.backlogScreen.sub, 2);
            CHECK_EQ(g.interp().skip, !h);
            CHECK_EQ(g.interp().autoMode, !h);
            CHECK_EQ(g.interp().stashedSkip, h);
            CHECK_EQ(g.interp().stashedAuto, h);
            if (!h) continue;
            g.mouseButtons(2, 10, 10);
            g.updateFrame();
            CHECK_EQ(g.backlogScreen.sub, 5);
            g.updateFrame();  // the pulse ends
            CHECK_EQ(g.backlogScreen.sub, 3);
            CHECK(!g.interp().skip);
            g.updateFrame();  // the fade out's first frame: back from the stash
            CHECK(g.interp().skip);
            CHECK(g.interp().autoMode);
            CHECK_EQ(g.backlogScreen.sub, 4);
            g.updateFrame();
            CHECK_EQ(g.state(), from);
            CHECK(!g.backlogScreen.exists);
            CHECK(g.interp().skip);
        }
    }

    // The page's layout as the DLL computes it (with no font loaded the pen stays where it is set, so the last row's
    // pen shows the row breaks). Hiver as installed: text from y 0x20, rows 0x20 apart, never wrapped (appendText
    // zeroes the column); the others from y 0x2a, rows 0x1a apart, wrapped past column 0x38.
    for (uint32_t stamp : {0x599f3338u, 0x55129944u}) {
        const bool h = stamp == 0x599f3338u;
        auto page = [&](const std::string& last) {
            auto g = std::make_unique<Game>(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
            g->startScript("a.s");
            fillBacklog(*g, 3);
            g->text.backlog[2].text = last;
            g->text.backlog[2].name.clear();
            openBacklog(*g, states::Text);
            return g;
        };
        auto g = page(std::string(60, 'a'));
        CHECK_EQ(g->backlogScreen.penY, h ? 0x20 : 0x2a + 0x1a);
        CHECK_EQ(g->backlogScreen.column, h ? 2 : 4);
        g = page(std::string(120, 'a'));
        CHECK_EQ(g->backlogScreen.penY, h ? 0x20 : 0x2a + 2 * 0x1a);
        g = page(std::string(54, 'a'));  // the NUL's unit takes the column to 0x38: not past the limit
        CHECK_EQ(g->backlogScreen.penY, h ? 0x20 : 0x2a);
        g = page(std::string(56, 'a'));  // the NUL's unit takes it to 0x3a: a row break after the last unit
        CHECK_EQ(g->backlogScreen.penY, h ? 0x20 : 0x2a + 0x1a);
        g = page("ab\x81\x90" "cd");  // a row break
        CHECK_EQ(g->backlogScreen.penY, h ? 0x40 : 0x44);
        CHECK_EQ(g->backlogScreen.penX, 0x38);
        // A choice line: magenta, centred by its byte count at y 0x40, behind the game's two marker bytes.
        const std::string marker = h ? "\x81\xa6" : "* ";
        // (The older games' marker ends in a space, which moves the pen its fixed 11 px even with no font.)
        const int32_t space = h ? 0 : 11;
        g = page(marker + "abc");
        CHECK_EQ(g->backlogScreen.colour, 0xff00f0u);
        CHECK_EQ(g->backlogScreen.penX, 0x152 - 24 + space);
        CHECK_EQ(g->backlogScreen.penY, 0x40);
        g = page(marker + "abcdef");
        CHECK_EQ(g->backlogScreen.penX, 0x15e - 48 + space);
        g = page(h ? "* abc" : "\x81\xa6" "abc");  // the other game's marker is plain text
        CHECK_EQ(g->backlogScreen.colour, 0u);
        // A ruby: the anchor at the first '<' (0x118 + x, 0xbb k + y + 0x21), the ruby centred on its base, 12 px a
        // two-byte unit on a layer len * 12 x 12, drawn at A after the rows.
        g = page("<ab<rb>cd");
        const BacklogScreen& b = g->backlogScreen;
        CHECK_EQ(b.rubyCount, 1);
        const int32_t y = 2 * 0xbb + (h ? 0x20 : 0x2a) + 0x21;
        CHECK_EQ(b.rubies[0].x, 0x150 - 6);
        CHECK_EQ(b.rubies[0].y, y);
        CHECK(b.rubies[0].layer != nullptr && b.rubies[0].layer->width() == 24 && b.rubies[0].layer->height() == 12);
        g->updateFrame();
        const DrawOp* ruby = findOp(*g, {0x150 - 6, y, 24, 12, 0, 0, 24, 12});
        CHECK(ruby != nullptr && ruby->source.kind == LayerSource::Kind::Text);
        CHECK(g->diagnostics().errors.empty());
        // Twenty rubies on a page: the draw's loop reads slot 20, the first ruby's x, as a layer (a fault). A 21st
        // overruns the 20 slots as the page is built.
        std::string many;
        for (int i = 0; i < 20; ++i) many += "<ab<cd>";
        g = page(many);
        CHECK_EQ(g->backlogScreen.rubyCount, 20);
        CHECK(g->diagnostics().errors.empty());
        CHECK(!g->crashed());
        CHECK(!g->updateFrame());  // an access violation: the game ends
        CHECK(g->crashed());
        CHECK_EQ(g->diagnostics().errors.size(), 1u);
        g = page(many + "<ab<cd>");
        CHECK(g->crashed());
        CHECK(!g->running());
        CHECK_EQ(g->diagnostics().errors.size(), 1u);
    }

    // Hiver's op-54 click wait (sh 10026e45..10026e81): in mode 2 (the cursor and the window buttons) the wheel up
    // opens the backlog, which goes back to 0x12 and the same wait. Mode 1 and the older games' click wait have no
    // such entry; the wheel up leaves them waiting.
    for (uint32_t stamp : {0x599f3338u, 0x53362fbcu}) {
        for (uint8_t mode : {uint8_t{1}, uint8_t{2}}) {
            Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
            g.startScript("a.s");
            const bool opens = g.volume() == Volume::Hiver && mode == 2;
            fillBacklog(g, 6);
            g.setConfigByte(0xd0, 1);  // the fades and the pulse end at once
            g.setState(states::ClickWait);
            g.text.clickWaitMode = mode;
            g.interp().waitSub = 1;
            g.mouseWheel(120);
            g.updateFrame();
            CHECK_EQ(g.state(), opens ? states::Backlog : states::ClickWait);
            CHECK_EQ(g.interp().waitSub, 1);
            if (!opens) continue;
            CHECK_EQ(g.returnState(), states::ClickWait);
            g.updateFrame();  // the enter pass; sub-states 0 and 1
            CHECK(g.backlogScreen.exists);
            CHECK_EQ(g.backlogScreen.sub, 2);
            g.mouseButtons(2, 10, 10);
            g.updateFrame();  // the right click: the pulse
            g.mouseButtons(0, 10, 10);
            g.updateFrame();  // the pulse ends
            g.updateFrame();  // the fade out ends
            g.updateFrame();  // sub-state 4: back
            CHECK_EQ(g.state(), states::ClickWait);
            CHECK_EQ(g.interp().waitSub, 1);
            CHECK(g.diagnostics().errors.empty());
        }
    }
}
// ===== backlog end =====

// ===== extras (screen_extras.cpp) begin =====
// The extras screens on a made-up Script.dll: one .text section over 0x10001000..0x10080000 with made-up names at
// the addresses the screens read, made-up tables, and two CG locator sites (BD table / 81 FD end). The pictures are
// made-up 26-byte BMP headers (all the screens read of them is their size).
struct ExtrasVas {
    uint32_t stamp;
    uint32_t menuBase, menuSheet, cgBase, cgSheet, cgThumbs, cgThumbsLit, bgFolder, fgFolder;
    uint32_t comicBase, comicSheet, comicPage, cells, spotCounts, spotNames, cgTable, seOk, seCancel;
};

const ExtrasVas& extrasVas(Volume v) {
    static const ExtrasVas sp{0x53362fbc, 0x10065138, 0x1006516c, 0x1006502c, 0x10065054, 0x10065074, 0x100650a4,
                              0x10064e88, 0x10064e7c, 0x1006519c, 0x100651cc, 0x10065200, 0x1006327f, 0, 0,
                              0x1006e160, 0x10062d4c, 0x10062d54};
    static const ExtrasVas se{0x55129944, 0x100691cc, 0x10069200, 0x10069048, 0x10069070, 0x10069090, 0x100690c0,
                              0x10068e90, 0x10068e84, 0x10069230, 0x10069260, 0x10069294, 0x1006724f, 0, 0,
                              0x100721b8, 0x10066d44, 0x10066d4c};
    static const ExtrasVas sa{0x57271576, 0x1006a0b8, 0x1006a0ec, 0x10069fac, 0x10069fd4, 0x10069ff4, 0x1006a024,
                              0x10069e00, 0x10069df4, 0x1006a230, 0x1006a260, 0x1006a294, 0x100681d7, 0x10072d78,
                              0x10072d5c, 0x10073280, 0x10067d44, 0x10067d4c};
    static const ExtrasVas sh{0x599f3338, 0x10070638, 0x1007066c, 0x1007052c, 0x10070554, 0x10070574, 0x100705a4,
                              0x10070364, 0x10070358, 0x100709e8, 0x10070a18, 0x10070a4c, 0x1006e257, 0x10078cf4,
                              0x10078ca4, 0x100793c0, 0x1006dd44, 0x1006dd4c};
    switch (v) {
    case Volume::Printemps: return sp;
    case Volume::Ete: return se;
    case Volume::Automne: return sa;
    case Volume::Hiver: break;
    }
    return sh;
}

Bytes extrasPe(Volume v) {
    const ExtrasVas& a = extrasVas(v);
    constexpr uint32_t kBase = 0x10001000, kSize = 0x7f000;
    Bytes b = madeUpPe(a.stamp);
    const size_t sec = 0x98 + 0xe0;
    nyan::writeLE32(&b[sec + 8], kSize);   // virtual size
    nyan::writeLE32(&b[sec + 16], kSize);  // raw size
    nyan::writeLE32(&b[sec + 20], 0x400);  // raw offset
    b.resize(0x400 + kSize, 0);
    auto at = [&](uint32_t va) -> uint8_t* { return &b[0x400 + (va - kBase)]; };
    auto ascii = [&](uint32_t va, const std::string& s) { std::memcpy(at(va), s.c_str(), s.size() + 1); };
    auto wide = [&](uint32_t va, const std::string& s) {
        for (size_t i = 0; i <= s.size(); ++i) at(va)[2 * i] = i < s.size() ? static_cast<uint8_t>(s[i]) : 0;
    };
    wide(a.menuBase, "system/zmb.bmp");
    wide(a.menuSheet, "system/zms.bmp");
    wide(a.cgBase, "system/zcb.bmp");
    wide(a.cgSheet, "system/zcp.bmp");
    wide(a.cgThumbs, "system/zct%02dm.bmp");
    wide(a.cgThumbsLit, "system/zct%02dc.bmp");
    ascii(a.bgFolder, "zqbg/");
    ascii(a.fgFolder, "zqfg/");
    wide(a.comicBase, "system/zkb.bmp");
    wide(a.comicSheet, "system/zks.bmp");
    wide(a.comicPage, "system/zkp%02d.bmp");
    ascii(a.seOk, "zqok");
    ascii(a.seCancel, "zqno");
    // Cells per page (made up): page 1 has 7, page 3 none.
    const uint8_t cells[5] = {7, 10, 0, 10, 5};
    std::memcpy(at(a.cells + 1), cells, 5);
    // The CG table: three named entries; two locator sites in the code.
    ascii(0x10004000, "zqcg_a.bmp");
    ascii(0x10004010, "zqcg_b.bmp");
    ascii(0x10004020, "zqcg_c.bmp");
    nyan::writeLE32(at(a.cgTable + 4 * 0), 0x10004000);   // page 1, cell 1, variant 0
    nyan::writeLE32(at(a.cgTable + 4 * 1), 0x10004010);   // page 1, cell 1, variant 1
    nyan::writeLE32(at(a.cgTable + 4 * 10), 0x10004020);  // page 1, cell 2, variant 0
    for (uint32_t site : {0x10002000u, 0x10002100u}) {
        at(site)[0] = 0xbd;
        nyan::writeLE32(at(site) + 1, a.cgTable);
        at(site)[0x10] = 0x81;
        at(site)[0x11] = 0xfd;
        nyan::writeLE32(at(site) + 0x12, a.cgTable + 450 * 4);
    }
    // The comic hotspots (sa / sh): comic 2 panel 0 has two, the first named, the second NULL.
    if (a.spotCounts) {
        const uint32_t g = v == Volume::Hiver ? 6 : 3;
        at(a.spotCounts)[0] = 0x84;  // comic 0 (Automne reads it): negative, nothing tested
        at(a.spotCounts + 2 * 4 + 0)[0] = 2;
        ascii(0x10004100, "zqv_spot");
        nyan::writeLE32(at(a.spotNames + 4 * (1 + g * (0 + 2 * 4))), 0x10004100);
    }
    return b;
}

Bytes bmpHeader(int w, int h) {
    Bytes b(26, 0);
    b[0] = 'B';
    b[1] = 'M';
    nyan::writeLE32(&b[18], static_cast<uint32_t>(w));
    nyan::writeLE32(&b[22], static_cast<uint32_t>(h));
    return b;
}

std::shared_ptr<GameFiles> extrasGame(Volume v) {
    std::vector<MadeUpEntry> scripts = {{"a.s", Bytes{0xa5, 0xfb, 0xff, 0xff}}};  // Halt, stored inverted
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive(scripts)},
        {"plugin/Script.dll", extrasPe(v)},
        {"system/zmb.bmp", bmpHeader(0x500, 0x2d0)},
        {"system/zms.bmp", bmpHeader(0x2a0, 0x130)},
        {"system/zcb.bmp", bmpHeader(0x500, 0x2d0)},
        {"system/zcp.bmp", bmpHeader(0xe0, 0xf0)},
        {"system/zct01m.bmp", bmpHeader(0x3e8, 0xf0)},
        {"system/zct01c.bmp", bmpHeader(0x3e8, 0xf0)},
        {"system/zct02m.bmp", bmpHeader(0x3e8, 0xf0)},
        {"system/zct02c.bmp", bmpHeader(0x3e8, 0xf0)},
        {"system/zkb.bmp", bmpHeader(0x500, 0x2d0)},
        {"system/zks.bmp", bmpHeader(0x1ea, 0xf0)},
        {"system/zkp02.bmp", bmpHeader(0x280, 0x5a0)},
        {"zqbg/zqcg_a.bmp", bmpHeader(1400, 600)},
        {"zqfg/zqcg_b.bmp", bmpHeader(1280, 900)},
        {"zqbg/zqcg_c.bmp", bmpHeader(800, 500)}}));
}

void extrasClick(Game& g, int x, int y, uint32_t mk = 1) {
    g.mouseButtons(mk, x, y);
    g.updateFrame();
    g.mouseButtons(0, x, y);
}

const DrawOp* findDraw(const Game& g, const std::string& path, std::array<int32_t, 8> r) {
    for (const DrawOp& op : g.frame().ops)
        if (op.source.path == path && sameRects(op, r)) return &op;
    return nullptr;
}

size_t drawsOf(const Game& g, const std::string& path) {
    size_t n = 0;
    for (const DrawOp& op : g.frame().ops) n += op.source.path == path;
    return n;
}

void testExtrasMenu() {
    // Hiver FUN_100385f0 (setup), FUN_100389c0 (fade-in), FUN_10038a90 (input), FUN_100384e0 (draw).
    {
        Game g(extrasGame(Volume::Hiver));
        CHECK(g.volume() == Volume::Hiver);
        setEndingFlagByte(g, 4, 1);  // item 1
        setEndingFlagByte(g, 1, 1);  // item 4, and item 6 (any of 1..4)
        g.overlays[3].present = true;
        g.setState(states::Extras);
        g.updateFrame();
        const ExtrasMenu& m = g.extras.menu;
        CHECK(m.exists);
        CHECK_EQ(m.sub, 1);  // set up, then the fade-in's first frame
        CHECK_EQ(m.time, g.now());
        CHECK(g.overlays[10].present);
        CHECK_EQ(g.overlays[10].image, std::string("system/zmb.bmp"));
        CHECK_EQ(g.overlays[10].dstW, 0x500);
        CHECK_EQ(g.overlays[10].alpha, 0u);
        CHECK(m.sheet.exists);
        CHECK_EQ(m.sheet.width, 0x2a0);
        CHECK_EQ(m.items[3].left, 0x21c);
        CHECK_EQ(m.items[3].top, 0x15c);
        CHECK_EQ(m.items[5].right, 0x4b2);
        CHECK_EQ(m.exit.bottom, 0x2ab);
        CHECK_EQ(m.sources[4].x, 0xd8);
        CHECK_EQ(m.sources[4].y, 0x96);
        CHECK((m.enable == std::array<uint8_t, 6>{1, 0, 0, 1, 0, 1}));
        // (now - t) * 255 / 1000, signed.
        g.clock().advance(500);
        g.updateFrame();
        CHECK_EQ(m.fade, 127);
        CHECK_EQ(g.overlays[10].alpha, 127u);
        CHECK(g.overlays[3].visible);
        g.clock().advance(500);
        g.updateFrame();
        CHECK_EQ(m.sub, 2);
        CHECK_EQ(g.overlays[10].alpha, 255u);
        CHECK(!g.overlays[3].visible);  // from the title: slots 0..9 hidden
        // A locked item is not hovered; an open one is, and drawn 8 pixels up and left the next frame.
        g.mouseMove(0x135, 0x94);
        g.updateFrame();
        CHECK_EQ(m.hover, 0);
        g.mouseMove(0x115, 0x10b);
        g.updateFrame();
        CHECK_EQ(m.hover, 1);
        g.updateFrame();
        CHECK(findDraw(g, "system/zms.bmp", {0x46, 0x8c, 0xd8, 0x88, 0, 0, 0xd8, 0x88}) != nullptr);
        g.mouseMove(0x3ea, 0x15c);
        g.updateFrame();
        CHECK_EQ(m.hover, 6);
        g.updateFrame();
        CHECK(findDraw(g, "system/zms.bmp", {0x3e2, 0x154, 0xd8, 0x88, 0x1b0, 0x96, 0xd8, 0x88}) != nullptr);
        // EXIT: hovered (sub-state 2 only), pressed with the pulse.
        g.mouseMove(0x4aa, 0x28a);
        g.updateFrame();
        CHECK_EQ(m.exitHover, 1);
        g.updateFrame();
        CHECK(findDraw(g, "system/zms.bmp", {0x4aa, 0x28a, 0x26, 0x21, 0x28a, 0, 0x26, 0x21}) != nullptr);
        extrasClick(g, 0x4aa, 0x28a);
        CHECK_EQ(m.sub, 5);
        CHECK(g.sound.systemSeExists());
        g.clock().advance(250);  // d = 90: sin * 255 = 255
        g.updateFrame();
        CHECK_EQ(m.pulse, 255);
        g.clock().advance(125);  // d = 135: 180.3 truncated
        g.updateFrame();
        CHECK_EQ(m.pulse, 180);
        g.updateFrame();
        CHECK(findDraw(g, "system/zms.bmp", {0x4aa, 0x28a, 0x26, 0x21, 0x28a, 0x23, 0x26, 0x21}) != nullptr);
        CHECK(findDraw(g, "system/zms.bmp", {0x4aa, 0x28a, 0x26, 0x21, 0x28a, 0, 0x26, 0x21}) == nullptr);
        CHECK_EQ(g.frame().ops.back().alpha, 180u);
        g.clock().advance(200);
        g.updateFrame();
        CHECK_EQ(m.sub, 4);  // opened from the title: straight to its restore
        // Item 1 opens the CG view.
        g.extras.menu.sub = 2;
        extrasClick(g, 0x50, 0x96);
        CHECK_EQ(g.state(), 0x1f);
    }
    {
        // Printemps (FUN_1002fa30 ..): five items in a row, items 1 and 5 always open, the hover 9 pixels out.
        Game g(extrasGame(Volume::Printemps));
        CHECK(g.volume() == Volume::Printemps);
        g.setState(states::Extras);
        g.updateFrame();
        const ExtrasMenu& m = g.extras.menu;
        CHECK((m.enable == std::array<uint8_t, 6>{1, 0, 0, 0, 1, 0}));
        CHECK_EQ(m.items[4].left, 0x3ea);
        CHECK_EQ(m.items[4].right, 0x4b2);
        CHECK_EQ(m.items[4].top, 0xf8);
        CHECK_EQ(m.sources[4].x, 0x368);
        g.clock().advance(1000);
        g.updateFrame();
        CHECK_EQ(m.sub, 2);
        g.mouseMove(0x3ea, 0xf8);
        g.updateFrame();
        CHECK_EQ(m.hover, 5);
        g.updateFrame();
        CHECK(findDraw(g, "system/zms.bmp", {0x3e1, 0xef, 0xda, 0x8a, 0x368, 0, 0xda, 0x8a}) != nullptr);
        // A right click is EXIT pressed; the hover stays drawn under it (no sub-state test).
        g.mouseMove(0x4aa, 0x28a);
        extrasClick(g, 0x4aa, 0x28a, 2);
        CHECK_EQ(m.sub, 5);
        g.updateFrame();
        CHECK(findDraw(g, "system/zms.bmp", {0x4aa, 0x28a, 0x25, 0x23, 0x4c4, 0, 0x25, 0x23}) != nullptr);
        CHECK(findDraw(g, "system/zms.bmp", {0x4aa, 0x28a, 0x25, 0x23, 0x4c4, 0x24, 0x25, 0x23}) != nullptr);
        // Item 4 is the comic (0x22).
        g.extras.menu.sub = 2;
        setEndingFlagByte(g, 1, 1);
        for (int k = 1; k <= 7; ++k) setEndingFlagByte(g, k, 1);
        g.interp().openedInGame = true;
        g.setState(0x1f);
        g.updateFrame();
        g.setState(states::Extras);
        g.updateFrame();  // the CG view goes; the menu comes back in sub-state 10
        CHECK_EQ(g.extras.menu.sub, 2);
        CHECK(!g.interp().openedInGame);
        CHECK_EQ(g.extras.menu.enable[3], 1);
        extrasClick(g, 0x303, 0xf8);
        CHECK_EQ(g.state(), 0x22);
    }
    // The fade-out (reached with the return flag set): Printemps over 1000 ms, the others over 1500.
    for (Volume v : {Volume::Printemps, Volume::Ete}) {
        Game g(extrasGame(v));
        g.setState(states::Extras);
        g.updateFrame();
        g.clock().advance(1000);
        g.updateFrame();
        g.extras.menu.sub = 5;
        g.interp().openedInGame = true;
        g.clock().advance(500);
        g.updateFrame();  // the pulse is over (t is the fade-in's end)
        CHECK_EQ(g.extras.menu.sub, 3);
        g.clock().advance(600);
        g.updateFrame();
        CHECK_EQ(g.overlays[10].alpha, (v == Volume::Printemps ? 102u : 153u));
        g.clock().advance(1000);
        g.updateFrame();
        CHECK_EQ(g.extras.menu.sub, 4);
        CHECK_EQ(g.overlays[10].alpha, 0u);
    }
    {
        // Ete and Automne: the all-CG item (3) counts the CG table's names against the seen flags.
        Game g(extrasGame(Volume::Automne));
        for (size_t i : {0u, 1u, 10u}) g.setConfigByte(0x15f + i, 1);
        g.setState(states::Extras);
        g.updateFrame();
        CHECK_EQ(g.extras.menu.enable[2], 1);
        CHECK_EQ(g.extras.menu.enable[4], 0);
    }
}

void testExtrasCgView() {
    // Hiver FUN_10035590 (setup), FUN_10035870 (grid), FUN_100360c0 (show), FUN_10036680 (viewing),
    // FUN_100367b0 (close), FUN_10035130 (draw).
    Game g(extrasGame(Volume::Hiver));
    g.setConfigByte(0x160 + 0, 1);   // page 1 cell 1 variant 0: background folder
    g.setConfigByte(0x160 + 1, 2);   // variant 1: foreground folder
    g.setConfigByte(0x160 + 10, 1);  // cell 2
    g.setConfigByte(0x160 + 100 + 30, 1);  // page 2 cell 4
    g.overlays[10].present = true;
    g.setState(0x1f);
    g.updateFrame();
    CgView& c = g.extras.cg;
    CHECK(c.exists);
    CHECK_EQ(c.sub, 1);
    CHECK_EQ(c.page, 1);
    CHECK_EQ(g.overlays[11].image, std::string("system/zcb.bmp"));
    CHECK_EQ(c.thumbs.image, std::string("system/zct01m.bmp"));
    CHECK_EQ(c.thumbsLit.image, std::string("system/zct01c.bmp"));
    CHECK((c.cellSeen == std::array<uint8_t, 10>{1, 1, 0, 0, 0, 0, 0, 0, 0, 0}));
    CHECK(c.variantSeen[0] && c.variantSeen[1] && c.variantSeen[10] && !c.variantSeen[2]);
    CHECK_EQ(c.cells[6].left, 0x4e + 0xe7);
    CHECK_EQ(c.cells[6].top, 0x9e + 0xb4);
    CHECK_EQ(c.pages[4].left, 0x456 + 100);
    CHECK_EQ(c.pages[5].right, 0);
    CHECK_EQ(c.digits[3].x, 75);
    g.clock().advance(1499);
    g.updateFrame();
    CHECK_EQ(g.overlays[11].alpha, 254u);
    g.clock().advance(1);
    g.updateFrame();
    CHECK_EQ(c.sub, 2);
    CHECK(!g.overlays[10].visible);
    g.updateFrame();
    // The base, 7 placeholders (the page's count), 2 seen thumbnails, the page digit.
    CHECK_EQ(g.frame().ops.size(), 11u);
    CHECK_EQ(drawsOf(g, "system/zcp.bmp"), 8u);
    CHECK(findDraw(g, "system/zct01m.bmp", {0x4e + 0xe7, 0x9e, 200, 0x78, 200, 0, 200, 0x78}) != nullptr);
    CHECK(findDraw(g, "system/zcp.bmp", {0x456, 0x257, 0x14, 0x14, 0, 0x8c, 0x14, 0x14}) != nullptr);
    // Cell 8 is past the page's 7.
    g.mouseMove(0x4e + 2 * 0xe7, 0x9e + 0xb4);
    g.updateFrame();
    CHECK_EQ(c.cellHover, 0);
    g.mouseMove(0x4e, 0x9e);
    g.updateFrame();
    CHECK_EQ(c.cellHover, 1);
    g.updateFrame();
    CHECK(findDraw(g, "system/zct01c.bmp", {0x4e, 0x9e, 200, 0x78, 0, 0, 200, 0x78}) != nullptr);
    // A seen cell: its variants one click at a time.
    extrasClick(g, 0x4e, 0x9e);
    CHECK_EQ(c.sub, 10);
    CHECK_EQ(c.variant, 0);
    g.updateFrame();
    CHECK_EQ(c.sub, 11);
    CHECK_EQ(c.picture.image, std::string("zqbg/zqcg_a.bmp"));
    CHECK_EQ(c.pictureWidth, 1400);
    CHECK_EQ(c.scrollMode, 1);
    CHECK_EQ(c.variant, 1);
    CHECK(c.black.exists && c.black.filled && c.black.fillColour == 0xff000000u);
    CHECK(g.transition.active);
    g.updateFrame();  // drawn before the wait sets 255: the ctor's 0
    const DrawOp* pic = findDraw(g, "zqbg/zqcg_a.bmp", {0, 60, 1280, 600, 0, 0, 1280, 600});
    CHECK(pic != nullptr);
    if (pic) CHECK_EQ(pic->alpha, 0u);
    CHECK_EQ(c.pictureAlpha, 255);
    g.clock().advance(501);
    g.updateFrame();
    g.updateFrame();
    CHECK_EQ(c.sub, 12);
    g.mouseWheel(-120);
    g.updateFrame();
    CHECK_EQ(c.scroll, 12);
    for (int i = 0; i < 20; ++i) g.updateFrame();  // the latched wheel goes on until the 300 ms clear
    CHECK_EQ(c.scroll, 120);
    g.clock().advance(301);
    g.updateFrame();
    CHECK_EQ(g.input().wheel, 0);
    g.updateFrame();
    CHECK(findDraw(g, "zqbg/zqcg_a.bmp", {0, 60, 1280, 600, 120, 0, 1280, 600}) != nullptr);
    extrasClick(g, 5, 5);
    CHECK_EQ(c.sub, 10);
    g.updateFrame();
    CHECK_EQ(c.picture.image, std::string("zqfg/zqcg_b.bmp"));
    CHECK_EQ(c.scrollMode, 2);
    CHECK_EQ(c.scroll, 0);
    g.endTransition();
    g.updateFrame();
    g.clock().advance(1);
    g.updateFrame();
    CHECK_EQ(c.sub, 12);
    CHECK(findDraw(g, "zqfg/zqcg_b.bmp", {0, 0, 1280, 720, 0, 0, 1280, 720}) != nullptr);
    CHECK_EQ(drawsOf(g, ""), 0u);
    // No variant left: the close over 500 ms, its alpha unclamped.
    extrasClick(g, 5, 5);
    g.updateFrame();
    CHECK_EQ(c.sub, 13);
    CHECK_EQ(c.cellHover, 0);
    g.clock().advance(250);
    g.updateFrame();
    CHECK_EQ(c.pictureAlpha, 128);
    g.clock().advance(260);
    g.updateFrame();
    CHECK_EQ(c.pictureAlpha, -5);
    CHECK_EQ(c.sub, 2);
    CHECK(!c.picture.exists);
    // Page 2; page 3 has no cells, so the hover keeps its value.
    g.mouseMove(0x456 + 25, 0x257);
    g.updateFrame();
    CHECK_EQ(c.pageHover, 2);
    extrasClick(g, 0x456 + 25, 0x257);
    CHECK_EQ(c.page, 2);
    CHECK_EQ(c.thumbs.image, std::string("system/zct02m.bmp"));
    CHECK((c.cellSeen == std::array<uint8_t, 10>{0, 0, 0, 1, 0, 0, 0, 0, 0, 0}));
    g.mouseMove(0x456 + 25, 0x257);
    g.updateFrame();
    CHECK_EQ(c.pageHover, 0);  // the current page
    g.mouseMove(0x4e + 3 * 0xe7, 0x9e);
    g.updateFrame();
    CHECK_EQ(c.cellHover, 4);
    extrasClick(g, 0x456 + 50, 0x257);  // the cell hover is 0 on that frame (the cursor is on the page button)
    CHECK_EQ(c.page, 3);
    CHECK_EQ(c.cellHover, 0);
    g.mouseMove(0x4e, 0x9e);
    g.updateFrame();
    CHECK_EQ(c.cellHover, 0);
    // The right click is EXIT: the pulse, then slot 10 shown and the fade-out, then back to the menu.
    extrasClick(g, 5, 5, 2);
    CHECK_EQ(c.sub, 5);
    CHECK_EQ(c.exitHover, 1);
    g.updateFrame();
    CHECK(findDraw(g, "system/zcp.bmp", {0x4aa, 0x28a, 0x25, 0x23, 0x78, 0xc6, 0x25, 0x23}) != nullptr);
    CHECK(findDraw(g, "system/zcp.bmp", {0x4aa, 0x28a, 0x25, 0x23, 0x78, 0xa2, 0x25, 0x23}) == nullptr);
    g.clock().advance(500);
    g.updateFrame();
    CHECK_EQ(c.sub, 3);
    CHECK(g.overlays[10].visible);
    g.clock().advance(1500);
    g.updateFrame();
    CHECK_EQ(c.sub, 4);
    g.updateFrame();
    CHECK_EQ(g.state(), states::Extras);
    CHECK(!g.overlays[11].present);
    CHECK(g.interp().openedInGame);
    g.updateFrame();
    CHECK(!g.extras.cg.exists);
    CHECK_EQ(g.extras.menu.sub, 2);  // sub-state 10 ran: no fade

    // Printemps: nine page rects (five set), the hovers drawn whatever the sub-state.
    Game p(extrasGame(Volume::Printemps));
    p.setState(0x1f);
    p.updateFrame();
    p.clock().advance(1500);
    p.updateFrame();
    p.mouseMove(0x4aa, 0x28a);
    extrasClick(p, 0x4aa, 0x28a);
    CHECK_EQ(p.extras.cg.sub, 5);
    p.updateFrame();
    CHECK(findDraw(p, "system/zcp.bmp", {0x4aa, 0x28a, 0x25, 0x23, 0x78, 0xa2, 0x25, 0x23}) != nullptr);
    CHECK(findDraw(p, "system/zcp.bmp", {0x4aa, 0x28a, 0x25, 0x23, 0x78, 0xc6, 0x25, 0x23}) != nullptr);
    // A centred picture over the black layer (Ete's cell 2 from the background folder).
    Game e(extrasGame(Volume::Ete));
    e.setConfigByte(0x15f + 10, 1);
    e.setState(0x1f);
    e.updateFrame();
    e.clock().advance(1500);
    e.updateFrame();
    e.mouseMove(0x4e + 0xe7, 0x9e);
    extrasClick(e, 0x4e + 0xe7, 0x9e);
    e.updateFrame();
    CHECK_EQ(e.extras.cg.picture.image, std::string("zqbg/zqcg_c.bmp"));
    CHECK_EQ(e.extras.cg.scrollMode, 0);
    e.updateFrame();
    CHECK(findDraw(e, "", {0, 0, 1280, 720, 0, 0, 1280, 720}) != nullptr);
    CHECK(findDraw(e, "zqbg/zqcg_c.bmp", {240, 110, 800, 500, 0, 0, 800, 500}) != nullptr);
}

void testExtrasComic() {
    // Hiver FUN_1003cc30 (setup), FUN_1003d750 (input), FUN_1003c9f0 (draw).
    Game g(extrasGame(Volume::Hiver));
    g.overlays[10].present = true;
    const uint8_t comicState = stateFor(Volume::Hiver, StateKind::Comic);
    CHECK_EQ(comicState, 0x24);
    g.setState(comicState);
    g.updateFrame();
    ComicView& v = g.extras.comic;
    CHECK(v.exists);
    CHECK_EQ(v.sub, 1);
    CHECK_EQ(g.overlays[11].image, std::string("system/zkb.bmp"));
    CHECK_EQ(v.titles[3].top, 0xd2 + 3 * 0x37);
    CHECK_EQ(v.buttons[2].left, 0x2ac);
    g.clock().advance(1500);
    g.updateFrame();
    CHECK_EQ(v.sub, 2);
    CHECK(!g.overlays[10].visible);
    // Back and next need a comic.
    g.mouseMove(0x2ac, 0x58);
    g.updateFrame();
    CHECK_EQ(v.button, 0);
    g.mouseMove(0x33, 0xd2 + 0x37);
    extrasClick(g, 0x33, 0xd2 + 0x37);
    CHECK_EQ(v.comic, 2);
    CHECK_EQ(v.panel, 0);
    CHECK_EQ(v.panels.image, std::string("system/zkp02.bmp"));
    g.updateFrame();
    CHECK_EQ(v.titleHover, 0);  // the comic shown
    CHECK(findDraw(g, "system/zks.bmp", {0x2b, 0xd2 + 0x37 - 8, 0xf4, 0x30, 0, 0x37, 0xf4, 0x30}) != nullptr);
    CHECK(findDraw(g, "system/zkp02.bmp", {0x140, 0x7c, 0x280, 0x168, 0, 0, 0x280, 0x168}) != nullptr);
    // Next three times and once more: panel 3, where next is off.
    for (int i = 0; i < 4; ++i) extrasClick(g, 0x2ac, 0x58);
    CHECK_EQ(v.panel, 3);
    g.updateFrame();
    CHECK_EQ(v.button, 0);
    CHECK(findDraw(g, "system/zkp02.bmp", {0x140, 0x7c, 0x280, 0x168, 0, 3 * 0x168, 0x280, 0x168}) != nullptr);
    g.mouseMove(0x222, 0x58);
    g.updateFrame();
    CHECK_EQ(v.button, 2);
    g.updateFrame();
    CHECK(findDraw(g, "system/zks.bmp", {0x221, 0x57, 0x36, 0x1c, 0, 0xa0, 0x36, 0x1c}) != nullptr);
    for (int i = 0; i < 4; ++i) extrasClick(g, 0x222, 0x58);
    CHECK_EQ(v.panel, 0);
    // The voice hotspots of comic 2 panel 0: the first plays its voice, no click sound.
    g.mouseMove(830, 184);
    g.updateFrame();
    CHECK_EQ(v.spot, 1);
    g.sound.stopSystemSe(g);
    extrasClick(g, 830, 184);
    CHECK(g.sound.voice().exists);
    CHECK(!g.sound.systemSeExists());
    CHECK_EQ(g.state(), comicState);
    g.mouseMove(939, 323);
    g.updateFrame();
    CHECK_EQ(v.spot, 1);
    g.mouseMove(940, 324);
    g.updateFrame();
    CHECK_EQ(v.spot, 0);
    // The second's name is NULL: the copy of its first bytes is an access violation, and the game ends.
    const size_t errors = g.diagnostics().errors.size();
    extrasClick(g, 340, 144);
    CHECK_EQ(g.diagnostics().errors.size(), errors + 1);
    CHECK(g.crashed());
    CHECK(!g.running());

    // RETURN TITLE: Hiver stamps the time, so the pulse runs its 500 ms.
    Game h(extrasGame(Volume::Hiver));
    h.setState(comicState);
    h.updateFrame();
    h.clock().advance(1500);
    h.updateFrame();
    h.clock().advance(600);
    extrasClick(h, 0x411, 0x28a);
    CHECK_EQ(h.extras.comic.sub, 5);
    h.updateFrame();
    CHECK_EQ(h.extras.comic.sub, 5);
    CHECK(findDraw(h, "system/zks.bmp", {0x411, 0x28a, 0x75, 0x21, 0x68, 0xc4, 0x75, 0x21}) != nullptr);
    h.clock().advance(500);
    h.updateFrame();
    CHECK_EQ(h.extras.comic.sub, 6);

    // Printemps: three titles, no hotspots; RETURN TITLE keeps the fade-in's time, so its pulse is over at once.
    Game p(extrasGame(Volume::Printemps));
    CHECK_EQ(stateFor(Volume::Printemps, StateKind::Comic), 0x22);
    p.setState(0x22);
    p.updateFrame();
    CHECK_EQ(p.extras.comic.titles[0].top, 0xed);
    CHECK_EQ(p.extras.comic.titles[3].top, 0);
    p.clock().advance(1500);
    p.updateFrame();
    p.clock().advance(600);
    p.mouseMove(0x411, 0x28a);
    extrasClick(p, 0x411, 0x28a);
    CHECK_EQ(p.extras.comic.sub, 5);
    p.updateFrame();
    CHECK(findDraw(p, "system/zks.bmp", {0x411, 0x28a, 0x75, 0x23, 0x68, 0xa0, 0x75, 0x23}) != nullptr);
    CHECK(findDraw(p, "system/zks.bmp", {0x411, 0x28a, 0x75, 0x23, 0x68, 0xc4, 0x75, 0x23}) != nullptr);
    CHECK_EQ(p.extras.comic.sub, 6);
    // Its title highlight is from one column.
    Game q(extrasGame(Volume::Printemps));
    q.setState(0x22);
    q.updateFrame();
    q.clock().advance(1500);
    q.updateFrame();
    q.mouseMove(0x33, 0xed + 2 * 0x37);
    q.updateFrame();
    q.updateFrame();
    CHECK(findDraw(q, "system/zks.bmp", {0x2b, 0xed + 2 * 0x37 - 8, 0xf4, 0x30, 0, 2 * 0x37, 0xf4, 0x30}) != nullptr);

    // Automne: the hotspots are tested with no comic too (its byte there is negative: none); the right click
    // stops the voice and is EXIT.
    Game a(extrasGame(Volume::Automne));
    a.setState(0x22);
    a.updateFrame();
    a.clock().advance(1500);
    a.updateFrame();
    a.mouseMove(650, 154);
    a.updateFrame();
    CHECK_EQ(a.extras.comic.spot, 0);
    CHECK(a.diagnostics().errors.empty());
    extrasClick(a, 0x33, 0xd2 + 0x37);
    CHECK_EQ(a.extras.comic.comic, 2);
    a.mouseMove(650, 154);
    a.updateFrame();
    CHECK_EQ(a.extras.comic.spot, 1);
    extrasClick(a, 650, 154);
    CHECK(a.sound.voice().exists);
    extrasClick(a, 5, 5, 2);
    CHECK(!a.sound.voice().exists);
    CHECK_EQ(a.extras.comic.sub, 5);
    CHECK_EQ(a.extras.comic.exitHover, 1);
}

void testExtrasQuirks() {
    // The viewing sub-state's 300 ms clear (sh FUN_10036680 1003669b..100366c8) runs before its click tests
    // (1003673a): on a scrolling picture a click on that frame is lost; the next one closes.
    {
        Game g(extrasGame(Volume::Hiver));
        g.setConfigByte(0x160 + 0, 1);  // page 1 cell 1 variant 0: 1400 x 600, scrolled sideways
        g.setState(0x1f);
        g.updateFrame();
        g.clock().advance(1500);
        g.updateFrame();
        CgView& c = g.extras.cg;
        g.mouseMove(0x4e, 0x9e);
        extrasClick(g, 0x4e, 0x9e);
        g.updateFrame();
        CHECK_EQ(c.sub, 11);
        g.endTransition();
        g.updateFrame();
        CHECK_EQ(c.sub, 12);
        g.clock().advance(301);
        extrasClick(g, 5, 5);
        CHECK_EQ(c.sub, 12);
        extrasClick(g, 5, 5);
        CHECK_EQ(c.sub, 10);
    }
    // Ete's comic: RETURN TITLE stamps the time (10034d1e); its hover, 0x75 x 0x21, is drawn up to sub-state 2 only
    // (draw FUN_10034560); the pressed picture (FUN_100350c0) replaces it.
    {
        Game e(extrasGame(Volume::Ete));
        e.setState(0x22);
        e.updateFrame();
        e.clock().advance(1500);
        e.updateFrame();
        e.clock().advance(600);
        e.mouseMove(0x411, 0x28a);
        e.updateFrame();
        e.updateFrame();
        CHECK(findDraw(e, "system/zks.bmp", {0x411, 0x28a, 0x75, 0x21, 0x68, 0xa0, 0x75, 0x21}) != nullptr);
        extrasClick(e, 0x411, 0x28a);
        CHECK_EQ(e.extras.comic.sub, 5);
        e.updateFrame();
        CHECK_EQ(e.extras.comic.sub, 5);
        CHECK(findDraw(e, "system/zks.bmp", {0x411, 0x28a, 0x75, 0x21, 0x68, 0xc4, 0x75, 0x21}) != nullptr);
        CHECK(findDraw(e, "system/zks.bmp", {0x411, 0x28a, 0x75, 0x21, 0x68, 0xa0, 0x75, 0x21}) == nullptr);
        e.clock().advance(500);
        e.updateFrame();
        CHECK_EQ(e.extras.comic.sub, 6);
    }
    // The CG view's hovers are drawn at the rects' top left (sh 1003535e.., 100353a5..).
    {
        Game g(extrasGame(Volume::Hiver));
        g.setState(0x1f);
        g.updateFrame();
        g.clock().advance(1500);
        g.updateFrame();
        g.extras.cg.exit = {0x400, 0x200, 0x440, 0x240};
        g.mouseMove(0x401, 0x201);
        g.updateFrame();
        g.updateFrame();
        CHECK(findDraw(g, "system/zcp.bmp", {0x400, 0x200, 0x25, 0x23, 0x78, 0xa2, 0x25, 0x23}) != nullptr);
    }
}

void testScreenExtras() {
    testExtrasMenu();
    testExtrasCgView();
    testExtrasComic();
    testExtrasQuirks();
}
// ===== extras end =====

// ===== views (screen_views.cpp) begin =====
// A made-up Script.dll for the views: madeUpPe's header plus a second section over 0x10060000..0x1007a000, where the
// views' made-up strings and tables are put at the addresses they read.
struct ViewsDll {
    Bytes pe;
    explicit ViewsDll(uint32_t timestamp) : pe(madeUpPe(timestamp)) {
        pe[0x86] = 2;
        const size_t sec = 0x98 + 0xe0 + 40;
        std::memcpy(&pe[sec], ".data", 5);
        nyan::writeLE32(&pe[sec + 8], 0x1a000);
        nyan::writeLE32(&pe[sec + 12], 0x60000);
        nyan::writeLE32(&pe[sec + 16], 0x1a000);
        nyan::writeLE32(&pe[sec + 20], 0x400);
        pe.resize(0x400 + 0x1a000, 0);
    }
    size_t at(uint32_t va) const { return 0x400 + (va - 0x10060000); }
    void ascii(uint32_t va, const std::string& s) { std::memcpy(&pe[at(va)], s.c_str(), s.size() + 1); }
    void wide(uint32_t va, const std::string& s) {
        for (size_t i = 0; i <= s.size(); ++i) {
            pe[at(va) + 2 * i] = static_cast<uint8_t>(i < s.size() ? s[i] : 0);
            pe[at(va) + 2 * i + 1] = 0;
        }
    }
    // A char* table: entry i (1..n) points to `prefix` + i, kept at strings + 0x10 * i.
    void table(uint32_t va, int n, uint32_t strings, const std::string& prefix, const std::string& suffix = "") {
        for (int i = 1; i <= n; ++i) {
            const uint32_t s = strings + 0x10u * static_cast<uint32_t>(i);
            char num[8];
            std::snprintf(num, sizeof num, "%02d", i);
            ascii(s, prefix + num + suffix);
            nyan::writeLE32(&pe[at(va + 4u * static_cast<uint32_t>(i))], s);
        }
    }
};

std::shared_ptr<GameFiles> viewsGame(const ViewsDll& dll, const std::vector<std::pair<std::string, Bytes>>& scripts) {
    std::vector<MadeUpEntry> entries;
    for (const auto& [name, bytes] : scripts) {
        Bytes stored = bytes;
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        entries.push_back({name, stored});
    }
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(
        std::map<std::string, Bytes>{{"script.iga", buildArchive(entries)}, {"plugin/Script.dll", dll.pe}}));
}

// One frame, then the clock moved on.
void viewFrame(Game& g, uint32_t ms = 0) {
    g.updateFrame();
    g.clock().advance(ms);
}
void viewClick(Game& g, int x, int y, uint32_t mk = 1) {
    g.mouseMove(x, y);
    g.mouseButtons(mk, x, y);
}
bool viewDrew(const Game& g, int32_t dx, int32_t dy, int32_t sx, int32_t sy) {
    for (const auto& op : g.frame().ops) {
        if (op.dx == dx && op.dy == dy && op.sx == sx && op.sy == sy) return true;
    }
    return false;
}
bool viewMissing(Game& g, const std::string& path) {
    return g.diagnostics().missingAssets.count(path) != 0;
}

void testScreenViews() {
    // Hiver's made-up names (the sound paths' "bgm/" etc. are left empty, so a sound's path is its name).
    ViewsDll sh(0x599f3338);
    sh.wide(0x1007076c, "zz/mu_base.png");
    sh.wide(0x10070798, "zz/mu_parts.png");
    sh.wide(0x10070810, "zz/vo_base.png");
    sh.wide(0x1007083c, "zz/vo_parts.png");
    sh.wide(0x100706ac, "zz/mv_base.png");
    sh.wide(0x100706d8, "zz/mv_parts.png");
    sh.wide(0x1006f194, "zz/mv1.mpg");
    sh.wide(0x1006f1cc, "zz/mv2.mpg");
    sh.wide(0x100705d4, "zz/en_base.png");
    sh.wide(0x10070604, "zz/en_parts.png");
    sh.wide(0x10070638, "zz/menu.png");
    sh.wide(0x10070480, "zz/tb1.png");
    sh.wide(0x10070420, "zz/tb2.png");
    sh.wide(0x10070450, "zz/tb3.png");
    sh.ascii(0x1006dd58, "zma");
    sh.ascii(0x1007050c, "zmb");
    sh.ascii(0x10070514, "zmc");
    sh.ascii(0x1006dd44, "zok");
    sh.ascii(0x1006dd4c, "zcn");
    sh.table(0x10078eb4, 24, 0x10079000, "zz_tune_");
    sh.table(0x10078e88, 9, 0x10079200, "zz_voice_");
    sh.table(0x10078f24, 8, 0x10079400, "zz_end_", ".s");

    // --- The music view (0x20) ---
    {
        Game g(viewsGame(sh, {}));
        g.fillOverlay(10, 4, 4, 0xff000000u, 0xff);  // the extras menu's base
        g.setState(0x20);
        viewFrame(g);  // the enter pass makes the object; the setup and the fade-in at 0 in the same frame
        MusicView& m = g.views.music;
        CHECK(m.exists);
        CHECK_EQ(m.sub, 1);
        CHECK_EQ(m.selected, 0x11);  // config + 0xd2 == 0
        CHECK_EQ(m.playing, 1);
        CHECK_EQ(g.overlays[11].image, std::string("zz/mu_base.png"));
        CHECK_EQ(m.parts.image, std::string("zz/mu_parts.png"));
        CHECK(m.tracks[5].l == 0x192 && m.tracks[5].t == 0xa5 && m.tracks[5].r == 0x276 && m.tracks[5].b == 0xc5);
        CHECK(m.tracks[23].l == 0x382 && m.tracks[23].t == 0x199);
        g.clock().advance(749);
        viewFrame(g);
        CHECK_EQ(m.fade, 127);  // 749 * 255 / 1500, truncated
        CHECK_EQ(g.overlays[11].alpha, 127);
        CHECK(g.overlays[10].visible);
        g.clock().advance(751);
        g.interp().openedInGame = true;
        viewFrame(g);
        CHECK_EQ(m.sub, 2);
        CHECK_EQ(g.overlays[11].alpha, 0xff);
        CHECK(!g.overlays[10].visible);
        CHECK(!g.interp().openedInGame);
        // A track: selected and played (bgm/<name>.ogg, here the bare name), no click sound.
        viewClick(g, 0x28a + 5, 0x68 + 5);
        viewFrame(g);
        CHECK_EQ(m.selected, 3);
        CHECK(viewMissing(g, "zz_tune_03"));
        CHECK(!viewMissing(g, "zok"));
        CHECK(g.sound.bgm().exists);
        viewFrame(g);
        CHECK_EQ(m.track, 0);  // the selected track does not light
        // Forward and back, with the wrap.
        viewClick(g, 0x2c0, 0x1d7);
        viewFrame(g);
        CHECK_EQ(m.selected, 4);
        CHECK(viewMissing(g, "zok"));
        CHECK(viewMissing(g, "zz_tune_04"));
        m.selected = 1;
        viewClick(g, 0x1e4, 0x1d7);
        viewFrame(g);
        CHECK_EQ(m.selected, 24);
        CHECK(viewMissing(g, "zz_tune_24"));
        // Stop, then the stopped play button lit from x 0x120.
        viewClick(g, 0x252, 0x1d7);
        viewFrame(g);
        CHECK_EQ(m.playing, 0);
        CHECK(!g.sound.bgm().exists);
        viewFrame(g);
        CHECK(viewDrew(g, 0x251, 0x1d6, 0x120, 0x21e));
        CHECK(viewDrew(g, 0x251, 0x1d6, 0x120, 0x1fa));
        CHECK(viewDrew(g, 0x382 - 9, 0x199 - 8, 3 * 0xf8, 5 * 0x3d));  // the selected track's light
        viewClick(g, 0x252, 0x1d7);
        viewFrame(g);
        CHECK_EQ(m.playing, 1);
        CHECK(g.sound.bgm().exists);
        // The right click: the exit button pressed, the flash, the menu BGM back, the fade-out, the extras menu.
        viewClick(g, 0, 0, 2);
        viewFrame(g);
        CHECK_EQ(m.sub, 5);
        CHECK_EQ(m.exit, 1);
        CHECK(viewMissing(g, "zcn"));
        g.clock().advance(84);
        viewFrame(g);
        CHECK_EQ(m.flash, 127);  // sin(30 degrees) * 255 = 127.49.., chopped
        CHECK(!viewMissing(g, "zma"));
        g.clock().advance(416);
        viewFrame(g);
        CHECK_EQ(m.sub, 3);
        CHECK(viewMissing(g, "zma"));
        CHECK(g.overlays[10].visible);
        g.clock().advance(1500);
        viewFrame(g);
        CHECK_EQ(m.sub, 4);
        CHECK_EQ(g.overlays[11].alpha, 0);
        viewFrame(g);
        CHECK_EQ(g.state(), states::Extras);
        CHECK(g.interp().openedInGame);
        CHECK(!g.overlays[11].present);
        CHECK(!m.exists);  // the exit pass of the same frame
    }
    {
        // The title button restamps t in Hiver; the title variant 2 selects nothing and plays the third menu BGM.
        Game g(viewsGame(sh, {}));
        g.setConfigByte(0xd2, 2);
        g.setState(0x20);
        viewFrame(g, 1500);
        viewFrame(g, 1000);
        MusicView& m = g.views.music;
        CHECK_EQ(m.selected, 0);
        viewClick(g, 0x252, 0x1d7);  // play / stop: playing, so it stops
        viewFrame(g);
        viewClick(g, 0x252, 0x1d7);
        viewFrame(g);
        CHECK(viewMissing(g, "zmc"));
        viewClick(g, 0x412, 0x28b);
        viewFrame(g);
        CHECK_EQ(m.sub, 5);
        CHECK_EQ(m.t, g.now());
    }

    // --- The voice view (0x21) ---
    {
        Game g(viewsGame(sh, {}));
        g.setState(0x21);
        viewFrame(g, 1500);
        VoiceView& o = g.views.voice;
        CHECK(o.chars[4].l == 0x50 && o.chars[4].t == 0x154 && o.chars[4].r == 0x114 && o.chars[4].b == 0x1c8);
        CHECK(o.chars[3].l == 0xc4 + 3 * 0xe7 && o.chars[3].t == 0xa0);
        viewFrame(g);
        CHECK_EQ(o.sub, 2);
        viewClick(g, 0x50 + 0xe7 + 2, 0x155);  // the sixth character
        viewFrame(g);
        CHECK_EQ(o.played, 6);
        CHECK(viewMissing(g, "zz_voice_06"));
        CHECK(g.sound.voiceObjectExists());
        CHECK_EQ(g.sound.voice().volume, static_cast<uint32_t>(g.configDword(0x14)));
        viewFrame(g);
        CHECK(viewDrew(g, 0x50 + 0xe7 + 0x4c, 0x154 + 0x20, 0x186, 0x118));  // the played mark
        CHECK(viewDrew(g, 0x50 + 0xe7 - 10, 0x154 - 10, 0xda, 0x8a));       // the lit character
        viewClick(g, 0, 0, 2);
        viewFrame(g, 500);
        viewFrame(g, 1500);
        CHECK_EQ(o.sub, 3);
        viewFrame(g);
        CHECK_EQ(o.sub, 4);
        CHECK(!g.sound.voiceObjectExists());  // Hiver frees it at the fade-out's end
    }

    // --- Hiver's movie view (0x22) ---
    {
        Game g(viewsGame(sh, {}));
        g.setState(0x22);
        viewFrame(g, 1500);
        viewFrame(g);
        MovieView& o = g.views.movie;
        MovieState& mv = g.misc.viewMovie;
        CHECK_EQ(o.sub, 2);
        CHECK(mv.exists);
        g.sound.playBgm(g, "zz_bg", true);
        viewClick(g, 0x37e + 1, 0x124);
        viewFrame(g);
        CHECK_EQ(o.sub, 10);
        CHECK_EQ(o.hover, 2);
        CHECK(g.sound.bgm().fadeOut);
        CHECK_EQ(g.sound.bgm().fadeDuration, 2000u);
        CHECK(o.blackLayer.exists && o.blackLayer.fillColour == 0xff000000u);
        g.clock().advance(1000);
        viewFrame(g);
        CHECK_EQ(o.black, 127);
        g.clock().advance(1000);
        viewFrame(g);
        CHECK_EQ(o.sub, 0xb);
        CHECK(!g.sound.bgm().exists);
        CHECK(mv.layer.exists && !mv.shown);
        CHECK_EQ(mv.layer.image, std::string("zz/mv2.mpg"));
        CHECK(viewMissing(g, "zz/mv2.mpg"));
        viewFrame(g);
        CHECK_EQ(o.sub, 0xc);
        CHECK(mv.playing && mv.shown);
        viewClick(g, 10, 10);  // a left click does not skip
        viewFrame(g);
        bool movieDrawn = false;
        for (const auto& op : g.frame().ops) movieDrawn |= op.source.kind == LayerSource::Kind::Movie;
        CHECK(movieDrawn);
        CHECK_EQ(o.sub, 0xc);
        g.misc.movieFinished(g);
        viewFrame(g);
        CHECK_EQ(o.sub, 0xd);
        CHECK(!mv.layer.exists && !mv.playing);
        CHECK(g.transition.active);
        for (int i = 0; i < 20 && o.sub == 0xd; ++i) viewFrame(g, 100);
        CHECK_EQ(o.sub, 0xe);
        CHECK(viewMissing(g, "zma"));  // the menu BGM by config + 0xd2
        g.clock().advance(1000);
        viewFrame(g);
        CHECK_EQ(o.sub, 2);
        CHECK_EQ(o.hover, 0);
        CHECK(!o.blackLayer.exists);
        g.setState(states::Extras);
        viewFrame(g);
        CHECK(!o.exists && !mv.exists);
    }

    // --- The ending view (0x23) and the replay ---
    {
        Game g(viewsGame(sh, {{"zz_end_03.s", Bytes{0x5a, 0x04, 0, 0}}}));
        setEndingFlagByte(g, 1, 1);
        setEndingFlagByte(g, 3, 1);
        g.fillOverlay(3, 4, 4, 0xff000000u, 0xff);
        g.setState(0x23);
        viewFrame(g);
        EndingView& e = g.views.ending;
        CHECK_EQ(e.sub, 1);
        CHECK(e.items[2].l == 0x175 && e.items[2].t == 0x152 && e.items[2].r == 0x259 && e.items[2].b == 0x172);
        CHECK(e.items[5].l == 0x175 + 0x132 && e.items[5].t == 0xd8 + 0x3d);
        CHECK_EQ(e.titleRect.t, 0x289);
        const uint32_t opened = e.t;
        g.clock().advance(1500);
        viewFrame(g);
        CHECK_EQ(e.sub, 2);
        CHECK_EQ(e.t, opened);  // the fade-in's end does not restamp
        // A locked ending: no glow, no click.
        viewClick(g, e.items[1].l + 1, e.items[1].t + 1);
        viewFrame(g);
        CHECK_EQ(e.hover, 2);
        CHECK_EQ(e.sub, 2);
        viewFrame(g);
        CHECK(viewDrew(g, 0x175 - 8, 0xd8 - 8, 0, 0));        // ending 1's label
        CHECK(viewDrew(g, 0x175 - 8, 0x152 - 8, 0, 0x60));    // ending 3's label
        CHECK(!viewDrew(g, 0x175 - 8, 0x115 - 8, 0, 0x30));   // ending 2 is locked
        CHECK(!viewDrew(g, 0x175 - 8, 0x115 - 8, 0x1ea, 0x30));
        g.mouseMove(e.items[2].l + 1, e.items[2].t + 1);
        viewFrame(g);
        viewFrame(g);
        CHECK(viewDrew(g, 0x175 - 8, 0x152 - 8, 0x1ea, 0x60));  // ending 3 glows
        viewClick(g, e.items[2].l + 1, e.items[2].t + 1);
        viewFrame(g);
        CHECK_EQ(e.sub, 10);
        CHECK_EQ(g.interp().replay, 1);
        CHECK(!g.overlays[3].present);
        CHECK(g.transition.active);
        for (int i = 0; i < 30 && g.state() == 0x23; ++i) viewFrame(g, 100);
        CHECK_EQ(g.state(), states::Run);
        CHECK_EQ(g.interp().scriptName, std::string("zz_end_03.s"));
        CHECK_EQ(g.interp().replay, 1);
        CHECK_EQ(g.viewFlag1, 1);
        CHECK(!g.overlays[11].present);
        CHECK(!e.exists);
    }
    {
        // Back from a replay (op 01 or the exit menu): slot 10 made again and hidden, the black over the view fades
        // out over 1000 ms, then slot 0 and the menu BGM by the title variant.
        Game g(viewsGame(sh, {}));
        g.setConfigByte(0xd2, 1);
        g.viewFlag2 = 1;
        g.makeFadeLayer();
        g.setState(0x23);
        viewFrame(g);
        EndingView& e = g.views.ending;
        CHECK_EQ(e.sub, 0x14);
        CHECK_EQ(g.overlays[10].image, std::string("zz/menu.png"));
        CHECK(!g.overlays[10].visible);
        CHECK_EQ(g.overlays[10].alpha, 0xff);
        g.clock().advance(500);
        viewFrame(g);
        CHECK_EQ(g.fadeLayer.alpha, 0xff - 127);
        CHECK_EQ(g.overlays[11].alpha, 0xff);
        g.clock().advance(503);
        viewFrame(g);
        CHECK_EQ(e.sub, 0x14);  // 1003 * 255 / 1000 = 255 keeps it going
        g.clock().advance(1);
        viewFrame(g);
        CHECK_EQ(e.sub, 2);
        CHECK(!g.fadeLayer.present);
        CHECK_EQ(g.viewFlag2, 0);
        CHECK_EQ(g.overlays[0].image, std::string("zz/tb2.png"));
        CHECK(!g.overlays[0].visible);
        CHECK(viewMissing(g, "zmb"));
    }
    {
        // Sub-state 7 alone (sh FUN_10037f70; no path reaches it): slots 10..13 cleared, view flag 1, I+0x27b8 and
        // I+0x1b0 = 1, the title state, the object freed by the exit pass of the same frame.
        Game g(viewsGame(sh, {}));
        g.setState(0x23);
        viewFrame(g, 1500);
        viewFrame(g);
        EndingView& e = g.views.ending;
        CHECK_EQ(e.sub, 2);
        for (size_t s : {size_t{10}, size_t{12}, size_t{13}}) g.fillOverlay(s, 4, 4, 0xff000000u, 0xff);
        g.interp().openedInGame = false;
        g.interp().replay = 0;
        g.viewFlag1 = 0;
        e.sub = 7;
        viewFrame(g);
        CHECK_EQ(g.state(), states::Title);
        for (size_t s : {size_t{10}, size_t{11}, size_t{12}, size_t{13}}) CHECK(!g.overlays[s].present);
        CHECK_EQ(g.viewFlag1, 1);
        CHECK(g.interp().openedInGame);
        CHECK_EQ(g.interp().replay, 1);
        CHECK(!e.exists);
    }

    // --- Ete: ten endings in columns of five, the replay mode set only when the script starts ---
    {
        ViewsDll se(0x55129944);
        se.table(0x10071d80, 10, 0x10061400, "zz_end_", ".s");
        Game g(viewsGame(se, {{"zz_end_08.s", Bytes{0x5a, 0x04, 0, 0}}}));
        setEndingFlagByte(g, 8, 1);
        g.setState(0x23);
        viewFrame(g, 1500);
        viewFrame(g);
        EndingView& e = g.views.ending;
        CHECK(e.items[7].l == 0x16d + 0x132 && e.items[7].t == 0xd0 + 2 * 0x3d && e.items[7].r == 0x261 + 0x132);
        CHECK_EQ(e.titleRect.t, 0x28a);
        viewFrame(g);
        CHECK(viewDrew(g, 0x16d + 0x132, 0xd0 + 2 * 0x3d, 0xf4, 0x60));  // no offset; column 1, row 2
        viewClick(g, e.items[7].l + 1, e.items[7].t + 1);
        viewFrame(g);
        CHECK_EQ(e.sub, 10);
        CHECK_EQ(g.interp().replay, 0);
        for (int i = 0; i < 30 && g.state() == 0x23; ++i) viewFrame(g, 100);
        CHECK_EQ(g.interp().scriptName, std::string("zz_end_08.s"));
        CHECK_EQ(g.interp().replay, 1);
    }

    // --- Printemps: no movie view, a display-only ending list, the title button without the restamp ---
    {
        ViewsDll sp(0x53362fbc);
        Game g(viewsGame(sp, {}));
        g.setState(0x22);  // the comic's state in Printemps
        viewFrame(g);
        CHECK(!g.views.movie.exists);
        g.setState(0x23);
        setEndingFlagByte(g, 5, 1);
        viewFrame(g);
        EndingView& e = g.views.ending;
        CHECK(e.items[4].l == 0x16d + 0x132 && e.items[4].t == 0xd0 && e.items[4].r == 0xf4 && e.items[4].b == 0x30);
        viewFrame(g, 1500);
        viewFrame(g);
        CHECK_EQ(e.sub, 2);
        CHECK_EQ(e.t, g.now());  // sp's fade-in restamps
        viewClick(g, e.items[4].l + 1, e.items[4].t + 1);
        viewFrame(g);
        CHECK_EQ(e.hover, 0);
        CHECK_EQ(e.sub, 2);
        viewFrame(g);
        CHECK(viewDrew(g, 0x16d + 0x132, 0xd0, 0xf4, 0));
        g.clock().advance(600);
        viewClick(g, 0x412, 0x28b);
        viewFrame(g);
        CHECK_EQ(e.sub, 5);
        viewFrame(g);
        CHECK_EQ(e.sub, 6);  // 600 ms after the fade-in's end: the flash is already over
        // The music view: 19 tracks from y 0x8c; the system SE freed on the way back to the extras menu.
        g.setState(0x20);
        viewFrame(g, 1500);
        viewFrame(g);
        MusicView& m = g.views.music;
        CHECK_EQ(m.selected, 0x10);
        CHECK(m.tracks[18].l == 0x9a + 2 * 0xf8 && m.tracks[18].t == 0x8c + 4 * 0x3d);
        m.selected = 1;
        viewClick(g, 0x1e4, 0x1d7);
        viewFrame(g);
        CHECK_EQ(m.selected, 19);
        CHECK(g.sound.systemSeExists());
        viewClick(g, 0x4ab, 0x28b);
        viewFrame(g, 500);
        viewFrame(g, 1500);
        viewFrame(g);
        CHECK_EQ(m.sub, 4);
        CHECK(g.sound.systemSeExists());
        viewFrame(g);
        CHECK(!g.sound.systemSeExists());
        CHECK_EQ(g.state(), states::Extras);
    }

    // --- Automne / Ete voice views: two rows of four; Automne frees the voice at the fade-out's end, Ete does not ---
    for (const uint32_t stamp : {0x57271576u, 0x55129944u}) {
        ViewsDll dll(stamp);
        Game g(viewsGame(dll, {}));
        g.setState(0x21);
        viewFrame(g, 1500);
        viewFrame(g);
        VoiceView& o = g.views.voice;
        CHECK(o.chars[5].l == 0xc2 + 0xe7 && o.chars[5].t == 0x9e + 0xb4 && o.chars[5].r == 0x18a + 0xe7);
        viewClick(g, o.chars[5].l + 1, o.chars[5].t + 1);
        viewFrame(g);
        CHECK_EQ(o.played, 6);
        viewFrame(g);
        CHECK(viewDrew(g, o.chars[5].l + 0x4c, o.chars[5].t + 0x20, 0xaa, 0x118));
        CHECK(viewDrew(g, o.chars[5].l - 9, o.chars[5].t - 9, 0xda, 0x8a));
        viewClick(g, 0, 0, 2);
        viewFrame(g, 500);
        viewFrame(g, 1500);
        viewFrame(g);
        CHECK_EQ(o.sub, 4);
        CHECK_EQ(g.sound.voiceObjectExists(), stamp == 0x55129944u);
        viewFrame(g);
        CHECK(!g.sound.voiceObjectExists());  // the dtor
    }
}
// ===== views end =====

// ===== Step 6 Partial sweep: each group's agent adds its helpers and checks only between its own two lines. =====

// ===== partial-scene (ops_scene.cpp) begin =====
// The scene part's ops 14, 48, 50, 51, 81, 83 and af on made-up scripts and pictures (ops_scene.cpp; the
// addresses are Hiver's Script.dll).

// A made-up game of the volume `stamp` names: the scripts, a 40 x 30 picture zq.bmp in bgimage and a 24 x 16 one
// zr.bmp in fgimage, its saves in memory.
std::unique_ptr<Game> psGame(const std::vector<std::pair<std::string, Bytes>>& scripts, uint32_t stamp = 0x599f3338) {
    std::vector<MadeUpEntry> entries;
    for (const auto& [name, bytes] : scripts) {
        Bytes stored = bytes;
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        entries.push_back({name, stored});
    }
    auto files = std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive(entries)},
        {"bgimage.iga", buildArchive({{"zq.bmp", madeUpBmp(40, 30, 24, true)}})},
        {"fgimage.iga", buildArchive({{"zr.bmp", madeUpBmp(24, 16, 24, true)}})},
        {"plugin/Script.dll", madeUpPe(stamp)}}));
    auto g = std::make_unique<Game>(files);
    g->setSaveStore(std::make_shared<MemorySaveStore>());
    return g;
}

// An instruction with header `head` (byte 1 set to its size) and a name in an 8-byte field (byte 3).
Bytes psNamed(Bytes head, const std::string& name) {
    head[1] = static_cast<uint8_t>(head.size());
    head[3] = 8;
    Bytes text(name.begin(), name.end());
    text.resize(8, 0);
    head.insert(head.end(), text.begin(), text.end());
    return head;
}

void psAdd(Bytes& s, const Bytes& b) { s.insert(s.end(), b.begin(), b.end()); }

// Op 50's 12 bytes: type, repeat, amplitude (s16), period.
Bytes psShake(uint8_t type, uint8_t repeat, int16_t amplitude, uint32_t period) {
    Bytes b = {0x50, 0x0c, type, repeat, static_cast<uint8_t>(amplitude), static_cast<uint8_t>(amplitude >> 8), 0, 0};
    put32le(b, period);
    return b;
}

Bytes psWait() { return {0x0e, 0x08, 0x00, 0x00, 0xa0, 0x86, 0x01, 0x00}; }  // op 0e, 100000 ms
Bytes psHalt() { return {0x5a, 0x04, 0x00, 0x00}; }
Bytes psEndFastForward() { return {0xba, 0x04, 0x00, 0x00}; }

// Runs frames, the clock ticking, while the state is `state` (at most `limit`); returns how many.
int psRunWhile(Game& g, uint8_t state, int limit = 200) {
    int n = 0;
    while (g.state() == state && n < limit) {
        g.clock().tick();
        g.updateFrame();
        ++n;
    }
    return n;
}

void testPartialSceneShow() {
    // Op 10 zq.bmp, op 12 slot 3 zr.bmp, op 13 slot 3 unscaled at (200, 100), op 14 over 100 ms, op 48 slot 3.
    Bytes s = psNamed({0x10, 0, 0, 0}, "zq.bmp");
    psAdd(s, psNamed({0x12, 0, 3, 0}, "zr.bmp"));
    psAdd(s, {0x13, 0x08, 0x03, 0x00, 0xc8, 0x00, 0x64, 0x00});
    psAdd(s, {0x14, 0x08, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00});
    psAdd(s, {0x48, 0x04, 0x03, 0x00});
    psAdd(s, psHalt());
    // Op 12 slot 2 zr.bmp, op 13 slot 2 scale 50 at (300, 40), op 14 (normal), op 14 (fast-forward), op ba.
    Bytes t = psNamed({0x12, 0, 2, 0}, "zr.bmp");
    psAdd(t, {0x13, 0x08, 0x02, 0x32, 0x2c, 0x01, 0x28, 0x00});
    psAdd(t, {0x14, 0x08, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00});
    psAdd(t, {0x14, 0x08, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00});
    psAdd(t, psEndFastForward());
    psAdd(t, psHalt());
    auto g = psGame({{"zs.s", s}, {"zt.s", t}});
    g->startScript("zs.s");
    for (int i = 0; i < 4; ++i) g->updateFrame();
    CHECK_EQ(g->state(), states::SceneChange);  // op 14: I+0x21f8, then state 4 (10020664..1002066a)
    CHECK_EQ(g->scene.transitionDuration, 100u);
    CHECK(!g->scene.backgroundLayer.exists);
    g->updateFrame();  // state 4's phases 0..2 in one call: built hidden, the cross-fade begun, shown
    CHECK_EQ(g->scene.phase, 3);
    CHECK(g->scene.backgroundLayer.visible);
    CHECK_EQ(g->scene.backgroundLayer.width, 40);
    CHECK(g->scene.slots[3].visible);
    const SlotRect& r3 = g->scene.rect[3];
    CHECK(r3.x == 188 && r3.y == 100 && r3.w == 24 && r3.h == 16 && r3.sx == 0 && r3.sw == 24 && r3.sh == 16);
    CHECK(g->transition.active);
    CHECK(g->transition.started);  // the frame's end took the snapshot
    g->updateFrame();              // the scene draw: the background at (0, 0), then the idle slot at its rectangle
    {
        const auto& ops = g->frame().ops;
        CHECK_EQ(ops.size(), 2u);
        if (ops.size() == 2u) {
            CHECK(ops[0].source.path == "bgimage/zq.bmp");
            CHECK(sameRects(ops[0], {0, 0, 40, 30, 0, 0, 40, 30}));
            CHECK(ops[1].source.path == "fgimage/zr.bmp");
            CHECK(sameRects(ops[1], {188, 100, 24, 16, 0, 0, 24, 16}));
            CHECK_EQ(ops[1].alpha, 0xff);
        }
        CHECK(g->frame().transition);
    }
    psRunWhile(*g, states::SceneChange);  // WaitTransition, then state 2
    CHECK_EQ(g->state(), states::Run);
    CHECK_EQ(g->scene.phase, 0);
    // Op 48: the slot's tween bytes and values, rectangle, alphas, name and layer, at once (100213f0..100214c2).
    g->anim.tween[3].armed = 1;
    g->anim.tween[3].loop = 5;
    g->anim.tween[3].a1 = 9;
    g->updateFrame();
    CHECK(g->scene.slotName[3].empty());
    CHECK(!g->scene.slots[3].exists);
    CHECK(g->scene.rect[3].x == 0 && g->scene.rect[3].w == 0 && g->scene.rect[3].sw == 0);
    CHECK(g->anim.tween[3].armed == 0 && g->anim.tween[3].loop == 0 && g->anim.tween[3].a1 == 0);
    CHECK_EQ(g->scene.slotX[3], 200);  // op 13's placement stays
    g->updateFrame();                  // the draw skips a slot without a layer (10023e80..10023e88)
    CHECK_EQ(g->frame().ops.size(), 1u);
    CHECK_EQ(g->state(), states::Halt);

    // Op 14 under fast-forward: the slot layers and the extra layer go, the named slots get a zero-size
    // rectangle at their x / y (100203b8..10020651); no load, no cross-fade, and the script runs on.
    g->startScript("zt.s");
    for (int i = 0; i < 3; ++i) g->updateFrame();
    psRunWhile(*g, states::SceneChange);
    CHECK(g->scene.slots[2].exists);
    CHECK(g->scene.rect[2].x == 300 - 6 && g->scene.rect[2].w == 12 && g->scene.rect[2].sw == 24);  // 50 %
    createLayer(g->scene.extra, 8, 8);
    g->interp().fastForward = true;
    g->updateFrame();  // op 14 and op ba in one step
    CHECK(!g->interp().fastForward);
    CHECK_EQ(g->state(), states::Run);
    CHECK(!g->scene.slots[2].exists);
    CHECK(!g->scene.extra.exists);
    const SlotRect& r2 = g->scene.rect[2];
    CHECK(r2.x == 300 && r2.y == 40 && r2.w == 0 && r2.h == 0 && r2.sw == 0 && r2.sh == 0);
    CHECK(g->scene.backgroundLayer.exists);  // not touched
    CHECK(!g->transition.active);
    CHECK(g->diagnostics().errors.empty());
}

void testPartialSceneShake() {
    // The same code in all four (op_50.md); Hiver and Printemps here.
    for (uint32_t stamp : {0x599f3338u, 0x53362fbcu}) {
        auto shakeThenWait = [](Bytes b) {
            psAdd(b, psWait());
            return b;
        };
        Bytes stop = {0x51, 0x05, 0x00, 0x00, 0x07};
        psAdd(stop, psHalt());
        Bytes ff = psShake(0, 1, 5, 100);
        psAdd(ff, {0x51, 0x05, 0x00, 0x00, 0x09});
        psAdd(ff, psEndFastForward());
        psAdd(ff, psHalt());
        auto g = psGame({{"za.s", shakeThenWait(psShake(0, 1, 12, 360))},
                         {"zb.s", stop},
                         {"zc.s", shakeThenWait(psShake(0, 0, 12, 360))},
                         {"zd.s", shakeThenWait(psShake(6, 0, 100, 100))},
                         {"ze.s", shakeThenWait(psShake(7, 1, 100, 0))},
                         {"zf.s", ff},
                         {"zg.s", shakeThenWait(psShake(0, 1, 12, 0))},
                         {"zh.s", shakeThenWait(psShake(3, 1, 12, 360))}},
                        stamp);
        SceneState& s = g->scene;
        // A background, the CG, idle slot 1 and the flash, as made-up fills.
        createLayer(s.backgroundLayer, 0x500, 0x2d0);
        fillLayer(s.backgroundLayer, 0xff102030u);
        createLayer(s.cgLayer, 0x500, 0x2d0);
        fillLayer(s.cgLayer, 0xff203040u);
        s.cgShown = 1;
        s.cgAlpha = 0xff;
        createLayer(s.slots[1], 40, 30);
        fillLayer(s.slots[1], 0xff304050u);
        s.rect[1] = SlotRect{100, 50, 40, 30, 0, 0, 40, 30};
        createLayer(s.flash, 0x80, 0x2d0);
        fillLayer(s.flash, 0xffffffffu);
        s.flashOn = 1;
        s.flashAlpha = 0x40;

        g->startScript("za.s");
        g->updateFrame();  // op 50
        CHECK_EQ(s.shakeType, 0);
        CHECK_EQ(s.shakeRepeat, 1);
        CHECK_EQ(s.shakeAmplitude, 12);
        CHECK_EQ(s.shakePeriod, 360u);
        CHECK_EQ(s.shakeActive, 1);
        CHECK_EQ(s.shakeStart.value(), g->now());
        CHECK_EQ(s.shakeCounter, 0);
        // d = trunc(sin(ph * pi / 180) * 12), ph = elapsed * 360 / 360: the CRT's sine (30 and 150 give
        // 5.999.., so 5; 210 and 330 give -6.000..).
        const std::pair<uint32_t, int16_t> steps[] = {{0, 0},    {30, 5},    {90, 12},   {150, 5},
                                                      {210, -6}, {270, -12}, {330, -6},  {359, 0}};
        for (const auto& [elapsed, d] : steps) {
            s.shakeStart = g->now() - elapsed;
            g->updateFrame();
            CHECK_EQ(s.shakeOffset, d);
            const auto& ops = g->frame().ops;
            CHECK_EQ(ops.size(), 4u);
            if (ops.size() != 4u) continue;
            // The background at (-d, d) (10023db7..10023dc3), the CG unshaken (10023dcc..10023e21), the idle slot
            // at (x - d, y + d) (10023ef6..10023f25), the flash last and unshaken (10024ffb..1002503f).
            CHECK(sameRects(ops[0], {-d, d, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0}));
            CHECK_EQ(ops[1].source.fill, 0xff203040u);
            CHECK(sameRects(ops[1], {0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0}));
            CHECK(sameRects(ops[2], {100 - d, 50 + d, 40, 30, 0, 0, 40, 30}));
            CHECK_EQ(ops[3].source.fill, 0xffffffffu);
            CHECK(sameRects(ops[3], {0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0}));
            CHECK_EQ(ops[3].alpha, 0x40);
        }
        // A whole period with the repeat byte set: the start moves to now, ph 0 (1002faca..1002fad6).
        s.shakeStart = g->now() - 360;
        g->updateFrame();
        CHECK_EQ(s.shakeStart.value(), g->now());
        CHECK_EQ(s.shakeOffset, 0);
        CHECK_EQ(s.shakeActive, 1);
        // Op 51: byte 4 to its global, the active byte and the type 0 (100219a5..100219ab); the next draw is unshaken.
        g->startScript("zb.s");
        s.shakeStart = g->now() - 90;
        g->updateFrame();
        CHECK_EQ(s.shakeOffset, 12);  // drawn before op 51 ran
        CHECK_EQ(s.shakeActive, 0);
        CHECK_EQ(s.shakeType, 0);
        CHECK_EQ(s.stopShakeByte, 7);
        g->updateFrame();
        CHECK_EQ(s.shakeOffset, 0);
        CHECK(!g->frame().ops.empty() && g->frame().ops[0].dx == 0);

        // Repeat 0: one period, then the active byte clears and d is 0 (1002fb31..1002fb3c).
        g->startScript("zc.s");
        g->updateFrame();
        s.shakeStart = g->now() - 360;
        g->updateFrame();
        CHECK_EQ(s.shakeActive, 0);
        CHECK_EQ(s.shakeOffset, 0);

        // Type 6: a half sine over P (the envelope), then a 4-degree-per-frame wobble that only op 51 ends.
        g->startScript("zd.s");
        g->updateFrame();
        CHECK_EQ(s.shakeCounter, 0);
        s.shakeStart = g->now() - 50;  // envelope trunc(sin(90) * 100) = 100; angle 4
        g->updateFrame();
        CHECK_EQ(s.shakeCounter, 4);
        CHECK_EQ(s.shakeOffset, 6);  // trunc(sin(4) * 100) = trunc(6.97..)
        s.shakeStart = g->now() - 1000;  // past P: the amplitude itself; angle 8
        g->updateFrame();
        CHECK_EQ(s.shakeOffset, 13);  // trunc(13.91..)
        CHECK_EQ(s.shakeActive, 1);   // the repeat byte is not read
        // Type 7 with P = 0: `now - start < P` is false, so no division (1002fb4f..1002fb51).
        g->startScript("ze.s");
        g->updateFrame();
        g->updateFrame();
        CHECK_EQ(s.shakeCounter, 4);
        CHECK_EQ(s.shakeOffset, 6);
        CHECK(g->diagnostics().errors.empty());

        // Types 2..5 keep a 1/2 counter nothing reads: type 3 starts it at 2 and a new period wraps it to 1.
        g->startScript("zh.s");
        g->updateFrame();
        CHECK_EQ(s.shakeCounter, 2);
        s.shakeStart = g->now() - 400;
        g->updateFrame();
        CHECK_EQ(s.shakeCounter, 1);

        // Under fast-forward ops 50 and 51 store nothing (op 51 only its byte; 100218b6, 1002198c).
        g->startScript("zf.s");
        g->interp().fastForward = true;
        g->updateFrame();
        CHECK_EQ(s.shakeType, 3);
        CHECK_EQ(s.shakeAmplitude, 12);
        CHECK_EQ(s.shakeActive, 1);
        CHECK_EQ(s.stopShakeByte, 9);
        // config + 0xd1: the fields are stored, the shake does not start (10021900).
        g->setConfigByte(0xd1, 1);
        s.shakeActive = 0;
        g->startScript("za.s");
        g->updateFrame();
        CHECK_EQ(s.shakeType, 0);
        CHECK_EQ(s.shakeAmplitude, 12);
        CHECK_EQ(s.shakeActive, 0);
        g->setConfigByte(0xd1, 0);
        CHECK(g->diagnostics().errors.empty());
        // Type 0 with P = 0: the DIV at 1002faae raises #DE on the next drawn frame; the process ends, and the
        // game closes (UpdateFrame returns 0 from then on).
        g->startScript("zg.s");
        CHECK(g->updateFrame());
        CHECK(!g->crashed());
        CHECK(!g->updateFrame());
        CHECK(g->crashed());
        CHECK(!g->running());
        CHECK(g->diagnostics().crash.find("1002faae") != std::string::npos);
        CHECK_EQ(g->diagnostics().errors.size(), 1u);
        CHECK(!g->updateFrame());
        CHECK_EQ(g->diagnostics().errors.size(), 1u);
    }
}

void testPartialSceneFlash() {
    // Op 83: colour 1 (red), count 2, 100 ms a half; then halt. The same code in all four (op_83.md).
    for (uint32_t stamp : {0x599f3338u, 0x57271576u}) {
        Bytes s = {0x83, 0x08, 0x01, 0x02, 0x64, 0x00, 0x00, 0x00};
        psAdd(s, psHalt());
        Bytes none = {0x83, 0x08, 0x04, 0x01, 0x64, 0x00, 0x00, 0x00};  // colour 4: no fill
        psAdd(none, psHalt());
        Bytes zero = {0x83, 0x08, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};  // 0 ms
        psAdd(zero, psHalt());
        Bytes ff = {0x83, 0x08, 0x00, 0x01, 0x64, 0x00, 0x00, 0x00};
        psAdd(ff, psEndFastForward());
        psAdd(ff, psHalt());
        auto g = psGame({{"za.s", s}, {"zb.s", none}, {"zc.s", zero}, {"zd.s", ff}}, stamp);
        SceneState& sc = g->scene;
        Interpreter& in = g->interp();
        g->startScript("za.s");
        g->updateFrame();
        CHECK_EQ(g->state(), states::Flash);  // 10021a27
        CHECK_EQ(sc.flashColour, 1);
        CHECK_EQ(in.waitDuration, 2u);
        CHECK_EQ(sc.transitionDuration, 100u);
        g->updateFrame();  // sub-state 0: a 128 x 720 layer filled red (1002fc1e..1002fc61), then sub-state 1's body
        CHECK(sc.flash.exists && sc.flash.width == 0x80 && sc.flash.height == 0x2d0);
        CHECK(sc.flash.filled && sc.flash.fillColour == 0xffff0000u);
        CHECK_EQ(sc.flashOn, 1);
        CHECK_EQ(sc.phase, 1);
        CHECK_EQ(sc.flashAlpha, 0);
        in.waitStart = g->now() - 50;
        g->updateFrame();
        CHECK_EQ(sc.flashAlpha, 127);  // 50 * 255 / 100
        g->updateFrame();              // drawn last: the whole frame from (0, 0, 1280, 720) of the layer
        {
            const auto& ops = g->frame().ops;
            CHECK(!ops.empty());
            if (!ops.empty()) {
                CHECK(ops.back().source.kind == LayerSource::Kind::Fill);
                CHECK_EQ(ops.back().source.fill, 0xffff0000u);
                CHECK(sameRects(ops.back(), {0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0}));
                CHECK_EQ(ops.back().alpha, 127);
            }
        }
        // A click does not end a half; Ctrl does (1002fcb0..1002fccd).
        g->mouseButtons(1, 10, 10);
        g->updateFrame();
        CHECK_EQ(sc.phase, 1);
        g->mouseButtons(0, 10, 10);
        g->mouseButtons(8, 10, 10);
        g->updateFrame();
        CHECK_EQ(sc.phase, 2);
        CHECK_EQ(sc.flashAlpha, 0xff);
        g->mouseButtons(0, 10, 10);
        g->updateFrame();
        CHECK_EQ(sc.flashAlpha, 0xff);  // 255 - 0
        in.waitStart = g->now() - 60;
        g->updateFrame();
        CHECK_EQ(sc.flashAlpha, 255 - 153);
        in.waitStart = g->now() - 100;
        g->updateFrame();  // the half ends: the count 2 -> 1, back to sub-state 1 (1002fd56..1002fd71)
        CHECK_EQ(sc.flashAlpha, 0);
        CHECK_EQ(in.waitDuration, 1u);
        CHECK_EQ(sc.phase, 1);
        in.waitStart = g->now() - 100;
        g->updateFrame();
        CHECK_EQ(sc.phase, 2);
        in.waitStart = g->now() - 200;
        g->updateFrame();  // the count 1 -> 0: sub-state 3
        CHECK_EQ(sc.phase, 3);
        CHECK_EQ(sc.flashAlpha, 0);
        g->updateFrame();  // sub-state 3: the layer goes, the flag clears, state 2 (1002fd7b..1002fdad)
        CHECK_EQ(g->state(), states::Run);
        CHECK(!sc.flash.exists);
        CHECK_EQ(sc.flashOn, 0);
        CHECK_EQ(sc.phase, 0);
        g->updateFrame();
        CHECK_EQ(g->state(), states::Halt);
        CHECK(g->frame().ops.empty());

        // Colour 4: the layer is made but not filled (`JA` at 1002fc3e).
        g->startScript("zb.s");
        g->updateFrame();
        g->updateFrame();
        CHECK(sc.flash.exists && !sc.flash.filled);
        // config + 0xd1 ends each half at once.
        g->setConfigByte(0xd1, 1);
        g->updateFrame();
        CHECK_EQ(sc.phase, 2);
        g->updateFrame();
        CHECK_EQ(sc.phase, 3);
        g->setConfigByte(0xd1, 0);
        g->updateFrame();
        CHECK_EQ(g->state(), states::Run);
        CHECK(g->diagnostics().errors.empty());

        // Under fast-forward op 83 does nothing (100219dc..100219f3).
        g->startScript("zd.s");
        in.fastForward = true;
        g->updateFrame();
        CHECK_EQ(g->state(), states::Run);
        CHECK_EQ(sc.flashColour, 4);
        CHECK(!sc.flash.exists);

        // 0 ms: the IDIV at 1002fc9d raises #DE in sub-state 0's frame: the game closes.
        g->startScript("zc.s");
        CHECK(g->updateFrame());
        CHECK(!g->updateFrame());
        CHECK(g->crashed());
        CHECK(g->diagnostics().crash.find("1002fc9d") != std::string::npos);
        CHECK_EQ(g->diagnostics().errors.size(), 1u);
    }
}

void testPartialSceneCg() {
    // Op ae zq.bmp (the CG layer, hidden); op 81: pan from (100, 50) to (300, -20) over 200 ms, its unread fields
    // made up; op af; halt.
    Bytes s = psNamed({0xae, 0, 0, 0}, "zq.bmp");
    Bytes pan = {0x81, 0x1c, 0x00, 0x05, 0x11, 0x00, 0x22, 0x00, 0x64, 0x00, 0x32, 0x00,
                 0x33, 0x00, 0x44, 0x00, 0x2c, 0x01, 0xec, 0xff, 0x55, 0x00, 0x00, 0x00};
    put32le(pan, 200);
    psAdd(s, pan);
    psAdd(s, {0xaf, 0x04, 0x00, 0x00});
    psAdd(s, psHalt());
    // Op 81 with D = 0, and with D = -1 and a pan of -32768 (an IDIV overflow).
    Bytes zero = pan;
    zero[24] = 0;
    psAdd(zero, psHalt());
    Bytes over = pan;
    over[16] = 0x00;  // x1 = 0x8000 with x0 = 0: (s16)(x1 - x0) = -32768
    over[17] = 0x80;
    over[8] = 0x00;
    over[9] = 0x00;
    over[18] = 0x32;  // y1 = y0
    over[19] = 0x00;
    over[24] = over[25] = over[26] = over[27] = 0xff;
    psAdd(over, psHalt());
    Bytes ff = {0xaf, 0x04, 0x00, 0x00};
    psAdd(ff, psEndFastForward());
    psAdd(ff, psHalt());
    auto g = psGame({{"za.s", s}, {"zb.s", zero}, {"zc.s", over}, {"zd.s", ff}});
    SceneState& sc = g->scene;
    Interpreter& in = g->interp();
    g->startScript("za.s");
    g->updateFrame();  // op ae
    CHECK(sc.cgLayer.exists && !sc.cgLayer.visible);
    g->updateFrame();  // op 81: the fields, alpha 0, sub-state 0, state 0x19 (1002069e..10020753)
    CHECK_EQ(g->state(), states::LayerTween);
    CHECK(sc.panX0 == 100 && sc.panY0 == 50 && sc.panX1 == 300 && sc.panY1 == 0xffec);
    CHECK_EQ(sc.panDuration, 200);
    CHECK_EQ(sc.cgAlpha, 0);
    CHECK_EQ(sc.panByte3, 5);
    CHECK(sc.panWords[0] == 0x11 && sc.panWords[1] == 0x22 && sc.panWords[2] == 0x33 && sc.panWords[3] == 0x44);
    CHECK_EQ(sc.panDword, 0x55u);
    g->text.windowVisible = 1;
    g->updateFrame();  // sub-state 0: shown, the start, the draw flag, the window's switches off (1002720f..10027245)
    CHECK(sc.cgLayer.visible);
    CHECK_EQ(sc.cgShown, 1);
    CHECK_EQ(sc.panStart.value(), g->now());
    CHECK_EQ(g->text.windowVisible, 0);
    CHECK_EQ(in.waitSub, 1);
    sc.panStart = g->now() - 100;
    g->updateFrame();  // x0 + (s16)(x1 - x0) * e / D: x 200, y 50 + (-70 * 100) / 200 = 15; alpha 127
    CHECK_EQ(sc.cgX, 200);
    CHECK_EQ(sc.cgY, 15);
    CHECK_EQ(sc.cgAlpha, 127);
    CHECK_EQ(sc.panElapsed, 100);
    g->mouseButtons(1, 10, 10);  // no click test
    g->updateFrame();
    CHECK_EQ(in.waitSub, 1);
    g->mouseButtons(0, 10, 10);
    {
        // The CG draw: the 1280 x 720 window at (x, y) of the layer over the whole frame, alpha G+0x42c
        // (10023dcc..10023e21).
        const auto& ops = g->frame().ops;
        CHECK_EQ(ops.size(), 1u);
        if (!ops.empty()) {
            CHECK(ops[0].source.path == "bgimage/zq.bmp");
            CHECK(sameRects(ops[0], {0, 0, 0x500, 0x2d0, 200, 15, 0x500, 0x2d0}));
            CHECK_EQ(ops[0].alpha, 127);
        }
    }
    sc.panStart = g->now() - 201;
    g->updateFrame();  // 201 * 255 / 200 = 256 > 255: the end (100271b4..10027200)
    CHECK_EQ(sc.cgX, 300);
    CHECK_EQ(sc.cgY, 0xffec);
    CHECK_EQ(sc.cgAlpha, 0xff);
    CHECK_EQ(in.waitSub, 2);
    g->updateFrame();  // sub-state 2: state 2
    CHECK_EQ(g->state(), states::Run);
    CHECK(!g->frame().ops.empty() && sameRects(g->frame().ops[0], {0, 0, 0x500, 0x2d0, 300, -20, 0x500, 0x2d0}));
    g->updateFrame();  // op af: the layer and the draw flag go (10020d52..10020d76)
    CHECK(!sc.cgLayer.exists);
    CHECK_EQ(sc.cgShown, 0);
    g->updateFrame();
    CHECK(g->frame().ops.empty());
    CHECK_EQ(g->state(), states::Halt);
    CHECK(g->diagnostics().errors.empty());

    // Op af under fast-forward too (no run-on test).
    createLayer(sc.cgLayer, 8, 8);
    sc.cgShown = 1;
    g->startScript("zd.s");
    in.fastForward = true;
    g->updateFrame();
    CHECK(!sc.cgLayer.exists);
    CHECK_EQ(sc.cgShown, 0);

    // D = 0: the first IDIV (10027132) raises #DE in the first sub-state-1 frame: the game closes.
    g->startScript("zb.s");
    g->updateFrame();
    g->updateFrame();
    CHECK_EQ(in.waitSub, 1);
    CHECK(g->diagnostics().errors.empty());
    CHECK(!g->updateFrame());
    CHECK(g->crashed());
    CHECK(g->diagnostics().crash.find("10027132") != std::string::npos);
    CHECK_EQ(g->diagnostics().errors.size(), 1u);
    // INT32_MIN / -1 at the second IDIV (10027155) raises #DE as well (a new game: the first one has ended).
    auto o = psGame({{"zc.s", over}});
    o->startScript("zc.s");
    o->updateFrame();
    o->updateFrame();
    o->scene.panStart = o->now() - 65536;  // -32768 * 65536 = INT32_MIN
    CHECK(!o->updateFrame());
    CHECK(o->crashed());
    CHECK(o->diagnostics().crash.find("10027155") != std::string::npos);
    // D = -1 with a product other than INT32_MIN divides: no fault.
    auto m = psGame({{"zc.s", over}});
    m->startScript("zc.s");
    m->updateFrame();
    m->updateFrame();
    m->scene.panStart = m->now() - 2;
    CHECK(m->updateFrame());
    CHECK(!m->crashed());
    CHECK_EQ(m->scene.cgX, 0);  // 0 + (-32768 * 2) / -1 = 65536, stored as a word
}

void testPartialScene() {
    testPartialSceneShow();
    testPartialSceneShake();
    testPartialSceneFlash();
    testPartialSceneCg();
}
// ===== partial-scene end =====

// ===== partial-anim (ops_anim.cpp) begin =====
// The sprite tweens (ops 72..75, bf, c0) and the animated sprites (ops b0, b1, the animator FUN_1002a070), on
// made-up scripts and layers. Expected values are worked by hand from the DLL's arithmetic (unsigned e * k / T,
// word stores, the CRT truncation); the trigonometric ones are chosen away from integer boundaries.

constexpr uint32_t kAnimSheet = 0xff123456u;  // the made-up sheet's fill, to find the sprite draws
constexpr uint32_t kAnimSlot = 0xff654321u;   // a made-up tween slot's fill

std::unique_ptr<Game> animGame(Bytes script, uint32_t timestamp = 0x599f3338) {
    auto g = std::make_unique<Game>(madeUpGame({{"a.s", script}}, timestamp));
    g->startScript("a.s");
    createLayer(g->scene.sheet, 0x400, 0x400);
    fillLayer(g->scene.sheet, kAnimSheet);
    return g;
}

std::vector<DrawOp> animOps(const Game& g, uint32_t fill) {
    std::vector<DrawOp> out;
    for (const DrawOp& op : g.frame().ops)
        if (op.source.kind == LayerSource::Kind::Fill && op.source.fill == fill) out.push_back(op);
    return out;
}

// One frame `ms` after the last; the sheet's draws.
std::vector<DrawOp> animFrame(Game& g, uint32_t ms) {
    g.clock().advance(ms);
    g.updateFrame();
    return animOps(g, kAnimSheet);
}

// Sprite i as op b1 leaves it.
AnimatedSprite& animPut(Game& g, int i, uint8_t type, int16_t x, int16_t y, uint32_t frameTime, uint32_t loop) {
    AnimatedSprite& a = g.anim.sprite[static_cast<size_t>(i)];
    a = AnimatedSprite{};
    a.type = type;
    a.x = x;
    a.y = y;
    a.frameTime = frameTime;
    a.loop = loop;
    a.alpha = 0x80;
    a.active = 1;
    return a;
}

bool animIs(const std::vector<DrawOp>& ops, size_t k, std::array<int32_t, 8> r, uint8_t alpha) {
    return k < ops.size() && sameRects(ops[k], r) && ops[k].alpha == alpha;
}

Bytes animB1(uint8_t index, uint8_t type, int16_t x, int16_t y, uint32_t loop, uint32_t alpha, uint32_t frameTime) {
    Bytes b = {0xb1, 0x14, index, type, static_cast<uint8_t>(x), static_cast<uint8_t>(x >> 8), static_cast<uint8_t>(y),
               static_cast<uint8_t>(y >> 8)};
    put32le(b, loop);
    put32le(b, alpha);
    put32le(b, frameTime);
    return b;
}

void animPut16(Bytes& b, int v) {
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
}

// Op 72 (start: x, y, size in percent, alpha, loop, repeats, angle) and op 73 (end: mode, x, y, percent, alpha,
// duration) for one slot.
Bytes animTween(uint8_t slot, int x0, int y0, int p0, int a0, int loop, int repeat, uint8_t mode, int x1, int y1, int p1,
                uint32_t a1, uint32_t duration, int angle = 0) {
    Bytes b = {0x72, 0x14, 0x00, slot};
    for (int v : {x0, y0, p0, p0, a0, loop, repeat, angle}) animPut16(b, v);
    b.insert(b.end(), {0x73, 0x14, slot, mode});
    for (int v : {x1, y1, p1, p1}) animPut16(b, v);
    put32le(b, a1);
    put32le(b, duration);
    return b;
}

void testAnimScripts() {
    // b1 (Hiver FUN_10021cc0) fills sprite 2; the scene draw animates it from the next frame and draws it from
    // the sheet: type 0, three frames 0x3b apart, staying on the last; b0 (FUN_10021e50) removes it.
    Bytes s = animB1(2, 0, 100, 50, 0, 0xc8, 100);
    s.insert(s.end(), {0x0e, 0x08, 0x00, 0x00, 0x10, 0x27, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});  // Wait 10 s; Halt
    auto g = animGame(s);
    CHECK(animFrame(*g, 0).empty());  // b1 runs after the draw
    CHECK_EQ(g->anim.sprite[2].active, 1);
    CHECK_EQ(g->anim.sprite[2].alpha, 0xc8);
    auto ops = animFrame(*g, 0);  // phase 0
    CHECK(animIs(ops, 0, {100, 50, 0x50, 0x3b, 0, 0, 0x50, 0x3b}, 0xc8));
    CHECK(animIs(animFrame(*g, 100), 0, {100, 50, 0x50, 0x3b, 0, 0, 0x50, 0x3b}, 0xc8));  // e <= T
    CHECK(animIs(animFrame(*g, 1), 0, {100, 50, 0x50, 0x3b, 0, 0x3b, 0x50, 0x3b}, 0xc8));
    CHECK(animIs(animFrame(*g, 101), 0, {100, 50, 0x50, 0x3b, 0, 0x76, 0x50, 0x3b}, 0xc8));
    CHECK_EQ(g->anim.sprite[2].phase, 2);
    CHECK(animIs(animFrame(*g, 500), 0, {100, 50, 0x50, 0x3b, 0, 0x76, 0x50, 0x3b}, 0xc8));

    // b1 then b0: drawn once; b0 zeroes the entry but the timer, the centre and the second rectangle.
    Bytes t = animB1(4, 2, 300, 200, 0, 0, 50);
    t.insert(t.end(), {0xb0, 0x04, 0x04, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto h = animGame(t);
    animFrame(*h, 0);
    h->anim.sprite[4].x2 = 7;
    ops = animFrame(*h, 0);  // type 2's phase 0, then b0
    CHECK(animIs(ops, 0, {300, 200, 0x1e, 0x34, 0x5b, 0x2a, 0x1e, 0x34}, 0));
    const AnimatedSprite& removed = h->anim.sprite[4];
    CHECK_EQ(removed.active, 0);
    CHECK_EQ(removed.type, 0);
    CHECK_EQ(removed.x, 0);
    CHECK_EQ(removed.frameTime, 0u);
    CHECK_EQ(removed.timer, h->now());
    CHECK_EQ(removed.centreX, 300);
    CHECK_EQ(removed.centreY, 200);
    CHECK_EQ(removed.x2, 7);
    CHECK(animFrame(*h, 10).empty());

    // Under fast-forward b1 and b0 only advance; an index past the table is a diagnosed fault (error, state 6,
    // the op not passed).
    Bytes u = animB1(1, 0, 1, 2, 0, 0xff, 10);
    const Bytes far = animB1(12, 0, 1, 2, 0, 0xff, 10);
    u.insert(u.end(), far.begin(), far.end());
    u.insert(u.end(), {0x5a, 0x04, 0x00, 0x00});
    auto f = animGame(u);
    f->interp().fastForward = true;
    animFrame(*f, 0);
    CHECK_EQ(f->anim.sprite[1].active, 0);
    f->interp().fastForward = false;
    f->startScript("a.s");
    animFrame(*f, 0);
    animFrame(*f, 0);
    CHECK_EQ(f->anim.sprite[1].active, 1);
    CHECK(!f->diagnostics().errors.empty() &&
          f->diagnostics().errors.back().find("animated sprite 12") != std::string::npos);
    CHECK_EQ(f->state(), states::Halt);
    CHECK_EQ(f->interp().pc, 0x14u);
}

void testAnimBalloons() {
    auto g = animGame({0x5a, 0x04, 0x00, 0x00});
    animFrame(*g, 0);  // Halt
    // Type 3 (1002a59c): the balloon (second rectangle, sheet (0x1a8, 0xf8) 0x92 x 0x7a) grows from its lower left
    // corner over T, then the sprite grows from (x + 0x52, y + 0x61) and fades in.
    animPut(*g, 0, 3, 200, 100, 100, 0);
    auto ops = animFrame(*g, 0);
    CHECK_EQ(ops.size(), 2u);
    CHECK(animIs(ops, 0, {0, 0, 0, 0, 0x1a8, 0xf8, 0x92, 0x7a}, 0xff));  // b1 zeroed it
    CHECK(animIs(ops, 1, {200, 100, 0, 0, 0x87, 0xcb, 0x1a, 0x4c}, 0));
    CHECK_EQ(g->anim.sprite[0].centreY, 222);
    ops = animFrame(*g, 50);
    CHECK(animIs(ops, 0, {200, 100, 0, 0, 0x1a8, 0xf8, 0x92, 0x7a}, 0xff));
    ops = animFrame(*g, 51);  // the balloon's last growing values are drawn, then it is whole
    CHECK(animIs(ops, 0, {200, 161, 73, 61, 0x1a8, 0xf8, 0x92, 0x7a}, 0xff));
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    CHECK_EQ(g->anim.sprite[0].centreX, 282);
    CHECK_EQ(g->anim.sprite[0].centreY, 197);
    ops = animFrame(*g, 40);
    CHECK(animIs(ops, 0, {200, 100, 0x92, 0x7a, 0x1a8, 0xf8, 0x92, 0x7a}, 0xff));
    CHECK(animIs(ops, 1, {277, 167, 10, 30, 0x87, 0xcb, 0x1a, 0x4c}, 102));  // y = cy - h
    ops = animFrame(*g, 61);
    CHECK(animIs(ops, 1, {269, 121, 26, 76, 0x87, 0xcb, 0x1a, 0x4c}, 0xff));
    CHECK_EQ(g->anim.sprite[0].phase, 3);
    CHECK(animIs(animFrame(*g, 1000), 1, {269, 121, 26, 76, 0x87, 0xcb, 0x1a, 0x4c}, 0xff));

    // Type 4: from the lower right corner (x2 = cx - w2 + 0x92), the other balloon row (0x78).
    animPut(*g, 0, 4, 200, 100, 100, 0);
    animFrame(*g, 0);
    animFrame(*g, 50);
    ops = animFrame(*g, 0);
    CHECK(animIs(ops, 0, {273, 161, 73, 61, 0x1a8, 0x78, 0x92, 0x7a}, 0xff));
    animFrame(*g, 51);
    CHECK_EQ(g->anim.sprite[0].centreX, 268);
    CHECK_EQ(g->anim.sprite[0].centreY, 197);

    // Types 5..8: their sources, centres and the halved height.
    animPut(*g, 0, 6, 200, 100, 100, 0);
    ops = animFrame(*g, 0);
    CHECK(animIs(ops, 1, {200, 100, 0, 0, 0xae, 0x8c, 0x3e, 0x40}, 0));
    animFrame(*g, 101);
    CHECK_EQ(g->anim.sprite[0].centreX, 200 + 0x42);
    CHECK_EQ(g->anim.sprite[0].centreY, 100 + 0x3e);
    ops = animFrame(*g, 50);
    CHECK(animIs(ops, 1, {266 - 15, 162 - 16, 31, 32, 0xae, 0x8c, 0x3e, 0x40}, 127));
    animPut(*g, 0, 7, 10, 20, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 1, {10, 20, 0, 0, 0x140, 0, 0x3a, 0x48}, 0));
    animPut(*g, 0, 8, 10, 20, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 1, {10, 20, 0, 0, 0x140, 0xb2, 0x3a, 0x48}, 0));
    animPut(*g, 0, 5, 10, 20, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 1, {10, 20, 0, 0, 0xae, 0, 0x3e, 0x40}, 0));

    // Types 0x1f / 0x20: the sprite appears whole in the balloon, then three frames (0x53 / 0x52 apart).
    animPut(*g, 0, 0x1f, 400, 200, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 1, {400, 200, 0x4a, 0x52, 8, 0xbe, 0x4a, 0x52}, 0));
    CHECK(animIs(animFrame(*g, 101), 1, {450, 212, 0x4a, 0x52, 8, 0xbe, 0x4a, 0x52}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 1, {450, 212, 0x4a, 0x52, 8, 0x111, 0x4a, 0x52}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 1, {450, 212, 0x4a, 0x52, 8, 0x164, 0x4a, 0x52}, 0xff));
    CHECK_EQ(g->anim.sprite[0].phase, 3);
    animPut(*g, 0, 0x20, 400, 200, 100, 1);
    CHECK(animIs(animFrame(*g, 0), 1, {400, 200, 0x4a, 0x52, 0x21c, 0x262, 0x4a, 0x52}, 0));
    CHECK(animIs(animFrame(*g, 101), 1, {426, 214, 0x4a, 0x52, 0x21c, 0x262, 0x4a, 0x52}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 1, {426, 214, 0x4a, 0x52, 0x21c, 0x2b4, 0x4a, 0x52}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 1, {426, 214, 0x4a, 0x52, 0x21c, 0x262, 0x4a, 0x52}, 0xff));  // looped

    // Types 0x22 / 0x23: four frames 0x40 apart; not looping it ends on the fifth row (0x1a3).
    animPut(*g, 0, 0x22, 400, 200, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 1, {400, 200, 0x4e, 0x40, 0xac, 0x123, 0x4e, 0x40}, 0));
    ops = animFrame(*g, 101);
    CHECK(animIs(ops, 0, {400, 200, 0, 0, 0x1a8, 0xf8, 0x92, 0x7a}, 0xff));
    CHECK(animIs(ops, 1, {448, 228, 0x4e, 0x40, 0xac, 0x123, 0x4e, 0x40}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 1, {448, 228, 0x4e, 0x40, 0xac, 0x163, 0x4e, 0x40}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 1, {448, 228, 0x4e, 0x40, 0xac, 0x1a3, 0x4e, 0x40}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 1, {448, 228, 0x4e, 0x40, 0xac, 0x1a3, 0x4e, 0x40}, 0xff));
    CHECK_EQ(g->anim.sprite[0].phase, 3);
    CHECK_EQ(g->anim.sprite[0].counter, 3);
    animPut(*g, 0, 0x23, 400, 200, 100, 1);
    animFrame(*g, 0);
    ops = animFrame(*g, 101);
    CHECK(animIs(ops, 1, {436, 226, 0x4e, 0x40, 0xac, 0x123, 0x4e, 0x40}, 0xff));
    animFrame(*g, 101);
    animFrame(*g, 101);
    CHECK(animIs(animFrame(*g, 101), 1, {436, 226, 0x4e, 0x40, 0xac, 0x123, 0x4e, 0x40}, 0xff));  // looped
    CHECK_EQ(g->anim.sprite[0].counter, 0);
}

void testAnimPulses() {
    auto g = animGame({0x5a, 0x04, 0x00, 0x00});
    animFrame(*g, 0);
    // Type 0x10 looping (1002b9e9): two copies 0x3a apart grow from the centre, then pulse with the cosine:
    // w2 = trunc(29 + |29 cos n|), n = e * 180 / T.
    animPut(*g, 0, 0x10, 300, 200, 100, 1);
    auto ops = animFrame(*g, 0);
    CHECK_EQ(ops.size(), 3u);
    CHECK(animIs(ops, 0, {0, 0, 0, 0, 0x1ac, 0, 0x3a, 0x2c}, 0xff));
    CHECK(animIs(ops, 1, {0x3a, 0, 0, 0, 0x1ac, 0, 0x3a, 0x2c}, 0xff));
    CHECK(animIs(ops, 2, {300, 200, 0, 0, 0, 0, 0, 0}, 0));
    animFrame(*g, 50);
    ops = animFrame(*g, 51);
    CHECK(animIs(ops, 0, {286, 189, 29, 22, 0x1ac, 0, 0x3a, 0x2c}, 0xff));
    CHECK(animIs(ops, 1, {344, 189, 29, 22, 0x1ac, 0, 0x3a, 0x2c}, 0xff));
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    animFrame(*g, 33);  // n = 59
    ops = animFrame(*g, 0);
    CHECK(animIs(ops, 0, {279, 184, 43, 33, 0x1ac, 0, 0x3a, 0x2c}, 0xff));
    CHECK(animIs(ops, 1, {337, 184, 43, 33, 0x1ac, 0, 0x3a, 0x2c}, 0xff));
    animFrame(*g, 67);  // n = 180: the clock restarts
    CHECK_EQ(g->anim.sprite[0].counter, 180);
    CHECK_EQ(g->anim.sprite[0].timer, g->now());
    ops = animFrame(*g, 0);
    CHECK(animIs(ops, 0, {271, 178, 58, 44, 0x1ac, 0, 0x3a, 0x2c}, 0xff));
    // Not looping it stops whole (phase 3).
    animPut(*g, 0, 0x10, 300, 200, 100, 0);
    animFrame(*g, 0);
    animFrame(*g, 101);
    CHECK_EQ(g->anim.sprite[0].phase, 3);
    // Type 0x11: n = e * 90 / T, w2 = trunc(29 cos n + 29).
    animPut(*g, 0, 0x11, 300, 200, 100, 1);
    animFrame(*g, 0);
    animFrame(*g, 101);
    animFrame(*g, 50);  // n = 45
    CHECK_EQ(g->anim.sprite[0].w2, 49);
    CHECK_EQ(g->anim.sprite[0].h2, 37);
    // Type 0x21: (0x14, 0x186) 0x26 x 0x26, 0x2e apart; w2 = h2 = trunc(|38 cos n|).
    animPut(*g, 0, 0x21, 300, 200, 100, 1);
    animFrame(*g, 0);
    animFrame(*g, 50);
    ops = animFrame(*g, 51);
    CHECK(animIs(ops, 0, {300 - 9, 200 - 9, 19, 19, 0x14, 0x186, 0x26, 0x26}, 0xff));
    CHECK(animIs(ops, 1, {291 + 0x2e, 191, 19, 19, 0x14, 0x186, 0x26, 0x26}, 0xff));
    animFrame(*g, 33);
    CHECK_EQ(g->anim.sprite[0].w2, 19);
    CHECK_EQ(g->anim.sprite[0].h2, 19);
    // Type 2's pop (1002a4ce): grows and fades in, then shrinks and fades out to phase 3.
    animPut(*g, 0, 2, 100, 100, 100, 0);
    animFrame(*g, 0);
    CHECK(animIs(animFrame(*g, 50), 0, {93, 87, 15, 26, 0x5b, 0x2a, 0x1e, 0x34}, 127));
    animFrame(*g, 50);
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    CHECK(animIs(animFrame(*g, 50), 0, {93, 87, 15, 26, 0x5b, 0x2a, 0x1e, 0x34}, 128));
    animFrame(*g, 50);
    CHECK_EQ(g->anim.sprite[0].phase, 3);
    CHECK_EQ(g->anim.sprite[0].alpha, 0);
}

void testAnimMotions() {
    auto g = animGame({0x5a, 0x04, 0x00, 0x00});
    animFrame(*g, 0);
    // Type 0xb (1002b3c5): drifts by (0x30, 0x18) over T, alpha 255 sin n (n = e * 180 / T); then alpha 0.
    animPut(*g, 0, 0xb, 100, 100, 200, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {100, 100, 0x42, 0x36, 0x304, 0x1ba, 0x42, 0x36}, 0));
    CHECK(animIs(animFrame(*g, 100), 0, {124, 112, 0x42, 0x36, 0x304, 0x1ba, 0x42, 0x36}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 0, {148, 124, 0x42, 0x36, 0x304, 0x1ba, 0x42, 0x36}, 0));
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    animPut(*g, 0, 0xc, 100, 100, 200, 0);
    animFrame(*g, 0);
    CHECK(animIs(animFrame(*g, 100), 0, {76, 112, 0x42, 0x36, 0x244, 0x1ba, 0x42, 0x36}, 0xff));
    // Type 0xd (1002b64e): grows from the centre to 0x2a x 0x30; looping, it pulses with sin.
    animPut(*g, 0, 0xd, 50, 60, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {50, 60, 0, 0, 0x203, 0x1d0, 0x2a, 0x30}, 0xff));
    CHECK(animIs(animFrame(*g, 50), 0, {40, 48, 21, 24, 0x203, 0x1d0, 0x2a, 0x30}, 0xff));
    CHECK(animIs(animFrame(*g, 51), 0, {29, 36, 42, 48, 0x203, 0x1d0, 0x2a, 0x30}, 0xff));
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    animPut(*g, 0, 0xe, 50, 60, 100, 1);
    CHECK(animIs(animFrame(*g, 0), 0, {50, 60, 0, 0, 0x186, 0x18e, 0x2a, 0x30}, 0xff));
    CHECK(animIs(animFrame(*g, 50), 0, {29, 36, 42, 48, 0x186, 0x18e, 0x2a, 0x30}, 0xff));
    CHECK(animIs(animFrame(*g, 51), 0, {50, 60, 0, 0, 0x186, 0x18e, 0x2a, 0x30}, 0xff));  // sin 181 < 0: 0
    CHECK_EQ(g->anim.sprite[0].phase, 1);
    CHECK_EQ(g->anim.sprite[0].counter, 0);
    // Type 0xf (1002b8a6): y = trunc(24 sin n + cy), alpha 255 sin n, n = e * 90 / T.
    animPut(*g, 0, 0xf, 70, 80, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {70, 80, 0x12, 0x20, 0x14e, 0x116, 0x12, 0x20}, 0));
    CHECK(animIs(animFrame(*g, 50), 0, {70, 96, 0x12, 0x20, 0x14e, 0x116, 0x12, 0x20}, 180));
    const uint32_t before = g->anim.sprite[0].timer;
    animFrame(*g, 51);
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    CHECK_EQ(g->anim.sprite[0].alpha, 0xff);
    CHECK_EQ(g->anim.sprite[0].timer, before);  // 1002a4af: no restart
    // Type 0x12 (1002bfee): h 0 -> 0x66 over T.
    animPut(*g, 0, 0x12, 5, 6, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {5, 6, 0x3a, 0, 0x16a, 0xf6, 0x3a, 0x66}, 0xff));
    CHECK(animIs(animFrame(*g, 50), 0, {5, 6, 0x3a, 51, 0x16a, 0xf6, 0x3a, 0x66}, 0xff));
    CHECK(animIs(animFrame(*g, 51), 0, {5, 6, 0x3a, 103, 0x16a, 0xf6, 0x3a, 0x66}, 0xff));
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    // Types 0x14 / 0x15 (1002c1b3, 1002c3f5): n = e * 360 / T; x = cx +- 30 sin(n / 4), y = cy - 30 sin(n / 3),
    // alpha 255 sin(n / 2); looping, the centre comes back from the second rectangle's w / h.
    animPut(*g, 0, 0x14, 500, 300, 400, 1);
    CHECK(animIs(animFrame(*g, 0), 0, {500, 300, 0x28, 0x2a, 0x154, 0x25a, 0x28, 0x2a}, 0));
    CHECK_EQ(g->anim.sprite[0].w2, 500);
    CHECK_EQ(g->anim.sprite[0].h2, 300);
    CHECK(animIs(animFrame(*g, 100), 0, {511, 285, 0x28, 0x2a, 0x154, 0x25a, 0x28, 0x2a}, 180));
    g->anim.sprite[0].centreX = 0;  // the loop's restart takes the centre from w2 / h2
    CHECK(animIs(animFrame(*g, 301), 0, {30, 274, 0x28, 0x2a, 0x154, 0x25a, 0x28, 0x2a}, 0));
    CHECK_EQ(g->anim.sprite[0].centreX, 500);
    CHECK_EQ(g->anim.sprite[0].counter, 0);
    animPut(*g, 0, 0x15, 500, 300, 400, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {500, 300, 0x28, 0x2a, 0x154, 0x286, 0x28, 0x2a}, 0));
    CHECK(animIs(animFrame(*g, 100), 0, {488, 285, 0x28, 0x2a, 0x154, 0x286, 0x28, 0x2a}, 180));
    animFrame(*g, 301);
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    // Types 0x16 / 0x17: x = (8 sin n + cx) +- n / 10, y = cy - 30 sin(n / 4).
    animPut(*g, 0, 0x16, 500, 300, 400, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {500, 300, 0x42, 0x40, 0x154, 0x214, 0x42, 0x40}, 0));
    CHECK(animIs(animFrame(*g, 100), 0, {517, 288, 0x42, 0x40, 0x154, 0x214, 0x42, 0x40}, 180));
    animPut(*g, 0, 0x17, 500, 300, 400, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {500, 300, 0x42, 0x40, 0x112, 0x214, 0x42, 0x40}, 0));
    CHECK(animIs(animFrame(*g, 100), 0, {499, 288, 0x42, 0x40, 0x112, 0x214, 0x42, 0x40}, 180));
    // Types 0x18 / 0x19: n = e * 180 / T; x = cx +- 16 sin(n / 2), y = cy - 8 sin(n / 2), alpha 255 sin n.
    animPut(*g, 0, 0x18, 600, 400, 200, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {600, 400, 0x10, 0x24, 0x18a, 0xc, 0x10, 0x20}, 0));
    CHECK(animIs(animFrame(*g, 100), 0, {611, 394, 0x10, 0x24, 0x18a, 0xc, 0x10, 0x20}, 0xff));
    CHECK(animIs(animFrame(*g, 101), 0, {616, 392, 0x10, 0x24, 0x18a, 0xc, 0x10, 0x20}, 0));
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    animPut(*g, 0, 0x19, 600, 400, 200, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {600, 400, 0x10, 0x24, 0x18a, 0x82, 0x10, 0x20}, 0));
    CHECK(animIs(animFrame(*g, 100), 0, {588, 394, 0x10, 0x24, 0x18a, 0x82, 0x10, 0x20}, 0xff));
    // Types 0x1a / 0x1b: blinks, 255 on odd counts, five times.
    animPut(*g, 0, 0x1a, 10, 20, 50, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {10, 20, 0x1a, 0x2e, 0x5c, 300, 0x1a, 0x2e}, 0));
    const uint8_t blinks[5] = {0xff, 0, 0xff, 0, 0xff};
    for (uint8_t want : blinks) CHECK_EQ(animFrame(*g, 51).at(0).alpha, want);
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    CHECK_EQ(animFrame(*g, 51).at(0).alpha, 0xff);
    // Types 0x1c / 0x1d: w, h and alpha follow sin from the centre (0x1c not looping: 0..90 degrees).
    animPut(*g, 0, 0x1c, 100, 100, 100, 0);
    CHECK(animIs(animFrame(*g, 0), 0, {100, 100, 0x24, 0x2e, 0x58, 0x2c, 0x24, 0x2e}, 0));
    CHECK(animIs(animFrame(*g, 50), 0, {88, 84, 25, 32, 0x58, 0x2c, 0x24, 0x2e}, 180));
    CHECK(animIs(animFrame(*g, 51), 0, {82, 77, 36, 46, 0x58, 0x2c, 0x24, 0x2e}, 0xff));
    CHECK_EQ(g->anim.sprite[0].phase, 2);
    animPut(*g, 0, 0x1d, 100, 100, 100, 0);
    animFrame(*g, 0);
    CHECK(animIs(animFrame(*g, 50), 0, {82, 77, 36, 46, 0x58, 0x2c, 0x24, 0x2e}, 0xff));
    CHECK(animIs(animFrame(*g, 51), 0, {100, 100, 0, 0, 0x58, 0x2c, 0x24, 0x2e}, 0));
    CHECK_EQ(g->anim.sprite[0].phase, 2);
}

void testAnimFrames() {
    auto g = animGame({0x5a, 0x04, 0x00, 0x00});
    animFrame(*g, 0);
    // Types 9 / 0xa: three frames 0x4e apart; looping, sy is not reset (the counter is).
    animPut(*g, 0, 9, 1, 2, 10, 1);
    CHECK(animIs(animFrame(*g, 0), 0, {1, 2, 0x54, 0x4e, 0x248, 0, 0x54, 0x4e}, 0x80));
    CHECK_EQ(animFrame(*g, 11).at(0).sy, 0x4e);
    CHECK_EQ(animFrame(*g, 11).at(0).sy, 0x9c);
    CHECK_EQ(g->anim.sprite[0].counter, 0);
    CHECK_EQ(animFrame(*g, 11).at(0).sy, 0x4e);
    animPut(*g, 0, 0xa, 1, 2, 10, 0);
    CHECK_EQ(animFrame(*g, 0).at(0).sx, 0x328);
    // Type 1: 0x52 wide at sx 700.
    animPut(*g, 0, 1, 1, 2, 10, 1);
    CHECK(animIs(animFrame(*g, 0), 0, {1, 2, 0x52, 0x3b, 700, 0, 0x52, 0x3b}, 0x80));
    // Type 0x13: alpha 255, frames 0x6f apart; looping back to row 0.
    animPut(*g, 0, 0x13, 1, 2, 10, 1);
    CHECK(animIs(animFrame(*g, 0), 0, {1, 2, 0x36, 0x6a, 0xfe, 0, 0x36, 0x6a}, 0xff));
    CHECK_EQ(animFrame(*g, 11).at(0).sy, 0x6f);
    CHECK_EQ(animFrame(*g, 11).at(0).sy, 0);
    // Type 0x1e: 0xd8 x 0x88 frames from row 0x1fe.
    animPut(*g, 0, 0x1e, 1, 2, 10, 1);
    CHECK(animIs(animFrame(*g, 0), 0, {1, 2, 0xd8, 0x88, 0, 0x1fe, 0xd8, 0x88}, 0x80));
    CHECK_EQ(animFrame(*g, 11).at(0).sy, 0x286);
    CHECK_EQ(animFrame(*g, 11).at(0).sy, 0x1fe);
    // A frame time of 0: the frame-step types only compare (no fault); the others divide by it, where the DIV
    // raises #DE and the process ends: the game closes (a game of its own, below).
    animPut(*g, 0, 0, 1, 2, 0, 0);
    animFrame(*g, 0);
    CHECK_EQ(animFrame(*g, 1).at(0).sy, 0x3b);
    CHECK(g->diagnostics().errors.empty());
    {
        auto z = animGame(Bytes{0x0e, 0x08, 0x00, 0x00, 0xa0, 0x86, 0x01, 0x00});  // a long wait
        animPut(*z, 0, 3, 1, 2, 0, 0);
        animFrame(*z, 0);
        CHECK(z->diagnostics().errors.empty());
        CHECK(!z->crashed());
        animFrame(*z, 1);
        CHECK(z->crashed());
        CHECK(!z->running());
        CHECK(z->diagnostics().crash.find("type 3") != std::string::npos);
    }
    // Types above 0x23 return at once (1002dd1b): drawn as b1 left them.
    AnimatedSprite& a = animPut(*g, 0, 0x24, 1, 2, 10, 0);
    a.w = 3;
    a.h = 4;
    CHECK(animIs(animFrame(*g, 5), 0, {1, 2, 3, 4, 0, 0, 0, 0}, 0x80));
    CHECK_EQ(g->anim.sprite[0].phase, 0);
    CHECK_EQ(g->anim.sprite[0].timer, 0u);
    // Without the sheet the scene draw neither animates nor draws them (10023f54).
    g->scene.sheet = Layer{};
    animPut(*g, 0, 0, 1, 2, 10, 0);
    animFrame(*g, 0);
    CHECK_EQ(g->anim.sprite[0].phase, 0);
    // The same animator in Printemps, Ete and Automne (sp FUN_10025230, se FUN_100255d0, sa FUN_10025d60).
    for (uint32_t ts : {0x53362fbcu, 0x55129944u, 0x57271576u}) {
        auto o = animGame({0x5a, 0x04, 0x00, 0x00}, ts);
        animFrame(*o, 0);
        animPut(*o, 3, 0x16, 500, 300, 400, 0);
        animFrame(*o, 0);
        CHECK(animIs(animFrame(*o, 100), 0, {517, 288, 0x42, 0x40, 0x154, 0x214, 0x42, 0x40}, 180));
    }
}

void testAnimTweens() {
    // Ops 72 / 73 / 74 (Hiver FUN_10020d90, FUN_10020f90, FUN_100210e0): slot 1's 200 x 100 picture from (100, 50)
    // at 100 % to (300, 150) at 50 %, alpha 0 -> 255, mode 3 (linear) over 100 ms; the scene draw draws the
    // running slot at the tween's place (x less half the start width) from its whole picture.
    Bytes s = animTween(1, 100, 50, 100, 0, 0, 0, 3, 300, 150, 50, 255, 100);
    s.insert(s.end(), {0x74, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto g = animGame(s);
    createLayer(g->scene.slots[1], 200, 100);
    fillLayer(g->scene.slots[1], kAnimSlot);
    for (int i = 0; i < 3; ++i) animFrame(*g, 0);
    CHECK_EQ(g->anim.tween[1].running, 1);
    CHECK_EQ(g->anim.tween[1].start, g->now());
    g->clock().advance(50);
    g->updateFrame();
    auto ops = animOps(*g, kAnimSlot);
    CHECK(animIs(ops, 0, {100, 100, 150, 75, 0, 0, 200, 100}, 127));
    g->clock().advance(50);
    g->updateFrame();  // the end: committed to the rectangle, drawn idle
    ops = animOps(*g, kAnimSlot);
    CHECK(animIs(ops, 0, {200, 150, 100, 50, 0, 0, 100, 50}, 0xff));
    CHECK_EQ(g->anim.tween[1].running, 0);
    CHECK_EQ(g->anim.tween[1].armed, 1);  // the natural finish leaves it armed (100276ca)

    // Op 75 finishes a running tween at once: the end rectangle, the last position, the values cleared.
    Bytes f = animTween(2, 0, 0, 100, 255, 0, 0, 1, 64, 32, 100, 128, 1000);
    f.insert(f.end(), {0x74, 0x04, 0x00, 0x00, 0x75, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto h = animGame(f);
    createLayer(h->scene.slots[2], 80, 40);
    fillLayer(h->scene.slots[2], kAnimSlot);
    for (int i = 0; i < 4; ++i) animFrame(*h, 10);
    CHECK_EQ(h->anim.tween[2].running, 0);
    CHECK_EQ(h->anim.tween[2].armed, 0);
    CHECK_EQ(h->anim.tween[2].alpha, 128);
    CHECK_EQ(h->scene.rect[2].x, 64 - 40);
    CHECK_EQ(h->scene.rect[2].w, 80);
    CHECK_EQ(h->scene.slotX[2], 64);
    CHECK_EQ(h->scene.slotY[2], 32);
    CHECK_EQ(h->anim.tween[2].x1, 0);
    CHECK_EQ(h->anim.tween[2].duration, 1000);  // stays (10025204..1002525f)

    // bf / c0 (Automne FUN_1001ddc0, FUN_1001df60): start and finish only the listed slots; c0 disarms a listed
    // slot that is armed but idle.
    Bytes l = animTween(1, 0, 0, 100, 0, 0, 0, 3, 10, 0, 100, 255, 1000);
    const Bytes l3 = animTween(3, 0, 0, 100, 0, 0, 0, 3, 20, 0, 100, 255, 1000);
    l.insert(l.end(), l3.begin(), l3.end());
    l.insert(l.end(), {0xbf, 0x10, 0x01, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    l.insert(l.end(), {0xc0, 0x10, 0x01, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    l.insert(l.end(), {0xc0, 0x10, 0x01, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    l.insert(l.end(), {0x5a, 0x04, 0x00, 0x00});
    auto a = animGame(l, 0x57271576);
    createLayer(a->scene.slots[1], 40, 40);
    createLayer(a->scene.slots[3], 40, 40);
    for (int i = 0; i < 5; ++i) animFrame(*a, 10);  // 72, 73, 72, 73, bf
    CHECK_EQ(a->anim.tween[3].running, 1);
    CHECK_EQ(a->anim.tween[1].running, 0);
    CHECK_EQ(a->anim.tween[1].armed, 1);
    animFrame(*a, 10);  // c0 [1]
    CHECK_EQ(a->anim.tween[1].armed, 0);
    CHECK_EQ(a->anim.tween[3].running, 1);
    animFrame(*a, 10);  // c0 [3]
    CHECK_EQ(a->anim.tween[3].running, 0);
    CHECK_EQ(a->scene.slotX[3], 20);
    CHECK(a->diagnostics().errors.empty());
}

void testAnimCurves() {
    // The CRT's sine of 30 degrees (FILD 30; FMUL pi; FDIV 180; sine 0x100667d0) is the double just under one
    // half, its cosine of 60 the one just over, its sine of 90 exactly 1 (worked with a transcription of the
    // routines); the host's libm must give the same, as the truncated values below depend on it.
    auto deg = [](int n) {
        volatile double r = static_cast<double>(n) * 3.141592653589793;
        return r / 180.0;
    };
    CHECK(std::sin(deg(30)) == 0x1.fffffffffffffp-2);
    CHECK(std::sin(deg(150)) == 0x1.fffffffffffffp-2);
    CHECK(std::sin(deg(210)) == -0x1.0000000000001p-1);
    CHECK(std::cos(deg(60)) == 0x1.0000000000001p-1);
    CHECK(std::cos(deg(120)) == -0x1.ffffffffffffcp-2);
    CHECK(std::sin(deg(90)) == 1.0);
    CHECK(std::sin(deg(270)) == -1.0);
    CHECK(std::cos(deg(90)) == 0x1.1a62633145c07p-54);
    CHECK(std::log10(10.0) == 1.0);

    // Mode 1 with angle 60, half-way: t = 30, y = trunc(0 + 100 sin 30) = 49 (not 50); x stays.
    Bytes s = animTween(1, 100, 0, 100, 255, 0, 0, 1, 100, 100, 100, 255, 100, 60);
    s.insert(s.end(), {0x74, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto g = animGame(s);
    createLayer(g->scene.slots[1], 200, 100);
    fillLayer(g->scene.slots[1], kAnimSlot);
    for (int i = 0; i < 3; ++i) animFrame(*g, 0);
    g->clock().advance(50);
    g->updateFrame();
    CHECK(animIs(animOps(*g, kAnimSlot), 0, {0, 49, 200, 100, 0, 0, 200, 100}, 0xff));
    // Mode 2 with angle 120: t = 60, y = trunc(100 - 100 cos 60) = 49.
    Bytes c = animTween(1, 100, 100, 100, 255, 0, 0, 2, 100, 0, 100, 255, 100, 120);
    c.insert(c.end(), {0x74, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto h = animGame(c);
    createLayer(h->scene.slots[1], 200, 100);
    fillLayer(h->scene.slots[1], kAnimSlot);
    for (int i = 0; i < 3; ++i) animFrame(*h, 0);
    h->clock().advance(50);
    h->updateFrame();
    CHECK(animIs(animOps(*h, kAnimSlot), 0, {0, 49, 200, 100, 0, 0, 200, 100}, 0xff));
    // Mode 0 with angle 90, a quarter in (t = 22): f = log10(9 sin 22 + 1) = 0.6406..., w = trunc(200 + 100 f),
    // h = trunc(100 + 50 f).
    Bytes l = animTween(1, 100, 0, 100, 255, 0, 0, 0, 100, 0, 150, 255, 100, 90);
    l.insert(l.end(), {0x74, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto k = animGame(l);
    createLayer(k->scene.slots[1], 200, 100);
    fillLayer(k->scene.slots[1], kAnimSlot);
    for (int i = 0; i < 3; ++i) animFrame(*k, 0);
    k->clock().advance(25);
    k->updateFrame();
    CHECK(animIs(animOps(*k, kAnimSlot), 0, {0, 0, 264, 132, 0, 0, 200, 100}, 0xff));
}

void testAnimFaults() {
    // A slot or a list past the layer run (Hiver FUN_10020d90, FUN_100211a0, FUN_10021340 index without a bound): a
    // diagnosed fault, the error and state 6 at the op.
    Bytes s = animTween(29, 0, 0, 100, 0, 0, 0, 3, 0, 0, 100, 255, 100);
    auto g = animGame(s);
    animFrame(*g, 0);
    CHECK_EQ(g->state(), states::Halt);
    CHECK_EQ(g->interp().pc, 0u);
    CHECK_EQ(g->diagnostics().errors.size(), 1u);
    Bytes t = animTween(1, 0, 0, 100, 0, 0, 0, 3, 0, 0, 100, 255, 100);
    t.insert(t.end(), {0xc0, 0x10, 0x02, 0x01, 0x1d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});  // c0 [1, 29]
    auto h = animGame(t, 0x57271576);
    createLayer(h->scene.slots[1], 40, 40);
    for (int i = 0; i < 3; ++i) animFrame(*h, 0);
    CHECK_EQ(h->state(), states::Halt);
    CHECK_EQ(h->interp().pc, 0x28u);
    CHECK_EQ(h->anim.tween[1].armed, 1);  // slot 1 untouched
    // bf with 14 slots: the 14th is read past the op's 16-byte copy (Hiver 0x10b2b130), from op 6a's copy at
    // 0x10b2b140: zero until op 6a runs (slot 0, no fault); as op 6a's run leaves it, its opcode 0x6a (slot 106,
    // past the table: the fault).
    Bytes u = {0xbf, 0x10, 0x0e, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    auto f = animGame(u);
    animFrame(*f, 0);
    CHECK(f->state() != states::Halt);
    CHECK(f->diagnostics().errors.empty());
    auto f6 = animGame(u);
    f6->globals.setByte(0x10b2b140, 0x6a);
    animFrame(*f6, 0);
    CHECK_EQ(f6->state(), states::Halt);
    CHECK_EQ(f6->diagnostics().errors.size(), 1u);
    // A duration of 0: the tween frame's IDIV (10027311) raises #DE: the process ends, and the game closes.
    Bytes z = animTween(1, 0, 0, 100, 0, 0, 0, 3, 0, 0, 100, 255, 0);
    z.insert(z.end(), {0x74, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto d = animGame(z);
    createLayer(d->scene.slots[1], 40, 40);
    for (int i = 0; i < 4; ++i) animFrame(*d, 0);
    CHECK(d->crashed());
    CHECK(!d->running());
    CHECK(d->diagnostics().crash.find("10027311") != std::string::npos);
}

void testAnimPrintemps() {
    // Printemps (FUN_1001d780 / FUN_1001d9b0 ... FUN_100224b0): op 73 sizes its end against the layer of the last
    // op 72's slot; modes 4 and 5 are its default (all values 0); the natural finish takes y1 (no hop).
    Bytes s = animTween(2, 10, 20, 100, 255, 0, 0, 4, 30, 40, 100, 255, 100);
    const Bytes other = animTween(3, 0, 0, 100, 0, 0, 0, 3, 0, 0, 50, 255, 100);
    s.insert(s.end(), other.begin(), other.begin() + 20);  // op 72 for slot 3
    s.insert(s.end(), {0x73, 0x14, 0x02, 0x04, 30, 0, 40, 0, 50, 0, 50, 0, 0xff, 0, 0, 0, 100, 0, 0, 0});  // 73 slot 2
    s.insert(s.end(), {0x74, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto g = animGame(s, 0x53362fbc);
    createLayer(g->scene.slots[2], 100, 50);
    fillLayer(g->scene.slots[2], kAnimSlot);
    createLayer(g->scene.slots[3], 40, 40);
    // Slot 3 has no op 73: a duration of 0 would end the process in its first tween frame (10022561), so give it
    // one.
    g->anim.tween[3].duration = 1000;
    for (int i = 0; i < 4; ++i) animFrame(*g, 0);  // 72 [2], 73 [2], 72 [3], 73 [2]
    CHECK_EQ(g->anim.tween[2].w1, 20);  // 50 % of slot 3's 40 x 40
    CHECK_EQ(g->anim.tween[2].h1, 20);
    animFrame(*g, 0);  // 74
    CHECK_EQ(g->anim.tween[2].running, 1);
    g->clock().advance(50);
    g->updateFrame();
    CHECK(animIs(animOps(*g, kAnimSlot), 0, {-50, 0, 0, 0, 0, 0, 100, 50}, 0xff));
    g->clock().advance(50);
    g->updateFrame();
    CHECK_EQ(g->anim.tween[2].running, 0);
    CHECK_EQ(g->scene.rect[2].y, 40);
    // Hiver keeps y0 for the hop.
    auto h = animGame(s);
    createLayer(h->scene.slots[2], 100, 50);
    createLayer(h->scene.slots[3], 40, 40);
    h->anim.tween[3].duration = 1000;
    for (int i = 0; i < 5; ++i) animFrame(*h, 0);
    CHECK_EQ(h->anim.tween[2].w1, 50);  // its own layer
    h->clock().advance(100);
    h->updateFrame();
    CHECK_EQ(h->scene.rect[2].y, 20);
    CHECK(!g->crashed() && !h->crashed());
}

void testPartialAnim() {
    testAnimScripts();
    testAnimBalloons();
    testAnimPulses();
    testAnimMotions();
    testAnimFrames();
    testAnimTweens();
    testAnimCurves();
    testAnimFaults();
    testAnimPrintemps();
}
// ===== partial-anim end =====

// ===== partial-search (ops_misc.cpp search part) begin =====
// A made-up Hiver Script.dll with a second section over 0x1006d000..0x1007a000, where Hiver's search reads its
// names (the cursor picture, the mask name format, the SE) and its script tables. Made-up names only.
struct PsDll {
    Bytes pe = madeUpPe(0x599f3338);
    PsDll() {
        pe[0x86] = 2;
        const size_t sec = 0x98 + 0xe0 + 40;
        std::memcpy(&pe[sec], ".data", 5);
        nyan::writeLE32(&pe[sec + 8], 0xd000);
        nyan::writeLE32(&pe[sec + 12], 0x6d000);
        nyan::writeLE32(&pe[sec + 16], 0xd000);
        nyan::writeLE32(&pe[sec + 20], 0x400);
        pe.resize(0x400 + 0xd000, 0);
        wide(0x10070370, "c.bmp");      // the cursor picture
        wide(0x100703ec, "m%02d.bin");  // the mask name format
        ascii(0x1006e908, "e");         // the hotspot SE
        dword(0x100790f4 + 4 * 1, 0x10079800);  // the hit table: search 1's script
        ascii(0x10079800, "h.s");
        dword(0x100790f4 + 4 * 2, 0);           // search 2: NULL
        dword(0x100790f4 + 4 * 3, 0x1234);      // search 3: a small integer
    }
    size_t at(uint32_t va) const { return 0x400 + (va - 0x1006d000); }
    void ascii(uint32_t va, const std::string& s) { std::memcpy(&pe[at(va)], s.c_str(), s.size() + 1); }
    void wide(uint32_t va, const std::string& s) {
        for (size_t i = 0; i <= s.size(); ++i) {
            pe[at(va) + 2 * i] = static_cast<uint8_t>(i < s.size() ? s[i] : 0);
            pe[at(va) + 2 * i + 1] = 0;
        }
    }
    void dword(uint32_t va, uint32_t v) { nyan::writeLE32(&pe[at(va)], v); }
};

std::shared_ptr<GameFiles> psGame(const std::vector<std::pair<std::string, Bytes>>& scripts,
                                  std::map<std::string, Bytes> loose) {
    std::vector<MadeUpEntry> entries;
    for (const auto& [name, bytes] : scripts) {
        Bytes stored = bytes;
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        entries.push_back({name, stored});
    }
    loose["script.iga"] = buildArchive(entries);
    loose["plugin/Script.dll"] = PsDll().pe;
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::move(loose)));
}

// A 1280 x 720 mask: hotspot 3 over x, y 100..199, a 7 at row 101's x 5, a 9 in the last byte.
Bytes psMask() {
    Bytes m(0xe1000, 0);
    for (int y = 100; y < 200; ++y) std::fill_n(m.begin() + y * 0x500 + 100, 100, uint8_t{3});
    m[101 * 0x500 + 5] = 7;
    m.back() = 9;
    return m;
}

Bytes psSearch(uint8_t number) { return Bytes{0x5d, 0x04, number, 0x00, 0x5a, 0x04, 0x00, 0x00}; }

// Op 60 with all 20 entries at 0x54 (a halt) but entry 2 at 0x58 (flag 5 = 9, then a halt).
Bytes psJumpScript() {
    Bytes h = {0x60, 0x54, 0x00, 0x00};
    for (int i = 0; i < 20; ++i) put32le(h, i == 2 ? 0x58 : 0x54);
    h.insert(h.end(), {0x5a, 0x04, 0x00, 0x00, 0x61, 0x04, 0x05, 0x09, 0x5a, 0x04, 0x00, 0x00});
    return h;
}

// UpdateFrame `frames` times (the interpreter runs one instruction a frame).
void psRun(Game& g, int frames) {
    for (int i = 0; i < frames; ++i) g.updateFrame();
}

bool psErrorHas(Game& g, const std::string& what) {
    for (const auto& e : g.diagnostics().errors) {
        if (e.find(what) != std::string::npos) return true;
    }
    return false;
}

void psTestHitAndClick() {
    // Hiver: op 5d, the search screen (state 0x25) with its mask; the hover from the mask byte under the
    // pointer, the cursor drawn; a click loads the search's script from the hit table, whose op 60 jumps by the
    // hotspot clicked (mask value - 1).
    Game g(psGame({{"s.s", psSearch(1)}, {"h.s", psJumpScript()}}, {{"m01.bin", psMask()}}));
    SearchState& s = g.misc.search;
    g.startScript("s.s");
    g.mouseMove(150, 150);
    for (int i = 0; i < 3; ++i) g.updateFrame();
    CHECK_EQ(g.state(), 0x25);
    CHECK_EQ(s.sub, 2);
    CHECK_EQ(s.number, 1);
    CHECK_EQ(s.hover, 3);
    CHECK_EQ(s.cursorShown, 1);
    CHECK(s.cursor.exists);
    // Frame 1 of the cursor (a hotspot) at the pointer - (10, 0x32); showing the cursor moved the pointer to
    // (x + 1, y + 1).
    bool cursorDrawn = false;
    for (const DrawOp& d : g.frame().ops) {
        if (d.dx == 141 && d.dy == 101 && d.dw == 0x46 && d.dh == 0x38 && d.sx == 0x46 && d.sw == 0x46) cursorDrawn = true;
    }
    CHECK(cursorDrawn);
    // x is not checked: 1285 on row 100 is row 101's byte 5; past the buffer's end (y 700, x 25600) 0.
    g.mouseMove(1285, 100);
    g.updateFrame();
    CHECK_EQ(s.hover, 7);
    g.mouseMove(25599, 700);
    g.updateFrame();
    CHECK_EQ(s.hover, 9);
    g.mouseMove(25600, 700);
    g.updateFrame();
    CHECK_EQ(s.hover, 0);
    // Out of the band 16..700: the cursor is put away and the hover kept.
    g.mouseMove(150, 701);
    g.updateFrame();
    CHECK_EQ(s.cursorShown, 0);
    g.mouseMove(150, 150);
    g.mouseButtons(1, 150, 150);
    g.updateFrame();
    g.mouseButtons(0, 150, 150);
    CHECK_EQ(s.selected, 2);
    CHECK(!s.cursor.exists);
    CHECK_EQ(s.active, 0);
    CHECK_EQ(g.interp().scriptName, std::string("h.s"));
    for (int i = 0; i < 3; ++i) g.updateFrame();
    CHECK_EQ(s.flags[5], 9);
    CHECK_EQ(g.state(), states::Halt);
    CHECK(g.diagnostics().errors.empty());
}

void psTestTableFaults() {
    // The hit table's NULL and small-integer entries: the loader's strlen is an access violation: the game ends.
    for (const uint8_t number : {uint8_t{2}, uint8_t{3}}) {
        Game g(psGame({{"s.s", psSearch(number)}}, {{"m02.bin", psMask()}, {"m03.bin", psMask()}}));
        g.startScript("s.s");
        g.mouseMove(150, 150);
        for (int i = 0; i < 3; ++i) g.updateFrame();
        CHECK_EQ(g.misc.search.hover, 3);
        g.mouseButtons(1, 150, 150);
        CHECK(!g.updateFrame());
        CHECK(g.crashed());
        CHECK(!g.running());
        CHECK_EQ(g.diagnostics().errors.size(), 1u);
        CHECK(psErrorHas(g, "script entry"));
        CHECK(psErrorHas(g, "access violation"));
    }
}

void psTestMaskSpill() {
    // A mask file longer than the buffer: the read goes on over the globals after it (0x10b2afb8..): op 22's
    // header copy, the choice particles and their clock take the bytes; from the engine pointers (0x10b2b490) on,
    // a diagnosed fault.
    Bytes m = psMask();
    Bytes spill(0x442, 0);
    std::copy_n(Bytes{1, 2, 3, 4}.begin(), 4, spill.begin() + 0xc);               // 0x10b2afc4: op 22's header
    spill[0x2a] = 0x34;                                                            // 0x10b2afe2: particle 1's size
    spill[0x2b] = 0x12;
    std::copy_n(Bytes{0x78, 0x56, 0x34, 0x12}.begin(), 4, spill.begin() + 0x274);  // 0x10b2b22c: the clock
    spill[0x440] = 5;                                                              // 0x10b2b3f8: particle 0's kind
    m.insert(m.end(), spill.begin(), spill.end());
    Game g(psGame({{"s.s", psSearch(1)}}, {{"m01.bin", m}}));
    g.choice.particles[3].x = 77;  // 0x10b2b236: overwritten with 0
    g.startScript("s.s");
    for (int i = 0; i < 3; ++i) g.updateFrame();
    CHECK_EQ(g.state(), 0x25);
    CHECK_EQ(readGlobalDword(g, 0x10b2afc4).value, 0x04030201u);
    CHECK_EQ(g.choice.particles[1].size, 0x1234);
    CHECK_EQ(g.choice.particleTime, 0x12345678u);
    CHECK_EQ(g.choice.particles[0].kind, 5);
    CHECK_EQ(g.choice.particles[3].x, 0);
    CHECK(g.diagnostics().errors.empty());
    // Up to 0x10b2b48f: no fault; zeros over the three closed screens' pointers (0) change nothing; one byte more
    // reaches the state block's pointer.
    for (const size_t extra : {size_t{0x4e4}, size_t{0x4e5}}) {
        Bytes big(0xe1000 + extra, 0);
        Game b(psGame({{"s.s", psSearch(1)}}, {{"m01.bin", big}}));
        b.startScript("s.s");
        for (int i = 0; i < 3; ++i) b.updateFrame();
        const bool fault = extra == 0x4e5;
        CHECK_EQ(b.state(), fault ? states::Halt : 0x25);
        CHECK_EQ(b.misc.search.maskFault, fault);
        CHECK_EQ(b.diagnostics().errors.size(), fault ? 1u : 0u);
        if (fault) CHECK(psErrorHas(b, "engine's globals: 0x10b2b49c is the state object's pointer"));
        if (fault) CHECK(psErrorHas(b, "(B:"));
    }
}

void psTestWindowReach() {
    // Ops 61 (write, +0x178b + u8), 5f (read, +0x178b + s8) and 64 (read, +0x1807 + s8) on the fields their
    // unchecked indices reach. A jump taken skips a variable set: variables 1..5 stay 0.
    Bytes s = {0x61, 0x04, 0x16, 0x03,   // +0x17a1, the sub-state
               0x61, 0x04, 0x2a, 0x12,   // +0x17b5: rectangle 0's left, byte 1
               0x61, 0x04, 0x6d, 0x21,   // +0x17f8 (SaveData::panel19cc)
               0x61, 0x04, 0x81, 0x22,   // +0x180c (SaveData::panel19e0[0])
               0x61, 0x04, 0x91, 0x23,   // +0x181c (SaveData::panel19f0)
               0x61, 0x04, 0xa0, 0x24,   // +0x182b: a byte nothing else writes
               0x61, 0x04, 0x1a, 0x25};  // +0x17a5: padding
    auto jumpIf = [&](uint8_t op, uint8_t index, uint8_t value, uint32_t var) {
        const uint32_t past = static_cast<uint32_t>(s.size()) + 16;
        s.insert(s.end(), {op, 0x08, index, value});
        put32le(s, past);
        s.insert(s.end(), {0x04, 0x08, static_cast<uint8_t>(var), 0x00});
        put32le(s, 1);
    };
    jumpIf(0x5f, 0x1a, 0x25, 1);  // +0x17a5 == 0x25
    jumpIf(0x64, 0x24, 0x24, 2);  // +0x1807 + 0x24 = +0x182b
    // (+0x178b - 0x60 = +0x172b, never written, is the heap's byte: B, testStop3_port.)
    jumpIf(0x64, 0x9a, 0x03, 4);  // +0x1807 - 0x66 = +0x17a1
    jumpIf(0x5f, 0x61, 0x00, 5);  // +0x17ec: the cursor pointer's low byte, no layer
    s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
    Game g(madeUpGame({{"s.s", s}}));
    g.startScript("s.s");
    psRun(g, 20);
    CHECK_EQ(g.state(), states::Halt);
    for (uint32_t v = 1; v <= 5; ++v) CHECK_EQ(g.var(v), 0);
    SearchState& st = g.misc.search;
    CHECK_EQ(st.sub, 3);
    CHECK_EQ(st.rects[0].left, 0x1200);
    CHECK_EQ(g.saveData.panel19cc, 0x21);
    CHECK_EQ(g.saveData.panel19e0[0], 0x22);
    CHECK_EQ(g.saveData.panel19f0, 0x23);
    CHECK_EQ(st.loose[0x182b - 0x170b], 0x24);
    CHECK_EQ(st.loose[0x17a5 - 0x170b], 0x25);
    CHECK(g.diagnostics().errors.empty());
}

void psTestWildPointer() {
    // Op 61 into a layer pointer: not a layer. Op 8b's DestroyLayer on the zero pointer made 0x00000055 reads
    // [0x59], never mapped: the game ends.
    {
        Game g(madeUpGame({{"s.s", Bytes{0x61, 0x04, 0x61, 0x55, 0x8b, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00}}}));
        g.startScript("s.s");
        psRun(g, 4);
        CHECK(g.crashed());
        CHECK_EQ(g.diagnostics().errors.size(), 1u);
        CHECK_EQ(g.interp().pc, 4u);
        CHECK_EQ(g.misc.search.wild[1].written, 1);
        CHECK(psErrorHas(g, "DestroyLayer"));
        CHECK(psErrorHas(g, "+0x17ec"));
        CHECK(psErrorHas(g, "0x00000055"));
    }
    // A zero into a zero pointer leaves it zero: op 8b runs.
    {
        Game g(madeUpGame({{"s.s", Bytes{0x61, 0x04, 0x61, 0x00, 0x8b, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00}}}));
        g.startScript("s.s");
        psRun(g, 4);
        CHECK_EQ(g.state(), 0x25);
        CHECK(g.misc.search.cursor.exists);
        CHECK(g.diagnostics().errors.empty());
    }
    // A live layer's four bytes all zero: the pointer is zero, the layer gone (never drawn or destroyed again).
    {
        Game g(madeUpGame({{"s.s", Bytes{0x61, 0x04, 0x61, 0x00, 0x61, 0x04, 0x62, 0x00, 0x61, 0x04, 0x63, 0x00,
                                          0x61, 0x04, 0x64, 0x00, 0x5a, 0x04, 0x00, 0x00}}}));
        g.misc.search.cursor.exists = true;
        g.startScript("s.s");
        psRun(g, 3);
        CHECK(g.misc.search.cursor.exists);  // three bytes 0: the address is still not zero (Guess)
        CHECK_EQ(g.misc.search.wild[1].written, 7);
        psRun(g, 3);
        CHECK(!g.misc.search.cursor.exists);
        CHECK_EQ(g.misc.search.wild[1].written, 0);
        CHECK(g.diagnostics().errors.empty());
    }
    // One of them: not the layer's address (0x??????00: the rest is the heap's); the search bar's cursor draw (while
    // the bar is up) reads [p + 0x40], which may be mapped: B, the error and state 6.
    {
        Game g(madeUpGame({{"s.s", Bytes{0x61, 0x04, 0x61, 0x00, 0x5a, 0x04, 0x00, 0x00}}}));
        g.misc.search.cursor.exists = true;
        g.misc.search.active = 1;
        g.misc.search.cursorShown = 1;
        g.startScript("s.s");
        psRun(g, 2);
        CHECK_EQ(g.misc.search.wild[1].written, 1);
        CHECK_EQ(g.state(), states::Halt);
        CHECK_EQ(g.diagnostics().errors.size(), 1u);
        CHECK(psErrorHas(g, "DrawLayerXYWHAlpha"));
    }
}

void psTestOp60Past() {
    // Op 60 by +0x1789: entries 0..19 at +4; 20 and up read the globals after the DLL's 84-byte copy (globals.hpp,
    // testOpHeaders): Hiver's 20 op 4d's copy (no op 4d has run: 0), Printemps' 25 particles 0 and 1's steps.
    Bytes h = {0x60, 0x54, 0x00, 0x00};
    for (int i = 0; i < 20; ++i) put32le(h, 0x54 + 4 * static_cast<uint32_t>(i == 19));
    h.insert(h.end(), {0x5a, 0x04, 0x00, 0x00, 0x04, 0x08, 0x01, 0x00});
    put32le(h, 1);
    h.insert(h.end(), {0x5a, 0x04, 0x00, 0x00});
    {
        Game g(madeUpGame({{"h.s", h}}));
        g.misc.search.selected = 19;
        g.startScript("h.s");
        psRun(g, 4);
        CHECK_EQ(g.var(1), 1);
        CHECK(g.diagnostics().errors.empty());
    }
    for (const uint32_t stamp : {0x599f3338u, 0x53362fbcu}) {
        Game g(madeUpGame({{"h.s", h}}, stamp));
        g.misc.search.selected = stamp == 0x599f3338u ? 20 : 25;
        g.choice.particles[0].step = 0x58;
        g.startScript("h.s");
        psRun(g, 4);
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.var(1), stamp == 0x599f3338u ? 0 : 1);
    }
}

void psTestOlderResume() {
    // Printemps', Ete's and Automne's op 8b: three layers made, state 0x24, which is their switch's default:
    // nothing runs, nothing is drawn for it.
    for (const uint32_t stamp : {0x53362fbcu, 0x55129944u, 0x57271576u}) {
        Game g(madeUpGame({{"s.s", Bytes{0x8b, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00}}}, stamp));
        g.startScript("s.s");
        for (int i = 0; i < 3; ++i) g.updateFrame();
        const SearchState& s = g.misc.search;
        CHECK_EQ(g.state(), 0x24);
        CHECK_EQ(g.interp().pc, 4u);
        CHECK(s.layer17f0.exists && s.cursor.exists && s.layer17f4.exists);
        CHECK_EQ(s.sub, 2);
        CHECK_EQ(s.active, 1);
        CHECK(g.diagnostics().errors.empty());
    }
}

void testPartialSearch() {
    psTestHitAndClick();
    psTestTableFaults();
    psTestMaskSpill();
    psTestWindowReach();
    psTestWildPointer();
    psTestOp60Past();
    psTestOlderResume();
}
// ===== partial-search end =====

// ===== partial-misc (ops_misc.cpp notebook, movie and credits parts) begin =====
// A made-up game: wide strings in a .data section at 0x10060000.., the scripts in script.iga, loose files.
std::shared_ptr<GameFiles> pmGame(uint32_t timestamp, const std::vector<std::pair<uint32_t, std::string>>& wide,
                                  const std::vector<std::pair<std::string, Bytes>>& scripts,
                                  const std::map<std::string, Bytes>& files = {}) {
    Bytes pe = madeUpPe(timestamp);
    pe[0x86] = 2;
    const size_t sec = 0x98 + 0xe0 + 40;
    std::memcpy(&pe[sec], ".data", 5);
    nyan::writeLE32(&pe[sec + 8], 0x20000);
    nyan::writeLE32(&pe[sec + 12], 0x60000);
    nyan::writeLE32(&pe[sec + 16], 0x20000);
    nyan::writeLE32(&pe[sec + 20], 0x400);
    pe.resize(0x400 + 0x20000, 0);
    for (const auto& [va, str] : wide) {
        for (size_t i = 0; i < str.size(); ++i) pe[0x400 + (va - 0x10060000u) + 2 * i] = static_cast<uint8_t>(str[i]);
    }
    std::vector<MadeUpEntry> entries;
    for (const auto& [name, bytes] : scripts) {
        Bytes stored = bytes;
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        entries.push_back({name, stored});
    }
    std::map<std::string, Bytes> all = files;
    all["script.iga"] = buildArchive(entries);
    all["plugin/Script.dll"] = pe;
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(all));
}

// A made-up MPEG-1 system stream start: a pack header, a system header, then a video packet whose payload opens
// with a sequence header of the given size.
Bytes pmStream(int w, int h) {
    Bytes b = {0x00, 0x00, 0x01, 0xba, 0x21, 0x00, 0x01, 0x00, 0x01, 0x80, 0x1b, 0x91,
               0x00, 0x00, 0x01, 0xbb, 0x00, 0x0c, 0x80, 0x1b, 0x91, 0x04, 0xe1, 0xff,
               0xe0, 0xe0, 0x2e, 0xc0, 0xc0, 0x20,
               0x00, 0x00, 0x01, 0xe0, 0x00, 0x20, 0x60, 0x2e, 0x31, 0x00, 0x05, 0x4f, 0x29};
    b.insert(b.end(), {0x00, 0x00, 0x01, 0xb3, static_cast<uint8_t>(w >> 4),
                       static_cast<uint8_t>(((w & 0xf) << 4) | ((h >> 8) & 0xf)), static_cast<uint8_t>(h & 0xff),
                       0x14, 0xff, 0xff, 0xe0, 0xa0});
    b.resize(b.size() + 40, 0x55);
    return b;
}

const DrawOp* pmMovieOp(const Game& g) {
    for (const DrawOp& op : g.frame().ops)
        if (op.source.kind == LayerSource::Kind::Movie) return &op;
    return nullptr;
}

void testPartialMiscMovie() {
    // The sequence header's 12-bit sizes, anywhere in the first 64 KiB; none, no size.
    int w = 0, h = 0;
    CHECK(mpegSequenceSize(MemoryFile(pmStream(0x2c1, 0x1e1)), w, h));
    CHECK_EQ(w, 0x2c1);
    CHECK_EQ(h, 0x1e1);
    CHECK(!mpegSequenceSize(MemoryFile(Bytes(100, 0x55)), w, h));
    Bytes late(0x10000 - 4, 0x55);
    const Bytes tail = pmStream(0x40, 0x30);
    late.insert(late.end(), tail.begin() + 43, tail.end());  // the code straddles the 64 KiB limit
    CHECK(!mpegSequenceSize(MemoryFile(late), w, h));

    // loadMovieLayer: a .mpg with a sequence header takes the decoder's size, (w + 15) & ~15 x (h + 3) & ~3; a
    // missing file (recorded) or a name that is not .mpg keeps CreateLayer's 32 x 32.
    const std::map<std::string, Bytes> files = {{"video/a.mpg", pmStream(0x2c1, 0x1e1)},
                                                {"video/c.avi", pmStream(0x2c1, 0x1e1)}};
    Game g(pmGame(0x599f3338, {}, {{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, files));
    MiscLayer l;
    createLayer(l, 0x20, 0x20);
    loadMovieLayer(g, l, "video/a.mpg");
    CHECK_EQ(l.width, 0x2d0);
    CHECK_EQ(l.height, 0x1e4);
    CHECK_EQ(l.image, std::string("video/a.mpg"));
    createLayer(l, 0x20, 0x20);
    loadMovieLayer(g, l, "video/b.mpg");
    CHECK_EQ(l.width, 0x20);
    CHECK_EQ(l.height, 0x20);
    CHECK(g.diagnostics().missingAssets.count("video/b.mpg") == 1);
    createLayer(l, 0x20, 0x20);
    loadMovieLayer(g, l, "video/c.avi");
    CHECK_EQ(l.width, 0x20);
    MiscLayer none;  // LoadImageLayer on a null layer returns at once: nothing opened
    loadMovieLayer(g, none, "video/d.mpg");
    CHECK(!none.exists);
    CHECK(g.diagnostics().missingAssets.count("video/d.mpg") == 0);

    // Op b2 in Hiver: movie 1 (dword 0) is the name at 0x1006f1b0; state 0x1a draws the layer at its own size
    // once it plays. Movie 2 (0x1006f1cc) is missing: the layer stays 32 x 32 (drawn, transparent).
    for (int movie : {1, 2}) {
        const Bytes s = {0xb2, 0x08, 0x00, 0x00, static_cast<uint8_t>(movie - 1), 0x00, 0x00, 0x00,
                         0x5a, 0x04, 0x00, 0x00};
        Game m(pmGame(0x599f3338, {{0x1006f1b0, "video/a.mpg"}, {0x1006f1cc, "video/b.mpg"}}, {{"m.s", s}}, files));
        m.setConfigByte(0xcf, 0);
        m.startScript("m.s");
        m.updateFrame();  // b2
        CHECK_EQ(m.state(), states::Movie);
        const DrawOp* op = nullptr;
        for (int i = 0; i < 4 && !op; ++i) {
            m.updateFrame();
            op = pmMovieOp(m);
        }
        CHECK(op != nullptr);
        if (!op) continue;
        const int32_t ew = movie == 1 ? 0x2d0 : 0x20, eh = movie == 1 ? 0x1e4 : 0x20;
        CHECK(sameRects(*op, {0, 0, ew, eh, 0, 0, ew, eh}));
        CHECK_EQ(op->source.width, ew);
        CHECK_EQ(op->source.movie, movie);
        CHECK_EQ(m.misc.movie.layer.width, ew);
    }
}

void testPartialMiscNotebook() {
    // Hiver: 66 twice for id 7 (the name restored, no second list entry), 66 for id 5 after a stale list[1] of 5
    // (the inclusive scan finds it: no insert), 68 (no new flag), 6b, 6e, 7c, 78 / 79 (byte 2), 5b (entry 3, and
    // entry 255 = I+0x4f8), b9 at counter 255 (wraps to 0) and at 100 (T[100] is the counter).
    const Bytes s = {0x66, 0x04, 0x07, 0x09, 0x66, 0x04, 0x07, 0x03, 0x66, 0x04, 0x05, 0x01, 0x68, 0x04, 0x0a, 0x02,
                     0x6b, 0x04, 0x0b, 0x04, 0x6e, 0x04, 0x0c, 0x06, 0x7c, 0x04, 0x0c, 0x08, 0x78, 0x04, 0x11, 0x22,
                     0x79, 0x04, 0x33, 0x44, 0x5b, 0x04, 0x03, 0x01, 0x5b, 0x04, 0xff, 0x02, 0xb9, 0x04, 0x11, 0x22,
                     0xb9, 0x04, 0xaa, 0xbb, 0x5a, 0x04, 0x00, 0x00};
    for (uint32_t stamp : {0x599f3338u, 0x57271576u}) {
        Game g(madeUpGame({{"n.s", s}}, stamp));
        const bool hiver = g.volume() == Volume::Hiver;
        NotebookState& nb = g.misc.notebook;
        g.startScript("n.s");
        g.updateFrame();
        CHECK_EQ(nb.name[7], 9);
        CHECK_EQ(nb.isNew[7], 1);
        CHECK_EQ(nb.list[0], 7);
        CHECK_EQ(nb.count, 1);
        g.updateFrame();
        CHECK_EQ(nb.name[7], 3);
        CHECK_EQ(nb.count, 1);
        nb.list[1] = 5;  // a stale byte at list[count]
        g.updateFrame();
        CHECK_EQ(nb.name[5], 1);
        CHECK_EQ(nb.isNew[5], 1);
        CHECK_EQ(nb.count, 1);  // found by the inclusive scan
        g.updateFrame();
        CHECK_EQ(nb.sex[10], 2);
        CHECK_EQ(nb.isNew[10], 0);
        g.updateFrame();
        CHECK_EQ(nb.variant[11], 4);
        CHECK_EQ(nb.isNew[11], 1);
        g.updateFrame();
        CHECK_EQ(nb.proofVariant[12], 6);
        CHECK_EQ(nb.proofNew[12], 1);
        CHECK_EQ(nb.proofList[0], 12);
        CHECK_EQ(nb.proofCount, 1);
        g.updateFrame();
        CHECK_EQ(nb.acquisition[12], 8);
        g.updateFrame();
        CHECK_EQ(nb.correlation, 0x11);
        g.updateFrame();
        CHECK_EQ(nb.relationship, 0x33);
        g.updateFrame();
        CHECK_EQ(nb.mapFlags[3], 1);
        g.updateFrame();
        CHECK_EQ(g.interp().creditsEnding, hiver ? 2 : 0);
        CHECK_EQ(nb.mapFlags[255], hiver ? 0 : 2);
        nb.diary[200] = 255;
        g.updateFrame();
        // D[255] and T[255] lie past the diary: op 62's LOGFONT's last header byte and a heap byte (the byte view).
        const uint32_t d = g.volume() == Volume::Printemps ? 0x1618 : g.volume() == Volume::Ete ? 0x1440 : 0x1444;
        CHECK_EQ(readInterpByte(g, d + 255, "the test"), 0x11);
        CHECK_EQ(readInterpByte(g, d + 355, "the test"), 0x22);
        CHECK_EQ(nb.diary[200], 0);
        nb.diary[200] = 100;
        g.updateFrame();
        CHECK_EQ(nb.diary[100], 0xaa);
        CHECK_EQ(nb.diary[200], 0xbc);  // T[100] = 0xbb is the counter, then incremented
        CHECK_EQ(g.state(), states::Run);
    }
}

// A b2 for movie number n (its dword n - 1), then a halt.
Bytes pmMovieScript(uint32_t n) {
    Bytes s = {0xb2, 0x08, 0x00, 0x00};
    put32le(s, n - 1);
    s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
    return s;
}

void testPartialMiscSeen() {
    // The seen flag's index wraps as the DLL's 32-bit address does: Hiver's b2 with the movies off (config + 0xcf)
    // marks seen[n] at config + (0x10a60 + n) mod 2^32, here config + 0x200, and goes on.
    {
        const uint32_t n = 0x200u - 0x10a60u;
        Game g(madeUpGame({{"m.s", pmMovieScript(n)}}));
        g.setConfigByte(0xcf, 1);
        g.startScript("m.s");
        g.updateFrame();
        CHECK_EQ(g.configByte(0x200), 1);
        CHECK_EQ(static_cast<uint32_t>(g.misc.movie.number), n);
        CHECK_EQ(g.state(), states::Run);
        CHECK(g.diagnostics().errors.empty());
    }
    // Past the block (Hiver n = 0x74, config + 0x10ad4: the quit dialog's previous-button byte 0x1008ba8c): the b2's
    // read cannot fault and its byte decides nothing without a fast-forward, so the movie starts; its number is
    // stored. The store of 1 at the movie's end lands on that byte (globals.hpp) and the game runs on.
    {
        Game g(madeUpGame({{"m.s", pmMovieScript(0x74)}}));
        g.setConfigByte(0xcf, 0);
        g.startScript("m.s");
        g.updateFrame();
        CHECK_EQ(g.state(), states::Movie);
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.misc.movie.number, 0x74);
        for (int i = 0; i < 3; ++i) g.updateFrame();
        g.misc.movieFinished(g);
        g.updateFrame();  // sub-state 2 sees the end
        CHECK_EQ(g.boot.quit.previous, 0);
        g.updateFrame();  // sub-state 3's store
        CHECK_EQ(g.boot.quit.previous, 1);
        CHECK(g.state() != states::Halt);
        CHECK(g.diagnostics().errors.empty());
        CHECK(!g.crashed());
    }
    // Automne's b2 tests the fixed seen[1] and plays any number; the movie state's seen[0x75] (config + 0x10ad4) is
    // past the block, the quit dialog's previous byte: sub-state 2's read of it decides nothing without a right click
    // or Ctrl, so neither number stops there.
    for (uint32_t n : {0x75u, 0x74u}) {
        Game g(madeUpGame({{"m.s", pmMovieScript(n)}}, 0x57271576));
        g.setConfigByte(0xcf, 0);
        g.startScript("m.s");
        for (int i = 0; i < 6; ++i) g.updateFrame();
        CHECK_EQ(g.state(), states::Movie);
        CHECK(g.diagnostics().errors.empty());
    }
}

void testPartialMisc() {
    testPartialMiscMovie();
    testPartialMiscNotebook();
    testPartialMiscSeen();
    // The statuses this sweep settled.
    Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
    for (uint8_t op : {0x5b, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6e, 0x78, 0x79, 0x7b, 0x7c, 0x7d, 0xb9, 0xb2, 0xb3})
        CHECK_EQ(std::string(g.opcodeStatus(op)), std::string("Done (EXE)"));
}
// ===== partial-misc end =====

// ===== partial-sound (ops_sound.cpp, sound_out.cpp) begin =====
// A made-up stream as the decoder's open sets it up for a 44100 Hz stereo file (testSoundOutput): blockAlign 4,
// 176400 bytes a second, segments of 33076 bytes.
SoundChannel partialSoundStereo() {
    SoundChannel c;
    c.rate = 44100;
    c.channels = 2;
    c.blockAlign = 4;
    c.bytesPerSecond = 176400;
    c.segmentBytes = 33076;
    return c;
}

void testPartialSoundVolume() {
    // Sound.dll's SetVolume (0x1000b6c0): trunc(log10(v / 100) * 20 * 100), v held to 0..100 with signed compares,
    // 0 for log10(0)'s -inf held to -10000.
    CHECK_EQ(SoundChannel::attenuationOf(0), -10000);
    CHECK_EQ(SoundChannel::attenuationOf(1), -4000);
    CHECK_EQ(SoundChannel::attenuationOf(2), -3397);
    CHECK_EQ(SoundChannel::attenuationOf(10), -2000);
    CHECK_EQ(SoundChannel::attenuationOf(25), -1204);
    CHECK_EQ(SoundChannel::attenuationOf(50), -602);
    CHECK_EQ(SoundChannel::attenuationOf(86), -131);  // -131.0031: the nearest any value comes to an integer
    CHECK_EQ(SoundChannel::attenuationOf(99), -8);
    CHECK_EQ(SoundChannel::attenuationOf(100), 0);
    CHECK_EQ(SoundChannel::attenuationOf(-5), -10000);
    CHECK_EQ(SoundChannel::attenuationOf(-2147483647 - 1), -10000);
    CHECK_EQ(SoundChannel::attenuationOf(150), 0);
    CHECK_EQ(SoundChannel::attenuationOf(2147483647), 0);
    // The table is the formula: every step is at least 0.0031 from an integer, so any correct log10 agrees.
    for (int v = 1; v <= 100; ++v)
        CHECK_EQ(SoundChannel::attenuationOf(v), static_cast<int32_t>(std::trunc(std::log10(v / 100.0) * 20.0 * 100.0)));
    for (int v = 1; v <= 100; ++v) CHECK(SoundChannel::attenuationOf(v) > SoundChannel::attenuationOf(v - 1));
}

void testPartialSoundSamples() {
    // ov_read's 16-bit conversion: times 32768, FISTP to nearest (ties to even), held to -32768..32767.
    CHECK_EQ(SoundChannel::pcm16(0.0f), 0);
    CHECK_EQ(SoundChannel::pcm16(0.5f), 16384);
    CHECK_EQ(SoundChannel::pcm16(-0.5f), -16384);
    CHECK_EQ(SoundChannel::pcm16(0.5f / 32768.0f), 0);
    CHECK_EQ(SoundChannel::pcm16(1.5f / 32768.0f), 2);
    CHECK_EQ(SoundChannel::pcm16(2.5f / 32768.0f), 2);
    CHECK_EQ(SoundChannel::pcm16(-1.5f / 32768.0f), -2);
    CHECK_EQ(SoundChannel::pcm16(-2.5f / 32768.0f), -2);
    CHECK_EQ(SoundChannel::pcm16(0.6f / 32768.0f), 1);
    CHECK_EQ(SoundChannel::pcm16(1.0f), 32767);
    CHECK_EQ(SoundChannel::pcm16(-1.0f), -32768);
    CHECK_EQ(SoundChannel::pcm16(1.25f), 32767);
    CHECK_EQ(SoundChannel::pcm16(-65536.0f), -32768);  // -2^31: FISTP stores it
    CHECK_EQ(SoundChannel::pcm16(65535.99609375f), 32767);  // 2^31 - 128 still fits
    // FISTP's integer indefinite (0x80000000) past 2^31 either way and for NaN: the clamp makes it -32768.
    CHECK_EQ(SoundChannel::pcm16(65536.0f), -32768);
    CHECK_EQ(SoundChannel::pcm16(1e10f), -32768);
    CHECK_EQ(SoundChannel::pcm16(-1e10f), -32768);
    CHECK_EQ(SoundChannel::pcm16(std::nanf("")), -32768);
}

void testPartialSoundEnd() {
    // dsound's cursor lag: (rate * 30 / 1000) frames, the division in whole frames first.
    SoundChannel c = partialSoundStereo();
    CHECK_EQ(c.latencyFrames(), 1323u);
    SoundChannel m;
    m.rate = 22050;
    m.channels = 1;
    m.blockAlign = 2;
    m.bytesPerSecond = 44100;
    m.segmentBytes = 8270;
    CHECK_EQ(m.latencyFrames(), 661u);  // 661.5
    m.rate = 11025;
    CHECK_EQ(m.latencyFrames(), 330u);  // 330.75
    // Held to half the buffer (16 segments), rounded down to a frame.
    c.segmentBytes = 400;  // half: 3200 bytes
    CHECK_EQ(c.latencyFrames(), 800u);
    SoundChannel six;
    six.rate = 44100;
    six.channels = 3;
    six.blockAlign = 6;
    six.segmentBytes = 601;  // half: 4808 bytes, 801 frames and 2 bytes
    CHECK_EQ(six.latencyFrames(), 801u);
    CHECK_EQ(SoundChannel{}.latencyFrames(), 0u);

    // When IsPlaying turns false: an empty one-shot stops at the first notification (33076 bytes, frame 8269), once
    // the voice has read that frame and the 1323 behind it: 9593 frames, 38372 bytes, 217.5 ms.
    c = partialSoundStereo();
    c.open = true;
    c.created = true;
    c.playing = true;
    c.playStart = 5000;
    CHECK_EQ(c.stopFrames(), 9593u);
    CHECK(c.playingAt(5000));
    CHECK(c.playingAt(5217));
    CHECK(!c.playingAt(5218));
    CHECK_EQ(c.state(5217), 2);
    CHECK_EQ(c.state(5218), 1);
    // Six segments of stream (testSoundOutput): stopped 50938 frames in, 1155.06 ms.
    c.dataBytes = 176576;
    CHECK(c.playingAt(6155));
    CHECK(!c.playingAt(6156));
    // A loop plays on; no buffer is -1.
    c.loop = true;
    CHECK(c.playingAt(5000 + 3600000));
    c.created = false;
    CHECK_EQ(c.state(5000), -1);
}

// Op 84 (WaitSe) on made-up scripts: no shipped script uses it.
void testPartialSoundWait() {
    const uint32_t stamps[] = {0x53362fbc, 0x55129944, 0x57271576, 0x599f3338};
    auto script = [](uint8_t slot) { return Bytes{0x84, 0x04, slot, 0x00, 0x5a, 0x04, 0x00, 0x00}; };
    for (uint32_t stamp : stamps) {
        // SE slot 0 (byte 2 = 0: I+0x25a4 = 1, the dword after the system SE's): the wait ends the frame Sound.dll's
        // state turns 1, then frees the object and runs on.
        Game g(madeUpGame({{"w.s", script(0)}}, stamp));
        g.startScript("w.s");
        SoundState& s = g.sound;
        SoundChannel c = partialSoundStereo();
        c.open = true;
        c.refs = 1;
        c.created = true;
        c.playing = true;
        c.playStart = g.now();
        s.channels.push_back(c);
        s.se(0).exists = true;
        s.se(0).channel = 0;
        const uint32_t t0 = g.now();
        g.updateFrame();  // op 84
        CHECK_EQ(g.state(), states::SeWait);
        CHECK_EQ(s.waitSlot, 1);
        CHECK_EQ(g.interp().waitSub, 0);
        g.updateFrame();
        CHECK_EQ(g.interp().waitSub, 1);
        g.clock().advance(t0 + 217 - g.now());
        g.updateFrame();
        CHECK_EQ(g.interp().waitSub, 1);
        g.clock().advance(1);
        g.updateFrame();  // GetState 1
        CHECK_EQ(g.interp().waitSub, 2);
        CHECK(s.se(0).exists);
        g.updateFrame();  // freed, state 2
        CHECK(!s.se(0).exists);
        CHECK_EQ(s.channels[0].refs, 0u);  // DestroySound: the stream kept in the cache
        CHECK_EQ(s.cache.size(), 1u);
        CHECK_EQ(g.interp().waitSub, 0);
        CHECK_EQ(g.state(), states::Run);
        g.updateFrame();
        CHECK_EQ(g.state(), states::Halt);
        CHECK(g.diagnostics().errors.empty());
    }

    // The voice (byte 2 = 3) with no handle (its file did not open) never ends; a click ends the wait and is used up.
    Game v(madeUpGame({{"w.s", script(3)}}));
    v.startScript("w.s");
    v.sound.voice().exists = true;
    v.updateFrame();
    CHECK_EQ(v.sound.waitSlot, 4);
    v.updateFrame();
    for (int i = 0; i < 5; ++i) {
        v.clock().advance(10000);
        v.updateFrame();
    }
    CHECK_EQ(v.interp().waitSub, 1);
    v.mouseButtons(1, 10, 10);
    v.updateFrame();
    CHECK_EQ(v.interp().waitSub, 2);
    CHECK(!v.input().left);
    v.updateFrame();
    CHECK(!v.sound.voice().exists);
    CHECK_EQ(v.state(), states::Run);

    // A looping SE in slot 1 (byte 2 = 1) never ends either; the wheel down ends the wait.
    Game w(madeUpGame({{"w.s", script(1)}}));
    w.startScript("w.s");
    SoundChannel l = partialSoundStereo();
    l.open = true;
    l.refs = 1;
    l.created = true;
    l.playing = true;
    l.loop = true;
    l.playStart = w.now();
    w.sound.channels.push_back(l);
    w.sound.se(1).exists = true;
    w.sound.se(1).channel = 0;
    w.updateFrame();
    w.updateFrame();
    w.clock().advance(600000);
    w.updateFrame();
    CHECK_EQ(w.interp().waitSub, 1);
    w.mouseWheel(-120);
    w.updateFrame();
    CHECK_EQ(w.interp().waitSub, 2);
    w.updateFrame();
    CHECK(!w.sound.se(1).exists);
    CHECK_EQ(w.state(), states::Run);

    // Under catch-up the op only moves on (to an EndFastForward, then Halt).
    Game f(madeUpGame({{"w.s", Bytes{0x84, 0x04, 0x00, 0x00, 0xba, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00}}}));
    f.startScript("w.s");
    f.interp().fastForward = true;
    f.updateFrame();
    CHECK_EQ(f.state(), states::Run);
    CHECK_EQ(f.interp().pc, 8u);
    CHECK_EQ(f.sound.waitSlot, 0);
    CHECK(f.diagnostics().errors.empty());

    // No object at the slot (the BGM, byte 2 = -2) and the never-set pointer (byte 2 = 2): sub-state 1 reads the
    // handle through NULL, an access violation, and the game ends. A byte past the six globals (byte 2 = 5): the DLL
    // calls through or frees what another global holds (unknown); diagnosed, halted.
    for (uint8_t slot : {uint8_t{0xfe}, uint8_t{2}, uint8_t{5}}) {
        Game b(madeUpGame({{"w.s", script(slot)}}));
        b.startScript("w.s");
        b.updateFrame();
        b.updateFrame();
        const bool running = b.updateFrame();
        CHECK(!b.diagnostics().errors.empty());
        if (slot == 5) {
            CHECK(running);
            CHECK(!b.crashed());
            CHECK_EQ(b.state(), states::Halt);
        } else {
            CHECK(!running);
            CHECK(b.crashed());
            CHECK(!b.running());
            CHECK(b.diagnostics().crash.find("access violation") != std::string::npos);
            CHECK_EQ(b.state(), states::SeWait);
        }
    }
}

void testPartialSound() {
    testPartialSoundVolume();
    testPartialSoundSamples();
    testPartialSoundEnd();
    testPartialSoundWait();
}
// ===== partial-sound end =====

// ===== partial-text (ops_text.cpp, read flags, skip and auto) begin =====
constexpr uint32_t kTextSa = 0x57271576, kTextSh = 0x599f3338;

// Op 00 with `text` as its field: Hiver's (the fan patch's strlen rule) NUL-padded to (strlen + 4) & ~3, the
// others' byte 3 long (`pad` extra NULs after the text).
Bytes textOp(const std::string& text, bool hiver, size_t pad = 1) {
    Bytes b = {0x00, 0x04, 0x00, 0x00};
    const size_t n = hiver ? (text.size() + 4) & ~size_t{3} : text.size() + pad;
    b[3] = static_cast<uint8_t>(n);
    b.insert(b.end(), text.begin(), text.end());
    b.resize(4 + n, 0);
    return b;
}

// Op ba (the fast-forward's end) and op 5a (state 6): a fast-forward stops there.
const Bytes kEndFast = {0xba, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00};

Bytes messageIdOp(uint32_t id) {
    Bytes b = {0x0c, 0x08, 0x00, 0x00};
    put32le(b, id);
    return b;
}

bool hasError(Game& g, const std::string& what) {
    for (const auto& e : g.diagnostics().errors) {
        if (e.find(what) != std::string::npos) return true;
    }
    return false;
}

// A made-up game at Initialize running `script` from its start, `frames` frames.
std::unique_ptr<Game> textGame(const Bytes& script, uint32_t stamp) {
    auto g = std::make_unique<Game>(madeUpGame({{"t.s", script}}, stamp));
    g->initialize();
    return g;
}

void runFrames(Game& g, int frames) {
    for (int i = 0; i < frames && g.state() != states::Halt; ++i) {
        g.updateFrame();
        g.clock().advance(16);
    }
}

// Two made-up lines, message ids 3 and 4, then the fast-forward's end: Automne's field rule, the text speed
// at 100 (the instant draw) so a line is down in its first frame.
std::unique_ptr<Game> twoLineGame(uint32_t stamp) {
    Bytes s;
    for (const uint32_t id : {3u, 4u}) {
        const Bytes m = messageIdOp(id);
        const Bytes line = textOp(id == 3 ? "ab" : "cd", stamp == kTextSh);
        s.insert(s.end(), m.begin(), m.end());
        s.insert(s.end(), line.begin(), line.end());
    }
    s.insert(s.end(), kEndFast.begin(), kEndFast.end());
    auto g = textGame(s, stamp);
    g->setConfigByte(4, 100);
    return g;
}

// Runs frames (16 ms each) with Ctrl held (the word 8 sent every frame, as the key repeat does) until the state
// leaves `from` or `frames` pass; the time it left, or 0.
uint32_t runUntilLeaves(Game& g, uint8_t from, int frames, bool ctrl = false) {
    for (int i = 0; i < frames; ++i) {
        if (ctrl) g.mouseButtons(8, 0, 0);
        g.updateFrame();
        if (g.state() != from) return g.now();
        g.clock().advance(16);
    }
    return 0;
}

void testSkipAuto() {
    // The skip test (all four FUN_1001e4a0: sh 1001e4a0, sp 1001b0b0, se 1001acb0, sa 1001b120): config + 3 == 1
    // skips everything, 0 only read lines, any other value nothing.
    {
        auto g = textGame(Bytes{0x5a, 0x04, 0, 0}, kTextSa);
        g->interp().messageId = 3;
        for (const uint8_t unread : {uint8_t{0}, uint8_t{1}, uint8_t{2}}) {
            for (const uint8_t read : {uint8_t{0}, uint8_t{1}}) {
                g->setConfigByte(3, unread);
                g->setReadFlag(3, read);
                g->interp().skip = true;
                CHECK_EQ(g->skipping(), unread == 1 || (unread == 0 && read == 1));
                g->interp().skip = false;
                CHECK(!g->skipping());
            }
        }
    }
    // Skip mode with config + 3 == 0 runs over a read line and stops at the first unread one (the ADV loop's
    // preamble, sh 10028d22..10028d41); with 1 it runs over both. The line ends set the read flags.
    for (const uint32_t stamp : {kTextSa, kTextSh}) {
        for (const uint8_t unread : {uint8_t{0}, uint8_t{1}}) {
            auto g = twoLineGame(stamp);
            g->setConfigByte(3, unread);
            g->setReadFlag(3, 1);
            g->startScript("t.s");
            g->interp().skip = true;
            runFrames(*g, 30);
            CHECK(g->diagnostics().errors.empty());
            CHECK_EQ(g->interp().messageId, 4u);
            if (unread == 0) {
                CHECK(!g->interp().skip);
                CHECK_EQ(g->state(), states::Text);
                CHECK_EQ(g->readFlag(4), 0);
            } else {
                CHECK(g->interp().skip);
                CHECK_EQ(g->state(), states::Halt);
                CHECK_EQ(g->readFlag(4), 1);
            }
        }
    }
    // Ctrl (sh FUN_10028b40, sp 10023c90, se 100240a0, sa 10024840) ends a line when config + 3 != 0 or the
    // line is read; at an unread line with config + 3 == 0 it does nothing (and its input is cleared).
    for (const uint32_t stamp : {kTextSa, kTextSh}) {
        for (const auto& [unread, read] : {std::pair<uint8_t, uint8_t>{0, 0}, {0, 1}, {1, 0}}) {
            Bytes s = messageIdOp(3);
            const Bytes line = textOp("ab", stamp == kTextSh);
            s.insert(s.end(), line.begin(), line.end());
            s.insert(s.end(), kEndFast.begin(), kEndFast.end());
            auto g = textGame(s, stamp);
            g->setConfigByte(4, 100);
            g->setConfigByte(3, unread);
            g->setReadFlag(3, read);
            g->startScript("t.s");
            runUntilLeaves(*g, states::Run, 10);
            CHECK_EQ(g->state(), states::Text);
            runUntilLeaves(*g, states::Text, 60, true);
            CHECK(g->diagnostics().errors.empty());
            if (unread == 0 && read == 0) {
                CHECK_EQ(g->state(), states::Text);
                CHECK_EQ(g->readFlag(3), 0);
            } else {
                CHECK(g->state() != states::Text);
                CHECK_EQ(g->readFlag(3), 1);
            }
        }
    }
    // Auto mode with no voice ends a line (100 - config + 8) * 30 ms after its end began, an unsigned `JBE`:
    // more than that many ms (sh 1002951e.., sp 100244b5.., se 10024953.., sa 1002510b..). Auto mode does not
    // stop at an unread line.
    for (const uint32_t stamp : {kTextSa, kTextSh}) {
        auto lineTime = [&](uint8_t speed) {
            Bytes s = messageIdOp(3);
            const Bytes line = textOp("ab", stamp == kTextSh);
            s.insert(s.end(), line.begin(), line.end());
            s.insert(s.end(), kEndFast.begin(), kEndFast.end());
            auto g = textGame(s, stamp);
            g->setConfigByte(4, 100);
            g->setConfigByte(8, speed);
            g->startScript("t.s");
            g->interp().autoMode = true;
            runUntilLeaves(*g, states::Run, 10);
            const uint32_t start = g->now();
            const uint32_t end = runUntilLeaves(*g, states::Text, 400);
            CHECK(g->interp().autoMode);
            CHECK_EQ(g->readFlag(3), 1);
            return end - start;
        };
        const uint32_t slow = lineTime(50), fast = lineTime(90), at100 = lineTime(100);
        CHECK(slow > fast + 1200 - 16 && slow < fast + 1200 + 16);
        CHECK(at100 < fast);
    }
    // A left click in the text state turns auto mode off and is used up there (FUN_1000b170 through
    // FUN_100118e0): the line waits on; the next click ends it.
    {
        Bytes s = messageIdOp(3);
        const Bytes line = textOp("ab", false);
        s.insert(s.end(), line.begin(), line.end());
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, kTextSa);
        g->setConfigByte(4, 100);
        g->setConfigByte(8, 0);  // 3000 ms
        g->startScript("t.s");
        g->interp().autoMode = true;
        runUntilLeaves(*g, states::Run, 10);
        runFrames(*g, 5);
        g->mouseButtons(1, 0x200, 0x100);
        g->updateFrame();
        g->clock().advance(16);
        g->mouseButtons(0, 0x200, 0x100);
        runFrames(*g, 3);
        CHECK(!g->interp().autoMode);
        CHECK_EQ(g->state(), states::Text);
        g->mouseButtons(1, 0x200, 0x100);
        runFrames(*g, 3);
        CHECK(g->state() != states::Text);
    }
    // The choice menu's cursor glide (sub-state 0x14) at t = 60: the CRT's sine of 150 degrees is the double
    // below 0.5, so an even distance lands one short of its half; at t = 0 the sine is 1.0.
    for (const uint32_t stamp : {kTextSa, kTextSh}) {
        struct Step {
            uint32_t ms;
            int wantX, wantY;
        };
        for (const auto& [ms, wantX, wantY] : {Step{134, 49, 50}, Step{0, 100, 101}}) {
            auto g = textGame(Bytes{0x5a, 0x04, 0, 0}, stamp);
            g->setState(states::Choice);
            g->choice.subState = 0x14;
            g->misc.glideTargetX = 0;
            g->misc.glideTargetY = 0;
            g->misc.glideStartX = 100;
            g->misc.glideStartY = 101;
            g->interp().waitStart = g->now() - ms;  // t = (ms * 0x5a) / 200
            g->updateFrame();
            CHECK(g->host.cursorMoved);
            CHECK_EQ(g->host.cursorX, wantX);
            CHECK_EQ(g->host.cursorY, wantY);
        }
    }
}

void testPartialText() {
    // The interface layers are made at Initialize (the interpreter's constructor), before any frame.
    {
        auto g = textGame(Bytes{0x5a, 0x04, 0, 0}, kTextSh);
        CHECK(g->text.interfaceLoaded);
        CHECK(g->text.message != nullptr);
        CHECK(g->text.nameLayer != nullptr);
    }
    // Hiver as installed: a fast-forwarded line with config + 0xcd == 1 reaches the fan patch's int3 (d3d9
    // 0x1001dc6d) after the count, the read flag and the name: the game ends.
    for (const uint8_t cut : {uint8_t{1}, uint8_t{0}}) {
        Bytes s = messageIdOp(7);
        const Bytes line = textOp("ab", true);
        s.insert(s.end(), line.begin(), line.end());
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, kTextSh);
        g->setConfigByte(0xcd, cut);
        g->setReadFlag(7, 1);
        g->text.name = std::string("n");
        g->startScript("t.s");
        g->interp().fastForward = true;
        const bool running = g->updateFrame();
        CHECK_EQ(g->text.backlogCount, 1);
        CHECK(!g->text.name.has_value());
        if (cut == 1) {
            // The process ends: UpdateFrame returns 0 from then on, and the host closes the game.
            CHECK(hasError(*g, "int3"));
            CHECK(!running);
            CHECK(g->crashed());
            CHECK(!g->running());
            CHECK(g->diagnostics().crash.find("int3") != std::string::npos);
            CHECK(!g->updateFrame());
        } else {
            CHECK(running);
            CHECK(!g->crashed());
            CHECK(g->diagnostics().errors.empty());  // no voice stop, the line ended: on to the halt
            CHECK(g->interp().pc >= 4u + line.size());
        }
    }
    // Automne: the original stops the voice there instead.
    {
        Bytes s = messageIdOp(7);
        const Bytes line = textOp("ab", false);
        s.insert(s.end(), line.begin(), line.end());
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, kTextSa);
        g->setReadFlag(7, 1);
        g->startScript("t.s");
        g->interp().fastForward = true;
        runFrames(*g, 3);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->text.backlogCount, 1);
        CHECK_EQ(g->readFlag(7), 1);
    }
    // Op 0c stops a fast-forward at an unread line when config + 3 (skip unread) is 0, not when it is 1.
    for (const uint8_t unread : {uint8_t{0}, uint8_t{1}}) {
        Bytes s = messageIdOp(9);
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, kTextSa);
        g->setConfigByte(3, unread);
        g->startScript("t.s");
        g->interp().fastForward = true;
        g->updateFrame();
        CHECK_EQ(g->interp().messageId, 9u);
        CHECK(!g->interp().fastForward);
        // Stopped after op 0c, or run on to op ba, which ends it.
        CHECK_EQ(g->interp().pc, (unread == 1 ? 12u : 8u));
        CHECK_EQ(g->state(), states::Run);
    }
    // The fast-forwarded name line takes strlen on the script's own bytes: a field with no NUL runs on into the
    // next instruction (here a halt's first two bytes).
    {
        Bytes s = {0x00, 0x04, 0x00, 0x04, 0x81, 0x94, 'X', 'Y', 0x5a, 0x04, 0x00, 0x00};
        auto g = textGame(s, kTextSa);
        g->startScript("t.s");
        g->interp().fastForward = true;
        g->updateFrame();
        CHECK(g->text.name.has_value());
        if (g->text.name) CHECK(*g->text.name == std::string("XY\x5a\x04"));
    }
    // The ruby builder (all four the same): a ruby with no '>' wraps its byte counter and runs off its stack.
    {
        auto g = textGame(textOp("<ab<xyz", false), kTextSa);
        g->startScript("t.s");
        runFrames(*g, 40);
        CHECK(hasError(*g, "no '>'"));
        CHECK(g->crashed());  // an access violation: the game ends
        CHECK(!g->running());
    }
    // A ruby of 0x80 bytes or more runs on over the start of the copy: its strlen goes on to the copy's end.
    {
        const std::string ruby(0x90, 'r');
        auto g = textGame(textOp("<ab<" + ruby + ">z", false), kTextSa);
        g->startScript("t.s");
        runFrames(*g, 60);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->text.rubies.size(), 1u);
        if (!g->text.rubies.empty()) {
            const std::string& r = g->text.rubies[0].text;
            CHECK_EQ(r.size(), size_t{0x80 + 0x90 + 2});
            CHECK(r.substr(r.size() - 2) == ">z");
        }
    }
    // Hiver as installed: the fan patch's AppendTextA detour reads [layer + 0x150] without a null test. Op 0c's
    // page redraw in window type 2 (no message layer) ends the game there; Automne's worker skips a null layer.
    for (const uint32_t stamp : {kTextSh, kTextSa}) {
        Bytes s = messageIdOp(5);
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, stamp);
        g->startScript("t.s");
        g->text.windowType = 2;
        g->text.message.reset();
        g->text.pageLines = 1;
        g->text.backlogCount = 1;
        g->text.backlog[0].text = "ab";
        g->interp().fastForward = true;
        g->updateFrame();
        if (stamp == kTextSh) {
            CHECK(hasError(*g, "null layer"));
            CHECK(g->crashed());  // an access violation: the game ends
            CHECK(!g->running());
        } else {
            CHECK(g->diagnostics().errors.empty());
            CHECK(!g->interp().fastForward);
        }
    }
    testSkipAuto();
}
// ===== partial-text end =====

// ===== Step 6 natives: each group's agent adds its helpers and checks only between its own two lines. =====

// ===== natives-himorogi (natives_himorogi.cpp, Himorogi exports) begin =====

// OpenStream's mode 1 as Himorogi resolves a path (streams.md 2): "/data/" + path, then "/boot/" + path, each
// through the normalizer (FUN_100185c0) and the longest mount.
void testHimorogiStreams() {
    GameFiles game(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"pics.iga", buildArchive({{"A.bmp", counting(4, 1)}})},
        {"pics/b.bmp", counting(4, 2)},
        {"top.txt", counting(4, 3)},
        {"plugin/Script.dll", madeUpPe(0x599f3338)}}));
    auto inArchive = [&](const char* path) {
        auto f = game.locate(path);
        return f && f->archive->read(*f->entry) == counting(4, 1);
    };
    CHECK(inArchive("pics/a.bmp"));
    CHECK(inArchive("pics/./a.bmp"));
    CHECK(inArchive("pics//a.bmp"));
    CHECK(inArchive("pics\\a.bmp"));
    CHECK(inArchive("pics/sub/../a.bmp"));
    CHECK(inArchive("x/../pics/a.bmp"));
    // ".." drops the one part before it, whatever it is: "/data/pics/../../pics/a.bmp" is "/data/pics/pics/a.bmp".
    CHECK(!game.locate("pics/../../pics/a.bmp").has_value());
    // The mount is the archive's name without ".iga", compared with case: no "/data/pics.iga/".
    CHECK(!game.locate("pics.iga/a.bmp").has_value());
    CHECK(!game.locate("Pics/a.bmp").has_value());
    CHECK(!game.locate("pics/sub/a.bmp").has_value());  // an entry has no folder
    // The disk ("/boot/") after the archives; a ".." out of "/data/" reaches another mount.
    auto read = [&](const char* path) {
        std::shared_ptr<nyan::RandomAccessFile> f = game.open(path);
        return f ? f->readAll() : Bytes{};
    };
    CHECK(read("pics/a.bmp") == counting(4, 1));
    CHECK(read("pics/b.bmp") == counting(4, 2));
    CHECK(read("./top.txt") == counting(4, 3));
    CHECK(read("../boot/top.txt") == counting(4, 3));  // "/data/../boot/top.txt" is "/boot/top.txt"
    CHECK(read("../data/pics/a.bmp") == counting(4, 1));
    // "/data/../pics/a.bmp" and "/boot/../pics/a.bmp" are both "/pics/a.bmp", in the memory root: nothing.
    CHECK(game.open("../pics/a.bmp") == nullptr);
    CHECK(game.open("../temp/x") == nullptr);
    CHECK(game.open("pics") == nullptr);
}

void testNativesHimorogi() {
    // The registry: one row per export, the rest "Missing".
    auto status = [](const char* name) { return std::string(himorogiExportStatus(name).status); };
    CHECK_EQ(status("BeginTransition"), "Done (EXE)");
    CHECK_EQ(status("OpenStream"), "Done (EXE)");
    CHECK_EQ(status("ToneCorrectionLayer"), "Not called");
    CHECK_EQ(status("TerminateSound"), "Not called");
    CHECK_EQ(status("Exit"), "Done (EXE)");
    CHECK_EQ(status("MoveMouseCursor"), "Partial (host)");
    CHECK_EQ(status("NotAnExport"), "Missing");
    CHECK(std::string(himorogiExportStatus("GetFrameImage").where).size() <= 90);
    CHECK_EQ(status("LoadImageLayer"), "Done (EXE)");

    // LoadImageLayer (0x10005d40) on a name with no '.': wcsncpy_s(NULL) ends the process (0x10005d91), a fault
    // here; any '.' in the path will do (wcsrchr), and a null layer returns first.
    {
        Game g(configGame(hiverConfigDll()));
        Layer layer;
        createLayer(layer, 0x20, 0x20);
        CHECK(throws([&] { loadImageLayer(g, layer, "zq/none"); }));
        CHECK(!throws([&] { loadImageLayer(g, layer, "zq.d/none"); }));
        CHECK(!throws([&] { loadImageLayer(g, layer, "zq/none.bmp"); }));
        Layer none;
        CHECK(!throws([&] { loadImageLayer(g, none, "zq/none"); }));
    }

    testHimorogiStreams();

    // GetFrameImage (0x1000a040) sets one flag per frame: a second call in the frame names the same capture.
    {
        Game g(configGame(hiverConfigDll()));
        g.startScript("a.s");
        g.updateFrame();
        const int first = g.getFrameImage();
        CHECK(g.frame().captureFrame);
        CHECK_EQ(g.getFrameImage(), first);
        CHECK_EQ(g.frame().captureId, first);
        g.updateFrame();
        CHECK(!g.frame().captureFrame);
        CHECK_EQ(g.getFrameImage(), first + 1);
    }
    // ChangeWindowMode (0x100035f0): the request, then NotifyFrameBuffer at once (SendMessageW), which applies every
    // pending request; 2 and above (unsigned) make no request but still notify. Returns 1.
    {
        Game g(configGame(hiverConfigDll()));
        CHECK_EQ(g.windowMode(), 0);
        CHECK_EQ(g.changeWindowMode(1), 1);
        CHECK_EQ(g.windowMode(), 1);
        g.setEnlargeMode(3);
        CHECK_EQ(g.host.enlargeMode, 1);
        CHECK_EQ(g.changeWindowMode(-1), 1);
        CHECK_EQ(g.windowMode(), 1);
        CHECK_EQ(g.host.enlargeMode, 3);
        CHECK_EQ(g.changeWindowMode(0), 1);
        CHECK_EQ(g.windowMode(), 0);
        g.updateFrameBuffer();
        CHECK(!g.host.modePosted);  // nothing left for UpdateFrameBuffer to post
    }
}
// ===== natives-himorogi end =====

// ===== natives-methods (natives_methods.cpp, layer methods) begin =====
// D3D9Font's AddText keeps every string it was given (ext+0x0c, GetText) up to its NUL; TextClear frees it. The
// pen, colours and text with no font: nothing is drawn.
void nmTextLayer() {
    TextLayer t(256, 64, nullptr, nullptr);
    CHECK(t.text().empty());
    t.setTextPos(5, 6);
    t.addText(u"ab");
    t.addText(u"");
    t.addText(std::u16string(u"c\0d", 3));
    CHECK(t.text() == u"abc");
    int x = -1, y = -1;
    t.textPos(x, y);
    CHECK(x == 5 && y == 6);  // no face: DrawString draws nothing and the pen stays
    t.setTextColor(0x80abcdef);
    t.setShadowColor(0xff102030);
    t.clear();
    CHECK(t.text().empty());
    t.textPos(x, y);
    CHECK(x == 0 && y == 0);
    CHECK(std::all_of(t.bitmap()->argb.begin(), t.bitmap()->argb.end(), [](uint32_t v) { return v == 0x00abcdef; }));
    t.addText(u"x");
    CHECK(t.text() == u"x");
    // SetFont does not touch the text, the pen or the colour.
    t.setTextPos(9, 10);
    t.setFont({-24, false, 0, "No Such Face"});
    CHECK(t.text() == u"x");
    t.textPos(x, y);
    CHECK(x == 9 && y == 10);
}

// Op b2's sub-state 1: GetDuration stores what the layer's graph gives (the front end's graphDuration), which
// sub-state 0's new layer starts at 0; a movie number with no file is diagnosed.
void nmMovieDuration() {
    const std::map<std::string, Bytes> files = {{"video/a.mpg", pmStream(0x40, 0x30)}};
    {
        Game g(pmGame(0x599f3338, {{0x1006f1b0, "video/a.mpg"}}, {{"m.s", pmMovieScript(1)}}, files));
        g.setConfigByte(0xcf, 0);
        MovieState& mv = g.misc.movie;
        mv.graphDuration = 9;  // a stale value
        g.startScript("m.s");
        for (int i = 0; i < 4 && !(g.state() == states::Movie && mv.sub == 1); ++i) g.updateFrame();
        CHECK_EQ(mv.sub, 1);
        CHECK(mv.layer.exists && !mv.playing);
        CHECK_EQ(mv.graphDuration, 0u);
        // Only the no-d3d9.dll note (no fan patch in the made-up Hiver folder).
        CHECK(g.diagnostics().warnings.size() == 1 && noD3d9Note(g.diagnostics().warnings[0]));
        mv.graphDuration = 7;  // the front end's, from the graph SetImage built
        mv.position = 3;
        g.updateFrame();
        CHECK_EQ(mv.sub, 2);
        CHECK(mv.playing && mv.shown && !mv.complete);
        CHECK_EQ(mv.duration, 7u);
        CHECK_EQ(mv.position, 0u);  // SetPosition(0)
        g.misc.movieFinished(g);  // IsComplete == 1
        g.updateFrame();
        CHECK_EQ(mv.sub, 3);
        CHECK(!mv.playing);
    }
    {
        Game g(pmGame(0x599f3338, {}, {{"m.s", pmMovieScript(3)}}, files));
        g.setConfigByte(0xcf, 0);
        g.startScript("m.s");
        for (int i = 0; i < 4 && !(g.state() == states::Movie && g.misc.movie.sub == 1); ++i) g.updateFrame();
        CHECK_EQ(g.misc.movie.sub, 1);
        // The no-d3d9.dll note (no fan patch in the made-up Hiver folder), then the movie's.
        CHECK_EQ(g.diagnostics().warnings.size(), size_t{2});
        CHECK(g.diagnostics().warnings.size() == 2 && noD3d9Note(g.diagnostics().warnings[0]) &&
              g.diagnostics().warnings[1].find("movie 3 has no file") != std::string::npos);
        g.updateFrame();
        CHECK_EQ(g.misc.movie.duration, 0u);
    }
}

// Hiver's movie view: sub-state 10's new layer starts with no graph; 0xb stores GetDuration into +0x3c, 0xc
// GetPosition into +0x40.
void nmMovieView() {
    ViewsDll dll(0x599f3338);
    dll.wide(0x1006f194, "zz/mv1.mpg");
    dll.wide(0x1006f1cc, "zz/mv2.mpg");
    Game g(viewsGame(dll, {}));
    g.setState(0x22);
    viewFrame(g, 1500);
    viewFrame(g);
    MovieView& o = g.views.movie;
    MovieState& mv = g.misc.viewMovie;
    CHECK_EQ(o.sub, 2);
    mv.graphDuration = 9;  // a stale value
    viewClick(g, 0x37e + 1, 0x124);
    viewFrame(g);
    CHECK_EQ(o.sub, 10);
    g.clock().advance(1000);
    viewFrame(g);
    g.clock().advance(1000);
    viewFrame(g);
    CHECK_EQ(o.sub, 0xb);
    CHECK_EQ(mv.graphDuration, 0u);
    mv.graphDuration = 12;
    viewFrame(g);
    CHECK_EQ(o.sub, 0xc);
    CHECK_EQ(o.duration, 12u);
    mv.position = 4;
    viewFrame(g);
    CHECK_EQ(o.position, 4u);
    CHECK_EQ(o.sub, 0xc);
}

// The catalogue: the 13 names Script.dll sends are done; D3D9Font's and Movie.dll's other names are never sent; a
// name no module knows is not a method.
void nmStatuses() {
    for (const char* m : {"AddText", "GetTextPos", "SetFont", "SetShadowColor", "SetTextColor", "SetTextPos", "TextClear",
                          "GetDuration", "GetPosition", "IsComplete", "Play", "SetPosition", "Stop"}) {
        const NativeEntry e = layerMethodStatus(m);
        CHECK_EQ(std::string(e.status), std::string("Done (EXE)"));
        CHECK(std::strlen(e.where) > 0 && std::strlen(e.where) < 90);
    }
    for (const char* m : {"SetText", "GetText", "GetTextColor", "GetShadowColor", "GetFont", "SetMargin", "GetMarginX",
                          "GetMarginY", "Pause", "Resume", "GetSpeed", "SetSpeed", "GetStopTime", "ClearFlag"}) {
        const NativeEntry e = layerMethodStatus(m);
        CHECK_EQ(std::string(e.status), std::string("Not called"));
        CHECK(std::strlen(e.where) > 0 && std::strlen(e.where) < 90);
    }
    CHECK_EQ(std::string(layerMethodStatus("NoSuchMethod").status), std::string("Missing"));
    CHECK_EQ(std::string(layerMethodStatus("").status), std::string("Missing"));
    CHECK_EQ(std::string(layerMethodStatus("addtext").status), std::string("Missing"));  // wcsncmp: case matters
}

void testNativesMethods() {
    nmTextLayer();
    nmMovieDuration();
    nmMovieView();
    nmStatuses();
}
// ===== natives-methods end =====

// ===== natives-localiser (natives_localiser.cpp, the localiser patches) begin =====

// Every row nyan-cli natives lists for the localiser's patches (Printemps 28, Ete 34, Automne 22).
struct LocaliserRow {
    Volume volume;
    const char* kind;
    const char* module;
    uint32_t site;
};
const LocaliserRow kLocaliserRows[] = {
    {Volume::Printemps, ".patch", "Script.dll", 0x104b4000}, {Volume::Printemps, ".add", "Script.dll", 0x104b5000},
    {Volume::Printemps, "data", "Script.dll", 0x10001114},   {Volume::Printemps, "data", "Script.dll", 0x1000c08a},
    {Volume::Printemps, "data", "Script.dll", 0x1000fa34},   {Volume::Printemps, "data", "Script.dll", 0x100152ac},
    {Volume::Printemps, "data", "Script.dll", 0x10018f80},   {Volume::Printemps, "data", "Script.dll", 0x1001917f},
    {Volume::Printemps, "data", "Script.dll", 0x100191bd},   {Volume::Printemps, "data", "Script.dll", 0x10019291},
    {Volume::Printemps, "cave", "Script.dll", 0x100244af},   {Volume::Printemps, "cave", "Script.dll", 0x10024d39},
    {Volume::Printemps, "cave", "Script.dll", 0x10024fb6},   {Volume::Printemps, "cave", "Script.dll", 0x100250f8},
    {Volume::Printemps, "cave", "Script.dll", 0x100251f8},   {Volume::Printemps, "cave", "Script.dll", 0x1002a0c9},
    {Volume::Printemps, "cave", "Script.dll", 0x1002a8db},   {Volume::Printemps, ".add", "D3D9Font.dll", 0x10017000},
    {Volume::Printemps, "cave", "D3D9Font.dll", 0x10001fcc}, {Volume::Printemps, ".add", "FLOWERS.exe", 0x0043d000},
    {Volume::Printemps, "data", "FLOWERS.exe", 0x00401afd},  {Volume::Printemps, "data", "FLOWERS.exe", 0x00401b42},
    {Volume::Printemps, "data", "FLOWERS.exe", 0x00401b47},  {Volume::Printemps, "data", "FLOWERS.exe", 0x00401b78},
    {Volume::Printemps, "data", "FLOWERS.exe", 0x00401b7d},  {Volume::Printemps, "data", "FLOWERS.exe", 0x00401bab},
    {Volume::Printemps, "site", "D3D9Font.dll", 0x10001876}, {Volume::Printemps, "site", "D3D9Font.dll", 0x10001fb6},

    {Volume::Ete, ".patch", "Script.dll", 0x10a53000},       {Volume::Ete, ".add", "Script.dll", 0x10a54000},
    {Volume::Ete, "data", "Script.dll", 0x10001114},         {Volume::Ete, "data", "Script.dll", 0x1000c39a},
    {Volume::Ete, "data", "Script.dll", 0x1000fa74},         {Volume::Ete, "data", "Script.dll", 0x100149ac},
    {Volume::Ete, "data", "Script.dll", 0x10018b13},         {Volume::Ete, "data", "Script.dll", 0x10018cc3},
    {Volume::Ete, "data", "Script.dll", 0x10018d01},         {Volume::Ete, "data", "Script.dll", 0x10018d3c},
    {Volume::Ete, "data", "Script.dll", 0x10018dd1},         {Volume::Ete, "cave", "Script.dll", 0x100246f4},
    {Volume::Ete, "cave", "Script.dll", 0x1002494e},         {Volume::Ete, "cave", "Script.dll", 0x10025093},
    {Volume::Ete, "cave", "Script.dll", 0x1002526c},         {Volume::Ete, "cave", "Script.dll", 0x10025312},
    {Volume::Ete, "cave", "Script.dll", 0x1002554e},         {Volume::Ete, "cave", "Script.dll", 0x1002a4a9},
    {Volume::Ete, "cave", "Script.dll", 0x1002a873},         {Volume::Ete, "cave", "Script.dll", 0x1002a8ab},
    {Volume::Ete, "cave", "Script.dll", 0x1002acbb},         {Volume::Ete, ".add", "D3D9Font.dll", 0x10017000},
    {Volume::Ete, "cave", "D3D9Font.dll", 0x10001fcc},       {Volume::Ete, ".patch", "FLOWERS.exe", 0x00455000},
    {Volume::Ete, "data", "FLOWERS.exe", 0x00401a04},        {Volume::Ete, "data", "FLOWERS.exe", 0x00401afd},
    {Volume::Ete, "data", "FLOWERS.exe", 0x00401b42},        {Volume::Ete, "data", "FLOWERS.exe", 0x00401b47},
    {Volume::Ete, "data", "FLOWERS.exe", 0x00401b78},        {Volume::Ete, "data", "FLOWERS.exe", 0x00401b7d},
    {Volume::Ete, "data", "FLOWERS.exe", 0x00401bab},        {Volume::Ete, "data", "FLOWERS.exe", 0x00401ffb},
    {Volume::Ete, "site", "D3D9Font.dll", 0x10001876},       {Volume::Ete, "site", "D3D9Font.dll", 0x10001fb6},

    {Volume::Automne, ".patch", "Script.dll", 0x10a54000},   {Volume::Automne, ".add", "Script.dll", 0x10a55000},
    {Volume::Automne, "data", "Script.dll", 0x10001144},     {Volume::Automne, "data", "Script.dll", 0x1000c5ca},
    {Volume::Automne, "data", "Script.dll", 0x1000fcb4},     {Volume::Automne, "data", "Script.dll", 0x10014d9c},
    {Volume::Automne, "data", "Script.dll", 0x10018f15},     {Volume::Automne, "data", "Script.dll", 0x100190c5},
    {Volume::Automne, "data", "Script.dll", 0x10019103},     {Volume::Automne, "data", "Script.dll", 0x1001913e},
    {Volume::Automne, "data", "Script.dll", 0x100191d1},     {Volume::Automne, "cave", "Script.dll", 0x10024ea8},
    {Volume::Automne, "cave", "Script.dll", 0x1002506c},     {Volume::Automne, "cave", "Script.dll", 0x10025106},
    {Volume::Automne, "cave", "Script.dll", 0x10025853},     {Volume::Automne, "cave", "Script.dll", 0x10025a2c},
    {Volume::Automne, "cave", "Script.dll", 0x10025ad2},     {Volume::Automne, "cave", "Script.dll", 0x1002ac39},
    {Volume::Automne, "cave", "Script.dll", 0x1002b44b},     {Volume::Automne, ".add", "D3D9Font.dll", 0x10017000},
    {Volume::Automne, "site", "D3D9Font.dll", 0x10001876},   {Volume::Automne, "site", "D3D9Font.dll", 0x10001fb6},
};

void testNativesLocaliserRegistry() {
    // Every row has a status other than Missing and a short "where"; the counts per volume are the list's.
    std::map<Volume, int> rows;
    std::map<std::string, int> statuses;
    for (const auto& r : kLocaliserRows) {
        const NativeEntry e = patchStatus(r.volume, r.kind, r.module, r.site, "");
        CHECK(std::string(e.status) != "Missing");
        CHECK(std::strlen(e.where) > 0 && std::strlen(e.where) <= 90);
        ++rows[r.volume];
        ++statuses[e.status];
    }
    CHECK_EQ(rows[Volume::Printemps], 28);
    CHECK_EQ(rows[Volume::Ete], 34);
    CHECK_EQ(rows[Volume::Automne], 22);
    // The caves and pushes Nyanroid follows are done; the notebook's pushes and Automne's unreferenced font cave
    // are reached by nothing, and so are FLOWERS.exe's two failure boxes (no Win32 class or window); its other
    // strings are the host's (step 7).
    CHECK_EQ(statuses["Done (EXE)"], 76);
    CHECK_EQ(statuses["Not called"], 8);
    CHECK_EQ(statuses["Partial"], 0);
    CHECK_EQ(std::string(patchStatus(Volume::Ete, "data", "Script.dll", 0x1000fa74, "push").status), "Not called");
    CHECK_EQ(std::string(patchStatus(Volume::Ete, "data", "FLOWERS.exe", 0x00401ffb, "push").status), "Done (EXE)");
    CHECK_EQ(std::string(patchStatus(Volume::Ete, "data", "FLOWERS.exe", 0x00401afd, "push").status), "Not called");
    // A row is the volume's own: the same address in another game, module or kind is not it.
    CHECK_EQ(std::string(localiserPatchStatus(Volume::Automne, "cave", "Script.dll", 0x100244af, "jmp").status),
             "Missing");
    CHECK_EQ(std::string(localiserPatchStatus(Volume::Printemps, "cave", "D3D9Font.dll", 0x100244af, "jmp").status),
             "Missing");
    CHECK_EQ(std::string(localiserPatchStatus(Volume::Automne, "cave", "D3D9Font.dll", 0x10001fcc, "jmp").status),
             "Missing");
    CHECK_EQ(std::string(localiserPatchStatus(Volume::Printemps, "data", "Script.dll", 0x104b4000, "push").status),
             "Missing");
}

void testNativesLocaliserFont() {
    int x = 0, y = 0;
    // Printemps and Ete: the space cave across a line (11), the original tmHeight / 2 down it (0 here: no face),
    // and the two branches into the cave JMP's bytes fault: U+3000 across, CR or LF down.
    FontPatches cave;
    cave.fixedSpace = 11;
    cave.caveCoversJoin = true;
    TextLayer across(64, 64, nullptr, &cave);
    across.setTextPos(5, 6);
    across.addText(u" \r \n\t ");  // CR / LF across go back to the call's x (0x10001e81), not through the join
    across.textPos(x, y);
    CHECK(x == 16 && y == 6);
    CHECK(throws([&] { across.addText(u"a　b"); }));
    across.textPos(x, y);
    CHECK(x == 16 && y == 6);  // the call never returns: its pen is not stored
    TextLayer down(64, 64, nullptr, &cave);
    down.setFont({-12, false, 0, "@Made Up Face"});
    down.setTextPos(30, 40);
    down.addText(u" 　\t ");  // down a line: no cave for the space, U+3000 to 0x10001fd2
    down.textPos(x, y);
    CHECK(x == 30 && y == 40);
    CHECK(throws([&] { down.addText(u"\r"); }));
    CHECK(throws([&] { down.addText(u"\n"); }));
    // Hiver's original build reaches the join with no cave there: no fault.
    TextLayer original(64, 64, nullptr, nullptr);
    original.setFont({-12, false, 0, "@Made Up Face"});
    original.addText(u"\r\n");
    TextLayer originalAcross(64, 64, nullptr, nullptr);
    originalAcross.addText(u"　");
    // Automne: MOV EAX,0xB at 0x10001fb6, before the direction test: 11 down a line too, and no fault.
    FontPatches inPlace;
    inPlace.fixedSpace = 11;
    inPlace.fixedSpaceVertical = true;
    TextLayer a(64, 64, nullptr, &inPlace);
    a.setFont({-12, false, 0, "@Made Up Face"});
    a.setTextPos(1, 2);
    a.addText(u" \r\n ");  // CR / LF down a line: back to the call's y
    a.textPos(x, y);
    CHECK(x == 1 && y == 13);
    a.addText(u"  ");
    a.textPos(x, y);
    CHECK(x == 1 && y == 35);
    TextLayer aAcross(64, 64, nullptr, &inPlace);
    aAcross.setTextPos(1, 2);
    aAcross.addText(u" 　 ");
    aAcross.textPos(x, y);
    CHECK(x == 23 && y == 2);

    // Each game's FontPatches as the Game sets them up from its Script.dll.
    const std::pair<uint32_t, Volume> stamps[] = {{0x53362fbc, Volume::Printemps},
                                                  {0x55129944, Volume::Ete},
                                                  {kTextSa, Volume::Automne},
                                                  {kTextSh, Volume::Hiver}};
    for (const auto& [stamp, volume] : stamps) {
        Game g(madeUpGame({{"t.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
        const FontPatches& p = g.fontPatches();
        CHECK_EQ(p.fixedSpace, volume == Volume::Hiver ? 0 : 11);
        CHECK_EQ(p.fixedSpaceVertical, volume == Volume::Automne);
        CHECK_EQ(p.caveCoversJoin, volume == Volume::Printemps || volume == Volume::Ete);
    }

    // A line holding U+3000 (Shift-JIS 81 40) on the ADV message layer: Printemps and Ete fault in AddText (an
    // access violation: the game ends); Automne draws on.
    for (const auto& [stamp, volume] : stamps) {
        if (volume == Volume::Hiver) continue;
        Bytes s = textOp(std::string("ab\x81\x40", 4), false);  // two bytes a unit: 81 40 is the second
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, stamp);
        g->startScript("t.s");
        runFrames(*g, 30);
        const bool faults = volume != Volume::Automne;
        CHECK_EQ(hasError(*g, "U+3000 across a line"), faults);
        CHECK_EQ(g->crashed(), faults);
        CHECK_EQ(g->running(), !faults);
        if (!faults) CHECK_EQ(g->state(), states::Text);
        CHECK_EQ(g->diagnostics().errors.size(), faults ? 1u : 0u);
    }
}

void testNativesLocaliser() {
    testNativesLocaliserRegistry();
    testNativesLocaliserFont();
}
// ===== natives-localiser end =====

// ===== natives-fanpatch (natives_fanpatch.cpp, the fan patch) begin =====
// A made-up Hiver folder (one empty script) with the given config.json text.
std::shared_ptr<GameFiles> fanPatchGame(const std::string& config) {
    const Bytes script = {0xa5, 0xfb, 0xff, 0xff};  // 5a 04 00 00 stored NOTed
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive({{"a.s", script}})},
        {"plugin/Script.dll", madeUpPe(0x599f3338)},
        {"d3d9.dll", madeUpInjector()},  // the fan patch's injector (readFanPatch: only with its build)
        {"config.json", Bytes(config.begin(), config.end())}}));
}

void testNativesFanpatch() {
    // Every row nyan-cli's patch list prints for Hiver as installed has a status, and a "where" short enough for
    // the catalogue's column.
    struct Row {
        const char* kind;
        const char* module;
        uint32_t site;
        const char* what;
        const char* status;
    };
    const char* done = "Done (EXE)";
    const char* none = "Not called";
    const Row rows[] = {
        {"site", "D3D9Font.dll", 0x10001876, "CreateFontW charset", done},
        {"site", "D3D9Font.dll", 0x10001fb6, "space advance", done},
        {"memory", "Script.dll", 0x10029085, "memory patch", done},
        {"memory", "Script.dll", 0x10029121, "memory patch", done},
        {"memory", "Script.dll", 0x100292c3, "memory patch", done},
        {"memory", "Script.dll", 0x100292f4, "memory patch", done},
        {"memory", "Script.dll", 0x100029b1, "memory patch", done},
        {"memory", "Script.dll", 0x10002b2b, "memory patch", done},
        {"memory", "Script.dll", 0x1001c1f6, "memory patch", done},
        {"memory", "Script.dll", 0x1001c20f, "memory patch", none},
        {"memory", "Script.dll", 0x100279e6, "memory patch", done},
        {"memory", "Script.dll", 0x100279fd, "memory patch", none},
        {"memory", "Script.dll", 0x1002ea34, "memory patch", done},
        {"memory", "Script.dll", 0x1002ea4b, "memory patch", none},
        {"hook", "Script.dll", 0x1001efd0, "replace TextCommand", done},
        {"hook", "Script.dll", 0x100088f0, "detour AppendTextA", done},
        {"hook", "Script.dll", 0x100252e0, "detour DrawSpinner", done},
        {"hook", "Himorogi.dll", 0x10005bd0, "detour DrawLayerXY", done},
        {"hook", "gdi32", 0, "TextOutA", none},
        {"hook", "gdi32", 0, "TextOutW", none},
        {"hook", "gdi32", 0, "GetGlyphOutlineA", none},
        {"hook", "gdi32", 0, "GetGlyphOutlineW", done},
        {"call", "gdi32", 0, "AddFontResourceExA", done},
        {"hook", "gdi32", 0, "CreateFontA", none},
        {"hook", "gdi32", 0, "CreateFontW", done},
        {"hook", "gdi32", 0, "CreateFontIndirectA", none},
        {"hook", "gdi32", 0, "CreateFontIndirectW", none},
        {"hook", "gdi32", 0, "CreateFontIndirectExA", none},
        {"hook", "gdi32", 0, "CreateFontIndirectExW", none},
        {"hook", "gdi32", 0, "EnumFontFamiliesExA", none},
        {"hook", "gdi32", 0, "EnumFontFamiliesExW", none},
    };
    for (const Row& r : rows) {
        const NativeEntry e = patchStatus(Volume::Hiver, r.kind, r.module, r.site, r.what);
        if (std::strcmp(e.status, r.status) != 0) std::printf("  fan patch row %s %08x: %s\n", r.what, r.site, e.status);
        CHECK(std::strcmp(e.status, r.status) == 0);
        CHECK(std::strlen(e.where) > 0 && std::strlen(e.where) <= 90);
        // A "Not called" row says so and why.
        if (std::strcmp(r.status, none) == 0) CHECK(std::strncmp(e.where, "no caller", 9) == 0);
    }
    // Rows the list does not print stay "Missing": another module's site, an unknown gdi32 function.
    CHECK_EQ(std::string(patchStatus(Volume::Hiver, "memory", "Script.dll", 0x10029086, "memory patch").status),
             std::string("Missing"));
    CHECK_EQ(std::string(patchStatus(Volume::Hiver, "hook", "gdi32", 0, "ExtTextOutW").status), std::string("Missing"));
    CHECK_EQ(std::string(patchStatus(Volume::Hiver, "hook", "Script.dll", 0x10025270, "detour").status),
             std::string("Missing"));

    // The config.json switches the fonts read (made-up values): font_manager.spoof_creation's face and charset,
    // character_substitution's pairs (UTF-8, a JSON escape, a later duplicate wins as operator[] does in d3d9.dll
    // 0x10005ef0, pairs up to the shorter list), flowers_engine_fixes clearing the vertical flag.
    const std::string on =
        "{\n \"allocate_console\": false,\n"
        " \"injector\": {\"enable\": true, \"load_modules\": [\"plugin/Script.dll\"]},\n"
        " \"font_manager\": {\"enable\": true, \"resource_files\": [],\n"
        "   \"spoof_creation\": {\"enable\": true, \"override_charset\": 7, \"override_face\": \"Made Up Face\"}},\n"
        " \"character_substitution\": {\"enable\": true, \"source_characters\": \"ab\xc3\xa9" "a\",\n"
        "   \"target_characters\": \"\\\"x\xe2\x80\x94y\\u0041\"},\n"
        " \"flowers_engine_fixes\": {\"enable\": true}\n}\n";
    Game g(fanPatchGame(on));
    const FontPatches& p = g.fontPatches();
    CHECK(p.spoof);
    CHECK_EQ(p.spoofFace, std::string("Made Up Face"));
    CHECK_EQ(p.spoofCharset, 7);
    CHECK_EQ(p.fixedSpace, 0);  // Hiver's D3D9Font: tmHeight / 2
    CHECK(p.clearVertical);
    CHECK_EQ(p.substitute.size(), 3u);
    CHECK(p.substitute.count(u'a') && p.substitute.at(u'a') == u'y');      // the later pair wins
    CHECK(p.substitute.count(u'b') && p.substitute.at(u'b') == u'x');
    CHECK(p.substitute.count(u'é') && p.substitute.at(u'é') == u'—');
    // The same with every feature off: nothing changes the fonts.
    const std::string off =
        "{\"font_manager\": {\"enable\": false, \"spoof_creation\": {\"enable\": true, \"override_face\": \"F\"}},"
        " \"character_substitution\": {\"enable\": false, \"source_characters\": \"a\", \"target_characters\": \"b\"},"
        " \"flowers_engine_fixes\": {\"enable\": false}}";
    Game h(fanPatchGame(off));
    CHECK(!h.fontPatches().spoof);
    CHECK(h.fontPatches().substitute.empty());
    CHECK(!h.fontPatches().clearVertical);
}
// ===== natives-fanpatch end =====

// ===== natives-headers (op 60 and the header-copy globals) begin =====
namespace {

constexpr uint32_t kHvStamp = 0x599f3338, kPrStamp = 0x53362fbc, kEtStamp = 0x55129944, kAuStamp = 0x57271576;

bool ohErrorHas(Game& g, const std::string& what) {
    for (const auto& e : g.diagnostics().errors) {
        if (e.find(what) != std::string::npos) return true;
    }
    return false;
}

// Op 60 with all 20 entries `entry`, appended to `s`.
void ohOp60(Bytes& s, uint32_t entry) {
    s.insert(s.end(), {0x60, 0x54, 0x00, 0x00});
    for (int i = 0; i < 20; ++i) put32le(s, entry);
}

void ohSetVar(Bytes& s, uint8_t var, uint32_t value) {
    s.insert(s.end(), {0x04, 0x08, var, 0x00});
    put32le(s, value);
}

void ohTestTables() {
    // Each game's copy globals, as its handlers write them.
    Game h(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0x00, 0x00}}}, kHvStamp));
    CHECK_EQ(h.globals.begin(), 0x10b2afb8u);
    CHECK_EQ(h.globals.end(), 0x10b2b490u);
    CHECK_EQ(h.globals.copyAddress(0x60), 0x10b2b150u);
    CHECK_EQ(h.globals.copySize(0x60), 84);
    CHECK_EQ(h.globals.copyAddress(0x4d), 0x10b2b1a4u);
    CHECK_EQ(h.globals.copyAddress(0x22), 0x10b2afc4u);
    CHECK_EQ(h.globals.copySize(0x51), 5);
    CHECK_EQ(h.globals.copyAddress(0x06), h.globals.copyAddress(0x0b));
    CHECK_EQ(h.globals.copySize(0x00), 0);  // the fan patch's op 00 copies nothing
    CHECK_EQ(h.globals.copyAddress(0x81), 0x10a49f90u);  // below the block, after the live save blob
    CHECK_EQ(h.globals.copySize(0x81), 28);
    CHECK(!h.globals.inImage(0x10a49f90));
    struct Older {
        uint32_t stamp, op60, op00, op81;
    };
    for (const Older& o : {Older{kPrStamp, 0x104a6e28, 0x104a7120, 0x104a6c8c},
                           Older{kEtStamp, 0x10a422c8, 0x10a425cc, 0x10a42118},
                           Older{kAuStamp, 0x10a43358, 0x10a4366c, 0x10a43198}}) {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0x00, 0x00}}}, o.stamp));
        CHECK_EQ(g.globals.copyAddress(0x60), o.op60);
        CHECK_EQ(g.globals.copyAddress(0x00), o.op00);
        CHECK_EQ(g.globals.copySize(0x00), 4);
        CHECK_EQ(g.globals.copyAddress(0x81), o.op81);
        CHECK_EQ(g.globals.copySize(0x81), 28);
    }
    Game e(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0x00, 0x00}}}, kEtStamp));
    CHECK_EQ(e.globals.copySize(0xbf), 0);  // Ete has no op bf
}

void ohTestCopies() {
    // The dispatcher records each op's header; op 60 reads another op's copy by an index past its 20 entries and
    // jumps there. op 04 (var 1 = 0x60) at 0, op 60 at 8 (entries 0x5c: a halt), var 2 = 7 at 0x60.
    Bytes s;
    ohSetVar(s, 1, 0x60);
    ohOp60(s, 0x5c);
    s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
    ohSetVar(s, 2, 7);
    s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
    CHECK_EQ(s.size(), 0x6cu);
    for (const auto& [stamp, index] : {std::pair{kHvStamp, 206}, std::pair{kPrStamp, 198}, std::pair{kEtStamp, 201},
                                       std::pair{kAuStamp, 206}}) {
        Game g(madeUpGame({{"a.s", s}}, stamp));
        const uint32_t op04 = g.globals.copyAddress(0x04);
        CHECK_EQ(op04 + 4, g.globals.copyAddress(0x60) + 4 + 4u * static_cast<uint32_t>(index));
        g.misc.search.selected = static_cast<uint8_t>(index);
        g.startScript("a.s");
        for (int i = 0; i < 6; ++i) g.updateFrame();
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.var(1), 0x60);
        CHECK_EQ(g.var(2), 7);
        // The second op 04's copy over the first's.
        CHECK_EQ(readGlobalDword(g, op04).value, 0x00020804u);
        CHECK_EQ(readGlobalDword(g, op04 + 4).value, 7u);
        // Op 60's own copy: its first dword and entry 19.
        CHECK_EQ(readGlobalDword(g, g.globals.copyAddress(0x60)).value, 0x00005460u);
        CHECK_EQ(readGlobalDword(g, g.globals.copyAddress(0x60) + 80).value, 0x5cu);
        // Kept as long as the game runs: a new script does not touch them.
        g.startScript("a.s");
        CHECK_EQ(readGlobalDword(g, op04 + 4).value, 7u);
    }
}

void ohTestParticles() {
    // Hiver index 54: the particles' clock (ChoiceState::particleTime); 55: particles 0 and 1's x. Printemps 25:
    // particles 0 and 1's step.
    Bytes s;
    ohOp60(s, 0x54);
    s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
    ohSetVar(s, 2, 7);
    s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
    for (const auto& [stamp, index] : {std::pair{kHvStamp, 54}, std::pair{kHvStamp, 55}, std::pair{kPrStamp, 25}}) {
        Game g(madeUpGame({{"a.s", s}}, stamp));
        g.misc.search.selected = static_cast<uint8_t>(index);
        if (index == 54) g.choice.particleTime = 0x58;
        if (index == 55) g.choice.particles[0].x = 0x58;
        if (index == 25) g.choice.particles[0].step = 0x58;
        g.startScript("a.s");
        for (int i = 0; i < 4; ++i) g.updateFrame();
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.var(2), 7);
    }
    Game h(madeUpGame({{"a.s", s}}, kHvStamp));
    h.choice.particles[1].x = -2;
    h.choice.particles[2].kind = 0x0102;
    CHECK_EQ(readGlobalDword(h, 0x10b2b230).value, 0xfffe0000u);
    CHECK_EQ(readGlobalDword(h, 0x10b2b3fc).value, 0x00000102u);
    // A dword across the clock and particle 0's x.
    h.choice.particleTime = 0xaabbccdd;
    h.choice.particles[0].x = 0x1122;
    CHECK_EQ(readGlobalDword(h, 0x10b2b22e).value, 0x1122aabbu);
}

void ohTestEngineGlobals() {
    // The engine's globals after the block.
    Game h(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0x00, 0x00}}}, kHvStamp));
    CHECK_EQ(readGlobalDword(h, 0x10b2b490).value, 0u);  // state 0x0e's object: none
    CHECK(readGlobalDword(h, 0x10b2b490).known);
    h.configScreen.exists = true;                        // state 0x0c's
    const GlobalDword config = readGlobalDword(h, 0x10b2b494);
    CHECK(!config.known);
    CHECK(config.what.find("0x0c") != std::string::npos);
    h.configScreen.exists = false;
    CHECK_EQ(readGlobalDword(h, 0x10b2b4a0).value, 1u);  // the run flag
    h.requestExit();
    h.boot.quit.sub = 2;
    CHECK_EQ(readGlobalDword(h, 0x10b2b4a0).value, 0x00020101u);
    h.setExitRequested(false);
    h.boot.quit.alpha = 0x80;
    h.boot.quit.start = 0x12345;
    CHECK_EQ(readGlobalDword(h, 0x10b2b4b0).value, 0x80u);
    CHECK_EQ(readGlobalDword(h, 0x10b2b4b4).value, 0x12345u);
    CHECK_EQ(readGlobalDword(h, 0x10b2b4d0).value, 0u);  // the BGM object: none
    h.sound.objects[0].exists = true;
    CHECK(!readGlobalDword(h, 0x10b2b4d0).known);
    h.sound.objects[0].exists = false;
    CHECK(!readGlobalDword(h, 0x10b2b49c).known);  // the state block
    CHECK(!readGlobalDword(h, 0x10b2b4f4).known);  // the interpreter
    CHECK_EQ(readGlobalDword(h, 0x10b2b4f8).value, 0u);
    h.text.cursorStamp = 0x2468;
    CHECK_EQ(readGlobalDword(h, 0x10b2b508).value, 0x2468u);
    h.mouseButtons(0x19, 100, 200);  // L, Ctrl, M
    h.mouseWheel(-120);
    CHECK_EQ(readGlobalDword(h, 0x10b2b52c).value, 0x19u);
    CHECK_EQ(readGlobalDword(h, 0x10b2b530).value, 100u);
    CHECK_EQ(readGlobalDword(h, 0x10b2b534).value, 200u);
    CHECK_EQ(readGlobalDword(h, 0x10b2b538).value, static_cast<uint32_t>(-120));
    CHECK_EQ(readGlobalDword(h, 0x10b2b544).value, 0u);  // not latched yet
    h.startScript("a.s");
    h.updateFrame();
    CHECK_EQ(readGlobalDword(h, 0x10b2b53c).value, 0x00010001u);  // L, R, M, Shift
    CHECK_EQ(readGlobalDword(h, 0x10b2b540).value, 1u);           // Ctrl
    CHECK_EQ(readGlobalDword(h, 0x10b2b544).value, 100u);
    CHECK_EQ(readGlobalDword(h, 0x10b2b548).value, 200u);
    const GlobalDword facet = readGlobalDword(h, 0x10b2b550);
    CHECK(!facet.known);
    CHECK(facet.what.find("facet") != std::string::npos);
    // Ete's and Printemps' static CRT globals at the end.
    Game e(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0x00, 0x00}}}, kEtStamp));
    CHECK_EQ(readGlobalDword(e, 0x10a426b0).value, 0u);
    CHECK_EQ(readGlobalDword(e, 0x10a426b8).value, 1u);
    CHECK(!readGlobalDword(e, 0x10a426bc).known);
    CHECK_EQ(readGlobalDword(e, 0x10a426c8).value, 0u);
    CHECK(!readGlobalDword(e, 0x10a426cc).known);  // past op 60's last entry
    Game p(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0x00, 0x00}}}, kPrStamp));
    CHECK_EQ(readGlobalDword(p, 0x104a7154).value, 0u);
    CHECK_EQ(readGlobalDword(p, 0x104a7214).value, 1u);
    CHECK_EQ(readGlobalDword(p, 0x104a7228).value, 0u);
    Game a(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0x00, 0x00}}}, kAuStamp));
    a.text.cursorStamp = 9;
    CHECK_EQ(readGlobalDword(a, 0x10a4370c).value, 9u);
    CHECK_EQ(readGlobalDword(a, 0x10a43758).value, 0u);
}

void ohTestFaults() {
    // Hiver index 210: the state block's pointer (a heap address): a diagnosed fault, the pc kept. Index 207: the
    // backlog's pointer, 0 while closed: a jump to 0.
    Bytes s;
    ohOp60(s, 0);
    for (const int index : {210, 207}) {
        Game g(madeUpGame({{"a.s", s}}, kHvStamp));
        g.misc.search.selected = static_cast<uint8_t>(index);
        g.startScript("a.s");
        for (int i = 0; i < 3; ++i) g.updateFrame();
        if (index == 210) {
            CHECK_EQ(g.diagnostics().errors.size(), 1u);
            CHECK(ohErrorHas(g, "0x10b2b49c"));
            CHECK(ohErrorHas(g, "state object"));
            CHECK_EQ(g.state(), states::Halt);
        } else {
            CHECK(g.diagnostics().errors.empty());
            CHECK_EQ(g.state(), states::Run);
        }
        CHECK_EQ(g.interp().pc, 0u);
    }
    // A copy past the script's end: op 60 with one entry at the end of its script. Entry 0 is the script's; entry
    // 1 starts at the loader's NUL and runs into the heap after the buffer.
    const Bytes t = {0x60, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    for (const uint8_t index : {uint8_t{0}, uint8_t{1}}) {
        Game g(madeUpGame({{"a.s", t}}, kPrStamp));
        g.misc.search.selected = index;
        g.startScript("a.s");
        for (int i = 0; i < 3; ++i) g.updateFrame();
        CHECK_EQ(g.diagnostics().errors.size(), index == 0 ? 0u : 1u);
        if (index == 1) CHECK(ohErrorHas(g, "past the script buffer's end"));
        CHECK_EQ(readGlobalDword(g, 0x104a6e28).value, 0x00000460u);
        CHECK(g.globals.byte(0x104a6e28 + 8).has_value());  // the NUL
        CHECK(!g.globals.byte(0x104a6e28 + 9).has_value());
    }
}

void ohTestOp25() {
    // Op 25 takes its loop flag from op 22's copy (byte 3), as op 22 or the mask's overrun left it; Printemps
    // always loops and stores nothing.
    Bytes s = {0x22, 0x08, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 'b', '1'};
    s.insert(s.end(), {0x25, 0x0c, 0x00, 0x00, 0xe8, 0x03, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 'b', '2'});  // 1000 ms
    s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
    for (const uint32_t stamp : {kHvStamp, kEtStamp, kAuStamp, kPrStamp}) {
        Game g(madeUpGame({{"a.s", s}}, stamp));
        g.startScript("a.s");
        g.updateFrame();  // op 22
        g.sound.bgmLoop = 0;
        g.globals.setByte(g.globals.copyAddress(0x22) + 3, 2);
        for (int i = 0; i < 3; ++i) g.updateFrame();  // op 25
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.sound.bgmLoop, stamp == kPrStamp ? 0 : 2);
    }
    Game g(madeUpGame({{"a.s", s}}, kAuStamp));
    g.startScript("a.s");
    for (int i = 0; i < 4; ++i) g.updateFrame();
    CHECK_EQ(g.sound.bgmLoop, 1);
    CHECK_EQ(g.globals.byte(0x10a431cf).value_or(0xff), 1);
}

void ohTestWrites() {
    // The mask overrun's byte writes: the block (the image, the particles, the clock); none from the engine's
    // globals on.
    Game h(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0x00, 0x00}}}, kHvStamp));
    CHECK(writeGlobalByte(h, 0x10b2b48f, 7));
    CHECK_EQ(readGlobalDword(h, 0x10b2b48c).value, 0x07000000u);
    CHECK(writeGlobalByte(h, 0x10b2b490, 1));  // the backlog's pointer, its screen closed: lands (wildScreen)
    CHECK_EQ(wildScreen(h, 0xe), 1u);
    CHECK(writeGlobalByte(h, 0x10b2b3fa, 5));  // particle 1's kind
    CHECK_EQ(h.choice.particles[1].kind, 5);
    CHECK(writeGlobalByte(h, 0x10b2b1bb, 0xff));  // particle 1's step, high byte
    CHECK_EQ(h.choice.particles[1].step, -256);
    CHECK(writeGlobalByte(h, 0x10b2b22f, 0x12));  // the clock's high byte
    CHECK_EQ(h.choice.particleTime, 0x12000000u);
    CHECK(writeGlobalByte(h, 0x10b2b2e2, 0x33));  // op 51's padding
    CHECK_EQ(readGlobalDword(h, 0x10b2b2e0).value, 0x00330000u);
}

void ohTestMaskOverrun() {
    // Hiver's search mask read past its buffer: the copies take the bytes (op 60's own entry 0 among them); over the
    // engine's globals a byte equal to the one there (0: the backlog's pointer, its screen closed) changes nothing;
    // 1 makes that pointer 1, which the next exit pass's destructor reads at +0x254 (A: the game ends).
    for (const uint8_t last : {uint8_t{0}, uint8_t{1}}) {
        Bytes m = psMask();
        Bytes spill(0x4d9, 0);
        spill[0x4d0] = 0x44;  // 0x10b2b488: op 04's copy
        spill[0x4d8] = last;  // 0x10b2b490: the backlog's pointer
        m.insert(m.end(), spill.begin(), spill.end());
        Game g(psGame({{"s.s", psSearch(1)}}, {{"m01.bin", m}}));
        g.startScript("s.s");
        for (int i = 0; i < 3; ++i) g.updateFrame();
        CHECK(!g.misc.search.maskFault);
        CHECK_EQ(g.crashed(), last != 0);
        CHECK_EQ(g.diagnostics().errors.size(), last != 0 ? 1u : 0u);  // the crash's own entry
        CHECK_EQ((g.diagnostics().crash.find("exit pass's destructor at +0x254") != std::string::npos), last != 0);
        CHECK_EQ(g.globals.byte(0x10b2b488).value_or(0), 0x44);
    }
}

}  // namespace

void testOpHeaders() {
    ohTestTables();
    ohTestCopies();
    ohTestParticles();
    ohTestEngineGlobals();
    ohTestFaults();
    ohTestOp25();
    ohTestWrites();
    ohTestMaskOverrun();
}
// ===== natives-headers end =====

void testDrawChoice() {
    // The choice menu (FUN_10023d80 0x10024612..0x100248c7): the rows, then with an option hovered its 48
    // particles and its highlighted row, then the option texts (DrawLayer at their +0x24 position).
    Bytes c = {0x1c, 0x04, 0x00, 0x00};
    for (char ch : {'A', 'B'}) {
        c.insert(c.end(), {0x1d, 0x08, 0x02, 0x00});
        put32le(c, 0x30);
        c.insert(c.end(), {static_cast<uint8_t>(ch), 0x00});
    }
    c.insert(c.end(), {0x1b, 0x04, 0x05, 0x00, 0x5a, 0x04, 0x00, 0x00});
    Game g(madeUpGame({{"c.s", c}}));
    g.startScript("c.s");
    for (int i = 0; i < 4; ++i) g.updateFrame();  // 1c, 1d, 1d, 1b
    CHECK_EQ(g.state(), states::Choice);
    g.updateFrame();  // sub-state 0: the option layers
    g.updateFrame();  // 1: shown
    g.updateFrame();  // 2: drawn, nothing hovered
    auto ops = g.frame().ops;
    CHECK_EQ(ops.size(), 4u);
    if (ops.size() != 4u) return;
    CHECK(sameRects(ops[0], {0x84, 0xba, 0x38b, 0x4a, 0, 0, 0x38b, 0x4a}));
    CHECK(sameRects(ops[1], {0xe5, 0x108, 0x38b, 0x4a, 0, 0, 0x38b, 0x4a}));
    CHECK(ops[2].source.kind == LayerSource::Kind::Text);
    CHECK(sameRects(ops[2], {0x84, 0xba + 0x17, 0x38c, 0x20, 0, 0, 0x38c, 0x20}));  // Hiver as installed: 0x20 high
    CHECK_EQ(ops[3].dx, 0xe5);
    g.mouseMove(0x100, 0xc0);  // over option 1
    g.updateFrame();           // the state picks the hover up after the draw
    g.updateFrame();
    ops = g.frame().ops;
    CHECK_EQ(ops.size(), 53u);
    if (ops.size() != 53u) return;
    for (size_t k = 2; k < 50; ++k) CHECK(ops[k].sw == 0x20 && ops[k].sy == 0 && ops[k].sx % 0x21 == 0);
    CHECK(sameRects(ops[50], {0x84, 0xba, 0x38b, 0x4a, 0, 0x4a, 0x38b, 0x4a}));
    CHECK(ops[51].source.kind == LayerSource::Kind::Text);
    CHECK(g.diagnostics().errors.empty());
}
// --- draw order (end) ---

// --- font.cpp (begin) ---
void testShiftJis() {
    // AppendTextA's code page 932 conversion: ASCII as it is (0x5c stays a backslash), a pair to one unit,
    // half-width katakana one byte each, and a lead byte left alone at the end of a longer string dropped.
    auto wide = [](std::string_view s) {
        const WideText w = appendTextWide(s);
        return w.end == WideText::End::Converted ? w.text : u"(not converted)";
    };
    CHECK(wide("") == u"");
    CHECK(wide("Ab \\~") == u"Ab \\~");
    CHECK(wide("\x82\xa0") == u"あ");
    CHECK(wide("\x81\x40") == u"　");
    CHECK(wide("\xa5\xb1") == u"･ｱ");
    CHECK(wide("\x82\xa0" "a") == u"あa");
    CHECK(wide("x\x82") == u"x");
    CHECK(wide("\x82\xa0\x88") == u"あ");
}

void testTextLayerWithoutFont() {
    // The texture: the power of two at or above each side, 0 when made.
    TextLayer layer(900, 200, nullptr, nullptr);
    const auto made = layer.bitmap();
    CHECK_EQ(made->textureWidth, 1024);
    CHECK_EQ(made->textureHeight, 256);
    CHECK_EQ(made->argb.size(), size_t(1024) * 256);
    CHECK(std::all_of(made->argb.begin(), made->argb.end(), [](uint32_t v) { return v == 0; }));
    CHECK_EQ(TextLayer(250, 36, nullptr, nullptr).bitmap()->textureHeight, 64);
    CHECK_EQ(TextLayer(330, 22, nullptr, nullptr).bitmap()->textureWidth, 512);
    CHECK_EQ(TextLayer(1, 1, nullptr, nullptr).bitmap()->textureWidth, 1);
    const LayerSource src = layer.source();
    CHECK(src.kind == LayerSource::Kind::Text);
    CHECK_EQ(src.width, 900);
    CHECK_EQ(src.height, 200);
    CHECK(src.text == made);

    // FillRectLayer: every texel. Pixels a draw still holds stay as they were; the version changes.
    layer.fill(0x80112233);
    auto filled = layer.bitmap();
    CHECK(filled != made);
    CHECK(filled->version != made->version);
    CHECK_EQ(made->argb[0], 0u);
    CHECK(std::all_of(filled->argb.begin(), filled->argb.end(), [](uint32_t v) { return v == 0x80112233; }));

    // TextClear: the text colour's RGB at alpha 0 (in place once nothing holds the pixels), pen (0, 0).
    layer.setTextColor(0xff345678);
    layer.setShadowColor(0xff00ff00);  // stored only
    layer.setTextPos(12, 34);
    int x = -1, y = -1;
    layer.textPos(x, y);
    CHECK(x == 12 && y == 34);
    const TextBitmap* before = filled.get();
    const uint64_t version = filled->version;
    filled.reset();
    layer.clear();
    CHECK(layer.bitmap().get() == before);
    CHECK(layer.bitmap()->version != version);
    CHECK(std::all_of(layer.bitmap()->argb.begin(), layer.bitmap()->argb.end(), [](uint32_t v) { return v == 0x00345678; }));
    layer.textPos(x, y);
    CHECK(x == 0 && y == 0);

    // The pen with no font: the localiser's fixed space still moves it, CR / LF go back to the call's
    // start x, an empty string does nothing, a NUL ends the string (wcslen), and nothing is drawn.
    FontPatches patches;
    patches.fixedSpace = 11;
    TextLayer pen(640, 200, nullptr, &patches);
    const uint64_t blank = pen.bitmap()->version;
    pen.setTextPos(30, 40);
    pen.addText(u"  ");
    pen.textPos(x, y);
    CHECK(x == 52 && y == 40);
    pen.addText(u"");
    pen.textPos(x, y);
    CHECK(x == 52 && y == 40);
    pen.addText(u" \n ");
    pen.textPos(x, y);
    CHECK(x == 63 && y == 40);
    pen.addText(u"a b");
    pen.textPos(x, y);
    CHECK(x == 74 && y == 40);
    pen.addText(std::u16string(u" \0 ", 3));
    pen.textPos(x, y);
    CHECK(x == 85 && y == 40);
    CHECK_EQ(pen.bitmap()->version, blank);
    // Without the localiser's edit the space is tmHeight / 2: 0 with no font.
    TextLayer plain(640, 200, nullptr, nullptr);
    plain.setTextPos(7, 8);
    plain.addText(u" \t　x");
    plain.textPos(x, y);
    CHECK(x == 7 && y == 8);

    // Not fonts: nothing is added, and no face answers.
    CHECK(throws([] { FontFace face(Bytes{1, 2, 3}); }));
    CHECK(throws([] { FontFace face(Bytes(64, 0)); }));
    FontLibrary none;
    CHECK(throws([&] { none.add(Bytes(100, 0x55)); }));
    CHECK(none.empty());
    CHECK(none.find("Some Face", 0) == nullptr);
    TextLayer missing(64, 64, &none, nullptr);
    missing.setFont({-26, false, 0, "Some Face"});
    missing.setTextPos(3, 4);
    missing.addText(u"ab\r");
    missing.textPos(x, y);
    CHECK(x == 3 && y == 4);
}
// --- font.cpp (end) ---

// The core group's fault classes (fault.hpp): A ends the game (crashed(), updateFrame returns 0 from then on), B and
// C stay the error and state 6, D is the DLL's own. Made-up scripts only.
void testCrash_core() {
    auto ended = [](Game& g, const std::string& what) {
        return g.crashed() && !g.running() && g.diagnostics().crash.find(what) != std::string::npos &&
               !g.updateFrame();
    };
    auto stopped = [](Game& g, const std::string& what) {
        return !g.crashed() && g.state() == states::Halt && hasError(g, what);
    };
    // Op 0e's wait over 0 ms: the IDIV of state 5 divides by zero (#DE) in all four games.
    const std::pair<uint32_t, const char*> idivs[] = {{kBootSp, "sp 0x10022011"}, {kBootSe, "se 0x10022331"},
                                                      {kBootSa, "sa 0x10022ac1"}, {kBootSh, "sh 0x10026d41"}};
    for (const auto& [stamp, at] : idivs) {
        Game g(madeUpGame({{"w.s", Bytes{0x0e, 0x08, 0, 0, 0, 0, 0, 0, 0x5a, 0x04, 0, 0}}}, stamp));
        g.startScript("w.s");
        g.updateFrame();  // op 0e: state 5
        g.updateFrame();  // sub-state 0 stamps the start
        CHECK(!g.crashed());
        g.clock().tick();
        CHECK(!g.updateFrame());
        CHECK(ended(g, at));
        CHECK(ended(g, "#DE"));
    }
    {
        // -1 ms divides without a fault unless the scaled time is INT_MIN: the wait goes on.
        Game g(madeUpGame({{"w.s", Bytes{0x0e, 0x08, 0, 0, 0xff, 0xff, 0xff, 0xff, 0x5a, 0x04, 0, 0}}}));
        g.startScript("w.s");
        for (int i = 0; i < 5; ++i) {
            g.clock().tick();
            g.updateFrame();
        }
        CHECK(!g.crashed());
        CHECK_EQ(g.state(), states::Wait);
    }

    // Variables past the 256 (S + vars + 4 * index, no bound in the DLLs).
    auto jumpIfEqual = [](uint32_t index) {
        Bytes b = {0x06, 0x10, 0x00, 0x00};
        put32le(b, index);
        put32le(b, 0);
        put32le(b, 0);
        b.insert(b.end(), {0x5a, 0x04, 0, 0});
        return b;
    };
    {
        // Hiver: S + 0x31fac + 4 * 0x1fff3815 = S + 0x80000000, no-access wherever the heap puts S's 0xc87bb4 bytes.
        Game g(madeUpGame({{"v.s", jumpIfEqual(0x1fff3815)}}));
        g.startScript("v.s");
        CHECK(!g.updateFrame());
        CHECK(ended(g, "variable 536819733"));
        CHECK(ended(g, "1001e553"));
    }
    {
        // Ete's compare addresses.
        Game g(madeUpGame({{"v.s", jumpIfEqual((0x80000000u - 0x31f64u) / 4)}}, kBootSe));
        g.startScript("v.s");
        g.updateFrame();
        CHECK(ended(g, "1001ad63"));
    }
    {
        // An index 2^30 on is the same variable (4 * index wraps): variable 5.
        Game a(madeUpGame({{"v.s", jumpIfEqual(0x40000005)}}));
        a.var(5) = 0;
        a.startScript("v.s");
        a.updateFrame();
        CHECK(!a.crashed() && a.diagnostics().errors.empty());
        CHECK_EQ(a.interp().pc, 0u);  // equal: the jump to 0 taken
        a.var(5) = 1;
        a.updateFrame();
        CHECK_EQ(a.interp().pc, 0x10u);  // not equal: on to the halt
    }
    {
        // An index that wraps back inside S below the backlog block (S + 0x1924, the dword before the backlog's count
        // S+0x1928): animated sprite 9's timer, the reset's zero (S's byte view, testStop_state): equal, the jump
        // taken. (The backlog block itself is kept as bytes: testFix_names.)
        Game g(madeUpGame({{"v.s", jumpIfEqual(0x3fff3e5e)}}));
        g.startScript("v.s");
        g.updateFrame();
        CHECK(!g.crashed() && g.diagnostics().errors.empty());
        CHECK_EQ(g.interp().pc, 0u);
    }
    {
        // Past S but not past the user space for every placement: B.
        Game g(madeUpGame({{"v.s", jumpIfEqual(0x10000000)}}));
        g.startScript("v.s");
        g.updateFrame();
        CHECK(stopped(g, "past the state block (B:"));
    }
    {
        // Op 04's u16 index: from 0x4101 (G's window type, past the name block's tables) inside S: G's window type,
        // its view flags and Enter latch (S's byte view, testStop_state), exact; past Printemps' 0x42960-byte S from
        // 0x4102 on (B).
        const Bytes set4101h = {0x04, 0x08, 0x01, 0x41, 7, 0, 0, 0, 0x5a, 0x04, 0, 0};
        Game h(madeUpGame({{"v.s", set4101h}}));
        h.startScript("v.s");
        h.updateFrame();
        CHECK(!h.crashed() && h.diagnostics().errors.empty());
        CHECK_EQ(h.text.windowType, 7);
        const Bytes set4101 = {0x04, 0x08, 0x01, 0x41, 7, 0, 0, 0, 0x5a, 0x04, 0, 0};
        Game p(madeUpGame({{"v.s", set4101}}, kBootSp));
        p.startScript("v.s");
        p.updateFrame();
        CHECK(!p.crashed() && p.diagnostics().errors.empty());
        CHECK_EQ(p.text.windowType, 7);
        const Bytes set4102 = {0x04, 0x08, 0x02, 0x41, 7, 0, 0, 0, 0x5a, 0x04, 0, 0};
        Game q(madeUpGame({{"v.s", set4102}}, kBootSp));
        q.startScript("v.s");
        q.updateFrame();
        CHECK(stopped(q, "past the state block (B:"));
    }

    // Read flags and config bytes past the block (Script.dll's .data global, any load address).
    auto errorOf = [](auto f) -> std::string {
        try {
            f();
        } catch (const ProcessEnd& e) {
            return std::string("A ") + e.what();
        } catch (const nyan::Error& e) {
            return std::string("E ") + e.what();
        }
        return "none";
    };
    {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        CHECK_EQ(errorOf([&] { g.setReadFlag(0x3fff, 1); }), std::string("none"));
        // Hiver's flags at Script.dll + 0x7ba18: + 0x7ff845e8 is + 0x80000000, past the user space wherever the
        // DLL's 0xb3d000 bytes sit.
        CHECK(errorOf([&] { g.readFlag(0x7ff845e8); }).rfind("A ", 0) == 0);
        CHECK(errorOf([&] { g.readFlag(0x7ff845e8); }).find("read-flag access") != std::string::npos);
        // .data: the load screen's slot caches (0x1009ba18, globals.hpp), zero until a reader fills them.
        CHECK_EQ(errorOf([&] { CHECK_EQ(g.readFlag(0x20000), 0); }), std::string("none"));
        // A 32-bit id wraps: 0xffffffff is the byte before the flags, config + 0xa5f (Hiver's flags at + 0xa60).
        CHECK_EQ(errorOf([&] { g.setReadFlag(0xffffffff, 9); }), std::string("none"));
        CHECK_EQ(g.configByte(0xa5f), 9);
        CHECK(errorOf([&] { g.readFlag(0xfffff000); }).find("config - 0x5a0") != std::string::npos);  // .data, C
        // .rdata and .reloc: read-only pages, so a store there is an access violation (a read: testGap_access).
        CHECK(errorOf([&] { g.setReadFlag(0xffff0000, 1); }).find("read-only .rdata") != std::string::npos);
        CHECK(errorOf([&] { g.setReadFlag(0xb30000 - 0x7ba18, 1); }).find("read-only .reloc") != std::string::npos);
        CHECK(errorOf([&] { g.readFlag(0x10000000); }).find("(B:") != std::string::npos);
        // E + 0x10: a .data byte nothing references, zero.
        CHECK_EQ(errorOf([&] { CHECK_EQ(g.configByte(Game::kConfigSize + 0x10), 0); }), std::string("none"));
        // A config byte at Script.dll + 0x80000000 (0x7afb8 + offset) faults for any caller.
        CHECK(errorOf([&] { g.configByte(0x80000000u - 0x7afb8u); }).rfind("A ", 0) == 0);
        // Before the block (a negative index wrapped): .data, C.
        CHECK(errorOf([&] { endingFlagByte(g, -0x200); }).find("config - 0xb4") != std::string::npos);
        CHECK(!g.crashed());  // thrown outside a frame: nothing recorded
    }
    {
        // Op 36 past the block (b2 0x30: E + 4, a .data byte nothing references): the byte changes, the game runs on.
        Game g(madeUpGame({{"c.s", Bytes{0x36, 0x04, 0x30, 0x01, 0x5a, 0x04, 0, 0}}}));
        g.startScript("c.s");
        g.updateFrame();
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.configByte(Game::kConfigSize + 4), 1);
    }

    // The step function's opcode read past the script's buffer.
    auto jumpTo = [](uint32_t target) {
        Bytes b = {0x0d, 0x08, 0x00, 0x00};
        put32le(b, target);
        return b;
    };
    {
        Game g(madeUpGame({{"j.s", jumpTo(0x80000000)}}));
        g.startScript("j.s");
        g.updateFrame();  // the jump
        CHECK(!g.crashed());
        g.updateFrame();
        CHECK(ended(g, "sh 0x1001d899 / 0x1001d8c6"));
    }
    {
        Game g(madeUpGame({{"j.s", jumpTo(0x80000000)}}, kBootSa));
        g.startScript("j.s");
        g.updateFrame();
        g.updateFrame();
        CHECK(ended(g, "sa 0x1001a529"));
    }
    {
        // A little past the buffer: heap contents, B.
        Game g(madeUpGame({{"j.s", jumpTo(0x100)}}));
        g.startScript("j.s");
        g.updateFrame();
        g.updateFrame();
        CHECK(stopped(g, "ran past the end of the script (B:"));
    }
    {
        // An opcode the dispatcher has no case for: its message box (D): the frame waits in it (testGap_access).
        Game g(madeUpGame({{"u.s", Bytes{0x03, 0x04, 0, 0, 0x5a, 0x04, 0, 0}}}));
        g.startScript("u.s");
        g.updateFrame();
        CHECK(!g.crashed() && g.messageBoxOpen() && g.state() == states::Run);
        CHECK(hasError(g, "(D: the frame waits in MessageBoxW"));
    }
    {
        // A length byte under 4: Nyanroid's check (C).
        Game g(madeUpGame({{"l.s", Bytes{0xb5, 0x02, 0, 0, 0x5a, 0x04, 0, 0}}}));
        g.startScript("l.s");
        g.updateFrame();
        CHECK(stopped(g, "(C: Nyanroid's check)"));
    }
}

}  // namespace

// ===== crash: text group (ops_text, font, ops_choice, screen_backlog) =====
// The faults the binaries prove end the PC's process end the game (Game::crashed); a fault whose outcome depends on
// a stack value stays the error and state 6.
void testCrash_text() {
    // A Hiver op 00 as installed (the fan patch: the text's own length, NUL-padded to 4), then the fast-forward's
    // end and the halt.
    auto hiverText = [](const std::string& text) {
        Bytes b = {0x00, 0x04, 0x00, 0x00};
        b.insert(b.end(), text.begin(), text.end());
        b.resize(4 + ((text.size() + 4) & ~size_t{3}), 0);
        b.insert(b.end(), kEndFast.begin(), kEndFast.end());
        return b;
    };
    // The ruby builder's copy (strlen from the second '<' on) past the cookie: 0x108 bytes or more replace the whole
    // cookie (A: the game ends); 0x105..0x107 only its low bytes (B: the error and state 6).
    for (const size_t rest : {size_t{0x110}, size_t{0x102}}) {
        auto g = textGame(hiverText("<ab<cd>" + std::string(rest, 'a')), kTextSh);
        g->startScript("t.s");
        runFrames(*g, 40);
        CHECK(hasError(*g, "stack cookie"));
        if (rest == 0x110) {
            CHECK(g->crashed());
            CHECK(!g->running());
            CHECK(g->diagnostics().crash.find("__report_gsfailure") != std::string::npos);
        } else {
            CHECK(!g->crashed());
            CHECK(g->running());
            CHECK_EQ(g->state(), states::Halt);
            CHECK(hasError(*g, "part of its stack cookie"));
        }
    }
    // A copy of 0x104 bytes ends at the cookie: no fault.
    {
        auto g = textGame(hiverText("<ab<cd>" + std::string(0x101, 'a')), kTextSh);
        g->startScript("t.s");
        runFrames(*g, 40);
        CHECK(!hasError(*g, "stack cookie"));
        CHECK(!g->crashed());
    }

    // The backlog page's ruby builder: the same copy across a full slot into the next one, and a ruby with no '>'.
    for (uint32_t stamp : {0x599f3338u, 0x55129944u}) {
        auto page = [&](const std::string& last, const std::string& next) {
            auto g = std::make_unique<Game>(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
            g->startScript("a.s");
            fillBacklog(*g, 3);
            g->text.backlog[2].text = last;
            g->text.backlog[2].name.clear();
            g->text.backlog[3].text = next;  // past the count: read only by a strlen running on from slot 2
            openBacklog(*g, states::Text);
            return g;
        };
        const std::string full = "<ab<cd>" + std::string(0xf9, 'a');  // 0x100 bytes, no NUL
        auto g = page(full, std::string(0x20, 'b'));                  // 0xfc + 0x20 bytes from the second '<'
        CHECK(g->crashed());
        CHECK(hasError(*g, "backlog's ruby copy"));
        g = page(full, std::string(9, 'b'));  // 0x105 bytes
        CHECK(!g->crashed());
        CHECK_EQ(g->state(), states::Halt);
        CHECK(hasError(*g, "part of its stack cookie"));
        g = page(full, "");  // 0xfc bytes: no fault
        CHECK(!g->crashed());
        CHECK(!hasError(*g, "stack cookie"));
        g = page("<ab<cd", "");
        CHECK(g->crashed());
        CHECK(g->diagnostics().crash.find("no '>'") != std::string::npos);
    }

    // The localiser's cave in D3D9Font (Printemps, Ete): ProcessEnd straight from AddText, with the address and EAX.
    {
        FontPatches cave;
        cave.fixedSpace = 11;
        cave.caveCoversJoin = true;
        TextLayer across(64, 64, nullptr, &cave);
        std::string what;
        try {
            across.addText(u"a\u3000b");
        } catch (const ProcessEnd& e) {
            what = e.what();
        }
        CHECK(what.find("0x10001fcf") != std::string::npos);
        CHECK(what.find("EAX 12288") != std::string::npos);
        TextLayer down(64, 64, nullptr, &cave);
        down.setFont({-12, false, 0, "@Made Up Face"});
        what.clear();
        try {
            down.addText(u"\n");
        } catch (const ProcessEnd& e) {
            what = e.what();
        }
        CHECK(what.find("EAX 0,") != std::string::npos);
    }

    // Op 4d's fade over 0 ms in the fade-in direction too (DIV by I+0x62c in sub-state 0 of either direction).
    for (const uint8_t direction : {uint8_t{0}, uint8_t{1}}) {
        Game f(madeUpGame({{"f.s", Bytes{0x4d, 0x08, 0x00, direction, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x04, 0x00,
                                         0x00}}}));
        f.startScript("f.s");
        for (int i = 0; i < 3 && f.updateFrame(); ++i) {
        }
        CHECK(f.crashed());
        CHECK(f.diagnostics().crash.find("op 4d") != std::string::npos);
    }

    // A fifth op 1d runs on as the PC does (testGap_names): its target 0 lands on the count byte, so its text goes
    // to slot 0 and the count ends at 1. No error, the game open.
    {
        Bytes s;
        for (int i = 0; i < 5; ++i) {
            const Bytes item = {0x1d, 0x08, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 'o', 'k'};
            s.insert(s.end(), item.begin(), item.end());
        }
        s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
        Game g(madeUpGame({{"c.s", s}}));
        g.startScript("c.s");
        for (int i = 0; i < 5; ++i) g.updateFrame();
        CHECK(!g.crashed());
        CHECK(g.running());
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.choice.count, 1);
    }
}

// ===== crash-scene: the scene group's faults that end the PC's process (Game::crash) =====
namespace {

void testCrash_scene() {
    // LoadImageLayer on a name with no '.' (Himorogi 0x10005d91, the CRT's invalid-parameter end): ProcessEnd from
    // the call itself, and through a script's state 4 the game closes.
    {
        Game g(configGame(hiverConfigDll()));
        Layer layer;
        createLayer(layer, 0x20, 0x20);
        bool ended = false;
        try {
            loadImageLayer(g, layer, "zq/none");
        } catch (const ProcessEnd&) {
            ended = true;
        }
        CHECK(ended);
        CHECK(!throws([&] { loadImageLayer(g, layer, "zq/none.bmp"); }));
    }
    {
        Bytes s = psNamed({0x10, 0, 0, 0}, "zq");  // op 10, a name with no '.'
        psAdd(s, {0x14, 0x08, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00});  // op 14 over 100 ms
        psAdd(s, psHalt());
        auto g = psGame({{"za.s", s}});
        g->startScript("za.s");
        for (int i = 0; i < 6 && !g->crashed(); ++i) g->updateFrame();
        CHECK(g->crashed());
        CHECK(!g->running());
        CHECK(g->diagnostics().crash.find("0x10005d91") != std::string::npos);
        CHECK(!g->updateFrame());
    }

    // The tween frame's IDIVs by the duration, in all four: 0 ends the process at the first (10027311; Printemps
    // 10022561), -1 at the first INT32_MIN product (mode 3's x, 100274cd), and runs on otherwise.
    for (uint32_t stamp : {0x599f3338u, 0x53362fbcu, 0x55129944u, 0x57271576u}) {
        Bytes z = animTween(1, 0, 0, 100, 0, 0, 0, 3, 0, 0, 100, 255, 0);
        z.insert(z.end(), {0x74, 0x04, 0x00, 0x00, 0x0e, 0x08, 0x00, 0x00, 0xa0, 0x86, 0x01, 0x00});
        auto d = animGame(z, stamp);
        createLayer(d->scene.slots[1], 40, 40);
        for (int i = 0; i < 4 && !d->crashed(); ++i) animFrame(*d, 0);
        CHECK(d->crashed());
        CHECK(d->diagnostics().crash.find("#DE") != std::string::npos);
    }
    for (uint32_t advance : {65536u, 2u}) {
        // x0 = 0, x1 = -32768, D = -1: e * dX = INT32_MIN at e = 65536.
        Bytes m = animTween(1, 0, 0, 100, 0, 0, 0, 3, -32768, 0, 100, 255, 0xffffffffu);
        m.insert(m.end(), {0x74, 0x04, 0x00, 0x00, 0x0e, 0x08, 0x00, 0x00, 0xa0, 0x86, 0x01, 0x00});
        auto d = animGame(m);
        createLayer(d->scene.slots[1], 40, 40);
        for (int i = 0; i < 3; ++i) animFrame(*d, 0);
        CHECK(!d->crashed());
        CHECK_EQ(d->anim.tween[1].running, 1);
        animFrame(*d, advance);
        CHECK_EQ(d->crashed(), advance == 65536u);
        if (advance == 65536u) CHECK(d->diagnostics().crash.find("100274cd") != std::string::npos);
    }

    // Op 83 over 0xffffffff ms (-1 to the IDIV): INT32_MIN / -1 once (now - start) * 255 wraps to INT32_MIN, at
    // 2^31 ms (1002fc9d).
    {
        Bytes f = {0x83, 0x08, 0x00, 0x01, 0xff, 0xff, 0xff, 0xff};
        psAdd(f, psHalt());
        auto g = psGame({{"za.s", f}});
        g->startScript("za.s");
        g->updateFrame();
        CHECK(g->updateFrame());  // sub-state 0, then 1's body: 0 / -1
        CHECK_EQ(g->scene.phase, 1);
        g->interp().waitStart = g->now() - 0x80000000u;
        CHECK(!g->updateFrame());
        CHECK(g->crashed());
        CHECK(g->diagnostics().crash.find("1002fc9d") != std::string::npos);
    }

    // The B sites stay the error (and for the anim ops state 6), the game open: op 72 with slot 29 (a layer
    // pointer read past the run). Op 12 with slot 12 stores into G's variables as the PC does (testGap_names).
    {
        auto b = animGame(animTween(29, 0, 0, 100, 0, 0, 0, 3, 0, 0, 100, 255, 100));
        animFrame(*b, 0);
        CHECK_EQ(b->state(), states::Halt);
        CHECK(!b->crashed());
        CHECK(b->running());
        Bytes s = psNamed({0x12, 0, 12, 0}, "zr.bmp");
        psAdd(s, psHalt());
        auto g = psGame({{"za.s", s}});
        g->startScript("za.s");
        CHECK(g->updateFrame());
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        CHECK(g->scene.slotName[2].empty());
        CHECK_EQ(static_cast<uint32_t>(g->var(0)), 0x622e727au);  // "zr.b"
    }
}

}  // namespace

// The misc group's faults that end the PC's process (Game::crash) against those whose outcome the binaries leave
// open (B: the error and state 6). Made-up DLLs and files only.
void testCrash_misc() {
    // Movie seen flags past config.dat's block. A made-up Script.dll whose one section (RVA 0x1000) is read-only or
    // writable, with SizeOfImage 0x2000.
    auto seenGame = [](uint32_t stamp, uint32_t characteristics, uint32_t n) {
        Bytes pe = madeUpPe(stamp);
        nyan::writeLE32(&pe[0x98 + 56], 0x2000);                   // SizeOfImage
        nyan::writeLE32(&pe[0x98 + 0xe0 + 36], characteristics);  // the section's flags
        std::vector<MadeUpEntry> entries;
        Bytes stored = pmMovieScript(n);
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        entries.push_back({"m.s", stored});
        return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
            {"script.iga", buildArchive(entries)}, {"plugin/Script.dll", pe}}));
    };
    const uint32_t toText = 0x10001000u - 0x1008ba18u;  // Hiver: seen[n] at 0x10001000, the section's start
    // Hiver's b2 with the movies off stores 1 there: read-only, an access violation; the game ends.
    {
        Game g(seenGame(0x599f3338, 0x60000020, toText));
        g.setConfigByte(0xcf, 1);
        g.startScript("m.s");
        CHECK(!g.updateFrame());
        CHECK(g.crashed());
        CHECK(!g.running());
        CHECK(psErrorHas(g, "read-only .text"));
        CHECK(psErrorHas(g, "10021a88"));
        CHECK(!g.updateFrame());  // nothing more runs
    }
    // Under a fast-forward the byte decides: Hiver's .text with no fan patch (no d3d9.dll) is the file's (C, exact:
    // testFix_access): a zero there is "not seen", so the store follows and the game ends.
    {
        Game g(seenGame(0x599f3338, 0x60000020, toText));
        g.setConfigByte(0xcf, 1);
        g.startScript("m.s");
        g.interp().fastForward = true;
        CHECK(!g.updateFrame());
        CHECK(g.crashed());
        CHECK(psErrorHas(g, "read-only .text"));
    }
    // .data past the block (seen[0x100] at config + 0x10b60, E + 0x8c): a byte nothing in the DLL references
    // (globals.hpp): the store lands and the game runs on.
    {
        Game g(seenGame(0x599f3338, 0xc0000040, 0x100));
        g.setConfigByte(0xcf, 1);
        g.startScript("m.s");
        g.updateFrame();
        CHECK(!g.crashed());
        CHECK(g.state() != states::Halt);
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.configByte(0x10b60), 1);
    }
    // Automne: b2 tests seen[1]; the movie state's seen[n] lies in the headers (0x10000100). The movie ends, and
    // sub-state 3's store (sa 1000fb22) ends the game.
    {
        Game g(seenGame(0x57271576, 0x60000020, 0x10000100u - 0x10085897u));
        g.setConfigByte(0xcf, 0);
        g.startScript("m.s");
        for (int i = 0; i < 4; ++i) g.updateFrame();
        CHECK_EQ(g.state(), states::Movie);
        CHECK_EQ(g.misc.movie.sub, 2);
        CHECK(g.running());
        g.misc.movieFinished(g);
        g.updateFrame();  // sub-state 2 sees the end
        CHECK_EQ(g.misc.movie.sub, 3);
        CHECK(!g.updateFrame());
        CHECK(g.crashed());
        CHECK(psErrorHas(g, "read-only headers"));
        CHECK(psErrorHas(g, "sa 1000fb22"));
    }

    // Op 61 into a live layer pointer, then op 8b's DestroyLayer (reads [p + 4]).
    auto wild = [](std::initializer_list<std::pair<uint8_t, uint8_t>> writes) {
        Bytes s;
        for (const auto& [index, value] : writes) s.insert(s.end(), {0x61, 0x04, index, value});
        s.insert(s.end(), {0x8b, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
        auto g = std::make_unique<Game>(madeUpGame({{"s.s", s}}));
        g->misc.search.cursor.exists = true;
        g->startScript("s.s");
        psRun(*g, static_cast<int>(writes.size()) + 2);
        return g;
    };
    {
        auto g = wild({{0x64, 0x80}});  // the top byte 0x80: p >= 0x80000000, the kernel's
        CHECK(g->crashed());
        CHECK(psErrorHas(*g, "0x80??????"));
        CHECK(psErrorHas(*g, "Himorogi 0x100085b6"));
    }
    {
        auto g = wild({{0x64, 0x00}, {0x63, 0x00}, {0x62, 0x12}});  // p = 0x000012??: [p + 4] below 0x10000
        CHECK(g->crashed());
        CHECK(psErrorHas(*g, "0x000012??"));
    }
    {
        auto g = wild({{0x64, 0x7f}});  // 0x7f??????: may be mapped (B)
        CHECK(!g->crashed());
        CHECK_EQ(g->state(), states::Halt);
        CHECK(psErrorHas(*g, "B)"));
    }
    {
        auto g = wild({{0x64, 0x7f}, {0x63, 0xff}});  // 0x7fff????: the guard and the kernel's
        CHECK(g->crashed());
    }

    // Hiver's search mask longer than the buffer up to .data's end (0xe1000 + 0x2048 bytes): from an archive the
    // memory stream's memcpy writes into .rsrc and the game ends; one byte less is B (the engine's globals); a loose
    // file of the same size goes through the CRT's read: B.
    auto maskGame = [](size_t size, bool archived) {
        PsDll dll;
        dll.wide(0x100703ec, "x/m%02d.bin");
        std::vector<MadeUpEntry> scripts;
        Bytes stored = psSearch(1);
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        scripts.push_back({"s.s", stored});
        std::map<std::string, Bytes> files{{"script.iga", buildArchive(scripts)}, {"plugin/Script.dll", dll.pe}};
        if (archived) files["x.iga"] = buildArchive({{"m01.bin", Bytes(size, 0)}});
        else files["x/m01.bin"] = Bytes(size, 0);
        auto g = std::make_unique<Game>(std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::move(files))));
        g->startScript("s.s");
        psRun(*g, 3);
        return g;
    };
    {
        auto g = maskGame(0xe1000 + 0x2049, true);
        CHECK(g->crashed());
        CHECK(psErrorHas(*g, "read-only .rsrc"));
    }
    for (const auto& [size, archived] :
         {std::pair{size_t{0xe1000 + 0x2048}, true}, std::pair{size_t{0xe1000 + 0x2049}, false}}) {
        auto g = maskGame(size, archived);
        CHECK(!g->crashed());
        CHECK_EQ(g->state(), states::Halt);
        CHECK(g->misc.search.maskFault);
    }

    // The CG view: a seen cell whose table entry is NULL (page 1 cell 3): the strlen faults; the game ends.
    {
        Game g(extrasGame(Volume::Hiver));
        g.setConfigByte(0x160 + 20, 1);
        g.overlays[10].present = true;
        g.setState(0x1f);
        g.updateFrame();
        g.clock().advance(1500);
        g.updateFrame();
        CHECK_EQ(g.extras.cg.sub, 2);
        g.mouseMove(0x4e + 2 * 0xe7, 0x9e);
        g.updateFrame();
        CHECK_EQ(g.extras.cg.cellHover, 3);
        extrasClick(g, 0x4e + 2 * 0xe7, 0x9e);
        g.updateFrame();
        CHECK(g.crashed());
        CHECK(psErrorHas(g, "entry 20 is NULL"));
    }
}

// The sound group's faults (ops_sound.cpp; the save / load screen's are in testScreenSaveLoad): where the PC's
// process ends the game closes (Game::crash); where the outcome is unknown (B) the error and state 6 stay. Made-up
// scripts and state.
void testCrash_sound() {
    const Bytes halt = {0x5a, 0x04, 0x00, 0x00};
    auto ended = [](Game& g, bool running, const std::string& what) {
        CHECK(!running);
        CHECK(g.crashed());
        CHECK(!g.running());
        CHECK(g.diagnostics().crash.find(what) != std::string::npos);
        CHECK(!g.updateFrame());
    };

    // A zero-duration fade: the per-frame fade's DIV faults (#DE) in UpdateFrame's tail, for the BGM and the SE slots,
    // fade-in and fade-out, in each game at its own address.
    struct FadeCase {
        uint32_t stamp;
        bool bgm, in;
        const char* at;
    };
    for (const FadeCase c : {FadeCase{0x599f3338, true, false, "0x10015b88"},
                             FadeCase{0x599f3338, true, true, "0x10015b4e"},
                             FadeCase{0x599f3338, false, false, "0x10015e04"},
                             FadeCase{0x53362fbc, false, true, "0x1001399a"},
                             FadeCase{0x55129944, true, false, "0x100137f8"},
                             FadeCase{0x57271576, false, false, "0x10013c74"}}) {
        Game g(madeUpGame({{"a.s", halt}}, c.stamp));
        g.startScript("a.s");
        SoundObject& o = c.bgm ? g.sound.bgm() : g.sound.se(0);
        o.exists = true;
        o.volume = o.fadeTarget = 30;
        o.fadeDuration = 0;
        (c.in ? o.fadeIn : o.fadeOut) = true;
        ended(g, g.updateFrame(), c.at);
    }
    // The same fade over 1 ms runs on.
    {
        Game g(madeUpGame({{"a.s", halt}}));
        g.startScript("a.s");
        g.sound.bgm().exists = true;
        g.sound.bgm().fadeDuration = 1;
        g.sound.bgm().fadeOut = true;
        CHECK(g.updateFrame());
        CHECK(!g.crashed());
        CHECK(g.diagnostics().errors.empty());
    }
    // Op 24 over 0 ms with a BGM: the fade's DIV faults at the end of the same frame.
    {
        Game g(madeUpGame({{"a.s", Bytes{0x24, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00}}}));
        g.startScript("a.s");
        g.setConfigDword(0xc, 30);
        g.sound.bgm().exists = true;
        ended(g, g.updateFrame(), "0x10015b88");
    }
    // Op bc (the BGM ramp up) over 0 ms with a BGM: the ramp's DIV (Hiver 0x100332b5, Ete 0x1002e065).
    for (const auto& [stamp, at] : {std::pair<uint32_t, const char*>{0x599f3338, "0x100332b5"},
                                    std::pair<uint32_t, const char*>{0x55129944, "0x1002e065"}}) {
        Game g(madeUpGame({{"a.s", Bytes{0xbc, 0x08, 0x50, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00}}},
                          stamp));
        g.startScript("a.s");
        g.setConfigDword(0xc, 30);
        g.sound.bgm().exists = true;
        ended(g, g.updateFrame(), at);
    }
    // The SE ramp down (mode 2) over 0 ms on slot 1: Automne 0x1002e3a5.
    {
        Game g(madeUpGame({{"a.s", halt}}, 0x57271576));
        g.startScript("a.s");
        g.sound.se(1).exists = true;
        g.sound.seRampMode = 2;
        g.sound.seFadeTime = 0;
        ended(g, g.updateFrame(), "0x1002e3a5");
    }

    // The BGM volume set, or a BGM fade-out started, with no BGM object: the store through NULL.
    {
        Game g(madeUpGame({{"a.s", halt}}));
        bool end = false;
        try {
            g.sound.setBgmVolume(g, 50);
        } catch (const ProcessEnd& e) {
            end = std::string(e.what()).find("access violation") != std::string::npos;
        }
        CHECK(end);
        end = false;
        try {
            g.sound.fadeOutBgm(g, 30, 1000);
        } catch (const ProcessEnd& e) {
            end = std::string(e.what()).find("access violation") != std::string::npos;
        }
        CHECK(end);
        // With one, neither faults.
        g.sound.bgm().exists = true;
        g.sound.setBgmVolume(g, 50);
        g.sound.fadeOutBgm(g, 30, 1000);
        CHECK(g.sound.bgm().fadeOut);
        CHECK(!g.crashed());
    }

    // B: an SE slot other than 0 or 1 (op 28 byte 2 = 2, op 29 byte 2 = 0x80) reads and writes the globals beside
    // the two: unknown, so the error and state 6, and the game stays open.
    for (const Bytes& op : {Bytes{0x28, 0x08, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00}, Bytes{0x29, 0x04, 0x80, 0x00}}) {
        Bytes script = op;
        script.insert(script.end(), halt.begin(), halt.end());
        Game g(madeUpGame({{"a.s", script}}));
        g.startScript("a.s");
        CHECK(g.updateFrame());
        CHECK(!g.crashed());
        CHECK_EQ(g.state(), states::Halt);
        CHECK(hasError(g, "SE slot"));
    }
}

namespace {

// ===== gap: Script.dll's bytes outside the config block, hangs, the dispatcher's message box =====
// fault.hpp's shared rule for a byte Nyanroid does not keep as its own field (Game::readDllByte / writeDllByte, used
// by configByte, setConfigByte, readFlag, setReadFlag and the movie's seen flags), the hang model (Game::hang:
// the frame never ends, the last finished frame stays) and the dispatcher's default case (Game::messageBox). Made-up
// Script.dll images and scripts.
struct GapSection {
    const char* name;
    uint32_t rva;
    Bytes data;
};
// A made-up Script.dll with the given sections (raw data from file offset 0x400) and SizeOfHeaders 0x400.
Bytes gapPe(uint32_t stamp, const std::vector<GapSection>& sections) {
    Bytes pe = madeUpPe(stamp);
    pe.resize(0x400);
    nyan::writeLE32(&pe[0x98 + 60], 0x400);  // SizeOfHeaders
    pe[0x86] = static_cast<uint8_t>(sections.size());
    for (size_t i = 0; i < sections.size(); ++i) {
        const size_t sec = 0x98 + 0xe0 + 40 * i;
        std::fill(pe.begin() + static_cast<std::ptrdiff_t>(sec), pe.begin() + static_cast<std::ptrdiff_t>(sec + 40), 0);
        std::memcpy(&pe[sec], sections[i].name, std::strlen(sections[i].name));
        const uint32_t size = static_cast<uint32_t>(sections[i].data.size());
        nyan::writeLE32(&pe[sec + 8], size);
        nyan::writeLE32(&pe[sec + 12], sections[i].rva);
        nyan::writeLE32(&pe[sec + 16], size);
        nyan::writeLE32(&pe[sec + 20], static_cast<uint32_t>(pe.size()));
        pe.insert(pe.end(), sections[i].data.begin(), sections[i].data.end());
    }
    return pe;
}
std::shared_ptr<GameFiles> gapGame(const Bytes& pe, const std::vector<std::pair<std::string, Bytes>>& scripts) {
    std::vector<MadeUpEntry> entries;
    for (const auto& [name, bytes] : scripts) {
        Bytes stored = bytes;
        for (auto& b : stored) b = static_cast<uint8_t>(~b);
        entries.push_back({name, stored});
    }
    return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(
        std::map<std::string, Bytes>{{"script.iga", buildArchive(entries)}, {"plugin/Script.dll", pe}}));
}
void gapWide(Bytes& data, uint32_t at, const std::string& s) {
    for (size_t i = 0; i <= s.size(); ++i) data[at + 2 * i] = static_cast<uint8_t>(i < s.size() ? s[i] : 0);
}

void testGap_access() {
    auto errorOf = [](auto f) -> std::string {
        try {
            f();
        } catch (const ProcessEnd& e) {
            return std::string("A ") + e.what();
        } catch (const FrameHang& e) {
            return std::string("H ") + e.what();
        } catch (const nyan::Error& e) {
            return std::string("E ") + e.what();
        }
        return "none";
    };
    auto has = [](const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; };

    // --- The shared rule's parts (fault.hpp) ---
    // A block of 0x2000 bytes anywhere in 0x10000..0x7ffeffff: + 0x7fff0000 and + 0x80000000 land past the user space
    // (or wrap below 0x10000) wherever it sits; + 0x7ffd0000 is inside it for a block at 0x10000, and 1 MiB before
    // the block is inside it for a block high enough.
    CHECK(noAccessWherever(0x2000, 0x7fff0000u));
    CHECK(noAccessWherever(0x2000, 0x80000000u));
    CHECK(!noAccessWherever(0x2000, 0x7ffd0000u));
    CHECK(!noAccessWherever(0x2000, 0xfff00000u));
    for (Volume v : {Volume::Printemps, Volume::Ete, Volume::Automne, Volume::Hiver}) {
        const DllLayout& d = dllLayout(v);
        CHECK_EQ(d.sections.front().start, 0u);
        CHECK_EQ(d.sections.back().end, d.imageSize);
        for (size_t i = 1; i < d.sections.size(); ++i) CHECK_EQ(d.sections[i].start, d.sections[i - 1].end);
        bool data = false;
        for (const DllSection& s : d.sections) {
            if (std::string(s.name) != ".data") continue;
            data = s.start == d.dataBegin && s.end == d.dataEnd && s.writable;
        }
        CHECK(data);
        CHECK(d.config >= d.dataBegin && d.config + Game::kConfigSize <= d.dataEnd);
    }

    // A made-up Hiver Script.dll: .text at 0x1000, .rdata at 0x6b000 (a read-flag byte at + 0xa18, a relocated dword
    // at + 0x20, the import address table at + 0x100, the message box's strings), .reloc at 0xb2e000 (one block).
    Bytes rdata(0x6000, 0);
    rdata[0xa18] = 0x5c;
    rdata[0x22] = 0x77;
    gapWide(rdata, 0x5310, "N %8d %#08x");  // the default case's format (sh 0x10070310)
    gapWide(rdata, 0x534c, "Cap");          // its caption (sh 0x1007034c)
    Bytes reloc(0x10, 0);
    nyan::writeLE32(&reloc[0], 0x6b000);
    nyan::writeLE32(&reloc[4], 0xc);
    reloc[8] = 0x20;
    reloc[9] = 0x30;  // HIGHLOW at page + 0x20
    Bytes hiverPe = gapPe(kBootSh, {{".text", 0x1000, Bytes(0x100, 0x90)}, {".rdata", 0x6b000, rdata},
                                    {".reloc", 0xb2e000, reloc}});
    nyan::writeLE32(&hiverPe[0x98 + 96 + 8 * 5], 0xb2e000);  // the base relocations
    nyan::writeLE32(&hiverPe[0x98 + 96 + 8 * 5 + 4], 0xc);
    nyan::writeLE32(&hiverPe[0x98 + 96 + 8 * 12], 0x6b100);  // the IAT
    nyan::writeLE32(&hiverPe[0x98 + 96 + 8 * 12 + 4], 8);
    const Bytes halt = {0x5a, 0x04, 0, 0};
    auto toRva = [](uint32_t rva) { return static_cast<size_t>(rva - 0x7afb8u); };  // config + this: Script.dll + rva
    {
        Game g(gapGame(hiverPe, {{"a.s", halt}}));
        // A read in a read-only part runs on with the module's byte (C, exact); a store there is A.
        CHECK_EQ(errorOf([&] { CHECK_EQ(g.readFlag(0xffff0000), 0x5c); }), std::string("none"));  // .rdata + 0xa18
        CHECK(has(errorOf([&] { g.setReadFlag(0xffff0000, 1); }), "A "));
        CHECK(has(errorOf([&] { g.setReadFlag(0xffff0000, 1); }), "read-only .rdata"));
        CHECK(has(errorOf([&] { g.setReadFlag(0xffff0000, 1); }), "read-flag store"));
        CHECK_EQ(g.configByte(toRva(0x80)), 'P');  // the headers
        CHECK_EQ(g.configByte(toRva(0x500)), 0);   // past SizeOfHeaders: the loader's zeros
        // The loader's bytes: not settled (B). Hiver's .text with no fan patch (no d3d9.dll): the file's (testFix_access).
        CHECK(has(errorOf([&] { g.configByte(toRva(0x98 + 28 + 1)); }), "ImageBase"));
        CHECK(has(errorOf([&] { g.configByte(toRva(0x6b022)); }), "relocated dword"));
        CHECK(has(errorOf([&] { g.configByte(toRva(0x6b104)); }), "import address table"));
        CHECK_EQ(g.configByte(toRva(0x1010)), 0x90);
        CHECK(has(errorOf([&] { g.setConfigByte(toRva(0x1010), 1); }), "read-only .text"));
        CHECK(has(errorOf([&] { g.setConfigByte(toRva(0x80), 1); }), "read-only headers"));
        CHECK(has(errorOf([&] { g.setConfigByte(toRva(0xb2e004), 1); }), "read-only .reloc"));
        // readConfig gives the same as a result: Known, Unknown (B), MayFault past the image (B).
        CHECK(g.readConfig(toRva(0x6ba18)).kind == ByteRead::Known && g.readConfig(toRva(0x6ba18)).value == 0x5c);
        CHECK(g.readConfig(toRva(0x6b022)).kind == ByteRead::Unknown);
        CHECK(g.readConfig(toRva(0x10000000)).kind == ByteRead::MayFault);
        CHECK(has(g.readConfig(toRva(0x10000000)).why, "past Script.dll's image (B:"));
        // Past the image and past the user space for every load address: a read and a store are A.
        CHECK(has(errorOf([&] { g.readConfig(toRva(0x80000000u)); }), "A "));
        CHECK(has(errorOf([&] { g.setConfigByte(toRva(0x80000000u), 1); }), "no-access wherever"));
        CHECK(has(errorOf([&] { g.setConfigByte(toRva(0x10000000), 1); }), "E "));  // B
        // .data: the header copies and the engine globals after them as Nyanroid keeps them (exact); a heap value B;
        // another global C. Read flag 0xaaf5a0 is op 3f's copy (0x10b2afb8), 0xaafa88 the run flag (0x10b2b4a0),
        // 0xaafa84 the state block's pointer (0x10b2b49c).
        CHECK_EQ(errorOf([&] { g.setReadFlag(0xaaf5a0, 7); }), std::string("none"));
        CHECK_EQ(g.readFlag(0xaaf5a0), 7);
        CHECK(g.globals.byte(0x10b2afb8) == std::optional<uint8_t>(7));
        CHECK_EQ(g.readFlag(0xaafa88), 1);  // running
        CHECK(has(errorOf([&] { g.readFlag(0xaafa84); }), "heap address"));
        CHECK(has(errorOf([&] { g.readFlag(0xaafa84); }), "(B:"));
        CHECK_EQ(errorOf([&] { g.setReadFlag(0xaafa88, 0); }), std::string("none"));  // the run flag's field
        CHECK(!g.running());
        CHECK_EQ(errorOf([&] { g.setReadFlag(0xaafa88, 2); }), std::string("none"));  // a bool's byte: != 0
        CHECK(g.running());
        CHECK_EQ(g.readFlag(0xaafa88), 2);
        CHECK_EQ(errorOf([&] { CHECK_EQ(g.readFlag(0x20000), 0); }), std::string("none"));  // a slot cache
        CHECK(!g.crashed());  // thrown outside a frame: nothing recorded
    }
    {
        // Ete's .add (writable, the localiser's): its file byte, then the byte a store left (DllGlobals). Ete's block
        // is at 0x73db8.
        Bytes add(0x1000, 0);
        add[0x10] = 0x4f;
        Game g(gapGame(gapPe(kBootSe, {{".add", 0xa54000, add}}), {{"a.s", halt}}));
        const size_t at = 0xa54010u - 0x73db8u;
        CHECK_EQ(g.configByte(at), 0x4f);
        CHECK_EQ(errorOf([&] { g.setConfigByte(at, 1); }), std::string("none"));
        CHECK_EQ(g.configByte(at), 1);
        // Ete's .patch (read-only cave code): a store is A.
        CHECK(has(errorOf([&] { g.setConfigByte(0xa53000u - 0x73db8u, 1); }), "read-only .patch"));
    }
    {
        // The movie's seen flag at Script.dll + 0x80000000 (Hiver n = 0x7ff745e8): b2's read (10021a52) faults for
        // every load address, before the byte could decide anything: the game ends even without a fast-forward.
        Game g(gapGame(hiverPe, {{"m.s", pmMovieScript(0x7ff745e8)}}));
        g.startScript("m.s");
        CHECK(!g.updateFrame());
        CHECK(g.crashed());
        CHECK(has(g.diagnostics().crash, "the seen flag's read (10021a52)"));
        // A read-only byte the module settles (.rdata): under a fast-forward it decides: 0 is not seen, the movie
        // plays.
        Game r(gapGame(hiverPe, {{"m.s", pmMovieScript(0x6b500u - 0x8ba18u)}}));
        r.startScript("m.s");
        r.interp().fastForward = true;
        r.updateFrame();
        CHECK(!r.crashed());
        CHECK_EQ(r.state(), states::Movie);
        CHECK(!r.interp().fastForward);
    }

    // --- Hangs: the frame never ends (fault.hpp FrameHang) ---
    // The alpha of the green overlay the frame list draws (-1: not drawn).
    auto green = [](const Frame& f) {
        for (const DrawOp& op : f.ops)
            if (op.source.kind == LayerSource::Kind::Fill && op.source.fill == 0xff00ff00u) return int{op.alpha};
        return -1;
    };
    {
        // A fast-forward that never ends (op 0d jumps to itself): the step loop never leaves the frame (the loop watch
        // reports it, testFix_access). The last finished frame stays (its overlay at alpha 255), nothing more runs,
        // input is not latched.
        Game g(madeUpGame({{"j.s", Bytes{0x0d, 0x08, 0, 0, 0, 0, 0, 0}}}));
        g.startScript("j.s");
        g.fillOverlay(0, 16, 16, 0xff00ff00u, 255);
        CHECK(g.updateFrame());  // one jump
        CHECK_EQ(green(g.frame()), 255);
        g.overlays[0].alpha = 9;
        g.interp().fastForward = true;
        CHECK(g.updateFrame());
        CHECK(g.hung() && g.frozen() && !g.crashed() && g.running());
        CHECK(has(g.diagnostics().hang, "an endless loop"));
        CHECK(hasError(g, "an endless loop"));
        CHECK_EQ(green(g.frame()), 255);
        CHECK_EQ(g.state(), states::Run);
        g.mouseButtons(1, 5, 5);
        g.clock().tick();
        CHECK(g.updateFrame());
        CHECK(!g.input().left);
        CHECK_EQ(green(g.frame()), 255);
        CHECK(g.updateFrame() && g.hung());
    }
    {
        // The save screen's ruby skip with no '>' in 256 bytes: its scan never ends (a hang, not an error).
        Bytes line(0x10, 0);
        const std::string text = "<AB<cdef";
        line.insert(line.end(), text.begin(), text.end());
        line.resize(line.size() + 0x200, 0);
        SaveLoadScreen s;
        CHECK(has(errorOf([&] { walkSlotText(s, line, 0x10, [](std::string_view) {}); }), "H "));
    }

    // --- The dispatcher's message box (D) ---
    {
        // op 0d to 8, then op 03, which Hiver's dispatcher has no case for.
        Game g(gapGame(hiverPe, {{"u.s", Bytes{0x0d, 0x08, 0, 0, 8, 0, 0, 0, 0x03, 0x04, 0, 0}}}));
        g.initialize();
        g.startScript("u.s");
        g.fillOverlay(0, 16, 16, 0xff00ff00u, 255);
        CHECK(g.updateFrame());  // the jump
        g.overlays[0].alpha = 9;
        g.beginTransition(100);
        CHECK(g.updateFrame());  // the box
        const Diagnostics& d = g.diagnostics();
        CHECK(g.messageBoxOpen() && g.frozen() && !g.hung());
        CHECK_EQ(d.messageBox, std::string("N        3 0x000008"));
        CHECK_EQ(d.messageBoxCaption, std::string("Cap"));
        CHECK_EQ(d.messageBoxes, 1u);
        CHECK(hasError(g, "(D: the frame waits in MessageBoxW"));
        CHECK_EQ(g.state(), states::Run);
        CHECK_EQ(g.interp().pc, 8u);
        // The frame waits: the last finished frame is shown, its end (the transition's start) has not run.
        CHECK_EQ(green(g.frame()), 255);
        CHECK(!g.transition.started);
        g.mouseButtons(1, 5, 5);  // the box has no owner: the game window's input still reaches the exports
        CHECK(g.updateFrame());
        CHECK_EQ(d.messageBoxes, 1u);
        CHECK(!g.input().left);
        // OK: the frame runs on to its end; the next frame's step opens the box again.
        CHECK(g.closeMessageBox());
        CHECK(!g.messageBoxOpen() && d.messageBox.empty());
        CHECK(g.transition.started);
        CHECK_EQ(green(g.frame()), 9);
        CHECK(g.updateFrame());
        CHECK(g.input().left);  // latched by the frame after the box
        CHECK(g.messageBoxOpen());
        CHECK_EQ(d.messageBoxes, 2u);
        // Closing the window between two boxes: the quit dialog runs in place of the state switch, so no box.
        CHECK(g.closeMessageBox());
        g.requestExit();
        CHECK(g.updateFrame());
        CHECK(!g.messageBoxOpen());
        CHECK_EQ(d.messageBoxes, 2u);
    }
    {
        // Under a fast-forward the step loop dispatches the opcode again after every OK, in the same frame: a hang with
        // the box up; each OK brings the next box.
        Game g(gapGame(hiverPe, {{"u.s", Bytes{0x03, 0x04, 0, 0}}}));
        g.startScript("u.s");
        g.interp().fastForward = true;
        CHECK(g.updateFrame());
        CHECK(g.messageBoxOpen() && g.hung());
        CHECK_EQ(g.diagnostics().messageBox, std::string("N        3 00000000"));  // '#' adds no 0x to a zero
        CHECK(g.closeMessageBox());
        CHECK(g.messageBoxOpen());
        CHECK_EQ(g.diagnostics().messageBoxes, 2u);
    }
    {
        // Printemps' strings: the format at 0x10064e34, the caption at 0x10064e70; its dispatcher's bound is 0xba.
        Bytes sp(0x6000, 0);
        gapWide(sp, 0x4e34, "[%8d][%#08x]");
        gapWide(sp, 0x4e70, "Sp");
        Game g(gapGame(gapPe(kBootSp, {{".rdata", 0x60000, sp}}), {{"u.s", Bytes{0xbb, 0x04, 0, 0}}}));
        g.startScript("u.s");
        CHECK(g.updateFrame());
        CHECK(g.messageBoxOpen());
        CHECK_EQ(g.diagnostics().messageBox, std::string("[     187][00000000]"));
        CHECK_EQ(g.diagnostics().messageBoxCaption, std::string("Sp"));
    }
}

}  // namespace

// ===== gap-names: the name and text overruns the DLLs make with no bound, modelled byte by byte =====
namespace {

// Op `op` with a 4-byte header and byte 3 = the name's size (ops 02, 0f, 12, ae, b4), slot byte 2.
Bytes gnNamed(uint8_t op, uint8_t slot, const std::string& name) {
    Bytes b = {op, 0x04, slot, static_cast<uint8_t>(name.size())};
    b.insert(b.end(), name.begin(), name.end());
    return b;
}

// Op 1d: an 8-byte header (byte 2 = the text's size, the target at +4), then the text.
Bytes gnItem(const std::string& text, uint32_t target) {
    Bytes b = {0x1d, 0x08, static_cast<uint8_t>(text.size()), 0x00};
    put32le(b, target);
    b.insert(b.end(), text.begin(), text.end());
    return b;
}

// Op 13: slot byte 2, scale byte 3, x / y s16 at +4 / +6.
Bytes gnPlace(uint8_t slot, uint8_t scale, int16_t x, int16_t y) {
    return {0x13, 0x08, slot, scale, static_cast<uint8_t>(x), static_cast<uint8_t>(x >> 8), static_cast<uint8_t>(y),
            static_cast<uint8_t>(y >> 8)};
}

// A made-up game running `ops` then op 5a, stepped until the script halts (or an error stops it).
std::unique_ptr<Game> gnRun(const Bytes& ops, uint32_t stamp = 0x599f3338) {
    Bytes s = ops;
    psAdd(s, psHalt());
    auto g = psGame({{"za.s", s}}, stamp);
    g->startScript("za.s");
    for (int i = 0; i < 12 && g->state() != states::Halt && !g->crashed(); ++i) g->updateFrame();
    return g;
}

void testGap_names() {
    const std::string a80(0x80, 'a');
    // Op 12's slot byte with no bound (Hiver: G+0x319ac + 0x80 * slot): -1 is the background name, 10 the script
    // name, 11 the extra name, 12 the variables, 20 the tables after them; all inside G, and the PC runs on.
    {
        Bytes ops = gnNamed(0x12, 0xff, "zr.bmp");
        psAdd(ops, gnNamed(0x12, 10, "zv"));
        psAdd(ops, gnNamed(0x12, 11, "zw"));
        psAdd(ops, gnNamed(0x12, 12, "zx\x01"));
        psAdd(ops, gnNamed(0x12, 20, "zy"));
        auto g = gnRun(ops);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->scene.background, std::string("zr.bmp"));
        CHECK_EQ(g->scene.scriptName, std::string("zv"));
        CHECK_EQ(g->scene.extraName, std::string("zw"));
        CHECK_EQ(static_cast<uint32_t>(g->var(0)), 0x01787au);
        CHECK_EQ(g->scene.tables[0], 'z');
        CHECK_EQ(g->scene.tables[1], 'y');
        CHECK_EQ(readName(*g, 0), std::string("zr.bmp"));
    }
    // Below -1 the backlog's voice lines (fix round: stored there, testFix_names).
    // A name of 0x80 bytes or more runs on into the next buffer, and the readers' strlen runs on with it.
    {
        auto g = gnRun(gnNamed(0x12, 0, a80 + "zr.bmp"));
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->scene.slotName[0], a80);
        CHECK_EQ(g->scene.slotName[1], std::string("zr.bmp"));
        CHECK_EQ(readName(*g, 0x80), a80 + "zr.bmp");
        CHECK(named(*g, 0x100));
        // Slot 9's tail goes to the script name; slot 1's own store zeroes its whole buffer, the overrun included.
        auto h = gnRun(gnNamed(0x12, 9, a80 + "zq"));
        CHECK_EQ(h->scene.scriptName, std::string("zq.s"));  // over the loader's "za.s", not zeroed
        Bytes both = gnNamed(0x12, 0, a80 + "zr.bmp");
        psAdd(both, gnNamed(0x12, 1, "z"));
        auto k = gnRun(both);
        CHECK_EQ(k->scene.slotName[1], std::string("z"));
        CHECK_EQ(readName(*k, 0x80), a80 + "z");
    }
    // Ops 0f and ae (the background) and b4 (the extra name). Op 0f clears the slots and the extra name after its
    // store, so its overrun into slot 0 is gone; ae does not clear them; b4's runs into the variables.
    {
        auto g = gnRun(gnNamed(0x0f, 0, a80 + "zz"));
        CHECK_EQ(g->scene.background, a80);
        CHECK(g->scene.slotName[0].empty());
        auto h = gnRun(gnNamed(0xae, 0, a80 + "zz"));
        CHECK_EQ(h->scene.background, a80);
        CHECK_EQ(h->scene.slotName[0], std::string("zz"));
        auto k = gnRun(gnNamed(0xb4, 0, a80 + "\x05\x01"));
        CHECK_EQ(k->scene.extraName, a80);
        CHECK_EQ(k->var(0), 0x105);
    }
    // Printemps: 0x100-byte buffers from G+0x318d8, the script name 0x80 at +0xb00: slot 10 is the script name and
    // the extra name's first half, 11 its second half and the variables.
    {
        auto g = gnRun(gnNamed(0x12, 10, a80 + "zs"), 0x53362fbc);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->scene.scriptName, a80);
        CHECK_EQ(g->scene.extraName, std::string("zs"));
        auto h = gnRun(gnNamed(0x12, 11, std::string(0x80, '\0') + "\x07"), 0x53362fbc);
        CHECK_EQ(h->var(0), 7);
        auto k = gnRun(gnNamed(0x12, 0xff, "zp"), 0x53362fbc);
        CHECK_EQ(k->scene.background, std::string("zp"));
    }
    // Op 02 / the loader: memset(G+0x31eac, 0, 0x80) and a memcpy of the whole name, the tail in the extra name.
    {
        const std::string name = std::string(0x7e, 'z') + "ab.s";
        Bytes ops = gnNamed(0x12, 11, "zold");
        psAdd(ops, gnNamed(0x02, 0, name));
        Bytes next = psHalt();
        auto g = psGame({{"za.s", [&] { Bytes s = ops; psAdd(s, psHalt()); return s; }()}, {name, next}});
        g->startScript("za.s");
        for (int i = 0; i < 6 && g->state() != states::Halt; ++i) g->updateFrame();
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->interp().scriptName, name);
        CHECK_EQ(g->scene.scriptName, name.substr(0, 0x80));
        CHECK_EQ(g->scene.extraName, std::string(".sld"));  // the loader zeroes only its 0x80 bytes
        CHECK_EQ(readName(*g, 0x580), name + "ld");
    }
    // The save keeps the buffers' bytes, overruns included, and the load gives the same file back.
    for (const Volume v : {Volume::Hiver, Volume::Printemps}) {
        const bool sp = v == Volume::Printemps;
        const uint32_t stride = sp ? 0x100 : 0x80;
        auto g = sdGame(v);
        storeName(*g, stride, stride, std::string(stride, 'a') + "zr.bmp", "the test");
        g->setReturnState(states::Text);
        const Bytes blob = serializeState(*g);
        const size_t slot0 = 5 + stride;
        CHECK_EQ(blob[slot0 + stride - 1], 'a');
        CHECK_EQ(blob[slot0 + stride], 'z');
        auto h = sdGame(v);
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK_EQ(h->scene.slotName[0], std::string(stride, 'a'));
        CHECK_EQ(readName(*h, stride), std::string(stride, 'a') + "zr.bmp");
        h->setReturnState(states::Text);
        CHECK(serializeState(*h) == blob);
    }
    // The load's voice name: the last line's voice with no NUL runs on into the background name (restored just
    // before), and the copy runs over the SE names.
    {
        auto g = sdGame(Volume::Hiver);
        g->setReturnState(states::Text);
        g->text.backlogCount = 256;
        g->text.backlog[255].voice = std::string(0x100, 'v');
        g->scene.background = "zq.bmp";
        const Bytes blob = serializeState(*g);
        auto h = sdGame(Volume::Hiver);
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->sound.names[0x17f], 'v');
        CHECK_EQ(h->sound.names[0x180], 'z');
        CHECK_EQ(h->sound.names[0x181], 'q');
        CHECK_EQ(h->sound.names[0x185], 'p');
    }
    // Final review: a count past 256 reads the voice name on in G's name block (count 300: name block + 0x2b00, in the
    // tables, which the load's S reset has zeroed: an empty name, no copy), exact through nameByte where it used to
    // be an error; a count under -511 reads S's fields below the backlog (S's byte view, testStop_state): -600's line
    // lies 0x3fd4 bytes before S's start, the heap's memory beside the block (B, thrown).
    {
        auto g = sdGame(Volume::Hiver);
        g->setReturnState(states::Text);
        g->text.backlogCount = 300;
        const Bytes blob = serializeState(*g);
        auto h = sdGame(Volume::Hiver);
        h->scene.tables[0x2b00 - 0xa80] = 'z';
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->scene.tables[0x2b00 - 0xa80], 0);
        CHECK_EQ(h->sound.names[0x80], 0);
        g->text.backlogCount = -600;
        const Bytes low = serializeState(*g);
        auto k = sdGame(Volume::Hiver);
        CHECK(throws([&] { restoreSave(*k, low, LoadPath::Quick); }));
    }
    // Op 1d: a text of 0x80 bytes or more runs into the next slot; the fourth's over the unnamed byte I+0x1d2f and
    // the targets; one that reaches the count byte moves the rest of its copy out of the window: B.
    {
        Bytes ops = gnItem(a80 + "zb", 0x10);
        auto g = gnRun(ops);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->choice.options[0].text, a80);
        CHECK_EQ(g->choice.options[1].text, std::string("zb"));
        CHECK_EQ(g->choice.count, 1);
        CHECK_EQ(g->choice.options[0].length, 0x82);
        Bytes four;
        for (int i = 0; i < 3; ++i) psAdd(four, gnItem("zo", 0x10));
        psAdd(four, gnItem(a80 + "p" + "\x01\x02\x03\x04" + "\x05", 0x10));
        auto h = gnRun(four);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->choice.count, 4);
        CHECK_EQ(h->choice.windowPads[0], 'p');
        CHECK_EQ(h->choice.options[0].target, 0x04030201u);
        CHECK_EQ(h->choice.options[1].target, 0x10u - 0x10u + 0x05u);
        // A text with no NUL up to the never-written byte: the menu's strlen of slot 3 would read the heap's byte.
        auto k = gnRun([&] {
            Bytes b;
            for (int i = 0; i < 3; ++i) psAdd(b, gnItem("zo", 0x10));
            psAdd(b, gnItem(a80, 0x10));
            return b;
        }());
        CHECK(throws([&] { optionWindowByte(*k, 0x1d2f); }));
        CHECK_EQ(optionWindowByte(*k, 0x1d2e), 'a');
        Bytes over;
        for (int i = 0; i < 3; ++i) psAdd(over, gnItem("zo", 0x10));
        psAdd(over, gnItem(a80 + std::string(0x13, 'q'), 0x10));
        auto m = gnRun(over);
        CHECK(!m->crashed());
        CHECK_EQ(m->state(), states::Halt);
        CHECK(hasError(*m, "outside the interpreter fields"));
        // A fifth op 1d: its target's low byte is the new count.
        Bytes five;
        for (int i = 0; i < 4; ++i) psAdd(five, gnItem("zo", 0x10));
        psAdd(five, gnItem("zf", 0x102));
        auto f = gnRun(five);
        CHECK(f->diagnostics().errors.empty());
        CHECK_EQ(f->choice.count, 3);
        CHECK_EQ(f->choice.options[2].text, std::string("zf"));
        CHECK_EQ(f->choice.options[2].length, 2);
        CHECK_EQ(f->choice.windowPads[1], 1);  // the target's second byte, I+0x1d41
    }
    // Op 13 outside the ten slots (Hiver): slot 10's scale is tween 0's running byte, its x slot 0's y, its y the
    // first four scale bytes; slot -1's x is the count byte and the three unnamed bytes after it. A running byte
    // of 1 starts tween 0 with a duration of 0: the tween frame's IDIV ends the process, as on the PC.
    {
        auto d = gnRun(gnPlace(10, 1, 0x1234, -2));
        CHECK(d->crashed());
        CHECK(d->diagnostics().crash.find("10027311") != std::string::npos);
        auto g = gnRun(gnPlace(10, 0, 0x1234, -2));
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->anim.tween[0].running, 0);
        CHECK_EQ(g->scene.slotY[0], 0x1234);
        CHECK_EQ(g->scene.slotScale[0], 0xfe);
        CHECK_EQ(g->scene.slotScale[3], 0xff);
        auto h = gnRun(gnPlace(0xff, 7, 0x0302, 0x55));
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->choice.count, 2);
        CHECK_EQ(h->choice.windowPads[1], 3);
        CHECK_EQ(h->choice.windowPads[2], 0);
        CHECK_EQ(h->scene.slotX[9], 0x55);
        CHECK_EQ(static_cast<uint32_t>(h->scene.slotY[9]) >> 24, 7u);
        // Printemps' run ends with the scale bytes: slot 10's scale is past it, B.
        auto k = gnRun(gnPlace(10, 1, 0, 0), 0x53362fbc);
        CHECK_EQ(k->state(), states::Halt);
        CHECK(hasError(*k, "outside the interpreter fields"));
        auto p = gnRun(gnPlace(0xff, 1, -3, 4), 0x53362fbc);  // x as a word over the count byte and the next
        CHECK(p->diagnostics().errors.empty());
        CHECK_EQ(p->choice.count, 0xfd);
        CHECK_EQ(p->choice.windowPads[1], 0xff);
    }
    // The snapshot's speaker name runs on into the next slots' names, from slot 63 into the op b8 bytes, and past
    // the end of S: B.
    {
        Game g(madeUpGame({{"c.s", psHalt()}}));
        g.startScript("c.s");
        g.text.name = std::string(0x84, 'n');
        g.choice.snapshot(g);
        CHECK_EQ(g.choice.snapshots[0].speakerName, std::string(0x80, 'n'));
        CHECK_EQ(g.choice.snapshots[1].speakerName, std::string(4, 'n'));
        g.interp().choiceDepth = 63;
        g.choice.snapshot(g);
        CHECK_EQ(g.choice.snapshots[63].speakerName, std::string(0x80, 'n'));
        CHECK_EQ(g.choice.snapshots[3].byteB8, 'n');
        CHECK_EQ(g.choice.snapshots[4].byteB8, 0);
        g.text.name = std::string(0x80 + 0x41, 'n');
        CHECK(throws([&] { g.choice.snapshot(g); }));
    }
    // The pick's backlog line: strcat_s of the option's text, which runs on through the next slots; past the line's
    // 0x100 bytes the CRT's invalid-parameter end (A, the game ends).
    for (const bool longer : {false, true}) {
        Bytes c = {0x1c, 0x04, 0x00, 0x00};
        psAdd(c, gnItem(a80, 0x30));
        psAdd(c, gnItem(longer ? a80 : std::string("zb"), 0x30));
        psAdd(c, gnItem("zc", 0x30));
        c.insert(c.end(), {0x1b, 0x04, 0x05, 0x00, 0x5a, 0x04, 0x00, 0x00});
        Game g(madeUpGame({{"c.s", c}}));
        g.startScript("c.s");
        for (int i = 0; i < 5; ++i) g.updateFrame();  // 1c, 1d x 3, 1b
        CHECK_EQ(g.state(), states::Choice);
        for (int i = 0; i < 3; ++i) g.updateFrame();  // the menu up
        CHECK_EQ(g.choice.layers[0].text, longer ? a80 + a80 + "zc" : a80 + "zb");
        g.choice.hover = 1;
        g.choice.subState = 4;
        const int32_t before = g.text.backlogCount;
        g.updateFrame();
        CHECK_EQ(g.crashed(), longer);
        if (longer) {
            CHECK(g.diagnostics().crash.find("0x100520a1") != std::string::npos);
        } else {
            CHECK_EQ(g.text.backlogCount, before + 1);
            CHECK(g.text.backlog[static_cast<size_t>(before)].text.find(a80 + "zb") != std::string::npos);
        }
    }
}

}  // namespace

namespace {

// ===== gap: text (ops_text.cpp's ruby arrays past slot 20, font.cpp's AppendTextA conversion) =====
void testGap_text() {
    // AppendTextA's conversion (codecvt under "japanese", Visual Studio 2008's do_in and _Mbrtowc in Script.dll).
    {
        auto end = [](std::string_view s) { return appendTextWide(s).end; };
        // Every byte that is no lead byte maps: 0x80, 0xa0 and 0xfd..0xff to U+0080 and U+F8F0..U+F8F3; the user
        // area 0xf040.. to U+E000..
        CHECK(appendTextWide("\x80\xa0\xfd\xff").text == u"\u0080");
        CHECK(appendTextWide("\xf0\x40").text == u"");
        // The 0x100-unit buffer: do_in returns ok when it is full, and the rest is dropped.
        CHECK_EQ(appendTextWide(std::string(300, 'a')).text.size(), size_t{0x100});
        // A pair code page 932 has no code for (row 0x85, a trail byte under 0x40): _Mbrtowc returns 2 all the same,
        // the unit is the stack buffer's old contents (B).
        CHECK(end("\x85\x40") == WideText::End::Unsettled);
        CHECK(end("a\x82\x20") == WideText::End::Unsettled);
        // A string that is only a lead byte: partial, then do_in again from the start with the lead stored, so it
        // pairs with itself. 0x8282 converts and the walk runs past the string (B); 0x8585, 0xefef and 0xfcfc do not:
        // "codecvt error" is thrown and nothing catches it (A).
        CHECK(end("\x82") == WideText::End::Unsettled);
        CHECK(end("\x81") == WideText::End::Unsettled);
        CHECK(end("\x85") == WideText::End::Terminate);
        CHECK(end("\xef") == WideText::End::Terminate);
        CHECK(end("\xfc") == WideText::End::Terminate);
        // After a unit the lone lead is dropped (do_in returns ok).
        CHECK(appendTextWide("a\x85").end == WideText::End::Converted);
        CHECK(appendTextWide("a\x85").text == u"a");
    }
    // Through a line (Automne, Hiver as installed): the last unit a lone lead byte, or an unmapped pair.
    for (const uint32_t stamp : {kTextSa, kTextSh}) {
        auto line = [&](const std::string& text) {
            Bytes s = textOp(text, stamp == kTextSh);
            s.insert(s.end(), kEndFast.begin(), kEndFast.end());
            auto g = textGame(s, stamp);
            g->setConfigByte(4, 100);
            g->startScript("t.s");
            runFrames(*g, 10);
            return g;
        };
        auto g = line("ab\x85");
        CHECK(g->crashed());
        CHECK(!g->running());
        CHECK(g->diagnostics().crash.find("codecvt error") != std::string::npos);
        for (const std::string text : {std::string("ab\x82"), std::string("ab\x85\x40")}) {
            g = line(text);
            CHECK(!g->crashed());
            CHECK(g->running());
            CHECK_EQ(g->state(), states::Halt);
            CHECK(hasError(*g, "(B: the text depends on stack bytes"));
        }
        g = line("ab\x82\xa0");
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
    }

    // The text window's rubies past slot 19 (Automne; window type 0). Slot k's layer is the dword I+0xc0 + 4 k.
    // A line of 21 rubies: the first ruby's x is not 0, so the window's draw of slot 20 (once 20 rubies are made,
    // before the state machine of the next frame) or, with the window hidden, the 21st ruby's DestroyLayer takes it
    // for a layer (A).
    for (const uint8_t shown : {uint8_t{0}, uint8_t{1}}) {
        std::string text;
        for (int i = 0; i < 21; ++i) text += "<ab<cd>";
        Bytes s = textOp(text, false);
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, kTextSa);
        g->setConfigByte(4, 90);  // no delay, but typed (100 would reset the rubies at the instant trigger)
        g->text.windowVisible = shown;
        g->startScript("t.s");
        runFrames(*g, 200);
        CHECK(g->crashed());
        CHECK(g->diagnostics().crash.find("ruby slot 20") != std::string::npos);
        CHECK(g->diagnostics().crash.find(shown ? "0x10005be2" : "0x100085b6") != std::string::npos);
    }
    // One ruby typed in at slot 20 (I+5 set to 20 before it), the window shown.
    auto typed = [](int32_t slot0X) {
        Bytes s = textOp("abcdefgh<ij<cd>z", false);
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, kTextSa);
        g->setConfigByte(4, 0);  // 100 ms a unit
        g->text.windowVisible = 1;
        g->startScript("t.s");
        runFrames(*g, 3);
        g->text.rubyCount = 20;
        g->text.rubyWords[20].value = slot0X;
        runFrames(*g, 120);
        return g;
    };
    // Slot 20's layer dword (slot 0's x) 0: no DestroyLayer; its x and y go to I+0x1b0 (the replay byte and the
    // three bytes after it) and I+0x1b4 (the movie number), its layer into slot 0's x. The draws of slots 20 (at
    // those two dwords) and 21 (slot 0's y, 0) fault nowhere.
    {
        auto g = typed(0);
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->text.rubyCount, 21);
        CHECK_EQ(g->text.rubies.size(), 1u);
        if (!g->text.rubies.empty()) {
            const RubyLayer r = g->text.rubies[0];
            CHECK_EQ(r.slot, 20);
            CHECK(r.x != 0);
            CHECK_EQ(g->interp().replay, static_cast<uint8_t>(r.x));
            for (uint32_t k = 1; k < 4; ++k) {
                const InterpByte b = interpByte(*g, 0x1b0 + k);
                CHECK(b.known);
                CHECK_EQ(b.value, static_cast<uint8_t>(static_cast<uint32_t>(r.x) >> (8 * k)));
            }
            CHECK_EQ(g->misc.movie.number, r.y);
            CHECK(r.layer != nullptr && g->text.rubyWords[20].layer == r.layer);
            // The click ends the line: the reset zeroes the dwords (the 21st ruby's layer with no DestroyLayer)
            // and I+5, but not I+0x1b0..0x1b7.
            g->mouseButtons(1, 0, 0);
            runFrames(*g, 10);
            CHECK(!g->crashed());
            CHECK(g->text.rubyWords[20].zero());
            CHECK_EQ(g->text.rubyCount, 0);
            CHECK_EQ(g->interp().replay, static_cast<uint8_t>(r.x));
            CHECK_EQ(g->misc.movie.number, r.y);
        }
    }
    // Slot 0's x not 0 with 20 rubies made: the window's next draw reads it as a layer (DrawLayerXY's +0x40).
    {
        auto g = typed(0x123);
        CHECK(g->crashed());
        CHECK(g->diagnostics().crash.find("0x10005be2") != std::string::npos);
    }
    // A 22nd ruby (slot 21; slot 0's y 0) stores its position at I+0x1b8 / I+0x1bc, over state 4's byte pair, two
    // bytes no code names and the BGM percentage (the byte view, testStop3_port): exact.
    {
        Bytes s = textOp("abcdefgh<ij<cd>z", false);
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, kTextSa);
        g->setConfigByte(4, 0);
        g->text.windowVisible = 1;
        g->startScript("t.s");
        runFrames(*g, 3);
        g->text.rubyCount = 21;
        runFrames(*g, 120);
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        CHECK(!g->text.rubies.empty());
        if (!g->text.rubies.empty()) {
            const RubyLayer r = g->text.rubies[0];
            CHECK_EQ(g->scene.byte1b8, static_cast<uint8_t>(r.x));
            CHECK_EQ(g->scene.byte1b9, static_cast<uint8_t>(static_cast<uint32_t>(r.x) >> 8));
            CHECK_EQ(g->sound.bgmPercent, r.y);
        }
    }
}

}  // namespace

namespace {

// ===== fix: the access round's review (long frames, Hiver's patched .text, section slack, the frame lock) =====
// A long fast-forward is one long frame that ends (Game::frameOpen); the loop watch reports only a proven endless loop;
// Hiver's injection and its .text as the fan patch leaves it (fault.hpp FanPatch: d3d9.dll with config.json); a
// section's bytes past VirtualSize up to its raw data; NotifyFrameBuffer waiting for the frame lock of a frozen frame.
// The session's half (toWindow, the clock during a long frame) is in render_tests.cpp (testIgSession). Made-up data.
void testFix_access() {
    auto errorOf = [](auto f) -> std::string {
        try {
            f();
        } catch (const ProcessEnd& e) {
            return std::string("A ") + e.what();
        } catch (const FrameHang& e) {
            return std::string("H ") + e.what();
        } catch (const nyan::Error& e) {
            return std::string("E ") + e.what();
        }
        return "none";
    };
    auto has = [](const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; };
    auto green = [](const Frame& f) {
        for (const DrawOp& op : f.ops)
            if (op.source.kind == LayerSource::Kind::Fill && op.source.fill == 0xff00ff00u) return int{op.alpha};
        return -1;
    };
    // var 0 = 0; loop: var 0 += 1; while var 0 < n jump back (ops 04, 05, 09: two instructions a turn); ba (the
    // fast-forward off); 5a.
    auto counter = [](uint32_t n) {
        Bytes b = {0x04, 0x08, 0, 0, 0, 0, 0, 0, 0x05, 0x08, 0, 0, 1, 0, 0, 0, 0x09, 0x10, 0, 0, 0, 0, 0, 0};
        put32le(b, n);
        put32le(b, 8);
        b.insert(b.end(), {0xba, 0x04, 0, 0, 0x5a, 0x04, 0, 0});
        return b;
    };

    // --- access-1: a long fast-forward ends ---
    {
        // 700000 turns: 1.4 million instructions, past one slice. The PC's loop finishes them in the same frame.
        Game g(madeUpGame({{"l.s", counter(700000)}}));
        g.startScript("l.s");
        g.fillOverlay(0, 16, 16, 0xff00ff00u, 255);
        // A finished frame first (one instruction without the fast-forward), then the long one.
        CHECK(g.updateFrame());
        CHECK_EQ(green(g.frame()), 255);
        CHECK_EQ(g.interp().pc, 8u);
        g.overlays[0].alpha = 9;
        g.beginTransition(100);
        g.interp().fastForward = true;
        CHECK(g.updateFrame());
        CHECK(g.frameOpen() && g.frozen() && !g.hung() && !g.messageBoxOpen());
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(green(g.frame()), 255);  // nothing presented: the last finished frame
        CHECK(!g.transition.started);     // the frame's end has not run
        CHECK(g.var(0) > 0 && g.var(0) < 700000);
        // The next call runs the same loop on (no input latched: it is the same frame), and finishes the frame.
        g.mouseButtons(1, 5, 5);
        CHECK(g.updateFrame());
        CHECK(!g.frameOpen() && !g.frozen());
        CHECK_EQ(g.var(0), 700000);
        CHECK(!g.interp().fastForward);
        CHECK_EQ(g.interp().pc, 0x24u);  // ba ended the loop: 5a runs in the next frame
        CHECK(!g.input().left);
        CHECK(g.transition.started);
        CHECK_EQ(green(g.frame()), 9);
        CHECK(g.diagnostics().errors.empty() && g.diagnostics().hang.empty());
        CHECK(g.updateFrame());
        CHECK(g.input().left);  // latched by the frame after the long one
    }
    {
        // Without the fast-forward at the step's entry, one instruction (sh 0x1001d88a).
        Game g(madeUpGame({{"l.s", counter(5)}}));
        g.startScript("l.s");
        CHECK(g.updateFrame());
        CHECK_EQ(g.interp().pc, 8u);
    }
    {
        // An endless loop of pure ops (var 0 = 1; jump 0): the state comes back, reported as the hang it is.
        Bytes b = {0x04, 0x08, 0, 0, 1, 0, 0, 0, 0x0d, 0x08, 0, 0, 0, 0, 0, 0};
        Game g(madeUpGame({{"e.s", b}}));
        g.startScript("e.s");
        g.interp().fastForward = true;
        CHECK(g.updateFrame());
        CHECK(g.hung() && !g.frameOpen() && g.running());
        CHECK(has(g.diagnostics().hang, "an endless loop under a fast-forward"));
        CHECK(has(g.diagnostics().hang, "sh 0x1001d88a, 0x1001d8c0..0x1001d8e6"));
    }
    {
        // A counter to 0x7fffffff (2^31 turns): it ends on the PC, so it is never called a hang; it runs on slice by slice.
        Game g(madeUpGame({{"w.s", counter(0x7fffffff)}}));
        g.startScript("w.s");
        g.interp().fastForward = true;
        for (int i = 0; i < 3; ++i) CHECK(g.updateFrame());
        CHECK(g.frameOpen() && !g.hung());
        CHECK(g.diagnostics().errors.empty());
        // Only the no-d3d9.dll note (no fan patch in the made-up Hiver folder).
        CHECK(g.diagnostics().warnings.size() == 1 && noD3d9Note(g.diagnostics().warnings[0]));
        // A hundred slices in the same frame: one warning (the frame runs on, as before), not a hang.
        for (int i = 3; i < 103; ++i) g.updateFrame();
        CHECK(g.frameOpen() && !g.hung() && g.diagnostics().errors.empty());
        int warned = 0;
        for (const auto& w : g.diagnostics().warnings) warned += has(w, "a fast-forward has run 100000000 instructions");
        CHECK_EQ(warned, 1);
    }
    {
        // The same counter on variable 300 (ops 04 / 05's u16 index 0x12c stores onto the name block's tables, past
        // the 256 the watch compares; op 09 reads it back): 40000 turns, past the watch's start. Not pure, so the
        // repeating pc is not taken for an endless loop: the loop ends in the frame, as on the PC.
        Bytes b = counter(40000);
        b[2] = 0x2c, b[3] = 0x01;    // op 04's index
        b[10] = 0x2c, b[11] = 0x01;  // op 05's index
        b[20] = 0x2c, b[21] = 0x01;  // op 09's u32 index
        Game g(madeUpGame({{"t.s", b}}));
        g.startScript("t.s");
        g.interp().fastForward = true;
        CHECK(g.updateFrame());
        CHECK(!g.hung() && !g.frameOpen());
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.readVar(300), 40000);
        CHECK(!g.interp().fastForward);
    }
    {
        // An endless loop with another op in it (b5, a nop): not reported, but the same behaviour: the frame never
        // ends.
        Bytes b = {0xb5, 0x04, 0, 0, 0x0d, 0x08, 0, 0, 0, 0, 0, 0};
        Game g(madeUpGame({{"n.s", b}}));
        g.startScript("n.s");
        g.interp().fastForward = true;
        for (int i = 0; i < 3; ++i) CHECK(g.updateFrame());
        CHECK(g.frameOpen() && g.frozen() && !g.hung());
        CHECK(g.diagnostics().errors.empty());
    }

    // --- access-4: NotifyFrameBuffer waits for the frame lock of a frozen frame ---
    // Hiver's dispatcher has no case for op 03 (its message box).
    const Bytes box = {0x0d, 0x08, 0, 0, 8, 0, 0, 0, 0x03, 0x04, 0, 0};
    {
        // The message box: Alt+Enter's enlarge part runs at once, the window mode when the box's frame ends.
        Game g(madeUpGame({{"u.s", box}}));
        g.startScript("u.s");
        CHECK(g.updateFrame());
        CHECK(g.updateFrame());
        CHECK(g.messageBoxOpen());
        g.setEnlargeMode(3);
        CHECK_EQ(g.changeWindowMode(1), 1);
        CHECK_EQ(g.windowMode(), 0);
        CHECK_EQ(g.host.enlargeMode, 3);
        CHECK(g.windowThreadWaiting());
        CHECK(g.updateFrame());
        CHECK_EQ(g.windowMode(), 0);
        CHECK(g.closeMessageBox());
        CHECK_EQ(g.windowMode(), 1);
        CHECK(!g.windowThreadWaiting());
        CHECK(!g.host.modePosted);
        // Between frames it lands at once.
        CHECK(g.updateFrame());  // the box again
        CHECK(g.closeMessageBox());
        CHECK_EQ(g.changeWindowMode(0), 1);
        CHECK_EQ(g.windowMode(), 0);
    }
    {
        // A hang: the mode never changes.
        Game g(madeUpGame({{"j.s", Bytes{0x0d, 0x08, 0, 0, 0, 0, 0, 0}}}));
        g.startScript("j.s");
        g.interp().fastForward = true;
        CHECK(g.updateFrame());
        CHECK(g.hung());
        g.changeWindowMode(1);
        CHECK(g.windowThreadWaiting());
        for (int i = 0; i < 2; ++i) CHECK(g.updateFrame());
        CHECK_EQ(g.windowMode(), 0);
        CHECK(g.windowThreadWaiting());
    }
    {
        // A long frame: the mode lands when the step's loop leaves and the frame ends.
        Game g(madeUpGame({{"l.s", counter(700000)}}));
        g.startScript("l.s");
        g.interp().fastForward = true;
        CHECK(g.updateFrame());
        CHECK(g.frameOpen());
        g.changeWindowMode(1);
        CHECK_EQ(g.windowMode(), 0);
        CHECK(g.updateFrame());
        CHECK(!g.frameOpen());
        CHECK_EQ(g.windowMode(), 1);
        CHECK(!g.windowThreadWaiting());
    }
    {
        // The WM_USER UpdateFrameBuffer posted at the end of the last finished frame: the window thread takes it up
        // while the box's frame runs and waits for the lock; the mode lands when that frame ends.
        Game g(madeUpGame({{"u.s", box}}));
        g.startScript("u.s");
        g.setWindowMode(1);
        CHECK(g.updateFrame());
        CHECK(g.host.modePosted);
        CHECK(g.updateFrame());
        CHECK(g.messageBoxOpen() && g.windowThreadWaiting() && !g.host.modePosted);
        CHECK_EQ(g.windowMode(), 0);
        CHECK(g.closeMessageBox());
        CHECK_EQ(g.windowMode(), 1);
        CHECK(!g.host.modePosted);
    }

    {
        // Between two frames the window thread is free: UpdateFrameBuffer's WM_USER (posted at 0x10003970) comes after
        // the frame thread's limiter wait (0x1000997d), where a host's input between two steps falls, so the next
        // frame latches that input; the window thread waits only through the next frame's own UpdateFrame.
        Game g(madeUpGame({{"k.s", counter(5)}}));
        g.startScript("k.s");
        g.setWindowMode(1);
        CHECK(g.updateFrame());
        CHECK(g.host.modePosted && !g.windowThreadWaiting());
        g.mouseButtons(1, 3, 3);
        CHECK(g.updateFrame());
        CHECK(g.input().left);
        CHECK_EQ(g.windowMode(), 1);  // the request of frame N lands after frame N + 1
    }

    // --- access-2: Hiver's .text as the fan patch leaves it ---
    // .text at 0x1000 (0x25000 bytes of 0x90), a relocated dword at 0x88f3 (inside AppendTextA's hook), .reloc at
    // 0xb2e000.
    Bytes reloc(0xc, 0);
    nyan::writeLE32(&reloc[0], 0x8000);
    nyan::writeLE32(&reloc[4], 0xc);
    reloc[8] = 0xf3;
    reloc[9] = 0x38;  // HIGHLOW at page + 0x8f3
    Bytes pe = gapPe(kBootSh, {{".text", 0x1000, Bytes(0x25000, 0x90)}, {".reloc", 0xb2e000, reloc}});
    nyan::writeLE32(&pe[0x98 + 96 + 8 * 5], 0xb2e000);
    nyan::writeLE32(&pe[0x98 + 96 + 8 * 5 + 4], 0xc);
    auto hiverWith = [&](const std::string& json) {
        std::vector<MadeUpEntry> entries{{"a.s", Bytes{0xa5, 0xfb, 0xff, 0xff}}};  // 5a 04 00 00, NOTed
        std::map<std::string, Bytes> files{{"script.iga", buildArchive(entries)}, {"plugin/Script.dll", pe}};
        files["d3d9.dll"] = madeUpInjector();  // the fan patch's injector
        if (!json.empty()) files["config.json"] = Bytes(json.begin(), json.end());
        return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(files));
    };
    auto at = [](uint32_t rva) { return static_cast<size_t>(rva - 0x7afb8u); };  // config + this: Script.dll + rva
    {
        const std::string json =
            "{\"injector\": {\"load_modules\": [\"plugin/Script.dll\"]}, \"flowers_engine_fixes\": {\"enable\": true},\n"
            " \"memory_patcher\": {\"enable\": true, \"patches\": {\n"
            "   \"Script.dll+00005000h\": \"6A 20\", \"Script.dll+0001EFD2h\": \"11\", \"script.DLL+6000H\": \"6A-20\",\n"
            "   \"Script.dll+28672\": \"33\", \"Script.dll+7100h\": \"ab cD\", \"Himorogi.dll+5100h\": \"44\",\n"
            "   \"Script.dll+7200h\": \"55 6\", \"Script.dll+7300h\": 7,\n"
            "   \"Script.dll+7400h\": \"01\", \"Script.dll+7400h\": \"02\"}}}";
        Game g(hiverWith(json));
        // The Detours jumps: E9, the rel32 (B), INT3 to the end of the moved instructions, over the relocated dword.
        CHECK_EQ(g.configByte(at(0x88f0)), 0xe9);
        for (uint32_t k = 0x88f1; k < 0x88f5; ++k) {
            CHECK(g.readConfig(at(k)).kind == ByteRead::Unknown);
            CHECK(has(g.readConfig(at(k)).why, "rel32"));
            CHECK(has(g.readConfig(at(k)).why, "(B:"));
        }
        CHECK_EQ(g.configByte(at(0x88f5)), 0xcc);
        CHECK_EQ(g.configByte(at(0x88f6)), 0xcc);
        CHECK_EQ(g.configByte(at(0x88f7)), 0x90);
        CHECK_EQ(g.configByte(at(0x252e0)), 0xe9);
        CHECK_EQ(g.configByte(at(0x252e5)), 0xcc);
        CHECK_EQ(g.configByte(at(0x252e6)), 0xcc);
        CHECK_EQ(g.configByte(at(0x252e7)), 0x90);
        CHECK_EQ(g.configByte(at(0x1efd0)), 0xe9);
        CHECK_EQ(g.configByte(at(0x1efd2)), 0x11);  // memory_patcher writes after the hooks
        CHECK(g.readConfig(at(0x1efd3)).kind == ByteRead::Unknown);
        CHECK_EQ(g.configByte(at(0x1efd5)), 0x90);  // five bytes moved: no fill
        // The memory patches: hex with 'h' / 'H', decimal without, either case of digits; module names without case.
        CHECK_EQ(g.configByte(at(0x5000)), 0x6a);
        CHECK_EQ(g.configByte(at(0x5001)), 0x20);
        CHECK_EQ(g.configByte(at(0x7000)), 0x33);
        CHECK_EQ(g.configByte(at(0x7100)), 0xab);
        CHECK_EQ(g.configByte(at(0x7101)), 0xcd);
        CHECK_EQ(g.configByte(at(0x7400)), 0x02);  // a repeated key: its last value
        // Malformed bytes, another module, a value that is no string: nothing written in Script.dll.
        CHECK_EQ(g.configByte(at(0x6000)), 0x90);
        CHECK_EQ(g.configByte(at(0x5100)), 0x90);
        CHECK_EQ(g.configByte(at(0x7200)), 0x90);
        CHECK_EQ(g.configByte(at(0x7300)), 0x90);
        // Every other .text byte: the file's (C, exact); a relocated dword elsewhere stays B; a store stays A.
        CHECK_EQ(g.configByte(at(0x1010)), 0x90);
        CHECK(has(errorOf([&] { g.setConfigByte(at(0x5000), 1); }), "read-only .text"));
        // At start-up: "6A-20" (length % 3 == 2) frees an interior pointer (B); Himorogi.dll's patch lands in a
        // module Nyanroid does not hold (C); "55 6" (length 4) is passed over with no free (exact). Initialize then
        // reports them: the error and state 6 before the first frame.
        const FanPatch& fp = g.fanPatch();
        CHECK(fp.present && fp.injected && fp.ends.empty());
        CHECK_EQ(fp.unsettled.size(), 2u);
        // In the PC's order: the keys read (the malformed one's frees), then the writes.
        CHECK(fp.unsettled.size() == 2 && has(fp.unsettled[0], "script.DLL+6000H") && has(fp.unsettled[0], "(B: heap"));
        CHECK(fp.unsettled.size() == 2 && has(fp.unsettled[1], "Himorogi.dll+5100h") && has(fp.unsettled[1], "(C:"));
        g.initialize();
        CHECK(!g.crashed() && g.state() == states::Halt);
        CHECK_EQ(g.diagnostics().errors.size(), 2u);
    }
    {
        // Both features off: the file's bytes and the loader's relocation.
        Game g(hiverWith("{\"flowers_engine_fixes\": {\"enable\": false}, \"memory_patcher\": {\"enable\": false, "
                         "\"patches\": {\"Script.dll+5000h\": \"6A\"}}}"));
        CHECK_EQ(g.configByte(at(0x88f0)), 0x90);
        CHECK_EQ(g.configByte(at(0x5000)), 0x90);
        CHECK(has(g.readConfig(at(0x88f4)).why, "relocated dword"));
    }

    // --- access-2 (round two): the injection as d3d9.dll's DllMain runs it (fault.hpp FanPatch) ---
    // The made-up folder with or without d3d9.dll and config.json; `fp` reads its fan patch.
    auto folderWith = [&](const std::optional<std::string>& json, bool d3d9) {
        std::vector<MadeUpEntry> entries{{"a.s", Bytes{0xa5, 0xfb, 0xff, 0xff}}};
        std::map<std::string, Bytes> files{{"script.iga", buildArchive(entries)}, {"plugin/Script.dll", pe}};
        if (d3d9) files["d3d9.dll"] = madeUpInjector();
        if (json) files["config.json"] = Bytes(json->begin(), json->end());
        return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(files));
    };
    auto fp = [&](const std::string& json) { return readFanPatch(*folderWith(json, true), Volume::Hiver); };
    const std::string loads = "\"injector\": {\"load_modules\": [\"plugin/Script.dll\"]}";
    // A memory_patcher config with these patches (Script.dll loaded).
    auto patcher = [&](const std::string& patches) {
        return "{" + loads + ", \"memory_patcher\": {\"enable\": true, \"patches\": {" + patches + "}}}";
    };
    auto startEnds = [&](const std::string& json, const std::string& what) {
        const FanPatch p = fp(json);
        if (!has(p.ends, what)) std::printf("  ends: [%s] for %s\n", p.ends.c_str(), json.c_str());
        return has(p.ends, what);
    };
    {
        // Without the fan patch's d3d9.dll nothing is injected (the system's d3d9.dll), config.json or not.
        const FanPatch none = readFanPatch(*folderWith(patcher("\"Script.dll+5000h\": \"6A\""), false), Volume::Hiver);
        CHECK(!none.present && !none.injected && none.image.bytes.empty() && none.unsettled.empty());
        CHECK(none.notes.size() == 1 && noD3d9Note(none.notes[0]) && none.features.empty());
        // d3d9.dll without config.json in the game's folder: the injector looks above it too (B).
        const FanPatch noCfg = readFanPatch(*folderWith(std::nullopt, true), Volume::Hiver);
        CHECK(noCfg.present && noCfg.ends.empty() && noCfg.unsettled.size() == 1);
        CHECK(!noCfg.unsettled.empty() && has(noCfg.unsettled[0], "(B: folders outside the game's)"));
        // The other games: no injector.
        CHECK(!readFanPatch(*folderWith(patcher("\"Script.dll+5000h\": \"6A\""), true), Volume::Ete).present);
    }
    {
        // "/injector/enable" gates everything: false, nothing (hooks, patches, the fonts' features).
        const std::string off = "{\"injector\": {\"enable\": false, \"load_modules\": [\"plugin/Script.dll\"]},"
                                " \"flowers_engine_fixes\": {\"enable\": true},"
                                " \"font_manager\": {\"enable\": true, \"spoof_creation\": {\"enable\": true}},"
                                " \"memory_patcher\": {\"enable\": true, \"patches\": {\"Script.dll+5000h\": \"6A\"}}}";
        Game g(folderWith(off, true));
        CHECK(!g.fanPatch().injected && g.fanPatch().image.bytes.empty());
        CHECK_EQ(g.configByte(at(0x88f0)), 0x90);
        CHECK_EQ(g.configByte(at(0x5000)), 0x90);
        CHECK(!g.fontPatches().spoof && !g.fontPatches().clearVertical);
        // Absent (or "injector" no container): true (value(json_pointer, true) at 0x10023b39).
        CHECK(fp("{\"injector\": 5, \"memory_patcher\": {\"enable\": false}}").injected);
        CHECK(fp("{}").injected);
    }
    {
        // A: what d3d9.dll's DllMain throws or faults on ends the start: the game never shows a frame.
        CHECK(startEnds("[]", "type_error 306"));                       // a root that is no object
        CHECK(startEnds("7", "type_error 306"));
        CHECK(startEnds("{\"injector\": []}", "parse_error 109"));      // "/injector/enable" through an array
        CHECK(startEnds("{\"injector\": {\"enable\": 1}}", "type_error 302"));
        CHECK(startEnds("{\"allocate_console\": {\"enable\": \"no\"}}", "allocate_console"));
        CHECK(fp("{\"allocate_console\": 3}").ends.empty());          // neither boolean nor object: false
        CHECK(startEnds("{\"file_monitor\": {\"enable\": null}}", "file_monitor's \"enable\""));
        CHECK(startEnds("{\"play_timer\": {\"enable\": \"yes\"}}", "play_timer's \"enable\""));
        CHECK(startEnds("{\"character_substitution\": {\"enable\": true, \"source_characters\": 5}}", "source_characters"));
        CHECK(startEnds("{\"font_manager\": {\"enable\": true, \"spoof_creation\": []}}", "parse_error 109"));
        CHECK(startEnds("{\"font_manager\": {\"enable\": true, \"spoof_creation\": {\"enable\": 0}}}", "type_error 302"));
        // flowers_engine_fixes with no load_modules entry for Script.dll: GetModuleHandleA's NULL + 0x88f0.
        CHECK(startEnds("{\"flowers_engine_fixes\": {\"enable\": true}}", "0x1001dda6"));
        CHECK(startEnds("{\"injector\": {\"load_modules\": [\"plugin/D3D9Font.dll\"]}, \"flowers_engine_fixes\": "
                        "{\"enable\": true}}", "access violation"));
        // Reported by Initialize, before the first frame: no game.
        Game g(folderWith("{\"injector\": {\"enable\": \"on\"}}", true));
        g.initialize();
        CHECK(g.crashed() && !g.running());
        CHECK(has(g.diagnostics().crash, "the game does not start"));
        CHECK(!g.updateFrame());
    }
    {
        // nlohmann::json's operator>> (3.9+): what fails to parse ends the start ("Failed to parse config file").
        for (const char* bad : {"", "{", "{\"a\": 1,}", "{\"a\" 1}", "// note\n{}", "{\"a\": tru}", "{\"a\": 01}",
                                "{\"a\": -}", "{\"a\": 1.}", "{\"a\": 1e}", "{\"a\": \"\x01\"}", "{\"a\": \"\\x\"}",
                                "{\"a\": \"\\ud800\"}", "{\"a\": \"\\udc00\"}", "{\"a\": \"\xc0\xaf\"}",
                                "{\"a\": \"\xed\xa0\x80\"}", "{\"a\": \"\xe2\x82\"}", "\xef\xbb{}", "{\"a\": 1e999}",
                                "{'a': 1}", "{\"a\": [1 2]}", "{\"a\": \"x}"}) {
            if (!startEnds(bad, "config.json is not JSON")) std::printf("  accepted: %s\n", bad);
        }
        // What it takes: a BOM; the text after the first value (not strict); any depth; a Ctrl+Z ends the text
        // (text mode); escapes and UTF-8; numbers past 64 bits (a float); a repeated key's last value.
        CHECK(fp("\xef\xbb\xbf{\"injector\": {\"enable\": false}}").ends.empty());
        CHECK(!fp("\xef\xbb\xbf{\"injector\": {\"enable\": false}}").injected);
        CHECK(fp("{} trailing } junk").ends.empty());
        CHECK(fp("{}\x1a not read").ends.empty());
        CHECK(has(fp("{\"a\": \x1a 1}").ends, "config.json is not JSON"));
        std::string deep = "{\"a\": ";
        for (int i = 0; i < 100000; ++i) deep += "[";
        for (int i = 0; i < 100000; ++i) deep += "]";
        CHECK(fp(deep + "}").ends.empty());
        CHECK(fp("{\"a\": \"\\u00e9\\ud83d\\ude00\\/\xe2\x80\x94\", \"b\": 18446744073709551616, \"c\": -0.5e-3}").ends.empty());
        const FanPatch twice = fp("{\"injector\": {\"enable\": true}, \"injector\": {\"enable\": false}}");
        CHECK(twice.ends.empty() && !twice.injected);
    }
    {
        // memory_patcher's keys: strtoul runs before the module lookup, and its failures are not caught (A).
        CHECK(startEnds(patcher("\"Script.dll+zzh\": \"6A\""), "invalid_argument"));
        CHECK(startEnds(patcher("\"Foo.dll+xyz\": \"6A\""), "invalid_argument"));        // before the module
        CHECK(startEnds(patcher("\"Script.dll+100000000h\": \"6A\""), "ERANGE"));
        CHECK(startEnds(patcher("\"Script.dll+4294967296\": \"6A\""), "ERANGE"));
        // "0x" with no hex digit after it: the UCRT source read finds no number, but the reading is the system
        // ucrtbase's (B); an A after it still ends the start.
        const FanPatch bare = fp(patcher("\"Script.dll+0xh\": \"6A\", \"Script.dll+ -0Xgh\": \"6B\""));
        CHECK(bare.ends.empty() && bare.unsettled.size() == 2 && bare.image.bytes.empty());
        for (const auto& u : bare.unsettled) CHECK(has(u, "with no hex digit after it (B:"));
        CHECK(startEnds(patcher("\"Script.dll+0xh\": \"6A\", \"Script.dll+zzh\": \"6A\""), "invalid_argument"));
        CHECK(startEnds(patcher("\"Script.dll+h\": 7"), "invalid_argument"));            // whatever the value
        // ... even with Script.dll not loaded (the key is read before GetModuleHandleA).
        CHECK(startEnds("{\"memory_patcher\": {\"enable\": true, \"patches\": {\"Script.dll+q\": \"6A\"}}}", "invalid_argument"));
        // strtoul's forms: white space, a sign, "0x" in hex; a NUL ends the module name GetModuleHandleA reads.
        const FanPatch forms = fp(patcher("\"Script.dll+0x5000h\": \"11\", \"Script.dll+ 20481\": \"22\","
                                          " \"SCRIPT+5002H\": \"33\", \"Script.dll\\u0000x+5003h\": \"44\","
                                          " \"Script.dll+5004zz\": \"55\""));
        CHECK(forms.ends.empty() && forms.unsettled.empty());
        Game g(folderWith(patcher("\"Script.dll+0x5000h\": \"11\", \"Script.dll+ 20481\": \"22\", \"SCRIPT+5002H\": "
                                  "\"33\", \"Script.dll\\u0000x+5003h\": \"44\", \"Script.dll+20484zz\": \"55\""), true));
        CHECK_EQ(g.configByte(at(0x5000)), 0x11);
        CHECK_EQ(g.configByte(at(0x5001)), 0x22);
        CHECK_EQ(g.configByte(at(0x5002)), 0x33);
        CHECK_EQ(g.configByte(at(0x5003)), 0x44);
        CHECK_EQ(g.configByte(at(0x5004)), 0x55);  // decimal 20484, "zz" left over
        // Script.dll not loaded by load_modules: GetModuleHandleA's NULL, the key skipped (exact).
        const FanPatch unloaded = fp("{\"memory_patcher\": {\"enable\": true, \"patches\": {\"Script.dll+5000h\": \"6A\"}}}");
        CHECK(unloaded.ends.empty() && unloaded.unsettled.empty() && unloaded.image.bytes.empty());
        // load_modules spellings: "PLUGIN\\SCRIPT" is the file; another path naming a Script is the OS's (B).
        CHECK_EQ(fp("{\"injector\": {\"load_modules\": [\"PLUGIN\\\\SCRIPT\"]}, \"memory_patcher\": {\"enable\": true, "
                    "\"patches\": {\"Script.dll+5000h\": \"6A\"}}}").image.bytes.size(), 1u);
        const FanPatch dotted = fp("{\"injector\": {\"load_modules\": [\"./plugin/Script.dll\"]}, \"flowers_engine_fixes\": "
                                   "{\"enable\": true}, \"memory_patcher\": {\"enable\": true, \"patches\": "
                                   "{\"Script.dll+5000h\": \"6A\"}}}");
        CHECK(dotted.ends.empty() && dotted.unsettled.size() == 2);
        for (const auto& u : dotted.unsettled) CHECK(has(u, "(B: whether a load_modules entry"));
    }
    {
        // Where a patch lands. An absolute address (no '+'): 0 skipped; never mapped (below 0x10000, from 0x7fff0000):
        // A; elsewhere B.
        CHECK(fp(patcher("\"0h\": \"6A\"")).unsettled.empty());
        CHECK(startEnds(patcher("\"1000h\": \"6A\""), "never mapped"));
        CHECK(startEnds(patcher("\"7FFF0000h\": \"6A\""), "never mapped"));
        CHECK(startEnds(patcher("\"FFFFh\": \"6A 6B\""), "never mapped"));
        const FanPatch abs = fp(patcher("\"12345678h\": \"6A\""));
        CHECK(abs.ends.empty() && abs.unsettled.size() == 1 && has(abs.unsettled[0], "absolute address"));
        // Script.dll + an offset past the image: A where no placement maps it (noAccessWherever), else B.
        CHECK(startEnds(patcher("\"Script.dll+7FFF0000h\": \"6A\""), "no-access wherever"));
        const FanPatch past = fp(patcher("\"Script.dll+B3D000h\": \"6A\""));
        CHECK(past.ends.empty() && past.unsettled.size() == 1 && has(past.unsettled[0], "(B: memory"));
        // Across the image's end VirtualProtect fails: a read-only byte of the image in the copy faults (A), at
        // either end (.reloc's last byte; base - 1 and the headers' first byte).
        CHECK(startEnds(patcher("\"Script.dll+B3CFFFh\": \"6A 6B\""), "crosses the end of Script.dll's image"));
        CHECK(startEnds(patcher("\"Script.dll+FFFFFFFFh\": \"6A 6B\""), "Script.dll + 0x00000000 (headers)"));
        // Base - 1 and header byte 0: the patch crosses the image's start, not its end.
        CHECK(startEnds(patcher("\"Script.dll+FFFFFFFFh\": \"6A 6B\""), "crosses the start of Script.dll's image"));
        CHECK(!has(fp(patcher("\"Script.dll+FFFFFFFFh\": \"6A 6B\"")).ends, "crosses the end"));
        // ... a writable one is no proof (B): one long patch from .data's last byte to the image's end gives .rsrc's
        // and .reloc's pages .data's protection first.
        std::string longPatch = "01";
        for (uint32_t k = 1; k < 0xb3d000u - 0xb2cfffu; ++k) longPatch += " 01";
        const FanPatch across = fp(patcher("\"Script.dll+B2CFFFh\": \"" + longPatch + "\", "
                                           "\"Script.dll+B3CFFFh\": \"6A 6B\""));
        CHECK(across.ends.empty() && across.unsettled.size() == 2);
        CHECK(across.unsettled.size() == 2 && has(across.unsettled[0], ".data (C:") &&
              has(across.unsettled[1], "past Script.dll's image (B:"));
        // An offset whose address is 0 for one placement (-offset a 64 KiB-aligned base): skipped there, so B.
        const FanPatch wrap = fp(patcher("\"Script.dll+F0000000h\": \"6A\""));
        CHECK(wrap.ends.empty() && wrap.unsettled.size() == 1);
        // .data: the PC runs on with the global changed (C).
        const FanPatch data = fp(patcher("\"Script.dll+77000h\": \"01\""));
        CHECK(data.unsettled.size() == 1 && has(data.unsettled[0], ".data (C:"));
        // Every page of a patch ends with its first page's protection (VirtualProtect's restore). The headers' into
        // .text: .text's first page read-only, no longer executable (B); the bytes are the patch's.
        const FanPatch headText = fp(patcher("\"Script.dll+FFEh\": \"90 91 92\""));
        CHECK(headText.ends.empty() && headText.unsettled.size() == 1 && headText.image.bytes.size() == 3);
        CHECK(headText.unsettled.size() == 1 && has(headText.unsettled[0], "0x00001000..0x00001fff (.text) read-only") &&
              has(headText.unsettled[0], "first call there faults (B:"));
        // .rdata into .data: .data's first page read-only, its stores fault (B), beside the .data write (C); a later
        // patch from that page carries its read-only protection on to the next.
        const FanPatch rdataData = fp(patcher("\"Script.dll+76FFFh\": \"01 02\", \"Script.dll+77FFFh\": \"03 04\""));
        CHECK(rdataData.ends.empty() && rdataData.unsettled.size() == 4);
        if (rdataData.unsettled.size() == 4) {
            CHECK(has(rdataData.unsettled[0], ".data (C: Nyanroid keeps"));
            CHECK(has(rdataData.unsettled[1], ".data (C: Nyanroid keeps"));
            CHECK(has(rdataData.unsettled[2], "\"Script.dll+76FFFh\" leaves Script.dll + 0x00077000..0x00077fff (.data) "
                                              "read-only"));
            CHECK(has(rdataData.unsettled[3], "\"Script.dll+77FFFh\" leaves Script.dll + 0x00078000..0x00078fff"));
            CHECK(has(rdataData.unsettled[3], "first store there faults (B:"));
        }
        // .text into .rdata: .rdata's page execute-read, harmless: exact.
        const FanPatch textRdata = fp(patcher("\"Script.dll+6AFFFh\": \"01 02\""));
        CHECK(textRdata.ends.empty() && textRdata.unsettled.empty() && textRdata.image.bytes.size() == 2);
        // Other modules: FLOWERS.exe and Himorogi.dll are in memory (C); another name or a path is the OS's (B).
        const FanPatch others = fp(patcher("\"FLOWERS.exe+10h\": \"01\", \"Foo.dll+10h\": \"01\", "
                                           "\"plugin/Script.dll+5000h\": \"01\", \"d3d9.dll+10h\": \"01\""));
        CHECK_EQ(others.unsettled.size(), 4u);
        CHECK(others.unsettled.size() == 4 && has(others.unsettled[0], "FLOWERS.exe") && has(others.unsettled[0], "(C:"));
        for (size_t k = 1; k < others.unsettled.size(); ++k) CHECK(has(others.unsettled[k], "(B: whether the OS"));
        CHECK(others.image.bytes.empty());
        // A malformed value is read only when its module resolves: a skipped key frees nothing.
        CHECK(fp("{\"memory_patcher\": {\"enable\": true, \"patches\": {\"Script.dll+5000h\": \"6A-20\"}}}").unsettled.empty());
        // An A anywhere ends the start, whatever B / C came first.
        const FanPatch both = fp(patcher("\"Script.dll+5000h\": \"6A-20\", \"Script.dll+7FFF0000h\": \"6A\""));
        CHECK(!both.ends.empty() && both.unsettled.empty());
        // "/real_library_location": the player's path is loaded as the original d3d9.dll, on both paths of
        // "/injector/enable" (B); empty or no string: the system's (exact); an A later still ends the start.
        const FanPatch real = fp("{\"real_library_location\": \"C:\\\\nowhere\\\\d3d9.dll\"}");
        CHECK(real.ends.empty() && real.injected && real.unsettled.size() == 1);
        CHECK(real.unsettled.size() == 1 && has(real.unsettled[0], "\"real_library_location\"") &&
              has(real.unsettled[0], "(B: whether it loads"));
        const FanPatch realOff = fp("{\"injector\": {\"enable\": false}, \"real_library_location\": \"x.dll\"}");
        CHECK(!realOff.injected && realOff.unsettled.size() == 1);
        CHECK(fp("{\"real_library_location\": \"\"}").unsettled.empty());
        CHECK(fp("{\"real_library_location\": 5}").unsettled.empty());
        CHECK(startEnds("{\"real_library_location\": \"x.dll\", \"flowers_engine_fixes\": {\"enable\": true}}",
                        "0x1001dda6"));
        // Features Nyanroid does not model: C at start.
        const FanPatch notModelled = fp("{\"start_suspended\": {\"enable\": true}, \"tunnel_decoder\": {\"enable\": true}}");
        CHECK(notModelled.unsettled.size() == 2);
        for (const auto& u : notModelled.unsettled) CHECK(has(u, "(C: Nyanroid does not model"));
    }
    {
        // The fonts' features from the parsed config: font_manager's switches (absent: false), a float charset
        // (get<int>), character_substitution's strings with escapes.
        const FanPatch f = fp("{\"font_manager\": {\"enable\": true, \"spoof_creation\": {\"enable\": true, "
                              "\"override_charset\": 300.7, \"override_face\": \"A\\u00e9\"}}, \"character_substitution\": "
                              "{\"enable\": true, \"target_characters\": \"x\"}}");
        CHECK(f.ends.empty() && f.spoofCreation);
        CHECK(f.overrideCharset && *f.overrideCharset == 44);  // 300 & 0xff
        CHECK(f.overrideFace && *f.overrideFace == std::string("A\xc3\xa9"));
        CHECK(f.substitution && f.sourceCharacters.empty() && f.targetCharacters == "x");
        CHECK(!fp("{\"font_manager\": {\"enable\": true}}").spoofCreation);
    }

    // --- access round three: only the injector's own build is the fan patch (fault.hpp FanPatch) ---
    {
        const std::string gog = "{" + loads + ", \"flowers_engine_fixes\": {\"enable\": true}, \"memory_patcher\": "
                                "{\"enable\": true, \"patches\": {\"Script.dll+5000h\": \"6A\"}}}";
        auto withD3d9 = [&](const std::optional<std::string>& json, const Bytes& d3d9) {
            std::vector<MadeUpEntry> entries{{"a.s", Bytes{0xa5, 0xfb, 0xff, 0xff}}};
            std::map<std::string, Bytes> files{{"script.iga", buildArchive(entries)}, {"plugin/Script.dll", pe},
                                               {"d3d9.dll", d3d9}};
            if (json) files["config.json"] = Bytes(json->begin(), json->end());
            return std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(files));
        };
        CHECK(readFanPatch(*withD3d9(gog, madeUpInjector()), Volume::Hiver).injected);
        // Another d3d9.dll (not a PE, another size, another timestamp, other strings): not the fan patch. Nothing
        // injected, config.json or not, and no stop: a note.
        Bytes otherStamp = madeUpInjector();
        nyan::writeLE32(&otherStamp[0x88], 0x5f000000);
        Bytes otherSize = madeUpInjector();
        otherSize.push_back(0);
        Bytes otherText = madeUpInjector();
        otherText[0x33200 + 0x3c80] = 'u';
        for (const Bytes& other : {Bytes{}, Bytes(278528, 0), otherStamp, otherSize, otherText}) {
            for (const auto& json : {std::optional<std::string>(gog), std::optional<std::string>()}) {
                const FanPatch p = readFanPatch(*withD3d9(json, other), Volume::Hiver);
                CHECK(!p.present && !p.injected && p.ends.empty() && p.unsettled.empty() && p.image.bytes.empty());
                CHECK(p.notes.size() == 1 && has(p.notes[0], "not the GOG release's fan patch"));
                // The note says what Nyanroid still runs: the installed text handling, keyed to Script.dll.
                CHECK(p.notes.size() == 1 && has(p.notes[0], "still runs the installed fan patch's text handling") &&
                      has(p.notes[0], "none of its fonts or memory patches are applied"));
            }
        }
        CHECK(has(readFanPatch(*withD3d9(gog, otherStamp), Volume::Hiver).notes.at(0),
                  "TimeDateStamp 0x5f000000, another build of the Universal Injector"));
        CHECK(!has(readFanPatch(*withD3d9(gog, Bytes{}), Volume::Hiver).notes.at(0), "Universal Injector,"));
        Game g(withD3d9(std::nullopt, otherStamp));
        g.initialize();
        CHECK(g.diagnostics().errors.empty() && !g.crashed() && g.state() != states::Halt);
        CHECK(g.diagnostics().warnings.size() == 1 && has(g.diagnostics().warnings[0], "not the GOG release's fan patch"));
        CHECK_EQ(g.configByte(at(0x5000)), 0x90);
        CHECK(!g.fontPatches().clearVertical);
    }
    {
        // The injection's B / C are recorded before Initialize's parts run: the error and state 6.
        Game g(folderWith(patcher("\"Script.dll+5000h\": \"6A-20\""), true));
        g.initialize();
        CHECK(!g.crashed() && g.state() == states::Halt && !g.diagnostics().errors.empty());
        CHECK(!g.diagnostics().errors.empty() && has(g.diagnostics().errors[0], "the fan patch at injection: "));
    }

    // --- access round four ---
    {
        // An init part that ends the process (the text part's loadInterface: a made-up ADV window name with no '.',
        // LoadImageLayer's wcsncpy_s(NULL), A) after an injection B: the B is still reported, first, with the crash
        // after it, and the state is 6.
        Bytes rdata(0x200, 0);
        gapWide(rdata, 0x1a0, "x");  // Hiver's ADV window name at 0x100701a0
        const Bytes named = gapPe(kBootSh, {{".text", 0x1000, Bytes(0x25000, 0x90)}, {".rdata", 0x70000, rdata}});
        const std::string json = patcher("\"Script.dll+5000h\": \"6A-20\"");
        std::vector<MadeUpEntry> entries{{"a.s", Bytes{0xa5, 0xfb, 0xff, 0xff}}};
        std::map<std::string, Bytes> files{{"script.iga", buildArchive(entries)}, {"plugin/Script.dll", named},
                                           {"d3d9.dll", madeUpInjector()},
                                           {"config.json", Bytes(json.begin(), json.end())}};
        Game g(std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(files)));
        CHECK_EQ(g.fanPatch().unsettled.size(), 1u);
        g.initialize();
        CHECK(g.crashed() && g.state() == states::Halt);
        CHECK(has(g.diagnostics().crash, "has no '.'"));
        CHECK_EQ(g.diagnostics().errors.size(), 2u);
        CHECK(g.diagnostics().errors.size() == 2 && has(g.diagnostics().errors[0], "the fan patch at injection: ") &&
              has(g.diagnostics().errors[0], "\"Script.dll+5000h\" is malformed") && has(g.diagnostics().errors[1], "has no '.'"));
        // The same folder without the B: the crash alone, and the state stays Initialize's.
        files["config.json"] = Bytes{'{', '}'};
        Game clean(std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(files)));
        clean.initialize();
        CHECK(clean.crashed() && clean.state() == states::Logos && clean.diagnostics().errors.size() == 1);
    }
    {
        // The fan patch's text features not made: a note each that the text handling stays the installed one.
        // `installed`: memory_patcher members writing installedTextPatches' bytes (each "Script.dll+<rva>h": "..").
        std::string installed;
        for (const InstalledPatch& p : installedTextPatches()) {
            char key[48];
            std::snprintf(key, sizeof key, "\"Script.dll+%xh\": \"", p.rva);
            installed += (installed.empty() ? "" : ", ") + std::string(key);
            for (size_t i = 0; i < p.bytes.size(); ++i) {
                char b[4];
                std::snprintf(b, sizeof b, i ? " %02X" : "%02X", p.bytes[i]);
                installed += b;
            }
            installed += "\"";
        }
        const std::string both = ", \"flowers_engine_fixes\": {\"enable\": true}, \"memory_patcher\": {\"enable\": "
                                 "true, \"patches\": {\"Script.dll+5000h\": \"6A\", " + installed + "}}";
        const FanPatch gog = fp("{" + loads + both + "}");
        CHECK(gog.ends.empty() && gog.unsettled.empty() && gog.notes.empty());
        CHECK((gog.features == std::vector<std::string>{"flowers_engine_fixes", "memory_patcher"}));
        const FanPatch off = fp("{\"injector\": {\"enable\": false}" + both + "}");
        CHECK(!off.injected && off.notes.size() == 1 && off.features.empty());
        CHECK(off.notes.size() == 1 && has(off.notes[0], "\"/injector/enable\" is false") &&
              has(off.notes[0], "still runs the installed fan patch's text handling"));
        const FanPatch noFixes = fp(patcher("\"Script.dll+5000h\": \"6A\", " + installed));
        CHECK(noFixes.injected && noFixes.notes.size() == 1);
        // The note names all four detours: three in Script.dll, DrawLayerXY in Himorogi.dll.
        CHECK(noFixes.notes.size() == 1 && has(noFixes.notes[0], "flowers_engine_fixes is not made") &&
              has(noFixes.notes[0], "AppendTextA, page spinner and TextCommand detours") &&
              has(noFixes.notes[0], "DrawLayerXY detour in Himorogi.dll") &&
              has(noFixes.notes[0], "the DrawLayerXY detour (Himorogi 0x10005bd0 -> d3d9 FUN_1001dcf0"));
        const FanPatch noPatcher = fp("{" + loads + ", \"flowers_engine_fixes\": {\"enable\": true}}");
        CHECK(noPatcher.notes.size() == 1 && has(noPatcher.notes[0], "memory_patcher is not made") &&
              has(noPatcher.notes[0], "line step 0x20") && has(noPatcher.notes[0], "0x00029085"));
        const FanPatch neither = fp("{" + loads + "}");
        CHECK_EQ(neither.notes.size(), 2u);
        CHECK(neither.injected && neither.features.empty());
        // A start that ends at injection carries no note (no game).
        CHECK(fp("{\"flowers_engine_fixes\": {\"enable\": true}}").notes.empty());
        // No d3d9.dll at all: the same note (the PC runs Script.dll's own text handling).
        const FanPatch noD3d9 = readFanPatch(*folderWith(std::string("{}"), false), Volume::Hiver);
        CHECK(noD3d9.notes.size() == 1 && noD3d9Note(noD3d9.notes[0]));
        // In Game: warnings, no error; the fonts and image follow the config, the text handling does not.
        Game g(folderWith("{\"injector\": {\"enable\": false}" + both + "}", true));
        g.initialize();
        CHECK(g.diagnostics().errors.empty() && !g.crashed() && g.state() != states::Halt);
        CHECK(g.diagnostics().warnings.size() == 1 && has(g.diagnostics().warnings[0], "\"/injector/enable\" is false"));
        CHECK_EQ(g.configByte(at(0x5000)), 0x90);
        CHECK(!g.fontPatches().clearVertical);
        Game h(folderWith(patcher("\"Script.dll+5000h\": \"6A\", " + installed), true));
        CHECK_EQ(h.configByte(at(0x5000)), 0x6a);
        CHECK(!h.fontPatches().clearVertical);
        CHECK(h.diagnostics().warnings.size() == 1 && has(h.diagnostics().warnings[0], "flowers_engine_fixes is not made"));
        Game n(folderWith(std::string("{}"), false));
        n.initialize();
        CHECK(n.diagnostics().errors.empty() && !n.crashed() && n.state() != states::Halt);
        CHECK(n.diagnostics().warnings.size() == 1 && noD3d9Note(n.diagnostics().warnings[0]));

        // --- access round five: the memory_patcher note follows whether the installed bytes are in the PC's
        // Script.dll after the writes, not whether memory_patcher is made ---
        const std::string fixes = ", \"flowers_engine_fixes\": {\"enable\": true}";
        auto memoryNote = [&](const FanPatch& p, const std::string& what) {
            int n = 0;
            for (const auto& note : p.notes) n += has(note, what) && has(note, "installed memory patches' bytes");
            return n == 1 && p.notes.size() == 1;
        };
        // Made with no "patches", with {} and with other patches only: every installed RVA is listed.
        for (const std::string& f : {std::string("{\"enable\": true}"), std::string("{\"enable\": true, \"patches\": {}}"),
                                     std::string("{\"enable\": true, \"patches\": {\"Script.dll+5000h\": \"6A\"}}")}) {
            const FanPatch p = fp("{" + loads + fixes + ", \"memory_patcher\": " + f + "}");
            CHECK(memoryNote(p, "memory_patcher does not leave"));
            CHECK(p.notes.size() == 1 && has(p.notes[0], "0x00029085, 0x00029121, 0x000292c3, 0x000292f4, 0x000029b1, "
                                                         "0x00002b2b, 0x0001c1f6, 0x000279e6, 0x0002ea34"));
        }
        // All installed but the name layer's height written as the file's 0x24: that one RVA alone.
        auto replaced = [&](const std::string& from, const std::string& to) {
            std::string r = installed;
            const size_t k = r.find(from);
            CHECK(k != std::string::npos);
            if (k != std::string::npos) r.replace(k, from.size(), to);
            return r;
        };
        const std::string oneOff = replaced("\"Script.dll+1c1f6h\": \"6A 30\"", "\"Script.dll+1c1f6h\": \"6A 24\"");
        const FanPatch name = fp("{" + loads + fixes + ", \"memory_patcher\": {\"enable\": true, \"patches\": {" +
                                 oneOff + "}}}");
        CHECK(memoryNote(name, "Script.dll + 0x0001c1f6 (the file's"));
        // The installed bytes made by two patches (the first two bytes, then the other three): they land, no note.
        const std::string loop = "\"Script.dll+29085h\": \"BE 20 00 00 00\"";
        const std::string split =
            replaced(loop, "\"Script.dll+29085h\": \"BE 20\", \"Script.dll+29087h\": \"00 00 00\"");
        const FanPatch splitFp =
            fp("{" + loads + fixes + ", \"memory_patcher\": {\"enable\": true, \"patches\": {" + split + "}}}");
        CHECK(splitFp.ends.empty() && splitFp.unsettled.empty() && splitFp.notes.empty());
        // Only the first two bytes: the file's 0x90 follow, so the instruction is not the installed one.
        const std::string half = replaced(loop, "\"Script.dll+29085h\": \"BE 20\"");
        CHECK(memoryNote(fp("{" + loads + fixes + ", \"memory_patcher\": {\"enable\": true, \"patches\": {" + half +
                            "}}}"),
                         "Script.dll + 0x00029085 (the file's"));
        // Made with the installed patches, but no load_modules entry loads Script.dll and flowers_engine_fixes off:
        // every Script.dll key is skipped (GetModuleHandleA NULL), so both notes.
        const FanPatch skipped = fp("{\"memory_patcher\": {\"enable\": true, \"patches\": {" + installed + "}}}");
        CHECK(skipped.injected && skipped.unsettled.empty() && skipped.image.bytes.empty());
        CHECK(skipped.notes.size() == 2 && has(skipped.notes[0], "flowers_engine_fixes is not made") &&
              has(skipped.notes[1], "memory_patcher does not leave"));
        CHECK((skipped.features == std::vector<std::string>{"memory_patcher"}));
        // In Game: the note is a warning, no stop.
        Game m(folderWith("{" + loads + fixes + ", \"memory_patcher\": {\"enable\": true}}", true));
        m.initialize();
        CHECK(m.diagnostics().errors.empty() && !m.crashed() && m.state() != states::Halt);
        CHECK(m.diagnostics().warnings.size() == 1 && has(m.diagnostics().warnings[0], "memory_patcher does not leave"));
        // The injector's build with "{}": injecting, no feature made (nyan-cli's info lists FanPatch::features).
        const FanPatch empty = fp("{}");
        CHECK(empty.injected && empty.features.empty() && empty.notes.size() == 2);
    }

    // --- access-3: a section's bytes past VirtualSize up to its raw data are the file's ---
    {
        // Ete's .rsrc (0xa44000; the block at 0x73db8) with 0x200 bytes of raw data and VirtualSize 0x1b4.
        Bytes rsrc(0x200, 'Q');
        rsrc[0] = 7;
        Bytes ete = gapPe(kBootSe, {{".rsrc", 0xa44000, rsrc}});
        nyan::writeLE32(&ete[0x98 + 0xe0 + 8], 0x1b4);
        Game g(gapGame(ete, {{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        auto e = [](uint32_t rva) { return static_cast<size_t>(rva - 0x73db8u); };
        CHECK_EQ(g.configByte(e(0xa44000)), 7);
        CHECK_EQ(g.configByte(e(0xa441b3)), 'Q');
        CHECK_EQ(g.configByte(e(0xa441b4)), 'Q');  // past VirtualSize: the file's sector
        CHECK_EQ(g.configByte(e(0xa441ff)), 'Q');
        CHECK_EQ(g.configByte(e(0xa44200)), 0);    // past SizeOfRawData: the loader's zeros
        CHECK_EQ(g.configByte(e(0xa44fff)), 0);
    }
    {
        // Raw data past the page-rounded virtual size is not mapped: VirtualSize 0x10, 0x1100 bytes of raw data.
        Bytes ete = gapPe(kBootSe, {{".rsrc", 0xa44000, Bytes(0x1100, 'Q')}});
        nyan::writeLE32(&ete[0x98 + 0xe0 + 8], 0x10);
        Game g(gapGame(ete, {{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        CHECK_EQ(g.configByte(0xa44fffu - 0x73db8u), 'Q');
        CHECK(g.readConfig(0xa45000u - 0x73db8u).kind == ByteRead::Unknown);  // .reloc's pages: no section of the file
    }
}

}  // namespace

namespace {

// A made-up game (Hiver unless another stamp is given) running `ops` one instruction a frame for `frames` frames.
std::unique_ptr<Game> fnGame(const Bytes& ops, uint32_t stamp = kBootSh) {
    auto g = std::make_unique<Game>(madeUpGame({{"zc.s", ops}}, stamp));
    g->startScript("zc.s");
    return g;
}
void fnFrames(Game& g, int n) {
    for (int i = 0; i < n && g.state() != states::Halt && !g.crashed(); ++i) g.updateFrame();
}

// The list ops 1c, four ops 1d, op 13 setting the count byte to `count` (slot -1's x is I+0x1d40 and the three
// unnamed bytes after it), op 1b (id 2): seven frames to the menu's sub-state 0.
Bytes fnMenu(uint8_t count) {
    Bytes b = {0x1c, 0x04, 0x00, 0x00};
    for (const char* t : {"za", "zb", "zc", "zd"}) psAdd(b, gnItem(t, 0x40));
    psAdd(b, gnPlace(0xff, 0, count, 0));
    b.insert(b.end(), {0x1b, 0x04, 0x02, 0x00});
    psAdd(b, psHalt());
    return b;
}

// Op 1d whose text overruns slot 3 onto the count byte, its last byte (I+0x1d40) the count the length store then
// uses: three short options first.
Bytes fnLengthAt(uint8_t k) {
    Bytes b;
    for (int i = 0; i < 3; ++i) psAdd(b, gnItem("zo", 0x10));
    std::string t(0x80, 'a');
    t += 'p';
    t += std::string(16, '\x01');  // the targets
    t += static_cast<char>(k);
    psAdd(b, gnItem(t, 0x10));
    return b;
}

// Every byte of snapshot `s`, as snapshotStackByte reads the stack, made non-zero (`ch`), so a strlen through the
// stack runs on to the end of the state block.
void fnFillSnapshot(ChoiceSnapshot& s, char ch) {
    const uint8_t b = static_cast<uint8_t>(ch);
    const int32_t four = static_cast<int32_t>(0x01010101u * b);
    s.scriptName = std::string(0x80, ch);
    s.vars.fill(four);
    s.colourKind = b;
    s.slotX.fill(four);
    s.slotY.fill(four);
    s.slotScale.fill(b);
    for (std::string& t : s.texts) t = std::string(0x80, ch);
    s.targets.fill(static_cast<uint32_t>(four));
    s.id = s.count = b;
    s.backlogCount = four;
    for (BacklogEntry& e : s.backlog) e.text = e.name = e.voice = std::string(0x100, ch);
    for (SlotRect& r : s.rect) r = SlotRect{four, four, four, four, four, four, four, four};
    s.snapshotMark.fill(four);
    s.bgmName.fill(b);
    s.seNames.fill(b);
    s.seLoop.fill(b);
    s.currentLine = std::string(0x100, ch);
    s.speakerName = std::string(0x80, ch);
    s.byteB8 = b;
}

// A Hiver game on `dll` (the made-up extras Script.dll unless given) running `ops` then op 5a.
std::unique_ptr<Game> fnDllGame(const Bytes& ops, const Bytes& dll) {
    Bytes stored = ops;
    psAdd(stored, psHalt());
    for (auto& x : stored) x = static_cast<uint8_t>(~x);
    auto files = std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive({{"zc.s", stored}})}, {"plugin/Script.dll", dll}}));
    auto g = std::make_unique<Game>(files);
    g->startScript("zc.s");
    return g;
}

void testFix_names() {
    // merge-1: a script's variable index from 256 lands on G's name block's tables (Hiver G+0x323ac on, index 256 is
    // its first dword): op 12 slot 20's name there is variable 256 for op 06; op 04 / 05 store into them.
    {
        Bytes ops = gnNamed(0x12, 20, "zy");
        Bytes cmp = {0x06, 0x10, 0x00, 0x00};
        put32le(cmp, 256);
        put32le(cmp, 0x797a);
        put32le(cmp, 0);  // equal: the jump to 0 (op 12 again)
        psAdd(ops, cmp);
        auto g = fnGame([&] { Bytes b = ops; psAdd(b, psHalt()); return b; }());
        fnFrames(*g, 2);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->interp().pc, 0u);
        CHECK_EQ(g->readVar(256), 0x797a);
        const Bytes set = {0x04, 0x08, 0x00, 0x01, 'a', 'b', 'c', 0, 0x05, 0x08, 0x00, 0x41, 1, 0, 0, 0};
        auto h = fnGame([&] { Bytes b = set; psAdd(b, psHalt()); return b; }());
        fnFrames(*h, 3);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->scene.tables[0], 'a');
        CHECK_EQ(h->scene.tables[2], 'c');
        CHECK_EQ(h->scene.tables[0x10000], 1);  // index 0x4100, the tables' last dword
        CHECK_EQ(readName(*h, nameBlock(Volume::Hiver).tables), std::string("abc"));
        // An index that wraps (4 * index mod 2^32): 0x3fffffff is the extra name's last four bytes.
        h->writeVar(0x3fffffff, 0x64636261);
        CHECK_EQ(h->scene.extraName.size(), 0x80u);
        CHECK_EQ(h->scene.extraName.substr(0x7c), std::string("abcd"));
        CHECK_EQ(h->readVar(0x3fffffff), 0x64636261);
        // Printemps: the tables at G+0x32958, the same 0x400 after its variables.
        auto p = fnGame([&] { Bytes b = set; psAdd(b, psHalt()); return b; }(), kBootSp);
        fnFrames(*p, 3);
        CHECK(p->diagnostics().errors.empty());
        CHECK_EQ(p->scene.tables[1], 'b');
    }
    // names-2: op 1d's length store at counts 4..6 is the hover, lastHover and blink bytes; 7 an unnamed byte; 8.. the
    // pens; the PC runs on. From the script buffer's pointer (count 0x9c) B; past the pointers, another field (C).
    {
        auto g = gnRun(fnLengthAt(4));
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->choice.hover, 0x92);
        CHECK_EQ(g->choice.count, 5);
        CHECK_EQ(choiceMenuByte(*g, 0x2148), 0x92);
        auto b6 = gnRun(fnLengthAt(6));
        CHECK_EQ(b6->choice.blink, 0x92);
        auto p7 = gnRun(fnLengthAt(7));
        CHECK(p7->diagnostics().errors.empty());
        CHECK_EQ(p7->choice.menuPads[0], 0x92);
        CHECK_EQ(p7->choice.count, 8);
        auto x8 = gnRun(fnLengthAt(9));
        CHECK_EQ((x8->choice.layers[0].textX >> 8) & 0xff, 0x92);
        auto r = gnRun(fnLengthAt(0x3c));  // rectangle 0's top
        CHECK_EQ(r->choice.rects[0].top & 0xff, 0x92);
        auto u = gnRun(fnLengthAt(0x80));  // an unnamed byte after the rectangles, then readable
        CHECK(u->diagnostics().errors.empty());
        CHECK_EQ(choiceMenuByte(*u, 0x2144 + 0x80), 0x92);
        CHECK(throws([&] { choiceMenuByte(*u, 0x2144 + 0x81); }));
        auto ptr = gnRun(fnLengthAt(0x9c));
        CHECK_EQ(ptr->state(), states::Halt);
        CHECK(hasError(*ptr, "I+0x21e0 is the script buffer's pointer, which the store turns into another address "
                             "(B:"));
        // Past the script pointers, the interpreter's next fields through the byte view (interp_bytes.hpp): +0xb0 is
        // the message id's low byte (I+0x21f4), which the constructor stored: exact.
        auto other = gnRun(fnLengthAt(0xb0));
        CHECK(other->diagnostics().errors.empty());
        CHECK_EQ(other->interp().messageId & 0xff, 0x92u);
        // Automne's +0x9a is the fast-forward byte, a byte every reader tests against zero: 0x92 stays, and the step
        // loop runs on as under fast-forward (here past the made-up script's end: its own stop).
        auto ff = gnRun(fnLengthAt(0x9a), kBootSa);
        CHECK(!hasError(*ff, "fast-forward"));
        CHECK(hasError(*ff, "ran past the end of the script"));
        CHECK_EQ(ff->interp().fastForward, 0x92);
        // The reset zeroes the word +0x98 (I+0x21dc): readable after it.
        Game z(madeUpGame({{"c.s", psHalt()}}));
        z.startScript("c.s");
        z.choice.reset();
        CHECK_EQ(choiceMenuByte(z, 0x21dc), 0);
        CHECK(throws([&] { choiceMenuByte(z, 0x21bc); }));
    }
    // names-1: a count over 4. The fifth option's layer goes to I+0x27a8 (layers[4]) and its rectangle is the
    // unnamed bytes I+0x21bc..: never stored, the heap's (B), with the layer already made.
    {
        auto g = fnGame(fnMenu(5));
        fnFrames(*g, 7);
        CHECK_EQ(g->state(), states::Choice);
        CHECK_EQ(g->choice.count, 5);
        g->updateFrame();
        CHECK_EQ(g->state(), states::Halt);
        CHECK(hasError(*g, "no store has reached (B:"));
        CHECK(g->choice.layers[4].layer != nullptr);
    }
    // With those bytes stored (as op 1d's length stores would): option 5 placed from them, its colour on rectangle
    // 0's left, its pen on colours 0 and 1; hovered and picked, its target is the count byte and the three after it.
    {
        auto g = fnGame(fnMenu(5));
        fnFrames(*g, 7);
        const int32_t r4[4] = {100, 600, 300, 650};
        for (uint32_t k = 0; k < 16; ++k)
            setChoiceMenuByte(*g, 0x21bc + k, static_cast<uint8_t>(static_cast<uint32_t>(r4[k / 4]) >> (8 * (k % 4))));
        setOptionWindowByte(*g, 0x1d2f, 0);  // option 5's text: I+0x1d2f, empty
        g->updateFrame();                     // sub-state 0
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->choice.layers[4].x, 100);
        CHECK_EQ(g->choice.layers[4].y, 600 + 0x17);
        CHECK_EQ(g->choice.rects[0].left, 0);          // option 5's colour (not chosen before)
        CHECK_EQ(g->choice.layers[0].colour, 0x1c6u);  // option 5's pen x (an empty text: 0x1c6)
        CHECK_EQ(g->choice.layers[1].colour, 0u);
        g->updateFrame();  // sub-state 1
        CHECK(g->choice.layers[4].visible);
        g->mouseMove(150, 620);
        g->updateFrame();  // sub-state 2: the hover test reaches rectangle 4
        CHECK_EQ(g->choice.hover, 5);
        g->choice.subState = 4;
        g->updateFrame();
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->interp().resume, 5u);  // the dword I+0x1d40: the count 5, then zeros
        CHECK_EQ(g->configByte(0x660 + 2 * 4 + 4), 1);
        CHECK(g->choice.layers[4].layer != nullptr);  // sub-state 4 destroys four layers only
        // The quick save destroys I+0x27a8 and I+0x27ac.
        g->choice.layers[5] = g->choice.layers[4];
        quickSave(*g);
        CHECK(g->choice.layers[4].layer == nullptr);
        CHECK(g->choice.layers[5].layer == nullptr);
    }
    // A seventh option's layer slot is the sprite sheet's, I+0x27b0: its layer goes there (ChoiceState::layers[6]), the
    // sheet's picture left allocated (testStop2_interp has more).
    {
        auto g = fnGame(fnMenu(7));
        fnFrames(*g, 7);
        for (uint32_t k = 0; k < 32; ++k) setChoiceMenuByte(*g, 0x21bc + k, 0);
        g->updateFrame();
        CHECK(!hasError(*g, "sprite sheet's"));
        CHECK(g->choice.layers[6].layer != nullptr);
    }
    // names-3: op 12 with a slot byte below -1 stores into the backlog's voice column (Hiver -2: line 255 from 0x80)
    // and runs on; a long one runs on into the background name. The save keeps the column's bytes.
    {
        auto g = gnRun(gnNamed(0x12, 0xfe, "zr.bmp"));
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->text.backlog[255].voice, std::string(0x80, '\0') + "zr.bmp");
        auto h = gnRun(gnNamed(0x12, 0xfe, std::string(0x80, 'v') + "zq"));
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->scene.background, std::string("zq"));
        auto p = gnRun(gnNamed(0x12, 0x80, "zp"), kBootSp);  // Printemps slot -128: line 129
        CHECK(p->diagnostics().errors.empty());
        CHECK_EQ(p->text.backlog[129].voice, std::string("zp"));
    }
    // The loader's strlen of a snapshot's script name runs on through the stack's arrays into the per-slot backlogs.
    {
        Game g(madeUpGame({{"c.s", psHalt()}}));
        g.startScript("c.s");
        for (ChoiceSnapshot& s : g.choice.snapshots) {
            s.scriptName = std::string(0x80, 'q');
            s.vars.fill(0x71717171);
            s.colourKind = 0x71;
            s.slotX.fill(0x71717171);
            s.slotY.fill(0x71717171);
            s.slotScale.fill(0x71);
            for (std::string& t : s.texts) t = std::string(0x80, 'q');
            s.targets.fill(0x71717171);
            s.id = s.count = 0x71;
            s.backlogCount = 0x71717171;
        }
        g.choice.snapshots[0].backlog[0].text = "zt";
        g.interp().choiceDepth = 2;
        CHECK(throws([&] { g.choice.backToPreviousChoice(g); }));  // the name then runs past the name block (C)
        const std::string& name = g.interp().scriptName;
        CHECK_EQ(name.size(), size_t{0x80 * 63 + 0x400 * 64 + 64 + 0x28 * 64 * 2 + 10 * 64 + 0x200 * 64 + 0x10 * 64 +
                                     64 + 64 + 4 * 64 + 2});
        CHECK_EQ(name.substr(name.size() - 2), std::string("zt"));
    }
    // names-5: the depth-0 test is a lazy _stricmp: a first script "Za.s" (A..Z folded) against snapshot 0's name
    // reads only as far as it must. With a name equal to it the reset runs; one that differs at its first byte does
    // not, whatever follows it.
    {
        PsDll dll;
        dll.ascii(0x100703c0, "Za.s");
        std::vector<MadeUpEntry> entries = {{"c.s", [] { Bytes b = psHalt(); for (auto& x : b) x = ~x; return b; }()}};
        auto files = std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(
            std::map<std::string, Bytes>{{"script.iga", buildArchive(entries)}, {"plugin/Script.dll", dll.pe}}));
        Game g(files);
        g.startScript("c.s");
        g.interp().byte59 = 5;  // I+0x1e7: FUN_1001d470 puts 1, the snapshot does not hold it
        g.choice.snapshots[0].scriptName = "zA.S";
        g.interp().choiceDepth = 1;
        g.choice.backToPreviousChoice(g);
        CHECK_EQ(g.interp().byte59, 1);
        // Slot 0's name 'y' from its first byte with every later byte of the stack's names and variables set: the
        // _stricmp stops at that first byte (the full strlen would run on through them).
        Game h(files);
        h.startScript("c.s");
        h.interp().byte59 = 5;
        for (ChoiceSnapshot& s : h.choice.snapshots) {
            s.scriptName = std::string(0x80, 'y');
            s.vars.fill(0x79797979);
        }
        h.interp().choiceDepth = 1;
        CHECK(throws([&] { h.choice.backToPreviousChoice(h); }));  // the loader's own strlen runs on (past the tables)
        CHECK_EQ(h.interp().byte59, 5);
    }
    // names-4: a save blob with no NUL from the speaker name to its end: the restore's strlen runs on into the globals
    // after the live blob (Automne: op 01's header copy at 0x10a43194, kept, zero before any op 01).
    {
        Bytes in = sdNoiseBlob(Volume::Automne);
        in[4] = 7;  // a saved menu: the voice copy is skipped
        for (size_t i = 0x785; i < in.size(); ++i)
            if (in[i] == 0) in[i] = 'n';
        auto h = sdGame(Volume::Automne);
        restoreSave(*h, in, LoadPath::Quick);
        CHECK(h->text.name.has_value());
        CHECK_EQ(h->text.name->size(), in.size() - 0x785);
        // Hiver's blob ends at 0x10a49f8c, op 01's header copy (DllGlobals' low copies): zero before any op 01, so
        // the name ends with the blob.
        Bytes sh = sdNoiseBlob(Volume::Hiver);
        sh[4] = 7;
        for (size_t i = 0x785; i < sh.size(); ++i)
            if (sh[i] == 0) sh[i] = 'n';
        auto k = sdGame(Volume::Hiver);
        restoreSave(*k, sh, LoadPath::Quick);
        CHECK(k->text.name.has_value());
        CHECK_EQ(k->text.name->size(), sh.size() - 0x785);
    }
    // Re-review defect 1: op 9c with slot byte -2 under a fast-forward stores into the voice column (line 255 from
    // 0x80), and its unlock's _stricmp reads the name there (sh 0x1002081e..0x10020831): the CG table's first entry
    // matches without case, its flag becomes 2, and the PC runs on. The layer slot is not read under a fast-forward.
    {
        Bytes ops = gnNamed(0x9c, 0xfe, "ZQcg_A.BMP");
        psAdd(ops, Bytes{0xba, 0x04, 0x00, 0x00});  // op ba: the fast-forward ends, then the halt
        auto g = fnDllGame(ops, extrasPe(Volume::Hiver));
        g->interp().fastForward = true;
        fnFrames(*g, 2);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->text.backlog[255].voice, std::string(0x80, '\0') + "ZQcg_A.BMP");
        CHECK_EQ(g->configByte(g->configOffset(0x160, 0x15f) + 0), 2);
        CHECK_EQ(g->configByte(g->configOffset(0x160, 0x15f) + 1), 0);
        // Without the fast-forward the layer pointer I+0x2744 - 8 is the background layer's (I+0x273c): replaced by
        // the picture, hidden, and the PC runs on (re-review 3 below).
        auto h = fnDllGame(gnNamed(0x9c, 0xfe, "zr.bmp"), extrasPe(Volume::Hiver));
        fnFrames(*h, 2);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->scene.backgroundLayer.image, std::string("fgimage/zr.bmp"));
    }
    // The unlock's _stricmp is lazy: slot 9's name of 0x80 bytes runs on (its strlen) through the script and extra
    // names, the variables and the tables, all non-zero, past the name block (C there); its first byte differs from
    // every table entry, so the compares read only that byte and the PC runs on. (The full strlen runs on into G's
    // window type and the bytes after it, S's byte view, to the first NUL.)
    {
        Bytes ops = gnNamed(0x9c, 9, std::string(0x80, 'y'));
        psAdd(ops, Bytes{0xba, 0x04, 0x00, 0x00});
        auto g = fnDllGame(ops, extrasPe(Volume::Hiver));
        g->interp().fastForward = true;
        g->scene.scriptName = g->scene.extraName = std::string(0x80, 'y');
        for (uint32_t i = 0; i < 256; ++i) g->var(i) = 0x79797979;
        std::fill(g->scene.tables.begin(), g->scene.tables.end(), uint8_t{'y'});
        fnFrames(*g, 2);
        CHECK(g->diagnostics().errors.empty());
        const NameBlock& b = nameBlock(Volume::Hiver);
        g->text.windowType = 2;
        g->viewFlag1 = 0;
        CHECK_EQ(readName(*g, b.slots + 9 * 0x80).size(), size_t{b.end - (b.slots + 9 * 0x80) + 1});
    }
    // Re-review defect 2: variables on the backlog block are its bytes. Op 12 slot -2 "zr", then op 06 on u32 index
    // 0x3ffffe40 (S+0x318ac, line 255 + 0x80 of the voice column): the dword 0x727a, equal, the jump taken.
    {
        Bytes ops = gnNamed(0x12, 0xfe, "zr");
        Bytes cmp = {0x06, 0x10, 0x00, 0x00};
        put32le(cmp, 0x3ffffe40);
        put32le(cmp, 0x727a);
        put32le(cmp, 0);
        psAdd(ops, cmp);
        auto g = fnGame([&] { Bytes b = ops; psAdd(b, psHalt()); return b; }());
        fnFrames(*g, 2);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->interp().pc, 0u);
        // The count S+0x1928 (index 0x3fff3e5f), the text column S+0x192c (0x3fff3e60: line 0), the name column
        // S+0x1192c (0x3fff7e60) and the voice column S+0x2192c (0x3fffbe60), each read and stored as bytes.
        g->text.backlogCount = 3;
        CHECK_EQ(g->readVar(0x3fff3e5f), 3);
        g->writeVar(0x3fff3e5f, 0x0102);
        CHECK_EQ(g->text.backlogCount, 0x0102);
        g->text.backlog[0].text = "zt";
        CHECK_EQ(g->readVar(0x3fff3e60), 0x747a);
        g->writeVar(0x3fff7e60 + 0x40 * 2 + 1, 0x7a000000);  // line 2 of the name column, bytes 4..7: byte 7 = 'z'
        CHECK_EQ(g->text.backlog[2].name, std::string(7, '\0') + "z");
        g->writeVar(0x3fffbe60 + 0x40 * 7, 0x717a);
        CHECK_EQ(g->text.backlog[7].voice, std::string("zq"));
        // The name column's bytes after a NUL are kept, and a save writes them as they are.
        auto sg = sdGame(Volume::Hiver);
        sg->text.backlog[2].name = std::string("zn") + '\0' + "zm";
        const Bytes blob = serializeState(*sg);
        CHECK_EQ(blob[0x1164 + 4 + 0x10000 + 0x200 + 3], 'z');
        auto sh = sdGame(Volume::Hiver);
        restoreSave(*sh, blob, LoadPath::Quick);
        CHECK_EQ(sh->text.backlog[2].name, std::string("zn") + '\0' + "zm");
        CHECK(serializeState(*sh) == blob);
        // Below the count: S's fields before the backlog (animated sprite 9's timer, the reset's zero; S's byte view).
        CHECK_EQ(g->readVar(0x3fff3e5e), 0);
        g->writeVar(0x3fff3e5e, 0x1234);
        CHECK_EQ(g->anim.sprite[9].timer, 0x1234u);
        CHECK_EQ(g->text.backlogCount, 0x0102);
    }
    // Re-review defect 3: snapshot 0's name and every byte of the stack after it non-zero to the end of the state
    // block, so a full strlen from slot 0's name runs past S (B). Back-to-previous-choice's depth-0 _stricmp stops at
    // the first byte ('y' against the first script "Za.s"): the copies back run on to the saved speaker name, whose
    // store through the freed I+0x624 ends the process (A, sh 0x10033129), not to a B at the compare.
    {
        PsDll dll;
        dll.ascii(0x100703c0, "Za.s");
        auto g = fnDllGame(psHalt(), dll.pe);
        for (ChoiceSnapshot& s : g->choice.snapshots) fnFillSnapshot(s, 'y');
        g->choice.snapshots[0].background = "zb";
        g->interp().byte59 = 5;
        g->interp().choiceDepth = 1;
        std::string why;
        try {
            g->choice.backToPreviousChoice(*g);
        } catch (const nyan::Error& e) {
            why = e.what();
        }
        CHECK(why.find("0x10033129") != std::string::npos);
        CHECK_EQ(g->scene.background, std::string("zb"));  // the copies back ran: the compare did not stop it
        CHECK_EQ(g->interp().byte59, 5);                    // no reset: the names differ
        // The menu's own depth-0 test (sub-state 2, 0x1002787b..0x100278a1) over the same stack: no stop.
        auto m = fnDllGame(fnMenu(4), dll.pe);
        fnFrames(*m, 9);
        CHECK_EQ(m->state(), states::Choice);
        CHECK_EQ(m->choice.subState, 2);
        for (ChoiceSnapshot& s : m->choice.snapshots) fnFillSnapshot(s, 'y');
        m->interp().choiceDepth = 0;
        m->interp().windowShown = true;
        m->updateFrame();
        CHECK(m->diagnostics().errors.empty());
        CHECK_EQ(m->state(), states::Choice);
    }
    // Nit: PtInRect in user32's order (left, right, top, bottom, short-circuiting). Option 5's rectangle with only
    // its left and top stored (the layer loop reads those): a cursor left of it misses without reading its right
    // and bottom; one past its left reads its unstored right (B).
    {
        for (const int x : {10, 110}) {
            auto g = fnGame(fnMenu(5));
            fnFrames(*g, 7);
            for (uint32_t k = 0; k < 8; ++k)
                setChoiceMenuByte(*g, 0x21bc + k, static_cast<uint8_t>((k < 4 ? 100u : 600u) >> (8 * (k % 4))));
            setOptionWindowByte(*g, 0x1d2f, 0);
            g->updateFrame();  // sub-state 0
            g->updateFrame();  // sub-state 1
            CHECK(g->diagnostics().errors.empty());
            g->mouseMove(x, 10);
            g->updateFrame();  // sub-state 2
            if (x == 10) {
                CHECK(g->diagnostics().errors.empty());
                CHECK_EQ(g->choice.hover, 0);
            } else {
                CHECK(hasError(*g, "no store has reached (B:"));
            }
        }
    }
    // Nit: a draw that meets the same unsettled read every frame records it once. The menu shown with four options,
    // then a count of 5 with rectangle 4 never stored: the rows loop's B, the error and state 6, then the same draw
    // in each later frame.
    {
        auto g = fnGame(fnMenu(4));
        fnFrames(*g, 9);
        CHECK(g->diagnostics().errors.empty());
        CHECK(g->choice.shown != 0);
        g->choice.count = 5;
        g->interp().windowShown = true;
        g->updateFrame();
        CHECK_EQ(g->state(), states::Halt);
        const size_t n = g->diagnostics().errors.size();
        CHECK(n >= 1);
        for (int i = 0; i < 3; ++i) g->updateFrame();
        CHECK_EQ(g->diagnostics().errors.size(), n);
    }
    // Re-review 3, defect 1: op 9c's layer pointer I+0x2744 + 4 * slot for slots -2, -1, 10 and 27 is the background,
    // CG, extra and sprite sheet layer's (I+0x273c, 0x2740, 0x276c, 0x27b0): the layer there is replaced by
    // fgimage/<name>, hidden, and config.dat is saved with the CG flag 2, as for slots 0..9.
    {
        using Member = Layer SceneState::*;
        const std::pair<uint8_t, Member> cases[] = {{0xfe, &SceneState::backgroundLayer},
                                                    {0xff, &SceneState::cgLayer},
                                                    {10, &SceneState::extra},
                                                    {27, &SceneState::sheet}};
        for (const auto& [slot, member] : cases) {
            auto g = fnDllGame(gnNamed(0x9c, slot, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            auto store = std::make_shared<MemorySaveStore>();
            g->setSaveStore(store);
            createLayer(g->scene.*member, 0x20, 0x20);
            g->scene.slots[0].reset();
            fnFrames(*g, 2);
            CHECK(g->diagnostics().errors.empty());
            const Layer& l = g->scene.*member;
            CHECK(l.exists);
            CHECK_EQ(l.image, std::string("fgimage/ZQcg_A.BMP"));
            CHECK(!l.visible);
            CHECK(!g->scene.slots[0].exists);  // no slot layer touched
            const std::optional<Bytes> written = store->read("save/config.dat");
            CHECK(written.has_value());
            if (written) CHECK_EQ((*written)[g->configOffset(0x160, 0x15f)], 2);
        }
        // Printemps (array I+0x28a0, stride 0x100) and Ete (I+0x2720): the same layers.
        for (const uint32_t stamp : {kBootSp, kBootSe}) {
            for (const auto& [slot, member] : cases) {
                auto g = fnGame([&] { Bytes b = gnNamed(0x9c, slot, "zp.bmp"); psAdd(b, psHalt()); return b; }(), stamp);
                fnFrames(*g, 2);
                CHECK(g->diagnostics().errors.empty());
                CHECK_EQ((g->scene.*member).image, std::string("fgimage/zp.bmp"));
                CHECK(!(g->scene.*member).visible);
            }
        }
        // Re-review 4, leftover 2: the run's other pointers Nyanroid keeps as a Layer (11 the window's, 12 its
        // frame's, 13 the bar's, 14 the card sheet's, 16 the gauge's, 17 the cursor strip's, 19 / 20 the menu's
        // sheets, 28 the flash layer's) are replaced as slot 10's; its text layers (15, 18, 21..24) and the quick
        // save pair (25, 26) too, testStop_textlayers.
        {
            using TMember = Layer TextState::*;
            const std::pair<uint8_t, TMember> text[] = {{11, &TextState::window},   {12, &TextState::windowFrame},
                                                        {13, &TextState::bar},      {14, &TextState::cardSheet},
                                                        {16, &TextState::gauge},    {17, &TextState::cursorStrip}};
            for (const auto& [slot, member] : text) {
                auto g = fnDllGame(gnNamed(0x9c, slot, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
                fnFrames(*g, 2);
                CHECK(g->diagnostics().errors.empty());
                CHECK_EQ((g->text.*member).image, std::string("fgimage/ZQcg_A.BMP"));
                CHECK(!(g->text.*member).visible);
            }
            using CMember = Layer ChoiceState::*;
            const std::pair<uint8_t, CMember> menu[] = {{19, &ChoiceState::particleSheet},
                                                        {20, &ChoiceState::frameSheet}};
            for (const auto& [slot, member] : menu) {
                auto g = fnDllGame(gnNamed(0x9c, slot, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
                fnFrames(*g, 2);
                CHECK(g->diagnostics().errors.empty());
                CHECK_EQ((g->choice.*member).image, std::string("fgimage/ZQcg_A.BMP"));
            }
            auto f = fnDllGame(gnNamed(0x9c, 28, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            fnFrames(*f, 2);
            CHECK(f->diagnostics().errors.empty());
            CHECK_EQ(f->scene.flash.image, std::string("fgimage/ZQcg_A.BMP"));
            CHECK(!f->scene.flash.visible);
        }
        // Re-review 4, defect 1: outside the run the dword I + A + 4k is the interpreter's own bytes (A - 0x200 ..
        // its end) or the heap past it. Each stop comes after the name's store and the unlock.
        const std::pair<uint8_t, const char*> stops[] = {
            // -3: the mode indicator byte (only buttons 4 / 5 store it) and three bytes no code stores.
            {0xfd, "which none has stored yet (B:"},
            // 29: the opened-in-game, skip, auto and stashed skip bytes, all zero: a layer is made and its address
            // stored over them, which the PC reads later.
            {29, "which its code reads later (B:"},
            // -106: the BGM fade duration, which only op 05's code stores: none has yet (Late, late.hpp).
            {0x96, "I+0x259c is a field only code after the constructor and the reset stores, which none has stored "
                   "yet (B:"},
            // 89 .. 127: past the interpreter's 0x28a8 bytes (Hiver's end is A + 0x164; slot 88 is I+0x28a4, inside).
            {0x59, "past the interpreter's block (B:"},
            {0x7f, "past the interpreter's block (B:"}};
        for (const auto& [slot, what] : stops) {
            auto g = fnDllGame(gnNamed(0x9c, slot, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            fnFrames(*g, 2);
            CHECK(hasError(*g, what));
            CHECK_EQ(g->state(), states::Halt);
            CHECK_EQ(g->configByte(g->configOffset(0x160, 0x15f)), 2);  // the unlock ran first
        }
        // Once a button 4 / 5 has stored the mode indicator, slot -3's three bytes after it are still the heap's.
        {
            auto g = fnDllGame(gnNamed(0x9c, 0xfd, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            g->text.modeIndicator = 0;  // button 4 / 5's store
            fnFrames(*g, 2);
            CHECK(hasError(*g, "I+0x2739 is a byte no code stores (B:"));
        }
        // A value DestroyLayer's [p + 4] read faults on wherever the game runs ends the game (A): Hiver's slot 31
        // and Automne's slot 30 are the text LOGFONT's lfHeight (-26, 0xffffffe6); Hiver's slot -128 (I+0x2544) the
        // bottom of the rectangle at I+0x2538, the eighth of the thirteen from I+0x24c8 (SetRect(0x394, 0x2bd, 0x3b0,
        // 0x2cf), sh 1001bf08..1001bf23: 0x2cf); Hiver's slot 29 with skip on (0x100).
        {
            auto h = fnDllGame(gnNamed(0x9c, 0x1f, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            fnFrames(*h, 2);
            CHECK(h->crashed());
            CHECK(h->diagnostics().crash.find("0xffffffe6") != std::string::npos);
            auto b = fnDllGame(gnNamed(0x9c, 0x80, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            fnFrames(*b, 2);
            CHECK(b->crashed());
            CHECK(b->diagnostics().crash.find("0x2cf") != std::string::npos);
            auto s = fnDllGame(gnNamed(0x9c, 29, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            s->interp().skip = true;
            s->interp().fastForward = false;
            fnFrames(*s, 2);
            CHECK(s->crashed());
            auto a = fnGame([] { Bytes x = gnNamed(0x9c, 0x1e, "zp.bmp"); psAdd(x, psHalt()); return x; }(), kBootSa);
            fnFrames(*a, 2);
            CHECK(a->crashed());
            CHECK(a->diagnostics().crash.find("0xffffffe6") != std::string::npos);
            // Printemps' and Ete's slot 30 too (their text LOGFONTs at I+0x2918 / 0x2798).
            for (const uint32_t stamp : {kBootSp, kBootSe}) {
                auto p = fnGame([] { Bytes x = gnNamed(0x9c, 0x1e, "zp.bmp"); psAdd(x, psHalt()); return x; }(), stamp);
                fnFrames(*p, 2);
                CHECK(p->crashed());
            }
        }
        // A zero dword no code reads after the constructor (Hiver's slot 86, I+0x289c): the PC stores the new layer's
        // address there and runs on; a second op 9c on the slot destroys that layer and makes another. (No op 48
        // reaches it: an earlier store of op 48's own stops every slot from 20, below.)
        {
            Bytes ops = gnNamed(0x9c, 86, "zqa.bmp");
            const Bytes again = gnNamed(0x9c, 86, "zqb.bmp");
            ops.insert(ops.end(), again.begin(), again.end());
            psAdd(ops, psHalt());
            auto g = fnGame(ops, kBootSh);
            fnFrames(*g, 3);
            CHECK(g->diagnostics().errors.empty());
            CHECK_EQ(g->scene.strayLayers.size(), size_t{1});
            if (!g->scene.strayLayers.empty()) {
                CHECK_EQ(g->scene.strayLayers.begin()->first, 0x289cu);
                CHECK_EQ(g->scene.strayLayers.begin()->second.image, std::string("fgimage/zqb.bmp"));
                CHECK(!g->scene.strayLayers.begin()->second.visible);
            }
        }
        // Re-review 5, defect 1: Hiver's interpreter is 0x28a8 bytes (1000a81d), A + 0x164, so its slot 88 is the
        // block's last dword I+0x28a4, zero and read only by the destructor (1001cba1): a stray layer, as slot 86.
        // Automne's slot 88 (I+0x28a0, its 0x28a0 bytes' end) lies past its block (B).
        {
            auto g = fnGame([] { Bytes b = gnNamed(0x9c, 88, "zqa.bmp"); psAdd(b, psHalt()); return b; }(), kBootSh);
            fnFrames(*g, 2);
            CHECK(g->diagnostics().errors.empty());
            CHECK_EQ(g->scene.strayLayers.size(), size_t{1});
            if (!g->scene.strayLayers.empty()) CHECK_EQ(g->scene.strayLayers.begin()->first, 0x28a4u);
            auto a = fnGame([] { Bytes b = gnNamed(0x9c, 88, "zqa.bmp"); psAdd(b, psHalt()); return b; }(), kBootSa);
            fnFrames(*a, 2);
            CHECK(hasError(*a, "I+0x28a0 lies past the interpreter's block (B:"));
            CHECK(a->scene.strayLayers.empty());
        }
        // Re-review 5, nit 6: the shake's start and the mode indicator's start hold timeGetTime values, which
        // Nyanroid's own clock does not reproduce: unknown (B), never Nyanroid's value. Hiver's slot -103 is the
        // shake's start (I+0x25a8), slot -4 the mode indicator's (I+0x2734).
        {
            auto g = fnDllGame(gnNamed(0x9c, static_cast<uint8_t>(-103), "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            g->scene.shakeStart = 0x12345;
            fnFrames(*g, 2);
            CHECK(hasError(*g, "I+0x25a8 is the shake's start time, a timeGetTime value (B: the PC's clock"));
            CHECK(!hasError(*g, "0x12345"));
            CHECK_EQ(g->state(), states::Halt);
            auto m = fnDllGame(gnNamed(0x9c, static_cast<uint8_t>(-4), "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            m->text.modeIndicatorStart = 0x12345;
            fnFrames(*m, 2);
            CHECK(hasError(*m, "I+0x2734 is the mode indicator's start time, a timeGetTime value (B:"));
            CHECK(!hasError(*m, "0x12345"));
            auto n = fnDllGame(gnNamed(0x9c, static_cast<uint8_t>(-4), "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            fnFrames(*n, 2);
            CHECK(hasError(*n, "I+0x2734 is the mode indicator's start time, which no store has reached yet (B:"));
        }
    }
    // Re-review 4, leftover 1: op 48's unchecked slot. Slot 10: its tween stores land on the option window's tween
    // block (loop[10] = repeat[0], repeat[10] = angle[0], angle[10] = the first end x), its rectangle stores on the
    // next arrays' first dwords (x[10] = y[0], .., the eighth array's tenth + 1 = the snapshot mark 0), the end /
    // current alpha on the next fields, its name on the script name (G+0x31eac), its layer is the extra picture's.
    {
        Bytes ops = {0x48, 0x04, 10, 0x00};
        psAdd(ops, psHalt());
        auto g = fnGame(ops, kBootSh);
        g->scene.rect[0] = SlotRect{1, 2, 3, 4, 5, 6, 7, 8};
        g->scene.snapshotMark[0] = 0xff;
        g->scene.scriptName = "zx";
        createLayer(g->scene.extra, 4, 4);
        g->anim.tween[0].repeat = 7;
        g->anim.tween[0].angle = 9;
        fnFrames(*g, 2);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->scene.rect[0].x, 1);  // x[10] is y[0]
        CHECK_EQ(g->scene.rect[0].y, 0);
        CHECK_EQ(g->scene.rect[0].w, 0);
        CHECK_EQ(g->scene.rect[0].sh, 0);
        CHECK_EQ(g->scene.snapshotMark[0], 0);
        CHECK_EQ(g->anim.tween[0].repeat, 0);
        CHECK_EQ(g->anim.tween[0].angle, 0);
        CHECK(g->scene.scriptName.empty());
        CHECK(!g->scene.extra.exists);
        // Slot 11: the same stores one further on, and the window layer destroyed. Slots 15 and 18: their layers are
        // the name and the message text layers (C, a labelled stop after the stores). From slot 20 an earlier
        // store stops (below: a rectangle store past the snapshot marks for 20..188, then a tween or alpha store),
        // so no op 48 reaches a dword past the run; slot 255's loop store reaches I+0x2200, past the option window's run (C). Each stop is
        // the error and state 6.
        {
            Bytes o = {0x48, 0x04, 11, 0x00};
            psAdd(o, psHalt());
            auto w = fnGame(o, kBootSh);
            ensureTextInterface(*w);
            CHECK(w->text.window.exists);
            fnFrames(*w, 2);
            CHECK(w->diagnostics().errors.empty());
            CHECK(!w->text.window.exists);
        }
        // Printemps (its tween block from I+0x20a8: armed 0x2104 + 10 is a byte no field names, loop 0x2110 + 40 is
        // repeat[0]; its rectangles from S+0x15e0) and Ete (4 lower): slot 10 runs on as Hiver's, its name's memset
        // on the script name and its layer the extra picture's. Printemps' memset is 0x100 bytes (sp 1001dbe0..
        // 1001dc3b): from the script name G+0x323d8 to G+0x324d7, over the extra name's first 0x80 bytes too; Ete's
        // 0x80 leaves the extra name as it is.
        for (const uint32_t stamp : {kBootSp, kBootSe}) {
            Bytes o = {0x48, 0x04, 10, 0x00};
            psAdd(o, psHalt());
            auto p = fnGame(o, stamp);
            const bool sp = stamp == kBootSp;
            const NameBlock& b = nameBlock(p->volume());
            CHECK_EQ(b.slots + 10 * b.stride, b.script);  // slot 10's buffer is the script name
            p->scene.rect[0].y = 5;
            p->anim.tween[0].repeat = 7;
            p->scene.scriptName = "zx";
            const std::string extra = sp ? std::string(0x80, 'e') + "zt" : std::string("zt");  // Ete's is 0x80 bytes
            p->scene.extraName = extra;
            createLayer(p->scene.extra, 4, 4);
            fnFrames(*p, 2);
            CHECK(p->diagnostics().errors.empty());
            CHECK_EQ(p->scene.rect[0].y, 0);
            CHECK_EQ(p->anim.tween[0].repeat, 0);
            CHECK(p->scene.scriptName.empty());
            CHECK(!p->scene.extra.exists);
            if (sp) {
                CHECK_EQ(nameByte(*p, b.extra), 0);
                CHECK_EQ(nameByte(*p, b.extra + 0x7f), 0);
                CHECK_EQ(readName(*p, b.extra + 0x80), std::string("zt"));
            } else {
                CHECK_EQ(p->scene.extraName, extra);
            }
        }
        const std::pair<uint8_t, const char*> stops[] = {
            {0xff, "op 48's slot 255: I+0x2b40 lies past the interpreter's block (B:"}};
        for (const auto& [slot, what] : stops) {
            Bytes o = {0x48, 0x04, slot, 0x00};
            psAdd(o, psHalt());
            auto h = fnGame(o, kBootSh);
            fnFrames(*h, 2);
            CHECK(hasError(*h, what));
            CHECK_EQ(h->state(), states::Halt);
        }
        // Re-review 5, nit 3, redone with the byte views (S's, the interpreter's, the font slots): in all four games every
        // slot from 20 runs its stores onto whatever lies there, exact (S's rectangles, the animated sprites, from 119 the
        // backlog's count; the interpreter's members), and then the layer step: the run's (20, 27, 28: the run's
        // Layer; 21..26 its font layers and the quick save pair, NULL after) or the dword past the run the view holds.
        // So a slot runs to the end, or stops at a B (a store on the script's pointers or a timeGetTime field, a byte no
        // code stores, the heap past the block), or ends the game (A: DestroyLayer on a value whose [p + 4] is
        // no-access wherever the game runs). Never a C.
        for (const uint32_t stamp : {kBootSp, kBootSe, kBootSa, kBootSh}) {
            for (int slot = 20; slot < 256; ++slot) {
                Bytes o = {0x48, 0x04, static_cast<uint8_t>(slot), 0x00};
                psAdd(o, psHalt());
                auto h = fnGame(o, stamp);
                fnFrames(*h, 2);
                CHECK(!hasError(*h, "(C:"));
                if (h->crashed()) {
                    CHECK(hasError(*h, "to DestroyLayer, whose first read [p + 4] (H:0x100085b6) is no-access"));
                } else {
                    CHECK_EQ(h->state(), states::Halt);
                    CHECK(h->diagnostics().errors.empty() || hasError(*h, "(B:"));
                }
                if (slot >= 20 && slot <= 28) CHECK(h->diagnostics().errors.empty());
                if (slot == 31 && stamp == kBootSh) CHECK(h->crashed());
            }
        }
        // Final review, op 48 on the script pointers (Hiver, menu fields at I+0x2144): slot 249's loop store is the
        // pc dword I+0x21e8, which the step loop overwrites with op 48's return (sh 1001d8ac): exact, and so are its
        // next stores (repeat at I+0x2210, heap bytes), up to its layer step past the block (B). Slot 227's angle
        // store is the buffer pointer I+0x21e0: zeros, exact (the loader's free skips NULL), on to its layer step (B).
        {
            Bytes o = {0x48, 0x04, 249, 0x00};
            psAdd(o, psHalt());
            auto h = fnGame(o, kBootSh);
            fnFrames(*h, 2);
            CHECK(hasError(*h, "op 48's slot 249: I+0x2b28 lies past the interpreter's block (B:"));
            CHECK(!hasError(*h, "op 48's loop"));
            CHECK(!hasError(*h, "op 48's repeat"));
            CHECK_EQ(h->state(), states::Halt);
        }
        {
            Bytes o = {0x48, 0x04, 227, 0x00};
            psAdd(o, psHalt());
            auto h = fnGame(o, kBootSh);
            fnFrames(*h, 2);
            CHECK(h->interp().bufferNull);  // the angle's zeros over the buffer pointer: exact (it leaks)
            CHECK(hasError(*h, "op 48's slot 227: I+0x2ad0 lies past the interpreter's block (B:"));
            CHECK(!hasError(*h, "a heap address"));
        }
    }
    // Re-review 3, defect 2: every reader and writer of the backlog takes any count as the PC does. The backlog-name
    // redraw (sh 1002f5f5..1002f605) reads S+0x1182c + (count SHL 8) with no bound: count 0 (and 0x80000000, whose SHL
    // wraps to the same slot) is the text column's line 255, 0x101 the voice column's line 0, 0x301 the tables'
    // byte 0x10000 - 0x20100 + 0x30100 past the name block's start; -0x101 lies before the count, on S's other fields
    // (S+0x172c, slot 2's source width in the rectangles: S's byte view, exact).
    {
        auto g = fnGame(psHalt(), kBootSa);  // Automne: its AppendTextA skips the null name layer
        g->text.backlog[255].text = "zq";
        for (const int32_t count : {0, static_cast<int32_t>(0x80000000u)}) {
            g->text.backlogCount = count;
            g->text.nameShown.clear();
            g->text.redrawBacklogName(*g);
            CHECK_EQ(g->text.nameShown, std::string("zq"));
        }
        g->text.backlog[0].voice = "zv";
        g->text.backlogCount = 0x101;
        g->text.redrawBacklogName(*g);
        CHECK_EQ(g->text.nameShown, std::string("zv"));
        const uint32_t at = 0x10000;  // (0x301 SHL 8) - 0x20100
        g->scene.tables[at - nameBlock(Volume::Automne).tables] = 'z';
        g->scene.tables[at + 1 - nameBlock(Volume::Automne).tables] = 'w';
        g->text.backlogCount = 0x301;
        g->text.redrawBacklogName(*g);
        CHECK_EQ(g->text.nameShown, std::string("zw"));
        g->text.backlogCount = -0x101;
        g->scene.rect[2].sw = 0x777a;  // "zw"
        g->text.redrawBacklogName(*g);
        CHECK_EQ(g->text.nameShown, std::string("zw"));
        // The count's INC wraps (no signed overflow).
        g->text.backlogCount = 0x7fffffff;
        g->text.countBacklogLine();
        CHECK_EQ(g->text.backlogCount, static_cast<int32_t>(0x80000000u));
        // Op 0c's page redraw reads S+0x192c + ((count - n + k) SHL 8): count 0x101, one page line, slot 0x100 is the
        // name column's line 0.
        g->text.backlog[0].name = "zp";
        g->text.backlogCount = 0x101;
        g->text.pageLines = 1;
        g->text.redrawPage(*g);
        CHECK(!g->text.page.empty());
        if (!g->text.page.empty()) {
            CHECK_EQ(g->text.page.back().text.substr(0, 2), std::string("zp"));
            CHECK_EQ(g->text.page.back().text.size(), size_t{0x100});
        }
        // Re-review 4, defect 2: the redraw reads strlen + 4 bytes and pads the rest unread, so a line whose 0x100
        // bytes would run past what the name block keeps (the window type at `end`) is laid out when its name and
        // the 4 bytes after it lie before `end`.
        const NameBlock& nb = nameBlock(Volume::Automne);
        const uint32_t edge = nb.end & ~0xffu;  // a slot's start, its 0x100 bytes past `end`
        CHECK(nb.end - edge >= 8 && edge + 0x100 > nb.end && edge >= nb.tables);
        g->scene.tables[edge - nb.tables] = 'z';
        g->scene.tables[edge + 1 - nb.tables] = 'e';
        g->text.backlogCount = static_cast<int32_t>(((edge + 0x30000u) >> 8) + 1);
        g->text.page.clear();
        g->text.redrawPage(*g);
        CHECK(g->diagnostics().errors.empty());
        CHECK(!g->text.page.empty());
        if (!g->text.page.empty()) CHECK_EQ(g->text.page.back().text.substr(0, 3), std::string("ze\0", 3));
    }
    // Op 3f's line store (sh 1001f15e..1001f27b) at count 0x101 (the shift at 250 or more takes it to 0x100): the
    // text slot is the name column's line 0, the name slot the voice column's line 0 and the voice slot G's
    // background name, each memset and then copied; count 0x101 after. Count -1: the text slot's memset starts 0xfc
    // bytes below the count, on S's fields (the animated sprites: S's byte view), and runs on over the count, which it
    // zeroes; the text bytes then go to line 0 (the count read anew) and the count's INC makes it 1, as on the PC.
    {
        Bytes ops = {0x3f, 0x04, 0x00, 0x04, 'z', 't', 0, 0};
        psAdd(ops, psHalt());
        auto g = fnGame(ops, kBootSa);
        g->text.backlogCount = 0x101;
        g->text.backlog[1].name = "old";  // moved to line 0 by the shift, then zeroed
        g->text.name = std::string("zn");
        g->scene.background = "zb";
        fnFrames(*g, 2);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->text.backlogCount, 0x101);
        CHECK_EQ(g->text.backlog[0].name, std::string("zt"));
        CHECK_EQ(g->text.backlog[0].voice, std::string("zn"));
        CHECK(g->scene.background.empty());
        auto h = fnGame(ops, kBootSa);
        h->text.backlogCount = -1;
        h->anim.sprite[9].loop = 7;  // S+0x18bc, inside the memset
        fnFrames(*h, 2);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->text.backlogCount, 1);
        CHECK_EQ(h->text.backlog[0].text, std::string("zt"));
        CHECK_EQ(h->anim.sprite[9].loop, 0u);
        // A name of 0x100 bytes or more runs on into the next line's name slot.
        auto n = fnGame(ops, kBootSa);
        n->text.backlogCount = 3;
        n->text.name = std::string(0x100, 'n') + "zz";
        fnFrames(*n, 2);
        CHECK(n->diagnostics().errors.empty());
        CHECK_EQ(n->text.backlog[3].name, std::string(0x100, 'n'));
        CHECK_EQ(n->text.backlog[4].name, std::string("zz"));
    }
    // Hiver as installed: the fan patch's op 00 strcpy_s's the slots (d3d9 0x1001db30..0x1001db95): the voice name up
    // to its NUL only (the original's byte loop copies all 0x80 bytes), and a name of 0x100 bytes or more takes the
    // CRT's invalid-parameter end (A).
    {
        for (const bool fan : {true, false}) {
            Bytes ops = textOp("zt", fan);
            psAdd(ops, psHalt());
            auto g = fnGame(ops, fan ? kBootSh : kBootSa);
            g->text.backlogCount = 5;
            const std::string voice = std::string("zv") + '\0' + "zz";
            std::copy(voice.begin(), voice.end(), g->sound.names.begin() + 0x80);
            g->updateFrame();
            CHECK(!g->crashed());
            CHECK_EQ(g->text.backlog[5].text.substr(0, 2), std::string("zt"));
            CHECK_EQ(g->text.backlog[5].voice, fan ? std::string("zv") : voice);
        }
        Bytes ops = textOp("zt", true);
        psAdd(ops, psHalt());
        auto g = fnGame(ops, kBootSh);
        g->text.name = std::string(0x100, 'n');
        g->updateFrame();
        CHECK(g->crashed());
        CHECK(g->diagnostics().crash.find("strcpy_s") != std::string::npos);
    }
    // The pick's backlog line at count 0x101 (0x100 after the shift, 0x10028721..0x10028806): the text slot is the
    // name column's line 0, the voice slot G's background name (zeroed); count 0x101 after.
    {
        Bytes c = {0x1c, 0x04, 0x00, 0x00};
        psAdd(c, gnItem("za", 0x30));
        psAdd(c, gnItem("zb", 0x30));
        c.insert(c.end(), {0x1b, 0x04, 0x05, 0x00, 0x5a, 0x04, 0x00, 0x00});
        Game g(madeUpGame({{"c.s", c}}));
        g.startScript("c.s");
        for (int i = 0; i < 4; ++i) g.updateFrame();  // 1c, 1d x 2, 1b
        CHECK_EQ(g.state(), states::Choice);
        for (int i = 0; i < 3; ++i) g.updateFrame();  // the menu up
        g.choice.hover = 1;
        g.choice.subState = 4;
        g.text.backlogCount = 0x101;
        g.scene.background = "zg";
        g.updateFrame();
        CHECK(!g.crashed());
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.text.backlogCount, 0x101);
        CHECK(g.text.backlog[0].name.find("za") != std::string::npos);
        CHECK(g.scene.background.empty());
    }
    // The backlog screen reads entry e's bytes at S + column + (e SHL 8): count 0x104 puts the page at entries
    // 0x100..0x102, whose text is the name column's lines 0..2 and whose voice is G's background name, slot 1's and
    // slot 3's name. Count 0x80000000: top = count - 4 wraps to 0x7ffffffc (no overflow); its voice test reads the
    // name column's line 252, then its text test S's fields before the count (S+0x152c, an overlay array's bytes past
    // the 16 slots: 0, as no code stores them), and the screen runs on with the rows empty.
    {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, kBootSa));
        g.startScript("a.s");
        g.setConfigByte(1, 0);
        g.text.backlogCount = 0x104;
        g.text.backlog[0].name = "zl";
        g.scene.background = "zv";
        openBacklog(g, states::Text);
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.backlogScreen.top, 0x100);
        CHECK_EQ(g.backlogScreen.voiceShown[0], 1);
        CHECK_EQ(g.backlogScreen.voiceShown[1], 0);
        Game h(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, kBootSa));
        h.startScript("a.s");
        h.setConfigByte(1, 0);
        h.text.backlogCount = static_cast<int32_t>(0x80000000u);
        openBacklog(h, states::Text);
        // Entry 0x7ffffffc's text byte 0: (0x7ffffffc SHL 8) - 0x30000 = -0x30400 (the stop's byte, so top wrapped).
        CHECK(h.diagnostics().errors.empty());
        CHECK_EQ(h.state(), g.state());
        CHECK_EQ(h.backlogScreen.top, 0x7ffffffc);
        CHECK(h.backlogScreen.voiceShown == (std::array<uint8_t, 3>{}));
    }
}


// ===== stop: S's other fields as the DLL's bytes (state_scene.hpp stateByte) =====
void testStop_state() {
    // The variable index whose dword is S+off (4 * index wraps at 2^32, Game::varPlace).
    auto idx = [](Volume v, uint32_t off) { return ((off - dllLayout(v).vars) & 0xffffffffu) / 4u; };
    auto errorOf = [](auto f) -> std::string {
        try {
            f();
        } catch (const ProcessEnd& e) {
            return std::string("A ") + e.what();
        } catch (const nyan::Error& e) {
            return std::string("E ") + e.what();
        }
        return "";
    };
    const uint32_t boots[] = {kBootSp, kBootSe, kBootSa, kBootSh};

    // Op 04's u16 index 0x4101: G's window type and the three bytes after it (sh / sa S+0x423b0, se S+0x42368, sp
    // S+0x4295c): window type, view flags 1 and 2 and the Enter latch (sp: one view flag, the latch, a byte no code
    // names), each stored and read back as the PC's bytes; the script runs on to its halt. Index 0x4102 in Ete,
    // Automne and Hiver: the snapshot stack's first dword, snapshot 0's resume pc.
    for (const uint32_t stamp : boots) {
        Bytes ops = {0x04, 0x08, 0x01, 0x41, 0x01, 0x02, 0x00, 0x01};
        const Bytes snap = {0x04, 0x08, 0x02, 0x41, 0x78, 0x56, 0x34, 0x12};
        if (stamp != kBootSp) psAdd(ops, snap);
        psAdd(ops, psHalt());
        auto g = fnGame(ops, stamp);
        fnFrames(*g, 4);
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->state(), states::Halt);
        CHECK_EQ(g->text.windowType, 1);
        CHECK_EQ(g->viewFlag1, 2);
        CHECK_EQ(g->readVar(0x4101), 0x01000201);
        if (stamp == kBootSp) {
            CHECK_EQ(g->enterLatch(), 0);
            CHECK_EQ(stateByte(*g, 0x4295f), 1);
        } else {
            CHECK_EQ(g->viewFlag2, 0);
            CHECK_EQ(g->enterLatch(), 1);
            // The latch set: Enter presses nothing until its key-up clears it (OnKeyDown's CMP byte [S+0x423b3], 0).
            g->keyUp(0x0d);
            CHECK_EQ(g->enterLatch(), 0);
            CHECK_EQ(g->choice.snapshots[0].resume, 0x12345678u);
            CHECK_EQ(g->readVar(0x4102), 0x12345678);
        }
    }

    // Op 48's rectangle stores past slot 9's (slot 20, all four games: slot 0's w, h, source x, y, w, h and snapshot
    // mark, then the animated sprites' first four type bytes), each a zero dword landing as the PC's. Ete,
    // Automne and Hiver run on to the halt; Printemps' alpha store after them (an interpreter field) stops (C).
    for (const uint32_t stamp : boots) {
        Bytes ops = {0x48, 0x04, 20, 0x00};
        psAdd(ops, psHalt());
        auto g = fnGame(ops, stamp);
        g->scene.rect[0].w = 7;
        g->scene.rect[0].sh = 8;
        g->scene.snapshotMark[0] = 9;
        for (auto& a : g->anim.sprite) a.type = 5;
        fnFrames(*g, 2);
        CHECK(!g->crashed());
        CHECK_EQ(g->state(), states::Halt);
        CHECK_EQ(g->scene.rect[0].w, 0);
        CHECK_EQ(g->scene.rect[0].sh, 0);
        CHECK_EQ(g->scene.snapshotMark[0], 0);
        for (size_t i = 0; i < 4; ++i) CHECK_EQ(g->anim.sprite[i].type, 0);
        CHECK_EQ(g->anim.sprite[4].type, 5);
        CHECK(g->diagnostics().errors.empty());  // every store lands, then the run's layer (exact)
    }
    // Slot 119's last rectangle store is the backlog's count (S+0x1928 = 0x1634 + 0x118 + 4 * 119; the same offset
    // from the rectangles in all four): 0; the interpreter's stores after it land (the byte view) and the layer step
    // reads the dword past the interpreter's block (B).
    {
        Bytes ops = {0x48, 0x04, 119, 0x00};
        psAdd(ops, psHalt());
        auto g = fnGame(ops, kBootSh);
        g->text.backlogCount = 5;
        fnFrames(*g, 2);
        CHECK(!g->crashed());
        CHECK_EQ(g->text.backlogCount, 0);
        CHECK(hasError(*g, "op 48's slot 119: I+0x2920 lies past the interpreter's block (B:"));
    }
    // Slot 109's last one is animated sprite 0's timer (S+0x1900): its bytes the script's now (0, exact), and the
    // animator's next time measured from it B (timeGetTime minus a number not its own). (The alpha's store after it
    // lands on the pan's start time, a timeGetTime field: B.)
    {
        Bytes ops = {0x48, 0x04, 109, 0x00};
        psAdd(ops, psHalt());
        auto g = fnGame(ops, kBootSh);
        AnimatedSprite& a = g->anim.sprite[0];
        a.restart(0x4321);
        CHECK(throws([&] { g->readVar(idx(Volume::Hiver, 0x1900)); }));  // a timeGetTime value: B
        fnFrames(*g, 2);
        CHECK(!g->crashed());
        CHECK_EQ(a.timer, 0u);
        CHECK_EQ(a.timerStored, 0xf);
        CHECK_EQ(g->readVar(idx(Volume::Hiver, 0x1900)), 0);
        a.type = 0;
        a.phase = 1;
        a.frameTime = 0x10;
        CHECK(errorOf([&] { g->anim.animate(*g, 0); }).find("measures its time from a timer a script stored (B:") !=
              std::string::npos);
        a.restart(g->now());  // the animator's own store: its time again
        CHECK(errorOf([&] { g->anim.animate(*g, 0); }).empty());
    }

    // Hiver's fields below the backlog through a variable store (the same MOV as op 04's): the overlays, op c1's
    // byte, the CG pan, the return state, the title's ending flag; each read back.
    {
        auto g = fnGame(psHalt(), kBootSh);
        fnFrames(*g, 2);
        const Volume v = Volume::Hiver;
        g->writeVar(idx(v, 0x434 + 0x200 * 8 + 4 * 3), 0x80);  // overlay 3's alpha
        CHECK_EQ(g->overlays[3].alpha, 0x80);
        g->writeVar(idx(v, 0x434 + 0x40), 0x1234);  // an overlay array's bytes past the 16 slots (memory)
        CHECK_EQ(g->readVar(idx(v, 0x434 + 0x40)), 0x1234);
        g->writeVar(idx(v, 0x404), 0x07060501);  // op c1's byte, three bytes no code names
        CHECK_EQ(g->effectFlag, 1);
        CHECK_EQ(g->readVar(idx(v, 0x404)), 0x07060501);
        g->writeVar(idx(v, 0x424), 0x00120034);  // the last of the six words, the CG's x
        CHECK_EQ(g->scene.cgX, 0x12);
        g->writeVar(idx(v, 0x42c), -3);  // the CG's alpha
        CHECK_EQ(g->scene.cgAlpha, -3);
        const auto state = static_cast<uint32_t>(g->state());
        g->writeVar(idx(v, 0x418), static_cast<int32_t>(state | 0x0500u | 0x77000000u));
        CHECK_EQ(g->state(), static_cast<int>(state));
        CHECK_EQ(g->returnState(), 5);
        CHECK_EQ(static_cast<uint32_t>(g->readVar(idx(v, 0x418))), state | 0x0500u | 0x77000000u);
        g->writeVar(idx(v, 0x18c8), 0x00010000);  // sprites 8 / 9 active, the ending flag, sprite 0's phase
        CHECK_EQ(g->logosAfterEnding, 1);
        CHECK_EQ(g->anim.sprite[9].active, 0);
        CHECK(g->diagnostics().errors.empty());
    }

    // The black fade layer's pointer (Hiver S+0x410, Ete S+0x3c8): a store replaces the pointer whole. A number
    // there is passed to Himorogi by the next draw (DrawLayerXYWHAlpha reads [p + 0x40] first: A in the first 64 KiB,
    // else B) or clear (DestroyLayer's [p + 4]); 0 leaves no layer (the old one leaked), and the game runs on.
    for (const uint32_t stamp : {kBootSe, kBootSh}) {
        const Volume v = stamp == kBootSe ? Volume::Ete : Volume::Hiver;
        const uint32_t fade = v == Volume::Ete ? 0x3c8 : 0x410;
        auto g = fnGame(Bytes{0x0e, 0x08, 0, 0, 0x10, 0x27, 0, 0, 0x5a, 0x04, 0, 0}, stamp);  // a 10 s wait
        g->updateFrame();
        g->makeFadeLayer();
        CHECK(errorOf([&] { g->readVar(idx(v, fade)); }).find("a heap address (B:") != std::string::npos);
        g->writeVar(idx(v, fade), 0);
        CHECK(!g->fadeLayer.present);
        CHECK_EQ(g->readVar(idx(v, fade)), 0);
        g->updateFrame();
        CHECK(!g->crashed() && g->diagnostics().errors.empty());
        g->writeVar(idx(v, fade), 0x1234);
        CHECK_EQ(g->readVar(idx(v, fade)), 0x1234);
        CHECK_EQ(g->fadeLayerWild, 0x1234u);
        g->updateFrame();
        CHECK(g->crashed());
        CHECK(g->diagnostics().crash.find("DrawLayerXYWHAlpha") != std::string::npos);
        auto h = fnGame(Bytes{0x0e, 0x08, 0, 0, 0x10, 0x27, 0, 0, 0x5a, 0x04, 0, 0}, stamp);
        h->updateFrame();
        h->writeVar(idx(v, fade), 0x00400000);
        h->updateFrame();
        CHECK(!h->crashed());
        CHECK(hasError(*h, "(B: whether that page is mapped"));
        auto c = fnGame(psHalt(), stamp);
        c->writeVar(idx(v, fade), 0x20);
        CHECK(errorOf([&] { c->clearFadeLayer(); }).find("A ") == 0);
        // One byte over a layer's pointer (a byte-wise store: a backlog line's memset, a name's copy): the layer is
        // leaked and the pointer partly its heap address. High byte 0x90: every value faults (A); low byte 0: B.
        auto m = fnGame(Bytes{0x0e, 0x08, 0, 0, 0x10, 0x27, 0, 0, 0x5a, 0x04, 0, 0}, stamp);
        m->updateFrame();
        m->makeFadeLayer();
        setStateByte(*m, fade + 3, 0x90);
        CHECK(!m->fadeLayer.present);
        CHECK_EQ(stateByte(*m, fade + 3), 0x90);
        CHECK(throws([&] { stateByte(*m, fade + 1); }));
        m->updateFrame();
        CHECK(m->crashed());
        auto n = fnGame(Bytes{0x0e, 0x08, 0, 0, 0x10, 0x27, 0, 0, 0x5a, 0x04, 0, 0}, stamp);
        n->updateFrame();
        n->makeFadeLayer();
        setStateByte(*n, fade, 0);
        n->updateFrame();
        CHECK(!n->crashed());
        CHECK(hasError(*n, "its layer's heap address, to DrawLayerXYWHAlpha"));
    }

    // The layer pointer only the resets destroy (Hiver / Automne S+0x400, FUN_1000bd70; Printemps S+0x3c0, its load
    // screen's FUN_1000b540): no code stores one, so a number a script stored is passed to DestroyLayer (A in the first
    // 64 KiB, else B); 0 is skipped, and the dword zeroed.
    {
        auto g = fnGame(psHalt(), kBootSh);
        g->writeVar(idx(Volume::Hiver, 0x400), 0x20);
        CHECK(errorOf([&] { g->resetInterpreter(); }).find("A ") == 0);
        auto h = fnGame(psHalt(), kBootSa);
        h->writeVar(idx(Volume::Automne, 0x400), 0x00400000);
        CHECK(errorOf([&] { h->resetInterpreter(); }).find("(B: whether [p + 4] is mapped") != std::string::npos);
        auto k = fnGame(psHalt(), kBootSh);
        k->writeVar(idx(Volume::Hiver, 0x10), 0x55);  // FUN_1000bd70's table
        k->resetInterpreter();
        CHECK_EQ(k->readVar(idx(Volume::Hiver, 0x10)), 0);
    }

    // Printemps' S comes from the heap's segments: a byte in its first 0x1000 no code has stored is B (the table
    // FUN_1000b540 zeroes, an overlay array's bytes past the 16 slots), until a store reaches it; past those, fresh
    // pages' 0 (the ninth rectangle array), as Hiver's fresh pages hold 0 there.
    {
        const Volume sp = Volume::Printemps;
        auto g = sdGame(sp);
        CHECK(errorOf([&] { g->readVar(idx(sp, 0x10)); }).find("no code has stored yet (B:") != std::string::npos);
        CHECK(throws([&] { g->readVar(idx(sp, 0x3e0 + 0x40)); }));
        CHECK_EQ(g->readVar(idx(sp, 0x15e0 + 0x140)), 0);
        g->writeVar(idx(sp, 0x3e0 + 0x40), 0x1234);
        CHECK_EQ(g->readVar(idx(sp, 0x3e0 + 0x40)), 0x1234);
        CHECK_EQ(g->readVar(idx(sp, 0x3c8)), 0);  // the six words the constructor zeroes
        auto h = sdGame(Volume::Hiver);
        CHECK_EQ(h->readVar(idx(Volume::Hiver, 0x10)), 0);
        CHECK_EQ(h->readVar(idx(Volume::Hiver, 0x434 + 0x40)), 0);
        // The load screen's FUN_1000b540 zeroes the table; the restore copies the ninth rectangle array back. The
        // quick load does neither's first.
        auto src = sdGame(sp);
        src->scene.snapshotMark[0] = 0x31;
        const Bytes blob = serializeState(*src);
        auto q = sdGame(sp);
        restoreSave(*q, blob, LoadPath::Quick);
        CHECK(throws([&] { q->readVar(idx(sp, 0x10)); }));
        CHECK_EQ(q->readVar(idx(sp, 0x15e0 + 0x140)), 0x31);
        restoreSave(*g, blob, LoadPath::Screen);
        CHECK_EQ(g->readVar(idx(sp, 0x10)), 0);
        // Its layer S+0x3c0: a number stored there goes to DestroyLayer at the next load from the screen.
        auto l = sdGame(sp);
        l->writeVar(idx(sp, 0x3c0), 0x20);
        CHECK(errorOf([&] { restoreSave(*l, blob, LoadPath::Screen); }).find("A ") == 0);
    }

    // The restore's voice name from a count under -511 (an edited save): S+0x2182c + (count - 1) * 0x100 lies below
    // the backlog, on S's fields; count -513 is the rectangles' source widths from slot 2 (S+0x172c), which the
    // restore has copied back from the same blob just before: the voice name "zw".
    {
        auto g = sdGame(Volume::Hiver);
        g->setReturnState(states::Text);
        g->text.backlogCount = -513;
        g->scene.rect[2].sw = 0x777a;
        const Bytes blob = serializeState(*g);
        auto h = sdGame(Volume::Hiver);
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->text.backlogCount, -513);
        CHECK_EQ(h->scene.rect[2].sw, 0x777a);
        CHECK_EQ(h->sound.names[0x80], 'z');
        CHECK_EQ(h->sound.names[0x81], 'w');
        CHECK_EQ(h->sound.names[0x82], 0);
    }

    // Automne's state 3 with the window type 2 (set here directly): the state function runs neither loop (sa
    // 1000a9ae: CMP 1 / JNZ, TEST AL,AL / JNZ to the tail 1000acbe), so the line never advances, as on the PC.
    {
        Bytes s = textOp("abcdefgh", false);
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, kTextSa);
        g->setConfigByte(4, 0);
        g->text.windowVisible = 1;
        g->text.windowType = 2;
        g->startScript("t.s");
        runFrames(*g, 60);
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->state(), states::Text);
        CHECK_EQ(g->text.index, 0);
    }
}

// --- The interpreter's byte view (interp_bytes.hpp) ---
void testStop_interp() {
    auto has = [](const std::string& s, const char* what) { return s.find(what) != std::string::npos; };
    // Every offset of each game's interpreter is mapped (no byte falls between the view's spans), and its size.
    for (const uint32_t stamp : {kBootSp, kBootSe, kBootSa, kBootSh}) {
        auto g = fnGame(psHalt(), stamp);
        const uint32_t size = interpSize(g->volume());
        CHECK_EQ(size, stamp == kBootSp ? 0x2a00u : stamp == kBootSe ? 0x2880u : stamp == kBootSa ? 0x28a0u : 0x28a8u);
        int outside = 0;
        for (uint32_t off = 0; off < size; ++off) outside += has(interpByte(*g, off).why, "outside the byte view") ? 1 : 0;
        CHECK_EQ(outside, 0);
        CHECK(has(interpByte(*g, size).why, "past the interpreter's block (B:"));
        // The bar's records: the constructor's SetRects (button 1's cell, destination and hit rectangle).
        const InterpBar bar = interpBar(g->volume());
        CHECK_EQ(bar.count, stamp == kBootSp ? 12 : 13);
        CHECK_EQ(bar.cells, stamp == kBootSp ? 0x24b4u : stamp == kBootSe ? 0x2304u : stamp == kBootSa ? 0x2324u : 0x2328u);
        CHECK_EQ(readInterpDword(*g, bar.dest, "the test"), stamp == kBootSp ? 608u : 562u);
        CHECK_EQ(readInterpDword(*g, bar.dest + 4, "the test"), 701u);
        CHECK_EQ(readInterpDword(*g, bar.hit + 8, "the test"), stamp == kBootSp ? 624u : 577u);
        CHECK_EQ(readInterpDword(*g, bar.cells + 16 + 8, "the test"), 45u);
    }
    // Hiver: a member Nyanroid keeps, little endian at the DLL's width (the wait duration I+0x21fc, the shake's
    // amplitude I+0x25b0, a word).
    {
        auto g = fnGame(psHalt(), kBootSh);
        g->interp().waitDuration = 0x11223344;
        g->scene.shakeAmplitude = -2;
        CHECK_EQ(interpByte(*g, 0x21fd).value, 0x33);
        CHECK_EQ(interpByte(*g, 0x25b1).value, 0xff);
        storeInterpBytes(*g, 0x21fe, {0xaa}, "the test");
        CHECK_EQ(g->interp().waitDuration, 0x11aa3344u);
        // The fast-forward byte keeps any value (its readers test zero): I+0x2130.
        setInterpByte(*g, 0x2130, 0x92);
        CHECK_EQ(g->interp().fastForward, 0x92);
        // The window-shown byte keeps any value (its readers test 1 and 0, sh 100277e6; the draw tests 0): I+0x2245.
        setInterpByte(*g, 0x2245, 0);
        CHECK_EQ(g->interp().windowShown, 0);
        setInterpByte(*g, 0x2245, 2);
        CHECK_EQ(g->interp().windowShown, 2);
        // A byte no code stores: B until a store reaches it, then the stored byte.
        CHECK(has(interpByte(*g, 0x2200).why, "(B: the heap's byte"));
        setInterpByte(*g, 0x2200, 0x5a);
        CHECK(interpByte(*g, 0x2200).known);
        CHECK_EQ(interpByte(*g, 0x2200).value, 0x5a);
        // A constant the reset stores again (I+0x2208): the store holds until the next reset.
        setInterpByte(*g, 0x2208, 0x77);
        CHECK_EQ(interpByte(*g, 0x2208).value, 0x77);
        g->resetInterpreter();
        CHECK_EQ(interpByte(*g, 0x2208).value, 0);
        CHECK_EQ(interpByte(*g, 0x2200).value, 0x5a);  // no reset stores it
        // A member only the DLL's later code stores (the column, I+0x2218, late): part of one before its first store
        // is B (its other bytes the heap's); a whole store is exact, and part of one after it.
        CHECK(has(interpStoreStop(*g, 0x2219, 0x92), "(B:"));
        storeInterpBytes(*g, 0x2218, {1, 0, 0, 0}, "the test");
        CHECK_EQ(g->text.column, 1);
        setInterpByte(*g, 0x2219, 0x92);
        CHECK_EQ(g->text.column, 0x9201);
        // A timeGetTime value (the quick save card's start time I+0x2248): the constructor's and the reset's zero
        // until its first stamp; a stamp reads B; an overrun's store is kept (exact).
        CHECK(interpByte(*g, 0x2248).known);
        g->text.quickSaveStart = g->now();
        CHECK(has(interpByte(*g, 0x2248).why, "(B:"));
        CHECK(interpStoreStop(*g, 0x2248, 0).empty());
        // The pc dword (I+0x21e8): an opcode's zero is the step loop's to overwrite; another store is B.
        CHECK(interpStoreStop(*g, 0x21e8, 0, InterpStore::ByOpcode).empty());
        CHECK(has(interpStoreStop(*g, 0x21e8, 0), "(B:"));
        // The line's heap copy (I+0x21f0): zeros over the null pointer are nothing; a non-zero byte is B.
        CHECK(!g->text.hasText);
        CHECK(interpByte(*g, 0x21f0).known);
        CHECK(interpStoreStop(*g, 0x21f1, 0).empty());
        CHECK(has(interpStoreStop(*g, 0x21f1, 1), "(B:"));
        // The speaker name's pointer (Hiver I+0x624): four zeros make it null (exact); the line's copy (I+0x21f0)
        // zeroed in part while it holds a line is B; the current line (I+0x524) once filled takes any byte.
        g->text.name = std::string("zn");
        storeInterpBytes(*g, 0x624, {0, 0, 0, 0}, "the test");
        CHECK(!g->text.name.has_value());
        g->text.hasText = true;
        CHECK(has(interpStoreStop(*g, 0x21f0, 0), "(B:"));
        storeInterpBytes(*g, 0x21f0, {0, 0, 0, 0}, "the test");  // the copy leaked, the pointer NULL
        CHECK(!g->text.hasText);
        g->text.hasText = false;
        CHECK(has(interpStoreStop(*g, 0x525, 'q'), "(B:"));
        g->text.setLine("zl");
        setInterpByte(*g, 0x525, 'q');
        CHECK_EQ(g->text.currentLine, std::string("zq"));
        CHECK(interpStoreStop(*g, 0x524, 0).empty());
        CHECK(interpStoreStop(*g, 0x526, 'x').empty());
        // The bar's hit rectangle 1 zeroed: the view's bytes from then on (ops_text.cpp's hit test reads them).
        storeInterpBytes(*g, 0x24c8, std::vector<uint8_t>(16, 0), "the test");
        CHECK_EQ(readInterpDword(*g, 0x24c8 + 8, "the test"), 0u);
        CHECK_EQ(readInterpDword(*g, 0x24d8, "the test"), 589u);  // button 2's, untouched
        // A late member (Late, late.hpp): B before its first store, exact after (the BGM fade duration I+0x259c).
        CHECK(has(interpByte(*g, 0x259c).why, "none has stored yet (B:"));
        g->sound.bgmFadeTime = 0x1234;
        CHECK_EQ(interpByte(*g, 0x259d).value, 0x12);
        // Part of a late member nothing has stored is B (its other bytes the heap's); a whole store makes it known.
        CHECK(has(interpStoreStop(*g, 0x25a1, 0), "(B:"));
        storeInterpBytes(*g, 0x25a0, {5, 0, 0, 0}, "the test");
        CHECK(g->sound.seFadeTime.stored());
        CHECK_EQ(g->sound.seFadeTime, 5u);
        // The layer run (layerOfRun): slot 3's dword I+0x2750 is NULL while the slot holds no layer, zeros over it
        // nothing.
        CHECK(interpStoreStop(*g, 0x2750, 0).empty());
        // A stray layer op 9c made (a heap address): B, and zeroing its whole dword drops it.
        g->scene.strayLayers[0x28a4];
        recordStray(*g, 0x28a4);
        CHECK(has(interpByte(*g, 0x28a5).why, "(B:"));
        storeInterpBytes(*g, 0x28a4, {0, 0, 0, 0}, "the test");
        CHECK(g->scene.strayLayers.empty());
        CHECK_EQ(readInterpDword(*g, 0x28a4, "the test"), 0u);
        // A store is placed whole before any byte is stored: a stop leaves the earlier bytes as they were.
        // (I+0x2244 the flash colour and the quick save phase, then the resume pointer I+0x21ec: B.)
        CHECK(throws([&] { storeInterpBytes(*g, {{0x2244, 3}, {0x2246, 2}, {0x21ec, 0}}, "the test"); }));
        CHECK_EQ(g->scene.flashColour, 0);
        CHECK_EQ(g->text.quickSavePhase, 0);
    }
    // Op 9c's slot -107 (Hiver I+0x2598): the BGM-on and SE-on bytes, which only ever get stored, then two bytes no code
    // stores. Before op 22 / 2d store them, the heap's (B); once stored and the two bytes zeroed, the PC stores the
    // layer's address there and runs on, and a later store of the BGM-on byte overwrites that pointer's first byte.
    {
        auto g = fnDllGame(gnNamed(0x9c, static_cast<uint8_t>(-107), "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
        fnFrames(*g, 2);
        CHECK(hasError(*g, "I+0x2598 is a field only code after the constructor and the reset stores, which none has "
                           "stored yet (B:"));
        auto h = fnDllGame(gnNamed(0x9c, static_cast<uint8_t>(-107), "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
        h->sound.bgmOn = 0;
        h->sound.seOn = 0;
        storeInterpBytes(*h, 0x259a, {0, 0}, "the test");
        fnFrames(*h, 2);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->scene.strayLayers.size(), size_t{1});
        CHECK_EQ(strayOverwritten(*h, 0x2598), 0);
        h->sound.bgmOn = 1;
        CHECK_EQ(strayOverwritten(*h, 0x2598), 1);
        CHECK_EQ(interpByte(*h, 0x2598).value, 1);
        CHECK(has(interpByte(*h, 0x2599).why, "(B:"));
    }
    // Op 1d's length store (menu + count) past the script pointers lands through the view (Hiver: +0xd0 the text
    // loop's sub-state I+0x2214, +0xbc a byte no code stores, +0xd4 the column at zero: C; +0xac the line's pointer: B).
    {
        auto g = gnRun(fnLengthAt(0xd0));
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->text.sub, 0x92);
        auto h = gnRun(fnLengthAt(0xbc));
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(interpByte(*h, 0x2200).value, 0x92);
        auto c = gnRun(fnLengthAt(0xd4));
        CHECK(hasError(*c, "I+0x2218 is a field no code has stored yet: the store leaves its other bytes the heap's "
                           "(B:"));
        auto p = gnRun(fnLengthAt(0xac));
        CHECK(hasError(*p, "I+0x21f0 is the line's heap copy, which the store turns into another address (B:"));
        // Printemps: +0xb0 is the wait duration I+0x2010 (the constructor's): exact.
        auto s = gnRun(fnLengthAt(0xb8), kBootSp);
        CHECK(s->diagnostics().errors.empty());
        CHECK_EQ(s->interp().waitDuration & 0xff, 0x92u);
    }
    // Op 48 from slot 189 stores its zeros through the view to its layer step (Printemps slot 195's alpha is the BGM
    // fade duration I+0x26f8, a late member: stored, then the layer step reads past the block: B).
    {
        auto g = fnGame([] { Bytes b = {0x48, 0x04, 195, 0x00}; psAdd(b, psHalt()); return b; }(), kBootSp);
        CHECK(!g->sound.bgmFadeTime.stored());
        fnFrames(*g, 2);
        CHECK(g->sound.bgmFadeTime.stored());
        CHECK_EQ(g->sound.bgmFadeTime, 0u);
        CHECK(hasError(*g, "op 48's slot 195: I+0x2bac lies past the interpreter's block (B:"));
        CHECK(!g->crashed());
        // Hiver slot 246: its end alpha zeroes the bar's cell 11's x (I+0x23c8, 482), its alpha button 13's
        // destination left (I+0x24b8, 1162), both through the view (the bar's draws read them so), then the layer
        // step past the block (B).
        auto h = fnGame([] { Bytes b = {0x48, 0x04, 246, 0x00}; psAdd(b, psHalt()); return b; }(), kBootSh);
        CHECK_EQ(readInterpDword(*h, 0x23c8, "the test"), 482u);
        CHECK_EQ(readInterpDword(*h, 0x24b8, "the test"), 1162u);
        fnFrames(*h, 2);
        CHECK_EQ(readInterpDword(*h, 0x23c8, "the test"), 0u);
        CHECK_EQ(readInterpDword(*h, 0x24b8, "the test"), 0u);
        CHECK_EQ(readInterpDword(*h, 0x24bc, "the test"), 701u);
        CHECK(hasError(*h, "op 48's slot 246: I+0x2b1c lies past the interpreter's block (B:"));
    }
    // The load's voice name past the map flags (Hiver I+0x4f9..; Ete I+0x4f7..): the last backlog line's voice, with
    // no NUL, runs on through the next lines. Up to op 35's start time it lands exactly (the heap byte, the lily
    // frame, the icon variant); from the start time on it is B.
    for (const Volume v : {Volume::Hiver, Volume::Ete}) {
        const bool sh = v == Volume::Hiver;
        const uint32_t lily = sh ? 0x4fa : 0x4f8;
        const size_t len = lily + 3 - 0x277;  // through the icon variant
        auto g = sdGame(v);
        g->setReturnState(states::Text);
        g->text.backlogCount = 5;
        g->text.backlog[4].voice = std::string(0x100, 'v');
        g->text.backlog[5].voice = std::string(0x100, 'w');
        g->text.backlog[6].voice = std::string(len - 0x200, 'x');
        const Bytes blob = serializeState(*g);
        auto h = sdGame(v);
        // Ete's restore then starts SE slot 1 again (its name set): the name's strlen runs on with the copy through
        // the map flags to the heap byte after the icon variant, I+0x4fb (B; ops_sound.cpp nameAt). Hiver's needs the
        // slot's loop flag at 1 ('w' here).
        std::string err;
        try {
            restoreSave(*h, blob, LoadPath::Quick);
        } catch (const nyan::Error& e) {
            err = e.what();
        }
        if (sh) CHECK(err.empty());
        else CHECK(err.find("a sound name's strlen reads I+0x4fb is a byte no code stores (B:") != std::string::npos);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->text.lilyFrame, 0x7878);
        CHECK_EQ(h->text.iconVariant, 'x');
        CHECK_EQ(interpByte(*h, lily - 1).value, 'x');  // the heap byte before the lily frame
        CHECK(interpByte(*h, lily - 1).known);
        g->text.backlog[6].voice = std::string(len - 0x200 + 4, 'x');  // on to the start time
        const Bytes far = serializeState(*g);
        auto k = sdGame(v);
        // The start time takes the copy's bytes (late.hpp Stamp). Ete's restarted SE slot 1 reads its name on through
        // them to the start time's last byte, still the heap's (B).
        err.clear();
        try {
            restoreSave(*k, far, LoadPath::Quick);
        } catch (const nyan::Error& e) {
            err = e.what();
        }
        if (sh) CHECK(err.empty());
        else CHECK(err.find("a sound name's strlen reads I+0x4ff is op 35's icon start time") != std::string::npos);
        CHECK(k->diagnostics().errors.empty());
        CHECK_EQ(k->text.iconStart.overrunMask(), sh ? 1 : 7);
        CHECK(interpByte(*k, lily + (sh ? 6u : 4u)).known);
        CHECK_EQ(interpByte(*k, lily + (sh ? 6u : 4u)).value, 'x');
        CHECK(has(interpByte(*k, lily + 7u).why, "(B:"));  // the rest still the heap's
    }
}

// ===== stop: Script.dll's .data globals and the older games' .add (globals.hpp readDataByte / writeDataByte) =====
// The stores the unbounded config, read-flag and seen-flag offsets, op 36 and the save writer's name copy make on
// the .data globals past the config block land on Nyanroid's field for each global, and the game runs on as the PC
// does. Made-up games and values.
void testStop_data() {
    auto errorOf = [](auto f) -> std::string {
        try {
            f();
        } catch (const ProcessEnd& e) {
            return std::string("A ") + e.what();
        } catch (const nyan::Error& e) {
            return std::string("E ") + e.what();
        }
        return "none";
    };
    auto has = [](const std::string& s, const char* part) { return s.find(part) != std::string::npos; };
    struct Data {
        uint32_t stamp, config;
    };
    const Data games[4] = {{kHvStamp, 0x1007afb8}, {kAuStamp, 0x10074e38}, {kEtStamp, 0x10073db8},
                           {kPrStamp, 0x1006fd58}};
    // A store and a read at a .data address through the config block's unbounded index (setConfigByte / configByte).
    auto offsetOf = [](const Data& d, uint32_t va) { return static_cast<size_t>(va - d.config); };

    // Op 36 past the block (b2 0x2c, 0x2d: E, E + 1): the quit dialog's previous and chosen bytes in all four games;
    // the next op runs (var 1 = 9).
    for (const Data& d : games) {
        Bytes s = {0x36, 0x04, 0x2c, 0x05, 0x36, 0x04, 0x2d, 0x01, 0x36, 0x04, 0xff, 0x07};
        ohSetVar(s, 1, 9);
        s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
        Game g(madeUpGame({{"q.s", s}}, d.stamp));
        g.startScript("q.s");
        for (int i = 0; i < 5; ++i) g.updateFrame();  // op 36 ends its frame (state 2)
        CHECK(g.diagnostics().errors.empty());
        CHECK_EQ(g.boot.quit.previous, 5);
        CHECK_EQ(g.boot.quit.chosen, 1);
        CHECK_EQ(g.configByte(Game::kConfigSize - 0x2c + 0xff), 7);  // E + 0xd3: no reference, kept
        CHECK_EQ(g.var(1), 9);
        // The chosen byte decides sub-state 2's end (1000c635): 1 quits the game.
        g.boot.quit.sub = 2;
        g.boot.quit.start = g.now();
        g.requestExit();
        g.mouseButtons(1, 0, 0);
        g.updateFrame();
        CHECK(!g.running());
        // The previous byte: sub-state 1 copies it into the chosen one (1000c29b), which the button loop then sets
        // again (0 with the cursor off both buttons).
        g.boot.quit.sub = 1;
        g.mouseButtons(0, 0, 0);
        g.updateFrame();
        CHECK_EQ(g.boot.quit.chosen, 0);
        CHECK(g.diagnostics().errors.empty());
    }

    // The quit RECTs (E + 0x34c) and a byte nothing references (E + 2): Hiver's through a read flag.
    for (const Data& d : games) {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, d.stamp));
        const uint32_t e = d.config + Game::kConfigSize;
        g.boot.quit.rects = {{{0x20f, 0x17b, 0x256, 0x19d}, {0x2aa, 0x17b, 0x2f1, 0x19d}}};  // quitInit's
        CHECK_EQ(g.configByte(offsetOf(d, e + 0x34c)), 0x0f);  // rects[0].left 0x20f
        g.setConfigByte(offsetOf(d, e + 0x34c), 0x10);
        CHECK_EQ(g.boot.quit.rects[0].left, 0x210);
        g.setConfigByte(offsetOf(d, e + 0x35c + 0xd), 0x01);  // rects[1].bottom, byte 1: 0x19d -> 0x19d
        CHECK_EQ(g.boot.quit.rects[1].bottom, 0x19d);
        g.setConfigByte(offsetOf(d, e + 0x35c + 0xe), 0x02);
        CHECK_EQ(g.boot.quit.rects[1].bottom, 0x2019d);
        CHECK_EQ(g.configByte(offsetOf(d, e + 2)), 0);
        g.setConfigByte(offsetOf(d, e + 2), 0x44);
        CHECK_EQ(g.configByte(offsetOf(d, e + 2)), 0x44);
        // The shell path buffer (all four): not settled (B) until a store.
        const std::string path = errorOf([&] { g.configByte(offsetOf(d, e + 0x150)); });
        CHECK(has(path, "Documents folder (B:"));
        g.setConfigByte(offsetOf(d, e + 0x150), 0x33);
        CHECK_EQ(g.configByte(offsetOf(d, e + 0x150)), 0x33);
    }
    {
        // Hiver's read flag reaches the quit RECT too: id = E + 0x34c - the flags (0x1007ba18).
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        g.boot.quit.rects[0].left = 0x20f;
        g.setReadFlag(0x1008bdd8u - 0x1007ba18u, 1);
        CHECK_EQ(g.boot.quit.rects[0].left, 0x201);
        CHECK_EQ(g.readFlag(0x1008bdd8u - 0x1007ba18u), 1);
    }

    // The overlay slots' layer pointers (E + 0x104 + 4 * slot). A null pointer made non-null: the next frame's draw
    // reads its +0x40 (A below 0x10000, else B); a clear reads its +4. A slot with a layer: B at the store.
    {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        const size_t slot5 = offsetOf(games[0], 0x1008bb90 + 20);
        CHECK_EQ(g.configByte(slot5), 0);
        g.setConfigByte(slot5, 0x01);
        CHECK_EQ(g.overlays[5].wild, 1u);
        CHECK_EQ(g.configByte(slot5), 1);
        CHECK(!g.updateFrame());
        CHECK(g.crashed());
        CHECK(has(g.diagnostics().crash, "DrawLayerXYWHAlpha"));
    }
    {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        g.setConfigByte(offsetOf(games[0], 0x1008bb90 + 23), 0x20);  // slot 5 = 0x20000000
        g.updateFrame();
        CHECK(!g.crashed());
        CHECK_EQ(g.state(), states::Halt);
        CHECK(!g.diagnostics().errors.empty() && has(g.diagnostics().errors[0], "(B: what lies at 0x20000040"));
    }
    {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        g.setConfigByte(offsetOf(games[0], 0x1008bb90 + 8), 0x10);  // slot 2 = 0x10: DestroyLayer's [p + 4]
        CHECK(has(errorOf([&] { g.clearOverlay(2); }), "A "));
        g.setConfigByte(offsetOf(games[0], 0x1008bb90 + 7), 0x80);  // slot 1 = 0x80000000: past the user space
        CHECK(has(errorOf([&] { g.clearOverlay(1); }), "A "));
        g.setConfigByte(offsetOf(games[0], 0x1008bb90 + 7), 0x7f);  // 0x7f000000: may be mapped
        CHECK(has(errorOf([&] { g.clearOverlay(1); }), "(B: what lies at 0x7f000004"));
        CHECK(has(errorOf([&] { g.overlayHeld(2, 0, "a use"); }), "A "));
        g.fillOverlay(3, 4, 4, 0, 0);
        CHECK(has(errorOf([&] { g.setConfigByte(offsetOf(games[0], 0x1008bb90 + 12), 1); }), "layer pointer: the next"));
        CHECK(has(errorOf([&] { g.configByte(offsetOf(games[0], 0x1008bb90 + 12)); }), "(B:"));
        CHECK_EQ(g.overlays[3].wild, 0u);
    }

    // The slot caches: the draw's date words and chapter byte follow a store; the live save blob after them.
    {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        const uint32_t size = 0x76c44, cache2 = 0x1008bdf8 + 2 * size;
        CHECK_EQ(g.configByte(offsetOf(games[0], cache2 + size - 0xc)), 0);
        g.setConfigByte(offsetOf(games[0], cache2 + size - 0xc), 0xe9);
        g.setConfigByte(offsetOf(games[0], cache2 + size - 0xb), 0x07);
        g.setConfigByte(offsetOf(games[0], cache2 + 0x3116f), 4);
        CHECK_EQ(g.saveLoad.load.slots[2].date[0], 2025);
        CHECK_EQ(g.saveLoad.load.slots[2].chapter, 4);
        CHECK_EQ(g.globals.slotCache(true)[2].size(), size_t{size});
        const uint32_t save9 = 0x1052f8a0 + 9 * size;  // the save screen's tenth
        g.setConfigByte(offsetOf(games[0], save9 + size - 2), 0x3b);
        CHECK_EQ(g.saveLoad.save.slots[9].date[5], 0x3b);
        CHECK_EQ(g.configByte(offsetOf(games[0], save9 + size - 2)), 0x3b);
        // The live blob (0x109d3348): its byte read and stored.
        g.setConfigByte(offsetOf(games[0], 0x109d3348 + 0x10), 0x5e);
        CHECK_EQ(g.saveData.liveBlob.size(), size_t{size});
        CHECK_EQ(g.saveData.liveBlob[0x10], 0x5e);
        CHECK_EQ(g.configByte(offsetOf(games[0], 0x109d3348 + 0x10)), 0x5e);
    }

    // Hiver's low header copies (0x10a49f8c..) and the search mask's buffer (0x10a49fb8..).
    {
        Bytes s = {0x01, 0x04, 0x07, 0x00};  // op 01's header
        s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
        Game g(madeUpGame({{"l.s", s}}));
        g.startScript("l.s");
        g.updateFrame();
        CHECK(g.globals.byte(0x10a49f8c) == std::optional<uint8_t>(0x01));
        CHECK(g.globals.byte(0x10a49f8e) == std::optional<uint8_t>(0x07));
        CHECK_EQ(g.configByte(offsetOf(games[0], 0x10a49f8e)), 0x07);
        g.setConfigByte(offsetOf(games[0], 0x10a49fb4), 0x66);  // op b9's copy
        CHECK(g.globals.byte(0x10a49fb4) == std::optional<uint8_t>(0x66));
        g.setConfigByte(offsetOf(games[0], 0x10a49fb8 + 0x500 * 3 + 7), 2);  // the mask at (7, 3)
        CHECK_EQ(g.misc.search.mask.size(), size_t{0xe1000});
        CHECK_EQ(g.misc.search.mask[0x500 * 3 + 7], 2);
        CHECK_EQ(g.configByte(offsetOf(games[0], 0x10a49fb8 + 0x500 * 3 + 7)), 2);
    }

    // The engine globals after the copy block: the typing's dwords and the flags' fourth byte (cleared by the typing's
    // end), the input, the quit dialog's alpha; the static CRT's are C.
    {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        g.setConfigByte(offsetOf(games[0], 0x10b2b4fa), 0x31);
        g.setConfigByte(offsetOf(games[0], 0x10b2b4a3), 0x32);
        CHECK_EQ(readGlobalDword(g, 0x10b2b4f8).value, 0x00310000u);
        CHECK_EQ(g.configByte(offsetOf(games[0], 0x10b2b4a3)), 0x32);
        clearTypedGlobals(g);
        CHECK_EQ(readGlobalDword(g, 0x10b2b4f8).value, 0u);
        CHECK_EQ(g.configByte(offsetOf(games[0], 0x10b2b4a3)), 0);
        g.setConfigByte(offsetOf(games[0], 0x10b2b4a2), 2);  // the quit dialog's sub-state
        CHECK_EQ(g.boot.quit.sub, 2);
        g.setConfigByte(offsetOf(games[0], 0x10b2b4b1), 0x01);  // the quit dialog's alpha, byte 1
        CHECK_EQ(g.boot.quit.alpha, 0x100);
        g.setConfigByte(offsetOf(games[0], 0x10b2b544), 0x40);  // the latched x
        CHECK_EQ(g.input().x, 0x40);
        g.setConfigByte(offsetOf(games[0], 0x10b2b53d), 1);  // the right button
        CHECK(g.input().right);
        g.setConfigByte(offsetOf(games[0], 0x10b2b53d), 2);  // any value lands: the readers test != 0
        CHECK(g.input().right);
        CHECK_EQ(g.configByte(offsetOf(games[0], 0x10b2b53d)), 2);
        g.setConfigByte(offsetOf(games[0], 0x10b2b542), 9);  // the Ctrl byte's third byte: no reference
        CHECK_EQ(g.configByte(offsetOf(games[0], 0x10b2b542)), 9);
        g.setConfigByte(offsetOf(games[0], 0x10b2b4a1), 1);  // the exit request
        CHECK(g.exitRequested());
        CHECK(has(errorOf([&] { g.setConfigByte(offsetOf(games[0], 0x10b2b564), 1); }),
                  "past op 60's last entry, in the static runtime's state"));
        CHECK(has(errorOf([&] { g.configByte(offsetOf(games[0], 0x10b2b564)); }), "static runtime's state"));
        CHECK(has(errorOf([&] { g.setConfigByte(offsetOf(games[0], 0x10077c68), 1); }), "the stack cookie"));
        // The typing's end clears them as it runs (advTyped).
        g.setConfigByte(offsetOf(games[0], 0x10b2b504), 0x11);
        CHECK_EQ(g.configByte(offsetOf(games[0], 0x10b2b504)), 0x11);
    }
    {
        // Ete's SSE2 flag zeroed: the CRT's x87 path (C); ___libm_error_support's flag (lands: libmErrorSupport); its
        // unreferenced tail (kept).
        Game e(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, kEtStamp));
        CHECK(has(errorOf([&] { e.setConfigByte(offsetOf(games[2], 0x10a426b8), 0); }), "SSE2 flag"));
        CHECK_EQ(errorOf([&] { e.setConfigByte(offsetOf(games[2], 0x10a426b0), 1); }), std::string("none"));
        CHECK_EQ(readGlobalDword(e, 0x10a426b0).value, 1u);
        e.setConfigByte(offsetOf(games[2], 0x10a426c5), 0x21);
        CHECK_EQ(readGlobalDword(e, 0x10a426c4).value, 0x2100u);
    }
    {
        // Printemps' 0x104a7154 / 0x104a7158: FUN_1000b540 frees them at the load screen's restore when config +
        // 0x155 is set: a store made non-zero is B there; with + 0x155 clear they stay.
        auto p = sdGame(Volume::Printemps);
        const Bytes blob(0x32930, 0);
        p->setConfigByte(offsetOf(games[3], 0x104a7155), 0x12);
        CHECK_EQ(readGlobalDword(*p, 0x104a7154).value, 0x1200u);
        p->setConfigByte(0x155, 0);
        CHECK_EQ(errorOf([&] { printempsFreeObjects(*p); }), std::string("none"));
        CHECK_EQ(readGlobalDword(*p, 0x104a7154).value, 0x1200u);
        p->setConfigByte(0x155, 1);
        CHECK(has(errorOf([&] { restoreSave(*p, blob, LoadPath::Quick); }), "none"));  // the quick load: no call
        CHECK(has(errorOf([&] { restoreSave(*p, blob, LoadPath::Screen); }), "frees 0x104a7154 = 0x00001200"));
        p->setConfigByte(offsetOf(games[3], 0x104a7155), 0);
        CHECK_EQ(errorOf([&] { printempsFreeObjects(*p); }), std::string("none"));
    }

    // The save writer's name copy past the live blob: Hiver's low header copies take the bytes (op 01's, op 81's),
    // Printemps' copy block; only the blob goes to the file.
    for (const Volume v : {Volume::Hiver, Volume::Printemps}) {
        auto g = sdGame(v);
        const size_t size = v == Volume::Hiver ? 0x76c44 : 0x32930, at = v == Volume::Hiver ? 0x785 : 0xd85;
        std::string name(size - at, 'n');
        name += "ABCDEFGH";
        g->text.name = name;
        const Bytes b = serializeState(*g);
        CHECK_EQ(b.size(), size);
        const uint32_t past = v == Volume::Hiver ? 0x10a49f8c : 0x104a6c88;
        CHECK(g->globals.byte(past) == std::optional<uint8_t>('A'));
        CHECK(g->globals.byte(past + 7) == std::optional<uint8_t>('H'));
        CHECK(g->diagnostics().errors.empty());
    }

    // The older games' .add: the localiser's faces as stored. The save / load screens' and the backlog's
    // constructors copy them as they are then (Game::liveFace); the interpreter's, at Initialize, as loaded.
    {
        Bytes add(0x1000, 0);
        gapWide(add, 0x00, "Abc");
        gapWide(add, 0x30, "Def");
        Game g(gapGame(gapPe(kBootSe, {{".add", 0xa54000, add}}), {{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        g.startScript("a.s");
        CHECK_EQ(g.liveFace(0x10a54000), std::string("Abc"));
        const size_t at = 0xa54000u - 0x73db8u;
        g.setConfigByte(at, 'X');
        CHECK_EQ(g.liveFace(0x10a54000), std::string("Xbc"));
        CHECK_EQ(g.readDllByte(0xa54000, "a", "b").value, 'X');
        CHECK_EQ(g.readDllByteAsLoaded(0xa54000, "a", "b").value, 'A');
        g.setReturnState(states::Text);
        g.setState(states::Backlog);
        g.updateFrame();
        CHECK(g.backlogScreen.exists);
        CHECK_EQ(g.backlogScreen.rubyFont.face, std::string("Xbc"));
        // A '%' or a 32-WCHAR name: user32's wsprintfW and the OS's font mapper (B).
        g.setConfigByte(at + 2, '%');
        CHECK(has(errorOf([&] { g.liveFace(0x10a54000); }), "holds a '%'"));
        CHECK(has(errorOf([&] { g.liveFace(0x10a54000); }), "(B:"));
        for (size_t i = 0; i < 32; ++i) g.setConfigByte(at + 2 * i, 'w');
        CHECK(has(errorOf([&] { g.liveFace(0x10a54000); }), "32 WCHARs or longer"));
    }
    {
        Bytes add(0x1000, 0);
        gapWide(add, 0x00, "Abc");
        gapWide(add, 0x30, "Def");
        Game g(gapGame(gapPe(kBootSa, {{".add", 0xa55000, add}}), {{"a.s", Bytes{0x5a, 0x04, 0, 0}}}));
        g.startScript("a.s");
        g.setConfigByte(0xa55030u - 0x74e38u, 'Q');  // Automne's SaveSlot face (0x10a55030)
        g.setReturnState(states::Text);
        g.setState(states::Load);
        g.updateFrame();
        CHECK(g.saveLoad.load.exists);
        CHECK_EQ(g.saveLoad.load.font.face, std::string("Qef"));
    }
}

// ===== stop-textlayers: op 9c / op 48 on the run's dwords holding D3D9Font layers and the quick save pair =====

// A Hiver game (or `stamp`'s) halted at once, with `extra` loose files beside its archive and a save store.
std::unique_ptr<Game> stGame(const std::map<std::string, Bytes>& extra, uint32_t stamp = kBootSh) {
    std::map<std::string, Bytes> files = extra;
    Bytes halt = psHalt();
    for (auto& x : halt) x = static_cast<uint8_t>(~x);
    files["script.iga"] = buildArchive({{"zq.s", halt}});
    files["plugin/Script.dll"] = madeUpPe(stamp);
    auto g = std::make_unique<Game>(std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(files)));
    g->setSaveStore(std::make_shared<MemorySaveStore>());
    g->startScript("zq.s");
    g->setLocalTime([] { return SaveDate{2031, 1, 2, 3, 4, 5}; });
    g->setThumbnailSource([](int, int w, int h) {
        auto p = std::make_shared<PixelImage>();
        p->width = w;
        p->height = h;
        p->argb.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0xff102030u);
        return std::shared_ptr<const PixelImage>(p);
    });
    return g;
}

// The texel of layer row y, column x in a savedata file whose BMP is w x h (bottom-up rows of w * 4 bytes).
uint32_t stTexel(const Bytes& f, uint32_t w, uint32_t h, uint32_t x, uint32_t y) {
    return readLE32(&f[0x36 + ((h - 1 - y) * w + x) * 4]);
}

void testStop_textlayers() {
    // Op 9c on the name (15) and message (18) dwords, Hiver: the font layer destroyed, the picture made, loaded and
    // hidden in its place; the game runs on.
    {
        using PMember = Layer TextState::*;
        using FMember = std::shared_ptr<TextLayer> TextState::*;
        const std::tuple<uint8_t, PMember, FMember> cases[] = {
            {15, &TextState::namePicture, &TextState::nameLayer}, {18, &TextState::messagePicture, &TextState::message}};
        for (const auto& [slot, picture, font] : cases) {
            auto g = fnDllGame(gnNamed(0x9c, slot, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
            fnFrames(*g, 2);
            CHECK(g->diagnostics().errors.empty());
            CHECK_EQ(g->state(), states::Halt);  // op 5a reached
            CHECK(g->text.interfaceLoaded);
            CHECK((g->text.*picture).exists);
            CHECK_EQ((g->text.*picture).image, std::string("fgimage/ZQcg_A.BMP"));
            CHECK(!(g->text.*picture).visible);
            CHECK((g->text.*font) == nullptr);
        }
    }
    // The option slots 21..24 and the quick save pair 25 / 26: the same, the menu's pens and colours kept.
    for (uint8_t slot = 21; slot <= 26; ++slot) {
        auto g = fnDllGame(gnNamed(0x9c, slot, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
        ChoiceOptionLayer& l = g->choice.layers[static_cast<size_t>(slot - 21)];
        l.textX = 0x33;
        l.colour = 0x44;
        l.text = "zz";
        fnFrames(*g, 2);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->state(), states::Halt);
        CHECK(l.picture.exists);
        CHECK_EQ(l.picture.image, std::string("fgimage/ZQcg_A.BMP"));
        CHECK(!l.picture.visible);
        CHECK(l.layer == nullptr);
        CHECK_EQ(l.textX, 0x33);
        CHECK_EQ(l.colour, 0x44u);
        CHECK(l.text.empty());
    }
    // Op 48 after it, all four games: the dword NULL (the picture destroyed), the game running on.
    for (const uint32_t stamp : {kBootSp, kBootSe, kBootSa, kBootSh}) {
        for (const uint8_t slot : {uint8_t{15}, uint8_t{18}}) {
            Bytes o = gnNamed(0x9c, slot, "zp.bmp");
            psAdd(o, Bytes{0x48, 0x04, slot, 0x00});
            psAdd(o, psHalt());
            auto g = fnGame(o, stamp);
            fnFrames(*g, 3);
            CHECK(g->diagnostics().errors.empty());
            CHECK_EQ(g->state(), states::Halt);
            CHECK(!g->text.namePicture.exists && !g->text.messagePicture.exists);
            CHECK(slot == 15 ? g->text.nameLayer == nullptr : g->text.message == nullptr);
        }
    }
    // A line drawn on the message dword holding the picture: Automne's AppendTextA sends the picture the five font
    // commands, which D3D9Layer ignores (nothing drawn, the pen unmoved); Hiver's fan patch detour reads
    // [layer + 0x150] past the picture's 0xcc-byte block (B).
    for (const uint32_t stamp : {kTextSa, kTextSh}) {
        const bool sh = stamp == kTextSh;
        Bytes s = gnNamed(0x9c, 18, "zp.bmp");
        psAdd(s, textOp("ab", sh));
        psAdd(s, kEndFast);
        auto g = textGame(s, stamp);
        g->startScript("t.s");
        runFrames(*g, 6);
        CHECK(!g->crashed());
        CHECK(g->text.messagePicture.exists);
        if (sh) {
            CHECK(hasError(*g, "reads [layer + 0x150] (d3d9 0x1001d7ce) of the picture op 9c put in a text layer's slot"));
            CHECK_EQ(g->state(), states::Halt);
        } else {
            CHECK(g->diagnostics().errors.empty());
            CHECK(g->running());
        }
    }
    // The name dword: the backlog-name redraw draws on it. Automne runs on with a picture or NULL there; Hiver's
    // detour is B on the picture and an access violation on NULL (A).
    for (const uint32_t stamp : {kBootSa, kBootSh}) {
        for (const bool destroyed : {false, true}) {
            Bytes o = gnNamed(0x9c, 15, "zp.bmp");
            if (destroyed) psAdd(o, Bytes{0x48, 0x04, 15, 0x00});
            psAdd(o, psHalt());
            auto g = fnGame(o, stamp);
            fnFrames(*g, 3);
            CHECK(g->diagnostics().errors.empty());
            g->text.backlog[255].text = "zq";
            g->text.backlogCount = 0;
            if (stamp == kBootSa) {
                g->text.redrawBacklogName(*g);
                CHECK_EQ(g->text.nameShown, std::string("zq"));
                CHECK(!g->crashed());
            } else if (!destroyed) {
                CHECK(throws([&] { g->text.redrawBacklogName(*g); }));
                CHECK(!g->crashed());
            } else {
                bool ended = false;
                try {
                    g->text.redrawBacklogName(*g);
                } catch (const ProcessEnd&) {
                    ended = true;
                }
                CHECK(ended);
            }
        }
    }
    // The scene clear makes the message layer again: DestroyLayer of the picture first.
    {
        auto g = fnDllGame(gnNamed(0x9c, 18, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
        fnFrames(*g, 2);
        g->text.clearScene(*g);
        CHECK(!g->text.messagePicture.exists);
        CHECK(g->text.message != nullptr);
    }
    // A menu of five options over pictures in slots 21 and 25: its layers replace both (the second without a
    // DestroyLayer); the quick save then draws the capture into option 5's font layer and saves that layer whole.
    {
        Bytes o = gnNamed(0x9c, 21, "zp.bmp");
        psAdd(o, gnNamed(0x9c, 25, "zp.bmp"));
        psAdd(o, fnMenu(5));
        auto g = fnGame(o, kBootSh);
        fnFrames(*g, 9);
        CHECK_EQ(g->state(), states::Choice);
        const int32_t r4[4] = {100, 600, 300, 650};
        for (uint32_t k = 0; k < 16; ++k)
            setChoiceMenuByte(*g, 0x21bc + k, static_cast<uint8_t>(static_cast<uint32_t>(r4[k / 4]) >> (8 * (k % 4))));
        setOptionWindowByte(*g, 0x1d2f, 0);
        g->getFrameImage();  // ended with the next frame: the frame layer's image for the quick save
        g->updateFrame();  // sub-state 0
        CHECK(g->diagnostics().errors.empty());
        CHECK(!g->choice.layers[0].picture.exists && g->choice.layers[0].layer != nullptr);
        CHECK(!g->choice.layers[4].picture.exists && g->choice.layers[4].layer != nullptr);
        auto store = std::make_shared<MemorySaveStore>();
        g->setSaveStore(store);
        g->setThumbnailSource([](int, int w, int h) {
            auto p = std::make_shared<PixelImage>();
            p->width = w;
            p->height = h;
            p->argb.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0xff405060u);
            return std::shared_ptr<const PixelImage>(p);
        });
        const uint32_t w = static_cast<uint32_t>(g->choice.layers[4].layer->width());
        const uint32_t h = static_cast<uint32_t>(g->choice.layers[4].layer->height());
        CHECK_EQ(w, 0x38cu);
        quickSave(*g);
        const std::optional<Bytes> f = store->read("save/savedata00.dat");
        CHECK(f && f->size() == 0x36 + w * h * 4 + 0x76c44);
        if (f && f->size() == 0x36 + w * h * 4 + 0x76c44) {
            CHECK_EQ(readLE32(&(*f)[18]), w);
            CHECK_EQ(readLE32(&(*f)[22]), h);
            CHECK_EQ(stTexel(*f, w, h, 0, 0), 0xff405060u);
            CHECK_EQ(stTexel(*f, w, h, 0x8d, std::min(h, 0x50u) - 1), 0xff405060u);
            CHECK_EQ(stTexel(*f, w, h, 0x8e, 0), 0u);  // the font layer's texel: nothing drawn there, alpha 0
        }
        CHECK(g->choice.layers[4].layer == nullptr);
    }
    // The quick save with NULL in I+0x27a8 (op 48 on slot 25 after button 8): SaveImageLayerToStream returns at
    // once, so the file is the blob alone.
    {
        auto g = stGame({});
        g->choice.layers[4].destroy();
        quickSave(*g);
        const std::optional<Bytes> f = g->saveStore().read("save/savedata00.dat");
        CHECK(f && f->size() == 0x76c44u);
        if (f && f->size() == 0x76c44u) CHECK_EQ(readLE16(&(*f)[0x76c38]), 2031);
    }
    // A picture there (op 9c on slot 25 after button 8): the capture drawn over its top left 0x8e x 0x50, the rest
    // its own texels (a 24-bit BMP: A8R8G8B8, alpha 1.0), saved at its size.
    {
        auto g = stGame({{"fgimage/zw.bmp", madeUpBmp(0xa0, 0x60, 24, true)}});
        Layer& p = g->choice.layers[4].picture;
        createLayer(p, 0x20, 0x20);
        loadImageLayer(*g, p, "fgimage/zw.bmp", true);
        setLayerVisible(p, false);
        g->getFrameImage();
        g->updateFrame();
        quickSave(*g);
        const std::optional<Bytes> f = g->saveStore().read("save/savedata00.dat");
        const uint32_t w = 0xa0, h = 0x60;
        CHECK(f && f->size() == 0x36 + w * h * 4 + 0x76c44);
        if (f && f->size() == 0x36 + w * h * 4 + 0x76c44) {
            CHECK_EQ(readLE32(&(*f)[2]), 0x36 + w * h * 4);
            CHECK_EQ(readLE32(&(*f)[18]), w);
            CHECK_EQ(readLE32(&(*f)[22]), h);
            CHECK_EQ(stTexel(*f, w, h, 0, 0), 0xff102030u);
            CHECK_EQ(stTexel(*f, w, h, 0x8d, 0x4f), 0xff102030u);
            CHECK_EQ(stTexel(*f, w, h, 0x8e, 0), 0xff8e008eu);     // R x + y, G y, B x
            CHECK_EQ(stTexel(*f, w, h, 0, 0x50), 0xff505000u);
            CHECK_EQ(stTexel(*f, w, h, 0x9f, 0x5f), 0xfffe5f9fu);
            CHECK_EQ(readLE16(&(*f)[0x36 + w * h * 4 + 0x76c38]), 2031);
        }
        CHECK(!p.exists);
        CHECK(g->diagnostics().errors.empty());
    }
    // A 32-bit BMP without alpha (X8R8G8B8, its X bytes 0): the capture inside 0x8e x 0x50 (testStop2_textlayers
    // checks the X bytes past it).
    {
        auto g = stGame({{"fgimage/zx.bmp", madeUpBmp(0x10, 0x8, 32, true)}});
        Layer& p = g->choice.layers[4].picture;
        createLayer(p, 0x20, 0x20);
        loadImageLayer(*g, p, "fgimage/zx.bmp", true);
        g->getFrameImage();
        g->updateFrame();
        quickSave(*g);
        const std::optional<Bytes> f = g->saveStore().read("save/savedata00.dat");
        CHECK(f && f->size() == 0x36 + 0x10 * 8 * 4 + 0x76c44);
        if (f && f->size() == 0x36 + 0x10 * 8 * 4 + 0x76c44) CHECK_EQ(stTexel(*f, 0x10, 8, 0xf, 7), 0xff102030u);
    }
    // Button 8's thumbnail in the slot (the hidden window's case): op 9c on slot 25 destroys it.
    {
        auto g = fnDllGame(gnNamed(0x9c, 25, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
        g->choice.layers[4].thumbnail = true;
        fnFrames(*g, 2);
        CHECK(!g->choice.layers[4].thumbnail);
        CHECK(g->choice.layers[4].picture.exists);
    }
}

// --- The interpreter byte view's second round (interp_bytes.hpp): the review's findings and the C stops modelled ---
void testStop2_interp() {
    auto has = [](const std::string& s, const char* what) { return s.find(what) != std::string::npos; };
    // Hiver offsets throughout (menu fields I+0x2144, the line's copy I+0x21f0, the window block I+0x2598, the layer
    // run I+0x273c, the text LOGFONT I+0x27c0).
    {
        auto g = fnGame(psHalt(), kBootSh);
        // The gap's four dwords (I+0x2134..0x2143), which every reset frees unless zero: zero, a zero store exact, any
        // other value B (the reset's free of it); read by code (op 9c cannot put a layer there).
        CHECK(interpByte(*g, 0x2134).known);
        CHECK(interpByte(*g, 0x2134).read);
        CHECK(interpStoreStop(*g, 0x2134, 0).empty());
        CHECK(has(interpStoreStop(*g, 0x2140, 1), "passes to free (B:"));
        // The script buffer's pointer I+0x21e0: four zeros leak the buffer, exact (only the loader frees it, unless
        // NULL); part of it, or a non-zero byte, B; the next load stores a new buffer.
        CHECK(has(interpStoreStop(*g, 0x21e0, 0), "(B:"));
        CHECK(has(interpStoreStop(*g, 0x21e0, 5), "(B:"));
        storeInterpBytes(*g, 0x21e0, {0, 0, 0, 0}, "the test");
        CHECK(g->interp().bufferNull);
        CHECK(interpByte(*g, 0x21e2).known);
        CHECK(interpStoreStop(*g, 0x21e1, 0).empty());
        g->loadScript("zc.s");
        CHECK(!g->interp().bufferNull);
        CHECK(has(interpByte(*g, 0x21e0).why, "(B:"));
        // A constant the reset stores again (I+0x2208) counts as stored (a stray layer's pointer over it would lose
        // that byte to the reset's zero).
        CHECK(interpByte(*g, 0x2208).stored);
        // The animated sprites' words (I+0x22b0..0x2327): the reset zeroes them, exact both ways.
        CHECK(interpByte(*g, 0x22b0).known);
        storeInterpBytes(*g, 0x22b0, {5, 0}, "the test");
        CHECK_EQ(g->anim.sprite[0].centreX, 5);
        setInterpByte(*g, 0x22c5, 0x80);  // sprite 0's centre y, high byte
        CHECK_EQ(g->anim.sprite[0].centreY, static_cast<int16_t>(-0x8000));
        // Late members: op 14's duration I+0x21f8, the cursor frame I+0x223c: B before the DLL's first store, exact
        // after (a part store too).
        CHECK(has(interpByte(*g, 0x21f8).why, "none has stored yet (B:"));
        CHECK(has(interpStoreStop(*g, 0x21f9, 1), "(B:"));
        g->scene.transitionDuration = 0x300;
        CHECK_EQ(interpByte(*g, 0x21f9).value, 3);
        setInterpByte(*g, 0x21f8, 0x20);
        CHECK_EQ(g->scene.transitionDuration, 0x320u);
        CHECK(has(interpByte(*g, 0x223c).why, "(B:"));
        g->text.cursorFrame = 0;
        setInterpByte(*g, 0x223c, 9);
        CHECK_EQ(g->text.cursorFrame, 9);
        // The window-shown byte I+0x2245 keeps 2: the draw shows the window (TEST: non-zero), the loops' hide / show
        // tests (CMP 1; TEST) take neither branch.
        setInterpByte(*g, 0x2245, 2);
        CHECK_EQ(g->interp().windowShown, 2);
    }
    // The timeGetTime fields (late.hpp Stamp), the shake's start I+0x25a8: the constructor's zero (known); a stamp of
    // the code's (B to read: the PC's clock); an overrun's bytes kept (exact), which a reader subtracting the field
    // from timeGetTime stops at (B); the code's next stamp replaces them.
    {
        auto g = fnGame(psHalt(), kBootSh);
        CHECK(interpByte(*g, 0x25a8).known);
        CHECK_EQ(readInterpDword(*g, 0x25a8, "the test"), 0u);
        g->scene.shakeStart = g->now();
        CHECK(has(interpByte(*g, 0x25a9).why, "a timeGetTime value (B:"));
        CHECK_EQ(stampTime(*g, g->scene.shakeStart, "the test"), g->now());
        storeInterpBytes(*g, 0x25a8, {1, 2, 3, 4}, "the test");
        CHECK_EQ(readInterpDword(*g, 0x25a8, "the test"), 0x04030201u);
        CHECK(throws([&] { stampTime(*g, g->scene.shakeStart, "the test"); }));
        g->scene.shakeStart = g->now();
        CHECK(g->scene.shakeStart.timed());
        // A field no store has reached (op 35's start time I+0x500): the heap's (B), part of it stored kept.
        CHECK(has(interpByte(*g, 0x500).why, "which no store has reached yet (B:"));
        setInterpByte(*g, 0x501, 7);
        CHECK_EQ(interpByte(*g, 0x501).value, 7);
        CHECK(throws([&] { stampTime(*g, g->text.iconStart, "the test"); }));
    }
    // Op 1d's length store onto the pc dword (count 0xa4: I+0x21e8) is the opcode's: the step loop stores its return
    // over it, exact.
    {
        auto g = gnRun(fnLengthAt(0xa4));
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->state(), states::Halt);
    }
    // The current line I+0x524: B before op 00, a restore or a snapshot has filled it; then every byte exact, the
    // bytes after its NUL kept (TextState::lineTail), saved and restored with it, and copied by the snapshot.
    {
        auto g = sdGame(Volume::Hiver);
        CHECK(has(interpByte(*g, 0x524).why, "(B:"));
        CHECK(has(interpStoreStop(*g, 0x530, 1), "(B:"));
        g->text.setLine("zqrs");
        CHECK_EQ(interpByte(*g, 0x528).value, 0);
        CHECK_EQ(interpByte(*g, 0x5ff).value, 0);
        setInterpByte(*g, 0x526, 0);  // a zero in the line ends it there; "s" is kept past the NUL
        CHECK_EQ(g->text.currentLine, std::string("zq"));
        CHECK_EQ(interpByte(*g, 0x527).value, 's');
        setInterpByte(*g, 0x526, 'x');  // a byte over the NUL joins the bytes after it
        CHECK_EQ(g->text.currentLine, std::string("zqxs"));
        setInterpByte(*g, 0x52a, 'w');  // past the NUL (index 6): kept, not part of the line
        CHECK_EQ(g->text.currentLine, std::string("zqxs"));
        CHECK_EQ(interpByte(*g, 0x52a).value, 'w');
        // Saved and restored whole (the writer and the restore copy 0x100 bytes).
        const Bytes blob = serializeState(*g);
        auto h = sdGame(Volume::Hiver);
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK(h->text.lineKnown);
        CHECK_EQ(h->text.currentLine, std::string("zqxs"));
        CHECK_EQ(interpByte(*h, 0x52a).value, 'w');
        // The snapshot copies the 0x100 bytes; back to the previous choice copies them back.
        g->interp().choiceDepth = 0;
        g->choice.snapshot(*g);
        CHECK_EQ(g->choice.snapshots[0].currentLine, std::string("zqxs\0\0w", 7));
        // No NUL left: the line runs on to the speaker name's pointer, exact while NULL (a 0x100-byte line), B while
        // set.
        std::vector<uint8_t> full(0x100, 'a');
        storeInterpBytes(*g, 0x524, full, "the test");
        CHECK_EQ(g->text.currentLine.size(), size_t{0x100});
        g->text.setLine("zq");
        g->text.name = std::string("zn");
        CHECK(throws([&] { storeInterpBytes(*g, 0x524, full, "the test"); }));
        CHECK_EQ(g->text.currentLine, std::string("zq"));
        // Op 00's memset clears the bytes after the line.
        g->text.setLine("zz");
        CHECK_EQ(interpByte(*g, 0x52a).value, 0);
    }
    // The line's heap copy I+0x21f0 zeroed while it holds a line: the copy leaks and the loops read through NULL (the
    // ADV loop's sub-state 0 reads [0], sh 10028ea0): an access violation, the game ends (A).
    {
        Bytes s = textOp("zqzq", true);
        psAdd(s, psHalt());
        auto g = textGame(s, kTextSh);
        g->setConfigByte(4, 0);
        g->startScript("t.s");
        g->interp().fastForward = 0;
        g->text.windowType = 0;
        for (int i = 0; i < 4 && g->state() != states::Text; ++i) g->updateFrame();
        CHECK_EQ(g->state(), states::Text);
        CHECK(g->text.hasText);
        storeInterpBytes(*g, 0x21f0, {0, 0, 0, 0}, "the test");
        CHECK(!g->text.hasText);
        g->text.sub = 0;
        g->updateFrame();
        CHECK(g->crashed());
    }
    // The layer run I+0x273c (A - 8): a dword reads NULL while its slot holds nothing, B (a heap address) while it
    // holds a layer; zeros over all of it drop the pointer (the layer left allocated), anything else B.
    {
        auto g = fnGame(psHalt(), kBootSh);
        CHECK(interpByte(*g, 0x2744).known);  // slot 0
        createLayer(g->scene.slots[0], 4, 4);
        CHECK(has(interpByte(*g, 0x2745).why, "slot 0's layer pointer in the layer run (B:"));
        CHECK(has(interpStoreStop(*g, 0x2744, 0), "(B:"));
        storeInterpBytes(*g, 0x2744, {0, 0, 0, 0}, "the test");
        CHECK(!g->scene.slots[0].exists);
        CHECK(interpByte(*g, 0x2744).known);
        // Slot 27 (the sprite sheet, I+0x27b0).
        createLayer(g->scene.sheet, 4, 4);
        CHECK(runSlotHolds(*g, 27));
        clearRunSlot(*g, 27);
        CHECK(!g->scene.sheet.exists);
        CHECK(!runSlotHolds(*g, 27));
    }
    // A menu of seven or eight options: their layers go into the sprite sheet's and the flash layer's dwords
    // (ChoiceState::layers[6] / [7]), the pictures there left allocated; the sprite and flash draws then draw the
    // font layer and store their alpha in it; op 9c / op 83 / a zero store take it out. Option 7's rectangle is
    // I+0x21dc..0x21eb (unnamed bytes, the script buffer's pointer, read as zero once an overrun zeroed it, then the
    // base and pc pointers: its left and top only are read), option 8's from the pc pointer on (its top the resume
    // pointer: B, a heap address), read after the layer's store.
    {
        for (const uint8_t count : {7, 8}) {
            auto g = fnGame(fnMenu(count));
            createLayer(g->scene.sheet, 4, 4);
            createLayer(g->scene.flash, 4, 4);
            fnFrames(*g, 7);
            for (uint32_t k = 0; k < 36; ++k) setChoiceMenuByte(*g, 0x21bc + k, 0);  // options 5..7's rectangles
            storeInterpBytes(*g, 0x21e0, {0, 0, 0, 0}, "the test");
            g->updateFrame();
            // (Then the texts' loop stops at option 5's, I+0x1d2f, a byte no store has reached (B); option 8's
            // rectangle at the resume pointer I+0x21ec first.)
            if (count == 7) CHECK(hasError(*g, "a read of I+0x1d2f, a byte between the interpreter's fields"));
            else CHECK(hasError(*g, "reads I+0x21ec is the script buffer's, base, pc or resume pointer (B:"));
            ChoiceOptionLayer& l = g->choice.layers[count - 1];
            CHECK(l.layer != nullptr);
            CHECK(!(count == 7 ? g->scene.sheet : g->scene.flash).exists);
            CHECK(runSlotHolds(*g, count == 7 ? 27 : 28));
            l.visible = true;
            drawRunXYWHAlpha(*g, count == 7 ? 27 : 28, 0, 0, 4, 4, 0, 0, 4, 4, 0x140);
            CHECK_EQ(l.alpha, 0x40);
            clearRunSlot(*g, count == 7 ? 27 : 28);
            CHECK(l.layer == nullptr);
            CHECK_EQ(l.alpha, 0xff);
        }
    }
    // Op 9c on slot 27 over the seventh option's font layer: the font layer destroyed, the picture made there.
    {
        Bytes o = fnMenu(7);
        o.resize(o.size() - 4);  // (op 5a off: op 9c after the menu)
        auto g = fnGame(o);
        fnFrames(*g, 7);
        for (uint32_t k = 0; k < 32; ++k) setChoiceMenuByte(*g, 0x21bc + k, 0);
        g->updateFrame();
        CHECK(g->choice.layers[6].layer != nullptr);
        auto h = fnDllGame(gnNamed(0x9c, 27, "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
        h->choice.layers[6].layer = makeTextLayer(*h, 4, 4, LogFont::Text);
        fnFrames(*h, 2);
        CHECK(h->choice.layers[6].layer == nullptr);
        CHECK(h->scene.sheet.exists);
    }
    // I's text LOGFONT (I+0x27c0): a layer made with it takes the height and face as the bytes hold them once an
    // overrun stored there; a non-zero lfItalic, or a face with no NUL in its 32 WCHARs, B.
    {
        auto g = fnGame(psHalt(), kBootSh);
        FontRequest base;
        base.height = -26;
        base.face = "zbase";
        CHECK_EQ(interpLogFont(*g, 0, base).face, std::string("zbase"));
        storeInterpBytes(*g, 0x27c0, {0xe0, 0xff, 0xff, 0xff}, "the test");
        storeInterpBytes(*g, 0x27dc, {'Z', 0, 'q', 0, 0, 0}, "the test");
        const FontRequest r = interpLogFont(*g, 0, base);
        CHECK_EQ(r.height, -32);
        CHECK_EQ(r.face, std::string("Zq"));
        CHECK_EQ(interpLogFont(*g, 1, base).face, std::string("zbase"));  // the page LOGFONT untouched
        setInterpByte(*g, 0x27d4, 1);
        CHECK(throws([&] { interpLogFont(*g, 0, base); }));
        setInterpByte(*g, 0x27d4, 0);
        storeInterpBytes(*g, 0x27dc, std::vector<uint8_t>(0x40, 'a'), "the test");
        CHECK(throws([&] { interpLogFont(*g, 0, base); }));
    }
    // A stray layer's pointer the DLL's own code stores over (Hiver slot -107, I+0x2598: the BGM-on byte): part of it,
    // then op 9c again on that slot: B (part of the old address left); all of it (slot -4, the mode indicator's start
    // I+0x2734, which only buttons 4 / 5 stamp): the layer left allocated, the dword the code's.
    {
        Bytes o = gnNamed(0x9c, static_cast<uint8_t>(-107), "ZQcg_A.BMP");
        psAdd(o, gnNamed(0x9c, static_cast<uint8_t>(-107), "ZQcg_A.BMP"));
        auto h = fnDllGame(o, extrasPe(Volume::Hiver));
        h->sound.bgmOn = 0;
        h->sound.seOn = 0;
        storeInterpBytes(*h, 0x259a, {0, 0}, "the test");
        h->updateFrame();
        CHECK_EQ(h->scene.strayLayers.size(), size_t{1});
        h->sound.bgmOn = 1;
        fnFrames(*h, 2);
        CHECK(hasError(*h, "the DLL's own code has stored over part of the pointer of the layer op 9c made at "
                           "I+0x2598, which then holds part of that heap address (B:"));
        auto m = fnDllGame(gnNamed(0x9c, static_cast<uint8_t>(-4), "ZQcg_A.BMP"), extrasPe(Volume::Hiver));
        storeInterpBytes(*m, 0x2734, {0, 0, 0, 0}, "the test");
        m->updateFrame();
        CHECK(m->diagnostics().errors.empty());
        CHECK_EQ(m->scene.strayLayers.size(), size_t{1});
        m->text.modeIndicatorStart = m->now();
        CHECK_EQ(strayOverwritten(*m, 0x2734), 0xf);
        CHECK(has(interpByte(*m, 0x2734).why, "a timeGetTime value (B:"));
        // The reset's zero over a constant it stores again (I+0x2208) under a stray's pointer.
        auto r = fnGame(psHalt(), kBootSh);
        r->scene.strayLayers[0x2208];
        recordStray(*r, 0x2208);
        CHECK_EQ(strayOverwritten(*r, 0x2208), 0);
        r->resetInterpreter();
        CHECK_EQ(strayOverwritten(*r, 0x2208) & 1, 1);
    }
}

void testStop2_state() {
    auto errorOf = [](auto f) -> std::string {
        try {
            f();
        } catch (const ProcessEnd& e) {
            return std::string("A ") + e.what();
        } catch (const nyan::Error& e) {
            return std::string("E ") + e.what();
        }
        return "";
    };
    auto has = [](const std::string& s, const char* what) { return s.find(what) != std::string::npos; };

    // Printemps' second boot after ending 1 reads S+0x1876 before any store: past S's first 0x1000 bytes, a fresh
    // page's 0 (settled), so the window mode is applied (testStop3_bools); the other games' bytes are settled too.
    {
        for (const uint32_t stamp : {kBootSp, kBootSe, kBootSa, kBootSh}) {
            auto h = bootWithConfig(stamp, {{0, 1}, {0xd2, 1}, {0x14c, 1}});
            CHECK(stateSettled(*h, stamp == kBootSp ? 0x1876 : stamp == kBootSe ? 0x1882 : 0x18ca));
        }
    }

    // The animator's time from a timer still holding the reset's zero (a phase byte a script stored, no restart): the
    // PC's timeGetTime minus 0 (B). After the animator's own timeGetTime store, Nyanroid's clock measures it (exact).
    {
        auto g = fnGame(psHalt());
        AnimatedSprite& a = g->anim.sprite[0];
        a.type = 0;
        a.active = 1;
        a.frameTime = 100;
        setStateByte(*g, 0x179c + 0x12f, 1);  // sprite 0's phase (S+0x18cb)
        CHECK_EQ(a.phase, 1);
        CHECK(!a.timerClock);
        const std::string e = errorOf([&] { g->anim.animate(*g, 0); });
        CHECK(has(e, "E ") && has(e, "the reset's zero"));
        a.restart(g->now());
        CHECK(errorOf([&] { g->anim.animate(*g, 0); }).empty());
    }

    // A name block byte outside S: S + base + at wrapping at 2^32. No-access wherever S sits: A; else B.
    {
        auto g = fnGame(psHalt());
        const std::string r = errorOf([&] { (void)nameByte(*g, 0x7ffeff00u); });  // S + 0x8002182c
        CHECK(has(r, "A ") && has(r, "8002182c"));
        const std::string w = errorOf([&] { setNameByte(*g, 0x7ffeff00u, 1); });
        CHECK(has(w, "A ") && has(w, "8002182c"));
        const uint32_t end = dllLayout(Volume::Hiver).stateSize - nameBlock(Volume::Hiver).base;
        const std::string p = errorOf([&] { (void)nameByte(*g, end); });  // S's first byte past its end
        CHECK(has(p, "E ") && has(p, "past the end"));
        const std::string b = errorOf([&] { (void)nameByte(*g, static_cast<uint32_t>(-0x40000)); });
        CHECK(has(b, "E ") && has(b, "before the start"));
        // A name store running past S: B at its first byte past S, nothing stored.
        const std::string n = errorOf([&] { storeName(*g, int64_t{end} - 2, 0, "zzzz", "the test"); });
        CHECK(has(n, "E ") && has(n, "past the end"));
        CHECK_EQ(stateByte(*g, end + nameBlock(Volume::Hiver).base - 2), 0);
        // The load's voice name from a blob's backlog count of 0x800000: S + 0x8002182c (A, the game ends).
        auto s = sdGame(Volume::Hiver);
        s->setReturnState(states::Text);
        s->text.backlogCount = 0x800000;
        const Bytes blob = serializeState(*s);
        auto h = sdGame(Volume::Hiver);
        const std::string l = errorOf([&] { restoreSave(*h, blob, LoadPath::Quick); });
        CHECK(has(l, "A ") && has(l, "8002182c"));
    }

    // The choice snapshot at a slot outside 0..63, every store at its table's entry for the slot through S's view.
    {
        // Slot -7 (Hiver): all inside S. The backlog's text column copied onto itself 0x47c8 bytes up (S+0x60f4 =
        // S+0x192c + 0x47c8) smears line 0's first byte along, then into the name column; the name column lands in
        // snapshot 57's text column, op b8's byte in snapshot 63's speaker name, the id in the targets' last bytes;
        // the background name in G's tables (S+0x42134); the resume at S+0x42398, which the slot names' store after
        // it (S+0x421b4..) covers: name 3's byte 0x64 is what stays; the named slot 0's mark 0xff, rectangle 0's x at
        // S+0xc75fdc.
        auto g = fnGame(psHalt());
        g->interp().choiceDepth = 0xf9;
        g->interp().resume = 0x11223344;
        g->interp().byteB8 = 0x5d;
        g->choice.id = 0x33;
        g->text.backlog[0].text = "Q";
        g->text.backlog[0].name = "N";
        g->scene.slotName[0] = "zq.bmp";
        g->scene.rect[0].x = 0x4e;
        g->scene.background = "zbg";
        g->scene.slotName[3] = std::string(0x64, 'x') + "y";
        CHECK(errorOf([&] { g->choice.snapshot(*g); }).empty());
        CHECK_EQ(g->scene.tables[0x42134 - 0x323ac], 'z');
        CHECK_EQ(stateByte(*g, 0x42398), 'y');
        CHECK_EQ(stateByte(*g, 0x42399), 0);
        CHECK_EQ(stateByte(*g, 0x192c + 0x4700 + 0xc8), 'Q');
        CHECK_EQ(stateByte(*g, 0x192c + 0x8f00 + 0x90), 'Q');
        CHECK_EQ(stateByte(*g, 0x192c + 0xd700 + 0x58), 'Q');
        CHECK_EQ(stateByte(*g, 0x1192c + 0x1f00 + 0x20), 'Q');
        CHECK_EQ(g->choice.snapshots[57].backlog[0].text.substr(0, 1), std::string("N"));
        CHECK_EQ(stateByte(*g, 0x75f74 - 7), 0x33);
        CHECK_EQ(stateByte(*g, 0xc87b74 - 7), 0x5d);
        CHECK_EQ(g->scene.snapshotMark[0], 0xff);
        CHECK_EQ(stateByte(*g, 0xc760f4 - 7 * 0x28), 0x4e);
        // Slot 64: its stores land in the next tables (the resume in snapshot 0's background name) up to op b8's
        // byte, S+0xc87bb4: past S (B).
        auto h = fnGame(psHalt());
        h->interp().choiceDepth = 64;
        h->interp().resume = 0x11223344;
        const std::string e = errorOf([&] { h->choice.snapshot(*h); });
        CHECK(has(e, "E ") && has(e, "past the end") && has(e, "c87bb4"));
        CHECK_EQ(stateByte(*h, 0x424b4), 0x44);
        // Slot -8: the backlog's first byte lies 0x9f0c before S (B).
        auto k = fnGame(psHalt());
        k->interp().choiceDepth = 0xf8;
        const std::string b = errorOf([&] { k->choice.snapshot(*k); });
        CHECK(has(b, "E ") && has(b, "before the start") && has(b, "9f0c"));
        // Ete and Automne: slot 64 meets the end of S at op b8's byte too (se S+0xc87aec, sa S+0xc87b34).
        for (const uint32_t stamp : {kBootSe, kBootSa}) {
            auto f = fnGame(psHalt(), stamp);
            f->interp().choiceDepth = 64;
            const std::string x = errorOf([&] { f->choice.snapshot(*f); });
            CHECK(has(x, "E ") && has(x, stamp == kBootSe ? "c87aec" : "c87b34"));
        }
        // Back to the previous choice from depth 65: slot 64's op b8 byte, past S (B).
        auto m = fnGame(psHalt());
        m->interp().choiceDepth = 65;
        const std::string r = errorOf([&] { m->choice.backToPreviousChoice(*m); });
        CHECK(has(r, "E ") && has(r, "op b8's byte of slot 64"));
    }

    // Printemps' save writer copies the ninth rectangle array S+0x1720.. (blob 0x137c): a fresh page's zeros before a
    // load (settled, INFERRED: testStop3_bools); after a restore the blob's bytes, written back exactly.
    {
        auto g = sdGame(Volume::Printemps);
        CHECK(stateSettled(*g, 0x1720));
        CHECK_EQ(stateByte(*g, 0x1720), 0);
        Bytes blob = serializeState(*g);
        for (size_t i = 0; i < 0x28; ++i) CHECK_EQ(blob[0x137c + i], 0);
        for (size_t i = 0; i < 0x28; ++i) blob[0x137c + i] = static_cast<uint8_t>(0x11 + i);
        auto h = sdGame(Volume::Printemps);
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK_EQ(stateByte(*h, 0x1720), 0x11);
        CHECK_EQ(h->scene.snapshotMark[0], 0x14131211);
        const Bytes again = serializeState(*h);
        for (size_t i = 0; i < 0x28; ++i) CHECK_EQ(again[0x137c + i], static_cast<uint8_t>(0x11 + i));
    }

    // Game::var takes a uint8_t: always one of the 256 (no other index reaches it).
    {
        auto g = fnGame(psHalt());
        g->var(255) = 7;
        CHECK_EQ(g->readVar(255), 7);
        const Game& c = *g;
        CHECK_EQ(c.var(255), 7);
    }
}

void testStop2_data() {
    auto errorOf = [](auto f) -> std::string {
        try {
            f();
        } catch (const ProcessEnd& e) {
            return std::string("A ") + e.what();
        } catch (const nyan::Error& e) {
            return std::string("E ") + e.what();
        }
        return "none";
    };
    auto has = [](const std::string& s, const char* part) { return s.find(part) != std::string::npos; };
    const Bytes halt = {0x5a, 0x04, 0, 0};
    // Hiver's config block starts at 0x1007afb8: a .data byte through its unbounded index.
    auto hv = [](uint32_t va) { return static_cast<size_t>(va - 0x1007afb8u); };
    auto running = [&](uint32_t stamp) {
        auto g = std::make_unique<Game>(madeUpGame({{"a.s", halt}}, stamp));
        g->startScript("a.s");
        g->updateFrame();
        return g;
    };

    // The state block's and the interpreter's pointers (heap addresses): a byte 3 from 0x80 up (0xff: a sum past 2^32
    // wraps into the first 64 KiB) leaves every address their first read can reach no-access: A at the store; 0x7f,
    // or a low byte, B.
    {
        auto g = running(kHvStamp);
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b49f), 0x80); }), "A "));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4f7), 0xff); }), "no-access wherever it lies"));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4f7), 0x7f); }), "0x7f??????"));
        const std::string low = errorOf([&] { g->setConfigByte(hv(0x10b2b49c), 1); });
        CHECK(has(low, "E ") && has(low, "the store makes it 0x??????01") && has(low, "(B:"));
        CHECK(!g->globals.shadow(0x10b2b49c).has_value());  // stopped: not landed
    }
    // The frame layer's pointer: the store lands and reads back; the next frame's draw reads through it (A).
    {
        auto g = running(kHvStamp);
        g->setConfigByte(hv(0x10b2b4a7), 0x90);
        CHECK_EQ(g->configByte(hv(0x10b2b4a7)), 0x90);
        CHECK(has(errorOf([&] { g->configByte(hv(0x10b2b4a6)); }), "(B:"));  // its other bytes: the heap's
        CHECK(!g->crashed());
        g->updateFrame();
        CHECK(g->crashed());
        CHECK(has(g->diagnostics().crash, "the frame draw's DrawLayer"));
    }
    // The quit dialog's layer: UpdateFrame's SetVisible reads [p + 0x3c] every frame; a low byte is B there.
    {
        auto g = running(kHvStamp);
        g->setConfigByte(hv(0x10b2b4a8), 5);
        g->updateFrame();
        CHECK(!g->crashed());
        CHECK_EQ(g->state(), states::Halt);
        CHECK(has(g->diagnostics().errors.back(), "UpdateFrame's SetVisible call through it"));
    }
    // Set to 0 in all four bytes: the `!= 0` test skips the SetVisible; Terminate's DestroyLayer reads [0 + 4] (A) when
    // the game ends.
    {
        auto g = running(kHvStamp);
        for (uint32_t k = 0; k < 4; ++k) g->setConfigByte(hv(0x10b2b4a8 + k), 0);
        g->updateFrame();
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        g->quit();
        g->updateFrame();
        CHECK(g->crashed());
        CHECK(has(g->diagnostics().crash, "Terminate's DestroyLayer"));
    }
    // The cached facet and __piob (Hiver's past op 60's last entry): B at the store.
    {
        auto g = running(kHvStamp);
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b550), 1); }), "facet table"));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b560), 1); }), "_flsall"));
    }
    // Hiver's ___libm_error_support pair and SSE2 flag past op 60's last entry, as the older three's: the flag lands,
    // and a math error then calls through the encoded pointer (B); the SSE2 flag zeroed is the x87 path (C).
    {
        auto g = running(kHvStamp);
        CHECK_EQ(errorOf([&] { libmErrorSupport(*g, "test"); }), std::string("none"));
        g->setConfigByte(hv(0x10b2b554), 3);
        CHECK_EQ(g->configByte(hv(0x10b2b554)), 3);
        CHECK(has(errorOf([&] { libmErrorSupport(*g, "test"); }), "DecodePointer(0x10b2b558)"));
        g->setConfigByte(hv(0x10b2b55d), 4);  // the flag stays non-zero: lands
        CHECK_EQ(g->configByte(hv(0x10b2b55d)), 4);
        g->setConfigByte(hv(0x10b2b55d), 0);
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b55c), 0); }), "x87 path"));
    }
    // The exit request kept as its byte: 2 lands, opens the dialog (the readers test != 0) and reads back 2; the DLL's
    // own store of 0 replaces it.
    {
        auto g = running(kHvStamp);
        g->setConfigByte(hv(0x10b2b4a1), 2);
        CHECK(g->exitRequested());
        CHECK_EQ(g->configByte(hv(0x10b2b4a1)), 2);
        g->setExitRequested(false);
        CHECK_EQ(g->configByte(hv(0x10b2b4a1)), 0);
        g->requestExit();
        CHECK_EQ(g->configByte(hv(0x10b2b4a1)), 1);
    }
    // The stack cookie: whether the byte differs from the OS-drawn cookie decides the dispatcher's return (B).
    {
        auto g = running(kHvStamp);
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10077c6b), 0); }), "__report_gsfailure"));
        CHECK(has(errorOf([&] { g->configByte(hv(0x10077c68)); }), "static runtime's state"));
        // Himorogi's delay-load slots: the next call goes where the loads put things (B); a byte 3 from 0x80 up
        // jumps to no-access memory at a call Nyanroid does not place (C); the module handle is the OS's (B).
        const std::string slot = errorOf([&] { g->setConfigByte(hv(0x1007a148), 1); });
        CHECK(has(slot, "delay-load import slot") && has(slot, "(B:"));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x1007a14b), 0x80); }), "(C:"));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x1007a14b), 0x7f); }), "(B:"));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x1007a1c3), 0x80); }), "module handle"));
    }
    // A screen object's pointer made 1 while its object does not exist: the exit pass's destructor reads [1 + 0x194]
    // (the title, state 1: A); state 0's pointer is freed by the pass itself (B: the heap's).
    {
        auto g = running(kHvStamp);
        g->setConfigByte(hv(0x10b2b50c), 1);
        CHECK_EQ(wildScreen(*g, 1), 1u);
        CHECK_EQ(g->configByte(hv(0x10b2b50c)), 1);
        g->updateFrame();
        CHECK(g->crashed());
        CHECK(has(g->diagnostics().crash, "exit pass's destructor at +0x194"));
        auto h = running(kHvStamp);
        h->setConfigByte(hv(0x10b2b4be), 0x10);  // state 0's: 0x00100000
        h->updateFrame();
        CHECK(!h->crashed());
        CHECK(has(h->diagnostics().errors.back(), "the pass frees it"));
    }
    // The state made 1 with that pointer 1: the frame draw's case reads byte [1 + 0x114] first (A); state 0x0d (no draw
    // case) its frame function's byte [p] (A).
    for (const uint8_t state : {uint8_t{1}, uint8_t{0x0d}}) {
        auto g = running(kHvStamp);
        g->setConfigByte(hv(state == 1 ? 0x10b2b50c : 0x10b2b498), 1);
        g->setState(state);
        g->updateFrame();
        CHECK(g->crashed());
        CHECK(has(g->diagnostics().crash, state == 1 ? "the frame draw's case" : "the state's frame function"));
    }
    // A state with a case in the DLL's switch that Nyanroid does not model (9, the notebook): C; one with no case
    // (0x2e, past the switch's bound 0x2d): the switch's default, the exit pass only.
    {
        auto g = running(kHvStamp);
        g->setState(9);
        g->updateFrame();
        CHECK(has(g->diagnostics().errors.back(), "has a case in Script.dll's state switch"));
        auto h = running(kHvStamp);
        const size_t before = h->diagnostics().errors.size();
        h->setState(0x2e);
        h->updateFrame();
        CHECK_EQ(h->diagnostics().errors.size(), before);
        CHECK_EQ(h->diagnostics().unhandledStates.count(0x2e), 1u);
    }
    // A null sound object pointer made non-null: the BGM's (read through by the frame's sound tail) 1 or 0xff00 is A,
    // 0x00010000 B; the voice's (read at its next op or screen call) Nyanroid's stop (C).
    {
        auto g = running(kHvStamp);
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4d0), 1); }), "A "));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4d1), 0xff); }), "the frame's sound tail"));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4d2), 1); }), "0x00010000, which the frame's sound tail"));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4e4), 1); }), "(C:"));
        CHECK_EQ(errorOf([&] { g->setConfigByte(hv(0x10b2b4e4), 0); }), std::string("none"));
        // A pointer to an object that exists (a heap address): byte 3 from 0x80 up is A for the BGM (the sound tail),
        // C for the voice (its next call); a lower byte B.
        g->sound.objects[SoundState::kBgm].exists = true;
        g->sound.objects[SoundState::kVoice].exists = true;
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4d3), 0x80); }), "A "));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4e7), 0x80); }), "(C:"));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b4d3), 0x10); }), "(B:"));
        // The backlog's object (state 0x0e) with the state elsewhere: its exit-pass destructor reads through it (A).
        g->backlogScreen.exists = true;
        CHECK(g->screenObjectExists(0x0e));
        CHECK(has(errorOf([&] { g->setConfigByte(hv(0x10b2b493), 0x80); }), "exit pass's destructor"));
    }
    // Printemps' teardown: with config + 0x155 set, FUN_1000b540 frees 0x104a7154 a store made non-zero (B), at
    // Terminate as the game ends.
    {
        auto g = running(kPrStamp);
        g->setConfigByte(0x155, 1);
        g->setConfigByte(static_cast<size_t>(0x104a7154u - 0x1006fd58u), 8);
        g->quit();
        g->updateFrame();
        bool freed = false;
        for (const std::string& e : g->diagnostics().errors) freed = freed || has(e, "FUN_1000b540 frees 0x104a7154");
        CHECK(freed);
    }
    // The game's constant tables (Hiver's config names at 0x10079340..): a store lands and Nyanroid's readers take it.
    // A relocated entry (a .reloc block over 0x10079344) a store changed: B at its read; an entry that held NULL made
    // 5: A at the string's read; made an address: B.
    {
        ConfigDll dll = hiverConfigDll();
        const size_t dir = 0x98 + 96 + 8 * 5;
        nyan::writeLE32(&dll.pe[dir], 0x7f800);
        nyan::writeLE32(&dll.pe[dir + 4], 12);
        nyan::writeLE32(dll.at(0x1007f800), 0x79000);
        nyan::writeLE32(dll.at(0x1007f804), 12);
        dll.at(0x1007f808)[0] = 0x44;
        dll.at(0x1007f808)[1] = 0x33;  // type 3 (HIGHLOW) at 0x344
        Game g(configGame(dll));
        CHECK_EQ(liveTableString(g, 0x10079344, "t"), std::string("zq-r1"));
        CHECK_EQ(liveTableString(g, 0x10079348, "t"), std::string("zq-r2"));
        CHECK(has(errorOf([&] { g.configByte(hv(0x10079344)); }), "relocated"));  // as data: the loader's
        g.setConfigByte(hv(0x10079344), 0x20);
        CHECK_EQ(g.configByte(hv(0x10079344)), 0x20);
        CHECK(has(errorOf([&] { liveTableString(g, 0x10079344, "t"); }), "follows where Script.dll was loaded"));
        CHECK_EQ(liveTableString(g, 0x10079340, "t"), std::string());  // entry 0: NULL
        g.setConfigByte(hv(0x10079340), 5);
        CHECK(has(errorOf([&] { liveTableString(g, 0x10079340, "t"); }), "A "));
        g.setConfigByte(hv(0x10079342), 0x06);
        CHECK(has(errorOf([&] { liveTableString(g, 0x10079340, "t"); }), "0x00060005 since a store"));
        // A table of numbers (not relocated): the stored bytes, as the DLL's code reads them.
        CHECK_EQ(liveImageDword(g, 0x10079400).value_or(1), 0u);
        for (uint32_t k = 0; k < 4; ++k) g.setConfigByte(hv(0x10079400 + k), static_cast<uint8_t>(0x11 * (k + 1)));
        CHECK_EQ(liveImageDword(g, 0x10079400).value_or(0), 0x44332211u);
        // A byte with no reference before the config block lands; the runtime's constants are the file's (stores: C).
        g.setConfigByte(hv(0x10077000), 9);
        CHECK_EQ(g.configByte(hv(0x10077000)), 9);
        CHECK_EQ(g.configByte(hv(0x10077aa8)), 0);
        CHECK(has(errorOf([&] { g.setConfigByte(hv(0x10077aa8), 1); }), "a constant the static runtime reads (C:"));
    }
    // The path buffer at E + 0x144 in all four: the shell's answer (B) until a store.
    for (const auto& [stamp, config, e] : {std::tuple{kPrStamp, 0x1006fd58u, 0x1008082cu},
                                           std::tuple{kEtStamp, 0x10073db8u, 0x1008488cu},
                                           std::tuple{kAuStamp, 0x10074e38u, 0x1008590cu}}) {
        auto g = running(stamp);
        const size_t at = e + 0x144 - config;
        CHECK(has(errorOf([&] { g->configByte(at); }), "Documents folder (B:"));
        g->setConfigByte(at, 0x41);
        CHECK_EQ(g->configByte(at), 0x41);
    }
}

// Op 72 (start) / op 73 (end) alone for one slot.
Bytes t2From(uint8_t slot, int x0, int y0, int p0, int a0, int loop, int repeat, int angle) {
    Bytes b = {0x72, 0x14, 0x00, slot};
    for (int v : {x0, y0, p0, p0, a0, loop, repeat, angle}) animPut16(b, v);
    return b;
}
Bytes t2To(uint8_t slot, uint8_t mode, int x1, int y1, int p1, uint32_t a1, uint32_t duration) {
    Bytes b = {0x73, 0x14, slot, mode};
    for (int v : {x1, y1, p1, p1}) animPut16(b, v);
    put32le(b, a1);
    put32le(b, duration);
    return b;
}
Bytes t2Cat(Bytes a, const Bytes& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
// Op bf / c0 with a list of slots.
Bytes t2List(uint8_t op, std::initializer_list<uint8_t> slots) {
    Bytes b = {op, 0x10, static_cast<uint8_t>(slots.size())};
    b.insert(b.end(), slots.begin(), slots.end());
    b.resize(16, 0);
    return b;
}
// The script run (an op a frame) until it halts (its own Halt, or the error and state 6).
std::unique_ptr<Game> t2Run(Bytes s, uint32_t stamp, const std::function<void(Game&)>& before = {}) {
    s.insert(s.end(), {0x5a, 0x04, 0x00, 0x00});
    auto g = animGame(s, stamp);
    if (before) before(*g);
    for (int i = 0; i < 8 && g->state() != states::Halt; ++i) animFrame(*g, 0);
    return g;
}
uint32_t t2I(Game& g, uint32_t off) { return readInterpDword(g, off, "test"); }
uint32_t t2S(Game& g, uint32_t sOff) { return nameDword(g, sOff - nameBlock(g.volume()).base); }

void testStop2_textlayers() {
    // Op 72 / 73 on slot 10 (Hiver; the extra picture's layer, I+0x276c): each array's entry 10 is the next array's
    // entry 0 (FUN_10020d90 / FUN_10020f90 index with no bound), the size from the extra layer; S's rectangles too.
    {
        auto g = t2Run(t2Cat(t2From(10, 11, 22, 50, 0x33, 1, 2, 3), t2To(10, 4, 5, 6, 200, 255, 100)), kBootSh,
                       [](Game& h) { createLayer(h.scene.extra, 0x40, 0x20); });
        CHECK(g->diagnostics().errors.empty());
        const SlotTween& t = g->anim.tween[0];
        CHECK_EQ(t.y0, 11);      // x0[10] = I+0x1ea4
        CHECK_EQ(t.w0, 22);      // y0[10]
        CHECK_EQ(t.h0, 0x20);    // w0[10]: 50 % of 0x40
        CHECK_EQ(t.a0, 0x10);    // h0[10]: 50 % of 0x20
        CHECK_EQ(t2I(*g, 0x1f44), 0x33u);  // a0[10]: the mode bytes 0..3
        CHECK_EQ(t.repeat, 1);   // loop[10]
        CHECK_EQ(g->scene.rect[0].sh, 0x40);           // S sw[10] = S+0x174c
        CHECK_EQ(t2S(*g, 0x1774), 0x20u);              // S sh[10]: the snapshot mark array's entry 0
        CHECK_EQ(t2I(*g, 0x1df8), 0x20u);              // half width[10]: the armed bytes 0..3
        CHECK_EQ(g->anim.tween[0].armed, 0x20);
        CHECK_EQ(t.angle, 2);    // repeat[10]
        CHECK_EQ(t.x0, 3);       // angle[10]
        CHECK_EQ(interpByte(*g, 0x1e02).value, 1);  // armed[10]: a byte between the arrays
        CHECK_EQ(interpByte(*g, 0x1f4e).value, 4);  // mode[10]
        CHECK_EQ(t.y1, 5);       // x1[10]
        CHECK_EQ(t.w1, 6);       // y1[10]
        CHECK_EQ(t.h1, 0x80);    // w1[10]: 200 % of 0x40
        CHECK_EQ(t.a1, 0x40);    // h1[10]
        CHECK_EQ(t.duration, 255);  // a1[10]
        CHECK_EQ(t.x, 100);      // duration[10]
        CHECK(g->scene.extra.exists);
    }
    // Slot -1 (the CG layer): x0[-1] is angle[9], w0[-1] y0[9], S sw[-1] source y[9].
    {
        auto g = t2Run(t2From(0xff, 7, 8, 100, 9, 0, 0, 0), kBootSh,
                       [](Game& h) { createLayer(h.scene.cgLayer, 0x30, 0x10); });
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->anim.tween[9].angle, 7);
        CHECK_EQ(g->anim.tween[9].y0, 0x30);
        CHECK_EQ(g->scene.rect[9].sy, 0x30);
        CHECK_EQ(g->scene.rect[9].sw, 0x10);
    }
    // Slot 18 (the message D3D9Font layer): its CreateLayer size, the layer kept; with a picture there instead, the
    // picture's size; with NULL, 0.
    {
        auto g = t2Run(t2From(18, 0, 0, 100, 0, 0, 0, 0), kBootSh);
        CHECK(g->diagnostics().errors.empty());
        CHECK(g->text.message != nullptr);
        if (g->text.message) {
            CHECK_EQ(runLayerSize(*g, 18, false), g->text.message->width());
            CHECK_EQ(g->anim.tween[8].h0, g->text.message->width());   // w0[18] = h0[8]
            CHECK_EQ(g->anim.tween[8].a0, g->text.message->height());  // h0[18] = a0[8]
        }
        g->text.message.reset();
        createLayer(g->text.messagePicture, 0x24, 0x12);
        CHECK_EQ(runLayerSize(*g, 18, false), 0x24);
        CHECK_EQ(runLayerSize(*g, 18, true), 0x12);
        g->text.messagePicture.reset();
        CHECK_EQ(runLayerSize(*g, 18, false), 0);
        // The quick save pair: the thumbnail 0x8e x 0x50; an option's font layer shown by +0x3c(1).
        g->choice.layers[4].thumbnail = true;
        CHECK_EQ(runLayerSize(*g, 25, false), 0x8e);
        CHECK_EQ(runLayerSize(*g, 25, true), 0x50);
        createLayer(g->choice.layers[1].picture, 0x10, 0x10);
        setLayerVisible(g->choice.layers[1].picture, false);
        showRunLayer(*g, 22);
        CHECK(g->choice.layers[1].picture.visible);
    }
    // Ete (arrays 4 lower, S's rectangles at S+0x15ec): slot 12 (the window frame).
    {
        auto g = t2Run(t2From(12, 11, 22, 100, 0, 0, 0, 0), kBootSe);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->anim.tween[2].y0, 11);
        CHECK_EQ(g->anim.tween[2].w0, 22);
        CHECK_EQ(t2I(*g, 0x1e78 + 4 * 12), 11u);
        CHECK_EQ(g->scene.rect[2].sh, runLayerSize(*g, 12, false));
    }
    // Printemps: op 72 on slot 10, then op 73 on slot 2 takes its size from op 72's slot (DAT_104a6f77).
    {
        auto g = t2Run(t2Cat(t2From(10, 11, 22, 100, 0, 0, 0, 0), t2To(2, 0, 1, 1, 50, 255, 100)), kBootSp,
                       [](Game& h) { createLayer(h.scene.extra, 0x40, 0x20); });
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->anim.tween[0].y0, 11);  // x0[10] = I+0x21b0
        CHECK_EQ(g->anim.tween[0].w0, 22);   // y0[10] = I+0x21d8, w0[0]
        CHECK_EQ(t2I(*g, 0x2200), 0x40u);   // w0[10] = I+0x2200, h0[0]: 100 % of 0x40
        CHECK_EQ(g->anim.tween[2].w1, 0x20);
        CHECK_EQ(g->anim.tween[2].h1, 0x10);
    }
    // bf (Hiver) under fast-forward on slot 12: the catch-up through the arrays (loop[12] = repeat[2], 0): armed[12]
    // (loop[0]'s low byte) and running[12] (elapsed[0]'s third byte) zeroed, last x[12] (last y[2]) = x1[12] (y1[2]),
    // last y[12] (I+0x1d9c) = y1[12] (w1[2]); the start pass then finds armed[12] zero.
    {
        auto g = t2Run(t2Cat(t2List(0xbf, {12}), Bytes{0xba, 0x04, 0x00, 0x00}), kBootSh, [](Game& h) {
            h.interp().fastForward = 1;
            h.anim.tween[0].loop = 0x7f00;
            h.anim.tween[0].elapsed = 0x00ff0000;
            h.anim.tween[2].y1 = 123;
            h.anim.tween[2].w1 = 45;
        });
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->anim.tween[0].loop, 0x7f00);
        CHECK_EQ(g->anim.tween[0].elapsed, 0);
        CHECK_EQ(g->scene.slotY[2], 123);
        CHECK_EQ(t2I(*g, 0x1d9c), 45u);
    }
    // bf's start on slot 12 (armed[12] = loop[0]'s low byte, set): running[12] = 1, the window frame shown, then
    // timeGetTime stored at I+0x2138 (B: the error and state 6).
    {
        auto g = t2Run(t2List(0xbf, {12}), kBootSh, [](Game& h) {
            h.anim.tween[0].loop = 1;
            ensureTextInterface(h);
            setLayerVisible(h.text.windowFrame, false);
        });
        CHECK_EQ(g->state(), states::Halt);
        CHECK_EQ(g->diagnostics().errors.size(), 1u);
        if (!g->diagnostics().errors.empty())
            CHECK(g->diagnostics().errors[0].find("I+0x2138") != std::string::npos);
        CHECK_EQ(g->anim.tween[0].elapsed, 0x10000);
        CHECK(g->text.windowFrame.visible);
    }
    // bf on slot 18 with op 9c's picture in the message layer's dword: +0x3c(1) shows it (Automne).
    {
        auto g = t2Run(t2List(0xbf, {18}), kBootSa, [](Game& h) {
            h.anim.tween[1].loop = 0x10000;  // armed[18] = I+0x1e0a
            ensureTextInterface(h);
            h.text.message.reset();
            createLayer(h.text.messagePicture, 0x20, 0x20);
            setLayerVisible(h.text.messagePicture, false);
        });
        CHECK_EQ(g->state(), states::Halt);
        CHECK(g->text.messagePicture.visible);
    }
    // c0 on slot 12, not running, end alpha 0 (a1[12] = duration[2]): the name buffer of slot 12 (the first 32
    // variables) cleared, the window frame destroyed, last x[12] (last y[2]) and last y[12] (I+0x1d9c) zeroed.
    {
        auto g = t2Run(t2List(0xc0, {12}), kBootSh, [](Game& h) {
            ensureTextInterface(h);
            for (uint32_t i = 0; i < 40; ++i) h.var(i) = static_cast<int32_t>(i + 1);
            h.scene.slotY[2] = 9;
        });
        const NameBlock& b = nameBlock(Volume::Hiver);
        CHECK_EQ(b.slots + 0x80 * 12, b.vars);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->var(0), 0);
        CHECK_EQ(g->var(31), 0);
        CHECK_EQ(g->var(32), 33);
        CHECK(!g->text.windowFrame.exists);
        CHECK_EQ(g->scene.slotY[2], 0);
        CHECK_EQ(t2I(*g, 0x1d9c), 0u);
    }
    // c0 on slot 10, running (running[10] = elapsed[0]'s low byte): disarmed, the end committed to S's rectangle
    // (x[10] = y[0] and on, y from y0[10] for mode 4), last x / y, the alpha (alpha[10] = start[0]), then the values
    // and the mode byte zeroed.
    {
        auto g = t2Run(t2List(0xc0, {10}), kBootSh, [](Game& h) {
            SlotTween* t = h.anim.tween.data();
            t[0].elapsed = 1;
            t[0].duration = 500;  // a1[10]
            t[0].y1 = 300;        // x1[10]
            t[0].armed = 0x10;    // half width[10]: the armed bytes 0..3
            t[0].w0 = 77;         // y0[10]
            t[0].w1 = 99;         // y1[10]
            t[0].h1 = 55;         // w1[10]
            t[0].a1 = 66;         // h1[10]
            t[0].repeat = t[0].angle = t[0].x0 = 5;
            setInterpByte(h, 0x1e02, 1);  // armed[10]
            setInterpByte(h, 0x1f4e, 4);  // mode[10]
        });
        CHECK_EQ(g->state(), states::Halt);
        CHECK(g->diagnostics().errors.empty());
        const SlotTween& t = g->anim.tween[0];
        CHECK_EQ(interpByte(*g, 0x1e02).value, 0);
        CHECK_EQ(t.start, 500u);  // alpha[10] = a1[10]
        CHECK_EQ(interpByte(*g, 0x1f4e).value, 0);  // mode[10]
        CHECK_EQ(t.elapsed, 0);
        CHECK_EQ(t.repeat, 0);
        CHECK_EQ(t.angle, 0);
        CHECK_EQ(t.x0, 0);
        const SlotRect& r = g->scene.rect[0];
        CHECK_EQ(r.y, 300 - 0x10);
        CHECK_EQ(r.w, 77);
        CHECK_EQ(r.h, 55);
        CHECK_EQ(r.sx, 66);
        CHECK_EQ(r.sy, 0);
        CHECK_EQ(r.sw, 0);
        CHECK_EQ(r.sh, 55);
        CHECK_EQ(t2S(*g, 0x1774), 66u);
        CHECK_EQ(g->scene.slotY[0], 300);  // last x[10]
        CHECK_EQ(t.w1, 0);                 // y1[10], zeroed last
        CHECK_EQ(t.w0, 0);                 // y0[10]
    }
    // c0 with list byte 0xff: the check reads running[255] / armed[255] (MOVZX: I+0x1e9d, x0[8]'s second byte, and
    // I+0x1ef7, h0[0]'s top byte), the finish runs on slot -1 (MOVSX, sh 10025079): a1[-1] = h1[9], 0, so slot -1's
    // name is cleared and the CG layer destroyed.
    {
        auto g = t2Run(t2List(0xc0, {0xff}), kBootSh, [](Game& h) {
            createLayer(h.scene.cgLayer, 0x10, 0x10);
            h.anim.tween[8].x0 = 0x7f00;      // running[255] set: the armed byte stays
            h.anim.tween[0].h0 = 0x01000000;  // armed[255]
        });
        CHECK(g->diagnostics().errors.empty());
        CHECK(!g->scene.cgLayer.exists);
        CHECK_EQ(g->anim.tween[0].h0, 0x01000000);
        auto h = t2Run(t2List(0xc0, {0xff}), kBootSh, [](Game& k) { k.anim.tween[0].h0 = 0x01000000; });
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->anim.tween[0].h0, 0);  // not running, armed: disarmed
    }
    // Past the run (slot 29; c0's 0x80 is slot -128): still B.
    {
        auto c = t2Run(t2List(0xc0, {0x80}), kBootSh);
        CHECK_EQ(c->diagnostics().errors.size(), 1u);

        auto g = t2Run(t2From(29, 0, 0, 100, 0, 0, 0, 0), kBootSh);
        CHECK_EQ(g->state(), states::Halt);
    }

    // LoadImageLayer with a .mpg / .avi name on a D3D9Layer: SetImage(path, 1) reads no picture: 0 x 0. The movie
    // layer (Movie.dll's) keeps its size.
    {
        auto g = stGame({{"fgimage/zz.mpg", Bytes(64, 0)}});
        Layer l;
        createLayer(l, 0x20, 0x20);
        loadImageLayer(*g, l, "fgimage/zz.mpg");
        CHECK_EQ(l.width, 0);
        CHECK_EQ(l.height, 0);
        CHECK(!l.loaded);
        createLayer(l, 0x20, 0x20);
        loadImageLayer(*g, l, "fgimage/zz.AVI");
        CHECK_EQ(l.width, 0);
        MiscLayer m;
        createLayer(m, 0x20, 0x20);
        loadMovieLayer(*g, m, "fgimage/zz.avi");
        CHECK_EQ(m.width, 0x20);
    }
    // The picture's file kept for op 9c's slot 25 only; the quick save reads its texels from it (the name no longer
    // opening changes nothing).
    {
        const Bytes bmp = madeUpBmp(0x10, 0x8, 24, true);
        auto g = stGame({{"fgimage/zw.bmp", bmp}});
        Layer& p = g->choice.layers[4].picture;
        createLayer(p, 0x20, 0x20);
        loadImageLayer(*g, p, "fgimage/zw.bmp", true);
        CHECK(p.file && *p.file == bmp);
        Layer q;
        createLayer(q, 0x20, 0x20);
        loadImageLayer(*g, q, "fgimage/zw.bmp");
        CHECK(!q.file);
        p.image = "fgimage/gone.bmp";
        quickSave(*g);
        const std::optional<Bytes> f = g->saveStore().read("save/savedata00.dat");
        CHECK(f && f->size() == 0x36 + 0x10 * 8 * 4 + 0x76c44);
        if (f && f->size() == 0x36 + 0x10 * 8 * 4 + 0x76c44) CHECK_EQ(stTexel(*f, 0x10, 8, 3, 2), 0xff050203u);
        CHECK(g->diagnostics().errors.empty());
    }
    // Op 9c keeps the file of slot 25's picture only.
    for (const uint8_t slot : {uint8_t{25}, uint8_t{3}}) {
        Bytes stored = gnNamed(0x9c, slot, "ZQcg_A.BMP");
        psAdd(stored, psHalt());
        for (auto& x : stored) x = static_cast<uint8_t>(~x);
        const Bytes bmp = madeUpBmp(0x10, 0x8, 24, true);
        auto files = std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
            {"script.iga", buildArchive({{"zc.s", stored}})},
            {"fgimage.iga", buildArchive({{"ZQcg_A.BMP", bmp}})},
            {"plugin/Script.dll", extrasPe(Volume::Hiver)}}));
        Game g(files);
        g.startScript("zc.s");
        fnFrames(g, 2);
        const Layer& l = slot == 25 ? g.choice.layers[4].picture : g.scene.slots[3];
        CHECK(l.exists && l.loaded);
        CHECK(slot == 25 ? l.file && *l.file == bmp : l.file == nullptr);
    }
    // A 32-bit BMP without alpha (X8R8G8B8): the saved X bytes are the file's, 0, past the capture's 0x8e x 0x50 too.
    {
        auto g = stGame({{"fgimage/zy.bmp", madeUpBmp(0x90, 0x58, 32, true)}});
        Layer& p = g->choice.layers[4].picture;
        createLayer(p, 0x20, 0x20);
        loadImageLayer(*g, p, "fgimage/zy.bmp", true);
        g->getFrameImage();
        g->updateFrame();
        quickSave(*g);
        const std::optional<Bytes> f = g->saveStore().read("save/savedata00.dat");
        const uint32_t w = 0x90, h = 0x58;
        CHECK(f && f->size() == 0x36 + w * h * 4 + 0x76c44);
        if (f && f->size() == 0x36 + w * h * 4 + 0x76c44) {
            CHECK_EQ(stTexel(*f, w, h, 0, 0), 0xff102030u);
            CHECK_EQ(stTexel(*f, w, h, 0x8e, 0), 0x008e008eu);
            CHECK_EQ(stTexel(*f, w, h, 0x8f, 0x57), 0x00e6578fu);
            CHECK_EQ(stTexel(*f, w, h, 0, 0x50), 0x00505000u);
        }
        CHECK(g->diagnostics().errors.empty());
    }
    // A picture that did not load (missing, or a .mpg name): the draw's NULL surface ends the process before the save
    // opens its file (A): the old savedata00.dat stays.
    for (const char* name : {"fgimage/none.bmp", "fgimage/zz.mpg"}) {
        auto g = stGame({{"fgimage/zz.mpg", Bytes(64, 0)}});
        const Bytes old(0x100, 0x5a);
        g->saveStore().write("save/savedata00.dat", old);
        Layer& p = g->choice.layers[4].picture;
        createLayer(p, 0x20, 0x20);
        loadImageLayer(*g, p, name, true);
        bool ended = false;
        try {
            quickSave(*g);
        } catch (const ProcessEnd&) {
            ended = true;
        }
        CHECK(ended);
        const std::optional<Bytes> f = g->saveStore().read("save/savedata00.dat");
        CHECK(f && *f == old);
    }
    // A picture D3DX reads and Nyanroid's decoder does not (a 16-bit BMP): C, Nyanroid's check, not a process end.
    {
        auto g = stGame({{"fgimage/zv.bmp", madeUpBmp(0x10, 0x8, 16, true)}});
        Layer& p = g->choice.layers[4].picture;
        createLayer(p, 0x20, 0x20);
        loadImageLayer(*g, p, "fgimage/zv.bmp", true);
        CHECK(p.loaded);
        bool c = false;
        try {
            quickSave(*g);
        } catch (const ProcessEnd&) {
        } catch (const nyan::Error& e) {
            c = std::string(e.what()).find("(C:") != std::string::npos;
        }
        CHECK(c);
    }

    // The frame layer: the latest GetFrameImage whose frame has ended. The quick save and the save screen draw it.
    {
        auto g = stGame({});
        std::vector<int> asked;
        g->setThumbnailSource([&](int c, int w, int h) {
            asked.push_back(c);
            auto p = std::make_shared<PixelImage>();
            p->width = w;
            p->height = h;
            p->argb.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0xff000000u | static_cast<uint32_t>(c));
            return std::shared_ptr<const PixelImage>(p);
        });
        CHECK_EQ(g->frameLayerCapture(), 0);
        const int first = g->getFrameImage();
        CHECK_EQ(g->frameLayerCapture(), 0);
        g->updateFrame();
        CHECK_EQ(g->frameLayerCapture(), first);
        g->updateFrame();
        CHECK_EQ(g->frameLayerCapture(), first);  // a frame that asks for none leaves it
        const int second = g->getFrameImage();
        g->choice.layers[4].thumbnail = true;
        quickSave(*g);  // in the asking frame: the frame layer still holds the first
        CHECK(!asked.empty() && asked.back() == first);
        g->updateFrame();
        CHECK_EQ(g->frameLayerCapture(), second);
        g->choice.layers[4].thumbnail = true;
        quickSave(*g);
        CHECK(!asked.empty() && asked.back() == second);
        const std::optional<Bytes> f = g->saveStore().read("save/savedata00.dat");
        CHECK(f && f->size() > 0x36 && readLE32(&(*f)[0x36]) == (0xff000000u | static_cast<uint32_t>(second)));
    }
    {
        auto gp = slGame(kBootSh);
        Game& g = *gp;
        std::vector<int> asked;
        g.setThumbnailSource([&](int c, int w, int h) {
            asked.push_back(c);
            auto p = std::make_shared<PixelImage>();
            p->width = w;
            p->height = h;
            p->argb.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0xff000000u);
            return std::shared_ptr<const PixelImage>(p);
        });
        g.setReturnState(states::Text);
        g.setState(states::Save);
        g.updateFrame();
        slStep(g, 0);
        const SaveLoadScreen& s = g.saveLoad.save;
        CHECK(s.capture != 0);
        CHECK_EQ(g.frameLayerCapture(), s.capture);
        CHECK(!asked.empty() && asked.back() == s.capture);
        CHECK(s.thumbnailPixels != nullptr);
    }
}

// ===== stop 3: the port of the overruns round onto the second interpreter round (interp_bytes.hpp) =====
// The ruby builder's and the window draw's dwords from I+0x1b0 on and an SE name longer than the names block land on
// the interpreter's fields through the byte view, which maps the whole interpreter. Made-up games and values.
void testStop3_port() {
    auto has = [](const std::string& s, const char* what) { return s.find(what) != std::string::npos; };
    auto errorOf = [](auto f) -> std::string {
        try {
            f();
        } catch (const nyan::Error& e) {
            return e.what();
        }
        return {};
    };
    // [0, names) mapped in all four games: the ruby LOGFONTs (-12, weight 400, charset 0x80, out precision 4), the
    // fields, and every dword a ruby layer's pointer reaches past the arrays (slots 60..255, I+0x1b0..0x4bf) holds a
    // byte its code reads later (B).
    for (const uint32_t stamp : {kBootSp, kBootSe, kBootSa, kBootSh}) {
        auto g = fnGame(psHalt(), stamp);
        const bool sp = stamp == kBootSp;
        const uint32_t names = sp ? 0x1cf : 0x1f7;
        int unmapped = 0;
        for (uint32_t off = 0; off < names; ++off) unmapped += has(interpByte(*g, off).why, "does not map") ? 1 : 0;
        CHECK_EQ(unmapped, 0);
        for (const uint32_t lf : {0x8u, 0x64u}) {
            CHECK_EQ(readInterpDword(*g, lf, "the test"), 0xfffffff4u);
            CHECK_EQ(readInterpDword(*g, lf + 4, "the test"), 0u);
            CHECK_EQ(readInterpDword(*g, lf + 16, "the test"), 0x190u);
            CHECK_EQ(interpByte(*g, lf + 23).value, 0x80);
            CHECK_EQ(interpByte(*g, lf + 24).value, 4);
        }
        int notB = 0;
        for (uint32_t off = 0x1b0; off <= 0x4bc; off += 4) notB += has(interpPointerStop(*g, off), "(B:") ? 0 : 1;
        CHECK_EQ(notB, 0);
        // The anchors and counters (exact; I+6 only the second '<' stores: B before, late.hpp).
        g->text.rubyAnchor2 = 0x1234;
        CHECK_EQ(interpByte(*g, 3).value, 0x12);
        CHECK(has(interpByte(*g, 6).why, "none has stored yet (B:"));
        g->text.rubyAnchor6 = 0x55;
        CHECK_EQ(interpByte(*g, 6).value, 0x55);
        // The replay byte, three heap bytes (B, then exact), the movie number.
        CHECK(has(interpByte(*g, 0x1b2).why, "(B: the heap's byte"));
        storeInterpBytes(*g, 0x1b0, {1, 2, 3, 4, 0x78, 0x56, 0, 0}, "the test");
        CHECK_EQ(g->interp().replay, 1);
        CHECK_EQ(interpByte(*g, 0x1b3).value, 4);
        CHECK_EQ(g->misc.movie.number, 0x5678);
        // State 4's pairs: B before any store (no constructor or reset stores them), exact after.
        const uint32_t pair = sp ? 0x1ba : 0x1e2;
        CHECK(!g->scene.pair[0].stored());
        CHECK(has(interpByte(*g, pair).why, "none has stored yet (B:"));
        CHECK(has(interpByte(*g, pair + 3).why, "none has stored yet (B:"));
        storeInterpBytes(*g, pair, {0x21, 0x22, 0x23}, "the test");
        CHECK(g->scene.pair[1].stored());
        CHECK_EQ(g->scene.pair[1], 0x22);
        CHECK_EQ(g->scene.pairPending[0], 0x23);
        CHECK(!g->scene.pairPending[1].stored());
        // op b8's / op 59's bytes, the click wait mode, op 16's colour, the window bytes.
        const uint32_t b8 = sp ? 0x1be : 0x1e6, colour = sp ? 0x1c4 : 0x1ec, win = sp ? 0x1c8 : 0x1f0;
        storeInterpBytes(*g, b8, {7, 8, 9}, "the test");
        CHECK_EQ(g->interp().byteB8, 7);
        CHECK_EQ(g->interp().byte59, 8);
        CHECK_EQ(sp ? g->text.clickWaitMode : interpByte(*g, 0x1e8).value, 9);
        storeInterpBytes(*g, colour, {0x11, 0x22, 0x33, 0}, "the test");
        CHECK_EQ(g->scene.colour, 0x332211u);
        storeInterpBytes(*g, win, {5, 1, 0}, "the test");
        CHECK_EQ(g->text.byte1f0, 5);
        CHECK_EQ(g->text.windowVisible, 1);
        CHECK_EQ(g->text.windowVisiblePending, 0);
        if (!sp) {
            // The sound percentages and ramps; the ramps' start times (timeGetTime, late.hpp Stamp): the heap's
            // bytes before the ops' stamp (B), an overrun's bytes kept (exact) and B to the ramp, which subtracts them
            // from timeGetTime; a byte only the constructor and the reset zero (I+0x1e8): a store holds until the
            // reset.
            storeInterpBytes(*g, 0x1bc, {50, 0, 0, 0, 3, 0, 0, 0}, "the test");
            CHECK_EQ(g->sound.bgmPercent, 50);
            CHECK_EQ(g->sound.bgmRampStart, 3);
            CHECK(has(interpByte(*g, 0x1c9).why, "(B:"));
            CHECK_EQ(interpStoreStop(*g, 0x1dc, 0), "");
            setInterpByte(*g, 0x1dc, 0x44);
            CHECK_EQ(interpByte(*g, 0x1dc).value, 0x44);
            CHECK_EQ(g->sound.seRampTime.overrunMask(), 1);
            CHECK(has(errorOf([&] { (void)stampTime(*g, g->sound.seRampTime, "the test"); }), "(B:"));
            setInterpByte(*g, 0x1e1, 1);
            CHECK_EQ(g->sound.bgmLoop, 1);
            CHECK_EQ(interpByte(*g, 0x1e8).value, 9);
            g->resetInterpreter();
            CHECK_EQ(interpByte(*g, 0x1e8).value, 0);
        }
    }
    // Hiver: the ruby slot arrays through the view (a number exact; a layer's pointer B, dropped by a whole zero
    // store), and where a layer's pointer could lie (interpPointerStop): B as soon as a byte is read later, C over
    // bytes no code reads later (a constant the reset zeroes, I+0x50a, which no ruby layer's dword reaches).
    {
        auto g = fnGame(psHalt(), kBootSh);
        storeInterpBytes(*g, 0x112, {0x34, 0x12}, "the test");
        CHECK_EQ(g->text.rubyWords[20].value, 0x12340000);
        CHECK_EQ(interpByte(*g, 0x113).value, 0x12);
        g->text.rubyWords[3].layer = makeTextLayer(*g, 12, 12, LogFont::RubyH);
        CHECK(has(interpByte(*g, 0xcc).why, "holds a ruby layer's heap address (B:"));
        CHECK(has(errorOf([&] { storeInterpBytes(*g, 0xcc, {0, 0}, "the test"); }), "which the store changes (B:"));
        CHECK(g->text.rubyWords[3].layer != nullptr);
        storeInterpBytes(*g, 0xcc, {0, 0, 0, 0}, "the test");
        CHECK(g->text.rubyWords[3].zero());
        CHECK(has(interpPointerStop(*g, 0x1f0), "I+0x1f1"));
        CHECK(has(interpPointerStop(*g, 0x1f0), "which its code reads later (B:"));
        CHECK(has(interpPointerStop(*g, 0x50a), "I+0x50a"));
        CHECK(has(interpPointerStop(*g, 0x50a), "whose bytes no code reads later (C:"));
        CHECK(has(interpPointerStop(*g, 0x28a6), "past the interpreter's block (B:"));
    }
    // The ruby faces: the constructor's wsprintfW of the DLL's string (Printemps' vertical one from .rdata,
    // 0x10064e1c; Hiver's two at 0x1006e2a8 / 0x100702f8).
    {
        auto face = [](Volume v, std::initializer_list<uint32_t> vas) {
            Bytes dll = extrasPe(v);
            for (const uint32_t va : vas) {
                const std::string s = "zqF";
                for (size_t i = 0; i <= s.size(); ++i) {
                    dll[0x400 + (va - 0x10001000) + 2 * i] = i < s.size() ? static_cast<uint8_t>(s[i]) : 0;
                    dll[0x400 + (va - 0x10001000) + 2 * i + 1] = 0;
                }
            }
            return fnDllGame(Bytes{}, dll);
        };
        auto p = face(Volume::Printemps, {0x10064e1c});
        CHECK_EQ(interpByte(*p, 0x80).value, 'z');
        CHECK_EQ(interpByte(*p, 0x84).value, 'F');
        CHECK(interpByte(*p, 0x87).known);
        CHECK_EQ(interpByte(*p, 0x87).value, 0);
        CHECK(has(interpByte(*p, 0x88).why, "past the vertical ruby LOGFONT's face name's NUL"));
        auto h = face(Volume::Hiver, {0x1006e2a8, 0x100702f8});
        for (const uint32_t f : {0x24u, 0x80u}) {
            CHECK_EQ(interpByte(*h, f + 2).value, 'q');
            CHECK_EQ(interpByte(*h, f + 3).value, 0);
        }
    }

    // One ruby typed in at slot `count` (I+5 set before it) in a made-up line; `prep` before the ruby is built.
    auto ruby = [](uint32_t stamp, uint8_t count, uint8_t shown, auto prep) {
        Bytes s = textOp("abcdefgh<ij<cd>z", stamp == kTextSh);
        s.insert(s.end(), kEndFast.begin(), kEndFast.end());
        auto g = textGame(s, stamp);
        g->setConfigByte(4, 0);
        g->text.windowVisible = shown;
        g->startScript("t.s");
        runFrames(*g, 3);
        g->text.rubyCount = count;
        prep(*g);
        runFrames(*g, 120);
        return g;
    };
    auto none = [](Game&) {};
    auto dword = [](const RubyLayer& r, bool y) { return static_cast<uint32_t>(y ? r.y : r.x); };
    // Automne slot 24: its position lands on the SE percentage and the SE ramp's start (exact), and the window draws
    // it there.
    uint32_t rx = 0, ry = 0;
    {
        auto g = ruby(kTextSa, 24, 1, none);
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->text.rubies.size(), 1u);
        if (!g->text.rubies.empty()) {
            const RubyLayer& r = g->text.rubies[0];
            CHECK_EQ(r.slot, 24);
            CHECK_EQ(static_cast<uint32_t>(g->sound.sePercent), dword(r, false));
            CHECK_EQ(static_cast<uint32_t>(g->sound.seRampStart), dword(r, true));
            CHECK_EQ(readInterpDword(*g, 0x1d0, "the test"), dword(r, false));
            rx = dword(r, false);
            ry = dword(r, true);
        }
        CHECK(rx != 0);
    }
    // Ete slot 22 (the BGM ramp's start and target), Hiver slot 26 (the SE ramp's mode, the BGM loop flag, state 4's
    // pairs, op b8's and op 59's bytes), Printemps slot 21 (I+0x1b8.., its pairs from I+0x1ba): exact.
    {
        auto e = ruby(kBootSe, 22, 1, none);
        CHECK(e->diagnostics().errors.empty());
        CHECK_EQ(static_cast<uint32_t>(e->sound.bgmRampStart), rx);
        CHECK_EQ(static_cast<uint32_t>(e->sound.bgmRampTarget), ry);
        auto h = ruby(kTextSh, 26, 1, none);
        CHECK(h->diagnostics().errors.empty());
        CHECK_EQ(h->text.rubies.size(), 1u);
        if (!h->text.rubies.empty()) {
            const RubyLayer& r = h->text.rubies[0];
            CHECK_EQ(readInterpDword(*h, 0x1e0, "the test"), dword(r, false));
            CHECK_EQ(readInterpDword(*h, 0x1e4, "the test"), dword(r, true));
            CHECK_EQ(h->sound.seRampMode, static_cast<uint8_t>(dword(r, false)));
            CHECK(h->scene.pair[0].stored());
            CHECK_EQ(h->scene.pair[0], static_cast<uint8_t>(dword(r, false) >> 16));
            CHECK_EQ(h->interp().byteB8, static_cast<uint8_t>(dword(r, true) >> 16));
        }
        auto p = ruby(kBootSp, 21, 1, none);
        CHECK(p->diagnostics().errors.empty());
        CHECK_EQ(p->text.rubies.size(), 1u);
        if (!p->text.rubies.empty()) {
            const RubyLayer& r = p->text.rubies[0];
            CHECK_EQ(p->scene.byte1b8, static_cast<uint8_t>(dword(r, false)));
            CHECK(p->scene.pair[1].stored());
            CHECK_EQ(p->scene.pair[1], static_cast<uint8_t>(dword(r, false) >> 24));
            CHECK_EQ(p->scene.pairPending[0], static_cast<uint8_t>(dword(r, true)));
            CHECK_EQ(p->interp().byte59, static_cast<uint8_t>(dword(r, true) >> 24));
        }
    }
    // Automne slot 23: its x lands on the BGM ramp's start time (timeGetTime): the bytes kept (late.hpp Stamp), exact;
    // the ramp, were its mode set, would subtract them from timeGetTime (B).
    {
        auto g = ruby(kTextSa, 23, 1, none);
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->sound.bgmRampTime.overrunMask(), 0xf);
        CHECK_EQ(readInterpDword(*g, 0x1c8, "the test"), rx);
        CHECK_EQ(readInterpDword(*g, 0x1cc, "the test") & 0xff, ry & 0xff);
    }
    // Automne slot 60 (window hidden): the builder's DestroyLayer reads its layer dword I+0x1b0, the replay byte and
    // three heap bytes: B. With those bytes zero, no DestroyLayer; its position lands on the voice name's last bytes
    // and SE slot 0's first (exact), then the layer's heap address over the replay byte, which its code reads: B.
    {
        auto g = ruby(kTextSa, 60, 0, none);
        CHECK(!g->crashed());
        CHECK(hasError(*g, "the ruby builder's DestroyLayer of ruby slot 60's layer dword I+0x1b0"));
        CHECK(hasError(*g, "(B: the heap's byte"));
        auto h = ruby(kTextSa, 60, 0, [](Game& x) { storeInterpBytes(x, 0x1b1, {0, 0, 0}, "the test"); });
        CHECK(!h->crashed());
        CHECK_EQ(readInterpDword(*h, 0x2f0, "the test"), rx);
        CHECK_EQ(readInterpDword(*h, 0x2f4, "the test"), ry);
        CHECK_EQ(h->sound.names[0xf9], static_cast<uint8_t>(rx));
        CHECK_EQ(h->sound.names[0x100], static_cast<uint8_t>(ry >> 24));
        CHECK(hasError(*h, "ruby slot dword I+0x1b0 (the ruby's layer): the PC stores the layer's heap address over "
                           "I+0x1b0"));
        CHECK(hasError(*h, "which its code reads later (B:"));
        CHECK(h->text.rubies.empty());
    }
    // Automne slot 77: its layer dword I+0x1f4 is the window byte, two heap bytes and the BGM name's first byte. That
    // byte at 0x80 or more: every value the dword may hold faults at DestroyLayer's [p + 4] (A); at 0x7f some does
    // not (B).
    {
        auto g = ruby(kTextSa, 77, 0, [](Game& x) { x.sound.names[0] = 0x80; });
        CHECK(g->crashed());
        CHECK(has(g->diagnostics().crash, "ruby slot 77, whose layer dword I+0x1f4 holds no readable address"));
        CHECK(has(g->diagnostics().crash, "0x100085b6"));
        auto h = ruby(kTextSa, 77, 0, [](Game& x) { x.sound.names[0] = 0x7f; });
        CHECK(!h->crashed());
        CHECK(hasError(*h, "ruby slot 77's layer dword I+0x1f4"));
        CHECK(hasError(*h, "(B: the heap's byte"));
    }
    // Automne, 61 rubies made, the window shown: its draw reads slot 61's layer dword, the movie number (I+0x1b4).
    // 5 faults at DrawLayerXY's [p + 0x40] (A); 0x20000 does not (B).
    for (const int32_t number : {5, 0x20000}) {
        auto g = ruby(kTextSa, 61, 1, [number](Game& x) {
            storeInterpBytes(x, 0x1b1, {0, 0, 0}, "the test");
            x.misc.movie.number = number;
        });
        if (number == 5) {
            CHECK(g->crashed());
            CHECK(has(g->diagnostics().crash, "the window draws ruby slot 61, whose layer dword I+0x1b4 holds the "
                                              "number 5"));
            CHECK(has(g->diagnostics().crash, "0x10005be2"));
        } else {
            CHECK(!g->crashed());
            CHECK(hasError(*g, "holds the number 131072 (B: DrawLayerXY"));
        }
    }
    // Automne slot 131: its position lands on the current line's bytes 4..11 (I+0x528; TextState::lineBuffer, exact),
    // then its layer's address over the sound names (B). Slot 133: on the line's bytes past its NUL (I+0x538), which
    // the buffer keeps: exact, the line still to its NUL.
    {
        auto g = ruby(kTextSa, 131, 0, none);
        CHECK(!g->crashed());
        CHECK_EQ(readInterpDword(*g, 0x528, "the test"), rx);
        CHECK_EQ(readInterpDword(*g, 0x52c, "the test"), ry);
        CHECK_EQ(g->text.lineBuffer()[4], static_cast<uint8_t>(rx));
        CHECK_EQ(g->text.currentLine.substr(0, 4), std::string("abcd"));
        CHECK(hasError(*g, "ruby slot dword I+0x2cc (the ruby's layer)"));
        CHECK(hasError(*g, "(the sound names), which its code reads later (B:"));
        auto l = ruby(kTextSa, 133, 0, none);
        CHECK(!l->crashed());
        CHECK_EQ(readInterpDword(*l, 0x538, "the test"), rx);
        CHECK_EQ(readInterpDword(*l, 0x53c, "the test"), ry);
        CHECK_EQ(l->text.lineBuffer()[0x14], static_cast<uint8_t>(rx));
        CHECK_EQ(l->text.currentLine, std::string("abcdefgh<ij<cd>z"));
        CHECK(hasError(*l, "ruby slot dword I+0x2d4 (the ruby's layer)"));
        CHECK(hasError(*l, "which its code reads later (B:"));
    }

    // Op 28's SE slot 1 name longer than the block's rest (0x80 bytes; Hiver 0x82 with its two loop flags): the copy
    // runs on over the map flags (exact), and the name's strlen reads on through them.
    for (const uint32_t stamp : {kBootSe, kBootSa, kBootSh}) {
        const bool sh = stamp == kBootSh;
        std::string name(sh ? 0x82 : 0x80, 'z');
        name += "\x05\x06\x07\x08";
        Bytes op = {0x28, 0x08, 0x01, 0x00, 0x00, 0x00, 0x00, static_cast<uint8_t>(name.size())};
        for (const char c : name) op.push_back(static_cast<uint8_t>(c));
        auto g = fnGame([&] { Bytes b = op; psAdd(b, psHalt()); return b; }(), stamp);
        fnFrames(*g, 2);
        CHECK(!g->crashed());
        CHECK(g->diagnostics().errors.empty());
        const auto& f = g->misc.notebook.mapFlags;
        CHECK_EQ(f[0], 5);
        CHECK_EQ(f[3], 8);
        CHECK_EQ(f[4], 0);
        CHECK_EQ(g->sound.names[0x1ff], 'z');
        if (sh) CHECK_EQ(g->sound.names[0x201], 0);  // the loop flag, stored after the copy
        if (!sh) CHECK_EQ(g->sound.seName(*g, 1), name);
        if (stamp == kBootSa) {
            // Map flags non-zero to their end: the strlen reaches I+0x4f7, a byte no code stores (B).
            g->misc.notebook.mapFlags.fill(1);
            CHECK(has(errorOf([&] { (void)g->sound.seName(*g, 1); }), "a sound name's strlen reads I+0x4f7"));
        }
    }
    // Printemps: its block (0x400 bytes) holds any name (SE slot 1 at 0x300, 0xff bytes): no overrun.
    {
        const std::string name(0xff, 'z');
        Bytes op = {0x28, 0x08, 0x01, 0x00, 0x00, 0x00, 0x00, 0xff};
        for (const char c : name) op.push_back(static_cast<uint8_t>(c));
        auto g = fnGame([&] { Bytes b = op; psAdd(b, psHalt()); return b; }(), kBootSp);
        fnFrames(*g, 2);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->sound.names[0x3fe], 'z');
        CHECK_EQ(g->sound.names[0x3ff], 0);
        CHECK_EQ(g->misc.notebook.mapFlags[0], 0);
        CHECK_EQ(g->sound.seName(*g, 1), name);
    }
    // The save keeps state 4's pairs (the writer and the restore, save_data.cpp): the restore stores them.
    {
        auto g = sdGame(Volume::Hiver);
        g->scene.pair[0] = 0x41;
        g->scene.pairPending[1] = 0x42;
        const Bytes blob = serializeState(*g);
        auto h = sdGame(Volume::Hiver);
        restoreSave(*h, blob, LoadPath::Quick);
        CHECK(h->scene.pair[0].stored());
        CHECK_EQ(h->scene.pair[0], 0x41);
        CHECK_EQ(h->scene.pairPending[1], 0x42);
        CHECK_EQ(interpByte(*h, 0x1e5).value, 0x42);
    }

    // The last region, from the page's line count to the option texts (sh / sa I+0x62c..0x1b2e, se 4 lower, sp 0x1d4
    // higher), mapped in all four games: every byte of each block lies in the map, and its C stops are only the five
    // bool bytes' (a value over 1; none of them unknown to read).
    for (const uint32_t stamp : {kBootSp, kBootSe, kBootSa, kBootSh}) {
        auto g = fnGame(psHalt(), stamp);
        const bool sp = stamp == kBootSp, se = stamp == kBootSe;
        auto R = [&](uint32_t hiver) { return sp ? hiver + 0x1d4 : se ? hiver - 4 : hiver; };
        int outside = 0, readC = 0, otherC = 0;
        for (uint32_t off = 0; off < interpSize(g->volume()); ++off) {
            const InterpByte b = interpByte(*g, off);
            outside += has(b.why, "outside the byte view's map") ? 1 : 0;
            readC += !b.known && b.cls == 'C' ? 1 : 0;
            outside += has(interpStoreStop(*g, off, 0), "outside the byte view's map") ? 1 : 0;
            const std::string w = interpStoreStop(*g, off, 0x55);
            otherC += has(w, "(C:") && !has(w, "a byte Nyanroid keeps as a bool") ? 1 : 0;
        }
        CHECK_EQ(outside, 0);
        CHECK_EQ(readC, 0);
        CHECK_EQ(otherC, 0);
        // Op 4d's fade: late (B before op 4d's store), then exact both ways; op b7's byte the constructor's zero.
        CHECK(has(interpByte(*g, R(0x62c)).why, "none has stored yet (B:"));
        g->text.fadeDuration = 0x1234;
        CHECK_EQ(readInterpDword(*g, R(0x62c), "the test"), 0x1234u);
        storeInterpBytes(*g, R(0x630), {2, 0x11, 0x22, 0x33, 0x40, 0, 0, 0}, "the test");
        CHECK(g->text.fadeSub.stored());
        CHECK_EQ(g->text.fadeSub, 2);
        CHECK_EQ(interpByte(*g, R(0x632)).value, 0x22);
        CHECK_EQ(g->text.fadeAlpha, 0x40);
        CHECK(has(interpByte(*g, R(0x638)).why, "none has stored yet (B:"));
        CHECK_EQ(interpByte(*g, R(0x63e)).value, 0);
        CHECK(interpByte(*g, R(0x63e)).read == sp);  // only Printemps' save writer reads op b7's byte
        CHECK(has(interpByte(*g, R(0x63f)).why, sp ? "" : "(B: the heap's byte"));
        // The notebook's bytes, in the DLL's order (NotebookState).
        g->misc.notebook.portrait[3] = 9;
        CHECK_EQ(interpByte(*g, R(0x743)).value, 9);
        storeInterpBytes(*g, R(0xd40), {4, 1}, "the test");
        CHECK_EQ(g->misc.notebook.count, 4);
        CHECK_EQ(g->misc.notebook.isNew[0], 1);
        storeInterpBytes(*g, R(0x1442), {7, 8, 0x21}, "the test");
        CHECK_EQ(g->misc.notebook.correlation, 7);
        CHECK_EQ(g->misc.notebook.relationship, 8);
        CHECK_EQ(g->misc.notebook.diary[0], 0x21);
        CHECK(has(interpByte(*g, R(0x150d)).why, "(B: the heap's byte"));
        // Op 62's LOGFONT: -18, weight 400, charset 0x80, out precision 4; a store reaches its SetFont.
        CHECK_EQ(readInterpDword(*g, R(0x1528), "the test"), 0xffffffeeu);
        CHECK_EQ(readInterpDword(*g, R(0x1538), "the test"), 0x190u);
        CHECK_EQ(interpByte(*g, R(0x153f)).value, 0x80);
        CHECK_EQ(interpByte(*g, R(0x1540)).value, 4);
        FontRequest base;
        base.height = -18;
        base.face = "zbase";
        CHECK_EQ(interpLogFont(*g, static_cast<int>(LogFont::Panel), base).face, std::string("zbase"));
        CHECK(has(interpByte(*g, R(0x1600)).why, "(B: the heap's byte"));
        // Ops 5f / 61 / 64's reach: a byte only op 61 stores (B, then exact), the search's number, op 62's layer
        // pointer (zero; a live layer's address B).
        CHECK(has(interpByte(*g, R(0x172b)).why, "no code but op 61 stores"));
        CHECK(has(interpByte(*g, R(0x172b)).why, "(B:"));
        setInterpByte(*g, R(0x172b), 0x5a);
        CHECK_EQ(interpByte(*g, R(0x172b)).value, 0x5a);
        CHECK_EQ(g->misc.search.loose[0x20], 0x5a);
        setInterpByte(*g, R(0x1788), 6);
        CHECK_EQ(g->misc.search.number, 6);
        CHECK(interpByte(*g, R(0x1784)).known);
        g->misc.panel.layer = makeTextLayer(*g, 0x1b6, 0xd0, LogFont::Panel);
        CHECK(has(interpByte(*g, R(0x1785)).why, "a live layer's heap address"));
        CHECK(has(interpByte(*g, R(0x1900)).why, "(B: the heap's byte"));
        // The destructor's fourteen dwords (the constructor's zeros); the menu's sub-state, shown byte and id.
        CHECK_EQ(readInterpDword(*g, R(0x1b28), "the test"), 0u);
        storeInterpBytes(*g, R(0x1b2c), {1, 2, 3}, "the test");
        CHECK_EQ(g->choice.subState, 1);
        CHECK_EQ(g->choice.shown, 2);
        CHECK_EQ(g->choice.id, 3);
    }
    // Op b9 past the diary (a counter of 0xe4: D lands on op 62's LOGFONT's height, T on a heap byte), and a counter
    // of 200 (D is the counter: T takes the new one, as the PC's second read of it).
    for (const uint32_t stamp : {kBootSp, kBootSh}) {
        Bytes s = {0xb9, 0x04, 0xf0, 0x31, 0xb9, 0x04, 0x05, 0x32};
        psAdd(s, psHalt());
        auto g = fnGame(s, stamp);
        const uint32_t d = stamp == kBootSp ? 0x1618 : 0x1444;
        g->misc.notebook.diary[200] = 0xe4;
        fnFrames(*g, 1);
        CHECK(g->diagnostics().errors.empty());
        CHECK_EQ(g->misc.notebook.diary[200], 0xe5);
        CHECK_EQ(readInterpByte(*g, d + 0xe4, "the test"), 0xf0);
        CHECK_EQ(readInterpByte(*g, d + 100 + 0xe4, "the test"), 0x31);
        g->misc.notebook.diary[200] = 200;
        fnFrames(*g, 1);
        CHECK_EQ(g->misc.notebook.diary[105], 0x32);  // T[5]: the counter after D[200] = 5
        CHECK_EQ(g->misc.notebook.diary[200], 6);
    }
    // Op 62's LOGFONT and the ruby LOGFONTs as their SetFonts take them (Hiver, the faces' string at 0x1006e2a8 /
    // 0x100702f8 in the DLL): the constructor's while no store reached them, else the bytes the view holds.
    {
        Bytes dll = extrasPe(Volume::Hiver);
        for (const uint32_t va : {0x1006e2a8u, 0x100702f8u}) {
            const std::string f = "zqF";
            for (size_t i = 0; i <= f.size(); ++i) {
                dll[0x400 + (va - 0x10001000) + 2 * i] = i < f.size() ? static_cast<uint8_t>(f[i]) : 0;
                dll[0x400 + (va - 0x10001000) + 2 * i + 1] = 0;
            }
        }
        auto g = fnDllGame(Bytes{}, dll);
        FontRequest base;
        base.height = -18;
        base.face = "zbase";
        CHECK_EQ(interpLogFont(*g, static_cast<int>(LogFont::Panel), base).face, std::string("zbase"));
        storeInterpBytes(*g, 0x1528, {0xf0}, "the test");
        const FontRequest panel = interpLogFont(*g, static_cast<int>(LogFont::Panel), base);
        CHECK_EQ(panel.height, -16);
        CHECK_EQ(panel.face, std::string("zqF"));
        storeInterpBytes(*g, 8, {0xf2}, "the test");
        CHECK_EQ(interpLogFont(*g, static_cast<int>(LogFont::RubyH), base).height, -14);
        CHECK_EQ(interpLogFont(*g, static_cast<int>(LogFont::RubyV), base).face, std::string("zbase"));
        storeInterpBytes(*g, 0x81, {0}, "the test");  // the vertical face's 'z' high byte: the same
        CHECK_EQ(interpLogFont(*g, static_cast<int>(LogFont::RubyV), base).face, std::string("zqF"));
    }
    // Op 5f on a byte of its reach no store has reached: the heap's (B), the error and state 6.
    {
        Bytes s = {0x5f, 0x08, 0xa0, 0x00, 0x00, 0x00, 0x00, 0x00};
        psAdd(s, psHalt());
        auto g = fnGame(s, kBootSa);
        fnFrames(*g, 2);
        CHECK(!g->crashed());
        CHECK_EQ(g->state(), states::Halt);
        CHECK(hasError(*g, "+0x172b is a byte no code but op 61 stores"));
        CHECK(hasError(*g, "(B:"));
    }
    // Automne ruby slot 164: its position lands on op 4d's fade (I+0x630, the sub-state byte and three heap bytes;
    // I+0x634, the alpha): exact, both late members now stored; its layer's address then over the sound names (B).
    {
        auto g = ruby(kTextSa, 164, 0, none);
        CHECK(!g->crashed());
        CHECK_EQ(readInterpDword(*g, 0x630, "the test"), rx);
        CHECK_EQ(readInterpDword(*g, 0x634, "the test"), ry);
        CHECK(g->text.fadeSub.stored());
        CHECK_EQ(g->text.fadeSub, static_cast<uint8_t>(rx));
        CHECK_EQ(static_cast<uint32_t>(g->text.fadeAlpha), ry);
        CHECK(hasError(*g, "ruby slot dword I+0x350 (the ruby's layer)"));
        CHECK(hasError(*g, "which its code reads later (B:"));
    }
    // The page draw with op 4d's flag set by an overrun before any op 4d: its alpha is the heap's (B).
    {
        auto g = fnGame(psHalt(), kBootSh);
        g->text.windowType = 1;
        g->text.windowVisible = 1;
        g->text.fadeActive = 1;
        fnFrames(*g, 2);
        CHECK(hasError(*g, "op 4d's fade alpha I+0x634"));
        CHECK(hasError(*g, "(B:"));
    }
    // Slots 27 / 28 holding a menu's seventh / eighth font layer: the tween ops' size and show reach the font layer
    // (D3D9Font's D3D9Layer +0x34 / +0x38 / +0x3c), not the sprite sheet or the flash layer beside it; the scene reset
    // destroys what dword 28 holds, the font layer too.
    {
        auto g = fnGame(psHalt(), kBootSh);
        createLayer(g->scene.sheet, 0x40, 0x20);
        setLayerVisible(g->scene.sheet, false);
        ChoiceOptionLayer& l6 = g->choice.layers[6];
        l6.layer = makeTextLayer(*g, 0x38c, 0x30, LogFont::Text);
        CHECK_EQ(runLayerSize(*g, 27, false), 0x38c);
        CHECK_EQ(runLayerSize(*g, 27, true), 0x30);
        CHECK(!l6.visible);
        showRunLayer(*g, 27);
        CHECK(l6.visible);
        CHECK(g->scene.sheet.exists);
        CHECK(!g->scene.sheet.visible);
        l6.layer.reset();
        CHECK_EQ(runLayerSize(*g, 27, false), 0x40);
        showRunLayer(*g, 27);
        CHECK(g->scene.sheet.visible);
        ChoiceOptionLayer& l7 = g->choice.layers[7];
        l7.layer = makeTextLayer(*g, 0x38c, 0x30, LogFont::Text);
        CHECK_EQ(runLayerSize(*g, 28, true), 0x30);
        CHECK(runSlotHolds(*g, 28));
        g->scene.clearScene(*g);
        CHECK(!l7.layer);
        CHECK(!runSlotHolds(*g, 28));
    }
}

// The five mode bytes (I+0x27b8.. opened in game, skip, auto, Hiver's two stashes) as bytes: any value an overrun
// stores is kept and each reader makes the DLL's test (no C stop left); Printemps' S bytes past its first 0x1000 are a
// fresh page's 0 (INFERRED), as the other games' are.
void testStop3_bools() {
    struct G {
        uint32_t stamp;
        uint32_t opened;
        int count;  // Hiver's five, the others' three
    };
    const uint8_t values[] = {0, 1, 2, 0xff};
    for (const G& x : {G{kBootSp, 0x2914, 3}, G{kBootSe, 0x2794, 3}, G{kBootSa, 0x27b4, 3}, G{kBootSh, 0x27b8, 5}}) {
        // The byte view: every value stores exactly (no stop) and reads back; the member holds it.
        for (int k = 0; k < x.count; ++k) {
            for (const uint8_t v : values) {
                auto g = fnGame(psHalt(), x.stamp);
                const uint32_t off = x.opened + static_cast<uint32_t>(k);
                CHECK_EQ(interpStoreStop(*g, off, v), std::string());
                setInterpByte(*g, off, v);
                const InterpByte b = interpByte(*g, off);
                CHECK(b.known);
                CHECK_EQ(b.value, v);
                const Interpreter& in = g->interp();
                const uint8_t held[] = {in.openedInGame, in.skip, in.autoMode, in.stashedSkip, in.stashedAuto};
                CHECK_EQ(held[k], v);
            }
        }
        // The skip test (sp 1001b0bf, se 1001acbf, sa 1001b12f, sh 1001e4af): the byte against 1. "Skip unread" set
        // (config + 3 == 1): only 1 skips. Unset: only 1 goes on to the read flag (unread here: no skip).
        for (const uint8_t v : values) {
            auto g = fnGame(psHalt(), x.stamp);
            g->interp().skip = v;
            g->setConfigByte(3, 1);
            CHECK_EQ(g->skipping(), v == 1);
            g->setConfigByte(3, 0);
            g->setReadFlag(g->interp().messageId, 1);
            CHECK_EQ(g->skipping(), v == 1);
            g->setReadFlag(g->interp().messageId, 0);
            CHECK(!g->skipping());
        }
        // The per-frame click (sp 1000a926 / 1000a960, se 1000ac2c / 1000ac66, sa 1000ae2c / 1000ae66, sh 1000b1fc /
        // 1000b236): each byte against 0, then stored 0 and the input cleared (state 6: a right click), so the auto
        // byte keeps its value when the skip byte took the click.
        for (const uint8_t v : values) {
            for (const bool autoByte : {false, true}) {
                auto g = fnGame(psHalt(), x.stamp);
                g->updateFrame();
                CHECK_EQ(g->state(), states::Halt);
                (autoByte ? g->interp().autoMode : g->interp().skip) = v;
                g->mouseButtons(2, 10, 10);
                g->updateFrame();
                CHECK_EQ(g->interp().skip, 0);
                CHECK_EQ(g->interp().autoMode, 0);
                CHECK_EQ(g->input().right, v == 0);
            }
            auto g = fnGame(psHalt(), x.stamp);
            g->updateFrame();
            g->interp().skip = 2;
            g->interp().autoMode = v;
            g->mouseButtons(2, 10, 10);
            g->updateFrame();
            CHECK_EQ(g->interp().skip, 0);
            CHECK_EQ(g->interp().autoMode, v);
        }
    }

    // Hiver's backlog stash from the choice (1000123e.. / 10002350..): byte copies, so 2 and 0xff come back as they
    // went; in the backlog both are 0. The other games have no stash: their bytes stay.
    for (const uint32_t stamp : {kBootSh, kBootSp}) {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
        g.startScript("a.s");
        const bool h = stamp == kBootSh;
        fillBacklog(g, 6);
        g.setConfigByte(0xd0, 1);
        g.interp().skip = 2;
        g.interp().autoMode = 0xff;
        openBacklog(g, states::Choice);
        CHECK_EQ(g.interp().skip, h ? 0 : 2);
        CHECK_EQ(g.interp().autoMode, h ? 0 : 0xff);
        if (!h) continue;
        CHECK_EQ(g.interp().stashedSkip, 2);
        CHECK_EQ(g.interp().stashedAuto, 0xff);
        g.mouseButtons(2, 10, 10);
        for (int i = 0; i < 4 && g.backlogScreen.exists; ++i) g.updateFrame();
        CHECK_EQ(g.interp().skip, 2);
        CHECK_EQ(g.interp().autoMode, 0xff);
    }

    // The config screen's fade-in (sh 10006213, sp 10006103): opened in game is a byte tested against 0, so 2 is "in
    // game" (the title's slots stay shown) and 0 is the title (hidden).
    for (const bool printemps : {false, true}) {
        for (const uint8_t v : {uint8_t{0}, uint8_t{2}, uint8_t{0xff}}) {
            const ConfigDll dll = printemps ? printempsConfigDll() : hiverConfigDll();
            Game g(configGame(dll));
            g.overlays[2].present = true;
            g.startScript("a.s");
            g.updateFrame();
            g.interp().openedInGame = v;
            g.setState(states::Config);
            configStep(g);
            for (int i = 0; i < 200 && g.configScreen.sub != 2; ++i) configStep(g);
            CHECK_EQ(g.configScreen.sub, 2);
            CHECK_EQ(g.overlays[2].visible, v != 0);
        }
    }

    // Printemps' S: below 0x1000 a byte no code stored is still the heap's (B: an overlay array's entry past the 16
    // slots, S+0xf20); from 0x1000 on a fresh page's 0 (S+0x1120, the ninth rectangle array S+0x1720, S+0x1876).
    {
        auto g = sdGame(Volume::Printemps);
        CHECK(!stateSettled(*g, 0xf20));
        CHECK(throws([&] { (void)stateByte(*g, 0xf20); }));
        CHECK(!stateSettled(*g, 0xfff) || stateByte(*g, 0xfff) == 0);
        for (const uint32_t off : {0x1000u, 0x1120u, 0x1720u, 0x1747u, 0x1876u}) {
            CHECK(stateSettled(*g, off));
            CHECK_EQ(stateByte(*g, off), 0);
        }
        // The second boot after ending 1 with full screen in the config and a skip held: the byte reads 0, so the
        // window mode is applied and no skip branch is taken (sp 1000eb2b, 1000eb7d..1000ebaf), with no error.
        auto b = bootWithConfig(kBootSp, {{0, 1}, {0xcc, 1}, {0xd0, 1}, {0x14c, 1}});
        b->updateFrame();
        CHECK(b->diagnostics().errors.empty());
        CHECK(b->boot.second.exists);
        CHECK(b->boot.second.sub != 5);
        CHECK_EQ(b->host.windowModeRequest, 1);
        CHECK_EQ(b->host.enlargeModeRequest, 3);
    }
}

// Step 7: the host's part (host.hpp): the window buttons pressed for the player, the resume file, FLOWERS.exe's
// start-up facts.
void testS7_host() {
    // A story's text line, its window shown with the buttons running (window type 0, no fast-forward).
    auto inText = [](Volume v) {
        auto g = sdGame(v);
        g->setState(states::Text);
        g->text.windowType = 0;
        g->interp().windowShown = 1;
        g->interp().fastForward = false;
        return g;
    };
    for (Volume v : {Volume::Printemps, Volume::Ete, Volume::Automne, Volume::Hiver}) {
        // Settings: button 12 (Printemps' 11), the config screen over the story, back to it on EXIT.
        auto g = inText(v);
        CHECK(storyRuns(*g));
        CHECK(windowButtonsRun(*g));
        CHECK(pressWindowButton(*g, HostButton::Settings, false));
        g->text.windowButtons(*g);
        CHECK_EQ(g->state(), states::Config);
        CHECK_EQ(g->returnState(), states::Text);
        CHECK_EQ(g->interp().openedInGame, 1);
        CHECK_EQ(g->text.hostButton, 0);

        // Skip: button 4 as a click on it; a lit one is not pressed again (its rule), the request is dropped.
        auto k = inText(v);
        CHECK(pressWindowButton(*k, HostButton::Skip, true));
        k->text.windowButtons(*k);
        CHECK_EQ(k->interp().skip, 1);
        CHECK_EQ(k->interp().autoMode, 0);
        CHECK_EQ(k->text.modeIndicator, 0);
        CHECK(pressWindowButton(*k, HostButton::Auto, true));
        k->text.windowButtons(*k);
        CHECK_EQ(k->interp().autoMode, 1);
        CHECK_EQ(k->interp().skip, 0);
        CHECK(pressWindowButton(*k, HostButton::Auto, true));
        k->text.windowButtons(*k);
        CHECK_EQ(k->text.hostButton, 0);
        CHECK_EQ(k->interp().autoMode, 1);

        // An ending replay: the save buttons are off, and so is the place a resume file would keep.
        auto r = inText(v);
        CHECK(placeSaveable(*r));
        r->interp().replay = 1;
        CHECK(!placeSaveable(*r));
        CHECK(!keepPlace(*r));

        // Where the buttons do not run, the one-frame presses are refused: the window hidden, a menu, the title.
        auto n = inText(v);
        n->interp().windowShown = 0;
        CHECK(!windowButtonsRun(*n));
        CHECK(!pressWindowButton(*n, HostButton::Settings, false));
        CHECK(!hostReturnToTitle(*n));
        // A skip press waits for the buttons while the story runs; it goes once none does.
        CHECK(pressWindowButton(*n, HostButton::Skip, true));
        afterHostFrame(*n);
        CHECK_EQ(n->text.hostButton, 4);
        n->setState(states::Config);
        CHECK(!storyRuns(*n));
        CHECK(!pressWindowButton(*n, HostButton::Skip, true));
        afterHostFrame(*n);
        CHECK_EQ(n->text.hostButton, 0);
        n->setState(states::Title);
        CHECK(!storyRuns(*n));
        CHECK(!placeSaveable(*n));
        // A one-frame press the buttons did not take is dropped after the frame.
        auto d = inText(v);
        CHECK(pressWindowButton(*d, HostButton::Settings, false));
        afterHostFrame(*d);
        CHECK_EQ(d->text.hostButton, 0);

        // The resume file: the save the player could make now, in the PC's save format; the game sees nothing of
        // it; read into a fresh game it writes the same blob.
        auto a = inText(v);
        sdFill(*a);
        a->setState(states::Text);
        a->text.windowType = 0;
        a->interp().windowShown = 1;
        const Bytes live = a->saveData.liveBlob;
        const std::optional<Bytes> file = keepPlace(*a);
        CHECK(file.has_value());
        CHECK(a->saveData.liveBlob == live);
        CHECK(a->diagnostics().errors.empty());
        if (file) {
            const std::optional<Bytes> blob = saveFileBlob(*a, *file);
            CHECK(blob.has_value() && blob->size() == saveBlobSize(v));
            if (blob) CHECK_EQ((*blob)[4], states::Text);
            auto h = sdGame(v);
            CHECK(resumePlace(*h, *file));
            CHECK_EQ(h->interp().scriptName, std::string("zq.s"));
            CHECK_EQ(h->interp().resume, 0x123u);
            CHECK_EQ(h->var(0), -1000);
            h->setReturnState(states::Text);
            if (blob) {
                const Bytes again = serializeState(*h);
                CHECK(Bytes(again.begin(), again.end() - 12) == Bytes(blob->begin(), blob->end() - 12));
            }
        }
        // Not a save: refused, the game untouched.
        auto f = sdGame(v);
        CHECK(!resumePlace(*f, Bytes{'B', 'M', 1, 2}));
        CHECK(!saveFileBlob(*f, Bytes(10, 0)));
        CHECK_EQ(f->interp().scriptName, std::string("zq.s"));
    }

    // Return to Title: the exit menu with "Return to Title" picked as the player's click would (its confirm box
    // follows).
    {
        Game g(bootGame(kBootSe));
        bootIn(g, states::Text);
        g.text.windowType = 0;
        g.interp().windowShown = 1;
        g.interp().fastForward = false;
        CHECK(hostReturnToTitle(g));
        CHECK(g.text.hostTitlePick);
        g.text.windowButtons(g);
        CHECK_EQ(g.state(), states::ExitMenu);
        CHECK(g.boot.exitMenuHostPick);
        g.updateFrame();
        const ExitMenu& m = g.boot.exitMenu;
        CHECK(m.exists);
        CHECK(!g.boot.exitMenuHostPick);
        bootStep(g, 800);
        CHECK_EQ(m.sub, 2);
        bootStep(g, 0);
        CHECK_EQ(m.sub, 3);
        CHECK_EQ(m.choice, 1);
        // The exit menu the player opens has no pick made for them.
        Game p(bootGame(kBootSe));
        bootIn(p, states::ExitMenu);
        p.updateFrame();
        bootStep(p, 800);
        bootStep(p, 0);
        CHECK_EQ(p.boot.exitMenu.sub, 2);
    }

    // The save store's remove.
    {
        MemorySaveStore m;
        CHECK(m.write(kResumeFile, Bytes{1, 2}));
        CHECK(m.exists(kResumeFile));
        CHECK(m.remove(kResumeFile));
        CHECK(!m.exists(kResumeFile));
    }

    // FLOWERS.exe's WinMain, made up: the mutex, the box, the client size read and CreateWindowExW.
    {
        Bytes pe = madeUpPe(0x12345678);
        const size_t text = 0x200;
        const uint32_t base = 0x10001000;
        auto put = [&](size_t off, std::initializer_list<int> bytes) {
            for (int b : bytes) pe[text + off++] = static_cast<uint8_t>(b);
        };
        auto va = [&](size_t off, uint32_t v) { nyan::writeLE32(&pe[text + off], v); };
        auto wide = [&](size_t off, std::initializer_list<uint16_t> units) {
            for (uint16_t u : units) {
                pe[text + off++] = static_cast<uint8_t>(u & 0xff);
                pe[text + off++] = static_cast<uint8_t>(u >> 8);
            }
        };
        put(0x00, {0x68, 0, 0, 0, 0, 0x6a, 0x01, 0x6a, 0x00});
        va(0x01, base + 0x70);
        put(0x10, {0x6a, 0x30, 0x68, 0, 0, 0, 0, 0x68, 0, 0, 0, 0, 0x6a, 0x00, 0xff, 0xd7});
        va(0x13, base + 0x90);
        va(0x18, base + 0xa0);
        put(0x20, {0xa1, 0, 0, 0, 0, 0x8b, 0x0d, 0, 0, 0, 0});
        va(0x21, base + 0x60);
        va(0x27, base + 0x64);
        put(0x30, {0x68, 0x00, 0x00, 0xca, 0x10, 0x68, 0, 0, 0, 0, 0x68, 0, 0, 0, 0, 0x6a, 0x00, 0xff, 0x15});
        va(0x36, base + 0x80);
        va(0x3b, base + 0x70);
        va(0x60, 1280);
        va(0x64, 720);
        wide(0x70, {'z', 'q', 0x3c9, 0});
        wide(0x80, {'Z', 'Q', ' ', 0x51ac, 0});
        wide(0x90, {'z', 'q', 'c', 0});
        wide(0xa0, {'z', 'q', 0xe9, 0});
        const std::optional<PeImage> exe = PeImage::parse(pe);
        CHECK(exe.has_value());
        const std::optional<ExeStartup> st = exe ? readExeStartup(*exe) : std::nullopt;
        CHECK(st.has_value());
        if (st) {
            CHECK_EQ(st->mutexName, std::string("zq\xcf\x89"));
            CHECK_EQ(st->windowTitle, std::string("ZQ \xe5\x86\xac"));
            CHECK_EQ(st->warningCaption, std::string("zqc"));
            CHECK_EQ(st->warningText, std::string("zq\xc3\xa9"));
            CHECK_EQ(st->clientWidth, 1280);
            CHECK_EQ(st->clientHeight, 720);
        }
        CHECK(!readExeStartup(*PeImage::parse(madeUpPe(1))));
    }
    // The small display: narrower than the client, the width kept at 16:9; else lower than 720, 1024 x 576.
    {
        ExeStartup s;
        CHECK(!shrinkForDisplay(s, 1920, 1080));
        CHECK(!shrinkForDisplay(s, 1280, 720));
        CHECK_EQ(s.clientWidth, 1280);
        CHECK(shrinkForDisplay(s, 1100, 900));
        CHECK_EQ(s.clientWidth, 1100);
        CHECK_EQ(s.clientHeight, (1100 / 16) * 9);
        ExeStartup t;
        CHECK(shrinkForDisplay(t, 1366, 700));
        CHECK_EQ(t.clientWidth, 1024);
        CHECK_EQ(t.clientHeight, 576);
    }
}

}  // namespace

// Step 7, Android: the library's missing-font check (fonts_wanted.cpp). The faces a made-up game asks for, once each,
// with Printemps' never-drawn vertical ruby face left out of the seen list; font folders that hold no font (missing,
// empty, or with a file that only has a font's name) match nothing; a folder that is not a Flowers game throws.
void testS7_android() {
    namespace fs = std::filesystem;
    for (uint32_t stamp : {0x599f3338u, 0x57271576u}) {
        Game g(madeUpGame({{"a.s", Bytes{0x5a, 0x04, 0, 0}}}, stamp));
        const std::vector<WantedFont> all = wantedFonts(g);
        const std::vector<WantedFont> seen = wantedFonts(g, true);
        CHECK(seen.size() <= all.size());
        for (size_t i = 0; i < all.size(); ++i) {
            CHECK(!all[i].face.empty() && all[i].face[0] != '@');
            for (size_t j = 0; j < i; ++j) CHECK(all[i].face != all[j].face);
        }
        // Not Printemps: nothing is left out.
        CHECK_EQ(seen.size(), all.size());
    }
    {
        // A made-up Printemps Script.dll with made-up faces where the ctor reads them (ops_text.cpp's table): one
        // face at 0x104b5000 / 0x104b5030 (Text, Page, RubyH, Panel, SaveSlot) and a vertical one at 0x10064e1c
        // (RubyV).
        Bytes pe = madeUpPe(0x53362fbc);
        pe[0x86] = 2;
        const size_t sec = 0x98 + 0xe0;
        auto section = [&](size_t at, const char* name, uint32_t rva, uint32_t size, uint32_t raw) {
            std::memset(&pe[at], 0, 40);
            std::memcpy(&pe[at], name, std::strlen(name));
            nyan::writeLE32(&pe[at + 8], size);
            nyan::writeLE32(&pe[at + 12], rva);
            nyan::writeLE32(&pe[at + 16], size);
            nyan::writeLE32(&pe[at + 20], raw);
        };
        section(sec, ".rdata", 0x64000, 0x1000, 0x400);
        section(sec + 40, ".add", 0x4b5000, 0x200, 0x1400);
        pe.resize(0x1600, 0);
        auto wide = [&](size_t at, const std::string& text) {
            for (size_t i = 0; i < text.size(); ++i) pe[at + 2 * i] = static_cast<uint8_t>(text[i]);
        };
        wide(0x400 + 0xe1c, "@Made Up Vertical");
        wide(0x1400, "Made Up Face");
        wide(0x1400 + 0x30, "Made Up Face");
        Game p(std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
            {"script.iga", buildArchive({{"a.s", Bytes{0xa5, 0xfb, 0xff, 0xff}}})}, {"plugin/Script.dll", pe}})));
        const std::vector<WantedFont> all = wantedFonts(p);
        const std::vector<WantedFont> seen = wantedFonts(p, true);
        CHECK_EQ(all.size(), 2u);
        if (all.size() == 2) {
            CHECK_EQ(all[0].face, std::string("Made Up Face"));
            CHECK_EQ(all[1].face, std::string("Made Up Vertical"));  // without its '@'
            CHECK_EQ(static_cast<int>(all[0].charset), 0);
        }
        CHECK_EQ(seen.size(), 1u);
        if (seen.size() == 1) CHECK_EQ(seen[0].face, std::string("Made Up Face"));
    }
    const std::vector<WantedFont> wanted = {{"Made Up Face", 0}, {"Other Face", 0x80}};
    CHECK(unmatchedFonts({}, {"/nonexistent-nyan-dir"}).empty());
    CHECK_EQ(unmatchedFonts(wanted, {}).size(), 2u);
    CHECK_EQ(unmatchedFonts(wanted, {"/nonexistent-nyan-dir"}).size(), 2u);
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / "nyan-ig-s7-fonts";
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "not-a-font.ttf", std::ios::binary) << "this is not a font";
    std::ofstream(dir / "readme.txt", std::ios::binary) << "Made Up Face";
    const std::vector<WantedFont> left = unmatchedFonts(wanted, {dir.string()});
    CHECK_EQ(left.size(), 2u);
    if (left.size() == 2) {
        CHECK_EQ(left[0].face, std::string("Made Up Face"));
        CHECK_EQ(static_cast<int>(left[1].charset), 0x80);
    }
    fs::remove_all(dir);
    CHECK(throws([] { (void)missingFonts(MemoryFolder({{"readme.txt", Bytes{'x'}}}), {}); }));
}

// Step 7, the read-ahead (Nyanroid's own; nothing it does is seen but the time a read takes).
void testS7_perf() {
    // GameFiles::prefetch: an archive entry read on the worker and kept whole; open() then gives the same bytes as
    // the archive's own read.
    auto waitHeld = [](const GameFiles& f, size_t want) {
        for (int i = 0; i < 2000 && f.prefetchedBytes() != want; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return f.prefetchedBytes();
    };
    std::vector<MadeUpEntry> entries;
    for (int i = 0; i < 5; ++i) entries.push_back({"e" + std::to_string(i), counting(1000 - 10 * i, i)});
    GameFiles files(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive({{"a.s", counting(8, 0)}})},
        {"bgimage.iga", buildArchive(entries)},
        {"plugin/Script.dll", madeUpPe(0x599f3338)}}));
    files.setPrefetchBudget(4000);
    CHECK_EQ(files.prefetchedBytes(), 0u);
    files.prefetch("bgimage/none");  // no archive holds it: nothing to read
    files.prefetch("bgm/e0");
    CHECK_EQ(files.prefetchedBytes(), 0u);
    // One at a time: 1000, 990, 980, 970 held; the fifth (960) goes over 4000 and lets the least recently opened
    // (the first) go.
    const size_t expect[5] = {1000, 1990, 2970, 3940, 3900};
    for (int i = 0; i < 5; ++i) {
        files.prefetch("bgimage/e" + std::to_string(i));
        CHECK_EQ(waitHeld(files, expect[i]), expect[i]);
    }
    // A held entry: the same bytes, counted as a hit; reads past its end fail as the archive's do.
    auto held = files.open("bgimage/E1");
    CHECK(held && held->readAll() == counting(990, 1));
    CHECK_EQ(files.prefetchHits(), 1u);
    if (held) {
        uint8_t b[2] = {};
        held->readAt(988, b, 2);
        CHECK(b[0] == counting(990, 1)[988] && b[1] == counting(990, 1)[989]);
        CHECK(throws([&] { held->readAt(989, b, 2); }));
    }
    // A let-go entry reads from the archive as usual.
    auto gone = files.open("bgimage/e0");
    CHECK(gone && gone->readAll() == counting(1000, 0));
    CHECK_EQ(files.prefetchHits(), 1u);
    // Opened again: still held, still the same bytes.
    auto again = files.open("bgimage/e1");
    CHECK(again && again->readAll() == counting(990, 1));
    CHECK_EQ(files.prefetchHits(), 2u);
    // An entry over a quarter of the budget is not read ahead.
    files.setPrefetchBudget(3000);
    files.prefetch("bgimage/e0");  // 1000 > 750
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(files.open("bgimage/e0")->readAll() == counting(1000, 0));
    CHECK_EQ(files.prefetchHits(), 2u);

    // Game::upcomingFiles: the files the next instructions name, as their ops build the paths, those the archives
    // hold, each once, following a jump, up to a script load.
    auto named = [](uint8_t op, uint8_t header, size_t lengthAt, const std::string& name) {
        Bytes b(header, 0);
        b[0] = op;
        b[1] = header;
        Bytes field(name.begin(), name.end());
        field.resize((name.size() + 4) & ~size_t{3}, 0);
        b[lengthAt] = static_cast<uint8_t>(field.size());
        b.insert(b.end(), field.begin(), field.end());
        return b;
    };
    Bytes s;
    auto add = [&](const Bytes& b) { s.insert(s.end(), b.begin(), b.end()); };
    add(named(0x10, 4, 3, "b1"));       // 0: Background
    add({0x0d, 0x08, 0, 0, 28, 0, 0, 0});  // 8: Jump 28
    add(named(0x12, 4, 3, "skip"));     // 16: Sprite (jumped over; its name field is 8 bytes)
    add(named(0x12, 4, 3, "s1"));       // 28: Sprite
    add(named(0x22, 8, 7, "m1"));       // 36: PlayBgm
    add(named(0x10, 4, 3, "b1"));       // 48: Background again
    add(named(0x10, 4, 3, "none"));     // 56: not in an archive
    add({0x02, 0x04, 0x00, 0x03, 'b', '.', 's'});  // 68: LoadScript
    add(named(0x12, 4, 3, "after"));    // past the load
    Bytes stored = s;
    for (auto& b : stored) b = static_cast<uint8_t>(~b);
    Game g(std::make_shared<GameFiles>(std::make_unique<MemoryFolder>(std::map<std::string, Bytes>{
        {"script.iga", buildArchive({{"a.s", stored}, {"b.s", Bytes{0xa5, 0xfb, 0xff, 0xff}}})},
        {"bgimage.iga", buildArchive({{"b1", counting(4, 1)}, {"none2", counting(4, 2)}})},
        {"fgimage.iga", buildArchive({{"s1", counting(4, 3)}, {"skip", counting(4, 4)}, {"after", counting(4, 5)}})},
        {"bgm.iga", buildArchive({{"m1.ogg", counting(4, 6)}})},
        {"plugin/Script.dll", madeUpPe(0x599f3338)}})));
    g.startScript("a.s");
    CHECK((g.upcomingFiles(48) == std::vector<std::string>{"bgimage/b1", "fgimage/s1", "bgm/m1.ogg"}));
    CHECK((g.upcomingFiles(2) == std::vector<std::string>{"bgimage/b1"}));
    CHECK(g.upcomingFiles(0).empty());

    // The picture hook: told each path LoadImageLayer gives a layer, once per load; none set, nothing called.
    std::vector<std::string> told;
    g.setPictureLoaded([&](const std::string& path) { told.push_back(path); });
    g.notePictureLoaded("bgimage/b1");
    CHECK((told == std::vector<std::string>{"bgimage/b1"}));
    g.setPictureLoaded(nullptr);
    g.notePictureLoaded("bgimage/b1");
    CHECK_EQ(told.size(), 1u);
}

// ===== Smooth motion (smooth.hpp): pictures between two frames, on made-up frames and tweens. =====

DrawOp smoothOp(uint32_t fill, std::array<int32_t, 8> r, uint8_t alpha, Track track = {}) {
    DrawOp op;
    op.source.kind = LayerSource::Kind::Fill;
    op.source.fill = fill;
    op.source.width = op.source.height = 64;
    op.dx = r[0], op.dy = r[1], op.dw = r[2], op.dh = r[3], op.sx = r[4], op.sy = r[5], op.sw = r[6], op.sh = r[7];
    op.alpha = alpha;
    op.track = std::move(track);
    return op;
}

bool samePlaceAndAlpha(const DrawOp& a, const DrawOp& b) {
    return sameRects(a, {b.dx, b.dy, b.dw, b.dh, b.sx, b.sy, b.sw, b.sh}) && a.alpha == b.alpha;
}

void testSmoothPlan() {
    const std::array<int32_t, 8> r{10, 20, 64, 64, 0, 0, 64, 64};
    const auto plan = [](std::vector<DrawOp> a, std::vector<DrawOp> b) {
        Frame now, next;
        now.ops = std::move(a);
        next.ops = std::move(b);
        return planBetween(now, next);
    };
    // Without a note: the same picture at the same place fades; one that is elsewhere, another picture, a large step
    // of alpha and nothing changed all stay as the frame has them.
    auto p = plan({smoothOp(1, r, 100)}, {smoothOp(1, r, 114)});
    CHECK(p.items.size() == 1 && p.items[0].op == 0 && p.items[0].from.alpha == 100 && p.items[0].to.alpha == 114);
    CHECK_EQ(mix(p.items[0].from, p.items[0].to, 0.5f).alpha, 107.0f);
    CHECK(mix(p.items[0].from, p.items[0].to, 0.5f).dx == 10.0f);
    CHECK(!plan({smoothOp(1, r, 100)}, {smoothOp(1, {11, 20, 64, 64, 0, 0, 64, 64}, 100)}).moves());
    CHECK(!plan({smoothOp(1, r, 100)}, {smoothOp(2, r, 110)}).moves());
    CHECK(!plan({smoothOp(1, r, 0)}, {smoothOp(1, r, 255)}).moves());
    CHECK(!plan({smoothOp(1, r, 100)}, {smoothOp(1, r, 100)}).moves());
    CHECK(!plan({smoothOp(1, r, 100)}, {}).moves());
    // Two alike pair in order; one drawn new before them takes nothing of theirs.
    p = plan({smoothOp(1, r, 100), smoothOp(1, r, 200)}, {smoothOp(3, r, 9), smoothOp(1, r, 101), smoothOp(1, r, 202)});
    CHECK(p.items.size() == 2 && p.items[0].to.alpha == 101 && p.items[1].to.alpha == 202 && p.items[1].op == 1);
    // A key: the place moves too, by the unrounded one where it is given; an alpha that went round its byte does not.
    const Track run{.key = 7};
    Track fine = run;
    fine.pose = Pose{12.75f, 20, 64, 64, 0, 0, 64, 64, 100};
    p = plan({smoothOp(1, r, 100, run)}, {smoothOp(1, {12, 20, 64, 64, 0, 0, 64, 64}, 100, fine)});
    CHECK(p.items.size() == 1 && p.items[0].from.dx == 10.0f && p.items[0].to.dx == 12.75f);
    p = plan({smoothOp(1, r, 250, run)}, {smoothOp(1, {12, 20, 64, 64, 0, 0, 64, 64}, 3, run)});
    CHECK(p.items.size() == 1 && p.items[0].to.alpha == 250.0f);
    // Another picture under the key, a key drawn twice: held.
    CHECK(!plan({smoothOp(1, r, 100, run)}, {smoothOp(2, r, 110, run)}).moves());
    CHECK(!plan({smoothOp(1, r, 100, run)}, {smoothOp(1, r, 110, run), smoothOp(1, r, 111, run)}).moves());
    // From rest into a run, and from one run into the next.
    CHECK(plan({smoothOp(1, r, 100, run)}, {smoothOp(1, r, 110, {.key = 9, .from = 7})}).moves());
    CHECK(plan({smoothOp(1, r, 100, {.key = 7, .onto = 9})}, {smoothOp(1, r, 110, {.key = 9})}).moves());
    // A run cut short: the sprite goes on to where the script put it, unless that is a jump; two sprites of one picture
    // that take turns (each fade starts over as the other ends) take each other's place. Not where the name alone is
    // noted, nor onto a draw another one came from.
    p = plan({smoothOp(1, r, 240, run)}, {smoothOp(1, {14, 20, 64, 64, 0, 0, 64, 64}, 255, {.key = 9})});
    CHECK(p.items.size() == 1 && p.items[0].from.dx == 10.0f && p.items[0].to.dx == 14.0f && p.items[0].to.alpha == 255.0f);
    CHECK(!plan({smoothOp(1, r, 240, run)}, {smoothOp(1, {90, 20, 64, 64, 0, 0, 64, 64}, 255, {.key = 9})}).moves());
    CHECK(!plan({smoothOp(1, r, 100, run)}, {smoothOp(1, r, 255, {.key = 9})}).moves());
    CHECK(!plan({smoothOp(1, r, 240, run)}, {smoothOp(1, r, 250, {.key = 9, .guarded = true})}).moves());
    p = plan({smoothOp(1, r, 249, {.key = 1}), smoothOp(1, r, 8, {.key = 2})}, {smoothOp(1, r, 6, {.key = 3}), smoothOp(1, r, 240, {.key = 4})});
    CHECK(p.items.size() == 2 && p.items[0].to.alpha == 240.0f && p.items[1].to.alpha == 6.0f && p.entering.empty());
    p = plan({smoothOp(1, r, 100, run), smoothOp(1, r, 104, {.key = 8})}, {smoothOp(1, r, 110, {.key = 8})});
    CHECK(p.items.size() == 1 && p.items[0].op == 1);
    // A guarded key names the thing only: a jump is held.
    const Track named{.key = 7, .guarded = true};
    CHECK(plan({smoothOp(1, r, 100, named)}, {smoothOp(1, {30, 20, 64, 64, 0, 0, 64, 64}, 100, named)}).moves());
    CHECK(!plan({smoothOp(1, r, 100, named)}, {smoothOp(1, {90, 20, 64, 64, 0, 0, 64, 64}, 100, named)}).moves());
    CHECK(!plan({smoothOp(1, r, 100, named)}, {smoothOp(1, {10, 20, 64, 64, 0, 40, 64, 64}, 100, named)}).moves());
    // The transition: its alpha moves while it runs; not once it is over, nor from the frame it is taken of.
    Frame now, next;
    now.transition = next.transition = true;
    now.transitionFine = 200.25f, next.transitionFine = 189.75f;
    p = planBetween(now, next);
    CHECK(p.transition && p.transitionFrom == 200.25f && p.transitionTo == 189.75f);
    now.dropSnapshot = true;
    CHECK(!planBetween(now, next).moves());
    now.dropSnapshot = false;
    // The frame it is taken of: the next frame's draws come up under the snapshot from then on, not from the next frame.
    now.captureSnapshot = true;
    now.ops = {smoothOp(1, r, 100)}, next.ops = {smoothOp(2, r, 255), smoothOp(3, r, 110)};
    p = planBetween(now, next);
    CHECK(p.moves() && p.begins && p.items.empty() && p.nextOps.size() == 2 && p.nextOps[1].source.fill == 3);
    CHECK(p.transitionFrom == 256.0f && p.transitionTo == 189.75f);
    next.transition = false;
    CHECK(!planBetween(now, next).moves());

    // A fade's first step comes up from nothing, between the draws it is between; its last goes to nothing. A thing that
    // comes or goes at once does so with the frame.
    const DrawOp under = smoothOp(1, r, 255), over = smoothOp(2, r, 255);
    p = plan({under, over}, {under, smoothOp(3, r, 5), over});
    CHECK(p.items.empty() && p.entering.size() == 1 && p.entering[0].before == 1 && p.entering[0].op.source.fill == 3);
    p = plan({under, over}, {smoothOp(3, r, 5), under, over, smoothOp(4, r, 48)});
    CHECK(p.entering.size() == 2 && p.entering[0].before == 0 && p.entering[1].before == 2);
    CHECK(!plan({under}, {under, smoothOp(3, r, 49)}).moves());
    CHECK(!plan({under}, {under, smoothOp(3, r, 0)}).moves());
    p = plan({under, smoothOp(3, r, 5), over}, {under, over});
    CHECK(p.entering.empty() && p.items.size() == 1 && p.items[0].op == 1 && p.items[0].from.alpha == 5 && p.items[0].to.alpha == 0);
    CHECK(!plan({under, smoothOp(3, r, 200)}, {under}).moves());
    // The same picture in both under other keys is no fade from or to nothing.
    p = plan({smoothOp(3, r, 5, {.key = 7})}, {smoothOp(3, r, 9, {.key = 9})});
    CHECK(p.entering.empty() && p.items.size() == 1 && p.items[0].to.alpha == 9.0f);
}

// The rows' numbers (TextBitmap::rows): whatever draws hold, a bitmap keeps its texels, and a row of one number is the same in any.
void testTextRows() {
    TextLayer a(100, 60, nullptr, nullptr), b(100, 60, nullptr, nullptr);
    std::vector<std::pair<std::shared_ptr<const TextBitmap>, std::vector<uint32_t>>> held;
    std::map<std::pair<size_t, uint64_t>, std::vector<uint32_t>> known;
    uint32_t seed = 1;
    for (int i = 0; i < 400; ++i) {
        seed = seed * 1103515245 + 12345;
        TextLayer& layer = seed >> 16 & 1 ? a : b;
        const uint32_t colour = seed >> 20 & 3;
        layer.fill(colour);
        const auto now = layer.bitmap();
        CHECK(std::all_of(now->argb.begin(), now->argb.end(), [&](uint32_t v) { return v == colour; }));
        CHECK_EQ(now->rows.size(), 64u);
        for (size_t y = 0; y < now->rows.size(); ++y) {
            std::vector<uint32_t> row(now->argb.begin() + static_cast<long>(y * 128), now->argb.begin() + static_cast<long>(y * 128 + 128));
            const auto [it, fresh] = known.emplace(std::pair(y, now->rows[y]), row);
            CHECK(it->second == row);
        }
        if (seed >> 24 & 1) held.emplace_back(now, now->argb);
        if (held.size() > (seed >> 25 & 7)) held.erase(held.begin());
        for (const auto& [bitmap, was] : held) CHECK(bitmap->argb == was);
    }
}

// Slot 1's 200 x 100 picture from x 100 to x 1100 over `duration` ms on curve `mode` (a quarter turn), then Halt.
std::unique_ptr<Game> smoothGame(uint8_t mode, uint32_t duration, int loop = 0) {
    Bytes s = animTween(1, 100, 50, 100, 255, loop, 0, mode, 1100, 50, 100, 255, duration, 90);
    s.insert(s.end(), {0x74, 0x04, 0x00, 0x00, 0x5a, 0x04, 0x00, 0x00});
    auto g = animGame(s);
    createLayer(g->scene.slots[1], 200, 100);
    fillLayer(g->scene.slots[1], kAnimSlot);
    SlotRect& r = g->scene.rect[1];  // where it stands before: the start
    r.x = 0, r.y = 50, r.w = r.sw = 200, r.h = r.sh = 100;
    return g;
}

void testSmoothPreview() {
    // The look ahead is the next frame, and the game goes on as one that is never looked at.
    auto g = smoothGame(1, 300), plain = smoothGame(1, 300);
    auto store = std::make_shared<MemorySaveStore>();
    g->setSaveStore(store);
    FramePreview preview;
    std::vector<DrawOp> ahead;
    int moved = 0;
    for (int f = 0; f < 40; ++f) {
        g->updateFrame();
        g->clock().tick();
        plain->updateFrame();
        plain->clock().tick();
        const auto ops = animOps(*g, kAnimSlot), same = animOps(*plain, kAnimSlot);
        CHECK_EQ(ops.size(), same.size());
        for (size_t i = 0; i < ops.size() && i < same.size(); ++i)
            CHECK(samePlaceAndAlpha(ops[i], same[i]));
        if (f > 3) {
            CHECK(!ops.empty() && !ahead.empty() && samePlaceAndAlpha(ops[0], ahead[0]) && ops[0].track.key == ahead[0].track.key);
            moved += g->anim.tween[1].running;
        }
        const uint32_t now = g->now();
        const int32_t elapsed = g->anim.tween[1].elapsed;
        const Frame* next = preview.next(*g);
        CHECK(next != nullptr);
        if (!next) return;
        CHECK_EQ(g->now(), now);
        CHECK_EQ(g->anim.tween[1].elapsed, elapsed);
        CHECK_EQ(g->choice.snapshots.size(), plain->choice.snapshots.size());
        ahead.clear();
        for (const DrawOp& op : next->ops)
            if (op.source.kind == LayerSource::Kind::Fill && op.source.fill == kAnimSlot) ahead.push_back(op);
    }
    CHECK(moved > 10);
    // A quick save due in the next frame is that frame's to make.
    const auto files = store->files();
    g->text.quickSavePhase = 1;
    CHECK(preview.next(*g) != nullptr);
    CHECK_EQ(g->text.quickSavePhase, 1);
    CHECK(store->files() == files);
    // The text layers the copy shares do not change while it draws.
    auto layer = g->createTextLayer(32, 32);
    layer->fill(0xff102030u);
    const auto bitmap = layer->bitmap();
    {
        const TextLayer::Frozen frozen;
        layer->fill(0xffffffffu);
        layer->clear();
        CHECK(layer->bitmap() == bitmap);
    }
    layer->fill(0xffffffffu);
    CHECK(layer->bitmap() != bitmap);
}

// A cross-fade over real frames: from the frame it begins in, each quarter of a frame takes the snapshot's alpha down by
// the same, to nothing at the fade's own end.
void testSmoothTransition() {
    for (const uint32_t duration : {250u, 500u, 1000u}) {
        auto g = smoothGame(1, 100);
        for (int i = 0; i < 20; ++i) g->updateFrame(), g->clock().tick();
        g->setTransitionType(0);
        g->beginTransition(duration);
        FramePreview preview;
        double worst = 0;
        uint32_t start = 0;
        int between = 0;
        bool began = false;
        for (int i = 0; i < 80; ++i) {
            const uint32_t at = g->now();
            g->updateFrame();
            g->clock().tick();
            const Frame& frame = g->frame();
            if (frame.captureSnapshot) start = at, began = true;
            const Frame* next = preview.next(*g);
            CHECK(next != nullptr);
            if (!next || !began) continue;
            const BetweenPlan plan = planBetween(frame, *next);
            if (!plan.transition) continue;
            for (const float f : {0.25f, 0.5f, 0.75f}) {
                const float shown = std::clamp(plan.transitionFrom + (plan.transitionTo - plan.transitionFrom) * f, 0.0f, 255.0f);
                const double when = g->clock().even(at - start) + f * g->clock().period();
                worst = std::max(worst, std::fabs(shown - std::clamp(256 - 256 * when / duration, 0.0, 255.0)));
                ++between;
            }
        }
        CHECK(worst < 0.01);
        CHECK(between >= static_cast<int>(3 * (duration / 18.19 - 1)));
    }
}

// The motion's own time: the frames are all as long, whatever whole milliseconds the clock gives them.
void testSmoothEvenTime() {
    FrameClock clock;
    const uint32_t start = clock.now();
    CHECK_EQ(clock.even(0), 0.0);
    double worst = 0;
    for (int i = 1; i < 20000; ++i) {
        clock.tick();
        worst = std::max(worst, std::fabs(clock.even(clock.now() - start) - i * clock.period()));
    }
    CHECK(worst < 1e-6);
    CHECK_EQ(clock.even(27), 27.0);  // no whole number of frames: the reading itself
    // A slide at a steady speed takes steps of one length: to the end of the run, whole milliseconds or not.
    auto g = smoothGame(3, 700);
    FramePreview preview;
    double shortest = 1e9, longest = 0;
    int steps = 0;
    for (int f = 0; f < 60; ++f) {
        g->updateFrame();
        g->clock().tick();
        const Frame* next = preview.next(*g);
        CHECK(next != nullptr);
        if (!next || g->anim.tween[1].elapsed > 660 || g->anim.tween[1].elapsed == 0) continue;
        for (const auto& i : planBetween(g->frame(), *next).items) {
            if (g->frame().ops[i.op].source.fill != kAnimSlot) continue;
            shortest = std::min<double>(shortest, i.to.dx - i.from.dx);
            longest = std::max<double>(longest, i.to.dx - i.from.dx);
            ++steps;
        }
    }
    CHECK(steps > 30);
    CHECK(longest - shortest < 0.01);
}

// The choice's particles step every second frame; between pictures show each grow and turn by as much in every frame.
void testSmoothParticles() {
    Bytes c = {0x1c, 0x04, 0x00, 0x00, 0x1d, 0x08, 0x02, 0x00};
    put32le(c, 0x18);
    c.insert(c.end(), {'A', 0x00, 0x1b, 0x04, 0x05, 0x00, 0x5a, 0x04, 0x00, 0x00});
    Game g(madeUpGame({{"c.s", c}}));
    g.startScript("c.s");
    for (int i = 0; i < 12 && g.choice.subState != 2; ++i) g.updateFrame(), g.clock().tick();
    CHECK_EQ(g.state(), states::Choice);
    int x = 0, y = 0;
    g.choice.firstOptionCentre(g, x, y);
    g.mouseMove(x, y);
    std::array<Pose, 48> last{};
    std::array<int32_t, 48> lastWide{};
    int grew = 0, stood = 0, whole = 0;
    for (int f = 0; f < 60; ++f) {
        g.updateFrame();
        std::vector<const DrawOp*> ops;
        for (const DrawOp& op : g.frame().ops)
            if (op.track.key != 0 && op.sw == 0x20) ops.push_back(&op);
        if (f >= 4) CHECK_EQ(ops.size(), 48u);
        for (size_t i = 0; i < ops.size() && i < 48; ++i) {
            const Pose at = poseOf(*ops[i]);
            CHECK(std::fabs(at.dw - static_cast<float>(ops[i]->dw)) <= 1.0f);
            // (Growing still, and not begun anew.)
            if (f > 4 && at.dw > 1 && at.dw < 31 && at.dw >= last[i].dw) {
                const float grown = at.dw - last[i].dw;
                CHECK(std::fabs(grown - 0.5f) < 0.01f);
                CHECK(std::fabs(at.dx + at.dw / 2 - last[i].dx - last[i].dw / 2) < 0.01f);
                ++grew;
                stood += ops[i]->dw == lastWide[i], whole += ops[i]->dw != lastWide[i];
            }
            last[i] = at;
            lastWide[i] = ops[i]->dw;
        }
        g.clock().tick();
    }
    CHECK(grew > 200);
    CHECK(stood > 50 && whole > 50);  // the frames themselves: a step, then none
}

void testSmoothTiming() {
    // At any refresh rate the sprite is where its curve has it at that moment, and it starts and ends in the same
    // frames as without smooth motion: only the pictures between are new.
    constexpr double kPeriod = (0x3E80000u / 55u) / 65536.0, kPi = 3.14159265358979323846;
    for (const uint8_t mode : {uint8_t{1}, uint8_t{3}}) {
        for (const double hz : {60.0, 90.0, 120.0, 144.0, 240.0}) {
            constexpr uint32_t kDuration = 700;
            auto g = smoothGame(mode, kDuration);
            FramePreview preview;
            BetweenPlan plan;
            uint32_t frameTime = 0;
            double worst = 0, last = -1;
            int shown = 0, distinct = 0, frames = 0;
            for (double t = kPeriod; t < 1200; t += 1000.0 / hz) {
                while ((frames + 1) * kPeriod <= t) {
                    frameTime = g->now();
                    g->updateFrame();
                    g->clock().tick();
                    ++frames;
                    const Frame* next = preview.next(*g);
                    CHECK(next != nullptr);
                    plan = next ? planBetween(g->frame(), *next) : BetweenPlan{};
                }
                const SlotTween& w = g->anim.tween[1];
                const auto ops = animOps(*g, kAnimSlot);
                if (ops.empty() || (!w.running && w.elapsed == 0)) continue;
                const float f = static_cast<float>(t / kPeriod - frames);
                double x = poseOf(ops[0]).dx;
                for (const auto& i : plan.items)
                    if (g->frame().ops[i.op].source.fill == kAnimSlot) x = mix(i.from, i.to, f).dx;
                const double at = g->clock().even(frameTime - w.start) + f * kPeriod;
                const double part = std::clamp(at / kDuration, 0.0, 1.0);
                const double want = 1000 *  // (100 less half the width, to 1000)
                                     (mode == 1 ? std::sin(part * kPi / 2) : part);
                // (Not in the last frame's length: the curve is cut where the frame ends it.)
                if (at > 0 && at < kDuration - 2 * kPeriod) {
                    worst = std::max(worst, std::fabs(x - want));
                    ++shown;
                    distinct += x > last;
                    last = x;
                }
                if (!w.running) CHECK_EQ(x, 1000.0);
            }
            CHECK(worst < 0.5);
            CHECK(shown > static_cast<int>(hz * 0.6) && distinct >= shown - 1);  // a new place at every refresh
        }
    }
    // A hop on the spot that goes round again joins its runs; a slide that starts over jumps back.
    for (const bool hop : {true, false}) {
        auto g = smoothGame(hop ? 4 : 3, 100, 1);
        FramePreview preview;
        int joined = 0, restarts = 0;
        for (int f = 0; f < 60; ++f) {
            if (hop) g->anim.tween[1].x1 = g->anim.tween[1].x0, g->anim.tween[1].y1 = 0;
            g->updateFrame();
            const SlotTween& w = g->anim.tween[1];
            const bool restarted = w.running && w.elapsed > 0 && w.start == g->now();
            g->clock().tick();
            const Frame* next = preview.next(*g);
            const BetweenPlan plan = next ? planBetween(g->frame(), *next) : BetweenPlan{};
            if (!restarted) continue;
            ++restarts;
            for (const auto& i : plan.items) joined += g->frame().ops[i.op].source.fill == kAnimSlot;
        }
        CHECK(restarts > 3);
        CHECK_EQ(joined, hop ? restarts : 0);
    }
}

int main() {
    testShiftJis();
    testTextLayerWithoutFont();
    testVarint();
    testArchive();
    testUnscramble();
    testPe();
    testDetection();
    testImages();
    testScripts();
    testClock();
    testSoundOutput();
    testInterpreter();
    testInputAndFlags();
    testTransition();
    testInterpreterReset();
    testEndRouteReplay();
    testSearchResume();
    testChoiceSnapshot();
    testDrawOrder();
    testDrawStoredAlpha();
    testDrawOverlaysAndFade();
    testDrawChoice();
    testScreenObjectPasses();
    testExitRequest();
    testConfigBlock();
    testSaveStores();
    testOverlayHelpers();
    testScreenSound();
    testScreenBoot();
    testScreenSaveLoad();
    testSaveData();
    testScreenConfig();
    testScreenBacklog();
    testScreenExtras();
    testScreenViews();
    testPartialScene();
    testPartialAnim();
    testPartialSearch();
    testPartialMisc();
    testPartialSound();
    testPartialText();
    testNativesHimorogi();
    testNativesMethods();
    testNativesLocaliser();
    testNativesFanpatch();
    testOpHeaders();
    testCrash_core();
    testCrash_text();
    testCrash_scene();
    testCrash_misc();
    testCrash_sound();
    testGap_access();
    testGap_names();
    testGap_text();
    testFix_access();
    testFix_names();
    testStop_interp();
    testStop_state();
    testStop_data();
    testStop_textlayers();
    testStop2_interp();
    testStop2_state();
    testStop2_data();
    testStop2_textlayers();
    testStop3_port();
    testStop3_bools();
    testS7_host();
    testS7_android();
    testS7_perf();
    testSmoothPlan();
    testSmoothPreview();
    testSmoothTiming();
    testSmoothEvenTime();
    testSmoothParticles();
    testSmoothTransition();
    testTextRows();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all Innocent Grey tests passed\n");
    return 0;
}
