#pragma once

// The three small ones among the gun fights of LITBUS_WIN32.exe (tasks/litbus_guns.hpp), whose addresses these are where no name
// stands: the clock is explained, and two fights that are only heard.

#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_guns.hpp"

namespace nyan::luca {

// When the shots of a fight that is only heard fall, and what else is heard then; for both of them and for the tests.
namespace gun_noise {

constexpr int kModes = 4;  // three guns and what sounds like a slower one; 2 = no shots
int shots(int mode);       // 0x7b9e60
int hitChance(int mode);   // 0x7b9f80: how often of 100 something is hit, too
int waitOfAny(RandomGenerator& random);             // the one, 0x5f5077: how it shoots changes from shot to shot
int waitOf(int mode, int before, RandomGenerator& random);  // the other, 0x5f5dba: each mode has its own; else as it was

}  // namespace gun_noise

// class cMgGsT, the instance 0x10593a0 on: TASK n, i16 hour. 0 opens the clock with a line that explains it; an hour lets the player
// point at that one and hold on; -1 closes a block of messages.
class LitbusGunLesson final : public LitbusGuns {
public:
    explicit LitbusGunLesson(Engine& engine);

    void init() override {}                        // no texts of its own
    void draw(DrawStep step) override;             // slot 14, 0x54d860
    void showLife(int) override {}
    void listFiles(FileList& list) override;       // slot 24, 0x5f6be0
    void startFromScript(ScriptVm& vm) override;   // slot 31, 0x5f6e30
    void scriptCommand(ScriptVm& walker) override; // slot 60, 0x5f7060

protected:
    void main() override;     // slot 10, 0x5f71a0
    void onStart() override;  // slot 12, 0x5f7190
    void onEnd() override;    // slot 20, 0x5f8250

private:
    enum Step { Explains = 0, LeavesLine = 1, Rests = 2, Points = 3 };  // +0x9fc
    static void chooseFiles(FileList& list, int hour);  // 0x5f6c00
    bool point();                                       // step 3; true: it was the last one
    bool hit();                                         // the player has done it; true: the last one

    ImageList list_;                                                                   // +0xa58
    Image *clock_ = nullptr, *line_ = nullptr, *text_ = nullptr, *gun_ = nullptr;     // +0xb08 to 0xb14
    Image *cross_ = nullptr, *ring_ = nullptr;                                         // +0xb18, 0xb1c
    int hour_ = 0;            // +0xb20
    int step_ = Explains;
    int64_t since_ = 0;       // +0xb28
};

// class cMgGsE, 0x1055510: TASK n, i16 mode. Shots are heard for a while, and the script waits until all is still.
class LitbusGunNoise final : public LitbusEffect {
public:
    explicit LitbusGunNoise(Engine& engine);

    void listFiles(FileList& list) override;       // slot 24, 0x5f4ab0
    void startFromScript(ScriptVm& vm) override;   // slot 31, 0x5f4ce0
    void scriptCommand(ScriptVm& walker) override; // slot 60, 0x5f4d60

protected:
    void main() override;     // slot 10, 0x5f4ec0
    void onStart() override;  // slot 12, 0x5f4e90

private:
    static void chooseFiles(FileList& list, int mode);  // 0x5f4ac0
    RandomGenerator random_;  // +0xb10
    int mode_ = 0;            // +0x14d8
    int shots_ = 0;           // +0x14e4
};

// class cMgGsN, 0x1057600: TASK n, i16 mode, i16, i16 result. The same with the end of a fight behind it: the big words, the place on
// the map is cleared, and the variable `result` says that the player has won.
class LitbusGunBehindScene final : public LitbusGuns {
public:
    explicit LitbusGunBehindScene(Engine& engine);

    void prepareDraw() override;                   // slot 2, 0x5f6b90
    void draw(DrawStep step) override;             // slot 14, 0x5f6ba0
    void listFiles(FileList& list) override;       // slot 24, 0x5f5480
    void startFromScript(ScriptVm& vm) override;   // slot 31, 0x5f55c0
    void scriptCommand(ScriptVm& walker) override; // slot 60, 0x5f5760

protected:
    void main() override;     // slot 10, 0x5f59a0
    void onStart() override;  // slot 12, 0x5f58a0
    void showLife(int) override {}

private:
    static void chooseFiles(FileList& list, int mode);  // 0x5f54a0
    void askSkipping();  // in 0x5f59a0 at 0x5f5bf4
    void shoot();        // step 0
    void callOut();      // beside it, only in mode 2
    void won();          // what the script finds afterwards
    bool anySound() const;
    void silence();      // 0x5f6830: all effects end

    ImageList words_;          // +0x1388
    bool shown_ = false;       // +0x1438
    int mode_ = 0;             // +0x1e14
    int resultTo_ = 0;         // +0x1e1c
    int step_ = 0;             // +0x9fc
    int64_t until_ = 0;        // +0x1440: for the shots and the calls
    int shots_ = 0;            // +0x1e28
    bool aims_ = false;        // +0x1e2c
    int call_ = -1;            // +0x1e30
    int calls_ = 0;            // +0x1e34
};

}  // namespace nyan::luca
