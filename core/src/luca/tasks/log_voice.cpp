#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/script.hpp"

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"

namespace nyan::luca {

namespace {

constexpr EngineVar kNoQuickSaves{26005};        // neither saving nor loading; the player is told so
constexpr EngineVar kNoQuickSavesQuietly{26006};
constexpr EngineVar kNoLog{26010};
constexpr EngineVar kNoMenus{26019};
constexpr EngineVar kLooksOnly{26021};    // a scene is only looked through: lines are over with the player's next key
constexpr EngineVar kNoSystemMenu{26043};
constexpr EngineVar kKeepsTexts{30009};   // the block of messages goes on after a line
constexpr EngineVar kVoiceGap{30014};     // ms

constexpr int kQuickLoad = 3;            // SaveLoad's mode
constexpr int kVoiceExtraWait = 6;       // the voice archives' value: ms
constexpr double kRewindEvery = 12.0;    // frames, Kanon.exe 0x1404a5530

int frames(int milliseconds) { return milliseconds * 60 / 1000; }

Services& checked(Services& services) {
    if (!services.tasks) fail("Luca System: lines without a window without a task list");
    return services;
}

bool is(int command, Op op) { return command == static_cast<int>(op); }

}  // namespace

LogVoiceRules logVoiceRulesFor(LucaGame game) {
    LogVoiceRules rules;
    switch (game) {
        case LucaGame::Harmonia:  // 0x1401b50a0
        case LucaGame::Kanon:
            break;
        case LucaGame::KousaiToshi: rules.linesGoOn = true; [[fallthrough]];
        case LucaGame::Cartagra:
            rules.rewindSwipeHolds = rules.fastestRewind = rules.menusAsk = true;
            break;
        case LucaGame::Lunaria:
        case LucaGame::Air:
            rules.rewindSwipeHolds = rules.fastestRewind = true;
            break;
        case LucaGame::SnowGlobe:
            rules.rewindSwipeHolds = rules.fastestRewind = rules.menusAsk = rules.menuWithQuickSaves = true;
            break;
        case LucaGame::LittleBusters: rules.early = true; break;
        case LucaGame::SummerPocketsRB:
            // guess: as CARTAGRA.exe, not checked in SummerPocketsRB.exe. Data: MAIN has 3675 bytes, CARTAGRA.exe's 3712, the others 3231
            // to 3403: what CARTAGRA.exe has more is that the menus ask.
            rules.rewindSwipeHolds = rules.fastestRewind = rules.menusAsk = true;
            break;
        case LucaGame::Loopers:  // guess: as LUNARiA.exe, not checked in LOOPERS.exe. Data: MAIN has 3373 bytes, LUNARiA.exe's 3385
        case LucaGame::Unknown:
            rules.rewindSwipeHolds = rules.fastestRewind = true;
            break;
    }
    return rules;
}

LogVoice::LogVoice(Services& services)
    : Task(*checked(services).tasks), services_(services), rules_(logVoiceRulesFor(services.game)) {
    // Kanon.exe 0x14001a260, CARTAGRA.exe 0x14001c130, LUNARiA.exe 0x14001a800, AIR.exe 0x14001a6e0.
    usesPhases = true;
    rule(TaskRule::Selection) = true;
}

double LogVoice::now() const { return services_.clock->counter(); }
bool LogVoice::goOnPressed() const { return services_.input->keys.isPressed(Action::GoOn); }
bool LogVoice::nextWholePressed() const { return services_.input->keys.isPressed(Action::NextWholeMessage); }

// The exe asks this way for the script and for the message window: the one that has the input, or whose parent has it.
bool LogVoice::scriptHasFocus() const { return stage->script().hasFocus(); }

bool LogVoice::somethingGoesOn() const {
    // (The exe also has a developers' switch that lets the voice be ignored, 0x140583b0c and 0x141642750.)
    if (services_.sound->voice(channel_).busy()) return true;
    const Task& screen = stage->screen();
    return screen.startedWithParents() && screen.usesPhases && screen.phase() == Phase::Open;
}

// ---- the script's commands ------------------------------------------------------------------------------------------

int LogVoice::play(int channel, int voice) {
    const bool keepVoice = services_.options->keepVoice != 0;
    if (stage->saveLoad().startedWithParents()) {
        channel_ = stage->sounds().logVoiceChannel(channel, keepVoice);
        playLater_ = true;
    } else {
        channel_ = stage->sounds().logVoice(channel, voice, keepVoice);
    }
    voice_ = voice;
    return channel_;
}

void LogVoice::begin(int voice, bool endsAtOnce, bool tasksBetween) {
    ScriptVm& context = stage->context();
    voice_ = voice;
    mode_ = 0;
    endsAtOnce_ = endsAtOnce;
    tasksBetween_ = tasksBetween;
    if (channel_ < 0 || channel_ >= SoundPlayer::kVoices) channel_ = 0;
    if (!marks.goesOn || rules_.linesGoOn) {
        if (!rules_.linesGoOn || stage->atFirstTextPlace()) stage->prepareState();
        if (!runsThrough()) {
            context.running = context.notAtEnd = false;  // the script stands still until main() has begun
            start();
        }
    }
    keepsVoice_ = false;
    if (rules_.early) return;  // 0x49c580 ends here
    wasFinishing_ = stage->finishing();
    state_ = 1;
    if (endsAtOnce || tasksBetween || !stage->finishing() || (rules_.linesGoOn && runsThrough())) return;

    // The player wants the line to be over: is there nothing but a wait before its end?
    ScriptVm& ahead = stage->lookAhead();
    ahead = context;
    const int next = ahead.fetch();
    if (is(next, Op::END) || !(is(ahead.command(), Op::WAIT) || is(ahead.command(), Op::WAIT_COUNT))) return;
    ahead.fetch();
    if (!is(ahead.command(), Op::LOG_END)) return;
    while (!runsThrough() && (stage->picturesPending() || stage->picturesMove())) {
        if (rules_.linesGoOn && (scriptHasFocus() || stage->messageWindow().hasFocus())) {
            stage->maySkipThisFrame();
            if (heardWhilePicturesMove()) break;
        }
        Fiber::yield();
    }
    if (rules_.linesGoOn && !wasFinishing_) return;
    stage->stopFinishing();
    wasFinishing_ = false;
}

bool LogVoice::heardWhilePicturesMove() {
    if (services_.input->pointers.tapped() || goOnPressed()) stage->decide(true);
    else if (nextWholePressed() || stage->context().read(kLooksOnly) != 0) stage->askNextWhole();
    else return stage->finishesText();
    wasFinishing_ = false;
    return true;
}

void LogVoice::breakRun() {
    stage->context().running = false;
    stage->decide(false);
    stage->stopFinishing();
}

void LogVoice::finish(int mode, int least, int perLetter, int rest) {
    if (rules_.early) return earlyFinish(mode);
    if (marks.goesOn && !rules_.linesGoOn) return;
    ScriptVm& context = stage->context();
    if (mode < 0) {
        keepsVoice_ = true;
        mode = 0;
    } else {
        if (mode != 0) {
            const Options& options = *services_.options;
            least_ = frames(least);
            rest_ = frames(rest);
            int letters = stage->lettersOfLine();
            letters = perLetter == 0 ? letters * options.characterWait * 12 / 16 : letters * perLetter * 60 / 1000;
            readingTime_ = letters + (least == 0 ? options.baseWait * 15 : least_);
            if (readingTime_ == 0) readingTime_ = 1;
            if (startedWithParents()) {
                context.running = context.notAtEnd = false;  // until the line is over: leaveLine()
                mode_ = mode;
                if (mode == 3) stage->readyGoOnSign();
                return;
            }
            if (runsThrough() && mode_ >= 0) mode_ = mode;
        }
        if (!tasksBetween_ && wasFinishing_ && state_ == 1) {
            stage->stopFinishing();
            wasFinishing_ = false;
            stage->decide(false);
        }
    }

    state_ = 3;
    if (mode_ == 0) {
        if (least != 0 && !runsThrough()) {
            if (stage->picturesPending()) stage->commitScene();
            const bool waits = now() - began_ < static_cast<double>(frames(least)) && !services_.motion.skipping && !goOnPressed() &&
                               !services_.input->pointers.tapped();
            if (waits || (!scriptHasFocus() && !stage->messageWindow().hasFocus())) {
                context.repeat();
                stage->scriptWaits();
                return;
            }
        }
        if (context.read(kLooksOnly) == 0 && (!rules_.linesGoOn || marks.finish)) stage->pushHistory();
        if (!marks.goesOn) stage->endMessageBlock();
        else if (rules_.linesGoOn) stage->nextTextPlace();
    }
    end();
    if (mode != 0 && runsThrough() && (rules_.linesGoOn ? mode_ > 0 : mode_ >= 0)) {
        // Nobody sees the line: what leaveLine() does.
        stage->pushHistory();
        stage->nextTextPlace();
        if (!marks.goesOn) {
            if (context.read(kKeepsTexts) == 0) stage->endMessageBlock();
            stage->forgetVoiceToRepeat();
        }
    }
    mode_ = -1;
    stage->markLogTexts();
    stage->clearLineTimes();
    if (context.read(kLooksOnly) != 0) stage->askNextWhole();
}

// ---- the task -------------------------------------------------------------------------------------------------------

void LogVoice::beforeFibers() {
    if (!scriptHasFocus() && !stage->messageWindow().hasFocus()) return;
    if (!goOnPressed() && !nextWholePressed() && !services_.input->pointers.tapped() && !services_.motion.skipping) return;
    if (state_ == 1) state_ = 2;
}

void LogVoice::resetFields() {
    playLater_ = false;
    channel_ = 0;
}

void LogVoice::draw(DrawStep step) {
    if (rules_.early || step != DrawStep::Message || !scriptHasFocus() || quiet()) return;
    if (mode_ == 3 && !stage->windowHidden() && !stage->autoMode()) stage->drawGoOnSign();
}

void LogVoice::main() {
    if (!stage || !services_.sound || !services_.input || !services_.clock || !services_.options) {
        fail("Luca System: lines without a window without a stage");
    }
    if (rules_.early) return earlyMain();
    ScriptVm& context = stage->context();
    began_ = now();
    if (!endsAtOnce_ && stage->finishing()) {
        ScriptVm& ahead = stage->lookAhead();
        ahead = context;
        const int next = ahead.fetch();
        if (!is(next, Op::END) && !is(ahead.command(), Op::LOG_END)) {
            while (stage->picturesPending() || stage->picturesMove()) {
                if (rules_.linesGoOn && (scriptHasFocus() || stage->messageWindow().hasFocus()) && heardWhilePicturesMove()) break;
                Fiber::yield();
            }
        }
        if (!rules_.linesGoOn || (wasFinishing_ && !marks.goesOn)) stage->stopFinishing();
    }
    // The time of the last input: Kanon.exe 0x1401ba550, CARTAGRA.exe 0x14021bbef, LUNARiA.exe 0x1401b74d0, AIR.exe 0x1401bf170,
    // LITBUS_WIN32.exe 0x49c813; and when the line is over: 0x1401bafbf, 0x14021c83b, 0x1401b7fd9, 0x1401bfc8b, 0x49d0e5.
    stage->noteInput();
    services_.input->active = true;
    lastActive_ = now();
    if (services_.options->skipAll == 0 && !mainTextRead(context)) {
        stage->endSkipping();
    }
    context.notAtEnd = true;
    if (!marks.goesOn || rules_.linesGoOn) {
        stage->clearWindowTexts();
        if (!tasksBetween_) stage->endRestore();
        if (stage->endQuickJump()) Fiber::yield();
    }
    while (frame()) Fiber::yield();
    leaveLine();
}

bool LogVoice::frame() {
    if (stage->windowQuestion() == 3) {
        if (!stage->dialog().startedWithParents()) {
            if (stage->answer() == 1 && stage->jumpBack()) end();
            stage->endWindowQuestion();
        }
        return true;
    }
    if (endsAtOnce_) return true;  // finish() ends the task
    if (!tasksBetween_ && wasFinishing_ && mode_ != 0) {
        stage->stopFinishing();
        wasFinishing_ = false;
    }
    if (playLater_) {
        if (stage->saveLoad().startedWithParents()) return true;
        SoundChannel::Request request;
        request.id = voice_;
        request.mode = -1;
        services_.sound->voice(channel_).play(request);
        playLater_ = false;
    }
    if (!scriptHasFocus()) return true;

    if (mode_ == 0) {
        // LOG_END hasn't come yet: what the player wants is for it.
        if (services_.input->pointers.tapped() || goOnPressed()) stage->decide(true);
        if (nextWholePressed()) stage->askNextWhole();
        if (quiet()) return false;
    }
    if (mode_ == 1 && stage->context().read(kLooksOnly) == 0) {
        switch (followVoice()) {
            case Next::Over: return false;
            case Next::Wait: return true;
            case Next::Menus: break;
        }
    }
    if (mode_ == 2 || mode_ == 3 || stage->context().read(kLooksOnly) != 0) {
        if (playerGoesOn()) return false;
    }
    if (!stage->loading()) menus();
    return true;
}

// Mode 1: the line is over when its voice is, or when the player goes on.
LogVoice::Next LogVoice::followVoice() {
    if (somethingGoesOn()) lastActive_ = now();
    SoundChannel& voice = services_.sound->voice(channel_);
    if (goOnPressed() || nextWholePressed() || services_.input->pointers.tapped() ||
        (stage->lineMayBeSkipped() && services_.motion.skipping) || quiet()) {
        // (The exe also sets the voice's "since its end" back by two seconds, which nothing reads.)
        if (services_.options->keepVoice == 0) voice.fadeOutStop(8);
        if (nextWholePressed()) stage->askNextWhole();
        return Next::Over;
    }
    if (voice.busy() || (rules_.rewindSwipeHolds && stage->mayRewind() && stage->rewindSwipe())) {
        voiceHeard_ = now();
        return Next::Menus;
    }
    if (least_ > 0 && now() - began_ < static_cast<double>(least_)) {
        voiceHeard_ = now();
        return Next::Wait;
    }
    if (rest_ > 0 && now() - voiceHeard_ < static_cast<double>(rest_)) return Next::Wait;
    int gap = stage->context().read(kVoiceGap);
    if (const auto kind = services_.files ? services_.files->soundKind(voice_) : std::nullopt) {
        gap += static_cast<int>(services_.files->value(*kind, kVoiceExtraWait, voice_) * 60 / 1000);
    }
    // (The exe turns ms into frames twice for the file's own wait, so that one hardly counts.)
    return static_cast<double>(frames(gap)) <= now() - lastActive_ ? Next::Over : Next::Menus;
}

// Modes 2 and 3: the player goes on, or auto mode does when the line can have been read.
bool LogVoice::playerGoesOn() {
    const bool alone = stage->autoMode();
    if ((!alone && somethingGoesOn()) || stage->windowQuestion() != 0) lastActive_ = now();
    const int reading = alone ? readingTime_ : 0;
    const bool goesOn = goOnPressed() || nextWholePressed() || services_.input->pointers.tapped() || services_.motion.skipping ||
                        (reading != 0 && !somethingGoesOn() && static_cast<double>(reading) <= now() - lastActive_) || quiet();
    if (!goesOn) return false;
    if (nextWholePressed() || stage->context().read(kLooksOnly) != 0) stage->askNextWhole();
    return true;
}

// The keys of the message window that also work here.
void LogVoice::menus() {
    Input& input = *services_.input;
    ScriptVm& context = stage->context();
    const uint64_t stick = rules_.early ? 0 : bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight);
    const bool noKeyHeld = !input.keys.isHeld(~stick);
    // LITBUS_WIN32.exe 0x49c790: only the right button, and the log always comes from above (0x492d90(0)).
    const auto menuButton = [&] {
        const int option = services_.options->rightClick;
        return (option == 0 && input.mouse.right.clicked()) || (!rules_.early && option == 1 && input.mouse.middle.clicked());
    };
    const auto noMenus = [&] { return tasks().anyTask(TaskRule::NoMenus) || context.read(kNoMenus) != 0; };

    const int wheel = rules_.early && services_.options->wheelTurnsPages != 0 ? input.mouse.wheel : 0;
    const bool systemMenu = input.keys.isPressedAlone(Action::SystemMenu) || ((input.pointers.flicksUp() || 0 < wheel) && noKeyHeld) || menuButton();
    if (rules_.menusAsk ? !noMenus() && context.read(rules_.menuWithQuickSaves ? kNoQuickSaves : kNoSystemMenu) == 0 &&
                              (systemMenu || (!rules_.menuWithQuickSaves && stage->takeMenuWish()))
                        : systemMenu) {
        if (rules_.menusAsk && !rules_.menuWithQuickSaves) stage->takeMenuWish();  // however it was asked for, the wish is fulfilled
        stage->systemMenu().start();
        return;
    }
    SoundChannel::Request sound;
    sound.id = services_.sound->rules().openSound;
    sound.mode = -1;
    if (!rules_.early && input.keys.isPressedAlone(Action::ButtonHelp)) {
        services_.sound->system().play(sound);
        stage->openManual();
        return;
    }
    const bool log = input.keys.isPressedAlone(Action::Log) || ((input.pointers.flicksDown() || wheel < 0) && noKeyHeld);
    const bool mayLog = !tasks().anyTask(TaskRule::NoLog) && (!rules_.menusAsk || (!noMenus() && context.read(kNoLog) == 0));
    if (log && mayLog) {
        services_.sound->system().play(sound);
        const bool withKey = !rules_.early && !input.keys.isPressed(bit(Key::PadY)) && !input.pointers.flicksDown();
        stage->openLog(withKey);
        return;
    }
    otherKeys();
}

void LogVoice::otherKeys() {
    Input& input = *services_.input;
    ScriptVm& context = stage->context();
    const bool ask = rules_.menusAsk;
    if (input.keys.isPressed(Action::QuickSave) && (!ask || context.read(kNoQuickSavesQuietly) == 0)) {
        // (Not with App's debug switch 0x140583b04.)
        stage->quickSave();
        input.keys.use(input.keys.of(Action::QuickSave) & input.keys.held);
        return;
    }
    // CARTAGRA.exe asks variable 26005 already before it looks at the key, so its notice (refuseQuickLoad) never comes from
    // here.
    if (!rules_.early && input.keys.isPressed(Action::QuickLoad) && (!ask || context.read(kNoQuickSaves) == 0)) {
        if (stage->saveLoad().startedWithParents() || tasks().anyTask(TaskRule::NoMenus) || context.read(kNoMenus) != 0) return;
        if (context.read(kNoQuickSavesQuietly) != 0) return;
        if (context.read(kNoQuickSaves) == 0) stage->saveLoad().startWithMode(kQuickLoad);
        else if (ask) stage->refuseQuickLoad();
        return;
    }
    if (tasksBetween_) return;
    if ((input.keys.isHeld(Action::RewindWhileHeld) && stage->sinceRewind() >= kRewindEvery) || stage->rewindMode() ||
        (rules_.fastestRewind && input.keys.isHeld(Action::FastestRewindWhileHeld) && stage->fastestRewindDue())) {
        stage->rewind();
        if (rules_.fastestRewind) stage->restartRewindClock();
    }
}

// The line is over, the script goes on.
void LogVoice::leaveLine() {
    ScriptVm& context = stage->context();
    stage->noteInput();
    services_.input->active = true;
    if (rules_.linesGoOn) {
        if (marks.finish) stage->pushHistory();
        if (marks.goesOn) stage->nextTextPlace();
        else if (context.read(kKeepsTexts) == 0) stage->endMessageBlock();
    } else {
        stage->pushHistory();
        stage->nextTextPlace();
        if (context.read(kKeepsTexts) == 0 && (marks.undo || !marks.goesOn)) stage->endMessageBlock();
    }
    stage->goOnAfterLine();
    if (services_.options->keepVoice == 0 && !keepsVoice_) stage->sounds().stopVoices();
    keepsVoice_ = false;
    mode_ = -1;
    stage->markLogTexts();
    if (!marks.goesOn) {
        stage->clearLineTimes();
        stage->forgetVoiceToRepeat();
    }
}

// ---- LITBUS_WIN32.exe -----------------------------------------------------------------------------------------------

// 0x49c600. LOG_END has a mode only: 0 the line only goes into the log, 1 it is over with its voice, 2 when the player goes on. The
// others are kept as they are, and then nothing but a quiet run ends the line.
void LogVoice::earlyFinish(int mode) {
    ScriptVm& context = stage->context();
    const bool runs = stage->replayState() > 0;
    if (mode != 0) {
        if (startedWithParents()) {
            context.running = context.notAtEnd = false;
            mode_ = mode;
            return;
        }
        if (runs && mode_ >= 0) mode_ = mode;
    }
    if (mode_ == 0) {
        stage->decide(false);
        if (context.read(kLooksOnly) == 0) stage->pushHistory();
        stage->endMessageBlock();
    }
    end();
    if (mode != 0 && runs && mode_ >= 0) {
        stage->pushHistory();
        stage->nextTextPlace();
        if (context.read(kKeepsTexts) == 0) stage->endMessageBlock();
        stage->forgetVoiceToRepeat();
    }
    mode_ = -1;
    stage->markLogTexts();
    stage->clearLineTimes();
    if (context.read(kLooksOnly) != 0) stage->askNextWhole();
}

// 0x49c790.
void LogVoice::earlyMain() {
    if (stage->finishing()) {
        while (stage->picturesPending() || stage->picturesMove()) Fiber::yield();
        stage->stopFinishing();
    }
    stage->noteInput();
    lastActive_ = now();
    if (services_.options->skipAll == 0 && !mainTextRead(stage->context())) stage->endSkipping();
    stage->context().notAtEnd = true;
    stage->clearWindowTexts();
    stage->endRestore();
    if (stage->endQuickJump()) Fiber::yield();
    while (earlyFrame()) Fiber::yield();
    leaveLine();
}

bool LogVoice::earlyFrame() {
    stage->stopNextWhole();
    if (!scriptHasFocus()) return true;  // (or [0xa64dfc], which nothing in the exe writes)
    const Input& input = *services_.input;
    SoundChannel& voice = services_.sound->voice(0);
    const bool looksOnly = stage->context().read(kLooksOnly) != 0;
    const bool skips = services_.motion.skipping;
    if (mode_ == 0) {
        if (input.pointers.tapped() || goOnPressed()) stage->decide(true);
        if (nextWholePressed()) stage->askNextWhole();
        if (quiet()) return false;
    }
    if (mode_ == 1 && !looksOnly) {
        if (voice.busy()) lastActive_ = now();
        if (goOnPressed() || nextWholePressed() || input.pointers.tapped() || (stage->lineMayBeSkipped() && skips) || quiet()) {
            if (services_.options->keepVoice == 0) voice.stop(0);  // 0x46ba90(0)
            if (nextWholePressed()) stage->askNextWhole();
            return false;
        }
        if (!voice.busy() && now() - lastActive_ >= static_cast<double>(frames(stage->context().read(kVoiceGap)))) return false;
    }
    if (mode_ == 2 || looksOnly) {
        const bool alone = stage->autoMode();
        if ((!alone && voice.busy()) || stage->windowQuestion() != 0) lastActive_ = now();
        const int reading = alone ? readingTime_ : 0;  // 0x8bbf40, as the message window has set it last
        if (goOnPressed() || nextWholePressed() || input.pointers.tapped() || skips ||
            (reading != 0 && !voice.busy() && now() - lastActive_ >= static_cast<double>(reading)) || quiet()) {
            if (nextWholePressed() || looksOnly) stage->askNextWhole();
            return false;
        }
    }
    if (!stage->loading()) menus();
    return true;
}

// LUNARiA.exe 0x1402f9d8e to 0x1402f9e6c.
void LogVoice::endForJump() {
    stage->pushHistory();
    stage->nextTextPlace();
    if (stage->context().read(kKeepsTexts) == 0 && (marks.undo || !marks.goesOn)) stage->endMessageBlock();
    if (services_.options->keepVoice == 0 && !keepsVoice_) stage->sounds().stopVoices();
    keepsVoice_ = false;
    mode_ = -1;
    stage->markLogTexts();
    if (!marks.goesOn) {
        stage->clearLineTimes();
        stage->forgetVoiceToRepeat();
    }
    end();
}

}  // namespace nyan::luca
