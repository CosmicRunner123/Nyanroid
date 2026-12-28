#include "check.hpp"
#include "nyan/luca/tasks/early_bgm_select.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/tasks/early_gallery.hpp"
#include "nyan/luca/tasks/early_keywords.hpp"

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

}  // namespace

void extraEarlyTests() {
    testKeywordTable();
    testGalleryCounts();
    testMusicList();
}

}  // namespace luca_tests
