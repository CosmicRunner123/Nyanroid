#include "nyan/luca/tasks/script.hpp"

// What the player wants besides reading: going on, skipping, rewinding. The marks (RunMarks) are set by the message window, the
// menus and the commands; here they are put together into the answers everybody asks for. Kanon.exe 0x140094cc0 to 0x140095ce0
// and 0x14008bdc0; private/docs/luca-trace/tasks-run-marks.md has the table.
//
// The exes answer each question anew wherever it is asked, from their global variables. What can't reach the script here gets
// the answers from tellOthers().
//
// Left out: 0x1416324c8 and 0x1416324c9, which the exe sets wherever it asks for a tap; nobody but the code that sets them reads
// them. The lock around "now" (0x141044108): the port has no sound thread that would ask.

#include <cmath>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr float kSwipeSteps = 1.0f;       // Kanon.exe 0x1404a53c8: the swipe has gone far enough for a step
constexpr float kSwipeGoesOn = 0.6f;      // 0x1404a5368: and far enough to go on without another one
constexpr double kHeldRewindEvery = 12.0; // 0x1404a5530: frames between two steps of the held rewind key

// The script runs and has shown something: the main context's +0x2c isn't 0, or the page that ends a scene is open. Written out in
// Kanon.exe and AIR.exe, CARTAGRA.exe 0x14026e810, LUNARiA.exe 0x140205e20 (with the script's own startedWithParents()).
bool scriptShows(Engine& engine) {
    return engine.script().context().line != 0 || engine.clearSave().startedWithParents();
}

// Ctrl means something else now: 0x141075710 or 0x141075711. The first one is never set in any of the exes (only cleared, in
// Kanon.exe 0x14014aa50 and 0x14020feb0), so the count is all there is.
bool ctrlIsOff(Engine& engine) { return engine.input->keys.ctrlOff != 0; }

// Ctrl newly pressed skips by itself, when the script has the input or doesn't run at all. The beginning of 0x140094f70,
// 0x140095210 and 0x1400953d0.
bool ctrlSkips(Engine& engine) {
    const Script& script = engine.script();
    if (engine.images->lookingAtCg) return false;
    if (script.startedWithParents() && !(scriptShows(engine) && script.hasFocus())) return false;
    return !ctrlIsOff(engine) && engine.input->keys.isPressed(bit(Key::Ctrl));
}

}  // namespace

// Kanon.exe 0x140094cc0, CARTAGRA.exe 0x1400ecc20, LUNARiA.exe 0x1400948e0, AIR.exe 0x140094fa0.
bool Script::goOnAsked() {
    const MessageWin& window = engine_.messageWin();
    const Input& input = *engine_.input;
    const TextReveal& typing = window.reveals[0];
    GoOnMoment m;
    m.forbidden = variable(kVarNoSkipping) != 0;
    m.finishNow = marks.skipsAll;
    m.windowHidden = engine_.images->lookingAtCg;
    m.scriptStarted = startedWithParents();
    m.scriptShows = scriptShows(engine_);
    m.scriptHasFocus = hasFocus();
    m.scriptWaits = waiting != 0;
    m.windowWaits = window.question != MessageWin::kNoQuestion;
    // Text is being typed towards the pause at a page's end: +0, +0x28, +0x18 and +0x14 of the window's first reveal.
    m.countRuns = typing.running() && typing.pauseAt() >= 0 && typing.pauseAt() < typing.lineCount();
    m.nextWholeMessage = input.keys.isPressed(Action::NextWholeMessage);
    m.goOn = input.keys.isPressed(Action::GoOn);
    m.tapped = input.pointers.tapped(0);
    m.ctrlPressed = input.keys.isPressed(bit(Key::Ctrl));
    m.ctrlIsOff = ctrlIsOff(engine_);
    m.lineMaySkip = marks.lineMayBeSkipped;
    m.swipe = marks.swipe;
    m.skipAmount = marks.skipSwipe;
    const GoOnAnswer answer = asksToGoOn(m);
    if (answer.decided && marks.goOnAnswer == 1) marks.goOnAnswer = 2;
    return answer.goesOn;
}

// Kanon.exe 0x140094f70, CARTAGRA.exe 0x1400ece30, LUNARiA.exe 0x140094b00, AIR.exe 0x140095240. goOnAsked() changes a mark, so the
// order counts: it is only asked when nothing before it has answered.
bool Script::mayShorten() {
    if (variable(kVarNoSkipping) != 0 && !marks.skipsAll) return false;
    const MessageWin& window = engine_.messageWin();
    const bool asks = window.question != MessageWin::kNoQuestion;
    if (!asks && ctrlSkips(engine_)) return true;
    const bool menusStop = rules().menusStopSkipping;
    if (menusStop && (engine_.optionsPage().startedWithParents() || engine_.messageLog().startedWithParents())) return false;
    const bool behindTask = window.runsDuring[1];
    if (!(startedWithParents() && scriptShows(engine_)) && !behindTask) return false;
    if (menusStop && ctrlIsOff(engine_)) return false;
    const bool wants = ((marks.lineMayBeSkipped || behindTask) && !asks && (marks.skipKeyHeld || marks.skipAsked)) ||
                       marks.runMode != RunMarks::kNone || marks.finishText != 0 || marks.emptyTexts != 0 || marks.alwaysSkips ||
                       marks.goOnAnswer == 2 || marks.skipsAll || window.quiet || jumpedBack || goOnAsked() || marks.scopeSkipped != 0;
    return wants && !engine_.images->lookingAtCg;
}

// Kanon.exe 0x140095210, CARTAGRA.exe 0x1400ed1c0, LUNARiA.exe 0x140094e90, AIR.exe 0x140095610. Without the run modes: AIR.exe 0x1400957e0,
// which lists of shakes ask there (0x140191443, 0x1401531ca).
bool Script::maySkipScene(bool runModes) {
    if (ctrlSkips(engine_)) return true;
    if (!startedWithParents() || !scriptShows(engine_)) return false;
    const bool swiped = marks.swipe != 0 && kSwipeSteps <= marks.skipSwipe;
    const bool wants = (marks.lineMayBeSkipped && (marks.skipKeyHeld || marks.skipAsked || swiped)) ||
                       (runModes && rules().runModesSkipScene &&
                        (marks.runMode == RunMarks::kFinish || marks.runMode == RunMarks::kUntilMessage)) ||
                       marks.skipsAll || engine_.messageWin().quiet || marks.scopeSkipped == 1;
    return wants && !engine_.images->lookingAtCg;
}

// Kanon.exe 0x1400953d0, CARTAGRA.exe 0x1400ed390, LUNARiA.exe 0x140095060, AIR.exe 0x140095990. The clock of skipping at a set speed
// stands at 0 in Kanon.exe, which has none.
bool Script::maySkipCommands() {
    if (ctrlSkips(engine_)) return true;
    if (!startedWithParents() || !scriptShows(engine_)) return false;
    MessageWin& window = engine_.messageWin();
    const bool atSetSpeed = 0.0 < window.fastSkipFor;
    const bool swiped = marks.swipe != 0 && kSwipeSteps <= marks.skipSwipe;
    const bool wants = (marks.lineMayBeSkipped && (marks.skipKeyHeld || marks.skipAsked || atSetSpeed || swiped)) ||
                       marks.runMode == RunMarks::kUntilMessage || window.quiet ||
                       (rules().setSpeedSkipsBehindTasks && atSetSpeed && window.maySkipFastest());
    return wants && !engine_.images->lookingAtCg && mainContext.notAtEnd;
}

// Kanon.exe 0x1400955d0, CARTAGRA.exe 0x1400ed640, LUNARiA.exe 0x140095270, AIR.exe 0x140095ba0.
bool Script::rewindBegins(bool mindTasks) {
    if (!startedWithParents() || !scriptShows(engine_)) return false;
    if (mayShorten() || (mindTasks && engine_.tasks->anyTask(TaskRule::NoRewinding))) return false;
    const Keys& keys = engine_.input->keys;
    const bool asked = keys.isPressed(Action::RewindWhileHeld) || keys.isPressedAlone(Action::RewindOnce) || marks.rewindMode == 1 ||
                       (rules().fastestKeyBeginsRewind && keys.isPressed(Action::FastestRewindWhileHeld));
    if (asked && mayGoBack()) return true;
    return marks.rewindSwipe != 0.0f && marks.swipe >= 0;
}

// Kanon.exe 0x140095700, CARTAGRA.exe 0x1400ed780, LUNARiA.exe 0x1400953a0, AIR.exe 0x140095cd0.
bool Script::rewindGoesOn() {
    if (engine_.input->keys.isHeld(Action::RewindWhileHeld) &&
        !(engine_.clock->counter() - engine_.messageWin().rewindSince < kHeldRewindEvery))
        return true;
    if (marks.rewindMode != 0) return true;
    return !(std::fabs(static_cast<float>(marks.swipe)) < 2.0f) && !(marks.rewindSwipe < kSwipeGoesOn);
}

// Kanon.exe 0x140095770, CARTAGRA.exe 0x1400ed880, LUNARiA.exe 0x1400954a0, AIR.exe 0x140095dd0. rewindSwipe stays as it was while
// the script doesn't run.
void Script::updateRunMarks() {
    if (!startedWithParents()) {
        marks.lineMayBeSkipped = false;
        marks.skipSwipe = 0.0f;
        marks.hurrying = false;
        marks.canGoBack = false;
        return;
    }
    const int skipAll = engine_.options->skipAll;
    marks.lineMayBeSkipped = skipAll == 1 || (skipAll == 0 && lineRead());

    const Input& input = *engine_.input;
    const bool swiping = marks.swipe != 0;
    marks.skipSwipe = engine_.tasks->anyTask(TaskRule::NoSkipping) ? 0.0f : input.pointers.skipAmount(swiping);
    marks.rewindSwipe = engine_.tasks->anyTask(TaskRule::NoRewinding) ? 0.0f : input.pointers.rewindAmount(swiping);

    if (hasFocus() && waiting != 0 && input.keys.isPressed(Action::NextWholeMessage)) {
        int mode = RunMarks::kNextWhole;
        MessageWin& window = engine_.messageWin();
        // CARTAGRA.exe asks with the marks of the main context, not with the window's.
        if (rules().nextWholeKnowsWaits && window.textOnShow && !window.following(&mainContext.marks).before)
            mode = window.marks.wait ? RunMarks::kToNextWait : RunMarks::kPastOneWait;
        setRunMode(mode);
    }
    marks.hurrying = hurries();
    marks.canGoBack = !(rules().menuStopsGoingBack && engine_.systemMenu().startedWithParents()) && somethingToGoBackTo();

    if (!marks.lineMayBeSkipped && mainContext.notAtEnd) {
        marks.skipAsked = false;
        if (rules().unreadLineEndsFastestSkip) marks.fastestSkip = false;
    }
    if (marks.swipe != 0) marks.skipAsked = false;
}

// Kanon.exe 0x140095b00, CARTAGRA.exe 0x1400edbd0, LUNARiA.exe 0x140095830, AIR.exe 0x140096120. The last condition is not in
// Kanon.exe, where both clocks stand at 0. The time is the options' 0x1405169d4 / 0x1405929b8, the one stepFastestModes() goes by.
bool Script::hurries() {
    if (marks.skipsAll) return true;
    const Keys& keys = engine_.input->keys;
    if (marks.lineMayBeSkipped && mayShorten() &&
        (keys.isHeld(Action::SkipWhileHeld) || (!ctrlIsOff(engine_) && keys.isHeld(bit(Key::Ctrl))) || marks.skipping ||
         (marks.swipe >= 2 && kSwipeGoesOn <= marks.skipSwipe)))
        return true;
    if (keys.isHeld(Action::RewindWhileHeld) && rewindRequest >= 2) return true;
    if (marks.rewindMode != 0 || (marks.swipe <= -2 && kSwipeGoesOn <= marks.rewindSwipe)) return true;
    if (!rules().runModesSkipScene) return false;
    if (marks.runMode == RunMarks::kUntilMessage) return true;
    const MessageWin& window = engine_.messageWin();
    const double soon = static_cast<double>(skipCurveFor(engine_.game, true).quickerFor) / 3.0;
    return !(window.fastSkipFor < soon && window.fastRewindFor < soon);
}

// Kanon.exe 0x140095c10, CARTAGRA.exe 0x1400edd30, LUNARiA.exe 0x140095990, AIR.exe 0x140096280.
bool Script::mayGoBack() { return marks.canGoBack && variable(kVarNoWayBack) == 0; }

// Kanon.exe 0x140095c60, CARTAGRA.exe 0x1400edd80.
bool Script::runsQuietly() { return jumpState > 0 || engine_.messageWin().quiet; }

// Kanon.exe 0x1401ced46, 0x1401cedbc, LUNARiA.exe 0x1401cc356, 0x1401cc3cf, and where else the key is asked for.
void Script::askSkipMode() { (rules().skipModeRunsAtOnce ? marks.skipping : marks.skipAsked) = true; }

void RunMarks::stop() {
    skipKeyHeld = false;
    runMode = kNone;
    skipping = skipAsked = skipsAll = false;
    rewindMode = 0;
    finishText = 0;
    emptyTexts = 0;
    alwaysSkips = false;
    goOnAnswer = 0;
    swipe = 0;
    fastestSkip = false;
    fastestRewind = 0;
}

void RunMarks::choicesBegin(bool keepsFastestSkip) {
    runMode = kNone;
    skipping = false;
    if (!keepsFastestSkip) fastestSkip = false;
    rewindMode = fastestRewind = 0;
}

// Kanon.exe 0x140095c80, CARTAGRA.exe 0x1400edda0, LUNARiA.exe 0x140095a00, AIR.exe 0x1400962f0. Kanon.exe has no
// fastest modes; their marks are never set there.
void Script::stopSkipping() {
    if (marks.runMode != RunMarks::kNone) noteRunModeOver();
    marks.stop();
    updateRunMarks();
    tellOthers();
}

// CARTAGRA.exe 0x1400ede10; written out in its pages that open from the game.
void Script::stopSkippingForPage() {
    const auto* const active = dynamic_cast<const Task*>(engine_.tasks->active());
    if (!active || !active->skippingGoesOn) stopSkipping();
}

// Kanon.exe 0x14008bdc0, CARTAGRA.exe 0x1400e2c90, LUNARiA.exe 0x14008b2b0, AIR.exe 0x14008bf90. The tasks are told even if the
// variable then forbids the mode.
void Script::setRunMode(int mode) {
    if (mode == RunMarks::kNextWhole) {
        if (marks.runMode == RunMarks::kNone) engine_.tasks->forEach([](Task& task) { task.onSkipAsked(); });
    } else if (mode == RunMarks::kNone && marks.runMode != RunMarks::kNone) {
        noteRunModeOver();
    }
    if (marks.runMode != RunMarks::kNone || mode == RunMarks::kNone || variable(kVarNoSkipping) == 0) marks.runMode = mode;
}

// Kanon.exe 0x1400a1180, CARTAGRA.exe 0x1400f9720, LUNARiA.exe 0x1400a10d0, AIR.exe 0x1400a0350: one line for the
// developers' log and nothing else. The exes other than CARTAGRA.exe write it only when the mode was kNextWhole.
void Script::noteRunModeOver() {}

// The end of Kanon.exe 0x140315270 and of the other pages that call for it: stopSkipping() written out. The other exes call the
// function there.
void Script::endRunModes() { stopSkipping(); }

// Not a function of the exes, see the header.
void Script::tellOthers() {
    // To ask is not to go on: goOnAsked() may only change its mark for somebody who asks in the exe, too.
    const int32_t answer = marks.goOnAnswer;
    const MessageWin& window = engine_.messageWin();
    MotionFrame& motion = engine_.motion;
    motion.skipping = mayShorten();
    motion.hurrying = maySkipScene();
    motion.swiped = marks.finishText != 0;
    motion.taskForbids = engine_.tasks->anyTask(TaskRule::NoSkipping);
    motion.skipKeyOff = ctrlIsOff(engine_);
    // Kanon.exe 0x14015f130, the same in the others.
    motion.sceneHeld = variable(kVarRunsBehindDialogs) == 0 && engine_.tasks->anyTask(TaskRule::HoldsScene);
    motion.scriptWaits = waiting != 0;
    motion.replay = jumpState;
    motion.quiet = window.quiet;
    motion.restoring = restoring;
    motion.rushing = fromSave;

    commands_.prepareSounds(mainContext);

    ImageWorld& world = *engine_.images;
    world.cutsFullLayers = variable(kVarFullLayersCut);
    world.scriptWidth = variable(kVarScreenWidth);
    world.scriptHeight = variable(kVarScreenHeight);
    marks.goOnAnswer = answer;
}

}  // namespace nyan::luca
