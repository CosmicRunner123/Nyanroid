#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/engine.hpp"

// One running game: what the exe's cMainThread slot 1 does (Kanon.exe 0x1402b7310, CARTAGRA.exe 0x14031b270, LUNARiA.exe
// 0x1402a1310, AIR.exe 0x1402b68b0). Its first part, up to the loop at 0x1402b89d0, is the constructor; one turn of the loop is
// frame(), whose order is task.cpp's runFrame() and whose other parts are the FrameHost here.
//
// Left out of the exe's start: the command line, Steam, the window, the display's modes and the 128 MB heap; the four caches
// (0x14008b2e0) are the Loader's room.

#include <algorithm>
#include <array>
#include <cstdio>
#include <set>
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
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/rumble.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/save_info.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/tasks/voice_adjust.hpp"
#include "nyan/luca/tasks/trophy.hpp"
#include "nyan/luca/texture_store.hpp"
#include "nyan/luca/thumbnail.hpp"
#include "tasks/registry.hpp"

namespace nyan::luca {

namespace {

// How input ends a running skip mode, in the main loop before the tasks run (framework.md 6.7.2; read in the main functions
// of Kanon.exe and CARTAGRA.exe, versions-base.md 4 for the other two).
struct SkipEndRules {
    // The marks of the first block beside skip and rewind mode: LUNARiA.exe, AIR.exe both of the fastest ones, CARTAGRA.exe only
    // the rewinding one.
    bool fastestSkip = false, fastestRewind = false;
    // The keys that it uses up: of these actions, and decide and cancel. Kanon.exe 0x1402b7310 has 0x141074f20 and 0x141074f30 in both
    // blocks, its actions 5 and 7: it has no fastest modes, so 7 is the switch for rewinding (0x1402120a0 asks the same).
    std::vector<Action> runningUses = {Action::SkipSwitch, Action::RewindSwitch};
    bool usesDecideAndCancel = false;
    // The second block, for the skip mode that is asked for.
    std::vector<Action> askedUses = {Action::SkipSwitch, Action::RewindSwitch};
    // CARTAGRA.exe: it is there for the fastest skip mode, too. A click ends them only after the frame's tasks have run, and may open
    // the system menu then; it doesn't count on a button of the message window, nor over a choice of the game's own.
    bool clickEndsLater = false;
    // HarmoniaFHD.exe 0x1402a1300 and KOUSAI_TOSHI.exe 0x1402f2c40: the second block is not there. planetarian_SnowGlobe.exe
    // 0x1402bfad0: only a flick to the side or one of the two jumps ends the mode that is asked for.
    enum class Asked { AnyKey, Jumps, Never } askedEnds = Asked::AnyKey;

    static SkipEndRules kanon() { return {}; }
    static SkipEndRules harmonia() {
        SkipEndRules rules;
        rules.askedEnds = Asked::Never;
        return rules;
    }
    static SkipEndRules snowGlobe() {
        SkipEndRules rules = lunaria();
        rules.askedEnds = Asked::Jumps;
        return rules;
    }
    static SkipEndRules kousaiToshi() {
        SkipEndRules rules = lunaria();
        rules.askedEnds = Asked::Never;
        return rules;
    }
    // LITBUS_WIN32.exe 0x507970, 0x5089c0 to 0x508ab9: the actions 5 and 7, and it has no second block: its key switches skipping on
    // at once.
    static SkipEndRules littleBusters() { return {false, false, {Action::SkipSwitch, Action::RewindSwitch}, false, {}, false}; }
    static SkipEndRules lunaria() {
        return {true, true, {Action::SkipSwitch, Action::FastestSkipSwitch, Action::RewindSwitch, Action::FastestRewindSwitch}, true,
                {Action::SkipSwitch, Action::RewindSwitch}, false};
    }
    static SkipEndRules air() { return lunaria(); }
    static SkipEndRules cartagra() {
        return {false, true, {Action::SkipSwitch, Action::RewindSwitch, Action::FastestRewindSwitch}, true,
                {Action::SkipSwitch, Action::FastestSkipSwitch, Action::RewindSwitch}, true};
    }
};

SkipEndRules skipEndRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi: return SkipEndRules::kousaiToshi();
        case LucaGame::Harmonia: return SkipEndRules::harmonia();
        case LucaGame::Cartagra: return SkipEndRules::cartagra();
        case LucaGame::SummerPocketsRB: return SkipEndRules::cartagra();  // not checked in SummerPocketsRB.exe
        case LucaGame::Lunaria: return SkipEndRules::lunaria();
        case LucaGame::Loopers: return SkipEndRules::lunaria();  // not checked in LOOPERS.exe. guess: the nearest in age
        case LucaGame::SnowGlobe: return SkipEndRules::snowGlobe();
        case LucaGame::Air: return SkipEndRules::air();
        case LucaGame::LittleBusters: return SkipEndRules::littleBusters();
        default: return SkipEndRules::kanon();
    }
}

std::shared_ptr<ScriptLibrary> openScripts(const GameFiles& files) {
    const PakArchive* pak = nullptr;
    int first = 0;
    for (const GameFiles::Archive& archive : files.archives()) {
        if (const std::string path = toLowerAscii(archive.path);
            archive.kind == FileKind::Scripts && (path == "files/script.pak" || path == "files/script2.pak")) {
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
        case LucaGame::KousaiToshi: return MotionRules::kousaiToshi();
        case LucaGame::Cartagra: return MotionRules::cartagra();
        case LucaGame::SummerPocketsRB: return MotionRules::summerPockets();
        case LucaGame::Lunaria: return MotionRules::lunaria();
        case LucaGame::SnowGlobe: return MotionRules::snowGlobe();
        case LucaGame::Air: return MotionRules::air();
        case LucaGame::Loopers: return MotionRules::loopers();
        case LucaGame::LittleBusters: return MotionRules::littleBusters();
        default: return MotionRules::kanon();  // HarmoniaFHD.exe 0x1402d4f80, 0x140140900, 0x140150b50 too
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
    std::unique_ptr<PadRumble> rumble;
    std::unique_ptr<ImageWorld> world;
    std::unique_ptr<PictureEffects> effects;
    std::unique_ptr<OwnPictures> ownPictures;
    std::unique_ptr<FontStore> fonts;
    std::unique_ptr<Parts> parts;
    std::unique_ptr<ScriptCommands> commands;
    std::unique_ptr<ScriptMachine> machine;
    std::unique_ptr<SystemData> systemData;
    std::unique_ptr<LogVoiceStage> stage;
    TaskSet set;
    std::unique_ptr<ScriptSounds> scriptSounds;

    bool minimised = false;  // Kanon.exe 0x140ba2880, kept by runFrame()
    bool madeCapture = false;
    bool clickEnds = false, clickMenu = false;  // CARTAGRA.exe: what a click asks for once the tasks have run

    // ---- TaskHost
    // The passes that are finished go to the renderer.
    void host_run() {
        const std::vector<DrawPass> passes = canvas->takePasses();
        if (!passes.empty()) e.host->run(passes);
    }
    FileLoader& files() override { return *loader; }
    bool drawsIntoRender() const override { return canvas->drawingRender(); }
    void resetDrawState() override { canvas->resetState(); }  // Kanon.exe 0x140271860
    // Kanon.exe 0x140119f30 on 0x1410441f0.
    void drawCaptured(FiberTask&) override { e.screen().capture().draw(0xff); }
    bool scenarioHidden() override { return e.script().restoringOrLoaded(); }  // Kanon.exe 0x140095bf0
    // Kanon.exe 0x14015e330; the task's own mark for it (+0xc51) is Task::start()'s.
    void makePictureDrawer(Task& task) override { e.screen().addTaskDrawer(task); }
    std::array<float, 2> drawOffset() override { return {world->shiftX, world->shiftY}; }  // Kanon.exe 0x140b9d680, 0x140b9d67c
    void setDrawOffset(std::array<float, 2> offset) override { world->shiftX = offset[0], world->shiftY = offset[1]; }

    // ---- FrameHost
    InputFrame inputFrame(uint64_t ownKeys);
    bool beginFrame() override;
    void soundTick() override;
    void readMouse() override {
        input->readMouse(inputFrame(0));
        const Mouse& mouse = input->mouse;
        if (mouse.moved || mouse.left.held || mouse.right.held || mouse.middle.held || mouse.forward.held || mouse.back.held) playerActed();
    }
    // A mouse that moved or has a button down, a key held and a finger on the screen count as input, in every frame:
    //   mouse   Kanon.exe 0x1402849c1 to 0x140284a6c, CARTAGRA.exe 0x1402e79da on, LUNARiA.exe 0x140274469 on, AIR.exe
    //           0x14028525c on, LITBUS_WIN32.exe 0x4ee8bf on
    //   keys    Kanon.exe 0x14014adfc, CARTAGRA.exe 0x1401a7af2, LUNARiA.exe 0x140146113, AIR.exe 0x14014b8f2, LITBUS_WIN32.exe
    //           0x4f0202: the held ones before those of this frame's wheel and taps are added
    //   touch   Kanon.exe 0x1402a3acb, CARTAGRA.exe 0x1403083eb, LUNARiA.exe 0x140292efb, AIR.exe 0x1402a3e2b, LITBUS_WIN32.exe
    //           0x4fc19c
    void playerActed() { e.script().noteInput(); }
    void readKeysAndTouch(uint64_t ownKeys) override;
    void endSkipByInput() override;
    void afterTasks() override;
    bool wentToSleep() override { return false; }  // see suspend()
    bool wokeUp() override { return false; }
    Capture captureAsked() override;
    void beginCapture() override;
    void endCapture() override;
    void beginScene() override;
    bool drawCapture() override;
    void beforeStep(DrawStep step) override;
    void endScene() override;
    void keepScreenshot();
    void housekeeping() override;
    void present() override;

    void readParams();
    void tellSounds(SoundFrame& frame);
    void fillSettings();
};

// ---- the start ---------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14008cf40, the tables of PARAM.PAK: the characters and what each voice file has (0x14009b690), and the
// volumes of single pieces of music, effects and movies, which the exe keeps in its settings object (+0xe84, +0x1e24).
// Its first lines give script variable 30003 its value outside of a scenario: Style has it.
void Engine::State::readParams() {
    const auto table = [&](const char* name) -> Bytes {
        const std::optional<int> id = gameFiles->find(FileKind::Scripts, name);
        return id ? gameFiles->read(FileKind::Scripts, *id) : Bytes();
    };
    App& app = *set.app;
    app.voiceTableBytes_ = table("_voice_param");
    if (!app.voiceTableBytes_.empty()) {
        TableReader reader(app.voiceTableBytes_);
        const FileRules& rules = gameFiles->rules();
        app.setVoices(rules.voiceCharacters > 0 ? readVoiceRuns(reader, rules.voiceCharacters) : readVoiceTable(reader, rules.voiceLanguageCount));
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
    // planetarian_SnowGlobe.exe has room for 2000, its second music too (0x1405258bc to 0x1405277fc).
    volumes("_music_adjust", 100000, e.game == LucaGame::SnowGlobe ? 2000 : 1000, settings.musicQuarterDb);
    volumes("_se_adjust", 200000, gameFiles->rules().effectIds, settings.effectQuarterDb);
    const Bytes movies = table("_movie_adjust");
    TableReader reader(movies);
    for (const MovieVolume& volume : readMovieVolumes(reader, gameFiles->rules().movieAliases)) {
        const std::optional<int> number = gameFiles->findMovie(volume.name.empty() ? volume.alias : volume.name);
        if (!number) continue;
        if (settings.movieQuarterDb.size() <= static_cast<size_t>(*number)) settings.movieQuarterDb.resize(static_cast<size_t>(*number) + 1, 0);
        settings.movieQuarterDb[static_cast<size_t>(*number)] = volume.quarterDb;
    }
}

// The copies of the settings (Kanon.exe reads its settings object 0x140514cc0 wherever a volume is worked out).
void Engine::State::fillSettings() {
    SoundSettings& settings = sound->settings;
    settings.effects = options->effectVolume;
    settings.system = options->systemVolume;
    settings.music = options->musicVolume;
    settings.voices = options->voiceVolume;
    settings.master = options->masterVolume;
    settings.characters = static_cast<int>(set.app->voices().characters.size());
    settings.characterVolume = options->characterVolume;
    settings.characterFactor = optionRules.characterFactor;
    settings.characterParent = set.app->voices().parents;
    if (set.script) settings.characterQuarterDb.assign(set.script->playerQuarterDb.begin(), set.script->playerQuarterDb.end());
    rumble->setting = options->rumble;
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
    if (files->rules().systemCnf) {
        cnf = readSystemCnf(*s.setup.folder);
        width = cnf.screenWidth;
        height = cnf.screenHeight;
    }
    motionRules = motionRulesOf(game);
    s.canvas = std::make_unique<Canvas>(width, height, drawRulesFor(game));
    canvas = s.canvas.get();
    canvas->originNow = [this]() -> Canvas::Origin {
        const FiberTask* task = tasks ? tasks->current() : nullptr;
        if (!task) return {};
        return {true, task->x(), task->y(), task->ownWidth, task->ownHeight};
    };
    s.clock = std::make_unique<FrameClock>(*s.time, FrameClock::stepsFor(game));
    clock = s.clock.get();
    s.input = std::make_unique<Input>(inputRulesFor(game), width, height);
    input = s.input.get();
    s.taskList = std::make_unique<TaskList>(s, width, height, taskRulesFor(game));
    tasks = s.taskList.get();
    Loader::Setup room;
    // Decoded pictures count: as many of a bigger screen's.
    room.pictureBytes = room.pictureBytes / (1280 * 720) * static_cast<size_t>(std::max(width * height, 1280 * 720));
    if (TextureStore::littleMemory()) room.pictureBytes /= 2, room.packedBytes /= 4;  // its own, as the textures' is the exe's
    if (s.setup.room != 0) room.pictureBytes = room.soundBytes = room.packedBytes = s.setup.room;
    s.loader = std::make_unique<Loader>(*this, room);
    loader = s.loader.get();
    s.textures = std::make_unique<TextureStore>(*this, textureRulesFor(game),
                                                [](VideoCodec codec, int w, int h) { return makeVideoDecoder(codec, w, h); });
    textures = s.textures.get();
    if (s.setup.room != 0) textures->setLimit(s.setup.room);
    s.style = std::make_unique<Style>(styleFor(game));
    style = s.style.get();

    // The language of the texts (0x140514d64) and the settings every new player has (cOptionsData slot 0, in 0x14008cf40).
    language = s.setup.language;
    s.options = std::make_unique<Options>();
    options = s.options.get();
    s.soundFiles = std::make_unique<LoaderSounds>(*files, *loader);
    s.sound = std::make_unique<SoundPlayer>(*s.soundFiles, host->soundOutput(), soundRulesFor(game));
    sound = s.sound.get();
    const auto soundsKnow = [&s](int id) {
        return s.soundFiles->find({SoundArchive::Music, SoundArchive::Effect, SoundArchive::Voice, SoundArchive::System}, id).has_value();
    };
    sound->missing = [this, soundsKnow, told = std::set<int>{}](int id) mutable {
        // A channel may be asked for another archive's sound and stays silent, as in the exe: AIR.exe's title, whose sound is
        // an effect, asks the music first (0x1403238a0). That is no fault of the files.
        if (soundsKnow(id)) return;
        if (told.insert(id).second) log("Luca System: there is no sound " + std::to_string(id));
    };
    s.rumble = std::make_unique<PadRumble>(rumbleRulesFor(game), [this](float strength) { host->vibrate(strength); });
    s.rumble->systemMenuOpen = [&s] { return s.set.systemMenu && s.set.systemMenu->startedWithParents(); };
    s.rumble->pageOpen = [&s] {
        return (s.set.saveLoad && s.set.saveLoad->startedWithParents()) || (s.set.messageLog && s.set.messageLog->startedWithParents());
    };
    // CARTAGRA.exe 0x1401b43f0 to 0x1401b446d.
    sound->vibrates = [this, &rumble = *s.rumble, byVariables = sound->rules().voiceVibratesByVariables](bool voice, bool gain) {
        int delay = 0, length = 0;
        if (voice && byVariables) {  // KOUSAI_TOSHI.exe 0x140192b68 to 0x140192cb0
            Context& context = script().context();
            delay = static_cast<int>(context.read(30026)) * 60 / 1000;
            length = static_cast<int>(context.read(30027)) * 60 / 1000;
            context.write(30026, 0);
            context.write(30027, 0);
        }
        if (gain && !rumble.running()) rumble.start(std::max(length, 10), 0, 0, delay, true, false);
    };
    // Kanon.exe's cDefine puts it into 0x1414ee778.
    GuideButtons::widthHook() = exe && identifyExe(*exe).knownBuild ? GuideButtons::widthHookOf(game, *exe) : GuideButtons::WidthHook{};
    s.world = std::make_unique<ImageWorld>(*this, imageRulesFor(game));
    s.world->rumble = s.rumble.get();
    // LUNARiA.exe 0x1402e4bd0. The numbers up to 206 are LOOPERS.exe's and SummerPocketsRB.exe's as well (Data: custom_moves_lunaria.cpp);
    // guess: 1200, too. customMove() in commands_scene.cpp keeps the others away.
    if (game == LucaGame::Lunaria || game == LucaGame::Loopers || game == LucaGame::SummerPocketsRB) s.world->customMoves = lunariaCustomMoves();
    if (game == LucaGame::KousaiToshi) s.world->customMoves = kousaiCustomMoves();
    if (game == LucaGame::Harmonia) addHarmoniaCustomMoves(s.world->customMoves);
    s.world->scriptVariable = [this](int number) { return static_cast<int>(script().context().read(number)); };
    s.world->random = [this] { return static_cast<int>(script().context().random.next()); };
    s.world->skipsCommands = [this] { return script().maySkipCommands(); };
    s.world->playEffect = [this](int channel, int id) { scriptSounds().playEffect({.channel = channel, .id = id}); };
    s.world->stopEffect = [this](int channel) { scriptSounds().stopEffect(channel, 0, 0); };
    // What those reach besides their picture: numbers 267 and 1004 (LUNARiA.exe 0x1402ef6f0, 0x1402eb5a0).
    s.world->firstPicture = [this]() -> const Image* { return &screen().picture(0, 0); };
    s.world->scriptSepia = [this](const SepiaTone& tone) { script().context().sepia = tone; };
    s.effects = std::make_unique<PictureEffects>(*this, effectRulesFor(game));
    s.world->effects = s.effects.get();
    if (game == LucaGame::LittleBusters && identifyExe(*exe).knownBuild) {
        s.ownPictures = std::make_unique<LittleBustersPictures>(*this, [this](int number) { return static_cast<int>(script().context().read(number)); });
        s.world->ownPictures = s.ownPictures.get();
    }

    makeApp(*this, s.set);
    s.readParams();
    s.optionRules = optionsRulesFor(game, static_cast<int>(s.set.app->voices().characters.size()), static_cast<int>(language));
    *s.options = s.optionRules.defaults;
    // config.dat and config2.dat (0x1402ceed0), before the fonts, whose face they name.
    s.set.app->readSettings();
    language = static_cast<Language>(options->language);
    s.fillSettings();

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
    fonts->sceneShift = &s.world->shiftY;
    textures->addSolids(*canvas);  // 0x1402f42b0
    textures->loadToneCurves();
    // The window's title: a string of cDefine for each language (0x1416401f8 + 0x28 * language), which 0x1402f5110 (CARTAGRA.exe
    // 0x140357c50, LUNARiA.exe 0x1402e0e70) fills with the same text for all three: the product name of the version resource.
    host->setWindowTitle(exe->version().text("ProductName"));

    // The script: its files, how many variables there are, the tables its first scripts set up.
    s.commands = std::make_unique<ScriptCommands>(*this);
    std::shared_ptr<ScriptLibrary> scripts = openScripts(*files);
    VariableCounts counts;
    if (const std::optional<int> id = files->find(FileKind::Scripts, "_varnum")) counts = VariableCounts::parseFor(game, files->read(FileKind::Scripts, *id));
    s.machine = std::make_unique<ScriptMachine>(std::move(scripts), ScriptDialect::forGame(game), counts, *s.commands, width, height);
    s.machine->boot();
    std::vector<std::u16string> namesWithoutFile;
    if (systemDataRulesFor(game).defaultNames) {
        const auto names = systemDataNames(*exe, game);
        namesWithoutFile.assign(names[1].begin(), names[1].end());
    }
    s.systemData = std::make_unique<SystemData>(counts, std::move(namesWithoutFile), systemDataRulesFor(game).earlyForm,
                                                static_cast<size_t>(languageCount(game)));
    makeScript(*this, s.set, *s.commands);
    s.scriptSounds = std::make_unique<ScriptSounds>(*s.sound, s.set.script->context().sounds);
    s.sound->scriptMarks = [&s](SoundFrame& frame) { s.tellSounds(frame); };
    // Kanon.exe 0x14009aad0, 0x14009ac60: music that starts counts as heard; ids count from the first music file (0x140f5b3c4) on.
    s.scriptSounds->heard = [&s](int id) { s.systemData->hearMusic(id - 100000); };
    s.stage = makeStage(*this);
    makeTasks(*this, s.set);
    if (s.set.trophy) {
        s.set.trophy->keepIn(saves());
        s.set.trophy->onNew = [this](int trophy) {
            host->log("Luca System: trophy " + std::to_string(trophy));
            host->trophyGiven(trophy);
        };
    }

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
    // Kanon.exe 0x14014ac70: at 0x14014b6b0 on for the keys, at 0x14014b6cc on for the text: the one seen last, and if there is none
    // the one that comes next.
    frame.skipKeysOff = forbidden || !script.startedWithParents() || input->keys.ctrlOff != 0;
    frame.mouseGestures = taskList->anyTask(TaskRule::MouseFlicks);
    const ReadFlags& read = machine->readFlags;
    if (script.lastNumber >= 0 && script.lastScript >= 0) frame.messageRead = read.isRead(script.lastScript, script.lastNumber);
    else if (script.nextNumber >= 0 && script.nextScript >= 0) frame.messageRead = read.isRead(script.nextScript, script.nextNumber);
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

// What the sounds read of the script. The wait for a picture: Kanon.exe 0x140157490 to 0x140157519 (in 0x140156d20), the same in
// CARTAGRA.exe 0x1401b3920, LUNARiA.exe 0x140152110, AIR.exe 0x140157720.
void Engine::State::tellSounds(SoundFrame& frame) {
    Script& script = *set.script;
    frame.fastRun = script.jumpState;
    frame.goingBack = script.restoring;
    frame.jumping = script.fromSave;
    frame.skipping = script.maySkipScene();
    frame.gap = script.variable(kVarVoiceLeast);
    frame.pictureOpening = set.screen && set.screen->opening() && (!script.restoring || script.fromSave) && !script.jumpedBack &&
                           !frame.skipping && script.variable(kVarPicturesAtOnce) == 0 && set.screen->list().waitsForFiles();
}

// Kanon.exe 0x140157d20, twice a frame.
void Engine::State::soundTick() {
    fillSettings();
    SoundFrame frame = sound->frame();
    frame.now = time->milliseconds();
    frame.frames = clock->counter();
    frame.minimised = minimised;
    sound->update(frame);
}

// Kanon.exe 0x14014ac70, 0x1402a3350 (both in Input), then 0x140095770.
void Engine::State::readKeysAndTouch(uint64_t ownKeys) {
    input->readKeysAndTouch(inputFrame(ownKeys));
    if (input->keys.held != 0 || input->pointers.down()) playerActed();
    rumble->readFrame(clock->units());  // in 0x140286000
    set.script->updateRunMarks();
    set.script->tellOthers();
    // 0x140095210, and the finger's way with the threshold 0x1404a5334, as 0x140154070 asks when a shake begins:
    // to the right, also with the option that rewinds in that direction.
    const int swipe = set.script->marks.swipe;
    const bool swiped = swipe != 0 && 0.2f < input->pointers.swipeAmount();
    rumble->noShakes = e.motion.hurrying || swiped;
    rumble->noShakeLists =
        (set.script->rules().shakeListNotWhenSkipping ? set.script->maySkipScene(false) : e.motion.hurrying) || swiped;
}

// Kanon.exe 0x1402b7310 from 0x1402b9190 on; LUNARiA.exe 0x1402a1310 from 0x1402a2ea3, AIR.exe 0x1402b68b0 from 0x1402b85f3
// (versions-base.md 4), CARTAGRA.exe 0x14031b270. The two marks 0x1416324c8 and 0x1416324c9 that the exe sets here and wherever
// it asks for the fingers are read by nobody but the code that sets them.
void Engine::State::endSkipByInput() {
    RunMarks& marks = set.script->marks;
    Keys& keys = input->keys;
    Mouse& mouse = input->mouse;
    Pointers& pointers = input->pointers;
    const uint64_t newKeys = keys.pressed & ~keys.used;
    const bool pressed = pointers[0].pressed;  // used up or not
    const bool middle = mouse.middle.pressed && !mouse.middle.used, right = mouse.right.pressed && !mouse.right.used;
    const bool clicked = pressed || middle || right;
    const auto useTap = [&] {
        if (pointers.down(0) || pointers.tapped(0)) pointers[0].usedTap = true;
    };
    const auto useKeys = [&](const std::vector<Action>& actions, uint64_t more) {
        for (const Action action : actions) more |= keys.of(action);
        keys.used |= keys.held & more;
    };
    const bool running = marks.skipping || marks.rewindMode != 0 || (skipEnd.fastestSkip && marks.fastestSkip) ||
                         (skipEnd.fastestRewind && marks.fastestRewind);
    if (running && (newKeys != 0 || clicked)) {
        if (right) mouse.right.used = true;
        marks.skipping = false;
        marks.rewindMode = 0;
        if (skipEnd.fastestSkip) marks.fastestSkip = false;
        if (skipEnd.fastestRewind) marks.fastestRewind = false;
        useTap();
        useKeys(skipEnd.runningUses, skipEnd.usesDecideAndCancel ? bit(Key::Decide) | bit(Key::Cancel) : 0);
    }
    if (skipEnd.askedEnds == SkipEndRules::Asked::Never) return;
    if (skipEnd.askedEnds == SkipEndRules::Asked::Jumps) {
        if (marks.skipAsked && (pointers.flicksRight() || pointers.flicksLeft() || keys.isPressed(Action::JumpForward) ||
                                keys.isPressed(Action::JumpBackward))) {
            marks.skipAsked = false;
            useTap();
        }
        return;
    }
    if (!marks.skipAsked && !(skipEnd.clickEndsLater && marks.fastestSkip)) return;
    // Only while the message window or the script has the input (Kanon.exe 0x1400c74f0 of each).
    const bool window = set.messageWin && set.messageWin->hasFocus();
    if (!window && !set.script->hasFocus()) return;
    // What the first block has used up doesn't count here any more.
    const bool rightLeft = right && !mouse.right.used;
    if ((newKeys & ~keys.used) != 0) {
        marks.skipAsked = false;
        if (skipEnd.clickEndsLater) marks.fastestSkip = false;
        useKeys(skipEnd.askedUses, 0);
    }
    if (!pressed && !middle && !rightLeft) return;
    if (!skipEnd.clickEndsLater) {
        if (rightLeft) mouse.right.used = true;
        marks.skipAsked = false;
        useTap();
        return;
    }
    // The page of the message window's buttons that is on show (Options::shortcutMenu says which of its lists), 0x1402272a0.
    if (pressed && e.options->shortcutMenu != 0 && set.messageWin) {
        ItemSelect* const buttons = set.messageWin->shownButtons();
        if (buttons && buttons->currentPage().itemAt(pointers[0].position) >= 0) return;
    }
    if (const Task* active = dynamic_cast<const Task*>(taskList->active()); active && active->skippingGoesOn) return;
    clickMenu = (rightLeft && e.options->rightClick == 0) || (middle && e.options->wheelButton == 2);
    clickEnds = true;
    useTap();
}

// CARTAGRA.exe 0x14031b270 behind the tasks' fibers.
void Engine::State::afterTasks() {
    if (!std::exchange(clickEnds, false)) return;
    const bool menu = std::exchange(clickMenu, false);
    if (menu && set.messageWin && !(set.systemMenu && set.systemMenu->startedWithParents())) set.messageWin->asked.menu = 1;
    set.script->marks.skipAsked = set.script->marks.fastestSkip = false;
}

// Kanon.exe 0x1402b7310 at 0x1402b9a60: the mark 0x140593b4e. The other way there, a picture in every frame in which the message
// window fades while Style's +0x4d5 (0x141640625) is set, is left out: no exe sets that mark.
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

// Kanon.exe 0x1402bab80 on: EndScene, the pad's vibration, the moving pictures' upkeep (0x14005e790).
void Engine::State::endScene() {
    canvas->endPass();
    host_run();
    if (input->keys.codePressed(0x7b)) keepScreenshot();
    rumble->endFrame(clock->units(), clock->counter());
    effects->endFrame();
    MovingPictures::Upkeep upkeep;
    if (set.screen) upkeep.screenOpening = set.screen->startedWithParents() && set.screen->opening();
    fonts->frame();
    textures->endFrame(upkeep);
}

// F12: the frame on show as a PNG named after the time (Kanon.exe 0x1402b5d90 asks for it in 0x141633e98, 0x1402b7310 takes it
// with 0x140273af0 at 0x1402bb550, 0x1402bbfa0 on a thread of its own names and writes it, through 0x1402592a0 and 0x14025ae40;
// CARTAGRA.exe 0x1403200e0, LUNARiA.exe 0x1402a5bb0, AIR.exe 0x1402bb390). The option for it (0x140514e2c) is on from the start
// and no page has it. A system hot key, Alt and Print Screen, does the same there; it is the desktop's here.
void Engine::State::keepScreenshot() {
    const std::vector<uint8_t> pixels = e.host->readTarget(0);
    const size_t count = static_cast<size_t>(e.width) * static_cast<size_t>(e.height);
    if (count == 0 || pixels.size() < count * 4) return;
    ThumbnailImage image;
    image.width = e.width;
    image.height = e.height;
    image.pixels.resize(count * 3);
    for (size_t i = 0; i < count; ++i) std::copy_n(&pixels[i * 4], 3, &image.pixels[i * 3]);
    const SaveDate date = SaveDate::now();
    std::array<char, 64> name{};
    std::snprintf(name.data(), name.size(), "%04d.%02d.%02d-%02d.%02d.%02d.png", date.year, date.month, date.day, date.hour, date.minute,
                  date.second);
    e.host->screenshot(name.data(), writeThumbnail(image));
}

// Kanon.exe 0x1402bb5a0 on: the loader's turn, config.dat when something changed.
void Engine::State::housekeeping() {
    loader->frame();
    set.app->settingsFrame();
}

void Engine::State::present() {
    // LITBUS_WIN32.exe in 0x507970: while a scenario is skipped every frame moves on, however fast the display is, unless variable
    // 26002 lets messages end alone or a scene has put skipping out of use: a film, an end roll (0x8bbf78, 0x8bbf74).
    Script& script = *set.script;
    if (FrameClock::stepsFor(e.game) == FrameClock::Steps::Whole && script.mainContext.notAtEnd && script.mayShorten() &&
        script.marks.windowBusy == 0 && !script.marks.filmRuns &&
        script.context().read(kVarMessageEndsAlone) == 0)
        clock->nextIsDue();
    e.host->present();
}

// ---- for the program around the engine ----------------------------------------------------------------------------------

// What the exe does when its loop ends (0x1402bbc49 on). The tasks hear nothing: slot 56, which ends a film and the end rolls, is
// for a machine that goes to sleep alone (WM_POWERBROADCAST with PBT_APMSUSPEND: Kanon.exe 0x1402b5d90 and 0x14015eda0,
// CARTAGRA.exe 0x140319dd0 and 0x1401bbec0, LUNARiA.exe 0x14029fed0 and 0x14015a300, AIR.exe 0x1402b53f0 and 0x14015fc10). An app
// in the background is a minimised window, behind which a film goes on; here time stands still for all of it instead.
void Engine::suspend() {
    State& s = *state_;
    App& app = *s.set.app;
    if (app.state() != FiberTask::State::Closed && !tasks->bootStep()) {
        SaveDataMan& saves = saveDataMan();
        if (saves.systemDataChanged()) {
            while (saves.saveStep(-1, true)) {}
        }
    }
    app.buildSettings(true);
    app.writeSettingsAtEnd();
    textures->keepRenders();
}

bool Engine::inStory() {
    Script& script = *state_->set.script;
    return script.startedWithParents() && !state_->set.titleMenu->startedWithParents();
}

// As the system menu's entry does: BackToTitle starts, which asks whether that is wanted.
bool Engine::returnToTitle() {
    State& s = *state_;
    if (!inStory() || s.set.backToTitle->startedWithParents() || s.set.dialog->startedWithParents()) return false;
    s.set.backToTitle->start();
    return true;
}

bool Engine::playScript(int number, int place) {
    State& s = *state_;
    Task& title = *s.set.titleMenu;
    Script& script = *s.set.script;
    if (!title.startedWithParents() || script.startedWithParents() || s.set.backToTitle->startedWithParents()) return false;
    SceneStage& stage = *s.stage;
    loader->cancel();
    stage.resetScript();
    script.openingAsked = 0;
    stage.clearPicture(Screen::kBlack);
    script.startAt(number, 0, false);
    Context& c = script.context();
    if (place != 0) {
        // The script's own first part, which a start behind it would leave out.
        c.fetch();
        if (c.command() == static_cast<int>(Op::STARTUP_BETGIN)) {
            while (c.notAtEnd && c.command() != static_cast<int>(Op::STARTUP_END)) {
                c.fetch();
                c.runOwn();
            }
        }
        // The first command at the place or behind it.
        if (const std::shared_ptr<const ScriptFile> file = s.machine->scripts().script(number)) {
            int32_t at = 0;
            while (at < place) {
                const ScriptInstruction one = file->at(at);
                if (one.command == ScriptInstruction::kEnd || one.next <= at) break;
                at = one.next;
            }
            place = at;
        }
        c.position = c.next = place;
        c.notAtEnd = c.started = true;
    }
    script.look.copyLight(c);
    script.findNextText();
    stage.chooseScript(nullptr);
    title.end();
    for (FiberTask* page : title.children()) page->end();
    return true;
}

bool Engine::openOptions() {
    State& s = *state_;
    if (!s.set.optionsPage || s.set.optionsPage->startedWithParents() || s.set.dialog->startedWithParents()) return false;
    // Only where the game itself opens it: from the title, or from the scenario while the script or the message window has
    // the input.
    FiberTask* active = tasks->active();
    const bool fromStory = inStory() && (active == s.set.script || active == s.set.messageWin);
    if (!fromStory && active != s.set.titleMenu) return false;
    // LUNARiA.exe's and LOOPERS.exe's message window has no button for it: there only the system menu opens it, and one that
    // hangs on nothing open would get no input.
    const auto& below = s.set.messageWin->children();
    if (fromStory && std::find(below.begin(), below.end(), s.set.optionsPage) == below.end()) {
        s.set.systemMenu->startWith(*s.set.optionsPage);
    } else {
        s.set.optionsPage->start();
    }
    return true;
}

// The skip mode's mark, as the key for it sets it (Script::askSkipMode()).
void Engine::setSkip(bool on) {
    Script& script = *state_->set.script;
    if (on) script.askSkipMode();
    else script.stopSkipping();
}

void Engine::setAuto(bool on) { state_->set.script->marks.autoMode = on ? 1 : 0; }

std::vector<Language> Engine::languages() {
    std::vector<Language> all;
    const std::vector<int>& offered = state_->optionRules.languages;
    if (offered.empty()) {
        for (int i = 0; i < languageCount(game); ++i) all.push_back(static_cast<Language>(i));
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
Task* Engine::findTask(std::string_view name) {
    if (Task* task = state_->set.find(name)) return task;
    if (game != LucaGame::Loopers && game != LucaGame::LittleBusters) return nullptr;
    // LOOPERS.exe has older names for the same pages (Data: its strings), and LITBUS_WIN32.exe, 0x50f2d0.
    static constexpr std::pair<std::string_view, std::string_view> kOlder[] = {
        {"task::Options", "task::ConfigWin"}, {"task::MessageLog", "task::BackLog"}, {"task::CGGallery", "task::CGMode"},
        {"task::Music", "task::MusicMode"},   {"task::OptionsSampleVoiceAdjust", "task::ConfigSampleVoiceAdjust"}};
    for (const auto& [newer, older] : kOlder)
        if (newer == name) return state_->set.find(older);
    return nullptr;
}
const std::vector<std::string>& Engine::gameTaskNames() { return state_->set.gameTasks; }
LogVoiceStage& Engine::stage() { return *state_->stage; }
PadRumble& Engine::rumble() { return *state_->rumble; }
void Engine::fillSettings() { state_->fillSettings(); }
const CgGallery& Engine::galleryTable() { return app().gallery; }

void Engine::log(const std::string& line) { host->log(line); }

namespace {
template <typename T>
T& there(T* task, const char* name) {
    if (!task) fail(std::string("Luca System: the task ") + name + " is not in this game");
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
Task& Engine::optionsPage() { return there(state_->set.optionsPage, "Options"); }
SaveDataMan& Engine::saveDataMan() { return there(state_->set.saveDataMan, "SaveDataMan"); }
SaveLoad& Engine::saveLoad() { return there(state_->set.saveLoad, "SaveLoad"); }
Screen& Engine::screen() { return there(state_->set.screen, "Screen"); }
std::string Engine::whatRuns() {
    std::string line;
    for (const Task* task : tasks->all()) {
        if (!task->startedWithParents()) continue;
        std::string name = task->name();
        if (name.starts_with("task::")) name.erase(0, 6);
        line += (line.empty() ? "" : " ") + name + (tasks->active() == task ? "*" : "");
    }
    if (hasScript() && script().context().scriptNumber() >= 0)
        line += " | script " + std::to_string(script().context().scriptNumber()) + " at " + std::to_string(script().context().position) + " text " + std::to_string(script().context().textNumber);
    if (state_->set.screen) {
        Screen& shown = *state_->set.screen;
        line += " | screen phase " + std::to_string(static_cast<int>(shown.phase())) + " step " + std::to_string(shown.step);
        for (const auto& node : shown.list().nodes()) {
            Image* image = node->image();
            if (!image || (image->stateNow() == -1 && image->asked.picture == 0)) continue;
            line += " [" + std::to_string(image->picture) + (image->usable() ? "" : " not usable") + " asked " + std::to_string(image->asked.picture) +
                    " alpha " + std::to_string(image->alphaNow(255)) + (image->visible ? "" : " hidden") + "]";
        }
    }
    return line;
}

bool Engine::hasScript() const { return state_->set.script != nullptr; }
Script& Engine::script() { return there(state_->set.script, "Script"); }
SelectWin& Engine::selectWin() { return there(state_->set.selectWin, "SelectWin"); }
SystemMenu& Engine::systemMenu() { return there(state_->set.systemMenu, "SystemMenu"); }
TitleMenu& Engine::titleMenu() { return there(state_->set.titleMenu, "TitleMenu"); }
Trophy& Engine::trophy() { return there(state_->set.trophy, "Trophy"); }
WallPaperPopup& Engine::wallPaperPopup() { return there(state_->set.wallPaperPopup, "WallPaperPopup"); }
SampleVoiceAdjust& Engine::sampleVoiceAdjust() { return there(state_->set.sampleVoiceAdjust, "OptionsSampleVoiceAdjust"); }
ShortcutMenuMinimum& Engine::shortcutMenuMinimum() { return there(state_->set.shortcutMenuMinimum, "ShortcutMenuMinimum"); }
BGMSelect& Engine::bgmSelect() { return there(state_->set.bgmSelect, "BGMSelect"); }
CGGallery& Engine::cgGallery() { return there(state_->set.cgGallery, "CGGallery"); }
Movies& Engine::movies() { return there(state_->set.movies, "Movies"); }
Music& Engine::music() { return there(state_->set.music, "Music"); }
EndingList& Engine::endingList() { return there(state_->set.endingList, "EndingList"); }
ChapterSelect& Engine::chapterSelect() { return there(state_->set.chapterSelect, "ChapterSelect"); }
ScenarioSelect& Engine::scenarioSelect() { return there(state_->set.scenarioSelect, "ScenarioSelect"); }

}  // namespace nyan::luca
