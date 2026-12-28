#pragma once

// What comes before, after and over the maze of Little Busters! English Edition: the way from floor to floor, the map over a scene,
// the bar that fills again, the letters at the start and at the end. Addresses without a name are LITBUS_WIN32.exe's.

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/tasks/litbus_maze.hpp"

namespace nyan::luca {

class ExeImage;

namespace maze {

// TASK gives the floors from 0 on; those below the ninth are counted anew. 0x5dd1c0.
int shownFloor(int floor);

// Where letters of these widths stand in a row in the middle of the screen: `between` them, and `gap` more before the one at `split`.
// 0x5df5f0, 0x5e0550.
std::vector<int> lettersInRow(const std::vector<int>& widths, int between, int split, int gap, int screenWidth);

// How far a letter is from its place, so many frames after its turn has come: one wave down and up again. In 0x5dfac0.
float letterWave(int frames);

struct ShowTables {
    std::vector<Cut> floors;                     // kMazeFloorSigns
    std::vector<Cut> overLetters, startLetters;  // kMazeOverLetters, kMazeStartLetters
    std::vector<Cut> ways;                          // kMazeFloorWays: from x, y to x, y, on a screen of 800 x 600
    std::vector<std::array<float, 2>> zooms;     // kMazeFloorZooms: from, to
};
ShowTables readShowTables(const ExeImage& exe);

}  // namespace maze

// From one floor to another. class cLbFloorIO.
class LitbusLbFloorIO final : public LitbusEffect {
public:
    explicit LitbusLbFloorIO(Engine& engine);
    void beforeFibers() override { waits(); }                          // 1, 0x55a540
    void listFiles(FileList& list) override;                           // 24, 0x5dd0b0
    void startFromScript(ScriptVm& script) override;                   // 31, 0x5dd1c0: i16 kind, i16 from, i16 to
    void scriptCommandAhead(ScriptVm& into, ScriptVm& look) override;  // 60, 0x5dd2c0
    void onStart() override;                                           // 12, 0x5dd490
    void main() override;                                              // 10, 0x5dd4b0
    void draw(DrawStep step) override;                                 // 14, 0x54d860

private:
    struct Way {
        int kind = 0, from = 0, to = 0;  // +0xb18, b1c, b20
    };
    static Way read(ScriptVm& script);
    static void addFiles(FileList& list, const Way& way);

    void showSign(int floor);
    void showPicture(int floor);
    void leave();

    ImageList list_;
    std::unique_ptr<maze::ShowTables> tables_;
    Image* sign_ = nullptr;     // +0xb08
    Image* picture_ = nullptr;  // +0xb0c
    Way way_;
};

// The maze's map over a scene, until the script takes it away. class cLbEventMap.
class LitbusLbEventMap final : public LitbusEffect {
public:
    explicit LitbusLbEventMap(Engine& engine);
    void listFiles(FileList& list) override;          // 24, 0x5dce60
    void startFromScript(ScriptVm& script) override;  // 31, 0x5dcec0: i16 1 = there it is
    void onStart() override;                          // 12, 0x5dcf70
    void main() override;                             // 10, 0x5dcf90
    void draw(DrawStep step) override;                // 14, 0x5dd020
    bool rebuild() override;                          // 44, 0x5dd040

private:
    ImageList list_;
    Image* map_ = nullptr;  // +0xa58
    bool leaves_ = false;   // +0x9fc
};

// The bar of strength fills up. class cLbKaifuku.
class LitbusLbKaifuku final : public LitbusEffect {
public:
    explicit LitbusLbKaifuku(Engine& engine);
    void listFiles(FileList& list) override;          // 24, 0x5e11d0
    void startFromScript(ScriptVm& script) override;  // 31, 0x5e1290
    void main() override;                             // 10, 0x5e1310
    void draw(DrawStep step) override;                // 14, 0x5e17d0

private:
    ImageList list_;
};

// Letters of one picture that come and go one after the other.
class LitbusLetterRow : public LitbusEffect {
public:
    void onStart() override;            // 12, 0x5de2d0, 0x5dffc0
    void draw(DrawStep step) override;  // 14, 0x554230

protected:
    explicit LitbusLetterRow(Engine& engine);
    bool comesBack() const;     // from a save, or from the scene before: nothing is waited for
    void forgetDialog() const;  // the first thing once the letters have been put up
    bool moving() const { return (step_ & 1) != 0; }
    const maze::ShowTables& tables();

    ImageList list_;
    int step_ = 0;  // odd: something is under way
    int64_t since_ = 0;

private:
    std::unique_ptr<maze::ShowTables> tables_;
};

// The letters at the start. class cLbGameStart.
class LitbusLbGameStart final : public LitbusLetterRow {
public:
    explicit LitbusLbGameStart(Engine& engine);
    void listFiles(FileList& list) override;          // 24, 0x5dfef0
    void startFromScript(ScriptVm& script) override;  // 31, 0x5dff50
    void onStart() override;                          // 12, 0x5dffc0
    void main() override;                             // 10, 0x5e0080
    void prepareDraw() override;                      // 2, 0x5e0f30
    void onScriptInit() override { end(); }           // 49, 0x49d240

private:
    void putUp();    // 0x5e0550
    void goAway();   // 0x5e09e0
    bool pressed();  // the player has seen enough

    std::vector<Image*> letters_;  // +0xb7c
    std::vector<int> places_;      // from +0xbc4 on
};

// The letters at the end, and the question that goes with them. class cLbGameOver.
class LitbusLbGameOver final : public LitbusLetterRow {
public:
    explicit LitbusLbGameOver(Engine& engine);
    void beforeFibers() override;                     // 1, 0x5de390
    void listFiles(FileList& list) override;          // 24, 0x5de0d0
    void startFromScript(ScriptVm& script) override;  // 31, 0x5de240: the text for a save's line
    void onStart() override;                          // 12, 0x5de2d0
    void main() override;                             // 10, 0x5de410
    void prepareDraw() override;                      // 2, 0x5df570
    void onEnd() override;                            // 20, 0x5df580
    void onScriptInit() override;                     // 49, 0x5df5a0

private:
    enum class Asked { Answered, GoesBack, Again };

    void putUp();      // 0x5df5f0
    void playAgain();  // 0x5df850: the letters go up
    void giveUp();     // 0x5df960: they fall
    void ask();
    Asked waitForAnswer();
    bool lettersGone();  // false: back to the question
    void menus();
    void skipKeys();
    bool goesBack(bool mindTasks);
    void rememberPlace();
    void close();

    std::vector<Image*> letters_;  // +0xb78
    int asking_ = 0;               // +0xbac: 1 the question is open, 2 it has been answered
    int32_t answer_ = 0;           // +0xba8: 0 once more, 1 the end
    bool turned_ = false;          // +0x9c0: its loop has gone round
    bool atOnce_ = false;          // the question is there without a fade
};

}  // namespace nyan::luca
