// The menu of the running story in LITBUS_WIN32.exe: early_system_menu.hpp. Addresses without a name are that exe's.

#include "nyan/luca/tasks/early_system_menu.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr float kPi = 3.14159274f;
constexpr int kVeil = 65000, kButtons = 0xfa73;
constexpr int kCellW = 0xa0, kCellH = 0xa6, kStep = 0xb4, kBelow = 0xba;
constexpr int kOpens = 2, kMoves = 3, kChosen = 4, kRefused = 5;
constexpr int kNoSaves = 0x6594, kNoStatus = 2;  // variables
constexpr int kBlinks = 0x14;
constexpr int kCloseHint = 0;
constexpr uint64_t kBack = bits(Key::Cancel, Key::Escape, Key::X);

// The columns and rows of the sheet, 0x79f9d0, 0x79f9f0, 0x79f9b8, 0x79f9c4; the lit one is a row further down.
struct Cell {
    int column, row;
};
constexpr std::array<Cell, EarlySystemMenu::kRows> kCells{{{0, 0}, {1, 0}, {3, 2}, {4, 2}, {3, 0}, {4, 0}, {0, 2}, {1, 2}, {5, 2}}};

}  // namespace

int EarlySystemMenu::along(int row, int by) {
    const int first = row < kFirstRow ? 0 : kFirstRow, count = row < kFirstRow ? kFirstRow : kRows - kFirstRow;
    return first + (row - first + by + count) % count;
}

int EarlySystemMenu::across(int row) {
    static constexpr std::array<int, kFirstRow> kDown{0, 0, 1, 2, 2, 2};  // 0x79f9a0
    return row < kFirstRow ? kFirstRow + kDown[static_cast<size_t>(row)] : kFirstRow / 3 + (row - kFirstRow) - 1;
}

void EarlySystemMenu::beforeFibers() {
    if (hasFocus()) engine_.languageIndicator().nextLanguage();
}

void EarlySystemMenu::init() {
    tasks().add(engine_.saveLoad(), "task::SaveLoad");
    for (const char* name : {"task::ConfigWin", "task::Status", "task::Keyword"}) {
        if (Task* page = engine_.findTask(name)) tasks().add(*page, name);
    }
}

void EarlySystemMenu::onStart() {
    takesInput = true;
    tasks().findActive();
    engine_.sound->playSystem(kOpens);
    if (cursor_ < 0 || cursor_ >= kRows) cursor_ = 0;
    blink_ = 0;
    shown_ = false;
    Script& script = engine_.script();
    script.marks.finishText = 0;
    engine_.input->pointers.use();

    if (Image* veil = pictures_.open(kVeil)) {
        veil->color.fill(0xa0000000);
        veil->show(12);
    }
    const int across = (width - (kFirstRow * kStep - 20)) / 2, top = (engine_.style->windowTop[0] - kCellH) / 2;
    const int below = width / 2 + 10 + (kFirstRow - kRows) * kStep / 2;
    areas_.unlink();
    for (int i = 0; i < kRows; ++i) {
        Button& button = buttons_[static_cast<size_t>(i)];
        button = {};
        button.x = i < kFirstRow ? across + i * kStep : below + (i - kFirstRow) * kStep;
        button.y = i < kFirstRow ? top : top + kBelow;
        const Cell& cell = kCells[static_cast<size_t>(i)];
        const auto open = [&](int row) {
            Image* image = pictures_.open(kButtons);
            if (image) image->setSource(static_cast<float>(cell.column * kCellW), static_cast<float>(row * kCellH), kCellW, kCellH);
            return image;
        };
        button.plain = open(cell.row);
        button.lit = open(cell.row + 1);
        TouchAreas::Area area;
        area.id = i;
        area.box = [x = static_cast<float>(button.x), y = static_cast<float>(button.y)] { return TouchAreas::Box{x, y, kCellW, kCellH}; };
        areas_.add(std::move(area));
    }

    // 0x802f30
    SaveLoad& saves = engine_.saveLoad();
    const auto give = [&](Row row, FiberTask* task, int mode) {
        buttons_[row].task = task;
        buttons_[row].mode = mode;
    };
    give(Save, &saves, SaveLoad::kSave);
    give(Load, &saves, SaveLoad::kLoad);
    give(Status, engine_.findTask("task::Status"), -1);
    give(Keyword, engine_.findTask("task::Keyword"), 0);
    give(Options, engine_.findTask("task::ConfigWin"), -1);
    give(Title, &engine_.backToTitle(), -1);
    give(QuickSave, &saves, SaveLoad::kQuickSave);
    give(QuickLoad, &saves, SaveLoad::kQuickLoad);
    give(Exit, &engine_.exit(), -1);

    const auto off = [&](std::initializer_list<Row> rows) {
        for (const Row row : rows) buttons_[row].usable = false;
    };
    if (script.variable(kNoSaves) != 0) off({Save, Load, QuickSave, QuickLoad});
    if (engine_.saveDataMan().quickLoad() == 0) off({QuickLoad});
    if (engine_.clearSave().startedWithParents()) off({Save, Title, QuickSave});
    if (script.variable(kNoStatus) != 0) off({Status});

    engine_.saveDataMan().keepScreen(false);  // 0x4b1370
    engine_.clock->countNextAsOne();
    hints_.setUp(GuideButtons::kRight, true);
    hints_.setColours(0xffbe8214, 0xffa0640a);
    hints_.setTextColours({0xffffffff, 0xffffffff, 0}, {0x50be8214, 0x50a0640a}, {0xff808080, 0xff808080, 0});
    hints_.add(kCloseHint, bit(Key::Cancel), fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
    if (!buttons_[static_cast<size_t>(cursor_)].usable) cursor_ = 0;
}

void EarlySystemMenu::glowLater() { glowSince_ = engine_.clock->counter() + 15; }

void EarlySystemMenu::moveTo(int row) {
    cursor_ = row;
    glowLater();
    engine_.sound->playSystem(kMoves);
}

void EarlySystemMenu::mouseToCursor() {
    if (!startedWithParents() || cursor_ < 0) return;
    const Button& button = buttons_[static_cast<size_t>(cursor_)];
    engine_.input->moveCursor({static_cast<float>(button.x + kCellW / 2), static_cast<float>(button.y + kCellH / 2)});
}

void EarlySystemMenu::main() {
    glowLater();
    shown_ = true;
    slide_.slideIn(0);
    engine_.saveDataMan().holdJobs();
    const auto runs = [this](FiberTask& task) {
        while (task.startedWithParents()) {
            glowLater();
            Fiber::yield();
        }
    };
    if (Task* const page = std::exchange(startsWith_, nullptr)) {
        while (slide_.step(true)) Fiber::yield();
        page->start();
        runs(*page);
        slide_.slideOut();
    } else {
        for (Fiber::yield(); choose(); Fiber::yield()) {
            const Button& button = buttons_[static_cast<size_t>(cursor_)];
            if (!button.task) continue;  // not there yet: a page nobody has ported
            if (button.mode < 0) button.task->start();
            else button.task->startWithMode(button.mode);
            runs(*button.task);
        }
    }
    while (slide_.step(true)) Fiber::yield();
    shown_ = false;
    for (int i = 0; i < 2; ++i) {
        SoundChannel& voice = engine_.sound->systemVoice(i);
        if (voice.playing()) voice.fadeOut(30);
    }
    engine_.script().endRunModes();
    engine_.saveDataMan().releaseJobs();
    // (The exe waits for the thread that writes the settings; ours are written at once.)
}

bool EarlySystemMenu::choose() {
    Input& in = *engine_.input;
    const Keys& keys = in.keys;
    const auto wheelCloses = [&] { return in.pointers.flicksDown() || (engine_.options->wheelTurnsPages != 0 && in.mouse.wheel < 0); };
    const auto backPressed = [&] { return (keys.held & ~kBack) == 0 && keys.isPressed(kBack); };
    const auto close = [&] {
        in.keys.use(keys.held & kBack);
        in.pointers.use();
        slide_.slideOut();
        engine_.sound->playSystem(kOpens);
        return false;
    };
    bool first = true;
    for (;; Fiber::yield()) {
        if (slide_.step(true)) {
            if (backPressed() || wheelCloses() || in.mouse.right.clicked()) return close();
            if (slide_.state == SlideScreen::SlidingOut) {
                engine_.sound->playSystem(kOpens);
                return false;
            }
            continue;
        }
        if (std::exchange(first, false) && engine_.options->snapPointer == 2) mouseToCursor();
        engine_.script().noteInput();
        engine_.script().marks.finishText = 0;
        hints_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;

        const auto usable = [&](int row) { return row >= 0 && row < kRows && buttons_[static_cast<size_t>(row)].usable; };
        if (engine_.options->unused != 0 && in.mouse.moved && hasFocus()) {  // 0x88e5b0
            if (const int under = areas_.underMouse(in, {}); under != cursor_ && usable(under)) moveTo(under);
        }
        // 0x539aee on: a finger at rest (+0x330 of the pointers, 0x4fbed0) that doesn't flick, wherever it was put down.
        if (in.pointers.steady() && in.pointers.earlyFlickX() == 0.0f && in.pointers.earlyFlickY() == 0.0f) {
            if (const int under = areas_.under(in.pointers); under >= 0 && under < kRows) {
                if (under != cursor_ && usable(under)) moveTo(under);
                else if (under == cursor_) glowLater();
            }
        }
        bool chosen = false;
        if (in.pointers.tapped()) {
            if (const int under = areas_.under(in.pointers); usable(under)) {
                cursor_ = under;
                chosen = true;
            } else if (under >= 0 && under < kRows) {
                engine_.sound->playSystem(kRefused);
            }
        }
        if (!chosen) {
            if (keys.isRepeated(bit(Key::Left))) moveTo(along(cursor_, -1));
            if (keys.isRepeated(bit(Key::Right))) moveTo(along(cursor_, 1));
            if (keys.isRepeated(bits(Key::Up, Key::Down))) moveTo(across(cursor_));
            if (!in.pointers.down() && (keys.held & ~bit(Key::Decide)) == 0 && keys.isPressed(bit(Key::Decide))) {
                if (!usable(cursor_)) {
                    engine_.sound->playSystem(kRefused);
                    continue;
                }
                chosen = true;
            } else if (backPressed() || wheelCloses() || hints_.pressed(kCloseHint) || in.mouse.right.clicked()) {
                return close();
            }
        }
        if (!chosen) continue;
        blink_ = kBlinks;
        engine_.sound->playSystem(kChosen);
        while (blink_ != 0) {
            blink_ = std::max(blink_ - static_cast<int>(engine_.clock->units()), 0);
            Fiber::yield();
        }
        return true;
    }
}

void EarlySystemMenu::draw(DrawStep step) {
    if (step != DrawStep::Menu || !(static_cast<float>(-height) < y()) || !shown_) return;
    pictures_.draw();
    int strength = 0xff;
    if (blink_ != 0) {
        strength = static_cast<int>(static_cast<float>(blink_ & 4) * 0.25f * 127.0f + 128.0f);
    } else {
        const double now = engine_.clock->counter();
        if (!hasFocus()) glowSince_ = now;
        if (const int since = static_cast<int>(now - glowSince_); since >= 0)
            strength = 0x80 - static_cast<int>(std::cos(static_cast<float>(since) * kPi / 30.0f) * -127.0f);
    }
    for (int i = 0; i < kRows; ++i) {
        const Button& button = buttons_[static_cast<size_t>(i)];
        if (!button.plain) continue;
        const float x = static_cast<float>(button.x), y = static_cast<float>(button.y);
        button.plain->setPlace(x, y);
        button.plain->color.fill(!button.usable ? 0x40e6e6e6 : i == Exit ? 0xe1ffffff : 0xffffffff);
        button.plain->drawPlain(0xff);
        if (i != cursor_ || !button.lit) continue;
        button.lit->setPlace(x, y);
        button.lit->drawPlain(button.usable ? strength : strength / 2);
    }
    hints_.draw(0xff);
}

void EarlySystemMenu::onEnd() {
    pictures_.unlink();
    for (Button& button : buttons_) button.plain = button.lit = nullptr;
    shown_ = false;
    engine_.saveDataMan().releaseJobs();
}

}  // namespace nyan::luca
