// The message window, second half (task::cMessageWin, Kanon.exe 0x1401d6c00 to 0x1401e1b60): the questions before a jump, the
// end of a message, the small questions about the text on show, and the slots that draw. tasks/message_win.hpp has the class,
// private/docs/luca-trace/tasks-message-2.md the table of what is ported and what is not.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include <algorithm>
#include <string_view>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int op(Op o) { return static_cast<int>(o); }

// 0x1400c2f80 of AIR.exe: the word starts with that, capitals or not.
bool beginsWith(std::string_view word, std::string_view start) {
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; };
    return word.size() >= start.size() &&
           std::equal(start.begin(), start.end(), word.begin(), [&](char x, char y) { return low(x) == low(y); });
}
bool sameWord(std::string_view a, std::string_view b) { return a.size() == b.size() && beginsWith(a, b); }

// The string variable that may hold the question for "next choice" (CARTAGRA.exe 0x141651c78 +0x20).
constexpr int32_t kJumpText = 4;

// A picture is on show: it has a source, is between show() and hide(), and no fade-in waits for its delay. 0x140032170.
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

}  // namespace

// Where the four readable exes differ (tasks-message-2.md).
MessageWinRules messageWinRulesFor(LucaGame game) {
    MessageWinRules rules;
    switch (game) {
    case LucaGame::Kanon:
        rules.backKeyEndsRunMode = true;
        break;
    case LucaGame::Lunaria:
    case LucaGame::Loopers:  // not checked in LOOPERS.exe: LUNARiA.exe's, the nearest in time
        rules.facesArePlaced = false;
        rules.goOnEndsAutoMode = true;
        rules.voiceDropsWhenHurrying = true;
        rules.heldYOpensLogAbove = true;
        rules.fastKeysStopJumps = true;
        rules.fastestModes = true;
        rules.readTextsOn = 0;
        rules.signAtLogEnd = true;
        rules.nameGapEnglish = -7;
        rules.jumpKeepsSkipAsked = true;
        if (game == LucaGame::Loopers) {
            // Data: its scripts give the faces no place, and the figures' anchors are near their faces (up to 120 above or below,
            // by how tall they are). fitted: the middle of the place for a face in the third plate, and as low as the face of the
            // smallest one is still seen whole.
            rules.facesArePlaced = true;
            rules.faceX = 275.0f, rules.faceY = 855.0f;
            rules.nameGap = -14, rules.nameGapEnglish = -17;  // fitted: the English one from the game's own manual, the name in the small box
        }
        break;
    case LucaGame::Harmonia:
        // Kanon.exe's nearly everywhere, without the key that ends a run mode.
        rules.readTextsOn = 0;
        rules.jumpKeepsSkipAsked = true;       // 0x1401d1a50, 0x1401d1c50
        rules.nameGap = rules.nameGapEnglish = -3;  // 0x1401d3990
        rules.noMenusNoJumps = true;
        rules.jumpForwardNeedsWindow = true;
        rules.skipAskedHasSign = false;
        rules.swipeSignWithoutFocus = false;
        rules.emptyTextAsksDialogs = false;
        rules.notesMovie = false;
        rules.startKeepsUndo = false;
        break;
    case LucaGame::SnowGlobe:
        // Between LUNARiA.exe and CARTAGRA.exe: the jumps and signs are the first one's, the run modes the other one's.
        rules.fastKeysStopJumps = true;
        rules.fastestModes = true;
        rules.readTextsOn = 0;
        rules.jumpKeepsSkipAsked = true;       // 0x1401e3960, 0x1401e3b60
        rules.nameGapEnglish = -4;
        rules.endNeedsWait = true;             // 0x1401e9800
        rules.typingSpeedUnset = true;         // 0x1401e3d30
        rules.typingSpeedFromZero = true;      // 0x1401dc0f0
        rules.languageRestartsPages = true;
        rules.messageEndsRunModes = true;      // 0x1401e7c30
        rules.runModesKnowWaits = true;        // 0x1401dc740, as the next ones
        rules.goesOnWithVoice = true;
        rules.scrollWaitsForTyping = true;
        rules.voiceDropsWhenHurrying = true;
        rules.heldYOpensLogAbove = true;
        rules.goOnEndsAutoMode = true;
        rules.standingMenusByVariables = true;
        rules.faceMaskByScript = true;         // 0x1401e92a0
        rules.facesInScenarioLayer = true;
        break;
    case LucaGame::Air:
        rules.backToChapterByVariable = true;
        rules.fastKeysStopJumps = true;
        rules.fastestModes = true;
        rules.textAheadUpTo = 90.0f;
        rules.voiceDropsWhenHurrying = true;
        rules.backNeedsWait = true;
        rules.blockEndLooksAhead = true;
        rules.endNeedsWait = true;
        break;
    case LucaGame::KousaiToshi:
    case LucaGame::Cartagra:
    case LucaGame::SummerPocketsRB:  // not checked in SummerPocketsRB.exe: CARTAGRA.exe's, as everywhere in the script's part
        rules.fastKeysStopJumps = true;
        rules.fastestModes = true;
        // Fitted: the picture of a message that SummerPocketsRB.exe has put into a save has the name on a line above the text.
        rules.nameStandsBeside = game == LucaGame::Cartagra;
        if (game == LucaGame::SummerPocketsRB) rules.nameGapEnglish = -7;  // fitted: a PC screenshot; LUNARiA.exe's
        rules.messageEndsRunModes = true;
        rules.hurryNeedsTyping = true;
        rules.voiceDropsWhenHurrying = true;
        rules.goesOnWithVoice = true;
        rules.restoredPagesGoOn = true;
        rules.scrollWaitsForTyping = true;
        rules.jumpNotesUnread = true;
        rules.jumpEndsSkipping = true;
        // Data: SummerPocketsRB.exe 0x140220910 has 454 bytes, Kanon.exe's 507, CARTAGRA.exe's with that question 1309.
        rules.jumpHasOwnText = game == LucaGame::Cartagra;
        rules.menusByVariables = true;
        rules.runModesKnowWaits = true;
        rules.menusWithoutMessage = true;
        rules.endNeedsWait = true;
        rules.musicEndsLook = true;
        rules.typingSpeedUnset = true;
        // Data: SummerPocketsRB.exe 0x140218dd0 has 515 bytes like the other three, CARTAGRA.exe's 632.
        rules.savingNeedsRest = game == LucaGame::Cartagra;
        rules.typingSpeedFromZero = true;
        rules.languageRestartsPages = true;
        rules.fastestSkipByPages = true;
        rules.swipeStepsBySine = true;
        rules.choicesTakeInputToo = true;
        rules.quickSaveByVariable = true;
        rules.shortcutPicture = 0xf879;
        rules.skipAskedShowsFirst = true;
        rules.faceMaskByScript = true;
        rules.facesInScenarioLayer = true;
        break;
    default:
        break;
    }
    if (game == LucaGame::KousaiToshi) {
        rules.secondStaysOpen = true;
        rules.readTextsOn = 0;
        // 0x140212a40: the text is not vertical, and the name stands above it.
        rules.nameStandsBeside = false;
        rules.nameLeft = 43;
        rules.nameGapEnglish = -17;
        rules.jumpHasOwnText = false;       // 0x1402109e0
        rules.savingNeedsRest = false;      // 0x140208840
        rules.skipAskedShowsFirst = false;  // 0x140212270
        rules.skipAskedHasSign = false;
        rules.shortcutPicture = 0;
    }
    return rules;
}

bool hurriesOverPage(const MessageWinRules& rules, int place, bool emptyText, bool finish, bool onShow, bool typed) {
    const bool nothingToType = !onShow || typed;
    if (rules.hurryNeedsTyping && nothingToType) return false;
    return !(place != 0 ? nothingToType && emptyText : finish);
}

bool MessageWin::nothingAsked() const {
    return asked.log == 0 && asked.menu == 0 && asked.quickSave == 0 && asked.manual == 0 && asked.quickLoad == 0 &&
           asked.jumpForward == 0 && asked.jumpBack == 0;
}

// Options +0xc8 (0x140514d88) == 1: jumps go to choices only, and JUMPPOINT is passed (script.md 13.6).
// The four exes read it and write it nowhere, so it is always 0 (script_state.cpp has the places).
bool MessageWin::jumpsToChoicesOnly() const { return false; }

// AIR.exe 0x1401e35c0: whether this message's block runs into something other than its waiting closing message. From the main
// context on, over the messages up to the closing one (finish without cont); its "wait" is the answer. Anything else that stops
// the look, a task over the messages, AllOut and the end roll among it, means: no wait. AIR.exe only.
bool MessageWin::endsWithoutWait() {
    if (marks.finish) return !marks.wait;
    if (marks.wait || !marks.cont) return false;
    Script& script = engine_.script();
    Context& look = script.look;
    look.copyLight(script.context());  // 0x140181ec0
    for (;;) {
        const int fetched = look.fetch();
        if (look.command() != op(Op::MESSAGE)) {
            if (fetched == op(Op::END) || look.command() < 0) return true;
            if (look.runOwn()) continue;  // 0x14018ce50
            const int command = look.command();
            if (command == op(Op::VOICE) || command == op(Op::DRAW) || command == op(Op::MESSAGE_WAIT) || command == op(Op::SE))
                continue;
            // INIT to QUAKE but WAIT: the pictures' commands.
            if (command >= op(Op::INIT) && command <= op(Op::QUAKE) && command != op(Op::WAIT)) continue;
            if (command != op(Op::TASK)) return true;
            const Task* task = script.askedTask(look);
            if (!task || task->overMessages || sameWord(task->name(), "task::AllOut") || beginsWith(task->name(), "task::EndRoll"))
                return true;
            continue;
        }
        look.operands().i16();
        look.readTexts();
        const MessageMarks next = look.operands().messageMarks();
        if (next.finish && !next.cont) return !next.wait;
    }
}

// The keys, the side buttons of the mouse and the flicks outside the window that ask for "next choice" and "last choice".
// A message that goes on into the next one is finished first (run mode 2), and the question comes when it stands.
// Kanon.exe 0x1401d6c00, CARTAGRA.exe 0x14023a870, LUNARiA.exe 0x1401d4290, AIR.exe 0x1401dc170.
void MessageWin::askToJump() {
    Script& script = engine_.script();
    RunMarks& marks_ = script.marks;
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const Options& options = *engine_.options;

    if (windowHidden()) return;
    if (following().closes) return;
    if (rules_.noMenusNoJumps && engine_.tasks->anyTask(TaskRule::NoMenus)) return;
    if (rules_.backKeyEndsRunMode) {
        if (keys.isPressed(Action::JumpBackward)) script.noteRunModeOver();
    }
    if (rules_.fastKeysStopJumps) {
        if (keys.isHeld(Action::FastestSkipWhileHeld)) return;
        if (keys.isHeld(Action::FastestRewindWhileHeld)) return;
    }
    if (rules_.jumpNotesUnread) {
        // CARTAGRA.exe 0x14023a870: +0x2e7bb, +0x2e7bc.
        blockUnread = !script.blockRead();
        blockUnreadKnown = true;
    }

    // The scenario's large picture is not being looked at (0x1414cbde0: its task is not started).
    const auto scrollIdle = [&] { return !engine_.screen().evScrollStarted(); };
    // A flick that began outside the window, or anywhere while a task forbids skipping and rewinding.
    const auto flickCounts = [&] {
        return areas.under(input.pointers) == 0 ||
               (engine_.tasks->anyTask(TaskRule::NoSkipping) && engine_.tasks->anyTask(TaskRule::NoRewinding));
    };
    // This message is not one with the next: the question can open now.
    const auto stands = [&] { return marks.wait || !marks.cont || voiceFollows || choiceFollows; };
    const auto finishFirst = [&] {
        if (marks_.runMode != RunMarks::kNone) {
            marks_.runMode = RunMarks::kFinish;
        } else if (script.variable(kVarNoSkipping) == 0) {
            marks_.runMode = RunMarks::kFinish;
        }
    };

    if (!choiceIsTask) {
        if (marks_.mayBeSaved == 0) return;
        const bool wayBack = rules_.backNeedsWait ? script.undo.count > 0 && !endsWithoutWait()
                                                  : script.undo.count > 0 || script.context().undoPending != 0;
        if (!engine_.tasks->anyTask(TaskRule::NoSaving) && !quiet && script.variable(kVarRunsBehindDialogs) == 0 && scrollIdle() &&
            wayBack &&
            ((flickCounts() && ((options.swipeReversed == 0 && input.pointers.flicksLeft()) ||
                                (options.swipeReversed == 1 && input.pointers.flicksRight()))) ||
             keys.isPressed(Action::JumpBackward) || asked.jumpBack != 0 ||
             (options.sideButtons == 1 && input.mouse.back.pressed && !input.mouse.back.used))) {
            if (stands()) {
                asked.jumpBack = 0;
                askJumpBack();
                return;
            }
            if (!nothingAsked()) return;
            asked.jumpBack = 1;
            finishFirst();
            return;
        }
    }
    if (marks_.mayBeSaved != 0 && !marks_.skipping && !engine_.tasks->anyTask(TaskRule::NoSaving) &&
        script.variable(kVarRunsBehindDialogs) == 0 && scrollIdle() && question == kNoQuestion && !quiet && !script.mayShorten() &&
        endsIn == 0 && !(rules_.backNeedsWait && endsWithoutWait()) && (!rules_.jumpForwardNeedsWindow || textReady()) &&
        ((flickCounts() && ((options.swipeReversed == 0 && input.pointers.flicksRight()) ||
                            (options.swipeReversed == 1 && input.pointers.flicksLeft()))) ||
         keys.isPressed(Action::JumpForward) || asked.jumpForward != 0 ||
         (options.sideButtons == 1 && input.mouse.forward.pressed && !input.mouse.forward.used)) &&
        script.blockRead()) {
        if (stands()) {
            asked.jumpForward = 0;
            askJumpForward();
            return;
        }
        if (nothingAsked()) {
            asked.jumpForward = 1;
            finishFirst();
        }
    }
}

// What both questions begin with: the finger's swipe is over, the dialog's shade is there at once (0x140032880 written out,
// with the dialog as the current task), skip mode is no longer asked for.
void MessageWin::beginQuestion() {
    Dialog& dialog = engine_.dialog();
    if (rules_.jumpEndsSkipping) engine_.script().stopSkippingForPage();
    engine_.script().marks.swipe = 0;
    dialog.shadeAtOnce(engine_.style->pageShade);
    dialog.reserved4234 = true;
    if (!rules_.jumpKeepsSkipAsked) engine_.script().marks.skipAsked = false;
    dialog.shadeColour = engine_.style->pageShade;
}

// "Jump to the next choice?" Kanon.exe 0x1401d79d0, CARTAGRA.exe 0x14023b760, LUNARiA.exe 0x1401d5070, AIR.exe 0x1401dcf80.
void MessageWin::askJumpForward() {
    Script& script = engine_.script();
    Dialog& dialog = engine_.dialog();
    beginQuestion();

    // 0x14008fa90 of 0x1416406b8: variable 30003 while the script or the save page runs, else its default 1. The window asks
    // only while the script runs.
    const uint32_t goal = static_cast<uint32_t>(script.variable(kVarJumpGoal));
    const bool choicesOnly = jumpsToChoicesOnly();
    LanguageStrings own;
    if (rules_.jumpHasOwnText) {
        for (size_t i = 0; i < own.size(); ++i) own[i] = script.context().strings.get(kJumpText, static_cast<int>(i));
    }
    FixedText text;
    if ((goal & 1) == 0 || (goal & 2) == 0 || choicesOnly) {
        text = (goal & 2) == 0 || choicesOnly ? FixedText::AskJumpToChoice : FixedText::AskJumpToChapter;
    } else if ((goal & 7) == 7 && !script.choiceComesFirst()) {
        text = FixedText::AskJumpToChapter;
    } else {
        text = FixedText::AskJumpToEither;
    }
    // A text in any language counts: the dialog shows it where its own language has none (0x1401dcdc0).
    const bool hasOwn = std::any_of(own.begin(), own.end(), [](const std::u16string& s) { return !s.empty(); });
    dialog.ask(Dialog::kQuestion, hasOwn ? own : dialog.fixedText(text), -1, 0);

    // The box comes from the side the finger went to.
    int from = width;
    if (engine_.options->swipeReversed == 0) from = -from;
    dialog.slideX = static_cast<float>(from);
    question = kJumpForward;
    engine_.sound->system().play({.id = engine_.sound->rules().openSound, .mode = -1});
    engine_.input->keys.use(engine_.input->keys.held & bits(Key::Right, Key::Left));
}

// "Back to the last choice?", or to the start of the chapter or of the game. Kanon.exe 0x1401d7bd0, CARTAGRA.exe 0x14023bc80,
// LUNARiA.exe 0x1401d5260, AIR.exe 0x1401dd180.
void MessageWin::askJumpBack() {
    Script& script = engine_.script();
    Dialog& dialog = engine_.dialog();
    const Style& style = *engine_.style;
    beginQuestion();

    FixedText text;
    if ((!style.value2611 && !style.value2612) || !script.undoWaitsForJumpPoint() || script.undo.count > 1) {
        const bool chapters = !rules_.backToChapterByVariable || (script.variable(kVarJumpGoal) & 2) != 0;
        if (!chapters || !script.undoIsScenarioStart() || jumpsToChoicesOnly()) {
            text = script.mayJumpBack() ? FixedText::AskBackToChoice : FixedText::AskToGameStart;
        } else if (script.context().undoPending == 0 || script.undo.count < 1) {
            text = FixedText::AskToChapterStart;
        } else {
            text = FixedText::AskBackToChapter;
        }
    } else {
        text = FixedText::AskToGameStart;
    }
    dialog.ask(Dialog::kQuestion, dialog.fixedText(text), -1, 0);

    int from = width;
    if (engine_.options->swipeReversed != 0) from = -from;
    engine_.input->keys.use(engine_.input->keys.held & bits(Key::Right, Key::Left));
    dialog.slideX = static_cast<float>(from);
    question = kJumpBack;
    engine_.sound->system().play({.id = engine_.sound->rules().openSound, .mode = -1});
}

// Slot 19, Kanon.exe 0x1401d8c60: in a capture the window is drawn at the scenario's step, and at its own only if nothing
// keeps it out (+0x2110, +0x2131).
// CARTAGRA.exe 0x14023cd70 the same.
void MessageWin::drawForCapture(DrawStep step) {
    if (step != DrawStep::Scene && (step != DrawStep::Message || value2110 != 0 || value2131)) return;
    draw(step);
}

// Slot 67, Kanon.exe 0x1401daf30 (CARTAGRA.exe 0x14023f340 is the same): the text on show counts as read, unless the way to the
// title began in the system menu or on the save page; then the window ends.
void MessageWin::onBackToTitle() {
    if (!engine_.systemMenu().startedWithParents() && !engine_.saveLoad().startedWithParents()) markRead();
    end();
}

// Slot 75, Kanon.exe 0x1401dafa0.
void MessageWin::onSkipAsked() { ranWhenBegun = false; }

// Kanon.exe 0x1401dcbc0, CARTAGRA.exe 0x140241160 (not compared).
bool MessageWin::textReady() {
    if (!startedWithParents()) return false;
    if (phase() != Phase::Run || !onShow(window)) return false;
    window.alpha.look(engine_.motion, engine_.motionRules);
    return window.alpha.state != Fader<int>::Falling;
}

// Kanon.exe 0x1401dcf30 (the exe asks the three languages three times over). A language is busy while its typing has a state
// and letters left (+0, +0x28 of the 0x68 bytes at +0x41fc0), or waits at the end of a page (+0x20).
bool MessageWin::typed() const {
    for (const TextReveal& reveal : reveals) {
        if (!reveal.done()) return false;
    }
    return true;
}

// Slot 53, Kanon.exe 0x1401dd300: after a load. A window that was fading out is gone, the faces stop shaking, and no message
// is on show: the script hands it over anew. The exe's function sets no result; "done" is what its caller needs.
bool MessageWin::rebuild() {
    window.alpha.look(engine_.motion, engine_.motionRules);
    if (window.alpha.state == Fader<int>::Falling && window.visible) {
        if (!window.leavesAtEnd) {
            window.hide();
        } else {
            window.drop();
        }
    }
    // The ten pictures of the faces' group: 0x1413c0710 is Screen +0x80f70 + 80 * 0x1de0 in Kanon.exe.
    Screen& screen = engine_.screen();
    for (int i = 0; i < engine_.screen().perGroup(); ++i) screen.picture(screen.rules().groups, i).stopShakes();
    state = kNone;
    textOnShow = false;
    voice = 0;
    ranWhenBegun = false;
    choiceNext = false;
    staysOpen = false;
    variable26036 = false;
    blockBegan = engine_.clock->counter() - 0.0;
    return false;
}

// Kanon.exe 0x1401dd400, CARTAGRA.exe 0x1402419f0 (not compared): the block's texts up to the one on show are read now, and the
// script forgets which text it saw last.
void MessageWin::markRead() {
    Script& script = engine_.script();
    if (textOnShow) markBlockRead();
    blockNumbers.fill(-1);
    script.lastNumber = -1;
    script.lastScript = -1;
}

// The message on show is over and the script goes on. Kanon.exe 0x1401d7de0.
// CARTAGRA.exe 0x14023be90, LUNARiA.exe 0x1401d5460 and AIR.exe 0x1401dd3a0, compared with qd.py: the same but for the rules
// named here and in the looks ahead (message_win_show.cpp); CARTAGRA.exe and AIR.exe have 0x14008bdc0 written out where
// Kanon.exe calls it. (CARTAGRA.exe's voices stop with 0x1400f4e70, which gets the 8 frames that Kanon.exe's 0x14009b640 has in it.)
void MessageWin::endMessage() {
    if (held == 0) return;
    Script& script = engine_.script();
    Context& context = script.context();
    const Style& style = *engine_.style;
    Screen& screen = engine_.screen();

    if (reveals[0].waiting() && marks.finish) {
        reveals[0].nextLine();
        reveals[0].dropPause();  // +0x41fd8 = -1
    }
    held = 0;
    if (!marks.cont) {
        script.marks.emptyTexts = 0;
        if (engine_.options->keepVoice == 0 && script.variable(EngineVar{26027}) == 0) engine_.scriptSounds().stopVoices();
    }
    voice = 0;

    bool indexStays = false;
    if (marks.finish) {
        if (script.variable(EngineVar{26021}) != 0) script.setRunMode(RunMarks::kNextWhole);
        // Ten times the same two: the first shake of the first face and the second shake of the second (0x1413c0ec8, 0x1413c2d30;
        // the loop at 0x1401d7ec0 counts and never moves on).
        Image& first = screen.picture(screen.rules().groups, 0);
        Image& second = screen.picture(screen.rules().groups, 1);
        const auto stop = [&](Image& face, Shake& shake) {
            if (shake.state == Shake::Endless) return;
            if (!face.asked.updating) {
                shake.reset();
            } else {
                shake.letDie(engine_.motion, engine_.motionRules);
            }
        };
        for (int i = 0; i < engine_.screen().perGroup(); ++i) {
            stop(first, first.shake[0]);
            stop(second, second.shake[1]);
        }
        for (int i = 0; i <= context.shown.index; ++i) {
            const int32_t number = context.shown.numbers[static_cast<size_t>(i)];
            if (number >= 0) context.machine().readFlags.mark(context.scriptNumber(), number);
        }
        if (marks.wait || script.stateReady) script.pushHistory();
        context.endBlock();
        script.lastNumber = -1;
        script.lastScript = -1;
        if (!style.closeKeepsFaces) {
            for (int i = 0; i < engine_.screen().perGroup(); ++i) context.records.picture(screen.rules().groups, i).reset();
        }
        letters = 0;
        indexStays = true;
    } else if (marks.wait) {
        if (pageMode == 0) {
            if (!style.closeKeepsState) script.dropPreparedState();
        } else {
            script.pushHistory();
        }
    } else if (marks.cont) {
        indexStays = true;
    }
    if (!indexStays) {
        if (context.shown.index + 1 < ShownBlock::kTexts) ++context.shown.index;
        context.shown.windowFrom = context.shown.index;
        if (pageMode != 0 || marks.finish) context.voice = 0;
    }

    if (!marks.cont || marks.wait) {
        textOnShow = false;
        showAll(script.variable(EngineVar{26020}) == 0);
        context.notAtEnd = true;
    }

    script.look.copyLight(context);  // 0x140180a50
    bool picture = false;
    if (script.variable(EngineVar{26021}) == 0 && marks.finish) {
        picture = lookForPicture();
    } else if (marks.cont && !marks.wait && !toShow[static_cast<size_t>(engine_.language)].empty() &&
               script.marks.runMode == RunMarks::kNextWhole) {
        lookForEmptyText();
    }

    if (marks.finish) {
        // Screen::endOpening() written out: a transition that still runs is over at once, because the next one follows.
        if (picture) screen.endOpening();
        script.setVariable(kVarPagesAlone, 0);
        if (rules_.typingSpeedUnset) script.setVariable(kVarTypingSpeed, -1);
        if (rules_.secondStaysOpen) script.setVariable(kVarWindowStaysOpenToo, 0);  // in 0x140210e10
        engine_.tasks->forEach([](Task& task) { task.onNewLine(); });
        pageRestored = false;  // not in Kanon.exe: CARTAGRA.exe +0x666f4, LUNARiA.exe +0x3c988, AIR.exe +0x46b70
    }
    if (rules_.notesMovie && script.movieComesNext()) script.setVariable(kVarMovieNext, 1);
}

}  // namespace nyan::luca
