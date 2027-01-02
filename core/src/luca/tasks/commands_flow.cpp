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
#include <memory>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/rumble.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/litbus_battle_games.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/trophy.hpp"

namespace nyan::luca {

namespace {

constexpr int op(Op o) { return static_cast<int>(o); }

// The first id of the music files: the kind's own (Kanon.exe 0x140f5b3c4, set up in 0x140085a50).
constexpr int kFirstMusic = 100000;
constexpr EngineVar kVarAsksChoice{26041};       // CARTAGRA.exe: the next choice is asked even while an ending is replayed
constexpr EngineVar kVarWindowStaysOpen{26036};
constexpr EngineVar kVarOpenFrames{30013};  // the window opens in so many frames less one; 0 = as usual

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

ScriptCommands::ScriptCommands(Engine& engine)
    : games(engine.game == LucaGame::LittleBusters ? std::make_unique<LitbusBattleGames>(engine) : std::make_unique<LittleBustersGames>()),
      engine_(engine), rules_(scriptRulesFor(engine.game)) {}
ScriptCommands::~ScriptCommands() = default;

Script& ScriptCommands::script() const { return engine_.script(); }

// The second half of 0x14018de40 / 0x1401ee3f0: what ScriptVm::run() has no code for. (Its first half, the END inside a
// jump, is atEnd().)
void ScriptCommands::command(ScriptVm& vm) {
    Context* context = vm.asContext();
    if (context == nullptr) return;  // the context for the engine's tables runs only the machine's own commands
    Context& c = *context;
    if (rules_.early) return earlyCommand(c);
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
        case Op::CLEAR_UNDO_INFO: clearUndoInfo(c); break;
        case Op::COUNTER_SET: ownCounterSet(c); break;
        case Op::OWN_COUNTER_WAIT: ownCounterWait(c); break;
        // BGM_PUSH (110), BGM_POP (111) and VIB_FILE (128) have an empty case in all four exes. Numbers the switch has no
        // case for (BACKJUMP_LOG_RESTORE_POINT, MANPU, SCENARIO, ...) do nothing, either.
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

// ---- 36: MESSAGE ----------------------------------------------------------------------------------------------------------

namespace {

// A text of the window is being typed: any language's lines run and don't wait at the end of a page (0x14024a9a0 and not
// 0x14024a8a0 on each of the three at MessageWin +0x41fc0). Unlike MessageWin::typing(), which counts a waiting page, too.
bool linesRun(const MessageWin& win) {
    return std::any_of(win.reveals.begin(), win.reveals.end(), [](const TextReveal& r) { return r.running() && !r.waiting(); });
}

// The texts of a block behind `index` are gone, their numbers 0.
void forgetTextsBehind(ShownBlock& shown, int index) {
    for (int i = index + 1; i < ShownBlock::kTexts; ++i) shown.texts[static_cast<size_t>(i)] = {};
}
void forgetNumbersBehind(ShownBlock& shown, int index) {
    for (int i = index + 1; i < ShownBlock::kTexts; ++i) shown.numbers[static_cast<size_t>(i)] = 0;
}

// The line breaks a text begins with are taken off, LFs and CRs in any order: 0x140192560 to 0x1401926c2.
void dropLineBreaks(std::u16string& text) {
    size_t at = 0;
    while (at < text.size() && (text[at] == u'\n' || text[at] == u'\r')) ++at;
    text.erase(0, at);
}

}  // namespace

// Case 36: U voice, S per language, M the marks, D the makers' line. The script stops (running and notAtEnd off) until the
// window's task lets it go on. CARTAGRA.exe 0x1401ee3f0, LUNARiA.exe 0x140189c80, AIR.exe 0x14018f3b0, their cases 36.
void ScriptCommands::message(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    MessageWin& win = engine_.messageWin();
    Screen& screen = engine_.screen();
    SoundChannel& channel = engine_.sound->voice(0);

    int32_t voice = c.operands().u16();
    if (c.read(kVarWindowStaysClosed) == 2) c.write(kVarWindowStaysClosed, 1);
    if (!s.jumping()) {
        if (!screen.opening()) {
            c.records.commit();  // 0x140198d70
            draw(c, 0, 0, -1, -1, -1, -1, false);
        } else {
            if (!s.restoringOrLoaded()) {
                // Whoever waits for a new picture is told now (0x1414ccf50).
                std::vector<std::function<void()>> calls;
                calls.swap(screen.opened);
                for (auto& call : calls) call();
            }
            if (!screen.list().pictureAsked()) draw(c, 0, 0, -1, -1, -1, -1, false);  // 0x14013a9a0(0x1414c9a98)
        }
        if (c.shown.index != 0) win.takeFaces();
        // One voice after the other inside a block: the next message waits until the last voice is over, and a while longer.
        int32_t gap = static_cast<int16_t>(c.read(kVarVoiceLeast));
        if (gap == -1) gap = engine_.style->voiceGap;
        const bool unread = engine_.options->skipAll == 0 &&
                            !c.machine().readFlags.isRead(s.mainContext.scriptNumber(), c.textNumber);
        bool waits = voice != 0 && (channel.busy() || static_cast<float>(channel.sinceEnd()) < static_cast<float>(gap)) &&
                     (unread || !s.maySkipScene() || m.runMode == RunMarks::kFinish) && !s.restoringOrLoaded() && c.marks.cont &&
                     c.shown.index != 0 && m.runMode != RunMarks::kUntilMessage;
        if (Keys& keys = engine_.input->keys; waits && rules_.nextWholeEndsVoiceWait && keys.isPressed(Action::NextWholeMessage)) {
            s.setRunMode(RunMarks::kNextWhole);
            keys.use(keys.of(Action::NextWholeMessage));  // 0x14003d3c0
            waits = false;
        }
        if (waits) {
            if (rules_.nextWholeEndsVoiceWait) {
                s.setRunMode(RunMarks::kNone);
                if (s.mayShorten()) engine_.scriptSounds().stopVoices(8);
            } else if (m.finishText == 0 && linesRun(win)) {
                if (m.runMode == RunMarks::kNextWhole) s.setRunMode(RunMarks::kNone);
            } else {
                if (!engine_.input->keys.isPressed(Action::NextWholeMessage)) s.setRunMode(RunMarks::kNone);
                if (s.mayShorten() && !win.ranWhenBegun) engine_.scriptSounds().stopVoices(8);
            }
            if (rules_.voiceWaitRunsToNextWait && m.runMode != RunMarks::kNone) s.setRunMode(RunMarks::kToNextWait);
            s.waiting = 1;
            c.repeat();
            return;
        }
        if (channel.busy() && s.maySkipScene() && engine_.options->keepVoice != 0 && m.runMode != RunMarks::kFinish) {
            engine_.scriptSounds().stopVoices(8);
        }
    }

    ShownText text = c.readTexts();
    const MessageMarks before = c.marks;
    c.marks = c.operands().messageMarks();
    if (c.marks.wait) c.blockWaited = true;
    // Whatever the script gave, also when that was 0.
    const uint16_t base = static_cast<uint16_t>(c.read(kVarVoiceBase));
    if (base != 0) voice = base + c.read(kVarVoiceOffset);
    c.windowOnShow = true;

    if (s.jumping()) {
        messageInJump(c, text, voice);
    } else {
        c.makersLine = c.operands().i32();
        int32_t sounding = 0;
        if (!messageMayBegin(c, text, voice, sounding)) {
            c.repeat();
            return;
        }
        messageBegins(c, text, before, voice, sounding);
        // 0x1401929b6: what every message does at its end.
        c.textPending = false;
        c.drawnSinceText = false;
        if (c.olderText >= 0) {
            c.machine().readFlags.mark(s.mainContext.scriptNumber(), c.olderText);
            s.mainContext.olderText = -1;
        }
        if (rules_.blockEndResetsVoiceGap && c.marks.finish) c.write(kVarVoiceLeast, -1);
    }
    c.textNumber = -1;
}

// MESSAGE, 0x140191961 to 0x14019201e: the window, the faces and the voice's file are ready for the text. False: again in the
// next frame. voice: 0 when it is left out; sounding: the one to start with the text, also when that is an earlier one that a
// restored state repeats.
bool ScriptCommands::messageMayBegin(Context& c, const ShownText& text, int32_t& voice, int32_t& sounding) {
    Script& s = script();
    RunMarks& m = s.marks;
    MessageWin& win = engine_.messageWin();
    Screen& screen = engine_.screen();
    const auto signOff = [&] { fadeWaitingSign(engine_.app().waitingSign(), engine_.motionRules); };  // 0x140095ce0

    if (!c.machine().readFlags.isRead(s.mainContext.scriptNumber(), c.textNumber)) win.quiet = false;

    // The face a restored state had.
    const int faces = screen.facesGroup();
    const PictureRecord& face = c.records.picture(faces, 0);
    if (face.picture != 0 && s.restoringOrLoaded()) {
        const int picture = face.picture;
        if (!Image::filesReady(engine_, picture)) {
            signOff();
            Image::askForFiles(engine_, picture);
            return false;
        }
        Image& image = screen.picture(faces, 0);
        if (image.asked.picture == 0) {
            if (image.picture != 0) {
                updatePicture(c, faces, 0, picture, face.layer, 0, kNotGiven, kNotGiven, 0, false);
            } else {
                loadPicture(c, faces, 0, picture, face.layer, 0, 0.0f, 0.0f, 0, false);
            }
        }
        if (image.asked.init) image.apply();  // 0x14010d430
    }

    // The window stands still.
    Fader<int>& fade = win.window.alpha;
    fade.look(engine_.motion, engine_.motionRules);
    if (fade.busy() && s.restoringOrLoaded()) {
        fade.finish();
    } else if ((win.startedWithParents() && win.usesPhases && win.phase() == Task::Phase::Close) || fade.busy() ||
               (win.startedWithParents() && win.window.fadesOut() && !s.mayShorten())) {  // 0x1401ad880, 0x140138e70
        return false;
    }
    // The last text is still typed, and this one is not the empty end of its block.
    const Image& window = win.window;
    const bool windowSeen = window.stateNow() != -1 && window.visible &&
                            (window.alpha.state != Fader<int>::Rising || window.alpha.delay == 0.0f);  // 0x140032170
    const std::u16string& shown = text.text[static_cast<size_t>(engine_.language)];
    if (win.startedWithParents() && windowSeen && linesRun(win) && !s.restoringOrLoaded() &&
        (!shown.empty() || !c.marks.cont || c.marks.wait || c.marks.finish)) {
        return false;
    }
    if (c.shown.index == 0 && m.runMode == RunMarks::kUntilMessage) s.setRunMode(RunMarks::kNone);

    const bool hurries = s.hurries();
    sounding = voice;
    if (voice == 0 && (s.restoringOrLoaded() || s.jumpJustEnded)) sounding = c.voice;
    if (sounding != 0) {
        SoundPlayer& player = *engine_.sound;
        SoundChannel& channel = player.voice(0);
        bool anyBusy = false;
        for (int i = 0; i < SoundPlayer::kVoices; ++i) anyBusy |= player.voice(i).busy();
        if (channel.holds(sounding)) {  // 0x140154e90 knows the archive of its number
            if (!hurries) {
                if (!channel.load(sounding)) {
                    signOff();
                    // [0x141640624]: the old text goes meanwhile, unless it is this one.
                    if (engine_.style->closeStopsLook && win.blockTexts[0].text[0] != c.shown.texts[0].text[0]) win.textsOff();
                    return false;
                }
            } else {
                // The exe also lets go of the file or of the request for it (0x1400cd6e0, 0x1400cf430): the Loader's business.
                if (c.voice == 0) {
                    c.voice = voice;
                    c.voiceLine = c.line;
                }
                voice = 0;
            }
            if (engine_.options->keepVoice != 0 && anyBusy) engine_.scriptSounds().stopVoices(8);
        }
        if (channel.askedFor()) {  // 0x140157fe0
            signOff();
            win.textsOff();
            return false;
        }
    }
    // The voices of the next messages. (CARTAGRA.exe, LUNARiA.exe and AIR.exe also go on for the first 250 ms of the fastest
    // rewinding; SkipCurve::quickerFor.)
    if (!hurries && !engine_.input->keys.isHeld(Action::RewindWhileHeld) &&
        engine_.input->pointers.rewindAmount(m.swipe != 0) == 0.0f &&
        win.fastRewindFor < static_cast<double>(skipCurveFor(engine_.game).quickerFor)) {
        s.askForVoices(c);
    }
    return true;
}

// MESSAGE, 0x14019201e to 0x1401929b6: the text becomes the block's next one and is handed to the window.
void ScriptCommands::messageBegins(Context& c, ShownText& text, const MessageMarks& before, int32_t voice, int32_t sounding) {
    Script& s = script();
    RunMarks& m = s.marks;
    MessageWin& win = engine_.messageWin();
    ShownBlock& shown = c.shown;
    const auto place = [&] { return static_cast<size_t>(shown.index); };
    const auto goesOn = [&] { c.running = c.notAtEnd = true; };
    // A restored state may already hold this text: then the block stays as it is.
    const auto isNew = [&] {
        return !s.restoringOrLoaded() || shown.index < 1 || shown.numbers[place() - 1] != c.textNumber || !c.marks.cont;
    };

    shown.what = ShownBlock::kMessage;
    if (isNew()) {
        shown.texts[place()] = text;
        shown.numbers[place()] = c.textNumber;
        forgetNumbersBehind(shown, shown.index);
    } else if (rules_.repeatedTextEmptiesPlace) {
        for (std::u16string& t : shown.texts[place()].text) t.clear();
    }
    c.running = c.notAtEnd = false;
    // (The exe would set emptyTexts to 0 here for a text that is empty and begins with a U+3000: none does, 0x1401920bf.)
    if (voice != 0) {
        c.voice = voice;
        c.voiceLine = c.line;
    }
    m.goOnAnswer = 0;
    if (win.voice == 0 && !m.skipsAll) win.voice = sounding;
    win.marks = c.marks;

    if (c.read(kVarWholeBlockAtOnce) != 0 && shown.index == 0 && !c.marks.finish) {
        // The block's other texts are put behind this one, up to the one that ends it. (An exe slip: the place starts again at
        // the first with every message, and counts up once per language.)
        Walk walk(c);
        for (;;) {
            const int next = walk.next();
            if (next == Walk::kStopped) break;
            if (next != op(Op::MESSAGE)) continue;
            walk.copy.operands().u16();
            const ShownText other = walk.copy.readTexts();
            const int languages = std::min<int>(c.machine().dialect().languages, static_cast<int>(other.text.size()));
            for (int i = 0; i < languages; ++i) {
                // (The exe has no bound here: text places behind the 16th are not a block's any more.)
                if (ShownBlock::kTexts <= shown.index + 1 + i) break;
                ShownText& into = shown.texts[static_cast<size_t>(shown.index + 1 + i)];
                into.text[static_cast<size_t>(i)] = other.text[static_cast<size_t>(i)];
                if (i == 0) into.offset = other.offset, into.script = other.script;
            }
            if (walk.copy.operands().messageMarks().finish) break;
        }
    }

    // An empty message that ends a block whose texts have been read: nothing is shown.
    if (c.marks.finish && !before.finish && !before.wait && !win.textOnShow && text.text[0].empty()) {
        for (int i = 0; i <= shown.index; ++i) {
            c.machine().readFlags.mark(s.mainContext.scriptNumber(), shown.numbers[static_cast<size_t>(i)]);
        }
        c.marks.undo = false;
        s.pushHistory();
        goesOn();
        c.endBlock();
        return;
    }

    const bool onlyVoiced = c.read(kVarReadingAhead) != 0;
    if (onlyVoiced && c.read(kVarNotOnlyVoiced) == 0 && c.voice == 0 && c.marks.wait) {
        if (shown.index == 0) {
            // Only voiced lines are wanted, and this one has no voice.
            goesOn();
            s.setRunMode(RunMarks::kNextWhole);
            m.finishText = 0;
            shown.index = 0;
            c.emptyTexts();
            shown.numbers.fill(0);
            if (preparesState(c) && c.read(kVarNoHistory) == 0) s.prepareState();
            c.blockWaited = false;
            return;
        }
    } else if (shown.index == 0) {
        win.index = 0;
    }
    // Only CARTAGRA.exe has the field; nothing reads it elsewhere.
    if (!s.restoringOrLoaded()) shown.jumpedTo = -1;
    if (rules_.onlyVoicedEndBlocks && onlyVoiced && c.voice != 0) {
        if (c.marks.wait) {
            s.setRunMode(RunMarks::kNone);
            win.marks.finish = true;
        }
        if (shown.index == 0) {
            for (std::u16string& t : text.text) dropLineBreaks(t);
        }
    }
    win.show(text.text);

    // A message that goes into the log with the line behind it doesn't stop the script.
    bool log = c.marks.log;
    if (!log) {
        Walk walk(c);
        if (walk.next() == op(Op::MESSAGE)) {
            walk.copy.operands().u16();
            walk.copy.readTexts();
            log = walk.copy.operands().messageMarks().log;
        }
    }
    if (log) {
        goesOn();
        // (The exe has no bound here: a 17th text would be written behind its 16 places.)
        shown.index = std::min(shown.index + 1, ShownBlock::kTexts - 1);
    }
    if (!c.running && preparesState(c) && (c.read(kVarNoHistory) == 0 || !c.marks.wait)) s.prepareState();
    ShownBlock& saved = s.toSave.shown;
    if (isNew()) {
        if (rules_.preparedIndexFollows && c.undoPending != 0) saved.index = shown.index;
        saved.texts[place()] = text;
        forgetTextsBehind(saved, shown.index);
        saved.numbers[place()] = shown.numbers[place()];
    }
    forgetNumbersBehind(saved, shown.index);
}

// The state to save is made (again): 0x1414db44d; CARTAGRA.exe 0x141658bb5 with 0x1417c18c3.
bool ScriptCommands::preparesState(const Context& c) const {
    return !script().stateReady || (rules_.preparesStateAgain && !engine_.style->closeKeepsState && c.marks.wait);
}

// MESSAGE while a jump runs, from 0x1401913cf on: the text is only written down, and counts as read.
void ScriptCommands::messageInJump(Context& c, const ShownText& text, int32_t voice) {
    Script& s = script();
    ShownBlock& shown = c.shown;
    const auto place = [&] { return static_cast<size_t>(shown.index); };
    c.records.commit();  // 0x140198d70
    shown.what = ShownBlock::kMessage;
    shown.texts[place()] = text;
    forgetTextsBehind(shown, shown.index);
    shown.numbers[place()] = c.textNumber;
    forgetNumbersBehind(shown, shown.index);
    if (voice != 0) {
        c.voice = voice;
        c.voiceLine = c.line;
    }
    bool nextLogs = false;
    if (c.marks.cont) {
        // The next command is read with this very context, and only its place put back: its line and its text's number stay
        // (CARTAGRA.exe puts the number back, too), and the text of this message counts as read now.
        const int32_t position = c.position, next = c.next, number = c.textNumber;
        if (c.fetch() == op(Op::MESSAGE)) {
            c.operands().u16();
            c.readTexts();
            nextLogs = c.operands().messageMarks().log;
        }
        c.position = position;
        c.next = next;
        if (rules_.jumpKeepsTextNumber) c.textNumber = number;
    }
    const bool noHistory = c.read(kVarNoHistory) != 0;
    const bool wait = c.marks.wait;
    if (preparesState(c) && (!rules_.preparesOnlyWhenStopped || !c.running) && (!noHistory || !wait) && !c.marks.log && !nextLogs) {
        s.prepareState();
    }
    ShownBlock& saved = s.toSave.shown;
    if (rules_.preparedIndexFollows && c.undoPending != 0) saved.index = shown.index;
    saved.texts[place()] = text;
    forgetTextsBehind(saved, shown.index);
    saved.numbers[place()] = c.textNumber;
    forgetNumbersBehind(saved, shown.index);

    if (c.marks.finish) {
        if (wait || s.stateReady) {
            s.pushHistory();
        } else if (c.undoPending != 0) {
            s.pushUndo();
        }
        c.endBlock();
        c.voice = 0;
    } else if (!c.marks.cont || wait) {
        if (wait) {
            if (noHistory) {
                s.pushHistory();
            } else if (!engine_.style->closeKeepsState) {
                s.dropPreparedState();
            }
        }
        shown.index = std::min(shown.index + 1, ShownBlock::kTexts - 1);
        shown.windowFrom = shown.index;
        if (noHistory) c.voice = 0;
    } else {
        shown.index = std::min(shown.index + 1, ShownBlock::kTexts - 1);
        if (!c.marks.log && s.stateReady && !s.mainContext.blockWaited) saved.index = s.mainContext.shown.windowFrom + 1;
    }
    s.mainContext.leaveText();  // 0x140189ec0
    ++s.jumpTexts;
    c.write(kVarTypingSpeed, rules_.typingSpeedAfterJump);
    c.write(kVarOpenFrames, 0);
    for (int i = 0; i < engine_.screen().perGroup(); ++i) {
        PictureRecord& face = c.records.picture(engine_.screen().facesGroup(), i);
        if (face.picture != 0) s.resetRecord(face);  // 0x140181510
    }
    shown.jumpedTo = shown.index;  // CARTAGRA.exe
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

// ---- 40, 41: SELECT, CLOSE_WINDOW -----------------------------------------------------------------------------------------

// Case 40: I the variable for the answer, I the choice's number, I its id, U the text number of its first item, S per language,
// I (SelectWin::operand), I the number of items. CARTAGRA.exe in 0x1401ee3f0 at 0x1401f4600, read whole.
void ScriptCommands::select(Context& c) {
    Script& s = script();
    MessageWin& win = engine_.messageWin();
    SelectWin& window = engine_.selectWin();
    SystemData& data = engine_.systemData();
    const bool closesWindow = engine_.style->choiceClosesWindow;
    if (s.jumping()) {
        // A choice always ends a jump.
        if (closesWindow) {
            win.close(1, false);
            win.choiceNext = true;
        }
        s.jumpState = 2;
        c.repeat();
        return;
    }
    if (s.restoringOrLoaded() && !closesWindow && c.windowOnShow) {
        // The block before the choice goes back into the window.
        Context before = Context::light(c);
        const int entry = s.historyCount() - 2;
        if (entry >= 0 && s.readHistoryEntry(before, entry)) {
            for (int i = 0; i <= before.shown.index; ++i) {
                win.show(before.shown.texts[static_cast<size_t>(i)].text);
                win.runNested();  // 0x1400c7570
            }
            win.held = 0;
        }
    }
    // CARTAGRA.exe: while a scene is replayed from the list of endings, its choices answer themselves as they were answered on the
    // way to that ending, unless variable 26041 asks for this one.
    bool answersItself = false;
    if (rules_.endingsAnswerChoices) {
        const Task* endings = engine_.findTask("task::EndingList");  // 0x140fa8770
        answersItself = endings && endings->startedWithParents();
    }
    if (c.read(kVarAsksChoice) != 0) {
        answersItself = false;
        c.write(kVarAsksChoice, 0);
    }
    const auto chosen = [&](int32_t n) { return answersItself ? data.chosenBeforeEnd(n) : data.chosen(n); };

    OperandReader& in = c.operands();
    const int32_t variable = in.i16();
    int32_t number = in.i16();
    c.choice.id = in.i16();
    const int32_t firstText = in.u16();
    const ShownText text = c.readTexts();
    const int32_t operand = in.i16();
    const int32_t items = in.i16();

    if (c.isMain()) {
        // The first of its texts that has been read, for "this line may be skipped".
        s.lastScript = s.mainContext.scriptNumber();
        s.lastNumber = firstText;
        for (int32_t i = 0; i < items; ++i) {
            if (c.machine().readFlags.isRead(s.mainContext.scriptNumber(), firstText + i)) {
                s.lastNumber = firstText + i;
                break;
            }
        }
    }
    if (!s.restoringOrLoaded() && !s.jumpedBack) {
        // The same choice again and again keeps every answer under a number of its own.
        int32_t& repeat = c.choice.repeat;
        if (number == c.choice.number) {
            const int last = chosen(repeat + number);
            for (int32_t i = 0; i < repeat; ++i) {
                if (chosen(i + number) == last) {
                    --repeat;
                    break;
                }
            }
            if (repeat < items) {
                ++repeat;
            } else {
                number = -1;
            }
        } else {
            repeat = 0;
        }
    }
    c.choice.number = number;
    // `_select_count`: a group of choices counts together. (For the number -1 the exe looks one byte before its table, at a part of
    // the undo ring's count that is 0, and adds the count of group 0, which is 0 in a game without the file; here: no group.)
    const size_t place = static_cast<size_t>(number);
    if (number >= 0) {
        const int group = place < s.choiceGroupPlaces.size() ? static_cast<int8_t>(s.choiceGroupPlaces[place]) : -1;
        number += group < 0 ? c.choice.repeat : static_cast<int8_t>(c.choice.groupCounts[static_cast<size_t>(group)]);
    }
    s.marks.goOnAnswer = 0;
    c.jumpPointKind = 1;
    c.shown.what = ShownBlock::kChoice;
    c.shown.texts[0] = text;
    c.marks = {};
    c.makersLine = 0;

    int32_t selected = 0;
    if ((!s.restoringOrLoaded() && !s.jumpedBack) || s.fromSave) {
        if (number >= 0) selected = std::max(0, chosen(number));
    } else {
        selected = c.choice.item;
        c.choice.item = 0;
    }
    if (answersItself) {
        c.write(variable, engine_.style->firstChoiceNumber + selected);
        return;
    }
    if (closesWindow) {
        win.close(0, false);
        win.choiceNext = true;
    }
    window.operand = operand;
    window.setup(variable, number, firstText, text.text);
    window.select(selected);
    if (closesWindow && c.shown.index == 0) win.textsOff();
    win.pageMode = 0;
    c.running = c.notAtEnd = false;
}

// Case 41: I frames = 20 (-2: 20, too; -1: the texts alone go, at once), B the script goes on if a WAIT follows.
void ScriptCommands::closeWindow(Context& c) {
    Script& s = script();
    MessageWin& win = engine_.messageWin();
    if (c.read(kVarWindowStaysClosed) == 1) c.write(kVarWindowStaysClosed, 2);
    if (c.read(kVarWindowStaysOpen) == 0 && c.read(kVarWindowStaysOpenToo) == 0) win.staysOpen = false;
    c.windowOnShow = false;
    c.makersLine = 0;
    const auto emptyFaces = [&] {
        for (int i = 0; i < engine_.screen().perGroup(); ++i) s.resetRecord(c.records.picture(engine_.screen().facesGroup(), i));
    };
    if (s.jumping() || c.read(kVarReadingAhead) != 0) {
        if (!engine_.style->closeKeepsFaces) emptyFaces();
        // A block without an end ends here.
        Context& all = s.mainContext;
        if (!all.marks.finish && !c.shown.texts[0].text[0].empty() && c.read(kVarNoHistory) == 0) {
            for (int i = 0; i <= c.shown.index; ++i) {
                c.machine().readFlags.mark(all.scriptNumber(), c.shown.numbers[static_cast<size_t>(i)]);
            }
            ++all.shown.index;
            if (s.stateReady) s.toSave.shown.index = all.shown.windowFrom + 1;
            all.marks.undo = false;
            s.pushHistory();
            all.endBlock();
        }
        all.records.commit();  // 0x140198d70
        return;
    }
    const auto windowSeen = [&] {  // 0x140032170
        const Image& window = win.window;
        return window.stateNow() != -1 && window.visible &&
               (window.alpha.state != Fader<int>::Rising || window.alpha.delay == 0.0f);
    };
    // The text on show is typed to its end first.
    const bool lines = std::any_of(win.reveals.begin(), win.reveals.end(), [](const TextReveal& r) { return r.running(); });
    if (win.startedWithParents() && windowSeen() && lines) {
        c.repeat();
        return;
    }
    if (c.read(kVarNoHistory) == 0 && !c.marks.finish && !c.shown.texts[0].text[0].empty()) {
        c.marks.undo = false;
        s.pushHistory();
        c.endBlock();
        c.marks = {};
    }
    if (win.startedWithParents() && win.usesPhases && win.phase() == Task::Phase::Close) return;  // 0x1401ad880
    if (win.startedWithParents() && win.window.fadesOut() && !s.mayShorten()) return;             // 0x140138e70
    if (!win.startedWithParents() || !windowSeen()) return;
    int32_t frames = c.operands().i16(20);
    const bool goesOn = c.operands().s8() != 0;
    if (frames == -1) {
        win.textsOff();
        emptyFaces();
        return;
    }
    if (frames == -2) frames = 20;
    if (win.startedWithParents() && (!win.usesPhases || win.phase() == Task::Phase::Run) &&  // 0x14017b680
        (!win.window.fadesOut() || s.mayShorten())) {
        if (s.jumping() || s.mayShorten()) frames = 0;
        win.close(frames, goesOn);
    }
    if (!engine_.style->closeKeepsFaces) emptyFaces();
    Walk walk(c);
    const int next = walk.next();
    if (next == op(Op::SELECT)) win.choiceNext = true;
    if (!goesOn || next != op(Op::WAIT)) c.running = false;
}

// ---- 43: LOG_BEGIN ------------------------------------------------------------------------------------------------------

// Case 43: B the voice's channel, U voice, S per language, M: a line without the message window (LogVoice). CARTAGRA.exe,
// LUNARiA.exe and AIR.exe have the same but for the lines about the fastest skipping and rewinding.
void ScriptCommands::logBegin(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    MessageWin& win = engine_.messageWin();
    LogVoice& line = engine_.logVoice();
    ShownBlock& shown = c.shown;
    // A message on show that goes on and has the mark "log" holds this line already. The exe finds the marks from the last
    // language's text and misses them where that one is empty (0x140192def: it then reads half of the text's length, 0).
    const int languages = std::min<int>(c.machine().dialect().languages, static_cast<int>(ShownText{}.text.size()));
    const size_t lastLanguage = static_cast<size_t>(std::max(languages, 1) - 1);
    for (int i = 0; i < s.mainContext.shown.index; ++i) {
        const ShownText& text = s.mainContext.shown.texts[static_cast<size_t>(i)];
        if (text.text[0].empty() || text.text[lastLanguage].empty()) continue;
        const MessageMarks marks = s.mainContext.marksBehind(text);  // 0x1401ad830
        if (marks.cont && marks.log) return;
    }
    const int32_t channel = c.operands().s8();
    int32_t voice = c.operands().u16();
    if (c.read(kVarReadingAhead) != 0) {
        // Only the voice is wanted.
        if (voice != 0) {
            SoundChannel::Request request;
            request.id = voice;
            request.mode = -1;
            engine_.sound->voice(0).play(request);  // 0x140154f20
        }
        return;
    }
    const auto place = [&] { return static_cast<size_t>(shown.index); };
    shown.what = ShownBlock::kLogLine;
    shown.texts[place()] = c.readTexts();
    shown.numbers[place()] = c.textNumber;
    c.marks = c.operands().messageMarks();
    if (rules_.logLinesAllBegin) {
        if (voice != 0 || (shown.index == 0 && !c.marks.cont)) c.voice = voice;
        if (0 < shown.index && s.stateReady) {  // 0x1416c0fa5
            s.toSave.shown.texts[place()] = shown.texts[place()];
            s.toSave.shown.numbers[place()] = c.textNumber;
        }
    } else if (!c.marks.cont) {
        c.voice = voice;
    }
    if (voice != 0) c.voiceLine = c.line;
    if (shown.texts[place()].text[0].empty() && c.read(kVarNoHistory) == 0) c.endBlock();
    shown.jumpedTo = shown.index;  // CARTAGRA.exe
    // Not in a jump: there the line's marks stay those of the last one.
    const LogVoice::Marks marks{c.marks.undo, c.marks.wait, c.marks.cont, c.marks.finish, c.marks.log};

    if (c.marks.cont && !rules_.logLinesAllBegin) {
        line.marks = marks;
        // The line belongs to the message on show: only its text is kept.
        ShownBlock& saved = s.toSave.shown;
        saved.texts[place()] = shown.texts[place()];
        forgetTextsBehind(saved, shown.index);
        saved.numbers[place()] = c.textNumber;
        forgetNumbersBehind(saved, shown.index);
        // (No bound in the exe, as in MESSAGE.)
        shown.index = std::min(shown.index + 1, ShownBlock::kTexts - 1);
        return;
    }
    if (s.jumping()) {
        line.begin(0, false, false);
        return;
    }
    if (!s.skipsLine()) {
        m.fastestSkip = false;  // not in Kanon.exe, where nothing ever sets it
        m.skipAsked = false;
        m.skipping = false;
    }
    if (s.restoringOrLoaded()) win.close(-1, false);
    Keys& keys = engine_.input->keys;
    Pointers& pointers = engine_.input->pointers;
    if (!s.mayGoBack()) {
        m.rewindMode = 0;
        // CARTAGRA.exe 0x1401de630: the fastest rewinding ends, its key is used up. In Kanon.exe it never runs.
        m.fastestRewind = false;
        const bool ran = win.fastRewindFor != 0.0;
        win.fastRewindFor = win.fastRewindClock = 0.0;
        if (ran) {
            keys.use(keys.of(Action::FastestRewindWhileHeld) & keys.held);
            s.updateRunMarks();
        }
    }
    const int32_t finishes = m.finishText != 0 ? 1 : 0;
    m.emptyTexts = 0;
    if (voice > 0) {
        // The exe lets go of the file of a voice that is left out (0x140156c30): the Loader's business.
        if (s.maySkipScene() || (rules_.lineDropsVoiceWhenHurrying && m.hurrying)) {
            voice = -1;
            engine_.scriptSounds().stopVoices(8);
        } else if (s.mayGoBack() && ((keys.isHeld(Action::RewindWhileHeld) && engine_.clock->counter() - win.rewindSince >= 12.0) ||
                                     m.rewindMode != 0 || pointers.rewindAmount(m.swipe != 0) >= 0.6f)) {
            voice = -1;
        } else {
            SoundChannel& first = engine_.sound->voice(0);
            if (!first.load(voice)) {
                c.repeat();
                m.finishText = finishes;
                return;
            }
            if (first.busy()) first.fadeOutStop(8);  // 0x140155db0
            line.play(channel, voice);
            const Point start = pointers[0].start;
            const bool onWindow = start != Point{-1.0f, -1.0f} && win.areas.at(start) == 1;  // 0x1401b1680
            if (!s.maySkipScene() && !keys.isHeld(Action::RewindWhileHeld) &&
                (!onWindow || pointers.rewindAmount(m.swipe != 0) == 0.0f)) {
                s.askForVoices(c);
            }
        }
    }
    c.logTextNumber = c.textNumber;
    c.textPending = false;
    m.finishText = finishes;
    line.marks = marks;

    // How the line ends: at once with a LOG_END whose mode is below 0; tasks that run over messages may stand between.
    bool endsAtOnce = false, tasksBetween = false;
    Walk walk(c);
    const int next = walk.next();
    if (next == op(Op::TASK)) {
        const Task* task = s.askedTask(walk.copy);
        if (task && task->overMessages) {
            int after = walk.next();
            while (after == op(Op::TASK)) after = walk.next();
            tasksBetween = after == op(Op::LOG_END);
        }
    } else if (next == op(Op::LOG_END)) {
        endsAtOnce = walk.copy.operands().i16() < 0;
    }
    Screen& screen = engine_.screen();
    if (!endsAtOnce && screen.anythingPending() && (!screen.opening() || screen.takenOver())) {
        c.records.commit();
        draw(c, 0, 0, -1, -1, -1, -1, false);
    }
    line.begin(voice, endsAtOnce, tasksBetween);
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
        const int32_t following = static_cast<uint16_t>(walk.copy.operands().i16());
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
    if (rules_.skipStopWaitsForScreen && engine_.screen().busy() && !engine_.screen().takenOver()) {
        c.repeat();
        return;
    }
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

// Case 124 TASK: the task's number, then whatever the task reads itself (its slot 38, Task::startFromScript()).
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
            task->startFromScript(c);
            task->inFirstCommand = false;
        } else {
            task->startFromScript(c);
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
    const int32_t set = c.operands().i16();
    if (c.volumeSet == set) return;
    changeVolumeSet(c.volumeSet, set);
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
    explicit AheadOf(const Context& from) : from_(from) {}

    void restart() override {
        if (copy_) copy_->copyLight(from_);
    }

    SoundAhead next() override {
        SoundAhead a;
        // Not before somebody looks ahead: a jump over chapters runs thousands of these commands in one frame.
        if (!copy_) copy_ = std::make_unique<Context>(Context::light(from_));
        Context& copy = *copy_;
        if (!copy.notAtEnd) {
            a.kind = SoundAhead::Kind::Stopped;
            return a;
        }
        const int command = copy.fetch();
        if (copy.runOwn()) {
            a.kind = SoundAhead::Kind::Flow;
            return a;
        }
        OperandReader& in = copy.operands();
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
    std::unique_ptr<Context> copy_;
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
    // The finger's way as it stands (0x1402a6180, CARTAGRA.exe 0x14030ab00), to the right also where rewinding is there.
    now.swipe = s.marks.swipe != 0 && input.pointers.swipeAmount() > 0.2f;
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
                if (one ? c.machine().dialect().stopOneDelay : c.machine().dialect().stopAllDelay) se.delay = in.i16();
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
                // Four frames at least there (0x1401f6eca), also when the script gives no length.
                const int32_t least = c.machine().dialect().vibrationMore ? 4 : frames;
                padRumble(strength, std::max(frames, least), loops, pause, delay);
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
// (CARTAGRA.exe 0x1402e9db0, 0x1402e9ea0; framework.md "Pad vibration"). The exe hands the strength over and overwrites it with 1.0.
void ScriptCommands::padRumble(float /*strength*/, int frames, int loops, int pause, int delay) {
    engine_.rumble().start(frames, loops, pause, delay, false, false);
}
void ScriptCommands::padRumbleStop() { engine_.rumble().stop(); }

// The rest is in commands_flow2.cpp: MOVIE (119), 131 to 135, LOOPERS.exe's commands and what the machine asks its host for.

}  // namespace nyan::luca
