#pragma once

// Every task object of a game, made in one place (registry.cpp). In the exes they are global objects; here an Engine owns a set.

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class ScriptCommands;

struct TaskSet {
    // By the name each is registered under, in the order they were made.
    std::vector<std::pair<std::string, Task*>> named;
    std::vector<std::string> gameTasks;  // the game's own, in the exe's order of registering
    std::vector<std::string> missing;    // names the game has and this build has no class for

    App* app = nullptr;
    AllOut* allOut = nullptr;
    BackToTitle* backToTitle = nullptr;
    BootLogo* bootLogo = nullptr;
    BGMSelect* bgmSelect = nullptr;
    CGGallery* cgGallery = nullptr;
    ChapterSelect* chapterSelect = nullptr;
    ClearSave* clearSave = nullptr;
    Dialog* dialog = nullptr;
    Dialog* dialog2 = nullptr;
    Dialog* dialog3 = nullptr;
    EndingList* endingList = nullptr;
    Exit* exit = nullptr;
    LanguageIndicator* languageIndicator = nullptr;
    LanguageList* languageList = nullptr;
    LogVoice* logVoice = nullptr;
    Manual* manual = nullptr;
    ManualHelp* manualHelp = nullptr;
    MessageLog* messageLog = nullptr;
    MessageWin* messageWin = nullptr;
    Movie* movie = nullptr;
    Movies* movies = nullptr;
    Music* music = nullptr;
    OptionsMenu* optionsMenu = nullptr;
    Task* optionsPage = nullptr;  // the same, or LITBUS_WIN32.exe's EarlyConfigWin
    SampleVoiceAdjust* sampleVoiceAdjust = nullptr;
    SaveDataMan* saveDataMan = nullptr;
    SaveLoad* saveLoad = nullptr;
    ScenarioSelect* scenarioSelect = nullptr;
    Screen* screen = nullptr;
    Script* script = nullptr;
    SelectWin* selectWin = nullptr;
    ShortcutMenuMinimum* shortcutMenuMinimum = nullptr;
    SystemMenu* systemMenu = nullptr;
    TitleMenu* titleMenu = nullptr;
    Trophy* trophy = nullptr;
    WallPaperPopup* wallPaperPopup = nullptr;

    Task* find(std::string_view name) const;
    // Ends the objects, the last made first.
    void clear();
    ~TaskSet() { clear(); }

    std::vector<std::unique_ptr<FiberTask>> owned;
};

// The App and the Script, which the engine's other objects need before the rest is made.
void makeApp(Engine& engine, TaskSet& set);
void makeScript(Engine& engine, TaskSet& set, ScriptCommands& commands);
// Everything else the game has. A name without a class is noted in `missing` and logged.
void makeTasks(Engine& engine, TaskSet& set);

}  // namespace nyan::luca
