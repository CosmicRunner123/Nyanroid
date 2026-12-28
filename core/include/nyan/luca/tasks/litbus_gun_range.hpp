#pragma once

// Little Busters!: the fight with moving targets. Class cMgGs2, task 43, LITBUS_WIN32.exe 0x5ebd00; addresses without a name are its.
// What it has in common with the other fights: tasks/litbus_guns.hpp.

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_guns.hpp"

namespace nyan::luca {

class ScriptVm;
struct Context;
struct CzImage;

// What only counts, for the tests.
namespace gun_range {

constexpr int kKinds = 20;    // of movement
constexpr int kPlaces = 54;   // where one can come up, in six rows from far to near
constexpr int kMost = 20;     // targets

// How long until the next one comes. `since`: how many have come since the last long wait. In 0x5f1cb0.
int waitBefore(int level, int shown, int& since, bool easier, RandomGenerator& random);

// Where one comes up: x of 800. `shown`: how many are there. In 0x5f1cb0.
struct Spot {
    int place = 0, row = 0, x = 0;
};
Spot spotFor(int shown, std::array<bool, kPlaces>& used, RandomGenerator& random);
// Which way it goes: away from the edge it is near, or as it comes.
int sideFor(int row, int x, RandomGenerator& random);

// The kinds in the order in which they come. 0x5f1b70.
void shuffle(std::span<int> kinds, RandomGenerator& random);

// One target's way, and one frame of it, `now` milliseconds after it has come. In 0x5f2f5c.
struct Way {
    int kind = 0, row = 0, side = 1, turn = 1;
    float dx = 0.0f, dy = 0.0f;  // away from its place; dy up is below 0
    int jumpAt = 0, jump = 0;    // +0x3c, +0x40
    int from = 0;                // +0x50: when it came or jumped, milliseconds
};
struct Picture {
    int width = 0, height = 0;
    float angle = 0.0f;
};
struct Step {
    float slide = 0.0f;  // its place itself moves
    bool turns = false;
    float angle = 0.0f;
    int x = 0, y = 0;    // about this point of the picture
};
// `appears`: it fades in.
Step step(Way& way, int now, const Picture& picture, bool appears, int screenWidth);

// How large the picture of the good news stands there, so many milliseconds after it has come. In 0x5f0fd8.
struct SizeKey {
    float until, size, easing;
};
struct Growth {
    int next = 0;  // key
    int from = 0, to = 0;
    float before = 5.0f, after = 5.0f;
    int easing = 0;
    bool runs = false;
    float at(int now);  // only while it runs
};

}  // namespace gun_range

class LitbusGunRange final : public LitbusGuns {
public:
    explicit LitbusGunRange(Engine& engine);
    ~LitbusGunRange() override;

    void startFromScript(ScriptVm& script) override;  // 0x5ec700
    void scriptCommand(ScriptVm& script) override;    // 0x5ec820
    void listFiles(FileList& list) override;          // 0x5ebf30
    void onStart() override;                          // 0x5ec980
    void afterFibers() override;                      // 0x5f0d60
    bool onOpen() override;                           // 0x5ecd60
    bool onContinue() override;                       // 0x5edc90
    bool onClose() override;                          // 0x5f0d30
    void onEnd() override { over(); }
    void prepareDraw() override;                      // 0x5f0de0
    void draw(DrawStep step) override;                // 0x5f1350

private:
    // Single shots, or a gun that goes off and hits by itself. 0: single shots, too, and nothing on the map changes.
    enum Mode { Shots = 2, Burst = 3 };
    enum State { None = 0, Coming = 2, Up = 3, Away = 4, Down = 5 };

    // 0x2290, 0xe0 bytes each.
    struct Target {
        ImageRef* image = nullptr;
        ImageRef* fall = nullptr;
        State state = None;
        int brightness = 0;
        float x = 0.0f, y = 0.0f;
        int64_t since = 0;               // +0x50 at the beginning
        gun_range::Way way;
        std::array<MoveKey, 3> falling;  // +0xac
    };

    void chooseFiles(FileList& list, int mode, Context& context);  // 0x5ebf50
    void openPictures();
    void aim();
    void setTargets();        // 0x5f1b70
    void moveTargets();       // 0x5f1cb0
    void comeUp();
    int targetHit() const;    // 0x5f43d0
    void shoot();
    void fallOver(Target& target);
    void burst();
    bool allGone() const;
    void result();
    void drawHearts();
    int painVoice() override { return random_.next() % 10 + 0xa0b5; }
    void tired() override;
    void showLife(int life) override;
    void goodNews();

    // From the script.
    int mode_ = 0;            // +0x2164
    int level_ = 0;           // +0x2168
    bool banner_ = false;     // +0x216c
    int resultTo_ = 0;        // +0x2210
    std::array<int, gun_range::kKinds> counts_{};  // +0x221c

    int startVoice_ = 0, perfectVoice_ = 0, goodVoice_ = 0, poorVoice_ = 0, lostVoice_ = 0;  // +0x21a0

    ImageList list_;          // +0x12d8
    ImageList targetList_;    // +0x1388
    ImageList front_;         // +0x1438
    ImageList words_;         // +0x14e8
    ImageList life_;          // +0x1598
    bool shown_ = false;      // +0x2174
    int open_ = 0, run_ = 0;  // +0x9f8, +0x9fc

    Image* ground_ = nullptr;      // +0x1648
    Image* figure_ = nullptr;      // +0x164c
    Image* cross_ = nullptr;       // +0x1704
    Image* miss_ = nullptr;        // +0x175c
    Image* flash_ = nullptr;       // +0x1760
    Image* gun_ = nullptr;         // +0x1700
    Image* strip_ = nullptr;       // +0x16f4
    Image* stripText_ = nullptr;   // +0x16f8
    Image* news_ = nullptr;        // +0x16fc
    Image* lifeFrame_ = nullptr;   // +0x1768
    Image* heart_ = nullptr;       // +0x176c
    Image* lifeBar_ = nullptr;     // +0x1770
    std::unique_ptr<CzImage> pixels_;  // +0x3410: of figure_, to see what is hit

    std::vector<Target> targets_;  // as many as come
    std::array<bool, gun_range::kPlaces> usedPlaces_{};  // +0x3414
    int shownTargets_ = 0;         // +0x2270
    int sinceRest_ = 0;            // +0x2278
    int coming_ = 0;               // +0x226c: 2 the next one is drawn, 3 it is waited for, 4 no more
    int64_t cameAt_ = 0;           // +0x2280
    int wait_ = 0;                 // +0x2288
    float aimX_ = 0.0f, aimY_ = 0.0f;  // +0x2214
    int64_t burstAt_ = 0, soundAt_ = 0;  // +0x2180, +0x2188
    int burstChannel_ = 0;         // +0x217c
    int hits_ = 0;                 // +0x21b4
    int missed_ = 0;               // +0x21b8
    int64_t until_ = 0;            // +0x1778
    Fader<int> black_;             // +0x34ec
    Fader<int> tint_;              // +0x3554

    // The good news: his strength comes back.
    RandomGenerator chance_;       // 0xf2b740
    bool strong_ = false;          // +0x3634
    int newsVoice_ = 0;            // +0x3638
    int64_t strongSince_ = 0;      // +0x3628
    int beat_ = -1;                // +0x3630
    int64_t newsSince_ = 0;        // +0x3640
    gun_range::Growth growth_;     // +0x3648
    std::array<MoveKey, 5> newsWay_{};  // 0x897c38
    int lifeBefore_ = 0;           // +0x363c
};

}  // namespace nyan::luca
