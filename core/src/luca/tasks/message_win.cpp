// The message window, first half (task::cMessageWin, Kanon.exe 0x1401cdb10 to 0x1401d6c00): INIT, the slots that run once a
// frame, the small questions in front of them, and the beginning of its MAIN (0x1401d0a80). tasks/message_win.hpp
// has the class, private/docs/luca-trace/tasks-message-1.md the table of what is ported and what is not.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace nyan::luca {

namespace {

constexpr int32_t kVarAutoStays = 26003;       // "go on" doesn't end the auto mode, and its key is off
constexpr int32_t kVarNoSaving = 26007;
constexpr int32_t kVarNothingBack = 26008;
constexpr int32_t kVarNoSkip = 26013;
constexpr int32_t kVarBehindDialogs = 26019;
constexpr int32_t kVarRestLater = 26020;
constexpr int32_t kVarPagesByThemselves = 26025;
constexpr int32_t kVarKeepsOpen = 26036;
constexpr int32_t kVarOpenFrames = 30013;   // the window opens in so many frames less one; 0 = 20

constexpr double kRewindEvery = 12.0;      // frames a held key waits between two steps back: 0x1404a5530
constexpr float kSwipeStepEvery = 700.0f;  // ms between two steps of a swipe that is not at its end: 0x1404a58b8
constexpr float kLongPress = 40.0f;        // units a finger rests on the window to switch the auto mode: 0x1404a575c
constexpr float kSwipeGoesOn = 10.0f;      // pixels a frame: 0x1404a56f8, and -10.0 at 0x1404a5a00

// A picture is on show: 0x140032170 (as in message_win_draw.cpp).
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

// The one of two movements that is larger, whatever its direction; the first if they are alike. Written out in 0x1401cdb50
// wherever a flick's direction is asked.
float larger(float a, float b) { return std::fabs(a) < std::fabs(b) ? b : a; }

// The pointer in whole pixels in an area of the task: 0x1401de1f0 (as mouseIn() of item_select_main.cpp, which is not
// to be had from here).
bool pointerIn(const Task& task, const ItemSelect::Box& area, Point at) {
    const float tx = task.x(), ty = task.y();
    const float dx = task.drawnX != nullptr ? task.drawnX->value() : 0.0f, dy = task.drawnY != nullptr ? task.drawnY->value() : 0.0f;
    const float px = static_cast<float>(static_cast<int>(dx + tx + static_cast<float>(static_cast<int>(at.x))));
    const float py = static_cast<float>(static_cast<int>(dy + ty + static_cast<float>(static_cast<int>(at.y))));
    const float x = static_cast<float>(area.x) + tx, y = static_cast<float>(area.y) + ty;
    return !(px < x) && !(static_cast<float>(area.w) + x <= px) && !(py < y) && py < static_cast<float>(area.h) + y;
}

int languageOf(const Engine& engine) { return static_cast<int>(engine.language); }
// The exe reads its tables by language with "below 3, else 0".
size_t tableLanguage(const Engine& engine) {
    const int language = languageOf(engine);
    return language >= 0 && language < 3 ? static_cast<size_t>(language) : 0;
}

}  // namespace

// Kanon.exe 0x1401cd450 (CARTAGRA.exe 0x140230160). TODO: only what the members need to exist; the values the exe's constructor
// gives the fields were not compared (it lies before 0x1401cdb10).
MessageWin::MessageWin(Engine& engine)
    : Task(*engine.tasks),
      texts(engine),
      window(engine),
      buttons(engine),
      engine_(engine),
      rules_(messageWinRulesFor(engine.game)) {
    // Kanon.exe 0x1401cd450, after the members' constructors. The members from +0x27c10 on (pictures, two picture lists,
    // an ImageRef, a pImage, an ImageList, the three records at +0x41fc0) are the game's own look: makeLook() and the
    // functions from 0x1403505e0 on. TODO 0x1401cd450: they have no members here until that class is ported.
    const double now = engine.clock->counter();  // 0x14170b1d8
    rewindSince = now;                 // +0x2138
    signSince = now;                   // +0x24db0
    value24db8 = now;                  // +0x24db8
    autoSince = now;                   // +0x24dc0
    laidOutAt = now;                   // +0x24dc8
    // +0x24e98, +0x24ec0 and a third one at +0x24ef0 that nothing else names: timers, made with the time of day and not
    // started.
    value24f20 = now;                  // +0x24f20
    marks = MessageMarks{};            // +0x24f33: 01 01 00 01, +0x24f37 = 0
    marks.undo = true;
    marks.wait = true;
    marks.cont = false;
    marks.finish = true;
    marks.log = false;
    messageBegan = now;                // +0x25840
    blockBegan = now;                  // +0x25848
    stackSize = 0x40000;               // +0xe0
    asksOnce = true;                   // +0xda
    blockNumbers.fill(-1);             // +0x25748: sixteen times -1 (0x1404a6960)
    // Written as 0 and so by their declarations: +0x20bc, +0x20ac to +0x20b8, +0x20d8, +0x212c, +0x24f4e, +0x210c, +0x25788
    // to 8b, +0x2130, +0x24f30, +0x24f2f, +0x2578f, +0x20a0, +0x2114 to +0x211a, +0x25828, +0x2582c, +0x24f32, +0x24f4b,
    // +0x24f38, +0x27c08 to 0a.
}

// Slot 0, 0x1401cdb10: the destructor 0x1401cd1e0, which gives back the members.
MessageWin::~MessageWin() = default;

RunMarks& MessageWin::runMarks() { return engine_.script().marks; }

// 0x1401cd030 / 0x14022fc90.
bool MessageWin::menuAsked() const {
    return asked.log != 0 || asked.menu != 0 || asked.quickSave != 0 || asked.manual != 0 || asked.quickLoad != 0 ||
           asked.jumpForward != 0 || asked.jumpBack != 0;
}

// 0x1401cd020: the first four of them.
void MessageWin::forgetAsked() { asked.log = asked.menu = asked.quickSave = asked.manual = 0; }

// 0x1401cd0a0 / 0x14022fd00.
bool MessageWin::pageWaits() {
    if (!reveals[0].waiting() || pageMode != 0) return false;
    Text& text = texts[languageOf(engine_)];
    return text.height < text.textHeight();
}

bool MessageWin::windowHidden() { return engine_.images->lookingAtCg; }

// ---- INIT -----------------------------------------------------------------------------------------------------------

// Slot 11, 0x1401d0790.
void MessageWin::init() {
    const Style& style = *engine_.style;
    for (int language = 0; language < 3; ++language) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts[language];
        text.create(style.textWidth[l], 0x20, style.keptLines << 5, 0);
        text.lineSpacing = style.lineSpacing[l];
        const int height = (style.textSize[l] + style.lineSpacing[l]) * style.textLines[l] - style.lineSpacing[l];
        text.height = height;
        text.fullHeight = height;
        // TODO: the text's +0x2dd = 1 (0x1401d07e6 and its two twins): TextLayout has no field named for it.
        text.paletteColours = palette.data();
        text.language = language;
    }
    boxLines = 0x20;
    pageMode = 0;
    state = kNone;
    nameShown = 0;
    value2120 = 0x10;
    value211c = 0x10;
    held = 0;
    letters = 0;
    value2110 = 0;
    textOnShow = false;

    // The three places a finger can be: above the window, and twice the window.
    const float top = static_cast<float>(style.windowTop[tableLanguage(engine_)]);
    areaBoxes[0] = {0.0f, 0.0f, static_cast<float>(width), top};
    areaBoxes[2] = {0.0f, top, static_cast<float>(width), static_cast<float>(height) - top};
    areaBoxes[1] = areaBoxes[2];
    for (int place = 0; place < 3; ++place) {
        // 0x14003e190 keeps the address of the box, which slot 22 changes with the language.
        TouchAreas::Area area;
        area.id = place;
        area.box = [this, place] { return areaBoxes[static_cast<size_t>(place)]; };
        areas.add(std::move(area));
    }
    // (0x141640625, Style +0x4d5: a thread of the window's own at +0x22e10 is started, 0x140287c10. No exe sets the mark:
    // not ported. TODO if a game's data sets it.)
    makeLook();
}

// Slot 14, 0x1401d0a70.
void MessageWin::onStart() {
    forgetAsked();
    applyTextOptions();
}

// Slot 15, 0x1401d0390.
void MessageWin::afterFibers() {
    if (ranWhenBegun && runMarks().runMode == RunMarks::kNone) ranWhenBegun = false;
}

// The script shows something, or its ClearSave does: the first test of slots 1 and 22.
static bool scriptShows(Engine& engine) {
    Script& script = engine.script();
    return script.startedWithParents() && (script.context().line != 0 || engine.clearSave().startedWithParents());
}

// Slot 1, 0x1401d0180.
void MessageWin::beforeFibers() {
    pageScroll.stepsWhenRead = false;
    pageScroll.step(engine_.motion, engine_.motionRules, -1);
    if (!scriptShows(engine_) && !runsDuring[1]) return;

    Script& script = engine_.script();
    // A save may be made here: no task forbids it and the script doesn't.
    // The last test is 0x14008fa90 of 0x1416406b8 (Style +0x568): variable 30003 while the script runs, as message_win_draw.cpp
    // reads it for the jump question. Slot 22 sets the mark without it.
    bool may = false;
    if (!startsScript && !engine_.tasks->anyTask(TaskRule::NoSaving) && script.variable(kVarNoSaving) == 0)
        may = script.variable(kVarJumpGoal) != 0;
    runMarks().mayBeSaved = may ? 1 : 0;

    // (With the developers' switch 0x140583b0c at 2 the loudness of the voice that plays is read from its decoder into
    // voiceLevel, +0x20e4. Not ported: only the debug options set the switch.)
}

// Slot 68, 0x1401d03b0: another language. The text on show is there at once in the new one, up to the page it was at.
void MessageWin::onLanguageChange() {
    Script& script = engine_.script();
    const int language = languageOf(engine_);
    Text& text = texts[language];
    if (!reveals[0].running()) {
        if (pageScroll.stepsWhenRead) pageScroll.step(engine_.motion, engine_.motionRules, -1);
        if (pageScroll.value() == 0.0f && !moreLines && (pageMode != 0 || text.textHeight() <= text.height)) {
            moreLines = false;
            return;
        }
    }
    pageScroll.put(0.0f);
    firstLine = 0;
    const int lines = lineCounts[static_cast<size_t>(language)];
    const int perPage = pageMode != 0 ? -1 : linesPerPage[tableLanguage(engine_)];
    if (lines != 0) {
        const bool wasTyped = typed();
        showAll(true);
        bool done = false;
        if (!engine_.style->value2615) {
            reveals[0].start(text, 0, lines, perPage, -1);
        } else {
            reveals[0].start(text, 0, lines, perPage, typingSpeed != 0 ? typingSpeed : -1);
            if (script.variable(kVarPagesByThemselves) == 0 && perPage < lines) {
                if (wasTyped) {
                    // The last page: the lines before it are scrolled away.
                    endPageWait();
                    firstLine = text.lineCount - linesPerPage[tableLanguage(engine_)];
                    int pixels = 0;
                    const int spacing = engine_.style->lineSpacing[tableLanguage(engine_)];
                    for (int i = 0; i < firstLine; ++i)
                        pixels += text.lineHeightOf(linesPerPage[tableLanguage(engine_)] + i) + spacing;  // 0x14017b0f0 on the line
                    pageScroll.put(static_cast<float>(pixels));
                }
                done = true;
            }
        }
        if (!done) {
            if (held == 0 || (wasTyped && script.variable(kVarPagesByThemselves) != 0))
                endPageWait();
            else
                showAll(true);
        }
    }
    pageWaited = 0.0f;
    moreLines = reveals[0].waiting() && firstLine < text.lineCount - linesPerPage[tableLanguage(engine_)];
}

// ---- slot 22: the player's input becomes the script's marks ---------------------------------------------------------

// Slot 22, 0x1401cdb50.
void MessageWin::frameStartSecond() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& pointers = input.pointers;
    Pointer& finger = pointers[0];
    const Options& options = *engine_.options;
    const double now = engine_.clock->counter();
    const auto ms = [this] { return engine_.clock->time().milliseconds(); };
    const auto var = [&script](int32_t number) { return script.variable(number); };
    const auto useHeld = [&keys](uint64_t which) { keys.use(which & keys.held); };
    const auto hidden = [this] { return engine_.images->lookingAtCg; };
    SelectWin& choice = engine_.selectWin();

    ranDuring = {runsDuring[1], runsDuring[2], goesOnUnheld};
    pageScroll.stepsWhenRead = false;
    pageScroll.step(engine_.motion, engine_.motionRules, -1);
    if (!scriptShows(engine_) && !runsDuring[1]) return;

    // ---- the buttons on the window
    bool onButton = false;
    if (!buttons.pages.empty()) {
        bool noFocus = false;
        if (!buttons.running && !buttons.inCallback) {
            if (script.hasFocus() || hasFocus() || choice.hasFocus())
                buttons.start();
            else
                noFocus = true;
        }
        buttons.flags = 0x80;
        buttons.run();
        ItemSelect::Page& page = buttons.currentPage();  // 0x140026880
        if ((script.hasFocus() || hasFocus() || choice.hasFocus()) && m.swipe == 0 &&
            (input.device == Device::Touch || input.device == Device::Mouse) && (onShow(window) || choiceNext || staysOpen)) {
            for (const ItemSelect::Item& item : page.items) {
                const ItemSelect::Box box{static_cast<int>(item.x), static_cast<int>(item.y), static_cast<int>(item.width),
                                          static_cast<int>(item.height)};
                if (pointerIn(*this, box, finger.position)) onButton = true;
            }
        }
        if (buttons.decided != ItemSelect::kNothing) {
            onButton = true;
            keys.ctrlOff = 2;
        }
        if (input.device == Device::Touch && buttonAreas.count() != 0 && (pointers.down() || pointers.tapped()) &&
            buttonAreas.under(pointers) >= 0)  // 0x1402a6ac0 on the list
            onButton = true;

        if (choice.startedWithParents()) {
            buttons.task = &choice;
        } else if (script.mayShorten()) {
            onButton = false;
            buttons.task = &script;
        } else {
            buttons.task = this;
        }
        if (options.shortcutMenu == 0) onButton = false;
        // The window takes the input while the pointer is on one of its buttons.
        if (takesInput && !onButton) {
            takesInput = false;
            engine_.tasks->findActive();
        }
        if (!noFocus) {
            if (!takesInput && onButton) {
                takesInput = true;
                engine_.tasks->findActive();
            }
            if (buttons.decided != ItemSelect::kNothing) {
                keys.use(keys.held);
                if (finger.down || finger.tap || finger.flick.x != 0.0f || finger.flick.y != 0.0f) finger.used = true;
            }
        }
    }

    startsScript = false;
    if (script.rewindBegins() ||
        ((!keys.isHeld(Action::RewindWhileHeld) || script.rewindRequest < 2) && m.rewindMode == 0 &&
         (m.swipe > -2 || pointers.rewindAmount(m.swipe != 0) < 1.0f)) ||
        !m.canGoBack || var(kVarNothingBack) != 0)
        rewindSince = now;

    if (!script.jumping() && question == kNoQuestion && !quiet) {
        Fader<int>& sign = engine_.app().waitingSign();
        if (!script.mayShorten()) {
            if (value24f3c != 0 || state == kNew) fadeWaitingSign(sign, engine_.motionRules);
        } else if (!script.restoring && !script.fromSave && (sign.state != Fader<int>::Rising || sign.delay == 0.0f) &&
                   sign.state != Fader<int>::Off) {
            // The exe: +0x70 = 0, +0x38 = 1, state = 0, +0x40 = 0. switchOff() also clears the delay and the length.
            sign.switchOff();
        }
        m.swipeStep = 0;
        if (!engine_.tasks->anyTask(TaskRule::KeepsAutoMode) && !hidden() && var(kVarAutoStays) == 0 &&
            keys.isPressed(Action::GoOn) && m.autoMode != 0) {
            m.autoMode = 0;
            useHeld(keys.of(Action::GoOn));
        }
        if (!onShow(window)) {
            // The window isn't there: its places follow the language.
            const float top = static_cast<float>(engine_.style->windowTop[tableLanguage(engine_)]);
            areaBoxes[0] = {0.0f, 0.0f, static_cast<float>(width), top};
            areaBoxes[1].y = areaBoxes[2].y = top;
            areaBoxes[1].height = areaBoxes[2].height = static_cast<float>(height - static_cast<int>(top));
        }

        const bool focus = script.hasFocus() || hasFocus();
        const bool open = startedWithParents() && focus && !hidden() &&
                          !(engine_.tasks->anyTask(TaskRule::NoSkipping) && engine_.tasks->anyTask(TaskRule::NoRewinding));
        if (open || runsDuring[0] || runsDuring[1] || runsDuring[2]) {
            // How far a swipe has gone, 0 to 1: the drag over 0.8 of half the screen.
            const auto swipeWay = [&] {
                const float drag = finger.down && !finger.used && !finger.usedDrag ? finger.drag.x : 0.0f;
                const float way = std::fabs(drag / (static_cast<float>(engine_.width / 2) * engine_.style->swipeScale));
                return way <= 1.0f ? way : 1.0f;
            };
            // A step is due: at the end of the way every frame, before it the slower the shorter the way.
            const auto stepDue = [&](float way) {
                return static_cast<double>(kSwipeStepEvery - (1.0f - (way - 1.0f) * (way - 1.0f)) * kSwipeStepEvery) <
                       swipeStepped.elapsed(ms());
            };
            const auto askHistoryAhead = [&script] {
                script.readsHistoryAhead = true;
                script.historyPlace = script.history.count + 1;
                script.rewindRequest = 3;
            };

            // ---- a swipe that skips
            bool skips = false;
            if (focus || m.swipe != 0) {
                const float amount = pointers.skipAmount(m.swipe != 0);
                if (amount != 0.0f && var(kVarNoSkip) == 0) {
                    skips = true;
                    if ((focus || runsDuring[1]) && m.swipeStep == 0 && !m.filmRuns) {
                        m.swipeStep = 1;
                        const float way = swipeWay();
                        if (runsDuring[1] || options.skipAll == 1 || (options.skipAll == 0 && script.lineRead())) {
                            bool step = m.swipe < 1;
                            if (!step && options.skipAll != 2) step = stepDue(way) || way == 1.0f;
                            if (step) {
                                m.finishText = 1;
                                if (reveals[0].waiting()) finishNextPage = 1;
                                swipeStepped.restart(ms());
                                if (m.swipe == 0) swipeBegan.restart(ms());
                                if (m.swipe < 0) {
                                    if (script.rewindRequest > 1) script.startReadingAhead(true);
                                    m.swipe = 1;
                                } else {
                                    m.swipe = std::min(m.swipe + 1, 2);
                                }
                                if (finger.down || finger.tap) finger.usedTap = true;
                            }
                        }
                    }
                }
            }
            if (!skips) {
                // ---- going back: the keys, or a swipe the other way
                if (script.mayGoBack() && (focus || runsDuring[2]) && !script.restoring && !script.fromSave &&
                    !keys.isHeld(Action::SkipWhileHeld) && !engine_.tasks->anyTask(TaskRule::NoRewinding)) {
                    if (keys.isPressed(Action::RewindSwitch)) {
                        if (held == 0 && m.rewindMode == 0) {
                            askHistoryAhead();
                            m.rewindMode = 1;
                            script.goBack(false);
                            useHeld(keys.of(Action::RewindSwitch));
                            m.skipping = false;
                            m.skipAsked = false;
                        }
                    } else if (m.swipe != 0 ||
                               (!keys.isPressed(Action::RewindWhileHeld) && !keys.isPressedAlone(Action::RewindOnce) &&
                                (!keys.isHeld(Action::RewindWhileHeld) || now - rewindSince < kRewindEvery) &&
                                m.rewindMode == 0)) {
                        if (script.hasFocus() || runsDuring[2] || m.swipe != 0) {
                            const float amount = pointers.rewindAmount(m.swipe != 0);
                            if (amount != 0.0f && m.swipeStep == 0 && script.mayGoBack() && !script.restoring &&
                                !script.fromSave && !keys.isHeld(Action::SkipWhileHeld) && !m.skipping) {
                                ++m.swipeStep;
                                const float way = swipeWay();
                                if (script.rewindRequest == 2 || m.swipe == 0) askHistoryAhead();
                                if (!(m.swipe < 0 && !stepDue(way) && way != 1.0f)) {
                                    script.goBack(false);
                                    swipeStepped.restart(ms());
                                    if (m.swipe == 0) swipeBegan.restart(ms());
                                    m.swipe = m.swipe < 0 ? std::max(m.swipe - 1, -2) : -1;
                                }
                            }
                        }
                    } else {
                        script.setRunMode(RunMarks::kNone);
                        if (state >= 0) {
                            if (keys.isPressed(bit(Key::Left))) input.hideCursor();  // 0x1402856c0
                            const bool once = keys.isPressed(Action::RewindWhileHeld) || keys.isPressedAlone(Action::RewindOnce);
                            if (script.rewindRequest == 2 || once) askHistoryAhead();
                            script.goBack(false);
                        }
                    }
                }
                if (m.finishText != 0) m.finishText = 0;
            }
            if (m.swipe != 0) buttons.begins = true;

            // ---- skip mode: a flick or its key
            if (!engine_.tasks->anyTask(TaskRule::NoSkipMode) && !(m.skipping && m.skipAsked) &&
                (!choice.startedWithParents() || choice.notChoosing()) && !hidden() &&
                (options.skipAll == 1 || (options.skipAll == 0 && script.lineRead())) && (focus || runsDuring[1])) {
                if (pointers.skipFlick()) {
                    m.skipAsked = true;
                    m.rewindMode = 0;
                    if (finger.down && !finger.used) m.swipe = 2;
                }
                if (keys.isPressed(Action::SkipSwitch) && !keys.isHeld(Action::RewindWhileHeld)) {
                    m.skipAsked = true;
                    m.rewindMode = 0;
                    useHeld(keys.of(Action::SkipSwitch));
                }
            }

            // ---- rewind mode: a flick the other way or its key
            if (script.mayGoBack() && (focus || runsDuring[2])) {
                bool flick = false;
                if (!script.mayShorten() && pointers.flickOverMessage() && (options.dragReversed == 0 || options.dragReversed == 1) &&
                    !finger.used && !finger.usedFlick) {
                    const float sideways = larger(finger.movement.x, finger.mean.x);
                    const float upright = std::fabs(finger.mean.y) <= std::fabs(finger.movement.y) ? finger.movement.y : finger.mean.y;
                    if (!(std::fabs(sideways) < std::fabs(upright)))
                        flick = options.dragReversed == 0 ? finger.flick.x < 0.0f : finger.flick.x > 0.0f;
                }
                if ((flick || (keys.isPressed(Action::RewindSwitch) && !keys.isHeld(Action::SkipWhileHeld))) && m.rewindMode == 0) {
                    m.rewindMode = 1;
                    m.skipping = false;
                    m.skipAsked = false;
                    pointers.useFlick();
                    useHeld(keys.of(Action::RewindSwitch));
                    if (finger.down && !finger.used) m.swipe = 2;
                }
            }
        }

        // ---- the auto mode: its key, or a finger that rests on the window
        if (startedWithParents() && focus && !hidden() && m.swipe == 0 && m.windowBusy == 0 && var(kVarAutoStays) == 0 &&
            !m.skipping && m.rewindMode == 0) {
            bool toggle = false;
            const Point place = finger.earlyFlick.x == 0.0f && finger.earlyFlick.y == 0.0f ? finger.position : finger.quickPlace;
            if (!finger.used && areas.at(place) == 1) {
                const bool rests = !(finger.stillFor < kLongPress) && !finger.used && !finger.usedLongPress &&
                                   !(input.device == Device::Mouse && options.gestures == 0);
                // (0x1400a1180 writes a line to the developers' console when the finger has rested that long.)
                toggle = rests && !(choice.startedWithParents() && (!choice.usesPhases || choice.phase() == Task::Phase::Run));  // 0x14017b680
            }
            if (!toggle) toggle = keys.isPressedAlone(Action::AutoMode);
            if (toggle) {
                const bool on = m.autoMode == 0;
                if (on) autoSince = now;
                m.autoMode = on ? 1 : 0;
                pointers.use(0);
                useHeld(keys.of(Action::AutoMode) | 0x2020);
            }
            // (A demo, 0x140593b42, turns the auto mode on by itself when nothing was pressed for a while; players have no
            // such start. Not ported.)
        }

        // ---- the quick save
        if (startedWithParents() && focus) {
            const Following next = following();
            if (!next.closes || goesOnUnheld) {
                if ((keys.isPressedAlone(Action::QuickSave) || asked.quickSave != 0) && !pointers.down() &&
                    ((textOnShow && state != kNew && state != kLaidOut && !m.skipping && m.rewindMode == 0 && !quiet) ||
                     goesOnUnheld) &&
                    !engine_.tasks->anyTask(TaskRule::NoMenus) && var(kVarBehindDialogs) == 0) {
                    if (!marks.wait && marks.cont && !voiceFollows && !choiceFollows && !goesOnUnheld) {
                        // The block goes on by itself: it is finished first, and the save comes when it waits.
                        if (!menuAsked()) {
                            asked.quickSave = 1;
                            script.setRunMode(RunMarks::kFinish);
                        }
                    } else {
                        asked.quickSave = 0;
                        engine_.saveDataMan().quickSave();
                        useHeld(keys.of(Action::QuickSave));
                    }
                }
                // (The developers' switch 0x140583b0c at 2 and 3: two keys change the loudness or the pause of the voice on
                // show in the tables 0x140f60150 and 0x140f601b0 and play it again. Not ported.)
            }
        }

        // ---- a swipe ends, or changes its mind
        const float sideways = larger(finger.movement.x, finger.mean.x);
        // The modes a swipe has started end when the finger goes the other way, or stops going on at all.
        const auto keepsOn = [&](bool forward, bool letGo) {
            const int direction = options.dragReversed;
            if (direction != 0 && direction != 1) return true;
            const bool right = (direction == 0) == forward;
            if (letGo) {
                // The finger is up: it has to have been going on, and not be used up.
                if (finger.used) return false;
                return right ? kSwipeGoesOn <= sideways : sideways <= -kSwipeGoesOn;
            }
            return right ? !(sideways < kSwipeGoesOn) : !(-kSwipeGoesOn < sideways);
        };
        const auto flicksOn = [&] {
            const float upright = std::fabs(finger.mean.y) <= std::fabs(finger.movement.y) ? finger.movement.y : finger.mean.y;
            return std::fabs(upright) <= std::fabs(sideways) && finger.earlyFlick.x != 0.0f;
        };
        if (!pointers.down()) {
            if (m.swipe != 0 && !(!finger.used && !finger.usedFlick && flicksOn())) {
                if (m.skipping && !keepsOn(true, true)) m.skipping = false;
                if (m.skipAsked && !keepsOn(true, true)) m.skipAsked = false;
                if (m.rewindMode != 0 && !keepsOn(false, true)) m.rewindMode = 0;
            }
            if ((!keys.isHeld(Action::RewindWhileHeld) || m.swipe < 0) && script.rewindRequest > 1)
                script.startReadingAhead(true);  // written out in the exe
            m.swipe = 0;
            m.finishText = 0;
            swipeStepped.restart(ms());
        } else if (m.swipe != 0) {
            if (!(!finger.usedFlick && flicksOn())) {
                if (m.skipping && !keepsOn(true, false)) m.skipping = false;
                if (m.skipAsked && !keepsOn(true, false)) m.skipAsked = false;
                if (m.rewindMode != 0 && !keepsOn(false, false)) m.rewindMode = 0;
            }
        } else {
            swipeStepped.restart(ms());
        }
    }

    // ---- the questions before a jump have been answered
    Dialog& dialog = engine_.dialog();
    if (question == kJumpForward) {
        if (m.runMode == RunMarks::kNextWhole) script.noteRunModeOver();
        m.runMode = RunMarks::kNone;
        if (!dialog.startedWithParents()) {
            if (dialog.answer == 1 && script.blockRead()) quiet = true;
            question = kNoQuestion;
        }
    }
    if (question == kJumpBack && !dialog.startedWithParents()) {
        if (dialog.answer == 1 && script.jumpBack()) held = 0;
        question = kNoQuestion;
    }

    runsDuring[0] = false;
    // "Go on" while a text is typed that goes on by itself: the empty texts up to the next message are passed over.
    if (script.goOnAsked() && textOnShow && !marks.wait && marks.cont && typed()) {
        script.findNextText();
        if (script.nextNumber > -1) m.emptyTexts = signOnShow ? 2 : 1;
    }

    m.mayBeSaved = !startsScript && !engine_.tasks->anyTask(TaskRule::NoSaving) && var(kVarNoSaving) == 0 ? 1 : 0;
    // (A demo, 0x140593b42, forbids saving, and the launch flag 4 of 0x141034f28 turns the auto mode on after a while without
    // input. Not ported: players have neither.)

    runsDuring[1] = runsDuring[2] = false;
    if (script.hasFocus() || (onButton && hasFocus())) {
        if (!hidden()) engine_.languageIndicator().nextLanguage(false);  // 0x14009fca0
    }
}

// ---- MAIN -----------------------------------------------------------------------------------------------------------

namespace {
[[noreturn]] void notPortedYet(const char* what) { fail(std::string("luca: message window: not ported yet: ") + what); }
}  // namespace

// The window is stopped (startAsked is off): the first part of 0x1401d0a80, 0x1401d0b93 to 0x1401d0d0e.
void MessageWin::stop() {
    Script& script = engine_.script();
    state = kNone;
    Task::onOpen();  // slot 41 of cTask
    showAll(true);
    if (onShow(window) && !window.fades()) window.fadeOut(0x14, 0);
    if (window.fades() && script.mayShorten()) {
        while (onShow(window)) Fiber::yield();
    }
    // The ten pictures of the faces' group, 0x1413c0710 (Screen +0x80f70 + 80 * 0x1de0).
    Screen& screen = engine_.screen();
    for (int i = 0; i < 10; ++i) screen.picture(screen.rules().groups, i).init();  // 0x140107710
    facesGo = false;
    // TODO: +0x22874 = 0 (a byte inside the name plate at +0x216e8; the header has no field for it yet).
    nameShown = 0;
    textsOff();
    for (int language = 0; language < 3; ++language) texts[language].clear();
    if (notLaidOut) script.context().notAtEnd = true;
    notLaidOut = false;
    voice = 0;
    forgetAsked();
}

// Slot 12, 0x1401d0a80 / 0x140233fb0. script.md 13.15 tells it step by step.
//
// TODO: ported from the exe up to the layout's loop over the languages (0x1401d0a80 to about 0x1401d1040). Everything behind
// it is missing and fails loudly: the layout itself, the typing, states 2 to 4, the page waits, the menus' keys, the reading
// time, parts a) to i) of script.md 13.15, and the end. tasks-message-1.md says where to go on.
void MessageWin::main() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    const auto var = [&script](int32_t number) { return script.variable(number); };

    endsIn = 0;
    autoLeft = 0.0;
    autoFor = -1;
    startAsked = true;
    for (bool first = true;; first = false) {
        if (!startAsked) {
            stop();
            return;
        }
        if (!first) Fiber::yield();
        // (A developers' key, bit 0x4000 of 0x141073f40, writes a line to their console here.)
        if (script.jumping()) continue;

        if (holdsScript == 1 && onShow(window) && !window.fades()) window.fadeOut(0x14, 0);

        // TODO: 0x140ba2880, a mark that only 0x1402b5d90 sets, also keeps the window from doing anything; taken as off.
        const bool held2880 = false;
        if (!(var(kVarBehindDialogs) != 0 || ((question != kJumpForward && question != kJumpBack) && !held2880))) {
            notPortedYet("main, Kanon.exe 0x1401d0a80: the frame while a question is open (script.md 13.15, 'Unless var 26019')");
        }

        const bool restoring = script.restoringOrLoaded();
        if (state != kNew && state != kWhole) {
            // "Go on" has ended the typing without showing the rest: it comes now.
            if (showsRestLater && var(kVarRestLater) != 0) {
                showAll(true);
                showsRestLater = false;
            }
            notPortedYet("main, Kanon.exe 0x1401d0a80 from 0x1401d3664 on: states 2 to 4, the keys, the end of a message");
        }

        // ---- state 1 or -1: the text is laid out
        variable26036 = var(kVarKeepsOpen) != 0;
        typingSpeed = var(kVarTypingSpeed);
        // The message only waits: no text in the language on show, and it goes on without waiting or finishing.
        const std::u16string& shown = toShow[static_cast<size_t>(languageOf(engine_))];
        const bool onlyWaits = shown.empty() && marks.cont && !marks.wait && !marks.finish;
        const double now = engine_.clock->counter();
        messageBegan = now;
        laidOutAt = now;
        if (script.context().shown.index == 0) {
            ranWhenBegun = m.runMode != RunMarks::kNone || m.finishText != 0;
            signOnShow = false;
            blockBegan = now;
            // TODO: +0x24f4c = 0; the header has no field for it yet.
        }
        // The voice before this one still fades out: next frame.
        if (voice > 0 && !script.mayShorten() && engine_.sound->voice(0).allFadingOut()) continue;

        Screen& screen = engine_.screen();
        if (!restoring && (!screen.opening() || screen.takenOver()) && (!screen.opening() || !screen.list().pictureAsked()))
            screen.list().apply();
        applyTextOptions();
        if (!onShow(window) || window.alpha.value() == 0) {
            int frames = var(kVarOpenFrames);
            frames = frames == 0 ? 0x14 : frames - 1;
            script.setVariable(kVarOpenFrames, 0);
            if (script.mayShorten() || script.restoringOrLoaded() || script.fromSave) frames = 0;
            window.show(frames, 0);
        }
        if (engine_.options->skipAll == 0 && !script.lineRead()) {
            m.skipAsked = false;
            m.skipping = false;
        }
        (void)onlyWaits;
        notPortedYet("main, Kanon.exe 0x1401d0a80 from 0x1401d1040 on: the layout of the three languages and the typing");
    }
}

}  // namespace nyan::luca
