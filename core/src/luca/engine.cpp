#include "nyan/luca/engine.hpp"

// One running game: what the exe's cMainThread slot 1 does (Kanon.exe 0x1402b7310, CARTAGRA.exe 0x14031b270, LUNARiA.exe
// 0x1402a1310, AIR.exe 0x1402b68b0). Its first part, up to the loop at 0x1402b89d0, is the constructor; one turn of the loop is
// frame(), whose order is task.cpp's runFrame() and whose other parts are the FrameHost here.
//
// Left out of the exe's start: the command line, Steam, the window, the display's modes and the 128 MB heap; the four caches
// (0x14008b2e0) are the Loader's room.

#include <algorithm>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/loader_sounds.hpp"
#include "nyan/luca/movie_player.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/texture_store.hpp"
#include "tasks/registry.hpp"

namespace nyan::luca {

namespace {

// How input ends a running skip mode, in the main loop before the tasks run (framework.md 6.7.2).
struct SkipEndRules {
    // Kanon.exe (0x1402b9190 on): skip and rewind mode end together, and the keys of the actions 5 and 7 count as used.
    // LUNARiA.exe (0x1402a2ea3 on), AIR.exe (0x1402b85f3 on) and CARTAGRA.exe: the two fastest modes end with them, and the
    // keys of the actions 5, 7, 9, 0xb, decide and cancel are used.
    bool fastestModes = false;
    // The second block, for the asked skip mode: the actions whose keys are used up. Kanon.exe 5 and 7, LUNARiA.exe and
    // AIR.exe 5 and 9, CARTAGRA.exe 5, 7 and 9.
    std::vector<Action> askedUses = {Action::SkipSwitch, Action::FastestSkipSwitch};
    // CARTAGRA.exe: a click that ends the asked skip mode does so only after the frame's tasks have run, may open the system
    // menu, and does not count on a linked word of the message. TODO: CARTAGRA.exe 0x14031b270, the second block (framework.md
    // 6.7.2); its clicks are handled as Kanon.exe's until then.
    bool clickEndsLater = false;

    static SkipEndRules kanon() { return {}; }
    static SkipEndRules lunaria() { return {true, {Action::SkipSwitch, Action::RewindSwitch}, false}; }
    static SkipEndRules air() { return lunaria(); }
    static SkipEndRules cartagra() { return {true, {Action::SkipSwitch, Action::FastestSkipSwitch, Action::RewindSwitch}, true}; }
};

SkipEndRules skipEndRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Cartagra: return SkipEndRules::cartagra();
        case LucaGame::SummerPocketsRB: return SkipEndRules::cartagra();  // not checked in SummerPocketsRB.exe
        case LucaGame::Lunaria: return SkipEndRules::lunaria();
        case LucaGame::Loopers: return SkipEndRules::lunaria();  // not checked in LOOPERS.exe. guess: the nearest in age
        case LucaGame::Air: return SkipEndRules::air();
        default: return SkipEndRules::kanon();
    }
}

std::shared_ptr<ScriptLibrary> openScripts(const GameFiles& files) {
    const PakArchive* pak = nullptr;
    int first = 0;
    for (const GameFiles::Archive& archive : files.archives()) {
        if (archive.kind == FileKind::Scripts && toLowerAscii(archive.path) == "files/script.pak") {
            pak = archive.pak.get();
            first = static_cast<int>(archive.firstId);
        }
    }
    if (!pak) fail("Luca System: SCRIPT.PAK is not among the archives");
    std::vector<std::string> names;
    for (const PakEntry& entry : pak->entries()) names.push_back(entry.name);
    return std::make_shared<ScriptLibrary>(names, first, [&files, first](size_t i) { return files.read(FileKind::Scripts, first + static_cast<int>(i)); });
}

MotionRules motionRulesOf(LucaGame game) {
    switch (game) {
        case LucaGame::Cartagra: return MotionRules::cartagra();
        case LucaGame::SummerPocketsRB: return MotionRules::summerPockets();
        case LucaGame::Lunaria: return MotionRules::lunaria();
        case LucaGame::Air: return MotionRules::air();
        case LucaGame::Loopers: return MotionRules::loopers();
        default: return MotionRules::kanon();
    }
}

ScriptDialect dialectFor(LucaGame game) {
    switch (game) {
        case LucaGame::Cartagra: return ScriptDialect::cartagra();
        case LucaGame::SummerPocketsRB: return ScriptDialect::summerPockets();
        case LucaGame::Lunaria: return ScriptDialect::lunaria();
        case LucaGame::Air: return ScriptDialect::air();
        case LucaGame::Loopers: return ScriptDialect::loopers();
        default: return ScriptDialect::kanon();
    }
}

}  // namespace

struct Engine::State final : TaskHost, FrameHost {
    explicit State(Engine& engine) : e(engine) {}

    Engine& e;
    EngineSetup setup;
    SystemTime systemTime;
    TimeSource* time = nullptr;
    SkipEndRules skipEnd;

    // In the order they are made; they end the other way round.
    std::unique_ptr<GameFiles> gameFiles;
    std::unique_ptr<Canvas> canvas;
    std::unique_ptr<FrameClock> clock;
    std::unique_ptr<Input> input;
    std::unique_ptr<TaskList> taskList;
    std::unique_ptr<Loader> loader;
    std::unique_ptr<TextureStore> textures;
    std::unique_ptr<Style> style;
    OptionsRules optionRules;
    std::unique_ptr<Options> options;
    std::unique_ptr<LoaderSounds> soundFiles;
    std::unique_ptr<SoundPlayer> sound;
    std::unique_ptr<ImageWorld> world;
    std::unique_ptr<PictureEffects> effects;
    std::unique_ptr<FontStore> fonts;
    std::unique_ptr<Parts> parts;
    std::unique_ptr<ScriptCommands> commands;
    std::unique_ptr<ScriptMachine> machine;
    std::unique_ptr<SystemData> systemData;
    std::unique_ptr<LogVoiceStage> stage;
    TaskSet set;
    std::unique_ptr<ScriptSounds> scriptSounds;

    bool minimised = false;  // Kanon.exe 0x140ba2880, kept by runFrame()
    bool asleep = false;     // suspend() was called; the next frame wakes everything
    bool madeCapture = false;

    // ---- TaskHost
    // The passes that are finished go to the renderer.
    void host_run() {
        const std::vector<DrawPass> passes = canvas->takePasses();
        if (!passes.empty()) e.host->run(passes);
    }
    FileLoader& files() override { return *loader; }
    void resetDrawState() override { canvas->resetState(); }  // Kanon.exe 0x140271860
    // Kanon.exe 0x140119f30 on 0x1410441f0.
    void drawCaptured(FiberTask&) override { e.screen().capture().draw(0xff); }
    bool scenarioHidden() override { return e.script().restoringOrLoaded(); }  // Kanon.exe 0x140095bf0
    // TODO Kanon.exe 0x14015e330: the objects that draw a task inside the scenario's two pictures. Nothing of it is ported.
    void makePictureDrawer(Task&) override {}
    std::array<float, 2> drawOffset() override { return {world->shiftX, world->shiftY}; }  // Kanon.exe 0x140b9d680, 0x140b9d67c
    void setDrawOffset(std::array<float, 2> offset) override { world->shiftX = offset[0], world->shiftY = offset[1]; }

    // ---- FrameHost
    InputFrame inputFrame(uint64_t ownKeys);
    bool beginFrame() override;
    void soundTick() override;
    void readMouse() override { input->readMouse(inputFrame(0)); }
    void readKeysAndTouch(uint64_t ownKeys) override;
    void endSkipByInput() override;
    bool wentToSleep() override { return false; }  // suspend() tells the tasks itself, between two frames
    bool wokeUp() override { return std::exchange(asleep, false); }
    Capture captureAsked() override;
    void beginCapture() override;
    void endCapture() override;
    void beginScene() override;
    bool drawCapture() override;
    void beforeStep(DrawStep step) override;
    void endScene() override;
    void housekeeping() override;
    void present() override;

    void readParams();
    void fillSoundSettings();
};

// ---- the start ---------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14008cf40, the tables of PARAM.PAK: the characters and what each voice file has (0x14009b690), and the
// volumes of single pieces of music, effects and movies, which the exe keeps in its settings object (+0xe84, +0x1e24).
// TODO of that function: variable 0x7533's count (its first lines) belongs to the script's variables.
void Engine::State::readParams() {
    const auto table = [&](const char* name) -> Bytes {
        const std::optional<int> id = gameFiles->find(FileKind::Scripts, name);
        return id ? gameFiles->read(FileKind::Scripts, *id) : Bytes();
    };
    App& app = *set.app;
    app.voiceTableBytes_ = table("_voice_param");
    if (!app.voiceTableBytes_.empty()) {
        TableReader reader(app.voiceTableBytes_);
        app.setVoices(readVoiceTable(reader, gameFiles->rules().voiceLanguageCount));
        applyVoiceTable(app.voices(), *gameFiles);
    }
    SoundSettings& settings = sound->settings;
    const auto volumes = [&](const char* name, int firstId, int count, std::vector<int>& into) {
        const Bytes bytes = table(name);
        TableReader reader(bytes);
        into.assign(static_cast<size_t>(count), 0);
        for (const SoundVolume& volume : readSoundVolumes(reader)) {
            const unsigned number = static_cast<unsigned>(volume.id - firstId);
            if (number < static_cast<unsigned>(count)) into[number] = volume.quarterDb;
        }
    };
    volumes("_music_adjust", 100000, 1000, settings.musicQuarterDb);
    volumes("_se_adjust", 200000, 10000, settings.effectQuarterDb);
    const Bytes movies = table("_movie_adjust");
    TableReader reader(movies);
    for (const MovieVolume& volume : readMovieVolumes(reader, gameFiles->rules().movieAliases)) {
        const std::optional<int> number = gameFiles->findMovie(volume.name.empty() ? volume.alias : volume.name);
        if (!number) continue;
        if (settings.movieQuarterDb.size() <= static_cast<size_t>(*number)) settings.movieQuarterDb.resize(static_cast<size_t>(*number) + 1, 0);
        settings.movieQuarterDb[static_cast<size_t>(*number)] = volume.quarterDb;
    }
}

// The sounds' copy of the settings (Kanon.exe reads its settings object 0x140514cc0 wherever a volume is worked out).
void Engine::State::fillSoundSettings() {
    SoundSettings& settings = sound->settings;
    settings.effects = options->effectVolume;
    settings.system = options->systemVolume;
    settings.music = options->musicVolume;
    settings.voices = options->voiceVolume;
    settings.master = options->masterVolume;
    settings.characters = static_cast<int>(set.app->voices().characters.size());
    settings.characterVolume = options->characterVolume;
    settings.characterParent = set.app->voices().parents;
}

Engine::Engine(EngineSetup setup) : state_(std::make_unique<State>(*this)) {
    State& s = *state_;
    s.setup = std::move(setup);
    if (!s.setup.folder || !s.setup.saves || !s.setup.host) fail("Luca System: the engine needs a game folder, a place for saves and a host");
    host = s.setup.host;
    s.time = s.setup.time ? s.setup.time : &s.systemTime;

    const std::string exeName = findLucaExe(*s.setup.folder);
    if (exeName.empty()) fail("Luca System: the game's exe is not in its folder");
    exe = std::make_shared<ExeImage>(s.setup.folder->open(exeName), exeName);
    game = identifyExe(*exe).game;
    s.skipEnd = skipEndRulesFor(game);

    // The display (Kanon.exe 0x140264b60): the size the game is drawn in (0x140507e00, 0x140507e04; here the width its font
    // folders name, 16 to 9), the clock at 60 units a second.
    s.gameFiles = std::make_unique<GameFiles>(s.setup.folder, exe, fileRulesFor(game));  // cApp slot 39, 0x1402b6a40
    files = s.gameFiles.get();
    width = files->rules().baseWidth;
    height = width * 9 / 16;
    motionRules = motionRulesOf(game);
    s.canvas = std::make_unique<Canvas>(width, height, drawRulesFor(game));
    canvas = s.canvas.get();
    s.clock = std::make_unique<FrameClock>(*s.time);
    clock = s.clock.get();
    s.input = std::make_unique<Input>(inputRulesFor(game), width, height);
    input = s.input.get();
    s.taskList = std::make_unique<TaskList>(s, width, height, taskRulesFor(game));
    tasks = s.taskList.get();
    s.loader = std::make_unique<Loader>(*this);
    loader = s.loader.get();
    s.textures = std::make_unique<TextureStore>(*this, textureRulesFor(game),
                                                [](VideoCodec codec, int w, int h) { return makeVideoDecoder(codec, w, h); });
    textures = s.textures.get();
    s.style = std::make_unique<Style>(styleFor(game));
    style = s.style.get();

    // The language of the texts (0x140514d64) and the settings every new player has (cOptionsData slot 0, in 0x14008cf40).
    language = s.setup.language;
    s.options = std::make_unique<Options>();
    options = s.options.get();
    s.soundFiles = std::make_unique<LoaderSounds>(*files, *loader);
    s.sound = std::make_unique<SoundPlayer>(*s.soundFiles, host->soundOutput(), soundRulesFor(game));
    sound = s.sound.get();
    s.world = std::make_unique<ImageWorld>(*this, imageRulesFor(game));
    s.effects = std::make_unique<PictureEffects>(*this, effectRulesFor(game));
    s.world->effects = s.effects.get();

    makeApp(*this, s.set);
    s.readParams();
    s.optionRules = optionsRulesFor(game, static_cast<int>(s.set.app->voices().characters.size()), static_cast<int>(language));
    *s.options = s.optionRules.defaults;
    // config.dat and config2.dat (0x1402ceed0), before the fonts, whose face they name.
    s.set.app->readSettings();
    language = static_cast<Language>(options->language);
    s.fillSoundSettings();

    // The fonts (0x1400ec570), then the sounds' channels (0x1402904c0 and what follows it: SoundPlayer has them), then the
    // parts every screen uses ("CommonDefine::InitParts", 0x140093c20).
    s.fonts = std::make_unique<FontStore>(*this);
    fonts = s.fonts.get();
    fonts->load();
    s.parts = std::make_unique<Parts>(*this, partsRulesFor(game));
    parts = s.parts.get();
    parts->load();
    parts->sceneShiftX = &s.world->shiftX;
    parts->sceneShiftY = &s.world->shiftY;
    textures->loadToneCurves();
    // fitted: the window's title is the product name of the exe's version resource; the exe takes a string of its cDefine
    // (0x1416401f8 + 0x28 * language) that 0x1402f5110 fills in.
    host->setWindowTitle(exe->version().text("ProductName"));

    // The script: its files, how many variables there are, the tables its first scripts set up.
    s.commands = std::make_unique<ScriptCommands>(*this);
    std::shared_ptr<ScriptLibrary> scripts = openScripts(*files);
    VariableCounts counts;
    if (const std::optional<int> id = files->find(FileKind::Scripts, "_varnum")) counts = VariableCounts::parse(files->read(FileKind::Scripts, *id));
    s.machine = std::make_unique<ScriptMachine>(std::move(scripts), dialectFor(game), counts, *s.commands, width, height);
    s.machine->boot();
    s.systemData = std::make_unique<SystemData>(counts);
    makeScript(*this, s.set, *s.commands);
    s.scriptSounds = std::make_unique<ScriptSounds>(*s.sound, s.set.script->context().sounds);
    s.stage = makeStage(*this);
    makeTasks(*this, s.set);

    // The App is registered and started (0x1400c4ef0, its slot 8); its INIT, which registers the others, runs in the first
    // frames. Then the first step of the clock (0x1402a7610).
    tasks->registerTask(*s.set.app, "App");
    s.set.app->start();
    clock->step();
}

Engine::~Engine() {
    State& s = *state_;
    // The tasks end before what they are made of.
    if (s.taskList) s.taskList->stop();
    s.scriptSounds.reset();
    s.set.clear();
    s.stage.reset();
}

// ---- one frame ---------------------------------------------------------------------------------------------------------

void Engine::frame() {
    State& s = *state_;
    runFrame(*tasks, s, *clock, s.minimised);
}

InputFrame Engine::State::inputFrame(uint64_t ownKeys) {
    InputFrame frame;
    frame.now = time->milliseconds();
    frame.units = clock->units();
    frame.ownKeys = ownKeys;
    Script& script = *set.script;
    const bool forbidden = taskList->anyTask(TaskRule::NoSkipping);
    // fitted: from InputFrame's own description; the exe asks these inside 0x14014ac70.
    frame.skipKeysOff = forbidden || !script.startedWithParents() || input->keys.ctrlOff != 0;
    frame.mouseGestures = taskList->anyTask(TaskRule::MouseFlicks);
    frame.messageRead = script.marks.lineMayBeSkipped;
    if (inputRulesFor(e.game).forbiddenSkipStopsSwipe) frame.ctrlSkips = !forbidden && script.variable(0x659d) == 0;
    if (set.messageWin) frame.messageAreas = &set.messageWin->areas;
    return frame;
}

// Step 1 of framework.md 8: the window's title and the cursor are the host's; what the frame's movements go by is set.
bool Engine::State::beginFrame() {
    e.motion.time = clock->counter();
    e.motion.step = clock->units();
    e.motion.firstStep = clock->unitsPerFrame();
    e.motion.now = clock->now();
    madeCapture = false;
    return false;
}

// Kanon.exe 0x140157d20, twice a frame.
void Engine::State::soundTick() {
    SoundFrame frame = sound->frame();
    frame.now = time->milliseconds();
    frame.frames = clock->counter();
    frame.minimised = minimised;
    sound->update(frame);
}

// Kanon.exe 0x14014ac70, 0x1402a3350 (both in Input), then 0x140095770.
void Engine::State::readKeysAndTouch(uint64_t ownKeys) {
    input->readKeysAndTouch(inputFrame(ownKeys));
    set.script->updateRunMarks();
}

// Kanon.exe 0x1402b7310 from 0x1402b9190 on; LUNARiA.exe 0x1402a1310 from 0x1402a2ea3, AIR.exe 0x1402b68b0 from 0x1402b85f3
// (versions-base.md 4). fitted: the pointer's and the mouse's raw marks are asked through Pointers' and Mouse's own
// questions, and the two marks 0x1416324c8 and 0x1416324c9 that Kanon.exe sets to 1 here have no name in input.hpp.
void Engine::State::endSkipByInput() {
    RunMarks& marks = set.script->marks;
    Keys& keys = input->keys;
    Mouse& mouse = input->mouse;
    Pointers& pointers = input->pointers;
    const auto clicked = [&] {
        return pointers.pressed(0) || (mouse.middle.pressed && !mouse.middle.used) || (mouse.right.pressed && !mouse.right.used);
    };
    const auto useClick = [&] {
        if (mouse.right.pressed && !mouse.right.used) mouse.right.used = true;
        if (pointers.down(0) || pointers.tapped(0)) pointers[0].usedTap = true;
    };
    const auto bits = [&](std::initializer_list<Action> actions) {
        uint64_t all = 0;
        for (const Action action : actions) all |= keys.of(action);
        return all;
    };
    const bool running = marks.skipping || marks.rewindMode != 0 || (skipEnd.fastestModes && (marks.fastestSkip || marks.fastestRewind));
    if (running && ((keys.pressed & ~keys.used) != 0 || clicked())) {
        useClick();
        marks.skipping = false;
        marks.rewindMode = 0;
        uint64_t used = bits({Action::SkipSwitch, Action::FastestSkipSwitch});
        if (skipEnd.fastestModes) {
            marks.fastestSkip = marks.fastestRewind = false;
            used |= bits({Action::RewindSwitch, Action::FastestRewindSwitch}) | bit(Key::Decide) | bit(Key::Cancel);
        }
        keys.used |= keys.held & used;
    }
    if (!marks.skipAsked) return;
    // Only while the message window or the script has the input (Kanon.exe 0x1400c74f0 of each).
    const bool window = set.messageWin && set.messageWin->hasFocus();
    if (!window && !set.script->hasFocus()) return;
    if ((keys.pressed & ~keys.used) != 0) {
        marks.skipAsked = false;
        uint64_t used = 0;
        for (const Action action : skipEnd.askedUses) used |= keys.of(action);
        keys.used |= keys.held & used;
    }
    if (clicked()) {
        useClick();
        marks.skipAsked = false;
    }
}

// Kanon.exe 0x1402b7310 at 0x1402b9a60: the mark 0x140593b4e. TODO: the exe also makes the picture in every frame while
// Style's +0x4d5 (0x141640625) is set and the message window's fade 0x14111a908 runs; nothing of the port sets that yet.
FrameHost::Capture Engine::State::captureAsked() {
    App& app = *set.app;
    if (app.captureAsked == 0) {
        // Nobody wants it any more: 0x140119870.
        if (app.sceneCapture.filled()) app.sceneCapture.release();
        return Capture::None;
    }
    return app.captureAsked == 2 ? Capture::SceneAndMessage : Capture::Scene;
}

void Engine::State::beginCapture() {
    set.app->sceneCapture.resize(e.width, e.height);
    set.app->sceneCapture.begin();  // 0x140287f10
}

void Engine::State::endCapture() {
    set.app->sceneCapture.end();
    set.app->captureAsked = 0;
    madeCapture = true;
    host_run();
}

// The picture goes to the back buffer; the exe's own target for full screen, another dpi or a screenshot (0x1414ee9e0) and
// its letterbox are the host's.
void Engine::State::beginScene() {
    canvas->beginPass(nullptr);
    canvas->clear();
}

bool Engine::State::drawCapture() {
    App& app = *set.app;
    if (!app.sceneCapture.filled()) return false;
    app.sceneCapture.draw(0xff);  // 0x140119f30
    return true;
}

void Engine::State::beforeStep(DrawStep step) {
    if (step == DrawStep::Overlay) taskList->setCurrent(nullptr);  // 0x140633c58 = 0
    set.app->drawFades(step);
}

// Kanon.exe 0x1402bab80 on: EndScene, the pads' vibration (framework.md 8; TODO: the records at 0x141074300 and their
// start 0x140286cb0, with VIB_PLAY and the voices' patterns), the moving pictures' upkeep (0x14005e790).
void Engine::State::endScene() {
    canvas->endPass();
    host_run();
    effects->endFrame();
    MovingPictures::Upkeep upkeep;
    if (set.screen) upkeep.screenOpening = set.screen->startedWithParents() && set.screen->opening();
    textures->endFrame(upkeep);
}

// Kanon.exe 0x1402bb5a0 on: the loader's turn, config.dat when something changed. The screenshot thread is left out.
void Engine::State::housekeeping() {
    loader->frame();
    set.app->settingsFrame();
}

void Engine::State::present() { e.host->present(); }

// ---- for the program around the engine ----------------------------------------------------------------------------------

// What the exe does when its loop ends (0x1402bbc49 on) and what its tasks do when Windows goes to sleep (slot 56).
void Engine::suspend() {
    State& s = *state_;
    App& app = *s.set.app;
    if (app.state() != FiberTask::State::Closed && !tasks->bootStep()) {
        if (!SystemData::same(app.systemDataBytes(), app.systemDataWritten())) app.writeSystemData();
    }
    app.buildSettings(true);
    app.writeSettingsAtEnd();
    if (!s.asleep) tasks->sleep();
    s.asleep = true;
}

bool Engine::inStory() {
    Script& script = *state_->set.script;
    return script.startedWithParents() && !state_->set.titleMenu->startedWithParents();
}

// As the system menu's entry does once its question is answered: BackToTitle starts.
bool Engine::returnToTitle() {
    State& s = *state_;
    if (!inStory() || s.set.backToTitle->startedWithParents() || s.set.dialog->startedWithParents()) return false;
    s.set.backToTitle->start();
    return true;
}

bool Engine::openOptions() {
    State& s = *state_;
    if (!s.set.optionsMenu || s.set.optionsMenu->startedWithParents() || s.set.dialog->startedWithParents()) return false;
    // Only where the game itself opens it: from the title, or from the scenario while the script or the message window has
    // the input.
    FiberTask* active = tasks->active();
    const bool fromStory = inStory() && (active == s.set.script || active == s.set.messageWin);
    if (!fromStory && active != s.set.titleMenu) return false;
    s.set.optionsMenu->start();
    return true;
}

// The skip mode's mark, as the key for it sets it (RunMarks::skipAsked; the message window takes it over).
void Engine::setSkip(bool on) {
    Script& script = *state_->set.script;
    if (on) script.marks.skipAsked = true;
    else script.stopSkipping();
}

void Engine::setAuto(bool on) { state_->set.script->marks.autoMode = on ? 1 : 0; }

std::vector<Language> Engine::languages() {
    std::vector<Language> all;
    const std::vector<int>& offered = state_->optionRules.languages;
    if (offered.empty()) {
        for (int i = 0; i < 3; ++i) all.push_back(static_cast<Language>(i));
    } else {
        for (const int language : offered) all.push_back(static_cast<Language>(language));
    }
    return all;
}

// As the options screen: the setting, the texts' language, every task's texts (slot 68), config.dat.
void Engine::setLanguage(Language to) {
    if (language == to) return;
    options->language = static_cast<int>(to);
    const std::vector<Language> all = languages();
    const auto it = std::find(all.begin(), all.end(), to);
    if (it != all.end()) options->languageIndex = static_cast<int>(it - all.begin());
    fonts->setLanguage(static_cast<int>(to));
    tasks->languageChanged();
    state_->set.app->buildSettings(false);
}

// ---- the exe's global objects --------------------------------------------------------------------------------------------

SaveStorage& Engine::saves() { return *state_->setup.saves; }
SystemData& Engine::systemData() { return *state_->systemData; }
ScriptMachine& Engine::scriptMachine() { return *state_->machine; }
ScriptSounds& Engine::scriptSounds() { return *state_->scriptSounds; }
Task* Engine::findTask(std::string_view name) { return state_->set.find(name); }
const std::vector<std::string>& Engine::gameTaskNames() { return state_->set.gameTasks; }
LogVoiceStage& Engine::stage() { return *state_->stage; }
void Engine::log(const std::string& line) { host->log(line); }

namespace {
template <typename T>
T& there(T* task, const char* name) {
    if (!task) fail(std::string("Luca System: the task ") + name + " is not in this game, or not written yet");
    return *task;
}
}  // namespace

App& Engine::app() { return there(state_->set.app, "App"); }
AllOut& Engine::allOut() { return there(state_->set.allOut, "AllOut"); }
BackToTitle& Engine::backToTitle() { return there(state_->set.backToTitle, "BackToTitle"); }
BootLogo& Engine::bootLogo() { return there(state_->set.bootLogo, "BootLogo"); }
ClearSave& Engine::clearSave() { return there(state_->set.clearSave, "ClearSave"); }
Dialog& Engine::dialog() { return there(state_->set.dialog, "Dialog"); }
Dialog& Engine::dialog2() { return there(state_->set.dialog2, "Dialog2"); }
Dialog& Engine::dialog3() { return there(state_->set.dialog3, "Dialog3"); }
Exit& Engine::exit() { return there(state_->set.exit, "Exit"); }
LanguageIndicator& Engine::languageIndicator() { return there(state_->set.languageIndicator, "LanguageIndicator"); }
LanguageList& Engine::languageList() { return there(state_->set.languageList, "LanguageList"); }
LogVoice& Engine::logVoice() { return there(state_->set.logVoice, "LogVoice"); }
Manual& Engine::manual() { return there(state_->set.manual, "Manual"); }
ManualHelp& Engine::manualHelp() { return there(state_->set.manualHelp, "ManualHelp"); }
MessageLog& Engine::messageLog() { return there(state_->set.messageLog, "MessageLog"); }
MessageWin& Engine::messageWin() { return there(state_->set.messageWin, "MessageWin"); }
Movie& Engine::movie() { return there(state_->set.movie, "Movie"); }
OptionsMenu& Engine::optionsMenu() { return there(state_->set.optionsMenu, "Options"); }
SaveDataMan& Engine::saveDataMan() { return there(state_->set.saveDataMan, "SaveDataMan"); }
SaveLoad& Engine::saveLoad() { return there(state_->set.saveLoad, "SaveLoad"); }
Screen& Engine::screen() { return there(state_->set.screen, "Screen"); }
Script& Engine::script() { return there(state_->set.script, "Script"); }
SelectWin& Engine::selectWin() { return there(state_->set.selectWin, "SelectWin"); }
SystemMenu& Engine::systemMenu() { return there(state_->set.systemMenu, "SystemMenu"); }
TitleMenu& Engine::titleMenu() { return there(state_->set.titleMenu, "TitleMenu"); }
Trophy& Engine::trophy() { return there(state_->set.trophy, "Trophy"); }
CGGallery& Engine::cgGallery() { return there(state_->set.cgGallery, "CGGallery"); }
Movies& Engine::movies() { return there(state_->set.movies, "Movies"); }
Music& Engine::music() { return there(state_->set.music, "Music"); }
EndingList& Engine::endingList() { return there(state_->set.endingList, "EndingList"); }
ChapterSelect& Engine::chapterSelect() { return there(state_->set.chapterSelect, "ChapterSelect"); }
ScenarioSelect& Engine::scenarioSelect() { return there(state_->set.scenarioSelect, "ScenarioSelect"); }

}  // namespace nyan::luca
