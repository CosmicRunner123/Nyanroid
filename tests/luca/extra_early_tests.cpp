#include "check.hpp"
#include "nyan/luca/battle_words.hpp"
#include "nyan/luca/tasks/early_bgm_select.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/tasks/early_config_win.hpp"
#include "nyan/luca/tasks/early_gallery.hpp"
#include "nyan/luca/tasks/early_keywords.hpp"
#include "nyan/luca/tasks/trophy.hpp"

// The extra pages as LITBUS_WIN32.exe has them: what they count and how their lists move. The data are made up.

using namespace nyan;
using namespace nyan::luca;

namespace luca_tests {

namespace {

void testGalleryCounts() {
    CgGallery table;
    table.pages.resize(2);
    table.pages[0].slots = {11, -1, 12};
    table.pages[1].slots = {-2};
    table.sets = {{21, 22, 23}, {31, 32}};
    const EarlyGallery::Seen seen = [](int picture) { return picture == 11 || picture == 22 || picture == 23; };
    CHECK_EQ(EarlyGallery::sizeOf(table, 0, 0), 1);
    CHECK_EQ(EarlyGallery::sizeOf(table, 0, 1), 3);
    CHECK_EQ(EarlyGallery::sizeOf(table, 0, 3), 0);
    CHECK_EQ(EarlyGallery::sizeOf(table, 2, 0), 0);
    CHECK_EQ(EarlyGallery::seenOf(table, 0, 0, seen), 1);
    CHECK_EQ(EarlyGallery::seenOf(table, 0, 1, seen), 2);
    CHECK_EQ(EarlyGallery::seenOf(table, 0, 2, seen), 0);
    CHECK_EQ(EarlyGallery::totalOf(table, -1), 7);
    CHECK_EQ(EarlyGallery::totalOf(table, 1), 2);
    CHECK_EQ(EarlyGallery::unseenOf(table, -1, seen), 4);
    CHECK_EQ(EarlyGallery::unseenOf(table, 0, seen), 2);
}

void testMusicList() {
    using List = EarlyBgmSelect;
    // The wheel goes to whole rows, and not beyond the ends.
    CHECK_EQ(List::rowAbove(3.0f), 2.0f);
    CHECK_EQ(List::rowAbove(3.4f), 3.0f);
    CHECK_EQ(List::rowAbove(0.0f), 0.0f);
    CHECK_EQ(List::rowBelow(3.4f, 20), 4.0f);
    CHECK_EQ(List::rowBelow(9.0f, 20), 9.0f);
    // A cursor that is out of sight comes back into it first.
    CHECK_EQ(List::stepUp(1, 5.0f).cursor, 15);
    CHECK_EQ(List::stepUp(1, 5.5f).cursor, 16);
    CHECK_EQ(List::stepDown(1, 5.0f, 40).cursor, 5);
    // At the edge the list goes along.
    CHECK_EQ(List::stepUp(6, 5.0f).glideTo, -1);
    CHECK_EQ(List::stepUp(5, 5.0f).glideTo, 4);
    CHECK_EQ(List::stepUp(6, 5.5f).glideTo, 5);
    CHECK_EQ(List::stepDown(14, 5.0f, 40).glideTo, -1);
    CHECK_EQ(List::stepDown(15, 5.0f, 40).glideTo, 6);
    CHECK_EQ(List::stepDown(37, 27.0f, 40).cursor, 38);
    CHECK(!List::stepUp(0, 0.0f).moved && !List::stepDown(39, 29.0f, 40).moved);
    // The quarter in the middle of the stick is nothing.
    CHECK_EQ(List::stickSpeed(0.2f), 0.0f);
    CHECK_EQ(List::stickSpeed(1.0f), 46.0f);
    CHECK_EQ(List::stickSpeed(-1.0f), -46.0f);
}

void testKeywordTable() {
    KeywordTable table;
    const ScriptDialect dialect = ScriptDialect::littleBusters();
    const auto add = [&](int number, const std::u16string& name) {
        std::vector<uint8_t> bytes = {static_cast<uint8_t>(number), static_cast<uint8_t>(number >> 8)};
        for (const std::u16string& text : {std::u16string(u"ja"), name, std::u16string(u"JA"), std::u16string(u"about ") + name}) {
            for (const char16_t c : text) bytes.push_back(static_cast<uint8_t>(c)), bytes.push_back(static_cast<uint8_t>(c >> 8));
            bytes.push_back(0), bytes.push_back(0);
        }
        OperandReader in(bytes, dialect);
        table.read(in);
    };
    // Nine under A (small letters count as large ones), one under B; 11 stands third.
    for (int i = 1; i <= 10; ++i) add(i, i == 10 ? u"bee" : i % 2 ? u"ant" : u"Ape");
    add(11, u"axe");
    add(200, u"none");  // there is no room for it, and it isn't counted
    CHECK_EQ(table.count, 11);
    CHECK(table.words[10].text[1] == u"about bee" && table.words[10].name[0] == u"ja");
    table.arrange(11, 3);
    CHECK((table.places == std::vector<int>{1, 2, 11, 3, 4, 5, 6, 7, 8, 9, -1, -1, -1, -1, 10}));
    CHECK((table.letters == std::vector<char16_t>{u'A', 0, u'B'}));
    CHECK_EQ(table.placeOf(11), 2);
    CHECK_EQ(table.placeOf(10), 14);
    CHECK_EQ(table.at(0, 2, 0), 10);
    CHECK_EQ(table.at(0, 2, 1), 0);
    CHECK_EQ(table.at(0, 1, 3), -1);
    CHECK_EQ(table.pages, 1);
    // The exe counts the last column whole and its lines once more: a second word under B makes a page that is empty.
    add(9, u"bus");
    table.count = 11;
    table.arrange(11, 3);
    CHECK_EQ(table.pages, 2);
}

void testSettingsRows() {
    using namespace early_config;
    // Two choices share the whole width; texts get theirs by what they need.
    CHECK_EQ(choiceCells(2).touch[1].x, 280 + 4 + 440);
    CHECK_EQ(choiceCells(3).touch[2].width, 293);
    const Cells byText = choiceCells(std::vector<int>{100, 300});
    CHECK_EQ(byText.touch[0].width, 220);
    CHECK_EQ(byText.touch[1].x, 284 + 220);
    CHECK_EQ(choiceCells(std::vector<int>{0, 0}).touch[1].width, 440);
    CHECK(choiceCells(0).touch.empty() && stepCells(0, true).touch.empty() && sliderCells(0, true).touch.empty());
    // A place is around its tick.
    const Cells steps = stepCells(21, true);
    CHECK_EQ(steps.touch[5].x, 280 + steps.indent + 5 * steps.step - steps.step / 2);
    CHECK_EQ(stepCells(21, false).touch[5].x, steps.touch[5].x);
    CHECK_EQ(stepCells(21, false).touch[0].x, 280 - steps.step / 2);

    RowSpec row;
    row.most = 2;
    CHECK(moved(row, 2, 1) == 0 && moved(row, 0, -1) == 2 && moved(row, 1, 1) == 2);
    row.reversed = true;
    CHECK(moved(row, 2, 1) == 1 && moved(row, 0, 1) == 2 && placeOf(row, 2) == 0 && valueAt(row, 2) == 0);
    row = {};
    row.kind = RowKind::Slider;
    row.most = 0x100, row.step = 0x10;
    CHECK(moved(row, 0x100, 1) == 0x100 && moved(row, 8, -1) == 0 && moved(row, 0x20, 1) == 0x30);
    CHECK(row.count() == 17 && placeOf(row, 0x20) == 2 && valueAt(row, 16) == 0x100);
    row.kind = RowKind::Steps;
    CHECK_EQ(moved(row, 0x100, 1), 0x100);
    row.wraps = true;
    CHECK_EQ(moved(row, 0x100, 1), 0);
    // The nine pages.
    const auto pages = pageRows();
    CHECK_EQ(pages.size(), size_t{9});
    for (const auto& page : pages) {
        for (const RowSpec& r : page) CHECK(r.character >= 0 || r.value != nullptr);
    }
}

// The keys of LITBUS_WIN32.exe (input_early.cpp).
void testEarlyKeys() {
    Input input(InputRules::littleBusters(), 1280, 720);
    Keys& keys = input.keys;
    InputFrame frame;
    const auto run = [&](int frames = 1) {
        for (int i = 0; i < frames; ++i) {
            frame.now += 1000.0 / 60.0;
            input.readMouse(frame);
            input.readKeysAndTouch(frame);
        }
    };
    const auto does = [&](int virtualKey, Action action) {
        run(2);
        keys.setKey(virtualKey, earlyKeyBits(virtualKey), true);
        run();
        const bool pressed = keys.isPressed(action);
        keys.setKey(virtualKey, earlyKeyBits(virtualKey), false);
        run(2);
        return pressed;
    };
    InputOptions options;
    options.start = options.wheelDown = 0;
    options.wheelUp = 2;
    options.up = 1;
    options.pageUp = 1;
    options.r1 = 1;
    input.setOptions(options);
    CHECK(does('S', Action::QuickSave) && does('B', Action::Log) && does('C', Action::SkipSwitch) && does(0x26, Action::Keywords));
    CHECK(does(0x21, Action::HideWindow) && does(0x25, Action::RewindOnce) && does(0x27, Action::GoOn));
    CHECK(does(0x71, Action::QuickLoad) && does(0x79, Action::AutoMode) && does(0x79, Action::QuickSave));
    CHECK(earlyKeyBits('V') == 0 && earlyKeyBits('H') == 0 && earlyKeyBits('L') == 0 && earlyKeyBits('M') == 0);
    input.mouse.turnWheel(-1);
    run();
    CHECK(keys.isPressed(Action::Log));
    options.start = options.right = options.left = 1;
    options.up = 2;
    options.wheelUp = 1;
    options.r1 = 7;  // nothing is known for it: as before
    input.setOptions(options);
    CHECK(!does('S', Action::QuickSave) && does('C', Action::SkipSwitch) && !does(0x27, Action::GoOn) && !does(0x26, Action::Keywords));
    run(2);
    input.mouse.turnWheel(-1);
    run();
    CHECK(keys.isPressed(Action::RewindOnce));

    // Any key of the keyboard repeats, the stick doesn't.
    run(2);
    keys.setKey(1, bit(Key::A), true);
    run(18);
    CHECK(!keys.isRepeated(bit(Key::A)));
    run(3);
    bool repeats = false;
    for (int i = 0; i < 6; ++i) run(), repeats = repeats || keys.isRepeated(bit(Key::A));
    CHECK(repeats);
    keys.setKey(1, bit(Key::A), false);
    run(2);
    // The number pad moves the stick further out the longer it is held.
    keys.setKey(2, earlyKeyBits(0x66), true);
    run();
    CHECK_EQ(keys.stick().x, 31.0f / 128.0f);
    run(120);
    CHECK_EQ(keys.stick().x, 127.0f / 128.0f);
    CHECK(!keys.isRepeated(bit(Key::StickRight)));
    keys.setKey(2, earlyKeyBits(0x66), false);
    run();
    CHECK_EQ(keys.stick().x, 0.0f);
}

void testBattleWords() {
    std::vector<uint8_t> data;
    const auto text = [&](const std::u16string& t) {
        for (const char16_t c : t + u'\0') data.push_back(static_cast<uint8_t>(c)), data.push_back(static_cast<uint8_t>(c >> 8));
    };
    for (int i = 0; i < BattleWords::kThings; ++i) {
        for (const int value : {i % 5, -i, 3}) data.push_back(static_cast<uint8_t>(value));
        text(u"j" + std::u16string(1, static_cast<char16_t>(0x100 + i))), text(u"e" + std::u16string(1, static_cast<char16_t>(0x200 + i)));
    }
    BattleWords words;
    {
        const ScriptDialect dialect = ScriptDialect::littleBusters();
        OperandReader in(data, dialect);
        CHECK(words.read(0, in));
    }
    CHECK_EQ(words.things.size(), 142u);
    CHECK(!words.thing(-1) && !words.thing(142));
    CHECK_EQ(words.thing(7)->kind, 2);
    CHECK_EQ(words.thing(7)->value, -7);
    CHECK_EQ(words.thing(141)->icon, 3);
    CHECK(words.thing(141)->name[0] == std::u16string(u"j\u018d") && words.thing(141)->name[1] == std::u16string(u"e\u028d"));

    data.clear();
    for (int i = 0; i < BattleWords::kParts; ++i) text(i == 0 ? u"never" : i == 745 ? u"last" : u"a"), text(i == 2 ? u"" : u"b");
    {
        const ScriptDialect dialect = ScriptDialect::littleBusters();
        OperandReader in(data, dialect);
        CHECK(words.read(1, in));
        CHECK(!words.read(100, in));
    }
    // Part 0 is none; the English parts stand in two lines.
    CHECK(words.title(0, 0, 1, u"\n").empty());
    CHECK(words.title(1, 745, 0, u"\n") == u"alast");
    CHECK(words.title(1, 3, 1, u"\n") == u"b\nb");
    CHECK(words.title(0, 3, 1, u"\n") == u"\nb");
    CHECK(words.title(746, 1, 0, u"\n") == u"a");
}

}  // namespace

void extraEarlyTests() {
    CHECK(trophyRulesFor(LucaGame::LittleBusters).count == 28 && !trophyRulesFor(LucaGame::LittleBusters).lastGivesFirst);
    CHECK(trophyRulesFor(LucaGame::Kanon).count == 14 && trophyRulesFor(LucaGame::Kanon).lastGivesFirst);
    testBattleWords();
    testSettingsRows();
    testEarlyKeys();
    testKeywordTable();
    testGalleryCounts();
    testMusicList();
}

}  // namespace luca_tests
