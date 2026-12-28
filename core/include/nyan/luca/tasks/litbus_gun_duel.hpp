#pragma once

// Little Busters!: the duel. One opponent comes nearer from row to row, with three pale images of himself behind him, and strikes when
// he has not been hit in time. Class cMgGsTK, task 42, LITBUS_WIN32.exe 0x5f83e0; addresses without a name are its. What it has in
// common with the other fights: tasks/litbus_guns.hpp.

#include <array>
#include <cstdint>
#include <memory>

#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_guns.hpp"

namespace nyan::luca {

struct Context;
struct CzImage;

// What only counts, for the tests.
namespace gun_duel {

// Where he comes up in a row, x of 800, and which way he goes. In 0x5fc79a.
struct Spot {
    int side = 1;
    int place = 0;
    int x = 0;
};
Spot spotFor(int row, int sideBefore, RandomGenerator& random);

// Where a picture of that spot begins to slide, and where to. `middle`: he stands in the middle of the clock's old screen instead.
struct Slide {
    int from = 0, to = 0;
};
Slide slideFor(const Spot& spot, int row, int pictureWidth, bool middle, int screenWidth);

int rowAfter(int row, RandomGenerator& random);  // in 0x5fcc7f; from the last one he strikes
float stepOf(int row, int side);                 // of one frame, 0x5fcc45

// He shakes for 0.8 s when he is hit. In 0x5fda20: `gone` in milliseconds, how far of four times his width.
float shake(int gone);
// The last of his images trembles for 0.2 s when the shot is a special one: times 48 across and 12 down. In 0x5fde30.
struct Tremble {
    float across = 0.0f, down = 0.0f;
};
Tremble tremble(int gone);

}  // namespace gun_duel

class LitbusGunDuel final : public LitbusGuns {
public:
    explicit LitbusGunDuel(Engine& engine);
    ~LitbusGunDuel() override;

    void startFromScript(ScriptVm& script) override;  // 0x5f8e50
    void scriptCommand(ScriptVm&) override {}         // 0x438fa0
    void listFiles(FileList& list) override;          // 0x5f8550
    void onStart() override;                          // 0x5f8f50
    void afterFibers() override;                      // 0x5fba30
    bool onOpen() override;                           // 0x5f9100
    bool onContinue() override;                       // 0x5f9d70
    bool onClose() override;                          // 0x5fba10
    void prepareDraw() override;                      // 0x5fbac0
    void draw(DrawStep step) override;                // 0x5fc1d0

private:
    // What he does, +0x2034.
    enum State {
        ComesUp = 0x14, Moves = 0x15,
        IsHit = 0x28, Shakes = 0x29,
        Leaps = 0x32, Falls = 0x33, Strikes = 0x34,
        Laughs = 0x3c, LaughsOn = 0x3d,          // the player has lost
        GivesUp = 0x46, GoesAway = 0x47,         // he has
        Over = 0x50,
        IsHitHard = 0x5a, Trembles = 0x5b, ShakesHard = 0x5c,
    };
    static constexpr int kHardHits = 16;  // so many of the special shots, and he has lost

    void openPictures();
    void aim();
    void shoot();
    bool opponentHit() const;  // 0x5fe290
    void act();                // 0x5fc760
    void comeUp();
    void stop();               // his images stand where the first one is
    void strike();
    void leave();              // 0x5fe016: the player no longer aims
    void goodNews() override;  // 0x5fe630
    void showLife(int life) override;

    int perfectVoice_ = 0, goodVoice_ = 0, poorVoice_ = 0;  // +0x1fbc: drawn, but never heard

    ImageList list_;    // +0x1268
    ImageList front_;   // +0x13c8
    ImageList words_;   // +0x1478
    bool shown_ = false;      // +0x1598
    int open_ = 0, run_ = 0;  // +0x9f8, +0x9fc

    Image* ground_ = nullptr;     // +0x1528
    Image* figure_ = nullptr;     // +0x1530
    Image* leaper_ = nullptr;     // +0x152c
    Image* strip_ = nullptr;      // +0x1534
    Image* gun_ = nullptr;        // +0x1540
    Image* cross_ = nullptr;      // +0x1544
    Image* miss_ = nullptr;       // +0x157c
    Image* flash_ = nullptr;      // +0x1580
    Image* struck_ = nullptr;     // +0x1584
    Image* lifeFrame_ = nullptr;  // +0x1588
    Image* heart_ = nullptr;      // +0x158c
    Image* lifeBar_ = nullptr;    // +0x1590
    std::unique_ptr<CzImage> pixels_;  // +0x2180: of figure_, to see where he is hit

    std::array<ImageRef*, 4> images_{};  // +0x2128: the first one is he himself, the others follow
    int state_ = ComesUp;                // +0x2034
    int row_ = 0;                        // +0x2148
    gun_duel::Spot spot_;                // +0x2144, +0x214c, +0x2154
    float dx_ = 0.0f, dy_ = 0.0f;        // +0x2160
    int64_t since_ = 0;                  // +0x2170: in this row
    int64_t hitAt_ = 0;                  // +0x2178
    float hitX_ = 0.0f, hitY_ = 0.0f;    // +0x2184
    float strikes_ = 0.0f;               // +0x1fd0: anything but 0: the blow is still to come
    int hardHits_ = 0;                   // +0x1fc8

    float aimX_ = 0.0f, aimY_ = 0.0f;    // +0x1fdc
    int64_t shotAt_ = 0;                 // +0x1fa0
    int rest_ = 0;                       // +0x1fa8, frames
    int64_t until_ = 0;                  // +0x15a0
    Fader<int> black_;                   // +0x2054
    Fader<int> tint_;                    // +0x20bc
    bool strong_ = false;                // +0x219c
    int lifeBefore_ = 0;                 // +0x21a4
};

}  // namespace nyan::luca
