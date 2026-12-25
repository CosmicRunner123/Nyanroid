#pragma once

#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/services.hpp"

namespace nyan::luca {

class SaveStorage;
class ScriptMachine;
class ScriptSounds;
class SystemData;
class TimeSource;  // frame_clock.hpp

// The engine's tasks, each in tasks/<file>.hpp under the exe's own name.
class App;
class AllOut;
class BackToTitle;
class BootLogo;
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
class SaveDataMan;
class SaveLoad;
class ScenarioSelect;
class Screen;
class Script;
class SelectWin;
class SystemMenu;
class TitleMenu;
class Trophy;

struct EngineSetup {
    std::shared_ptr<const GameFolder> folder;
    std::shared_ptr<SaveStorage> saves;
    EngineHost* host = nullptr;
    // The language of a first start; the options file replaces it. The exes ask Steam (saves.md 7.1).
    Language language = Language::English;
    // What the frame clock and every wait of the main loop go by (FrameClock::time()); nullptr = the system's clock. The
    // app's own stands still while the app is in the background, and its sleep() keeps the display going.
    TimeSource* time = nullptr;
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
    bool returnToTitle();  // without a question (BackToTitle). False if it can't be done now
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
    LanguageList& languageList();  // not in CARTAGRA.exe
    LogVoice& logVoice();
    Manual& manual();
    ManualHelp& manualHelp();
    MessageLog& messageLog();
    MessageWin& messageWin();
    Movie& movie();
    OptionsMenu& optionsMenu();
    SaveDataMan& saveDataMan();
    SaveLoad& saveLoad();
    Screen& screen();
    Script& script();
    SelectWin& selectWin();
    SystemMenu& systemMenu();
    TitleMenu& titleMenu();
    Trophy& trophy();
    // The extras: pages of the title. The last three are only there in the game that has them (CARTAGRA.exe; LUNARiA.exe; AIR.exe);
    // elsewhere they throw nyan::Error.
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
