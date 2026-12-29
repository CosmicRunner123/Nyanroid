// A page of settings rows (options_page.hpp) on made-up rows. The numbers follow from Kanon.exe 0x14003eaf0, 0x14003f4f0 and
// 0x14004b430 and from what the other exes do differently; the step was also run against the exes' own on random pages, see
// private/docs/luca-trace/options-page.md.

#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/sound_player.hpp"

#include "check.hpp"

using namespace nyan::luca;

namespace {

struct TestHost : OptionsPage::Host {
    bool yes = false;
    int asked = 0, saved = 0, voice = 0, languages = 0;
    Options start;
    bool askForDefaults() override { return ++asked, yes; }
    bool asks() override { return false; }
    void changeFonts(bool, bool) override {}
    void soundOutputChanged() override {}
    void languageChanged() override { ++languages; }
    int languageAt(int index) override { return index == 0 ? 0 : 2; }
    void settingsChanged() override { ++saved; }
    void playMenuVoice(int event, int) override { voice = event; }
    void tryRumble() override {}
    const Options& startValues() override { return start; }
    bool hasHelp() override { return false; }
    void openHelp(int) override {}
    OptionsPage::Texts words{u"a", u"b", u"c"};
    bool manual = false;
    const OptionsPage::Texts& hintTexts(int) override { return words; }
    bool hasManual() override { return manual; }
};

// A page with rows of 80 pixels, 4 between them, the first one at y 57. The rows' window is 635 high and begins at x 198.
struct Page {
    Input input{InputRules::kanon(), 1280, 720};
    Options options;
    Services services;
    OptionsLayout layout;
    TestHost host;
    std::unique_ptr<ImageWorld> world;  // a page has pictures
    std::unique_ptr<OptionsPage> page;

    explicit Page(int rows, LucaGame game = LucaGame::Kanon) {
        services.input = &input;
        services.options = &options;
        services.game = game;
        services.motion.time = 1000.0;
        layout.place(1280, 720);
        world = std::make_unique<ImageWorld>(services, imageRulesFor(game));
        page = std::make_unique<OptionsPage>(services, host, layout);
        for (int i = 0; i < rows; ++i) {
            OptionsPage::Row& row = page->addRow();
            row.kind = OptionsPage::Kind::Slider;
            row.y = layout.viewTop + i * (layout.rowHeight + layout.rowGap);
            row.height = layout.rowHeight;
            row.places = 5;
            row.step = 2;
            row.lowest = 1;
            row.span = 8;
            row.value = &row.own;
            row.own = row.before = 5;
            // The places are beside the name: 482 to 1082, 120 each.
            for (TouchAreas& areas : row.areas)
                for (int p = 0; p < 5; ++p) areas.add(p, {482.0f + 120.0f * float(p), float(row.y), 120.0f, 80.0f});
        }
    }
    OptionsPage* operator->() { return page.get(); }
    OptionsPage& operator*() { return *page; }

    void frame() {
        services.motion.time += 1.0;
        services.motion.now += 16.0;
        page->prepareDraw();
        page->step();
    }
    void press(Key key) {
        input.device = Device::Keys;
        input.keys.used = 0;
        input.keys.pressed = input.keys.repeated = input.keys.held = bit(key);
        frame();
        input.keys.pressed = input.keys.repeated = input.keys.held = 0;
    }
    void mouse(float x, float y) {
        input.device = Device::Mouse;
        input.pointers.isMouse = true;
        input.mouse.x = x;
        input.mouse.y = y;
        frame();
    }
    int value(int row) { return *page->row(row).value; }
};

void layoutTests() {
    OptionsLayout l;
    l.place(1280, 720);
    CHECK_EQ(l.viewLeft, 198);
    CHECK_EQ(l.viewWidth, 884);
    CHECK_EQ(l.viewTop, 57);
    CHECK_EQ(l.viewHeight, 635);
    // Without a place for the first row: as many whole rows as fit, less one, from the bottom up.
    OptionsLayout free;
    free.top = 0;
    free.place(1280, 720);
    CHECK_EQ(free.viewHeight, 584);
    CHECK_EQ(free.viewTop, 108);
    CHECK_EQ(free.top, 108);
    // The margin counts twice for the outer size.
    OptionsLayout wide;
    wide.marginX = 16;
    wide.marginY = 12;
    wide.givenHeight = 500;
    wide.place(1280, 720);
    CHECK_EQ(wide.viewHeight, 500);
    CHECK_EQ(wide.outerHeight, 524);
    CHECK_EQ(wide.outerWidth, 916);
}

void keyTests() {
    Page p(3);
    p.press(Key::Down);
    CHECK_EQ(p->selected, 1);
    CHECK_EQ(p->lastSelected, 1);
    p->row(2).hidden = [] { return true; };
    p.press(Key::Down);  // past the hidden one, from the last to the first
    CHECK_EQ(p->selected, 0);
    p.press(Key::Up);
    CHECK_EQ(p->selected, 1);

    // A slider goes by its step and stops at its ends.
    p.press(Key::Right);
    CHECK_EQ(p.value(1), 7);
    p.press(Key::Right);
    p.press(Key::Right);
    CHECK_EQ(p.value(1), 9);
    CHECK(p.host.saved > 0);
    p->row(1).reversed = true;
    p.press(Key::Right);
    CHECK_EQ(p.value(1), 7);

    // Choices go round, past those that can't be chosen.
    OptionsPage::Row& row = p->row(0);
    row.kind = OptionsPage::Kind::Choices;
    row.step = 1;
    row.lowest = 0;
    row.places = 3;
    row.span = 2;
    row.choices = {{u"a", u"a", u""}, {u"", u"", u""}, {u"c", u"c", u""}};
    row.usable.fill(true);
    row.own = 0;
    p.press(Key::Up);
    CHECK_EQ(p->selected, 0);
    p.press(Key::Right);
    CHECK_EQ(p.value(0), 2);
    p.press(Key::Right);
    CHECK_EQ(p.value(0), 0);
    row.fixed = true;
    p.press(Key::Right);
    CHECK_EQ(p.value(0), 0);

    int acted = -1;
    row.onAction = [&](OptionsPage::Row& r) { acted = r.index; };
    p->hints.add(OptionsPage::kRowAction, 0, u"x");
    p.press(Key::Decide);
    CHECK_EQ(acted, 0);
}

void mouseTests() {
    Page p(3);
    p.frame();
    p.mouse(300.0f, 57.0f + 84.0f * 2 + 10.0f);
    CHECK_EQ(p->selected, 2);
    p.mouse(700.0f, 57.0f + 84.0f + 10.0f);  // on the places
    CHECK_EQ(p->selected, 1);
    p.mouse(300.0f, 700.0f);
    CHECK_EQ(p->selected, 1);

    Page lunaria(3, LucaGame::Lunaria);
    lunaria.frame();
    lunaria.mouse(300.0f, 57.0f + 84.0f * 2 + 10.0f);
    CHECK_EQ(lunaria->selected, 2);
    lunaria.mouse(300.0f, 700.0f);
    CHECK_EQ(lunaria->selected, -1);
    // The next key starts from the top.
    lunaria.press(Key::Down);
    CHECK_EQ(lunaria->selected, 1);
}

struct NoSounds final : SoundFiles, SoundOutput {
    std::optional<SoundFile> find(const std::vector<SoundArchive>&, int) override { return std::nullopt; }
    bool load(const SoundFile&, int) override { return true; }
    int start(const SoundFile&, int, bool) override { return 0; }
    bool running(int) override { return false; }
    bool ended(int) override { return true; }
    OggTags tags(int) override { return {}; }
    void setLevel(int, float, float) override {}
    void stop(int) override {}
};

// AIR.exe 0x14003f990, CARTAGRA.exe 0x1400494e0: rows that move under a mouse at rest are selected without a sound, unless the
// list has turned a page (0x140238040, 0x14029a670). Kanon.exe 0x14003f4f0 and LUNARiA.exe 0x140040890 don't ask.
void stillMouseTests() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria, LucaGame::Air, LucaGame::Cartagra}) {
        const bool quiet = game == LucaGame::Air || game == LucaGame::Cartagra;
        NoSounds files;
        SoundPlayer player{files, files, {}};
        int sounds = 0;
        player.missing = [&](int) { ++sounds; };
        Page p(12, game);
        p.services.sound = &player;
        const auto mouse = [&](float y, bool moved) {
            p.input.mouse.previous = {p.input.mouse.x, p.input.mouse.y};
            p.input.mouse.moved = moved;
            p.mouse(300.0f, y);
        };
        p.frame();
        mouse(57.0f + 84.0f + 10.0f, true);
        CHECK_EQ(p->selected, 1);
        CHECK_EQ(sounds, 1);
        p->scroll.put(84.0f);
        mouse(57.0f + 84.0f + 10.0f, false);
        CHECK_EQ(p->selected, 2);
        CHECK_EQ(sounds, quiet ? 1 : 2);
        mouse(57.0f + 84.0f * 2 + 10.0f, true);
        CHECK_EQ(p->selected, 3);
        CHECK_EQ(sounds, quiet ? 2 : 3);
    }
}

void scrollTests() {
    // Twelve rows end at 57 + 11 * 84 + 80 = 1061: 369 below the window's end at 692.
    Page p(12);
    p->lastSelected = 11;
    p.frame();
    CHECK_EQ(p->selected, 11);
    // 0x14004b430: the bottom of the last row and its gap come to the end of the window.
    CHECK_EQ(p->scroll.held, 373.0f);

    // A flick: 1 pixel less in each frame, whatever time it takes.
    const auto roll = [](LucaGame game, double units) {
        Page q(12, game);
        q.frame();
        q.services.motion.step = units;
        Pointer& finger = q.input.pointers[0];
        finger.down = finger.steady = true;
        finger.position = {300.0f, 400.0f};
        finger.start = {300.0f, 410.0f};
        finger.drag = {0.0f, -10.0f};
        finger.movement = finger.mean = {0.0f, -10.0f};
        q.frame();
        finger = {};
        const float before = q->scroll.held;
        q.frame();
        return q->scroll.held - before;
    };
    CHECK_EQ(roll(LucaGame::Kanon, 1.0), 10.0f);
    CHECK_EQ(roll(LucaGame::Kanon, 2.0), 10.0f);
    CHECK_EQ(roll(LucaGame::Cartagra, 2.0), 20.0f);
}

void defaultsTests() {
    Page p(2);
    p->hints.add(OptionsPage::kDefaults, 0, u"x");
    p->row(0).value = &p.options.systemVoice;
    p.options.systemVoice = 3;
    p.host.start.systemVoice = 4;
    p->row(0).before = 1;
    p->row(1).before = 9;
    p->row(1).own = 3;
    int told = 0;
    p->onDefaults = [&] { ++told; };
    // While no finger is down a row's value counts as kept in every frame: "no" changes nothing, "yes" brings the start
    // value where the row stands for a setting.
    p.press(Key::PadX);
    CHECK_EQ(p.host.asked, 1);
    CHECK_EQ(p.value(0), 3);
    CHECK_EQ(p.value(1), 3);
    CHECK_EQ(told, 0);
    p.host.yes = true;
    p.press(Key::PadX);
    CHECK_EQ(p.value(0), 4);
    CHECK_EQ(p.value(1), 3);
    CHECK_EQ(told, 1);
    // What a finger that is still down has changed goes back first (0x140044060), whatever the answer.
    p.host.yes = false;
    p->row(0).before = 1;
    p->row(1).before = 9;
    p.input.pointers[0].down = p.input.pointers[0].steady = true;
    p.press(Key::PadX);
    CHECK_EQ(p.value(0), 1);
    CHECK_EQ(p.value(1), 9);
    CHECK_EQ(told, 1);
}

void hintTests() {
    for (const bool manual : {false, true}) {
        Page p(1);
        p.host.manual = manual;
        p->addHint(OptionsPage::kDefaults);
        p->addHint(OptionsPage::kDecide);
        p->addHint(OptionsPage::kHelp);
        p->addHint(OptionsPage::kRowAction);  // its owner's own
        CHECK(p->hints.usable(OptionsPage::kDefaults) && p->hints.usable(OptionsPage::kDecide));
        CHECK(p->hints.has(OptionsPage::kHelp));
        CHECK_EQ(p->hints.usable(OptionsPage::kHelp), manual);
        CHECK(!p->hints.has(OptionsPage::kRowAction));
    }
}

void languageTests() {
    // The row holds the language itself, or in CARTAGRA.exe its place among the two the game has.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
        Page p(1, game);
        const bool index = game == LucaGame::Cartagra;
        p.options.language = p.options.languageIndex = 0;
        OptionsPage::Row& row = p->row(0);
        row.value = index ? &p.options.languageIndex : &p.options.language;
        row.step = 1;
        row.lowest = 0;
        row.places = 2;
        row.span = 1;
        p.frame();
        CHECK_EQ(p.host.languages, 0);
        p.press(Key::Right);
        CHECK_EQ(p.options.language, index ? 2 : 1);
        CHECK_EQ(p.host.languages, 1);
    }
}

}  // namespace

namespace luca_tests {

void optionsPageTests() {
    layoutTests();
    keyTests();
    mouseTests();
    stillMouseTests();
    scrollTests();
    defaultsTests();
    hintTests();
    languageTests();
}

}  // namespace luca_tests
