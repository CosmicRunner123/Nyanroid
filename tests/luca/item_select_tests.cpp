// ItemSelect, the list behind the menu pages: making it, its pages, starting it and closing it (item_select.cpp).
// The numbers expected here are worked out from the exe's arithmetic; private/tests/luca/item_select_game_tests.cpp runs the
// exes' own functions.

#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"

namespace {

using namespace nyan::luca;

struct NoFiles final : FileLoader {
    bool request(FileKind, int) override { return true; }
    bool loaded(FileKind, int) override { return true; }
    void queue(FileKind, int) override {}
    void keep(FileKind, int) override {}
    void release(FileKind, int) override {}
};
struct Host final : TaskHost {
    NoFiles loader;
    FileLoader& files() override { return loader; }
};
struct Watch final : TimeSource {
    double at = 0.0;
    double milliseconds() override { return at; }
    void sleep(int) override {}
};

struct Bench {
    Watch watch;
    FrameClock clock{watch};
    Host host;
    TaskList tasks;
    InputRules inputRules;
    Input input;
    Options options;
    Services services;
    std::unique_ptr<Task> page, script;

    explicit Bench(LucaGame game = LucaGame::Kanon, int width = 1280, int height = 720)
        : tasks(host, width, height), input(inputRules, width, height) {
        for (int i = 0; i < 3; ++i) watch.at += 16.75, clock.step();
        services.game = game;
        services.clock = &clock;
        services.tasks = &tasks;
        services.input = &input;
        services.options = &options;
        services.width = width;
        services.height = height;
        script = std::make_unique<Task>(tasks);
        page = std::make_unique<Task>(tasks);
        tasks.registerTask(*script, "Script");
        tasks.registerTask(*page, "Page");
        tasks.setCurrent(page.get());
        input.device = Device::Keys;
        options.snapPointer = 0;
    }
};

void grid(ItemSelect::Layout& layout) {
    layout.arrangement = ItemSelect::kRows;
    layout.columns = 3, layout.rows = 2;
    layout.stepX = 110, layout.stepY = 60;
    layout.itemWidth = 100, layout.itemHeight = 50;
}

ItemSelect::Page& pageWith(ItemSelect& list, int items) {
    ItemSelect::Page& page = list.addPage();
    for (int i = 0; i < items; ++i) {
        page.items.emplace_back();
        page.items.back().index = i;
    }
    page.count = items;
    return page;
}

void making() {
    Bench b;
    ItemSelect list(b.services);
    CHECK_EQ(list.stickSpeedX, 60.0f);
    CHECK_EQ(list.stickStepX, 39.0f);  // 720 * 30 / 544 in whole numbers
    CHECK(!list.linked());
    CHECK(list.last.page == -1);

    Bench wide(LucaGame::Cartagra, 1920, 1080);
    ItemSelect large(wide.services);
    CHECK_EQ(large.stickSpeedY, 90.0f);
    CHECK_EQ(large.stickStepY, 59.0f);

    grid(list.next);
    ItemSelect::Page& first = list.addPage();
    CHECK(list.linked());
    CHECK(list.task == b.page.get());
    CHECK_EQ(first.width, 320);   // 2 * 110 + 100
    CHECK_EQ(first.height, 110);  // 60 + 50
    CHECK_EQ(first.layout.wrapX, 1);
    CHECK_EQ(first.cursor.item, 0);
    CHECK_EQ(first.cursor.other, -1);
    CHECK(first.cursor.since == b.clock.counter());

    list.cursorTurnsPages = true;
    list.hoverOnly = 1;
    b.input.device = Device::Mouse;
    ItemSelect::Page& second = list.addPage();
    CHECK_EQ(second.index, 1);
    CHECK_EQ(second.layout.wrapX, 0);
    CHECK_EQ(second.cursor.item, -1);
    CHECK_EQ(list.pageCount(), 2);
}

void removing() {
    Bench b;
    ItemSelect list(b.services);
    for (int i = 0; i < 3; ++i) list.addPage();
    list.page = 2;
    list.slideX.put(2560);
    list.removePage(3), list.removePage(-1);
    CHECK_EQ(list.pageCount(), 3);
    list.removePage(2);  // the last one while it is shown
    CHECK_EQ(list.page, 1);
    CHECK_EQ(list.slideX.held, 1280);
    list.removePage(0);
    CHECK_EQ(list.page, 1);  // the others keep their numbers, and so does the page that is shown
    CHECK_EQ(list.pageCount(), 1);
    CHECK_EQ(list.pages[0]->index, 1);
}

void entering() {
    Bench b;
    ItemSelect list(b.services);
    std::vector<int> calls;
    for (int i = 0; i < 2; ++i) {
        ItemSelect::Page& page = pageWith(list, 2);
        page.onFrame = [&calls, i](ItemSelect::Page&) { calls.push_back(10 * i); };
        for (int k = 0; k < 2; ++k) {
            page.items[static_cast<size_t>(k)].touched = true;
            page.items[static_cast<size_t>(k)].onFrame = [&calls, i, k](ItemSelect::Item& item) {
                CHECK(!item.touched);
                calls.push_back(10 * i + 1 + k);
            };
        }
    }
    for (int i = 0; i < 2; ++i) list.turnButtons[static_cast<size_t>(i)].onFrame = [&calls, i](ItemSelect::Item&) { calls.push_back(100 + i); };
    // The buttons of every language, not only the one that is shown.
    list.pageButtons[2].emplace_back().onFrame = [&calls](ItemSelect::Item&) { calls.push_back(200); };

    list.currentPage().cursor.item = 7;  // there is no such item
    list.start();
    CHECK(list.running && list.begins && list.entered);
    CHECK((calls == std::vector<int>{0, 1, 2, 10, 11, 12, 100, 101, 200}));
    CHECK_EQ(list.currentPage().cursor.item, 0);
    CHECK_EQ(list.turnFrames, 16);
    // The light stays full for glowLead frames.
    CHECK(list.currentPage().cursor.since == b.clock.counter() + 15.0);

    // Choosing goes on after a decision: nothing is looked at again, but the glow begins anew.
    calls.clear();
    list.stop();
    CHECK(!list.running && list.wasAway && list.currentPage().cursor.hidden);
    CHECK_EQ(list.chosen.page, -1);
    list.start();
    CHECK(calls.empty());
    CHECK(!list.currentPage().cursor.hidden && list.pages[1]->cursor.fresh);

    // While it runs, start() only counts with `restarts`.
    list.begins = false;
    list.start();
    CHECK(!list.begins);
    list.restarts = true;
    list.start();
    CHECK(list.begins && !list.restarts);
}

// With a mouse the cursor of such a list is on no item until the mouse is on one.
int itemAfterEntering(LucaGame game, int before) {
    Bench b(game);
    ItemSelect list(b.services);
    pageWith(list, 3);
    list.hoverOnly = 1;
    b.input.device = Device::Mouse;
    list.currentPage().cursor.item = before;
    list.enter();
    return list.currentPage().cursor.item;
}

void enteringWithMouse() {
    CHECK_EQ(itemAfterEntering(LucaGame::Kanon, 2), -3);
    CHECK_EQ(itemAfterEntering(LucaGame::Kanon, -1), 0);
    for (const LucaGame game : {LucaGame::Lunaria, LucaGame::Air, LucaGame::Cartagra}) {
        CHECK_EQ(itemAfterEntering(game, 2), -3);
        CHECK_EQ(itemAfterEntering(game, -1), -1);
    }
}

// CARTAGRA.exe forgets a slide that has begun before the list does (0x14028ce70), so a page has to be shown at once to be there.
void enteringOnAPage() {
    const auto pageAfter = [](LucaGame game, bool slides) {
        Bench b(game);
        ItemSelect list(b.services);
        for (int i = 0; i < 3; ++i) pageWith(list, 2);
        if (slides) list.turnTo(2, false, false, false, 0);
        else list.showPage(2);
        list.start();
        return std::pair{list.page, list.target};
    };
    CHECK((pageAfter(LucaGame::Cartagra, false) == std::pair{2, kUnset}));
    CHECK((pageAfter(LucaGame::Cartagra, true) == std::pair{0, kUnset}));
    CHECK((pageAfter(LucaGame::Kanon, true) == std::pair{0, 2}));
}

void closing() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria, LucaGame::Air, LucaGame::Cartagra}) {
        Bench b(game);
        ItemSelect list(b.services);
        pageWith(list, 4), pageWith(list, 4);
        list.flags = 0x21;
        list.playSound = [](ItemSelect::Item&, int) {};
        list.onTurn = [](ItemSelect::Page&, ItemSelect::Page&) {};
        list.page = 1;
        list.currentPage().cursor.item = 3;
        list.pressedMark = 1;
        list.unlink();
        CHECK(!list.linked());
        CHECK(list.pages.empty());
        CHECK_EQ(list.pressedMark, kUnset);
        CHECK(list.last.page == 1 && list.last.item == 3);
        CHECK(list.playSound != nullptr && list.onTurn == nullptr);
        CHECK_EQ(list.flags, game == LucaGame::Air || game == LucaGame::Cartagra ? 0u : 0x21u);

        // The next time it opens where it was.
        pageWith(list, 4), pageWith(list, 4);
        list.enter();
        CHECK_EQ(list.page, 1);
        CHECK_EQ(list.currentPage().cursor.item, 3);
        CHECK_EQ(list.last.page, -1);
    }
}

// One column: its items have the layout's size, and not that of a picture they don't have. In CARTAGRA.exe that asks for the
// page's order (0x1400b4e4c), which every item put somewhere by hand ends.
void column() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria, LucaGame::Air, LucaGame::Cartagra, LucaGame::Loopers, LucaGame::SummerPocketsRB}) {
        Bench b(game);
        ItemSelect list(b.services);
        ItemSelect::Page& page = list.addPage();
        page.standInRows(3, 400, 50, 400, 70);
        CHECK(page.width == 400 && page.height == 190);
        for (int i = 0; i < 2; ++i) {
            const ItemSelect::Item& item = page.add(kUnset, kUnset, nullptr);
            CHECK(item.width == 400.0f && item.height == 50.0f);
            CHECK(item.placeX.held == 0.0f && item.placeY.held == static_cast<float>(70 * i));
        }
        CHECK(page.inOrder);
        page.add(5, 6, nullptr);
        CHECK(!page.inOrder);
    }
}

// Slot 1 of CARTAGRA.exe: Escape while the finger is down puts back the item in the hand, and nobody else gets the key.
void carrying() {
    Bench b(LucaGame::Cartagra);
    ItemSelect list(b.services);
    pageWith(list, 3);
    ItemSelect::Item& item = list.currentPage().items[1];
    const uint64_t escape = bit(Key::Escape);
    Input& input = *b.services.input;
    const auto press = [&] {
        item.carried.state = ItemSelect::Item::Carried::kNow;
        input.keys.pressed = input.keys.held = escape;
        input.keys.used = 0;
        input.pointers[0].down = true;
        input.pointers[0].used = false;
        list.beforeFibers();
    };
    press();
    CHECK_EQ(item.carried.state, 3);  // the list doesn't run
    list.start();
    list.run();
    press();
    CHECK_EQ(item.carried.state, 1);
    CHECK_EQ(input.keys.used, escape);
    CHECK(input.pointers[0].used);
    CHECK_EQ(list.currentPage().items[0].carried.state, 0);
}

void turning() {
    Bench b;
    ItemSelect list(b.services);
    list.addPage();
    CHECK(!list.turnToNext());
    list.addPage(), list.addPage();
    CHECK(!list.turnToPrevious());
    CHECK(list.turnToNext());
    CHECK_EQ(list.target, 1);
    list.target = kUnset;
    list.page = 2;
    CHECK(!list.turnToNext());
    // The first page is the rightmost: "next" goes the other way.
    list.fromRight = true;
    CHECK(!list.turnToPrevious());
    CHECK(list.turnToNext());
    CHECK_EQ(list.target, 1);
}

void preparing() {
    Bench b;
    ItemSelect list(b.services);
    std::vector<int> calls;
    for (int i = 0; i < 2; ++i) {
        ItemSelect::Page& page = pageWith(list, 1);
        page.onPrepareDraw = [&calls, i](ItemSelect::Page&) { calls.push_back(i); };
        page.items[0].onPrepareDraw = [&calls, i](ItemSelect::Item&, ItemSelect::Cursor& cursor) { calls.push_back(10 + i + 100 * cursor.item); };
        page.items[0].touched = true;
    }
    list.pages[1]->x = 1280;  // beside the screen
    list.pageButtons[0].resize(3);
    for (int i = 0; i < 3; ++i) {
        ItemSelect::Item& button = list.pageButtons[0][static_cast<size_t>(i)];
        button.index = i;
        button.onPrepareDraw = [&calls](ItemSelect::Item& item, ItemSelect::Cursor& cursor) { calls.push_back(1000 + item.index + 100 * cursor.item); };
    }
    b.services.language = Language::English;  // without buttons of its own: the Japanese ones
    list.prepareDraw();
    CHECK((calls == std::vector<int>{0, 10, 900, 901}));  // only as many buttons as there are pages, with a cursor on none
    CHECK(!list.pages[0]->items[0].touched && !list.pages[1]->items[0].touched);
    list.running = true;
    list.pages[0]->items[0].touched = true;
    list.prepareDraw();
    CHECK(list.pages[0]->items[0].touched);
}

void focus() {
    Bench b;
    ItemSelect list(b.services);
    b.tasks.setCurrent(nullptr);
    list.task = nullptr;
    CHECK(list.inFront());  // belongs to nobody
    list.task = b.page.get();
    const bool own = b.page->hasFocus(), script = b.script->hasFocus();
    CHECK_EQ(list.inFront(), own);
    b.page->drawsInPicture = true;
    CHECK_EQ(list.inFront(), own || script);
}

void sources() {
    ItemSelect::ItemSource source;
    source.x = 30, source.y = -4;
    source.value = 5, source.value2 = 6;
    source.sound = 7, source.soundAfter = 8;
    source.text = {u"one", u"two"};
    ItemSelect::Item item;
    item.take(source);  // not `used`
    CHECK_EQ(item.choice.value, 0);
    CHECK_EQ(item.placeX.held, 0.0f);
    source.used = true;
    item.take(source);
    CHECK(item.placeX.held == 30.0f && item.placeY.held == -4.0f);
    CHECK(item.choice.value == 5 && item.choice.value2 == 6 && item.sound == 7 && item.soundAfter == 8);
    CHECK(item.choice.text[0] == u"one" && item.choice.text[1] == u"two");
    source.y = kUnset;  // both or none
    source.x = 90;
    item.take(source);
    CHECK_EQ(item.placeX.held, 30.0f);

    ItemSelect::Caption caption;
    caption.text[1] = u"text";
    caption.size = {1, 2, 3};
    caption.colour = 0xff102030, caption.backColour = 1, caption.style = 4;
    caption.left = 9, caption.shiftX = 2, caption.fontArgument = 3;
    caption.clear();
    CHECK(caption.text[1].empty() && caption.size[2] == 0 && caption.left == 0 && caption.shiftX == kUnset && caption.fontArgument == 0);
    CHECK(caption.colour == 0xff102030 && caption.backColour == 1 && caption.style == 4);
}

}  // namespace

namespace luca_tests {

void itemSelectTests() {
    making();
    removing();
    entering();
    enteringWithMouse();
    enteringOnAPage();
    closing();
    column();
    carrying();
    turning();
    preparing();
    focus();
    sources();
}

}  // namespace luca_tests
