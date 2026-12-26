#pragma once

// LUNARiA.exe's end roll (class task::cEndRoll, vtable 0x14049e690, object 0x1417806f0): 34 pages of credits over a scene that
// is emptied meanwhile, one after the other by the display's time, with a piece of music of its own.
//
// It is made to stand in for a film (class cMovieTask), but nothing in the exe puts a task into the map of films (0x140fa5800):
// the script starts it with TASK.
//
// The class also has AIR.exe's scrolling credits. Here their first frame (600964) lies far behind the last one (13906), so the
// pages stand still; prepareDraw() is ported all the same. Two more members are only made and drawn, never filled: a second list
// (+0x1090) and the dark edges at the top and the bottom (+0x1b70). They are left out.

#include <array>
#include <span>
#include <string>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

class Engine;

class LunariaEndRoll : public Task, public FilmTask {
public:
    explicit LunariaEndRoll(Engine& engine);  // 0x140358bd0

    // ---- slots
    void prepareDraw() override;                   // 3: 0x14035a610
    void main() override;                          // 12: 0x140358fe0
    void onStart() override;                       // 14: 0x140358f10
    void afterFibers() override;                   // 15: 0x14035a420
    void draw(DrawStep step) override;             // 18: 0x14035a790
    void listFiles(FileList& files) override;      // 31: 0x14035a9a0
    void startFromScript(ScriptVm& script) override;  // 38: 0x14008b680
    void onSleep() override;                       // 56: 0x14035a950
    // 1 (0x140358fb0) halves the time for AIR.exe's pictures (+0x1ab8), which are not here: nothing reads it.

    // ---- as a film
    void playFilm(const std::string& name, int32_t picture) override;  // 0x14008b6a0
    bool filmStopped() const override { return stopped_; }
    void listFilmFiles(FileList& files, const std::string& name) override;  // 84: 0x140358e70

    static constexpr int kPages = 34;
    // A page comes or goes, so many ms after the start.
    struct Turn {
        int32_t page;
        int32_t time;
        bool comes;
    };
    static constexpr int kTurns = 2 * kPages - 1;  // the last page stays
    static std::span<const Turn, kTurns> turns();

private:
    static constexpr double kNotStarted = -1.0;

    bool covering();     // it was ended, and the black over everything moves
    bool stillCovers();  // the same while it has not begun
    void timeline();     // 0x140359c10, a fiber of its own
    void leave();

    Engine& engine_;
    std::string name_;         // +0xdf8: of the film
    int32_t picture_ = 0;      // +0xe20: what is on the screen afterwards
    bool stopped_ = false;     // +0xe24: the player has ended it
    int32_t scrollFrom_ = 0;   // +0xe28
    int32_t scrollTo_ = 0;     // +0xe2c
    int32_t end_ = 0;          // +0xe30: the frame it ends with
    ImageList list_;           // +0xe38
    std::array<PicturePointer<Image>, kPages> pages_;  // +0x1320
    bool shown_ = false;       // +0x1a94
    int32_t pageCount_ = 0;    // +0x1a98
    int32_t scrollEnd_ = 0;    // +0x1aa0: scrollTo_, less where the music began
    double musicFrame_ = 0.0;  // +0x1aa8: always 0
    double frame_ = kNotStarted;  // +0x1ab0: 1/59.94 s since the start
    double startedAt_ = 0.0;   // +0x1ac0: ms
    bool withMusic_ = false;   // +0x1acc
    int32_t savedVolume_ = 0;  // +0x1ad0: of the music
    Fader<int> cover_;         // +0x1ad8: black over everything, at the end
    bool slept_ = false;       // +0x1b68: the machine was asleep: that ends it, too
    bool running_ = false;     // +0x1b69
    bool cursorGoes_ = false;  // +0x1b6a
};

}  // namespace nyan::luca
