#include "made_game.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/options_rows.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/scenario_select.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/task.hpp"

namespace luca_tests {

using namespace nyan;
using luca::Key;
using luca::LucaGame;
using luca::Op;
using luca::ScriptDialect;

std::vector<LucaGame> madeGames = {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Lunaria, LucaGame::Air, LucaGame::Loopers, LucaGame::SummerPocketsRB,
                                   LucaGame::LittleBusters};

namespace {

// What exe_image.cpp tells the exes apart by.
struct Known {
    LucaGame game;
    const char* product;
    uint32_t time;
};
constexpr Known kKnown[] = {
    {LucaGame::Kanon, "Kanon", 0x68352FDE},
    {LucaGame::Cartagra, "CARTAGRA", 0x6A5725B0},
    {LucaGame::SummerPocketsRB, "SummerPockets ReflectionBlue", 0x685D7A52},
    {LucaGame::Air, "AIR", 0x6AA91F68},
    {LucaGame::Lunaria, "LUNARiA", 0x66CDAF19},
    {LucaGame::Loopers, "LOOPERS", 0x667BC590},
    {LucaGame::LittleBusters, "Little Busters! English Edition", 0x5AB8E714},
};

const Known& known(LucaGame game) {
    for (const Known& k : kKnown)
        if (k.game == game) return k;
    fail("no made-up exe for this game");
}

class SharedFile final : public RandomAccessFile {
public:
    explicit SharedFile(std::shared_ptr<const Bytes> data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_->size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > data_->size() || length > data_->size() - offset) fail("Read past the end");
        if (length) std::memcpy(dst, data_->data() + offset, length);
    }

private:
    std::shared_ptr<const Bytes> data_;
};

class SharedFolder final : public GameFolder {
public:
    std::map<std::string, std::shared_ptr<const Bytes>> files;

    std::vector<std::string> list() const override { return namesIn(""); }
    std::vector<std::string> listDir(const std::string& sub) const override { return namesIn(sub + "/"); }
    std::unique_ptr<RandomAccessFile> open(const std::string& name) const override {
        for (const auto& [path, data] : files)
            if (toLowerAscii(path) == toLowerAscii(name)) return std::make_unique<SharedFile>(data);
        return nullptr;
    }
    std::string displayName() const override { return "made up"; }

private:
    std::vector<std::string> namesIn(const std::string& folder) const {
        std::vector<std::string> out;
        for (const auto& [path, data] : files) {
            if (!toLowerAscii(path).starts_with(toLowerAscii(folder))) continue;
            const std::string rest = path.substr(folder.size());
            if (rest.find('/') == std::string::npos) out.push_back(rest);
        }
        return out;
    }
};

void put(Bytes& at, size_t place, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) at[place + static_cast<size_t>(i)] = static_cast<uint8_t>(v >> (8 * i));
}

}  // namespace

std::string nameOf(LucaGame game) { return known(game).product; }

// ---- Out ---------------------------------------------------------------------------------------------------------------

Out& Out::number(int64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(v) >> (8 * i)));
    return *this;
}
Out& Out::f32(float v) { return i32(std::bit_cast<int32_t>(v)); }
Out& Out::bytes(ByteSpan more) {
    data.insert(data.end(), more.begin(), more.end());
    return *this;
}
Out& Out::nul(std::string_view text) {
    data.insert(data.end(), text.begin(), text.end());
    return u8(0);
}
Out& Out::wideNul(std::u16string_view text) {
    for (const char16_t c : text) i16(c);
    return i16(0);
}
Out& Out::text(std::string_view text) {
    if (plain) return wideNul(luca::utf8ToUtf16(text));
    i16(-static_cast<int>(text.size()));
    return text.empty() ? *this : nul(text);
}
Out& Out::name(std::string_view text) { return plain ? nul(text) : this->text(text); }
Out& Out::to(std::string place) {
    labels.emplace_back(data.size(), std::move(place));
    return i32(0);
}

// ---- Assembler ---------------------------------------------------------------------------------------------------------

int32_t Assembler::raw(int command, const Out& operands, int text) {
    const int32_t start = here();
    Out head;
    head.i16(0).u8(command).u8(1 | (text >= 0 ? 2 : 0)).i16(++line_);
    if (text >= 0) head.i16(text);
    const size_t length = head.data.size() + operands.data.size();
    put(head.data, 0, length, 2);
    data_.insert(data_.end(), head.data.begin(), head.data.end());
    for (const auto& [at, name] : operands.labels) labels_.emplace_back(data_.size() + at, name);
    data_.insert(data_.end(), operands.data.begin(), operands.data.end());
    if (length & 1) data_.push_back(0);
    return start;
}

int32_t Assembler::add(Op op, const Out& operands, int text) {
    const int command = dialect_.command(op);
    return command < 0 ? here() : raw(command, operands, text);
}

int32_t Assembler::message(std::string_view text, int voice, int marks) {
    Out o = out();
    o.i16(voice);
    for (int i = 0; i < dialect_.languages; ++i) o.text(text);
    if (dialect_.plainTexts) return add(Op::MESSAGE, o.u8(marks >> 1).i16(0), texts_++);  // no mark for the undo step
    return add(Op::MESSAGE, o.u8(marks).i32(0), texts_++);
}
int32_t Assembler::set(int variable, int value) { return add(Op::EQUN, Out().i16(variable).i16(value)); }
int32_t Assembler::picture(int group, int index, int id) {
    Out o;
    o.u8(group).u8(index).i16(id).u8(0).u8(0);
    return add(Op::IMAGELOAD, dialect_.plainTexts ? o.i16(0).i16(0).u8(0) : o.f32(0.0f).f32(0.0f).i16(0).u8(0));
}
int32_t Assembler::draw(int frames, int kind) { return add(Op::DRAW, Out().i16(frames).i16(kind)); }
int32_t Assembler::wait(int count) { return add(Op::WAIT_COUNT, Out().i16(count)); }
int32_t Assembler::choose(int variable, std::string_view items) {
    Out o = out();
    o.i16(variable).i16(0).i16(0).i16(texts_);
    for (int i = 0; i < dialect_.languages; ++i) o.text(items);
    if (dialect_.plainTexts) o.i16(0).i16(0);
    return add(Op::SELECT, o, texts_++);
}
int32_t Assembler::jump(std::string_view script) { return add(Op::JUMP, out().name(script).i32(0)); }
Out Assembler::out() const {
    Out o;
    o.plain = dialect_.plainTexts;
    return o;
}

Bytes Assembler::bytes() const {
    Bytes out = data_;
    for (const auto& [at, name] : labels_) put(out, at, static_cast<uint32_t>(places_.at(name)), 4);
    return out;
}

// ---- files -------------------------------------------------------------------------------------------------------------

namespace {

constexpr uint32_t kBlock = 16;

// The part of an archive before its data: `records` are {place in blocks, length}.
Bytes archiveHead(uint32_t firstId, const std::vector<std::pair<uint32_t, uint32_t>>& records, const Bytes& names, size_t& start, const std::string& prefix = {}) {
    Out o;
    const size_t at = 40 + 8 * records.size(), end = at + names.size() + (prefix.empty() ? 0 : prefix.size() + 1);
    start = (end + kBlock - 1) / kBlock * kBlock;
    o.i32(static_cast<int64_t>(end)).i32(static_cast<int64_t>(records.size())).i32(firstId).i32(kBlock);
    o.i32(prefix.empty() ? 0 : static_cast<int64_t>(at + names.size()));
    o.data.resize(32);
    o.u8(0).u8(2).i16(0).i32(names.empty() ? 0 : static_cast<int64_t>(at));
    for (const auto& [place, length] : records) o.i32(length ? place + static_cast<int64_t>(start / kBlock) : 0).i32(length);
    o.bytes(names);
    if (!prefix.empty()) o.nul(prefix);
    o.data.resize(start);
    return o.data;
}

}  // namespace

Bytes madeArchive(uint32_t firstId, const std::vector<MadeFile>& files, const std::string& prefix) {
    std::vector<std::pair<uint32_t, uint32_t>> records;
    Out names;
    Bytes data;
    for (const auto& [name, content] : files) {
        names.nul(name);
        records.emplace_back(static_cast<uint32_t>(data.size() / kBlock), static_cast<uint32_t>(content.size()));
        data.insert(data.end(), content.begin(), content.end());
        data.resize((data.size() + kBlock - 1) / kBlock * kBlock);
    }
    size_t start = 0;
    Bytes out = archiveHead(firstId, records, names.data, start, prefix);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

Bytes madeRow(uint32_t firstId, uint32_t count, const Bytes& file, const std::vector<std::string>& names, const std::string& prefix) {
    Out all;
    if (!names.empty())
        for (uint32_t i = 0; i < count; ++i) all.nul(i < names.size() ? names[i] : std::string());
    size_t start = 0;
    Bytes out = archiveHead(firstId, std::vector<std::pair<uint32_t, uint32_t>>(count, {0, static_cast<uint32_t>(file.size())}), all.data, start, prefix);
    out.insert(out.end(), file.begin(), file.end());
    return out;
}

Bytes madePicture(int width, int height) {
    Out o;
    o.bytes(Bytes{'C', 'Z', '0', 0}).i32(0x24).i16(width).i16(height).u8(8).u8(0).u8(3).u8(0);
    for (const int v : {0, 0, width, height, width, height, 0, 0, 0, 0}) o.i16(v);
    for (int i = 0; i < 256; ++i) o.u8(i).u8(i).u8(i).u8(255);
    for (int i = 0; i < width * height; ++i) o.u8(i);
    return o.data;
}

// As in text_tests.cpp: letters are half as wide as the font is high, everything Japanese is square.
Bytes madeFont(int size, bool early) {
    std::vector<uint16_t> map(0x10000);
    Bytes glyphs{0, 0, 0};
    const auto row = [&](int first, int last, int width) {
        for (int c = first; c <= last; ++c) {
            map[static_cast<size_t>(c)] = static_cast<uint16_t>(glyphs.size() / 3);
            glyphs.push_back(0), glyphs.push_back(static_cast<uint8_t>(width)), glyphs.push_back(0);
        }
    };
    row(0x21, 0x7e, size / 2);
    row(0x2014, 0x2026, size);
    row(0x3001, 0x3011, size);
    row(0x3041, 0x30fe, size);
    row(0xff01, 0xff5e, size);
    Out o;
    o.i16(size).i16(size + 2);
    if (!early) o.i16(32);
    o.i16(static_cast<int64_t>(glyphs.size() / 3)).bytes(glyphs);
    for (const uint16_t g : map) o.i16(g);
    if (early) o.data.resize(o.data.size() + 0x20000);  // another map, which nobody reads
    return o.data;
}

Bytes madeSound(int milliseconds) {
    const auto page = [](const Bytes& packet, int64_t granule) {
        Out o;
        o.bytes(Bytes{'O', 'g', 'g', 'S', 0, 0}).i64(granule);
        o.data.resize(26);
        o.u8(1).u8(static_cast<int64_t>(packet.size())).bytes(packet);
        return o.data;
    };
    Out head, comments;
    head.bytes(Bytes{1, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0}).u8(2).i32(48000);
    head.data.resize(30);
    comments.bytes(Bytes{3, 'v', 'o', 'r', 'b', 'i', 's'}).i32(4).bytes(Bytes{'n', 'o', 'n', 'e'}).i32(0).u8(1);
    Out o;
    o.bytes(page(head.data, 0)).bytes(page(comments.data, 0)).bytes(page(Bytes(20, 7), milliseconds * int64_t{48}));
    return o.data;
}

Bytes madeFilm(int pictures) {
    // One grey-blue picture as VP9, made with ffmpeg from a plain colour; every packet can be read alone.
    static const Bytes kPicture = {0x82, 0x49, 0x83, 0x42, 0x00, 0x01, 0xf0, 0x01, 0x16, 0x00, 0x38, 0x24, 0x1c, 0x18, 0x42, 0x00, 0x00, 0x30, 0x60,
                                   0x00, 0x00, 0x18, 0xbf, 0xff, 0xfd, 0xc5, 0x36, 0xff, 0xff, 0xff, 0xfa, 0xe9, 0xff, 0xff, 0xff, 0xdd, 0xb0, 0x00};
    const auto element = [](uint32_t id, const Bytes& content) {
        Bytes out;
        for (int shift = 24; shift >= 0; shift -= 8)
            if (id >> shift) out.push_back(static_cast<uint8_t>(id >> shift));
        out.push_back(0x10 | static_cast<uint8_t>(content.size() >> 24));
        for (int shift = 16; shift >= 0; shift -= 8) out.push_back(static_cast<uint8_t>(content.size() >> shift));
        out.insert(out.end(), content.begin(), content.end());
        return out;
    };
    const auto join = [](std::initializer_list<Bytes> parts) {
        Bytes out;
        for (const Bytes& p : parts) out.insert(out.end(), p.begin(), p.end());
        return out;
    };
    const Bytes rate = {0x40, 0x3e, 0, 0, 0, 0, 0, 0};  // 30.0
    const Bytes video = join({element(0xb0, {32}), element(0xba, {18}), element(0x2383e3, rate)});
    const Bytes entry = join({element(0xd7, {1}), element(0x83, {1}), element(0x86, {'V', '_', 'V', 'P', '9'}), element(0xe0, video)});
    Bytes cluster = element(0xe7, {0});
    for (int i = 0; i < pictures; ++i) {
        Bytes block = {0x81, static_cast<uint8_t>(i * 33 >> 8), static_cast<uint8_t>(i * 33), 0x80};
        block.insert(block.end(), kPicture.begin(), kPicture.end());
        const Bytes one = element(0xa3, block);
        cluster.insert(cluster.end(), one.begin(), one.end());
    }
    const Bytes segment = join({element(0x1654ae6b, element(0xae, entry)), element(0x1f43b675, cluster)});
    return join({element(0x1a45dfa3, element(0x4282, {'w', 'e', 'b', 'm'})), element(0x18538067, segment)});
}

namespace {

Bytes versionNode(std::u16string_view key, bool isText, const Bytes& value, const std::vector<Bytes>& children) {
    Out o;
    const auto align = [&o] { while (o.data.size() % 4) o.u8(0); };
    o.i16(0).i16(static_cast<int64_t>(isText ? value.size() / 2 : value.size())).i16(isText).wideNul(key);
    align();
    o.bytes(value);
    for (const Bytes& c : children) {
        align();
        o.bytes(c);
    }
    put(o.data, 0, o.data.size(), 2);
    return o.data;
}

Bytes versionResource(std::string_view product) {
    Out fixed, name;
    fixed.i32(0xFEEF04BD).i32(0x10000).i32(0x00010000).i32(0).i32(0x00010000).i32(0);
    fixed.data.resize(52);
    name.wideNul(luca::utf8ToUtf16(product));
    const Bytes table = versionNode(u"041104b0", true, {}, {versionNode(u"ProductName", true, name.data, {})});
    return versionNode(u"VS_VERSION_INFO", false, fixed.data, {versionNode(u"StringFileInfo", true, {}, {table})});
}

}  // namespace

namespace {

// The names under which an exe looks for the pictures all screens share, in the order parts.cpp wants them.
const std::vector<std::string> kPartNames = {"PARTS/arrow",       "PARTS/frame%03d",   "PARTS/tab",          "PARTS/wait%d%s",
                                             "PARTS/pad",         "PARTS/keys_1280",   "PARTS/keys_1920",    "PARTS/more_1280",
                                             "PARTS/more_1920",   "PARTS/digits%03d"};
// LITBUS_WIN32.exe's seventeen, in the order of its own.
const std::vector<std::string> kEarlyPartNames = {"PARTS/window1", "PARTS/window2", "PARTS/window3", "PARTS/window4", "PARTS/cursor", "PARTS/button1",
                                                  "PARTS/button2", "PARTS/frame1",  "PARTS/frame2",  "PARTS/frame3",  "PARTS/frame4", "PARTS/frame5",
                                                  "PARTS/tab",     "PARTS/wait",    "PARTS/pad",     "PARTS/keys",    "PARTS/tone"};

}  // namespace

Bytes madeExe(LucaGame game, const std::map<uint64_t, Bytes>& at) {
    const bool narrow = game == LucaGame::LittleBusters;  // a 32-bit one
    const uint64_t kBase = narrow ? 0x400000 : 0x140000000;
    constexpr uint32_t kResources = 0x10000000, kNames = 0x11000000, kZeros = 0x1000;
    Out names;
    for (const std::string& name : narrow ? kEarlyPartNames : kPartNames) names.nul(name);
    // The resources: "PAK" 134, whose content nobody looks at here, and the version. The types are at 0, each with one id and
    // one language at 32 and 80, their places at 128, the one name at 160, what they hold from 168 on.
    Out r;
    const Bytes version = versionResource(known(game).product), shaders = {'x'};
    r.i32(0).i32(0).i32(0).i16(1).i16(1);        // the types: one name, one number
    r.i32(0x80000000u | 160).i32(0x80000000u | 32);
    r.i32(16).i32(0x80000000u | 80);
    for (const int id : {134, 1}) {
        const int64_t here = static_cast<int64_t>(r.data.size());  // 32, 80
        r.i32(0).i32(0).i32(0).i16(0).i16(1).i32(id).i32(0x80000000u | (here + 24));
        r.i32(0).i32(0).i32(0).i16(0).i16(1);
        r.i32(1041).i32(id == 134 ? 128 : 144);
    }
    const int64_t data = 168;
    r.i32(kResources + data).i32(static_cast<int64_t>(shaders.size())).i32(0).i32(0);
    r.i32(kResources + data + 8).i32(static_cast<int64_t>(version.size())).i32(0).i32(0);
    r.i16(3).i16('P').i16('A').i16('K');
    r.bytes(shaders);
    r.data.resize(static_cast<size_t>(data) + 8);
    r.bytes(version);

    struct Section {
        const char* name;
        uint32_t address, size;
        const Bytes* content;
    };
    std::vector<Section> sections;
    for (const auto& [address, bytes] : at) sections.push_back({".data", static_cast<uint32_t>(address - kBase), static_cast<uint32_t>(bytes.size()), &bytes});
    sections.push_back({".rsrc", kResources, static_cast<uint32_t>(r.data.size()), &r.data});
    sections.push_back({".rdata", kNames, static_cast<uint32_t>(names.data.size()), &names.data});
    sections.push_back({".zero", kZeros, kResources - kZeros, nullptr});

    Out o;
    o.bytes(Bytes{'M', 'Z'});
    o.data.resize(0x3c);
    o.i32(0x40).bytes(Bytes{'P', 'E', 0, 0}).i16(narrow ? 0x14c : 0x8664).i16(static_cast<int64_t>(sections.size())).i32(known(game).time).i32(0).i32(0).i16(narrow ? 224 : 240).i16(0x22);
    const size_t optional = o.data.size();
    const size_t list = optional + (narrow ? 96 : 112);  // of the directories
    o.i16(narrow ? 0x10b : 0x20b);
    o.data.resize(optional + (narrow ? 28 : 24));
    if (narrow) o.i32(static_cast<int64_t>(kBase));
    else o.i64(static_cast<int64_t>(kBase));
    o.data.resize(list - 4);
    o.i32(16);
    o.data.resize(list + 16);
    o.i32(kResources).i32(static_cast<int64_t>(r.data.size()));
    o.data.resize(list + 128);
    size_t place = o.data.size() + 40 * sections.size();
    for (const Section& s : sections) {
        const size_t name = o.data.size();
        o.nul(s.name);
        o.data.resize(name + 8);
        const size_t stored = s.content ? s.content->size() : 0;
        o.i32(s.size).i32(s.address).i32(static_cast<int64_t>(stored)).i32(static_cast<int64_t>(place));
        o.data.resize(name + 40);
        place += stored;
    }
    for (const Section& s : sections)
        if (s.content) o.bytes(*s.content);
    return o.data;
}

// ---- MadeGame ----------------------------------------------------------------------------------------------------------

MadeGame::MadeGame(LucaGame which) : game(which), dialect(ScriptDialect::forGame(which)), width(luca::fileRulesFor(which).baseWidth) {
    const bool early = which == LucaGame::LittleBusters;
    if (!early) dialect.languages = 3;
    // Two scripts: a line, and the setting up of the read flags.
    Assembler first(dialect);
    first.message("The first line.");
    first.message("The second line.");
    first.end();
    script("opening", first);
    Assembler flags(dialect);
    if (dialect.flagSetsAsList) {
        Out all;
        all.i16(0).i16(8);
        for (int i = 0; i < 4 * 8; ++i) all.i16(64);
        flags.add(Op::ARFLAGSET, all);
    } else {
        for (int i = 1; i <= 8; ++i) flags.add(Op::ARFLAGSET, Out().i16(i).i16(64).i16(64).i16(64).i16(64));
    }
    flags.end();
    script("_ARFLAG", flags);

    Out times;
    if (!dialect.buildCounts) times.i16(3);
    for (int i = 0; i < 40; ++i) dialect.buildCounts ? times.i16(1) : times.i32(1);
    scripts.emplace_back(dialect.buildCounts ? "_build_count" : "_build_time", times.data);

    // As many variables of each kind as script_vars.hpp names them, in the table's order.
    Out counts;
    for (const int n : {1000, 1000, 1000, 1000, 100, 100, 1000, 1000, 1000, 1000, 8, 100, 100, 1000, 1000, 1000, 100, 100, 50, 64, 2000, 1000, 1000, 1000}) counts.i16(n);
    if (early) {
        counts.data.clear();
        for (const int n : {1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 10, 100, 1000, 100, 100, 2000, 1000, 1000, 1000}) counts.i16(n);
    }
    tables["_varnum"] = counts.data;
    // Four characters with voices.
    Out voices;
    if (early) voices.i32(-1);  // none: only runs of voices, which end here
    else voices.i32(4);
    if (luca::fileRulesFor(which).voiceLanguageCount) voices.i32(3);
    for (const char* who : {"Ada", "Bob", "Cleo", "Dan"})
        if (!early)
        for (int l = 0; l < 3; ++l) voices.nul(who);
    tables["_voice_param"] = voices.data;

    // The gallery: a page of single pictures and more of two sets (the pages of some games want so many), and which file is which number.
    Out gallery;
    gallery.i16(0).i16(0).i16(0).i16(6).i16(6);
    gallery.i16(4).i16(0).i16(1).i16(2).i16(3);
    for (const auto* name : {u"one", u"two", u"three", u"four"}) gallery.wideNul(name);
    for (int page = 1; page < 6; ++page) {
        gallery.i16(2).i16(-1).i16(-2);
        for (const auto* name : {u"five", u"six"}) gallery.wideNul(name);
    }
    gallery.i16(2).i16(3).i16(4).i16(5).i16(6).i16(2).i16(7).i16(8);
    gallery.i32(700).i16(9);
    for (int i = 0; i < 9; ++i) gallery.i16(i);
    gallery.i32(0).i16(0);
    if (early) {  // no names, no number of counted pages
        gallery.data.clear();
        gallery.i16(0).i16(0).i16(0).i16(1).i16(6);
        for (int i = 0; i < 6; ++i) gallery.i16(i < 4 ? i : 3 - i);
        gallery.i16(2).i16(3).i16(4).i16(5).i16(6).i16(2).i16(7).i16(8);
        gallery.i32(700).i16(9);
        for (int i = 0; i < 9; ++i) gallery.i16(i);
        gallery.i32(0).i16(0);
    }
    for (const char* table : {"_cggallery", "_cgmode"}) tables[table] = gallery.data;

    const Bytes picture = madePicture(64, 64);
    // The menus' pictures are kept in memory (an archive of parts) and there at once, the others have to be read.
    constexpr uint32_t kParts = 62000;
    const std::string images = early ? "files/" : "files/image/";
    std::vector<std::string> pictures;
    if (which == LucaGame::Cartagra) pictures.resize(803), pictures[799] = "PLACE12b", pictures[800] = "place3", pictures[801] = "plac";  // 800 to 802
    files[images + "BGCG.PAK"] = madeRow(1, kParts - 1, picture, pictures);
    std::vector<std::string> parts;
    const auto part = [&](std::string name, const std::string& in = "", const std::string& more = "") {
        name.erase(0, std::string_view("PARTS/").size());
        if (const size_t at = name.find('%'); at != std::string::npos) name = name.substr(0, at) + in;
        parts.push_back(name + more);
    };
    for (const std::string& name : early ? kEarlyPartNames : kPartNames) {
        if (name.ends_with("%s")) {
            for (const char* language : {"", "_en", "_zc"}) part(name, std::to_string(width), language);
        } else if (name.ends_with("%03d")) {
            for (int size = 4; size < 100; ++size) part(name, size < 10 ? "00" + std::to_string(size) : "0" + std::to_string(size));
        } else {
            part(name);
        }
    }
    files[images + "PARTS.PAK"] = madeRow(kParts, 65535 - kParts, picture, parts, early ? "" : "PARTS/");
    files["files/SYSSE.PAK"] = early ? madeRow(1, 15, madeSound(200)) : madeRow(0, 100, madeSound(200));
    files[early ? "files/MUSIC.PAK" : "files/music/MUSIC.PAK"] = madeRow(100001, 99, madeSound(20000));
    files[early ? "files/SE.PAK" : "files/se/SE.PAK"] = madeRow(200001, early ? 1999 : 99, madeSound(500));
    files[early ? "files/VOICE0.PAK" : "files/voice/VOICE.PAK"] = madeRow(1, 999, madeSound(1000));
    if (early) files["system.cnf"] = {'/', '/', '\n'};  // everything as the exe has it
    files["files/movie/film.webm"] = madeFilm(20);

    // Every size of font that somebody could ask for, with one face each.
    std::vector<MadeFile> infos, chinese, sheets;
    for (int size = 12; size < 60; size += 2) {
        infos.emplace_back("info" + std::to_string(size), madeFont(size));
        chinese.emplace_back("zc_info" + std::to_string(size), madeFont(size));
        sheets.emplace_back("sheet" + std::to_string(size), picture);
    }
    if (which == LucaGame::Cartagra) {  // the texts in the scene have fonts of their own
        for (const int size : {18, 20, 40, 42, 44}) {
            infos.emplace_back("infosys" + std::to_string(size), madeFont(size));
            chinese.emplace_back("zc_infosys" + std::to_string(size), madeFont(size));
            sheets.emplace_back("sheetsys" + std::to_string(size), picture);
        }
    }
    if (early) {
        // The tables in an order of their own, then as many sheets for each of four faces, then a font by itself.
        std::vector<MadeFile> all;
        const std::vector<int> sizes{32, 36, 30, 28, 24, 20, 18, 16, 14, 12, 72};
        for (const int size : sizes) all.emplace_back("info" + std::to_string(size), madeFont(size, true));
        for (int face = 0; face < 4; ++face)
            for (const int size : sizes) all.emplace_back("face" + std::to_string(face) + "_" + std::to_string(size), picture);
        all.emplace_back("info16", madeFont(16, true)), all.emplace_back("face16", picture);
        files["files/FONT.PAK"] = madeArchive(0, all);
    } else if (luca::fileRulesFor(which).fontsInOneArchive) {
        const auto both = [&](std::vector<MadeFile> of) {
            for (int face = 0; face < 5; ++face) of.insert(of.end(), sheets.begin(), sheets.end());
            return of;
        };
        files["files/FONT.PAK"] = madeArchive(0, both(infos));
        files["files/FONT_ZC.PAK"] = madeArchive(1000, both(chinese));
    } else {
        const std::string folder = "files/font_win32_" + std::to_string(width) + "/", zc = "files/fontzc_win32_" + std::to_string(width) + "/";
        files[folder + "FONT__INFO.PAK"] = madeArchive(0, infos);
        files[zc + "FONTZC__INFO.PAK"] = madeArchive(1000, chinese);
        for (int face = 1; face < 6; ++face) {
            files[folder + "FONT_FACE" + std::to_string(face) + ".PAK"] = madeArchive(static_cast<uint32_t>(100 * face), sheets);
            files[zc + "FONTZC_FACE" + std::to_string(face) + ".PAK"] = madeArchive(static_cast<uint32_t>(1000 + 100 * face), sheets);
        }
    }
    // Where the exe names the script a new game begins with; the others take the first one.
    if (which == LucaGame::Cartagra) text(0x14050e850, "opening");
    if (which == LucaGame::Air) text(0x140495978, "opening");  // the first entry of the page of scenarios
    if (which == LucaGame::Loopers) text(0x14043fb88, "opening");
    if (which == LucaGame::SummerPocketsRB) text(0x1406fd928, "opening");
    if (early) text(0x79fb50, "opening"), text(0x79fb5c, "opening");
    // Two pictures of tone curves, by pointers to their names (texture_store.cpp): names that no picture has.
    constexpr uint64_t kNoName = 0x140001000;
    if (!early) for (const uint64_t at : {0x140497e10, 0x140507f30, 0x140490220, 0x140493720, 0x14043a0d0}) exe[at] = Out().i64(kNoName).i64(kNoName).data;
    // The dialogs' own texts (dialog_texts.cpp) lie close together, each at a multiple of four: any of them reads "Say".
    const auto texts = [&](uint64_t from, uint64_t to) {
        Bytes& all = exe[from];
        while (from + all.size() < to) all.insert(all.end(), {'S', 'a', 'y', 0});
    };
    switch (which) {
        case LucaGame::Kanon: texts(0x140488000, 0x14048a180); break;
        case LucaGame::Cartagra: texts(0x1404f5200, 0x1404fa000); break;
        case LucaGame::Lunaria: texts(0x140485000, 0x1404871c0); break;
        case LucaGame::Air: texts(0x140480000, 0x140482340); break;
        case LucaGame::SummerPocketsRB: texts(0x1406e0f00, 0x1406e5400); break;
        case LucaGame::Loopers: texts(0x140410800, 0x140412e00); break;
        case LucaGame::LittleBusters: texts(0x794d00, 0x797000), texts(0x79a700, 0x79a800), texts(0x79b300, 0x79b380);
            // the questions of the match and the line-up
            texts(0x7a2ae0, 0x7a2b20), texts(0x7a67d8, 0x7a6818);
            break;
        default: break;
    }
    if (early) {
        // The rooms of its maze have no walls of their own: each list ends at once.
        for (const auto& lists : {luca::little_busters::kMazeRoomOpenings, luca::little_busters::kMazeRoomWalls})
            for (int i = 0; i < 4; ++i) exe[lists[i]] = Out().f32(-999.0f).data;
        exe[luca::little_busters::kMazeAgainOrEnd] = Out().wideNul(u"Again\nEnd").data;
        for (const uint64_t at : luca::little_busters::kMazeAskRewind) exe[at] = Out().wideNul(u"Say").data;
        // The names and colours that Popup puts into its texts, and what InfoSelect asks for a save: pointers.
        constexpr int64_t kWord = 0x500000;
        exe[kWord] = Out().wideNul(u"Say").data;
        // Popup's forms, a provisional title and what stands between a title's two parts.
        for (const uint32_t form : {0x7a19f4, 0x7a1a10, 0x7a1a2c, 0x7a1a4c, 0x7a1aa0, 0x7a1ae8, 0x7a1b94, 0x7a1bc8})
            exe[form] = Out().wideNul(u"%s-%s").data;
        exe[0x7a1a84] = Out().wideNul(u"none").data;
        exe[0x7685f8] = Out().wideNul(u" ").data;
        for (const auto& [table, count] : {std::pair{0x769770, 32}, std::pair{0x7697f0, 274}, std::pair{0x769c38, 274}, std::pair{0x7a5a98, 8}, std::pair{0x769600, 10}})
            for (int i = 0; i < count; ++i) exe[static_cast<uint64_t>(table + 4 * i)] = Out().i32(kWord).data;
        // The films of the batting practice (litbus_practice_scene.cpp, 0x59b100): each shows its first part for a while, and ends.
        constexpr int64_t kFilm = 0x500100;
        Out film;
        for (const int part : {0, 1, -1}) film.i16(part).i16(0).i16(0).i16(60).i16(255).i16(0);
        exe[kFilm] = film.data;
        for (const auto& [from, to] : {std::pair{0x769628, 0x769770}, std::pair{0x7697e8, 0x7697f0}, std::pair{0x76a078, 0x76a240}, std::pair{0x80b730, 0x80b748}})
            for (int at = from; at < to; at += 4) exe[static_cast<uint64_t>(at)] = Out().i32(kFilm).data;
        // The portraits of the battles' pages, by person: a picture that there is.
        for (const auto& [table, count] : {std::pair{0x769404, 15}, std::pair{0x7a5ac8, 14}, std::pair{0x7a5ed8, 14}, std::pair{0x7a5f10, 14}})
            for (int i = 0; i < count; ++i) exe[static_cast<uint64_t>(table + 4 * i)] = Out().i32(700).data;
        return;
    }
    // The options' texts (options_rows.cpp): a choice without one can't be chosen.
    const auto words = [&](const luca::OptionWords& of) {
        for (const uint32_t at : of.at) {
            if (at == 0) continue;
            const uint64_t here = 0x140000000u + uint64_t{at};
            const auto next = exe.upper_bound(here);
            if (next != exe.begin() && here < std::prev(next)->first + std::prev(next)->second.size()) continue;
            text(here, "Say");
        }
    };
    for (const luca::OptionsTabRows& tab : luca::optionsTabsFor(which)) {
        words(tab.name);
        for (const luca::OptionRow& row : tab.rows) {
            words(row.name), words(row.help);
            for (const luca::OptionWords& choice : row.choices) words(choice);
        }
    }
    if (which == LucaGame::Cartagra) {
        for (const uint64_t at : {0x14050fdd0, 0x14050fde8, 0x14050fe10, 0x14050fdf8}) text(at, "PARTS/tab");  // the message window's pictures
        // The pictures' places by name stand in the code (Screen::readPlacesByName): 35 times a number, a name and a call.
        constexpr int64_t kCode = 0x1403c3151, kStep = 23, kInsert = 0x1403c38c0, kName = 0x140002000;
        Out code;
        for (int64_t i = 0; i < 35; ++i) {
            const int64_t at = kCode + i * kStep;
            code.bytes(Bytes{0xc7, 0x45, 0x67}).i32(i).bytes(Bytes{0x4c, 0x8d, 0x45, 0x67, 0x48, 0x8d, 0x15}).i32(kName + i * 16 - (at + 18));
            code.u8(0xe8).i32(kInsert - (at + kStep));
            text(static_cast<uint64_t>(kName + i * 16), "place" + std::to_string(i));
        }
        exe[kCode] = code.data;
    }
}

void MadeGame::script(const std::string& name, const Assembler& code) {
    for (MadeFile& s : scripts)
        if (s.first == name) return void(s.second = code.bytes());
    scripts.emplace_back(name, code.bytes());
}

void MadeGame::text(uint64_t address, std::string_view text) { exe[address] = Out().nul(text).data; }

int MadeGame::number(std::string_view script) const {
    for (size_t i = 0; i < scripts.size(); ++i)
        if (scripts[i].first == script) return static_cast<int>(i) + 1;
    fail("no such script");
}

std::shared_ptr<const GameFolder> MadeGame::folder() const {
    auto out = std::make_shared<SharedFolder>();
    const auto add = [&](const std::string& path, Bytes data) { out->files[path] = std::make_shared<const Bytes>(std::move(data)); };
    for (const auto& [path, data] : files) add(path, data);
    if (game == LucaGame::LittleBusters) {  // no archive of tables: they lie behind the scripts
        std::vector<MadeFile> all = scripts;
        all.insert(all.end(), tables.begin(), tables.end());
        add("files/SCRIPT.PAK", madeArchive(1, all));
    } else {
        add("files/SCRIPT.PAK", madeArchive(1, scripts));
        add("files/PARAM.PAK", madeArchive(900, {tables.begin(), tables.end()}));
    }
    add("Game.exe", madeExe(game, exe));
    return out;
}

// ---- MadeSaves, MadeSounds, MadeHost ------------------------------------------------------------------------------------

Bytes MadeSaves::read(const std::string& name) const {
    const auto it = files.find(name);
    return it == files.end() ? Bytes{} : it->second;
}

bool MadeSaves::write(const std::string& name, ByteSpan data) {
    files[name].assign(data.begin(), data.end());
    written.push_back(name);
    return true;
}

bool MadeSounds::sounding(int id) const {
    return std::any_of(now.begin(), now.end(), [id](const auto& one) { return one.second.id == id; });
}

int MadeSounds::start(const luca::SoundFile& file, int id, bool loop) {
    const double length = file.archive == luca::SoundArchive::Music ? 20000.0 : file.archive == luca::SoundArchive::Voice ? 1000.0 : 300.0;
    now[next_] = {id, loop, time_.milliseconds(), length};
    started.push_back(id);
    return next_++;
}

bool MadeSounds::ended(int handle) {
    const auto it = now.find(handle);
    return it == now.end() || (!it->second.loop && time_.milliseconds() - it->second.began >= it->second.length);
}

luca::OggTags MadeSounds::tags(int handle) {
    luca::OggTags t;
    t.channels = 2, t.sampleRate = 48000;
    t.samples = static_cast<int64_t>(now[handle].length * 48.0);
    return t;
}

void MadeSounds::setLevel(int handle, float gain, float) {
    if (const auto it = now.find(handle); it != now.end()) it->second.gain = gain;
}

MadeHost::MadeHost() = default;
MadeHost::~MadeHost() = default;

void MadeHost::Time::sleep(int milliseconds) {
    now += milliseconds;
    std::this_thread::sleep_for(std::chrono::microseconds(50));  // for the threads that somebody waits for
}

void MadeHost::lose() {
    for (const auto& [id, size] : pictures)
        if (!blank_.count(id)) empty.insert(id);
    pictures.clear(), targets.clear(), blank_.clear();
}

void MadeHost::createPicture(uint32_t id, int width, int height, int8_t, const uint8_t* pixels) {
    if (id == 0 || pictures.count(id)) faults.push_back("a picture is made twice");
    pictures[id] = {width, height};
    if (pixels) empty.erase(id);
    else blank_.insert(id);
}
void MadeHost::updatePicture(uint32_t id, int x, int y, int width, int height, const uint8_t*, int) {
    const auto it = pictures.find(id);
    if (it == pictures.end()) return void(faults.push_back("a picture that isn't there is filled"));
    if (x < 0 || y < 0 || x + width > it->second.first || y + height > it->second.second) faults.push_back("a picture is filled beside itself");
    fill(id);
}
void MadeHost::updateMoviePicture(uint32_t id, const MoviePlanes&) {
    if (!pictures.count(id)) faults.push_back("a film's picture isn't there");
    fill(id);
}
void MadeHost::destroyPicture(uint32_t id) {
    if (!pictures.erase(id)) faults.push_back("a picture that isn't there is let go");
    fill(id);
}
void MadeHost::createTarget(const luca::RenderTarget& target) {
    if (target.id == 0 || targets.count(target.id) || pictures.count(target.texture.id)) faults.push_back("a target is made twice");
    targets[target.id] = target;
    pictures[target.texture.id] = {target.width, target.height};
    blank_.insert(target.texture.id);
}
void MadeHost::destroyTarget(const luca::RenderTarget& target) {
    if (!targets.erase(target.id) || !pictures.erase(target.texture.id)) faults.push_back("a target that isn't there is let go");
    fill(target.texture.id);
}
void MadeHost::run(const std::vector<luca::DrawPass>& more) {
    for (const luca::DrawPass& pass : more) {
        if (pass.target && !targets.count(pass.target)) faults.push_back("a pass goes to a target that isn't there");
        for (const luca::DrawCommand& c : pass.commands)
            for (const uint32_t t : c.texture)
                if (t != 0 && !pictures.count(t)) faults.push_back("something is drawn with a picture that isn't there");
                else if (t != 0 && empty.count(t)) faults.push_back("something is drawn with a picture that came back empty");
        if (const auto to = targets.find(pass.target); to != targets.end()) fill(to->second.texture.id);
        passes.push_back(pass);
    }
}
std::vector<uint8_t> MadeHost::readTarget(uint32_t target) {
    if (target == 0) return std::vector<uint8_t>(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);  // the picture itself
    const auto it = targets.find(target);
    if (it == targets.end()) {
        faults.push_back("a target that isn't there is read");
        return {};
    }
    return std::vector<uint8_t>(static_cast<size_t>(it->second.width) * static_cast<size_t>(it->second.height) * 4);
}

// ---- MadePlay ----------------------------------------------------------------------------------------------------------

namespace {

int codeOf(Key key) {
    switch (key) {
        case Key::Decide: return 0x0d;
        case Key::Ctrl: return 0x11;
        case Key::Escape: return 0x1b;
        default: return 0x100 + static_cast<int>(key);
    }
}

}  // namespace

MadePlay::MadePlay(const MadeGame& game, std::shared_ptr<MadeSaves> kept, size_t room) : saves(kept ? std::move(kept) : std::make_shared<MadeSaves>()) {
    luca::EngineSetup setup;
    setup.folder = game.folder();
    setup.saves = saves;
    setup.host = &host;
    setup.time = &host.time;
    setup.room = room;
    engine = std::make_unique<luca::Engine>(std::move(setup));
    host.width = engine->width;
    host.height = engine->height;
    engine->loader->onMissing = [this](luca::FileKind kind, int id) {
        host.faults.push_back("no file " + std::to_string(id) + " of kind " + std::to_string(static_cast<int>(kind)));
    };
}

MadePlay::~MadePlay() = default;

void MadePlay::frame() {
    if (eachFrame) eachFrame();
    // The engine's time stands still until its threads have read what it waits for.
    const auto reads = [&] { return !engine->loader->settled() || (engine->hasScript() && engine->saveLoad().decoding()); };
    for (int i = 0; i < 200000 && reads(); ++i) std::this_thread::sleep_for(std::chrono::microseconds(50));
    host.passes.clear();
    if (losesEvery != 0 && ++turns_ % losesEvery == 0) {
        engine->textures->keepRenders();  // Engine::suspend()
        host.lose();
        engine->textures->restore();
    }
    engine->frame();
}

void MadePlay::frames(int count) {
    for (int i = 0; i < count; ++i) frame();
}

bool MadePlay::until(const std::function<bool()>& what, int most) {
    for (int i = 0; i < most && !host.over; ++i) {
        if (what()) return true;
        frame();
    }
    return what();
}

void MadePlay::hold(Key key, bool down) { engine->input->keys.setKey(codeOf(key), luca::bit(key), down); }

void MadePlay::press(Key key, int count) {
    hold(key, true);
    frames(count);
    hold(key, false);
    frames(count);
}

void MadePlay::click(float x, float y, luca::Mouse::Button button) {
    engine->input->mouse.moveTo(x, y);
    frames(3);
    engine->input->mouse.setButton(button, true);
    frames(3);
    engine->input->mouse.setButton(button, false);
    frames(3);
}

void MadePlay::tap(float x, float y, int id) {
    engine->input->device = luca::Device::Touch;
    engine->input->pointers.touchDown(id, x, y);
    frames(3);
    engine->input->pointers.touchUp(id);
    frames(3);
}

void MadePlay::swipe(float x, float y, float toX, float toY, int count) {
    engine->input->device = luca::Device::Touch;
    engine->input->pointers.touchDown(1, x, y);
    for (int i = 1; i <= count; ++i) {
        frames(1);
        const float part = static_cast<float>(i) / static_cast<float>(count);
        engine->input->pointers.touchMove(1, x + (toX - x) * part, y + (toY - y) * part);
    }
    engine->input->pointers.touchUp(1);
    frames(2);
}

bool MadePlay::open(const luca::Task& task) { return task.startedWithParents(); }

// "Yes" to the question that stands since `turn` frames (-1: to none): Y where the game has that key, else the button on the left.
void MadePlay::sayYes(int turn) {
    turn = turn < 0 ? -1 : turn % 100;
    engine->input->keys.setCode(luca::Keys::kCodeY, turn >= 30 && turn < 33);
    engine->input->keys.setKey(0x25, luca::bit(Key::Left), turn >= 50 && turn < 53);
    engine->input->keys.setKey(0x20, luca::bit(Key::Decide), turn >= 70 && turn < 73);
}

bool MadePlay::answer(bool yes) {
    if (!until([&] { return open(engine->dialog()) && engine->dialog().answer == -1; }, 60)) return false;
    int turn = 0;
    const bool gone = until([&] {
        if (yes) sayYes(turn);
        else hold(Key::Cancel, turn % 40 >= 30 && turn % 40 < 33);
        ++turn;
        return !open(engine->dialog());
    }, 400);
    sayYes(-1);
    hold(Key::Cancel, false);
    return gone;
}

bool MadePlay::toTitle() {
    int turn = 0, asks = -1;
    const bool there = until([&] {
        const bool ready = engine->hasScript();
        const bool done = ready && open(engine->titleMenu()) && !open(engine->script()) && !open(engine->backToTitle()) && engine->tasks->active() == &engine->titleMenu();
        const bool saving = ready && open(engine->clearSave());  // the note at a scenario's end: one button
        const bool asked = ready && open(engine->dialog()) && !saving;
        const bool logos = !ready || (!engine->inStory() && !open(engine->titleMenu()));
        if (!done && !saving && engine->inStory() && engine->script().context().started && turn % 50 == 0) engine->returnToTitle();
        sayYes(asks = !done && asked ? asks + 1 : -1);
        hold(Key::Cancel, !done && ready && open(engine->saveLoad()) && turn % 20 < 3);
        hold(Key::Decide, !done && ((saving && turn % 20 < 3) || (logos && turn % 6 < 3)));
        ++turn;
        return done;
    }, 6000);
    frames(5);
    return there;
}

bool MadePlay::newGame() {
    int turn = 0;
    const bool begun = until([&] {
        if (engine->game == LucaGame::LittleBusters) {  // no list: the leftmost of its buttons
            hold(Key::Left, turn % 60 < 3);
            hold(Key::Decide, turn % 60 >= 30 && turn % 60 < 33);
            ++turn;
            return open(engine->script());
        }
        const luca::ItemSelect& list = engine->titleMenu().list;
        const luca::ItemSelect::Page* page = list.pages.empty() ? nullptr : list.pages[static_cast<size_t>(std::max(list.page, 0))].get();
        const bool scenarios = engine->game == LucaGame::Air && open(engine->scenarioSelect());  // the first entry's page
        const bool nothing = scenarios ? turn % 240 < 60 : page && page->cursor.item < 0;
        hold(Key::Down, nothing && turn % 60 < 3);
        hold(Key::Decide, (page || scenarios) && !nothing && turn % 60 >= 30 && turn % 60 < 33);
        ++turn;
        return open(engine->script());
    });
    for (const Key key : {Key::Down, Key::Left, Key::Decide}) hold(key, false);
    return begun && messageShown();
}

// The credits take their time.
bool MadePlay::playToEnd() {
    int turn = 0;
    const bool ended = until([&] {
        hold(Key::Decide, turn++ % 20 < 3);
        return open(engine->clearSave()) || !open(engine->script());
    }, 60000);
    hold(Key::Decide, false);
    return ended && toTitle();
}

bool MadePlay::noFaults(const std::string& where) {
    for (const std::string& fault : host.faults) std::printf("     %s: %s\n", where.c_str(), fault.c_str());
    const bool none = host.faults.empty();
    host.faults.clear();
    return none;
}

bool MadePlay::quickSave() {
    const size_t before = saves->written.size();
    engine->saveDataMan().quickSave();
    frames(6);
    return until([&] { return !open(engine->saveDataMan()) && !open(engine->dialog()); }) && saves->written.size() > before;
}

bool MadePlay::quickLoad() {
    if (engine->saveDataMan().quickLoad() != 1) return false;
    engine->saveLoad().startWithMode(luca::SaveLoad::kQuickLoad);
    int turn = 0, asks = -1;
    const bool gone = until([&] {
        sayYes(asks = open(engine->dialog()) && engine->dialog().answer == -1 ? asks + 1 : -1);
        return ++turn > 10 && !open(engine->saveLoad()) && !open(engine->dialog()) && open(engine->script()) && engine->script().rebuildStep == 0;
    });
    sayYes(-1);
    return gone;
}

bool MadePlay::play(int script, int place) {
    if (!engine->playScript(script, place)) return false;
    return until([&] { return open(engine->script()) && engine->script().context().scriptNumber() == script && engine->script().context().started; });
}

bool MadePlay::inScript(int32_t place) {
    return until([&] { return open(engine->script()) && engine->script().context().position == place; });
}

bool MadePlay::messageStands() {
    const luca::MessageWin& window = engine->messageWin();
    return open(window) && window.state >= luca::MessageWin::kVoice && window.held != 0 && window.typed();
}

bool MadePlay::messageShown() {
    return until([&] { return messageStands(); });
}

bool MadePlay::goOn() {
    if (!messageShown()) return false;
    const luca::Context& c = engine->script().context();
    const int32_t before = c.position;
    press(Key::Decide);
    return until([&] { return c.position != before || !c.started; });
}

}  // namespace luca_tests
