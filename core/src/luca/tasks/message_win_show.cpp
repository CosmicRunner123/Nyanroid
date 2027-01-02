// The message window, the middle part (task::cMessageWin, Kanon.exe 0x1401d70b0 to 0x1401dc400): the keys for the menus while a
// message waits, the looks ahead at a message's end, the slots that draw, and how a text is taken over, shown and closed.
// tasks/message_win.hpp has the class, private/docs/luca-trace/tasks-message-rest-1.md the table of what is ported.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_look.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int op(Op o) { return static_cast<int>(o); }

// Variables of CARTAGRA.exe's scripts (0x14023ad60).
constexpr EngineVar kVarMenuInsideBlock{26037};  // the system menu may be asked for inside a block
constexpr EngineVar kVarNoSystemMenu{26043};     // the system menu is refused

constexpr uint64_t kStick = bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight);  // 0xf0000

constexpr EngineVar kVarAutoStays{26003};
constexpr EngineVar kVarNoSigns{26038};  // with 26003: no sign at the top; alone: neither the one for skipping nor for rewinding

constexpr EngineVar kVarOneTextColour{26014};    // texts read before have no colour of their own
constexpr EngineVar kVarWindowStaysOpen{26036};  // close() leaves staysOpen and variable26036 alone

// Parts::indicator()'s rows: Kanon.exe 0x140fe0a30, 0x140fe63d0, 0x140febd70, 0x140ff1710.
enum Sign : int { kSkipSign = 0, kRewindSign = 1, kAutoSign = 2, kJumpSign = 3 };

// A picture is on show: 0x140032170 (as in message_win_draw.cpp).
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

// 0x14017b680.
bool scriptRuns(const Script& script) {
    return script.startedWithParents() && (!script.usesPhases || script.phase() == Task::Phase::Run);
}

// The line on show may be skipped by the options: all of them, or the read ones. Written out wherever it is asked.
bool optionsSkip(Engine& engine) {
    const int all = engine.options->skipAll;  // 0x140514ce4
    return all == 1 || (all == 0 && engine.script().lineRead());
}

}  // namespace

// ---- the menus' keys ------------------------------------------------------------------------------------------------

// !wait, cont, and no look ahead has found a voice or a choice (+0x24f34, 35, 48, 49): this message and the next are one, and
// a menu has to wait until the block stands.
bool MessageWin::blockGoesOn() const { return !marks.wait && marks.cont && !voiceFollows && !choiceFollows; }

// The run mode that finishes the text on show, unless variable 26013 forbids starting one. In 0x1401d70b0, three times.
void MessageWin::finishForMenu() {
    Script& script = engine_.script();
    if (script.marks.runMode != RunMarks::kNone || script.variable(kVarNoSkipping) == 0) script.marks.runMode = RunMarks::kFinish;
}

// The player hides the window: the three actions for it, the mouse's right or middle button if the options give them that,
// and, if two fingers are not for the language, a pinch or a second finger. In 0x1401d70b0 (0x1401d71ea to 0x1401d735b).
// Left out: with the developers' switch 0x140583b0c above 1 the pad's Down takes the first action's place.
bool MessageWin::wantsToHide() {
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const Options& options = *engine_.options;
    if (keys.isPressed(Action::HideWindow) || keys.isPressed(Action::HideWindowStick) || keys.isPressed(Action::HideWindowStick2))
        return true;
    if (options.twoFingers == 0 && input.pointers.pinch(300.0f, 200.0f, 10.0f) != 0.0f) return true;
    if (options.rightClick == 1 && input.mouse.right.clicked()) return true;
    if (options.wheelButton == 1 && input.mouse.middle.clicked()) return true;
    if (options.twoFingers != 0) return false;
    // (The marks 0x1416324c8 and 0x1416324c9, which the exe sets here and wherever it asks for the pointers, are read by nobody
    // but the code that sets them.)
    return input.pointers.pressed(1) || (input.pointers.down(1) && input.pointers.pressed(0));
}

// The keys, buttons and flicks for hiding the window, the log, the system menu and quick load while a message waits; then the
// jumps (askToJump). A menu that is asked for inside a block only leaves its mark and finishes the text: MAIN opens it when
// the block stands. Kanon.exe 0x1401d70b0, CARTAGRA.exe 0x14023ad60, LUNARiA.exe 0x1401d4760 (the same as Kanon.exe's),
// AIR.exe 0x1401dc640.
bool MessageWin::menus(bool notMenu) {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const Options& options = *engine_.options;
    TaskList& tasks = *engine_.tasks;

    if (script.jumpState != 0) return false;  // 0x1414e0010
    if (question != kNoQuestion) return false;
    if (quiet) return false;
    if (script.rewindBegins()) return false;
    if (script.restoring) return false;       // 0x1414dffcd
    if (script.fromSave) return false;        // 0x1414db449
    if (script.jumpedBack) return false;      // 0x1414db448
    // The input is the script's, or ClearSave's (0x1410b5be0), or the second dialog's (0x1410c8610).
    if (!script.hasFocus() && !engine_.clearSave().hasFocus() && !engine_.dialog2().hasFocus()) return false;
    if (m.filmRuns) return false;
    if (choiceFollows) return false;
    if (following().closes) return false;

    const bool behindDialogs = script.variable(kVarRunsBehindDialogs) != 0;
    if (!behindDialogs && wantsToHide() && !swipeSignDrawn && question == kNoQuestion) engine_.screen().evScroll().open(1);

    const bool noKeyHeld = !keys.isHeld(~kStick);
    // AIR.exe 0x1401e35c0: a message that ends without a wait is not one with the next.
    const auto goesOn = [&] { return (!rules_.blockEndLooksAhead || !endsWithoutWait()) && blockGoesOn(); };

    // ---- the log
    {
        // CARTAGRA.exe: variable 26010 refuses it, and +0x29133 its key.
        const bool allowed = !rules_.menusByVariables || script.variable(kVarNoLog) == 0;
        const bool key = keys.isPressedAlone(Action::Log) && !(rules_.menusByVariables && value29133);
        if (allowed && (key || (input.pointers.flicksDown() && noKeyHeld) || asked.log != 0) && textReady() && !m.skipping &&
            !tasks.anyTask(TaskRule::NoMenus) && !behindDialogs && !tasks.anyTask(TaskRule::NoLog) && !choiceIsTask && goesOn() &&
            nothingAsked()) {
            asked.log = static_cast<uint8_t>((input.pointers.flicksDown() ? 1 : 0) + 1);
            finishForMenu();
            endPageWait();
        }
    }

    // ---- the system menu, when quick load is not asked for
    if ((!quickLoadPressed() && asked.quickLoad == 0) || behindDialogs) {
        const auto menuAllowed = [&] { return !rules_.menusByVariables || script.variable(kVarNoSystemMenu) == 0; };
        // CARTAGRA.exe: variable 26037, or skipping that is asked for, lets it be asked inside any message.
        const auto inside = [&] {
            if (goesOn()) return true;
            return rules_.menusByVariables && (script.variable(kVarMenuInsideBlock) != 0 || m.skipAsked || m.fastestSkip);
        };
        if (!quiet && texts[static_cast<int>(engine_.language)].hasText() && !engine_.saveLoad().startedWithParents() &&
            menuAllowed() &&
            (keys.isPressedAlone(Action::SystemMenu) || (input.pointers.flicksUp() && noKeyHeld) || asked.menu != 0 ||
             (options.rightClick == 0 && input.mouse.right.clicked()) || (options.wheelButton == 2 && input.mouse.middle.clicked())) &&
            !engine_.systemMenu().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus) && !behindDialogs && !notMenu &&
            script.rebuildStep == 0 && !m.skipping && !choiceIsTask && inside() && nothingAsked()) {
            asked.menu = 1;
            finishForMenu();
            endPageWait();
        }
        askToJump();
        return false;
    }

    // ---- quick load
    const auto refused = [&] {
        return engine_.saveLoad().startedWithParents() || tasks.anyTask(TaskRule::NoMenus) || script.variable(kVarNoQuickSave) != 0;
    };
    if (!refused() && script.variable(kVarNoQuickSaveQuietly) == 0 && !choiceIsTask &&
        !(rules_.blockEndLooksAhead && endsWithoutWait())) {
        Dialog& dialog = engine_.dialog();
        FixedText text;
        // The exe asks again; between the two nothing has changed.
        if (refused() || choiceIsTask) {
            text = FixedText::QuickLoadForbidden;
        } else {
            const int found = engine_.saveDataMan().quickLoad();  // 0x14121f060
            if (found == 1) {
                if (!blockGoesOn()) {
                    engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
                    asked.quickLoad = 0;
                    return true;
                }
                if (!nothingAsked()) return true;
                asked.quickLoad = 1;
                finishForMenu();
                return true;
            }
            text = found == 2 ? FixedText::QuickSaveBroken : FixedText::NoQuickSave;
        }
        dialog.ask(Dialog::kButton, dialog.fixedText(text), -1, 0);
        dialog.shade = Dialog::kMenuShade;  // 0x1410bac04
    }
    return true;
}

// ---- the looks ahead when a message ends ----------------------------------------------------------------------------

// The first look ahead of 0x1401d7de0 (0x1401d8130 to 0x1401d8780), over the light copy of the main context that the caller has
// made: whether a WAIT, DRAW or WIPE comes before the walk stops. On its way it notes that the faces go with the texts
// (facesGo, nameShown 2 -> 3) and whether the window is closed before the next picture (value2110).
// CARTAGRA.exe 0x14023be90 (ends at a music that follows a stop: musicEndsLook), LUNARiA.exe 0x1401d5460 and AIR.exe
// 0x1401dd3a0 (as Kanon.exe; the group number is 9 there, their faces' group).
bool MessageWin::lookForPicture() {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    const Style& style = *engine_.style;
    Context& look = script.look;
    const auto goWithTexts = [&] {
        facesGo = true;
        if (nameShown == 2) nameShown = 3;
    };

    int draws = 0;
    bool musicStopped = false;  // a BGM 0 with frames was passed
    bool drawn = false;         // one DRAW or WIPE was passed, and no WAIT since
    bool picture = false;
    if (look.fetch() == op(Op::END)) return false;
    while (look.command() != -1) {
        const int command = look.command();
        OperandReader& in = look.operands();
        if (!look.runOwn() && command != op(Op::SE_STOP) && command != op(Op::SETCGFLAG)) {
            if (command == op(Op::BGM)) {
                const int32_t number = in.i16();
                const int32_t frames = in.i16();
                if (number == 0 && frames != 0) {
                    musicStopped = true;
                } else if (musicStopped && number != 0) {
                    goWithTexts();
                    if (rules_.musicEndsLook) break;
                    musicStopped = false;
                }
            } else if (command == op(Op::SE)) {
                in.s8();
                in.i16();
                if (in.s8() == 1) {
                    goWithTexts();
                    break;
                }
            } else if (command == op(Op::SHAKE) || command == op(Op::SHAKELIST)) {
                // Passed. (CARTAGRA.exe has them among the pictures' commands below, where nothing happens to them either.)
            } else if (command >= op(Op::INIT) && command <= op(Op::QUAKE) && command != op(Op::WAIT) && command != op(Op::DRAW) &&
                       command != op(Op::WIPE)) {
                // The pictures' commands, WAIT_BSKIP among them.
                if (command == op(Op::INIT)) {
                    in.s8();
                    in.s8();
                }
                if (command == op(Op::IMAGELOAD) || command == op(Op::IMAGEUPDATE)) {
                    // A picture of the faces' group doesn't count (8; LUNARiA.exe and AIR.exe 9).
                    if (in.s8() != screen.facesGroup() && drawn) goWithTexts();
                }
            } else {
                if (command == op(Op::WAIT_COUNT) && !marks.cont) {
                    facesGo = true;
                    nameShown = 3;
                }
                if (command == op(Op::MESSAGE)) {
                    bool faceOnShow = false;
                    for (int i = 0; i < 10; ++i) {
                        const Image& face = screen.picture(screen.facesGroup(), i);
                        // 0x140032170.
                        if (face.stateNow() != -1 && face.visible &&
                            (face.alpha.state != Fader<int>::Rising || face.alpha.delay == 0.0f))
                            faceOnShow = true;
                    }
                    if (nameShown == 2 || faceOnShow) {
                        // As the exe reads it: a number, one text, a byte and two numbers, whatever the message has there.
                        in.i16();
                        in.text();
                        in.s8();
                        in.i16();
                        if (in.i16() == 0) facesGo = true;
                    }
                    break;
                }
                if (command == op(Op::CLOSE_WINDOW)) {
                    in.i16();
                    if (in.s8() == 0 || style.closeStopsLook || !style.pageFadePicture) break;
                    value2110 = 1;
                } else if (command != op(Op::FADE_WINDOW)) {
                    if (command == op(Op::WAIT)) {
                        picture = true;
                        if (nameShown == 2) nameShown = 3;
                        drawn = false;
                    } else if (command == op(Op::DRAW) || command == op(Op::WIPE)) {
                        picture = true;
                        if (value2110 != 0) value2110 = -1;
                        if (++draws == 2) {
                            if (nameShown == 2) nameShown = 3;
                        } else {
                            drawn = true;
                        }
                    } else if (command == op(Op::VOLUME)) {
                        // Passed. (The exe also asks for INIT to TONE here, which never get this far.)
                    } else if (command == op(Op::TASK)) {
                        const Task* task = script.askedTask(look);  // 0x1401ae4e0
                        if (!task || !task->overPictures) break;
                    } else if (command == op(Op::EX)) {
                        const int32_t code = in.i16();
                        if (code != 7 && code != 999) break;
                    } else {
                        break;  // MOVIE, and everything else
                    }
                }
            }
        }
        if (look.fetch() == op(Op::END)) break;
    }
    return picture;
}

// The second look ahead of 0x1401d7de0 (0x1401d8790 to 0x1401d88f0), for a message that goes on without a wait, has a text in
// the language on show and is shown in run mode 1: if the next MESSAGE has an empty text and variable 26019 is 0, the run mode
// ends there and empty texts are passed over. The same in CARTAGRA.exe, LUNARiA.exe and AIR.exe.
void MessageWin::lookForEmptyText() {
    Script& script = engine_.script();
    Context& look = script.look;
    if (look.fetch() == op(Op::END)) return;
    while (look.command() != -1) {
        const int command = look.command();
        if (!look.runOwn()) {
            if (command == op(Op::SELECT) || command == op(Op::CLOSE_WINDOW) || command == op(Op::TASK) ||
                command == op(Op::LOG_BEGIN)) {
                break;
            }
            if (command == op(Op::MESSAGE)) {
                OperandReader& in = look.operands();
                in.u16();  // 0x1401affd0
                if (in.text().bytes.empty() && (!rules_.emptyTextAsksDialogs || script.variable(kVarRunsBehindDialogs) == 0)) {
                    if (script.marks.runMode == RunMarks::kNextWhole) script.noteRunModeOver();  // 0x1400a1180
                    script.marks.runMode = RunMarks::kNone;
                    script.marks.emptyTexts = 1;
                }
                break;
            }
            if (command == op(Op::WAIT)) break;
        }
        if (look.fetch() == op(Op::END)) break;
    }
}

// ---- the slots that draw --------------------------------------------------------------------------------------------

// Slot 3, Kanon.exe 0x1401d8c90; CARTAGRA.exe 0x14023cda0, LUNARiA.exe 0x1401d6300 and AIR.exe 0x1401de2a0 are the same but for
// prepareLook() at the end of the first two. The window's fade goes on here, the faces take its alpha, and the text is typed.
void MessageWin::prepareDraw() {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    if (onShow(window)) {
        const int left = window.alpha.stepOwn(engine_.motion, engine_.motionRules, 1);
        if (left == 0 && window.visible) {
            if (window.leavesAtEnd) window.drop();
            else window.hide();
        }
    }
    // 0x1414d1edc, the main context's mark: a window that only fades in or out keeps its text while the script has it open.
    if (!onShow(window) && !script.context().windowOnShow && held == 0) textOnShow = false;

    for (int i = 0; i < 10; ++i) {
        Image& face = screen.picture(screen.facesGroup(), i);
        if (!onShow(face)) continue;
        window.alpha.look(engine_.motion, engine_.motionRules);
        // 0x14003e730 with an upper end, written out.
        const int alpha = std::min(window.alpha.value(), 0xff);
        if (alpha >= 0) {
            for (uint32_t& corner : face.color) corner = (corner & 0xffffff) | static_cast<uint32_t>(alpha) << 24;
        }
        face.layerAlpha = 0xff;
        face.prepareDraw();
    }

    // The text appears only where the player can see it, and no faster while it is being skipped.
    const auto typesNow = [&] {
        if (engine_.images->lookingAtCg || script.jumping() || quiet || !onShow(window)) return false;
        if (!reveals[0].hasText() || state <= kLaidOut || !textReady()) return false;
        if (script.mayShorten() && optionsSkip(engine_)) return false;
        if (script.restoring || script.fromSave) return false;
        return pageMode == 0 || !window.fades();  // 0x1400568e0
    };
    if (typesNow()) {
        for (TextReveal& reveal : reveals) reveal.step(engine_.clock->units());
    }
    prepareLook();
}

// Slot 17, Kanon.exe 0x1401d8ff0; the same in the other three. The scene has been captured for a menu: a window that only ran
// quietly to the next choice begins the jump, unless a choice is open or the picture is just changing.
// Left out: with the style's mark +0x4d5 (0x141640625, set in no exe) a window that fades is drawn into a render of its own
// (+0x22e10, mark +0x24da8) over the capture, and slot 18 then draws that.
void MessageWin::afterCapture() {
    if (engine_.tasks->anyTask(TaskRule::Selection) || !quiet || engine_.screen().opening() || textOnShow) return;
    engine_.script().startJump(1);
    takeTextsAway();
    for (size_t l = 0; l < static_cast<size_t>(languageCount(engine_.game)); ++l) {
        TextLine& name = names[l];
        TextLayout::resetLine(name);  // 0x140175b10
        name.height = static_cast<int16_t>(engine_.style->textSize[0]);  // as in textsOff()
    }
    nameShown = 0;
    quiet = false;
    window.alpha.look(engine_.motion, engine_.motionRules);
    if (window.alpha.busy()) window.alpha.finish();
    window.visible = false;
}

// CARTAGRA.exe 0x1400ed090, LUNARiA.exe 0x140094d60, AIR.exe 0x1400954e0 (all the same): the script's text may be skipped at a
// set speed now.
bool MessageWin::maySkipFastest() {
    Script& script = engine_.script();
    if (script.variable(kVarNoSkipping) != 0 && !script.marks.skipsAll) return false;
    if (engine_.optionsPage().startedWithParents() || engine_.messageLog().startedWithParents()) return false;
    const bool runs = script.startedWithParents() && (script.context().line != 0 || engine_.clearSave().startedWithParents());
    if (!runs && !runsDuring[1]) return false;
    // 0x141075710 and 0x141075711: Ctrl means something else at the moment.
    return !engine_.motion.skipKeyOff && (script.marks.lineMayBeSkipped || runsDuring[1]) && question == kNoQuestion;
}

// Slot 18, Kanon.exe 0x1401d9190, CARTAGRA.exe 0x14023d2b0, LUNARiA.exe 0x1401d6810, AIR.exe 0x1401de7b0. The window is drawn at
// its own step, or right above the scenario's picture while that changes and variable 26032 has the old one move on.
void MessageWin::draw(DrawStep step) {
    const bool underWipe = engine_.script().variable(kVarOldPictureMoves) != 0 && engine_.screen().opening();
    if (step == (underWipe ? DrawStep::MessageUnder : DrawStep::Message)) {
        drawWindow(true);
        return;
    }
    if (step == DrawStep::Menu) drawSigns();
}

// The step for the menus in the same function: which sign stands at the top right: a jump, skipping, rewinding or the auto mode.
void MessageWin::drawSigns() {
    Script& script = engine_.script();
    RunMarks& m = script.marks;
    TaskList& tasks = *engine_.tasks;
    if (engine_.messageLog().startedWithParents() || engine_.saveLoad().startedWithParents() ||
        engine_.clearSave().startedWithParents())
        return;
    if (engine_.movie().startedWithParents() && !engine_.movie().overCapture) return;
    if (!scriptRuns(script) || !script.context().started) return;

    const auto sign = [&] {
        const bool behindDialogs = script.variable(kVarRunsBehindDialogs) != 0;
        if (engine_.images->lookingAtCg || m.windowBusy != 0 || engine_.systemMenu().startedWithParents() || m.filmRuns) return;
        if (script.variable(kVarAutoStays) != 0 && script.variable(kVarNoSigns) != 0) return;

        // ---- what the finger does
        const float amount = std::max(std::min(engine_.input->pointers.swipeAmount(), 1.0f), -1.0f);
        const int direction = engine_.options->dragReversed;  // 0x140514cf4
        swipeSkips = swipeRewinds = false;
        if (m.swipe != 0 && (direction == 0 || direction == 1)) {
            const float forward = direction == 0 ? amount : -amount;
            if (forward > 0.0f && optionsSkip(engine_)) swipeSkips = true;
            if (forward < 0.0f) {
                swipeRewinds = true;
                Pointer& finger = engine_.input->pointers[0];
                if (finger.down || finger.tap) finger.usedTap = true;  // 0x141633330
            }
        }

        // One picture for all languages stands further to the right (Style +0x2650). `at1280`: how far there.
        const auto shift = [&](int at1280) { return width == 0x780 ? at1280 : width * at1280 / 0x500; };
        const auto draw = [&](Sign which, int at1280) {
            if (engine_.style->windowPictureKind == 1) {
                engine_.parts->indicator(which, Language::Japanese, shift(at1280), 0xff);
            } else {
                engine_.parts->indicator(which, engine_.language, 0, 0xff);
            }
        };

        if (script.jumping()) {
            if (!behindDialogs) engine_.parts->indicator(kJumpSign, engine_.language, 0, 0xff);
            return;
        }
        // "Skip" was asked for: CARTAGRA.exe shows the sign before anything else, the others only when nothing is being skipped,
        // so that it is gone while something else has the keys.
        if (rules_.skipAskedShowsFirst && (m.skipAsked || m.fastestSkip)) {
            draw(kSkipSign, 0x3c);
            return;
        }
        SelectWin& choice = engine_.selectWin();
        const bool skips = m.skipping || script.maySkipCommands() || swipeSkips ||
                           (rules_.fastestModes && maySkipFastest() && 0.0 < fastSkipFor);
        if (skips && !swipeRewinds && !quiet && !(choice.startedWithParents() && !choice.notChoosing()) &&
            !tasks.anyTask(TaskRule::NoSkipping) && question == kNoQuestion && m.runMode != RunMarks::kFinish &&
            optionsSkip(engine_) && !script.jumpedBack && script.variable(kVarNoSigns) == 0) {
            if (script.startedWithParents() && (script.hasFocus() || ranDuring[1] || (swipeSkips && rules_.swipeSignWithoutFocus))) draw(kSkipSign, 0x3c);
            return;
        }
        if (m.skipAsked && rules_.skipAskedHasSign) {
            draw(kSkipSign, 0x3c);
            return;
        }
        const Keys& keys = engine_.input->keys;
        const bool rewinds = m.rewindMode != 0 || swipeRewinds || (rules_.fastestModes && 0.0 < fastRewindFor) ||
                             keys.isPressed(Action::RewindWhileHeld) ||
                             (keys.isHeld(Action::RewindWhileHeld) && script.rewindRequest != 0);
        if (rewinds && script.mayGoBack() && !tasks.anyTask(TaskRule::NoRewinding) && !choice.startedWithParents() &&
            question == kNoQuestion && script.variable(kVarNoSigns) == 0) {
            if (!behindDialogs) draw(kRewindSign, 0x42);
            return;
        }
        if (m.autoMode == 0 || script.variable(kVarAutoStays) != 0 || !scriptRuns(script) || script.context().line < 1 || behindDialogs)
            return;
        if (look().drawAutoMark()) return;
        // Always the language's own, four pixels (at 1280) further to the left.
        engine_.parts->indicator(kAutoSign, engine_.language, shift(-4), 0xff);
    };
    sign();
    if (script.jumpState < 1 && !quiet && m.windowBusy < 0) m.windowBusy = 0;
}

// Kanon.exe 0x1401d99f0, CARTAGRA.exe 0x14023daa0, LUNARiA.exe 0x1401d7080, AIR.exe 0x1401df020: the window, its text, the
// speaker's name and the sign "go on". Without `faces` the ten faces are left out (Screen draws it so into the old side's picture).
// Left out: the developers' second text in another language beside the first (launch flag 0x141034f28 with 0x140521828), and a
// mark (+0x210d) that takes the texts away behind the last drawing, or only the plate if the style says so: nothing sets it in
// the four readable exes.
void MessageWin::drawWindow(bool faces) {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    signOnShow = false;

    // It has closed: whatever it held goes. In the exe twice.
    const auto endClosing = [this] {
        if (holdsScript != 1 || onShow(window)) return;
        window.visible = false;
        nameShown = 0;
        held = 0;
        textsOff();
        forgetTexts();
        holdsScript = 0;
    };
    if (engine_.images->framesStandStill) {  // 0x1414ccf2c
        endClosing();
        return;
    }
    // A picture for a menu is taken of a window that isn't there any more: the text over the screen is over, too.
    if (value2131 && !onShow(window) && !screen.opening() && pageMode != 0) pageMode = 0;

    if (!engine_.images->lookingAtCg) {
        if (script.jumping() || quiet) {
            // It stands below the screen and only goes on. (CARTAGRA.exe has a place across for it, +0x2913c, that only ever gets 0.)
            window.setPlace(0, height);
            const uint32_t alpha = static_cast<uint32_t>(std::min(engine_.options->windowTransparency, 0xff)) << 24;
            window.color.fill(alpha | 0xffffff);
            window.draw(0xff);
            for (TextReveal& reveal : reveals) {
                if (reveal.hasText()) reveal.step(engine_.clock->units());
            }
        } else {
            if (onShow(window)) {
                drawOpenWindow(faces);
                if (value2120 < value211c) ++value2120;
            } else {
                if (!engine_.messageLog().startedWithParents() && !engine_.saveLoad().startedWithParents() &&
                    !engine_.clearSave().startedWithParents() && scriptRuns(script) && script.context().started)
                    look().drawSwipeSign();
                // The voices of the log run by themselves, without the window.
                if (rules_.signAtLogEnd && script.context().command() == op(Op::LOG_END) && !script.context().notAtEnd)
                    look().drawSign(0xff, true);
                signSince = engine_.clock->counter();
                if (engine_.selectWin().startedWithParents() || choiceNext || staysOpen) {
                    if (ItemSelect* list = shownButtons()) list->draw(0xff);
                }
            }
        }
    }
    endClosing();
    moreLines = false;
}

// The texts of the window and what was worked out of them: written out where the window goes (0x1401d99f0, 0x1401dad50).
void MessageWin::forgetTexts() {
    for (int language = 0; language < languageCount(engine_.game); ++language) texts[language].clear();  // 0x140162c90
    boxLines = 0;
    endsIn = 0;
    notLaidOut = false;
}

// In 0x1401d99f0, 0x1401d9be5 to 0x1401daae8: the window is on show.
void MessageWin::drawOpenWindow(bool faces) {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    const Style& style = *engine_.style;
    const Options& options = *engine_.options;
    const int language = static_cast<int>(engine_.language);
    const size_t table = language >= 0 && language < int(kMostLanguages) ? static_cast<size_t>(language) : 0;

    // It shakes with its layer; a window without one, if only black is behind it, with the first.
    placeX = placeY = 0;
    int layer = window.layerIndex;
    if (layer < 0 && screen.onlyBlack() && pageMode == 0) layer = 0;
    if (layer >= 0) {
        // (CARTAGRA.exe 0x140194190, LUNARiA.exe 0x1401336f0 and 0x1401335a0 and AIR.exe add two more moving values of the layer,
        // LUNARiA.exe's +0xad0 and +0xbf0. They are only ever set back to 0 and copied from layer to layer: 0 is added.)
        const Layer& moves = screen.layer(layer);
        const bool byList = moves.shakeList.active;
        placeX = static_cast<int32_t>(byList ? moves.shakeList.x : moves.shakeX());
        placeY = static_cast<int32_t>(byList ? moves.shakeList.y : moves.shakeY());
    }

    const int alpha = look().drawWindow(placeX, placeY);
    look().drawSwipeSign();
    const int textX = look().textX() + placeX;
    const int textY = look().textY() + placeY;

    palette[1] = palette[2] = style.messageColor;
    // (The exe also asks whether a started task has the mark +0xdb5, which no class sets.)
    if (options.readTexts == rules_.readTextsOn && script.variable(kVarVoiceBase) == 0 &&
        script.variable(kVarOneTextColour) == 0)
        palette[2] = style.readColor(options.readColour < 0 || options.readColour >= 20 ? 0 : options.readColour);

    if (pageMode == 0 && faces) {
        for (int i = 0; i < 10; ++i) {
            Image& face = screen.picture(screen.facesGroup(), i);
            if (onShow(face)) face.draw(alpha);
        }
        look().drawOnFaces(alpha);
    }
    if (alpha == 0) return;

    // While the window fades out its text is ahead of it: 1 - |sin| of |sin| (Kanon.exe 0x1401d99f0 with
    // sinf 0x140445c70, CARTAGRA.exe 0x14023daa0, LUNARiA.exe 0x1401d7080, AIR.exe 0x1401df020 with 0x140176550 and 0x1401e6640).
    int textAlpha = alpha;
    window.alpha.look(engine_.motion, engine_.motionRules);
    if (window.alpha.state == Fader<int>::Falling && window.alpha.edgeLength <= rules_.textAheadUpTo) {
        constexpr float kPi = 3.1415927f;
        const float first = std::fabs(std::sin(static_cast<float>(0xff - alpha) * kPi / 510.0f));
        const float second = std::fabs(std::sin((1.0f - (1.0f - first)) * kPi * 0.5f));
        textAlpha = static_cast<int>((1.0f - second) * 255.0f);
    }
    if (reveals[0].hasText() && reveals[0].speed() == 0 && script.variable(kVarTextAtOnce) != 0) textAlpha = 0xff;

    const auto scrolled = [this] {  // 0x14003e730
        pageScroll.look(engine_.motion, engine_.motionRules);
        return pageScroll.value();
    };
    if (reveals[0].hasText()) {
        const bool wholeBefore = engine_.images->wholeAlpha;  // 0x140593b58
        engine_.images->wholeAlpha = false;
        if (engine_.selectWin().startedWithParents() && !engine_.selectWin().bySelect()) {
            resetLines(-1);  // a choice the script didn't ask for has the text's place
        } else {
            Text& text = texts[language];
            Canvas& canvas = *engine_.canvas;
            if (pageMode == 0 && text.rubyHeight / 2 + text.height < text.textHeight()) {
                // More lines than fit: those above and below are cut.
                const std::array<float, 4>& own = clips[table];
                if (own[2] != 0.0f || own[3] != 0.0f) {
                    canvas.clipRect(static_cast<int>(own[0]), static_cast<int>(own[1]), static_cast<int>(own[2]), static_cast<int>(own[3]));
                } else {
                    const int above = language == 0 ? text.rubyHeight : text.lineSpacing / 2;
                    canvas.clipRect(textX, textY - above, width, height - textY + above);
                }
            }
            text.x = textX;
            text.y = static_cast<int>(static_cast<float>(textY) - scrolled());
            text.height += static_cast<int>(scrolled());
            if (onShow(window)) text.draw(textAlpha);
            text.height -= static_cast<int>(scrolled());
            canvas.clipShape(0, 0, 0, 0, 0);
        }
        engine_.images->wholeAlpha = wholeBefore;
    }

    // ---- the speaker's name
    if (textAlpha != 0 && onShow(window)) {
        TextLine& name = names[table];
        if (rules_.nameStandsBeside) {
            // To the right end of a column of three characters.
            const int size = style.textSize[0];
            int wide = 0;
            if (name.glyphs != 0) wide = name.forcedWidth != 0 ? name.forcedWidth : name.width;
            int x = textX;
            if (3 * size < wide) x += 3 * size - wide;
            name.x = static_cast<int16_t>(x - 3 * (size + 10));
            name.top = static_cast<float>(textY);
        } else {
            const int gap = language == 1 ? rules_.nameGapEnglish : rules_.nameGap;
            name.x = static_cast<int16_t>(textX - rules_.nameLeft);
            name.top = static_cast<float>(gap - style.lineSpacing[table] - style.textSize[table] + textY);
        }
        name.language = static_cast<int8_t>(language);
        if (name.placed && name.width != 0 && name.glyphs != 0) {
            texts[language].drawLine(name, textAlpha, false);
            engine_.canvas->flushGlyphs();
        }
    }

    // ---- the sign "go on"
    if (script.marks.autoMode != 0 && engine_.logVoice().readingTime() != 0) return;
    if (script.marks.rewindMode != 0 || swipeSignDrawn || script.variable(kVarMessageEndsAlone) != 0) return;
    const Following next = following();
    const auto playerGoesOn = [&] {
        if (!script.hasFocus() && !hasFocus()) return false;
        const bool ends = style.markWhileTyping && next.onlyEnd && (!rules_.endNeedsWait || next.last.wait);
        if (!textOnShow || (!marks.wait && !next.goesOn && !ends)) return false;
        if (next.typing) {
            if (!reveals[0].waiting()) return false;
            pageScroll.look(engine_.motion, engine_.motionRules);
            if (pageScroll.busy() || !(pageWaited > 2.0f)) return false;
        }
        if (script.restoringOrLoaded() || script.jumping() || script.jumpedBack || question != kNoQuestion || state <= kLaidOut)
            return false;
        return !(rules_.blockEndLooksAhead && endsWithoutWait()) && script.variable(kVarRunsBehindDialogs) == 0;
    };
    if (playerGoesOn()) {
        look().drawSign(alpha, next.onlyEnd);
        signOnShow = true;
    } else {
        signSince = engine_.clock->counter();
    }
}

void MessageWin::drawFaces() { drawWindow(false); }

// ---- a text is taken over, and the window closes --------------------------------------------------------------------

// The texts of the block up to the one on show count as read: written out in 0x1401dd400, 0x1401db360 and CARTAGRA.exe
// 0x140240110, with 0x14015d9a0. A number without a flag is passed over.
void MessageWin::markBlockRead() {
    Context& context = engine_.script().context();
    for (int i = 0; i <= context.shown.index; ++i) {
        const int32_t number = context.shown.numbers[static_cast<size_t>(i)];
        if (number >= 0) context.machine().readFlags.mark(context.scriptNumber(), number);
    }
}

// Slot 25, Kanon.exe 0x1401dad50; LUNARiA.exe and AIR.exe the same, CARTAGRA.exe clears a byte more (+0x27bc, see show()).
void MessageWin::onEnd() {
    Screen& screen = engine_.screen();
    const auto away = [](Image& image) {
        if (image.leavesAtEnd) image.drop();
        else image.hide();
    };
    for (int i = 0; i < 10; ++i) {
        Image& face = screen.picture(screen.facesGroup(), i);
        if (onShow(face)) away(face);
    }
    if (window.visible) away(window);
    if (namePlate.visible) away(namePlate);
    pageMode = 0;
    state = kNone;
    showAll(true);
    nameShown = 0;
    textsOff();
    forgetTexts();
    for (int i = 0; i < 10; ++i) {
        Image& face = screen.picture(screen.facesGroup(), i);
        face.init();  // 0x140110610
        face.asked.init = false;
    }
    textOnShow = facesGo = false;
    value24f3c = 0;
    held = 0;
    marks = MessageMarks{};
    marks.undo = marks.wait = marks.finish = true;
    marks.cont = marks.log = false;
    choiceNext = staysOpen = variable26036 = false;
    facesTaken = false;
}

// Kanon.exe 0x1401dafb0, CARTAGRA.exe 0x14023f3c0, LUNARiA.exe 0x1401d8620, AIR.exe 0x1401e0340, all the same: the window is made
// ready for the text in toShow; MAIN lays it out.
void MessageWin::prepareText() {
    Script& script = engine_.script();
    notLaidOut = facesGo = false;
    script.context().windowOnShow = true;
    if (script.jumping()) return;
    if (!startedWithParents()) {
        for (int language = 0; language < languageCount(engine_.game); ++language) texts[language].clear();
    }
    start();  // slot 8
    if (!textReady()) {
        window.alpha.look(engine_.motion, engine_.motionRules);
        if (window.alpha.busy()) window.alpha.finish();
        window.visible = false;
    }
    const int language = static_cast<int>(engine_.language);
    boxLines = engine_.style->textLines[language >= 0 && language < int(kMostLanguages) ? static_cast<size_t>(language) : 0];
    holdsScript = 0;
    value20bc = 0;
    endsIn = 0;
    autoLeft = 0.0;
    autoFor = -1;
    value2120 = value211c = 0x10;

    // The text covers the screen from now on, or doesn't any more, in a state that is put back: nothing of the old one stays.
    const int32_t mode = script.variable(kVarNoHistory);
    if (((pageMode == 0 && mode != 0) || (pageMode == 1 && mode == 0)) && script.restoringOrLoaded()) {
        for (int i = 0; i < languageCount(engine_.game); ++i) {
            texts[i].clear();
            TextLayout::resetLine(names[static_cast<size_t>(i)]);  // 0x140175b10
            names[static_cast<size_t>(i)].height = static_cast<int16_t>(engine_.style->textSize[0]);  // as in textsOff()
        }
        nameShown = 0;
    }
    pageMode = mode;
    for (int i = 0; i < languageCount(engine_.game); ++i) texts[i].fullScreen = mode != 0;
    if (script.marks.windowBusy < 0) {
        script.marks.windowBusy = 0;
        autoSince = engine_.clock->counter();
    }
    engine_.tasks->forEach([](Task& task) { task.onMessageStart(); });  // slot 73
}

// The script hands over a message: a new text, or a further wait for the one on show. Kanon.exe 0x1401dbd50, CARTAGRA.exe
// 0x140240110, LUNARiA.exe 0x1401d9370, AIR.exe 0x1401e1080 (the last two as Kanon.exe).
void MessageWin::show(const std::array<std::u16string, kMostLanguages>& given) {
    Script& script = engine_.script();
    Context& context = script.context();
    RunMarks& run = script.marks;
    const MessageMarks& said = context.marks;  // 0x1414d28fc: MESSAGE has written them there
    if (!textOnShow) {
        pageScroll.put(0.0f);
        if (engine_.motionRules.newFadesDropKeep) pageScroll.forgetFall();
    }
    // CARTAGRA.exe writes its line for the log wherever a run mode ends here; the others only where they are told to below.
    const auto endRunMode = [&](bool noted) {
        if (noted) script.noteRunModeOver();
        run.runMode = RunMarks::kNone;
    };
    const bool log = rules_.messageEndsRunModes;

    // An empty text, or one space (the exe's strings 0x1404846c0 and 0x1404846c4).
    const std::u16string& shown = given[static_cast<size_t>(engine_.language)];
    const bool noText = shown.empty() || shown == u"\u3000" || shown == u" ";
    if ((!noText || !said.cont || said.wait) && run.emptyTexts == 1) {
        // Empty texts were passed over up to here: what the player pressed for that is used up.
        // (0x1416324c8 = 1 and 0x1416324c9 = 1: the exe notes that somebody asked for the pointers. Nothing in the port reads it.)
        Keys& keys = engine_.input->keys;
        keys.use(keys.of(Action::GoOn) & keys.held);
        Pointer& finger = engine_.input->pointers[0];
        if (finger.tap && !finger.used) finger.usedTap = true;
        run.emptyTexts = 0;
    }
    if (context.shown.index == 0 && run.runMode == RunMarks::kUntilMessage) endRunMode(log);
    if (given[0].empty() && (said.finish || (pageMode != 0 && said.wait)) && run.runMode == RunMarks::kFinish) {
        endRunMode(log);
        run.emptyTexts = 0;
    }

    if (!given[0].empty() || !textOnShow || !onShow(window)) {
        toShow = given;
        prepareText();
        held = 1;
        value20bc = value20c0 = 0;
        state = kNew;
        textOnShow = true;
        facesTaken = false;
        return;
    }

    // ---- the text on show stays
    const bool allTyped = !textOnShow || typed();
    if (rules_.messageEndsRunModes) {
        const bool plain = pageMode == 0 || !said.wait;
        if (plain && ((allTyped && !ranWhenBegun) || !said.finish)) {
            if (run.runMode == RunMarks::kFinish) endRunMode(true);
        } else {
            if (run.runMode != RunMarks::kNone) endRunMode(true);
            run.finishText = 0;
        }
        if (!said.wait) {
            if (said.finish) context.notAtEnd = true;
        } else if (allTyped) {
            if (run.runMode == RunMarks::kToNextWait) endRunMode(true);
            else if (run.runMode == RunMarks::kPastOneWait) run.runMode = RunMarks::kToNextWait;
            run.finishText = 0;
        }
    } else {
        const bool onlyFinish = allTyped && !ranWhenBegun && pageMode == 0;
        const bool stops = onlyFinish ? !said.finish && said.wait : said.finish || said.wait;
        if (stops) {
            endRunMode(run.runMode == RunMarks::kNextWhole);
            run.finishText = 0;
        } else if (run.runMode == RunMarks::kFinish) {
            run.runMode = RunMarks::kNone;
        }
    }
    held = 1;
    if (rules_.messageEndsRunModes && allTyped && script.mayShorten() && said.wait && said.finish) markBlockRead();
    if (rules_.startKeepsUndo && !said.wait && said.finish && context.undoPending != 0) script.pushUndo();
    if (state != kNew) takeFaces();
    // The state that waits to be saved goes along (0x1414dd0f8).
    if (rules_.startKeepsUndo && pageMode != 0 && !said.finish && !closingFollows && context.shown.index + 1 < ShownBlock::kTexts && script.stateReady)
        script.toSave.shown.index = context.shown.windowFrom + 1;
}

// Kanon.exe 0x1401db360, CARTAGRA.exe 0x14023f760, LUNARiA.exe 0x1401d89c0, AIR.exe 0x1401e06e0: the same but for
// pageRestored, which Kanon.exe doesn't have.
bool MessageWin::close(int frames, bool withText) {
    if (!onShow(window)) return false;
    Script& script = engine_.script();
    Context& context = script.context();
    Screen& screen = engine_.screen();
    const MotionFrame& now = engine_.motion;
    const MotionRules& motionRules = engine_.motionRules;

    // 16 bits at +0x27c09. KOUSAI_TOSHI.exe 0x140214931: unless both variables are set.
    if (script.variable(kVarWindowStaysOpen) == 0 || (rules_.secondStaysOpen && script.variable(kVarWindowStaysOpenToo) == 0))
        staysOpen = variable26036 = false;
    if (textOnShow && !marks.wait && marks.cont && pageMode == 0) markBlockRead();

    // ---- the faces: each waits until the window is gone, and goes in a frame then
    for (int i = 0; i < 10; ++i) {
        Image& face = screen.picture(screen.facesGroup(), i);
        if (face.stateNow() == -1) continue;
        if (frames < 1 || script.jumping()) {
            face.drop();
            continue;
        }
        face.leavesAtEnd = true;
        if (frames == 1) window.alpha.delay = 1.0f;  // (the window's, not the face's: exe)
        else face.alpha.delay = static_cast<float>(frames + 1);
        face.fadeOut(1);
    }
    if (!script.restoringOrLoaded() && !engine_.style->closeKeepsFaces) {
        for (int i = 0; i < 10; ++i) context.records.picture(screen.facesGroup(), i).reset();
    }

    // ---- the window. The exe asks once more what 0x1401dcbc0 asks, but for value2131.
    window.alpha.look(now, motionRules);
    const bool fades = window.alpha.keep == 0 && window.alpha.state == Fader<int>::Falling;
    const bool ready = onShow(window) && startedWithParents() && (!usesPhases || phase() == Phase::Run) && (!fades || value2131);
    if (!ready) {
        held = 0;
    } else {
        if (script.mayShorten() || script.restoringOrLoaded()) {
            if (window.alpha.busy()) window.alpha.finish();
            window.visible = false;
            if (pageMode == 0) {
                for (int language = 0; language < languageCount(engine_.game); ++language) texts[language].clear();
            }
        } else if (frames < 1) {
            if (window.alpha.busy()) window.alpha.finish();
            window.visible = false;
            if (window.alpha.state != Fader<int>::Off) window.alpha.switchOff();
        } else if (!window.alpha.busy() && window.alpha.state != Fader<int>::Off) {
            if (frames > 2) window.alpha.delay = 2.0f;
            window.fadeOut(frames);
            if (withText) window.alpha.keep = 1;  // slot 9's way: skipping doesn't shorten it
        }
        showAll(true);
        if (pageMode == 0) {
            if (!withText) holdsScript = 1;
            textOnShow = false;
            held = 0;
        } else if (frames != 0) {
            held = 0;
        } else {
            textOnShow = false;
            held = 0;
        }
    }
    if (frames == 0) {
        // At once: what still fades out is gone.
        const auto away = [&](Image& image) {
            if (image.stateNow() == -1) return;
            image.alpha.look(now, motionRules);
            if (image.alpha.keep != 0 || image.alpha.state != Fader<int>::Falling || !image.visible) return;
            if (image.leavesAtEnd) image.drop();
            else image.hide();
        };
        away(window);
        away(namePlate);
    }
    pageRestored = false;
    context.makersLine = 0;
    context.windowOnShow = false;
    asked = Asked{};
    engine_.tasks->forEach([](Task& task) { task.onMessageClear(); });  // slot 74
    return true;
}

// In 0x140186480 at 0x140188f4e, CARTAGRA.exe 0x1401e6aa0: a state without a window was read into the main context.
void MessageWin::closeAfterLoad() {
    if (startedWithParents() && onShow(window)) close(-1, false);
}

// In CARTAGRA.exe 0x140212890 at 0x14021325b: rewinding at a set speed runs since this frame, in ms.
void MessageWin::restartRewindClock() {
    fastRewindClock = 0.0;
    fastRewindFor = engine_.clock->units() * 1000.0 / 60.0 + 0.0;
}

}  // namespace nyan::luca
