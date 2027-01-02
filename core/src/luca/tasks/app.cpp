#include "nyan/luca/tasks/app.hpp"

#include <algorithm>

#include "nyan/common/error.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/boot_logo.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

AppRules appRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Harmonia: return AppRules::harmonia();
        case LucaGame::KousaiToshi: return AppRules::kousai();
        case LucaGame::SnowGlobe: return AppRules::snowGlobe();
        case LucaGame::Cartagra: return AppRules::cartagra();
        case LucaGame::Lunaria: return AppRules::lunaria();
        case LucaGame::Air: return AppRules::air();
        case LucaGame::SummerPocketsRB: return AppRules::summerPockets();
        case LucaGame::Loopers: return AppRules::loopers();
        case LucaGame::LittleBusters: return AppRules::littleBusters();
        default: return AppRules::kanon();
    }
}

App::App(Engine& engine)
    : Task(*engine.tasks), rules(appRulesFor(engine.game)), winFrame2(engine), sceneCapture(engine), engine_(engine) {}

// ---- slots -------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x1402db520: the window was asked to close.
void App::beforeFibers() {
    if (!closeAsked_) return;
    engine_.exit().start();
    closeAsked_ = false;
}

// Kanon.exe 0x1402db4b0: the title, or the scenario once it has run a command, fills the window to its edges.
bool App::drawsOverBars() {
    if (engine_.titleMenu().startedWithParents()) return true;
    Script& script = engine_.script();
    return script.startedWithParents() && script.context().line != 0;
}

// Kanon.exe 0x14015a4a0: everything the system data hold goes back (0x14015a540), the CG table is read (0x14001ea90). The
// exe also writes the data once to know their size (0x140b9d6ac), which only its buffer needs.
void App::resetSystemData() {
    engine_.systemData().reset();
    VariableStore& variables = engine_.script().context().variables;
    std::fill(variables.systemBits.begin(), variables.systemBits.end(), uint8_t{0});
    std::fill(variables.systemBytes.begin(), variables.systemBytes.end(), uint8_t{0});
    std::fill(variables.systemShorts.begin(), variables.systemShorts.end(), uint16_t{0});
    std::fill(variables.systemInts.begin(), variables.systemInts.end(), 0);
    engine_.scriptMachine().strings.names = systemDataNames(*engine_.exe, engine_.game);
    engine_.scriptMachine().resetReadFlags();
    GameFiles& files = *engine_.files;
    if (const std::optional<int> table = files.find(FileKind::Scripts, files.rules().galleryTable)) {
        const Bytes bytes = files.read(FileKind::Scripts, *table);
        TableReader reader(bytes);
        gallery = readCgGallery(reader, files.rules().plainGalleryTable);
        applyCgGallery(gallery, files);
    }
}

// Kanon.exe 0x1402d5510.
void App::init() {
    // The exe: its threads' priority (0x140507ddc = 0), no IME.
    resetSystemData();
    systemContent_ = engine_.saveDataMan().readSystemSave().value_or(Bytes());
    takeSystemData(systemContent_);
    // Then the exe sorts the picture archives into groups by their names (0x1400ce900), reads the tone curves and sets the
    // levels of three system sounds: GameFiles (FileRules::systemSoundLevels) and TextureStore::loadToneCurves() have that.
    registerChildren();
    // +0xd98 = there is a folder of script sources: only the developers' reloading asks.
}

void App::child(std::string_view name) {
    if (Task* task = engine_.findTask(name)) tasks().add(*task, name);
}

// The children in the exe's order (tasks-by-game.md 1); a name the game or this build doesn't have is passed over.
void App::registerChildren() {
    for (const char* name : {"task::Exit", "task::Script", "task::Screen", "task::BackToTitle"}) child(name);
    // LUNARiA.exe registers its TestTask here, a developers' trial that nothing starts.
    for (const char* name : {"task::BootLogo", "task::MessageWin", "task::SelectWin", "task::Movie", "task::LogVoice", "task::ClearSave"})
        child(name);
    // The game's own: Kanon.exe 0x140180d40 -> 0x1402f62f0, CARTAGRA.exe 0x1401e10a0 -> 0x140358d90, LUNARiA.exe 0x14017cdc0
    // -> 0x1402e29a0, AIR.exe 0x1401821b0 -> 0x1402f50b0.
    for (const std::string& name : engine_.gameTaskNames())
        if (Task* task = engine_.findTask(name)) tasks().addGameTask(*task, name);
    if (const std::optional<int> names = engine_.files->find(FileKind::Scripts, "_task")) {
        const Bytes bytes = engine_.files->read(FileKind::Scripts, *names);
        tasks().numberGameTasks(bytes);
    }
    for (const char* name : {"task::Dialog2", rules.dialogsTogether ? "task::BackLog" : "task::MessageLog", "task::SystemMenu", "task::TitleMenu", "task::SaveLoad"}) child(name);
    if (rules.optionsChild) child("task::Options");
    child("task::Trophy");
    // task::DebugConnect, behind the developers' switch 0x140583b0c.
    if (rules.dialogsTogether) {
        for (const char* name : {"task::SaveDataMan", "task::Dialog", "task::Dialog3", "task::LanguageIndicator"}) child(name);
        return;
    }
    for (const char* name : {"task::SaveDataMan", "task::Dialog", "task::LanguageIndicator", "task::Manual", "task::ManualHelp"}) child(name);
    child("task::HelpViewer");  // SummerPocketsRB.exe (its startup log)
    child("task::Dialog3");
    // task::DebugConsole, with DEBUG_CONSOLE on the command line.
}

// Kanon.exe 0x1402d6c40: all INITs are over.
void App::afterAllInits() {
    // The second reading (0x14015c030 with 1), after which the content is let go. The exe also makes the data once here, for the
    // size of its buffer (0x1412230e8).
    engine_.systemData().readAgain();
    takeSystemData(systemContent_);
    systemContent_.clear();
    // config.dat once more for the tasks' own records (0x1402cfce0): readSettings() gives them out when it is called with
    // the tasks there. (LITBUS_WIN32.exe reads it here only where it is not on a PC, 0x50f2d0; else its main thread has, 0x507970.
    // It is the same, as nothing else sets what the file holds.)
    const Language asked = engine_.language;
    readSettings();
    if (systemDataRulesFor(engine_.game).earlyForm) {
        engine_.language = static_cast<Language>(engine_.options->language);
        engine_.fillSettings();
    }
    // Not the exe's: whoever started the engine may have asked for a language since the first reading (Engine::setLanguage),
    // and the file still has the one before.
    if (const auto inFile = static_cast<Language>(engine_.options->language); inFile != asked) {
        engine_.language = inFile;
        engine_.setLanguage(asked);
    }
}

// Kanon.exe 0x1402d6dc0. The word SETUP on the command line (only the dialogs that delete saves, settings and trophies, then
// the window closes) is left out.
void App::main() {
    Dialog& dialog = engine_.dialog();
    // Damaged system data (state 2, 0x14028c0c0): the question is whether to look once more. Yes reads the file again until it
    // is a good one; no goes on with none, and the next save deletes the damaged one first.
    SaveDataMan& saves = engine_.saveDataMan();
    if (saves.systemState() == SaveState::Broken) {
        while (saves.systemState() == SaveState::Broken) {
            dialog.ask(Dialog::kQuestion, dialog.fixedText(FixedText::SystemDataBroken));
            dialog.rightClickCancels = false;
            while (dialog.startedWithParents()) Fiber::yield();
            if (dialog.answer != 1) break;
            if (std::optional<Bytes> content = saves.readSystemSave()) {
                resetSystemData();
                takeSystemData(*content);
                saves.keepSystemData();
            }
        }
        readSettings();
        engine_.fonts->setFace(engine_.options->font, false);
    }
    // The two speaker signs (0x140f65670, 0x140f67450) are only drawn by slot 18, for the developers.
    if (rules.frameName != 0 && engine_.exe && identifyExe(*engine_.exe).knownBuild) {
        if (const std::optional<int> id = engine_.files->find(FileKind::Images, engine_.exe->string(rules.frameName))) winFrame2.open(*id);
    }
    // The exe: full screen as the settings say (0x140270830); waits until the system sounds' channel has its files
    // (0x140157e30), shows an error that came up meanwhile, and waits for the thread that fills its caches (0x141048a90 == 3).
    const double began = engine_.clock->counter();
    while (engine_.clock->counter() - began < 4.0) Fiber::yield();
    // The window appears.
    BootLogo& logo = engine_.bootLogo();
    logo.start();
    while (logo.startedWithParents()) Fiber::yield();
    while (!engine_.loader->idle()) Fiber::yield();  // 0x1400d5000
    TitleMenu& title = engine_.titleMenu();
    for (;;) {
        do {
            title.start();
            while (title.startedWithParents()) Fiber::yield();
        } while (title.chosen == nullptr);
        // The developers' keys here read the scripts again (0x141034f28 & 1).
        while (title.chosen != nullptr && title.chosen->startedWithParents()) Fiber::yield();
    }
}

// ---- the fades ---------------------------------------------------------------------------------------------------------

int App::fadeValue(Fader<int>& fade) {
    fade.look(engine_.motion, engine_.motionRules);
    return fade.value();
}

// Kanon.exe 0x140095d50 over the whole screen.
void App::fill(uint32_t colour, int mode) {
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(engine_.width), static_cast<float>(engine_.height), colour, mode);
}

// Kanon.exe 0x1402b7310 at 0x1402ba130 (before its steps 7, 8 and 9), CARTAGRA.exe 0x14031b270 (9, 10, 0xb), LUNARiA.exe
// 0x1402998b0.. and AIR.exe's loop (8, 9, 10).
void App::drawFades(DrawStep before) {
    const auto alpha = [](int value) { return static_cast<uint32_t>(std::min(value, 0xff)) << 24; };
    const auto under = [&](Fader<int>& fade, uint32_t colour, int mode) {
        if (fadeValue(fade) == 0) return;
        fill(alpha(fadeValue(fade)) | colour, mode);
    };
    const auto shade = [&](Fader<int>& fade) {
        if (fade.stepOwn(engine_.motion, engine_.motionRules) == 0) return;
        const uint32_t colour = engine_.style->pageShade;
        const uint32_t a = std::min<uint32_t>((colour >> 24) * static_cast<uint32_t>(fadeValue(fade)) / 0xff, 0xff);
        fill((colour & 0xffffff) | a << 24, 1);
    };
    const auto over = [&](Fader<int>& fade, uint32_t colour, int skip) {
        if (fade.stepOwn(engine_.motion, engine_.motionRules, skip) == 0) return;
        fill(alpha(fadeValue(fade)) | colour, 1);
    };
    switch (before) {
        case DrawStep::Menu:
            if (rules.extraFades) under(extraBlack_, 0, 1);
            under(blackUnderMenus_, 0, 1);
            under(whiteUnderMenus_, 0xffffff, 1);
            under(lightUnderMenus_, 0xffffff, 2);
            break;
        case DrawStep::Popup:
            shade(menuShade_);
            if (rules.extraFades) shade(extraShade_);
            break;
        case DrawStep::Overlay:
            over(waitingSign_, 0, 0);
            over(blackOver_, 0, 1);
            over(whiteOver_, 0xffffff, 1);
            break;
        default: break;
    }
}

// ---- config.dat, config2.dat, data000.dat ----------------------------------------------------------------------------------

namespace {
const char kConfig[] = "config.dat";
const char kConfig2[] = "config2.dat";
}  // namespace

// Kanon.exe 0x1402cead0, CARTAGRA.exe 0x140331c50.
void App::buildSettings(bool now) {
    const OptionsRules optionRules = optionsRulesFor(engine_.game, static_cast<int>(voices_.characters.size()), static_cast<int>(engine_.language));
    std::vector<ConfigRecord> records;
    for (Task* task : tasks().all()) {
        if (task->name().empty()) continue;
        ConfigRecord record{task->name(), {}};
        task->writeConfig(record.data);
        if (!record.data.empty()) records.push_back(std::move(record));
    }
    // LITBUS_WIN32.exe asks no task for a record (0x50c660), but writes over what it has read: records in a file stay in it.
    if (optionRules.earlyForm) records = recordsRead_;
    config_ = writeConfigFile(*engine_.options, optionRules, records);
    config2_ = writeConfig2File(*engine_.options, optionRules);
    settingsBuilt_ = true;
    if (!now) return;
    // Kanon.exe 0x1402d0710, CARTAGRA.exe 0x1403336a0: each file only if it is another than the last one written.
    settingsBuilt_ = false;
    if (config_ != configWritten_ && engine_.saves().write(kConfig, config_)) configWritten_ = config_;
    if (config2_ != config2Written_ && engine_.saves().write(kConfig2, config2_)) config2Written_ = config2_;
}

// In the main loop: the counter (Kanon.exe 0x14170c788), the mark (0x141633f58), then the settings are built again as they are now and
// written. Kanon.exe 0x1402bb212 to 0x1402bb306 (the call with 1 at 0x1402bb2b7), CARTAGRA.exe 0x14031f40a, LUNARiA.exe 0x1402a4e78,
// AIR.exe 0x1402ba6bb.
void App::settingsFrame() {
    if (settingsFrames_ < 60) ++settingsFrames_;
    if (settingsFrames_ < 60 || !settingsBuilt_) return;
    buildSettings(true);
    settingsFrames_ = 0;
}

// Kanon.exe 0x1402ceed0 and, for the tasks' records, 0x1402cfce0 (0x14015f420: slot 63 of the task of that name, compared
// without regard to case; no class of the exes has one).
void App::readSettings() {
    const OptionsRules optionRules = optionsRulesFor(engine_.game, static_cast<int>(voices_.characters.size()), static_cast<int>(engine_.language));
    const Bytes file = engine_.saves().read(kConfig);
    if (!file.empty()) {
        configWritten_ = file;
        std::vector<ConfigRecord> records;
        readConfigFile(file, optionRules, *engine_.options, &records);
        recordsRead_ = records;
        for (const ConfigRecord& record : records) {
            for (Task* task : tasks().all()) {
                if (toLowerAscii(task->name()) != toLowerAscii(record.name)) continue;
                ByteReader reader(record.data);
                task->readConfig(reader);
                break;
            }
        }
    }
    const Bytes file2 = engine_.saves().read(kConfig2);
    if (!file2.empty()) {
        config2Written_ = file2;
        readConfig2File(file2, optionRules, *engine_.options);
    }
}

// Kanon.exe 0x1402bbc49, CARTAGRA.exe 0x14031fe0c.
void App::writeSettingsAtEnd() {
    if (!config_.empty() && engine_.saves().write(kConfig, config_)) configWritten_ = config_;
}

namespace {
// SystemData::Parts wants the names as lists; the script has three of each.
struct NameLists {
    std::array<std::vector<std::u16string>, 2> lists;
    explicit NameLists(const ScriptStrings& strings) {
        for (size_t i = 0; i < 2; ++i) lists[i].assign(strings.names[i].begin(), strings.names[i].end());
    }
    void giveBack(ScriptStrings& strings) const {
        for (size_t i = 0; i < 2; ++i)
            for (size_t n = 0; n < strings.names[i].size() && n < lists[i].size(); ++n) strings.names[i][n] = lists[i][n];
    }
};
}  // namespace

// Kanon.exe 0x14015c030.
void App::takeSystemData(const Bytes& content) {
    ScriptMachine& machine = engine_.scriptMachine();
    NameLists names(machine.strings);
    // LITBUS_WIN32.exe 0x46f9c0 would take the settings of the data's own block, the first time; on a PC (0x801c54 == 3) it has none.
    engine_.systemData().read(content, {engine_.script().context().variables, machine.readFlags, machine.scripts(), names.lists});
    names.giveBack(machine.strings);
}

// Kanon.exe 0x14015aa80.
Bytes App::systemDataBytes() {
    ScriptMachine& machine = engine_.scriptMachine();
    NameLists names(machine.strings);
    // The block in front stays empty: LITBUS_WIN32.exe 0x46f390 writes its settings there only where it is not on a PC.
    return engine_.systemData().write({engine_.script().context().variables, machine.readFlags, machine.scripts(), names.lists}, {});
}

}  // namespace nyan::luca
