// planetarian_SnowGlobe.exe's title: a film before the first one, one column of entries, no music that changes. Every address
// here is planetarian_SnowGlobe.exe's.

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/chapter_select.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/music.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kGround = 60025, kOverGround = 60026;
constexpr int kEntries = 60031;  // the sheet
constexpr int kMusic = 100011;
constexpr int32_t kChaptersOpen = 12001;  // the script's variable: the choice of chapters is there, and the column begins higher

constexpr int kEntryX = 912, kEntryY = 248, kEntryYWithChapters = 188, kEntryStep = 60;
constexpr int16_t kEntryWidth = 280, kEntryHeight = 54;  // on the sheet: plain, under the cursor, its glow beside each other

constexpr double kBeforeFilm = 60.0;          // units: 0x1404b2fd0
constexpr uint64_t kFirstFilm = 0x1404ad6f8;  // its name
constexpr int kLeastOpening = 30;             // turns before an input ends it

class PlanetTitleLook final : public TitleLook {
public:
    using TitleLook::TitleLook;

    // 0x140330fe0.
    void listFiles(FileList& files) override {
        files.add(FileKind::Music, kMusic);
        for (const int id : {kGround, kOverGround, kEntries}) files.add(FileKind::Images, id);
    }

    int music() override { return kMusic; }

    // In 0x140332c80 (0x140332e6e): whenever the program or another way back has forgotten the cursor's place.
    void startMusic() override {
        if (!title_.pageBehind && title_.firstTime) showFilm();
        TitleLook::startMusic();
    }

    // 0x140335450. (Did the entries stand in a row, a dark strip would be drawn behind them.)
    void draw() override {
        title_.back.draw();
        if (title_.itemsShown && !title_.list.pages.empty()) title_.list.draw(255);
        title_.front.draw();  // nothing is ever put into it
    }

    void layOut() override;
    void appear(StartEffect& effect) override;

    // In 0x140332c80 (0x140334999).
    void leaveForScenario() override {
        Fader<int>& black = engine_.app().blackOver();
        black.put(255);
        black.rise(60);
        engine_.scriptSounds().stopMusic(58, false);
        for (;;) {
            black.look(engine_.motion, engine_.motionRules);
            if (!black.busy()) break;
            yield();
        }
    }

private:
    void showFilm();
    void drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
};

void PlanetTitleLook::showFilm() {
    const double since = engine_.clock->counter();
    while (engine_.clock->counter() - since < kBeforeFilm) yield();
    Movie& movie = engine_.movie();
    movie.play(engine_.exe->string(ExeImage::kHere | kFirstFilm));  // nothing in a fast run
    while (movie.startedWithParents()) yield();
    Screen& screen = engine_.screen();
    screen.showPicture(kBlack, 0);
    screen.forgetOldPicture();
    screen.keepOldPicture(true, false);
    yield();
}

// 0x140331070.
void PlanetTitleLook::layOut() {
    ItemSelect& list = title_.list;
    if (Image* ground = title_.back.open(kGround)) {
        title_.ground = title_.back.track(*ground);
        ground->show();
    }
    if (Image* over = title_.back.open(kOverGround)) over->show();
    const Image* sheet = title_.menuPictures.open(kEntries);

    const bool chapters = variable(kChaptersOpen) != 0;
    int y = chapters ? kEntryYWithChapters : kEntryY;
    ItemSelect::Page& page = list.addPage();
    // `voice`: a menu voice says what has been chosen. A row of the sheet belongs to each, whether it is there or not.
    const auto entry = [&](int row, Task* task, int value, int voice) -> ItemSelect::Item& {
        const auto cut = [row](int column) {
            return ItemCut{static_cast<int16_t>(column * kEntryWidth), static_cast<int16_t>(row * kEntryHeight), kEntryWidth, kEntryHeight};
        };
        ItemSelect::Item& item = add(page, sheet, {task, value, {}, kEntryX, y, cut(0), cut(1), cut(2)});
        item.soundAfter = voice;
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawEntry(one, cursor); };
        y += kEntryStep;
        return item;
    };
    entry(0, &engine_.script(), 0, 3).choice.text[0] = firstScript();
    if (chapters) entry(1, &engine_.chapterSelect(), 0, 3);
    entry(2, &engine_.saveLoad(), 1, 11);
    entry(3, &engine_.optionsMenu(), 0, 7);
    entry(4, &engine_.cgGallery(), 0, 0);
    entry(5, &engine_.music(), 0, 0);
    entry(6, &engine_.manual(), 1, 0);
    entry(7, &engine_.exit(), 0, 0);

    list.hoverOnly = 1;
    list.goTo(title_.place);
    list.enter();
}

// 0x140337010.
void PlanetTitleLook::drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const bool under = item.index == cursor.item;
    if ((under || item.touched) && title_.list.decided == ItemSelect::kNothing) {
        if (item.over) item.over->drawPlain(255);
        return;
    }
    if (item.normal) item.normal->drawPlain(255);
    if (!under) return;
    const int glow = title_.list.glow(cursor);
    if (item.pressed) item.pressed->drawPlain(glow);
}

// 0x140332490.
void PlanetTitleLook::appear(StartEffect& effect) {
    ImageList& pictures = effect.pictures;
    // It goes at once, whatever the one over it waits for.
    Image* veil = pictures.open(kBlack);
    if (veil) {
        veil->show();
        veil->fadeOut(60);
    }
    Image* cover = pictures.open(engine_.screen().coveringPicture() == kWhite ? kWhite : kBlack);
    if (cover) cover->show();
    colourFadesOff();
    effect.stage = 1;
    do yield();
    while (effect.stage == 1);
    if (cover) cover->fadeOut(60);
    Input& input = *engine_.input;
    for (int turns = 1; fading(veil); ++turns) {
        if (turns > kLeastOpening && (input.keys.isPressed(bit(Key::Decide) | bit(Key::Cancel)) || input.pointers.tapped())) {
            input.keys.use(input.keys.held);
            input.pointers.use();
            break;
        }
        yield();
    }
    pictures.unlink();
    effect.done = true;
}

}  // namespace

std::unique_ptr<TitleLook> planetTitleLook(TitleMenu& title) { return std::make_unique<PlanetTitleLook>(title); }

}  // namespace nyan::luca
