#pragma once

// Little Busters!: the fight at the clock. Class cMgGs1, task 42, LITBUS_WIN32.exe 0x5e5620; addresses without a name are its.
// What it has in common with the other fights: tasks/litbus_guns.hpp.

#include <array>
#include <cstdint>

#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_guns.hpp"

namespace nyan::luca {

class ScriptVm;
struct Context;

// What only counts, for the tests.
namespace gun_clock {

struct Point {
    float x = 0.0f, y = 0.0f;
};
// Where the player points, seen from the middle of the clock. 0x5ea430.
struct Aim {
    float dx = 0.0f, dy = 0.0f;
    float length = 0.0f;  // with the clock taken for round
    float hour = 0.0f;    // 1 to below 13; 0 = nowhere
    float turn = 0.0f;
};
Aim aimAt(float x, float y);

// The two rings that close in on an hour, `since` milliseconds after they stand (negative before that). 0x5eb2ff.
struct Rings {
    Point inner, outer;
};
Rings ringsAt(int hour, int since);

// How long one stays, in milliseconds, from the moment the rings stand. In 0x5eafe0.
int staysFor(int level);
// How long until the next one comes; `shown`: how many have come. 0x5eab14.
int waitBefore(int level, int shown, RandomGenerator& random);

// Which voices are heard in this fight. 0x5e58c0.
struct Voices {
    int start = 0, perfect = 0, good = 0, poor = 0, lost = 0, hours = 0;
};
// `life`: variable 8003; `side`: 6365; `wins`: 10002, as the context has it and as the script has it.
Voices chooseVoices(int level, int life, int side, int wins, int winsNow, RandomGenerator& random);

// Where a beaten one falls: a place of 49 in a group of rows, farther ones smaller and darker. 0x5e8a60.
struct Fallen {
    int group = 0, x = 0, brightness = -1;
};
Fallen fallenAt(int place, int width, RandomGenerator& random);

// Which of twelve columns the n-th of those who shoot back stands in. 0x5e8ce0.
int columnOf(int number, int before, std::array<bool, 12>& used, RandomGenerator& random);

}  // namespace gun_clock

class LitbusGunClock final : public LitbusGuns {
public:
    explicit LitbusGunClock(Engine& engine);

    void startFromScript(ScriptVm& script) override;  // 0x5e6480
    void scriptCommand(ScriptVm& script) override;    // 0x5e6550
    void listFiles(FileList& list) override;
    void onStart() override;                          // 0x5e6630
    void afterFibers() override;                      // 0x5e67b0
    bool onOpen() override;                           // 0x5e6830
    bool onContinue() override;                       // 0x5e7b50
    bool onClose() override;                          // 0x5eb7f0
    void onEnd() override { over(); }                 // 0x5ebac0
    void prepareDraw() override;                      // 0x5eb810
    void draw(DrawStep step) override;                // 0x5eba30

private:
    static constexpr int kHours = 12;
    enum Hour { Empty = 0, Alive = 1, Escaped = 2, Beaten = 3 };

    void chooseFiles(FileList& list, int level, Context& context);  // 0x5e58c0
    void openPictures();
    void aim();              // 0x5ea430
    void showSight();        // its second half
    void showHour(int n);    // 0x5eb610
    void appear();           // 0x5ea8c0
    void comeOut(int n);
    void shoot();
    void hitLands();
    bool anythingLeft() const;
    void showBeaten();
    void showShooters();
    void letShoot();
    bool shotsFly();
    void result();
    void zoomHours(float s);

    bool onMap_ = false;    // +0x1fec
    int level_ = 0;         // +0x1ff0
    bool banner_ = false;   // +0x1ff4
    int targets_ = 0;       // +0x2004
    int resultTo_ = 0;      // +0x20f8
    gun_clock::Voices voices_;
    gun_clock::Aim aim_;

    ImageList list_;        // +0x1268
    ImageList above_;       // +0x1318
    bool shown_ = false;    // +0x1538
    int open_ = 0, run_ = 0;  // +0x9f8, +0x9fc

    Image* gun_ = nullptr;          // +0x146c
    Image* clock_ = nullptr;        // +0x142c
    std::array<Image*, 13> hours_{};  // +0x1434, from 1
    Image* ringSheet_ = nullptr;    // +0x1478
    std::array<ImageRef*, 13> inner_{}, outer_{};  // +0x1480, +0x14b4
    Image* figure_ = nullptr;       // +0x13c8
    std::array<ImageRef*, 12> figures_{};  // +0x13cc
    std::array<Image*, 12> shooters_{};    // +0x13fc: the same places, from the 13th on
    std::array<Image*, 12> beaten_{};      // +0x14e4
    Image* broken_ = nullptr;       // +0x151c
    Image* sight_ = nullptr;        // +0x1474
    Image* cross_ = nullptr;        // +0x1470
    Image* miss_ = nullptr;         // +0x1514
    Image* flash_ = nullptr;        // +0x1518
    Image* strip_ = nullptr;        // +0x1464
    Image* stripText_ = nullptr;    // +0x1468
    Image* lifeFrame_ = nullptr;    // +0x1524
    Image* life_ = nullptr;         // +0x1528
    Image* hurt_ = nullptr;         // +0x1520

    std::array<int, 13> state_{};      // +0x153c
    std::array<int64_t, 13> since_{};  // +0x1570
    std::array<int, 13> stays_{};      // +0x15d8
    std::array<bool, 13> cracked_{};   // +0x20c0
    std::array<int, 12> hourOf_{};     // +0x201c: of the n-th that came
    int64_t sightSince_ = 0;           // +0x1610
    int64_t clockSince_ = 0;           // +0x1618
    int coming_ = 0;                   // +0x1ffc: 2 the next one is drawn, 3 it is waited for, 0 no more
    int came_ = 0;                     // +0x2000
    int64_t cameAt_ = 0;               // +0x2010
    int wait_ = 0;                     // +0x2018
    int target_ = 0;                   // +0x204c: the hour a shot is on its way to
    int64_t shotAt_ = 0;               // +0x2050
    int rest_ = 0;                     // +0x2058
    int64_t until_ = 0;                // +0x1530
    int hits_ = 0, missed_ = 0;        // +0x207c, +0x2080
    std::array<float, 12> startY_{};   // +0x2084
    int white_ = 0;                    // +0x20b4
    Fader<int> red_;                   // +0x20fc
};

}  // namespace nyan::luca
