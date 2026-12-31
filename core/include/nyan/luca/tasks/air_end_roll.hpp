#pragma once

// AIR.exe's own end rolls. AirEndRoll is class task::cEndRoll (vtable 0x140498ab0, object 0x14179c140): it stands in for the
// four films of the endings, scrolls the credits by the display's time and shows pictures beside them.
//
// What AIR.exe leaves of it: the class has LUNARiA.exe's shape (0x14049e690), but the code that opens the pictures and sets the
// length (LUNARiA.exe 0x14035913c and slot 84) is not there, and nothing else in the exe writes those fields. So `pages_`,
// `beside_`, scrollFrom_, scrollTo_ and end_ stay empty and 0, the roll is over at once, and the picture after it is shown. The
// rest is ported as it stands. The films' names are no files of the game either.
//
// CARTAGRA.exe has the class, too (vtable 0x140510ed8, object 0x141884210), with the same functions and the same numbers, and there
// as well nothing opens the pictures: CartagraEndRoll at the end is this one with that exe's names. Its addresses: constructor
// 0x1403c7d00, slots 1 0x1403c82d0, 3 0x1403caf80, 11 0x1403c80f0, 12 0x1403c8300, 14 0x1403c8230, 15 0x1403cad90, 18 0x1403cb110,
// 31 0x1403cb4d0, 56 0x1403cb2d0, the pictures' times 0x1403c8d80. The steps of its drawing are 2 and 6, by name the same. But
// CARTAGRA.exe never registers its object (only constructor and destructor name it), so its INIT never runs, no film is replaced and
// the endings' films play from their files. The registry must not make it either.
//
// planetarian_SnowGlobe.exe (0x14036c710 to 0x14036fa10) and KOUSAI_TOSHI.exe (0x1403bdc70 to 0x1403c0dd0) have the class as well, as
// empty as here: PlanetEndRoll with film names of its own, KousaiEndRoll without INIT and so without films. Both are registered.

#include <array>
#include <cstdint>
#include <string>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

class Engine;

class AirEndRoll : public Task, public FilmTask {
public:
    explicit AirEndRoll(Engine& engine);  // 0x140358650
    // `films`: where the exe has the names of the four films, in the order INIT enters them.
    AirEndRoll(Engine& engine, const std::array<uint64_t, 4>& films);

    // ---- slots
    void beforeFibers() override;       // 1: 0x140358c20
    void prepareDraw() override;        // 3: 0x14035b8d0
    void init() override;               // 11: 0x140358a40
    void main() override;               // 12: 0x140358c50
    void onStart() override;            // 14: 0x140358b80
    void afterFibers() override;        // 15: 0x14035b6e0
    void draw(DrawStep step) override;  // 18: 0x14035ba50
    void startFromScript(ScriptVm& script) override;  // 38: 0x14008c340
    void onSleep() override;            // 56: 0x14035bc10
    // 31 (0x14035c6a0) hands the file list on to slot 84, which is empty here: FilmTask::listFilmFiles().

    // ---- as a film
    void playFilm(const std::string& name, int32_t picture) override;  // 0x14008c360
    bool filmStopped() const override { return stopped_; }

private:
    friend struct AirEndRollProbe;  // tests

    static constexpr double kNotStarted = -1.0;  // 0x14049d280

    bool covering();     // it was ended, and the black over everything moves
    bool stillCovers();  // the same while it has not begun
    void hidePages();
    void timeline();     // 0x140359800, a fiber of its own: the pictures beside the credits
    void leave();

    Engine& engine_;
    std::array<uint64_t, 4> films_;
    std::string name_;           // +0xdf8: of the film
    int32_t picture_ = 0;        // +0xe20: what is on the screen afterwards
    bool stopped_ = false;       // +0xe24: the player has ended it
    int32_t scrollFrom_ = 0;     // +0xe28: the credits move from this frame ...
    int32_t scrollTo_ = 0;       // +0xe2c: ... to this one
    int32_t end_ = 0;            // +0xe30
    ImageList list_;             // +0xe38: under the two dark edges
    ImageList overList_;         // +0x1090: over them
    std::array<PicturePointer<Image>, 8> beside_;  // +0x12e8
    std::array<PicturePointer<Image>, 8> pages_;   // +0x14a8: the credits, one below the other
    int32_t filmNumber_ = -1;    // +0x166c
    bool shown_ = false;         // +0x1670
    int32_t pageCount_ = 0;      // +0x1674
    int32_t scrollEnd_ = 0;      // +0x167c: scrollTo_, less where the music began
    double musicFrame_ = 0.0;    // +0x1680: always 0
    double frame_ = kNotStarted;      // +0x1688: 1/59.94 s since the start
    double halfFrame_ = kNotStarted;  // +0x1690: half of it, whole: the pictures' time
    double startedAt_ = 0.0;     // +0x1698: ms
    bool withMusic_ = false;     // +0x16a4
    int32_t savedVolume_ = 0;    // +0x16a8: of the music
    Fader<int> cover_;           // +0x16b0: black over everything, when the player ends it
    bool slept_ = false;         // +0x1740: the machine was asleep: a click ends it, too
    bool running_ = false;       // +0x1741
    bool cursorGoes_ = false;    // +0x1742
    Fader<int> edges_;           // +0x1748: the dark edges at the top and the bottom
};

// planetarian_SnowGlobe.exe's.
class PlanetEndRoll : public AirEndRoll {
public:
    explicit PlanetEndRoll(Engine& engine);
};

// KOUSAI_TOSHI.exe's: only a TASK command starts it.
class KousaiEndRoll : public AirEndRoll {
public:
    explicit KousaiEndRoll(Engine& engine);
    void init() override {}
};

// CARTAGRA.exe's (0x1403c7d00). Not to be registered: see above.
class CartagraEndRoll : public AirEndRoll {
public:
    explicit CartagraEndRoll(Engine& engine);
};

}  // namespace nyan::luca
