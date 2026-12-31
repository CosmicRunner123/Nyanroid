// HarmoniaFHD.exe's title: two of them, one until the story has been read to its end and one from then on, each with its own
// picture, name and entries. The picture shrinks to its size, the entries come one after the other; two pages of them that make
// room for each other without moving. Every address here is HarmoniaFHD.exe's.

#include <array>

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
#include "nyan/luca/tasks/trophy.hpp"

namespace nyan::luca {

namespace {

constexpr int32_t kReadOnce = 12013;  // the script's variable that decides which of the two it is

// What differs between them.
struct Variant {
    int ground, veil, name, entries;  // pictures; `veil` is seen under the white of the opening
    int music;
    int nameX, nameY;
    int entryX, entryY;
    int extras;  // the row of the column from which the other page is opened; the manual stands on the other side of it
};
constexpr Variant kFirst{60038, 60041, 60042, 60044, 100006, 460, 8, 780, 334, 5};
constexpr Variant kLater{60039, 60040, 60043, 60045, 100002, 48, 0, 368, 326, 4};

constexpr int kEntryStep = 96;
constexpr int16_t kEntryWidth = 360, kEntryHeight = 110;
constexpr int kRows = 7;              // of the longer page
constexpr int kPageFade = 200;        // milliseconds in which a page goes, and the other one comes
constexpr int kTurnsToTitle = 18;     // the title waits so many turns after something has led back to it
constexpr int kLeastOpening = 30;     // turns: before that no input ends the opening
constexpr int kBackSound = 2;
constexpr float kLargeGround = 1.3f;  // the picture begins so large: 0x3fa66666

class HarmoniaTitleLook final : public TitleLook {
public:
    explicit HarmoniaTitleLook(TitleMenu& title) : TitleLook(title), rows_(engine_), opening_(engine_) {}

    // 0x140304e80.
    void listFiles(FileList& files) override {
        const Variant& v = variant();
        for (const int id : {v.ground, v.entries, v.name, v.veil}) files.add(FileKind::Images, id);
        files.add(FileKind::Music, v.music);
    }

    void reset() override { rows_.clear(); }             // in 0x140308f40
    void beforeFibers() override { rows_.step(false); }  // in 0x140309120

    // 0x14030b710.
    void draw() override {
        title_.back.draw();
        if (title_.itemsShown && !title_.list.pages.empty()) title_.list.draw(255);
        title_.front.draw();  // nothing is ever put into it
    }

    int music() override { return variant().music; }

    // 0x14030be00.
    void forgetPlace() override {
        TitleLook::forgetPlace();
        turnsLeft_ = kTurnsToTitle;
    }
    // In 0x1403091b0 (0x14030931d).
    void startMusic() override {
        if (turnsLeft_ != 0)
            while (--turnsLeft_ > 0) yield();
        TitleLook::startMusic();
    }

    void layOut() override;
    void appear(StartEffect& effect) override;
    void effectStarts(StartEffect&) override {  // 0x140307c70
        opening_.clear();
        hurry_ = false;
    }
    void stepEffect(StartEffect&) override { opening_.step(hurry_); }  // 0x140308ef0

    // In 0x1403091b0 (0x14030ad37).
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
    bool later() const { return variable(kReadOnce) != 0; }
    const Variant& variant() const { return later() ? kLater : kFirst; }
    void fadeRows(bool in);
    void turn(int by);
    bool goBack();
    bool somethingPressed() const;
    bool endsNow() const;
    void drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void shrink(Image& ground) const;
    void untilLaidOut(StartEffect& effect);

    std::array<int, kRows> strength_{};  // +0x5c5c: of the entries
    SiglusDraw rows_;                    // +0xdf8
    SiglusDraw opening_;                 // StartEffect's +0x1220
    bool hurry_ = false;                 // StartEffect's +0x127d
    int turnsLeft_ = 0;                  // +0xfb14
    PicturePointer<Image> name_;         // +0x3a98
};

// 0x140304f90.
void HarmoniaTitleLook::layOut() {
    const Variant& v = variant();
    const bool isLater = later();
    if (Image* ground = title_.back.open(v.ground)) {
        title_.ground = title_.back.track(*ground);
        ground->show();
    }
    const bool comes = !title_.startEffect().done && title_.firstTime;
    strength_.fill(comes ? 0 : 255);
    if (comes) {
        for (int i = 0; i < kRows; ++i) {
            // 0x14030dad0: one after the other, each in a second.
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
    Image* name = title_.back.open(v.name);
    if (name) {
        name->setPlace(v.nameX, v.nameY);
        name_ = title_.back.track(*name);
    }
    const Image* sheet = title_.menuPictures.open(v.entries);

    ItemSelect& list = title_.list;
    // The later one has three looks beside each other; the first one's glows over the plain one.
    const auto row = [&](ItemSelect::Page& page, int number, int cutRow, Task* task, int value) -> ItemSelect::Item& {
        const auto cut = [cutRow](int column) {
            return ItemCut{static_cast<int16_t>(column * kEntryWidth), static_cast<int16_t>(cutRow * kEntryHeight), kEntryWidth, kEntryHeight};
        };
        Entry entry{task, value, {}, v.entryX, v.entryY + number * kEntryStep, cut(0), {}, cut(isLater ? 2 : 1)};
        if (isLater) entry.over = cut(1);
        return add(page, sheet, entry);
    };
    ItemSelect::Page& first = list.addPage();
    row(first, 0, 0, &engine_.script(), 0).choice.text[0] = firstScript();
    row(first, 1, 1, &engine_.saveLoad(), 1);
    row(first, 2, 2, &engine_.chapterSelect(), 0);
    row(first, 3, 3, &engine_.optionsMenu(), 0);
    for (int i = 4; i < 6; ++i) {
        if (i == v.extras) row(first, i, 4, nullptr, kUnset).onDecided = [this](ItemSelect::Item&) { turn(1); };  // 0x140306cf0, 0x140307470
        else row(first, i, 5, &engine_.manual(), 1);
    }
    row(first, 6, 6, &engine_.exit(), kUnset);

    ItemSelect::Page& extras = list.addPage();
    row(extras, 0, 7, &engine_.cgGallery(), 0);
    row(extras, 1, 8, &engine_.music(), 0);
    ItemSelect::Item& back = row(extras, 2, 9, nullptr, kUnset);
    back.mayDecide = [this](ItemSelect::Item&) {  // 0x14030d7c0: another sound than that of an entry
        engine_.sound->system().play({.id = kBackSound, .mode = -1});
        return true;
    };
    back.onDecided = [this](ItemSelect::Item&) { turn(-1); };           // 0x140306f40, 0x1403076c0
    extras.takesOver = [this](ItemSelect::Page&) { return goBack(); };  // 0x140307190, 0x140307910

    if (name) name->show();
    list.flags = ItemSelect::kNoTurning;
    list.hoverOnly = 1;
    const bool acrossRow = list.pages.front()->runsAcross();
    for (const auto& page : list.pages) {
        for (ItemSelect::Item& item : page->items) {
            if (!acrossRow) {
                item.onPrepareDraw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) {  // 0x14030d520
                    const int alpha = strength_[static_cast<size_t>(one.index)];
                    one.alpha.put(alpha);
                    one.greyAlpha.put(alpha / 2);
                };
            }
            if (isLater) item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawEntry(one, cursor); };
        }
    }
    list.goTo(title_.place);
    list.enter();
}

// 0x14030d420.
void HarmoniaTitleLook::drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int alpha = strength_[static_cast<size_t>(item.index)];
    if (item.index != cursor.item) {
        if (item.normal) item.normal->drawPlain(alpha);
        return;
    }
    const int glow = title_.list.glow(cursor);
    if (item.over) item.over->drawPlain(glow * alpha / 255);
    if (item.pressed) item.pressed->drawPlain(alpha);
}

// The entries go, or come, in a fifth of a second; it waits for that. 0x14030d690, 0x14030d600.
void HarmoniaTitleLook::fadeRows(bool in) {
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
void HarmoniaTitleLook::turn(int by) {
    fadeRows(false);
    ItemSelect& list = title_.list;
    if (list.pageCount() > 1 && (list.wraps || list.page != (by > 0 ? list.pageCount() - 1 : 0))) list.turnTo(list.page + by, false, false, false, 0);
    fadeRows(true);
    list.start();
}

bool HarmoniaTitleLook::goBack() {
    if (!engine_.input->keys.isPressed(bit(Key::Cancel)) && !engine_.input->mouse.right.clicked()) return false;
    engine_.sound->system().play({.id = kBackSound, .mode = -1});
    fadeRows(false);
    ItemSelect& list = title_.list;
    if (list.pageCount() > 1 && (list.wraps || list.page != 0)) list.turnTo(list.page - 1, false, false, false, 0);
    fadeRows(true);
    return true;
}

bool HarmoniaTitleLook::somethingPressed() const {
    const Input& input = *engine_.input;
    return input.keys.isPressed(Action::GoOn) || input.keys.isPressed(Action::NextWholeMessage) || input.pointers.tapped();
}

bool HarmoniaTitleLook::endsNow() const {
    const Input& input = *engine_.input;
    return input.keys.isPressed(bit(Key::Decide) | bit(Key::Cancel)) || input.pointers.tapped();
}

// To its own size about the middle of the screen, in five seconds. 0x140308742.
void HarmoniaTitleLook::shrink(Image& ground) const {
    const float cx = static_cast<float>(title_.width / 2), cy = static_cast<float>(title_.height / 2);
    ground.scale = {};
    ground.scale.used = true;
    ground.scale.centreMode = Zoom::Given;
    ground.scale.from = ground.scale.to = ground.scale.now = {kLargeGround, kLargeGround, cx, cy};
    ground.scale.set(engine_.motion, engine_.motionRules, 1.0f, 1.0f, cx, cy, 300, 0, 2, false, 0);
    ground.alpha.delay = 300.0f;
}

void HarmoniaTitleLook::untilLaidOut(StartEffect& effect) {
    effect.stage = 1;
    do {
        if (somethingPressed()) hurry_ = true;
        yield();
    } while (effect.stage == 1);
}

// 0x140307d40.
void HarmoniaTitleLook::appear(StartEffect& effect) {
    ImageList& pictures = effect.pictures;
    const Variant& v = variant();
    const auto coverId = [this] { return engine_.screen().coveringPicture() == kWhite ? kWhite : kBlack; };
    Image* waitsFor = nullptr;  // +0x10c8
    Image* cover = nullptr;     // +0x11a8
    if (!later()) {
        if (title_.firstTime) {
            waitsFor = pictures.open(v.ground);
            if (waitsFor) {
                waitsFor->show();
                shrink(*waitsFor);
                waitsFor->fadeOut(90, 6);
            }
        }
        cover = pictures.open(coverId());
        if (cover) cover->show();
        colourFadesOff();
        // The name of the title below, from the last time.
        if (Image* old = name_.get(); old && old->visible) {
            if (old->leavesAtEnd) old->drop();
            else old->hide();
        }
        if (Image* name = pictures.open(v.name)) {
            name->setPlace(v.nameX, v.nameY);
            name->alpha.delay = 300.0f;
            name->show(60);
        }
        untilLaidOut(effect);
        if (cover) cover->fadeOut(hurry_ ? 0 : 120);
    } else {
        Image* veil = nullptr;  // +0x1090
        if (title_.firstTime) {
            veil = pictures.open(v.veil);
            if (veil) {
                veil->show();
                shrink(*veil);
            }
            waitsFor = pictures.open(kWhite);
            if (waitsFor) {
                waitsFor->alpha.delay = 180.0f;
                waitsFor->show(60);
            }
        }
        cover = pictures.open(coverId());
        if (cover) {
            cover->show();
            cover->fadeOut(hurry_ ? 0 : 120);
        }
        colourFadesOff();
        // (Here the exe says already that the screen is covered, although it can be seen through: the title is laid out below.)
        effect.stage = 1;
        while (fading(waitsFor)) {
            if (endsNow()) {
                waitsFor->alpha.finish();
                hurry_ = true;
                break;
            }
            yield();
        }
        if (veil && veil->visible) {
            if (veil->leavesAtEnd) veil->drop();
            else veil->hide();
        }
        if (waitsFor) waitsFor->fadeOut(120);
        while (effect.stage == 1) {
            if (somethingPressed()) hurry_ = true;
            yield();
        }
    }
    Input& input = *engine_.input;
    for (int turns = 1; fading(waitsFor) || fading(cover); ++turns) {
        if (turns > kLeastOpening && endsNow()) {
            input.keys.use(input.keys.held);
            input.pointers.use();
            hurry_ = effect.done = true;
            yield();
            break;
        }
        yield();
    }
    pictures.unlink();
    hurry_ = effect.done = true;
    engine_.trophy().startWithMode(0);  // the one for all of them may be due
}

}  // namespace

std::unique_ptr<TitleLook> harmoniaTitleLook(TitleMenu& title) { return std::make_unique<HarmoniaTitleLook>(title); }

}  // namespace nyan::luca
