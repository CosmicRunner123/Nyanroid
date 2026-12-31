#include "nyan/luca/tasks/clear_save.hpp"

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

// The script's variables this task sets and asks (script.md, "variables from 26000").
constexpr EngineVar kVar26003{26003};             // set to 0 here; the message window and the main loop read it
constexpr EngineVar kNoQuickSaves{26005};         // neither saving nor loading; the player is told so
constexpr EngineVar kNoQuickSavesQuietly{26006};  // the same without the notice
constexpr EngineVar kVar26007{26007};             // set to 0 here; the message window reads it
constexpr EngineVar kNoWayBack{26008};            // nothing to go back to
constexpr EngineVar kRunsOnBehindDialogs{26019};  // the script runs on while dialogs are open

constexpr int kMenuSound = 2;          // of SYSSE.PAK
constexpr double kDemoWaits = 3600.0;  // units of the frame clock, a minute: Kanon.exe 0x1404a5688
// Kanon.exe 0x1401b1c93: what ends the notice in a demonstration.
constexpr uint64_t kDemoKeys = bits(Key::X, Key::Escape, Key::Cancel, Key::Decide);  // 0x4000800006000
constexpr uint64_t kStick = bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight);  // 0xf0000

Engine& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: the end of a scenario without a task list");
    return engine;
}

// A shade that is there, or that rises without waiting for its turn, is gone at once. The exe writes it out for each
// (Kanon.exe 0x1401b2315 to 0x1401b2391): +0x70 = 0, +0x38 = 1, +0x30 = 0, +0x40 = 0; how long it took last stays.
void switchOffNow(Fader<int>& fade) {
    if (fade.state == Fader<int>::Off || (fade.state == Fader<int>::Rising && fade.delay != 0.0f)) return;
    const float length = fade.edgeLength;
    const int easing = fade.easing;
    fade.rise(0);  // edgeElapsed = 0, and the next step is of one frame
    fade.edgeLength = length;
    fade.easing = easing;
    fade.state = Fader<int>::Off;
    fade.secondDelay = 0.0f;
}

}  // namespace

ClearSaveRules clearSaveRulesFor(LucaGame game) {
    ClearSaveRules rules;
    switch (game) {
        case LucaGame::KousaiToshi:  // UNREAD
        case LucaGame::Cartagra:         // 0x140212890
        case LucaGame::SummerPocketsRB:  // guess: as in CARTAGRA.exe, whose MAIN is as long (2953 bytes); not checked in SummerPocketsRB.exe
            rules.writerEndsNotice = true;
            rules.fastestRewindClock = true;
            break;
        case LucaGame::LittleBusters:
            rules.writerEndsNotice = true;  // 0x4afda0
            rules.endsScenario = rules.quickKeys = false;
            break;
        default: break;  // Kanon.exe, LUNARiA.exe, AIR.exe; guess for LOOPERS.exe: as LUNARiA.exe, not checked in LOOPERS.exe
    }
    return rules;
}

ClearSave::ClearSave(Engine& engine) : Task(*checked(engine).tasks), engine_(engine), rules_(clearSaveRulesFor(engine.game)) {}

// Kanon.exe 0x1401b1740. CARTAGRA.exe 0x140212860 also sets its +0xd48 = 0: the pad's set of actions is the scenario's while
// this task has the input (Steam's action sets, which the port has not got; the other exes name the task in a fixed list,
// Kanon.exe 0x140057770).
void ClearSave::onStart() {
    takesInput = true;
    tasks().findActive();
    rule(TaskRule::NoSaving) = true;
}

// Kanon.exe 0x1401b2300.
void ClearSave::onEnd() {
    engine_.dialog2().end();
    switchOffNow(engine_.app().blackUnderMenus());  // 0x140522110
    switchOffNow(engine_.app().whiteUnderMenus());  // 0x140522080
    rule(TaskRule::NoSaving) = false;
}

// Kanon.exe 0x1401b23a0.
bool ClearSave::hasInput() { return hasFocus() || engine_.dialog2().hasFocus(); }

// The box has been answered and is on its way out, or gone: Dialog2's +0x420c, +0x423f, its list's +0x184, its state.
bool ClearSave::answered() {
    Dialog& box = engine_.dialog2();
    return box.answer >= 0 && (box.leaving || box.list.decided != ItemSelect::kNothing || !box.startedWithParents());
}

// CARTAGRA.exe plays it on its second channel (0x140fe32f0) if the system sounds' table 7 has 1 for sound 2 (0x1401284f0):
// SoundPlayer::playSystem(). The other exes have no such table.
void ClearSave::playMenuSound() { engine_.sound->playSystem(kMenuSound); }

// A notice with one button over the menus' shade.
void ClearSave::refuse(FixedText text) {
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kButton, dialog.fixedText(text), -1, 0);
    dialog.shade = Dialog::kMenuShade;
}

// One message back is asked for, as the message window does it (its slot 22, Kanon.exe 0x1401cdb50).
void ClearSave::askRewind(bool fastest) {
    Script& script = engine_.script();
    Keys& keys = engine_.input->keys;
    const Action action = fastest ? Action::FastestRewindSwitch : Action::RewindSwitch;
    script.readsHistoryAhead = true;                  // 0x1414dffd4
    script.historyPlace = script.history.count + 1;   // 0x1414dffd8 = 0x140b9f698 + 1
    script.rewindRequest = 3;                         // 0x1414dffd0
    if (fastest) script.marks.fastestRewind = true;   // CARTAGRA.exe 0x1405c1db0, LUNARiA.exe 0x140599164, AIR.exe 0x14058d5a4
    else script.marks.rewindMode = 1;                 // 0x140593b50
    keys.use(keys.of(action) & keys.held);
}

// Kanon.exe 0x1401b1760, CARTAGRA.exe 0x140212890, LUNARiA.exe 0x1401aebb0, AIR.exe 0x1401b5ca0.
void ClearSave::main() {
    Script& script = engine_.script();
    Context& context = script.context();
    Dialog& box = engine_.dialog2();
    MessageWin& window = engine_.messageWin();
    const bool demo = engine_.titleMenu().demo;  // 0x140593b42

    if (rules_.endsScenario) script.marks.autoMode = 0;
    dropsUndo = rules_.endsScenario && context.undoPending != 0;
    int32_t historySinceUndo = 0;
    if (dropsUndo) {
        // What pushUndo() makes 0 comes back when the player goes back.
        historySinceUndo = context.historySinceUndo;
        script.pushUndo();
    }
    if (rules_.endsScenario) script.endRunModes();
    // The title comes next: its files and its pages' are read when the loader has nothing else to do.
    TitleMenu& title = engine_.titleMenu();
    title.queueFiles();
    for (FiberTask* page : title.children()) page->queueFiles();
    if (rules_.endsScenario) engine_.sound->voice(0).stop(0);
    const double openedAt = engine_.clock->counter();

    if (!demo) {
        // Kanon.exe has the writer's code in place here (0x1401b18a5 to 0x1401b197d, the same as 0x1401e2450 with true: a
        // frame's wait, then the job of the system data until it has taken the work); CARTAGRA.exe calls 0x1402474d0.
        engine_.saveDataMan().writeSystemData(true);
        if (!rules_.writerEndsNotice) engine_.dialog().end();
        while (engine_.saveDataMan().startedWithParents()) Fiber::yield();
        // (CARTAGRA.exe sets Dialog2's +0xd48 = 0 before it, see onStart().)
        box.ask(Dialog::kList, box.fixedText(FixedText::ClearDataSaved), -1, 0);
    }
    rule(TaskRule::NoSaving) = false;
    window.end();
    window.start();
    if (rules_.endsScenario) {
        script.setVariable(kRunsOnBehindDialogs, 0);
        script.setVariable(kVar26007, 0);
        script.setVariable(kVar26003, 0);
        script.setVariable(kNoWayBack, 0);
    }

    for (bool first = true;; first = false) {
        // In a demonstration there is no box: it waits for a key, a tap or a minute.
        const bool waits = demo || (box.startedWithParents() && !answered());
        if (!waits) break;
        if (!first) Fiber::yield();
        if (!hasInput() || engine_.languageIndicator().nextLanguage() || engine_.dialog().startedWithParents() ||
            engine_.systemMenu().startedWithParents() || engine_.messageLog().startedWithParents()) {
            continue;
        }
        if (answered()) break;
        if (demo) {
            if (kDemoWaits < engine_.clock->counter() - openedAt || engine_.input->keys.isPressed(kDemoKeys)) break;
            if (engine_.input->pointers.tapped()) break;
        }
        if (keys(historySinceUndo) == Turn::Leave) break;
    }

    // A question of the message window about the way back to the last choice is waited for.
    while (window.question == MessageWin::kJumpBack) Fiber::yield();
    if (!answered()) return;
    // The player has chosen to go on: the script's line counter goes back (0x1414d1de4, which App's slot 30 asks), the window
    // closes, and nothing may be saved until the box is gone.
    context.line = 0;
    window.end();
    rule(TaskRule::NoSaving) = true;
    while (box.startedWithParents()) Fiber::yield();
}

// The keys of the message window that also work here, one frame of them. Leave: the player goes one message back.
ClearSave::Turn ClearSave::keys(int32_t historySinceUndo) {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Script& script = engine_.script();
    const Options& options = *engine_.options;
    const bool noKeyHeld = !keys.isHeld(~kStick);

    // The system menu: its key, the mouse's button for it (0x140514e1c, 0x140514e20), a flick upwards.
    if (keys.isPressedAlone(Action::SystemMenu) || (options.rightClick == 0 && input.mouse.right.clicked()) ||
        (rules_.quickKeys && options.wheelButton == 2 && input.mouse.middle.clicked()) || (input.pointers.flicksUp() && noKeyHeld)) {
        engine_.systemMenu().start();
        return Turn::GoOn;
    }
    if (rules_.quickKeys && keys.isPressedAlone(Action::ButtonHelp)) {
        playMenuSound();
        engine_.manual().start();
        return Turn::GoOn;
    }
    if ((keys.isPressedAlone(Action::Log) || (input.pointers.flicksDown() && noKeyHeld)) && !tasks().anyTask(TaskRule::NoLog)) {
        playMenuSound();
        // False after the pad's Y and after a flick: the log comes down from above.
        const bool withKey = rules_.quickKeys && !keys.isPressed(bit(Key::PadY)) && !input.pointers.flicksDown();
        engine_.messageLog().open(withKey);
        return Turn::GoOn;
    }
    // Quick load: its key, or L if the options give it that: L of the keyboard's own table (Kanon.exe 0x141074044, unless
    // LanguageIndicator::nextLanguage() has used it up, 0x141074244).
    if (rules_.quickKeys && (keys.isPressedAlone(Action::QuickLoad) || (options.loadKey == 1 && keys.codePressed(Keys::kCodeL)))) {
        if (engine_.saveLoad().startedWithParents() || tasks().anyTask(TaskRule::NoMenus) || script.variable(kNoQuickSaves) != 0 ||
            script.variable(kNoQuickSavesQuietly) != 0) {
            if (script.variable(kNoQuickSavesQuietly) == 0) refuse(FixedText::QuickLoadForbidden);
            return Turn::GoOn;
        }
        const int found = engine_.saveDataMan().quickLoad();  // 0x14121f060
        if (found == 1) {
            playMenuSound();
            engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
            return Turn::GoOn;
        }
        refuse(found == 2 ? FixedText::QuickSaveBroken : FixedText::NoQuickSave);
        return Turn::GoOn;
    }
    if (rules_.quickKeys && keys.isPressedAlone(Action::QuickSave)) {
        refuse(FixedText::QuickSaveForbidden);
        return Turn::GoOn;
    }
    // One message back: the key that switches rewinding on, unless the one that skips is held. Kanon.exe has no keys for the
    // fastest rewinding (Keys::numberOf), so the second question is never true there; CARTAGRA.exe 0x14021316f, LUNARiA.exe
    // 0x1401aebb0 and AIR.exe 0x1401b5ca0 ask both.
    if (keys.isPressed(Action::RewindSwitch) && !keys.isHeld(Action::SkipWhileHeld)) askRewind(false);
    if (rules_.quickKeys && keys.isPressed(Action::FastestRewindSwitch) && !keys.isHeld(Action::SkipWhileHeld)) askRewind(true);
    if (!script.marks.canGoBack || script.variable(kNoWayBack) != 0 || !script.rewindBegins()) return Turn::GoOn;
    if (rules_.fastestRewindClock && keys.isPressed(Action::FastestRewindWhileHeld)) engine_.messageWin().restartRewindClock();
    if (keys.isPressed(Action::RewindSwitch)) keys.use(keys.of(Action::RewindSwitch) & keys.held);
    if (dropsUndo) script.context().historySinceUndo = historySinceUndo;
    script.goBack(false);
    engine_.dialog2().end();
    engine_.messageWin().rewindSince = engine_.clock->counter();
    return Turn::Leave;
}

}  // namespace nyan::luca
