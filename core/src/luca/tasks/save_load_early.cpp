// The page to save and load as LITBUS_WIN32.exe runs it (class cSaveLoad there, object 0xc18398). The
// later exes hand the places to their list class; this one lays the pages side by side, keeps a cursor for each of them and asks
// the mouse, the fingers and the keys itself. All addresses are LITBUS_WIN32.exe's.
//
// Left out: +0x1715, which would send the mouse back to the menu's cursor when the page has closed (0x4a613e): it is only ever
// cleared (0x4a4725).

#include <algorithm>
#include <cmath>
#include <utility>

#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "save_load_early.hpp"

namespace nyan::luca {

namespace {

constexpr int kColumns = 5, kRows = 4, kCells = kColumns * kRows;
constexpr int kPages = 10, kQuickPage = 10;                       // the quick save's page behind the ten
constexpr int kStepX = 0xec, kStepY = 0x88, kHead = 0x84;
constexpr int kPreviousArrow = 0x14, kNextArrow = 0x15, kFirstMark = 0x1a;
constexpr int kTurnFrames = 16, kSettleFrames = 12;
constexpr int kLater = 15, kEarlier = -30;                        // the frame stays bright so long, or begins at its darkest
constexpr int kBlinks = 30;
constexpr int kStrip = 0x84;                                      // the page is pulled down by its head (0x4a4021)

constexpr uint64_t kClose = bits(Key::Cancel, Key::Escape, Key::X);
constexpr uint64_t kForward = bits(Key::PadR1, Key::PageDown);    // 0x800, 0x80000
constexpr uint64_t kBackward = bits(Key::PadL1, Key::PageUp);     // 0x400, 0x20000
constexpr uint64_t kDelete = bits(Key::PadX, Key::Delete);        // 0x1000, 0x200
constexpr uint64_t kNewest = bits(Key::PadY, Key::Tab);           // 0x8000, 4
constexpr uint64_t kQuickPageKey = bit(Key::Q);                   // 0x800

constexpr double kPi = 3.1415927410125732;                        // 0x7bf930

float real(int value) { return static_cast<float>(value); }

}  // namespace

// ---- where things are

// Slot 11.
void SaveLoad::placeEarly() {
    const Style& style = *engine_.style;
    pagesX_ = (width - 0x49c) / 2 + (kStepX - style.thumbnailWidth) / 2;
    pagesY_ = (kStepY - style.thumbnailHeight) / 2 + kHead + (height - 700) / 2;
    turnY_ = (height - 0x9c) / 2 + 0x77;
}

int SaveLoad::placeEarly(int page) const {
    if (mode() == kQuickLoad) return rules_.quick();
    const size_t p = static_cast<size_t>(page >= pages_ || page < 0 ? 0 : page);
    return std::max(early_->column[p] + 1 + (early_->row[p] + static_cast<int>(p) * kRows) * kColumns, 0);
}

int SaveLoad::chosenPlaceEarly() const { return placeEarly(early_->page); }

std::array<int, 2> SaveLoad::cornerEarly() const {
    if (mode() == kQuickLoad) return {pagesX_, pagesY_};
    const size_t p = static_cast<size_t>(early_->page);
    return {pagesX_ + early_->column[p] * kStepX, pagesY_ + early_->row[p] * kStepY};
}

// Slot 27. (A place that was loaded counts without the 1 taken off: exe.)
void SaveLoad::askInitialEarly(bool now) {
    int number = lastLoaded;
    if (number < 0) number = newestOfAll_ < 1 || newestOfAll_ > rules_.quick() ? 0 : newestOfAll_ - 1;
    askAround(number / kCells, now);
}

void SaveLoad::placeMarksEarly() {
    Early& e = *early_;
    e.marks.unlink();
    for (int i = 0; i < pages_; ++i) {
        e.marks.add(kFirstMark + i, {real(e.marksWidth * i / pages_ + e.marksX), real(height - 40), real(e.marksWidth / pages_), 70.0f});
    }
}

// The part of slot 12 behind the pictures and hints.
void SaveLoad::openEarly() {
    Early& e = *early_;
    e.mover.services = &engine_;
    placeEarly();
    const Style& style = *engine_.style;
    e.cells.unlink();
    e.cells.add(kPreviousArrow, {0.0f, real(turnY_ - 30), 60.0f, 80.0f});
    e.cells.add(kNextArrow, {real(width - 60), real(turnY_ - 30), 60.0f, 80.0f});
    for (int i = 0; i < kCells; ++i) {
        e.cells.add(i, {real(pagesX_ + i % kColumns * kStepX), real(pagesY_ + i / kColumns * kStepY), real(style.thumbnailWidth), real(style.thumbnailHeight)});
    }
    e.marksX = leftHints_.extent() + 2;
    e.marksWidth = rightHints_.extent() - 2 - e.marksX;
    placeMarksEarly();

    int number = lastLoaded < 0 ? newestOfAll_ : lastLoaded;
    e.rested = e.dragged = -1;
    e.jumps = false;
    e.decides = 0;
    newest_ = mode() != kSave && engine_.saveDataMan().quickLoad() != 0 ? newestOfAll_ : newestPlace_;
    if (mode() == kSave) number = newestPlace_;
    if (mode() == kLoad && stateOf(std::max(number, 0)) == SaveState::Missing) number = newest_;
    if (mode() == kQuickLoad) {
        e.page = kQuickPage;
        e.column[kQuickPage] = e.row[kQuickPage] = 0;
    } else if (number >= 1 && number <= rules_.quick()) {
        e.page = (number - 1) / kCells;
        const int rest = e.page == kQuickPage ? 0 : (number - 1) % kCells;
        e.column[static_cast<size_t>(e.page)] = rest % kColumns;
        e.row[static_cast<size_t>(e.page)] = rest / kColumns;
    } else {
        e.page = e.column[0] = e.row[0] = 0;
    }
    e.mover.fader.put(real(width * e.page));
    askAround(e.page, startedWithParents());
}

// Slot 53. The first number (+0x13d4) is only carried from file to file.
void SaveLoad::writeConfig(Bytes& out) {
    if (!early_) return;
    for (const int value : {early_->kept, lastLoaded}) {
        out.push_back(static_cast<uint8_t>(value & 0xff));
        out.push_back(static_cast<uint8_t>(value >> 8 & 0xff));
    }
}

// Slot 54.
void SaveLoad::readConfig(ByteReader& in) {
    if (!early_) return;
    const auto take = [&in] { return in.remaining() >= 2 ? static_cast<int16_t>(in.u16()) : -1; };
    early_->kept = take();
    lastLoaded = take();
}

// ---- turning pages

void SaveLoad::glowEarly(int frames) { early_->lightSince = engine_.clock->counter() + frames; }

void SaveLoad::waitForPageEarly(int page) {
    Early& e = *early_;
    while (e.mover.busy()) {
        if (e.under != kPreviousArrow && e.under != kNextArrow) e.arrowsSince = engine_.clock->counter();
        Fiber::yield();
    }
    e.page = page;
    e.mover.fader.put(real(width * page));
}

void SaveLoad::turnEarly(int by) {
    Early& e = *early_;
    const int to = (e.page + by + pages_) % pages_;
    const size_t from = static_cast<size_t>(e.page);
    if (to != kQuickPage) {
        e.column[static_cast<size_t>(to)] = e.column[from];
        e.row[static_cast<size_t>(to)] = e.row[from];
    }
    askAround(to, startedWithParents());
    e.page += by;  // also past the ends meanwhile
    e.mover.fader.glide(real(width * e.page), kTurnFrames);
    waitForPageEarly(to);

    // The cursor goes to where the mouse stands now.
    Input& input = *engine_.input;
    if (!input.pointers.isMouse) return;
    e.under = e.cells.at({input.mouse.x, input.mouse.y}, {x(), y()});
    if (e.under < 0 || e.under >= kCells) return;
    if (input.pointers[0].steady && !input.pointers[0].used) e.rested = e.cells.under(input.pointers, {x(), y()});
    putCursorEarly(e.under);
}

// To a cell of the page, unless there is no such place. True: it was elsewhere before.
bool SaveLoad::putCursorEarly(int cell) {
    Early& e = *early_;
    const size_t p = static_cast<size_t>(e.page);
    const int column = cell % kColumns, row = cell / kColumns;
    if (cell + e.page * kCells >= rules_.quick() || (column == e.column[p] && row == e.row[p])) return false;
    e.column[p] = column;
    e.row[p] = row;
    return true;
}

void SaveLoad::soundEarly(int number) { engine_.sound->system().play({.id = number, .mode = -1}); }

// The row of page numbers at the foot, along which the pages can be dragged. True: they are.
bool SaveLoad::dragMarksEarly() {
    Early& e = *early_;
    Pointers& pointers = engine_.input->pointers;
    const Point offset{x(), y()};
    if (!pointers.down()) {
        if (e.dragged >= 0) {
            const float to = real(width * e.page);
            if (!(e.mover.busy() && e.mover.fader.to == to)) {
                const int frames = static_cast<int>(std::fabs(to - e.mover.value()) * 12.0f) / width;
                e.mover.fader.glide(to, std::min(frames, kSettleFrames));
            }
            glowEarly(kEarlier);
        }
        e.dragged = -1;
    } else if (!engine_.input->keys.isHeld(kForward | kBackward) && mode() != kQuickLoad) {
        const int under = e.marks.under(pointers, offset);
        if (under >= kFirstMark && e.marks.at(pointers[0].start, offset) >= kFirstMark) {
            e.dragged = under;
            if (pointers.pressed()) {
                e.jumps = true;
                e.dragFrom = under - kFirstMark;
            }
            pointers[0].usedTap = true;
            pointers.useFlick();
        }
    }
    if (e.dragged < 0) return false;

    const float wide = real(width);
    const float wanted = std::clamp(pointers.dragX() * wide / real(e.marksWidth) * real(pages_) + real(e.dragFrom * width), 0.0f, real((pages_ - 1) * width));
    const int to = std::min(static_cast<int>(wanted / wide + 0.5f), pages_ - 1);
    if (std::exchange(e.jumps, false)) {
        if (e.mover.value() != wanted) e.mover.fader.glide(wanted, kSettleFrames, 2);
    } else if (!e.mover.busy()) {
        e.mover.fader.put(wanted);
    }
    if (to != e.page) {
        soundEarly(6);
        if (to != kQuickPage) {
            e.column[static_cast<size_t>(to)] = e.column[static_cast<size_t>(e.page)];
            e.row[static_cast<size_t>(to)] = e.row[static_cast<size_t>(e.page)];
        }
        e.page = to;
        askAround(to, startedWithParents());
    }
    e.arrowsSince = engine_.clock->counter();
    return true;
}

// ---- the cursor

// The mouse, then the finger.
void SaveLoad::pointEarly() {
    Early& e = *early_;
    const Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    const Point offset{x(), y()};
    const bool steady = pointers[0].steady && !pointers[0].used;
    // 0x88e5b0, 0x4ef090, 0xf2ad14, 0xf2ad08
    if (engine_.options->unused != 0 && input.mouse.cursorMode == 0 && input.mouse.moved && !input.mouse.ignorePosition && !input.keys.isHeld(bit(Key::Tab)) &&
        hasFocus() && pointers.isMouse && !e.mover.busy()) {
        e.under = e.cells.at({input.mouse.x, input.mouse.y}, offset);
        if (e.under >= 0 && e.under < kCells) {
            if (steady) e.rested = e.cells.under(pointers, offset);
            if (putCursorEarly(e.under)) {
                if (!pointers.tapped() && steady) soundEarly(3);
                glowEarly(kLater);
            }
        }
    }
    if ((steady || pointers.firstPress() || pointers.tapped()) && hasFocus()) {
        e.under = e.cells.under(pointers, offset);
        if (e.under >= 0 && e.under < kCells) {
            if (steady) e.rested = e.under;
            if (e.under + e.page * kCells < rules_.quick()) {
                if (putCursorEarly(e.under) && !pointers.tapped()) soundEarly(3);
                glowEarly(kLater);
            }
        }
    }
    if (e.rested < 0) return;
    if (pointers.down()) e.arrowsSince = engine_.clock->counter();
    else e.rested = -1;
}

// The mouse goes to the middle of the place under the cursor.
void SaveLoad::mouseToCursorEarly() {
    const size_t p = static_cast<size_t>(early_->page);
    engine_.input->moveCursor({real(pagesX_ + early_->column[p] * kStepX + engine_.style->thumbnailWidth / 2),
                               real(pagesY_ + early_->row[p] * kStepY + engine_.style->thumbnailHeight / 2)});
}

// The direction keys, and what turns the pages. True: one of them was used, or the decision isn't asked for.
bool SaveLoad::keysEarly() {
    Early& e = *early_;
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const Pointers& pointers = input.pointers;
    const auto repeated = [&keys](Key key) { return keys.isRepeated(bit(key)); };
    const size_t p = static_cast<size_t>(e.page);
    if (repeated(Key::Up) || repeated(Key::Down)) {
        if (e.page == kQuickPage) return true;
        glowEarly(kLater);
        soundEarly(3);
        e.row[p] = (e.row[p] + (repeated(Key::Up) ? kRows - 1 : 1)) % kRows;
        input.hideCursor();
        return true;
    }
    if (repeated(Key::Left) || repeated(Key::Right)) {
        if (e.page == kQuickPage) return true;
        e.column[p] = (e.column[p] + (repeated(Key::Left) ? kColumns - 1 : 1)) % kColumns;
        glowEarly(kLater);
        soundEarly(3);
        input.hideCursor();
        return true;
    }
    const auto onArrow = [&](int id) { return e.rested == -1 && pointers.down() && e.cells.under(pointers, {x(), y()}) == id; };
    const auto turn = [&](int by, Key key) {
        input.pointers.useFlick();
        glowEarly(kLater);
        soundEarly(6);
        if (keys.isHeld(bit(key))) input.hideCursor();
        turnEarly(by);
        return true;
    };
    if (keys.isHeld(kForward | bit(Key::C)) || pointers.flicksLeft() || onArrow(kNextArrow) || input.mouse.sideWheel < 0) return turn(1, Key::PageDown);
    if (keys.isHeld(kBackward | bit(Key::Z)) || pointers.flicksRight() || onArrow(kPreviousArrow) || input.mouse.sideWheel > 0) return turn(-1, Key::PageUp);
    return false;
}

// ---- the questions

// The shade falls, and the page waits for it.
void SaveLoad::shadeAwayEarly() {
    shadeOff(16);
    waitForShade(false);
}

// The frame blinks for half a second.
void SaveLoad::blinkEarly() {
    int& left = early_->decides;
    left = kBlinks;
    do {
        left = std::max(left - static_cast<int>(engine_.clock->units()), 0);
        Fiber::yield();
    } while (left != 0);
}

// 0x49d250.
void SaveLoad::waitForAnswerEarly() {
    Dialog& dialog = engine_.dialog();
    const auto waits = [&] { return !dialog.list.pages.empty() && dialog.list.currentPage().cursor.waits != 0.0f; };
    while (dialog.answer < 0 || (!dialog.leaving && dialog.startedWithParents()) || waits()) Fiber::yield();
}

// True: it has saved, and the page is gone.
bool SaveLoad::askToSaveEarly() {
    soundEarly(4);
    const int number = chosenPlaceEarly();
    if (written(number)) blinkEarly();
    shadeOn(16);
    asksToSave_ = true;
    Dialog& dialog = engine_.dialog();
    if (stateOf(number) == SaveState::Missing) dialog.ask(Dialog::kQuestion, text(FixedText::AskSave));
    if (written(number)) dialog.ask(Dialog::kQuestion, text(FixedText::AskOverwrite));
    waitForDialog();
    if (dialog.answer == 1) {
        saveTo(number);
        return true;
    }
    glowEarly(kEarlier);
    shadeAwayEarly();
    asksToSave_ = false;
    return false;
}

// True: it has loaded.
bool SaveLoad::askToLoadEarly() {
    const int number = chosenPlaceEarly();
    Dialog& dialog = engine_.dialog();
    SaveDataMan& saves = engine_.saveDataMan();
    if (stateOf(number) == SaveState::Broken) {
        asksToLoad_ = true;
        soundEarly(2);
        shadeOn(16);
        dialog.ask(Dialog::kMessage, text(FixedText::SaveBroken));
        waitForDialog();
        glowEarly(kEarlier);
        shadeAwayEarly();
        asksToLoad_ = false;
        return false;
    }
    const Image* const picture = pictures_[static_cast<size_t>(number)].get();
    if (!picture || picture->stateNow() == -1 || stateOf(number) != SaveState::Valid) return false;
    soundEarly(4);
    blinkEarly();
    shadeOn(16);
    asksToLoad_ = true;
    dialog.ask(Dialog::kQuestion, text(FixedText::AskLoad));
    waitForAnswerEarly();
    if (dialog.answer == 1) {
        saves.readInfo(number);
        if (stateOf(number) == SaveState::Broken) {
            waitForDialog();
            dialog.ask(Dialog::kMessage, text(FixedText::SaveBroken));
            waitForDialog();
        } else if (saves.readContent(number)) {
            loadFrom(number);
            return true;
        } else {
            waitForDialog();
            // The first language's text is the one for a reading error, the other the one for a broken save (0x795940, 0x795880).
            LanguageStrings words = text(FixedText::ReadError);
            words[static_cast<size_t>(Language::English)] = text(FixedText::SaveBroken)[static_cast<size_t>(Language::English)];
            dialog.ask(Dialog::kMessage, words);
            saves.dropContent(number);
            waitForDialog();
        }
    } else {
        waitForDialog();
        glowEarly(kEarlier);
    }
    shadeAwayEarly();
    asksToLoad_ = false;
    return false;
}

// Mode 3, 0x4a5caf on: only the question whether the quick save is to be loaded. True: it has loaded.
bool SaveLoad::askQuickLoadEarly() {
    const int number = rules_.quick();
    Dialog& dialog = engine_.dialog();
    SaveDataMan& saves = engine_.saveDataMan();
    dialog.fromBelow = true;
    shadeOn(16);
    asksToLoad_ = true;
    dialog.ask(Dialog::kQuestion, text(FixedText::AskLoad));
    dialog.cancelAsked = false;
    waitForAnswerEarly();
    if (dialog.answer == 1) {
        saves.readInfo(number);
        if (stateOf(number) == SaveState::Broken) {
            dialog.fromBelow = true;
            dialog.ask(Dialog::kMessage, text(FixedText::SaveBroken));
            waitForAnswerEarly();
            shadeOff(16);
        } else if (saves.readContent(number)) {
            loadFrom(number);
            // (The exe then waits for a thread, 0xcf28b8, and closes its handle: the screen's, which here has none.)
            return true;
        } else {
            dialog.ask(Dialog::kMessage, text(FixedText::ReadError));
            saves.dropContent(number);
            waitForDialog();
            shadeAwayEarly();
        }
    } else {
        glowEarly(kEarlier);
        shadeOff(16);
    }
    asksToLoad_ = false;
    slide_.slideOut();
    return false;
}

void SaveLoad::askToDeleteEarly(bool byHint) {
    const int number = chosenPlaceEarly();
    Image* const picture = pictures_[static_cast<size_t>(number)].get();
    if (!picture || picture->stateNow() == -1 || !written(number)) return;
    asksToDelete_ = true;
    if (!byHint) soundEarly(4);
    shadeOn(12);
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kQuestion, text(FixedText::AskDelete));
    waitForDialog();
    if (dialog.answer != 1) {
        glowEarly(kEarlier);
    } else if (engine_.saveDataMan().deleteSave(number)) {
        shadeOff(16);
        asksToDelete_ = false;
        engine_.clock->countNextAsOne();
        if (number == rules_.quick()) {
            turnEarly(1);
            --pages_;
            engine_.systemMenu().quickSaveGone();
            placeMarksEarly();
        }
        picture->drop();
        findNewest();
        return;
    } else {
        dialog.ask(Dialog::kMessage, text(FixedText::DeleteForbidden));
        waitForDialog();
    }
    shadeAwayEarly();
    asksToDelete_ = false;
}

void SaveLoad::showNewestEarly(bool byHint) {
    Early& e = *early_;
    if (chosenPlaceEarly() != newest_ && newest_ >= 0) {
        const int place = newest_ - 1;  // (0 can't be: newest() gives a place or -1)
        e.page = place / kCells;
        e.mover.fader.glide(real(width * e.page), kSettleFrames, 2);
        e.column[static_cast<size_t>(e.page)] = place % kCells % kColumns;
        e.row[static_cast<size_t>(e.page)] = place % kCells / kColumns;
        if (!byHint) soundEarly(3);
        glowEarly(kLater);
        askAround(e.page, startedWithParents());
    }
    mouseToCursorEarly();
}

// ---- MAIN

// Slot 10 but for the quick save (mode 2), which is the shared one's.
void SaveLoad::mainEarly() {
    Early& e = *early_;
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    Pointers& pointers = input.pointers;
    openEarly();
    slide_.slideIn(kStrip);
    bool first = true;
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        e.under = -1;
        if (slide_.step(true)) {
            engine_.images->framesStandStill = false;
            if (slide_.state != SlideScreen::SlidingOut) continue;
            soundEarly(2);  // pulled off the screen
            return leave();
        }
        if (std::exchange(first, false) && engine_.options->snapPointer == 2) mouseToCursorEarly();
        if (mode() == kQuickLoad) {
            if (askQuickLoadEarly()) return;
            return leave();
        }
        engine_.images->framesStandStill = true;
        leftHints_.update(true);
        rightHints_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (keys.isPressed(kClose) || pointers.flicksDown() || rightHints_.pressed(kCloseHint) || input.mouse.right.clicked()) {
            slide_.slideOut();
            soundEarly(2);
            return leave();
        }
        if (dragMarksEarly()) continue;
        pointEarly();

        const auto decided = [&] {
            const size_t p = static_cast<size_t>(e.page);
            return keys.isPressed(bit(Key::Decide)) || (pointers.tapped() && e.under == e.row[p] * kColumns + e.column[p]);
        };
        if (keysEarly()) {
            // Then the rest is asked, too.
        } else if (int digit = keys.digitPressed(); digit >= 0 || keys.isPressed(kQuickPageKey)) {
            int to = digit < 0 ? kQuickPage : digit == 0 ? 9 : digit - 1;
            if (digit < 0 && pages_ == kPages) continue;
            if (to != e.page) {
                soundEarly(6);
                if (to >= pages_) to = 0;
                if (to != kQuickPage) {
                    e.column[static_cast<size_t>(to)] = 0;
                    e.row[static_cast<size_t>(to)] = e.row[static_cast<size_t>(e.page)];
                }
                askAround(to, startedWithParents());
                e.page = to;
                e.mover.fader.glide(real(width * to), kTurnFrames);
                waitForPageEarly(to);
            }
        } else if (mode() == kSave && decided()) {
            if (askToSaveEarly()) return;
        }
        if (mode() == kLoad && decided()) {
            if (askToLoadEarly()) return;
            continue;
        }
        const bool deleteHint = leftHints_.pressed(kDeleteHint);
        if (deleteHint || keys.isPressed(kDelete) || (pointers.longPress(80.0f) && [&] {
                const size_t p = static_cast<size_t>(e.page);
                return e.cells.under(pointers, {x(), y()}) == e.row[p] * kColumns + e.column[p];
            }())) {
            askToDeleteEarly(deleteHint);
            continue;
        }
        const bool newestHint = leftHints_.pressed(kNewestHint);
        const bool newestKey = keys.isPressed(kNewest) && (keys.held & ~kNewest) == 0;
        if ((newestKey || newestHint || input.mouse.middle.clicked()) && e.rested == -1) showNewestEarly(newestHint);
    }
}

// ---- drawing

// Slot 2.
void SaveLoad::prepareHintsEarly() {
    if (mode() == kQuickSave) return;
    const Early& e = *early_;
    const int number = chosenPlaceEarly();
    const Mouse& mouse = engine_.input->mouse;
    // (The exe compares the place's number with the cell's, so that it fits on the first page alone.)
    const bool onItem = number == e.cells.at({mouse.x, mouse.y}, {x(), y()}) + 1 || mouse.cursorMode != 0 || !engine_.input->pointers.isMouse || e.page == kQuickPage;
    const bool still = e.dragged != -1 || asksToSave_;
    leftHints_.setState(kNewestHint, (newest_ < 0 || number == newest_ || still) && onItem ? GuideButtons::kGrey : GuideButtons::kUsable);
    const Image* const picture = pictures_[static_cast<size_t>(number)].get();
    const bool there = picture && picture->stateNow() != -1 && written(number);
    leftHints_.setState(kDeleteHint, there && !still ? GuideButtons::kUsable : GuideButtons::kGrey);
}

void SaveLoad::drawPageEarly(int left, int page) {
    const Early& e = *early_;
    if (left <= -width || left >= width) return;
    left += pagesX_;
    drawStripsEarly(left);
    const auto placeOf = [&](int cell) { return std::array<int, 2>{left + cell % kColumns * kStepX, pagesY_ + cell / kColumns * kStepY}; };
    const auto numberOf = [&](int cell) { return cell + 1 + page * kCells; };
    if (Image* const empty = empty_.get()) {
        empty->prepare();
        engine_.canvas->beginBatch(empty->params, empty->params.texture, kCells);
        for (int cell = 0; cell < kCells; ++cell) {
            if (numberOf(cell) >= rules_.quick() || stateOf(numberOf(cell)) != SaveState::Missing) continue;
            const auto [cellX, cellY] = placeOf(cell);
            const uint32_t colour = empty->color[0];
            engine_.canvas->batchRect(empty->params, colour, colour, colour, colour, empty->drawX() + real(cellX), empty->drawY() + real(cellY), empty->width,
                                      empty->height, empty->sourceX, empty->sourceY, empty->sourceWidth, empty->sourceHeight);
        }
        engine_.canvas->endBatch(empty->params);
    }
    const int shown = e.page < 0 ? e.page + pages_ : e.page > pages_ - 1 ? 0 : e.page;
    const size_t p = static_cast<size_t>(shown);
    for (int cell = 0; cell < kCells; ++cell) {
        const int number = numberOf(cell);
        if (number > rules_.quick()) break;
        const auto [cellX, cellY] = placeOf(cell);
        if (written(number)) {
            if (Image* const picture = pictures_[static_cast<size_t>(number)].get(); picture && picture->stateNow() > 4) {
                picture->setPlace(cellX, cellY);
                picture->drawRect();
            }
            if (stateOf(number) == SaveState::Broken) drawBroken(cellX, cellY);
        }
        if (page == shown && cell == e.column[p] + e.row[p] * kColumns && stateOf(number) != SaveState::Unread) {
            if (!hasFocus()) glowEarly(kLater);
            int light = 0xff;
            if (e.decides != 0) {
                light = static_cast<int>(real(e.decides & 4) * 0.25f * 127.0f + 128.0f);  // 0x7bf4d0
            } else if (const double since = engine_.clock->counter() - e.lightSince; since >= 0.0) {
                light = 0x80 - static_cast<int>(static_cast<float>(std::cos(since * kPi / 30.0)) * -127.0f);  // 0x7bffe0
            }
            if (hasFocus() && !asking() && e.dragged == -1) drawFrame(cellX, cellY, light);
        }
        if (page == kQuickPage) break;
    }
}

// Slot 14 in the menus' step.
void SaveLoad::drawEarly() {
    Early& e = *early_;
    if (Image* picture = background_.get()) picture->draw(255);
    const bool known = !asksToSave_ || !engine_.saveDataMan().startedWithParents();
    drawInfo(placeEarly(e.page < 0 ? e.page + pages_ : e.page), known);
    if (mode() == kQuickLoad) {
        drawPageEarly(0, pages_ - 1);
    } else {
        // Side by side; the last one also before the first, and the first behind the last.
        const int at = static_cast<int>(e.mover.value());
        for (int page = 0; page < pages_; ++page) {
            drawPageEarly(page * width - at, page);
            if (page == 0) drawPageEarly(-(at + width), pages_ - 1);
            if (page == pages_ - 1) drawPageEarly(pages_ * width - at, 0);
        }
    }

    // The arrows pulse together, a second for each time, and are away while something else has the input.
    const double now = engine_.clock->counter();
    if (mode() == kQuickLoad || !hasFocus()) {
        e.arrowsSince = now;
    } else if (Image* const sheet = turns_.get(); sheet && startedWithParents()) {  // 0x484550
        const double since = now - e.arrowsSince;
        const int alpha = since < 0.0 ? 0 : static_cast<int>(static_cast<float>(std::cos((since + 30.0) * kPi / 30.0)) * 127.0f + 128.0f);
        constexpr int kArrow = 40;
        for (const bool next : {true, false}) {
            sheet->setSource(next ? 40.0f : 0.0f, 0.0f, 40.0f, 40.0f);
            sheet->setSize(kArrow, kArrow);
            sheet->setPlace(next ? width - kArrow : 0, turnY_);
            sheet->drawPlain(alpha);
        }
    }
    leftHints_.draw(255);
    rightHints_.draw(255);
    const int marksX = leftHints_.extent() + 2;
    drawMarksEarly(marksX, rightHints_.extent() - 2 - marksX);
    if (Image* picture = growing_.get()) picture->draw(255);
}

}  // namespace nyan::luca
