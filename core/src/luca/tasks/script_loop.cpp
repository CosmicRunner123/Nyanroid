#include "nyan/luca/tasks/script.hpp"

// The scenario's task (class cScript) around its frame: the tables it reads at the start, the beginning of a scenario, MAIN
// that runs one scenario after the other, and its end. Kanon.exe 0x1401f5e80 to 0x1401f9560 and 0x1401fb960 to 0x1401fbe30;
// private/docs/luca-trace/script.md 13.12, tasks-script-frame.md has the table.

#include <algorithm>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/tasks/trophy.hpp"

namespace nyan::luca {

namespace {

constexpr int32_t kVarLinesOnly = 26021;      // a scene is only looked through
constexpr int32_t kVarScriptWidth = 30001;    // the size the scripts count in
constexpr int32_t kVarScriptHeight = 30002;
constexpr int kWhite = 65000, kBlack = 65001;  // pictures without a file
constexpr size_t kCommandStack = 0x80000;
constexpr int kChoiceGroupNumbers = 6000;     // the size of 0x140b9def0

bool is(int command, Op op) { return command == static_cast<int>(op); }
bool live(const FiberTask& task) { return task.startedWithParents(); }

// What the exe writes into a cover of the main loop (class cFadeCore<int>) where it starts one by hand: full, nothing
// moving, no delays. Kanon.exe in 0x1401f7c00: +0x34 = 0xff, +0x68 and +0x6c = 0, +0x80 and +0x84 = 0, +0x3c = +0x40 = 0.
void coverFull(Fader<int>& cover) {
    cover.held = 255;
    cover.elapsed = cover.length = 0.0f;
    cover.from = cover.to = 0;
    cover.delay = cover.secondDelay = 0.0f;
}
// ... and it comes in so many frames: +0x30 = 1, +0x70 = 0, +0x74 = frames, +0x38 = 1, +0x5c = 0.
void coverRise(Fader<int>& cover, int frames) {
    coverFull(cover);
    cover.rise(frames);
}
// ... and it is there: +0x30 = 2.
void coverThere(Fader<int>& cover) {
    coverFull(cover);
    cover.state = Fader<int>::Holding;
}
// It may be taken away or started: it is off, or still waits to rise.
bool coverIdle(const Fader<int>& cover) {
    return (cover.state == Fader<int>::Rising && cover.delay != 0.0f) || cover.state == Fader<int>::Off;
}
// Gone at once, unless it is idle: +0x70 = 0, +0x38 = 1, +0x3c = 0, +0x30 = 0, +0x40 = 0. (switchOff() also clears +0x74.)
void coverOff(Fader<int>& cover) {
    if (coverIdle(cover)) return;
    const float edgeLength = cover.edgeLength;
    cover.switchOff();
    cover.edgeLength = edgeLength;
}

// TODO(loader): Kanon.exe 0x1400d50e0: the loader is being emptied or its thread still holds files of the last scene
// (0x140633c9c, 0x140633c94). Loader::cancel() is done when it returns; see script_frame.cpp.
bool archiveWork(Engine&) { return false; }

int characters(Engine& engine) { return engine.style->voiceVolumes; }  // cDefine +0x458, 0x1416405a8

// The player's volumes of the set in use become the ones the sounds go by (0x140515638). Kanon.exe in 0x1401f7410.
void usePlayerVolumes(Engine& engine, Script& s) {
    const int32_t set = s.mainContext.volumeSet;
    if (set < 0 || static_cast<size_t>(set) >= s.playerVolumeSets.size()) return;  // the exe has no such test
    const std::vector<int8_t>& row = s.playerVolumeSets[static_cast<size_t>(set)];
    const int count = std::min(static_cast<int>(row.size()), characters(engine));
    if (s.playerQuarterDb.size() < static_cast<size_t>(count)) s.playerQuarterDb.resize(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) s.playerQuarterDb[static_cast<size_t>(i)] = row[static_cast<size_t>(i)];
}

// ... and back into their set. Kanon.exe in 0x1401f7c00.
void keepPlayerVolumes(Engine& engine, Script& s) {
    const int32_t set = s.mainContext.volumeSet;
    if (set < 0 || static_cast<size_t>(set) >= s.playerVolumeSets.size()) return;
    std::vector<int8_t>& row = s.playerVolumeSets[static_cast<size_t>(set)];
    const int count = std::min({static_cast<int>(row.size()), characters(engine), static_cast<int>(s.playerQuarterDb.size())});
    for (int i = 0; i < count; ++i) row[static_cast<size_t>(i)] = static_cast<int8_t>(s.playerQuarterDb[static_cast<size_t>(i)]);
}

// Every picture and layer of the scene goes: Kanon.exe in 0x1401f7c00, 0x140110610 and 0x1401102d0 for the 9 x 10 pictures
// from 0x14132b110 on (+0xf59 = 0 between them), 0x140140870 for the 32 layers.
void emptyScene(Screen& screen, const Context& c) {
    const int groups = c.records.form().groups;
    for (int group = 0; group < groups; ++group) {
        for (int index = 0; index < 10; ++index) {
            Image& picture = screen.picture(group, index);
            picture.init();
            picture.asked.init = false;
            picture.clearAsked();
        }
    }
    for (int i = 0; i < 32; ++i) screen.layer(i).reset();
}

}  // namespace

// Kanon.exe 0x1401f5e80, CARTAGRA.exe 0x14025aa00.
Script::Script(Engine& engine, ScriptCommands& commands)
    : Task(*engine.tasks),
      mainContext(engine.scriptMachine(), contextRulesFor(engine.game, *engine.style), true),
      readAhead(engine.scriptMachine(), contextRulesFor(engine.game, *engine.style)),
      beforeRestore(engine.scriptMachine(), contextRulesFor(engine.game, *engine.style)),
      look(engine.scriptMachine(), contextRulesFor(engine.game, *engine.style)),
      toSave(engine.scriptMachine(), contextRulesFor(engine.game, *engine.style)),
      pendingState(engine.scriptMachine(), contextRulesFor(engine.game, *engine.style)),
      beforeJump(engine.scriptMachine(), contextRulesFor(engine.game, *engine.style)),
      history(slotFormatFor(engine.game).historyStates),
      undo(slotFormatFor(engine.game).undoStates),
      engine_(engine),
      commands_(commands) {
    sinceInput.restart(engine.clock->time().milliseconds());
    asksOnce = true;  // +0xda
    openingAsked = 0;
    startColour = kBlack;
    openingFade = 0;
    // (The exe measures a line of the voice collection here, SavedState::writeLine(), for its log: SHRINK_VC_SIZE,
    // 0x140b9ded0. The saves' part.)
}

// Slot 0, Kanon.exe 0x1401f6080 and 0x1401f5d50: the members go.
Script::~Script() = default;

// Slot 11, Kanon.exe 0x1401f60c0, CARTAGRA.exe 0x14025ac70, LUNARiA.exe 0x1401f3470, AIR.exe 0x1401fbc90.
void Script::init() {
    Context& c = mainContext;
    GameFiles& files = *engine_.files;

    // `_select_count`: u16 n, then n times {u16 group, u16 counts}.
    choiceGroups = 0;
    choiceGroupPlaces.assign(kChoiceGroupNumbers, 0xff);
    if (const std::optional<int> id = files.find(FileKind::Scripts, "_select_count")) {
        const Bytes bytes = files.read(FileKind::Scripts, *id);
        TableReader table(bytes);
        const int count = table.i16();
        for (int i = 0; i < count; ++i) {
            const int group = table.i16();
            if (group < 0 || group >= kChoiceGroupNumbers) fail("Luca System: _select_count names a group out of range");
            choiceGroupPlaces[static_cast<size_t>(group)] = static_cast<uint8_t>(choiceGroups);
            choiceGroups += table.i16();
        }
    }

    rebuildStep = 0;
    showsFacesAgain = false;
    c.reset();
    readAhead.reset();
    history.clear();
    history.place = 0;
    undo.clear();
    undo.place = 0;
    restoredFromLog = restoring = false;
    jumpedBack = fromSave = false;
    c.historySinceUndo = 0;
    placeToFind = false;
    stateReady = false;
    waitForReadAhead = false;
    ranCommands = waitedBefore = false;
    waiting = 0;
    waitForScreen = false;
    linesOnly = 0;
    readsHistoryAhead = false;

    // _VARSTR, _SPLINE, _SHAKELIST, _COLORBG, _SCISSOR_TRIANGLELIST run in a context of their own (0x1417138e0), then
    // `_build_time` is read.
    engine_.scriptMachine().boot();

    // `_char_volume`: the game's rows, and the player's, which begin as the same.
    gameVolumeSets.clear();
    playerVolumeSets.clear();
    if (const std::optional<int> id = files.find(FileKind::Scripts, "_char_volume")) {
        const Bytes bytes = files.read(FileKind::Scripts, *id);
        TableReader table(bytes);
        gameVolumeSets = readCharacterVolumes(table, characters(engine_));
        playerVolumeSets = gameVolumeSets;
    }
    if (!gameVolumeSets.empty()) {
        const std::vector<int8_t>& game = gameVolumeSets.front();
        const std::vector<int8_t>& player = playerVolumeSets.front();
        const int count = std::min(static_cast<int>(game.size()), characters(engine_));
        if (gameQuarterDb.size() < static_cast<size_t>(count)) gameQuarterDb.resize(static_cast<size_t>(count));
        if (playerQuarterDb.size() < static_cast<size_t>(count)) playerQuarterDb.resize(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            gameQuarterDb[static_cast<size_t>(i)] = game[static_cast<size_t>(i)];
            playerQuarterDb[static_cast<size_t>(i)] = player[static_cast<size_t>(i)];
        }
    }

    // TODO(params): Kanon.exe 0x14009efb0 (3182 bytes, outside of this file's range, not read): `_voice_param` and what
    // follows it. What params.hpp knows of it is done here.
    if (const std::optional<int> id = files.find(FileKind::Scripts, "_voice_param")) {
        const Bytes bytes = files.read(FileKind::Scripts, *id);
        TableReader table(bytes);
        VoiceTable voices = readVoiceTable(table, files.rules().voiceLanguageCount);
        applyVoiceTable(voices, files);
        // guess: App::setVoices() wants the table's bytes kept; whoever owns `_voice_param` in the App reads it there.
    }

    // The size the scripts count in is the task's (+0xc70, +0xc74), as 16 bits each.
    c.write(kVarScriptWidth, static_cast<uint16_t>(width));
    c.write(kVarScriptHeight, static_cast<uint16_t>(height));

    // Every picture record knows its place (+0x88, +0x8c): the first eight groups.
    for (int group = 0; group < 8; ++group) {
        for (int index = 0; index < 10; ++index) {
            PictureRecord& record = c.records.picture(group, index);
            record.group = group;
            record.index = index;
        }
    }
}

// Slot 13, Kanon.exe 0x1401f6f10, CARTAGRA.exe 0x14025be60: how large a state can get, and the memory for the ways back.
void Script::afterAllInits() {
    if (slotSize == 0) {
        mainContext.reset();
        // The exe adds 1 when a group of bits is still open at the end; SaveWriter closes it itself.
        slotSize = SavedState::of(engine_, mainContext, SavedState::Tasks::Measure).bytes.size();
    }
    engine_.host->log("\nSHRINK_SIZE=" + std::to_string(slotSize) + "\n");
    // (The exe: 500 slots of that size for the history, 30 or 100 for the undo steps, one for the step that is kept ready,
    // and the buffer of the tasks' part grows to it. StateRing has them.)
    tasksToSave.reserve(slotSize);
}

// Kanon.exe 0x1401f7410, CARTAGRA.exe 0x14025c2e0.
void Script::startAt(int number, int place, bool fromBeginning) {
    Context& c = mainContext;
    if (number == -1) {
        // From the state that was read from a save.
        fromSave = true;
        c.notAtEnd = c.started = true;
        while (!findPlace(c, nullptr, true)) {
        }
        const int32_t found = c.position;
        c.position = 0;
        c.next = 0;
        c.fetch();
        if (is(c.command(), Op::STARTUP_BETGIN)) {
            // The script's first part again, but of its assignments only those to the variables 22000 to 23999.
            while (c.notAtEnd) {
                c.fetch();
                if (is(c.command(), Op::STARTUP_END)) break;
                if (is(c.command(), Op::EQU) || is(c.command(), Op::EQUN)) {
                    OperandReader& in = c.operands();
                    const OperandReader before = in;
                    int32_t variable = in.i16();
                    if (variable < 0) variable = c.value() - variable;
                    in.i16();
                    const int32_t offset = in.i16();
                    in = before;
                    if ((variable + offset) / 2000 * 2000 != 22000) continue;
                }
                if (!c.runOwn()) c.run();
            }
        }
        c.next = found;
        c.position = found;
        if (c.historySinceUndo == 0 && undo.count != 0) {
            look.copyLight(c);
            undo.newest().readInto(engine_, look, SavedState::Read::Alone, true);
            c.historySinceUndo = look.historySinceUndo;
        }
        if (c.undoPending != 0) undoBecomesPending();
        rebuildStep = 1;
        start();
        lastNumber = c.textNumber;
        lastScript = c.scriptNumber();
        usePlayerVolumes(engine_, *this);
        look.copyLight(c);
        findNextText(look, nextNumber, nextScript);
        openingFade = 1;
        return;
    }

    history.clear();
    history.place = 0;
    undo.clear();
    undo.place = 0;
    restoredFromLog = restoring = false;
    jumpedBack = false;
    c.historySinceUndo = 0;
    if (fromBeginning) {
        c.reset();
    } else {
        c.resetMusic();
    }
    // cDefine's values that are script variables go back to their first values: the list 0x1410440c0 (made in 0x14008c1f0;
    // each entry writes its +0x40 to where its +0x38 points). guess: the one that style.hpp names is 30003, what a jump goes
    // to; the list was not walked.
    c.write(kVarJumpGoal, engine_.style->jumpsTo);
    c.notAtEnd = true;
    c.load(number, true);
    c.position = place;
    c.next = place;
    c.notAtEnd = c.started = true;
    fromSave = false;
    c.write(kVarLinesOnly, linesOnly != 0);
    c.write(kVarNotOnlyVoiced, linesOnly == 2);
    c.write(kVarVoiceLeast, -1);
    usePlayerVolumes(engine_, *this);
    start();
    openingFade = 0;
}

// Slot 14, Kanon.exe 0x1401f79d0, CARTAGRA.exe 0x14025c940.
void Script::onStart() {
    Context& c = mainContext;
    SoundPlayer& sound = *engine_.sound;
    marks.windowBusy = 0;
    // The exe: the low half of the performance counter.
    c.random.seed(static_cast<uint32_t>(static_cast<int64_t>(engine_.clock->time().milliseconds() * 1000.0)));
    c.textPending = false;
    lastNumber = lastScript = -1;
    nextNumber = nextScript = -1;
    blockEndNumber = blockEndScript = -1;
    c.olderText = -1;
    c.logTextNumber = -1;
    toSave = c;
    c.line = 0;
    c.shown.what = -1;
    c.choice.id = -1;
    engine_.messageWin().rule(TaskRule::NoSaving) = true;  // 0x1411183f6
    jumpTexts = 0;
    jumpState = 0;
    stateReady = false;
    jumpEndedAtUnread = jumpJustEnded = false;
    tasksToSave.clear();
    for (int i = 0; i < SoundPlayer::kVoices; ++i) sound.voice(i).stop(0);
    if (engine_.style->restartStopsSounds && engine_.options->effectVolume != 0) {
        for (int i = 0; i < SoundPlayer::kEffects; ++i) {
            const SoundRecord& record = c.sounds.effects[static_cast<size_t>(i)];
            if (record.id == 0 || (record.mode != 2 && record.mode != 4)) sound.effect(i).stop(0);
        }
    }
    takesInput = true;
    engine_.tasks->findActive();
    nextNumber = nextScript = -1;
    lastNumber = lastScript = -1;
    engine_.tasks->forEach([](Task& task) { task.onScenarioStart(); });
    engine_.messageWin().start();
    scriptWaits = false;  // +0xdad: no commands until MAIN is there
    // (0x140593b54 = 0: nothing reads it.)
    widthAtStartup = -1;
}

// Slot 12, Kanon.exe 0x1401f7c00, CARTAGRA.exe 0x14025cb60, LUNARiA.exe 0x1401f4ea0, AIR.exe 0x1401fd9d0.
void Script::main() {
    Context& c = mainContext;
    App& app = engine_.app();
    Screen& screen = engine_.screen();
    MessageWin& win = engine_.messageWin();
    SoundPlayer& sound = *engine_.sound;
    Keys& keys = engine_.input->keys;
    Pointers& pointers = engine_.input->pointers;
    const auto busy = [&](Fader<int>& cover) {
        cover.look(engine_.motion, engine_.motionRules);
        return cover.busy();
    };

    // ---- the scenario begins from the title: the screen goes black or white first, which the player may skip
    if (openingAsked != 0) {
        look.copyLight(c);
        findNextText(look, nextNumber, nextScript);
        sound.music().stop(58);
        Fader<int>& cover = startColour == kWhite ? app.whiteOver() : app.blackOver();
        if (coverIdle(app.blackOver()) && coverIdle(app.whiteOver())) coverRise(cover, 60);
        for (bool first = true; busy(app.blackOver()) || busy(app.whiteOver()); first = false) {
            if (!first) Fiber::yield();
            win.runsDuring[1] = true;  // 0x14113cdd9
            if (keys.isPressed(Action::NextWholeMessage)) setRunMode(RunMarks::kNextWhole);
            if (keys.isPressed(Action::SkipSwitch) || pointers.skipFlick()) marks.skipAsked = true;
            // guess: the argument of 0x1402a5cd0 here; the decompiler dropped it.
            if (pointers.skipAmount(false) > 0.0f) marks.finishText = 1;
            if (mayShorten()) {
                coverThere(cover);
                if (sound.systemVoice(0).busy()) sound.systemVoice(0).stop(0);
                if (sound.music().busy()) sound.music().stop(0);
            }
        }
        while (sound.systemVoice(0).busy() || sound.music().busy()) Fiber::yield();

        // The title is over; a load that was chosen there becomes the script.
        TitleMenu& title = engine_.titleMenu();
        title.step = 0;
        title.end();
        if (title.chosen == &engine_.saveLoad()) title.chosen = this;

        int picture = startColour;
        app.blackOver().look(engine_.motion, engine_.motionRules);
        if (app.blackOver().state != Fader<int>::Off && app.blackOver().value() != 0) {
            picture = kBlack;
        } else {
            app.whiteOver().look(engine_.motion, engine_.motionRules);
            if (app.whiteOver().state != Fader<int>::Off && app.whiteOver().value() != 0) picture = kWhite;
        }
        screen.showPicture(picture, 0);
        if (startColour == kWhite) c.records.picture(0, 0).picture = kWhite;
        coverOff(app.blackOver());
        coverOff(app.whiteOver());
        if (openingAsked == 1) c.write(kVarJumpPointDue, 1);
        openingAsked = 0;
        if (c.next == 0) {
            // The script's first part is passed over. (The exe fetches with its second argument 0 here, 1 elsewhere: not
            // looked up what that changes.)
            c.fetch();
            if (is(c.command(), Op::STARTUP_BETGIN)) {
                while (c.notAtEnd) {
                    c.fetch();
                    if (is(c.command(), Op::STARTUP_END)) break;
                }
            } else {
                c.position = 0;
                c.next = 0;
            }
        }
    }

    // ---- the files of the last scene are forgotten
    engine_.saveDataMan().releaseJobs();
    engine_.loader->cancel();
    const auto signOff = [&] { fadeWaitingSign(app.waitingSign(), engine_.motionRules); };
    while (archiveWork(engine_)) {
        signOff();
        Fiber::yield();
    }
    signOff();
    // (The exe empties the loader's four queues 0x141048430, 0x141048550, 0x1410485e0, 0x141048670 here: Loader::cancel().)
    if (fromSave) engine_.tasks->rebuildAfterLoad();

    // ---- reading ahead starts at this place
    readAhead = c;
    readAhead.notAtEnd = readAhead.started = true;
    readAhead.next = readAhead.position;
    readAhead.voicesToPass = 0;
    readAhead.choice.passed = 0;
    readAhead.choice.lastPassed = {-1, -1, -1};
    readAheadSome();
    waitForScreen = true;
    if (c.read(kVarLinesOnly) != 0) setRunMode(RunMarks::kNextWhole);

    fiber.create(kCommandStack, [this] { commandFiber(); });

    // ---- one scenario after the other: a task may have started the next one when this one's commands are over
    do {
        scriptWaits = true;  // +0xdad: frame() runs the commands
        while (c.started) {
            // (Here the exe lets the mouse pointer go away after a while without movement, unless variable 26035 is set or
            // neither the script nor the message window has the input: the window's business, left to the host.)
            Fiber::yield();
        }
        scriptWaits = false;
        c.line = 0;
        while (screen.opening()) {
            waiting = 1;
            Fiber::yield();
        }
        if (restoringOrLoaded()) continue;

        rule(TaskRule::NoSaving) = true;
        c.leaveText();
        stopSkipping();  // 0x140095c80, written out in Kanon.exe
        while (live(engine_.trophy())) Fiber::yield();
        // CARTAGRA.exe and AIR.exe pass 0 as the third argument; Kanon.exe's and LUNARiA.exe's function has two.
        if (c.read(kVarLinesOnly) != 0) win.close(-1, false);
        rule(TaskRule::NoSaving) = false;
        if (c.read(kVarNoEndActions) != 0) continue;
        if (rules().mayEndWithSystemData && c.read(kVarSystemDataAtEnd) != 0) {
            // CARTAGRA.exe 0x14025cb60 (at 0x14025db30): the system data alone is written, and nothing is asked.
            while (engine_.saveDataMan().saveStep(-1, true)) Fiber::yield();
            while (live(engine_.saveDataMan())) Fiber::yield();
            continue;
        }
        // "Save now?", unless this scenario had been played to its end before and the script asks only once. (With the App's
        // debug switch 0x140583b04 every scenario counts as played: left out.)
        SystemData& data = engine_.systemData();
        const int number = c.scriptNumber();
        if (!data.scriptPlayed(number) || c.read(kVarAskSaveOnce) == 0) {
            data.playScript(number);
            engine_.clearSave().start();
            while (live(engine_.clearSave())) Fiber::yield();
        }
    } while (c.started);

    // ---- back to the title
    jumpState = 0;
    history.clear();
    history.place = 0;
    undo.clear();
    undo.place = 0;
    restoredFromLog = restoring = false;
    jumpedBack = false;
    c.historySinceUndo = 0;
    engine_.loader->cancel();
    while (archiveWork(engine_)) Fiber::yield();

    engine_.tasks->backToTitle();
    marks.autoMode = 0;
    engine_.scriptSounds().stopMusic(0, false);
    sound.music().stop(0);
    for (int i = 0; i < SoundPlayer::kEffects; ++i) {
        sound.effect(i).stop(0);
        // The record: +0, +4 = 0, +0x98, +0x9c = 0, +0xa8 = 0; its volume stays.
        SoundRecord& record = c.sounds.effects[static_cast<size_t>(i)];
        record.id = 0;
        record.mode = 0;
        record.pan = 0;
        record.gain = 0;
        record.sounded = false;
    }
    for (int i = 0; i < SoundPlayer::kVoices; ++i) sound.voice(i).stop(0);
    fiber.destroy();
    win.textsOff();
    c.waits.skipScope = false;
    marks.scopeSkipped = 0;
    keepPlayerVolumes(engine_, *this);

    if (c.read(kVarNoEndActions) == 0) {
        TitleMenu& title = engine_.titleMenu();
        const int covering = screen.coveringPicture();
        if (covering == kWhite) {
            coverThere(app.whiteUnderMenus());
            emptyScene(screen, c);
            screen.showPicture(kWhite, 0);
            coverOff(app.whiteUnderMenus());
            if (title.pageBehind) coverThere(app.whiteOver());
        } else {
            if (covering != kBlack && covering != 0) {
                coverRise(app.blackUnderMenus(), 30);
                while (busy(app.blackUnderMenus())) Fiber::yield();
            }
            emptyScene(screen, c);
            coverOff(app.blackUnderMenus());
            screen.showPicture(kBlack, 0);
            if (title.pageBehind) coverThere(app.blackOver());
        }
        // Every started task that doesn't outlive a scenario ends (written out here; 0x14015e670 is the same loop).
        engine_.tasks->endAll();
        // (If 0x140633c34 is 1 the exe sorts its list of fibers anew, 0x14014a8a0 and 0x1400c5b00, and looks for the task
        // with the input, 0x1400c7a10. TaskList keeps its order itself; not checked whether findActive() is due here.)
        // Slot 39 of all tasks: only these two have one besides the App, whose slot is GameFiles' and TextureStore's work.
        engine_.systemMenu().forgetPlace();
        title.forgetPlace();
        title.requestFiles();
        for (FiberTask* child : title.children()) child->requestFiles();
        engine_.loader->dropUnused();
        app.buildSettings(false);  // 0x1402cead0(0)
        stopSkipping();  // 0x140095c80, written out in Kanon.exe
    }
    sound.music().endFade(8);
    for (int i = 0; i < SoundPlayer::kEffects; ++i) sound.effect(i).endFade(8);
    c.forgetNumber();
}

// Slot 24, Kanon.exe 0x1401fb960, CARTAGRA.exe 0x140260830: reads ahead; the sounds follow their records' volumes.
void Script::afterSceneAll() {
    if (!jumping()) {
        // The task runs: without phases, in its running phase, or in its opening phase with +0xdd8 at 1.
        const bool opened = usesPhases && phase() == Phase::Open && valueDd8 == 1;
        if (live(*this) && (opened || !usesPhases || phase() == Phase::Run)) {
            if (rewindRequest == 3 && readsHistoryAhead) {
                readHistoryAhead();
            } else {
                readAheadSome();
            }
        }
    }
    // The rest of the slot: 0x140593b20 = 0, and unless a jump runs the volumes of the 16 effects and the music move on.
    engine_.scriptSounds().updateVolumes(Fader<int>::kNextStep, live(*this));
}

// Slot 25, Kanon.exe 0x1401f9410, CARTAGRA.exe 0x14025e490.
void Script::onEnd() {
    Context& c = mainContext;
    tasksToSave.clear();
    readAhead.started = false;
    c.position = -1;
    c.next = -1;
    c.running = c.notAtEnd = false;
    c.started = false;
    restoredFromLog = restoring = false;
    stateReady = false;
    ranCommands = waitedBefore = false;
    waiting = 0;
    readAhead.position = -1;
    readAhead.next = -1;
    readAhead.running = readAhead.notAtEnd = false;
    marks.autoMode = 0;
    stopSkipping();  // 0x140095c80, written out in Kanon.exe
    readAhead.notAtEnd = readAhead.started = false;
    readAhead.forgetNumber();
    jumpState = 0;
    Dialog& dialog = engine_.dialog();
    if (!live(engine_.backToTitle()) && !dialog.staysAnswered) dialog.end();
    engine_.messageWin().quiet = false;
    marks.swipe = 0;
    fiber.destroy();
}

// Kanon.exe 0x14015e280 and 0x1401055e0, 0x140105a70: a variable of the main context, for the other tasks.
int32_t Script::variable(int32_t number) { return mainContext.read(number); }
void Script::setVariable(int32_t number, int32_t value) { mainContext.write(number, value); }
// The auto mode that begins by itself counts from here (0x140f396a0).
void Script::noteInput() { sinceInput.restart(engine_.clock->time().milliseconds()); }

// Kanon.exe 0x1401fbbe0, CARTAGRA.exe 0x140260a90, LUNARiA.exe 0x1401f8d40, AIR.exe 0x140201960 (the same but for the
// records' size): the exe asks its file list (0x1414cced0) for each picture that has a
// file; Screen's two questions are those for one picture. A record whose first movement is of kind 0x11 names a second
// picture as that movement's first number.
bool Script::askForPictures(const Context& c) {
    Screen& screen = engine_.screen();
    screen.evScroll().reset();  // 0x140218a90 of 0x1414cbde0: the large picture is let go
    bool all = true;
    const auto ask = [&](int picture) {
        if (screen.fileThere(picture)) return;
        screen.askForPicture(picture);
        all = false;
    };
    const int groups = c.records.form().groups;
    for (int group = 0; group < groups; ++group) {
        for (int index = 0; index < 10; ++index) {
            const PictureRecord& record = c.records.picture(group, index);
            if (record.picture == 0) continue;
            ask(record.picture);
            if (record.motion[0].kind == 0x11) ask(static_cast<int>(record.motion[0].x));
        }
    }
    return all;
}

}  // namespace nyan::luca
