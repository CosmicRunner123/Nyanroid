// Save files, the configuration and the system data, on made-up data.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "nyan/luca/tasks/trophy.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/lzw.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/save_info.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/system_data.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

uint64_t hashOf(std::string_view text) { return saveHash({reinterpret_cast<const uint8_t*>(text.data()), text.size()}); }

// ---- Values ----

void hashTests() {
    CHECK_EQ(hashOf(""), 0u);  // the exe's exception
    CHECK_EQ(hashOf("a"), 0xd24ec4f1a98c6e5bull);
    CHECK_EQ(hashOf("abc"), 0x44bc2cf5ad770999ull);
    CHECK_EQ(hashOf("Nobody inspects the spammish repetition"), 0xfbcea83c8a378bf1ull);
}

void halfTests() {
    CHECK_EQ(SaveWriter::toHalf(0.0f), 0u);
    CHECK_EQ(SaveWriter::toHalf(-0.0f), 0x8000u);
    CHECK_EQ(SaveWriter::toHalf(1.0f), 0x3c00u);
    CHECK_EQ(SaveWriter::toHalf(-2.0f), 0xc000u);
    CHECK_EQ(SaveWriter::toHalf(0.3f), 0x34ccu);  // rounded it would be 0x34cd
    CHECK_EQ(SaveWriter::toHalf(65504.0f), 0x7bffu);
    CHECK_EQ(SaveWriter::toHalf(65536.0f), 0x7c00u);
    CHECK_EQ(SaveWriter::toHalf(1.0f / 16777216.0f), 1u);
    CHECK_EQ(SaveReader::fromHalf(0x3800), 0.5f);
    CHECK_EQ(SaveReader::fromHalf(0x7bff), 65504.0f);
    CHECK_EQ(SaveReader::fromHalf(1), 1.0f / 16777216.0f);
    int different = 0;
    for (uint32_t h = 0; h < 0x10000; ++h) {
        const bool number = (h & 0x7fff) <= 0x7c00;
        const float value = SaveReader::fromHalf(static_cast<uint16_t>(h));
        if (number && SaveWriter::toHalf(value) != h) ++different;
    }
    CHECK_EQ(different, 0);
}

void streamTests() {
    SaveWriter out;
    out.u8(0x1ff);
    out.bit(true);
    out.bit(false);
    out.bit(true);
    out.u24(0xaabbcc);  // starts a new byte
    out.half(0.5f);
    for (int i = 0; i < 9; ++i) out.bit(i % 2 == 0);
    out.string("h\xc3\xa9");
    out.string16(u"ab");
    out.u64(0x1122334455667788ull);
    const Bytes expected = {0xff, 0x05, 0xcc, 0xbb, 0xaa, 0x00, 0x38, 0x55, 0x01, 'h', 0xc3, 0xa9, 0,
                            'a',  0,    'b',  0,    0,    0,    0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
    CHECK(out.data() == expected);
    out.patch16(0, 0x0201);
    CHECK_EQ(out.data()[1], 2);
    CHECK(throws([&] { out.patch32(out.size() - 3, 0); }));
    CHECK_EQ(out.take().size(), expected.size());
    CHECK_EQ(out.size(), 0u);

    SaveReader in(expected);
    CHECK_EQ(in.i8(), -1);
    CHECK(in.bit() && !in.bit() && in.bit());
    CHECK_EQ(in.pos(), 2u);  // of a byte that was begun the next value sees nothing
    CHECK_EQ(in.u24(), 0xaabbccu);
    CHECK_EQ(in.half(), 0.5f);
    for (int i = 0; i < 9; ++i) CHECK_EQ(in.bit(), i % 2 == 0);
    CHECK(in.string() == "h\xc3\xa9");
    CHECK(in.string16() == u"ab");
    CHECK_EQ(in.u64(), 0x1122334455667788ull);
    CHECK(in.atEnd() && !in.overran());

    // What is missing: the value the caller names, and the position stays.
    const Bytes three = {1, 2, 3};
    SaveReader end(three);
    CHECK_EQ(end.u32(77), 77u);
    CHECK_EQ(end.u24(), 0u);  // the exe wants four bytes for it
    CHECK_EQ(end.half(1.0f), 1.0f);
    CHECK_EQ(end.pos(), 0u);
    CHECK(end.bytes(4).empty() && end.overran());
    CHECK_EQ(end.u16(), 0x0201u);
    CHECK_EQ(end.i16(-5), -5);
    CHECK_EQ(end.bytesOrRest(100).size(), 1u);
    CHECK(end.bit(true) && !end.bit());
    CHECK_EQ(end.u8(9), 9u);
    CHECK(end.string().empty());

    const Bytes open = {'x', 'y'};  // a text without its 0
    SaveReader text(open);
    CHECK(text.string() == "xy" && text.atEnd());

    const Bytes parts = {2, 0, 7, 8, 9};
    SaveReader outer(parts);
    SaveReader inner = outer.sub(outer.u16());
    CHECK(inner.u8() == 7 && inner.u8() == 8 && inner.u8() == 0);
    CHECK_EQ(outer.u8(), 9u);
}

// ---- Files ----

// Notes in which order it was written to.
class MemoryStorage final : public SaveStorage {
public:
    std::map<std::string, Bytes> files;
    std::string order;

    Bytes read(const std::string& name) const override {
        const auto found = files.find(name);
        return found == files.end() ? Bytes{} : found->second;
    }
    bool write(const std::string& name, ByteSpan data) override {
        files[name] = Bytes(data.begin(), data.end());
        order += name + " ";
        return true;
    }
    bool exists(const std::string& name) const override { return files.count(name) != 0; }
    bool remove(const std::string& name) override { return files.erase(name) != 0; }
};

void containerTests() {
    Bytes content(5000);
    for (size_t i = 0; i < content.size(); ++i) content[i] = static_cast<uint8_t>(i % 7 * i % 251);
    for (bool compress : {false, true}) {
        Bytes file = packSaveFile(content, compress);
        CHECK(std::memcmp(file.data(), "SAVEDATA", 9) == 0);
        CHECK_EQ(isLzw(ByteSpan(file).subspan(17)), compress);
        CHECK(unpackSaveFile(file) == content);
        file[0] = 's';  // the word is compared without regard to case
        CHECK(unpackSaveFile(file) == content);
        file[30] ^= 1;
        CHECK(!unpackSaveFile(file));
        file[30] ^= 1;
        file[1] = 'x';
        CHECK(!unpackSaveFile(file));
    }
    CHECK(!unpackSaveFile(Bytes{}));
    CHECK(!unpackSaveFile(Bytes(7)));
    CHECK(!unpackSaveFile(Bytes(40)));
}

SaveInfo madeUpInfo() {
    SaveInfo info;
    info.title = "A Game";
    info.pages[0] = {"\xe7\xab\xa0", "text"};
    info.pages[1] = {"Chapter", ""};
    info.date = {2020, 2, 3, 4, 5, 6, 789};
    return info;
}

void infoTests() {
    SaveInfo info = madeUpInfo();
    Bytes file = writeSaveInfo(info);
    CHECK_EQ(file.size(), 3628u);
    CHECK_EQ(SaveReader(file).u64(), saveHash(ByteSpan(file).subspan(14)));
    std::optional<SaveInfo> back = readSaveInfo(file);
    CHECK(back.has_value());
    if (back) {
        CHECK(back->title == info.title && back->date == info.date);
        CHECK(back->pages[0].chapter == info.pages[0].chapter && back->pages[0].text == "text");
        CHECK(back->pages[1].chapter == "Chapter" && back->pages[2].text.empty());
        CHECK(writeSaveInfo(*back) == file);
        CHECK(saveInfoFits(*back, "a gAME", 2020));
        CHECK(!saveInfoFits(*back, "A Game 2", 2020));
        CHECK(!saveInfoFits(*back, "A Game", 2019));
        back->date.month = 13;
        CHECK(!saveInfoFits(*back, "A Game", 2020));
        back->date = {1970, 0, 99, 23, 59, 59, 5000};  // of these the exe looks at nothing more
        CHECK(saveInfoFits(*back, "A Game", 2020));
    }
    file[100] ^= 1;
    CHECK(!readSaveInfo(file));
    CHECK(!readSaveInfo(ByteSpan(file).first(20)));
    const std::optional<SaveInfo> nothing = readSaveInfo(ByteSpan{});
    CHECK(!nothing || !saveInfoFits(*nothing, "", 2020));

    // Too long: cut before the character that doesn't fit.
    info.pages[0].chapter = std::string(127, 'a') + "\xc3\xa9";
    info.pages[0].text = std::string(5000, 'b');
    back = readSaveInfo(writeSaveInfo(info));
    CHECK(back && back->pages[0].chapter == std::string(127, 'a') && back->pages[0].text == std::string(1024, 'b'));
    CHECK(cutSaveText("ab\xe7\xab\xa0", 4) == "ab" && cutSaveText("ab\xe7\xab\xa0", 5).size() == 5);

    const SaveInfoFormat withComment{true};
    CHECK_EQ(writeSaveInfo(info, withComment).size(), 3632u);
    info.comment = u"my save";
    info.mark = -3;
    back = readSaveInfo(writeSaveInfo(info, withComment), withComment);
    CHECK(back && back->comment == u"my save" && back->mark == -3);

    CHECK(SaveDate({2020, 1, 1, 0, 0, 0, 1}) > SaveDate({2020, 1, 1, 0, 0, 0, 0}));
    CHECK(SaveDate({2020, 1, 2, 0, 0, 0, 0}) > SaveDate({2020, 1, 1, 23, 59, 59, 999}));
    const SaveDate now = SaveDate::now();
    CHECK(now.year >= 2026 && now.month >= 1 && now.month <= 12 && now.hour <= 23 && now.millisecond < 1000);
}

void saveTests() {
    MemoryStorage storage;
    const SaveRules rules{"A Game", {}};
    const SaveInfo info = madeUpInfo();
    const Bytes content = {1, 2, 3, 4, 5, 6, 7, 8, 9}, picture = {0x89, 'P', 'N', 'G'};
    CHECK_EQ(saveContentName(7), "data007.dat");

    SaveFile save(7);
    CHECK_EQ(save.readInfo(storage, rules, 2020), SaveState::Missing);
    CHECK(!save.load(storage, rules));
    CHECK(save.write(storage, rules, info.pages, content, picture, true, info.date));
    CHECK_EQ(storage.order, "data007.dat data007.thm data007.info ");
    CHECK_EQ(save.state(), SaveState::Valid);

    SaveFile other(7);
    CHECK(!other.load(storage, rules));  // not before the .info was read
    CHECK_EQ(other.readInfo(storage, rules, 2020), SaveState::Valid);
    CHECK(other.info().pages[1].chapter == "Chapter" && other.info().date == info.date);
    CHECK(other.load(storage, rules) == content);
    CHECK_EQ(other.readInfo(storage, {"Another Game", {}}, 2020), SaveState::Broken);
    CHECK_EQ(other.readInfo(storage, rules, 2019), SaveState::Broken);

    storage.files["data007.dat"][12] ^= 1;
    CHECK_EQ(other.readInfo(storage, rules, 2020), SaveState::Valid);  // it doesn't look into the content
    CHECK(!other.load(storage, rules));
    CHECK_EQ(other.state(), SaveState::Broken);
    storage.files.erase("data007.thm");
    CHECK_EQ(other.readInfo(storage, rules, 2020), SaveState::Broken);
    other.remove(storage, rules);
    CHECK(storage.files.empty() && other.state() == SaveState::Missing);

    // The system data has no picture and isn't packed.
    SaveFile system;
    CHECK(system.write(storage, rules, {}, content, {}, false, info.date));
    CHECK_EQ(system.readInfo(storage, rules, 2020), SaveState::Valid);
    CHECK_EQ(storage.files.at("data000.dat").size(), 17 + content.size());
    CHECK(system.load(storage, rules) == content);

    // The oldest form of a content file gets its new name.
    storage.files["data000"] = packSaveFile(picture, false);
    CHECK_EQ(system.readInfo(storage, rules, 2020), SaveState::Valid);
    CHECK(!storage.exists("data000") && system.load(storage, rules) == picture);

    // CARTAGRA.exe: the player's note goes into the .info alone; the next save onto the place is without it.
    {
        const SaveRules own = saveRulesFor(LucaGame::Cartagra, "A Game");
        SaveFile noted(9), again(9);
        noted.write(storage, own, info.pages, content, picture, true, info.date);
        storage.order.clear();
        CHECK(noted.setComment(storage, own, u"before the door \u3042"));
        CHECK_EQ(storage.order, "data009.info ");
        CHECK_EQ(again.readInfo(storage, own, 2020), SaveState::Valid);
        CHECK(again.info().comment == u"before the door \u3042" && again.info().date == info.date && again.info().pages[1].chapter == "Chapter");
        noted.setComment(storage, own, std::u16string(SaveInfo::kCommentLength + 5, u'x'));
        CHECK_EQ(noted.info().comment.size(), SaveInfo::kCommentLength);
        noted.write(storage, own, info.pages, content, picture, true, info.date);
        CHECK(noted.info().comment.empty());
        noted.remove(storage, own);
    }

    // Number 255: Kanon.exe, LUNARiA.exe and AIR.exe don't ask for its picture, CARTAGRA.exe does.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Lunaria, LucaGame::Air}) {
        const SaveRules own = saveRulesFor(game, "A Game");
        CHECK(own.title == "A Game" && own.info.comment == (game == LucaGame::Cartagra));
        SaveFile voices(255), slot(254);
        voices.write(storage, own, {}, content, {}, false, info.date);
        slot.write(storage, own, {}, content, {}, false, info.date);
        CHECK_EQ(voices.readInfo(storage, own, 2020), game == LucaGame::Cartagra ? SaveState::Broken : SaveState::Valid);
        CHECK_EQ(slot.readInfo(storage, own, 2020), SaveState::Broken);
        voices.write(storage, own, {}, content, picture, false, info.date);
        CHECK_EQ(voices.readInfo(storage, own, 2020), SaveState::Valid);
        voices.remove(storage, own);
        slot.remove(storage, own);
    }
}

// What the exes' state writers were seen to write, and the rings' sizes in their code.
void slotFormatTests() {
    const auto is = [](LucaGame game, bool version, int numbers, int layer, int picture, int groups, int bits, int undo) {
        const SlotFormat f = slotFormatFor(game);
        return f.version == version && f.stringNumbers == numbers && f.layerSize == layer && f.pictureSize == picture &&
               f.pictureGroups == groups && f.taskBits == bits && f.undoStates == undo && f.historyStates == 500;
    };
    CHECK(is(LucaGame::Kanon, false, 3, 0x60, 0x88, 9, 4, 30));
    CHECK(is(LucaGame::Cartagra, true, 2, 0x60, 0x98, 9, 5, 100));
    CHECK(is(LucaGame::Lunaria, true, 2, 0x68, 0xa8, 10, 4, 30));
    CHECK(is(LucaGame::Air, true, 2, 0x60, 0x88, 10, 4, 100));
    CHECK(!slotFormatFor(LucaGame::Unknown).version);
    CHECK(systemDataRulesFor(LucaGame::Cartagra).defaultNames && !systemDataRulesFor(LucaGame::Air).defaultNames);
}

void slotTests() {
    const auto state = [](uint8_t size) {
        Bytes bytes(size, size);
        bytes[0] = size;
        bytes[1] = 0;
        return bytes;
    };
    SlotContent slot;
    slot.version = "1.2";
    slot.state = state(5);
    Bytes file = writeSlotContent(slot, true);
    CHECK(file == Bytes({'1', '.', '2', 0, 5, 0, 5, 5, 5, 0, 0, 0, 0, 0, 0, 0}));  // four 0 bytes for no undo states
    slot.undo = {state(3), state(4)};
    slot.history = {state(6)};
    slot.tasks = {'x', 0, 1, 2};
    for (bool version : {false, true}) {
        file = writeSlotContent(slot, version);
        const SlotContent back = readSlotContent(file, version);
        CHECK(back.version == (version ? "1.2" : "") && back.state == slot.state);
        CHECK(back.undo == slot.undo && back.history == slot.history && back.tasks == slot.tasks);
        // Cut off anywhere it reads what is whole.
        for (size_t size = 0; size < file.size(); ++size) {
            const SlotContent part = readSlotContent(ByteSpan(file).first(size), version);
            CHECK(part.undo.size() <= 2 && part.history.size() <= 1);
        }
    }
    slot.state.push_back(0);
    CHECK(throws([&] { writeSlotContent(slot, false); }));

    MemoryStorage storage;
    const SaveRules rules{"A Game", {}};
    std::vector<SaveFile> saves;
    for (int number = 0; number < 5; ++number) saves.emplace_back(number);
    CHECK_EQ(newestSave(saves, 4), -1);
    for (int number : {1, 2, 4}) saves[static_cast<size_t>(number)].write(storage, rules, {}, {}, {}, true, {2020, 1, 1, 1, 1, 1, 1});
    saves[3].write(storage, rules, {}, {}, {}, true, {2019, 12, 31, 23, 59, 59, 999});
    CHECK(newestSave(saves, 4) == 4 && newestSave(saves, 3) == 2 && newestSave(saves, 0) == -1);
}

void folderTests() {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path folder = fs::temp_directory_path() / "nyan_luca_saves_test";
    fs::remove_all(folder, error);
    FolderSaveStorage storage(folder);
    const Bytes data = {1, 2, 3};
    CHECK(!storage.exists("config.dat") && storage.read("config.dat").empty());
    CHECK(storage.write("config.dat", data));  // makes the folder
    CHECK(storage.exists("config.dat") && storage.read("config.dat") == data);
    CHECK(storage.write("config.dat", ByteSpan(data).first(1)));
    CHECK_EQ(storage.read("config.dat").size(), 1u);
    CHECK_EQ(std::distance(fs::directory_iterator(folder), fs::directory_iterator()), 1);  // nothing else is left
    CHECK(!storage.write("../config.dat", data) && !storage.write("a\\b", data) && !storage.write("..", data));
    CHECK(storage.remove("config.dat") && !storage.exists("config.dat") && !storage.remove("config.dat"));
    fs::remove_all(folder, error);
}

// ---- Settings ----

constexpr const char* kKanonOptions =
    "6800000000000000180000300000e2180000000c00000468000000480000006800000e0003000078000000780000007800001800"
    "0000000600000100030400000001a00000000200010101ff03000101010f00010000000000000001010001020001000000000001";
constexpr const char* kCartagraOptions =
    "7a000000000000001c000038000000280000000c0000006000000048000000680000006000000e00030000780000007800000078"
    "0000190000030206000a0000030400000001a00000000200010001ff0803000101010f0001000000000000000101000102000200"
    "000000000101000101000000000000010000";
constexpr const char* kLunariaOptions =
    "6800000000000000180000280000001c0000000c00000070000000480000006800000e0003000078000000780000007800001900"
    "0000000601080000030400000001a00000000200010101ff0803000101010f000100000000000000010100010200000000000000";
constexpr const char* kAirOptions =
    "6900000000000000180000300000e2180000000c00000468000000480000006800000e0003000078000000780000007800001900"
    "0000000600080000030400000001a00000000200010101ff0803000101010f000100000000000000010100010200010000000000"
    "01";

std::string hex(ByteSpan bytes) {
    std::string text;
    for (const uint8_t b : bytes) {
        text += "0123456789abcdef"[b >> 4];
        text += "0123456789abcdef"[b & 15];
    }
    return text;
}

void optionsTests() {
    const OptionsRules kanon = OptionsRules::kanon(3, 0);
    const OptionsRules cartagra = OptionsRules::cartagra(2, 0);
    CHECK_EQ(kanon.defaults.language, 0);
    CHECK(cartagra.defaults.language == 1 && cartagra.defaults.languageIndex == 0);  // it has no Japanese
    CHECK_EQ(OptionsRules::cartagra(2, 2).defaults.languageIndex, 1);

    // Every value comes back, whatever it is.
    const OptionsRules lunaria = OptionsRules::lunaria(3, 1), air = OptionsRules::air(3, 1);
    for (const OptionsRules& rules :
         {kanon, cartagra, OptionsRules::summerPockets(1, 1), lunaria, air, OptionsRules::loopers(4, 2)}) {
        Options o = rules.defaults;
        o.effectVolume = 1;
        o.characterVolume.back() = 0x1234;
        o.textSpeed = 17;
        o.dragReversed = true;
        o.windowTransparency = 0x1ff;
        o.twoFingers = -1;
        o.languageShown[1] = false;
        o.shortcutMenu = 5;
        if (!o.own.empty()) o.own.back() = 1;
        const Bytes bytes = writeOptions(o, rules);
        CHECK_EQ(readLE32(bytes.data()), bytes.size());
        Options back = rules.defaults;
        readOptions(bytes, rules, back);
        CHECK(writeOptions(back, rules) == bytes);
        CHECK(back.effectVolume == 1 && back.characterVolume.back() == 0x1234 && back.textSpeed == 17);
        CHECK(back.dragReversed && !back.swipeReversed && back.windowTransparency == 0x1ff && back.twoFingers == -1);
        CHECK(!back.languageShown[1] && back.languageShown[2] && back.shortcutMenu == 5 && back.own == o.own);
    }
    // Lengths: 8, then seven blocks with their u16, then the game's own bytes.
    CHECK_EQ(writeOptions(kanon.defaults, kanon).size(), size_t{8 + 2 + 24 + 2 + 2 + 3 * 4 + 2 + 24 + 2 + 3 + 2 + 15 + 4 + 2});
    CHECK_EQ(writeOptions(cartagra.defaults, cartagra).size(),
             size_t{8 + 2 + 28 + 2 + 2 + 2 * 4 + 2 + 25 + 2 + 3 + 2 + 15 + 4 + 15});
    CHECK_EQ(writeOptions(lunaria.defaults, lunaria).size(),
             size_t{8 + 2 + 24 + 2 + 2 + 3 * 4 + 2 + 25 + 2 + 3 + 2 + 15 + 4 + 1});
    CHECK_EQ(writeOptions(air.defaults, air).size(),
             size_t{8 + 2 + 24 + 2 + 2 + 3 * 4 + 2 + 25 + 2 + 3 + 2 + 15 + 4 + 2});

    // The defaults: the bytes the exes' own code writes for them, run in an interpreter; three characters, English.
    CHECK_EQ(hex(writeOptions(lunaria.defaults, lunaria)), std::string(kLunariaOptions));
    CHECK_EQ(hex(writeOptions(air.defaults, air)), std::string(kAirOptions));
    const OptionsRules kanonIn = OptionsRules::kanon(3, 1), cartagraIn = OptionsRules::cartagra(3, 1);
    CHECK_EQ(hex(writeOptions(kanonIn.defaults, kanonIn)), std::string(kKanonOptions));
    CHECK_EQ(hex(writeOptions(cartagraIn.defaults, cartagraIn)), std::string(kCartagraOptions));

    CHECK(optionsRulesFor(LucaGame::Air, 1, 1).defaults.own == std::vector<int>{1});
    CHECK(optionsRulesFor(LucaGame::Lunaria, 1, 1).defaults.own.empty());
    CHECK(optionsRulesFor(LucaGame::Cartagra, 1, 1).videoVolume);
    CHECK(optionsRulesFor(LucaGame::Loopers, 1, 1).sameLayoutOnly);
    CHECK_EQ(optionsRulesFor(LucaGame::SummerPocketsRB, 1, 1).defaults.masterVolume, 0x5800);
    CHECK(!optionsRulesFor(LucaGame::Kanon, 1, 1).skipSpeed && !optionsRulesFor(LucaGame::Unknown, 1, 1).skipSpeed);

    // What a shorter record of an older version doesn't have is the default, except where the exe has a slip.
    Options o;
    o.masterVolume = 5;
    o.own = {9};
    readOptions(ByteSpan(writeOptions(kanon.defaults, kanon)).first(10), kanon, o);
    CHECK_EQ(o.masterVolume, kanon.defaults.masterVolume);
    CHECK_EQ(o.windowTransparency, kanon.defaults.saveKey);
    CHECK(o.own == std::vector<int>{0});
    readOptions({}, cartagra, o);
    CHECK(o.own == cartagra.defaults.own && o.videoVolume == 0x6000);
    readOptions({}, air, o);
    CHECK(o.own == std::vector<int>{0} && o.musicVolume == 0x18e2 && o.skipSpeed == 8);

    // CARTAGRA.exe's switches are 0 or 1; its first own value isn't one.
    o = cartagra.defaults;
    o.own[0] = o.own[1] = o.own[13] = 4;
    Options switches = cartagra.defaults;
    readOptions(writeOptions(o, cartagra), cartagra, switches);
    CHECK(switches.own[0] == 4 && switches.own[1] == 1 && switches.own[13] == 1 && switches.own[2] == 0);

    // The colour for what was read before: off, only choices, both; in LUNARiA.exe on and off.
    for (int value = 0; value < 3; ++value) {
        o.readTexts = value;
        CHECK(coloursReadTexts(o, kanon) == (value == 2) && coloursReadChoices(o, kanon) == (value != 0));
        if (value == 2) continue;
        CHECK(coloursReadTexts(o, lunaria) == (value == 0) && coloursReadChoices(o, lunaria) == (value == 0));
    }

    // The characters' volumes count only for as many characters.
    o = kanon.defaults;
    o.characterVolume = {1, 2, 3};
    const OptionsRules four = OptionsRules::kanon(4, 0);
    Options kept = four.defaults;
    readOptions(writeOptions(o, kanon), four, kept);
    CHECK(kept.characterVolume == four.defaults.characterVolume);

    // Languages that aren't there.
    o.language = 3;
    o.languageIndex = 3;
    readOptions(writeOptions(o, kanon), kanon, kept);
    CHECK(kept.language == 0 && kept.languageIndex == 0);
    o = cartagra.defaults;
    o.language = 2;
    o.languageIndex = 1;
    readOptions(writeOptions(o, cartagra), cartagra, kept);
    CHECK(kept.language == 2 && kept.languageIndex == 1);
    o.language = 0;
    readOptions(writeOptions(o, cartagra), cartagra, kept);
    CHECK(kept.language == 1 && kept.languageIndex == 0);
}

void configFileTests() {
    const OptionsRules rules = OptionsRules::kanon(2, 1);
    Options o = rules.defaults;
    o.musicVolume = 0x111;
    const std::vector<ConfigRecord> tasks = {{"task::One", {1, 2}}, {"task::Nothing", {}}, {"task::Two", {3}}};
    Bytes file = writeConfigFile(o, rules, tasks);

    Options back = rules.defaults;
    std::vector<ConfigRecord> found;
    CHECK(readConfigFile(file, rules, back, &found));
    CHECK_EQ(back.musicVolume, 0x111);
    CHECK_EQ(found.size(), 2u);  // a task without data has no record
    if (found.size() == 2) CHECK(found[0].name == "task::One" && found[0].data == Bytes({1, 2}) && found[1].name == "task::Two");
    CHECK(writeConfigFile(back, rules, found) == file);

    file[4 + 7 + 8 + 8 + 2] ^= 1;  // a volume
    back = rules.defaults;
    CHECK(!readConfigFile(file, rules, back, &found));
    CHECK(back.musicVolume == rules.defaults.musicVolume && back.effectVolume == rules.defaults.effectVolume);
    CHECK_EQ(found.size(), 2u);
    CHECK(!readConfigFile({}, rules, back));

    o.fullScreen = 1;
    o.windowSize = 0x10;
    o.lowResolutionMovies = 1;
    file = writeConfig2File(o);
    CHECK_EQ(file.size(), size_t{4 + 8 + 6});
    readConfig2File(file, rules, back);
    CHECK(back.fullScreen == 1 && back.fullScreenBefore == 1 && back.windowSize == 0x10 && back.lowResolutionMovies == 1);
    o.fullScreen = 2;
    readConfig2File(writeConfig2File(o), rules, back);
    CHECK(back.fullScreen == 0 && back.fullScreenBefore == 0);
    readConfig2File(writeConfigFile(o, rules), rules, back);  // not that record
    CHECK_EQ(back.windowSize, 0x10);

    // LOOPERS.exe lays its settings out in another way: a file whose blocks aren't as long as ours is left alone.
    const OptionsRules loopers = OptionsRules::loopers(2, 1);
    Options other = loopers.defaults;
    CHECK(!readConfigFile(writeConfigFile(o, rules), loopers, other));
    readConfig2File(writeConfigRecords({{"config2", {1, 1, 1, 2, 0, 1, 0}}}), loopers, other);
    CHECK(other.musicVolume == loopers.defaults.musicVolume && other.windowSize == 0 && other.fullScreen == 0);
    other.musicVolume = 7;
    Options again = loopers.defaults;
    CHECK(readConfigFile(writeConfigFile(other, loopers), loopers, again) && again.musicVolume == 7);
}

// ---- What all saves share ----

struct SystemParts {
    explicit SystemParts(const VariableCounts& counts, std::vector<std::string> names)
        : variables(counts), scripts(std::move(names), 1, [](size_t) { return Bytes{}; }) {}

    VariableStore variables;
    ReadFlags readFlags;
    ScriptLibrary scripts;
    std::array<std::vector<std::u16string>, 2> names = {{{u"b0", u"b1", u"b2"}, {u"a0", u"a1", u"a2"}}};
    SystemData::Parts parts() { return {variables, readFlags, scripts, names}; }
};

void systemDataTests() {
    VariableCounts counts;
    counts.systemBits = 10;
    counts.systemBytes = 2;
    counts.systemShorts = 1;
    counts.systemInts = 1;
    counts.pictureFlags = 2000;
    counts.musicFlags = 1000;
    counts.choiceFlags = 20;
    counts.scriptFlags = 2000;

    SystemParts pc(counts, {"one", "two", "three"});
    pc.readFlags.add(1, {10, 0, 0, 0});
    pc.readFlags.add(2, {0, 0, 3, 0});
    pc.readFlags.add(3, {0, 0, 0, 0});
    pc.variables.write(12001, 1);
    pc.variables.write(14002, 200);
    pc.variables.write(16001, 3000);
    pc.variables.write(18001, -5);
    pc.readFlags.mark(1, 9);
    pc.readFlags.mark(2, (2 << 14) | 1);
    SystemData data(counts);
    data.seePicture(1);
    data.seePicture(2000);
    data.seePicture(2001);
    data.seePicture(0);
    data.hearMusic(17);
    data.playScript(3);
    data.choose(5, 0);
    data.choose(20, 1);
    data.choose(6, -2);
    data.chooseBeforeEnd(5, 3);
    data.chooseBeforeEnd(20, 1);
    CHECK(data.pictureSeen(2000) && !data.pictureSeen(2001) && !data.pictureSeen(0) && !data.pictureSeen(2));
    CHECK(data.chosen(5) == 0 && data.chosen(4) == -1 && data.chosen(6) == -1 && data.chosen(20) == -1 && data.chosen(-1) == -1);
    CHECK(data.chosenBeforeEnd(5) == 3 && data.chosenBeforeEnd(4) == -1 && data.chosenBeforeEnd(20) == -1);

    const Bytes file = data.write(pc.parts());
    const size_t variables = 4 + 4 + 2 + 4 + 2 + 4 + 2 + 4 + 4;
    const size_t scripts = 2 + (4 + 4 * 4 + 2) + (4 + 4 * 4 + 1) + (6 + 4 * 4);
    CHECK_EQ(file.size(), variables + 254 + 129 + scripts + 4 + 2 * 20 + 1 + 6 * (1 + 4) + 254 + 8);

    // Read into another build of the game, whose scripts are others.
    SystemParts here(counts, {"two", "new", "ONE"});
    here.readFlags.add(1, {0, 0, 2, 0});
    here.readFlags.add(2, {8, 0, 0, 0});
    here.readFlags.add(3, {16, 0, 0, 0});
    here.readFlags.mark(3, 2);
    here.variables.write(12002, 1);
    SystemData read(counts);
    read.seePicture(3);
    read.read(file, here.parts());
    CHECK(here.variables.read(12001) == 1 && here.variables.read(12002) == 1 && here.variables.read(12003) == 0);
    CHECK(here.variables.read(14002) == 200 && here.variables.read(16001) == 3000 && here.variables.read(18001) == -5);
    CHECK(here.readFlags.isRead(1, (2 << 14) | 1) && !here.readFlags.isRead(1, 2 << 14) && !here.readFlags.isRead(2, 1));
    CHECK(here.readFlags.isRead(3, 9) && here.readFlags.isRead(3, 2) && !here.readFlags.isRead(3, 3));
    CHECK(read.pictureSeen(1) && read.pictureSeen(3) && read.musicHeard(17) && read.scriptPlayed(3) && !read.scriptPlayed(2));
    CHECK(read.chosen(5) == 0 && read.chosenBeforeEnd(5) == 3);
    CHECK(here.names[0][0] == u"b0" && here.names[1][2] == u"a2");  // the ones in the file are skipped

    // A second time only flags are added.
    pc.variables.write(12005, 1);
    pc.variables.write(18001, 6);
    data.choose(5, 2);
    data.hearMusic(18);
    read.read(data.write(pc.parts()), here.parts());
    CHECK(here.variables.read(12005) == 1 && here.variables.read(18001) == -5);
    CHECK(read.chosen(5) == 0 && read.musicHeard(18));

    // Without a file.
    SystemData fresh(counts);
    SystemParts start(counts, {"one"});
    fresh.read({}, start.parts());
    CHECK(start.names[0][1].empty() && start.names[1][0].empty());
    SystemData cartagra(counts, {u"x", u"y", u"z"});
    cartagra.read({}, start.parts());
    CHECK(start.names[0][1] == u"y" && start.names[1][1] == u"y");

    // A file that ends within a number: the bytes there are count, as in the exes.
    SystemParts cut(counts, {"one"});
    SystemData partial(counts);
    partial.read(ByteSpan(file).first(variables - 2), cut.parts());
    CHECK(cut.variables.read(16001) == 3000 && cut.variables.read(18001) == 0xfffb);

    // The first u32 says how much room there is before the data.
    Bytes withRoom = {2, 0, 0, 0, 55, 66};
    withRoom.insert(withRoom.end(), file.begin() + 4, file.end());
    CHECK(SystemData::same(file, withRoom));
    withRoom.back() = 1;
    CHECK(!SystemData::same(file, withRoom));
}

}  // namespace

void savesTests() {
    {
        // Nyanroid's own file of the trophies.
        const std::vector<bool> given{false, true, true};
        const Bytes data = Trophy::writeFile(given);
        CHECK_EQ(data.size(), size_t(7));
        CHECK(Trophy::readFile(data) == given);
        CHECK(Trophy::readFile({}).empty());
        CHECK(Trophy::readFile(Bytes{1, 2, 3, 4, 1}).empty());
    }
    hashTests();
    halfTests();
    streamTests();
    containerTests();
    infoTests();
    saveTests();
    slotTests();
    slotFormatTests();
    folderTests();
    optionsTests();
    configFileTests();
    systemDataTests();
}

}  // namespace luca_tests
