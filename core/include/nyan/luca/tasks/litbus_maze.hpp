#pragma once

// The maze of Little Busters! English Edition: the player walks through its floors with the arrow keys or a finger while the
// script waits, and what lies in a cell goes on in the script. Addresses are LITBUS_WIN32.exe's; the view itself is MazeView
// (own_pictures.hpp).
//
// The floor's cells are variables: 6076 + n the state of cell n (MazeView says which bits), 367 + n whether it was seen, 627 + n
// whether something waits there. 6072 is the floor, 6073 to 6075 are the player's place and direction.

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class Context;

namespace maze {

inline constexpr int kFloor = 6072, kX = 6073, kY = 6074, kDirection = 6075, kState = 6076;
inline constexpr int kSeen = 0x16f, kSomething = 0x273, kStairs = 0x18e2;
inline constexpr int kStartX = 0x2713, kStartY = 0x2714;  // where the script's part for a cell began

// The way one step goes in a direction, 0 north to 3 west. 0x76a2d0, 0x76a2c0.
inline constexpr std::array<int, 4> kStepX{0, 1, 0, -1}, kStepY{-1, 0, 1, 0};

using Cut = std::array<int, 4>;  // x, y, width, height in a picture

struct Tables {
    std::vector<int32_t> grounds;    // kMazeGrounds
    std::vector<int32_t> badges;     // the badge of a floor, kMazeBadgeOfFloor
    std::vector<Cut> badgeCuts;      // kMazeBadges
    std::vector<Cut> hearts;         // empty and full, kMazeHearts
    std::vector<Cut> sheet;          // kMazeSheet: 0 unused, 1 on the kinds of stairs, 3 to 6 the arrow, from 7 on the cells
    Cut something{};                 // kMazeSomething
    std::vector<int32_t> bumps, bumpsDeep;
    struct Path {
        std::vector<int8_t> x, y;    // by the number of the step, from 1 on
    };
    std::array<Path, 2> paths;       // kMazePaths
    static constexpr int kArrow = 3, kCells = 7;
};
Tables readTables(const ExeImage& exe);

// The number of the picture for what the player sees in a cell. `state` as MazeView::stateAt(). 0x5dad10.
int pictureOf(const std::function<int(int x, int y)>& state, const std::vector<int32_t>& grounds, int x, int y, int direction);

// What the little map draws, in this order. 0x5da870.
struct MapPiece {
    int x = 0, y = 0;
    Cut cut{};
    uint32_t colour = 0xffffffff;
    bool operator==(const MapPiece&) const = default;
};
// `number`: which cell lies there, -1 = none; `read`: a variable. playerX, playerY: that cell is shown even if it was not seen.
std::vector<MapPiece> mapPieces(const std::function<int(int x, int y)>& number, const std::function<int32_t(int)>& read, const Tables& tables,
                                int playerX, int playerY);

// How the heart i looks with so many quarters of strength, 5 hearts make 20: which part of the full one covers the empty one; width 0 =
// none. In 0x5da5e0.
Cut heartOver(int i, int quarters, const Cut& full);

// LBFUNC: what the scripts ask about the floor and the way the player takes. `number` as in mapPieces(). In 0x515190.
void runFunction(int function, const std::function<int(int x, int y)>& number, const std::function<int32_t(int)>& read,
                 const std::function<void(int, int32_t)>& write, const std::array<Tables::Path, 2>& paths);

// What the player says after so many bumps against walls in a row: the place in the table, -1 = nothing. In 0x5d74e0.
int bumpVoice(int bumps, bool deep);

// The only way on from a cell for who came to it in `direction`, -1 = there is none or a choice. From where the player stands
// (`first`) the way ahead counts before all others. `state` as MazeView::stateAt(). In 0x5daef0.
int onlyWay(const std::function<int(int x, int y)>& state, int x, int y, int direction, bool first);

// How strong the arrow on the map is, so many frames of 1/60 s after it was last restarted. In 0x5da5e0.
int arrowAlpha(int frames);

}  // namespace maze

// The maze itself. class cLb.
class LitbusLb final : public LitbusEffect {
public:
    explicit LitbusLb(Engine& engine);
    ~LitbusLb() override;
    void listFiles(FileList& list) override;            // 24, 0x5d6de0
    void filesOfWalk(Context& walker, FileList& list) override;  // 60, 0x5d71a0
    void startFromScript(ScriptVm& script) override;    // 31, 0x5d70c0
    void onStart() override;                            // 12, 0x5d72c0
    void main() override;                               // 10, 0x5d74e0
    void renderTextures() override;                     // 2, 0x5da460
    void draw(DrawStep step) override;                  // 14, 0x5da5e0
    void onEnd() override;                              // 20, 0x5dac70

    static LitbusLb* of(Engine& engine);  // the game's one, 0x103a560
    void runFunction(ScriptVm& script);   // LBFUNC: H function

    // The map alone, from a sheet of cells. 0x5da870.
    void drawMap(Image& sheet);

private:
    // What a cell has in store, 0x5db480.
    enum Answer { kNothing = 0, kQuiet = 1, kScene = 2 };
    enum class After { Loop, Leave };

    void filesOf(int floor, FileList& list);  // 0x5d6e00
    const maze::Tables& tables();
    const MazeView& view();
    LittleBustersPictures& pictures();
    int numberAt(int x, int y);
    int pictureAt(int x, int y, int direction);

    void showPictures();
    void begin();
    void beginMusic();
    After stand();
    After askBack(bool wholeWay);
    void holdTouch();
    bool flickWaits();
    void chooseWay();
    void openLog();
    void turn(int by);
    void walk(bool back);
    bool takesNext(bool back, int picture);
    void bump(bool back);
    void leave();

    Answer whatIsAt(int x, int y, int direction);
    bool stopsFor(Answer answer);  // 0x5da300
    void enter();                  // the cell counts as seen, and the player's place is it
    void enterForScene();          // the same with what the script reads
    void restartArrow(int frames);
    void lookOn();      // 0x5daed0: the player stands somewhere new
    void readWayOn();   // 0x5daef0
    void askForMaze();  // its end, 0x5db364

    bool isGliding(Fader<float>& fader) const;
    float now(Fader<float>& fader) const;
    int area() const;
    bool longDown() const;
    bool newly(Key key) const;
    void drawCells(Image& sheet, const std::vector<maze::MapPiece>& pieces);

    ImageList list_;
    Image* map_ = nullptr;      // +0xc28
    Image* arrow_ = nullptr;    // +0xc2c
    Image* frame_ = nullptr;    // +0xc30
    Image* hearts_ = nullptr;   // +0xc34
    std::unique_ptr<maze::Tables> tables_;
    RenderPicture render_;      // +0x66a0
    int step_ = 0;              // +0x9fc
    bool shown_ = false;        // +0x59a8
    int x_ = -1, y_ = -1;       // +0x59b8, bc
    int direction_ = 0;         // +0x59c0
    int way_ = -1;              // +0x59cc: 0 forward, 1 right, 2 back, 3 left
    int nextWay_ = -1;          // +0x59d0: taken while still walking
    int touchForward_ = 0, touchBack_ = 0;  // +0x59d4, d8
    int bumps_ = 0;             // +0x59dc
    int bumpedForward_ = 0, bumpedBack_ = 0;  // +0x59e0, e4
    Answer answer_ = kNothing;  // +0x59e8
    int64_t arrowFrom_ = 0;     // +0x59f0
    bool lookAgain_ = false;    // +0x59f8
    enum class Look { Done = -1, Rests = 0, Begins = 1, Walks = 2, Reads = 3 };
    Look look_ = Look::Rests;   // +0x59fc
    struct WayOn {              // 0x1077fe0 on
        std::unique_ptr<Context> walker;
        int x = 0, y = 0, direction = 0;  // 0x10798f8, fc, 900
        int steps = 0;                    // 0x1079904
        bool forgets = false;             // 0x107990c: what was asked for before is no longer wanted
    };
    WayOn wayOn_;
    bool forScene_ = false;     // +0x5a00
    TouchAreas areas_;          // +0x5a04
    int touched_ = -1;          // +0x5a70
    int64_t flickedAt_ = 0;     // +0x5a78
    Fader<float> atX_, atY_, turned_;  // +0x6534, 659c, 6604
};

}  // namespace nyan::luca
