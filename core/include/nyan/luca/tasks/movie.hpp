#pragma once

// A film over the whole screen (class task::cMovie, Kanon.exe object 0x141636ef0, vtable 0x140496b30; CARTAGRA.exe 0x1417b5890,
// LUNARiA.exe vtable 0x140492358, AIR.exe object 0x1416e7470). The script's MOVIE starts it, the title and the gallery of movies
// do, too. It ends sounds and texts, plays the file, and leaves the picture the command names on the scenario's screen.
//
// The file itself is MoviePlayer's (movie_player.hpp). Offsets are Kanon.exe's. private/docs/luca-trace/sound.md 9, tasks-choices.md.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/movie_player.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

// Where the exes' films differ. The defaults are Kanon.exe's.
struct MovieTaskRules {
    // The message window is off while the film runs, even one that a task has opened (RunMarks::filmRuns). All but Kanon.exe.
    bool holdsMessages = false;
    // After it the screen opens without waiting for files that others have asked for (Screen::filmIsOn). All but Kanon.exe.
    bool screenOpensAtOnce = false;
    // It lies under the scenario's picture, not over it, and variable 30025 lets that picture go in so many ms when the film
    // begins. CARTAGRA.exe, and by its scripts SummerPocketsRB.exe.
    bool underScene = false;
    // Until the first picture is there the frames go on. CARTAGRA.exe and LITBUS_WIN32.exe (0x50e3d7); the others wait without giving one away.
    bool framesWhileOpening = false;
    // Its volume is the options' seventh, "videos"; while it fades out, the music's as in the others,
    // or with `videoVolumeFades` its own still. CARTAGRA.exe and KOUSAI_TOSHI.exe; the latter has the second as well.
    bool videoVolume = false;
    bool videoVolumeFades = false;
    // The colour a skipped film fades to stays until it is there. AIR.exe alone.
    bool waitsForCover = false;
    // This film (its name in the exe) fades to white when it is skipped, and the white goes away over the picture after it.
    // AIR.exe alone; 0 = none.
    uint64_t whiteFilm = 0;
    // The groups of pictures that go when the scenario's film is over: INIT 0 to 7 in Kanon.exe and CARTAGRA.exe, 0 to 8 in
    // LUNARiA.exe and AIR.exe.
    int sceneGroups = 8;
    // The oldest form, LITBUS_WIN32.exe 0x50df30. Who may skip it: kind 0 nobody; Cancel always; Decide and a tap with kind 2
    // always, with the others as the options allow skipping. A skipped film ends at once, and the right mouse button does nothing.
    bool early = false;
    // Its level is this, by the music's volume in the options against its default, and is set once at the start; the command's
    // level, variable 30023 and _movie_adjust count for nothing. LITBUS_WIN32.exe has it as an option without a row (0x88e648).
    // 0 = the others' way.
    int fixedLevel = 0;
    // The variables 26003 and 26038 are 0 again when it closes. All but HarmoniaFHD.exe and LITBUS_WIN32.exe.
    bool clearsVariables = true;
    // The sounds that began with it end with it. All but LITBUS_WIN32.exe.
    bool stopsEffects = true;
};
MovieTaskRules movieTaskRulesFor(const ExeImage& exe, LucaGame game);

class Movie : public Task {
public:
    explicit Movie(Engine& engine);  // Kanon.exe 0x1402d1e70
    ~Movie() override;

    // MOVIE's operands (script.md: 119).
    struct Command {
        std::string name;
        int32_t picture = 0;    // +0x18cc: what is on the screen afterwards; 0 = black
        int32_t sounds = 0;     // +0x18d0: 1 the music goes on; else it stops, and with 0 the voices at once
        // +0x18d4: who may skip it: 0 nobody, 1 who has read this place (Cancel and Decide), 2 the same, but only Cancel, 4 and 5
        // everybody, 3 and others Cancel at once and Decide as the options allow skipping.
        int32_t kind = 0;
        float volume = 1.0f;    // 0x140507e08
        int32_t skipFrames = -1;  // +0x56b0: it fades out in so many when it is skipped; below 0: Style::movieSkipDelay
        int32_t value = 0;      // +0x5684: nothing reads it
        std::array<int32_t, 2> effects{};  // +0x5688, +0x568c: sounds that begin with it on channels 0 and 1; 0 = none
    };
    // Starts it for the script, unless a jump runs through. Kanon.exe 0x1402d2230, CARTAGRA.exe 0x1403354d0, LUNARiA.exe
    // 0x1402b36d0, AIR.exe 0x1402d1060.
    void play(const Command& command);
    // The same for the title and the gallery: everybody may skip it, at once. Written out in Kanon.exe 0x140322df0 and 0x14007e690.
    // `after`: the picture that is on the screen then, 0 = black (LUNARiA.exe 0x1402b3780).
    void play(std::string_view name, float volume = 1.0f, int32_t after = 0);

    // ---- slots
    void init() override;          // 11: Kanon.exe 0x1402d21e0, CARTAGRA.exe 0x140335480, LUNARiA.exe 0x1402b3680, AIR.exe 0x1402d1010
    void main() override;          // 12: Kanon.exe 0x1402d2580, CARTAGRA.exe 0x1403357b0, LUNARiA.exe 0x1402b3ab0, AIR.exe 0x1402d1590
    void onStart() override;       // 14: Kanon.exe 0x1402d22e0, CARTAGRA.exe 0x140335580, LUNARiA.exe 0x1402b3810, AIR.exe 0x1402d1110
    void draw(DrawStep step) override;  // 18: Kanon.exe 0x1402d4360, CARTAGRA.exe 0x1403377b0, LUNARiA.exe 0x1402b58d0, AIR.exe 0x1402d3540
    void onEnd() override;         // 25: Kanon.exe 0x1402d44e0, CARTAGRA.exe 0x140337930, LUNARiA.exe 0x1402b5a50, AIR.exe 0x1402d3910
    void resetFields() override;   // 26: Kanon.exe 0x1402d4580, CARTAGRA.exe 0x1403379c0, LUNARiA.exe 0x1402b5af0, AIR.exe 0x1402d39a0
    void beforePresent() override;  // 28: Kanon.exe 0x1402d4310
    // 53: while it runs, the rebuilding of a state waits for it. Kanon.exe 0x1402d47a0, CARTAGRA.exe 0x140337b20, LUNARiA.exe
    // 0x1402b5d20, AIR.exe 0x1402d3ae0.
    bool rebuild() override { return startedWithParents(); }
    // 56: Kanon.exe 0x1402d47d0, CARTAGRA.exe 0x140337b50, LUNARiA.exe 0x1402b5d50, AIR.exe 0x1402d3b10
    void onSleep() override { endsNow_ = true; }
    void onJump() override;        // 55: Kanon.exe 0x1402d4720, CARTAGRA.exe 0x140337aa0, LUNARiA.exe 0x1402b5ca0, AIR.exe 0x1402d3a60

    // ---- wanted by others
    bool playerOpen() const { return player_ && player_->isOpen(); }  // 0x1416380f5
    // It is drawn, and nothing of the scenario is to be seen: the screen and the message window ask (0x14163a640 and not
    // 0x14163c581).
    bool coversScene() const { return shown_ && !overCapture; }
    // 0x14163a640 alone: the scenario's picture draws no transition over it (Kanon.exe 0x1401eb260, step 4). | Screen
    bool shown() const { return shown_; }
    bool stopped() const { return stopped_; }  // the player has ended it: 0x14163c580, for the gallery
    void stop();  // it is over with the next picture

    // 0x141048428 (the locked number 0x1410483f0): 1 from MAIN's start to the film's end. The loader's thread reads it
    // (Kanon.exe 0x1400d4d40).
    bool holdsLoader = false;
    // +0x5691: it is drawn over the kept picture of a page (Screen::capture()) and takes no input. Nothing in the four exes sets it.
    bool overCapture = false;

private:
    void quiet();             // MAIN's parts, in their order
    void waitForScene();
    void prepareSounds();
    bool open();
    void run();
    bool frame();             // false: this turn gave no frame away
    void takePicture();
    void clearScene();        // CARTAGRA.exe, variable 30025
    void followInput();
    void skip();
    void setLevel(bool fading);
    void leave();
    void whiteGoes();         // AIR.exe
    void scriptGoesOn();
    void restoreCursor();
    void drawPicture();       // Kanon.exe 0x1402ac470
    void closePlayer();
    bool scriptLive();
    bool read();              // the text the script stands at was read before

    Engine& engine_;
    MovieTaskRules rules_;
    Command command_;            // +0x18a0 on
    bool byScript_ = true;       // +0x5680 = 0
    std::unique_ptr<MoviePlayer> player_;  // +0xdf8
    std::array<Texture, 2> pictures_;      // the player's +0xb0, +0x1c8
    uint64_t losses_ = 0;        // TextureStore::losses() when they were made
    int32_t number_ = -1;        // +0x18c8: in GameFiles::movies()
    bool shown_ = false;         // +0x3750: a picture of it is on the screen
    bool resetsScene_ = false;   // +0x1968: it runs in the scenario, whose pictures go
    bool stopped_ = false;       // +0x5690
    bool jumped_ = false;        // +0x56a6: the script has gone to another place meanwhile
    bool cursorGoes_ = false;    // +0x56ab: the mouse cursor was hidden, and the mouse wasn't used since
    bool fading_ = false;        // MAIN's own: it was skipped and fades out
    Fader<int> cover_;           // +0x56b8: 0 to 255, the picture after it in its colour, or black
    Fader<int> level_;           // +0x5748: below 0, or the level of its sound, 0x8000 = full. Nothing in the four exes moves it
    int32_t frames_ = -1;        // +0x57d8: turns with a picture
    int32_t drawn_ = 0;          // +0x5670
    double drawnAt_ = 0.0;       // +0x5668
    bool firstDrawn_ = false;    // +0x5676: nothing sets it
    int32_t menu_ = 0;           // +0x56a0: nothing sets it; see leave()
    bool jumpsOn_ = false;       // +0x56a4: "next choice" was answered with yes
    bool jumpsBack_ = false;     // +0x56a5: "last choice"
    bool goOnSkips_ = false;     // +0x56a8: nothing sets it
    bool endsNow_ = false;       // +0x56aa: the machine went to sleep before the first picture
    int32_t lastMouse_ = 0;      // +0x56ac
    bool opening_ = false;       // CARTAGRA.exe +0x5c4c: MAIN runs and has no picture yet
    bool whiteFilm_ = false;     // AIR.exe +0x5b2c: this is the film of MovieTaskRules::whiteFilm
    bool filmRan_ = false;       // CARTAGRA.exe +0x5d6c, LUNARiA.exe +0x5c8c, AIR.exe +0x5c5c: RunMarks::filmRuns before it
};

}  // namespace nyan::luca
