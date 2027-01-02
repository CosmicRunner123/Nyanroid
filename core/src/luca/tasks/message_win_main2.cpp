// The message window, the second half of its MAIN (task::cMessageWin, Kanon.exe 0x1401d0a80 from 0x1401d48fb to its end at
// 0x1401d6c00, and the frame behind the gate, 0x1401d0dd0): the way back, the menus and jumps while a message stands, the
// auto mode, skipping, "go on" and the end of the message; and the keys while no message is on show. message_win.cpp has the
// first half, tasks/message_win.hpp the class, private/docs/luca-trace/tasks-message-main-2.md the table.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int op(Op o) { return static_cast<int>(o); }

constexpr EngineVar kVarClickWaits{26018};      // a click while the text is typed does nothing
constexpr EngineVar kVarRestLater{26020};       // what ends the typing doesn't show the rest: that comes a frame later
constexpr EngineVar kVarEndKeepsVoice{26027};   // the end of a message doesn't stop the voice
constexpr EngineVar kVarNoSystemMenu{26043};    // CARTAGRA.exe's: the system menu is refused
constexpr EngineVar kVarMenusAnyTime{26037};    // the menus open while no message is on show, too

constexpr double kRewindEvery = 12.0;  // frames a held key waits between two steps back: 0x1404a5530
constexpr int kVoiceExtraWait = 6;     // the voice archives' value: ms
constexpr int kEndsAlone = 0x78;       // frames, with variable 26002

constexpr uint64_t kStick = bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight);  // 0xf0000

// A picture is on show: 0x140032170 (as in message_win.cpp).
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

// Where the look ahead for run modes finds something to see: a voice, or a command of the pictures but WAIT.
bool showsSomething(int command) {
    return command == op(Op::VOICE) ||
           (command >= op(Op::INIT) && command <= op(Op::QUAKE) && command != op(Op::WAIT));
}
bool stopsRunMode(int command) {
    return command == op(Op::MOVIE) || command == op(Op::SELECT) || command == op(Op::CLOSE_WINDOW);
}

}  // namespace

// ---- small parts, written out in the exe wherever they are used -----------------------------------------------------

// Sound 2 of the system's; CARTAGRA.exe 0x1400f4ec0 may play it on its second channel.
void MessageWin::playMenuSound() { engine_.sound->playSystem(engine_.sound->rules().openSound); }

// This message is not one with the next: what was asked for can open now.
bool MessageWin::stands() const { return marks.wait || !marks.cont || voiceFollows || choiceFollows; }

// The auto mode's rest is the whole reading time again, at least a frame.
void MessageWin::beginAutoRest() {
    autoLeft = static_cast<double>(engine_.logVoice().readingTime());
    if (autoLeft < engine_.clock->unitsPerFrame()) autoLeft = engine_.clock->unitsPerFrame();
}

// The auto mode's rest counts down by a frame. While the voice sounds, as much is left as has to follow it.
// 0x1401d56a0 to 0x1401d57a5, 0x1401d62e8 to 0x1401d6415.
void MessageWin::countAutoRest() {
    autoLeft = autoLeft - engine_.clock->units();
    if (autoLeft < engine_.clock->unitsPerFrame()) autoLeft = engine_.clock->unitsPerFrame();
    const SoundChannel& channel = engine_.sound->voice(0);
    if (!channel.busy()) return;
    int32_t least = engine_.style->autoVoiceWait * 60 / 1000;  // 0x1416427a8
    const int id = channel.id();
    if (const auto kind = engine_.files->soundKind(id))
        least += static_cast<int32_t>(engine_.files->value(*kind, kVoiceExtraWait, id) * 60 / 1000);
    // (With the developers' switches 0x140583b0c and 0x141642750 the voice is not waited for.)
    if (autoLeft < static_cast<double>(least)) autoLeft = static_cast<double>(least);
}

// A message is over by a click or by skipping: the voice stops, unless it goes on into the next message, the player lets
// voices sound on (Options +0x48, 0x140514d08), or the script does.
void MessageWin::stopVoiceAtEnd() {
    if (marks.cont || engine_.options->keepVoice != 0) return;
    if (engine_.script().variable(kVarEndKeepsVoice) != 0) return;
    engine_.scriptSounds().stopVoices(8);
}

// Nothing of the message is still to come: all is typed, and no voice sounds that a later voice of this block waits for.
bool MessageWin::textAndVoiceOver() const {
    return (!voiceFollows || voice == 0 || !engine_.sound->voice(0).busy()) && typed();
}

// The keys, buttons and flicks for the system menu, the log and quick load; the same in 0x1401d3dd0, 0x1401d4b6e, 0x1401d68f5.
bool MessageWin::systemMenuAsked() const {
    const Input& input = *engine_.input;
    const Options& options = *engine_.options;
    return input.keys.isPressedAlone(Action::SystemMenu) || (input.pointers.flicksUp() && !input.keys.isHeld(~kStick)) ||
           asked.menu != 0 || (options.rightClick == 0 && input.mouse.right.clicked()) ||
           (options.wheelButton == 2 && input.mouse.middle.clicked());
}

bool MessageWin::logAsked() const {
    // (A developers' switch, 0x140583b04, takes the key away while L1 of the pad is pressed.)
    const Input& input = *engine_.input;
    return input.keys.isPressedAlone(Action::Log) || (input.pointers.flicksDown() && !input.keys.isHeld(~kStick)) || asked.log != 0;
}

bool MessageWin::quickLoadPressed() const {
    const Keys& keys = engine_.input->keys;
    return keys.isPressedAlone(Action::QuickLoad) || (engine_.options->loadKey == 1 && keys.codePressed(Keys::kCodeL));
}

// It fades in; after a flick or the pad's Y it comes down from above.
void MessageWin::openLog(bool standing) {
    const Input& input = *engine_.input;
    playMenuSound();
    const bool withKey = asked.log != 2 && !input.keys.isPressed(bit(Key::PadY)) &&
                         !(standing && rules_.heldYOpensLogAbove && input.keys.isHeld(bit(Key::PadY))) && !input.pointers.flicksDown();
    engine_.messageLog().open(withKey);
    asked.log = 0;
}

// ---- the frame behind the gate --------------------------------------------------------------------------------------

// 0x1401d0dd0 to 0x1401d0e41: a question about a jump is open; only the auto mode is told to begin its rest anew.
void MessageWin::frameBehindGate() {
    const RunMarks& m = engine_.script().marks;
    if (m.autoMode != 0 && engine_.logVoice().readingTime() != 0 && m.swipe == 0 && typed()) beginAutoRest();
}

// ---- the menus while a message stands -------------------------------------------------------------------------------

// 0x1401d4b14 to 0x1401d518f. True: something has opened, and the frame is over.
bool MessageWin::menusOfStandingMessage(bool back, bool restoring) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    TaskList& tasks = *engine_.tasks;

    if (quiet || !texts[static_cast<int>(engine_.language)].hasText() || engine_.saveLoad().startedWithParents()) return false;
    if (following().closes) return false;

    // AIR.exe: nothing opens over a message whose block ends without a wait (0x1401e35c0). (It also has a line for a flick
    // upwards while a skip mode runs, which can't be reached there.)
    const auto mayOpen = [&] { return !rules_.blockEndLooksAhead || !endsWithoutWait(); };

    // ---- the system menu
    const bool menuRefused = rules_.standingMenusByVariables && script.variable(kVarNoQuickSave) != 0;
    if (!menuRefused && systemMenuAsked() && !back && !engine_.systemMenu().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus) &&
        script.variable(kVarRunsBehindDialogs) == 0 && !restoring && script.rebuildStep == 0 && !m.skipping && !choiceIsTask &&
        mayOpen()) {
        m.skipping = false;
        if (stands()) {
            asked.menu = 0;
            engine_.systemMenu().start();
            return true;
        }
        if (!menuAsked()) {
            asked.menu = 1;
            script.setRunMode(RunMarks::kFinish);
        }
    }

    // ---- the manual
    if (!tasks.anyTask(TaskRule::NoButtonHelp) && engine_.input->keys.isPressed(Action::ButtonHelp) && textReady() && !back) {
        engine_.input->hideCursor();  // 0x1402856c0
        playMenuSound();
        engine_.manual().start();
        if (engine_.manual().startedWithParents()) return true;
    }

    // ---- the log
    const bool logRefused = (rules_.menusByVariables && (script.variable(kVarNoLog) != 0 || value29133)) ||
                            (rules_.standingMenusByVariables && script.variable(kVarNoLog) != 0);
    if (!logRefused && logAsked() && textReady() && !back && !m.skipping && !tasks.anyTask(TaskRule::NoMenus) &&
        !tasks.anyTask(TaskRule::NoLog) && script.variable(kVarRunsBehindDialogs) == 0 && !choiceIsTask && mayOpen()) {
        if (stands()) {
            openLog(true);
            return true;
        }
        if (!menuAsked()) {
            asked.log = static_cast<uint8_t>((engine_.input->pointers.flicksDown() ? 1 : 0) + 1);
            script.setRunMode(RunMarks::kFinish);
        }
    }

    // ---- quick load
    if (mayOpen() && (quickLoadPressed() || asked.quickLoad != 0) && script.variable(kVarRunsBehindDialogs) == 0) {
        FixedText refusal;
        if (!engine_.saveLoad().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus) && script.variable(kVarNoQuickSave) == 0 &&
            script.variable(kVarNoQuickSaveQuietly) == 0 && !choiceIsTask) {
            const int found = engine_.saveDataMan().quickLoad();  // 0x14121f060
            if (found == 1) {
                if (stands()) {
                    engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
                    asked.quickLoad = 0;
                    return true;
                }
                if (!menuAsked()) {
                    asked.quickLoad = 1;
                    script.setRunMode(RunMarks::kFinish);
                }
                return false;
            }
            refusal = found == 2 ? FixedText::QuickSaveBroken : FixedText::NoQuickSave;
        } else {
            if (script.variable(kVarNoQuickSaveQuietly) != 0) return false;
            refusal = FixedText::QuickLoadForbidden;
        }
        Dialog& dialog = engine_.dialog();
        dialog.ask(Dialog::kButton, dialog.fixedText(refusal), -1, 0);
        dialog.shade = Dialog::kMenuShade;  // 0x1410bac04
        return true;
    }
    return false;
}

// ---- run modes ------------------------------------------------------------------------------------------------------

// 0x1401d5203 to 0x1401d5334: a run mode goes on through a message that goes on without a wait, if something is to come that
// can be seen: true. Before a choice, a movie, the window's end or the script's end it is over.
bool MessageWin::runModeGoesOn() {
    Script& script = engine_.script();
    Context& look = script.look;
    look.copyLight(script.context());

    const bool behindDialogs = script.variable(kVarRunsBehindDialogs) != 0;
    bool found = false;
    // (A command of -1 is not in the exe's test: its scripts all end with END.)
    while (look.fetch() != op(Op::END) && look.command() != -1) {
        const int command = look.command();
        if (command == op(Op::MESSAGE)) {
            if (behindDialogs) {
                OperandReader& in = look.operands();
                in.i16();
                look.readTexts();
                if (!in.messageMarks().cont) return false;
            }
            found = true;
            break;
        }
        if (showsSomething(command)) {
            found = true;
            break;
        }
        if (stopsRunMode(command)) return false;
    }
    if (!found) return false;
    return !(laidOutIndex == 0 && following().onlyEnd && script.variable(kVarRunsBehindDialogs) == 0 &&
             script.marks.runMode != RunMarks::kFinish);
}

// 0x1401d51ea to 0x1401d55a8: what the run mode makes of the message on show, and state 3 -> 4 of a message that waits.
void MessageWin::settleRunMode() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Screen& screen = engine_.screen();
    const auto endRunMode = [&] {
        script.setRunMode(RunMarks::kNone);
        if (m.finishText < 0) m.finishText = 0;
    };

    if (!marks.wait && marks.cont && m.runMode != RunMarks::kNone) {
        if (!runModeGoesOn()) {
            script.setRunMode(RunMarks::kNone);
            // 0x1400a7630 with 2: the number of an action, although the function takes the keyboard's own codes (exe slip).
            engine_.input->keys.useCode(2);
            if (m.finishText < 0) m.finishText = 0;
        }
    } else {
        if (m.runMode != RunMarks::kNone) {
            for (int group = 0; group < screen.rules().groups; ++group) {
                for (int i = 0; i < engine_.screen().perGroup(); ++i) {
                    Image& image = screen.picture(group, i);
                    if (image.gliding()) image.finishShortMove();
                }
            }
        }
        while (screen.opening() && !screen.takenOver()) Fiber::yield();

        if (marks.wait && state == kVoice) {
            if (script.variable(kVarPagesAlone) != 0 &&
                ((m.runMode != RunMarks::kNone && m.runMode != RunMarks::kUntilMessage) || ranWhenBegun)) {
                showAll(true);
            }
            // CARTAGRA.exe: every run mode but the one that goes to the block's end is over at a wait.
            const auto passesWait = [&] {
                return m.runMode == RunMarks::kNextWhole || (rules_.runModesKnowWaits && m.runMode == RunMarks::kNone);
            };
            if (typed() || script.variable(kVarPagesAlone) != 0 ||
                (rules_.runModesKnowWaits && m.runMode != RunMarks::kNone && !passesWait())) {
                // "The next message whole" goes on over a message without a text, or behind one.
                bool goesOn = false;
                if (passesWait() && pageMode == 0 && !ranWhenBegun) {
                    // (The first text is asked for in the first language, the other one in the language on show.)
                    const ShownText& before = blockTexts[static_cast<size_t>(index < 2 ? 0 : index - 1)];
                    goesOn = blockTexts[0].text[0].empty() || before.text[static_cast<size_t>(engine_.language)].empty();
                }
                if (!goesOn) {
                    if (rules_.runModesKnowWaits && script.variable(kVarPagesAlone) == 0) showAll(true);
                    endRunMode();
                }
                state = kMayEnd;
                restoredText = false;
            }
        }
    }
    if (m.finishText != 0) m.finishText = -1;
}

// ---- a message holds the script and is not ending yet ---------------------------------------------------------------

// 0x1401d55a4 to 0x1401d5aea: skipping and going back; and variable 26019, with which a block's last message ends by itself.
void MessageWin::skipOrGoBack(bool back, bool lineRead) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    const Options& options = *engine_.options;
    const Keys& keys = engine_.input->keys;

    if (script.variable(kVarRunsBehindDialogs) != 0 && !script.mayShorten()) {
        if (marks.finish) endsIn = 1;
        return;
    }
    if (!(textReady() && script.mayShorten() &&
          (options.skipAll == 1 || (options.skipAll == 0 && lineRead) || m.runMode == RunMarks::kNextWhole ||
           m.runMode == RunMarks::kFinish || m.emptyTexts != 0 || (options.skipAll == 2 && lineRead && quiet)))) {
        if (back && textReady() && state > kLaidOut) {
            if (engine_.sound->voice(0).busy()) engine_.scriptSounds().stopVoices(8);
            showAll(true);
            // 0x1401ccfd0: the script waits for nothing any more.
            Context& context = script.context();
            context.waits.pictureFrames = context.waits.frames + 0.0;
            context.waits.frames = 0.0;
            context.running = false;
            context.waits.skipSwitch = 0;
            if (script.goBack(false)) held = 0;
        }
        return;
    }

    const bool restLater = script.variable(kVarRestLater) != 0;
    if (script.variable(kVarPagesAlone) != 0) {
        endPageWait();
        if (rules_.runModesKnowWaits && m.runMode == RunMarks::kFinish && marks.finish) {
            if (!typing()) script.setRunMode(RunMarks::kNone);
            return;
        }
        if (m.runMode == RunMarks::kNextWhole) script.setRunMode(RunMarks::kFinish);
    } else {
        if (reveals[0].waiting() && m.emptyTexts != 0) {
            m.emptyTexts = 0;
            return;
        }
        if (showAll(!restLater)) {
            if (!restLater) {
                const MessageMarks& main = script.context().marks;
                if (m.emptyTexts == 0 && !main.finish && !main.wait && !voiceFollows) m.emptyTexts = 1;
                return;
            }
            showsRestLater = true;
        } else {
            if (m.runMode == RunMarks::kFinish && reveals[0].waiting()) return;
            if (pageWaits()) return;
            if ((keys.isPressed(Action::GoOn) || keys.isPressed(Action::NextWholeMessage) || engine_.input->pointers.tapped()) &&
                marks.cont) {
                m.emptyTexts = signOnShow ? 2 : 1;
            }
        }
    }
    endsIn = 1;
    stopVoiceAtEnd();
}

// 0x1401d5d37 to 0x1401d615c: "go on", a tap, or the auto mode ends a message that waits. tappedArea: of the window's touch
// list, -1 = no tap.
void MessageWin::goOnByPlayer(bool back, int tappedArea) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const bool restLater = script.variable(kVarRestLater) != 0;

    if (keys.isPressed(Action::NextWholeMessage)) {
        const bool rest = showAll(!restLater);
        if (rest || (rules_.runModesKnowWaits && typingWhenFrameBegan)) {
            if (!restLater) return;
            showsRestLater = true;
            script.setRunMode(RunMarks::kNextWhole);
            endsIn = 1;
        } else {
            if (!voiceFollows)
                script.setRunMode(rules_.runModesKnowWaits && following().waitComes ? RunMarks::kToNextWait : RunMarks::kNextWhole);
            m.emptyTexts = 0;
            if (script.variable(kVarPagesAlone) != 0) script.setRunMode(RunMarks::kFinish);
            if (!reveals[0].waiting()) endsIn = 1;
        }
        input.pointers.use(0);
        return;
    }

    if (keys.isPressed(Action::GoOn) || tappedArea >= 0) {
        if (keys.isPressed(Action::GoOn) && !keys.isPressed(bit(Key::WheelDown))) {
            input.pointers.use(0);
            input.hideCursor();
        }
        if (rules_.goOnEndsAutoMode && m.autoMode == 1 && !keys.isPressed(bits(Key::Right, Key::WheelDown))) {
            m.autoMode = 0;
            return;
        }
        if (!typed() && script.variable(kVarClickWaits) != 0) return;
        const auto end = [&] {
            if (engine_.sound->voice(0).busy()) stopVoiceAtEnd();
            endsIn = 1;
        };
        if (!showAll(!restLater)) {
            if (!reveals[0].waiting()) end();
            return;
        }
        if (restLater) {
            showsRestLater = true;
            end();
        }
        const MessageMarks& main = script.context().marks;
        if (m.emptyTexts == 0 && !main.finish && !main.wait) m.emptyTexts = 1;
        return;
    }

    if (script.variable(kVarRunsBehindDialogs) == 0 && !choiceFollows && wantsToHide()) {
        if (!swipeSignDrawn && question == kNoQuestion) engine_.screen().evScroll().open(1);
    } else if (!back && autoLeft != 0.0 && autoLeft <= engine_.clock->unitsPerFrame() && !engine_.sound->voice(0).busy() &&
               !questionOrQuiet() && !showAll(true)) {
        // The auto mode goes on. (With the developers' switches 0x140583b0c and 0x141642750 while the voice sounds, too.)
        endsIn = 1;
        input.hideCursor();
    }
}

// 0x1401d4a47 to 0x1401d6189: one frame of a message that holds the script, on an open window. False: the frame is over;
// `gone` then says that nothing holds the script any more, and only the window's own end is still to be looked at.
bool MessageWin::frameOfStandingMessage(bool restoring, bool& gone) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;

    // ---- one message back
    bool back = false;
    if (!script.mayGoBack() || engine_.saveLoad().startedWithParents()) {
        m.rewindMode = 0;
        m.fastestRewind = false;  // Kanon.exe has no such mark
    } else if (!script.mayShorten() && !script.restoringOrLoaded() && !engine_.tasks->anyTask(TaskRule::NoRewinding) &&
               ((m.swipe == 0 && keys.isHeld(Action::RewindWhileHeld) &&
                 kRewindEvery <= engine_.clock->counter() - rewindSince) ||
                m.rewindMode != 0 || (m.swipe < -1 && 1.0f <= input.pointers.rewindAmount(m.swipe != 0)))) {
        script.mayReadHistoryAhead(keys.isPressed(Action::RewindSwitch));
        back = true;
    }

    if (menusOfStandingMessage(back, restoring)) return false;
    if (!back) askToJump();
    if (held == 0) {
        gone = true;
        return false;
    }
    if (!onShow(window)) window.show(0x14, 0);
    settleRunMode();

    // ---- the auto mode
    const bool lineRead = script.lineRead();
    int tappedArea = -1;
    if (input.pointers.tapped() && script.hasFocus()) tappedArea = areas.under(input.pointers);
    const int32_t reading = engine_.logVoice().readingTime();
    if (m.autoMode == 0 || reading == 0 || m.swipe != 0) {
        autoLeft = 0.0;
    } else {
        if (typed() && !back && !keys.isHeld(Action::Log) && !value29133) {
            if (autoLeft == 0.0 || autoFor != reading || keys.isHeld(Action::RewindWhileHeld) || questionOrQuiet())
                beginAutoRest();
            else
                countAutoRest();
        }
        autoFor = reading;
    }

    // ---- the end of the message
    skipOrGoBack(back, lineRead);
    if (marks.cont && !marks.wait && !keys.isPressed(Action::GoOn) && !keys.isPressed(Action::NextWholeMessage) &&
        !keys.isPressed(Action::RewindWhileHeld) && script.variable(kVarRunsBehindDialogs) == 0 && tappedArea == -1 &&
        m.finishText == 0 && !choiceFollows) {
        // It goes on by itself.
        if (wantsToHide() && !swipeSignDrawn && question == kNoQuestion) engine_.screen().evScroll().open(1);
        if (textAndVoiceOver()) endsIn = 1;
    } else if (script.variable(kVarMessageEndsAlone) != 0) {
        if (textAndVoiceOver()) endsIn = kEndsAlone;
    } else {
        goOnByPlayer(back, tappedArea);
    }
    if (marks.finish && !marks.wait && typed()) endsIn = 1;
    return true;
}

// 0x1401d61d9 to 0x1401d6278: the next MESSAGE behind this one has a text.
bool MessageWin::textComesNext() {
    Script& script = engine_.script();
    Context& look = script.look;
    look.copyLight(script.context());
    while (look.fetch() != op(Op::END) && look.command() != -1) {
        if (look.runOwn() || look.command() != op(Op::MESSAGE)) continue;
        OperandReader& in = look.operands();
        in.i16();
        return !in.text().bytes.empty();
    }
    return false;
}

// ---- no message on show ---------------------------------------------------------------------------------------------

// 0x1401d64c3 to 0x1401d6bfb: the keys while the script runs without a message on an open window.
void MessageWin::frameWithoutMessage(bool restoring) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    TaskList& tasks = *engine_.tasks;
    const Options& options = *engine_.options;
    ClearSave& clearSave = engine_.clearSave();
    Dialog& dialog2 = engine_.dialog2();

    if (autoLeft != 0.0) autoLeft = static_cast<double>(engine_.logVoice().readingTime());

    // A jump that the player has agreed to begins as soon as no choice is open.
    const auto startQuietJump = [&] {
        if (tasks.anyTask(TaskRule::Selection) || !quiet) return;
        script.startJump(1);
        quiet = false;
    };
    const bool free = !(rules_.menusWithoutMessage && gameTaskHolds()) && script.jumpState == 0 &&
                      question == kNoQuestion && !quiet && !script.restoringOrLoaded() && !script.jumpedBack &&
                      (script.hasFocus() || clearSave.hasInput() || hasFocus()) && !m.filmRuns && !tasks.anyTask(TaskRule::NoSaving);
    if (rules_.menusWithoutMessage && (textOnShow || !free) && menuWaitsForMessage(restoring)) return;
    if (!free) {
        startQuietJump();
        return;
    }
    if (textOnShow) {
        askToJump();
        return;
    }
    if (m.finishText != 0 || m.swipeStep != 0 || (m.skipping && !rules_.menusWithoutMessage) || windowHidden()) return;

    // ---- the jumps
    SelectWin& choice = engine_.selectWin();
    if (m.mayBeSaved != 0 && ((script.startedWithParents() && (!choice.startedWithParents() || choice.notChoosing())) ||
                              clearSave.startedWithParents())) {
        if (rules_.jumpNotesUnread) {
            blockUnread = !script.blockRead();
            blockUnreadKnown = true;
        }
        const auto flickCounts = [&] {
            return areas.under(input.pointers) == 0 || (tasks.anyTask(TaskRule::NoSkipping) && tasks.anyTask(TaskRule::NoRewinding));
        };
        const bool dialogLets = !dialog2.startedWithParents() || dialog2.kind != 0;  // 0x1410cc828
        // 0x1401b16c0, as ClearSave::answered().
        const bool dialogAnswered =
            dialog2.answer >= 0 && (dialog2.leaving || dialog2.list.decided != ItemSelect::kNothing || !dialog2.startedWithParents());
        const bool forward = (flickCounts() && ((options.swipeReversed == 0 && input.pointers.flicksRight()) ||
                                                (options.swipeReversed == 1 && input.pointers.flicksLeft()))) ||
                             keys.isPressed(Action::JumpForward) || (options.sideButtons == 1 && input.mouse.forward.clicked());
        if (!clearSave.startedWithParents() && dialogLets && forward) {
            if (script.blockRead()) askJumpForward();
        } else if (dialogLets && !(dialog2.startedWithParents() && dialogAnswered) && !keys.isPressed(bit(Key::Decide)) &&
                   (script.anyUndo() || (!rules_.backNeedsWait && script.context().undoPending != 0)) &&
                   ((flickCounts() && ((options.swipeReversed == 0 && input.pointers.flicksLeft()) ||
                                       (options.swipeReversed == 1 && input.pointers.flicksRight()))) ||
                    keys.isPressed(Action::JumpBackward) || (options.sideButtons == 1 && input.mouse.back.clicked()))) {
            askJumpBack();
        }
    }
    startQuietJump();

    if (rules_.menusWithoutMessage) {
        menusWhileNothingStands(restoring);
        return;
    }
    // ---- the menus, only with variable 26037
    if (m.skipping || tasks.anyTask(TaskRule::NoMenus) || tasks.anyTask(TaskRule::NoLog) ||
        script.variable(kVarRunsBehindDialogs) != 0 || choiceIsTask || script.rebuildStep != 0 || restoring || !script.hasFocus() ||
        engine_.saveLoad().startedWithParents() || script.variable(kVarMenusAnyTime) == 0) {
        return;
    }
    if (logAsked()) {
        openLog(false);
    } else if (systemMenuAsked()) {
        asked.menu = 0;
        engine_.systemMenu().start();
    } else if (quickLoadPressed() && engine_.saveDataMan().quickLoad() == 1) {
        engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
    }
}

// CARTAGRA.exe 0x140237ba0 and 0x14023a525: a task of the game's own that takes the input, or waits at its own commands, still
// holds the script. A player's jump would go away from under it.
bool MessageWin::gameTaskHolds() const {
    for (const Task* task : engine_.tasks->gameTasks()) {
        if ((task->commandOnlyOnce || task->takesInput) && !task->scriptMayGoOn()) return true;
    }
    return false;
}

// CARTAGRA.exe 0x14023a3cd to 0x14023a435, for both of its callers: the first command with a text number is looked for; if it
// is a MESSAGE, the menu opens when that stands.
void MessageWin::askMenuForNextMessage() {
    Script& script = engine_.script();
    Context& look = script.look;
    look.copyLight(script.context());
    do {
        if (look.fetch() == op(Op::END) || look.command() < 0) return;
    } while (look.runOwn() || !look.hasTextNumber);
    if (look.command() == op(Op::MESSAGE)) asked.menu = 1;
}

// CARTAGRA.exe 0x14023a57a to 0x14023a76c: a text stands or nothing may be jumped to; the system menu is asked for while a skip
// mode runs, or with variable 26037. True: the frame is over.
bool MessageWin::menuWaitsForMessage(bool restoring) {
    Script& script = engine_.script();
    const RunMarks& m = script.marks;
    TaskList& tasks = *engine_.tasks;
    if (tasks.anyTask(TaskRule::NoMenus) || tasks.anyTask(TaskRule::NoLog) || script.variable(kVarRunsBehindDialogs) != 0 ||
        choiceIsTask || script.rebuildStep != 0 || restoring || !(script.hasFocus() || hasFocus()) ||
        engine_.saveLoad().startedWithParents()) {
        return false;
    }
    if (script.variable(kVarMenusAnyTime) == 0 && !m.skipping && !m.skipAsked && !m.fastestSkip) return false;
    if (script.variable(kVarNoSystemMenu) != 0 || !systemMenuAsked()) return false;
    askMenuForNextMessage();
    return true;
}

// CARTAGRA.exe 0x140237f00 to 0x14023a51d: log, system menu and quick load while no message is on show.
void MessageWin::menusWhileNothingStands(bool restoring) {
    Script& script = engine_.script();
    const RunMarks& m = script.marks;
    const Keys& keys = engine_.input->keys;
    TaskList& tasks = *engine_.tasks;
    if (tasks.anyTask(TaskRule::NoMenus) || tasks.anyTask(TaskRule::NoLog) || script.variable(kVarRunsBehindDialogs) != 0 ||
        choiceIsTask || script.rebuildStep != 0 || restoring || !(script.hasFocus() || hasFocus()) ||
        engine_.saveLoad().startedWithParents() || engine_.logVoice().startedWithParents()) {
        return;
    }
    if (script.variable(kVarNoLog) == 0 &&
        ((keys.isPressedAlone(Action::Log) && !value29133) || (engine_.input->pointers.flicksDown() && !keys.isHeld(~kStick)) ||
         asked.log != 0)) {
        openLog(false);
        return;
    }
    if (script.variable(kVarNoSystemMenu) == 0 && systemMenuAsked()) {
        if (m.skipping || m.skipAsked || m.fastestSkip) {
            askMenuForNextMessage();
            return;
        }
        asked.menu = 0;
        // Its item for saving works only where the quick save would.
        const bool mayQuickSave = startedWithParents() && (script.hasFocus() || hasFocus()) && (!following().closes || goesOnUnheld) &&
                                  ((textOnShow && state != kNew && state != kLaidOut && !m.skipping && m.rewindMode == 0 && !quiet) ||
                                   goesOnUnheld) &&
                                  !tasks.anyTask(TaskRule::NoMenus) && script.variable(kVarRunsBehindDialogs) == 0;
        engine_.systemMenu().withoutSaving = !mayQuickSave;
        engine_.systemMenu().start();
        return;
    }
    if (!quickLoadPressed()) return;
    if (script.variable(kVarNoQuickSave) == 0) {
        if (engine_.saveDataMan().quickLoad() == 1) engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
    } else if (script.variable(kVarNoQuickSaveQuietly) == 0) {
        Dialog& dialog = engine_.dialog();
        dialog.ask(Dialog::kButton, dialog.fixedText(FixedText::QuickLoadForbidden), -1, 0);
        dialog.shade = Dialog::kMenuShade;
    }
}

// ---- 0x1401d48fb to the end -----------------------------------------------------------------------------------------

void MessageWin::frameRest(bool stays, bool restoring) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;

    // The window is hidden: nothing goes on, and the auto mode waits the whole time again when it is back.
    if (windowHidden() && state > kNew && held != 0 && endsIn == 0 && holdsScript == 0) {
        if (m.autoMode != 0 && autoLeft != 0.0) beginAutoRest();
        return;
    }
    const bool focus = script.variable(kVarRunsBehindDialogs) != 0 || script.hasFocus() || hasFocus();
    if (!(focus && !windowHidden() && state > kNew && !stays && onShow(window) && !window.fades())) {
        frameWithoutMessage(restoring);
        return;
    }

    if (endsIn == 0 && holdsScript == 0 && held != 0) {
        bool gone = false;
        if (!frameOfStandingMessage(restoring, gone)) {
            if (gone && !script.startedWithParents()) close(-1, false);
            return;
        }
    } else {
        // It is ending already, or the script runs on under its text.
        if (menus(restoring)) return;
        const int32_t reading = engine_.logVoice().readingTime();
        if (m.autoMode == 0 || reading == 0 || m.swipe != 0) {
            autoLeft = 0.0;
        } else {
            // While the block goes on with another text the rest stands still.
            if ((marks.finish || !textComesNext()) && typed()) {
                if (autoLeft <= 0.0 || autoFor != reading || engine_.input->keys.isHeld(Action::RewindWhileHeld) ||
                    questionOrQuiet())
                    beginAutoRest();
                else
                    countAutoRest();
            }
            autoFor = reading;
        }
    }

    if (held != 0 && endsIn != 0 && !script.restoringOrLoaded()) {
        if (--endsIn == 0) {
            endMessage();
            script.noteInput();  // 0x140081690 on 0x140f396a0
        }
    }
    if (!script.startedWithParents()) close(-1, false);
}

}  // namespace nyan::luca
