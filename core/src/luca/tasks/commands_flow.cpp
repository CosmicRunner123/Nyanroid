// The script's commands for texts, choices, waits, sounds, films and tasks: the cases 26, 27, 36 to 52 and 107 on of the big
// switch (Kanon.exe 0x14018de40, CARTAGRA.exe 0x1401ee3f0, LUNARiA.exe 0x140189c80, AIR.exe 0x14018f3b0) and the games' own
// commands. The cases 53 to 106 are in commands_scene.cpp.
//
// Addresses without a name are Kanon.exe's. "repeat" = the command runs again in the next frame (pc stays, +0x120 = 0);
// "waits" = Script::waiting = 1 (0x1414dffe8). private/docs/luca-trace/script.md 13.10, sound.md 6, tasks-commands-flow.md.
// LOOPERS.exe and SummerPocketsRB.exe can't be read: what is here is not checked in LOOPERS.exe and not checked in
// SummerPocketsRB.exe; their rules are those of scriptRulesFor().

#include <algorithm>
#include <cmath>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/trophy.hpp"

namespace nyan::luca {

namespace {

constexpr int op(Op o) { return static_cast<int>(o); }

// The first id of the music files: the kind's own (Kanon.exe 0x140f5b3c4, set up in 0x140085a50).
constexpr int kFirstMusic = 100000;

// The commands behind the one that runs, on a light copy of the context (0x14003de70(copy, context, 1)): the machine's own
// commands are run on the copy and passed over. The exe writes this loop out wherever it looks ahead.
struct Walk {
    explicit Walk(const Context& from) : copy(Context::light(from)) {}

    static constexpr int kStopped = -2;
    // The next command that isn't the machine's own, its operands unread; kStopped when the copy no longer runs (+0x122).
    int next() {
        while (copy.started) {
            const int command = copy.fetch();
            if (!copy.runOwn()) return command;
        }
        return kStopped;
    }

    Context copy;
};

bool isAnyOf(int command, std::initializer_list<Op> list) {
    for (Op o : list) {
        if (command == op(o)) return true;
    }
    return false;
}

}  // namespace

ScriptCommands::ScriptCommands(Engine& engine) : engine_(engine), rules_(scriptRulesFor(engine.game)) {}
ScriptCommands::~ScriptCommands() = default;

Script& ScriptCommands::script() const { return engine_.script(); }

// The second half of 0x14018de40 / 0x1401ee3f0: what ScriptVm::run() has no code for. (Its first half, the END inside a
// jump, is atEnd().)
void ScriptCommands::command(ScriptVm& vm) {
    Context* context = vm.asContext();
    if (context == nullptr) return;  // the context for the engine's tables runs only the machine's own commands
    Context& c = *context;
    if (ownCommand(c)) return;
    const int command = c.command();
    // Every command but SE forgets the channels that SEs in a row have picked (+0x24e0).
    if (command != op(Op::SE)) c.sounds.picked = 0;
    if (sceneCommand(c)) return;
    switch (static_cast<Op>(command)) {
        case Op::STARTUP_BETGIN: startupBegins(c); break;
        case Op::STARTUP_END: startupEnds(c); break;
        case Op::MESSAGE: message(c); break;
        case Op::MESSAGE_CLEAR: messageClear(c); break;
        case Op::MESSAGE_WAIT: messageWait(c); break;
        case Op::MESSAGE_AR_SET: messageMarkRead(c); break;
        case Op::SELECT: select(c); break;
        case Op::CLOSE_WINDOW: closeWindow(c); break;
        case Op::FADE_WINDOW: fadeWindow(c); break;
        case Op::LOG_BEGIN: logBegin(c); break;
        case Op::LOG_BREAK: logBreak(c); break;
        case Op::LOG_END: logEnd(c); break;
        case Op::VOICE: voice(c); break;
        case Op::VOICE_STOP: voiceStop(c); break;
        case Op::WAIT_COUNT: waitCount(c); break;
        case Op::WAIT_TIME: waitTime(c); break;
        case Op::WAIT_TEXTFEED: waitTextFeed(c); break;
        case Op::COUNTER_WAIT: counterWait(c); break;
        case Op::FFSTOP: skipStop(c); break;
        case Op::BGM: case Op::BGM_WAIT_START: case Op::BGM_WAIT_FADE: case Op::BGM_ASYNC_FADE_STOP:
        case Op::SE: case Op::SE_STOP: case Op::SE_WAIT: case Op::SE_WAIT_COUNT: case Op::SE_WAIT_FADE: case Op::VOLUME:
        case Op::VIB_PLAY: case Op::VIB_STOP:
            sound(c);
            break;
        case Op::MOVIE: movie(c); break;
        case Op::SETCGFLAG: setCgFlag(c); break;
        case Op::EX: ex(c); break;
        case Op::TROPHY: trophy(c); break;
        case Op::SETBGMFLAG: setMusicFlag(c); break;
        case Op::TASK: task(c); break;
        case Op::CHAR_VOLUME: charVolume(c); break;
        case Op::SCENE_REPLAY_END: sceneReplayEnd(c); break;
        case Op::SAVE_THUMBNAIL: saveThumbnail(c); break;
        case Op::TEXTURE_PREFETCH: prefetchTexture(c); break;
        case Op::CLOSE_PRELOAD_FILE: closePreloadedFile(c); break;
        // BGM_PUSH (110), BGM_POP (111) and VIB_FILE (128) have an empty case in all four exes. Numbers the switch has no
        // case for (CLEAR_UNDO_INFO, BACKJUMP_LOG_RESTORE_POINT in Kanon.exe, MANPU, SCENARIO, ...) do nothing, either.
        default: break;
    }
}

// ---- 26, 27: the part of a script that sets the engine up ---------------------------------------------------------------

// Case 26: the width the scripts count in is kept (0x140507dd4), unless that is -1.
void ScriptCommands::startupBegins(Context& /*c*/) {
    if (script().widthAtStartup != -1) script().widthAtStartup = script().variable(kVarScreenWidth);
}

// Case 27 with 0x1402f60b0 (CARTAGRA.exe 0x140358bc0, LUNARiA.exe 0x1402e2760): if the script's width has changed in between,
// every layer's record goes back to its beginning, with its home at 0, 0. (The exe also keeps the script's size in each
// record, +0x6c and +0x70; nothing reads it.)
void ScriptCommands::startupEnds(Context& /*c*/) {
    if (script().widthAtStartup == script().variable(kVarScreenWidth)) return;
    for (LayerRecord& layer : script().mainContext.records.layers) {
        layer.homeX = layer.homeY = 0;
        layer.sepia = 0;  // so that reset() leaves the layer unused, as the exe's loop does (+0x5f and +0x60 = 0)
        layer.reset();
    }
}

// ---- 37 to 39, 42: the window -------------------------------------------------------------------------------------------

// Case 37.
void ScriptCommands::messageClear(Context& c) {
    MessageWin& win = engine_.messageWin();
    if (!script().jumping() && !win.window.fades()) win.textsOff();
    c.makersLine = 0;
}

// Case 38: I count, I kind.
void ScriptCommands::messageWait(Context& c) {
    Script& s = script();
    if (s.jumping()) return;
    MessageWin& win = engine_.messageWin();
    const int32_t count = c.operands().i16();
    const int32_t kind = c.operands().i16();
    if (engine_.screen().anythingPending()) draw(c, 0, 0, -1, -1, -1, -1, false);
    if (c.marks.cont) win.takeFaces();
    if (count < 1) {
        // Until the text is typed.
        if (win.held == 0 || win.typed()) return;
        if (s.mayShorten()) {
            win.showAll(true);
            return;
        }
        c.repeat();
        // It counts as a wait unless a text is typed and the next thing is another MESSAGE.
        bool otherFollows = false;
        Walk walk(c);
        for (;;) {
            const int next = walk.next();
            if (next == Walk::kStopped) break;
            if (isAnyOf(next, {Op::MESSAGE_WAIT, Op::VOICE, Op::WAIT_COUNT, Op::DRAW, Op::SE, Op::BGM})) continue;
            otherFollows = next != op(Op::MESSAGE);
            break;
        }
        if (!win.typing() || otherFollows) s.waiting = 1;
        return;
    }
    if (s.marks.runMode == RunMarks::kFinish) {
        // Nothing that waits comes before the next message: the run mode is over, and so is this wait.
        bool waitFollows = false;
        int draws = 0;
        Walk walk(c);
        for (;;) {
            const int next = walk.next();
            if (next == Walk::kStopped) break;
            if (isAnyOf(next, {Op::MESSAGE_WAIT, Op::WAIT_COUNT, Op::WAIT_TIME, Op::WAIT_TEXTFEED, Op::WAIT, Op::WAIT_BSKIP,
                               Op::BGM_WAIT_FADE, Op::SE_WAIT, Op::SE_WAIT_FADE})) {
                waitFollows = true;
                break;
            }
            if (next == op(Op::DRAW)) {
                if (++draws > 1) {
                    waitFollows = true;
                    break;
                }
            } else if (next == op(Op::MESSAGE) || next == op(Op::CLOSE_WINDOW)) {
                break;
            }
        }
        if (win.following().onlyEnd && !waitFollows) {
            s.setRunMode(RunMarks::kNone);
            return;
        }
    }
    // So many frames since the block (kind 0) or the message (kind 1) began, only with a text on show.
    if (kind != 0 && kind != 1) return;
    if (!win.textOnShow) return;
    const double since = engine_.clock->counter() - (kind == 0 ? win.blockBegan : win.messageBegan);
    if (since < static_cast<double>(count) && !s.mayShorten()) {
        c.repeat();
        s.waiting = 1;
    }
}

// Case 39.
void ScriptCommands::messageMarkRead(Context& c) {
    if (c.isMain()) engine_.messageWin().markRead();
}

// Case 42: I alpha, I frames. The window's own fade (the picture's +0x10f8, 0x14111a908), slot 8.
void ScriptCommands::fadeWindow(Context& c) {
    Script& s = script();
    if (s.jumping()) return;
    const int32_t alpha = c.operands().i16();
    const int32_t frames = c.operands().i16();
    engine_.messageWin().window.alpha.glide(alpha, s.mayShorten() ? 0 : frames, 0);
}

// ---- 44, 46, 47: the log's line, voices -----------------------------------------------------------------------------------

// Case 44.
void ScriptCommands::logBreak(Context& c) {
    LogVoice& line = engine_.logVoice();
    if (!engine_.saveLoad().startedWithParents() && !line.voiceToCome()) {
        line.breakRun();
        return;
    }
    c.repeat();
}

// Case 46: U id; without one: I minutes... the time is the operand * 60000 ms.
void ScriptCommands::voice(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    Input& input = *engine_.input;
    SoundPlayer& player = *engine_.sound;
    const int32_t id = c.operands().u16();
    if (id == 0) {
        const int32_t ms = c.operands().i16() * 60000;
        bool wait = false;
        if (ms < 1) {
            // Until the voice is over or the player goes on.
            if (rules_.voiceWaitsForFastRewind &&
                (m.fastestRewind || input.keys.isHeld(Action::FastestRewindWhileHeld))) {
                c.repeat();
                s.waiting = 1;
                return;
            }
            for (int i = 0; i < SoundPlayer::kVoices; ++i) {
                SoundChannel& channel = player.voice(i);
                if (!channel.busy() || s.maySkipScene()) continue;
                const bool logOpen = engine_.dialog().startedWithParents();  // 0x1410b69f0
                int mode = RunMarks::kNone;
                if (input.keys.isPressed(Action::NextWholeMessage) && !logOpen) {
                    if (engine_.options->keepVoice == 0) channel.stop(0);
                    mode = RunMarks::kNextWhole;
                }
                s.setRunMode(mode);
                const bool goOn = !engine_.messageWin().windowHidden() && !engine_.dialog().startedWithParents() &&
                                  input.keys.isPressed(Action::GoOn);
                if (!goOn && !input.mouse.left.clicked() && !s.maySkipScene() && !s.mayShorten()) {
                    wait = true;
                } else if (engine_.options->keepVoice == 0) {
                    channel.stop(0);
                }
                break;
            }
        } else {
            // Until a voice has played so long.
            for (int i = 0; i < SoundPlayer::kVoices && !wait; ++i) {
                SoundChannel& channel = player.voice(i);
                wait = channel.busy() && channel.position() < static_cast<double>(ms);
            }
        }
        if (wait) {
            c.repeat();
            s.waiting = 1;
        }
        return;
    }
    if (s.runsQuietly()) return;
    // The voice on channel 0. hurrying: its file is let go, nothing sounds; not in memory yet: asked for, repeat.
    prepareSounds(c);
    ScriptSounds& sounds = engine_.scriptSounds();
    const bool hurries = sounds.moment.hardSkip;
    if (sounds.voice(id) == SoundNext::Again) {
        c.repeat();
        return;
    }
    if (hurries || s.mayShorten()) return;
    // The files of the next two voices are asked for: MESSAGEs with a voice and VOICEs with an id, past choices as the
    // player took them the last time. (The exe queues them with 0x1401ad580.)
    Walk walk(c);
    int asked = 0;
    for (;;) {
        const int next = walk.next();
        if (next == Walk::kStopped) break;
        if (s.passChoice(walk.copy)) continue;
        if (next != op(Op::MESSAGE) && next != op(Op::VOICE)) continue;
        const int32_t following = walk.copy.operands().i16();
        if (following == 0) continue;
        player.voice(0).load(following);
        if (++asked == 2) break;
    }
}

// Case 47, with 0x14009b640.
void ScriptCommands::voiceStop(Context& /*c*/) {
    if (!script().jumping()) engine_.scriptSounds().stopVoices(8);
}

// ---- 48 to 52: waits ----------------------------------------------------------------------------------------------------

// Case 48: I frames, I mode. Below 0: nothing shortens the wait, and all skipping ends.
void ScriptCommands::waitCount(Context& c) {
    Script& s = script();
    if (s.jumping()) return;
    RunMarks& m = s.marks;
    const int32_t frames = c.operands().i16();
    c.waits.countMode = c.operands().i16();
    if (m.runMode == RunMarks::kFinish && engine_.messageWin().following().onlyEnd) s.setRunMode(RunMarks::kNone);
    bool shortened = s.mayShorten();
    if (c.waits.countMode < 0) {
        m.skipKeyHeld = false;
        s.setRunMode(RunMarks::kNone);
        m.finishText = 0;
        m.skipping = false;
        m.fastestSkip = false;  // not in Kanon.exe, where nothing ever sets it
        m.skipAsked = false;
        engine_.input->keys.use(engine_.input->keys.held);  // 0x14003e280(keys, -1)
        engine_.input->pointers.use(0);                     // 0x1402a6970
        shortened = false;
        c.running = false;
    }
    if (frames != 0 && !shortened) {
        c.holdFor(frames, c.waits.countMode != 2);
        c.running = false;
    }
}

// Case 49: D ms, B mode = -1. 0 ms marks the time (the ms clock 0x14170b1b0); else the script goes on `ms` after the mark.
void ScriptCommands::waitTime(Context& c) {
    Script& s = script();
    if (s.jumping()) return;
    const int32_t ms = c.operands().i32();
    const int32_t mode = c.operands().s8(-1);
    if (ms == 0) {
        c.waits.timeBegan = static_cast<int64_t>(engine_.clock->now());
        return;
    }
    c.waits.timeMode = mode;
    c.waits.time = ms;
    if (s.mayShorten() && (s.marks.emptyTexts == 0 || mode == 0)) return;
    Screen& screen = engine_.screen();
    if (screen.anythingPending() && (!screen.opening() || screen.takenOver())) {
        c.records.commit();
        draw(c, 0, 0, -1, -1, -1, -1, false);
    }
    c.running = false;
}

// Case 50.
void ScriptCommands::waitTextFeed(Context& c) {
    Script& s = script();
    if (s.jumping()) return;
    if (engine_.messageWin().typing()) c.repeat();
    s.setRunMode(RunMarks::kNone);
}

// Case 51: I on, I frames. The clock (+0x2588) is set so that `frames` have passed, the wait is for the time since then.
void ScriptCommands::counterWait(Context& c) {
    Script& s = script();
    const int32_t on = c.operands().i16();
    const int32_t frames = c.operands().i16();
    const double now = engine_.clock->counter();
    if (on != 0) {
        if (now - c.waits.counterBegan < static_cast<double>(frames) && !s.mayShorten() && !s.jumping()) {
            c.repeat();
            s.waiting = 1;
            return;
        }
    }
    c.waits.counterBegan = now - static_cast<double>(frames);
}

// Case 52 FFSTOP: B n. Ends skipping; 1 and more also end a jump.
void ScriptCommands::skipStop(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    MessageWin& win = engine_.messageWin();
    const int32_t n = c.operands().s8();
    const auto forget = [&] {
        m.emptyTexts = 0;
        win.forgetRead();
    };
    if (n == -2) {
        c.running = false;
        forget();
        engine_.logVoice().forgetFinishing();
        return;
    }
    if (n == -1) {
        if (m.runMode != RunMarks::kNone || m.finishText != 0) c.running = false;
        s.setRunMode(RunMarks::kNone);
        win.ranWhenBegun = false;
        m.finishText = 0;
        forget();
        engine_.logVoice().forgetFinishing();
        return;
    }
    if (n != -3 && (n < 2 || n == 3)) {
        m.skipKeyHeld = false;
        s.setRunMode(RunMarks::kNone);
        m.finishText = 0;
        m.skipping = false;
        m.fastestSkip = false;  // not in Kanon.exe, where nothing ever sets it
        m.skipAsked = false;
    }
    forget();
    bool useInput = n == 0;
    if (n >= 1) {
        if (s.jumping()) {
            if (win.quiet) {
                c.repeat();
                return;
            }
            if (s.jumping()) {
                if (rules_.skipStopMarksUnread && n == 4) s.jumpEndedAtUnread = true;
                s.jumpState = 2;
                c.repeat();
                return;
            }
        }
        useInput = n == 1 || n == 3;
    }
    if (useInput) {
        engine_.input->keys.use(engine_.input->keys.held);  // 0x14003e280(keys, -1)
        engine_.input->pointers.use(0);                     // 0x1402a6970
    }
    engine_.logVoice().forgetFinishing();
}

// Case 45: I mode, I least, I per letter, I rest (LogVoice::finish()).
void ScriptCommands::logEnd(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    Input& input = *engine_.input;
    if (!s.jumping()) {
        if (c.read(kVarReadingAhead) != 0) {
            // Only the voice is wanted: until it is over, or the player ends it.
            SoundChannel& voice = engine_.sound->voice(0);
            if (s.maySkipScene() || input.keys.isPressed(Action::GoOn) || input.keys.isPressed(Action::NextWholeMessage)) {
                voice.stop(0);
            }
            if (voice.busy()) c.repeat();
            return;
        }
        // Rewinding goes on, or a state is being put back: the line isn't ended yet.
        MessageWin& win = engine_.messageWin();
        const bool keyDue = input.keys.isHeld(Action::RewindWhileHeld) && engine_.clock->counter() - win.rewindSince >= 12.0;
        const auto swiped = [&] { return input.pointers.rewindAmount(m.swipe != 0) != 0.0f; };
        if (keyDue || m.rewindMode != 0 || win.fastRewindFor != 0.0 || swiped() || s.restoringOrLoaded() || m.emptyTexts != 0) {
            if (rules_.lineEndUsesRewindInput && !s.mayGoBack()) {
                if (swiped()) input.pointers.use(0);
                if (win.fastRewindFor != 0.0) {
                    input.keys.use(input.keys.of(Action::FastestRewindWhileHeld));  // CARTAGRA.exe 0x1400486d0(keys, 10), (keys, 11)
                    input.keys.use(input.keys.of(Action::FastestRewindSwitch));
                }
            }
            m.emptyTexts = 0;
            c.repeat();
            return;
        }
    }
    const int32_t mode = c.operands().i16();
    const int32_t least = c.operands().i16();
    const int32_t perLetter = c.operands().i16();
    const int32_t rest = c.operands().i16();
    engine_.logVoice().finish(mode, least, perLetter, rest);
}

// ---- 124: tasks -----------------------------------------------------------------------------------------------------------

// Case 124 TASK: the task's number, then whatever the task reads itself (its slot 78, FiberTask's scriptCommand()).
void ScriptCommands::task(Context& c) {
    Script& s = script();
    Task* task = s.askedTask(c);
    if (task == nullptr) return;
    const bool firstOfOnce = task->commandOnlyOnce;
    bool again = false;
    if (task->commandOnlyOnce && (task->numbersSet || s.restoringOrLoaded())) {
        // The task has had its command: the script waits here until the task lets it go on.
        if (!task->scriptMayGoOn()) {
            c.repeat();
            return;
        }
        // +0xe04 |= 2: it stays set. (The exe keeps two bits in the byte; nothing asks for them apart.)
        task->numbersSet = true;
        if (!task->overMessages && !task->tookInputInState) {
            if (!(rules_.startsWaitedTaskAgain && task->waitedStart)) return;
            again = true;
        }
    }
    if (!task->commandOnlyOnce || !(task->numbersSet || s.restoringOrLoaded()) || again) {
        TaskList& tasks = *engine_.tasks;
        FiberTask* const before = tasks.current();
        tasks.setCurrent(task);
        const auto open = [&] { return (!s.jumping() && task->startedWithParents()) || task->startedInScript; };
        const bool wasOpen = open();
        if (firstOfOnce) {
            task->inFirstCommand = true;
            task->scriptCommand(c);
            task->inFirstCommand = false;
        } else {
            task->scriptCommand(c);
        }
        if (!wasOpen && open()) task->shownBeforeLoad = true;  // +0xc54
        tasks.setCurrent(before);
        if (!task->overMessages) return;
    }
    // The block of messages goes on over this task: the script stops as at a message.
    c.notAtEnd = false;
}

// ---- 130: the characters' volumes -----------------------------------------------------------------------------------------

// Case 130 CHAR_VOLUME: I set. The player's volumes go back into their set, and those of the new set become the ones in use.
void ScriptCommands::charVolume(Context& c) {
    Script& s = script();
    const int32_t set = c.operands().i16();
    if (c.volumeSet == set) return;
    const auto row = [](std::vector<std::vector<int8_t>>& sets, int32_t i) -> std::vector<int8_t>& {
        if (i < 0 || static_cast<size_t>(i) >= sets.size()) fail("Luca System: CHAR_VOLUME names a set the game has not");
        return sets[static_cast<size_t>(i)];
    };
    const int characters = engine_.style->voiceVolumes;  // cDefine +0x458, 0x1416405a8
    const auto count = [&](const std::vector<int8_t>& r) { return std::min(static_cast<int>(r.size()), characters); };
    if (s.playerQuarterDb.size() < static_cast<size_t>(characters)) s.playerQuarterDb.resize(static_cast<size_t>(characters));
    if (s.gameQuarterDb.size() < static_cast<size_t>(characters)) s.gameQuarterDb.resize(static_cast<size_t>(characters));
    std::vector<int8_t>& old = row(s.playerVolumeSets, c.volumeSet);
    for (int i = 0; i < count(old); ++i) old[static_cast<size_t>(i)] = static_cast<int8_t>(s.playerQuarterDb[static_cast<size_t>(i)]);
    const std::vector<int8_t>& game = row(s.gameVolumeSets, set);
    const std::vector<int8_t>& player = row(s.playerVolumeSets, set);
    for (int i = 0; i < count(game); ++i) {
        s.gameQuarterDb[static_cast<size_t>(i)] = game[static_cast<size_t>(i)];
        // The exe reads the player's row without looking at its length; both rows are as long (params.hpp).
        if (static_cast<size_t>(i) < player.size()) s.playerQuarterDb[static_cast<size_t>(i)] = player[static_cast<size_t>(i)];
    }
    c.volumeSet = set;
}

// ---- 120 to 123: flags ----------------------------------------------------------------------------------------------------

// Case 120: I picture, B on = 1. Variable 30022 keeps the next one from counting.
void ScriptCommands::setCgFlag(Context& c) {
    const int32_t picture = c.operands().i16();
    const int32_t on = c.operands().s8(1);
    if (c.read(kVarPictureNotSeen) == 0) {
        // 0x14015a810: the picture's CG number (value 2 of its file), from 1 on.
        const int cg = static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, picture));
        engine_.systemData().setPictureSeen(cg, on != 0);
    }
    c.write(kVarPictureNotSeen, 0);
}

// Case 121: empty in all four exes; no script of the six games has an EX.
void ScriptCommands::ex(Context& /*c*/) {}

// Case 122: I number; slot 7 of cTrophy.
void ScriptCommands::trophy(Context& c) { engine_.trophy().startWithMode(c.operands().i16()); }

// Case 123: D music, B on = 1.
void ScriptCommands::setMusicFlag(Context& c) {
    const int32_t music = c.operands().i32();
    const int32_t on = c.operands().s8(1);
    // 0x14015aa20: counted from the first music file (0x140f5b3c4, the first id of the kind), from 1 on.
    engine_.systemData().setMusicHeard(music - kFirstMusic, on != 0);
}

// Cases 131 and 132 are empty in Kanon.exe; see the rules for the others.
// ---- 107 to 118, 127, 129: sounds. ScriptSounds has what they do (sound.md 6); here are their operands, what they ask the
// script about this moment, and the looks ahead. ------------------------------------------------------------------------

namespace {

// The commands behind the one that runs, for ScriptSounds: 0x14003de70(copy, context, 1), then 0x1401816c0 and 0x14018b810 on
// the copy, as the cases 107, 113, 114 and 118 have it.
class AheadOf final : public SoundLookAhead {
public:
    explicit AheadOf(const Context& from) : from_(from), copy_(Context::light(from)) {}

    void restart() override { copy_.copyLight(from_); }

    SoundAhead next() override {
        SoundAhead a;
        if (!copy_.notAtEnd) {
            a.kind = SoundAhead::Kind::Stopped;
            return a;
        }
        const int command = copy_.fetch();
        if (copy_.runOwn()) {
            a.kind = SoundAhead::Kind::Flow;
            return a;
        }
        OperandReader& in = copy_.operands();
        if (command == op(Op::SE)) {
            a.kind = SoundAhead::Kind::Effect;
            a.channel = in.s8();
            a.id = in.i32();
            a.mode = in.s8();
        } else if (command == op(Op::FFSTOP)) {
            a.kind = SoundAhead::Kind::EndOfSkip;
        } else if (command == op(Op::SE_STOP)) {
            a.kind = SoundAhead::Kind::StopEffect;
        } else if (command == op(Op::VOLUME)) {
            a.kind = SoundAhead::Kind::Volume;
            a.target = in.s8();
            a.channel = in.s8();
            a.volume = in.half();
            a.frames = in.i16();
        } else if (isAnyOf(command, {Op::MESSAGE, Op::WAIT, Op::DRAW, Op::WIPE})) {
            a.kind = SoundAhead::Kind::Shows;
        } else if (command >= op(Op::INIT) && command <= op(Op::TASK)) {
            a.kind = SoundAhead::Kind::Other;
        } else {
            a.kind = SoundAhead::Kind::End;
        }
        return a;
    }

private:
    const Context& from_;
    Context copy_;
};

}  // namespace

// What the sound commands ask besides the sounds: 0x140095c50, 0x140095c60, 0x140094f70, 0x140095210, 0x1400953d0,
// 0x140095b00, 0x1401fbbb0 with action 1 and a tap, 0x140593b34 with the swipe above 0.2, 0x140bf6818.
void ScriptCommands::prepareSounds(Context& /*c*/) {
    Script& s = script();
    Input& input = *engine_.input;
    SoundMoment& now = engine_.scriptSounds().moment;
    now.fast = s.jumping();
    now.quiet = s.runsQuietly();
    now.skipA = s.mayShorten();
    // The same once the command has said that it waits (0x1414dffe8 = 1).
    const int32_t waiting = s.waiting;
    s.waiting = 1;
    now.skipWait = s.mayShorten();
    s.waiting = waiting;
    now.skipB = s.maySkipScene();
    now.skipC = s.maySkipCommands();
    now.hardSkip = s.hurries();
    now.confirm = s.hasFocus() && (input.keys.isPressed(Action::GoOn) || input.pointers.tapped(0));
    now.swipe = s.marks.swipe != 0 && s.marks.skipSwipe > 0.2f;
    now.runMode = s.marks.runMode != RunMarks::kNone;
}

void ScriptCommands::sound(Context& c) {
    Script& s = script();
    ScriptSounds& sounds = engine_.scriptSounds();
    OperandReader& in = c.operands();
    prepareSounds(c);
    sounds.waiting = false;
    AheadOf ahead(c);
    SoundNext next = SoundNext::GoOn;
    // BGM_WAIT_FADE and SE_WAIT_FADE set the script's mark and clear it again; the others only set it.
    bool clearsMark = false;
    switch (static_cast<Op>(c.command())) {
        case Op::BGM: {  // 107: D id, I frames; without an id B for good; else B mode = 2, H volume = 1, B cross, I delay
            ScriptSounds::Bgm bgm;
            bgm.id = in.i32();
            bgm.frames = in.i16();
            if (bgm.id == 0) {
                bgm.forGood = in.s8() != 0;
            } else {
                bgm.mode = in.s8(2);
                bgm.volume = in.half(1.0f);
                bgm.cross = in.s8() != 0;
                bgm.delay = in.i16();
            }
            // An id below 0 names a variable; a jump keeps the id as it stands.
            if (!sounds.moment.fast && bgm.id < 0) bgm.id = c.read(-bgm.id);
            bgm.unmarked = c.read(kVarMusicNotHeard) != 0;
            next = sounds.bgm(bgm, ahead);
            // Left as it is by the wait for the old music's fade (0x14018ed97 is reached before it).
            if (next != SoundNext::Again) c.write(kVarMusicNotHeard, 0);
            break;
        }
        case Op::BGM_WAIT_START: next = sounds.bgmWaitStart(); break;  // 108
        case Op::BGM_WAIT_FADE:  // 109
            next = sounds.bgmWaitFade();
            clearsMark = !sounds.moment.fast;
            break;
        case Op::BGM_ASYNC_FADE_STOP: next = sounds.bgmEndFade(); break;  // 112
        case Op::SE: {  // 113: B channel = -1, D id, then by what they are
            ScriptSounds::Se se;
            se.channel = in.s8(-1);
            se.id = in.i32();
            const bool one = se.channel >= 0 && se.channel < SoundPlayer::kEffects;
            if (se.id == 0) {
                // A stop: I frames, B for good, B hard; I delay for a single channel (and for all in the exes that have it).
                se.frames = in.i16();
                se.forGood = in.s8() != 0;
                se.hard = in.s8() != 0;
                if (one || c.machine().dialect().stopAllDelay) se.delay = in.i16();
            } else if (one || (se.channel < 0 && se.id > 0)) {
                // B mode, H volume = -1, B pan, I fade in, H gain, I start, I delay, I end
                se.mode = in.s8();
                se.volume = in.half(-1.0f);
                se.pan = in.s8();
                se.fadeIn = in.i16();
                se.gain = in.half();
                in.i16();  // "start": handed to the channel as its start argument; ScriptSounds has no place for it
                se.delay = in.i16();
                se.end = in.i16();
            }
            next = sounds.se(se, ahead);
            break;
        }
        case Op::SE_STOP: {  // 114: I which = -1, I frames
            const int32_t which = in.i16(-1);
            const int32_t frames = in.i16();
            next = sounds.seStop(which, frames, ahead);
            break;
        }
        case Op::SE_WAIT: {  // 115: B channel, D id = -1
            const int32_t channel = in.s8();
            const int32_t id = in.i32(-1);
            next = sounds.seWait(channel, id);
            break;
        }
        case Op::SE_WAIT_COUNT:  // 116: B channel, I frames: the frame function waits (ScriptWaits)
            if (!sounds.moment.quiet) {
                c.waits.effectChannel = in.s8();
                c.waits.effectFrames = static_cast<double>(in.i16());
                if (!sounds.moment.skipA) next = SoundNext::Yield;
            }
            break;
        case Op::SE_WAIT_FADE:  // 117: B channel
            next = sounds.seWaitFade(in.s8());
            clearsMark = !sounds.moment.fast;
            break;
        case Op::VOLUME: {  // 118: B target, B channel, H volume, U frames, U delay
            const int32_t target = in.s8();
            const int32_t channel = in.s8();
            const float volume = in.half();
            const int32_t frames = in.u16();
            const int32_t delay = in.u16();
            next = sounds.volume(target, channel, volume, frames, delay, ahead);
            break;
        }
        case Op::VIB_PLAY: {  // 127: F strength, I frames, I (not used), I loops, I pause, (I delay)
            if (sounds.moment.quiet) break;
            const float strength = in.f32();
            const int32_t frames = in.i16();
            in.i16();
            const int32_t loops = in.i16();
            const int32_t pause = in.i16();
            // CARTAGRA.exe has one more: the frames before it starts (0x1402e9db0).
            const int32_t delay = c.machine().dialect().vibrationMore ? in.i16() : 0;
            if (strength != 0.0f && !sounds.moment.skipB) {
                padRumble(strength, frames, loops, pause, delay);
                break;
            }
            padRumbleStop();
            sounds.vibrationStop();
            break;
        }
        case Op::VIB_STOP:  // 129
            if (sounds.moment.quiet) break;
            padRumbleStop();
            sounds.vibrationStop();
            break;
        default: break;
    }
    if (clearsMark) {
        s.waiting = sounds.waiting ? 1 : 0;
    } else if (sounds.waiting) {
        s.waiting = 1;
    }
    if (next == SoundNext::Again) {
        c.repeat();
    } else if (next == SoundNext::Yield) {
        c.running = false;
    }
}

// The pad's vibration: 0x140286cb0(0x141074300, strength, frames, -, 1.0, -, loops, pause, 0, 0) and 0x140286dc0
// (CARTAGRA.exe 0x1402e9db0, 0x1402e9ea0; framework.md "Pad vibration").
// TODO(pad rumble): the record 0x141074300 and its step in the main loop are not ported yet (wanted.md: PadRumble). Until
// then VIB_PLAY and VIB_STOP only end the sounds that belong to a rumble.
void ScriptCommands::padRumble(float /*strength*/, int /*frames*/, int /*loops*/, int /*pause*/, int /*delay*/) {}
void ScriptCommands::padRumbleStop() {}

// ---- TODO: not ported yet. These members of ScriptCommands are declared in script.hpp for this file and have no body, so
// that nothing links before they are written (addresses Kanon.exe / CARTAGRA.exe; tasks-commands-flow.md has what was read):
//   message()             case 36, MESSAGE; read up to the voice's file, see the notes
//   select()              case 40, SELECT
//   closeWindow()         case 41, CLOSE_WINDOW
//   logBegin()            case 43, LOG_BEGIN
//   movie()               case 119, MOVIE: 0x1402d2230 / 0x1403354d0, hands a Movie::Command to Movie::play()
//   sceneReplayEnd()      case 131: empty in Kanon.exe; CARTAGRA.exe, LUNARiA.exe and AIR.exe have code
//   saveThumbnail()       case 132: the same
//   prefetchTexture()     case 133, TEXTURE_PREFETCH
//   closePreloadedFile()  case 134, CLOSE_PRELOAD_FILE
//   CLEAR_UNDO_INFO (135), BACKJUMP_LOG_RESTORE_POINT (136) of CARTAGRA.exe and SummerPocketsRB.exe: no case in command()
//   ownCommand()          0x1402f8800 / 0x14035bcd0 (LUNARiA.exe 0x1402e4b40, AIR.exe 0x1402f7520 with HAIKEI_SET; LOOPERS.exe's
//                         COUNTER_SET, OWN_COUNTER_WAIT, SCRIPTLINE, LOG_PAUSE)
//   jumpPoint(), atEnd(), scriptForTask(): 0x14018b810 / 0x1401ec030, cases 24, 25, 28, and the start of 0x14018de40
//   print(), dialog(), log(), textLeft() 0x140189ec0, scriptBegins(), readFlagsReset(), runningThrough() 0x140095c60
//   gameValue(), setGameValue() 0x1402f4090 / 0x140357a70, taskValuesReset(), call(), taskValue() (CARTAGRA.exe 0x1402031f0)

}  // namespace nyan::luca
