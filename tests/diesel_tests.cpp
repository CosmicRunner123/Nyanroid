// Unit tests for the Diesel Engine core, on data made up here. Run via `ctest`.

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "nyan/common/engine.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/diesel/between.hpp"
#include "nyan/diesel/bytecode.hpp"
#include "nyan/diesel/action.hpp"
#include "nyan/diesel/tween.hpp"
#include "nyan/diesel/archives.hpp"
#include "nyan/diesel/crypto.hpp"
#include "nyan/diesel/exe_info.hpp"
#include "nyan/diesel/game_data.hpp"
#include "nyan/diesel/image.hpp"
#include "nyan/diesel/input.hpp"
#include "nyan/diesel/npk_archive.hpp"
#include "nyan/diesel/ogg_info.hpp"
#include "nyan/diesel/particle.hpp"
#include "nyan/diesel/smoke.hpp"
#include "nyan/diesel/split.hpp"
#include "nyan/diesel/random.hpp"
#include "nyan/diesel/save_store.hpp"
#include "nyan/diesel/script_host.hpp"
#include "nyan/diesel/setting_ini.hpp"
#include "nyan/diesel/sound_player.hpp"
#include "nyan/diesel/asf_info.hpp"
#include "nyan/diesel/backlog_text.hpp"
#include "nyan/diesel/movie_clock.hpp"
#include "nyan/diesel/shake.hpp"
#include "diesel/natives_table.hpp"
#include "nyan/diesel/movie_frames.hpp"
#include "nyan/diesel/n1_script.hpp"
#include "nyan/diesel/scene_order.hpp"
#include "nyan/diesel/model.hpp"
#include "nyan/diesel/model_shading.hpp"
#include "nyan/diesel/morph.hpp"
#include "nyan/diesel/dds.hpp"
#include "nyan/media/audio_decoder.hpp"
#include "nyan/media/ffmpeg_video.hpp"
#include "nyan/audio/mixer.hpp"
#include "nyan/diesel/sprite.hpp"
#include "nyan/diesel/sprite_geometry.hpp"
#include "nyan/diesel/system_config.hpp"
// The reverb as the public sound player runs it (included by sound_player.cpp only).
#include "../core/src/diesel/faudio_reverb.inc"
#include "nyan/diesel/text_layout.hpp"
#include "nyan/diesel/text_tokenizer.hpp"

namespace {
using nyan::Bytes;

using nyan::writeLE32;

using namespace nyan::diesel;

int failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

#define CHECK_EQ(actual, expected) CHECK((actual) == (expected))

Bytes bytes(std::string_view s) { return Bytes(s.begin(), s.end()); }

std::string text(const Bytes& b) { return std::string(b.begin(), b.end()); }

Bytes unhex(std::string_view h) {
    Bytes out;
    for (size_t i = 0; i + 1 < h.size(); i += 2) out.push_back(static_cast<uint8_t>(std::stoi(std::string(h.substr(i, 2)), nullptr, 16)));
    return out;
}

std::string hex(const uint8_t* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

class MemoryFile final : public nyan::RandomAccessFile {
public:
    explicit MemoryFile(Bytes data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset + length > data_.size()) nyan::fail("read past the end");
        std::memcpy(dst, data_.data() + offset, length);
    }

private:
    Bytes data_;
};

// Paths with '/' (one level of subfolders), matched in either case.
class MemoryFolder final : public nyan::GameFolder {
public:
    void add(const std::string& path, Bytes data) { files_[path] = std::move(data); }
    std::vector<std::string> list() const override {
        std::vector<std::string> out;
        for (const auto& [p, d] : files_) {
            if (p.find('/') == std::string::npos) out.push_back(p);
        }
        return out;
    }
    std::vector<std::string> listDir(const std::string& sub) const override {
        std::vector<std::string> out;
        for (const auto& [p, d] : files_) {
            auto slash = p.find('/');
            if (slash != std::string::npos && nyan::toLowerAscii(p.substr(0, slash)) == nyan::toLowerAscii(sub)) {
                out.push_back(p.substr(slash + 1));
            }
        }
        return out;
    }
    std::unique_ptr<nyan::RandomAccessFile> open(const std::string& name) const override {
        std::string want = nyan::toLowerAscii(name);
        for (const auto& [p, d] : files_) {
            if (nyan::toLowerAscii(p) == want) return std::make_unique<MemoryFile>(d);
        }
        return nullptr;
    }
    std::string displayName() const override { return "memory"; }

private:
    std::map<std::string, Bytes> files_;
};

class ListedFolder final : public nyan::GameFolder {
public:
    explicit ListedFolder(std::vector<std::string> names) : names_(std::move(names)) {}
    std::vector<std::string> list() const override { return names_; }
    std::unique_ptr<nyan::RandomAccessFile> open(const std::string&) const override { return nullptr; }
    std::string displayName() const override { return "listed"; }

private:
    std::vector<std::string> names_;
};

const NpkKey kKey = [] {
    NpkKey k{};
    for (int i = 0; i < 32; ++i) k[i] = static_cast<uint8_t>(0xa0 + i * 7);
    return k;
}();

void encryptCbc(const Aes256& aes, Bytes& data, const uint8_t iv[16]) {
    uint8_t prev[16];
    std::memcpy(prev, iv, 16);
    for (size_t b = 0; b < data.size() / 16; ++b) {
        uint8_t* p = &data[16 * b];
        for (int i = 0; i < 16; ++i) p[i] ^= prev[i];
        aes.encryptBlock(p, p);
        std::memcpy(prev, p, 16);
    }
}

void put32(Bytes& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

// A 31-byte zstd frame of "Diesel Engine, Diesel Engine, Diesel Engine, Diesel Engine!" (59 bytes).
const uint8_t kZstdFrame[] = {0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x3b, 0xb5, 0x00, 0x00, 0x80, 0x44,
                              0x69, 0x65, 0x73, 0x65, 0x6c, 0x20, 0x45, 0x6e, 0x67, 0x69, 0x6e,
                              0x65, 0x2c, 0x20, 0x21, 0x01, 0x00, 0x88, 0x39, 0xeb};

const char kZstdText[] = "Diesel Engine, Diesel Engine, Diesel Engine, Diesel Engine!";

struct FakeEntry {
    std::string name;
    Bytes data;          // the file
    Bytes stored;        // what the segment holds before encryption (data, or a zstd frame)
    uint32_t size = 0;   // the segment's size field
};

// An NPK3 archive as the games' packer writes it (one segment per entry).
Bytes makeNpk(const std::vector<FakeEntry>& entries) {
    Aes256 aes(kKey);
    uint8_t iv[16];
    for (int i = 0; i < 16; ++i) iv[i] = static_cast<uint8_t>(i * 13 + 1);
    // Data first, to know the offsets: lay the index size out with a first pass.
    Bytes index;
    std::vector<Bytes> blobs;
    size_t indexSize = 0;
    for (int pass = 0; pass < 2; ++pass) {
        index.clear();
        blobs.clear();
        uint64_t offset = 0x20 + indexSize;
        for (const auto& e : entries) {
            Bytes blob = e.stored;
            blob.resize((blob.size() + 15) / 16 * 16, 0);
            index.push_back(1);
            index.push_back(static_cast<uint8_t>(e.name.size()));
            index.push_back(static_cast<uint8_t>(e.name.size() >> 8));
            index.insert(index.end(), e.name.begin(), e.name.end());
            put32(index, static_cast<uint32_t>(e.data.size()));
            auto digest = sha256(e.data);
            index.insert(index.end(), digest.begin(), digest.end());
            put32(index, 1);
            put32(index, static_cast<uint32_t>(offset));
            put32(index, static_cast<uint32_t>(offset >> 32));
            put32(index, static_cast<uint32_t>(blob.size()));
            put32(index, e.size);
            put32(index, static_cast<uint32_t>(e.data.size()));
            offset += blob.size();
            blobs.push_back(std::move(blob));
        }
        uint8_t pad = static_cast<uint8_t>(16 - index.size() % 16);
        index.insert(index.end(), pad, pad);
        indexSize = index.size();
    }
    encryptCbc(aes, index, iv);
    Bytes out = bytes("NPK3");
    put32(out, 1);
    out.insert(out.end(), iv, iv + 16);
    put32(out, static_cast<uint32_t>(entries.size()));
    put32(out, static_cast<uint32_t>(index.size()));
    out.insert(out.end(), index.begin(), index.end());
    for (auto& b : blobs) {
        encryptCbc(aes, b, iv);
        out.insert(out.end(), b.begin(), b.end());
    }
    return out;
}

FakeEntry plain(const std::string& name, const std::string& content, uint32_t extra = 0) {
    FakeEntry e{name, bytes(content), bytes(content), static_cast<uint32_t>(content.size()) + extra};
    return e;
}

void testCrypto() {
    // FIPS-197 appendix C.3.
    NpkKey key{};
    for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(i);
    Aes256 aes(key);
    Bytes pt = unhex("00112233445566778899aabbccddeeff");
    uint8_t ct[16], back[16];
    aes.encryptBlock(pt.data(), ct);
    CHECK_EQ(hex(ct, 16), std::string("8ea2b7ca516745bfeafc49904b496089"));
    aes.decryptBlock(ct, back);
    CHECK_EQ(hex(back, 16), std::string("00112233445566778899aabbccddeeff"));
    // CBC both ways over several blocks.
    Bytes data = bytes("0123456789abcdefFEDCBA9876543210the third block....");
    data.resize(48);
    Bytes copy = data;
    uint8_t iv[16] = {9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 6};
    encryptCbc(aes, data, iv);
    CHECK(data != copy);
    aes.decryptCbc(data.data(), 3, iv);
    CHECK(data == copy);

    auto h = sha256(bytes("abc"));
    CHECK_EQ(hex(h.data(), 32), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    h = sha256(bytes("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"));
    CHECK_EQ(hex(h.data(), 32), std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    h = sha256({});
    CHECK_EQ(hex(h.data(), 32), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}

void testNpk() {
    FakeEntry z{"media/z.txt", bytes(kZstdText), Bytes(kZstdFrame, kZstdFrame + sizeof kZstdFrame),
                static_cast<uint32_t>(sizeof kZstdFrame)};
    // A stored segment whose size field is above its unpacked size, as many of the games' are.
    Bytes npk = makeNpk({plain("Media/Script/Main.nut", "main script", 10), z, plain("empty.dat", "")});
    MemoryFile probe(npk);
    CHECK(NpkArchive::keyOpens(probe, kKey));
    NpkKey wrong = kKey;
    wrong[5] ^= 1;
    CHECK(!NpkArchive::keyOpens(probe, wrong));

    NpkArchive arc(std::make_unique<MemoryFile>(npk), "test.npk", kKey);
    CHECK_EQ(arc.entries().size(), size_t(3));
    const NpkEntry* main = arc.find(normalizeName("media/script/MAIN.NUT"));
    CHECK(main != nullptr);
    if (main) {
        CHECK_EQ(main->segments.size(), size_t(1));
        CHECK(!main->segments[0].compressed());
        CHECK_EQ(text(arc.read(*main)), std::string("main script"));
    }
    const NpkEntry* ze = arc.find("media/z.txt");
    CHECK(ze != nullptr);
    if (ze) {
        CHECK(ze->segments[0].compressed());
        Bytes got = arc.read(*ze);
        CHECK_EQ(text(got), std::string(kZstdText));
        CHECK(sha256(got) == ze->sha256);
    }
    CHECK_EQ(normalizeName("Media/CG/\xe7\xa9\xba.PNG"), std::string("media/cg/\xe7\xa9\xba.png"));

    bool threw = false;
    try {
        NpkArchive bad(std::make_unique<MemoryFile>(bytes("NPK2 not this one")), "bad.npk", kKey);
    } catch (const nyan::Error&) {
        threw = true;
    }
    CHECK(threw);

    // NPK2 (The Song of Saya): the same layout, version 2, packed segments raw deflate.
    Bytes text2 = bytes(kZstdText);
    Bytes deflated(256);
    z_stream zs{};
    deflateInit2(&zs, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
    zs.next_in = text2.data();
    zs.avail_in = static_cast<uInt>(text2.size());
    zs.next_out = deflated.data();
    zs.avail_out = static_cast<uInt>(deflated.size());
    deflate(&zs, Z_FINISH);
    deflated.resize(zs.total_out);
    deflateEnd(&zs);
    Bytes npk2 = makeNpk({plain("setting.ini", "[Init]\r\n"),
                          FakeEntry{"media/d.txt", text2, deflated, static_cast<uint32_t>(deflated.size())}});
    std::memcpy(npk2.data(), "NPK2", 4);
    npk2[4] = 2;
    MemoryFile probe2(npk2);
    CHECK(isNpkArchive(probe2));
    CHECK(NpkArchive::keyOpens(probe2, kKey));
    NpkArchive arc2(std::make_unique<MemoryFile>(npk2), "npk2.npk", kKey);
    const NpkEntry* de = arc2.find("media/d.txt");
    CHECK(de != nullptr && de->segments[0].compressed());
    if (de) {
        CHECK_EQ(text(arc2.read(*de)), std::string(kZstdText));
        CHECK_EQ(text(arc2.readSegment(*de, 0)), std::string(kZstdText));
    }
    // A version other than the one each magic goes with is not read.
    npk2[4] = 1;
    CHECK(!isNpkArchive(MemoryFile(npk2)));
}

void testArchivesOrder() {
    MemoryFolder f;
    f.add("script.npk", makeNpk({plain("media/script/main.nut", "base"), plain("media/a.txt", "script a")}));
    f.add("system.npk", makeNpk({plain("setting.ini", "[Init]\r\nSCREEN_WIDTH=1024\r\n"), plain("media/a.txt", "system a")}));
    f.add("cg.npk", makeNpk({plain("media/cg/x.png", "old x")}));
    f.add("3d.npk", makeNpk({plain("media/3d/m.mdl", "model")}));
    f.add("patch/patch002.npk", makeNpk({plain("media/cg/x.png", "x from 002"), plain("media/cg/y.png", "y 002")}));
    f.add("patch/PATCH001.npk", makeNpk({plain("media/cg/x.png", "x from 001"), plain("media/cg/y.png", "y 001")}));
    auto order = mountList(f);
    CHECK_EQ(order.size(), size_t(6));
    if (order.size() == 6) {
        CHECK_EQ(order[0], std::string("script.npk"));
        CHECK_EQ(order[1], std::string("3d.npk"));  // TokyoNecro_en.exe's list
        CHECK_EQ(order[2], std::string("cg.npk"));
        CHECK_EQ(order[3], std::string("system.npk"));
        CHECK_EQ(order[4], std::string("patch/patch001.npk"));
        CHECK_EQ(order[5], std::string("patch/patch002.npk"));
    }
    Archives a(f, kKey);
    CHECK_EQ(text(*a.read("media/cg/x.png")), std::string("x from 002"));
    CHECK_EQ(text(*a.read("MEDIA/CG/Y.PNG")), std::string("y 002"));
    CHECK_EQ(text(*a.read("media/a.txt")), std::string("system a"));  // system mounted after script
    CHECK(!a.read("media/none.txt").has_value());
}

void testSettingIni() {
    SettingIni ini(bytes("[Init]\r\nSCREEN_WIDTH=1024\r\nSCREEN_HEIGHT=576\r\nWINDOW_NAME=\"A # B\"\r\n"
                         "#DOCKING=0#comment\r\nDOCKING=1#\x83h\x83" "b\x83N\r\nCODE_PAGE=\"UTF8\"\r\n\r\n[Font]\r\n"
                         "Droid Serif=\"media/font/DroidSerif-Regular.ttf\"\r\nOpen Sans=\"media/font/o.ttf\"\r\n"));
    CHECK_EQ(ini.getInt("init", "SCREEN_WIDTH", 0), 1024);
    CHECK_EQ(ini.getInt("Init", "screen_height", 0), 576);
    CHECK_EQ(*ini.get("Init", "WINDOW_NAME"), std::string("A # B"));
    CHECK_EQ(ini.getInt("Init", "DOCKING", -1), 1);
    CHECK_EQ(*ini.get("Init", "CODE_PAGE"), std::string("UTF8"));
    auto fonts = ini.section("Font");
    CHECK_EQ(fonts.size(), size_t(2));
    if (fonts.size() == 2) {
        CHECK_EQ(fonts[0].first, std::string("Droid Serif"));
        CHECK_EQ(fonts[1].second, std::string("media/font/o.ttf"));
    }
    // The Song of Saya's begins with a UTF-8 byte-order mark, which the exes' reader skips.
    SettingIni bom(bytes("\xEF\xBB\xBF[Init]\r\nSCREEN_WIDTH=1280\r\nSCREEN_HEIGHT=960\r\nWINDOW_NAME=\"Song of Saya\"\r\n"));
    CHECK_EQ(bom.getInt("Init", "SCREEN_WIDTH", 0), 1280);
    CHECK_EQ(bom.getInt("Init", "SCREEN_HEIGHT", 0), 960);
    CHECK_EQ(*bom.get("Init", "WINDOW_NAME"), std::string("Song of Saya"));
}

// A minimal i386 PE whose .text builds `key` on the stack as the games' exes do.
Bytes makeExe(const NpkKey& key) {
    Bytes code = {0x55, 0x8b, 0xec};  // push ebp; mov ebp, esp
    // A decoy run with the wrong values, then the real one with an xor in between, as in the exes.
    for (int i = 0; i < 8; ++i) {
        code.insert(code.end(), {0xc7, 0x45, static_cast<uint8_t>(0x90 + 4 * i)});
        put32(code, 0x11111111u * i);
    }
    code.insert(code.end(), {0x90, 0x90});
    for (int i = 0; i < 8; ++i) {
        code.insert(code.end(), {0xc7, 0x45, static_cast<uint8_t>(0xd0 + 4 * i)});
        code.insert(code.end(), key.begin() + 4 * i, key.begin() + 4 * i + 4);
        if (i == 0) code.insert(code.end(), {0x33, 0xff});
    }
    code.push_back(0xc3);
    Bytes exe(0x400, 0);
    exe[0] = 'M';
    exe[1] = 'Z';
    writeLE32(&exe[0x3c], 0x80);
    std::memcpy(&exe[0x80], "PE\0\0", 4);
    exe[0x84] = 0x4c;
    exe[0x85] = 0x01;  // i386
    exe[0x86] = 1;     // one section
    writeLE32(&exe[0x88], 0x5cd1454d);
    exe[0x94] = 0xe0;  // optional header size
    writeLE32(&exe[0x98 + 0x1c], 0x400000);
    size_t sh = 0x98 + 0xe0;
    std::memcpy(&exe[sh], ".text", 5);
    writeLE32(&exe[sh + 8], static_cast<uint32_t>(code.size()));
    writeLE32(&exe[sh + 12], 0x1000);
    writeLE32(&exe[sh + 16], static_cast<uint32_t>(code.size()));
    writeLE32(&exe[sh + 20], 0x400);
    std::string imp = "Mware.dll";
    std::memcpy(&exe[0x300], imp.data(), imp.size());
    exe.insert(exe.end(), code.begin(), code.end());
    return exe;
}

// An exe whose image holds the names one column of the natives table lists, and `more`.
ExeInfo exeWithNames(const std::string& fileName, NativeExe column, const std::vector<std::string>& more) {
    ExeInfo exe;
    exe.fileName = fileName;
    auto put = [&](const std::string& name) {
        exe.image.insert(exe.image.end(), name.begin(), name.end());
        exe.image.push_back(0);
    };
    auto list = [&](const NativeName* n) {
        for (; n->name[0]; ++n) {
            if (nativeAddress(*n, column) != 0) put(n->name);
        }
    };
    list(kGlobals);
    for (const NativeClass* c = kNativeClasses; c->name[0]; ++c) {
        if (c->registered) list(c->methods);
    }
    for (const auto& name : more) put(name);
    return exe;
}

const NativeName* findMethod(const std::string& className, const std::string& name) {
    for (const NativeClass* c = kNativeClasses; c->name[0]; ++c) {
        if (className != c->name) continue;
        for (const NativeName* m = c->methods; m->name[0]; ++m) {
            if (name == m->name) return m;
        }
    }
    return nullptr;
}

void testNativeColumn() {
    const NativeName* emitterMove = findMethod("SQParticle", "getEmitterMove");
    CHECK(emitterMove != nullptr);
    if (!emitterMove) return;
    // The exe the table was read from: the column of its file name, and nothing beyond it.
    NativeColumn retail = nativeColumn(exeWithNames("mojika_en.exe", NativeExe::Mojika, {"getEmitterMove"}));
    CHECK(retail.exe == NativeExe::Mojika && retail.exact);
    CHECK(!retail.registers(*emitterMove));
    // A trial with the same name from another state of the engine: the nearest column, and the names
    // it holds.
    NativeColumn trial = nativeColumn(exeWithNames("mojika_Trial.exe", NativeExe::SweetPool, {"IsEcoMode", "setLayerParameter"}));
    CHECK(trial.exe == NativeExe::SweetPool);
    CHECK(trial.registers(*emitterMove));
    // A file name the table does not know.
    NativeColumn renamed = nativeColumn(exeWithNames("slowdamage_trial.exe", NativeExe::SlowDamage, {}));
    CHECK(renamed.exe == NativeExe::SlowDamage);
    CHECK(!renamed.registers(*emitterMove));
    // An exe with none of the names: every native, as before.
    ExeInfo other;
    other.fileName = "game_en.exe";
    other.image = Bytes(64, 0);
    CHECK(nativeColumn(other).exe == NativeExe::Unknown);
    CHECK(nativeColumn(other).registers(*emitterMove));
}

void testExeKey() {
    MemoryFolder f;
    f.add("game_en.exe", makeExe(kKey));
    f.add("other.exe", bytes("MZ not a game exe"));
    f.add("system.npk", makeNpk({plain("setting.ini", "[Init]\r\nSCREEN_WIDTH=1024\r\n")}));
    auto exe = findExe(f);
    CHECK(exe.has_value());
    if (!exe) return;
    CHECK_EQ(exe->fileName, std::string("game_en.exe"));
    CHECK_EQ(exe->timestamp, 0x5cd1454du);
    CHECK_EQ(exe->offsetOf(0x401000), std::optional<size_t>(0x400));
    auto probe = f.open("system.npk");
    CHECK(findArchiveKey(*exe, *probe) == kKey);
    MemoryFolder none;
    none.add("readme.txt", bytes("no exe"));
    CHECK(!findExe(none).has_value());
}

void testDetectionSynthetic() {
    using nyan::Engine;
    MemoryFolder d;
    d.add("script.npk", makeNpk({plain("media/script/main.nut", "x")}));
    d.add("system.npk", makeNpk({plain("setting.ini", "")}));
    CHECK_EQ(nyan::detectEngine(d), std::optional{Engine::Diesel});
    // Not an archive at all: not Diesel. (NPK2 archives are: The Song of Saya, testNpk.)
    MemoryFolder npk2;
    npk2.add("script.npk", bytes("NPK2 older archives"));
    npk2.add("system.npk", bytes("NPK2"));
    CHECK(nyan::detectEngine(npk2) != std::optional{Engine::Diesel});
    CHECK(nyan::detectEngine(ListedFolder({"script.npk", "system.npk"})) != std::optional{Engine::Diesel});
    CHECK_EQ(nyan::detectEngine(ListedFolder({"scene.int", "image.int"})), std::optional{Engine::CatSystem2});
    CHECK_EQ(std::string(nyan::engineName(Engine::Diesel)), std::string("Diesel"));
}

void testEasingAndAction() {
    // Curve 0 is linear, 1 quadratic in (muramasa_en.exe 0x430550, 0x4306b0).
    CHECK_EQ(easing(0, 10.0f, 20.0f, 100.0f, 25.0f), 12.5f);
    CHECK_EQ(easing(1, 0.0f, 100.0f, 100.0f, 50.0f), 25.0f);
    CHECK_EQ(easing(500, 10.0f, 20.0f, 100.0f, 25.0f), 12.5f);  // out of range: curve 0
    // Every curve starts at src and ends at dst: the elastic ones (65..80) within their 2^-10 residue,
    // the rest within float rounding. (Checks the lifting too: a broken branch gave 0 at mid-run.)
    int bad = 0;
    for (int i = 0; i < 161; ++i) {
        for (int t = 0; t <= 1000; t += 50) {
            float v = easing(i, 3.0f, 7.0f, 1000.0f, static_cast<float>(t));
            if (!std::isfinite(v) || v < 1.0f || v > 9.0f) ++bad;
        }
        float a = easing(i, 3.0f, 7.0f, 1000.0f, 0.0f), b = easing(i, 3.0f, 7.0f, 1000.0f, 1000.0f);
        if (std::fabs(a - 3.0f) > 5e-3f || std::fabs(b - 7.0f) > 5e-3f) ++bad;
    }
    CHECK_EQ(bad, 0);

    FrameClock clock;
    Action1D a;
    a.set(0.0f, 100.0f, 100, 0);
    CHECK(a.active);
    CHECK_EQ(a.now, 0.0f);
    // 60 frames a second: 16 / 17 ms steps, each frame's speed from its own length.
    uint32_t frame = 0;
    auto tick = [&] {
        ++frame;
        clock.setTime(frame * 1000 / 60);
        clock.beginFrame();
        a.step(clock);
    };
    tick();  // 16 ms since the clock's start: 16 * 0.06 * 16.666666 ~ 16
    CHECK(a.timer > 15.9f && a.timer < 16.1f);
    for (int i = 0; i < 10; ++i) tick();
    CHECK(!a.active);
    CHECK_EQ(a.now, 100.0f);
    CHECK_EQ(a.timer, 100.0f);
    // A zero time jumps to dst at once.
    Action1D b;
    b.set(5.0f, 9.0f, 0, 3);
    CHECK(!b.active);
    CHECK_EQ(b.now, 9.0f);
    // finish() jumps to dst; power scales now.
    Action1D c;
    c.setPower(2.0f);
    c.set(1.0f, 4.0f, 1000, 0);
    CHECK(c.finish());
    CHECK_EQ(c.now, 8.0f);
    CHECK(!c.finish());
}

// The save store (case-insensitive paths, as on Windows) and Mware's compressed file format.
void testSaveStore() {
    auto store = makeMemorySaveStore();
    Bytes data = {1, 2, 3};
    CHECK(store->write("Common/Val.npf", data));
    CHECK(store->exists("common/VAL.NPF"));
    CHECK(store->isDirectory("COMMON"));
    CHECK(store->read("common/val.npf") == data);
    CHECK(store->remove("COMMON/val.npf"));
    CHECK(!store->exists("common/val.npf"));
    CHECK(!store->read("missing").has_value());

    // MWCF: a header, then blocks; ours are zstd frames of raw blocks (128 KB each at most).
    Bytes big(300000);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint8_t>(i * 7 + (i >> 9));
    Bytes packed = encodeCompressedFile(big);
    CHECK(std::memcmp(packed.data(), "MWCF", 5) == 0);
    CHECK(std::memcmp(packed.data() + 9, "BLCK", 5) == 0);
    auto back = decodeCompressedFile(packed);
    CHECK(back.has_value() && *back == big);
    Bytes empty;
    auto none = decodeCompressedFile(encodeCompressedFile(empty));
    CHECK(none.has_value() && none->empty());
    packed[0] = 'X';
    CHECK(!decodeCompressedFile(packed).has_value());
}

// Mware's keyboard and mouse queues and the task's key repeat.
void testInput() {
    CHECK_EQ(keyCodeForVk(0x41), 0x1e);  // A
    CHECK_EQ(keyCodeForVk(0x0d), 0x1c);  // Return
    CHECK_EQ(keyCodeForVk(0x12), 0xb8);  // Alt: right Alt's code
    CHECK_EQ(keyCodeForVk(0x26), 0xc8);  // Up
    CHECK_EQ(keyCodeForVk(0xff), 0);

    Keyboard kb;
    kb.keyDown(0x1c);
    CHECK_EQ(kb.state(0x1c), 1);  // before any update: just pressed
    kb.update();
    CHECK_EQ(kb.state(0x1c), 1);
    CHECK(kb.isDown(0x1c, true));
    kb.update();
    CHECK_EQ(kb.state(0x1c), 2);  // held
    CHECK(kb.isDown(0x1c, false) && !kb.isDown(0x1c, true));
    kb.keyDown(0x1c);  // auto-repeat adds nothing
    kb.keyUp(0x1c);
    CHECK(kb.isUp(0x1c));  // the seen press gives way to the release
    kb.update();
    CHECK(kb.isUp(0x1c) && kb.state(0x1c) == 3);
    kb.update();
    CHECK_EQ(kb.state(0x1c), 0);
    // A tap between two updates: the press shows for a frame, then the release.
    kb.keyDown(0x39);
    kb.keyUp(0x39);
    kb.update();
    CHECK_EQ(kb.state(0x39), 1);
    kb.update();
    CHECK_EQ(kb.state(0x39), 2);  // the press counts on while the release waits behind it
    kb.update();
    CHECK(kb.isUp(0x39));
    kb.update();
    kb.update();
    CHECK_EQ(kb.state(0x39), 0);
    // Right-hand modifiers ask about the left-hand key; getKeyState takes the code as given.
    kb.keyDown(0x38);
    kb.update();
    CHECK(kb.isDown(0xb8, false));
    CHECK_EQ(kb.state(0xb8), 0);
    kb.releaseAll();
    kb.update();
    kb.update();
    CHECK_EQ(kb.state(0x38), 0);

    // Key repeat: true at once, then not within the interval, then again; a release resets it.
    Keyboard k2;
    KeyRepeat rep;
    k2.keyDown(0x1c);
    k2.update();
    uint32_t now = 1000;
    rep.update(k2, now);
    CHECK(rep.isKeyDown(k2, 0x1c, now, 100));
    k2.update();
    now += 50;
    rep.update(k2, now);
    CHECK(!rep.isKeyDown(k2, 0x1c, now, 100));
    now += 120;
    rep.update(k2, now);
    CHECK(rep.isKeyDown(k2, 0x1c, now, 100));

    Mouse m;
    m.moveTo(10, 20);
    m.update();
    CHECK(m.x() == 10 && m.y() == 20 && m.moveX() == 10);
    m.moveTo(15, 18);
    m.update();
    CHECK(m.moveX() == 5 && m.moveY() == -2);
    CHECK_EQ(m.buttonState(Mouse::Left), 0);
    m.button(Mouse::Left, true);
    m.update();
    CHECK_EQ(m.buttonState(Mouse::Left), 2);
    m.update();
    CHECK_EQ(m.buttonState(Mouse::Left), 3);
    m.button(Mouse::Left, false);
    m.update();
    CHECK_EQ(m.buttonState(Mouse::Left), 1);
    m.update();
    CHECK_EQ(m.buttonState(Mouse::Left), 0);
    CHECK_EQ(m.wheelState(), 4);
    m.wheel(120);
    m.update();
    CHECK_EQ(m.wheelState(), 6);
    m.update();
    CHECK_EQ(m.wheelState(), 4);
    m.wheel(-120);
    CHECK_EQ(m.wheelState(), 5);
    // clearMouseInput hides buttons until every queue is empty.
    m.update();
    m.button(Mouse::Right, true);
    m.clear();
    m.update();
    CHECK_EQ(m.buttonState(Mouse::Right), 0);
    m.button(Mouse::Right, false);
    m.update();
    m.update();
    m.update();
    m.button(Mouse::Right, true);
    m.update();
    CHECK_EQ(m.buttonState(Mouse::Right), 2);
}

// system.dat: the fields, the launcher's options, and the reader's fallbacks.
void testSystemConfig() {
    SystemConfig a;
    a.setLauncherOptionCount(3);
    a.fullScreen = 1;
    a.frameRate = 30;
    a.unknown68 = 1.5f;
    a.launcherOptions[1] = 1;
    a.launcherOptions[2] = 1;
    Bytes file = a.serialize();
    CHECK_EQ(file.size(), size_t(7 + 4 + 8 + 18 * 4 + 9 + 3 * 4));
    SystemConfig b;
    b.setLauncherOptionCount(3);
    b.deserialize(file);
    CHECK(b.userSetting == 1 && b.fullScreen == 1 && b.frameRate == 30 && b.unknown68 == 1.5f);
    CHECK(b.launcherOptions == a.launcherOptions);
    // A two-option exe reading a three-option file takes the first two.
    SystemConfig c;
    c.deserialize(file);
    CHECK(c.launcherOptions.size() == 2 && c.launcherOptions[1] == 1);
    // A bad header: the reader's fallbacks, and no user setting.
    file[0] = 'X';
    SystemConfig d;
    d.useHDR = 1;
    d.deserialize(file);
    CHECK(d.userSetting == 0 && d.useHDR == 0 && d.antiAliasType == 2 && d.pointLightNum == 4);
    SystemConfig e;
    e.applyPreset(3);
    CHECK(e.useShadow == 0 && e.pointLightNum == 2 && e.frameRate == 60);
}

// Mware's twister with signed shifts (values from a separate model of its decompiled code).
void testRandom() {
    MwareRandom r(12345);
    const int32_t first[] = {823399721, 1544576112, 334004963, 429909554, 1436439020};
    for (int32_t want : first) CHECK_EQ(r.next(), want);
    for (int i = 0; i < 695; ++i) r.next();
    CHECK_EQ(r.next(), 1594040317);  // after the second twist
    MwareRandom ri(777);
    const int32_t ints[] = {13, 7, 12, 7, 10, 7};
    for (int32_t want : ints) CHECK_EQ(ri.nextInt(5, 14), want);
    MwareRandom rf(777);
    const float floats[] = {2.8864097595214844f, 2.202864170074463f, 1.8322727680206299f};
    for (float want : floats) CHECK_EQ(rf.nextFloat(1.0f, 3.0f), want);
}

// The message text tokenizer (CTextTokenizer) on the markup the scripts use.
void testTextTokenizer() {
    auto t = tokenizeText("あ<RUBY text='かん'>漢</RUBY>字\n", true);
    CHECK(t.has_value() && t->size() == 1);
    if (t && t->size() == 1) {
        const auto& l = (*t)[0];
        CHECK_EQ(l.size(), size_t(5));
        if (l.size() == 5) {
            CHECK(l[0].name.empty() && l[0].text == "あ");
            CHECK(l[1].name == "RUBY" && l[1].attributes.size() == 1 && l[1].attributes[0].first == "TEXT" &&
                  l[1].attributes[0].second == "かん");
            CHECK(l[2].text == "漢");
            CHECK(l[3].name == "/RUBY" && l[3].text.empty());
            CHECK(l[4].text == "字\n");
        }
    }
    // Comment lines go; line breaks end lines (and stay in the last text); tags without
    // attributes; the input's last byte is text.
    t = tokenizeText("\r\n//comment\r\nabc<k>def\r\n\r\nxyz", true);
    CHECK(t.has_value() && t->size() == 4);
    if (t && t->size() == 4) {
        CHECK((*t)[0].size() == 1 && (*t)[0][0].text == "\n");
        CHECK((*t)[1].size() == 3 && (*t)[1][0].text == "abc" && (*t)[1][1].name == "K" && (*t)[1][2].text == "def\n");
        CHECK((*t)[2].size() == 1 && (*t)[2][0].text == "\n");
        CHECK((*t)[3].size() == 1 && (*t)[3][0].text == "xyz");
    }
    // <NAME=value> keeps the value as the tag's text; quoted attributes; '&' escapes.
    t = tokenizeText("<Wait=300><voice name='a b' file='c'>x&<y\n", true);
    CHECK(t.has_value() && t->size() == 1);
    if (t && t->size() == 1 && (*t)[0].size() == 3) {
        const auto& l = (*t)[0];
        CHECK(l[0].name == "WAIT" && l[0].text == "300");
        CHECK(l[1].name == "VOICE" && l[1].attributes.size() == 2 && l[1].attributes[0].second == "a b" &&
              l[1].attributes[1].first == "FILE" && l[1].attributes[1].second == "c");
        CHECK(l[2].text == "x<y\n");
    } else {
        CHECK(false);
    }
    auto keep = tokenizeText("x&<y\n", false);
    CHECK(keep && keep->size() == 1 && (*keep)[0].size() == 1 && (*keep)[0][0].text == "x&<y\n");
    // The ruby shorthand, and its failure when unclosed.
    t = tokenizeText("#{ろまん}浪漫#だ\n", true);
    CHECK(t && t->size() == 1 && (*t)[0].size() == 4 && (*t)[0][0].name == "RUBY" &&
          (*t)[0][0].attributes[0].second == "ろまん" && (*t)[0][1].text == "浪漫" && (*t)[0][2].name == "/RUBY");
    CHECK(!tokenizeText("#{abc", true).has_value());
    CHECK(!tokenizeText("#{abc}def", true).has_value());
    // A '<' inside a tag drops the line, tokens read before it too.
    t = tokenizeText("ab<c<d>ef\ngh\n", true);
    CHECK(t && t->size() == 1 && (*t)[0].size() == 1 && (*t)[0][0].text == "gh\n");
    CHECK_EQ(countUtf16Units("a\tb\r\nあ\U0001F600"), 5);
    CHECK_EQ(countUtf16Units("\xff"), 1);
}

// Ogg Vorbis lengths from the identification header and the last page's granule position.
void testOggInfo() {
    auto page = [](int64_t granule, const Bytes& body) {
        Bytes p = {'O', 'g', 'g', 'S', 0, 0};
        for (int i = 0; i < 8; ++i) p.push_back(static_cast<uint8_t>(granule >> (8 * i)));
        p.resize(26, 0);
        p.push_back(1);
        p.push_back(static_cast<uint8_t>(body.size()));
        p.insert(p.end(), body.begin(), body.end());
        return p;
    };
    Bytes id = {1, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, 2, 0x44, 0xac, 0, 0, 0, 0, 0, 0};
    Bytes file = page(0, id);
    Bytes more = page(44100 * 3 + 22050, Bytes(10, 0));
    file.insert(file.end(), more.begin(), more.end());
    auto info = readOggInfo(file);
    CHECK(info && info->sampleRate == 44100 && info->channels == 2 && info->milliseconds() == 3500);
    CHECK(!readOggInfo(Bytes(40, 0)).has_value());
    // From the file without reading it whole (SQSound.create): the same as from all of it, for a file
    // too large to read whole, its last page without a granule position (-1), a byte after its last
    // page (read whole then), a body that runs past the end, and a short file.
    auto same = [](const Bytes& f) {
        auto a = readSoundInfo(nyan::ByteSpan(f));
        auto b = readSoundInfo(MemoryFile(f));
        return a.has_value() == b.has_value() && (!a || (a->sampleRate == b->sampleRate && a->samples == b->samples && a->channels == b->channels));
    };
    Bytes big = page(0, id);
    for (int i = 1; i <= 800; ++i) {
        Bytes p = page(i * 1000, Bytes(250, static_cast<uint8_t>(i)));
        big.insert(big.end(), p.begin(), p.end());
    }
    Bytes last = page(-1, Bytes(30, 0));
    big.insert(big.end(), last.begin(), last.end());
    CHECK(big.size() > 2 * (27 + 255 + 255 * 255));
    CHECK(same(big) && readSoundInfo(MemoryFile(big))->samples == 800000);
    Bytes junk = big;
    junk.push_back(7);
    CHECK(same(junk) && readSoundInfo(MemoryFile(junk))->samples == 800000);
    Bytes cut(big.begin(), big.end() - 10);
    CHECK(same(cut) && readSoundInfo(MemoryFile(cut))->samples == 800000);
    CHECK(same(file) && same(Bytes(40, 0)));
}

// A made-up FLAC stream: STREAMINFO, then `blocks` frames of 256 stereo 16-bit samples stored
// verbatim (left n * 10, right -n * 10 for sample n).
Bytes makeFlac(int blocks) {
    const int kBlock = 256;
    int64_t total = static_cast<int64_t>(blocks) * kBlock;
    Bytes f = {'f', 'L', 'a', 'C', 0x80, 0, 0, 34};
    f.push_back(kBlock >> 8), f.push_back(kBlock & 0xff), f.push_back(kBlock >> 8), f.push_back(kBlock & 0xff);
    for (int i = 0; i < 6; ++i) f.push_back(0);  // frame sizes unknown
    uint32_t rate = 44100;
    f.push_back(static_cast<uint8_t>(rate >> 12));
    f.push_back(static_cast<uint8_t>(rate >> 4));
    f.push_back(static_cast<uint8_t>(((rate & 0xf) << 4) | (1 << 1) | (15 >> 4)));  // 2 channels, 16 bits
    f.push_back(static_cast<uint8_t>(((15 & 0xf) << 4) | ((total >> 32) & 0xf)));
    for (int s = 24; s >= 0; s -= 8) f.push_back(static_cast<uint8_t>(total >> s));
    for (int i = 0; i < 16; ++i) f.push_back(0);  // no MD5
    auto crc8 = [](const uint8_t* p, size_t n) {
        uint8_t c = 0;
        for (size_t i = 0; i < n; ++i) {
            c ^= p[i];
            for (int k = 0; k < 8; ++k) c = static_cast<uint8_t>(c & 0x80 ? (c << 1) ^ 0x07 : c << 1);
        }
        return c;
    };
    auto crc16 = [](const uint8_t* p, size_t n) {
        uint16_t c = 0;
        for (size_t i = 0; i < n; ++i) {
            c ^= static_cast<uint16_t>(p[i] << 8);
            for (int k = 0; k < 8; ++k) c = static_cast<uint16_t>(c & 0x8000 ? (c << 1) ^ 0x8005 : c << 1);
        }
        return c;
    };
    for (int b = 0; b < blocks; ++b) {
        size_t start = f.size();
        // Fixed block size, block size from the 8-bit field, 44.1 kHz, two independent channels.
        f.insert(f.end(), {0xff, 0xf8, 0x69, 0x18, static_cast<uint8_t>(b), kBlock - 1});
        f.push_back(crc8(&f[start], f.size() - start));
        for (int c = 0; c < 2; ++c) {
            f.push_back(0x02);  // verbatim, no wasted bits
            for (int i = 0; i < kBlock; ++i) {
                int n = b * kBlock + i;
                auto v = static_cast<int16_t>(c == 0 ? n * 10 : -n * 10);
                f.push_back(static_cast<uint8_t>(static_cast<uint16_t>(v) >> 8));
                f.push_back(static_cast<uint8_t>(v & 0xff));
            }
        }
        uint16_t c16 = crc16(&f[start], f.size() - start);
        f.push_back(static_cast<uint8_t>(c16 >> 8));
        f.push_back(static_cast<uint8_t>(c16 & 0xff));
    }
    return f;
}

// FLAC: the length from STREAMINFO, and the mixer's decoder reading it in order and after seeks.
void testFlac() {
    Bytes flac = makeFlac(4);
    auto info = readFlacInfo(flac);
    CHECK(info && info->sampleRate == 44100 && info->channels == 2 && info->samples == 1024);
    CHECK(readSoundInfo(flac).has_value());
    CHECK(!readFlacInfo(Bytes(60, 0)).has_value());
    if (!nyan::media::FfmpegVideo::available()) return;
    auto dec = nyan::media::AudioDecoder::open(std::make_shared<const Bytes>(flac));
    CHECK(dec != nullptr);
    if (!dec) return;
    CHECK(dec->channels() == 2 && dec->sampleRate() == 44100 && dec->frames() == 1024);
    std::vector<float> all;
    float tmp[300 * 2];
    while (int got = dec->read(tmp, 300)) all.insert(all.end(), tmp, tmp + got * 2);
    CHECK_EQ(all.size(), size_t{2048});
    bool exact = all.size() == 2048;
    for (size_t n = 0; n < all.size() / 2 && exact; ++n)
        exact = all[n * 2] == static_cast<float>(n * 10) / 32768.0f && all[n * 2 + 1] == -static_cast<float>(n * 10) / 32768.0f;
    CHECK(exact);
    for (int64_t at : {600, 100, 1000, 0, 700}) {
        CHECK(dec->seek(at));
        int got = dec->read(tmp, 3);
        CHECK(got == 3 && tmp[0] == static_cast<float>(at * 10) / 32768.0f && tmp[4] == static_cast<float>((at + 2) * 10) / 32768.0f);
    }
    CHECK(!nyan::media::AudioDecoder::open(std::make_shared<const Bytes>(Bytes(64, 0))));
    // Read from the file as it decodes: the same samples, and its length from the first 42 bytes.
    auto fromFile = nyan::media::AudioDecoder::open(std::shared_ptr<const nyan::RandomAccessFile>(std::make_shared<MemoryFile>(flac)));
    CHECK(fromFile && fromFile->frames() == 1024);
    if (!fromFile) return;
    std::vector<float> again;
    while (int got = fromFile->read(tmp, 300)) again.insert(again.end(), tmp, tmp + got * 2);
    CHECK(again == all);
    CHECK(fromFile->seek(700) && fromFile->read(tmp, 1) == 1 && tmp[0] == 7000.0f / 32768.0f);
    auto fileInfo = readSoundInfo(MemoryFile(flac));
    CHECK(fileInfo && fileInfo->samples == 1024 && fileInfo->sampleRate == 44100);
}

// An AVI header list (made up): the video stream's BITMAPINFOHEADER size and FOURCC, an audio
// stream listed, the length the longest stream's (DirectShow's graph duration); an ASF reader
// refuses it.
void testAviInfo() {
    auto le = [](Bytes& b, uint32_t v) {
        for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    auto chunk = [&](const char* id, const Bytes& body) {
        Bytes c(id, id + 4);
        le(c, static_cast<uint32_t>(body.size()));
        c.insert(c.end(), body.begin(), body.end());
        if (body.size() & 1) c.push_back(0);
        return c;
    };
    auto list = [&](const char* type, const std::vector<Bytes>& parts) {
        Bytes body(type, type + 4);
        for (const auto& p : parts) body.insert(body.end(), p.begin(), p.end());
        return chunk("LIST", body);
    };
    Bytes avih(56, 0);
    avih[32] = 64, avih[36] = 48;  // the main header's size: used only without a stream's
    auto strh = [&](const char* type, uint32_t scale, uint32_t rate, uint32_t length) {
        Bytes h(type, type + 4);
        h.resize(20, 0);
        le(h, scale), le(h, rate), le(h, 0), le(h, length);
        h.resize(56, 0);
        return chunk("strh", h);
    };
    Bytes bih;
    le(bih, 40), le(bih, 320), le(bih, static_cast<uint32_t>(-240)), le(bih, 0x00180001), le(bih, 0x31435657);
    bih.resize(40, 0);
    Bytes hdrl = list("hdrl", {chunk("avih", avih), list("strl", {strh("vids", 1001, 30000, 300), chunk("strf", bih)}),
                               list("strl", {strh("auds", 1, 44100, 441000), chunk("strf", Bytes(18, 0))})});
    Bytes file = {'R', 'I', 'F', 'F'};
    le(file, static_cast<uint32_t>(4 + hdrl.size()));
    file.insert(file.end(), {'A', 'V', 'I', ' '});
    file.insert(file.end(), hdrl.begin(), hdrl.end());
    MemoryFile f(file);
    auto info = readAviInfo(f);
    CHECK(info && info->width == 320 && info->height == 240 && info->videoCodec == 0x31435657 && info->hasAudio);
    CHECK(info && info->duration() == 100100000);  // 300 frames at 30000 / 1001: 10.01 s (audio 10 s)
    CHECK(!readAsfInfo(f).has_value() && readMovieInfo(f).has_value());
    // The audio stream longer than the picture: its end is the duration (10.1 s).
    Bytes hdrl2 = list("hdrl", {chunk("avih", avih), list("strl", {strh("vids", 1001, 30000, 300), chunk("strf", bih)}),
                                list("strl", {strh("auds", 1, 44100, 445410), chunk("strf", Bytes(18, 0))})});
    Bytes file2 = {'R', 'I', 'F', 'F'};
    le(file2, static_cast<uint32_t>(4 + hdrl2.size()));
    file2.insert(file2.end(), {'A', 'V', 'I', ' '});
    file2.insert(file2.end(), hdrl2.begin(), hdrl2.end());
    auto info2 = readAviInfo(MemoryFile(file2));
    CHECK(info2 && info2->duration() == 101000000 && info2->width == 320);
    CHECK(!readAviInfo(MemoryFile(Bytes(64, 0))).has_value());
}

// The curve limits (the tween setters': signed, 160 in Muramasa's generation and 60 in sweetpool.exe,
// a negative index kept; sweetpool.exe's native wrappers': unsigned, a negative one 0) and a tween's
// new power (sweetpool.exe's volume tweens): now is the power times the curve's value.
void testCurveLimitAndPower() {
    CHECK(limitCurve(160) == 160 && limitCurve(161) == 0 && limitCurve(-1) == -1);
    CHECK(limitCurve(60, 0x3c) == 60 && limitCurve(61, 0x3c) == 0 && limitCurve(-1, 0x3c) == -1);
    CHECK(limitCurveUnsigned(60, 0x3c) == 60 && limitCurveUnsigned(61, 0x3c) == 0 && limitCurveUnsigned(-1, 0x3c) == 0);
    Tween k(1, 0.0f);
    k.set({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 100, -1);
    CHECK(k.tempo == -1);
    k.set({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 100, 161);
    CHECK(k.tempo == 0);
    Tween t(1, 0.0f);
    t.set({0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f}, 0, 0);
    t.setPower(0.5f);
    CHECK(t.now[0] == 5.0f && t.nowNoPower[0] == 10.0f);
    t.set({0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f}, 100, 0);
    t.setTimer(50.0f);
    t.setPower(2.0f);
    CHECK(std::fabs(t.nowNoPower[0] - 5.0f) < 1e-5f && std::fabs(t.now[0] - 10.0f) < 1e-5f);
}

// Sprite quads (0x455b10 / 0x456400) and the hit test's point lookup (0x4584a0).
void testSpriteGeometry() {
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
    auto corner = [&](const SpriteQuad& q, size_t i, float x, float y) {
        return near(q.corner[i][0], x) && near(q.corner[i][1], y);
    };
    SpriteImage s;
    s.source = SpriteImage::Source::Color;
    s.srcW = 100, s.srcH = 50;
    s.move = Tween(3, 10.0f, 20.0f, 0.0f);
    auto q = spriteQuad(s, 1280, 720);
    CHECK(q && corner(*q, 0, 10, 20) && corner(*q, 1, 110, 20) && corner(*q, 2, 10, 70) && corner(*q, 3, 110, 70));
    // Points back to (u, v); outside, none.
    auto uv = quadPointToUv(*q, 60, 45);
    CHECK(uv && near((*uv)[0], 0.5f) && near((*uv)[1], 0.5f));
    uv = quadPointToUv(*q, 10, 70);
    CHECK(uv && near((*uv)[0], 0.0f) && near((*uv)[1], 1.0f));
    CHECK(!quadPointToUv(*q, 5, 5));
    CHECK(!quadPointToUv(*q, 111, 30));
    // Scaled about the centre (the default anchor).
    s.scale = Tween(2, 2.0f, 2.0f);
    q = spriteQuad(s, 1280, 720);
    CHECK(q && corner(*q, 0, -40, -5) && corner(*q, 3, 160, 95));
    // A quarter turn about z: the top-left corner goes to the top right (clockwise on the screen).
    s.scale = Tween(2, 1.0f, 1.0f);
    s.rotate = Tween(3, 0.0f, 0.0f, 90.0f);  // degrees, as Mware's RotationZXY takes them
    q = spriteQuad(s, 1280, 720);
    CHECK(q && corner(*q, 0, 85, -5) && corner(*q, 3, 35, 95));
    // The anchor: centre (0, 0) turns about the top-left corner.
    s.centerX = s.centerY = 0.0f;
    q = spriteQuad(s, 1280, 720);
    CHECK(q && corner(*q, 0, 10, 20) && corner(*q, 2, -40, 20));
    // A child is placed in its parent's part, from its top-left corner.
    SpriteImage parent;
    parent.srcW = parent.srcH = 200;
    parent.move = Tween(3, 100.0f, 100.0f, 0.0f);
    SpriteImage child;
    child.srcW = child.srcH = 20;
    child.move = Tween(3, 10.0f, 10.0f, 0.0f);
    child.setParent(&parent);
    q = spriteQuad(child, 1280, 720);
    CHECK(q && corner(*q, 0, 110, 110) && corner(*q, 3, 130, 130));
    child.setParent(nullptr);
    // A corner moved bends the quad; the others stay.
    SpriteImage b;
    b.srcW = 100, b.srcH = 50;
    b.vertexMove[0] = Tween(2, 10.0f, 0.0f);
    q = spriteQuad(b, 1280, 720);
    CHECK(q && corner(*q, 0, 10, 0) && corner(*q, 1, 100, 0) && corner(*q, 2, 0, 50) && corner(*q, 3, 100, 50));
    uv = q ? quadPointToUv(*q, 55, 25) : std::nullopt;
    CHECK(uv.has_value());
    CHECK(q && !quadPointToUv(*q, 5, 1));

    // Through a camera (setCamera with a depth): the position is scaled with the quad and kept
    // in the screen's pixels where the depth sits (0x455f9f / 0x456081): eye at z -200, fov 90,
    // depth 200 draws a sprite at z 0 at its pixel place and size.
    {
        auto cam = std::make_shared<CameraView>();
        cam->made = true;
        cam->fov = 90.0f, cam->aspect = 1280.0f / 720.0f, cam->nearZ = 1.0f, cam->farZ = 2000.0f;
        cam->eye = {0.0f, 0.0f, -200.0f}, cam->target = {0.0f, 0.0f, 0.0f};
        SpriteImage c;
        c.srcW = 300, c.srcH = 100;
        c.move = Tween(3, 250.0f, 400.0f, 0.0f);
        c.camera = cam;
        float sc = 2.0f * 200.0f / 720.0f;  // 2 tan(45) depth / screen height
        c.sourceScale = {sc, sc, sc};
        auto cq = spriteQuad(c, 1280, 720);
        auto close = [](float a, float b) { return std::fabs(a - b) < 0.05f; };
        CHECK(cq && close(cq->corner[0][0], 250) && close(cq->corner[0][1], 400) && close(cq->corner[3][0], 550) &&
              close(cq->corner[3][1], 500));
        // The anchor is scaled with the quad (0x455bd1): turned 180 degrees about its top left
        // corner, the sprite stays hinged at its pixel place.
        c.centerX = 0.0f, c.centerY = 0.0f;
        c.rotate = Tween(3, 0.0f, 0.0f, 180.0f);
        auto rq = spriteQuad(c, 1280, 720);
        CHECK(rq && close(rq->corner[0][0], 250) && close(rq->corner[0][1], 400) && close(rq->corner[3][0], -50) &&
              close(rq->corner[3][1], 300));
    }

    // Action compatible mode: quaternions about X, then Y, then Z (Mware's product other * this):
    // (1, 0, 0) turned -90 degrees about X stays, then -90 about Z goes to (0, -1, 0) (Z first would
    // give (0, 0, 1)).
    nyan::diesel::Placement pl;
    pl.width = pl.height = 0.0f;
    pl.rotate = {90.0f, 0.0f, 90.0f};
    pl.quaternions = true;
    auto r = nyan::diesel::placementMatrix(pl, 0.0f, 0.0f).apply(1.0f, 0.0f, 0.0f);
    CHECK(near(r[0], 0.0f) && near(r[1], -1.0f) && near(r[2], 0.0f));
    // Any turn about all three axes is RotationX * RotationY * RotationZ on row vectors.
    pl.rotate = {25.0f, -40.0f, 70.0f};
    const float d2r = 0.0174532924f;
    const auto rq = nyan::diesel::placementMatrix(pl, 0.0f, 0.0f);
    const auto rm = nyan::diesel::Mat4::rotationX(-25.0f * d2r) * nyan::diesel::Mat4::rotationY(40.0f * d2r) *
                    nyan::diesel::Mat4::rotationZ(-70.0f * d2r);
    for (float v : {0.0f, 1.0f, 2.0f}) {
        auto a1 = rq.apply(1.0f + v, 2.0f - v, 3.0f * v), a2 = rm.apply(1.0f + v, 2.0f - v, 3.0f * v);
        CHECK(near(a1[0], a2[0]) && near(a1[1], a2[1]) && near(a1[2], a2[2]));
    }
    // Flat, the mode draws as the other.
    SpriteImage a;
    a.srcW = 100, a.srcH = 50;
    a.move = Tween(3, 10.0f, 20.0f, 0.0f);
    a.actionCompatible = 1;
    q = spriteQuad(a, 1280, 720);
    CHECK(q && corner(*q, 0, 10, 20) && corner(*q, 3, 110, 70) && near((*q).corner[0][2], 1.0f));
    // Turned about Y it has depth: w = 1 + z / 1000 about the anchor (here the centre, (60, 45)),
    // the near side larger. Corner x = +-50 goes to +-25 across and z = +-25 sqrt(3).
    a.rotate = Tween(3, 0.0f, 60.0f, 0.0f);
    q = spriteQuad(a, 1280, 720);
    const float zf = 25.0f * std::sqrt(3.0f) / 1000.0f;
    const float wl = 1.0f - zf, wr = 1.0f + zf;
    CHECK(q && near((*q).corner[0][0], 60.0f - 25.0f / wl) && near((*q).corner[0][1], 45.0f - 25.0f / wl) &&
          near((*q).corner[0][2], wl));
    CHECK(q && near((*q).corner[3][0], 60.0f + 25.0f / wr) && near((*q).corner[3][1], 45.0f + 25.0f / wr) &&
          near((*q).corner[3][2], wr));
    // With the anchor on the left edge the term's centre is not the anchor: the exe puts the anchor
    // over the half size, (-1, 0), through the world matrix, one pixel from the sprite's centre.
    a.centerX = 0.0f;
    q = spriteQuad(a, 1280, 720);
    auto nearish = [](float x, float y) { return std::fabs(x - y) < 1e-2f; };
    CHECK(q && nearish((*q).corner[0][0], 8.9143f) && nearish((*q).corner[0][1], 18.8921f) &&
          nearish((*q).corner[0][2], 0.95756f));
    CHECK(q && nearish((*q).corner[3][0], 58.9214f) && nearish((*q).corner[3][1], 68.9425f) &&
          nearish((*q).corner[3][2], 1.04417f));
    a.centerX = 0.5f;
    // Mode 0 draws the same turn flat (the eye's orthographic view).
    a.actionCompatible = 0;
    q = spriteQuad(a, 1280, 720);
    CHECK(q && near((*q).corner[0][0], 35.0f) && near((*q).corner[0][1], 20.0f) && near((*q).corner[0][2], 1.0f));
}

// CTextEnglish's layout (0x4ca640) with a font of fixed cells: letters 10 wide, a space 4, all 20
// high (the "ruby" font half that).
struct FixedFont final : nyan::diesel::TextFont {
    int unit;
    explicit FixedFont(int u) : unit(u) {}
    nyan::diesel::TextGlyph glyph(uint32_t code, bool) override {
        nyan::diesel::TextGlyph g;
        g.cellWidth = code == ' ' ? unit * 2 / 5 : unit;
        g.cellHeight = unit * 2;
        return g;
    }
    int height() const override { return unit * 2; }
};

void testTextLayout() {
    using nyan::diesel::TextLayout;
    using nyan::diesel::TextLayoutSettings;
    FixedFont main(10), ruby(5);
    auto xs = [](const TextLayout& l) {
        std::vector<int> out;
        for (const auto& c : l.chars) out.push_back(static_cast<int>(c.x));
        return out;
    };
    TextLayoutSettings s;
    s.fieldWidth = 1000, s.fieldHeight = 500;
    nyan::diesel::LineBreakTables breaks;
    TextLayout l;
    CHECK(l.layout("ab cd", "ab cd", main, ruby, s, breaks));
    CHECK((xs(l) == std::vector<int>{0, 10, 20, 24, 34}));
    CHECK(l.x == 44 && l.maxX == 44 && l.totalHeight == 20 && l.lines == 1);
    // Each unit read before a character holds it back 48 alpha units.
    CHECK(l.chars.size() == 5 && l.chars[4].shown == -192.0f && l.chars[4].typingStart == -192.0f);
    // A word that crosses the field goes to the next line; the trailing space may hang over.
    s.fieldWidth = 35;
    l.clear();
    CHECK(l.layout("ab cd", "ab cd", main, ruby, s, breaks));
    CHECK((xs(l) == std::vector<int>{0, 10, 20, 0, 10}));
    CHECK(l.chars[3].y == 20.0f && l.lines == 2 && l.x == 20 && l.maxX == 24);
    // Laid out again (an empty text): places change, the typing state stays.
    l.chars[0].shown = 255.0f;
    s.fieldWidth = 1000;
    CHECK(l.layout("", "ab cd", main, ruby, s, breaks));
    CHECK((xs(l) == std::vector<int>{0, 10, 20, 24, 34}) && l.chars[0].shown == 255.0f && l.chars[3].y == 0.0f);
    // A line break.
    l.clear();
    CHECK(l.layout("a\nb", "a\nb", main, ruby, s, breaks));
    CHECK(l.chars.size() == 2 && l.chars[1].x == 0.0f && l.chars[1].y == 20.0f);
    // CENTER ... /CENTER centres the run in the field; the pen goes after it.
    s.fieldWidth = 100;
    l.clear();
    CHECK(l.layout("<CENTER>ab</CENTER>", "", main, ruby, s, breaks));
    CHECK((xs(l) == std::vector<int>{40, 50}) && l.x == 60);
    // SMALL text takes the ruby font.
    l.clear();
    CHECK(l.layout("<SMALL>a</SMALL>b", "", main, ruby, s, breaks));
    CHECK(l.chars.size() == 2 && l.chars[0].small && l.chars[0].cellWidth == 5 && l.chars[1].x == 5.0f && !l.chars[1].small);
    // The pitch: setPitchSpace's second value before a half-width character, and before printed text.
    s.pitchHalf = 3;
    l.clear();
    CHECK(l.layout("ab", "ab", main, ruby, s, breaks));
    CHECK((xs(l) == std::vector<int>{0, 13}) && l.x == 23);
    l.pitchBeforePrint("c", s);
    CHECK(l.x == 26);
    // UTF-8 to UTF-16 as MultiByteToWideChar gives it.
    CHECK(nyan::diesel::utf8ToUtf16("a\xc3\xa9\xf0\x9f\x98\x80") == std::u16string(u"a\u00e9\U0001F600"));
    CHECK(nyan::diesel::utf8ToUtf16("\xff") == std::u16string(u"\ufffd"));

    // CText's Japanese layout (0x4d08c0): a character at a time, the pitch before each but a line's
    // first. create clears the text, which leaves +0x4d4 unset: its first character takes a pitch;
    // laid out again (an empty text) it does not.
    breaks.headOfLine = {0x3002};
    breaks.smallKana = {0x3063};
    breaks.endOfLine = {0x300c};
    TextLayout j;
    j.type = 0;
    s = TextLayoutSettings{};
    s.fieldWidth = 1000, s.fieldHeight = 500, s.pitchHalf = 3;
    j.clear();
    CHECK(j.layout("ab", "ab", main, ruby, s, breaks));
    CHECK((xs(j) == std::vector<int>{3, 16}) && j.x == 26);
    CHECK(j.layout("", "ab", main, ruby, s, breaks));
    CHECK((xs(j) == std::vector<int>{0, 13}));
    // A character that would cross the field starts the next line (no words) ...
    s.pitchHalf = 0, s.fieldWidth = 25;
    j.clear();
    CHECK(j.layout("abc", "abc", main, ruby, s, breaks));
    CHECK((xs(j) == std::vector<int>{0, 10, 0}) && j.chars[2].y == 20.0f && j.lines == 2);
    // ... unless a line may not begin with it (it hangs past the field), small kana too.
    j.clear();
    CHECK(j.layout("ab\xe3\x80\x82", "", main, ruby, s, breaks));  // 。
    CHECK((xs(j) == std::vector<int>{0, 10, 20}) && j.lines == 1);
    j.clear();
    CHECK(j.layout("ab\xe3\x81\xa3", "", main, ruby, s, breaks));  // っ
    CHECK((xs(j) == std::vector<int>{0, 10, 20}) && j.lines == 1);
    // One a line may not end with goes on when a full-width character would not fit after it.
    j.clear();
    CHECK(j.layout("a\xe3\x80\x8c", "", main, ruby, s, breaks));  // 「
    CHECK((xs(j) == std::vector<int>{0, 0}) && j.chars[1].y == 20.0f);
    // Ruby, one character over each: centred on the cell, the ruby font's height above, a quarter
    // of the cell down; typed with its character.
    s.fieldWidth = 1000;
    j.clear();
    CHECK(j.layout("<RUBY text='xy'>ab</RUBY>", "", main, ruby, s, breaks));
    CHECK(j.rubies.size() == 2 && j.rubies[0].x == 3.0f && j.rubies[0].y == -4.0f && j.rubies[1].x == 13.0f);
    CHECK(j.rubies[1].typingStart == -48.0f && j.rubies[0].ruby && j.pool.size() == 4);
    // Spread over its characters: spaced out (at most half their width between two), centred.
    j.clear();
    CHECK(j.layout("<RUBY text='xy'>abc</RUBY>", "", main, ruby, s, breaks));
    CHECK(j.rubies.size() == 2 && j.rubies[0].x == 2.0f && j.rubies[1].x == 22.0f && j.rubies[1].y == -4.0f);
    CHECK(j.rubies[0].typingStart == 0.0f && j.rubies[1].typingStart == -96.0f);
    // A single ruby character over two divides by no gaps: NaN, and the exe's int of it.
    j.clear();
    CHECK(j.layout("<RUBY text='x'>ab</RUBY>", "", main, ruby, s, breaks));
    CHECK(j.rubies.size() == 1 && j.rubies[0].x == -2147483648.0f);
    // A fix rule moves the first character's right corners (vtable +0x88, 0x4d29f0).
    j.clear();
    CHECK(j.layout("ab", "", main, ruby, s, breaks));
    j.cornerOffsets(s, {{'a', 'b', 3}});
    CHECK(j.chars[0].corner[1][0] == 3.0f && j.chars[0].corner[3][0] == 3.0f && j.chars[0].corner[0][0] == 0.0f &&
          j.chars[1].corner[1][0] == 0.0f);

    // You and Me and Her's older layouts. English: no SMALL; a word in a token without letters wraps too (not
    // at a line's start).
    TextLayout e;
    e.older = true;
    s = TextLayoutSettings{};
    s.fieldWidth = 1000, s.fieldHeight = 500;
    e.clear();
    CHECK(e.layout("<SMALL>a</SMALL>b", "", main, ruby, s, breaks));
    CHECK(e.chars.size() == 2 && !e.chars[0].small && e.chars[1].x == 10.0f);
    s.fieldWidth = 35;
    e.clear();
    CHECK(e.layout("ab <I>--</I>", "", main, ruby, s, breaks));
    CHECK(e.chars.size() == 5 && e.chars[3].x == 0.0f && e.chars[3].y == 20.0f);
    l.clear();
    CHECK(l.layout("ab <I>--</I>", "", main, ruby, s, breaks));
    CHECK(l.chars[3].y == 0.0f && l.chars[3].x == 24.0f);  // Muramasa's: no letter in its token, it stays
    // Japanese: small kana do not hang; ruby spreads row by row, each row's share of it.
    TextLayout o;
    o.type = 0, o.older = true;
    s.fieldWidth = 25;
    o.clear();
    CHECK(o.layout("ab\xe3\x81\xa3", "", main, ruby, s, breaks));  // っ
    CHECK((xs(o) == std::vector<int>{0, 10, 0}) && o.lines == 2);
    s.fieldWidth = 30;
    o.clear();
    CHECK(o.layout("<RUBY text='wxyz'>abcd</RUBY>", "", main, ruby, s, breaks));
    CHECK(o.chars[3].y == 20.0f && o.rubies.size() == 4);
    // Four over four: one over each, the second row's under it.
    CHECK(o.rubies[3].x == 3.0f && o.rubies[3].y == 15.0f);
    o.clear();
    CHECK(o.layout("<RUBY text='xyz'>abcd</RUBY>", "", main, ruby, s, breaks));
    // CTextVertical (0x4ccb30): down the column, turned right to left; a character that would pass
    // the field's foot starts the next column (to the left).
    TextLayout v;
    v.type = 2;
    s = TextLayoutSettings{};
    s.fieldWidth = 100, s.fieldHeight = 1000;
    v.clear();
    CHECK(v.layout("ab", "ab", main, ruby, s, breaks));
    CHECK(v.chars.size() == 2 && v.chars[0].x == 90.0f && v.chars[0].y == 0.0f && v.chars[1].x == 90.0f &&
          v.chars[1].y == 20.0f && v.maxX == 10 && v.totalHeight == 40);
    s.fieldHeight = 30;
    v.clear();
    CHECK(v.layout("abc", "abc", main, ruby, s, breaks));
    CHECK(v.chars[1].x == 80.0f && v.chars[1].y == 0.0f && v.chars[2].x == 70.0f && v.lines == 3);
    // Three over three then one: trunc(3 x 3 / 4) = 2 for the first row, the last one for the second.
    CHECK(o.rubies.size() == 3 && o.rubies[0].y == -4.0f && o.rubies[1].x == 23.0f && o.rubies[2].y == 15.0f);
}

// CEffectShake's way: 0 to -amplitude over half a swing, side to side every `frequency` ms, back to
// 0 at the end; the random one stays within the amplitude; setTimer lands on the same swing side.
void testShake() {
    auto run = [](Shake& s, int frames, std::vector<float>& xs) {
        FrameClock clock;
        clock.milliTime = 1000;
        clock.lastMilli = 1000;
        for (int i = 1; i <= frames; ++i) {
            clock.milliTime = 1000 + static_cast<uint32_t>(i * 1000 / 60);
            clock.beginFrame();
            if (s.shaking()) s.update(clock);
            xs.push_back(s.offset()[0]);
        }
    };
    Shake s(false);
    s.set({10, 0, 0}, {10, 0, 0}, 100, 1, 1000, 0, 0);
    CHECK(s.shaking() && s.offset()[0] == 0.0f);
    std::vector<float> xs;
    run(s, 90, xs);
    // About 50 ms in: at -10; then it crosses to +10 within the next swing.
    CHECK(xs[2] < -5.0f);
    float most = *std::max_element(xs.begin(), xs.begin() + 60), least = *std::min_element(xs.begin(), xs.begin() + 60);
    CHECK(most > 9.0f && most <= 10.0f && least < -9.0f && least >= -10.0f);
    int crossings = 0;
    for (size_t i = 1; i < 60; ++i) crossings += (xs[i - 1] < 0) != (xs[i] < 0);
    CHECK(crossings >= 6);
    CHECK(!s.shaking() && std::fabs(xs.back()) < 0.001f);
    // Without interpolation the offset is a swing's target: only 0 and the sides.
    Shake jump(false);
    jump.set({10, 0, 0}, {10, 0, 0}, 100, 0, 1000, 0, 0);
    xs.clear();
    run(jump, 40, xs);
    for (float x : xs) CHECK(x == 0.0f || std::fabs(std::fabs(x) - 10.0f) < 0.01f);
    // The amplitude moves from start to end.
    Shake grow(false);
    grow.set({0, 0, 0}, {20, 0, 0}, 50, 1, 1000, 0, 0);
    xs.clear();
    run(grow, 60, xs);
    float early = 0, late = 0;
    for (size_t i = 0; i < 15; ++i) early = std::max(early, std::fabs(xs[i]));
    for (size_t i = 35; i < 55; ++i) late = std::max(late, std::fabs(xs[i]));
    CHECK(early < late);
    // Random: within the amplitude, back to 0 at the end.
    Shake r(true, 1234);
    r.set({8, 4, 0}, {8, 4, 0}, 50, 1, 600, 0, 0);
    xs.clear();
    run(r, 50, xs);
    for (float x : xs) CHECK(std::fabs(x) <= 8.0f);
    CHECK(!r.shaking() && std::fabs(xs.back()) < 0.001f);
    CHECK(std::any_of(xs.begin(), xs.end(), [](float x) { return std::fabs(x) > 1.0f; }));
    // setTimer: set back to 0 the shake starts again; into a later swing, the side follows its parity.
    Shake t(false);
    t.set({10, 0, 0}, {10, 0, 0}, 100, 1, 1000, 0, 0);
    t.setTimer(0.0f);
    CHECK(t.timer() == 0.0f && t.shaking() && t.offset()[0] == 0.0f);
    t.setTimer(100.0f);  // halfway through the second swing (from -10 to +10)
    CHECK(t.timer() == 100.0f && std::fabs(t.offset()[0]) < 2.0f);
    t.setTimer(990.0f);  // within the swing back to 0
    CHECK(std::fabs(t.offset()[0]) < 10.0f && t.shaking());
}

// Mware's movie clock: passes, plays left, pause, stop, seek and the time scale's limit.
void testMovieClock() {
    MovieClock c;
    c.duration = 1000 * 10000;  // 1 s
    c.play(0);
    CHECK(!c.step(500 * 10000) && c.positionMs() == 500 && c.playing);
    CHECK(c.step(600 * 10000) && !c.playing && c.position == 0);  // 0: once
    c.play(1);
    CHECK(c.step(1000 * 10000) && !c.playing);  // 1: once
    c.play(2);
    CHECK(!c.step(1000 * 10000) && c.playing && c.position == 0 && c.pass == 1);
    CHECK(c.step(1000 * 10000) && !c.playing);
    c.play(-1);
    for (int i = 0; i < 5; ++i) CHECK(!c.step(1000 * 10000));
    CHECK(c.playing && c.pass == 6);
    CHECK(c.pause() && c.paused);
    c.step(400 * 10000);
    CHECK(c.position == 0);
    CHECK(c.resume() && !c.paused);
    c.step(400 * 10000);
    CHECK(c.positionMs() == 400);
    c.seek(700);
    CHECK(c.playing && c.positionMs() == 700);
    c.stop();
    CHECK(!c.playing && c.position == 0 && !c.pause());
    c.seek(300);
    CHECK(!c.playing && c.positionMs() == 300);
    c.setTimeScale(2.0f);
    CHECK(c.timeScale == 1.0f);
    c.setTimeScale(0.5f);
    c.play(0);
    c.step(400 * 10000);
    CHECK(c.positionMs() == 500);
    c.setTimeScale(-1.0f);
    CHECK(c.timeScale == 0.0f);
}

// Split faces (section 5r): the grid, its cuts, groups, an action's motion and its timeline.
void testSplitFace() {
    // No distortion: even cells (the remainder a pixel each from the first), no jag, one group each.
    SplitFace f;
    f.split(2, 3, 0.0f, 1, 1, 100, 60);
    CHECK_EQ(f.pieces.size(), size_t{6});
    CHECK_EQ(f.groups.size(), size_t{6});
    if (f.pieces.size() == 6) {
        CHECK(f.pieces[0].w == 34.0f && f.pieces[1].w == 33.0f && f.pieces[2].x == 67.0f && f.pieces[3].y == 30.0f);
        CHECK(f.pieces[4].jag[0][0] == 0.0f && f.pieces[4].jag[3][1] == 0.0f);
        CHECK(f.pieces[0].own[0] == 17.0f - 50.0f && f.pieces[0].center[0] == f.pieces[0].own[0]);
    }
    // The same arguments again change nothing; cells under 15 pixels are not allowed.
    f.split(2, 3, 0.0f, 1, 1, 100, 60);
    CHECK_EQ(f.pieces.size(), size_t{6});
    SplitFace small;
    small.split(10, 10, 0.0f, 1, 1, 60, 45);
    CHECK(small.cols == 4 && small.rows == 3);
    // Distorted cuts cover the picture, each at least 5 pixels; the outer corners stay put.
    SplitFace d;
    d.split(5, 5, 0.0f, 7, 0, 200, 150);
    float wsum = 0.0f, hsum = 0.0f;
    bool wide = true;
    for (int32_t i = 0; i < d.cols; ++i) wsum += d.pieces[static_cast<size_t>(i)].w, wide = wide && d.pieces[static_cast<size_t>(i)].w >= 5.0f;
    for (int32_t j = 0; j < d.rows; ++j) hsum += d.pieces[static_cast<size_t>(j * d.cols)].h;
    CHECK(wsum == 200.0f && hsum == 150.0f && wide);
    CHECK(d.pieces[0].jag[0][0] == 0.0f && d.pieces[0].jag[0][1] == 0.0f);
    // A link rate of 1 joins everything into one group around the picture's centre.
    SplitFace all;
    all.split(2, 2, 1.0f, 3, 1, 100, 100);
    CHECK_EQ(all.groups.size(), size_t{1});
    for (const auto& p : all.pieces) CHECK(p.group == 0 && p.count == 4 && std::fabs(p.center[0]) < 1e-4f);
    // An action: every group moves outward at 100 a second; at the end of its second, without
    // resistance, it has gone 100 (x and y on the picture, z the dome's).
    SplitFace::ActionSpec a;
    a.time = 1.0f;
    a.vel.on = 1;
    a.vel.distMin = a.vel.distMax = 100.0f;
    f.push(a, 100, 60);
    CHECK_EQ(f.actions.size(), size_t{1});
    f.begin(0.0f, 1.0f, 0, 0, 0);
    CHECK(!f.t.active && f.t.now[0] == 1000.0f);
    f.dirty = 1;
    f.place();
    if (f.pieces.size() == 6) {
        const auto& p = f.pieces[0];
        float px = p.center[0] / 60.0f * 2.0f, py = p.center[1] / 60.0f * 2.0f;
        float l = std::sqrt(px * px + py * py);
        CHECK(std::fabs(p.offset[0] - px / l * 100.0f) < 1e-3f && std::fabs(p.offset[1] - py / l * 100.0f) < 1e-3f);
        CHECK(std::fabs(p.offset[2] - std::sqrt(std::max(1.0f - l * l, 0.0f)) * 100.0f) < 1e-3f);
    }
    // With resistance k the distance is v0 (1 - e^-k) / k after a second.
    SplitFace r;
    r.split(1, 2, 0.0f, 1, 1, 60, 30);
    a.regist = 2.0f;
    r.push(a, 60, 30);
    r.begin(0.0f, 1.0f, 0, 0, 0);
    r.dirty = 1;
    r.place();
    if (r.pieces.size() == 2) {
        const auto& p = r.pieces[1];  // centre (15, 0): straight right
        CHECK(std::fabs(p.offset[0] - 100.0f * (1.0f - std::exp(-2.0f)) / 2.0f) < 1e-3f && std::fabs(p.offset[1]) < 1e-4f);
    }
    // The timer: past the tween with keepGoing it runs on.
    r.begin(0.0f, 0.5f, 1000, 0, 1);
    r.setTimer(1500.0f);
    CHECK(r.timer() == 1500.0f && r.t.timer == 1000.0f);
}

// The particle system on a made-up file (field offsets: core/src/diesel/particle_layout.inc): four
// particles from a point, 100 ms apart, one life of a second each, rising 2 units a frame.
std::vector<uint8_t> particleRecord() {
    std::vector<uint8_t> raw(ParticleFile::kSize, 0);
    auto i32 = [&raw](size_t off, int32_t v) { std::memcpy(raw.data() + off, &v, 4); };
    auto f32 = [&raw](size_t off, float v) { std::memcpy(raw.data() + off, &v, 4); };
    i32(0x0, 1);                              // is_use_particle
    std::memcpy(raw.data() + 0x68, "dot.png", 7);  // texture_filename
    f32(0x284, 1.0f), f32(0x288, 1.0f);       // sprite.size.start: the texture's size
    for (size_t c = 0; c < 4; ++c) i32(0x300 + 4 * c, 255);  // sprite.color.start
    i32(0x33c, 6);                            // sprite.color.middle.tempo
    i32(0x398, 4);                            // occur.particle_num.num
    i32(0x3a4, 1), i32(0x3a8, 1000);          // occur.use_particle_age, .time
    i32(0x3b8, 1);                            // occur.count (patturn 0: lives counted)
    i32(0x3c0, 1), i32(0x3c4, 100);           // occur.use_delay, delay.time (order 0: x index + 1)
    i32(0x758, 1);                            // location.use_bounding_point
    i32(0x7ec, 2), i32(0x834, 2), i32(0x87c, 2);  // rotate.z / x / y: no rotation
    f32(0x8d4, 2.0f);                         // move.velocity.y
    i32(0x14f4, 4), i32(0x14f8, 1), i32(0x14fc, 1);  // version, texture_count, texture_use_count
    return raw;
}

void testSmoke() {
    // The curves (0x40fcb0 / 0x40fed0): default 1 - x and x, powers by tempo, mirrored past 16.
    CHECK(std::fabs(smokeAlphaCurve(0, 100.0f, 25.0f) - 0.75f) < 1e-6f);
    CHECK(std::fabs(smokeAlphaCurve(1, 100.0f, 50.0f) - 0.75f) < 1e-6f);
    CHECK(std::fabs(smokeAlphaCurve(2, 100.0f, 50.0f) - 0.25f) < 1e-6f);
    CHECK(std::fabs(smokeAlphaCurve(17, 100.0f, 25.0f) - 0.875f) < 1e-6f);
    CHECK(std::fabs(smokeTailCurve(0, 16.0f, 8.0f) - 0.5f) < 1e-6f);
    CHECK(std::fabs(smokeTailCurve(0, 16.0f, 40.0f) - 1.0f) < 1e-6f);
    CHECK(std::fabs(smokeTailCurve(3, 10.0f, 5.0f) - 0.125f) < 1e-6f);

    // One layer of made-up parameters simulated (0x40cbc0): a separator node, the layer's passed-over
    // first node, then length + 1 nodes.
    auto made = [] {
        SmokeSystem sys;
        sys.reset();
        sys.pictureHeight = 256.0f;
        SmokeLayer l;
        l.length = Tween(1, 100.0f);
        l.width = Tween(1, 50.0f);
        sys.layers.push_back(l);
        sys.simulate(sys.layers[0], 16.0f, {0.5f, 1.0f, 1.0f});
        return sys;
    };
    SmokeSystem sys = made();
    const SmokeLayer& l = sys.layers[0];
    CHECK_EQ(l.first, 1u);
    CHECK_EQ(l.count, 102u);
    CHECK_EQ(sys.used, 103u);
    const SmokeNode& n0 = sys.nodes[l.first + 1];
    CHECK(n0.pos[0] == 0.0f && n0.pos[1] == 0.0f && n0.pos[2] == 0.0f);
    CHECK(n0.alpha == 0.0f);  // the tail curve starts at 0
    const SmokeNode& n50 = sys.nodes[l.first + 51];
    CHECK(n50.pos[1] < 0.0f);  // rising
    CHECK(n50.alpha > 0.0f && n50.alpha <= 1.0f);
    CHECK(n50.color[0] == 127 && n50.color[1] == 255 && n50.color[3] == 255);
    // The same again: the simulation reads no random numbers.
    SmokeSystem again = made();
    CHECK(std::memcmp(again.nodes.data(), sys.nodes.data(), sizeof(SmokeNode) * 200) == 0);

    // The draw (0x40db10), identity matrices: a quad per pair of nodes; a side is the segment
    // crossed with the view direction (not normalized), each corner the node +- side x half width.
    SmokeView view;
    std::vector<ParticleVertex> mesh;
    sys.build(view, mesh);
    CHECK_EQ(mesh.size(), size_t{(102 - 1) * 6});
    const SmokeNode& a = sys.nodes[l.first + 50];
    const SmokeNode& b = sys.nodes[l.first + 51];
    const float dx = b.pos[0] - a.pos[0], dy = b.pos[1] - a.pos[1];
    CHECK(std::fabs(b.side[0] + dy) < 1e-4f && std::fabs(b.side[1] - dx) < 1e-4f && b.side[2] == 0.0f);
    const ParticleVertex* q = &mesh[50 * 6];  // A = node 50, B = node 51: corners B-, B+, A-
    const float bx = b.pos[0] + b.off[0];
    CHECK(std::fabs(q[0].x - (bx - b.side[0] * b.width[0])) < 1e-3f);
    CHECK(std::fabs(q[1].x - (bx + b.side[0] * b.width[1])) < 1e-3f);
    CHECK(q[0].u == 0.0f && q[1].u == 1.0f && q[0].v == b.uv[1] && q[2].v == a.uv[1]);
    CHECK(std::fabs(q[0].color[3] - static_cast<float>(b.color[3]) / 255.0f) < 1e-6f);
    // Fade 0: every alpha byte 0 (build appends).
    view.fade = 0.0f;
    mesh.clear();
    sys.build(view, mesh);
    CHECK(std::all_of(mesh.begin(), mesh.end(), [](const ParticleVertex& v) { return v.color[3] == 0.0f; }));

    // The update (0x40d3e0) re-rolls resting noises from the generator: the same seed, the same nodes.
    auto stepped = [&](int32_t seed) {
        SmokeSystem s = made();
        s.random.seed(seed);
        FrameClock clock;
        clock.frameSpeed = 1.0f, clock.maxFrameTime = 100.0f;
        uint32_t wind = 0;
        for (uint32_t f = 1; f <= 30; ++f) {
            clock.setTime(f * 16);
            s.used = 0;
            s.update(clock, 16.0f, {1.0f, 1.0f, 1.0f}, wind);
        }
        return s;
    };
    SmokeSystem s1 = stepped(7), s2 = stepped(7), s3 = stepped(8);
    CHECK(std::memcmp(s1.nodes.data(), s2.nodes.data(), sizeof(SmokeNode) * 200) == 0);
    CHECK(std::memcmp(s1.nodes.data(), s3.nodes.data(), sizeof(SmokeNode) * 200) != 0);
}

void testParticles() {
    // A version 3 file's keyframe curves are renumbered (0x47e8e0: 6 -> 14).
    auto raw = particleRecord();
    int32_t three = 3;
    std::memcpy(raw.data() + 0x14f4, &three, 4);
    auto old = parseParticleFile(raw.data(), raw.size());
    CHECK(old && old->i(0x33c) == 14 && old->textures.size() == 1 && old->textures[0] == "dot.png");
    CHECK(!parseParticleFile(raw.data(), 0x14f3));

    raw = particleRecord();
    auto make = [&](const std::vector<uint8_t>& r) {
        auto f = parseParticleFile(r.data(), r.size());
        CHECK(f.has_value());
        ParticleSystem::Texture t{"dot.png", 10, 10};
        auto sys = std::make_unique<ParticleSystem>(std::move(*f), std::vector<ParticleSystem::Texture>{t}, 1234);
        sys->setCamera(nullptr, 512.0f, 45.0f, 1024, 576);
        return sys;
    };
    auto sys = make(raw);
    CHECK_EQ(sys->particleCount(), size_t{4});
    sys->reset();
    sys->start();
    CHECK(sys->active());
    // 150 ms: only the first is past its delay, 50 ms (3 frames) into its life: 6 units up.
    sys->advance(150.0f);
    CHECK_EQ(sys->aliveCount(), size_t{1});
    auto batch = sys->build(1024, 576);
    CHECK(batch && batch->vertices.size() == 4);  // only started particles are drawn
    if (batch && batch->vertices.size() == 4) {
        float cy = 0.0f, cw = 0.0f, width = 0.0f;
        for (size_t k = 0; k < 4; ++k) cy += batch->vertices[k].y, cw += batch->vertices[k].w;
        width = (batch->vertices[1].x - batch->vertices[0].x) / batch->vertices[0].w;
        // The default view: eye at z = -512, 45 degrees: y / w = 6 / (512 tan 22.5).
        CHECK(std::fabs(cy / cw - 6.0f / (512.0f * std::tan(0.392699093f))) < 1e-4f);
        // 10 units wide (the texture's 10 pixels times 1) at the distance 512, in NDC.
        CHECK(std::fabs(width - 10.0f / (512.0f * std::tan(0.392699093f)) * (576.0f / 1024.0f)) < 1e-4f);
        CHECK(batch->vertices[0].color[3] == 1.0f);
        CHECK(std::fabs(batch->vertices[0].u - 0.05f) < 1e-6f);  // half a texel in
    }
    // A seek kept before begin replaces the first update's time: 2 s, past every one's only life.
    sys = make(raw);
    sys->seek(2000.0f);
    sys->reset();
    sys->start();
    sys->advance(16.6f);
    CHECK_EQ(sys->aliveCount(), size_t{0});
    CHECK(!sys->active() && !sys->visible());
    // Endless lives (patturn 1) keep them all going; the fall of gravity (1/2 g t^2, frames).
    int32_t one = 1;
    std::memcpy(raw.data() + 0x3b4, &one, 4);   // occur.patturn
    std::memcpy(raw.data() + 0xa80, &one, 4);   // move.use_gravity
    float g = 1.0f, zero = 0.0f;
    std::memcpy(raw.data() + 0xa84, &g, 4);     // move.gravity.acceleration
    std::memcpy(raw.data() + 0xa88, &g, 4);     // move.gravity.factor
    std::memcpy(raw.data() + 0x8d4, &zero, 4);  // no velocity
    sys = make(raw);
    sys->reset();
    sys->start();
    sys->advance(700.0f);  // the first: 600 ms = 36 frames in: 648 down
    CHECK_EQ(sys->aliveCount(), size_t{4});
    batch = sys->build(1024, 576);
    if (batch && !batch->vertices.empty()) {
        float cy = 0.0f, cw = 0.0f;
        for (size_t k = 0; k < 4; ++k) cy += batch->vertices[k].y, cw += batch->vertices[k].w;
        CHECK(std::fabs(cy / cw + 648.0f / (512.0f * std::tan(0.392699093f))) < 1e-3f);
    }
    sys->advance(5000.0f);
    CHECK_EQ(sys->aliveCount(), size_t{4});
    CHECK(sys->active());
}

// The emitter's shapes, the texture pool and an endless life's attraction (muramasa_en.exe 0x4ace10,
// 0x4776b0 / 0x47aa80, 0x4b0170), and sweetpool.exe's emitter node (0x4f0a20, 0x48ebb0, 0x47ee70).
void testParticleEmitters() {
    auto i32 = [](std::vector<uint8_t>& r, size_t off, int32_t v) { std::memcpy(r.data() + off, &v, 4); };
    auto f32 = [](std::vector<uint8_t>& r, size_t off, float v) { std::memcpy(r.data() + off, &v, 4); };
    auto make = [](const std::vector<uint8_t>& r, size_t textures = 1) {
        auto f = parseParticleFile(r.data(), r.size());
        CHECK(f.has_value());
        std::vector<ParticleSystem::Texture> t;
        for (size_t k = 0; k < textures; ++k) t.push_back({"t" + std::to_string(k) + ".png", 10, 10});
        auto sys = std::make_unique<ParticleSystem>(std::move(*f), std::move(t), 99);
        sys->setCamera(nullptr, 512.0f, 45.0f, 1024, 576);
        return sys;
    };
    // A sphere's grid of 10 points: the side is the square root of the 8 between the poles,
    // truncated (2), so the second point is half the latitude span (90 .. 180) in: 135 degrees.
    auto raw = particleRecord();
    i32(raw, 0x758, 0), i32(raw, 0x784, 1);   // location.use_bounding_sphere
    f32(raw, 0x788, 100.0f);                  // location.sphere.radius
    i32(raw, 0x398, 10);                      // occur.particle_num.num
    f32(raw, 0x8d4, 0.0f);                    // no velocity
    auto sys = make(raw);
    auto p1 = sys->particlePosition(1);
    CHECK(std::fabs(std::fabs(p1[1]) - 100.0f * std::fabs(std::cos(135.0f * 0.0174532924f))) < 1e-3f);
    CHECK(std::fabs(std::fabs(p1[2]) - 100.0f * std::sin(135.0f * 0.0174532924f)) < 1e-3f);
    // The first and the last: the poles (latitude 90 and the end, 180).
    CHECK(std::fabs(sys->particlePosition(0)[1]) < 1e-3f && std::fabs(std::fabs(sys->particlePosition(0)[2]) - 100.0f) < 1e-3f);
    CHECK(std::fabs(sys->particlePosition(9)[1] + 100.0f) < 1e-3f);
    // A circle spread evenly over the set is placed by its whole count already when the particles
    // are made (+0x2104 is set first): every one, the first too, has a finite place.
    raw = particleRecord();
    i32(raw, 0x758, 0), i32(raw, 0x75c, 1);   // location.use_bounding_circle, spectrum 0
    f32(raw, 0x760, 50.0f), f32(raw, 0x76c, 1.0f);  // radius, axis z
    sys = make(raw);
    for (size_t k = 0; k < 4; ++k) {
        auto p = sys->particlePosition(k);
        CHECK(std::isfinite(p[0]) && std::isfinite(p[1]) && std::fabs(std::hypot(p[0], p[1]) - 50.0f) < 1e-3f);
    }

    // The texture pool: three textures, three used in turn: 2, 0, 1 (the last moved to the front);
    // a particle picks the pool's second or third, so texture 2 is never drawn.
    raw = particleRecord();
    i32(raw, 0x14f8, 3), i32(raw, 0x14fc, 3);
    for (const char* name : {"t1.png", "t2.png"}) {
        uint16_t len = static_cast<uint16_t>(std::strlen(name));
        raw.push_back(static_cast<uint8_t>(len & 0xff)), raw.push_back(static_cast<uint8_t>(len >> 8));
        raw.insert(raw.end(), name, name + len);
    }
    i32(raw, 0x398, 40);
    sys = make(raw, 3);
    CHECK(sys->texturePool() == (std::vector<uint32_t>{2, 0, 1}));
    bool picked[3] = {false, false, false};
    for (size_t k = 0; k < 40; ++k) picked[std::min<uint32_t>(sys->particleTexture(k), 2)] = true;
    CHECK(picked[0] && picked[1] && !picked[2]);
    sys->reset();
    sys->start();
    sys->advance(2050.0f);  // ten of them alive (started 1100 .. 2000 ms, living 1000 ms)
    // A batch per texture of the pool, in its order; nothing drawn with the pool's first.
    auto batches = sys->buildBatches(1024, 576);
    CHECK(batches.size() == 3 && batches[0]->texture == "t2.png" && batches[0]->vertices.empty());
    if (batches.size() == 3) {
        CHECK(batches[1]->texture == "t0.png" && batches[2]->texture == "t1.png");
        CHECK_EQ(batches[1]->vertices.size() + batches[2]->vertices.size(), size_t{40});
    }
    // One used of several: the pool's first, texture 0.
    i32(raw, 0x14fc, 1);
    sys = make(raw, 3);
    CHECK(sys->texturePool() == (std::vector<uint32_t>{0}) && sys->particleTexture(5) == 0);

    // An endless life's attraction: the direction times the start's attraction times the frames
    // times the power. Towards (100, 0, 0), 2 along x, power 3: 30 frames in, 180 along x.
    raw = particleRecord();
    f32(raw, 0x8d4, 0.0f);
    i32(raw, 0x3a4, 0);                       // occur.use_particle_age: endless
    i32(raw, 0x958, 1), f32(raw, 0x95c, 100.0f);  // move.use_absolute_vector, x
    f32(raw, 0x9c4, 2.0f), f32(raw, 0xa70, 3.0f);  // move.attract.x, .power
    sys = make(raw);
    sys->reset();
    sys->start();
    sys->advance(600.0f);  // the first: 500 ms (30 frames) after its delay
    CHECK(std::fabs(sys->particlePosition(0)[0] - 180.0f) < 1e-2f);

    // sweetpool.exe: the emitter's node in the system's space (the move plus the emitter's move
    // through the inverse of the system's matrix), added where a particle is placed, again when its
    // delay ends.
    raw = particleRecord();
    f32(raw, 0x8d4, 0.0f);
    sys = make(raw);
    sys->placeOnStart = true;
    sys->local = Mat4::scaling(2.0f, 2.0f, 2.0f) * Mat4::translation(10.0f, 0.0f, 0.0f);
    sys->placeEmitterNode({30.0f, 4.0f, 0.0f});
    CHECK(std::fabs(sys->emitterPosition[0] - 10.0f) < 1e-4f && std::fabs(sys->emitterPosition[1] - 2.0f) < 1e-4f);
    sys->reset();
    sys->start();
    sys->advance(150.0f);  // the first starts (100 ms) at the node
    CHECK(std::fabs(sys->particlePosition(0)[0] - 10.0f) < 1e-4f && std::fabs(sys->particlePosition(0)[1] - 2.0f) < 1e-4f);
    sys->placeEmitterNode({50.0f, 0.0f, 0.0f});  // the emitter moves: the second starts there
    sys->advance(100.0f);
    CHECK(std::fabs(sys->particlePosition(1)[0] - 20.0f) < 1e-4f && std::fabs(sys->particlePosition(0)[0] - 10.0f) < 1e-4f);
    // Without (Muramasa's generation) the node is not used.
    raw = particleRecord();
    sys = make(raw);
    sys->emitterPosition = {7.0f, 7.0f, 7.0f};
    sys->reset();
    CHECK(sys->particlePosition(0)[0] == 0.0f);
}

}  // namespace

// The reverb Diesel voices get (core/src/diesel/faudio_reverb.inc, FAudio's re-implementation of
// XAudio2's) for Mware's preset 26 (LARGEROOM): an impulse through twenty passes of 441 frames at
// 44.1 kHz. The reference is FAudio 26.11's own C code run the same way (the port matched it bit
// for bit for every preset, mono and stereo); the energy of each pass is compared within 1e-4
// relative, as another host's pow / tan may round the coefficients otherwise.
void testReverb() {
    static const double monoEnergy[20] = {
        0, 0, 4.82081437e-05, 0.000212597888, 3.4015671e-05, 5.35397588e-06, 8.85313366e-08, 8.70801209e-07,
        1.45137155e-07, 2.46452548e-07, 2.01712435e-06, 8.2563831e-06, 1.97699912e-05, 4.20405694e-05,
        5.20883733e-05, 3.77024167e-05, 3.04715158e-05, 3.74293446e-05, 3.26112502e-05, 3.06156462e-05,
    };
    static const double stereoEnergy[20] = {
        0, 0, 2.41040719e-05, 0.000106298944, 1.70078355e-05, 2.67698794e-06, 4.42656683e-08, 4.35400605e-07,
        7.25273256e-08, 1.04413263e-07, 9.19770742e-07, 3.75504435e-06, 1.14361674e-05, 1.96883387e-05,
        2.52148701e-05, 1.66806112e-05, 1.77449254e-05, 1.80548946e-05, 1.53351919e-05, 1.57856082e-05,
    };
    for (int ch = 1; ch <= 2; ++ch) {
        xa2reverb::Reverb rv(ch, 44100.0f);
        rv.setParameters(xa2reverb::convertPreset(26));
        std::vector<float> in(441 * 2), out(441 * 2), all;
        for (int pass = 0; pass < 20; ++pass) {
            std::fill(in.begin(), in.end(), 0.0f);
            if (pass == 0) in[0] = 1.0f;
            rv.process(in.data(), out.data(), 441, true);
            all.insert(all.end(), out.begin(), out.begin() + 441 * ch);
        }
        // Nothing until the preset's 20 ms reflections delay has passed.
        size_t first = 0;
        while (first < all.size() && std::fabs(all[first]) <= 1e-6f) ++first;
        CHECK_EQ(first / static_cast<size_t>(ch), size_t{882});
        const double* gold = ch == 1 ? monoEnergy : stereoEnergy;
        double worst = 0;
        for (int pass = 0; pass < 20; ++pass) {
            double e = 0;
            for (int k = 0; k < 441 * ch; ++k) e += static_cast<double>(all[pass * 441 * ch + k]) * all[pass * 441 * ch + k];
            worst = std::max(worst, std::fabs(e - gold[pass]) / std::max(gold[pass], 1e-12));
        }
        std::printf("reverb %s: worst relative energy difference from FAudio %g\n", ch == 1 ? "mono" : "stereo", worst);
        CHECK(worst < 1e-4);
    }
    // Turned off, the sound passes through as it is.
    xa2reverb::Reverb off(2, 48000.0f);
    const std::vector<float> dry = {0.25f, -0.5f, 0.125f, 1.0f};
    std::vector<float> wet(4);
    off.process(dry.data(), wet.data(), 2, false);
    CHECK(wet == dry);
    // The preset as the effect's parameters: the room and gains in hundredths of a decibel, the
    // delays in ms.
    xa2reverb::Native n = xa2reverb::convertPreset(26);
    CHECK(n.reflectionsDelay == 20 && n.reverbDelay == 40 && n.rearDelay == 5 && n.earlyDiffusion == 15);
    CHECK(std::fabs(n.roomFilterMain + 10.0f) < 1e-5f && std::fabs(n.reverbGain + 10.0f) < 1e-5f && n.lowEQGain == 8);
}

// The colour balance the sprites' material update hands the Mware sprite (slow_damage_en.exe
// 0x49a460): normalize(v) - normalize(1, 1, 1) + 1, a zero vector as (1, 1, 1).
void testColorBalance() {
    auto near = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
        return std::fabs(a[0] - b[0]) < 1e-5f && std::fabs(a[1] - b[1]) < 1e-5f && std::fabs(a[2] - b[2]) < 1e-5f;
    };
    const auto one = spriteColorBalance({1.0f, 1.0f, 1.0f});
    CHECK(one[0] == 1.0f && one[1] == 1.0f && one[2] == 1.0f);
    const auto zero = spriteColorBalance({0.0f, 0.0f, 0.0f});
    CHECK(zero[0] == 1.0f && zero[1] == 1.0f && zero[2] == 1.0f);
    const float u = 1.0f / std::sqrt(3.0f);
    CHECK(near(spriteColorBalance({1.0f, 0.0f, 0.0f}), {2.0f - u, 1.0f - u, 1.0f - u}));
    CHECK(near(spriteColorBalance({0.0f, 3.0f, 4.0f}), {1.0f - u, 1.6f - u, 1.8f - u}));
    // Only the direction counts.
    CHECK(near(spriteColorBalance({4.0f, 4.0f, 4.0f}), {1.0f, 1.0f, 1.0f}));
    CHECK(near(spriteColorBalance({0.5f, 0.25f, 0.0f}), spriteColorBalance({2.0f, 1.0f, 0.0f})));
}

// The N1 tag-script reader runs over the file and one 0 byte after it, so a last line with no line
// end is kept, and a file ending in a line end gains one empty line.
void testN1Script() {
    auto lines = [](const std::string& s) {
        std::vector<N1Line> out;
        readN1Script(reinterpret_cast<const uint8_t*>(s.data()), s.size(), out);
        return out;
    };
    auto a = lines("Hello there\n<JUMP TO=\"x.txt\">");
    CHECK_EQ(a.size(), size_t(2));
    if (a.size() == 2) {
        CHECK_EQ(a[0].size(), size_t(1));
        CHECK_EQ(a[1].size(), size_t(1));
        if (!a[1].empty()) {
            CHECK_EQ(a[1][0].name, std::string("JUMP"));
            CHECK_EQ(a[1][0].attrs.size(), size_t(1));
            if (!a[1][0].attrs.empty()) {
                CHECK_EQ(a[1][0].attrs[0].first, std::string("TO"));
                CHECK_EQ(a[1][0].attrs[0].second, std::string("x.txt"));
            }
        }
    }
    auto b = lines("\xef\xbb\xbf<go a=\"1\">\n");
    CHECK_EQ(b.size(), size_t(2));
    if (b.size() == 2) {
        CHECK_EQ(b[0].size(), size_t(1));
        if (!b[0].empty()) CHECK_EQ(b[0][0].name, std::string("GO"));
        CHECK(b[1].empty());
    }
    auto c = lines("word");
    CHECK_EQ(c.size(), size_t(1));
    if (c.size() == 1 && c[0].size() == 1) CHECK_EQ(std::string(c[0][0].value.c_str()), std::string("word"));
}

// The .ini reader: a UTF-8 byte-order mark is not part of the first section's name; the text ends
// at its first 0; the last line is kept only with a line end after it.
void testIniFile() {
    auto parse = [](const std::string& s, IniSections& out) {
        return parseIniFile(reinterpret_cast<const uint8_t*>(s.data()), s.size(), out);
    };
    IniSections a;
    CHECK_EQ(parse("\xef\xbb\xbf[box]\r\nleft=12\r\nname=\"pine\"# note\r\nlast=3", a), 0);
    CHECK_EQ(a.count("box"), size_t(1));
    if (a.count("box")) {
        CHECK_EQ(a["box"]["left"].type, 0);
        CHECK_EQ(a["box"]["left"].number, 12);
        CHECK_EQ(a["box"]["name"].type, 1);
        CHECK_EQ(a["box"]["name"].text, std::string("pine"));
        CHECK_EQ(a["box"].count("last"), size_t(0));
    }
    IniSections b;
    std::string withZero("[s]\nk=1\n", 9);
    withZero += std::string(1, '\0') + "j=2\n";
    CHECK_EQ(parse(withZero, b), 0);
    CHECK_EQ(b["s"].count("k"), size_t(1));
    CHECK_EQ(b["s"].count("j"), size_t(0));
    IniSections c;
    CHECK_EQ(parse("[s]\nk=1\nk=2\n", c), -2);
}

// Mware's morph blend: lerp(src, dst, w) above 0, the mesh's own at 0 or below; a missing vertex
// is the base's. The lip level of 16-bit PCM: silence 0, a full-scale square wave
// 0.82758623 (0 dB), half scale about -6 dB, the channels' dB averaged.
void testMorphBlendAndLipLevel() {
    using namespace nyan::diesel;
    MorphPositions base{{0, 0, 0}, {1, 1, 1}}, a{{2, 0, 0}, {1, 1, 1}}, b{{4, 2, 0}};
    auto r = blendMorph(base, a, b, 0.25f);
    CHECK_EQ(r.size(), size_t(2));
    CHECK(std::fabs(r[0][0] - 2.5f) < 1e-6f && std::fabs(r[0][1] - 0.5f) < 1e-6f);
    CHECK(r[1] == base[1]);  // b lacks it: the base's, so a's own
    CHECK(blendMorph(base, a, b, 0.0f) == base);
    CHECK(blendMorph(base, a, b, -1.0f) == base);
    auto full = blendMorph(base, a, b, 1.0f);
    CHECK(full[0] == b[0]);

    std::vector<int16_t> silent(200, 0);
    CHECK(lipLevel(silent.data(), 100, 2) < 1e-6f);  // -96 dB: 0 within float rounding
    std::vector<int16_t> square(100);
    for (size_t i = 0; i < square.size(); ++i) square[i] = (i % 2) ? -32768 : 32767;
    float l = lipLevel(square.data(), 100, 1);
    CHECK(std::fabs(l - 0.8275857f) < 1e-4f);
    std::vector<int16_t> half(100);
    for (size_t i = 0; i < half.size(); ++i) half[i] = (i % 2) ? -16384 : 16384;
    float h = lipLevel(half.data(), 100, 1);
    CHECK(std::fabs(h - (-6.0206f * 0.00862069f + 0.82758623f)) < 1e-4f);
    // Stereo: one channel silent (-96 dB), the other full: the mean, within 0 .. 1.
    std::vector<int16_t> st(200);
    for (size_t i = 0; i < 100; ++i) { st[2 * i] = 0; st[2 * i + 1] = (i % 2) ? -32768 : 32767; }
    float m = lipLevel(st.data(), 100, 2);
    CHECK(std::fabs(m - std::clamp(-48.0f * 0.00862069f + 0.82758623f, 0.0f, 1.0f)) < 1e-3f);
    CHECK_EQ(lipLevel(st.data(), 0, 2), 0.0f);
}

// A made-up binary model (Mware's CModelLoaderBin layout): one frame with a child, a mesh of two
// triangles with normals, UVs, one subset and a text material; then a made-up .mtl, list and DDS.
void testModelFormats() {
    using namespace nyan::diesel;
    Bytes b;
    auto put = [&](const std::string& s) { b.insert(b.end(), s.begin(), s.end()); };
    auto zero = [&] { b.push_back(0); };
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i))); };
    auto f32 = [&](float f) { uint32_t w; std::memcpy(&w, &f, 4); u32(w); };
    auto matrix = [&](float tx) { for (int i = 0; i < 16; ++i) f32(i % 5 == 0 ? 1.0f : (i == 12 ? tx : 0.0f)); };
    put("BINVRSN{\r\n    1\r\n}\r\n");
    put("FRMERoot"); zero(); put("{TRNS{"); matrix(2.0f); put("}");
    put("FRME Quad"); zero(); put("{TRNS{"); matrix(3.0f); put("}}}\r\n");
    put("MESHQuad"); zero(); put("{VRTX{"); u32(4);
    const float pos[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    for (auto& p : pos) { f32(p[0]); f32(p[1]); f32(p[2]); u32(0xffffffff); }
    put("}NRML{"); u32(4);
    for (int i = 0; i < 4; ++i) { f32(0); f32(0); f32(-1); }
    put("}TXUV{"); u32(4);
    for (auto& p : pos) { f32(p[0]); f32(1 - p[1]); }
    put("}FACE{"); u32(2);
    const uint16_t ix[6] = {0, 1, 2, 0, 2, 3};
    for (uint16_t i : ix) { b.push_back(static_cast<uint8_t>(i)); b.push_back(static_cast<uint8_t>(i >> 8)); }
    put("}MLST{"); u32(1); u32(0); u32(2);
    put("  MTRL Mat{\r\n SBST{\r\n 1\r\n 0,1\r\n }\r\n DFSE{\r\n 0.5,1.0,0.5,0.25\r\n }\r\n"
        " TXFL{\r\n \"tex.dds\"\r\n }\r\n BUND{\r\n 2\r\n 0,0,0\r\n \"Quad\"\r\n }\r\n }\r\n}}");
    ModelFile m = parseModel(b);
    CHECK_EQ(m.version, 1u);
    CHECK_EQ(m.frames.size(), size_t(2));
    CHECK_EQ(m.frames[1].name, std::string("Quad"));
    CHECK_EQ(m.frames[1].parent, 0);
    CHECK_EQ(m.meshes.size(), size_t(1));
    const ModelMesh& me = m.meshes[0];
    CHECK_EQ(me.positions.size(), size_t(4));
    CHECK_EQ(me.normals.size(), size_t(4));
    CHECK_EQ(me.uvs.size(), size_t(4));
    CHECK_EQ(me.faceCount(), size_t(2));
    CHECK_EQ(me.indices[5], 3u);
    CHECK_EQ(me.subsets.size(), size_t(1));
    CHECK_EQ(me.subsets[0].faceCount, 2u);  // one subset ending at the face count: not inclusive
    CHECK_EQ(me.materials.size(), size_t(1));
    CHECK_EQ(me.materials[0].name, std::string("Mat"));
    CHECK_EQ(me.materials[0].texture, std::string("tex.dds"));
    CHECK(std::fabs(me.materials[0].diffuse[0] - 0.5f) < 1e-6f);
    CHECK(std::fabs(me.materials[0].diffuse[2] - 0.125f) < 1e-6f);  // b x the power
    CHECK(std::fabs(me.materials[0].diffuse[3] - 0.5f) < 1e-6f);
    CHECK_EQ(me.materials[0].subsets.size(), size_t(1));
    CHECK_EQ(m.meshFrame(0), 1);
    auto w = m.worldTransform(1);
    CHECK(std::fabs(w[12] - 5.0f) < 1e-6f);  // 3 then the parent's 2
    CHECK_EQ(m.triangleCount(), size_t(2));
    // A broken count fails the load.
    Bytes bad = b;
    bad.resize(bad.size() / 2);
    bool threw = false;
    try { parseModel(bad); } catch (const std::exception&) { threw = true; }
    CHECK(threw);

    Bytes mtl(kMaterialDescSize, 0);
    auto w32 = [&](size_t o, uint32_t v) { for (int i = 0; i < 4; ++i) mtl[o + i] = static_cast<uint8_t>(v >> (8 * i)); };
    auto wf = [&](size_t o, float f) { uint32_t v; std::memcpy(&v, &f, 4); w32(o, v); };
    w32(0, 2); w32(4, 1); w32(0x1c, 1);
    std::memcpy(&mtl[0x20], "media/x.dds", 11);
    wf(0xa4c, 0.25f); wf(0xa58, 1.0f); wf(0x220, -0.1f); w32(0x14, 128); w32(0xf3c, 1);
    MaterialDesc d = parseMaterialDesc(mtl);
    CHECK_EQ(d.version, 2);
    CHECK_EQ(d.visible, 1);
    CHECK_EQ(d.diffuseMap.file, std::string("media/x.dds"));
    CHECK(d.diffuse[0] == 0.25f && d.diffusePower == 1.0f);
    CHECK(d.diffuseMap.scroll[0] == -0.1f);
    CHECK_EQ(d.alphaBoundary, 128);
    CHECK_EQ(d.fog, 1);

    const std::string list = "a.mdl,a,m,x.mtl\r\n\r\nb.mdl,b,n,y.mtl\r\n";
    auto rows = parseCsvList(Bytes(list.begin(), list.end()));
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[1][3], std::string("y.mtl"));

    // A 4 x 4 DXT1 texture: one block, colour 0 red, colour 1 blue, all texels index 1 but the first
    // (index 0) and the last (index 3: two thirds blue).
    Bytes dds(128 + 8, 0);
    std::memcpy(dds.data(), "DDS ", 4);
    auto d32 = [&](size_t o, uint32_t v) { for (int i = 0; i < 4; ++i) dds[o + i] = static_cast<uint8_t>(v >> (8 * i)); };
    d32(4, 124); d32(12, 4); d32(16, 4); d32(76, 32); d32(80, 4); std::memcpy(&dds[84], "DXT1", 4);
    dds[128] = 0x00; dds[129] = 0xf8;  // red 565
    dds[130] = 0x1f; dds[131] = 0x00;  // blue
    d32(132, 0xd5555554u);             // texel 0: 0, texels 1..14: 1, texel 15: 3
    DdsInfo info;
    CHECK(ddsInfo(dds, info) && info.format == "DXT1" && info.width == 4);
    CHECK_EQ(std::string(imageFormat(dds)), std::string("dds"));
    Image img = decodeImage(dds);
    CHECK(img.rgba[0] == 255 && img.rgba[2] == 0 && img.rgba[3] == 255);
    CHECK(img.rgba[4] == 0 && img.rgba[6] == 255);
    CHECK(img.rgba[15 * 4 + 0] == 85 && img.rgba[15 * 4 + 2] == 170);
}

// Motions (.anm): a made-up ANIM (version 2) with two tracks and three frames, and an AMST
// (version 1) with one frame's keys and a LOOP block.
void testMotionFormats() {
    Bytes b;
    auto put = [&](const std::string& s) { b.insert(b.end(), s.begin(), s.end()); };
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i))); };
    auto f32 = [&](float f) { uint32_t w; std::memcpy(&w, &f, 4); u32(w); };
    auto matrix = [&](float tx) { for (int i = 0; i < 16; ++i) f32(i % 5 == 0 ? 1.0f : (i == 12 ? tx : 0.0f)); };
    put("BINVRSN{2}ANIMwalk");
    b.push_back(0);
    put("{");
    u32(24); u32(3); u32(2);
    put("INDX{");
    const char* names[2] = {"Hip", "Arm"};
    for (uint32_t t = 0; t < 2; ++t) {
        u32(1 - t);  // the keys stored in the other order
        u32(3);
        put(names[t]);
        matrix(-1.0f);
        matrix(-2.0f);
    }
    put("}AKEY{");
    for (int f = 0; f < 3; ++f) {
        matrix(100.0f + f);  // offset 0: Arm
        matrix(10.0f + f);   // offset 1: Hip
    }
    put("}}");
    MotionFile m = parseMotion(b);
    CHECK_EQ(m.version, 2u);
    CHECK_EQ(m.clips.size(), size_t(1));
    const MotionClip& c = m.clips[0];
    CHECK_EQ(c.name, std::string("walk"));
    CHECK(c.fps == 24 && c.frameCount == 3 && !c.set);
    CHECK_EQ(c.tracks.size(), size_t(2));
    CHECK_EQ(c.tracks[0].frame, std::string("Hip"));
    CHECK_EQ(c.tracks[0].keys.size(), size_t(3));
    CHECK(c.tracks[0].keys[2][12] == 12.0f && c.tracks[1].keys[1][12] == 101.0f);
    CHECK(c.tracks[0].first[12] == -1.0f && c.tracks[0].last[12] == -2.0f);
    CHECK_EQ(parseMotionHeader(b).animBlocks, 1);

    b.clear();
    put("BINVRSN{\r\n 1\r\n}\r\nAMSTspin");
    b.push_back(0);
    put("{");
    u32(30);
    put("ANIM{AKEY{");
    u32(4); u32(2);
    matrix(5.0f);
    matrix(6.0f);
    put("}FRME{Top");
    b.push_back(0);
    put("}}LOOP{");
    u32(1);
    put("}}");
    MotionFile s = parseMotion(b);
    CHECK_EQ(s.version, 1u);
    CHECK_EQ(s.clips.size(), size_t(1));
    CHECK(s.clips[0].set && s.clips[0].loop && s.clips[0].fps == 30 && s.clips[0].frameCount == 2);
    CHECK_EQ(s.clips[0].tracks.size(), size_t(1));
    CHECK_EQ(s.clips[0].tracks[0].frame, std::string("Top"));
    CHECK(s.clips[0].tracks[0].keys[1][12] == 6.0f && s.clips[0].tracks[0].first[12] == 5.0f);
}

// Tokyo Necro's model shading parameters (model_shading.hpp), with made-up values.
void testModelShading() {
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    using namespace nyan::diesel;
    auto c = scaledColor(0.5f, 0.25f, 1.0f, 2.0f);
    CHECK(near(c[0], 1.0f) && near(c[1], 0.5f) && near(c[2], 2.0f) && near(c[3], 2.0f));

    // The point lights: all of up to 16 as listed; of more, the 16 nearest the eye, nearest first.
    {
        std::vector<ModelLight> ls;
        for (int i = 0; i < 20; ++i) {
            ModelLight l;
            l.position = {static_cast<float>(20 - i), 0.0f, 0.0f};
            ls.push_back(l);
        }
        auto few = selectPointLights(std::vector<ModelLight>(ls.begin(), ls.begin() + 16), {0.0f, 0.0f, 0.0f});
        CHECK(few.size() == 16 && near(few[0].position[0], 20.0f));
        auto many = selectPointLights(ls, {0.0f, 0.0f, 0.0f});
        CHECK(many.size() == 16 && near(many[0].position[0], 1.0f) && near(many[15].position[0], 16.0f));
        auto far = selectPointLights(ls, {100.0f, 0.0f, 0.0f});
        CHECK(far.size() == 16 && near(far[0].position[0], 20.0f) && near(far[15].position[0], 5.0f));
    }

    MaterialDesc d;
    d.diffuse = {0.2f, 0.4f, 0.6f}, d.diffusePower = 0.5f;
    d.ambient = {0.1f, 0.3f, 0.9f}, d.ambientPower = 2.0f;
    d.rim = 1, d.rimColor = {1.0f, 0.0f, 0.0f}, d.rimPower = 0.25f, d.rimRange = 3.0f, d.rimEffectiveLight = 1;
    d.normalMap.enable = 1, d.normalMap.file = "a\\b.dds";
    ModelSubsetDraw s;
    applySubstanceMaterial(s, d);
    CHECK(near(s.diffuse[1], 0.2f) && near(s.diffuse[3], 0.5f));        // alpha: the power
    CHECK(near(s.ambient[0], 0.2f) && near(s.ambient[1], 0.6f) && near(s.ambient[2], 0.6f));  // r, g, g
    CHECK(s.rim && near(s.rimColor[0], 0.25f) && near(s.rimPower, 3.0f) && near(s.rimEffective, 0.0f));
    CHECK_EQ(s.normalMap, std::string("a/b.dds"));
    CHECK(s.specularMap.empty());

    auto up = sceneLightVector({0.0f, 0.0f, 0.0f});
    CHECK(near(up[0], 0.0f) && near(up[1], 1.0f) && near(up[2], 0.0f));
    auto tilted = sceneLightVector({90.0f, 0.0f, 0.0f});  // row 1 of RotationX(90)
    CHECK(near(tilted[0], 0.0f) && near(tilted[1], 0.0f) && near(tilted[2], 1.0f));

    ModelLight l;
    l.position = {0.0f, 0.0f, 2.0f};
    l.color = {1.0f, 0.5f, 0.25f};
    l.power = 1.0f, l.size = 2.0f, l.nearAttenuation = 1.0f, l.farAttenuation = 4.0f;
    PointLightShading p = pointLightShading(l);
    CHECK(near(p.nearAttenuation, 0.5f) && near(p.farAttenuation, 1.0f) && near(p.spotLimit, 0.0f));
    auto lit = pointLightAt(p, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});  // d 2: 1 / (1 + 1 + 4)
    CHECK(near(lit[0], 1.0f / 6.0f) && near(lit[1], 0.5f / 6.0f));
    auto back = pointLightAt(p, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f});
    CHECK(near(back[0], 0.0f));
    l.size = 0.0f;
    CHECK(near(pointLightShading(l).power, 0.0f));
    // A spot looking down from (0, 0, 2) at the origin with a 30 degree range.
    l.size = 1.0f, l.nearAttenuation = 0.0f, l.farAttenuation = 0.0f, l.range = 30.0f;
    l.lookAt = {0.0f, 0.0f, 0.0f};
    p = pointLightShading(l);
    CHECK(p.spotDir[2] > 0.0f && p.spotLimit > 0.0f);
    CHECK(pointLightAt(p, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f})[0] > 0.0f);
    CHECK(near(pointLightAt(p, {5.0f, 0.0f, 1.9f}, {-1.0f, 0.0f, 0.0f})[0], 0.0f));  // outside the cone
    p.spotLimit = -1.0f;
    CHECK(pointLightAt(p, {5.0f, 0.0f, 1.9f}, {-1.0f, 0.0f, 0.0f})[0] > 0.0f);
}

// A target's scene objects draw together at the first entry that starts the scene (priority 0 or
// more, valid, not erased); a target none started draws none (made-up items).
void testSceneOrder() {
    using nyan::diesel::SceneBatch;
    CHECK(!nyan::diesel::startsScene(-1, true, false));
    CHECK(nyan::diesel::startsScene(0, true, false));
    CHECK(!nyan::diesel::startsScene(5, false, false));
    CHECK(!nyan::diesel::startsScene(5, true, true));
    std::vector<int> items = {1, 2, 3, 4};
    std::map<uint32_t, SceneBatch<int>> scenes;
    scenes[0].placed = true, scenes[0].at = 1, scenes[0].items = {10, 11};
    scenes[7].placed = true, scenes[7].at = 3, scenes[7].items = {70};
    scenes[9].items = {90};  // no entry started it
    nyan::diesel::spliceScenes(items, scenes);
    const std::vector<int> want = {1, 10, 11, 2, 3, 70, 4};
    CHECK(items == want);
    // The 3D sprite: corners about the origin, y up; UVs inset half a texel; the anchor.
    const auto q = nyan::diesel::sprite3DQuad(4.0f, 2.0f);
    CHECK(q.position[0][0] == -2.0f && q.position[0][1] == 1.0f);
    CHECK(q.position[3][0] == 2.0f && q.position[3][1] == -1.0f);
    CHECK(q.uv[0][0] == 0.125f && q.uv[0][1] == 0.25f);
    CHECK(q.uv[3][0] == 0.875f && q.uv[3][1] == 0.75f);
    const auto a = nyan::diesel::sprite3DAnchor({0.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 3.0f}, 4.0f, 2.0f);
    CHECK(a[0] == -1.0f && a[1] == 3.0f && a[2] == 3.0f);
    CHECK(nyan::diesel::sprite3DByte(1.0f) == 1.0f);
    CHECK(nyan::diesel::sprite3DByte(0.5f) == 127.0f / 255.0f);
}

// Tokyo Necro's backlog card text as its build reads it for tips (TokyoNecro_en.exe 0x510f50): tags,
// CR / LF / tab, a ruby's '#'s and its braced reading dropped; spaces counted but uncoloured; a UTF-8
// sequence's later bytes uncoloured.
void testBacklogPlainText() {
    PlainText p = plainText("a b<x>c#d{ef}#\tg\xc3\xa9\r\n");
    CHECK(p.text == "a bcdg\xc3\xa9");
    CHECK(p.index == (std::vector<int32_t>{0, -1, 2, 3, 4, 5, 6, -1}));
    // Inside a ruby a '<' is a character, not a tag.
    PlainText r = plainText("#<{x}#z");
    CHECK(r.text == "<z");
    CHECK(r.index == (std::vector<int32_t>{0, 1}));
    CHECK(plainText("").text.empty());
}

// ---- Smooth motion: the picture between two frames (between.hpp), on made-up lists ----------------

DrawItem box(uint64_t id, float x, float y, float w = 10.0f, float h = 10.0f, float alpha = 1.0f) {
    DrawItem d;
    d.kind = DrawItem::Kind::Color;
    d.smoothId = id;
    d.quad.corner = {{{x, y, 1.0f}, {x + w, y, 1.0f}, {x, y + h, 1.0f}, {x + w, y + h, 1.0f}}};
    for (auto& c : d.color) c = {1.0f, 1.0f, 1.0f, alpha};
    return d;
}

void testBetweenItems() {
    DrawItem out;
    // On its way: place and alpha; the same twice: nothing to do; nothing of its name: as drawn.
    DrawItem a = box(1, 0.0f, 0.0f), b = box(1, 8.0f, 4.0f, 10.0f, 10.0f, 0.5f);
    CHECK(mixItem(a, &b, 0.25f, out) == Between::Moved);
    CHECK(out.quad.corner[0][0] == 2.0f && out.quad.corner[3][1] == 11.0f && out.color[0][3] == 0.875f);
    CHECK(mixItem(a, &a, 0.5f, out) == Between::Still);
    CHECK(mixItem(a, nullptr, 0.5f, out) == Between::Unpaired);
    // A cut and a script's jerk stay as drawn, another picture and a half turn too.
    DrawItem cut = a;
    cut.smoothHold = DrawItem::kHoldCut;
    CHECK(mixItem(cut, &b, 0.5f, out) == Between::Cut);
    DrawItem jerk = b;
    jerk.smoothHold = DrawItem::kHoldScript;
    CHECK(mixItem(a, &jerk, 0.5f, out) == Between::Script);
    DrawItem other = b;
    other.blendMode = 2;
    CHECK(mixItem(a, &other, 0.5f, out) == Between::Look);
    DrawItem flipped = a;
    std::swap(flipped.quad.corner[0], flipped.quad.corner[3]);
    std::swap(flipped.quad.corner[1], flipped.quad.corner[2]);
    CHECK(mixItem(a, &flipped, 0.5f, out) == Between::Bends);
    // The app's fade: the frame that takes the last frame's picture moves on with it.
    DrawItem fade = box(2, 0.0f, 0.0f), faded = box(2, 0.0f, 0.0f, 10.0f, 10.0f, 0.0f);
    fade.kind = faded.kind = DrawItem::Kind::Screen;
    fade.screen = faded.screen = 5;
    fade.takeLastFrame = true;
    CHECK(mixItem(fade, &faded, 0.5f, out) == Between::Moved && out.takeLastFrame && out.color[0][3] == 0.5f);
    // Hidden on both sides: nothing to draw again for.
    DrawItem hidden = box(1, 0.0f, 0.0f, 10.0f, 10.0f, 0.0f), away = box(1, 8.0f, 0.0f, 10.0f, 10.0f, 0.0f);
    CHECK(mixItem(hidden, &away, 0.5f, out) == Between::Still);
    // A name that comes twice pairs with nothing; the order is the frame's.
    std::vector<bool> moved;
    auto list = mixItems({box(1, 0, 0), box(3, 0, 0), box(0, 0, 0)}, {box(3, 2, 0), box(1, 2, 0), box(1, 4, 0), box(0, 9, 9)}, 0.5f, moved);
    CHECK(list.size() == 3 && moved == (std::vector<bool>{false, true, false}));
    CHECK(list[1].quad.corner[0][0] == 1.0f && list[0].quad.corner[0][0] == 0.0f);
    // A ribbon's mesh: node by node, its scroll the short way round.
    auto mesh = [](float x, float v) {
        auto m = std::make_shared<std::vector<ParticleVertex>>(3);
        for (auto& p : *m) p.x = x, p.w = 1.0f, p.v = v;
        return m;
    };
    a.mesh = mesh(0.0f, 0.95f), b.mesh = mesh(1.0f, 0.05f);
    a.kind = b.kind = DrawItem::Kind::Texture;
    CHECK(mixItem(a, &b, 0.5f, out) == Between::Moved);
    CHECK(mixItem(a, &a, 0.5f, out) == Between::Still);
    CHECK(out.mesh && (*out.mesh)[0].x == 0.5f && std::fabs((*out.mesh)[2].v - 1.0f) < 1e-5f);
}

void testBetweenModels() {
    auto file = std::make_shared<ModelFile>();
    file->meshes.emplace_back();
    auto model = [&](float x, float turn, float eyeTurn) {
        auto b = std::make_shared<ModelBatch>();
        ModelMeshDraw m;
        m.file = file;
        const float c = std::cos(turn), s = std::sin(turn);
        m.world = {c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, x, 0, 0, 1};
        m.subsets.emplace_back();
        b->meshes.push_back(m);
        const float ec = std::cos(eyeTurn), es = std::sin(eyeTurn);
        b->viewProjection = {ec, 0, es, es, 0, 1, 0, 0, -es, 0, ec, ec, 0, 0, 0, 0};
        DrawItem d;
        d.kind = DrawItem::Kind::Model;
        d.smoothId = 1;
        d.model = b;
        return d;
    };
    DrawItem out, a = model(0, 0, 0), b = model(4, 0.1f, 0.1f);
    CHECK(mixItem(a, &b, 0.5f, out) == Between::Moved && out.model->meshes[0].world[12] == 2.0f);
    CHECK(std::fabs(out.model->viewProjection[3] - std::sin(0.1f) * 0.5f) < 1e-6f);
    CHECK(a.model->meshes[0].world[12] == 0.0f);  // the frame's own is untouched
    CHECK(mixItem(a, &a, 0.5f, out) == Between::Still);
    // A camera that turns a quarter round is cut; a mesh that does stays while the camera goes on.
    b = model(4, 0, 1.5f);
    CHECK(mixItem(a, &b, 0.5f, out) == Between::Bends);
    b = model(4, 1.5f, 0.1f);
    CHECK(mixItem(a, &b, 0.5f, out) == Between::Moved && out.model->meshes[0].world[12] == 0.0f);
}

void testBetweenParticles() {
    auto raw = particleRecord();
    int32_t one = 1;
    std::memcpy(raw.data() + 0x3b4, &one, 4);  // occur.patturn: endless lives
    auto f = parseParticleFile(raw.data(), raw.size());
    CHECK(f.has_value());
    if (!f) return;
    ParticleSystem sys(std::move(*f), {{"dot.png", 10, 10}}, 1234);
    sys.setCamera(nullptr, 512.0f, 45.0f, 1024, 576);
    sys.reset();
    sys.start();
    sys.advance(700.0f);
    auto item = [](std::shared_ptr<ParticleBatch> b) {
        DrawItem d;
        d.kind = DrawItem::Kind::Particles;
        d.smoothId = 1;
        d.particles = std::move(b);
        return d;
    };
    const DrawItem a = item(sys.buildBatches(1024, 576).front());
    CHECK(a.particles->ids.size() == 4 && a.particles->vertices.size() == 16);
    sys.advance(16.6f);
    // A look ahead writes nothing: the same again after it.
    const DrawItem b = item(sys.buildBatches(1024, 576, true).front());
    const DrawItem c = item(sys.buildBatches(1024, 576).front());
    bool same = b.particles->ids == c.particles->ids;
    for (size_t i = 0; i < 16; ++i) same = same && b.particles->vertices[i].y == c.particles->vertices[i].y;
    CHECK(same);
    DrawItem out;
    CHECK(mixItem(a, &a, 0.5f, out) == Between::Still);  // a system at rest
    CHECK(mixItem(a, &b, 0.5f, out) == Between::Moved);
    // Each in the same life is halfway; one born again keeps the frame's place.
    size_t halfway = 0, reborn = 0;
    for (size_t i = 0; i < 4; ++i) {
        const float y = out.particles->vertices[i * 4].y, ya = a.particles->vertices[i * 4].y;
        const auto at = std::find(b.particles->ids.begin(), b.particles->ids.end(), a.particles->ids[i]);
        if (at == b.particles->ids.end()) {
            CHECK(y == ya);
            ++reborn;
            continue;
        }
        const float yb = b.particles->vertices[static_cast<size_t>(at - b.particles->ids.begin()) * 4].y;
        CHECK(std::fabs(y - (ya + yb) * 0.5f) < 1e-3f && yb != ya);
        ++halfway;
    }
    CHECK(halfway > 0 && halfway + reborn == 4);
}

void testBetweenTargets() {
    auto target = [](uint32_t id, bool reset = true, uint32_t copy = 0, bool draw = true, bool delayed = false) {
        RenderTarget t;
        t.id = id, t.width = t.height = 8;
        t.reset = reset, t.copyFrom = copy, t.draw = draw, t.delayed = delayed;
        return t;
    };
    auto on = [](DrawItem d, uint32_t t) {
        d.target = t;
        return d;
    };
    auto shows = [](uint64_t id, uint32_t t) {
        DrawItem d = box(id, 0, 0);
        d.kind = DrawItem::Kind::Target;
        d.renderTarget = t;
        return d;
    };
    using Set = std::set<uint32_t>;
    // 1 has the motion, 2 shows 1, 3 is still: 1 and 2 again, in that order.
    std::vector<DrawItem> items{on(shows(1, 1), 2), on(box(2, 0, 0), 1), on(box(3, 0, 0), 3), shows(4, 2), shows(5, 3)};
    std::vector<RenderTarget> targets{target(1), target(2), target(3)};
    CHECK(targetOrder(items, targets) == (std::vector<uint32_t>{1, 2, 3}));
    CHECK(targetsToRedraw(items, targets, {false, true, false, false, false}) == (Set{1, 2}));
    CHECK(redrawableTargets(items, targets) == (Set{1, 2, 3}));
    // A picture kept from frame to frame is only read; a copy of another target is made again.
    targets = {target(1, false), target(2), target(3, false, 1)};
    CHECK(redrawableTargets(items, targets) == (Set{2, 3}));
    CHECK(targetsToRedraw(items, targets, {false, true, false, false, false}).empty());
    // Feedback: 2 copies 1, which shows 2 as the last frame left it. That picture is gone.
    items = {on(shows(1, 2), 1), shows(2, 2), shows(3, 1)};
    targets = {target(1), target(2, false, 1)};
    CHECK(targetOrder(items, targets) == (std::vector<uint32_t>{1, 2}));
    CHECK(redrawableTargets(items, targets) == (Set{2}));
    items = {on(shows(1, 1), 1), shows(2, 1)};
    CHECK(redrawableTargets(items, {target(1)}).empty());
    // A delayed one is drawn when the screen comes to it; one it never comes to was not drawn.
    items = {on(box(1, 0, 0), 1), on(box(2, 0, 0), 2), shows(3, 1)};
    CHECK(redrawableTargets(items, {target(1, true, 0, true, true), target(2, true, 0, true, true)}) == (Set{1}));
    // Captures. Taken and shown by the screen's pass: again. Shown by its name before that, or in a
    // target: the frame's, and the target, made from the capture before it, stays too.
    auto screen = [](uint64_t id, uint32_t s, bool capture, float alpha = 1.0f) {
        DrawItem d = box(id, 0, 0, 10, 10, alpha);
        d.kind = DrawItem::Kind::Screen;
        d.screen = s, d.capture = capture;
        return d;
    };
    CHECK(capturesToRetake({screen(1, 7, true), screen(2, 7, false), screen(3, 8, false)}) == (Set{7}));
    CHECK(capturesToRetake({screen(1, 7, true, 0.0f), screen(2, 7, false)}) == (Set{7}));
    CHECK(capturesToRetake({screen(1, 7, true, 0.0f)}).empty());
    CHECK(capturesToRetake({screen(2, 7, false), screen(1, 7, true)}).empty());
    CHECK(capturesToRetake({on(screen(2, 7, false), 1), screen(1, 7, true)}).empty());
    items = {on(screen(1, 7, false), 1), shows(2, 1), screen(3, 7, true)};
    CHECK(redrawableTargets(items, {target(1)}).empty());
    CHECK(redrawableTargets(items, {target(1, true, 0, true, true)}).empty());
    items = {on(screen(1, 7, false), 1), screen(3, 7, true), shows(2, 1)};
    CHECK(redrawableTargets(items, {target(1)}).empty());
    CHECK(redrawableTargets(items, {target(1, true, 0, true, true)}) == (Set{1}));
}

void testScriptMotion() {
    ScriptMotion m;
    // The engine foresees a thing at rest, the script moves it by 4 each frame: from the third on it is
    // expected; when it stops, so does what is expected.
    auto next = [&](float drawnAt) {
        std::vector<DrawItem> p{box(1, drawnAt, 0.0f)};
        m.correct({box(1, drawnAt, 0.0f)}, p);
        return p[0];
    };
    CHECK(next(0.0f).quad.corner[0][0] == 0.0f);
    DrawItem d = next(4.0f);  // the first step: no telling yet
    CHECK(d.smoothHold == 0 && d.quad.corner[0][0] == 4.0f);
    d = next(8.0f);
    CHECK(d.smoothHold == 0 && d.quad.corner[0][0] == 12.0f && d.quad.corner[3][0] == 22.0f);
    d = next(12.0f);
    CHECK(d.smoothHold == 0 && d.quad.corner[0][0] == 16.0f);
    d = next(12.0f);
    CHECK(d.smoothHold == 0 && d.quad.corner[0][0] == 12.0f);
    // Back and forth is not steady.
    next(20.0f), next(12.0f);
    CHECK(next(20.0f).smoothHold == DrawItem::kHoldScript);
    // A text in a window the script moves goes with the window, and its shadow with the text.
    ScriptMotion t;
    std::vector<DrawItem> p;
    auto frame = [](float x) {
        DrawItem glyph = box(2, x, 0.0f);
        glyph.kind = DrawItem::Kind::Glyph;
        glyph.smoothPart = 3;
        DrawItem shadow;
        shadow.kind = DrawItem::Kind::Shadow;
        shadow.smoothId = 2, shadow.smoothPart = 9;
        auto batch = std::make_shared<ShadowBatch>();
        batch->glyphs = {glyph};
        shadow.shadow = batch;
        return std::vector<DrawItem>{box(1, x, 0.0f, 50.0f), shadow, glyph};
    };
    for (float x : {0.0f, 4.0f, 8.0f}) {
        p = frame(x);
        t.correct(frame(x), p);
    }
    CHECK(p[0].quad.corner[0][0] == 12.0f && p[2].quad.corner[0][0] == 12.0f);
    CHECK(p[1].shadow->glyphs[0].quad.corner[0][0] == 12.0f);
    p = frame(30.0f);
    t.correct(frame(30.0f), p);
    CHECK(p[0].smoothHold == DrawItem::kHoldScript && p[2].smoothHold == DrawItem::kHoldScript);
    CHECK(p[1].shadow->glyphs[0].smoothHold == DrawItem::kHoldScript);
    // A scene whose camera the script moves after a running model: foreseen once more while it is steady,
    // else the whole scene is held (the model would run out of a camera that stands).
    ScriptMotion c;
    auto model = [](float at, float eye) {
        auto b = std::make_shared<ModelBatch>();
        b->meshes.emplace_back();
        b->meshes[0].world[12] = at;
        b->viewProjection = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -eye, 0, 0, 1};
        b->eye = {eye, 0.0f, 0.0f};
        DrawItem d;
        d.kind = DrawItem::Kind::Model;
        d.smoothId = 4;
        d.model = b;
        return d;
    };
    auto run = [&](float eye) {
        p = {model(eye + 0.25f, eye)};
        c.correct({model(eye, eye)}, p);
        return p[0];
    };
    run(0.0f);
    CHECK(run(0.25f).model->viewProjection[12] == -0.25f);  // the first step: no telling yet
    DrawItem scene = run(0.5f);
    CHECK(scene.smoothHold == 0 && scene.model->viewProjection[12] == -0.75f && scene.model->eye[0] == 0.75f);
    CHECK(run(2.0f).smoothHold == DrawItem::kHoldScript);
    run(2.0f);
    scene = run(2.0f);  // at rest: as the engine lays it out
    CHECK(scene.smoothHold == 0 && scene.model->viewProjection[12] == -2.0f);
}

int main() {
    testCrypto();
    testNpk();
    testArchivesOrder();
    testSettingIni();
    testExeKey();
    testNativeColumn();
    testDetectionSynthetic();
    testEasingAndAction();
    testSaveStore();
    testInput();
    testSystemConfig();
    testRandom();
    testTextTokenizer();
    testOggInfo();
    testFlac();
    testAviInfo();
    testCurveLimitAndPower();
    testSpriteGeometry();
    testTextLayout();
    testMovieClock();
    testShake();
    testParticles();
    testParticleEmitters();
    testSmoke();
    testSplitFace();
    testColorBalance();
    testReverb();
    testN1Script();
    testIniFile();
    testModelFormats();
    testMorphBlendAndLipLevel();
    testMotionFormats();
    testModelShading();
    testSceneOrder();
    testBacklogPlainText();
    testBetweenItems();
    testBetweenModels();
    testBetweenParticles();
    testBetweenTargets();
    testScriptMotion();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("diesel tests passed");
    return 0;
}
