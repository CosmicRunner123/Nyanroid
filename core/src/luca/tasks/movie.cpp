#include "nyan/luca/tasks/movie.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_output.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

namespace {

constexpr EngineVar kVarMovieLevel{30023};   // sixteenths added to the film's level
constexpr EngineVar kVarSceneGoes{30025};    // CARTAGRA.exe, SummerPocketsRB.exe: the scenario's picture goes in so many ms when the film begins
constexpr EngineVar kVarAfterFilmA{26003};   // both are 0 again when the task closes (Kanon.exe 0x1402d4580)
constexpr EngineVar kVarAfterFilmB{26038};

constexpr int kBlackPicture = 0xfde9;       // the picture "nothing" (Kanon.exe 0x1402d3fd7)
constexpr int kCoverPicture = 0xfdee;       // the solid the cover is drawn with when there is no such solid as the picture
constexpr int kWhiteCover = 0xfde8;         // AIR.exe: the solid for its white film
constexpr uint64_t kCancelKeys = 0x4000800004000;  // B, Esc, X
constexpr uint64_t kDecideKey = 0x2000;            // Enter, pad A
constexpr uint64_t kEarlyDecideKeys = 0x200002000;  // and Space: LITBUS_WIN32.exe 0x50e56a
constexpr int kEnd = 0x19;                  // the script's END
constexpr int kPassedOver = 0x7a;           // a command the look-ahead at the film's end passes over

constexpr uint32_t kWhite = 0xffffffff;
constexpr float kWhiteWait = 60.0f;         // AIR.exe 0x14049ce28: units before the white goes
constexpr int kWhiteFall = 60;              // AIR.exe: 0x42700000

void yield() { Fiber::yield(); }

// Without regard to the case of A to Z, as the exes compare names.
bool sameName(std::string_view a, std::string_view b) {
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return low(x) == low(y); });
}

}  // namespace

// The four readable exes, slot 12 against Kanon.exe's with qd.py; the offsets in the comments below are Kanon.exe's.
MovieTaskRules movieTaskRulesFor(const ExeImage& exe, LucaGame game) {
    MovieTaskRules rules;
    switch (game) {
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x1402b3b20
            rules.clearsVariables = false;
            break;
        case LucaGame::Kanon:
            break;
        case LucaGame::Lunaria:
            rules.holdsMessages = rules.screenOpensAtOnce = true;
            rules.sceneGroups = 9;
            break;
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x1402d99d0: CARTAGRA.exe's, with the music's volume
            rules.holdsMessages = rules.screenOpensAtOnce = true;
            rules.underScene = rules.framesWhileOpening = true;
            break;
        case LucaGame::Air:
            rules.holdsMessages = rules.screenOpensAtOnce = rules.waitsForCover = true;
            rules.sceneGroups = 9;
            // The name is read from the exe, so only of a build whose addresses are known; another one goes without the white.
            if (identifyExe(exe).knownBuild) rules.whiteFilm = 0x14048ef00;
            break;
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x14030cfe0: the videos' volume holds while it fades out, too
            rules.videoVolumeFades = true;
            [[fallthrough]];
        case LucaGame::Cartagra:
            rules.holdsMessages = rules.screenOpensAtOnce = true;
            rules.underScene = rules.framesWhileOpening = rules.videoVolume = true;
            break;
        case LucaGame::SummerPocketsRB:
            // guess: as CARTAGRA.exe, not checked in SummerPocketsRB.exe. Data: slots 11, 14, 26 and 28 (0x14031b5e0, 0x14031b770, 0x14031dc20,
            // 0x14031d9a0) are as long as CARTAGRA.exe's and as no other exe's, among them the one that doesn't wait before the first
            // picture is there; a scenario sets variable 30025 in front of a film; and its options have no volume for videos.
            rules.holdsMessages = rules.screenOpensAtOnce = true;
            rules.underScene = rules.framesWhileOpening = true;
            break;
        case LucaGame::LittleBusters:
            rules.early = rules.framesWhileOpening = true;
            rules.fixedLevel = 0x7000;
            rules.stopsEffects = false;
            rules.sceneGroups = 5;
            break;
        case LucaGame::Loopers:
            // guess: as Kanon.exe, not checked in LOOPERS.exe. Data: slot 14 (0x1402779b0) is as long as Kanon.exe's, 657 bytes; the three
            // that keep the mark for `holdsMessages` there have 13 more. The groups are LUNARiA.exe's, as in all of this game.
            rules.sceneGroups = 9;
            break;
        case LucaGame::Unknown:
            rules.holdsMessages = rules.screenOpensAtOnce = true;
            rules.sceneGroups = 9;
            break;
    }
    return rules;
}

// Kanon.exe 0x1402d1e70, AIR.exe 0x1402d0ca0, LUNARiA.exe 0x1402b3310, CARTAGRA.exe 0x140335110.
Movie::Movie(Engine& engine) : Task(*engine.tasks), engine_(engine), rules_(movieTaskRulesFor(*engine.exe, engine.game)) {
    level_.put(-1);
    rule(TaskRule::Selection) = true;   // +0xda7
    rule(TaskRule::NoSkipping) = true;  // +0xda8
    rule(TaskRule::NoMenus) = true;     // +0xdb7
}

Movie::~Movie() {
    closePlayer();
}

// Kanon.exe 0x1402d2230, the same in the other three.
void Movie::play(const Command& command) {
    if (engine_.script().jumping()) return;
    command_ = command;
    if (command_.skipFrames < 0) command_.skipFrames = engine_.style->movieSkipDelay;
    byScript_ = true;
    start();
}

// Written out in Kanon.exe 0x140322df0 and 0x14007e690.
void Movie::play(std::string_view name, float volume, int32_t after) {
    if (engine_.script().jumping()) return;
    command_ = {};
    command_.name = std::string(name);
    command_.skipFrames = engine_.style->movieSkipDelay;
    command_.picture = after;
    command_.kind = 4;
    command_.volume = volume;
    byScript_ = false;
    start();
}

// Slot 11. Kanon.exe 0x1402d21e0.
void Movie::init() {
    level_.put(-1);
}

// Slot 14. Kanon.exe 0x1402d22e0.
void Movie::onStart() {
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    shown_ = false;
    takesInput = true;
    engine_.tasks->findActive();
    whiteFilm_ = rules_.whiteFilm != 0 && sameName(command_.name, engine_.exe->string(rules_.whiteFilm));  // AIR.exe 0x1402d1110
    // The message window is there, not fading in with a delay, and not fading at all: it closes, at once while texts are skipped.
    const ImageRef& box = window.window;
    const bool there = box.stateNow() != -1 && box.visible;
    if (there && (box.alpha.state != Fader<int>::Rising || box.alpha.delay == 0.0f) && !box.fades()) {
        window.close(script.mayShorten() ? 0 : 0x78, false);
    }
    drawn_ = 0;                // +0x5670
    stopped_ = false;          // +0x5690
    overCapture = false;       // +0x5691
    menu_ = 0;                 // +0x56a0
    jumpsOn_ = jumpsBack_ = false;  // +0x56a4, a5
    jumped_ = false;           // +0x56a6
    goOnSkips_ = false;        // +0x56a8, a9
    lastMouse_ = 0;            // +0x56ac = [0x1405216c4]: nothing reads it
    Keys& keys = engine_.input->keys;
    keys.used |= keys.held;
    Pointer& first = engine_.input->pointers[0];
    if (first.down || first.tap || first.flick.x != 0.0f || first.flick.y != 0.0f) first.used = true;
    if (!goOnSkips_) script.marks.windowBusy = 1;
    endsNow_ = false;          // +0x56aa; +0x56a7 goes to 0 with it and is never read
    script.marks.skipAsked = false;
    resetsScene_ = script.startedWithParents();
    if (resetsScene_) script.context().notAtEnd = false;
    cover_.put(0);
    if (rules_.holdsMessages) filmRan_ = script.marks.filmRuns;
    // (Here the exe starts a thread that counts the display's pictures while the film runs, 0x140264240 with the locked number
    // 0x1415060b8: the port's MoviePlayer goes by the frame clock.)
}

// Slot 28. Kanon.exe 0x1402d4310; CARTAGRA.exe 0x140337750 doesn't wait before the first picture is there.
void Movie::beforePresent() {
    if (!playerOpen()) return;
    if (rules_.framesWhileOpening && opening_) return;
    player_->waitUntilDue();
}

// Slot 18. Kanon.exe 0x1402d4360, CARTAGRA.exe 0x1403377b0 (steps 0 and 8), LUNARiA.exe 0x1402b58d0 (1 and 7), AIR.exe 0x1402d3540.
void Movie::draw(DrawStep step) {
    Canvas& canvas = *engine_.canvas;
    if (step == (rules_.underScene ? DrawStep::Backdrop : DrawStep::Scene)) {
        if (!shown_) return;
        canvas.setDepth(1);
        drawPicture();
        if (firstDrawn_) drawnAt_ = engine_.clock->now();  // +0x5676, +0x5668: nothing sets the first
    } else if (step == DrawStep::MessageOver) {
        cover_.stepsWhenRead = false;
        const int state = cover_.step(engine_.motion, engine_.motionRules, 1);
        if (state == 0) return;
        // AIR.exe 0x1402d3540: the white film's cover is this solid, whatever picture the command names.
        const int picture = whiteFilm_ ? kWhiteCover : command_.picture;
        const int value = cover_.value();
        const auto alpha = static_cast<uint8_t>(value);
        const float w = static_cast<float>(width), h = static_cast<float>(height);  // +0xc70, +0xc74
        if (whiteFilm_ || canvas.solid(picture)) {  // (without that solid AIR.exe draws nothing)
            canvas.fillSolid(picture, alpha, 0.0f, 0.0f, w, h);
        } else if (picture == 0) {
            canvas.fillRectAtTask(0.0f, 0.0f, w, h, static_cast<uint32_t>(value > 0xff ? 0xff : value) << 24, 1);
        } else {
            canvas.fillSolid(kCoverPicture, alpha, 0.0f, 0.0f, w, h);
        }
    }
}

// Kanon.exe 0x1402ac470: the whole picture over the task's whole size (+0xc70, +0xc74) with the "yuv" effect.
void Movie::drawPicture() {
    if (!player_ || !player_->started()) return;
    Canvas& canvas = *engine_.canvas;
    const Texture& picture = pictures_[static_cast<size_t>(player_->shown())];
    if (!canvas.select(&picture, true, kModeYuv, false)) return;
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    const float u = static_cast<float>(picture.width) * canvas.uScale(), v = static_cast<float>(picture.height) * canvas.vScale();
    const float z = canvas.baseZ();
    const uint32_t at = canvas.allocate(4 * sizeof(TextureVertex));
    const std::array<TextureVertex, 4> corners{{{0, 0, kWhite, 0, 0, z}, {u, 0, kWhite, w, 0, z}, {0, v, kWhite, 0, h, z}, {u, v, kWhite, w, h, z}}};
    for (size_t i = 0; i < corners.size(); ++i) canvas.put(at + static_cast<uint32_t>(i * sizeof(TextureVertex)), corners[i]);
    canvas.drawQuads(at);
}

// Slot 25. Kanon.exe 0x1402d44e0.
void Movie::onEnd() {
    // +0x1908: a fader of the base (cTask +0x18d8) that isn't rising with a delay and isn't off goes off.
    if (playerOpen()) {
        player_->stop();
        closePlayer();
    }
}

// Slot 26. Kanon.exe 0x1402d4580, CARTAGRA.exe 0x1403379c0, LUNARiA.exe 0x1402b5af0, AIR.exe 0x1402d39a0.
void Movie::resetFields() {
    // (The thread of onStart() ends: 0x1415060b8 = 1.)
    level_.put(-1);
    frames_ = -1;  // +0x57d8
    holdsLoader = false;
    Script& script = engine_.script();
    if (!rules_.early && rules_.clearsVariables) {  // LITBUS_WIN32.exe 0x50f070 and HarmoniaFHD.exe 0x1402b5ac0 touch no variable
        script.setVariable(kVarAfterFilmA, 0);
        script.setVariable(kVarAfterFilmB, 0);
    }
    if (rules_.underScene) script.setVariable(kVarSceneGoes, 0);
    if (rules_.holdsMessages) script.marks.filmRuns = filmRan_;
}

// Slot 55. Kanon.exe 0x1402d4720.
void Movie::onJump() {
    if (!startedWithParents()) return;
    stop();
    jumped_ = true;
}

// if ([+0xe68] != 0) [+0xe68] = -1; +0x5660 = 0; +0x5690 = 1: written out wherever the film is ended.
void Movie::stop() {
    if (player_) player_->stop();
    stopped_ = true;
}

void Movie::closePlayer() {
    if (!player_) return;
    player_->close();
    player_.reset();
    if (engine_.host) {
        if (engine_.canvas) engine_.host->run(engine_.canvas->takePasses());
        for (Texture& t : pictures_) {
            if (t.id != 0) engine_.host->destroyPicture(t.id);
            t = {};
        }
    }
}

// state 2, and no parent, or one it doesn't follow, or 0x1400c5c20: written out all over the exe's function.
bool Movie::scriptLive() { return engine_.script().startedWithParents(); }

// Kanon.exe 0x14015a960 with the main context's text number (0x1414d1df8).
bool Movie::read() {
    return mainTextRead(engine_.script().context());
}

// ---- slot 12. Kanon.exe 0x1402d2580 (7556 bytes), CARTAGRA.exe 0x1403357b0, LUNARiA.exe 0x1402b3ab0, AIR.exe 0x1402d1590 --------

void Movie::main() {
    fading_ = false;
    opening_ = true;  // CARTAGRA.exe +0x5c4c
    quiet();
    waitForScene();
    prepareSounds();
    if (open()) run();
    leave();
}

// The message window has closed, nothing skips any more, the sounds are as the command wants them.
void Movie::quiet() {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    MessageWin& window = engine_.messageWin();
    // (A text object at 0x141635b88 is emptied first; no code of the exe fills it.)
    while (window.startedWithParents() && window.window.fades()) yield();
    const bool skipped = script.mayShorten();
    script.stopSkipping();
    if (skipped) yield();
    script.stopSkipping();
    // CARTAGRA.exe: not when variable 30025 keeps the scene under the film.
    if (!(rules_.underScene && script.variable(kVarSceneGoes) != 0) && screen.opening()) screen.endOpening();
    if (command_.sounds == 0) {
        for (int i = 0; i < SoundPlayer::kVoices; ++i) engine_.sound->voice(i).stop(0);
    }
    if (command_.sounds != 1) engine_.scriptSounds().stopMusic(0, false);
    // Here the exe reads the pictures "movie/<name>", "movie/<name>_en" and "movie/<name>_zc" (0x1402d47e0 makes the names)
    // and never uses them; left out (sound.md 9.3).
    if (command_.picture != 0) screen.askForPicture(command_.picture);
}

// Choices have closed, the loader has nothing left to read and the player isn't looking at the picture alone.
void Movie::waitForScene() {
    holdsLoader = true;
    if (command_.name.empty()) return;
    for (;;) {
        SelectWin& choices = engine_.selectWin();
        if (!(choices.startedWithParents())) {
            if (engine_.loader->resting() && !engine_.images->lookingAtCg) return;
        }
        yield();
    }
}

void Movie::prepareSounds() {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    Loader& loader = *engine_.loader;
    if (rules_.holdsMessages && !engine_.style->value261f) script.marks.filmRuns = true;
    // (+0xda4 = 1; the player's +0x960 and +0xa40, +0x5678 and +0x567c = 0.)
    drawnAt_ = engine_.clock->now();
    for (int id : command_.effects) {
        if (id == 0) continue;
        if (const auto kind = engine_.files->soundKind(id)) loader.request(*kind, id);
    }
    if (overCapture) {
        takesInput = false;
        engine_.tasks->findActive();
    }
    // (SetThreadExecutionState(2), here and in every turn: the display stays on. The host's business.)
    script.noteInput();
    if (command_.sounds != 1) {
        engine_.scriptSounds().stopVoices();
        while (engine_.sound->music().busy()) yield();
    }
    for (int id : command_.effects) {
        if (id == 0) continue;
        for (;;) {
            const auto kind = engine_.files->soundKind(id);
            if (kind && loader.loaded(*kind, id)) break;
            yield();
        }
    }
    if (!overCapture) {
        if (!(rules_.underScene && script.variable(kVarSceneGoes) != 0)) {
            screen.forgetOldPicture();
            screen.keepOldPicture(true, false);
        }
    } else {
        screen.capture().visible = false;  // +0x5698 -> 0x1410441f0, its +0x118c
    }
    // (0x1402a1190 lets go of the textures nobody uses; the thread's priority goes up to 2 until the film is over.)
    Input& input = *engine_.input;
    cursorGoes_ = !(input.mouse.cursorMode == 0 && input.pointers.isMouse);
    input.setCursor(1);
}

// Kanon.exe 0x1402a8400 and what follows it up to the first advance().
bool Movie::open() {
    SoundMixer* mixer = engine_.host ? dynamic_cast<SoundMixer*>(&engine_.host->soundOutput()) : nullptr;
    auto player = std::make_unique<MoviePlayer>(*engine_.clock, mixer, movieRulesFor(engine_.game));
    const std::string path = engine_.files->moviePath(command_.name, engine_.language, engine_.options->lowResolutionMovies == 1,
                                                      engine_.game == LucaGame::SnowGlobe && engine_.options->own.size() > 3 && engine_.options->own[3] != 0);
    std::shared_ptr<const RandomAccessFile> file = engine_.files->folder().open(path);
    if (!file || !player->open(std::move(file))) return false;
    player_ = std::move(player);
    for (Texture& t : pictures_) {
        t = {};
        t.id = engine_.textures->newNumber();
        t.width = static_cast<int16_t>(player_->width());
        t.height = static_cast<int16_t>(player_->height());
        engine_.host->createPicture(t.id, t.width, t.height, t.format, nullptr);
    }
    losses_ = engine_.textures->losses();
    number_ = -1;
    if (const auto n = engine_.files->findMovie(command_.name)) number_ = *n;
    for (size_t i = 0; i < command_.effects.size(); ++i) {
        if (command_.effects[i] == 0) continue;
        SoundChannel::Request request;
        request.id = command_.effects[i];
        request.mode = -1;
        request.volume = 1.0f;  // 0x1404a53c8
        engine_.sound->effect(static_cast<int>(i)).play(request);
    }
    setLevel(false);
    // (The exe's demultiplexer is called 34 times here, 0x1402ab530: WebmStream reads ahead by itself.)
    engine_.clock->countNextAsOne();
    return true;
}

void Movie::run() {
    MessageWin& window = engine_.messageWin();
    Input& input = *engine_.input;
    int turnsInFrame = 0;
    while (player_->advance()) {
        takePicture();
        if (engine_.style->value261f) {
            if (window.question == MessageWin::kNoQuestion) window.askToJump();
            if (window.quiet) stop();
        }
        if ((input.mouse.cursorMode == 0 && input.pointers.isMouse) || (input.mouse.moved && !input.mouse.ignorePosition)) cursorGoes_ = false;
        if (player_->taken() < 1) {
            // Before the first picture the exe keeps the frame: Sleep(1) and again. CARTAGRA.exe gives the frame away.
            // (fitted: so does this after a while, as the sound the film waits for may need frames to pass: no device plays it,
            // or the pictures are being recorded.)
            if (rules_.framesWhileOpening || ++turnsInFrame > 200) {
                turnsInFrame = 0;
                yield();
            } else {
                engine_.clock->time().sleep(1);
            }
            continue;
        }
        opening_ = false;
        if (endsNow_) stop();
        if (!frame()) continue;
        if (rules_.underScene) clearScene();
        shown_ = player_->started();  // the player's +0x409
        ++frames_;
        yield();
    }
}

// The planes the last advance() took go into the picture that is not on show.
void Movie::takePicture() {
    const MoviePlanes* planes = player_->takeNew();
    const bool lost = losses_ != engine_.textures->losses();  // the device's pictures are gone (TextureStore::restore())
    if (lost) {
        losses_ = engine_.textures->losses();
        for (const Texture& t : pictures_) engine_.host->createPicture(t.id, t.width, t.height, t.format, nullptr);
        planes = player_->planes();  // both get the last picture that was taken, so that the one on show is not empty
    }
    if (!planes) return;
    engine_.host->run(engine_.canvas->takePasses());
    EngineHost::MoviePlanes view;
    view.width = planes->width, view.height = planes->height;
    view.y = planes->y, view.u = planes->u, view.v = planes->v;
    view.yPitch = planes->yPitch, view.uPitch = planes->uPitch, view.vPitch = planes->vPitch;
    for (int i = 0; i < 2; ++i)
        if (lost || i == player_->newest()) engine_.host->updateMoviePicture(pictures_[static_cast<size_t>(i)].id, view);
}

// One turn with a picture: the player's keys while nothing fades, else the level. Always true: the turn ends with a frame.
bool Movie::frame() {
    if (!fading_) {
        level_.look(engine_.motion, engine_.motionRules);
        if (level_.value() < 0) {
            followInput();
            return true;
        }
    }
    setLevel(fading_);
    if (fading_) {
        cover_.look(engine_.motion, engine_.motionRules);
        if (!cover_.busy()) stop();
    }
    return true;
}

// Kanon.exe 0x1402d3320 to 0x1402d37a0.
void Movie::followInput() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    // The film has the input, or the script has, or it is not the script's film.
    if (!(hasFocus() || script.hasFocus() || !byScript_)) return;
    if (menu_ != 0) return;
    const bool live = scriptLive();
    const int kind = command_.kind;
    const bool cancel = input.keys.isPressed(kCancelKeys) || (!live && !rules_.early && input.mouse.right.pressed && !input.mouse.right.used);
    if (cancel && kind != 0 && !(!rules_.early && (kind == 1 || kind == 2) && !read())) {
        skip();
        if (goOnSkips_) script.setRunMode(RunMarks::kNextWhole);  // 0x14008bdc0; nothing sets +0x56a8
        return;
    }
    const bool decide = goOnSkips_ ? input.keys.isPressed(Action::GoOn) : input.keys.isPressed(rules_.early ? kEarlyDecideKeys : kDecideKey);
    if (decide || input.pointers.tapped(0)) {
        bool may = true;
        const bool everybody = rules_.early ? kind == 2 : kind == 4 || kind == 5;
        if (live && !everybody) {
            if (kind == 1 && !rules_.early) {
                may = read();
            } else if (kind == 2) {
                may = false;
            } else {
                const int option = engine_.options->skipAll;  // 0x140514ce4
                may = option == 1 || (option == 0 && read());
            }
        }
        if (may && kind != 0) {
            skip();
            return;
        }
    }
    if (goOnSkips_ && live) {
        // Nothing sets +0x56a8, so the exe never comes here: skipping or a rewind that begins ends the film and the script's
        // place counts as left.
        if (script.mayShorten() || script.marks.finishText != 0) {
            stop();
        } else if (scriptLive() && (script.rewindBegins() || script.restoring || script.fromSave) &&
                   !input.keys.isHeld(Action::SkipWhileHeld)) {
            stop();
            jumped_ = true;
        }
    }
}

// The player skips it: it fades to the cover in skipFrames, or ends at once.
void Movie::skip() {
    if (command_.skipFrames == 0 || rules_.early) {
        stop();
        return;
    }
    fading_ = true;
    cover_.put(255);
    cover_.rise(command_.skipFrames);
    if (engine_.sound->music().busy()) engine_.sound->music().stop(command_.skipFrames);  // edx is still the frames
}

// Kanon.exe 0x1402d30b0 and 0x1402d37ad (sound.md 9.6): movieGain() is the arithmetic.
void Movie::setLevel(bool fading) {
    if (rules_.fixedLevel != 0) {  // LITBUS_WIN32.exe 0x50e37f, 0x504c70
        MovieLevel level;
        level.music = std::min(rules_.fixedLevel * engine_.sound->settings.music / optionsRulesFor(engine_.game, 0, 1).defaults.musicVolume, 0x7fff);
        level.musicDefault = 0x8000;  // it is worked out already
        level.master = engine_.sound->settings.master;
        player_->setGain(movieGain(level));
        return;
    }
    const OptionsRules options = optionsRulesFor(engine_.game, 0, 1);
    MovieLevel level;
    // CARTAGRA.exe: the videos' volume at the start, the music's while it fades out.
    level.music = rules_.videoVolume && (!fading || rules_.videoVolumeFades) ? engine_.options->videoVolume : engine_.sound->settings.music;
    level.musicDefault = options.defaults.musicVolume;
    level.variable = engine_.script().variable(kVarMovieLevel);
    const std::vector<int>& table = engine_.sound->settings.movieQuarterDb;
    if (number_ >= 0 && static_cast<size_t>(number_) < table.size()) level.quarterDb = table[static_cast<size_t>(number_)];
    level.operand = command_.volume;
    level.master = engine_.sound->settings.master;
    if (fading) {
        cover_.look(engine_.motion, engine_.motionRules);
        level.fadeAlpha = cover_.value();
    }
    level_.look(engine_.motion, engine_.motionRules);
    level.fade = level_.value();
    player_->setGain(movieGain(level));
}

// CARTAGRA.exe 0x14033698b: with variable 30025 the scenario's pictures go when the film has its first picture.
void Movie::clearScene() {
    const int ms = engine_.script().variable(kVarSceneGoes);
    if (ms == 0 || shown_ || !player_->started()) return;
    Screen& screen = engine_.screen();
    if (!screen.anythingPending()) {
        for (int group = 0; group < 8; ++group) {
            for (int index = 0; index < 10; ++index) screen.initPicture(group, index);
        }
    }
    screen.startDraw(ms * 60 / 1000, 0, -1, -1, -1, false);
}

// From the end of the pictures on. Kanon.exe 0x1402d3b50.
void Movie::leave() {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    App& app = engine_.app();
    if (player_) closePlayer();
    // (The thread's priority is as before.)
    for (size_t i = 0; i < command_.effects.size() && rules_.stopsEffects; ++i) {
        if (command_.effects[i] != 0) engine_.sound->effect(static_cast<int>(i)).stop(0);
    }
    if (rules_.screenOpensAtOnce) screen.filmIsOn = true;
    // +0x56a0, which nothing sets: 1 and 2 would wait for the dialog's answer to "next choice" and "last choice".
    if (menu_ != 0) {
        Dialog& dialog = engine_.dialog();
        for (;;) {
            const bool closed = !(dialog.startedWithParents());
            if (menu_ == 1 && closed) {
                menu_ = 0;
                if (dialog.answer == 1) stopped_ = jumpsOn_ = true;
                menu_ = 2;  // the exe goes on into the second test with what it had
            }
            if (menu_ == 2 && closed) {
                menu_ = 0;
                if (dialog.answer == 1) jumpsBack_ = stopped_ = true;
            }
            if (menu_ == 0) break;
            yield();
        }
    }
    // The fades over everything are over (AIR.exe: its own cover, too).
    for (;;) {
        app.whiteOver().look(engine_.motion, engine_.motionRules);
        bool busy = app.whiteOver().busy();
        if (!busy) {
            app.blackOver().look(engine_.motion, engine_.motionRules);
            busy = app.blackOver().busy();
        }
        if (!busy && rules_.waitsForCover) {
            cover_.look(engine_.motion, engine_.motionRules);
            busy = cover_.busy();
        }
        if (!busy) break;
        yield();
    }
    holdsLoader = false;

    bool drawStarted = false;
    if (scriptLive() && !jumped_) {
        if (overCapture) {
            screen.forgetOldPicture();
            screen.keepOldPicture(true, false);
            shown_ = false;
            return;
        }
        shown_ = false;
        if (command_.picture != 0) {
            // The picture after it is in memory: Screen's list (+0x222d30) with this one file, if there is such a picture.
            for (;;) {
                if (command_.picture < 65000 && engine_.files->has(FileKind::Images, command_.picture)) screen.files.add(FileKind::Images, command_.picture);
                const bool there = screen.files.requestOnly(*engine_.loader);
                screen.files.clear(*engine_.loader);
                if (there) break;
                yield();
            }
        }
        if (resetsScene_) {
            script.commands().initPictures(script.context(), -1, -1);
            for (int group = 0; group < rules_.sceneGroups; ++group) script.commands().initPictures(script.context(), group, -1);
        }
        if (command_.picture != 0 && resetsScene_) {
            // IMAGELOAD 0, 0 with the picture, everything else as the command leaves it out; the picture counts as seen.
            // IMAGELOAD's other operands are all 0 here. DRAW: edx 0, r9d -1, on the stack -1, -1 and a byte 0; r8d is not set
            // by the caller, and the function doesn't read it.
            script.commands().loadPicture(script.context(), 0, 0, command_.picture, 0, 0, 0.0f, 0.0f, 0, false);
            script.markCgSeen(command_.picture);  // 0x140078df0
            screen.startDraw(0, 0, -1, -1, -1, false);
            drawStarted = true;
        }
    } else if (!byScript_) {
        screen.transition.oldSide = Screen::kStill;
    }
    if (!drawStarted) screen.showPicture(command_.picture == 0 ? kBlackPicture : command_.picture, 1);

    if (rules_.whiteFilm != 0 && fading_) whiteGoes();
    if (resetsScene_ && !jumped_) scriptGoesOn();
    if (!goOnSkips_) {
        if (script.marks.runMode == RunMarks::kNextWhole) script.noteRunModeOver();
        script.marks.runMode = RunMarks::kNone;
    }
    script.marks.windowBusy = -1;
    level_.put(-1);
    script.noteInput();
    restoreCursor();
    // The cover goes, unless it still waits to rise.
    if (cover_.state == Fader<int>::Rising ? cover_.delay == 0.0f : cover_.state != Fader<int>::Off) cover_.switchOff();
}

// AIR.exe 0x1402d3180: after its white film was skipped, the white stays for 60 units and goes in 60 frames.
void Movie::whiteGoes() {
    if (!whiteFilm_) return;
    for (float left = kWhiteWait - static_cast<float>(engine_.clock->units()); left > 0.0f;
         left = static_cast<float>(static_cast<double>(left) - engine_.clock->units())) {
        yield();
    }
    if ((cover_.state != Fader<int>::Rising || cover_.delay == 0.0f) && cover_.state != Fader<int>::Off) cover_.fall(kWhiteFall);
    for (;;) {
        cover_.look(engine_.motion, engine_.motionRules);
        if (!cover_.busy()) break;
        yield();
    }
}

// The script runs again. What the message window does is decided by what comes next: Kanon.exe 0x1402d3fee.
void Movie::scriptGoesOn() {
    Script& script = engine_.script();
    MessageWin& window = engine_.messageWin();
    script.context().notAtEnd = true;
    Context walker(script.context());
    bool ends = true;
    for (;;) {
        if (!walker.started) break;
        const int command = walker.fetch();
        if (command == kEnd) break;
        const bool own = walker.runOwn();
        if (!own && walker.command() != kPassedOver) {
            ends = false;
            break;
        }
    }
    if (jumpsOn_) {
        script.startJump(1);
    } else if (jumpsBack_) {
        script.jumpBack();  // LUNARiA.exe: its 0x140205ce0 with 1
    } else if (ends) {
        window.end();
    } else {
        window.start();
    }
    if (scriptLive()) {
        const Context& c = script.context();
        engine_.scriptMachine().readFlags.mark(c.scriptNumber(), c.textNumber);
        script.lastNumber = script.lastScript = -1;  // 0x1414dffec, f0
    }
}

// Kanon.exe 0x1402d4170: the mouse cursor is as it was before the film.
void Movie::restoreCursor() {
    Input& input = *engine_.input;
    if (cursorGoes_) {
        input.hideCursor();
        return;
    }
    // Written out in the exe: the mode 0, WM_APP to the window, the cursor's place read again, "the first pointer is the
    // mouse", and the mouse is the device in use if any was.
    input.setCursor(0);
    input.pointers.isMouse = true;
}

}  // namespace nyan::luca
