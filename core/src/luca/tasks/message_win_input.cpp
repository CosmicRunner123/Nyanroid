// The message window's input (task::cMessageWin): slot 22, which once a frame turns the player's input into the script's RunMarks for
// skipping, going back and the auto mode, and asks for quick saves; and slot 1, which says before that whether saving is allowed.
// Kanon.exe 0x1401cdb50 and 0x1401d0180, CARTAGRA.exe 0x1402308f0 and 0x140233610, LUNARiA.exe 0x1401cad70, AIR.exe 0x1401d2cb0.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_buttons.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/stage.hpp"

namespace nyan::luca {

namespace {

constexpr EngineVar kVarAutoStays{26003};       // "go on" doesn't end the auto mode, and its key is off
constexpr EngineVar kVarNoSaving{26007};
constexpr EngineVar kVarNothingBack{26008};
constexpr EngineVar kVarNoSkip{26013};
constexpr EngineVar kVarBehindDialogs{26019};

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

// The exe reads its tables by language with "below 3, else 0".
size_t tableLanguage(const Engine& engine) {
    const int language = static_cast<int>(engine.language);
    return language >= 0 && language < int(kMostLanguages) ? static_cast<size_t>(language) : 0;
}

}  // namespace

// The script shows something, or its ClearSave does: the first test of slots 1 and 22.
static bool scriptShows(Engine& engine) {
    Script& script = engine.script();
    return script.startedWithParents() && (script.context().line != 0 || engine.clearSave().startedWithParents());
}

// A save may be made here, as slots 1 and 22 ask it: no task forbids it and the script doesn't.
bool MessageWin::savingAllowed() {
    Script& script = engine_.script();
    if (startsScript || engine_.tasks->anyTask(TaskRule::NoSaving) || script.variable(kVarNoSaving) != 0) return false;
    if (!rules_.savingNeedsRest) return true;
    const Task* const endings = engine_.findTask("task::EndingList");  // CARTAGRA.exe 0x140fa8770
    return !(endings && endings->startedWithParents()) && script.jumpState <= 0 && !quiet;
}

// Slot 1, 0x1401d0180.
void MessageWin::beforeFibers() {
    pageScroll.stepsWhenRead = false;
    pageScroll.step(engine_.motion, engine_.motionRules, -1);
    if (!scriptShows(engine_) && !runsDuring[1]) return;

    Script& script = engine_.script();
    // The last test is 0x14008fa90 of 0x1416406b8 (Style +0x568): variable 30003 while the script runs, as message_win_draw.cpp
    // reads it for the jump question. Slot 22 sets the mark without it.
    runMarks().mayBeSaved = savingAllowed() && script.variable(kVarJumpGoal) != 0 ? 1 : 0;

    // (With the developers' switch 0x140583b0c at 2 the loudness of the voice that plays is read from its decoder into
    // voiceLevel, +0x20e4. Not ported: only the debug options set the switch.)
}

// The set-speed modes that don't go on: their clocks stand still, and with their key let go they are over.
void MessageWin::endFastestModes(bool skip, bool rewind) {
    RunMarks& m = engine_.script().marks;
    const Keys& keys = engine_.input->keys;
    if (skip) {
        fastSkipClock = 0.0;
        if (!keys.isHeld(Action::FastestSkipWhileHeld)) {
            if (fastSkipFor != 0.0) m.skipping = false;
            fastSkipFor = 0.0;
        }
    }
    if (rewind) {
        fastRewindClock = 0.0;
        if (!keys.isHeld(Action::FastestRewindWhileHeld)) {
            if (fastRewindFor != 0.0) m.rewindMode = m.fastestRewind = 0;
            fastRewindFor = 0.0;
        }
    }
}

// Not in Kanon.exe: a part of slot 22 in LUNARiA.exe 0x1401cad70 (from 0x1401cb688 on), AIR.exe 0x1401d2cb0, CARTAGRA.exe 0x1402308f0.
// Skipping and rewinding with keys of their own, a step every so many milliseconds (Options::skipSpeed) and faster the longer it goes on.
bool MessageWin::stepFastestModes(bool focus) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Keys& keys = engine_.input->keys;
    const double passed = engine_.clock->units() * 1000.0 / 60.0;
    // CARTAGRA.exe has the times of the skipping written out without the first wait, and calls 0x14021b0f0, with it, for the rewinding.
    const auto stepMs = [this](double since, bool skips) {
        return skipStepMs(since, engine_.options->skipSpeed, skipCurveFor(engine_.game, skips));
    };

    if (maySkipFastest()) {
        if (keys.isPressed(Action::FastestSkipSwitch)) {
            m.fastestSkip = !m.fastestSkip;
            if (rules_.fastestSkipByPages) keys.use(keys.of(Action::FastestSkipSwitch) & keys.held);
        }
        // Asked anew: a switch that was used up no longer counts, and the clocks go on.
        const bool switched = keys.isPressed(Action::FastestSkipSwitch);
        if (keys.isHeld(Action::FastestSkipWhileHeld) || m.fastestSkip) {
            if (fastSkipFor == 0.0 || keys.isPressed(Action::FastestSkipWhileHeld) || switched) {
                m.finishText = 1;
                fastSkipFor = fastSkipClock = 0.0;
            }
            fastSkipFor += passed;
            const double every = stepMs(fastSkipFor, true);
            if (every <= fastSkipClock) {
                if (rules_.fastestSkipByPages && reveals[0].waiting())
                    finishNextPage = 1;
                else
                    m.finishText = 1;
                fastSkipClock -= every;
            } else {
                fastSkipClock += passed;
            }
            endFastestModes(false, true);
            return true;
        }
        if (fastSkipFor != 0.0) m.skipping = false;
        fastSkipFor = fastSkipClock = 0.0;
    } else {
        endFastestModes(true, false);
    }

    if (!script.mayGoBack() || !(focus || runsDuring[2]) || keys.isHeld(Action::SkipWhileHeld) ||
        keys.isHeld(Action::FastestSkipWhileHeld) || engine_.tasks->anyTask(TaskRule::NoRewinding)) {
        endFastestModes(false, true);
        return false;
    }
    const bool switched = keys.isPressed(Action::FastestRewindSwitch);
    if (switched) m.fastestRewind = m.fastestRewind == 0 ? 1 : 0;
    if (keys.isHeld(Action::FastestRewindWhileHeld) || m.fastestRewind != 0) {
        const bool pressed = keys.isPressed(Action::FastestRewindWhileHeld);
        if (fastRewindFor == 0.0 || pressed || switched) {
            fastRewindFor = fastRewindClock = 0.0;
            if (script.rewindRequest == 2 || pressed) {
                script.readsHistoryAhead = true;
                script.historyPlace = script.history.count + 1;
                script.rewindRequest = 3;
            }
            script.goBack(false);
        }
        fastRewindFor += passed;
        const double every = stepMs(fastRewindFor, false);
        if (every <= fastRewindClock) {
            if (!script.restoring && !script.fromSave) {
                script.goBack(false);
                swipeStepped.restart(engine_.clock->time().milliseconds());
                fastRewindClock -= every;
            }
        } else {
            fastRewindClock += passed;
        }
        rewindSince = engine_.clock->counter() - kRewindEvery;
        return true;
    }
    if (fastRewindFor != 0.0) m.rewindMode = m.fastestRewind = 0;
    fastRewindFor = fastRewindClock = 0.0;
    return false;
}

// Slot 22, 0x1401cdb50; LUNARiA.exe 0x1401cad70, AIR.exe 0x1401d2cb0, CARTAGRA.exe 0x1402308f0. The order is the same in all four:
// set-speed skipping, set-speed rewinding, the swipe that skips, the keys and the swipe that go back, skip mode, rewind mode.
//
// Not ported, because nothing in the exes can bring it about: CARTAGRA.exe's own height of the strip above the window (+0x2998c, only
// ever put back to 0 here), its two notes that a mode was switched on (+0x2e7c8, +0x2e7c9, never read), its quick save after an
// answered question (+0xd70 at 1 and 2, never set for this window), and LUNARiA.exe's second "a tap ends the auto mode" behind the
// switch of that mode, where the first one has used the tap up.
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
    const auto var = [&script](EngineVar number) { return script.variable(number); };
    const auto useHeld = [&keys](uint64_t which) { keys.use(which & keys.held); };
    const auto hidden = [this] { return engine_.images->lookingAtCg; };
    SelectWin& choice = engine_.selectWin();

    if (bar) bar->goBackAsked = bar->nextChoiceAsked = bar->lastChoiceAsked = false;  // what a button asked of the choices
    ranDuring = {runsDuring[1], runsDuring[2], goesOnUnheld};
    pageScroll.stepsWhenRead = false;
    pageScroll.step(engine_.motion, engine_.motionRules, -1);
    if (!scriptShows(engine_) && !runsDuring[1]) return;

    // ---- the buttons on the window
    bool onButton = false;
    if (bar) {
        bar->frameStart();
        onButton = bar->current() != nullptr && takesInput;  // the exe sets both together
    } else if (!buttons.pages.empty()) {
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

    if (rules_.jumpNotesUnread) blockUnread = blockUnreadKnown = false;
    startsScript = false;
    if (!(rules_.fastestModes && keys.isHeld(Action::FastestRewindWhileHeld)) &&
        (script.rewindBegins() ||
         ((!keys.isHeld(Action::RewindWhileHeld) || script.rewindRequest < 2) && m.rewindMode == 0 &&
          (m.swipe > -2 || pointers.rewindAmount(m.swipe != 0) < 1.0f)) ||
         !m.canGoBack || var(kVarNothingBack) != 0))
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
        // (LUNARiA.exe 0x1401cad70: a tap, too.)
        if (rules_.goOnEndsAutoMode && !engine_.tasks->anyTask(TaskRule::KeepsAutoMode) && !hidden() && var(kVarAutoStays) == 0 &&
            finger.tap && !finger.used && !finger.usedTap && m.autoMode != 0) {
            m.autoMode = 0;
            finger.usedTap = true;
        }
        if (!onShow(window)) {
            // The window isn't there: its places follow the language.
            const float top = static_cast<float>(engine_.style->windowTop[tableLanguage(engine_)]);
            areaBoxes[0] = {0.0f, 0.0f, static_cast<float>(width), top};
            areaBoxes[1].y = areaBoxes[2].y = top;
            // (Kanon.exe alone has the third one. It lies on the second, and the first place that is hit counts: nothing sees it.)
            areaBoxes[1].height = areaBoxes[2].height = static_cast<float>(height - static_cast<int>(top));
        }

        const bool focus = script.hasFocus() || hasFocus();
        const bool open = startedWithParents() && (focus || (rules_.choicesTakeInputToo && choice.hasFocus())) && !hidden() &&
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
                if (rules_.swipeStepsBySine)
                    return static_cast<double>(kSwipeStepEvery - std::fabs(std::sin(way * 3.14159274f * 0.5f)) * kSwipeStepEvery) <
                           swipeStepped.elapsed(ms());
                return static_cast<double>(kSwipeStepEvery - (1.0f - (way - 1.0f) * (way - 1.0f)) * kSwipeStepEvery) <
                       swipeStepped.elapsed(ms());
            };
            const auto askHistoryAhead = [&script] {
                script.readsHistoryAhead = true;
                script.historyPlace = script.history.count + 1;
                script.rewindRequest = 3;
            };

            const bool fastest = rules_.fastestModes && stepFastestModes(focus);

            // ---- a swipe that skips
            bool skips = fastest;
            if (!fastest && (focus || m.swipe != 0 || (rules_.choicesTakeInputToo && runsDuring[1]))) {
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
            if (m.swipe != 0) {
                if (!bar)
                    buttons.begins = true;
                else if (ItemSelect* const list = bar->current())
                    list->begins = true;
            }

            // ---- skip mode: a flick or its key
            if (!engine_.tasks->anyTask(TaskRule::NoSkipMode) && !(m.skipping && m.skipAsked) &&
                (!choice.startedWithParents() || choice.notChoosing()) && !hidden() &&
                (options.skipAll == 1 || (options.skipAll == 0 && script.lineRead())) && (focus || runsDuring[1])) {
                if (pointers.skipFlick()) {
                    script.askSkipMode();
                    m.rewindMode = m.fastestRewind = 0;
                    if (finger.down && !finger.used) m.swipe = 2;
                }
                if (keys.isPressed(Action::SkipSwitch) && !keys.isHeld(Action::RewindWhileHeld)) {
                    script.askSkipMode();
                    m.rewindMode = m.fastestRewind = 0;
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
        } else if (rules_.fastestModes) {
            // (Here the switch of the rewinding stays on, as in the exe.)
            const int on = m.fastestRewind;
            endFastestModes(true, true);
            m.fastestRewind = on;
        }

        // ---- the auto mode: its key, or a finger that rests on the window
        if (startedWithParents() && focus && !hidden() && m.swipe == 0 && m.windowBusy == 0 && var(kVarAutoStays) == 0 &&
            !m.skipping && m.rewindMode == 0) {
            bool toggle = false;
            const Point place = finger.earlyFlick.x == 0.0f && finger.earlyFlick.y == 0.0f ? finger.position : finger.quickPlace;
            if (!finger.used && areas.at(place) == 1 && !(bar && bar->covers(finger.position))) {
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
            if ((!next.closes || goesOnUnheld) && !(rules_.quickSaveByVariable && var(kVarNoQuickSaveQuietly) != 0)) {
                if ((keys.isPressedAlone(Action::QuickSave) || asked.quickSave != 0) && !pointers.down() &&
                    ((textOnShow && state != kNew && state != kLaidOut && !m.skipping && m.rewindMode == 0 && !quiet &&
                      !(rules_.blockEndLooksAhead && endsWithoutWait())) ||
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
        const auto endModes = [&](bool letGo) {
            if ((m.skipping || m.fastestSkip || m.skipAsked) && !keepsOn(true, letGo)) m.skipping = m.fastestSkip = m.skipAsked = false;
            if ((m.rewindMode != 0 || m.fastestRewind != 0) && !keepsOn(false, letGo)) m.rewindMode = m.fastestRewind = 0;
        };
        const auto flicksOn = [&] {
            const float upright = std::fabs(finger.mean.y) <= std::fabs(finger.movement.y) ? finger.movement.y : finger.mean.y;
            return std::fabs(upright) <= std::fabs(sideways) && finger.earlyFlick.x != 0.0f;
        };
        if (!pointers.down()) {
            if (m.swipe != 0 && !(!finger.used && !finger.usedFlick && flicksOn())) {
                endModes(true);
            }
            if ((!keys.isHeld(Action::RewindWhileHeld) || m.swipe < 0) && script.rewindRequest > 1)
                script.startReadingAhead(true);  // written out in the exe
            m.swipe = 0;
            // Skipping at a set speed has asked for it above, and nothing has read it yet.
            if (!rules_.fastestModes || !(keys.isHeld(Action::FastestSkipWhileHeld) || m.fastestSkip)) m.finishText = 0;
            swipeStepped.restart(ms());
        } else if (m.swipe != 0) {
            if (!(!finger.usedFlick && flicksOn())) {
                endModes(false);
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

    m.mayBeSaved = savingAllowed() ? 1 : 0;
    // (A demo, 0x140593b42, forbids saving, and the launch flag 4 of 0x141034f28 turns the auto mode on after a while without
    // input. Not ported: players have neither.)

    runsDuring[1] = runsDuring[2] = false;
    if (script.hasFocus() || (onButton && hasFocus())) {
        if (!hidden()) engine_.languageIndicator().nextLanguage(false);  // 0x14009fca0
    }
}

}  // namespace nyan::luca
