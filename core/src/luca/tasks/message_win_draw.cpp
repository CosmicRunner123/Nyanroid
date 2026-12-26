// The message window, second half (task::cMessageWin, Kanon.exe 0x1401d6c00 to 0x1401e1b60): the questions before a jump, the
// end of a message, the small questions about the text on show, and the slots that draw. tasks/message_win.hpp has the class,
// private/docs/luca-trace/tasks-message-2.md the table of what is ported and what is not.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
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

// The sound of a question that opens: SYSSE 2 (0x140154f20 on 0x140f47140 with 2, 1.0, -1, 0).
constexpr int kQuestionSound = 2;

// A picture is on show: it has a source, is between show() and hide(), and no fade-in waits for its delay. 0x140032170.
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

}  // namespace

// Only the fields the functions of this file read. The rest of the differences of the four readable exes is with the functions
// that are not ported yet (tasks-message-2.md).
MessageWinRules messageWinRulesFor(LucaGame game) {
    MessageWinRules rules;
    switch (game) {
    case LucaGame::Kanon:
        rules.backKeyEndsRunMode = true;
        break;
    case LucaGame::Lunaria:
    case LucaGame::Loopers:  // not checked in LOOPERS.exe: LUNARiA.exe's, the nearest in time
        rules.fastKeysStopJumps = true;
        break;
    case LucaGame::Air:
        rules.fastKeysStopJumps = true;
        rules.backNeedsWait = true;
        rules.endNeedsWait = true;
        rules.musicEndsLook = true;
        break;
    case LucaGame::Cartagra:
    case LucaGame::SummerPocketsRB:  // not checked in SummerPocketsRB.exe: CARTAGRA.exe's, as everywhere in the script's part
        rules.fastKeysStopJumps = true;
        rules.jumpNotesUnread = true;
        rules.jumpEndsSkipping = true;
        rules.jumpHasOwnText = true;
        rules.menusByVariables = true;
        rules.endNeedsWait = true;
        rules.musicEndsLook = true;
        rules.typingSpeedUnset = true;
        break;
    default:
        break;
    }
    return rules;
}

bool MessageWin::nothingAsked() const {
    return asked.log == 0 && asked.menu == 0 && asked.quickSave == 0 && asked.manual == 0 && asked.quickLoad == 0 &&
           asked.jumpForward == 0 && asked.jumpBack == 0;
}

// Options +0xc8 (0x140514d88) == 1: jumps go to choices only, and JUMPPOINT is passed (script.md 13.6).
// TODO: the Options struct has no name for this setting yet (config_file.hpp); until it has, the setting counts as 0.
bool MessageWin::jumpsToChoicesOnly() const { return false; }

// AIR.exe 0x1401e35c0 (1154 bytes): walks the commands behind the message with the look-ahead context.
// TODO: not ported. Until it is, AIR.exe's "last choice" is never refused by it.
bool MessageWin::endsWithoutWait() { return false; }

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
        endsIn == 0 &&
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
    engine_.script().marks.swipe = 0;
    dialog.shadeAtOnce(engine_.style->pageShade);
    dialog.reserved4234 = true;
    engine_.script().marks.skipAsked = false;
    dialog.shadeColour = engine_.style->pageShade;
}

// "Jump to the next choice?" Kanon.exe 0x1401d79d0.
// TODO: CARTAGRA.exe 0x14023b760 (rules: jumpEndsSkipping, jumpHasOwnText) is another function and not ported; LUNARiA.exe's and
// AIR.exe's were not compared (qd.py finds no partner by itself).
void MessageWin::askJumpForward() {
    Script& script = engine_.script();
    Dialog& dialog = engine_.dialog();
    beginQuestion();

    // 0x14008fa90 of 0x1416406b8: variable 30003 while the script or the save page runs, else its default 1. The window asks
    // only while the script runs.
    const uint32_t goal = static_cast<uint32_t>(script.variable(kVarJumpGoal));
    const bool choicesOnly = jumpsToChoicesOnly();
    FixedText text;
    if ((goal & 1) == 0 || (goal & 2) == 0 || choicesOnly) {
        text = (goal & 2) == 0 || choicesOnly ? FixedText::AskJumpToChoice : FixedText::AskJumpToChapter;
    } else if ((goal & 7) == 7 && !script.choiceComesFirst()) {
        text = FixedText::AskJumpToChapter;
    } else {
        text = FixedText::AskJumpToEither;
    }
    dialog.ask(Dialog::kQuestion, dialog.fixedText(text), -1, 0);

    // The box comes from the side the finger went to.
    int from = width;
    if (engine_.options->swipeReversed == 0) from = -from;
    dialog.slideX = static_cast<float>(from);
    question = kJumpForward;
    engine_.sound->system().play({.id = kQuestionSound, .mode = -1});
    engine_.input->keys.use(engine_.input->keys.held & bits(Key::Right, Key::Left));
}

// "Back to the last choice?", or to the start of the chapter or of the game. Kanon.exe 0x1401d7bd0, CARTAGRA.exe 0x14023bc80.
// TODO: CARTAGRA.exe's differences (rules: jumpEndsSkipping) were not read.
void MessageWin::askJumpBack() {
    Script& script = engine_.script();
    Dialog& dialog = engine_.dialog();
    const Style& style = *engine_.style;
    beginQuestion();

    FixedText text;
    if ((!style.value2611 && !style.value2612) || !script.undoWaitsForJumpPoint() || script.undo.count > 1) {
        if (!script.undoIsScenarioStart() || jumpsToChoicesOnly()) {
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
    engine_.sound->system().play({.id = kQuestionSound, .mode = -1});
}

// Slot 19, Kanon.exe 0x1401d8c60: in a capture the window is drawn at the scenario's step, and at its own only if nothing
// keeps it out (+0x2110, +0x2131).
// TODO: the step numbers are Kanon.exe's 1 and 5; CARTAGRA.exe 0x14023cd70 was not compared.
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
    for (int i = 0; i < 10; ++i) screen.picture(screen.rules().groups, i).stopShakes();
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
    Context& context = script.context();
    if (textOnShow) {
        for (int i = 0; i <= context.shown.index; ++i) {
            const int32_t number = context.shown.numbers[static_cast<size_t>(i)];
            // 0x14015d9a0 on the script's record, written out in the exe: a number without a flag is passed over.
            if (number >= 0) context.machine().readFlags.mark(context.scriptNumber(), number);
        }
    }
    blockNumbers.fill(-1);
    script.lastNumber = -1;
    script.lastScript = -1;
}

// The first look ahead of 0x1401d7de0 (0x1401d8130 to 0x1401d8780): with the light copy of the main context, whether a WAIT, DRAW
// or WIPE comes before the walk stops (script.md 13.11 has what it passes). On its way it sets facesGo, nameShown 2 -> 3 and
// value2110.
// TODO: not ported; it answers "no", so that a transition that still runs is not ended when the block is over.
bool MessageWin::lookForPicture() { return false; }

// The second look ahead of 0x1401d7de0 (0x1401d8790 to 0x1401d88f0): a message that goes on without a wait, with a text in the
// language on show, in run mode 1: if the next MESSAGE has an empty text and variable 26019 is 0, the run mode ends
// (noteRunModeOver(), runMode = 0) and RunMarks::emptyTexts = 1.
// TODO: not ported.
void MessageWin::lookForEmptyText() {}

// The message on show is over and the script goes on. Kanon.exe 0x1401d7de0.
// TODO: the two looks ahead above. CARTAGRA.exe 0x14023be90, LUNARiA.exe 0x1401d5460 and AIR.exe 0x1401dd3a0 were not compared
// with qd.py; what script.md 13.11 names of CARTAGRA.exe is here as rules (typingSpeedUnset), except: variable 26021 there tells
// all tasks slot 76 and only if variable 26013 is 0, and its broadcast at the end is slot 72.
void MessageWin::endMessage() {
    if (held == 0) return;
    Script& script = engine_.script();
    Context& context = script.context();
    const Style& style = *engine_.style;
    Screen& screen = engine_.screen();

    if (reveals[0].waiting() && marks.finish) {
        reveals[0].nextLine();
        // TODO: +0x41fd8 = -1 (TextReveal::pauseAt_, which has no setter).
    }
    held = 0;
    if (!marks.cont) {
        script.marks.emptyTexts = 0;
        if (engine_.options->keepVoice == 0 && script.variable(26027) == 0) engine_.scriptSounds().stopVoices();
    }
    voice = 0;

    bool indexStays = false;
    if (marks.finish) {
        if (script.variable(26021) != 0) script.setRunMode(RunMarks::kNextWhole);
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
        for (int i = 0; i < 10; ++i) {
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
            for (int i = 0; i < 10; ++i) context.records.picture(screen.rules().groups, i).reset();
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
        showAll(script.variable(26020) == 0);
        context.notAtEnd = true;
    }

    bool picture = false;
    if (script.variable(26021) == 0 && marks.finish) {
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
        engine_.tasks->forEach([](Task& task) { task.onNewLine(); });
    }
    if (script.movieComesNext()) script.setVariable(kVarMovieNext, 1);
}

// ---- not ported yet: see "unfinished" in tasks-message-2.md. Each of these is a function of the exe that this file owns; they
// throw, so that nothing runs on a function that looks finished and is not.

namespace {
[[noreturn]] void notPorted(const char* what) { fail(std::string("luca: message window: not ported yet: ") + what); }
}  // namespace

bool MessageWin::menus(bool) { notPorted("menus, Kanon.exe 0x1401d70b0"); }
void MessageWin::prepareDraw() { notPorted("slot 3, Kanon.exe 0x1401d8c90"); }
void MessageWin::afterCapture() { notPorted("slot 17, Kanon.exe 0x1401d8ff0"); }
void MessageWin::draw(DrawStep) { notPorted("slot 18, Kanon.exe 0x1401d9190 with 0x1401d99f0"); }
void MessageWin::onEnd() { notPorted("slot 25, Kanon.exe 0x1401dad50"); }
void MessageWin::show(const std::array<std::u16string, 3>&) { notPorted("show, Kanon.exe 0x1401dbd50"); }
void MessageWin::prepareText() { notPorted("prepareText, Kanon.exe 0x1401dafb0"); }
bool MessageWin::close(int, bool) { notPorted("close, Kanon.exe 0x1401db360"); }
void MessageWin::textsOff() { notPorted("textsOff, Kanon.exe 0x1401dc400"); }
void MessageWin::takeTextsAway() { notPorted("takeTextsAway, Kanon.exe 0x1401dc520"); }
void MessageWin::resetLines(int) { notPorted("resetLines, Kanon.exe 0x1401dc870"); }
bool MessageWin::showAll(bool) { notPorted("showAll, Kanon.exe 0x1401dcc50"); }
bool MessageWin::endPageWait() { notPorted("endPageWait, Kanon.exe 0x1401dcda0"); }
void MessageWin::takeFaces() { notPorted("takeFaces, Kanon.exe 0x1401dcfe0"); }
void MessageWin::forgetRead() { notPorted("forgetRead, Kanon.exe 0x1401dd3e0"); }
MessageWin::Following MessageWin::following(const MessageMarks*) { notPorted("following, Kanon.exe 0x1401dd4e0"); }

}  // namespace nyan::luca
