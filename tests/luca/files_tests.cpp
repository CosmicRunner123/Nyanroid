// PAK archives, the exe reader, the file manager and the PARAM tables, on made-up files.

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "check.hpp"
#include "nyan/common/error.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/pak_archive.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/system_cnf.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

// ---- Files and folders in memory ----

class MemoryFile final : public RandomAccessFile {
public:
    explicit MemoryFile(Bytes data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > data_.size() || length > data_.size() - offset) fail("Read past the end");
        if (length) std::memcpy(dst, data_.data() + offset, length);
    }

private:
    Bytes data_;
};

std::shared_ptr<RandomAccessFile> memoryFile(Bytes data) {
    return std::make_shared<MemoryFile>(std::move(data));
}

class MemoryFolder final : public GameFolder {
public:
    std::map<std::string, Bytes> files;  // by path

    std::vector<std::string> list() const override { return namesIn(""); }
    std::vector<std::string> listDir(const std::string& sub) const override { return namesIn(sub + "/"); }
    std::unique_ptr<RandomAccessFile> open(const std::string& name) const override {
        for (const auto& [path, data] : files)
            if (toLowerAscii(path) == toLowerAscii(name)) return std::make_unique<MemoryFile>(data);
        return nullptr;
    }
    std::string displayName() const override { return "memory"; }

private:
    std::vector<std::string> namesIn(const std::string& folder) const {
        std::vector<std::string> out;
        for (const auto& [path, data] : files) {
            const std::string rest = path.substr(std::min(path.size(), folder.size()));
            if (toLowerAscii(path).starts_with(toLowerAscii(folder)) && rest.find('/') == std::string::npos)
                out.push_back(rest);
        }
        return out;
    }
};

// ---- Little-endian output ----

class Writer {
public:
    Bytes data;

    void number(uint64_t v, size_t bytes) {
        for (size_t i = 0; i < bytes; ++i) data.push_back(static_cast<uint8_t>(v >> (8 * i)));
    }
    void u8(uint64_t v) { number(v, 1); }
    void u16(uint64_t v) { number(v, 2); }
    void u24(uint64_t v) { number(v, 3); }
    void u32(uint64_t v) { number(v, 4); }
    void text(std::string_view s) { data.insert(data.end(), s.begin(), s.end()); }
    void string(std::string_view s) {
        text(s);
        u8(0);
    }
    void wide(std::string_view s) {  // ASCII only
        for (char c : s) u16(static_cast<uint8_t>(c));
        u16(0);
    }
    void align(size_t n) {
        while (data.size() % n) u8(0);
    }
    void put32(size_t at, uint32_t v) {
        for (size_t i = 0; i < 4; ++i) data[at + i] = static_cast<uint8_t>(v >> (8 * i));
    }
    void put16(size_t at, uint16_t v) {
        for (size_t i = 0; i < 2; ++i) data[at + i] = static_cast<uint8_t>(v >> (8 * i));
    }
};

std::string text(const Bytes& b) {
    return std::string(b.begin(), b.end());
}

// ---- Archives ----

struct Pak {
    uint32_t firstId = 0;
    std::vector<std::pair<std::string, std::string>> files;  // name, data
    std::vector<std::tuple<int, int, std::vector<uint64_t>>> tables;  // extension, bytes per file, values
    std::vector<PakPictureInfo> info;
    std::string prefix;
    bool names = true;
};

Bytes make(const Pak& p) {
    constexpr uint32_t kBlock = 16;
    Writer w;
    w.u32(0);
    w.u32(p.files.size());
    w.u32(p.firstId);
    w.u32(kBlock);
    w.u32(0);
    for (int i = 0; i < 3; ++i) w.u32(0);
    w.u8(p.tables.size());
    w.u8((p.info.empty() ? 0 : 1) | 2);
    const size_t tablesAt = w.data.size();
    for (const auto& [id, bytes, values] : p.tables) {
        w.u8(static_cast<uint64_t>(id));
        w.u8(static_cast<uint64_t>(bytes));
        w.u32(0);
    }
    w.align(4);
    const size_t namesAt = w.data.size();
    w.u32(0);
    const size_t recordsAt = w.data.size();
    for (size_t i = 0; i < p.files.size(); ++i) {
        w.u32(0);
        w.u32(p.files[i].second.size());
    }
    for (const PakPictureInfo& info : p.info)
        for (int16_t word : info) w.u16(static_cast<uint16_t>(word));
    if (!p.prefix.empty()) {
        w.put32(16, static_cast<uint32_t>(w.data.size()));
        w.string(p.prefix);
    }
    if (p.names) {
        w.put32(namesAt, static_cast<uint32_t>(w.data.size()));
        for (const auto& [name, data] : p.files) w.string(name);
    }
    for (size_t i = 0; i < p.tables.size(); ++i) {
        const auto& [id, bytes, values] = p.tables[i];
        w.put32(tablesAt + 6 * i + 2, static_cast<uint32_t>(w.data.size()));
        for (uint64_t v : values) w.number(v, static_cast<size_t>(bytes));
    }
    w.put32(0, static_cast<uint32_t>(w.data.size()));
    for (size_t i = 0; i < p.files.size(); ++i) {
        if (p.files[i].second.empty()) continue;  // an empty slot has no place
        w.align(kBlock);
        w.put32(recordsAt + 8 * i, static_cast<uint32_t>(w.data.size() / kBlock));
        w.text(p.files[i].second);
    }
    return w.data;
}

void archiveTests() {
    Pak p;
    p.firstId = 500;
    p.files = {{"alpha", "first"}, {"Beta", ""}, {"gamma", "the third one"}, {"ALPHA", "again"}};
    p.tables = {{1, 2, {1, 2, 3, 0xFFFF}},
                {3, 1, {9, 8, 7, 0x80}},
                {0xB, 8, {1, 2, 0x1122334455667788, 4}},
                {5, 4, {1, 2, 3, 0xDEADBEEF}}};
    p.info = {{10, 20, 30, 40, 50, 60}, {0, 0, 0, 0, 0, 0}, {-1, -2, -3, -4, -5, -6}, {1, 1, 1, 1, 1, 1}};
    p.prefix = "BOX/";
    const Bytes data = make(p);
    const PakArchive pak(memoryFile(data), "TEST.PAK");
    CHECK_EQ(pak.count(), size_t{4});
    CHECK_EQ(pak.firstId(), 500u);
    CHECK_EQ(pak.blockSize(), 16u);
    CHECK_EQ(int{pak.flags()}, 3);
    CHECK_EQ(pak.namePrefix(), std::string("BOX/"));
    CHECK(pak.hasNames());
    CHECK_EQ(pak.entries()[1].name, std::string("Beta"));
    CHECK_EQ(text(pak.read(0)), std::string("first"));
    CHECK(pak.read(1).empty());
    CHECK_EQ(text(pak.read(2)), std::string("the third one"));
    CHECK_EQ(text(pak.open(2)->readAt(4, 5)), std::string("third"));
    CHECK(throws([&] { pak.open(2)->readAt(4, 50); }));
    CHECK(throws([&] { pak.read(4); }));
    // Without regard to case; the last of two equal names.
    CHECK_EQ(pak.find("Alpha").value_or(99), size_t{3});
    CHECK_EQ(pak.find("BETA").value_or(99), size_t{1});
    CHECK(!pak.find("BOX/alpha"));
    CHECK_EQ(pak.extensions().size(), size_t{4});
    CHECK_EQ(pak.extensionValue(1, 3), 0xFFFFu);
    CHECK_EQ(pak.extensionValue(3, 3), 0x80u);
    CHECK_EQ(pak.extensionValue(0xB, 2), 0x1122334455667788u);
    CHECK_EQ(pak.extensionValue(5, 3), 0xDEADBEEFu);
    CHECK_EQ(pak.extensionValue(2, 0), 0u);
    CHECK_EQ(pak.pictureInfo()[2][5], -6);
    CHECK_EQ(pak.pictureInfo()[0][1], 20);

    // A header longer than the exe's first read.
    Pak big;
    for (int i = 0; i < 400; ++i) big.files.push_back({"file" + std::to_string(i), std::to_string(i * 7)});
    const PakArchive many(memoryFile(make(big)), "MANY.PAK");
    CHECK(many.headerLength() > 0x800);
    CHECK_EQ(text(many.read(many.find("FILE399").value())), std::string("2793"));

    Pak bare = big;
    bare.names = false;
    const PakArchive nameless(memoryFile(make(bare)), "BARE.PAK");
    CHECK(!nameless.hasNames());
    CHECK(!nameless.find("file1"));
    CHECK_EQ(text(nameless.read(1)), std::string("7"));

    // Damaged files.
    CHECK(throws([&] { PakArchive(memoryFile(Bytes(8, 0)), "SHORT.PAK"); }));
    CHECK(throws([&] { PakArchive(memoryFile(Bytes(100, 0)), "ZEROS.PAK"); }));
    Bytes cut(data.begin(), data.begin() + 60);
    CHECK(throws([&] { PakArchive(memoryFile(cut), "CUT.PAK"); }));
    Bytes endless = data;
    endless[7] = 0x7F;  // the number of files
    CHECK(throws([&] { PakArchive(memoryFile(endless), "COUNT.PAK"); }));
    // An archive that was copied only in part gives what it has.
    Bytes part(data.begin(), data.end() - 17);
    const PakArchive partial(memoryFile(part), "PART.PAK");
    CHECK_EQ(text(partial.read(0)), std::string("first"));
    CHECK(throws([&] { partial.read(3); }));
}

// ---- An exe ----

constexpr uint64_t kBase = 0x140000000;

// One node of a version resource; the children follow the value.
Bytes versionNode(std::string_view key, bool isText, const Bytes& value, const std::vector<Bytes>& children) {
    Writer w;
    w.u16(0);
    w.u16(isText ? value.size() / 2 : value.size());
    w.u16(isText);
    w.wide(key);
    w.align(4);
    w.data.insert(w.data.end(), value.begin(), value.end());
    for (const Bytes& c : children) {
        w.align(4);
        w.data.insert(w.data.end(), c.begin(), c.end());
    }
    w.put16(0, static_cast<uint16_t>(w.data.size()));
    return w.data;
}

Bytes versionResource(std::string_view product) {
    auto wide = [](std::string_view s) {
        Writer w;
        w.wide(s);
        return w.data;
    };
    Writer fixed;
    fixed.u32(0xFEEF04BD);
    fixed.u32(0x10000);
    for (uint32_t v : {0x00020001u, 0x00040003u, 0x00060005u, 0x00080007u}) fixed.u32(v);
    fixed.data.resize(52);
    const Bytes table = versionNode(
        "041104b0", true, {},
        {versionNode("ProductName", true, wide(product), {}), versionNode("FileVersion", true, wide("2, 1"), {})});
    return versionNode("VS_VERSION_INFO", false, fixed.data,
                       {versionNode("VarFileInfo", true, {}, {}), versionNode("StringFileInfo", true, {}, {table})});
}

struct Resource {
    std::string type;  // a name, or "#16"
    uint32_t id;
    Bytes data;
};

// Two sections: .data at 0x1000, whose last 64 bytes are not in the file, and .rsrc at 0x2000.
constexpr uint32_t kNarrowBase = 0x400000;  // of a 32-bit exe

Bytes makeExe(const Bytes& data, const std::vector<Resource>& resources, uint32_t timestamp = 0x12345678,
              uint16_t machine = 0x8664) {
    Writer rsrc;
    std::map<std::string, std::vector<const Resource*>> types;
    for (const Resource& r : resources) types[r.type].push_back(&r);
    struct Fix {
        size_t at;
        const Resource* resource;
        std::string name;
    };
    std::vector<Fix> fixes;
    auto head = [&](size_t named, size_t numbered) {
        for (int i = 0; i < 3; ++i) rsrc.u32(0);
        rsrc.u16(named);
        rsrc.u16(numbered);
    };
    size_t named = 0;
    for (const auto& [type, list] : types) named += type[0] != '#';
    head(named, types.size() - named);
    const size_t root = rsrc.data.size();
    for (size_t i = 0; i < 2 * types.size(); ++i) rsrc.u32(0);
    size_t slot = root;
    for (const bool wantName : {true, false}) {
        for (const auto& [type, list] : types) {
            if ((type[0] != '#') != wantName) continue;
            if (wantName) fixes.push_back({slot, nullptr, type});
            else rsrc.put32(slot, static_cast<uint32_t>(std::stoul(type.substr(1))));
            rsrc.put32(slot + 4, static_cast<uint32_t>(rsrc.data.size()) | 0x80000000);
            slot += 8;
            head(0, list.size());
            const size_t ids = rsrc.data.size();
            for (size_t i = 0; i < 2 * list.size(); ++i) rsrc.u32(0);
            for (size_t i = 0; i < list.size(); ++i) {
                rsrc.put32(ids + 8 * i, list[i]->id);
                rsrc.put32(ids + 8 * i + 4, static_cast<uint32_t>(rsrc.data.size()) | 0x80000000);
                head(0, 1);
                rsrc.u32(1041);
                rsrc.u32(rsrc.data.size() + 4);  // the leaf follows
                fixes.push_back({rsrc.data.size(), list[i], {}});
                for (int k = 0; k < 4; ++k) rsrc.u32(0);
            }
        }
    }
    for (const Fix& f : fixes) {
        rsrc.align(4);
        if (!f.resource) {
            rsrc.put32(f.at, static_cast<uint32_t>(rsrc.data.size()) | 0x80000000);
            rsrc.u16(f.name.size());
            for (char c : f.name) rsrc.u16(static_cast<uint8_t>(c));
            continue;
        }
        rsrc.put32(f.at, static_cast<uint32_t>(0x2000 + rsrc.data.size()));
        rsrc.put32(f.at + 4, static_cast<uint32_t>(f.resource->data.size()));
        rsrc.data.insert(rsrc.data.end(), f.resource->data.begin(), f.resource->data.end());
    }

    Writer w;
    w.text("MZ");
    w.data.resize(0x3C);
    w.u32(0x40);
    w.text(std::string_view("PE\0\0", 4));
    w.u16(machine);
    w.u16(2);
    w.u32(timestamp);
    w.u32(0);
    w.u32(0);
    const bool narrow = machine == 0x14C;  // PE32, whose list of directories starts 16 bytes earlier
    w.u16(narrow ? 224 : 240);
    w.u16(0x22);
    const size_t optional = w.data.size(), list = optional + (narrow ? 96 : 112);
    w.u16(narrow ? 0x10B : 0x20B);
    w.data.resize(optional + (narrow ? 28 : 24));
    w.number(narrow ? kNarrowBase : kBase, narrow ? 4 : 8);
    w.data.resize(list - 4);
    w.u32(16);
    w.data.resize(list + 16);
    w.u32(resources.empty() ? 0 : 0x2000);
    w.u32(resources.empty() ? 0 : rsrc.data.size());
    w.data.resize(optional + (narrow ? 224 : 240));
    const size_t dataAt = 0x400, rsrcAt = dataAt + ((data.size() + 0x1FF) & ~size_t{0x1FF});
    auto section = [&](std::string_view name, size_t size, uint32_t address, size_t fileSize, size_t at) {
        w.text(name);
        for (size_t i = name.size(); i < 8; ++i) w.u8(0);
        w.u32(size);
        w.u32(address);
        w.u32(fileSize);
        w.u32(at);
        w.data.resize(w.data.size() + 16);
    };
    section(".data", rsrcAt - dataAt + 64, 0x1000, rsrcAt - dataAt, dataAt);
    section(".rsrc", rsrc.data.size(), 0x2000, rsrc.data.size(), rsrcAt);
    w.data.resize(dataAt);
    w.data.insert(w.data.end(), data.begin(), data.end());
    w.data.resize(rsrcAt);
    w.data.insert(w.data.end(), rsrc.data.begin(), rsrc.data.end());
    return w.data;
}

void exeTests() {
    Writer d;
    d.u32(0xFFFFFFFE);
    d.u32(0x3FC00000);  // 1.5f
    d.number(0x4004000000000000, 8);  // 2.5
    d.string("a string");                                                              // at +16
    d.align(4);                                                                        // +28
    d.data.insert(d.data.end(), {0x42, 0x30, 0x3D, 0xD8, 0x00, 0xDE, 0x3D, 0xD8, 0, 0});  // a kana, a pair, half a pair
    d.data.resize(0x200, 0xAA);
    const Bytes data = makeExe(d.data, {{"PAK", 134, make({1, {{"shader", "text"}}, {}, {}, "", true})},
                                        {"PAK", 135, Bytes{1, 2, 3}},
                                        {"#16", 1, versionResource("Made up")}});
    const ExeImage exe(memoryFile(data), "game.exe");
    CHECK_EQ(exe.base(), kBase);
    CHECK_EQ(exe.timestamp(), 0x12345678u);
    CHECK_EQ(exe.sections().size(), size_t{2});
    CHECK_EQ(exe.sections()[0].name, std::string(".data"));
    CHECK_EQ(exe.i32(kBase + 0x1000), -2);
    CHECK_EQ(exe.f32(kBase + 0x1004), 1.5f);
    CHECK_EQ(exe.f64(kBase + 0x1008), 2.5);
    CHECK_EQ(exe.string(kBase + 0x1010), std::string("a string"));
    CHECK_EQ(exe.wideString(kBase + 0x101C), std::string("\xE3\x81\x82\xF0\x9F\x98\x80\xEF\xBF\xBD"));
    // What the file doesn't have of the section is 0, also where a read crosses into it.
    CHECK_EQ(exe.u32(kBase + 0x1200), 0u);
    CHECK(exe.read(kBase + 0x11FE, 4) == (Bytes{0xAA, 0xAA, 0, 0}));
    CHECK(exe.contains(kBase + 0x1000, 0x240));
    CHECK(!exe.contains(kBase + 0x1000, 0x241));
    CHECK(throws([&] { exe.u32(kBase + 0x123E); }));
    CHECK(throws([&] { exe.u8(kBase); }));

    CHECK_EQ(exe.resources().size(), size_t{3});
    CHECK(exe.resource("pak", "#135") != nullptr);
    CHECK(exe.resource("PAK", "#136") == nullptr);
    CHECK_EQ(exe.resource("PAK", "#135")->language, uint16_t{1041});
    CHECK(exe.read(*exe.resource("PAK", "#135")) == (Bytes{1, 2, 3}));
    CHECK_EQ(text(PakArchive(exe.open(*exe.resource("PAK", "#134")), "#134").read(0)), std::string("text"));
    CHECK_EQ(exe.version().fileText(), std::string("2.1.4.3"));
    CHECK_EQ(exe.version().product[0], uint16_t{6});
    CHECK_EQ(exe.version().text("ProductName"), std::string("Made up"));
    CHECK_EQ(exe.version().text("FileVersion"), std::string("2, 1"));
    CHECK_EQ(exe.version().text("Nothing"), std::string());
    CHECK(isLucaExe(exe));
    CHECK(identifyExe(exe).game == LucaGame::Unknown);

    // Another build of a known exe: its places are looked up in a list, and what the exe itself points to is read as it is.
    {
        Writer w;
        w.string("other");                       // +0
        w.align(8);
        w.number(kBase + 0x1000, 8);             // +8, a pointer
        w.string("a longer text than before");   // +16
        w.align(4);
        w.u32(7);                                // +44
        w.data.resize(0x200, 0xAA);
        static constexpr ExeMove kMoves[] = {{kBase + 0x1100, kBase + 0x1108, -0xF8}, {kBase + 0x1200, kBase + 0x1204, -0x1F0},
                                             {kBase + 0x1300, kBase + 0x1304, -0x2D4}};
        const ExeImage moved(memoryFile(makeExe(w.data, {{"PAK", 135, Bytes{1, 2, 3}}})), "moved.exe", kMoves);
        CHECK_EQ(moved.string(moved.pointer(kBase + 0x1100)), std::string("other"));
        CHECK_EQ(moved.string(kBase + 0x1200), std::string("a longer text than before"));
        CHECK_EQ(moved.i32(kBase + 0x1300), 7);
        CHECK(moved.contains(kBase + 0x1300, 4) && !moved.contains(kBase + 0x1300, 8) && !moved.contains(kBase + 0x1000, 1));
        CHECK(throws([&] { moved.u32(kBase + 0x1000); }));     // not in the list
        CHECK(throws([&] { moved.string(kBase + 0x1204); }));  // just behind a place
        CHECK_EQ(moved.here(0), uint64_t{0});
        CHECK_EQ(moved.string(moved.here(kBase + 0x1010)), std::string("a longer text than before"));
        CHECK(moved.read(*moved.resource("PAK", "#135")) == (Bytes{1, 2, 3}));
        CHECK_EQ(moved.read(moved.sections()[0]).size(), size_t{0x200});
        CHECK_EQ(readExeTable(moved, {kBase + 0x1100, "s", 1})[0][0].text, std::string("other"));
    }

    // Another build of a known game keeps the game's rules but not its addresses.
    const Resource pak{"PAK", 134, Bytes{0}};
    // What only the lengths of the unreadable functions say of films (tasks/movie.cpp).
    const MovieTaskRules film = movieTaskRulesFor(exe, LucaGame::SummerPocketsRB), second = movieTaskRulesFor(exe, LucaGame::Loopers);
    CHECK(film.holdsMessages && film.framesWhileOpening && film.underScene && !film.videoVolume);
    CHECK(!second.holdsMessages && !second.framesWhileOpening && second.sceneGroups == 9);
    const ExeImage other(memoryFile(makeExe(d.data, {pak, {"#16", 1, versionResource("CARTAGRA")}})), "other.exe");
    CHECK(identifyExe(other).game == LucaGame::Cartagra);
    CHECK(!identifyExe(other).knownBuild);
    const ExeImage known(memoryFile(makeExe(d.data, {pak, {"#16", 1, versionResource("Kanon")}}, 0x68352FDE)),
                         "known.exe");
    CHECK(identifyExe(known).game == LucaGame::Kanon);
    CHECK(identifyExe(known).knownBuild);

    CHECK(throws([&] { ExeImage(memoryFile(Bytes(10, 0)), "tiny.exe"); }));
    CHECK(throws([&] { ExeImage(memoryFile(makeExe(d.data, {}, 0, 0xAA64)), "arm.exe"); }));
    CHECK(throws([&] { ExeImage(memoryFile(Bytes(data.begin(), data.end() - 1)), "cut.exe"); }));
    CHECK(throws([&] { readExeVersion(Bytes(3, 0)); }));

    MemoryFolder folder;
    folder.files["a_tool.exe"] = makeExe(d.data, {}, 0, 0x14C);
    folder.files["b_setup.exe"] = makeExe(d.data, {});
    CHECK_EQ(findLucaExe(folder), std::string());
    folder.files["Game.EXE"] = data;
    CHECK_EQ(findLucaExe(folder), std::string("Game.EXE"));

    // A 32-bit exe: other places in its headers, and pointers of four bytes.
    Writer narrow;
    narrow.u32(kNarrowBase + 0x1008);
    narrow.u32(kNarrowBase + 0x100C);
    narrow.string("one");
    narrow.string("two");
    const ExeImage small(memoryFile(makeExe(narrow.data, {{"#16", 1, versionResource("Little Busters! English Edition")}}, 0x5AB8E714, 0x14C)), "small.exe");
    CHECK_EQ(small.base(), uint64_t{kNarrowBase});
    CHECK_EQ(small.pointerSize(), 4u);
    CHECK_EQ(small.string(small.pointer(kNarrowBase + 0x1000 + small.pointerSize())), std::string("two"));
    CHECK_EQ(exe.pointerSize(), 8u);
    CHECK_EQ(exe.pointer(kBase + 0x1000), exe.u64(kBase + 0x1000));
    CHECK(isLucaExe(small));  // by its name: it has no shaders inside
    CHECK(identifyExe(small).game == LucaGame::LittleBusters);
    CHECK(identifyExe(small).knownBuild);
    // A table of numbers and texts in it: two rows of i32, i16, two u8, f32 and a pointer to each kind of text.
    Writer rows;
    for (int i = 0; i < 2; ++i) {
        rows.u32(static_cast<uint32_t>(-5 + i));
        rows.u32(0x0201FFFEu);  // -2, 1, 2
        rows.u32(0x3FC00000u);  // 1.5
        rows.u32(i == 0 ? kNarrowBase + 0x1028 : 0);
        rows.u32(i == 0 ? kNarrowBase + 0x102C : 0);
    }
    rows.string("one");
    for (const uint32_t wide : {0x00410042u, 0x00003042u}) rows.u32(wide);
    const ExeImage tables(memoryFile(makeExe(rows.data, {}, 0, 0x14C)), "tables.exe");
    const ExeTable table{kNarrowBase + 0x1000, "ihbbfsw", 2};
    CHECK_EQ(rowBytes(table, 4), size_t{20});
    CHECK_EQ(rowBytes(table, 8), size_t{28});
    const std::vector<ExeRow> read = readExeTable(tables, table);
    CHECK_EQ(read.size(), size_t{2});
    CHECK(read[0][0].number == -5 && read[0][1].number == -2 && read[0][2].number == 1 && read[0][3].number == 2);
    CHECK(read[0][4].real == 1.5f && read[0][5].text == "one" && read[0][6].text == "BA\xE3\x81\x82");
    CHECK(read[1][0].number == -4 && read[1][5].text.empty() && read[1][6].text.empty());
    CHECK(readExeNumbers(tables, {kNarrowBase + 0x1000, "i", 2}) == (std::vector<int32_t>{-5, 0x0201FFFE}));
    CHECK(throws([&] { readExeTable(tables, {kNarrowBase + 0x900000, "i", 1}); }));
    CHECK(throws([&] { readExeTable(tables, {kNarrowBase + 0x1000, "x", 1}); }));
    CHECK_EQ(little_busters::allTables().size(), size_t{64});

    // The names of the script's commands lie behind pointers too.
    Writer names;
    for (const uint32_t at : {0x1020u, 0x1024u, 0u, 0x1029u, 0x102Eu, 0u}) names.u32(at ? kNarrowBase + at : 0);
    names.data.resize(0x20);
    for (const char* name : {"EQU", "EQUN", "MINE", "UNKNOWN"}) names.string(name);
    const CommandNames commands = CommandNames::read(ExeImage(memoryFile(makeExe(names.data, {}, 0, 0x14C)), "names.exe"));
    CHECK(commands.common == (std::vector<std::string>{"EQU", "EQUN"}));
    CHECK(commands.game == (std::vector<std::string>{"MINE"}));
}

// ---- A game folder ----

// `count` files called NAME0, NAME1, ... with their own name as content.
Pak numbered(uint32_t firstId, const std::string& name, int count) {
    Pak p;
    p.firstId = firstId;
    for (int i = 0; i < count; ++i) p.files.push_back({name + std::to_string(i), name + std::to_string(i)});
    return p;
}

Pak fontTable(uint32_t firstId, std::vector<std::string> names) {
    Pak p;
    p.firstId = firstId;
    for (std::string& n : names) p.files.push_back({std::move(n), "x"});
    return p;
}

MemoryFolder makeGame(const std::string& width) {
    MemoryFolder f;
    f.files["files/SCRIPT.PAK"] =
        make(numbered(700, "script", 3));  // the exe numbers them from 1 whatever is in the header
    f.files["files/PARAM.PAK"] = make(numbered(990, "_table", 2));
    f.files["files/SYSSE.PAK"] = make(numbered(1, "beep", 8));

    Pak bg = numbered(1, "bg", 8);
    bg.tables = {
        {1, 2, {0, 0, 0, 0, 0, 1, 6, 0}}, {3, 1, {3, 1, 1, 2, 1, 0, 0, 0xFE}}, {4, 2, {0, 5, 0, 0, 0, 0, 0, 0}}};
    bg.info.assign(8, PakPictureInfo{640, 480, 1, 2, 3, 4});
    f.files["files/image/BGCG.PAK"] = make(bg);
    Pak parts = numbered(64000, "part", 2);
    parts.prefix = "PARTS/";
    f.files["files/image/PARTS.PAK"] = make(parts);
    f.files["files/image/MANUAL.PAK"] = make(numbered(64500, "page", 1));
    f.files["files/image/MANUAL_DECK.PAK"] = make(numbered(62000, "deckpage", 1));

    f.files["files/music/MUSIC.PAK"] = make(numbered(100001, "song", 2));
    f.files["files/se/SE.PAK"] = make(numbered(200001, "noise", 3));
    f.files["files/voice/VOICE.PAK"] = make(numbered(1, "voice", 20));

    const std::string font = "files/font_win32_" + width + "/", chinese = "files/fontzc_win32_" + width + "/";
    f.files[font + "FONT__INFO.PAK"] = make(fontTable(0, {"info16", "info24", "info100"}));
    f.files[font + "FONT_GOTHIC1.PAK"] = make(numbered(100, "g", 3));
    f.files[font + "FONT_PATCH__INFO.PAK"] = make(fontTable(2500, {"patch_info24"}));
    f.files[chinese + "FONTZC0__INFO.PAK"] = make(fontTable(1000, {"zc_info16", "zcpatch_info16", "zc_info40"}));

    f.files["files/movie/intro.webm"] = Bytes{1};
    f.files["files/movie/intro_en.webm"] = Bytes{1};
    f.files["files/movie/end_EN.webm"] = Bytes{1};
    f.files["files/movie/end_zc.webm"] = Bytes{1};
    f.files["files/movie/Credits.webm"] = Bytes{1};
    f.files["files/movie/low/intro.webm"] = Bytes{1};
    f.files["files/movie/low/credits_en.webm"] = Bytes{1};
    return f;
}

GameFiles openGame(const MemoryFolder& folder, const FileRules& rules, std::shared_ptr<const ExeImage> exe = nullptr) {
    return GameFiles(std::make_shared<MemoryFolder>(folder), std::move(exe), rules);
}

std::vector<std::string> openedNames(const GameFiles& g) {
    std::vector<std::string> out;
    for (const GameFiles::Archive& a : g.archives()) out.push_back(a.pak->name());
    return out;
}

void openingTests() {
    const FileRules kanon = fileRulesFor(LucaGame::Kanon), cartagra = fileRulesFor(LucaGame::Cartagra);
    const MemoryFolder folder = makeGame("1280");
    const GameFiles g = openGame(folder, kanon);
    CHECK(openedNames(g) ==
          (std::vector<std::string>{"SCRIPT.PAK", "PARAM.PAK", "BGCG.PAK", "MANUAL.PAK", "PARTS.PAK", "MUSIC.PAK",
                                    "SE.PAK", "VOICE.PAK", "SYSSE.PAK", "FONT_GOTHIC1.PAK", "FONT_PATCH__INFO.PAK",
                                    "FONT__INFO.PAK", "FONTZC0__INFO.PAK"}));
    CHECK_EQ(g.find(FileKind::Scripts, "SCRIPT0").value_or(-1), 1);
    CHECK_EQ(g.find(FileKind::Scripts, "_table1").value_or(-1), 991);
    CHECK_EQ(text(g.read(FileKind::Scripts, 3)), std::string("script2"));
    CHECK(!g.has(FileKind::Scripts, 0));
    CHECK(!g.has(FileKind::Scripts, -1));
    CHECK(!g.has(FileKind::Scripts, 1000));
    CHECK(throws([&] { g.read(FileKind::Scripts, 4); }));
    CHECK_EQ(g.find(FileKind::Images, "parts/PART1").value_or(-1), 64001);
    CHECK(!g.find(FileKind::Images, "part1"));
    CHECK_EQ(g.name(FileKind::Images, 64001), std::string("part1"));
    CHECK(g.inMemory(FileKind::Images, 64001));
    CHECK(!g.inMemory(FileKind::Images, 1));
    CHECK_EQ(g.length(FileKind::Images, 64001), 5u);
    CHECK_EQ(text(g.open(FileKind::Music, 100002)->readAt(1, 3)), std::string("ong"));
    // Voices and effects have names that can't be looked up.
    CHECK_EQ(g.name(FileKind::Voices, 1), std::string("voice0"));
    CHECK(!g.find(FileKind::Voices, "voice0"));
    CHECK(!g.find(FileKind::Effects, "noise0"));
    CHECK(g.soundKind(200003) == FileKind::Effects);
    CHECK(g.soundKind(100001) == FileKind::Music);
    CHECK(g.soundKind(5) == FileKind::Voices);
    CHECK(!g.soundKind(0));
    CHECK(!g.soundKind(50));
    CHECK_EQ(g.value(FileKind::SystemSounds, sound_value::kLevel, 3), 13106);
    CHECK_EQ(g.value(FileKind::SystemSounds, sound_value::kLevel, 4), 0);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kFadeTail, 2), 1);
    CHECK_EQ(g.value(FileKind::Effects, sound_value::kFadeTail, 200001), 0);

    // A picture asked for in an archive by the beginning of its name; an empty one counts as missing.
    MemoryFolder pictures = folder;
    Pak events = numbered(2000, "event", 3);
    events.files[1].second = "";
    pictures.files["files/image/EVENTCG.PAK"] = make(events);
    const GameFiles e = openGame(pictures, kanon);
    CHECK(e.inFirstArchive("eventcg", 2000) && e.inFirstArchive("EVENT", 2002));
    CHECK(!e.has(FileKind::Images, 2001) && !e.inFirstArchive("EVENTCG", 2001));
    CHECK(!e.inFirstArchive("EVENTCG", 1) && !e.inFirstArchive("EVENTCG", 2003) && !e.inFirstArchive("GENCG", 2000));

    // A release whose menu pictures moved up by one: they keep the numbers of the port's tables, and the new one is found by its name.
    static constexpr PictureMove kMoved[] = {{60003, 60005, 1}};
    FileRules newer = kanon;
    newer.pictureMoves = kMoved;
    MemoryFolder menus = folder;
    menus.files["files/image/SYSCG.PAK"] = make(numbered(60001, "sys", 6));
    const GameFiles moved = openGame(menus, newer);
    CHECK_EQ(text(moved.read(FileKind::Images, 60002)), std::string("sys1"));
    CHECK_EQ(text(moved.read(FileKind::Images, 60003)), std::string("sys3"));
    CHECK_EQ(text(moved.read(FileKind::Images, 60004)), std::string("sys4"));
    CHECK_EQ(moved.name(FileKind::Images, 60003), std::string("sys3"));
    CHECK_EQ(moved.find(FileKind::Images, "sys4").value_or(-1), 60004);
    CHECK_EQ(moved.find(FileKind::Images, "sys5").value_or(-1), 60006);
    const int added = moved.find(FileKind::Images, "sys2").value_or(-1);
    CHECK(added > 60006 && text(moved.read(FileKind::Images, added)) == "sys2");
    CHECK_EQ(text(openGame(menus, kanon).read(FileKind::Images, 60003)), std::string("sys2"));

    // On a Steam Deck the other manual.
    FileRules deck = kanon;
    deck.steamDeck = true;
    CHECK(!openGame(folder, deck).has(FileKind::Images, 64500));
    CHECK(openGame(folder, deck).has(FileKind::Images, 62000));
    CHECK(!g.has(FileKind::Images, 62000));

    // What the exe doesn't start without.
    for (const char* missing :
         {"files/SCRIPT.PAK", "files/image/PARTS.PAK", "files/font_win32_1280/FONT_PATCH__INFO.PAK"}) {
        MemoryFolder f = folder;
        f.files.erase(missing);
        if (std::string_view(missing).find("PATCH") != std::string_view::npos)
            f.files.erase("files/font_win32_1280/FONT__INFO.PAK");
        CHECK(throws([&] { openGame(f, kanon); }));
    }
    for (const char* missing : {"files/PARAM.PAK", "files/SYSSE.PAK"}) {
        MemoryFolder f = folder;
        f.files.erase(missing);
        CHECK_EQ(openGame(f, kanon).archives().size(), g.archives().size() - 1);
    }
    // The archive of small parts inside the exe stands in for a missing one.
    MemoryFolder bare = folder;
    bare.files.erase("files/image/PARTS.PAK");
    Pak inExe = numbered(64000, "spare", 1);
    inExe.prefix = "PARTS/";
    auto exe = std::make_shared<ExeImage>(memoryFile(makeExe(Bytes(16, 0), {{"PAK", 135, make(inExe)}})), "game.exe");
    CHECK_EQ(openGame(bare, kanon, exe).find(FileKind::Images, "PARTS/spare0").value_or(-1), 64000);
    CHECK(!openGame(folder, kanon, exe).find(FileKind::Images, "PARTS/spare0"));

    // CARTAGRA.exe: the resident folder comes after the others, and its archives stay in memory.
    MemoryFolder second = makeGame("1920");
    second.files["files/image/resident/PARTS.PAK"] = second.files["files/image/PARTS.PAK"];
    second.files["files/image/resident/EXTRA.PAK"] = make(numbered(63000, "extra", 1));
    second.files.erase("files/image/PARTS.PAK");
    second.files["files/font_win32_1920_v/FONTV__INFO.PAK"] = make(fontTable(2000, {"info20v", "info44v"}));
    second.files["files/SYSFONT.PAK"] = make(fontTable(3000, {"infosys18"}));
    const GameFiles c = openGame(second, cartagra);
    CHECK(openedNames(c) == (std::vector<std::string>{"SCRIPT.PAK", "PARAM.PAK", "BGCG.PAK", "MANUAL.PAK", "EXTRA.PAK",
                                                      "PARTS.PAK", "MUSIC.PAK", "SE.PAK", "VOICE.PAK", "SYSSE.PAK",
                                                      "FONT_GOTHIC1.PAK", "FONT_PATCH__INFO.PAK", "FONT__INFO.PAK",
                                                      "FONTV__INFO.PAK", "FONTZC0__INFO.PAK", "SYSFONT.PAK"}));
    CHECK(c.inMemory(FileKind::Images, 63000));
    CHECK_EQ(c.value(FileKind::SystemSounds, sound_value::kLevel, 3), 16383);
    // SummerPocketsRB.exe has that folder too, but no other fonts.
    const GameFiles s = openGame(second, fileRulesFor(LucaGame::SummerPocketsRB));
    CHECK_EQ(s.archives().size(), c.archives().size() - 2);
    CHECK(s.inMemory(FileKind::Images, 63000));
    CHECK_EQ(s.value(FileKind::SystemSounds, sound_value::kLevel, 3), 0);
    CHECK(throws([&] { openGame(second, kanon); }));  // its fonts are in the folder for another width

    // Fonts: largest first, whatever the order of their ids.
    CHECK_EQ(g.fonts().japanese.size(), size_t{3});
    CHECK_EQ(g.fonts().japanese[0].size, 100);
    CHECK_EQ(g.fonts().japanese[0].id, 2);
    CHECK_EQ(g.fonts().japanese[2].size, 16);
    CHECK_EQ(g.fonts().japanesePatch.size(), size_t{1});
    CHECK_EQ(g.fonts().japanesePatch[0].id, 2500);
    CHECK_EQ(g.fonts().chinese.size(), size_t{2});
    CHECK_EQ(g.fonts().chinese[0].id, 1002);
    CHECK_EQ(g.fonts().chinesePatch.size(), size_t{1});
    CHECK(g.fonts().vertical.empty());
    CHECK_EQ(c.fonts().vertical.size(), size_t{2});
    CHECK_EQ(c.fonts().vertical[0].size, 44);
    CHECK_EQ(c.fonts().japanese.size(), size_t{3});
    CHECK_EQ(GameFiles::glyphPicture(2, 0), 102);
    CHECK_EQ(GameFiles::glyphPicture(1002, 2), 1302);
    CHECK_EQ(GameFiles::usedFace(-1, 3), 0);
    CHECK_EQ(GameFiles::usedFace(2, 3), 2);
    CHECK_EQ(GameFiles::usedFace(4, 3), 2);
}

void patchTests() {
    const FileRules rules = fileRulesFor(LucaGame::Kanon);
    MemoryFolder folder = makeGame("1280");
    // The patch has pictures 3 and 4, and an empty slot 5.
    Pak patch;
    patch.firstId = 3;
    patch.files = {{"new3", "patched3"}, {"bg3", "patched4"}, {"new5", ""}};
    patch.tables = {{3, 1, {2, 1, 9}}};
    folder.files["files/image/BGCG_patch.PAK"] = make(patch);
    // The number in the file's name wins over the header's, for its patch too.
    folder.files["files/image/OTHCG#300.PAK"] = make(numbered(9, "other", 2));
    folder.files["files/image/OTHCG#300_patch.PAK"] = make(numbered(9, "fixed", 1));
    // A later archive takes ids over from an earlier one.
    folder.files["files/image/ZLAST.PAK"] = make(numbered(8, "last", 1));
    const GameFiles g = openGame(folder, rules);

    CHECK_EQ(text(g.read(FileKind::Images, 2)), std::string("bg1"));
    CHECK_EQ(text(g.read(FileKind::Images, 3)), std::string("patched3"));
    CHECK_EQ(text(g.read(FileKind::Images, 4)), std::string("patched4"));
    CHECK_EQ(text(g.read(FileKind::Images, 5)), std::string("bg4"));
    CHECK_EQ(text(g.read(FileKind::Images, 8)), std::string("last0"));
    // The names are the patch's, even that of the empty slot; the replaced ones are gone.
    CHECK_EQ(g.find(FileKind::Images, "new3").value_or(-1), 3);
    CHECK_EQ(g.find(FileKind::Images, "NEW5").value_or(-1), 5);
    CHECK_EQ(g.name(FileKind::Images, 5), std::string("new5"));
    // The files of a group of archives; without such an archive only the first file of all (Kanon.exe 0x1400ceac0).
    CHECK(g.filesOfGroup(FileKind::Images, "othcg") == (std::vector<int>{300, 301}));
    CHECK(g.filesOfGroup(FileKind::Images, "zlast") == std::vector<int>{8});
    CHECK(g.filesOfGroup(FileKind::Images, "nothing") == std::vector<int>{1});
    CHECK(!g.find(FileKind::Images, "bg2"));
    CHECK(!g.find(FileKind::Images, "bg4"));
    CHECK_EQ(g.find(FileKind::Images, "bg3").value_or(-1), 4);
    CHECK_EQ(g.find(FileKind::Images, "bg5").value_or(-1), 6);
    // Its table counts for the files it has.
    CHECK_EQ(g.value(FileKind::Images, image_value::kLanguages, 3), 2);
    CHECK_EQ(g.value(FileKind::Images, image_value::kLanguages, 5), 1);
    CHECK_EQ(g.value(FileKind::Images, image_value::kLanguages, 1), 3);

    CHECK_EQ(text(g.read(FileKind::Images, 300)), std::string("fixed0"));
    CHECK_EQ(text(g.read(FileKind::Images, 301)), std::string("other1"));
    CHECK(!g.has(FileKind::Images, 9));

    // The save slots' pictures.
    GameFiles own = openGame(folder, rules);
    CHECK(!own.has(FileKind::Images, 64800));
    own.setSavePicture(2, memoryFile(Bytes{5, 6, 7}));
    CHECK(own.has(FileKind::Images, 64800));
    CHECK_EQ(own.length(FileKind::Images, 64800), 3u);
    CHECK(own.read(FileKind::Images, 64800) == (Bytes{5, 6, 7}));
    own.setSavePicture(2, memoryFile({}));
    CHECK(!own.has(FileKind::Images, 64800));
    CHECK(throws([&] { own.setSavePicture(202, nullptr); }));
    // CARTAGRA.exe has one more.
    FileRules more = fileRulesFor(LucaGame::Cartagra);
    more.baseWidth = 1280;
    GameFiles wide = openGame(folder, more);
    wide.setSavePicture(202, memoryFile(Bytes{1}));
    CHECK(wide.has(FileKind::Images, 65000));
    CHECK(throws([&] { wide.setSavePicture(203, nullptr); }));
}

void valueTests() {
    const MemoryFolder folder = makeGame("1280");
    GameFiles g = openGame(folder, fileRulesFor(LucaGame::Kanon));
    // Picture 1 has three versions, 4 has two, 6 lies on 1, 7 on 6, which lies on 1.
    CHECK_EQ(g.pictureInLanguage(1, Language::Japanese), 1);
    CHECK_EQ(g.pictureInLanguage(1, Language::English), 2);
    CHECK_EQ(g.pictureInLanguage(1, Language::Chinese), 3);
    CHECK_EQ(g.pictureInLanguage(4, Language::Chinese), 5);
    CHECK_EQ(g.pictureInLanguage(2, Language::Chinese), 2);
    CHECK_EQ(g.pictureInLanguage(6, Language::English), 6);
    CHECK_EQ(g.pictureInLanguage(30000, Language::English), 30000);
    // One that lies on another picture stays as it is, versions or not, but all of them are waited for.
    GameFiles both = openGame(folder, fileRulesFor(LucaGame::Kanon));
    both.setValue(FileKind::Images, image_value::kBase, 4, 1);
    CHECK_EQ(both.pictureInLanguage(4, Language::English), 4);
    CHECK(both.pictureFiles(4) == (std::vector<int>{4, 1, 5}));
    CHECK(g.pictureFiles(1) == (std::vector<int>{1, 2, 3}));
    CHECK(g.pictureFiles(4) == (std::vector<int>{4, 5}));
    CHECK(g.pictureFiles(7) == (std::vector<int>{7, 6, 1}));
    CHECK(g.pictureFiles(30000).empty());
    // A row (FileRules::pictureRows): all its files, in every language.
    FileRules withRow = fileRulesFor(LucaGame::Kanon);
    withRow.pictureRows = {{4, {2, 1.0f, true}}, {6, {2, 1.0f, false}}};
    GameFiles rows = openGame(folder, withRow);
    CHECK(rows.pictureFiles(4) == (std::vector<int>{4, 5, 6, 7}));
    CHECK_EQ(rows.pictureRow(4).count, 2);
    CHECK_EQ(rows.pictureRow(5).count, 0);
    CHECK(!rows.pictureRow(6).loop);
    CHECK(fileRulesFor(LucaGame::Kanon).pictureRows.empty());
    CHECK_EQ(fileRulesFor(LucaGame::Lunaria).pictureRows.size(), 10u);
    CHECK_EQ(g.value(FileKind::Images, image_value::kWidth, 1), 640);
    CHECK_EQ(g.value(FileKind::Images, image_value::kHeight, 1), 480);
    CHECK_EQ(g.value(FileKind::Images, image_value::kExtraX, 1), 3);
    CHECK_EQ(g.value(FileKind::Images, image_value::kExtraY, 1), 4);
    // Picture 8's number of versions is 0xFE: many for Kanon.exe, "only in English" for CARTAGRA.exe.
    CHECK_EQ(g.value(FileKind::Images, image_value::kLanguages, 8), 254);
    CHECK(g.pictureShown(8, Language::Japanese));
    CHECK_EQ(g.value(FileKind::Images, image_value::kStartY, 2), 5);
    FileRules rules = fileRulesFor(LucaGame::Cartagra);
    rules.baseWidth = 1280;
    const GameFiles c = openGame(folder, rules);
    CHECK_EQ(c.value(FileKind::Images, image_value::kLanguages, 8), -2);
    CHECK(!c.pictureShown(8, Language::Japanese));
    CHECK(c.pictureShown(8, Language::English));
    CHECK(!c.pictureShown(8, Language::Chinese));
    CHECK(c.pictureShown(1, Language::Chinese));
    CHECK_EQ(c.pictureInLanguage(8, Language::English), 8);
    CHECK_EQ(c.value(FileKind::Images, image_value::kStartY, 2), 0);

    // Widths, signs and the limits of what is set.
    g.setValue(FileKind::Voices, sound_value::kQuarterDb, 3, -5);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kQuarterDb, 3), -5);
    g.setValue(FileKind::Voices, sound_value::kLevel, 3, 65528);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kLevel, 3), 65528);
    g.setValue(FileKind::Voices, sound_value::kLevel, 25, 7);  // no such voice: kept, but not given
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kLevel, 25), 0);
    g.setValue(FileKind::Voices, sound_value::kLevel, -1, 7);
    g.setValue(FileKind::Voices, sound_value::kChannel, 3, 7);  // not a value of voices
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kChannel, 3), 0);
    g.defineValues(FileKind::Voices, 9, 40);
    g.setValue(FileKind::Voices, 9, 3, 0x1234567890);
    CHECK_EQ(g.value(FileKind::Voices, 9, 3), 0x1234567890);
    CHECK_EQ(g.valueBytes(FileKind::Voices, 9, 3).size(), size_t{8});
    g.defineValues(FileKind::Voices, 9, -9);
    CHECK_EQ(g.value(FileKind::Voices, 9, 3), 0);
    g.setValue(FileKind::Voices, 9, 3, 0xFFFF);
    CHECK_EQ(g.value(FileKind::Voices, 9, 3), -1);
    // Single bits are read as the exe does it: file 10 (byte 1, bit 2) is tested as bit 0 of its byte.
    g.defineValues(FileKind::Voices, 9, 1);
    g.setValue(FileKind::Voices, 9, 10, 1);
    CHECK_EQ(g.value(FileKind::Voices, 9, 10), 0);
    g.setValue(FileKind::Voices, 9, 8, 1);
    CHECK_EQ(g.value(FileKind::Voices, 9, 10), 1);
    CHECK_EQ(g.value(FileKind::Voices, 9, 9), 0);
    // Setting many of them at once goes by the number of bytes: two bytes set two values.
    g.defineValues(FileKind::Voices, 9, 1);
    g.setValues(FileKind::Voices, 9, 8, Bytes{0xFF, 0xFF});
    CHECK_EQ(g.value(FileKind::Voices, 9, 8), 1);
    CHECK_EQ(g.value(FileKind::Voices, 9, 9), 1);
    CHECK_EQ(g.value(FileKind::Voices, 9, 16), 0);
    CHECK_EQ(int{g.valueBytes(FileKind::Voices, 9, 8).empty()}, 1);  // no whole bytes
    CHECK(throws([&] { g.defineValues(FileKind::Voices, 9, 0); }));
    CHECK(throws([&] { g.defineValues(FileKind::Voices, 9, 257); }));
    CHECK(throws([&] { g.defineValues(FileKind::Voices, 16, 8); }));

    // Data that fills the rest of a table to its end is not taken.
    g.defineValues(FileKind::SystemSounds, 9, 8);
    g.setValues(FileKind::SystemSounds, 9, 1, Bytes(99, 5));
    CHECK_EQ(g.value(FileKind::SystemSounds, 9, 1), 0);
    g.setValues(FileKind::SystemSounds, 9, 1, Bytes(98, 5));
    CHECK_EQ(g.value(FileKind::SystemSounds, 9, 1), 5);
    CHECK_EQ(g.value(FileKind::SystemSounds, 9, 8), 5);
}

void movieTests() {
    const MemoryFolder folder = makeGame("1280");
    // Kanon.exe numbers only the plain names, in the order Windows lists them.
    GameFiles k = openGame(folder, fileRulesFor(LucaGame::Kanon));
    CHECK(k.movies() == (std::vector<std::string>{"Credits", "intro"}));
    CHECK_EQ(k.findMovie("INTRO").value_or(-1), 1);
    CHECK(!k.findMovie("end"));
    CHECK_EQ(k.movieNumber("intro"), 1);
    CHECK_EQ(k.movieNumber("end"), 2);  // a new name gets the next number
    CHECK_EQ(k.movieNumber("End"), 2);
    CHECK_EQ(k.findMovie("END").value_or(-1), 2);
    CHECK_EQ(k.moviePath("intro", Language::Japanese, false), std::string("files/movie/intro.webm"));
    CHECK_EQ(k.moviePath("intro", Language::English, false), std::string("files/movie/intro_en.webm"));
    CHECK_EQ(k.moviePath("intro", Language::Chinese, false), std::string("files/movie/intro.webm"));
    CHECK_EQ(k.moviePath("end", Language::Japanese, false), std::string("files/movie/end.webm"));
    CHECK_EQ(k.moviePath("end", Language::Chinese, false), std::string("files/movie/end_zc.webm"));
    // The small plain movie comes before the language's normal one.
    CHECK_EQ(k.moviePath("intro", Language::English, true), std::string("files/movie/low/intro.webm"));
    CHECK_EQ(k.moviePath("credits", Language::English, true), std::string("files/movie/low/credits_en.webm"));
    CHECK_EQ(k.moviePath("credits", Language::Japanese, true), std::string("files/movie/credits.webm"));

    // CARTAGRA.exe: a movie that is only there in English has its plain name; one that is there both ways gets a second
    // number.
    FileRules rules = fileRulesFor(LucaGame::Cartagra);
    rules.baseWidth = 1280;
    const GameFiles c = openGame(folder, rules);
    CHECK(c.movies() == (std::vector<std::string>{"Credits", "end", "intro", "intro_en"}));
    CHECK_EQ(c.moviePath("end", Language::Japanese, false), std::string("files/movie/end_en.webm"));
    CHECK_EQ(c.moviePath("end", Language::Chinese, false), std::string("files/movie/end_zc.webm"));
    CHECK_EQ(c.moviePath("intro", Language::Japanese, false), std::string("files/movie/intro.webm"));
    CHECK_EQ(c.moviePath("nothing", Language::Japanese, false), std::string("files/movie/nothing.webm"));

    // LUNARiA.exe knows no Chinese movies, but leaves them out of the list as the others do.
    rules = fileRulesFor(LucaGame::Lunaria);
    rules.baseWidth = 1280;
    const GameFiles u = openGame(folder, rules);
    CHECK(u.movies() == (std::vector<std::string>{"Credits", "intro"}));
    CHECK_EQ(u.moviePath("end", Language::Chinese, false), std::string("files/movie/end.webm"));
    CHECK_EQ(u.moviePath("end", Language::Japanese, false), std::string("files/movie/end.webm"));
    CHECK_EQ(u.moviePath("end", Language::English, false), std::string("files/movie/end_en.webm"));
    CHECK_EQ(u.moviePath("intro", Language::Chinese, true), std::string("files/movie/low/intro.webm"));
}

// What differs from exe to exe and shows in the values and the archives.
void rulesTests() {
    const MemoryFolder folder = makeGame("1280"), wide = makeGame("1920");
    auto level = [](const GameFiles& g, int id) { return g.value(FileKind::SystemSounds, sound_value::kLevel, id); };
    auto quarters = [](const GameFiles& g, int id) {
        return g.value(FileKind::SystemSounds, sound_value::kQuarterDb, id);
    };
    // AIR.exe: as Kanon.exe.
    const GameFiles a = openGame(folder, fileRulesFor(LucaGame::Air));
    CHECK_EQ(a.value(FileKind::Images, image_value::kStartY, 2), 5);
    CHECK_EQ(a.value(FileKind::Images, image_value::kLanguages, 8), 0xFE);
    CHECK_EQ(level(a, 3), 13106);
    CHECK_EQ(level(a, 6), 18021);
    CHECK_EQ(level(a, 7), 18021);
    CHECK_EQ(quarters(a, 3), 0);
    // LUNARiA.exe: no vertical start, and quarters of a decibel for the system sounds.
    const GameFiles u = openGame(wide, fileRulesFor(LucaGame::Lunaria));
    CHECK_EQ(u.value(FileKind::Images, image_value::kStartY, 2), 0);
    CHECK_EQ(u.value(FileKind::Images, image_value::kLanguages, 8), 0xFE);
    CHECK_EQ(level(u, 3), 0);
    CHECK_EQ(quarters(u, 3), 60);
    CHECK_EQ(quarters(u, 4), 40);
    CHECK_EQ(quarters(u, 2), 40);
    CHECK_EQ(quarters(u, 5), 0);
    // CARTAGRA.exe
    const GameFiles c = openGame(wide, fileRulesFor(LucaGame::Cartagra));
    CHECK_EQ(c.value(FileKind::Images, image_value::kStartY, 2), 0);
    CHECK_EQ(c.value(FileKind::Images, image_value::kLanguages, 8), -2);
    CHECK_EQ(level(c, 12), 0);  // there are only 8 sounds here
    CHECK_EQ(level(c, 6), 16383);
    // LOOPERS: two archives with all fonts instead of the folders.
    MemoryFolder p = folder;
    std::erase_if(p.files, [](const auto& file) { return file.first.starts_with("files/font"); });
    CHECK(throws([&] { openGame(p, fileRulesFor(LucaGame::Loopers)); }));
    p.files["files/FONT.PAK"] = make(fontTable(1, {"info16", "info24"}));
    CHECK(throws([&] { openGame(p, fileRulesFor(LucaGame::Loopers)); }));
    p.files["files/FONT_ZC.PAK"] = make(fontTable(2001, {"zc_info16"}));
    const GameFiles l = openGame(p, fileRulesFor(LucaGame::Loopers));
    CHECK_EQ(l.fonts().japanese.size(), size_t{2});
    CHECK_EQ(l.fonts().japanese[0].id, 2);
    CHECK_EQ(l.fonts().chinese.size(), size_t{1});
    CHECK_EQ(l.fonts().chinese[0].id, 2001);
    CHECK_EQ(l.rules().galleryTable, std::string("_cgmode"));
}

// ---- PARAM tables ----

void tableTests() {
    const Bytes few{0xFF, 0x01, 0x80};
    TableReader r(few);
    CHECK_EQ(r.i32(), 0);  // doesn't fit: 0, and nothing is taken
    CHECK_EQ(r.i32(-1), -1);
    CHECK_EQ(r.remaining(), size_t{3});
    CHECK_EQ(r.i16(), 0x1FF);
    CHECK_EQ(int{r.i8()}, -128);
    CHECK_EQ(int{r.i8()}, 0);
    CHECK_EQ(r.string(), std::string());
    CHECK(r.bytes(1).empty());

    Writer w;
    for (int v : {0, 0, 0, 2, 1}) w.u16(static_cast<uint16_t>(v));
    w.u16(3);
    for (int v : {4, 0, -1}) w.u16(static_cast<uint16_t>(v));
    for (int i = 0; i < 3; ++i) w.wide("");
    w.u16(1);
    w.u16(7);
    w.wide("seven");
    w.u16(1);  // one set
    w.u16(3);
    for (int v : {1, 2, 40000}) w.u16(static_cast<uint16_t>(v));
    w.u32(1);
    w.u16(2);
    w.u16(10);
    w.u16(11);
    w.u32(64000);
    w.u16(1);
    w.u16(0);
    w.u32(12);  // the runs end with the first empty one, whatever its id
    w.u16(0);
    TableReader t(w.data);
    const CgGallery gallery = readCgGallery(t);
    CHECK_EQ(t.remaining(), size_t{0});
    CHECK_EQ(gallery.pages.size(), size_t{2});
    CHECK_EQ(gallery.countedPages, 1);
    CHECK_EQ(gallery.pages[1].names[0], std::string("seven"));
    CHECK_EQ(gallery.sets[0].size(), size_t{3});
    CHECK_EQ(gallery.numbers.size(), size_t{2});
    auto seen = [](int picture) { return picture >= 2; };
    auto nothing = [](int) { return false; };
    CHECK_EQ(galleryPicture(gallery, 0, 0, -1, nothing), 4);
    CHECK_EQ(galleryPicture(gallery, 0, 0, 0, nothing), 4);
    CHECK_EQ(galleryPicture(gallery, 0, 0, 1, seen), -1);
    CHECK_EQ(galleryPicture(gallery, 0, 1, -1, seen), 0);
    CHECK_EQ(galleryPicture(gallery, 0, 2, -1, seen), 2);
    CHECK_EQ(galleryPicture(gallery, 0, 2, -1, nothing), -1);
    CHECK_EQ(galleryPicture(gallery, 0, 2, 0, nothing), 1);
    CHECK_EQ(galleryPicture(gallery, 0, 2, 2, nothing), 40000);
    CHECK_EQ(galleryPicture(gallery, 0, 2, 3, nothing), -1);
    CHECK_EQ(galleryPicture(gallery, 0, 3, 0, nothing), -1);
    CHECK_EQ(galleryPicture(gallery, 2, 0, 0, nothing), -1);

    GameFiles g = openGame(makeGame("1280"), fileRulesFor(LucaGame::Kanon));
    applyCgGallery(gallery, g);
    CHECK_EQ(g.value(FileKind::Images, image_value::kCgNumber, 1), 11);
    CHECK_EQ(g.value(FileKind::Images, image_value::kCgNumber, 2), 12);
    CHECK_EQ(g.value(FileKind::Images, image_value::kCgNumber, 3), 0);
    CHECK_EQ(g.value(FileKind::Images, image_value::kCgNumber, 64000), 1);

    // Four characters in two languages; the last two are versions of the second and of nobody.
    Writer v;
    v.u32(4);
    v.u32(2);
    for (const char* name : {"Anna", "Hanna", "", "Ben", "ben\\young", "", "carl\\old", "Carl"}) v.string(name);
    v.u32(1);
    v.u32(3);
    for (int q : {-4, 0, 8}) v.u8(static_cast<uint8_t>(q));
    v.u32(3);
    for (int m : {1, 2, 0xFF}) v.u8(static_cast<uint64_t>(m));
    v.u32(6);
    for (int m : {0, 500, -500}) v.u16(static_cast<uint16_t>(m));
    v.u32(200001);
    v.u32(0);
    v.u32(2);
    v.u8(4);
    v.u8(0);
    v.u32(0);
    TableReader vt(v.data);
    const VoiceTable voices = readVoiceTable(vt);
    CHECK_EQ(vt.remaining(), size_t{0});
    CHECK_EQ(voices.characters.size(), size_t{4});
    CHECK(voices.characters[1].names == (std::vector<std::string>{"Ben"}));  // an empty name leaves no gap
    CHECK(voices.parents == (std::vector<int>{-1, -1, 1, -1}));
    CHECK_EQ(voices.numbers.at("ben"), 1);
    CHECK_EQ(voices.numbers.at("ben\\young"), 2);
    CHECK_EQ(voices.numbers.at("young"), 2);
    CHECK_EQ(voices.numbers.at("old"), 3);
    CHECK(!voices.numbers.contains("hanna"));
    CHECK_EQ(voices.runs.size(), size_t{2});
    applyVoiceTable(voices, g);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kQuarterDb, 1), -4);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kQuarterDb, 3), 8);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kCharacters, 3), 0xFF);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kCharacters, 4), 0);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kExtraWait, 3), -500);
    CHECK_EQ(g.value(FileKind::Effects, sound_value::kCharacters, 200001), 4);

    // LOOPERS' table: no number of languages, three names for each character.
    Writer three;
    three.u32(2);
    for (const char* name : {"Anna", "", "Hanna", "Ben", "", ""}) three.string(name);
    three.u32(7);
    three.u32(1);
    three.u8(9);
    three.u32(0);
    three.u32(0);
    TableReader tt(three.data);
    const VoiceTable old = readVoiceTable(tt, false);
    CHECK_EQ(tt.remaining(), size_t{0});
    CHECK_EQ(old.characters.size(), size_t{2});
    CHECK(old.characters[0].names == (std::vector<std::string>{"Anna", "Hanna"}));
    CHECK_EQ(old.numbers.at("ben"), 1);
    CHECK_EQ(old.runs.size(), size_t{1});
    CHECK_EQ(old.runs[0].firstId, 7);

    // More characters than the exe has room for, and more rows than there can be.
    for (const uint32_t count : {257u, 0xFFFFFFFFu}) {
        Writer bad;
        bad.u32(count);
        bad.u32(3);
        TableReader b(bad.data);
        CHECK(throws([&] { readVoiceTable(b); }));
    }
    Writer endless;
    endless.u32(0x7FFFFFFF);
    TableReader el(endless.data);
    CHECK(throws([&] { readCharacterVolumes(el, 3); }));

    // The second row is cut short, the third is missing.
    Writer c;
    c.u32(3);
    c.u32(2);
    c.u8(1);
    c.u8(2);
    c.u32(4);
    for (int q : {5, 6, -7, 8}) c.u8(static_cast<uint8_t>(q));
    c.u32(4);
    c.u8(9);
    TableReader ct(c.data);
    const auto rows = readCharacterVolumes(ct, 3);
    CHECK_EQ(ct.remaining(), size_t{0});
    CHECK_EQ(rows.size(), size_t{3});
    CHECK(rows[0] == (std::vector<int8_t>{5, 6, -7}));
    CHECK(rows[1] == (std::vector<int8_t>{9, 6, -7}));
    CHECK(rows[2] == rows[1]);

    Writer s;
    s.u24(200001);
    s.u8(static_cast<uint8_t>(-8));
    s.u24(200900);
    s.u8(12);
    TableReader st(s.data);
    const auto levels = readSoundVolumes(st);
    CHECK_EQ(levels.size(), size_t{2});
    CHECK_EQ(levels[0].id, 200001);
    CHECK_EQ(int{levels[0].quarterDb}, -8);
    CHECK_EQ(levels[1].id, 200900);

    Writer m;
    m.string("one");
    m.string("");
    m.u8(3);
    m.string("two");
    m.string("deux");
    m.u8(static_cast<uint8_t>(-3));
    TableReader mt(m.data);
    const auto movies = readMovieVolumes(mt, true);
    CHECK_EQ(movies.size(), size_t{2});
    CHECK_EQ(movies[0].name, std::string("one"));
    CHECK_EQ(movies[0].alias, std::string("one"));
    CHECK_EQ(movies[1].name, std::string("deux"));
    CHECK_EQ(movies[1].alias, std::string("two"));
    CHECK_EQ(int{movies[1].quarterDb}, -3);
    Writer n;
    n.string("one");
    n.u8(7);
    TableReader nt(n.data);
    CHECK_EQ(int{readMovieVolumes(nt, false).at(0).quarterDb}, 7);

    Writer e;
    e.string("scene");
    e.u16(2);
    e.u32(200001);
    e.u32(200002);
    TableReader et(e.data);
    const auto uses = readScriptEffects(et);
    CHECK_EQ(uses.size(), size_t{1});
    CHECK_EQ(uses[0].ids.size(), size_t{2});
    CHECK_EQ(uses[0].ids[1], 200002);

    Writer q;
    q.u32(static_cast<uint32_t>(-6));
    q.u32(2);
    TableReader qt(q.data);
    CHECK(readSampleVoiceVolumes(qt, 2) == (std::vector<int32_t>{-6, 2}));
}

void systemCnfTests() {
    const auto bytes = [](std::string_view s) { return Bytes(s.begin(), s.end()); };
    const SystemCnf none = readSystemCnf(MemoryFolder());
    CHECK_EQ(none.screenWidth, 1280);
    CHECK_EQ(none.messageFontSize[1], 28);
    CHECK(!none.language && !none.steamCloud);
    const SystemCnf c = readSystemCnf(bytes("\xEF\xBB\xBFTARGET_PLATFORM\tPS4\r\n//LANG EN\r\n  GAMENAME x\nCOMPANY\t\"A \xC3\xA9\" b\n"
                                            "GAMENAME Made up\r\rSCREEN_WIDTH 640x\nSCREEN_HEIGHT none\nMSG_FONT_SIZE 24 , -3\n"
                                            "SAVEDATA_PATH Steam_Cloud\nLANG\tEN\nMASK_REV 1\nSTEAM_DEBUG 2\nSELECT_FIRST_NUMBER +4"));
    CHECK(c.platform == SystemCnf::Platform::Ps4);
    CHECK_EQ(c.company, std::string("A \xC3\xA9"));
    CHECK_EQ(c.gameName, std::string("Made up"));  // the first one has a gap in front, so its word is empty
    CHECK_EQ(c.screenWidth, 640);
    CHECK_EQ(c.screenHeight, 720);
    CHECK_EQ(c.messageFontSize[0], 24);
    CHECK_EQ(c.messageFontSize[1], -3);
    CHECK(c.steamCloud && c.steamDebug);
    CHECK_EQ(c.language.value_or(-1), 1);
    CHECK_EQ(c.maskReverse, 1);
    CHECK_EQ(c.selectFirstNumber, 4);
    const SystemCnf wide = readSystemCnf(Bytes{0xFF, 0xFE, 'L', 0, 'A', 0, 'N', 0, 'G', 0, ' ', 0, 'J', 0, 'P', 0});
    CHECK_EQ(wide.language.value_or(-1), 0);
}

// LITBUS_WIN32.exe: a fixed list of archives, all in files/, and tables of its own.
void fixedArchiveTests() {
    MemoryFolder f;
    f.files["system.cnf"] = Bytes{1};
    f.files["files/SCRIPT.PAK"] = make(numbered(700, "script", 3));
    CHECK(!isGameFolder(f));
    f.files["files/PARTS.PAK"] = make(numbered(64001, "part", 2));  // no prefix of its own
    CHECK(isGameFolder(f));
    Pak beeps = numbered(1, "beep", 7);
    beeps.tables = {{1, 2, {0, 100, 200, 300, 400, 500, 600}}, {2, 1, {1, 1, 1, 1, 1, 1, 1}}};
    f.files["files/SYSSE.PAK"] = make(beeps);
    Pak fonts = numbered(1, "sheet", 3);
    fonts.files.insert(fonts.files.begin(), {{"info32", "x"}, {"info36", "x"}, {"info12", "x"}});
    fonts.files.push_back({"info16", "x"});  // behind the sheets: not in the list
    f.files["files/FONT.PAK"] = make(fonts);
    Pak bg = numbered(1, "bg", 8);
    bg.files[4].second.clear();
    bg.tables = {{1, 2, {0, 0, 0, 0, 7, 1, 6, 0}}, {3, 1, {9, 1, 1, 2, 1, 0, 0, 0xFE}}, {4, 2, {0, 5, 0, 0, 0, 0, 0, 0}}};
    bg.info.assign(8, PakPictureInfo{640, 480, 1, 2, 3, 4});
    f.files["files/BGCG.PAK"] = make(bg);
    f.files["files/BGCG_patch.PAK"] = make(numbered(1, "new", 8));
    Pak noise = numbered(200001, "noise", 3);
    noise.tables = {{0, 2, {0, 2, 0x4001}}, {1, 2, {0, 9, 0}}, {2, 1, {4, 4, 4}}, {7, 1, {1, 1, 1}}, {6, 1, {1, 1, 1}}};
    f.files["files/SE.PAK"] = make(noise);
    f.files["files/VOICE0.PAK"] = make(numbered(1, "voice", 20));
    f.files["files/image/OTHER.PAK"] = make(numbered(500, "other", 1));

    GameFiles g = openGame(f, fileRulesFor(LucaGame::LittleBusters));
    CHECK(openedNames(g) == (std::vector<std::string>{"PARTS.PAK", "SYSSE.PAK", "SCRIPT.PAK", "FONT.PAK", "BGCG.PAK", "SE.PAK", "VOICE0.PAK"}));
    CHECK_EQ(g.find(FileKind::Images, "parts/PART1").value_or(-1), 64002);
    CHECK(!g.find(FileKind::Images, "part1"));
    CHECK(!g.find(FileKind::Images, "bg1"));
    CHECK_EQ(g.name(FileKind::Images, 2), std::string("bg1"));
    CHECK_EQ(g.find(FileKind::Scripts, "SCRIPT2").value_or(-1), 3);
    CHECK_EQ(g.find(FileKind::SystemSounds, "beep0").value_or(-1), 1);
    // The fonts: ids from 0, in the archive's order, up to the first name that is no table's.
    CHECK_EQ(g.fonts().japanese.size(), size_t{3});
    CHECK_EQ(g.fonts().japanese[1].id, 1);
    CHECK_EQ(g.fonts().japanese[1].size, 36);
    CHECK_EQ(g.fonts().japanese[2].size, 12);
    CHECK(g.fonts().chinese.empty());
    // Three system sounds have the exe's level, the others the archive's.
    const auto level = [&](int id) { return g.value(FileKind::SystemSounds, sound_value::kLevel, id); };
    CHECK_EQ(level(2), 100);
    CHECK_EQ(level(3), 17038);
    CHECK_EQ(level(4), 29490);
    CHECK_EQ(level(5), 400);
    CHECK_EQ(level(6), 18021);
    CHECK_EQ(g.value(FileKind::SystemSounds, sound_value::kQuarterDb, 1), 0);
    CHECK_EQ(g.value(FileKind::Images, image_value::kWidth, 1), 0);
    CHECK_EQ(g.value(FileKind::Images, image_value::kStartY, 2), 5);
    // An effect's characters come from its archive; the fifth table doesn't count.
    CHECK_EQ(g.value(FileKind::Effects, sound_value::kCharacters, 200003), 0x4001);
    CHECK_EQ(g.value(FileKind::Effects, sound_value::kLevel, 200002), 9);
    CHECK_EQ(g.value(FileKind::Effects, sound_value::kQuarterDb, 200002), 0);

    // One picture below another at most, and four languages.
    CHECK(g.pictureFiles(6) == (std::vector<int>{6, 1}));
    CHECK(g.pictureFiles(7) == (std::vector<int>{7, 6}));
    CHECK_EQ(g.pictureInLanguage(1, static_cast<Language>(5)), 4);
    CHECK_EQ(g.pictureInLanguage(1, Language::English), 2);
    CHECK_EQ(g.pictureRow(25915).count, 30);
    CHECK_EQ(g.pictureRow(25915).framesEach, 2.5f);
    CHECK_EQ(g.pictureRow(25916).count, 0);

    // The voices: runs without extra waits, and a voice's first number is 0 to 255.
    Writer v;
    v.u32(2);
    v.u32(3);
    for (int q : {1, 200, 3}) v.u8(static_cast<uint64_t>(q));
    v.u32(6);
    for (int c : {1, 0x4000, 0}) v.u16(static_cast<uint64_t>(c));
    v.u32(50);
    v.u32(0);
    v.u32(0);
    TableReader vt(v.data);
    const VoiceTable voices = readVoiceRuns(vt, 15);
    CHECK_EQ(vt.remaining(), size_t{0});
    CHECK_EQ(voices.characters.size(), size_t{15});
    CHECK_EQ(voices.runs.size(), size_t{2});
    applyVoiceTable(voices, g);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kQuarterDb, 3), 200);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kCharacters, 3), 0x4000);
    CHECK_EQ(g.value(FileKind::Voices, sound_value::kFadeTail, 3), 1);
    CHECK_EQ(g.value(FileKind::Effects, sound_value::kCharacters, 200003), 0x4001);  // still there

    // The gallery's table without names and without the number of counted pages.
    Writer c;
    for (int i : {0, 0, 0, 2}) c.u16(static_cast<uint64_t>(i));
    for (int i : {2, 5, 0xFFFF}) c.u16(static_cast<uint64_t>(i));
    for (int i : {1, 0, 1, 2, 8, 9}) c.u16(static_cast<uint64_t>(i));
    c.u32(1);
    for (int i : {2, 4, 0xFFFF}) c.u16(static_cast<uint64_t>(i));
    c.u32(0);
    c.u16(0);
    TableReader ct(c.data);
    const CgGallery gallery = readCgGallery(ct, true);
    CHECK_EQ(ct.remaining(), size_t{0});
    CHECK_EQ(gallery.pages.size(), size_t{2});
    CHECK_EQ(gallery.countedPages, 2);
    CHECK(gallery.pages[0].slots == (std::vector<int16_t>{5, -1}));
    CHECK(gallery.sets == (std::vector<std::vector<int16_t>>{{8, 9}}));
    applyCgGallery(gallery, g);
    CHECK_EQ(g.value(FileKind::Images, image_value::kCgNumber, 1), 5);
    CHECK_EQ(g.value(FileKind::Images, image_value::kCgNumber, 2), 0);

    CHECK_EQ(g.moviePath("x", Language::Chinese, true), std::string("files/movie/x.webm"));
    f.files.erase("files/SYSSE.PAK");
    openGame(f, fileRulesFor(LucaGame::LittleBusters));  // the game starts without
    f.files.erase("files/FONT.PAK");
    CHECK(throws([&] { openGame(f, fileRulesFor(LucaGame::LittleBusters)); }));
}

}  // namespace

void filesTests() {
    archiveTests();
    exeTests();
    openingTests();
    patchTests();
    valueTests();
    movieTests();
    rulesTests();
    tableTests();
    fixedArchiveTests();
    systemCnfTests();
}

}  // namespace luca_tests
