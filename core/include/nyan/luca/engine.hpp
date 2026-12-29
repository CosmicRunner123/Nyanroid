#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/services.hpp"

namespace nyan::luca {

class SaveStorage;
class ScriptMachine;
class ScriptSounds;
class SystemData;
class TimeSource;  // frame_clock.hpp
class LogVoiceStage;  // tasks/log_voice.hpp
class Task;

// The engine's tasks, each in tasks/<file>.hpp under the exe's own name.
class App;
class AllOut;
class BackToTitle;
class BootLogo;
class BGMSelect;
class CGGallery;
class ChapterSelect;
class ClearSave;
class Dialog;
class EndingList;
class EvScroll;
class Exit;
class LanguageIndicator;
class LanguageList;
class LogVoice;
class Manual;
class ManualHelp;
class MessageLog;
class MessageWin;
class Movie;
class Movies;
class Music;
class OptionsMenu;  // class cOptions; Options are the settings themselves
class PadRumble;    // rumble.hpp
class SampleVoiceAdjust;
class SaveDataMan;
class SaveLoad;
class ScenarioSelect;
class Screen;
class Script;
class SelectWin;
class ShortcutMenuMinimum;
class SystemMenu;
class TitleMenu;
class Trophy;
class WallPaperPopup;
struct CgGallery;  // params.hpp

struct EngineSetup {
    std::shared_ptr<const GameFolder> folder;
    std::shared_ptr<SaveStorage> saves;
    EngineHost* host = nullptr;
    // The language of a first start; the options file replaces it. The exes ask Steam (saves.md 7.1).
    Language language = Language::English;
    // What the frame clock and every wait of the main loop go by (FrameClock::time()); nullptr = the system's clock. The
    // app's own stands still while the app is in the background, and its sleep() keeps the display going.
    TimeSource* time = nullptr;
    // For tests: so many bytes for each kind of file the loader keeps and for the textures. 0 = as many as the device allows.
    size_t room = 0;
};

// One running game: the exe's global objects and its main loop. Tasks and screens find each other through it.
//
// Everything of it runs on one thread, the tasks in fibers of that thread.
class Engine : public Services {
public:
    // Opens the game; throws nyan::Error if it can't be played. The tasks' INITs run in the first frames.
    explicit Engine(EngineSetup setup);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // One turn of the main loop: input that has arrived, all tasks, the picture. The passes go to the host.
    void frame();

    // ---- for the program around the engine (render's LucaSession), between two frames only. Nothing of this is in the
    // exes: it is what an app's menu and an app's life need.
    // The app goes to the background or ends, and may never come back: what the exe writes at its end is written now
    // (data000.dat, config.dat, config2.dat), and the sounds' and tasks' sleep() begins. The next frame() wakes them.
    void suspend();
    // The scenario runs, so that returnToTitle() and openOptions() make sense.
    bool inStory();
    bool returnToTitle();  // BackToTitle, which asks first, as from the game's own menu. False if it can't be done now
    // From the open title: runs script `number` from the command at `place` as if a page of the title had begun it (what
    // ExtraBase::playScene() does with SceneCall::forGood). False if the title isn't open. For nyan-cli's `playall`.
    bool playScript(int number, int place);
    bool openOptions();    // the game's own screen. False if it can't be done now
    void setSkip(bool on);
    void setAuto(bool on);
    std::vector<Language> languages();  // the ones the game offers, in the order of its options screen
    void setLanguage(Language language);  // as the options screen does it: kept in config.dat

    // ---- the exe's global objects beyond Services
    SaveStorage& saves();
    SystemData& systemData();
    ScriptMachine& scriptMachine();
    ScriptSounds& scriptSounds();

    // ---- for the App (tasks/app.hpp) and the stage
    // The object made for a task's name ("task::Script", a game's own "Snow"); nullptr if the game has none of that name or
    // this build has no class for it yet (tasks/registry.cpp says which).
    Task* findTask(std::string_view name);
    // The game's own tasks in the order the exe registers them (Kanon.exe 0x1402f62f0), those without a class left out.
    const std::vector<std::string>& gameTaskNames();
    // What the tasks ask the engine for instead of each other: SceneStage and LogVoiceStage (stage.cpp).
    LogVoiceStage& stage();
    // The menus' voices (Kanon.exe 0x1402f2dd0, CARTAGRA.exe 0x140355a90, LUNARiA.exe 0x1402de650, AIR.exe 0x1402f1bb0).
    // event 0x15: a sample of the character, as loud as their volume; 0x14: what sounds of them ends, and so does the
    // first voice of the scenario; others end the menus' voices alone, if these are on. character -1 = Options::systemVoice.
    void playMenuVoice(int event, int character = -1);  // core/src/luca/menu_voice.cpp
    // The pad's vibration (Kanon.exe 0x141074300).
    PadRumble& rumble();
    // The exe has one object for the settings (0x140514cc0) that sounds and vibration read; here they have their own copies,
    // which are filled in every frame. Whoever changes a setting and uses it in the same frame calls this.
    void fillSettings();
    void log(const std::string& line);

    // ---- tasks
    App& app();
    AllOut& allOut();
    BackToTitle& backToTitle();
    BootLogo& bootLogo();
    ClearSave& clearSave();
    Dialog& dialog();   // task::Dialog; the exe has three of the class
    Dialog& dialog2();
    Dialog& dialog3();
    Exit& exit();
    LanguageIndicator& languageIndicator();
    LanguageList& languageList();  // CARTAGRA.exe has the class, but its options have another child: see language_list.hpp
    LogVoice& logVoice();
    Manual& manual();
    ManualHelp& manualHelp();
    MessageLog& messageLog();
    MessageWin& messageWin();
    Movie& movie();
    OptionsMenu& optionsMenu();
    Task& optionsPage();  // the same, or the page of LITBUS_WIN32.exe, which is another class
    SaveDataMan& saveDataMan();
    SaveLoad& saveLoad();
    SampleVoiceAdjust& sampleVoiceAdjust();  // child of the options
    Screen& screen();
    Script& script();
    // For the tools: the tasks that are open, the one with the input marked by a star, and where the script stands.
    std::string whatRuns();
    bool hasScript() const;  // not yet while the first scripts of SCRIPT.PAK set up its tables, before any task is made
    SelectWin& selectWin();
    ShortcutMenuMinimum& shortcutMenuMinimum();  // only in CARTAGRA.exe
    SystemMenu& systemMenu();
    TitleMenu& titleMenu();
    Trophy& trophy();
    WallPaperPopup& wallPaperPopup();  // cWallPaperPopup, tasks/wall_paper_popup.hpp: started by the script's TASK command
    // Wanted by WallPaperPopup: the table _cggallery as readCgGallery() gives it (Kanon.exe 0x140bd23b0).
    const CgGallery& galleryTable();
    // The extras: pages of the title. The last three are only there in the game that has them (CARTAGRA.exe; LUNARiA.exe; AIR.exe);
    // elsewhere they throw nyan::Error.
    BGMSelect& bgmSelect();  // the choice of the gallery's music, a child of CGGallery and RecordList
    CGGallery& cgGallery();
    Movies& movies();
    Music& music();
    EndingList& endingList();
    ChapterSelect& chapterSelect();
    ScenarioSelect& scenarioSelect();

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace nyan::luca
