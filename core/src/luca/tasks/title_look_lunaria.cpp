// LUNARiA.exe's title: a picture that shrinks to its size while another one over it goes, the game's name, and the entries one
// after the other; two pages of them that make room for each other without moving. Every address here is LUNARiA.exe's.

#include <array>
#include <cmath>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/siglus_draw.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/chapter_select.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/manual.hpp"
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

// Pictures.
constexpr int kName = 60001;     // one for each language
constexpr int kGround = 60003;
constexpr int kFirstGround = 60004;  // over it, and goes
constexpr int kMessage = 60002;  // only read; nothing in the title draws it
constexpr int kEntries = 60048;  // the sheet
constexpr int kMusic = 100001;
constexpr int kQuietTrack = 100027;  // one of the tracks the player can choose

constexpr int kNameX = 514, kNameY = 69;
constexpr int kEntryX = 788, kEntryY = 372, kEntryStep = 92;
constexpr int kEntryWidth = 342, kEntryHeight = 90;
constexpr int kRows = 7;       // of the longer page
constexpr int kPageFade = 200;  // milliseconds in which a page goes, and the other one comes
constexpr int kMovieLeast = 30;  // turns: before that no input ends the opening
constexpr int kBackSound = 2;

class LunariaTitleLook : public TitleLook {
public:
    explicit LunariaTitleLook(TitleMenu& title) : TitleLook(title), rows_(engine_), opening_(engine_) {}

    // In 0x14031c390.
    void listFiles(FileList& files) override {
        files.add(FileKind::Music, kMusic);
        for (const int id : {kName, kMessage, kGround, kFirstGround, kEntries}) files.add(FileKind::Images, id);
    }

    void reset() override { rows_.clear(); }                // in 0x14031eab0
    void beforeFibers() override { rows_.step(false); }     // in 0x14031ec90

    // In 0x140321430.
    void draw() override {
        title_.back.draw();
        if (title_.itemsShown && !title_.list.pages.empty()) title_.list.draw(255);
        title_.front.draw();  // nothing is ever put into it
    }

    int music() override { return kMusic; }
    // 0x140322390: 3.5 dB louder.
    float volumeOf(int track) const override { return track == kQuietTrack ? std::pow(10.0f, 0.175f) : 1.0f; }

    void layOut() override;  // 0x14031c440
    void appear(StartEffect& effect) override;
    void effectStarts(StartEffect&) override {  // in 0x14031e320
        opening_.clear();
        hurry_ = false;
    }
    void stepEffect(StartEffect&) override { opening_.step(hurry_); }  // 0x14031ea60

    // In 0x14031ed30.
    void leaveForScenario() override {
        Fader<int>& black = engine_.app().blackOver();
        black.put(255);
        black.rise(60);
        engine_.sound->music().stop(58);
        for (;;) {
            black.look(engine_.motion, engine_.motionRules);
            if (!black.busy()) break;
            yield();
        }
    }

private:
    void openPictures();
    ItemSelect::Item& row(ItemSelect::Page& page, int number, int cutRow, Task* task, int value, int voice, int litHeight = kEntryHeight);
    void fadeRows(bool in);
    void turn(int by);
    bool goBack();
    bool somethingPressed() const;

    std::array<int, kRows> strength_{};  // +0x5e2c: of the entries
    SiglusDraw rows_;                    // +0xdf8
    SiglusDraw opening_;                 // StartEffect's +0x1220
    bool hurry_ = false;                 // StartEffect's +0x127d
    const Image* sheet_ = nullptr;       // +0x3a20
};

// The first part of 0x14031c440.
void LunariaTitleLook::openPictures() {
    const bool done = title_.startEffect().done;
    ImageList& back = title_.back;
    Image* ground = back.open(kGround);
    Image* first = back.open(kFirstGround);
    if (ground) title_.ground = back.track(*ground);
    if (!done) {
        for (Image* image : {ground, first})
            if (image) SiglusDraw::scaleBoth(*image, 1500);
        for (Image* image : {ground, first}) {
            if (!image) continue;
            opening_.addShrinkX(back, *image);
            opening_.addShrinkY(back, *image);
        }
        if (first) opening_.addAlpha(back, *first, 255, 0, 3000, 0, SiglusDraw::SlowEnd);
    } else {
        for (Image* image : {ground, first})
            if (image) SiglusDraw::scaleBoth(*image, 1000);
        if (first) first->setAlpha(0);
    }
    for (Image* image : {ground, first})
        if (image) image->show();

    for (int8_t language = 0; language < 3; ++language) {
        Image* name = back.open(kName);
        if (!name) continue;
        name->onlyLanguage = language;
        name->setPlace(kNameX, kNameY);
        if (done) {
            name->setAlpha(255);
        } else {
            name->setAlpha(0);
            opening_.addAlpha(back, *name, 0, 255, 1000, 3500, SiglusDraw::Linear);
        }
        name->show();
    }
    // (An empty picture follows, +0x3b78, that nothing is ever put into.)

    strength_.fill(done ? 255 : 0);
    if (!done) {
        for (int i = 0; i < kRows; ++i) {
            // 0x1403237c0: one after the other, each in a second.
            opening_.addCall(
                [this, i](const SiglusDraw::Event& event, int now, bool finish) {
                    const int start = static_cast<int>(event.start);
                    int alpha = 255;
                    if (now < start + 1000) alpha = now < start ? 0 : (now - start) * 255 / 1000;
                    if (finish) alpha = 255;
                    strength_[static_cast<size_t>(i)] = alpha;
                    return alpha < 255;
                },
                1000, 4500 + 100 * i);
        }
    }
    sheet_ = title_.menuPictures.open(kEntries);
}

ItemSelect::Item& LunariaTitleLook::row(ItemSelect::Page& page, int number, int cutRow, Task* task, int value, int voice, int litHeight) {
    Entry entry;
    entry.task = task;
    entry.value = value;
    entry.x = kEntryX;
    entry.y = kEntryY + number * kEntryStep;
    const auto y = static_cast<int16_t>(cutRow * kEntryHeight);
    entry.normal = {0, y, kEntryWidth, kEntryHeight};
    entry.pressed = {kEntryWidth, y, kEntryWidth, static_cast<int16_t>(litHeight)};  // glows over the other one
    ItemSelect::Item& item = add(page, sheet_, entry);
    item.soundAfter = voice;  // a menu voice says what has been chosen
    return item;
}

void LunariaTitleLook::layOut() {
    openPictures();
    ItemSelect& list = title_.list;
    ItemSelect::Page& first = list.addPage();
    row(first, 0, 0, &engine_.script(), 0, 3).choice.text[0] = firstScript();
    row(first, 1, 1, &engine_.saveLoad(), 1, 11);
    row(first, 2, 2, &engine_.chapterSelect(), 0, 0);
    row(first, 3, 3, &engine_.optionsMenu(), 0, 7);
    row(first, 4, 4, &engine_.manual(), 1, 0);
    row(first, 5, 5, nullptr, kUnset, 0).onDecided = [this](ItemSelect::Item&) { turn(1); };  // 0x14031db60
    row(first, 6, 6, &engine_.exit(), kUnset, 0);

    ItemSelect::Page& extras = list.addPage();
    row(extras, 0, 7, &engine_.cgGallery(), 0, 0, 92);
    row(extras, 1, 8, &engine_.music(), 0, 0, 92);
    ItemSelect::Item& back = row(extras, 2, 9, nullptr, kUnset, 0, 92);
    back.mayDecide = [this](ItemSelect::Item&) {  // 0x1403236b0: another sound than that of an entry
        engine_.sound->system().play({.id = kBackSound, .mode = -1});
        return true;
    };
    back.onDecided = [this](ItemSelect::Item&) { turn(-1); };      // 0x14031ddb0
    extras.takesOver = [this](ItemSelect::Page&) { return goBack(); };  // 0x14031e000

    list.pageWidth = title_.width / 2;
    list.flags = ItemSelect::kNoTurning;
    list.hoverOnly = 1;
    const bool acrossRow = list.pages.front()->runsAcross();
    if (!acrossRow) {
        for (const auto& page : list.pages) {
            for (ItemSelect::Item& item : page->items) {
                item.onPrepareDraw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) {  // 0x140323410
                    const int alpha = strength_[static_cast<size_t>(one.index)];
                    one.alpha.put(alpha);
                    one.greyAlpha.put(alpha / 2);
                };
            }
        }
    }
    // (Did they stand in a row, a rectangle would be drawn behind them.)
    list.goTo(title_.place);
    list.enter();
}

// The entries go, or come, in a fifth of a second; it waits for that. The lambdas 0x140323580 and 0x1403234f0.
void LunariaTitleLook::fadeRows(bool in) {
    rows_.clear();
    strength_.fill(in ? 0 : 255);
    for (int i = 0; i < kRows; ++i) {
        rows_.addCall(
            [this, i, in](const SiglusDraw::Event& event, int now, bool finish) {
                int alpha = 0;
                if (in) {
                    const int start = static_cast<int>(event.start);
                    alpha = 255;
                    if (now < event.length + start) alpha = now < start ? 0 : (now - start) * 255 / event.length;
                    if (finish) alpha = 255;
                } else {
                    if (now < event.length) alpha = now < 0 ? 255 : 255 - now * 255 / event.length;
                    if (finish) alpha = 0;
                }
                strength_[static_cast<size_t>(i)] = alpha;
                return in ? alpha < 255 : alpha > 0;
            },
            kPageFade);
    }
    while (!rows_.finished()) yield();
}

// In the list's own fiber.
void LunariaTitleLook::turn(int by) {
    fadeRows(false);
    ItemSelect& list = title_.list;
    if (list.pageCount() > 1 && (list.wraps || list.page != (by > 0 ? list.pageCount() - 1 : 0))) list.turnTo(list.page + by, false, false, false, 0);
    fadeRows(true);
    list.start();
}

bool LunariaTitleLook::goBack() {
    if (!engine_.input->keys.isPressed(bit(Key::Cancel)) && !engine_.input->mouse.right.clicked()) return false;
    engine_.sound->system().play({.id = kBackSound, .mode = -1});
    fadeRows(false);
    ItemSelect& list = title_.list;
    if (list.pageCount() > 1 && (list.wraps || list.page != 0)) list.turnTo(list.page - 1, false, false, false, 0);
    fadeRows(true);
    return true;
}

bool LunariaTitleLook::somethingPressed() const {
    const Input& input = *engine_.input;
    return input.keys.isPressed(Action::GoOn) || input.keys.isPressed(Action::NextWholeMessage) || input.pointers.tapped();
}

// 0x14031e3f0.
void LunariaTitleLook::appear(StartEffect& effect) {
    ImageList& pictures = effect.pictures;
    // It goes in a second, at the same time as the one over it, but this one doesn't hurry.
    Image* veil = pictures.open(kBlack);
    if (veil) {
        veil->show();
        veil->fadeOut(60);
    }
    Image* cover = pictures.open(engine_.screen().coveringPicture() == kWhite ? kWhite : kBlack);
    if (cover) cover->show();
    colourFadesOff();
    effect.stage = 1;
    do {
        if (somethingPressed()) hurry_ = true;
        yield();
    } while (effect.stage == 1);
    if (cover) cover->fadeOut(hurry_ ? 0 : 60);
    for (int turns = 1; fading(veil); ++turns) {
        Input& input = *engine_.input;
        if (turns > kMovieLeast && (input.keys.isPressed(bit(Key::Decide) | bit(Key::Cancel)) || input.pointers.tapped())) {
            input.keys.use(input.keys.held);
            input.pointers.use();
            effect.done = true;
            hurry_ = true;
            break;
        }
        yield();
    }
    pictures.unlink();
    while (!opening_.finished()) {
        if (somethingPressed()) hurry_ = true;
        yield();
    }
    effect.done = true;
}

}  // namespace

std::unique_ptr<TitleLook> lunariaTitleLook(TitleMenu& title) { return std::make_unique<LunariaTitleLook>(title); }

}  // namespace nyan::luca
