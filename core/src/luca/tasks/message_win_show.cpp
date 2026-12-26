// The message window, the middle part (task::cMessageWin, Kanon.exe 0x1401d70b0 to 0x1401dc400): the keys for the menus while a
// message waits, the looks ahead at a message's end, the slots that draw, and how a text is taken over, shown and closed.
// tasks/message_win.hpp has the class, private/docs/luca-trace/tasks-message-rest-1.md the table of what is ported.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int op(Op o) { return static_cast<int>(o); }

// Variables of CARTAGRA.exe's scripts (0x14023ad60).
constexpr int32_t kVarMenuInsideBlock = 26037;  // the system menu may be asked for inside a block
constexpr int32_t kVarNoSystemMenu = 26043;     // the system menu is refused

constexpr uint64_t kStick = bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight);  // 0xf0000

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
    // TODO 0x1416324c8 = 1, and 0x1416324c9 = 1 if it was 0: two marks of the pointers that input.hpp has no name for (as in
    // SaveLoad's keys).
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
    const bool loadKey = keys.isPressedAlone(Action::QuickLoad) || (options.loadKey == 1 && keys.isPressed(bit(Key::L)));
    if ((!loadKey && asked.quickLoad == 0) || behindDialogs) {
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
                if (in.text().bytes.empty() && script.variable(kVarRunsBehindDialogs) == 0) {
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

}  // namespace nyan::luca
