// The page to save and load of LITBUS_WIN32.exe takes its input itself (slot 10, 0x4a3f50); save_load.cpp has the later games'
// way through ItemSelect, and what both have in common. The list here only holds the places and draws them. Addresses are
// LITBUS_WIN32.exe's.

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kClosed = 2, kMoved = 3, kDecided = 4, kTurned = 6;  // of the system's sounds
constexpr int kColumns = 5, kRows = 4, kQuickPage = 10, kPlaces = 0xc9;
constexpr int kLeftArea = 0x14, kRightArea = 0x15;
constexpr int kFlashes = 30;             // frames, before a question
constexpr double kRests = 15.0;          // frames before the light pulses again
constexpr double kHalfWave = 30.0;       // of the light; it begins there when nothing has moved the cursor
constexpr int kTurn = 16, kJump = 12;    // frames
constexpr double kPi = 3.1415927410125732;  // 0x7bf930

constexpr uint64_t high(uint32_t keys) { return static_cast<uint64_t>(keys) << 32; }
constexpr uint64_t kClose = 0x4000 | high(0x40008);
constexpr uint64_t kNext = 0x800 | high(0x80020), kNextPage = 0x800 | high(0x80000), kPageDown = high(0x20);
constexpr uint64_t kBefore = 0x400 | high(0x20010), kBeforePage = 0x400 | high(0x20000), kPageUp = high(0x10);
constexpr uint64_t kNumbers = 6 | high(0xff00800);
constexpr uint64_t kDecide = 0x2000, kDelete = 0x1000 | high(0x200), kNewest = 0x8000 | high(4);

}  // namespace

int SaveLoad::EarlyPages::pageAfter(int page) const { return page + 1 < count ? page + 1 : 0; }
int SaveLoad::EarlyPages::pageBefore(int page) const { return page - 1 < 0 ? count - 1 : page - 1; }

// 0x4a86d0, without the mode.
int SaveLoad::EarlyPages::number() const {
    const int shown = shownPage();
    const Cell& cell = cells[static_cast<size_t>(shown)];
    return cell.column + 1 + (cell.row + shown * kRows) * kColumns;
}

void SaveLoad::EarlyPages::put(int number) {
    const int index = number - 1;
    if (index < 0 || index >= kPlaces) {
        page = 0;
        cells[0] = {};
        return;
    }
    page = index / (kColumns * kRows);
    const int place = page == kQuickPage ? 0 : index % (kColumns * kRows);
    cells[static_cast<size_t>(page)] = {place % kColumns, place / kColumns};
}

void SaveLoad::EarlyPages::up() { if (Cell& cell = cells[static_cast<size_t>(page)]; --cell.row < 0) cell.row = kRows - 1; }
void SaveLoad::EarlyPages::down() { if (Cell& cell = cells[static_cast<size_t>(page)]; ++cell.row >= kRows) cell.row = 0; }
void SaveLoad::EarlyPages::left() { if (Cell& cell = cells[static_cast<size_t>(page)]; --cell.column < 0) cell.column = kColumns - 1; }
void SaveLoad::EarlyPages::right() { if (Cell& cell = cells[static_cast<size_t>(page)]; ++cell.column >= kColumns) cell.column = 0; }

// 0x4a43aa: where the pages are while a finger draws along the marks, in pixels.
float SaveLoad::EarlyPages::drawn(float drag, int marksWidth, int width) const {
    const float to = drag * static_cast<float>(width) / static_cast<float>(marksWidth) * static_cast<float>(count) + static_cast<float>(dragPage * width);
    return std::clamp(to, 0.0f, static_cast<float>((count - 1) * width));
}

// ---- what lies where

int SaveLoad::earlyArea(Point p) const {
    const auto within = [&](int x, int y, int w, int h) {
        return static_cast<float>(x) <= p.x && p.x < static_cast<float>(x + w) && static_cast<float>(y) <= p.y && p.y < static_cast<float>(y + h);
    };
    if (within(0, turnY_ - 20 - 30, 60, 80)) return kLeftArea;
    if (within(width - 60, turnY_ - 20 - 30, 60, 80)) return kRightArea;
    for (int i = 0; i < kColumns * kRows; ++i) {
        if (within(pagesX_ + i % kColumns * rules_.cellWidth, pagesY_ + i / kColumns * rules_.cellHeight, engine_.style->thumbnailWidth, engine_.style->thumbnailHeight))
            return i;
    }
    return -1;
}

int SaveLoad::earlyMark(Point p) const {
    const auto top = static_cast<float>(height - 0x28);
    if (early_.marksWidth <= 0 || p.y < top || top + 70.0f <= p.y) return -1;
    for (int i = 0; i < early_.count; ++i) {
        const auto left = static_cast<float>(early_.marksWidth * i / early_.count + early_.marksX);
        if (left <= p.x && p.x < left + static_cast<float>(early_.marksWidth / early_.count)) return i;
    }
    return -1;
}

Point SaveLoad::earlyPoint() const {
    const Pointer& finger = engine_.input->pointers[0];
    const bool flicks = finger.earlyFlick.x != 0.0f || finger.earlyFlick.y != 0.0f;
    const Point p = flicks ? finger.quickPlace : finger.position;
    return {std::clamp(p.x, 0.0f, static_cast<float>(width - 1)), std::clamp(p.y, 0.0f, static_cast<float>(height - 1))};
}

int SaveLoad::earlyTouched() const { return engine_.input->pointers[0].used ? -1 : earlyArea(earlyPoint()); }

// The cursor goes to the place under the mouse or the finger; true: it wasn't there.
bool SaveLoad::earlyCursorTo(int area) {
    if (area < 0 || area >= kColumns * kRows || early_.page * kColumns * kRows + area >= kPlaces) return false;
    EarlyPages::Cell& cell = early_.cells[static_cast<size_t>(early_.shownPage())];
    if (cell.row * kColumns + cell.column == area) return false;
    cell = {area % kColumns, area / kColumns};
    return true;
}

// ---- the list shows what is chosen

void SaveLoad::earlyShow() {
    list_.page = early_.shownPage();
    for (const std::unique_ptr<ItemSelect::Page>& page : list_.pages) {
        const EarlyPages::Cell& cell = early_.cells[static_cast<size_t>(page->index)];
        page->cursor.item = page->index == kQuickPage ? 0 : cell.row * kColumns + cell.column;
    }
}

// 0x4a7f0e: the light over the frame. 0: there is no frame.
int SaveLoad::earlyGlow() {
    const double now = engine_.clock->counter();
    if (!hasFocus()) early_.light = now + kRests;
    if (!hasFocus() || asking() || early_.dragMark >= 0) return 0;
    if (early_.flashes != 0) return static_cast<int>(static_cast<float>(early_.flashes & 4) * 0.25f * 127.0f + 128.0f);
    const int since = static_cast<int>(now - early_.light);
    if (since < 0) return 0xff;
    return 0x80 - static_cast<int>(static_cast<float>(std::cos(static_cast<double>(static_cast<float>(since) * static_cast<float>(kPi) / 30.0f))) * -127.0f);
}

void SaveLoad::earlyLight(double from) { early_.light = engine_.clock->counter() + from; }
void SaveLoad::earlyArrows() { arrowsSince_ = engine_.clock->counter(); }

void SaveLoad::earlyFlash() {
    early_.flashes = kFlashes;
    do {
        early_.flashes = std::max(early_.flashes - static_cast<int>(engine_.clock->units()), 0);
        Fiber::yield();
    } while (early_.flashes != 0);
}

// ---- turning

void SaveLoad::earlySlide(int to, int frames, int ease) { list_.slideX.glide(to * width, frames, ease); }

// 0x4a62f0, 0x4a65e0: the page beside it; past the last one comes the first.
void SaveLoad::earlyTurn(int by) {
    const int before = early_.page, to = by > 0 ? early_.pageAfter(before) : early_.pageBefore(before);
    if (to != kQuickPage) early_.cells[static_cast<size_t>(to)] = early_.cells[static_cast<size_t>(before)];
    askAround(to, true);
    early_.page = before + by;
    earlySlide(early_.page, kTurn, 0);
    earlyShow();
    while (list_.slideX.moving(engine_)) {
        if (early_.hover != kRightArea && early_.hover != kLeftArea) earlyArrows();
        Fiber::yield();
    }
    early_.page = to;
    earlySlide(to, 0, 0);
    const Pointers& pointers = engine_.input->pointers;
    if (pointers.isMouse) {
        early_.hover = earlyArea(earlyPoint());
        if (early_.hover >= 0 && early_.hover < kLeftArea) {
            if (pointers.steady()) early_.pressed = earlyTouched();
            earlyCursorTo(early_.hover);
        }
    }
    earlyShow();
}

// 0x4a4c12: the keys "1" to "9" and "0", and the one for the quick save's page.
void SaveLoad::earlyToPage(int to) {
    if (to == early_.page) return;
    engine_.sound->playSystem(kTurned);
    if (to >= early_.count) to = 0;
    if (to != kQuickPage) early_.cells[static_cast<size_t>(to)] = {0, early_.cells[static_cast<size_t>(early_.shownPage())].row};
    askAround(to, true);
    early_.page = to;
    earlySlide(to, kTurn, 0);
    earlyShow();
    while (list_.slideX.moving(engine_)) {
        if (early_.hover != kRightArea && early_.hover != kLeftArea) earlyArrows();
        Fiber::yield();
    }
    earlySlide(to, 0, 0);
}

// 0x4a41bb: a finger draws the pages along with the marks. True: nothing else happens in this frame.
bool SaveLoad::earlyDrawsMarks() {
    Input& input = *engine_.input;
    Pointers& pointers = input.pointers;
    if (!pointers.down()) {
        if (early_.dragMark >= 0) {
            const int to = early_.page * width;
            if (!list_.slideX.moving(engine_) || list_.slideX.to != to) {
                const float off = std::fabs(static_cast<float>(to - list_.slideX.now(engine_)));
                earlySlide(early_.page, std::min(static_cast<int>(off * 12.0f) / width, kJump), 0);
            }
            earlyLight(-kHalfWave);
        }
        early_.dragMark = -1;
    } else if ((input.keys.held & (kNextPage | kBeforePage)) == 0) {
        const int mark = pointers[0].used ? -1 : earlyMark(earlyPoint());
        if (mark >= 0 && earlyMark(pointers[0].start) >= 0) {
            early_.dragMark = mark;
            if (pointers.pressed()) {
                early_.dragBegins = true;
                early_.dragPage = mark;
            }
            if (pointers[0].down || pointers[0].tap) pointers[0].usedTap = true;
            pointers.useFlick();
        }
    }
    if (early_.dragMark < 0) return false;
    const float to = early_.drawn(pointers.dragX(), early_.marksWidth, width);
    const int page = std::min(static_cast<int>(to / static_cast<float>(width) + 0.5f), early_.count - 1);
    if (early_.dragBegins) {
        if (static_cast<float>(list_.slideX.now(engine_)) != to) list_.slideX.glide(static_cast<int>(to), kJump, 2);
        early_.dragBegins = false;
    } else if (!list_.slideX.moving(engine_)) {
        list_.slideX.put(static_cast<int>(to));
    }
    if (page != early_.page) {
        engine_.sound->playSystem(kTurned);
        if (page != kQuickPage) early_.cells[static_cast<size_t>(page)] = early_.cells[static_cast<size_t>(early_.shownPage())];
        early_.page = page;
        askAround(page, true);
        earlyShow();
    }
    earlyArrows();
    return true;
}

// ---- the cursor

// 0x4a457c: the mouse takes it along without a sound, a finger that rests with one.
void SaveLoad::earlyFollow() {
    const Input& input = *engine_.input;
    const Mouse& mouse = input.mouse;
    const Pointers& pointers = input.pointers;
    if (engine_.options->unused != 0 && mouse.cursorMode == 0 && mouse.moved && !mouse.ignorePosition && (input.keys.held & high(4)) == 0 && hasFocus() &&
        pointers.isMouse && !list_.slideX.moving(engine_)) {
        early_.hover = earlyArea(earlyPoint());
        if (early_.hover >= 0 && early_.hover < kLeftArea) {
            if (pointers.steady()) early_.pressed = earlyTouched();
            if (earlyCursorTo(early_.hover)) {
                if (!pointers.tapped() && pointers.steady()) engine_.sound->playSystem(kMoved);
                earlyLight(kRests);
            }
        }
    }
    if ((pointers.steady() || pointers.firstPress() || pointers.tapped()) && hasFocus()) {
        early_.hover = earlyTouched();
        if (early_.hover >= 0 && early_.hover < kLeftArea) {
            if (pointers.steady()) early_.pressed = early_.hover;
            if (early_.page * kColumns * kRows + early_.hover < kPlaces) {
                if (earlyCursorTo(early_.hover) && !pointers.tapped()) engine_.sound->playSystem(kMoved);
                earlyLight(kRests);
            }
        }
    }
    if (early_.pressed >= 0) {
        if (pointers.down()) earlyArrows();
        else early_.pressed = -1;
    }
}

// 0x4a48d6 to 0x4a508a: the keys, and what turns the page.
void SaveLoad::earlyMove() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& pointers = input.pointers;
    const bool up = keys.isRepeated(bit(Key::Up)), down = keys.isRepeated(bit(Key::Down));
    const bool left = keys.isRepeated(bit(Key::Left)), right = keys.isRepeated(bit(Key::Right));
    if (up || down || left || right) {
        if (early_.page == kQuickPage) return;
        if (up) early_.up();
        else if (down) early_.down();
        else if (left) early_.left();
        else early_.right();
        earlyLight(kRests);
        engine_.sound->playSystem(kMoved);
        input.hideCursor();
        return;
    }
    const uint64_t held = keys.held & ~keys.used;
    const auto holds = [&](int area) { return early_.pressed == -1 && pointers.down() && earlyTouched() == area; };
    const auto turns = [&](int by, uint64_t key) {
        pointers.useFlick();
        earlyLight(kRests);
        engine_.sound->playSystem(kTurned);
        if ((held & key) != 0) input.hideCursor();
        earlyTurn(by);
    };
    if ((held & kNext) != 0 || pointers.pullsLeft() || holds(kRightArea) || input.mouse.sideWheel < 0) return turns(1, kPageDown);
    if ((held & kBefore) != 0 || pointers.pullsRight() || holds(kLeftArea) || input.mouse.sideWheel > 0) return turns(-1, kPageUp);
    if (keys.isPressed(kNumbers)) {
        const int number = earlyNumberKey(keys);
        if (number == kQuickPage && early_.count == kQuickPage) return;
        return earlyToPage(number);
    }
    if (mode() == kSave && earlyDecides()) earlyAskToSave();
}

// 0x4f0e00 and what is made of it: the page a number key stands for.
int SaveLoad::earlyNumberKey(const Keys& keys) {
    for (int i = 0; i < 8; ++i)
        if (keys.isPressed(high(0x100000u << i))) return i == 0 ? 9 : i - 1;
    if (keys.isPressed(2)) return 7;
    if (keys.isPressed(4)) return 8;
    return kQuickPage;
}

bool SaveLoad::earlyDecides() const {
    const Input& input = *engine_.input;
    const EarlyPages::Cell& cell = early_.cells[static_cast<size_t>(early_.shownPage())];
    return input.keys.isPressed(kDecide) || (input.pointers.tapped() && early_.hover == cell.row * kColumns + cell.column);
}

// ---- the questions

// In 0x4a3f50 (0x436080 with 200): the shade doesn't become as dark as in the later games.
void SaveLoad::earlyShade(int frames) {
    Fader<int>& shade = engine_.app().menuShade();
    shade.held = kShadeEarly;
    shade.rise(frames);
}

void SaveLoad::earlyAskToSave() {
    engine_.sound->playSystem(kDecided);
    const int number = early_.number();
    if (written(number)) earlyFlash();
    earlyShade(16);
    asksToSave_ = true;
    Dialog& dialog = engine_.dialog();
    if (stateOf(number) == SaveState::Missing) dialog.ask(Dialog::kQuestion, text(FixedText::AskSave));
    if (written(number)) dialog.ask(Dialog::kQuestion, text(FixedText::AskOverwrite));
    waitForDialog();
    if (dialog.answer == 1) {
        saveTo(number);
        early_.saved = true;
        return;
    }
    earlyLight(-kHalfWave);
    shadeOff(16);
    while (engine_.app().menuShade().busy()) Fiber::yield();
    asksToSave_ = false;
}

// 0x4a55f7. True: it has loaded.
bool SaveLoad::earlyAskToLoad() {
    const int number = early_.number();
    Dialog& dialog = engine_.dialog();
    SaveDataMan& saves = engine_.saveDataMan();
    const auto goesOn = [&] {
        shadeOff(16);
        waitForShade(false);
        asksToLoad_ = false;
        return false;
    };
    if (stateOf(number) == SaveState::Broken) {
        asksToLoad_ = true;
        engine_.sound->playSystem(kClosed);
        earlyShade(16);
        dialog.ask(Dialog::kButton, text(FixedText::SaveBroken));
        waitForDialog();
        earlyLight(-kHalfWave);
        return goesOn();
    }
    Image* const picture = pictures_[static_cast<size_t>(number)].get();
    if (!picture || picture->stateNow() == -1 || stateOf(number) != SaveState::Valid) return false;
    engine_.sound->playSystem(kDecided);
    earlyFlash();
    earlyShade(16);
    asksToLoad_ = true;
    dialog.ask(Dialog::kQuestion, text(FixedText::AskLoad));
    waitForAnswer(false);
    if (dialog.answer != 1) {
        waitForDialog();
        earlyLight(-kHalfWave);
        return goesOn();
    }
    saves.readInfo(number);
    if (stateOf(number) == SaveState::Broken) {
        waitForDialog();
        dialog.ask(Dialog::kButton, text(FixedText::SaveBroken));
        waitForDialog();
        return goesOn();
    }
    if (saves.readContent(number)) {
        loadFrom(number);
        return true;
    }
    waitForDialog();
    readFailed(number);
    asksToLoad_ = false;
    return false;
}

// 0x4a52a7: only one that is there, and whose picture is.
void SaveLoad::earlyAskToDelete(bool byHint) {
    const int number = early_.number();
    if (!canBeDeleted(number)) return;
    asksToDelete_ = true;
    if (!byHint) engine_.sound->playSystem(kDecided);
    earlyShade(12);
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kQuestion, text(FixedText::AskDelete));
    waitForDialog();
    if (dialog.answer == 1) {
        if (engine_.saveDataMan().deleteSave(number)) {
            shadeOff(16);
            asksToDelete_ = false;
            engine_.clock->countNextAsOne();
            if (number == rules_.quick()) {
                // The next page comes, then its own goes.
                earlyTurn(1);
                list_.removePage(kQuickPage);
                early_.count = pages_ = kQuickPage;
                engine_.systemMenu().quickSaveGone();
            }
            if (Image* picture = pictures_[static_cast<size_t>(number)].get()) picture->drop();
            findNewest();
            return;
        }
        dialog.ask(Dialog::kButton, text(FixedText::DeleteForbidden));
        waitForDialog();
    } else {
        earlyLight(-kHalfWave);
    }
    shadeOff(16);
    waitForShade(false);
    asksToDelete_ = false;
}

// 0x4a515c: the cursor goes to the newest save, and the mouse with it, also when it is there already.
void SaveLoad::earlyShowNewest(bool byHint) {
    if (newest_ >= 0 && early_.number() != newest_) {
        early_.put(newest_);
        earlySlide(early_.page, kJump, 2);
        if (!byHint) engine_.sound->playSystem(kMoved);
        earlyLight(kRests);
        askAround(early_.page, true);
        earlyShow();
    }
    earlyMouseToCursor();
}

void SaveLoad::earlyMouseToCursor() {
    const EarlyPages::Cell& cell = early_.cells[static_cast<size_t>(early_.shownPage())];
    engine_.input->moveCursor({static_cast<float>(cell.column * rules_.cellWidth + pagesX_ + engine_.style->thumbnailWidth / 2),
                               static_cast<float>(cell.row * rules_.cellHeight + pagesY_ + engine_.style->thumbnailHeight / 2)});
}

// ---- slot 2, 0x4a75a0: which of the hints can be used

void SaveLoad::prepareHintsEarly() {
    if (mode() == kQuickSave) return;
    const int number = mode() == kQuickLoad ? rules_.quick() : early_.number();
    const Input& input = *engine_.input;
    // (The exe compares the place under the mouse without its page.)
    const bool onIt = input.mouse.cursorMode != 0 || !input.pointers.isMouse || early_.page == kQuickPage || earlyArea(earlyPoint()) + 1 == number;
    const bool busy = early_.dragMark != -1 || asksToSave_;
    hint(kNewestHint, (newest_ < 0 || number == newest_ || busy) && onIt ? GuideButtons::kGrey : GuideButtons::kUsable);
    hint(kDeleteHint, canBeDeleted(number) && !busy ? GuideButtons::kUsable : GuideButtons::kGrey);
}

// ---- slot 10

void SaveLoad::mainEarly() {
    beforeFibers();
    makePages();
    early_ = {};
    early_.count = pages_;
    // 0x4a3c9f: a page to save begins at the newest save, one to load at what was loaded last, if it is still there.
    int first = mode() == kSave ? newestPlace_ : lastLoaded >= 0 ? lastLoaded : newestOfAll_;
    if (mode() == kLoad && (first < 0 || stateOf(first) == SaveState::Missing)) first = newest_;
    if (mode() == kQuickLoad) first = rules_.quick();
    early_.put(first);
    list_.enter();
    list_.showPage(early_.page);
    earlyShow();
    if (parent() == &engine_.messageWin()) slide_.slideInAlone(0);
    else slide_.slideIn(0);

    Input& input = *engine_.input;
    bool mouseWaits = true;
    for (bool yields = false;; yields = true) {
        earlyShow();
        if (yields) Fiber::yield();
        early_.hover = -1;
        if (slide_.step(true)) {
            engine_.images->framesStandStill = false;
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            engine_.sound->playSystem(kClosed);
            return leave();
        }
        if (mouseWaits && engine_.options->snapPointer == 2) earlyMouseToCursor();
        mouseWaits = false;
        if (mode() == kQuickLoad) {
            if (askQuickLoad()) return;
            return leave();
        }
        engine_.images->framesStandStill = true;
        leftHints_.update(true);
        rightHints_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (input.keys.isPressed(kClose) || input.pointers.pullsDown() || rightHints_.pressed(kCloseHint) || input.mouse.right.clicked()) {
            slide_.slideOut();
            engine_.sound->playSystem(kClosed);
            return leave();
        }
        if (earlyDrawsMarks()) continue;
        earlyFollow();
        earlyMove();
        if (early_.saved) return;
        earlyShow();
        const auto hinted = [&](int id) { return leftHints_.pressed(id) || rightHints_.pressed(id); };
        if (mode() == kLoad && earlyDecides()) {
            if (earlyAskToLoad()) return;
            continue;
        }
        const EarlyPages::Cell& cell = early_.cells[static_cast<size_t>(early_.shownPage())];
        const bool byHint = hinted(kDeleteHint);
        if ((input.pointers.longPress(80.0f) && earlyTouched() == cell.row * kColumns + cell.column) || input.keys.isPressed(kDelete) || byHint) {
            earlyAskToDelete(byHint);
            continue;
        }
        const bool newestByHint = hinted(kNewestHint);
        const bool alone = (input.keys.held & ~kNewest) == 0 && input.keys.isPressed(kNewest);
        if ((alone || newestByHint || input.mouse.middle.clicked()) && early_.pressed == -1) earlyShowNewest(newestByHint);
    }
}

}  // namespace nyan::luca
