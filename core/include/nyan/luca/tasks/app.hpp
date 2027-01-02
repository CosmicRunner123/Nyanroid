#pragma once

// The task every other one hangs on (class cApp, Kanon.exe object 0x14163f330, vtable slots at 0x1402b6740.., 0x1402bc230..,
// 0x1402d5510..; CARTAGRA.exe INIT 0x1403388b0, LUNARiA.exe 0x1402b6d50, AIR.exe 0x1402d4830). Its INIT makes the engine's tasks
// known, its MAIN is the game from the first logo on: logos, then title and scenario in turns. It also owns what the exes keep as
// global objects beside it: the fades the main loop draws between the tasks, and the bytes of config.dat.
//
// Left out, because a phone or Linux has no use for it or only the developers reach it: the command line word SETUP (MAIN's delete
// dialogs), slot 18 (0x1402d8fb0: frame times, sound and loader numbers and the speaker's sign, all behind the switch 0x140583b0c),
// slot 23's window (full screen, window size: 0x1402bc230), slot 26 (0x1402bc540: the window is closed), slot 32 (0x1402db560:
// window messages, of which the keys are the developers'), the reloading of scripts by a key in MAIN (0x141034f28 & 1), the
// tasks DebugConnect and DebugConsole, LUNARiA.exe's TestTask, and slots 37 to 39, which are GameFiles' and TextureStore's work
// here. private/docs/luca-trace/tasks-engine.md has the table.

#include <string>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

struct AppRules {
    // "PARTS/WINFRAME2" as the exe has it (MAIN); 0 = not looked up.
    uint64_t frameName = 0;
    // CARTAGRA.exe: the options screen is a child of the App, behind SaveLoad (0x1403388b0).
    bool optionsChild = false;
    // CARTAGRA.exe: a second black under the menus and a second shade behind them (0x14059fd20, 0x14059ffb0), drawn before
    // and after the others' (main loop 0x14031b270).
    bool extraFades = false;
    // LITBUS_WIN32.exe 0x50f2d0: Dialog3 comes right behind Dialog, and LanguageIndicator is the last.
    bool dialogsTogether = false;

    static AppRules kanon() { return {0x140497a38, false, false}; }
    static AppRules cartagra() { return {0x1405077a8, true, true}; }
    static AppRules lunaria() { return {0x140493288, false, false}; }
    static AppRules air() { return {0x14048fe90, false, false}; }
    // HarmoniaFHD.exe 0x1402b6b00, 0x1402b8e20; planetarian_SnowGlobe.exe 0x1402dcc20, 0x1402de4c0; KOUSAI_TOSHI.exe 0x140310190, 0x140311a80.
    // The last two have more fades of CARTAGRA.exe's kind (0x140532d40; 0x14059dcb0, 0x14059dd40), which nothing in them ever starts.
    static AppRules harmonia() { return {ExeImage::kHere | 0x14047f268, false, false}; }
    static AppRules snowGlobe() { return {ExeImage::kHere | 0x1404a3ee8, false, false}; }
    static AppRules kousai() { return {ExeImage::kHere | 0x140503de8, false, false}; }
    // Not checked in SummerPocketsRB.exe: its startup log has Options under SystemMenu, as Kanon.exe; guess: no extra fades.
    static AppRules summerPockets() { return {}; }
    // Not checked in LOOPERS.exe. guess: LUNARiA.exe's.
    static AppRules loopers() { return {}; }
    // LITBUS_WIN32.exe 0x50fcd0: looks for no such picture. Its options are no child of the App either (0x50f2d0).
    static AppRules littleBusters() { return {.dialogsTogether = true}; }
};
AppRules appRulesFor(LucaGame game);

class App : public Task {
public:
    explicit App(Engine& engine);

    AppRules rules;

    // ---- slots
    void beforeFibers() override;    // 1: Kanon.exe 0x1402db520
    void init() override;            // 11: 0x1402d5510, CARTAGRA.exe 0x1403388b0, LUNARiA.exe 0x1402b6d50, AIR.exe 0x1402d4830
    void main() override;            // 12: 0x1402d6dc0, 0x14033a710, 0x1402b86d0, 0x1402d6110
    void afterAllInits() override;   // 13: 0x1402d6c40
    bool drawsOverBars() override;   // 30: 0x1402db4b0

    // ---- the fades of the main loop (Kanon.exe 0x1402b7310 from 0x1402ba130 on); each is drawn when its value isn't 0, with
    // an alpha of at most 255. Addresses: Kanon.exe, CARTAGRA.exe, LUNARiA.exe, AIR.exe.
    Fader<int>& blackUnderMenus() { return blackUnderMenus_; }  // 0x140522110, 0x14059ff20, 0x140523dd0, 0x14051bdf0
    Fader<int>& whiteUnderMenus() { return whiteUnderMenus_; }  // 0x140522080, 0x14059fe90, 0x140523d40, 0x14051bd60
    Fader<int>& lightUnderMenus() { return lightUnderMenus_; }  // 0x140521fa0, 0x14059fdb0, 0x140523c60, 0x14051bc80: white, added
    Fader<int>& menuShade() { return menuShade_; }              // 0x1405221a0, 0x1405a0040, 0x140523e60, 0x14051be80
    Fader<int>& waitingSign() { return waitingSign_; }          // 0x140522230, 0x1405a00d0, 0x140523ef0, 0x14051bf10: black
    Fader<int>& blackOver() { return blackOver_; }              // 0x1405222c0, 0x1405a0160, 0x140523f80, 0x14051c030
    Fader<int>& whiteOver() { return whiteOver_; }              // 0x140522350, 0x1405a01f0, 0x140524010, 0x14051bfa0
    Fader<int>& extraBlack() { return extraBlack_; }            // CARTAGRA.exe 0x14059fd20
    Fader<int>& extraShade() { return extraShade_; }            // CARTAGRA.exe 0x14059ffb0
    // What the main loop puts before a step of the drawing: Menu, Popup and Overlay have something.
    void drawFades(DrawStep before);

    // ---- settings and tables
    const VoiceTable& voices() const { return voices_; }  // Kanon.exe 0x1416405a8, 0x1416405b0: the characters of _voice_param
    void setVoices(VoiceTable table) { voices_ = std::move(table); }
    // config.dat and config2.dat are made anew from the settings and the tasks (Kanon.exe 0x1402cead0, CARTAGRA.exe
    // 0x140331c50); `now`: and written (0x1402d0710, 0x1403336a0), else the main loop does that within a second.
    void buildSettings(bool now);
    void writeSettings() { buildSettings(true); }
    // The main loop's part (Kanon.exe 0x1402bb5a0 on): every 60th frame, if something was built since.
    void settingsFrame();
    // Kanon.exe 0x1402ceed0, CARTAGRA.exe 0x140331de0: the settings from both files; without them the defaults stay.
    void readSettings();
    // The exe's end (Kanon.exe 0x1402bbc49, CARTAGRA.exe 0x14031fe0c): config.dat as it was last built, without comparing.
    void writeSettingsAtEnd();
    // The system data as the game goes on with them (Kanon.exe 0x14015c030), and as they are to be written (0x14015aa80).
    // Reading and writing the file is SaveDataMan's.
    void takeSystemData(const Bytes& content);
    Bytes systemDataBytes();

    // The window is to close (+0xdc8; the window procedure sets it at WM_CLOSE): Exit opens with its question.
    void askToClose() { closeAsked_ = true; }

    Image winFrame2;  // 0x14163d550: opened by MAIN

    // ---- wanted by others: the picture of the scene for a save or for a menu to stand in front of (0x141046190, CARTAGRA.exe
    // 0x1410fa0e0). Whoever wants one sets captureAsked (0x140593b4e): 1 = up to the scene's top, 2 = with the message window;
    // the main loop makes it in the same frame, and lets it go in the first frame nobody asks.
    int captureAsked = 0;
    RenderPicture sceneCapture;
    CgGallery gallery;  // _cggallery (0x14001ea90), read by INIT

private:
    void registerChildren();
    void child(std::string_view name);
    void resetSystemData();  // 0x14015a4a0
    int fadeValue(Fader<int>& fade);
    void fill(uint32_t colour, int mode);

    Engine& engine_;
    Fader<int> blackUnderMenus_, whiteUnderMenus_, lightUnderMenus_, menuShade_, waitingSign_, blackOver_, whiteOver_;
    Fader<int> extraBlack_, extraShade_;
    VoiceTable voices_;
    Bytes voiceTableBytes_;       // VoiceTable points into it
    bool closeAsked_ = false;     // +0xdc8
    // The files as they were last built and last written: Kanon.exe 0x140572e48, 0x140572d90 (config.dat), 0x140572dc0,
    // 0x140572df0 (config2.dat); the mark 0x141633f58 and the frame counter 0x14170c788.
    Bytes config_, configWritten_, config2_, config2Written_;
    std::vector<ConfigRecord> recordsRead_;  // OptionsRules::earlyForm: the tasks' records of the file that was read
    bool settingsBuilt_ = false;
    int settingsFrames_ = 0;
    Bytes systemContent_;  // of the file (0x141220f88), between INIT and the end of all INITs

    friend class Engine;
};

}  // namespace nyan::luca
