// The two lists of buttons on CARTAGRA's message window: CARTAGRA.exe 0x1403bf790 to 0x1403c18e0. tasks/message_buttons.hpp.
//
// Not here, as nothing can come of them: +0x2e7b4, another mark beside choiceNext and staysOpen, which only the constructor writes
// (0); +0x2998c, a height of the strip under the window that is asked for once and only ever set to 0; +0x620e8, +0x620f8 and
// +0x2e7c0, which nothing reads; the picture 0xf989 (+0x5fff0) and an ImageRef with the bar's back as its mask (+0x51fe0), which
// nothing draws. 0x1403c1370 is a vector that grows, 0x1403c14e0 to 0x1403c1540, 0x1403c15a0, 0x1403c1700 to 0x1403c1760 and
// 0x1403c18c0 are what a std::function needs, and 0x1403c1550 copies the lambda of itemFrame(). 0x1403c18e0 is no part of the
// buttons: the corners of a picture for the arrows of a swipe (Kanon.exe 0x140353ee0), Image::drawRect() of four colours.

#include "nyan/luca/tasks/message_buttons.hpp"

#include <cstddef>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_look.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

// The bar: up to four strips of the picture, 220 x 52, under each other in the lower right corner.
constexpr int kStripWidth = 0xdc, kStripHeight = 0x34;
constexpr int kBarItems = 4, kBarTop = 0x361, kBarPlaceTop = 0x359;
// The order in which the player's buttons are put on it: CARTAGRA.exe 0x14050ff40.
constexpr std::array<int, MessageButtons::kButtons> kBarOrder{
    MessageButtons::kSystemMenu, MessageButtons::kGoBack,  MessageButtons::kSkip,  MessageButtons::kAuto,    MessageButtons::kLastChoice,
    MessageButtons::kNextChoice, MessageButtons::kSave,    MessageButtons::kLoad,  MessageButtons::kOptions, MessageButtons::kVoice,
    MessageButtons::kLookAtPicture, MessageButtons::kLog,  MessageButtons::kExit};
// The strip of each button in the picture (the numbers 0x1403bf790 gives to the items' function).
constexpr std::array<int, MessageButtons::kButtons> kStripOf{1, 2, 3, 6, 7, 8, 12, 4, 5, 9, 10, 11, 0};

// The row: seven of 52 x 54, and six of 42 x 37 above them.
constexpr int kRowPlaceWidth = 0x16c, kRowPlaceHeight = 0x43;
constexpr int kLowerItems = 7, kLowerStep = 0x34, kLowerHeight = 0x36, kLowerUp = 0x3b;
constexpr int kUpperStep = 0x2a, kUpperHeight = 0x25, kUpperLeft = 0xff, kUpperUp = 0x60;
constexpr int kRowAlpha = 0xff, kRowGreyAlpha = 0x50;

constexpr uint32_t kDim = 0xffada9a5, kBright = 0xffffffff;  // of a button that is off, and on
constexpr std::array<int, 2> kBackAlpha{0x87, 0x99};         // of what lies behind the list, at most

constexpr int kSwitchSound = 6, kOpenSound = 4, kAutoSound = 4, kPictureSound = 2;

constexpr double kRewindEvery = 12.0;  // 0x1405181f0: frames a held key waits between two steps back

constexpr int32_t kVarNoSaving = 26005, kVarNoSavingQuietly = 26006;  // 0x6595, 0x6596
constexpr int32_t kVarBehindDialogs = 26019;                          // 0x65a3

constexpr uint64_t kCtrl = uint64_t{1} << 32;

// A picture is on show: 0x14003c2e0 (as in message_win_draw.cpp).
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

// The pointer in whole pixels in an area of the task: 0x1400b2f10 (as in message_win_input.cpp).
bool pointerIn(const Task& task, const ItemSelect::Box& area, Point at) {
    const float tx = task.x(), ty = task.y();
    const float dx = task.drawnX != nullptr ? task.drawnX->value() : 0.0f, dy = task.drawnY != nullptr ? task.drawnY->value() : 0.0f;
    const float px = static_cast<float>(static_cast<int>(dx + tx + static_cast<float>(static_cast<int>(at.x))));
    const float py = static_cast<float>(static_cast<int>(dy + ty + static_cast<float>(static_cast<int>(at.y))));
    const float x = static_cast<float>(area.x) + tx, y = static_cast<float>(area.y) + ty;
    return !(px < x) && !(static_cast<float>(area.w) + x <= px) && !(py < y) && py < static_cast<float>(area.h) + y;
}

// The point where the first pointer is, as it is: 0x14030b510.
bool fingerIn(const Task& task, const ItemSelect::Box& area, Point at) {
    const float x = static_cast<float>(area.x) + task.x(), y = static_cast<float>(area.y) + task.y();
    return !(at.x < x) && !(static_cast<float>(area.w) + x <= at.x) && !(at.y < y) && at.y < static_cast<float>(area.h) + y;
}

// Skipping isn't ended by what is done while this task has the input (its +0xd3e).
bool activeSkipsOn(const Engine& engine) {
    const Task* active = dynamic_cast<const Task*>(engine.tasks->active());
    return active && active->skippingGoesOn;
}

}  // namespace

MessageButtons::MessageButtons(MessageWin& window, Engine& engine) : win_(window), engine_(engine) {
    for (auto& list : lists_) list = std::make_unique<ItemSelect>(engine);
    for (auto& back : backs_) back = std::make_unique<Image>(engine);
    upper_ = std::make_unique<Image>(engine);
    lower_ = std::make_unique<Image>(engine);
}

// CARTAGRA.exe 0x1403bf790.
void MessageButtons::make() {
    nextCouldBeUsed_ = false;
    backs_[kRow]->open(0xf876);
    backs_[kBar]->open(0xf87a);
    lower_->open(0xf877);
    upper_->open(0xf878);
    makeBar();
    makeRow();
}

void MessageButtons::makeBar() {
    ItemSelect& list = *lists_[kBar];
    list.hoverOnly = 1;
    ItemSelect::Page& page = list.addPage();
    const int x = win_.width - kStripWidth;
    places_[kBar].push_back({x, kBarPlaceTop, kStripWidth, win_.height - kBarPlaceTop});
    // Which strip an item shows is settled in every frame.
    const Image& strips = win_.shortcutIcons();
    const auto cut = [](int column) { return ItemSelect::Cut{static_cast<int16_t>(column * kStripWidth), 0, kStripWidth, kStripHeight}; };
    for (int i = 0; i < kBarItems; ++i) {
        ItemSelect::Item& item = page.add(x, kBarTop + i * kStripHeight, &strips, cut(0), &strips, cut(1), &strips, cut(2));
        item.choice.value = kBar;
    }
    finishList(kBar);
}

void MessageButtons::makeRow() {
    ItemSelect& list = *lists_[kRow];
    list.hoverOnly = 1;
    ItemSelect::Page& page = list.addPage();
    int lowerX = win_.width - kRowPlaceWidth;
    int upperX = win_.width - kUpperLeft;
    places_[kRow].push_back({lowerX, win_.height - kRowPlaceHeight, kRowPlaceWidth, kRowPlaceHeight});
    for (int i = 0; i < kButtons; ++i) {
        const bool lower = i < kLowerItems;
        const Image& sheet = lower ? *lower_ : *upper_;
        const int step = lower ? kLowerStep : kUpperStep, high = lower ? kLowerHeight : kUpperHeight;
        const auto cut = [&](int look) {
            return ItemSelect::Cut{static_cast<int16_t>((lower ? i : i - kLowerItems) * step), static_cast<int16_t>(look * high),
                                   static_cast<int16_t>(step), static_cast<int16_t>(high)};
        };
        int& x = lower ? lowerX : upperX;
        ItemSelect::Item& item = page.add(x, win_.height - (lower ? kLowerUp : kUpperUp), &sheet, cut(0), &sheet, cut(1), &sheet, cut(2));
        x += step;
        item.alpha.put(kRowAlpha);
        item.greyAlpha.put(kRowGreyAlpha);
        item.choice.value = kRow;
        item.choice.value2 = i;
    }
    finishList(kRow);
}

void MessageButtons::finishList(Set set) {
    ItemSelect& list = *lists_[static_cast<size_t>(set)];
    ItemSelect::Page& page = list.currentPage();
    page.beforeDraw = [this, set](ItemSelect::Page&) { drawBack(set); };
    for (ItemSelect::Item& item : page.items) {
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawItem(one, cursor); };
        item.onFrame = [this](ItemSelect::Item& one) { itemFrame(one); };
        item.mayDecide = [this](ItemSelect::Item& one) { return decide(one); };
    }
    list.start();
}

// The end of CARTAGRA.exe 0x1403bce10.
void MessageButtons::windowLaidOut() {
    voiceLit_ = 0 < engine_.script().context().voice ? 1 : 0;
    mayGoBack_ = engine_.script().somethingToGoBackTo();
}

ItemSelect* MessageButtons::current() {
    const int which = engine_.options->shortcutMenu;
    if (which == 0) return nullptr;
    if (which < 0 || which > static_cast<int>(lists_.size())) fail("Luca System: the settings ask for buttons the message window doesn't have");
    return lists_[static_cast<size_t>(which - 1)].get();
}

bool MessageButtons::under(Point point) {
    ItemSelect* list = current();
    return list && !list->pages.empty() && list->currentPage().itemAt(point) >= 0;
}

bool MessageButtons::covers(Point point) {
    if (!current()) return false;
    bool on = under(point);
    for (const ItemSelect::Box& place : places_[static_cast<size_t>(engine_.options->shortcutMenu - 1)]) on = pointerIn(win_, place, point) || on;
    return on;
}

void MessageButtons::draw(int alpha) {
    if (ItemSelect* list = current()) list->draw(alpha);
}

bool MessageButtons::choicesOrStays() const { return win_.choiceNext || win_.staysOpen; }

bool MessageButtons::textHasFocus() const {
    return engine_.script().hasFocus() || win_.hasFocus() || engine_.selectWin().hasFocus();
}

bool MessageButtons::runsThrough() const { return engine_.script().maySkipCommands() || engine_.script().marks.swipe != 0; }

// In CARTAGRA.exe 0x1402308f0, from its test of 0x140592ad0 to the one of +0x29bd4.
void MessageButtons::frameStart() {
    ItemSelect* const list = current();
    if (!list) return;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointer& finger = input.pointers[0];
    SelectWin& choices = engine_.selectWin();

    if (win_.window.fades()) list->begins = true;
    bool on = false;
    if (!list->pages.empty()) {
        if (!list->running && !list->inCallback && textHasFocus()) list->start();
        list->flags = 0x80;
        list->run();
        const ItemSelect::Page& page = list->currentPage();
        if (textHasFocus() && engine_.script().marks.swipe == 0 && (input.device == Device::Touch || input.device == Device::Mouse) &&
            (onShow(win_.window) || choicesOrStays())) {
            // (Also one that is hidden.)
            for (const ItemSelect::Item& item : page.items) {
                const ItemSelect::Box box{static_cast<int>(item.x), static_cast<int>(item.y), static_cast<int>(item.width),
                                          static_cast<int>(item.height)};
                if (pointerIn(win_, box, finger.position)) on = true;
            }
        }
        if (list->decided != ItemSelect::kNothing) {
            on = true;
            keys.ctrlOff = 2;
        }
        if (input.device == Device::Touch) {
            for (const ItemSelect::Box& place : places_[static_cast<size_t>(engine_.options->shortcutMenu - 1)]) {
                if (place.w == 0) continue;
                const bool touches = (finger.down && !finger.used) || (finger.tap && !finger.used && !finger.usedTap);
                if (touches && fingerIn(win_, place, finger.position)) on = true;
            }
        }
        if (choices.startedWithParents()) {
            list->task = &choices;
        } else if (!engine_.script().mayShorten()) {
            list->task = &win_;
        } else {
            on = false;
            list->task = &engine_.script();
        }
    }
    // The window takes the input while the pointer is on one of its buttons.
    if (win_.takesInput != on) {
        win_.takesInput = on;
        engine_.tasks->findActive();
    }
    if (list->decided != ItemSelect::kNothing) {
        keys.use(keys.held);
        if (finger.down || finger.tap || finger.flick.x != 0.0f || finger.flick.y != 0.0f) finger.used = true;
    }
}

// ---- an item's frame: CARTAGRA.exe 0x1403c01f0 -----------------------------------------------------------------------

// Whether the line on show was read, looked up while no text is on show (then the next one counts) or a state is put back; the
// answer stands while the player reads. Like Script::lineRead(), but Ctrl doesn't count where skipping is forbidden.
void MessageButtons::updateLineRead() {
    Script& script = engine_.script();
    if (!script.restoringOrLoaded() && win_.textOnShow) return;
    if (!engine_.tasks->anyTask(TaskRule::NoSkipping) && script.variable(kVarNoSkipping) == 0 && engine_.input->keys.isHeld(kCtrl)) {
        lineRead_ = true;
        return;
    }
    const ReadFlags& flags = engine_.scriptMachine().readFlags;
    lineRead_ = false;
    if (script.lastNumber >= 0 && script.lastScript >= 0) {
        lineRead_ = flags.isRead(script.lastScript, script.lastNumber);
    } else if (script.nextNumber >= 0 && script.nextScript >= 0) {
        lineRead_ = flags.isRead(script.nextScript, script.nextNumber);
    }
}

// The answer under the cursor was taken before (its text is read); false without choices.
bool MessageButtons::chosenAnswerRead() const {
    SelectWin& choices = engine_.selectWin();
    if (!choices.startedWithParents()) return false;
    const Context& main = engine_.script().context();
    int32_t number = choices.itemUnderCursor().choice.value2;
    if (number == -2) number = main.textNumber;
    if (number == -1) number = 0;
    return engine_.scriptMachine().readFlags.isRead(main.scriptNumber(), number);
}

bool MessageButtons::mayBeUsed(const ItemSelect::Item& item) {
    Script& script = engine_.script();
    const RunMarks& marks = script.marks;
    const Keys& keys = engine_.input->keys;
    const auto mayJump = [&] { return !engine_.tasks->anyTask(TaskRule::NoSaving) && marks.mayBeSaved != 0; };
    switch (item.choice.value2) {
    case kSkip: {
        const bool runs = runsThrough() || (win_.maySkipFastest() && 0.0 < win_.fastSkipFor);
        if (!marks.fastestSkip && runs &&
            (keys.isHeld(Action::SkipWhileHeld) || keys.isHeld(Action::FastestSkipWhileHeld) || keys.isHeld(kCtrl)))
            return false;
        return engine_.options->skipAll == 1 || lineRead_ || chosenAnswerRead();
    }
    case kGoBack: {
        if (marks.rewindMode != 0 || marks.fastestRewind != 0) return true;
        bool back = mayGoBack_;
        if (!onShow(win_.window)) back = script.mayGoBack();
        if (engine_.systemMenu().startedWithParents()) back = script.somethingToGoBackTo();
        // While a state is put back it isn't switched on again.
        return back && (item.usable || !script.restoringOrLoaded());
    }
    case kLastChoice:
        return (0 < script.undo.count || script.context().undoPending != 0) && mayJump();
    case kNextChoice:
        if (script.restoringOrLoaded() || !win_.blockUnreadKnown) return nextCouldBeUsed_;
        return !win_.blockUnread && mayJump();
    case kVoice: {
        if (engine_.selectWin().startedWithParents()) return false;
        if ((engine_.options->skipAll == 1 || lineRead_) &&
            (script.maySkipScene() || keys.isHeld(Action::SkipWhileHeld) || keys.isHeld(Action::FastestSkipWhileHeld) ||
             keys.isHeld(Action::SkipSwitch) || keys.isHeld(Action::FastestSkipSwitch) || marks.fastestSkip))
            return false;
        if (!win_.textOnShow) return false;
        const bool stands = !runsThrough() && script.rewindRequest < 3 && marks.rewindMode == 0;
        return 0 < script.context().voice && stands;
    }
    case kSave:
    case kLoad:
        return script.variable(kVarNoSaving) == 0 && script.variable(kVarBehindDialogs) == 0 && script.variable(kVarNoSavingQuietly) == 0;
    default: return true;
    }
}

void MessageButtons::itemFrame(ItemSelect::Item& item) {
    if (item.choice.value == kBar) {
        // The buttons the player has switched on, in their order; the item shows the one of its number.
        const std::vector<int>& own = engine_.options->own;  // [0] is the window's picture
        if (own.size() < 1 + static_cast<size_t>(kButtons)) fail("Luca System: the settings have no switches for the message window's buttons");
        item.hidden = true;
        int count = 0;
        for (int i = 0; i < kButtons; ++i) {
            if (own[1 + static_cast<size_t>(i)] == 0) continue;
            if (item.index != count++) continue;
            item.hidden = false;
            const int button = kBarOrder[static_cast<size_t>(i)];
            const float row = static_cast<float>(kStripHeight * kStripOf[static_cast<size_t>(button)]);
            item.normal->sourceY = item.over->sourceY = item.pressed->sourceY = row;
            item.choice.value2 = button;
            break;
        }
    }
    updateLineRead();

    Script& script = engine_.script();
    const RunMarks& marks = script.marks;
    const Keys& keys = engine_.input->keys;
    const int button = item.choice.value2;
    item.usable = mayBeUsed(item);
    if (button == kNextChoice) nextCouldBeUsed_ = !item.hidden && item.usable;

    // While the text is skipped nothing can be used but the button that ends it; by a swipe not even that.
    const bool skips = script.maySkipScene() || marks.skipping || marks.fastestSkip || keys.isHeld(Action::FastestSkipWhileHeld);
    if (((skips && button != kSkip) || marks.swipe != 0) && win_.maySkipFastest() && !activeSkipsOn(engine_)) item.usable = false;
    if (button != kGoBack && keys.isPressed(Action::FastestRewindSwitch)) item.usable = false;
    // Nor while it goes back.
    if (marks.rewindMode != 0 || marks.fastestRewind != 0) {
        if (button != kGoBack) item.usable = false;
        return;
    }
    const bool stepDue = keys.isHeld(Action::RewindWhileHeld) && kRewindEvery <= engine_.clock->counter() - win_.rewindSince;
    const bool fastest = keys.isHeld(Action::FastestRewindWhileHeld) &&
                         skipStepMs(0.0, engine_.options->skipSpeed, skipCurveFor(engine_.game)) <= win_.fastRewindFor;
    if ((stepDue || fastest || script.rewindRequest >= 3) && !engine_.tasks->anyTask(TaskRule::NoRewinding)) item.usable = false;
}

// ---- drawing ---------------------------------------------------------------------------------------------------------

// CARTAGRA.exe 0x1403c0960.
void MessageButtons::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const Script& script = engine_.script();
    const RunMarks& marks = script.marks;
    const int button = item.choice.value2;
    const bool lit = (button == kSkip && (marks.skipAsked || marks.fastestSkip)) ||
                     (button == kGoBack && (marks.fastestRewind != 0 || marks.rewindMode != 0)) || (button == kAuto && marks.autoMode != 0);
    const bool speaks = engine_.sound->voice(0).busy();  // [0x140fe0c94]
    if (voiceLit_ == 1 && speaks) voiceLit_ = 2;
    if (voiceLit_ == 2 && !speaks) voiceLit_ = 0;
    item.normal->color.fill(lit || (button == kVoice && 0 < voiceLit_) ? kBright : kDim);

    bool pointed = false;
    if (!item.hidden && item.usable) {
        pointed = (item.touched && !runsThrough() && script.rewindRequest < 3 && marks.rewindMode == 0 && !win_.window.fades()) ||
                  ((cursor.waits != 0.0f || item.page->list.decided != ItemSelect::kNothing) && item.index == cursor.item);
    }
    const auto strength = [&] {  // 0x1400b4b90
        const int alpha = (item.usable ? item.alpha : item.greyAlpha).now(engine_) * item.page->drawnAlpha / 0xff;
        return item.page->strength.now(engine_) * alpha / 0xff;
    };
    item.normal->draw(strength());
    if (pointed && !lit) item.over->draw(strength());
}

// CARTAGRA.exe 0x1403c1770 behind the bar, 0x1403c15b0 behind the row (Page::beforeDraw): a darker corner of the window. It is as
// much fainter as the window over it is opaque, so that both together look the same.
void MessageButtons::drawBack(Set set) {
    if (win_.look().textHasOwnPlace()) return;
    const int most = kBackAlpha[static_cast<size_t>(set)];
    int alpha = most;
    if (onShow(win_.window)) {
        int window = engine_.options->windowTransparency;
        if (choicesOrStays()) window = win_.window.alpha.value() * window / 0xff;
        alpha = backAlpha(window, most);
        if (alpha <= 0) return;
    }
    Image& back = *backs_[static_cast<size_t>(set)];
    // (Both stand as high as the bar's is tall, exe.)
    back.setPlace(engine_.width - static_cast<int>(back.width), engine_.height - static_cast<int>(backs_[kBar]->height));
    back.drawPlain(alpha * 0xff / most);
}

int MessageButtons::backAlpha(int window, int most) {
    if (window >= most) return 0;
    const int both = window + most;
    if (both == 0) return 0;
    const int alpha = ((most - window) * both - window + most) / both;
    return alpha > 0xff || alpha > most ? most : alpha;
}

// ---- a button is chosen: CARTAGRA.exe 0x1403c0b90 ---------------------------------------------------------------------

void MessageButtons::playSound(int id) { engine_.sound->playSystem(id); }  // 0x1400f4ec0

// False between two messages that follow each other: the text has the input, but no message waits. While the text runs by itself
// it may be left all the same.
bool MessageButtons::mayLeaveText() const {
    const RunMarks& marks = engine_.script().marks;
    if (win_.held == 0 && win_.marks.finish && (engine_.script().hasFocus() || win_.hasFocus()))
        return marks.rewindMode != 0 || marks.skipping || marks.skipAsked;
    return true;
}

void MessageButtons::openSaves(int mode) {
    playSound(kOpenSound);
    // Skipping ends, unless the page belongs to the system menu, which has seen to that.
    if (engine_.saveLoad().parent() != &engine_.systemMenu() && !activeSkipsOn(engine_)) engine_.script().stopSkipping();
    engine_.saveLoad().startWithMode(mode);
}

void MessageButtons::jump(Button which) {
    RunMarks& marks = engine_.script().marks;
    const bool forward = which == kNextChoice;
    if (!engine_.script().hasFocus() && !win_.hasFocus()) {
        playSound(kOpenSound);
        (forward ? nextChoiceAsked : lastChoiceAsked) = true;
        return;
    }
    if (marks.rewindMode != 0) {
        (forward ? win_.asked.jumpForward : win_.asked.jumpBack) = 1;
        marks.rewindMode = 0;
        playSound(kOpenSound);
        return;
    }
    if (win_.held == 0 && win_.marks.finish && !marks.skipping && !marks.skipAsked) return;
    playSound(kOpenSound);
    if (forward) win_.askJumpForward();
    else win_.askJumpBack();
}

// Item::mayDecide: always false, the list goes on.
bool MessageButtons::decide(ItemSelect::Item& item) {
    RunMarks& marks = engine_.script().marks;
    const bool usualSpeed = engine_.options->skipSpeed == 8;
    switch (item.choice.value2) {
    case kGoBack:
        playSound(kSwitchSound);
        marks.skipAsked = marks.fastestSkip = false;
        if (!engine_.script().hasFocus() && !win_.hasFocus() && !win_.runsDuring[2]) {
            goBackAsked = true;
        } else {
            int32_t& mode = usualSpeed ? marks.rewindMode : marks.fastestRewind;
            mode = mode == 0 ? 1 : 0;
        }
        break;
    case kSkip: {
        playSound(kSwitchSound);
        bool& mode = usualSpeed ? marks.skipAsked : marks.fastestSkip;
        mode = !mode;
        marks.rewindMode = marks.fastestRewind = 0;
        break;
    }
    case kAuto:
        engine_.sound->system().play({.id = kAutoSound, .mode = -1});
        if (marks.autoMode == 0) win_.autoSince = engine_.clock->counter() - 0.0;
        marks.autoMode = marks.autoMode == 0 ? 1 : 0;
        break;
    case kSave: openSaves(SaveLoad::kSave); break;
    case kLoad: openSaves(SaveLoad::kLoad); break;
    case kOptions:
        if (!mayLeaveText()) break;
        playSound(kOpenSound);
        engine_.optionsMenu().start();
        break;
    case kExit:
        playSound(kOpenSound);
        engine_.exit().start();
        break;
    case kLastChoice: jump(kLastChoice); break;
    case kNextChoice: jump(kNextChoice); break;
    case kVoice:
        engine_.sound->voice(0).play({.id = engine_.script().context().voice, .mode = -1});
        voiceLit_ = 1;
        break;
    case kLookAtPicture:
        if (!activeSkipsOn(engine_)) engine_.script().stopSkipping();  // 0x1400ede10
        engine_.sound->system().play({.id = kPictureSound, .mode = -1});
        engine_.screen().evScroll().open(1);
        break;
    case kLog:
        if (!mayLeaveText()) break;
        playSound(kOpenSound);
        if (marks.rewindMode == 0) {
            engine_.messageLog().open(true);
        } else {
            win_.asked.log = 1;
            marks.rewindMode = 0;
        }
        break;
    case kSystemMenu:
        marks.skipAsked = marks.fastestSkip = false;
        engine_.systemMenu().start();
        break;
    default: break;
    }
    return false;
}

std::unique_ptr<MessageButtons> makeMessageButtons(MessageWin& window, Engine& engine) {
    return engine.game == LucaGame::Cartagra ? std::make_unique<MessageButtons>(window, engine) : nullptr;
}

}  // namespace nyan::luca
