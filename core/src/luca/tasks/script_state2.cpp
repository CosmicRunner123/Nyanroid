#include "nyan/luca/tasks/script.hpp"

// The scenario's ways forward, the second file of script_state.cpp: whether the text on show was read before, the jump to the
// next choice, and the walks that look ahead in the script (which text comes next, where the message block ends, what the
// loader should read). Kanon.exe 0x140201bd0 to 0x140209000; private/docs/luca-trace/tasks-script-state.md has the table.

#include <algorithm>
#include <utility>
#include <vector>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

bool is(int command, Op op) { return command == static_cast<int>(op); }

// SELECT's operands as the looks ahead read them, written out in Kanon.exe 0x1402072a0, 0x1402079f0 and 0x1402081c0: three
// numbers, the text number of the first item, a text per language (three in all four exes), a number, and how many items.
struct ChoiceAhead {
    int32_t firstNumber = 0;  // read without a sign (0x1401affd0)
    int32_t items = 0;
};
ChoiceAhead readChoice(Context& walker) {
    OperandReader& in = walker.operands();
    in.i16();
    in.i16();
    in.i16();
    ChoiceAhead out;
    out.firstNumber = in.u16();
    for (int i = 0; i < walker.machine().dialect().languages; ++i) in.text();
    in.i16();
    out.items = in.i16();
    return out;
}

// The item of a choice whose text the walks go by: the first of `items` from `first` on for which `stops` holds; none: -1.
// The numbers are looked up in the flags of the main context's script (0x1414d1e08), whatever script the walker is in; -2
// stands for the main context's text number, -1 for 0 (neither can come out of an operand without a sign).
template <typename Stops>
int firstItem(const Context& main, const ChoiceAhead& choice, Stops stops) {
    for (int i = 0; i < choice.items; ++i) {
        if (stops(mainTextRead(main, choice.firstNumber + i))) return i;
    }
    return -1;
}

// The task a TASK command names, as the looks ahead read it (written out in the exe; 0x1401ae4e0 without the note in the
// context): nullptr if there is no such task.
const Task* taskAhead(Engine& engine, Context& walker, int32_t& number) {
    OperandReader& in = walker.operands();
    number = in.i16();
    return in.present() && number > 0 ? engine.tasks->byScriptNumber(number) : nullptr;
}

// CARTAGRA.exe's memory of the TASK commands a look ahead has passed: for each task the script and the place of the last one
// (the tasks' +0xd58 and +0xd5c, which 0x14026c9b0 and 0x14026d1e0 set to 0 when they begin). Only commands behind a text
// count (the walker's +0x44 isn't below 0).
struct TasksSeen {
    explicit TasksSeen(Engine& engine) : last(engine.tasks->scriptTasks().size(), {0, 0}) {}
    // True: this command was the task's last one already.
    bool again(const Context& walker, int32_t taskNumber) {
        if (walker.lastTextNumber < 0) return false;
        auto& place = last.at(static_cast<size_t>(taskNumber - 1));
        if (place.first == walker.scriptNumber() && place.second == walker.position) return true;
        place = {walker.scriptNumber(), walker.position};
        return false;
    }
    std::vector<std::pair<int32_t, int32_t>> last;
};

}  // namespace

bool mainTextRead(const ScriptVm& main, int32_t number) {
    if (number == -2) number = main.textNumber;
    if (number == -1) number = 0;
    return main.machine().readFlags.isRead(main.scriptNumber(), number);
}

// Kanon.exe 0x140201bd0, CARTAGRA.exe 0x140267170, LUNARiA.exe 0x1401fef10: the line on show may be skipped. Ctrl held allows
// it always; else the text last seen decides, or the one that comes next when there is none. "Read" is 0x14015a860, which is
// ReadFlags::isRead(): a text without a flag, or a script without a record, counts as read. AIR.exe 0x1402079c0.
bool Script::lineRead() {
    const bool ctrlCounts = !rules().forbiddenSkipStopsCtrl ||
                            (!engine_.tasks->anyTask(TaskRule::NoSkipping) && mainContext.read(kVarNoSkipping) == 0);
    if (ctrlCounts && engine_.input->keys.isHeld(bit(Key::Ctrl))) return true;
    const ReadFlags& flags = mainContext.machine().readFlags;
    if (lastNumber >= 0 && lastScript >= 0) return flags.isRead(lastScript, lastNumber);
    if (nextNumber >= 0 && nextScript >= 0) return flags.isRead(nextScript, nextNumber);
    return false;
}

// Kanon.exe 0x140201c20, CARTAGRA.exe 0x140267200, LUNARiA.exe 0x1401fef60, AIR.exe 0x140207a50: a jump forward may begin,
// since what is on show was read. A text of set 2 (number >> 14 & 3) and the number 0xffff don't count: the end of the block
// answers then. A message that goes on in the same window without a wait (the marks "cont" and not "wait") needs both.
bool Script::blockRead() {
    findBlockEnd();
    const ReadFlags& flags = mainContext.machine().readFlags;
    if (lastNumber >= 0 && lastNumber != 0xffff && lastScript >= 0 && (lastNumber >> 14 & 3) != 2) {
        bool read = flags.isRead(lastScript, lastNumber);
        if (read && mainContext.marks.cont && !mainContext.marks.wait) read = flags.isRead(blockEndScript, blockEndNumber) && read;
        return read;
    }
    return flags.isRead(blockEndScript, blockEndNumber);
}

// Reading ahead begins anew from the script's place, with the answer the cursor stands on. Twice in slot 12.
void Script::readAheadAnew() {
    readAheadRestarted = true;  // 0x140bd23aa
    engine_.loader->cancel();
    readAhead = context();
    readAhead.notAtEnd = readAhead.started = true;
    readAhead.voicesToPass = mayShorten() ? 0 : 3;
    readAhead.choice.passed = 0;
    readAhead.choice.lastPassed = {-1, -1, -1};
    readAheadIsNew = true;      // 0x1414e000d
    rewindRequest = 0;          // 0x1414dffd0
    // (0x140593b54 = 0: nothing else in the exe writes or reads it.)
}

// Kanon.exe 0x1402072a0, CARTAGRA.exe 0x14026c9b0, LUNARiA.exe 0x140204220, AIR.exe (same as Kanon.exe's): which text comes
// next from where `walker` stands; it runs the script's own commands (jumps, calls, variables) and passes all others. Both
// values stay as they are when nothing is found. The exe ends with 0x14015a860(script, number), whose answer nobody takes.
void Script::findNextText(Context& walker, int32_t& number, int32_t& script) {
    if (rules().early) return earlyFindNextText(walker, number, script);
    // GOTOs that were passed, as script and line: one that comes again is an endless loop. In the exe a static vector
    // (0x141715ea8) that is emptied here.
    std::vector<std::pair<int32_t, int32_t>> passed;
    // The TASK command seen last (Kanon.exe), or for each task its last one (CARTAGRA.exe).
    int32_t lastTask = 0xffff, lastScript = -1, lastLine = -1;
    TasksSeen seen(engine_);

    if (walker.fetch() == ScriptInstruction::kEnd) return;
    while (walker.read(kVarNoLookAhead) == 0) {
        const int command = walker.command();
        if (is(command, Op::SELECT)) {
            const ChoiceAhead choice = readChoice(walker);
            script = walker.scriptNumber();
            number = walker.textNumber;
            if (number < 0) {
                // The first item that was read (or has no flag); none: the first.
                number = choice.firstNumber;
                const int item = firstItem(mainContext, choice, [](bool read) { return read; });
                if (item >= 0) number = choice.firstNumber + item;
            }
            return;
        }
        if (is(command, Op::END)) {
            if (!walker.textPending) {
                number = mainContext.lastTextNumber;
                script = mainContext.scriptNumber();
            } else {
                number = walker.textNumber;
                script = walker.scriptNumber();
                if (number == -1) number = walker.lastTextNumber;
            }
            return;
        }
        if (walker.textPending) {
            number = walker.textNumber;
            script = walker.scriptNumber();
            return;
        }
        if (is(command, Op::GOTO)) {
            const std::pair<int32_t, int32_t> here{walker.scriptNumber(), walker.line};
            if (std::find(passed.begin(), passed.end(), here) != passed.end()) return;
            passed.push_back(here);
        }
        if (!walker.runOwn() && is(command, Op::TASK)) {
            int32_t taskNumber = 0;
            if (const Task* const task = taskAhead(engine_, walker, taskNumber)) {
                if (rules().looksRememberEachTask) {
                    if (task->stopsLooks || seen.again(walker, taskNumber)) return;
                } else {
                    if (lastTask != 0xffff && lastTask == taskNumber && lastScript == walker.scriptNumber() && lastLine == walker.line) return;
                    lastScript = walker.scriptNumber();
                    lastLine = walker.line;
                    lastTask = taskNumber;
                    if (task->stopsLooks) return;
                }
            }
        }
        if (walker.fetch() == ScriptInstruction::kEnd) return;
    }
}

// Kanon.exe 0x1402079f0, CARTAGRA.exe 0x14026d1e0, LUNARiA.exe and AIR.exe as Kanon.exe: the text with which the message block
// on show ends, into blockEndNumber and blockEndScript. Every command with a text number is noted; a MESSAGE or LOG_BEGIN
// that doesn't go on (no mark "cont") or waits ends the walk, and so does a task that stops the looks.
void Script::findBlockEnd() {
    if (rules().early) return earlyFindBlockEnd();
    look.copyLight(mainContext);
    TasksSeen seen(engine_);
    if (look.fetch() == ScriptInstruction::kEnd) return;
    for (;;) {
        if (look.read(kVarNoLookAhead) != 0) return;
        const int command = look.command();
        if (is(command, Op::SELECT)) break;
        if (!look.textPending) {
            if (!look.runOwn() && is(command, Op::TASK)) {
                int32_t taskNumber = 0;
                if (const Task* const task = taskAhead(engine_, look, taskNumber)) {
                    if (task->stopsLooks) return;
                    if (rules().looksRememberEachTask && seen.again(look, taskNumber)) return;
                }
            }
        } else {
            blockEndNumber = look.textNumber;
            blockEndScript = look.scriptNumber();
            if (is(command, Op::MESSAGE) || is(command, Op::LOG_BEGIN)) {
                OperandReader& in = look.operands();
                in.u16();
                for (int i = 0; i < look.machine().dialect().languages; ++i) in.text();
                const MessageMarks marks = in.messageMarks();  // 0x1401b03b0
                if (!marks.cont || marks.wait) return;
            } else if (is(command, Op::TASK)) {
                int32_t taskNumber = 0;
                const Task* const task = taskAhead(engine_, look, taskNumber);
                if (task && task->stopsLooks) return;
            }
        }
        if (look.fetch() == ScriptInstruction::kEnd) return;
    }
    // A choice: its own number, or that of its first item that was read (or has no flag); none: the first.
    const ChoiceAhead choice = readChoice(look);
    blockEndScript = look.scriptNumber();
    blockEndNumber = look.textNumber;
    if (blockEndNumber >= 0) return;
    blockEndNumber = choice.firstNumber;
    const int item = firstItem(mainContext, choice, [](bool read) { return read; });
    if (item >= 0) blockEndNumber = choice.firstNumber + item;
}

// Kanon.exe 0x1402081c0, CARTAGRA.exe 0x14026dab0, LUNARiA.exe 0x1402051e0: "next choice" would stop at once, because a
// choice comes before anything that ends a jump: FFSTOP with a number above 0, an unread text at which a jump may end (unless
// Style lets jumps pass texts of its kind), JUMPPOINT, END, a task that stops the looks.
bool Script::choiceComesFirst() {
    look.copyLight(mainContext);
    for (int command = look.fetch(); command != ScriptInstruction::kEnd; command = look.fetch()) {
        command = look.command();
        if (is(command, Op::SELECT)) return true;
        if (is(command, Op::TASK)) {
            int32_t taskNumber = 0;
            if (const Task* const task = taskAhead(engine_, look, taskNumber)) {
                if (task->countsAsChoice) return true;
                if (task->stopsLooks) return false;
            }
            continue;
        }
        if (is(command, Op::FFSTOP)) {
            const int32_t stop = look.operands().s8();
            if (look.operands().present() && stop > 0) return false;
        }
        if (look.textPending && look.canStopJump) {
            const int32_t number = look.textNumber;
            if (!mainTextRead(mainContext, number)) {
                if (number < 0) return false;
                const int kind = number >> 14 & 3;
                if (kind != 3 && kind != 2) return false;
                if (!(kind == 3 ? engine_.style->backAtKind3 : engine_.style->backAtKind2)) return false;
            }
        }
        if (is(command, Op::JUMPPOINT) || is(command, Op::END)) return false;
        look.runOwn();
    }
    return false;
}

constexpr int kMostStepsAhead = 20000;  // far more than 1.5 ms have room for

// Kanon.exe 0x1402084e0 (the loader's lock) and 0x140208570, CARTAGRA.exe 0x14026ddf0, 0x14026de80: reads ahead for the loader
// for 1.5 ms of the frame, or with waitForReadAhead until the walk stops. It stops for good at the script's end or where
// askForCommand() clears notAtEnd (then `started` goes off), and until the next frame at a full queue.
void Script::readAheadSome() {
    if (jumpState >= 1 || engine_.messageWin().quiet) return;
    if (readAheadRestarted) {
        if (engine_.loader->emptying()) return;
        readAheadRestarted = false;
    }
    // The exe makes readAhead the context that native values go by (0x140b9ded8) for the time of this; ScriptHost's functions get
    // their context as a parameter.
    if (!readAhead.started) return;
    const Input& input = *engine_.input;
    const auto rewinds = [&] {
        return input.keys.isHeld(Action::RewindWhileHeld) || input.pointers.rewindAmount(marks.swipe != 0) != 0.0f || marks.rewindMode != 0;
    };
    // For this first question a swipe counts only when it began on the message window.
    const Point start = input.pointers[0].start;
    const bool swipes = start != Point{-1.0f, -1.0f} && engine_.messageWin().areas.at(start) == 1;
    if (!waitForReadAhead && mayGoBack() &&
        (input.keys.isHeld(Action::RewindWhileHeld) || marks.rewindMode != 0 || (swipes && rewinds())))
        return;
    if (rewindRequest > 1 && (!rewinds() || !mayGoBack())) startReadingAhead();
    if (marks.holdsReadingAhead || placeToFind || rebuildStep != 0 || !ranCommands || engine_.systemMenu().startedWithParents() ||
        engine_.messageLog().startedWithParents())
        return;
    Loader& loader = *engine_.loader;
    if (loader.emptying() || loader.urgentWaiting()) return;

    if (readAhead.notAtEnd && readAheadHeld && loader.roomToQueue()) readAheadHeld = false;
    // (Here a held walk begins anew when 0x140593b54 is set, which nothing does.)
    readAhead.running = true;
    TimeSource& time = engine_.clock->time();
    const double began = time.milliseconds();
    // Not in the exe: with a clock that stands still within a frame (captures) a loop of the script would never end here.
    int steps = 0;
    while (readAhead.started && readAhead.notAtEnd && !readAheadHeld) {
        if (++steps > kMostStepsAhead) return;
        if (!waitForReadAhead && 1.5 <= time.milliseconds() - began) return;  // 0x1404a5460
        if (loader.emptying() || loader.urgentWaiting()) return;
        if (!loader.roomToQueue()) break;
        readAhead.fetch();
        askForCommand(readAhead);
        if (!readAhead.notAtEnd) {
            readAhead.next = readAhead.position;
            readAhead.running = false;
            readAhead.started = false;
            readAhead.forgetNumber();
        }
        // (0x140633ca0, a request found the queue full, ends it here, too: roomToQueue() has left 500 places for a command.)
    }
    if (readAhead.notAtEnd) readAheadHeld = true;
}

// Kanon.exe 0x140206ac0, CARTAGRA.exe 0x14026c1b0: after the rewind key was held, the music and the pictures of the newest
// history entries are asked for, 2 ms of it a frame, from historyPlace down; not more than the newest 50 entries. The exe
// holds the loader's lock meanwhile (0x141048358).
void Script::readHistoryAhead() {
    if (!readsHistoryAhead) return;
    Context temp(mainContext);
    TimeSource& time = engine_.clock->time();
    const double began = time.milliseconds();
    const RecordForm& form = temp.records.form();
    std::vector<int32_t> last(static_cast<size_t>(form.groups) * form.perGroup, 0);
    const std::vector<ScriptTables::Colour>& colours = temp.machine().tables.colours;
    const auto ask = [this](FileKind kind, int id) { engine_.loader->queueHistory(kind, id); };

    while (historyPlace >= 0) {
        if (historyPlace < history.count - 0x31) return;
        const int back = history.count - historyPlace - 1;
        if (back >= 0) {
            history.before(back).readInto(engine_, temp, SavedState::Read::Alone, true);  // 0x140186480(.., 0, 1)
        } else if (back == -1 && mainContext.started) {
            temp = mainContext;
        }
        if (temp.sounds.music.id != 0) ask(FileKind::Music, temp.sounds.music.id);
        for (int group = 0; group < form.groups; ++group) {
            for (int index = 0; index < form.perGroup; ++index) {
                const int32_t picture = temp.records.picture(group, index).picture;
                int32_t& before = last[static_cast<size_t>(group * form.perGroup + index)];
                // Not the one this place had in the entry before, and not a plain colour (the list 0x141044168).
                if (picture != 0 && before != picture &&
                    std::none_of(colours.begin(), colours.end(), [&](const ScriptTables::Colour& c) { return c.picture == picture; }))
                    ask(FileKind::Images, picture);
                before = picture;
            }
        }
        // The exe fetches the next command here and, if it is a MESSAGE, reads its operands up to the byte behind the texts,
        // which nothing looks at. LITBUS_WIN32.exe 0x4c0a90 has the face behind it, and asks for that.
        if (const int command = temp.fetch(); rules().early && is(command, Op::MESSAGE)) {
            OperandReader& in = temp.operands();
            in.i16();
            for (int i = 0; i < temp.machine().dialect().languages; ++i) in.text();
            in.s8();
            if (const int32_t face = in.i16(); face > 0) ask(FileKind::Images, face);
        }
        if (2.0 <= time.milliseconds() - began) return;
        --historyPlace;
    }
    readsHistoryAhead = false;
}

// CARTAGRA.exe 0x1402672e0; written out in Kanon.exe 0x140095770: some entry of the history may be gone back to (variable 26008).
bool Script::somethingToGoBackTo() {
    for (int i = 0; i < history.count; ++i) {
        readHistoryEntry(look, i);
        if (look.marks.undo && look.read(kVarNoWayBack) == 0) return true;  // +0xb44: a message one can go back to
    }
    return false;
}

// Kanon.exe in 0x1401bb570 and 0x1401e1fb0: the scenario ends for the title or for a save, its ways back are gone.
void Script::forgetWaysBack() {
    history.count = 0;  // 0x140b9f698
    history.place = 0;  // 0x1414db440
    undo.count = 0;     // 0x140b9deec; its place stays
    restoredFromLog = false;
    jumpedBack = false;
    mainContext.historySinceUndo = 0;
}

// Kanon.exe 0x1402089d0, CARTAGRA.exe 0x14026e2e0, LUNARiA.exe 0x1402059e0, AIR.exe 0x14020e780: the jump forward begins. The
// exe answers 1 always.
void Script::startJump(int count) {
    if (!startedWithParents()) return;
    Screen& screen = engine_.screen();
    screen.forgetOldPicture();
    screen.keepOldPicture(true, false);
    beforeJump = mainContext;
    jumpsLeft = count;
    jumpState = 1;
    tellOthers();
    rewindRequest = 0;
    readsHistoryAhead = false;
    // Reading ahead is off: the context's +0x121 and +0x122, and its script number.
    readAhead.notAtEnd = readAhead.started = false;
    readAhead.forgetNumber();
    engine_.loader->cancel();
    if (screen.startedWithParents() && screen.opening()) screen.endNow = true;
    goOn();

    if (!engine_.style->jumpWithoutDialog) {
        // What the jump goes to, as 0x14008fa90 reads variable 30003 (written out twice here): the script's while the script or
        // the save page runs, else what Style has for it (0x1416406f8).
        const auto goal = [this]() -> uint32_t {
            if (startedWithParents() || engine_.saveLoad().startedWithParents()) return static_cast<uint32_t>(variable(kVarJumpGoal));
            return static_cast<uint32_t>(engine_.style->jumpsTo);
        };
        Dialog& dialog = engine_.dialog();
        FixedText which;
        if ((goal() & 2) == 0 || (goal() & 1) == 0)
            which = (goal() & 2) != 0 ? FixedText::JumpingToChapter : FixedText::JumpingToChoice;
        else
            which = FixedText::JumpingToEither;
        dialog.ask(Dialog::kNoticeAtOnce, dialog.fixedText(which), -1, 0);
    }

    // The effects that the records don't keep for a load (mode 4), and all voices, end at once.
    SoundPlayer& sound = *engine_.sound;
    for (int i = 0; i < SoundPlayer::kEffects; ++i)
        if (mainContext.sounds.effects[static_cast<size_t>(i)].mode != 4) sound.effect(i).stop(0);
    for (int i = 0; i < SoundPlayer::kVoices; ++i) sound.voice(i).stop(0);
    // Slot 58 of every started task.
    engine_.tasks->forEachStarted([](Task& task) { task.onScriptInit(); });
    if (rules().jumpEndsWaits) mainContext.waits.frames = mainContext.waits.pictureFrames = 0.0;
}

// Kanon.exe 0x140078df0 (its first argument, a script, is not used); CARTAGRA.exe 0x1400cf7c0.
void Script::markCgSeen(int picture) {
    engine_.systemData().seePicture(static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, picture)));
}

}  // namespace nyan::luca
