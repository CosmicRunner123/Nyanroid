#pragma once

// HarmoniaFHD.exe's end roll (class task::cEndRoll, object 0x1416c3130, constructor 0x140341620): it stands in for the film of the
// ending. White over everything goes, the title picture comes and shrinks to its size, two long pictures of names go up by the display's
// time, and a last picture closes it.

#include <array>
#include <string>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

class Engine;

class HarmoniaEndRoll : public Task, public FilmTask {
public:
    explicit HarmoniaEndRoll(Engine& engine);

    // ---- slots
    void prepareDraw() override;                      // 3: 0x1403430c0
    void init() override;                             // 10: 0x1403418d0
    void main() override;                             // 11: 0x140341b40
    void onStart() override;                          // 13: 0x1403419e0
    void afterFibers() override;                      // 14: 0x140342f10
    void draw(DrawStep step) override;                // 17: 0x140343290
    void listFiles(FileList& files) override;         // 30: 0x140345760
    void startFromScript(ScriptVm& script) override;  // 37: 0x14008b8a0
    void onSleep() override { slept_ = true; }        // 55: 0x140343390
    // 1 (0x140341b10) halves the time; nothing reads it.

    // ---- as a film
    void playFilm(const std::string& name, int32_t picture) override;
    bool filmStopped() const override { return stopped_; }
    void listFilmFiles(FileList& files, const std::string& name) override;  // 82: 0x140341930

private:
    static constexpr double kNotStarted = -1.0;

    bool covering();     // the black over everything moves
    bool stillCovers();  // it has not begun
    void timeline();     // 0x140342840, a fiber of its own
    void leave();

    Engine& engine_;
    std::string name_;            // +0xdf8: of the film
    int32_t picture_ = 0;         // +0xe20: what is on the screen afterwards
    bool stopped_ = false;        // +0xe24: the player has ended it
    int32_t scrollFrom_ = 0;      // +0xe28
    int32_t scrollTo_ = 0;        // +0xe2c
    int32_t end_ = 0;             // +0xe30
    ImageList list_;              // +0xe38
    PicturePointer<Image> title_;                  // +0x1090
    PicturePointer<Image> last_;                   // +0x10c8
    std::array<PicturePointer<Image>, 2> pages_;   // +0x1100: the names, one below the other
    int32_t filmNumber_ = -1;     // +0x12c4
    bool shown_ = false;          // +0x12c8
    int32_t scrollEnd_ = 0;       // +0x12d4
    double musicFrame_ = 0.0;     // +0x12d8: always 0
    double frame_ = kNotStarted;  // +0x12e0: 1/59.94 s since the start
    double startedAt_ = 0.0;      // +0x12f0: ms
    int32_t savedVolume_ = 0;     // +0x1300: of the music
    Fader<int> white_;            // +0x1308
    Fader<int> cover_;            // +0x1398
    bool slept_ = false;          // +0x1428
    bool running_ = false;        // +0x1429
    bool cursorGoes_ = false;     // +0x142a
};

}  // namespace nyan::luca
