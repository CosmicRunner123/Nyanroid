// The layout of a menu's items (item_select_layout.cpp): where the cursor goes, how a page scrolls and turns, where its items
// stand. The numbers expected here are what the exes' own functions gave for the same lists (private/tests/luca/
// items_layout_game_tests.cpp has the interpreter that runs them); the lists are made up.

#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "check.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/sound_player.hpp"

namespace luca_tests::layout_cases {

using namespace nyan::luca;
using Page = ItemSelect::Page;

// A page of `count` items, 90 by 40, in three columns 100 apart and as many rows as it takes, 50 apart.
inline Page& grid(ItemSelect& list, int count, int wrap = 1) {
    Page& page = list.addPage();
    page.layout.arrangement = ItemSelect::kRows;
    page.layout.columns = 3, page.layout.rows = (count + 2) / 3;
    page.layout.stepX = 100, page.layout.stepY = 50;
    page.layout.itemWidth = 90, page.layout.itemHeight = 40;
    page.layout.wrapX = page.layout.wrapY = wrap;
    page.width = 290, page.height = 140;
    page.cursor.item = 0;
    for (int i = 0; i < count; ++i) {
        ItemSelect::Item& item = page.items.emplace_back();
        item.index = i;
        item.placeX.put(static_cast<float>(i % 3 * 100));
        item.placeY.put(static_cast<float>(i / 3 * 50));
        item.x = static_cast<float>(i % 3 * 100), item.y = static_cast<float>(i / 3 * 50);
        item.width = 90.0f, item.height = 40.0f;
        item.usable = true;
    }
    page.count = count;
    return page;
}

// Items that stand in no grid.
inline Page& loose(ItemSelect& list) {
    Page& page = grid(list, 7);
    constexpr std::array<std::array<float, 4>, 7> kBoxes{{{0, 0, 300, 40}, {20, 60, 90, 40}, {200, 55, 90, 60}, {110, 130, 40, 40}, {400, 0, 60, 200}, {180, 130.5f, 100, 40}, {20, 180, 260, 30}}};
    for (size_t i = 0; i < kBoxes.size(); ++i) {
        ItemSelect::Item& item = page.items[i];
        item.x = kBoxes[i][0], item.y = kBoxes[i][1], item.width = kBoxes[i][2], item.height = kBoxes[i][3];
        item.placeX.put(item.x), item.placeY.put(item.y);
    }
    return page;
}

// The pages whose moves are tried: whole, with a last row that isn't full, with gaps, without going round, loose.
inline constexpr int kMoveCases = 5;
inline Page& moveCase(ItemSelect& list, int which) {
    if (which == 0) return grid(list, 9);
    if (which == 1) return grid(list, 8);
    if (which == 2) {
        Page& page = grid(list, 9);
        page.items[4].hidden = page.items[6].hidden = true;
        return page;
    }
    if (which == 3) return grid(list, 8, 0);
    return loose(list);
}

// Pages that scroll: 24 items, eight rows, five of them below what is seen.
inline Page& scrolled(ItemSelect& list, int item, float to) {
    Page& page = grid(list, 24);
    page.layout.x = 40, page.layout.y = 30;
    page.barY.reach = 250.0f;
    page.scrollY.put(to);
    page.cursor.item = item;
    return page;
}

}  // namespace luca_tests::layout_cases

#ifndef LAYOUT_CASES_ONLY

namespace {

using namespace luca_tests::layout_cases;

struct Watch final : TimeSource {
    double at = 1000.0;
    double milliseconds() override { return at; }
    void sleep(int) override {}
};
struct NoSounds final : SoundFiles, SoundOutput {
    std::vector<int> asked;
    std::optional<SoundFile> find(const std::vector<SoundArchive>&, int id) override {
        asked.push_back(id);
        return std::nullopt;
    }
    bool load(const SoundFile&, int) override { return true; }
    int start(const SoundFile&, int, bool) override { return 0; }
    bool running(int) override { return false; }
    bool ended(int) override { return true; }
    OggTags tags(int) override { return {}; }
    void setLevel(int, float, float) override {}
    void stop(int) override {}
};

struct Bench {
    Watch watch;
    FrameClock clock{watch};
    Input input{InputRules::kanon(), 1280, 720};
    NoSounds sounds;
    SoundPlayer player{sounds, sounds, {}};
    Services services;

    explicit Bench(LucaGame game = LucaGame::Kanon) {
        services.game = game;
        services.clock = &clock;
        services.input = &input;
        services.sound = &player;
        services.width = 1280, services.height = 720;
        frame();
    }
    void frame() {
        watch.at += 16.0;
        clock.step();
        services.motion.time = clock.counter();
        services.motion.step = clock.units();
        services.motion.firstStep = clock.unitsPerFrame();
        services.motion.now = clock.now();
    }
};

// Left, up, right, down from every item. Kanon.exe 0x140231140; the other three say the same.
const std::vector<int> kMoves[kMoveCases] = {
    {2, 6, 1, 3, 0, 7, 2, 4, 1, 8, 0, 5, 5, 0, 4, 6, 3, 1, 5, 7, 4, 2, 3, 8, 8, 3, 7, 0, 6, 4, 8, 1, 7, 5, 6, 2},
    {2, 6, 1, 3, 0, 7, 2, 4, 1, 7, 0, 5, 5, 0, 4, 6, 3, 1, 5, 7, 4, 2, 3, 7, 7, 3, 7, 0, 6, 4, 6, 1},
    {2, 7, 1, 3, 0, 7, 2, 3, 1, 8, 0, 5, 5, 0, 5, 7, 3, 1, 5, 7, 3, 2, 3, 8, 8, 3, 7, 0, 8, 3, 8, 1, 7, 5, 7, 2},
    {0, 0, 1, 3, 0, 1, 2, 4, 1, 2, 2, 5, 3, 0, 4, 6, 3, 1, 5, 7, 4, 2, 5, 7, 6, 3, 7, 6, 6, 4, 7, 7},
    {0, 6, 0, 1, 2, 0, 2, 2, 1, 1, 4, 4, 5, 4, 5, 6, 2, 2, 1, 5, 3, 4, 3, 6, 6, 3, 6, 0},
};

void movingTheCursor() {
    Bench bench;
    for (int which = 0; which < kMoveCases; ++which) {
        ItemSelect list(bench.services);
        Page& page = moveCase(list, which);
        const std::vector<int>& expected = kMoves[which];
        CHECK_EQ(static_cast<int>(expected.size()), page.count * 4);
        for (int i = 0; i < static_cast<int>(expected.size()); ++i) {
            int item = i / 4;
            const bool moved = page.moveCursor(item, static_cast<ItemSelect::Direction>(i % 4));
            CHECK_EQ(item, expected[static_cast<size_t>(i)]);
            CHECK_EQ(moved, item != i / 4);
        }
    }
    // The numbers run across a grid of rows, and down where there is one column.
    ItemSelect list(bench.services);
    CHECK(grid(list, 9).runsAcross());
    Page& column = grid(list, 3);
    for (int i = 0; i < 3; ++i) column.items[static_cast<size_t>(i)].x = 0.0f, column.items[static_cast<size_t>(i)].y = static_cast<float>(i * 50);
    CHECK(!column.runsAcross());
}

struct Scrolled {
    int item;
    float to, y;       // how far the page is scrolled, and where the item stands then
    bool part, whole;  // is it in view
    bool scrolls;      // scrollToCursor()
    float goes, centred;
};
// Kanon.exe 0x140237230, 0x1402334c0, 0x1402331d0, 0x140233880; `whole` is CARTAGRA.exe 0x140297f30.
const Scrolled kScrolled[] = {
    {0, 0.0f, 30.0f, true, true, false, 0.0f, 0.0f},
    {10, 0.0f, 180.0f, false, false, true, 50.0f, 100.0f},
    {23, 0.0f, 380.0f, false, false, true, 250.0f, 250.0f},
    {0, 120.0f, -90.0f, false, false, true, 0.0f, 0.0f},
    {10, 150.0f, 30.0f, true, true, false, 150.0f, 150.0f},
    {23, 250.0f, 130.0f, true, true, false, 250.0f, 250.0f},
    {13, 60.5f, 170.0f, false, false, true, 100.5f, 150.0f},
};

void scrolling() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
        Bench bench(game);
        for (Scrolled one : kScrolled) {
            // CARTAGRA.exe keeps the fraction.
            if (game == LucaGame::Cartagra && one.item == 13) one.y = 169.5f, one.part = true, one.goes = 99.5f;
            ItemSelect list(bench.services);
            Page& page = scrolled(list, one.item, one.to);
            page.place();
            CHECK_EQ(page.items[static_cast<size_t>(one.item)].y, one.y);
            CHECK_EQ(page.cursorSeen(), one.part);
            if (game == LucaGame::Cartagra) CHECK_EQ(page.cursorSeen(false), one.whole);
            CHECK_EQ(page.scrollToCursor(5), one.scrolls);
            if (one.scrolls) CHECK_EQ(page.scrollY.to, one.goes);

            ItemSelect again(bench.services);
            Page& other = scrolled(again, one.item, one.to);
            other.centreCursor();
            CHECK_EQ(other.scrollY.now(bench.services), one.centred);
        }
    }
    // CARTAGRA.exe 0x14029cf60: what is not in the inner part stays, and the page goes as far as its items do.
    Bench bench(LucaGame::Cartagra);
    ItemSelect list(bench.services);
    Page& page = scrolled(list, 10, 60.5f);
    page.items[0].inInner = page.items[23].inInner = false;
    page.barY.reach = 400.0f;
    page.place();
    CHECK_EQ(page.items[0].y, 30.0f);
    CHECK_EQ(page.items[1].y, -30.5f);
    CHECK_EQ(page.items[10].y, 119.5f);
    CHECK_EQ(page.items[23].y, 380.0f);
    CHECK_EQ(page.barY.reach, 250.0f);
}

// Where the cursor comes on the next page: on one with the same grid at its own place or (toEdge) on the side it comes in from;
// on one with another grid it stays where it was. Kanon.exe 0x140234ed0, 0x1402352a0.
const std::array<int, 9> kSameGrid{0, 1, 2, 3, 4, 5, 6, 7, 8}, kToEdge{0, 0, 0, 3, 3, 3, 6, 6, 6}, kOtherGrid{0, 0, 0, 0, 0, 0, 0, 0, 0};

void turningPages() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria}) {
        for (int from = 0; from < 9; ++from) {
            for (int kind = 0; kind < 3; ++kind) {
                Bench bench(game);
                ItemSelect list(bench.services);
                for (int i = 0; i < 3; ++i) grid(list, i == 2 ? 5 : 9);
                list.currentPage().cursor.item = from;
                list.wraps = true;
                list.turnFrames = 20;
                const int to = kind == 2 ? 2 : 1;
                CHECK(list.turnTo(to, false, false, kind == 1, 7));
                CHECK_EQ(list.target, to);
                CHECK_EQ(list.slideX.to, to * 1280);
                CHECK_EQ(list.slideX.length, game == LucaGame::Kanon ? 20.0f : 7.0f);  // LUNARiA.exe 0x1402306c0 takes the caller's
                const auto& expected = kind == 0 ? kSameGrid : kind == 1 ? kToEdge : kOtherGrid;
                CHECK_EQ(list.pages[static_cast<size_t>(to)]->cursor.item, expected[static_cast<size_t>(from)]);
                CHECK(!list.turnTo(to));  // it is on its way
            }
        }
    }
}

// The sizes and places of items that are added. Kanon.exe 0x140236600, 0x140236fe0; CARTAGRA.exe 0x14029c1c0.
void addingItems() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
        Bench bench(game);
        ItemSelect list(bench.services);
        Page& page = list.addPage();
        page.layout.arrangement = ItemSelect::kRowsFromRight;
        page.layout.columns = 2, page.layout.rows = 1;
        page.layout.stepX = 100, page.layout.stepY = 50;
        page.layout.itemWidth = 90;
        page.inOrder = true;
        page.height = 60;
        for (int i = 0; i < 3; ++i) page.add(kUnset, kUnset, nullptr, {0, 0, 30, 40});
        CHECK_EQ(page.items[0].placeX.now(bench.services), 100.0f);
        CHECK_EQ(page.items[1].placeX.now(bench.services), 0.0f);
        CHECK_EQ(page.items[2].placeX.now(bench.services), -100.0f);  // (the exe's rows from the right work for the first one only)
        CHECK_EQ(page.items[2].placeY.now(bench.services), 0.0f);
        page.add(7, 300, nullptr, {0, 0, 30, 40});
        page.add(kUnset, 400, nullptr, {0, 0, 30, 40});
        // Put somewhere by hand: from there on the sizes are the pictures' and the rows are not counted (CARTAGRA.exe).
        const bool ends = game == LucaGame::Cartagra;
        CHECK_EQ(page.items[2].width, 90.0f);
        CHECK_EQ(page.items[2].height, 40.0f);
        CHECK_EQ(page.items[3].width, ends ? 30.0f : 90.0f);
        CHECK_EQ(page.items[4].width, ends ? 30.0f : 90.0f);
        CHECK_EQ(page.layout.rows, ends ? 2 : 3);
        CHECK_EQ(page.barY.reach, 380.0f);
        CHECK_EQ(page.items[4].choice.item, 4);
        CHECK(!page.items[4].hidden);
        const ItemSelect::Item& gap = page.addPlain();
        CHECK(gap.hidden);
        CHECK_EQ(gap.index, 5);
        CHECK_EQ(page.count, 6);
    }
}

// The same sound isn't made twice within 60 ms (Kanon.exe 0x140237f10), and in AIR.exe 0x14023b1d0 the sound of moving not
// twice for one item.
void sounds() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Air}) {
        Bench bench(game);
        bench.input.device = Device::Keys;  // (under a mouse that stands still there is none in AIR.exe)
        ItemSelect list(bench.services);
        Page& page = grid(list, 9);
        bench.watch.at += 100.0;
        page.sound(3);
        bench.watch.at += 59.0;
        page.sound(3);
        CHECK_EQ(bench.sounds.asked.size(), 1u);
        page.sound(1);
        CHECK_EQ(bench.sounds.asked.size(), 2u);
        page.cursor.item = 1;
        page.sound(3);
        bench.watch.at += 60.0;
        page.sound(3);
        CHECK_EQ(bench.sounds.asked.size(), game == LucaGame::Kanon ? 4u : 3u);
    }
}

}  // namespace

namespace luca_tests {

void itemsLayoutTests() {
    movingTheCursor();
    scrolling();
    turningPages();
    addingItems();
    sounds();
}

}  // namespace luca_tests

#endif
