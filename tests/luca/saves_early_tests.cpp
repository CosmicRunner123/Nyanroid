// The saves, the configuration and the system data in the form of the engine's oldest version (LITBUS_WIN32.exe), on made-up data.

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/md5.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/save_info.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/save_text.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/save_load.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

std::string sum(std::string_view text) {
    std::string hex;
    for (uint8_t b : md5({reinterpret_cast<const uint8_t*>(text.data()), text.size()})) {
        hex += "0123456789abcdef"[b >> 4];
        hex += "0123456789abcdef"[b & 15];
    }
    return hex;
}

// The values of RFC 1321, and lengths around the end of a block.
void md5Tests() {
    CHECK_EQ(sum(""), "d41d8cd98f00b204e9800998ecf8427e");
    CHECK_EQ(sum("abc"), "900150983cd24fb0d6963f7d28e17f72");
    CHECK_EQ(sum("12345678901234567890123456789012345678901234567890123456789012345678901234567890"), "57edf4a22be3c955ac49da2e2107b67a");
    CHECK_EQ(sum(std::string(55, 'a')), "ef1772b6dff9a122358552954ad0df65");
    CHECK_EQ(sum(std::string(56, 'a')), "3b0c8ac703f828b04c6c197006d17218");
    CHECK_EQ(sum(std::string(64, 'a')), "014842d480b571495a4a0363793f7367");
}

struct Storage final : SaveStorage {
    std::map<std::string, Bytes> files;
    std::string order;
    Bytes read(const std::string& name) const override {
        const auto at = files.find(name);
        return at == files.end() ? Bytes{} : at->second;
    }
    bool write(const std::string& name, ByteSpan data) override {
        files[name].assign(data.begin(), data.end());
        order += name + " ";
        return true;
    }
    bool exists(const std::string& name) const override { return files.count(name) != 0; }
    bool remove(const std::string& name) override { return files.erase(name) != 0; }
};

std::string at(const Bytes& data, size_t from) {
    std::string text;
    while (from < data.size() && data[from] != 0) text += static_cast<char>(data[from++]);
    return text;
}

void fileTests() {
    const SaveRules rules = saveRulesFor(LucaGame::LittleBusters, "A Game");
    CHECK(rules.check == SaveCheck::Md5 && rules.systemHasPicture && rules.info.plainRecord);
    const Bytes content = {1, 2, 3, 4, 5}, picture = {0x89, 'P', 'N', 'G'};
    const SaveDate date{2020, 2, 29, 23, 59, 58, 999};
    std::array<SaveInfo::Page, 3> pages;
    pages[0] = {std::string(200, 'c'), std::string(600, 't')};
    pages[1] = {"Chapter", "Some text"};

    Storage storage;
    SaveFile save(7);
    CHECK(save.write(storage, rules, pages, content, picture, true, date));
    CHECK_EQ(storage.order, "data007.dat data007.png data007.info ");
    const Bytes& dat = storage.files["data007.dat"];
    CHECK(at(dat, 0) == "SAVEDATA" && at(dat, 9 + 16) == "LZW");
    const auto check = md5(ByteSpan(dat).subspan(25));
    CHECK(std::equal(check.begin(), check.end(), dat.begin() + 9));

    const Bytes first = storage.files["data007.info"];
    CHECK_EQ(first.size(), size_t{0x5cc});
    CHECK(at(first, 4) == "A Game" && at(first, 0x2c4) == "Chapter" && at(first, 0x344) == "Some text");
    CHECK(at(first, 0x44) == std::string(127, 'c') && at(first, 0xc4) == std::string(511, 't'));  // cut by bytes
    CHECK(first[0x58c] == 0xe4 && first[0x58d] == 7 && first[0x596] == 58 && first[0x598] == 0xe7 && first[0x59c] == 0);

    SaveFile other(7);
    CHECK_EQ(other.readInfo(storage, rules, 2020), SaveState::Valid);
    CHECK(other.info().date == date && other.info().pages[1].text == "Some text");
    CHECK(other.load(storage, rules) == content);
    CHECK_EQ(other.readInfo(storage, saveRulesFor(LucaGame::LittleBusters, "a game"), 2020), SaveState::Broken);  // byte by byte
    CHECK_EQ(other.readInfo(storage, rules, 2020), SaveState::Valid);

    // What was in the record stays behind a shorter text, and where nothing is ever written.
    storage.files["data007.info"][0x550] = 0x77;
    other.readInfo(storage, rules, 2020);
    pages[0] = {"New", ""};
    pages[1] = {"N", std::string(511, 'u')};
    CHECK(other.write(storage, rules, pages, content, picture, true, date));
    const Bytes& second = storage.files["data007.info"];
    CHECK(at(second, 0x44) == "New" && second[0x48] == 0 && at(second, 0x49) == std::string(122, 'c'));
    CHECK(second[0x550] == 0x77 && second[0xc4] == 0 && at(second, 0x344).size() == 511);
    // A text one letter shorter than its room takes the first letter of what follows.
    pages[0].text = std::string(511, 'v');
    other.write(storage, rules, pages, content, picture, true, date);
    CHECK(at(storage.files["data007.info"], 0x2c4).empty() && at(storage.files["data007.info"], 0xc4).size() == 511);

    // A longer .info is taken, a shorter one is broken; so is a save without its picture, number 0 as well.
    storage.files["data007.info"].push_back(1);
    CHECK_EQ(other.readInfo(storage, rules, 2020), SaveState::Valid);
    storage.files["data007.info"].resize(0x5cb);
    CHECK_EQ(other.readInfo(storage, rules, 2020), SaveState::Broken);
    SaveFile system;
    CHECK(system.write(storage, rules, pages, content, {}, false, date));
    CHECK_EQ(system.readInfo(storage, rules, 2020), SaveState::Broken);
    system.write(storage, rules, pages, content, picture, false, date);
    CHECK_EQ(system.readInfo(storage, rules, 2020), SaveState::Valid);
    CHECK_EQ(storage.files["data000.dat"].size(), 25 + content.size());
    CHECK_EQ(at(storage.files["data000.info"], 0x344), "");  // it only gets the chapters
    storage.files["data000.dat"][20] ^= 1;
    CHECK(!system.load(storage, rules) && system.state() == SaveState::Broken);
    system.remove(storage, rules);
    CHECK(!storage.exists("data000.png"));
}

void configTests() {
    const OptionsRules rules = optionsRulesFor(LucaGame::LittleBusters, 3, 1);
    CHECK_EQ(rules.defaults.characterVolume.size(), size_t{15});  // whatever the voices' table says
    Options o = rules.defaults;
    o.language = 0;
    o.characterVolume[14] = 0x1234;
    o.dragReversed = 1;
    o.fullScreen = 1;
    o.windowTransparency = 0x40;
    o.upKey = 2;
    o.own = {0};
    const Bytes file = writeConfigFile(o, rules);
    CHECK_EQ(file.size(), size_t{0x10000});
    CHECK(at(file, 4) == "config" && file[0] == 11 + 123 && file[1] == 0);
    Options back = rules.defaults;
    std::vector<ConfigRecord> tasks;
    CHECK(readConfigFile(file, rules, back, &tasks) && tasks.empty());
    CHECK(back.language == 0 && back.characterVolume[14] == 0x1234 && back.dragReversed == 1 && back.swipeReversed == 0);
    CHECK(back.windowTransparency == 0x40 && back.upKey == 2 && back.own[0] == 0 && back.fullScreen == 0);  // that one isn't read
    back.fullScreen = 1;
    CHECK(writeConfigFile(back, rules) == file);

    // Records behind the settings; a file that ends early: zeros, but for a few values.
    const Bytes with = writeConfigFile(o, rules, {{"task::A", {1, 2}}});
    CHECK(readConfigFile(with, rules, back, &tasks) && tasks.size() == 1 && tasks[0].name == "task::A" && tasks[0].data == Bytes({1, 2}));
    Options none = rules.defaults;
    readOptions({}, rules, none);
    CHECK(none.effectVolume == 0 && none.textSpeed == 0 && none.wheelUp == 2 && none.gestures == 1 && none.keywordMarks == 1 && none.own[0] == 1);
    CHECK(none.windowTransparency == 0x90 && none.systemVoiceVolume == 0x4000 && none.masterVolume == 0x8000);
    CHECK(!readConfigFile({}, rules, none));
}

void systemTests() {
    VariableCounts counts;
    counts.systemBits = 10;
    counts.systemBytes = 2;
    counts.pictureFlags = 2000;
    counts.musicFlags = 1000;
    counts.choiceFlags = 21;
    counts.scriptFlags = 2000;
    struct Machine {
        explicit Machine(const VariableCounts& counts) : variables(counts), scripts({}, 1, {}) {
            for (auto& list : names) list = {u"first", u"first", u"first"};
        }
        VariableStore variables;
        ReadFlags readFlags;
        ScriptLibrary scripts;
        std::array<std::vector<std::u16string>, 2> names;
        SystemData::Parts parts() { return {variables, readFlags, scripts, names}; }
    } from(counts), to(counts);
    SystemData data(counts, {}, true), read(counts, {}, true);
    data.choose(0, 2);
    data.choose(3, 14);
    data.choose(20, 16);  // four bits: 17 is 1
    from.names[0] = {u"abcdefg", u"", u""};
    from.names[1] = {u"x", u"", u""};
    const Bytes front = {9, 8, 7};
    const Bytes file = data.write(from.parts(), front);
    CHECK(ByteSpan(file).first(7).back() == 7 && file[0] == 3 && SystemData::front(file).size() == 3);
    CHECK_EQ(file.size(), size_t{7 + 4 + 2 + 4 + 2 + 4 + 4 + 254 + 129 + 2 + 4 + 11 + 11 + 11 + 254 + 8});
    CHECK(!read.known());
    read.read(file, to.parts());
    CHECK(read.known());
    CHECK(read.chosen(0) == 2 && read.chosen(1) == -1 && read.chosen(3) == 14 && read.chosen(20) == 0);
    // Five letters are in the file; behind them the name that was there goes on.
    CHECK(to.names[0][0] == u"abcde" && to.names[1][0] == u"x" && to.names[1][2] == u"x");
}

// A state of the script: written, looked at, read.
void stateTests() {
    // One command with a line and a text number, then two texts, each with a 0 behind it.
    const Bytes script = {18, 0, 31, 3, 9, 0, 5, 0, 'a', 0, 'b', 0, 0, 0, 'c', 0, 0, 0};
    struct Host : ScriptHost {
    } host;
    VariableCounts counts;
    counts.shorts = 4;
    counts.engineShorts = 2;
    auto library = std::make_shared<ScriptLibrary>(std::vector<std::string>{"one"}, 1, [script](size_t) { return script; });
    library->setBuildTimes({3, {77}});
    ScriptMachine machine(library, ScriptDialect::older(), counts, host, 1280, 720);
    const ContextRules rules = contextRulesFor(LucaGame::LittleBusters, Style{});
    StateWorld world;
    world.format = slotFormatFor(LucaGame::LittleBusters);
    CHECK(world.format.earlyForm && !world.format.version && world.format.undoStates == 20);

    Context from(machine, rules);
    from.load("one");
    from.variables.write(8003, -7);
    from.lastTextNumber = 5;
    from.sounds.music.id = 100012;
    from.sounds.music.volume.set(0.5f);
    from.sounds.effects[2].id = 0x20304;
    from.shown.what = ShownBlock::kMessage;
    from.shown.texts[1].offset = 8;  // the text before it is gone: it has a place, too
    from.shown.numbers[1] = 5;
    from.shown.index = 1;
    from.choice.id = 6;
    SaveWriter out;
    out.u8(1);  // a state's length counts from its own start
    SavedState::write(world, from, out, SavedState::Tasks::Without);
    const Bytes file = out.take();
    const size_t variables = 9 * 2 + 2000 + 0x40, screen = 4;
    CHECK_EQ(file.size(), 1 + 2 + variables + 34 + 11 + 1 + 8 * 12 + 2 + screen + 4 + 1 + 3 * 6 + 2 + 2 * 6 + 2 + 2 + 1 + 2 + 2 + 2 + 1 + 1);
    CHECK_EQ(static_cast<size_t>(file[1] | file[2] << 8), file.size() - 1);

    for (const SavedState::Read mode : {SavedState::Read::Alone, SavedState::Read::Skip}) {
        Context to(machine, rules);
        SaveReader in{ByteSpan(file).subspan(1)};
        SavedState::read(world, to, in, mode, true);
        CHECK(in.atEnd());
        CHECK(to.scriptNumber() == 1 && to.lastTextNumber == 5 && to.line == 9 && to.variables.read(8003) == -7 && to.buildTime == 77);
        CHECK(to.shown.index == 1 && to.shown.texts[1].text[0] == u"ab" && to.shown.texts[1].text[1] == u"c" && to.shown.numbers[1] == 5);
        CHECK(to.placeUnsure && !to.shown.texts[0].given() && to.choice.id == 6);  // the missing one makes the place unsure
        const bool sounds = mode == SavedState::Read::Alone;
        CHECK((to.sounds.music.id == 100012) == sounds && (to.sounds.effects[2].id == 0x20304) == sounds);
        if (sounds) CHECK(to.sounds.music.volume.value == 128 / 255.0f);
    }
}

void testSecondConfigFile() {
    const OptionsRules rules = OptionsRules::littleBusters(1);
    Options o = rules.defaults, back = rules.defaults;
    o.fullScreen = 1;
    o.windowSize = 0x1234;
    o.processPriority = 2;
    o.soundOutput = 1;
    const Bytes file = writeConfig2File(o, rules);
    CHECK_EQ(file.size(), size_t{0x800});
    CHECK(file[0] == 4 + 8 + 7 && file[1] == 0 && file[4] == 'c' && file[10] == '2' && file[11] == 0);
    readConfig2File(file, rules, back);
    CHECK(back.fullScreen == 1 && back.fullScreenBefore == 1 && back.windowSize == 0x1234 && back.processPriority == 2 && back.soundOutput == 1);
    readConfig2File(writeConfigFile(rules.defaults, rules), rules, back);  // another name: nothing is taken
    CHECK(back.windowSize == 0x1234);
}

// A choice as the box of a save's text gets it.
void choicePieceTests() {
    std::string asked;
    const auto evaluate = [&](std::u16string_view e) {
        asked += static_cast<char>(e[0]);
        return e == u"0" ? 0 : 1;
    };
    auto pieces = earlyChoicePieces(u"[1,x]$S5one$d[0,x]two\r\n$[a$/b$]three\n\rfour", evaluate);
    CHECK_EQ(pieces.size(), size_t{3});
    CHECK(asked == "10");
    if (pieces.size() == 3) {
        CHECK(pieces[0].text == u"$S5one" && pieces[0].mode == 0);
        CHECK(pieces[1].text == u"$[a$/b$]three");
        CHECK(pieces[2].text == u"four");
    }
    CHECK_EQ(earlyChoicePieces(u"one$d", evaluate).size(), size_t{1});
    CHECK(earlyChoicePieces(u"", evaluate).empty());
}

// The page of saves: twenty places a page, and the quick save alone on the eleventh. LITBUS_WIN32.exe 0x4a3f50.
void savePagesTests() {
    SaveLoad::EarlyPages pages;
    CHECK_EQ(pages.number(), 1);
    pages.put(48);  // third page, second row, third place
    CHECK(pages.page == 2 && pages.cells[2] == (SaveLoad::EarlyPages::Cell{2, 1}));
    CHECK_EQ(pages.number(), 48);
    // The keys go round within the page.
    pages.left(), pages.left(), pages.left();
    CHECK_EQ(pages.number(), 50);
    pages.right();
    CHECK_EQ(pages.number(), 46);
    pages.up(), pages.up();
    CHECK_EQ(pages.number(), 56);
    pages.down();
    CHECK_EQ(pages.number(), 41);
    // Nothing is saved: the first place.
    pages.put(-1);
    CHECK_EQ(pages.number(), 1);
    CHECK(pages.pageAfter(9) == 0 && pages.pageBefore(0) == 9);
    pages.count = 11;
    CHECK(pages.pageAfter(9) == 10 && pages.pageAfter(10) == 0 && pages.pageBefore(0) == 10);
    pages.put(201);
    CHECK(pages.page == 10 && pages.number() == 201);
    pages.page = 11;  // while it goes on from the last page to the first one
    CHECK_EQ(pages.shownPage(), 0);
    // A finger on the marks: one mark is one page.
    pages.count = 10;
    pages.dragPage = 3;
    CHECK(pages.drawn(0.0f, 800, 1280) == 3840.0f && pages.drawn(80.0f, 800, 1280) == 5120.0f);
    CHECK(pages.drawn(-1000.0f, 800, 1280) == 0.0f && pages.drawn(1000.0f, 800, 1280) == 11520.0f);
}

}  // namespace

void savesEarlyTests() {
    savePagesTests();
    choicePieceTests();
    testSecondConfigFile();
    stateTests();
    md5Tests();
    fileTests();
    configTests();
    systemTests();
}

}  // namespace luca_tests
