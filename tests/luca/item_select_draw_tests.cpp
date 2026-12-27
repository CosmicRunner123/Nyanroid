// ItemSelect, the list behind the menu pages: drawing it, the marks of its pages and where it stands (item_select_draw.cpp).
// The numbers expected here are worked out by hand from the exe's arithmetic; private/tests/luca/item_select_draw_game_tests.cpp
// runs the exes' own functions.

#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace {

using namespace nyan;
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
struct OptionsHost : OptionsPage::Host {
    Options start;
    OptionsPage::Texts words;
    bool askForDefaults() override { return false; }
    bool asks() override { return false; }
    void changeFonts(bool, bool) override {}
    void soundOutputChanged() override {}
    void languageChanged() override {}
    int languageAt(int) override { return 0; }
    void settingsChanged() override {}
    void playMenuVoice(int, int) override {}
    void tryRumble() override {}
    const Options& startValues() override { return start; }
    bool hasHelp() override { return false; }
    void openHelp(int) override {}
    const OptionsPage::Texts& hintTexts(int) override { return words; }
    bool hasManual() override { return false; }
};

// A font of `size` whose letters are half as wide as it is high.
Bytes fontFile(int size) {
    Bytes out;
    const auto u16 = [&](size_t v) { out.push_back(static_cast<uint8_t>(v & 0xff)), out.push_back(static_cast<uint8_t>(v >> 8)); };
    constexpr size_t kFirst = 0x21, kLast = 0x7e;
    u16(static_cast<size_t>(size)), u16(static_cast<size_t>(size + 2)), u16(16), u16(kLast - kFirst + 2);
    for (size_t glyph = 0; glyph < kLast - kFirst + 2; ++glyph) {
        out.push_back(0);
        out.push_back(static_cast<uint8_t>(glyph == 0 ? 0 : size / 2));
        out.push_back(0);
    }
    for (size_t c = 0; c < 0x10000; ++c) u16(c >= kFirst && c <= kLast ? c - kFirst + 1 : 0);
    return out;
}

struct Bench {
    Watch watch;
    FrameClock clock{watch};
    Host host;
    TaskList tasks;
    InputRules inputRules;
    Input input;
    Options options;
    Services services;
    Canvas canvas;
    Texture sheet;
    std::unique_ptr<FontStore> fonts;
    std::unique_ptr<ImageWorld> images;  // options pages have pictures
    std::unique_ptr<Task> page;
    std::vector<std::string> calls;

    explicit Bench(LucaGame game = LucaGame::Kanon, int width = 1280, int height = 720)
        : tasks(host, width, height), input(inputRules, width, height),
          canvas(width, height, game == LucaGame::Cartagra ? DrawRules::cartagra() : DrawRules::kanon()) {
        for (int i = 0; i < 100; ++i) watch.at += 16.75, clock.step();
        services.game = game;
        services.clock = &clock;
        services.tasks = &tasks;
        services.input = &input;
        services.options = &options;
        services.canvas = &canvas;
        services.width = width;
        services.height = height;
        images = std::make_unique<ImageWorld>(services, imageRulesFor(game));
        page = std::make_unique<Task>(tasks);
        tasks.registerTask(*page, "Page");
        tasks.setCurrent(page.get());
        input.device = Device::Keys;
        options.snapPointer = 0;
        canvas.beginPass(nullptr);
    }

    void withFonts() {
        sheet.id = 7, sheet.width = 512, sheet.height = 512, sheet.format = kFormatAlpha;
        fonts = std::make_unique<FontStore>(services);
        TextFonts all;
        all.kern = fonts->fonts().kern;
        for (const int size : {21, 27}) {
            const Bytes file = fontFile(size);
            for (const TextFonts::List list : {TextFonts::kMain, TextFonts::kVertical, TextFonts::kChinese}) {
                TextFont font = TextFont::read(ByteSpan(file.data(), file.size()), size);
                font.sheet = &sheet;
                font.vertical = list == TextFonts::kVertical;
                all.add(list, std::move(font));
            }
        }
        fonts->use(std::move(all));
        services.fonts = fonts.get();
    }

    // What has been drawn since the last call.
    Bytes drawn() {
        canvas.endPass();
        Bytes out;
        for (const DrawPass& pass : canvas.takePasses()) out.insert(out.end(), pass.vertices.begin(), pass.vertices.end());
        canvas.beginPass(nullptr);
        return out;
    }

    std::string taken() {
        std::string all;
        for (const std::string& call : std::exchange(calls, {})) all += (all.empty() ? "" : " ") + call;
        return all;
    }
};

ItemSelect::Item& addItem(ItemSelect::Page& page, float x, float y, float w, float h) {
    ItemSelect::Item& item = page.items.emplace_back();
    item.page = &page;
    item.index = page.count++;
    item.placeX.put(x), item.placeY.put(y);
    item.width = w, item.height = h;
    item.alpha.put(255);
    return item;
}

void aPagesBox() {
    Bench b;
    ItemSelect list(b.services);
    ItemSelect::Page& page = list.addPage();
    page.width = 7, page.height = 8;
    page.layout.x = 3, page.layout.y = 4;
    const ItemSelect::Box none = page.bounds();
    CHECK(none.x == 0 && none.y == 0 && none.w == 0 && none.h == 0);
    page.fitToItems();
    CHECK(page.width == 7 && page.height == 8 && page.layout.x == 3);

    ItemSelect::Item& one = addItem(page, 10, 20, 100, 50);              // 13, 24 to 113, 74
    ItemSelect::Item& other = addItem(page, 200.75f, 5.5f, 30.5f, 20);  // 203, 9 to 233.5, 29
    const ItemSelect::Box box = page.bounds();
    CHECK(box.x == 13 && box.y == 9 && box.w == 220 && box.h == 65);
    page.fitWidth();
    CHECK(page.width == 220 && page.height == 8);

    page.fitToItems();
    CHECK(page.width == 220 && page.height == 65);
    CHECK(page.layout.x == 13 && page.layout.y == 9);
    CHECK_EQ(one.placeX.held, 0.0f);
    CHECK_EQ(one.placeY.held, 15.0f);
    CHECK_EQ(other.placeX.held, 190.75f);  // what was cut off counts here
    CHECK_EQ(other.placeY.held, 0.5f);

    // An item on its way counts where it is going.
    one.placeX.glide(500.0f, 10);
    CHECK_EQ(page.bounds().w, 410);  // 13 + 190 to 13 + 600
}

void glowing() {
    Bench b;
    ItemSelect list(b.services);
    list.addPage(), list.addPage();
    const double now = b.clock.counter();
    ItemSelect::Cursor cursor;
    const auto at = [&](double since, float period = std::numeric_limits<float>::quiet_NaN()) {
        cursor.since = since;
        return list.glow(cursor, period);
    };
    // cos(pi * t / 40) * 127 + 128
    CHECK_EQ(at(now), 255);
    CHECK_EQ(at(now - 10), 217);
    CHECK_EQ(at(now - 40), 1);
    CHECK_EQ(at(now - 80), 255);
    CHECK_EQ(at(now + 5), 255);  // not begun yet
    CHECK_EQ(at(now - 30, 30.0f), 1);
    CHECK_EQ(at(now - 30, 0.0f), 255);
    // A cursor that has just come begins at its darkest.
    cursor.fresh = true;
    CHECK_EQ(at(now), 1);
    CHECK(cursor.since == now - 40);
    cursor.fresh = false;
    // After a decision: four frames strong, four half.
    cursor.waits = 13.0f;
    CHECK_EQ(at(now), 255);
    cursor.waits = 11.5f;
    CHECK_EQ(at(now), 128);
    cursor.waits = 0.0f;
    cursor.hidden = true;
    CHECK_EQ(at(now), 0);
    cursor.hidden = false;

    // Only the page that is shown glows, or the one whose mark is held.
    cursor.page = list.pages[1].get();
    CHECK_EQ(at(now), 0);
    CHECK(cursor.since == now - 40);
    list.pressedMark = 1;
    CHECK_EQ(at(now), 255);
    list.pressedMark = kUnset;
    list.page = 1;
    cursor.page->glowPeriod = 20.0f;
    CHECK_EQ(at(now - 20), 1);
    CHECK_EQ(at(now - 30, 30.0f), 1);  // what is asked for goes before the page's own
}

void whichPage() {
    Bench b;
    ItemSelect list(b.services);
    for (int i = 0; i < 3; ++i) list.addPage();
    CHECK(!list.showPage(3) && !list.showPage(-1));
    list.last.page = 1;
    CHECK(list.showPage(2));
    CHECK_EQ(list.page, 2);
    CHECK_EQ(list.slideX.held, 2560);
    CHECK_EQ(list.last.page, -1);
    list.pageWidth = 500;
    CHECK(list.showPage(1));
    CHECK_EQ(list.slideX.held, 500);
    list.pagesBelow = 1;
    CHECK(list.showPage(2));
    CHECK_EQ(list.slideX.held, 500);
    CHECK_EQ(list.slideY.held, 1440);
}

using Where = ItemSelect::Where;

void whereItStands() {
    Bench b;
    ItemSelect list(b.services);
    CHECK(list.where(0) == Where{});
    ItemSelect::Page& first = list.addPage();
    ItemSelect::Page& second = list.addPage();
    for (int i = 0; i < 4; ++i) addItem(first, 0, 0, 10, 10), addItem(second, 0, 0, 10, 10);
    first.cursor.item = 2;
    first.scrollX.put(12.0f), first.scrollY.put(33.9f);
    second.cursor.item = 3;
    second.scrollY.put(8.0f);
    CHECK(list.where(-1) == (Where{0, 2, 12, 33, 0}));
    CHECK(list.where(1) == (Where{1, 2, 0, 8, 0}));  // the item is the shown page's, whichever was asked for
    first.cursor.item = ~2;
    CHECK_EQ(list.where(0).item, -1);

    list.last.item = 5;
    CHECK(list.goTo({1, 1, -5, 40, 0}));
    CHECK_EQ(list.page, 1);
    CHECK_EQ(second.cursor.item, 1);
    CHECK_EQ(second.scrollX.held, 0.0f);
    CHECK_EQ(second.scrollY.held, 40.0f);
    CHECK_EQ(list.last.item, -1);
    CHECK(list.goTo({0, 4, 1, 1, 0}));  // no such item: the page is shown as it was
    CHECK(first.cursor.item == ~2 && first.scrollY.held == 33.9f);
    CHECK(!list.goTo({2, 0, 0, 0, 0}));

    std::vector<Where> places;
    first.cursor.item = 0;
    list.saveWhere(places);
    CHECK_EQ(places.size(), 2u);
    CHECK(places[0] == (Where{0, 0, 12, 33, 0}) && places[1] == (Where{1, 1, 0, 40, 0}));
    first.cursor.item = second.cursor.item = 3;
    CHECK(list.restoreWhere(places));
    CHECK(places.empty());
    CHECK(first.cursor.item == 0 && second.cursor.item == 1);
    CHECK_EQ(first.scrollY.held, 33.0f);
    places.resize(3);
    CHECK(!list.restoreWhere(places));
    CHECK(places.empty());
    // With a mouse that alone chooses, nothing is chosen.
    list.saveWhere(places);
    list.hoverOnly = 1;
    b.input.device = Device::Mouse;
    CHECK(list.restoreWhere(places));
    CHECK(first.cursor.item == -1 && second.cursor.item == -1);
}

void optionsPages() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria}) {
        Bench b(game);
        OptionsHost host;
        OptionsLayout layout;
        layout.place(1280, 720);
        ItemSelect list(b.services);
        CHECK(luca_tests::throws([&] { list.addOptionsPage({u"a", u"b", u"c"}); }));
        list.makeOptionsPage = [&] { return std::make_unique<OptionsPage>(b.services, host, layout); };
        list.addPage();
        OptionsPage& options = list.addOptionsPage({u"a", u"b", u"c"});
        ItemSelect::Page& page = *list.pages[1];
        CHECK(page.options == &options && options.name[1] == u"b");
        const OptionsLayout& view = options.layout;
        CHECK(page.x == view.viewLeft && page.y == view.viewTop && page.width == view.viewWidth && page.height == view.viewHeight);
        CHECK(page.width > 0 && page.height > 0);

        for (int i = 0; i < 5; ++i) options.addRow();
        options.selected = 3, options.lastSelected = -1;
        options.scroll.put(20.0f);
        CHECK_EQ(list.where(1).item, game == LucaGame::Lunaria ? 3 : -1);
        CHECK_EQ(list.where(1).options, 5);
        CHECK_EQ(list.where(1).scrollY, 20);
        CHECK(list.goTo({1, 2, 0, 60, 5}));
        CHECK(options.selected == 2 && options.lastSelected == 2 && options.scroll.value() == 60.0f);
        CHECK(list.goTo({1, 2, 0, 60, 4}));  // it had another number of rows then
        CHECK(options.selected == 0 && options.lastSelected == 0 && options.scroll.value() == 0.0f);

        list.clearPages();
        CHECK(list.pages.empty() && list.optionsPages.empty());
        CHECK_EQ(list.pageCount(), 0);
    }
}

// The calls of draw() in their order.
void orderOfCalls() {
    Bench b;
    ItemSelect list(b.services);
    ItemSelect::Page& first = list.addPage();
    ItemSelect::Page& second = list.addPage();
    const auto note = [&](std::string what) { b.calls.push_back(std::move(what)); };
    list.beforeDraw = [&](ItemSelect&) { note("begin"); };
    list.afterDraw = [&](ItemSelect&) { note("end"); };
    for (ItemSelect::Page* page : {&first, &second}) {
        const std::string name = std::to_string(page->index);
        page->width = 640, page->height = 360;
        page->beforeDraw = [&note, name](ItemSelect::Page&) { note(name + "<"); };
        page->afterDraw = [&note, name](ItemSelect::Page&) { note(name + ">"); };
        for (int i = 0; i < 4; ++i) addItem(*page, float(200 * i), 0, 100, 50);
    }
    list.drawItem = [&](ItemSelect::Item& item, ItemSelect::Cursor&) { note("list" + std::to_string(item.index)); };
    second.drawItem = [&](ItemSelect::Item& item, ItemSelect::Cursor&) { note("page" + std::to_string(item.index)); };
    second.items[1].draw = [&](ItemSelect::Item&, ItemSelect::Cursor&) { note("own1"); };
    first.items[0].reserved2a4 = 1;  // comes last
    first.items[2].hidden = true;
    list.marks.draw = [&](int, int, int, int, int, int, float, int) { note("marks"); };
    list.marks.from = 100, list.marks.to = 1000, list.marks.widest = 156;
    for (int i = 0; i < 2; ++i) {
        list.turnButtons[size_t(i)].index = i;
        list.turnButtons[size_t(i)].draw = [&note, i](ItemSelect::Item&, ItemSelect::Cursor&) { note("turn" + std::to_string(i)); };
        ItemSelect::Item& button = list.pageButtons[0].emplace_back();
        button.index = i;
        button.draw = [&note, i](ItemSelect::Item&, ItemSelect::Cursor&) { note("button" + std::to_string(i)); };
    }

    list.draw(200);
    CHECK_EQ(b.taken(), "");  // not before the list has been entered
    list.entered = true;
    first.cursor.fresh = true;
    list.mouseCounts = true;  // for one frame: drawing ends it
    list.draw(200);
    CHECK(!list.mouseCounts);
    CHECK_EQ(b.taken(), "begin 0< list1 list3 list0 0> end turn1 button0 button1 marks");
    CHECK(first.drawnAlpha == 200 && !first.cursor.fresh);
    // While the pages slide both are seen, and the callbacks of both come before any item.
    list.slideX.put(640);
    list.draw(255);
    CHECK_EQ(b.taken(), "begin 0< 1< list1 list3 list0 page0 own1 page2 page3 0> 1> end turn1 button0 button1 marks");
    // A page that cuts leaves out what is outside of it; an item that touches its edge from the left or from above counts.
    list.slideX.put(1280);
    list.page = 1;
    second.cut = true;
    second.areaX = 200, second.areaW = 300;
    second.items[0].width = 200;
    list.wraps = true;
    list.draw(255);
    CHECK_EQ(b.taken(), "begin 1< page0 own1 page2 1> end turn0 turn1 button0 button1 marks");
    // (An area further to the right than it is wide shows no items: the exe compares its place with its own width.)
    second.areaX = 300;
    list.draw(255);
    CHECK_EQ(b.taken(), "begin 1< 1> end turn0 turn1 button0 button1 marks");
}

struct BarCall {
    int x = 0, y = 0, w = 0, h = 0, length = 0;
    float at = 0.0f;
    int calls = 0;
};

void scrollBars() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
        Bench b(game);
        ItemSelect list(b.services);
        ItemSelect::Page& page = list.addPage();
        list.entered = true;
        list.drawItem = [](ItemSelect::Item&, ItemSelect::Cursor&) {};
        page.width = 400, page.height = 300;
        page.layout.x = 100, page.layout.y = 50;
        addItem(page, 0, 0, 100, 50).inInner = true;
        addItem(page, 700, 500, 100, 100).inInner = true;  // 800 wide, 600 high
        BarCall right, below;
        const auto into = [](BarCall& call) {
            return [&call](ItemSelect::Page&, int x, int y, int w, int h, float at, int length) { call = {x, y, w, h, length, at, call.calls + 1}; };
        };
        page.drawBarY = into(right), page.drawBarX = into(below);
        list.draw(255);
        CHECK(right.calls == 0 && below.calls == 0);  // it doesn't scroll

        page.barY = {300.0f, 8, 0, 10, 20, 0x20, 20};
        page.scrollY.put(150.0f);
        list.draw(255);
        // 270 of 300 pixels are the groove, half of it the thumb; it is half the way down.
        CHECK(right.x == 508 && right.y == 60 && right.w == 20 && right.h == 270 && right.length == 135);
        CHECK_EQ(right.at, 127.5f);
        CHECK(page.barTouch.x == 492 && page.barTouch.y == 60 && page.barTouch.w == 70 && page.barTouch.h == 270);
        CHECK(page.thumb.x == 508 && page.thumb.y == 127 && page.thumb.w == 70 && page.thumb.h == 135);

        page.barY.reach = 0.0f;
        page.barX = {400.0f, 0, 8, 0, 0, 0x20, 20};
        page.scrollX.put(200.0f);
        list.draw(255);
        CHECK(below.x == 100 && below.y == 358 && below.w == 400 && below.h == 20 && below.length == 200);
        CHECK_EQ(below.at, 200.0f);
        CHECK(page.barTouch.x == 100 && page.barTouch.y == 342 && page.barTouch.w == 400 && page.barTouch.h == 70);
        // Where the finger finds the thumb: the page's left side counts twice, but not in CARTAGRA.exe.
        CHECK_EQ(page.thumb.x, game == LucaGame::Cartagra ? 200 : 300);

        // The last item decides, in CARTAGRA.exe the farthest one that is seen; a bar for less than the page isn't drawn there.
        addItem(page, 100, 0, 300, 50).inInner = true;
        page.scrollX.put(0.0f);
        list.draw(255);
        CHECK_EQ(below.calls, 2);
        CHECK_EQ(below.length, game == LucaGame::Cartagra ? 200 : 400);
        page.items[1].hidden = true;
        list.draw(255);
        CHECK_EQ(below.calls, game == LucaGame::Cartagra ? 2 : 3);
        CHECK_EQ(page.barTouch.w, game == LucaGame::Cartagra ? 0 : 400);
        // The shortest thumb.
        page.items[1].hidden = false;
        page.items[1].placeX.put(40000.0f), page.items[2].placeX.put(40000.0f);
        list.draw(255);
        CHECK_EQ(below.length, 20);
    }
}

void theMarks() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria}) {
        Bench b(game);
        ItemSelect list(b.services);
        // Only some games go by the gap and the width that are asked for.
        const bool own = game == LucaGame::Kanon;
        list.setMarks(nullptr, nullptr, 600, 30, {}, 20, 200);
        CHECK_EQ(list.marks.gap, own ? 12 : 20);
        CHECK_EQ(list.marks.widest, own ? 156 : 200);
        CHECK(list.marks.from == (own ? 12 : 20) && list.marks.to == (own ? -12 : -20));
        CHECK(list.marks.y == 600 && list.marks.height == 30 && list.marks.changed == 1 && list.marks.pressed == -1);
        CHECK(list.linked());
        list.marks.changed = 0;
        list.setMarks(nullptr, nullptr, 650, 30, {}, 20, 200);
        CHECK_EQ(list.marks.changed, 0);  // the height above the ground alone is no change
        list.setMarks(nullptr, nullptr, 650, 31, {}, 20, 200);
        CHECK_EQ(list.marks.changed, 1);
    }

    Bench b;
    ItemSelect list(b.services);
    for (int i = 0; i < 3; ++i) list.addPage();
    list.entered = true;
    std::vector<int> got;
    float at = 0.0f;
    list.marks.draw = [&](int current, int count, int x, int y, int w, int h, float light, int one) { got = {current, count, x, y, w, h, one}, at = light; };
    list.marks.y = 600, list.marks.height = 30, list.marks.widest = 156, list.marks.changed = 1;
    list.marks.from = 100, list.marks.to = 1000;
    list.page = 1;
    list.draw(255);
    // Three of 156 in the middle of the screen: 406 to 874.
    CHECK(got == (std::vector<int>{1, 3, 406, 600, 468, 30, 156}));
    CHECK_EQ(at, 562.0f);
    CHECK_EQ(list.marks.width, 468);
    CHECK_EQ(list.marks.at, 562);
    CHECK_EQ(list.marks.changed, 0);
    CHECK_EQ(list.marks.touch.count(), 3);
    const TouchAreas::Box box = list.marks.touch.boxOf(2);
    CHECK(box.x == 718.0f && box.y == 600.0f && box.width == 156.0f && box.height == 30.0f);

    // While a mark is pressed the light one goes with the pages, up to the end of the row.
    list.marks.pressed = 0;
    list.slideX.put(640);
    list.draw(255);
    CHECK(got[0] == 1 && at == 484.0f);
    list.slideX.put(3000);
    list.draw(255);
    CHECK(got[0] == 2 && at == 718.0f);
    list.marks.held = true;  // moved by a key: it stays with its page
    list.draw(255);
    CHECK(got[0] == 1 && at == 562.0f);
    list.marks.pressed = -1;
    list.target = 2;
    list.draw(255);
    CHECK(got[0] == 2 && at == 718.0f);
    list.target = kUnset;

    // No room in the middle: in the middle of the room there is.
    list.marks.to = 800;
    list.draw(255);
    CHECK(got == (std::vector<int>{1, 3, 216, 600, 468, 30, 156}));
    // No room for so wide ones: they share it, rounded up.
    list.marks.to = 400;
    list.draw(255);
    CHECK(got == (std::vector<int>{1, 3, 100, 600, 300, 30, 100}));
    CHECK_EQ(at, 200.0f);
    list.marks.to = 401;
    list.draw(255);
    CHECK_EQ(got[6], 101);
}

void theMouseFollows() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria}) {
        Bench b(game);
        ItemSelect list(b.services);
        ItemSelect::Page& page = list.addPage();
        ItemSelect::Item& item = addItem(page, 0, 0, 100, 50);
        item.x = 30.0f, item.y = 40.0f;
        item.seenX = 300.5f, item.seenY = 1000.0f;
        const auto wish = [&] {
            const auto place = b.input.takeCursorWish();
            return place ? *place : Point{-1, -1};
        };
        CHECK(!page.putMouseOnCursor(false));  // the player doesn't want it
        CHECK(list.mouseMoved);
        list.mouseMoved = false;
        b.input.pointers.isMouse = false;
        CHECK(!page.putMouseOnCursor(true));  // there is none
        CHECK(list.mouseMoved);
        CHECK(wish().x == -1.0f);

        // To its middle: where it stood when nothing moved any more, or in some games where it is now.
        b.input.pointers.isMouse = true;
        CHECK(page.putMouseOnCursor(true));
        const bool now = game == LucaGame::Lunaria;
        Point to = wish();
        CHECK(to.x == (now ? 80.0f : 350.0f) && to.y == (now ? 65.0f : 305.0f));  // (1025 is below the screen: 305)
        page.cursor.item = ~0;  // on none now, but it was there
        page.mouseX = 7.0f;
        CHECK(page.putMouseOnCursor(true));
        CHECK_EQ(wish().x, now ? 37.0f : 307.0f);
        page.cursor.item = 1;
        CHECK(!page.putMouseOnCursor(true));
    }
    // An item that has moved since: CARTAGRA.exe's page of saves places the page first (0x14029cf60), and the mouse goes to where the
    // item is; without that it goes to where the item was.
    Bench b(LucaGame::Cartagra);
    b.input.pointers.isMouse = true;
    ItemSelect list(b.services);
    ItemSelect::Page& page = list.addPage();
    ItemSelect::Item& item = addItem(page, 0, 0, 100, 50);
    const auto wish = [&] {
        CHECK(page.putMouseOnCursor(true));
        const auto place = b.input.takeCursorWish();
        return place ? *place : Point{-1, -1};
    };
    page.place(true);
    const float before = wish().x;
    item.placeX.put(200.0f);
    CHECK_EQ(wish().x, before);
    page.place(true);
    CHECK_EQ(wish().x, before + 200.0f);
}

void captions() {
    Bench b;
    b.withFonts();
    ItemSelect list(b.services);
    ItemSelect::Page& page = list.addPage();
    ItemSelect::Item& item = addItem(page, 0, 0, 300, 60);
    item.x = 100.0f, item.y = 200.0f;
    ItemSelect::Caption& caption = item.caption;
    caption.text[0] = u"nnnn";
    caption.size = {21, 27, 21};
    caption.colour = 0xff102030;
    b.drawn();

    // Four letters of 10 pixels in the middle of 300 by 60; from 15 on a size stands one pixel lower.
    ItemSelect::Box box = list.captionBox(item);
    CHECK(box.x == 130 && box.y == 20 && box.w == 40 && box.h == 21);
    caption.alignX = 2, caption.alignY = 2;
    caption.left = 5, caption.top = 7, caption.shiftX = 2;
    box = list.captionBox(item);
    CHECK(box.x == 7 && box.y == 8);

    // The whole text goes through the engine's layout.
    const auto laidOut = [&](int x, int y, int width, bool centred, int alpha) {
        Text text(b.services);
        text.create(width, 2, 200, 0);
        text.baseSize = 21;
        text.baseColour = 0xff102030;
        text.centred = centred;
        text.setRawText(u"nnnn", -1);
        text.x = x, text.y = y;
        text.draw(alpha);
        return b.drawn();
    };
    list.drawCaption(item, caption);
    Bytes got = b.drawn();
    CHECK(!got.empty());
    CHECK(got == laidOut(107, 208, 293, false, 255));
    // Its alpha is the item's, the colour's and the page's.
    item.alpha.put(128);
    page.drawnAlpha = 100;
    caption.colour = 0x80102030;
    list.drawCaption(item, caption);
    got = b.drawn();
    CHECK(got == laidOut(107, 208, 293, false, 128 * 128 / 255 * 100 / 255));

    // Too long for its item: a plain string, narrower, with only the page's alpha.
    const auto plain = [&](float x, float y, float width, uint32_t colour) {
        StringLook look = StringLook::plain(width, 21, colour);
        b.fonts->draw(*b.fonts->find(21), x, y, look, u"nnnn");
        return b.drawn();
    };
    caption = {};
    caption.text[0] = u"nnnn";
    caption.size = {21, 27, 21};
    caption.colour = 0x80102030;
    item.width = 30;
    list.drawCaption(item, caption);
    got = b.drawn();
    CHECK(!got.empty());
    CHECK(got == plain(100, 220, 15.75f, (0x80 * 100 / 255) << 24 | 0x102030));  // 30 * 21 / 40 wide; 201 + (60 - 21) / 2
    box = list.captionBox(item);
    CHECK(box.x == -5 && box.w == 40 && box.h == 21);  // (the box is as wide as the string would be)
}

void whoseSizeATextHas() {
    // The game is in English, the text is there in Japanese only: Kanon.exe takes the English size for it.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria}) {
        Bench b(game);
        b.withFonts();
        b.services.language = static_cast<Language>(1);
        ItemSelect list(b.services);
        ItemSelect::Item& item = addItem(list.addPage(), 0, 0, 1000, 60);
        item.caption.text[0] = u"nnnn";
        item.caption.size = {21, 27, 21};
        b.drawn();
        list.drawCaption(item, item.caption);
        const Bytes got = b.drawn();
        Text text(b.services);
        text.create(1000, 2, 200, 0);
        text.language = 0;
        text.baseSize = game == LucaGame::Kanon ? 27 : 21;
        text.centred = true;
        text.setRawText(u"nnnn", -1);
        text.y = 1 + (60 - (text.textHeight() - 2)) / 2;
        text.draw(255);
        CHECK(!got.empty() && got == b.drawn());
    }
}

}  // namespace

namespace luca_tests {

void itemSelectDrawTests() {
    aPagesBox();
    glowing();
    whichPage();
    whereItStands();
    optionsPages();
    orderOfCalls();
    scrollBars();
    theMarks();
    theMouseFollows();
    captions();
    whoseSizeATextHas();
}

}  // namespace luca_tests
