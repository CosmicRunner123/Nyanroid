#pragma once

// What the tasks that begin and end the scenario (ExtraBase, BackToTitle) need of the rest of the game beyond Services: the
// other tasks, the script, the picture. In the exes these are global objects and functions; here the engine has one object
// for all of it. Every method names what it stands for, and nothing else happens in it.

#include <cstdint>
#include <string_view>

#include "nyan/luca/engine_var.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class SceneStage {
public:
    virtual ~SceneStage() = default;

    // The fades over everything (Kanon.exe 0x1405222c0, 0x140522350; AIR.exe 0x14051c030, 0x14051bfa0).
    virtual Fader<int>& black() = 0;
    virtual Fader<int>& white() = 0;

    virtual Task& title() = 0;          // TitleMenu
    virtual Task& script() = 0;         // Script
    virtual Task& backToTitle() = 0;    // BackToTitle
    virtual Task& messageWindow() = 0;  // MessageWin
    virtual Task& systemMenu() = 0;     // SystemMenu
    virtual Task& dialog() = 0;         // Dialog
    // The title draws itself into its picture again and shows that. Kanon.exe 0x140322670, CARTAGRA.exe 0x14038db90.
    virtual void retakeTitle() = 0;
    // The title is over: the main loop goes on with the script. `page` is told when the way leads back (0x141699780),
    // nullptr leaves that as it is; 0x141699788 = 0. Kanon.exe 0x141699778.
    virtual void chooseScript(FiberTask* page) = 0;
    virtual FiberTask* pageBehind() = 0;  // 0x141699780
    // The cursor of the system menu goes back to its beginning: its slot 40 (Kanon.exe 0x14031acb0).
    virtual void forgetMenuPlace() = 0;

    // ---- the script
    virtual void resetScript() = 0;                               // the main context, Kanon.exe 0x14017ea70
    virtual int32_t variable(int32_t number) = 0;                 // 0x1401055e0
    virtual void setVariable(int32_t number, int32_t value) = 0;  // 0x140105a70
    virtual int32_t variable(EngineVar variable) = 0;
    virtual void setVariable(EngineVar variable, int32_t value) = 0;
    // Starts script `name` at `label` (its beginning if there is none), if there is such a script: ScriptLabels::find(),
    // then 0x1401f7410(script task, number, place, 0). In both cases it stands still at first (0x1414d1ed9 = 0), the context
    // for looking ahead is set up from the main one (0x140180a50) and the first text looked for (0x1402072a0).
    // 0x1414dffc8 = 0 before all that.
    virtual void startScript(std::string_view name, std::string_view label) = 0;
    // The main context runs from now on: its notAtEnd (0x1414d1ed9) = 1, which startScript() leaves at 0.
    virtual void letScriptRun() = 0;
    // Run mode, auto mode, swipes and the marks that belong to them go back (0x140bf6818, 0x140583b10 to b17, 0x140593b34
    // to b50; run mode 1 with 0x1400a1180), then 0x140095770.
    virtual void stopRunning() = 0;
    virtual void forbidSaving() = 0;  // 0x140507e0c = 0

    // ---- the picture
    // Kanon.exe 0x1401edcf0 (screen, picture, 0): 65000 white, 65001 black.
    virtual void clearPicture(int picture) = 0;
    virtual int coveringPicture() = 0;  // 0x1401ee980
    // The colour a scene begins with (AIR.exe 0x14158ff34: 65000 or 65001), and the main context's background record.
    virtual int startColour() = 0;
    virtual void setBackground(int picture) = 0;  // AIR.exe [0x141582770]+0x4c
    // The commands INIT -1 and INIT 0 to groups - 1 (Kanon.exe 0x140197f60).
    virtual void initScene(int groups) = 0;
    virtual void resetLayers() = 0;  // all 32, 0x140140870
    virtual void commitScene() = 0;  // 0x140198630
    // All pictures of the scene, of the new and the old one, and their INIT marks: Kanon.exe 0x140110610 and 0x1401102d0
    // for each of them, in LUNARiA.exe and AIR.exe for one group more.
    virtual void resetPictures() = 0;

    // ---- sounds
    // The scenario's music and its record: Kanon.exe 0x14009adf0(frames, 0); with 0 it fades out for good in 8 frames.
    virtual void stopMusic(int frames) = 0;
    // The 24 effects end at once, and the main context's records of them are emptied (0x1414d29c8 on, 0xb0 bytes each).
    virtual void stopEffects() = 0;
    // The music `number` as the script's BGM command starts it: once more from the beginning, full volume, over and over
    // (the main context's record and 0x1400a79b0); it counts as heard. 0 = none.
    virtual void playMusic(int number) = 0;

    // ---- questions, and what is behind the scenario
    enum class Question {
        ToTitle,  // Kanon.exe 0x1410358b0, CARTAGRA.exe 0x1410e7230
        ToPage,   // back to where the scene was started: 0x141035830, 0x1410e7110
        ToPageOfVariable,  // CARTAGRA.exe 0x1410e71a0, see BackToTitleRules
    };
    // Opens the dialog with its shade there at once, in the colour 0x141640724; kind 0, no answer chosen yet.
    // Kanon.exe 0x1401b3710.
    virtual void ask(Question question) = 0;
    virtual int answer() = 0;           // dialog +0x420c: 1 = yes, below 0 = none yet
    virtual bool dialogLeaves() = 0;    // +0x423f
    virtual bool dialogListRuns() = 0;  // its list's +0x185 and +0x186
    virtual void keepDialog(bool on) = 0;  // +0x4236: it stays on the screen when it has been answered, until its end()
    // The ways back (undo, log), and what a jump leaves behind: 0x140b9f698, 0x140b9deec, 0x1414db440, 0x1414db448,
    // 0x1414dffcc, 0x1414d42a0 = 0.
    virtual void forgetWaysBack() = 0;
    virtual bool systemDataChanged() = 0;  // since it was written last, 0x1401e5010
    // Writes it, and says so meanwhile: 0x1401b3710(dialog, 6, 0x141035730), 0x1401e2450.
    virtual void saveSystemData() = 0;

    // For every cItemSelect of the page: CARTAGRA.exe 0x140293990. Only with ExtraRules::wakesLists.
    virtual void wakeLists(FiberTask& page) = 0;
};

}  // namespace nyan::luca
