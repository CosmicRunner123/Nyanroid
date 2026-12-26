#pragma once

// A crowd of small pictures that fly, turn, grow and fade, each on a course of its own drawn by lot (class task::cSiglusParticle,
// LUNARiA.exe vtable 0x14049f3f8, 0x170 bytes, 0x140360cb0 to 0x140363aa0, 0x140364950 to 0x140364a3f and 0x140368570 to 0x1403686b4). The
// task Particle has two of them; a SiglusDraw can start them and let them go. Only LUNARiA.exe has it.
//
// Use: attach() pictures, set columns and rows, begin(), then what begin() clears (turns, fades ...), aim(), spread(), start();
// from then on step() once a frame.

#include <cstdint>
#include <span>
#include <vector>

namespace nyan::luca {

struct Services;
class Image;

// The C runtime's rand() of the engine's thread, 0 to 0x7fff (LUNARiA.exe 0x140407d1c; its seed: ImageWorld::crtRandSeed), and
// a number from one to the other by it, both included. Two equal ones draw nothing.
int siglusRand(Services& services);
int siglusRand(Services& services, int from, int to);

class SiglusParticle {
public:
    enum State {
        Off = 0,      // step() only counts the time
        ForEver = 1,  // every piece begins again when its time is over
        Once = 2,     // every piece runs once and is gone
        Gather = 3,   // every piece goes from where it lies to (gatherX, gatherY), again and again
    };
    struct Range {
        int from = 0, to = 0;
    };
    // What begin() is told. The exe's function takes them one by one, with others that are the same in every call and stand in it as
    // fixed numbers: across from -960 to 960, a time of 11000 to 13000, gatherX = 960.
    struct Course {
        int gatherY = 0;       // Gather's
        Range y;               // where it begins
        Range speedX, speedY;  // way = speed * t / 10 / 10
        Range pullX, pullY;    // way = pull * t * t / 2 / 10000 / 10
        Range scaleX, scaleY;  // 1/1000
        Range angle;           // 1/10 degree
    };
    // One of them (0x38 bytes).
    struct Piece {
        int speedX = 0, speedY = 0;     // +0x00
        int length = 0;                 // +0x08: 1/1000 s
        int pullX = 0, pullY = 0;       // +0x0c
        int delay = 0;                  // +0x14
        int scaleX = 0, scaleY = 0;     // +0x18
        int angle = 0, angleTo = 0;     // +0x20
        int waiting = 0;                // +0x28: 0 no, 1 yes, 2 it has waited
        int wait = 0;                   // +0x2c: 1/1000 s
        int x = 0, y = 0;               // +0x30
    };
    // A value over a piece's time: from, over middle (and second), to; the turning points are parts of the time.
    struct Shape {
        int from = 0, to = 0;
        int middle = 0, part = 0, whole = 0;     // middle at length * part / whole
        int second = 0, part2 = 0, whole2 = 0;
    };

    explicit SiglusParticle(Services& services) : services_(services) {}
    virtual ~SiglusParticle() = default;  // slot 0, 0x140368670, 0x140368570

    // The pictures it moves; they belong to the caller and outlive it. Forgets the state and the count. 0x140368590.
    void attach(std::span<Image* const> pictures);
    // Takes `count` of them, shows the picture in each and draws every piece's course. Waits for files, frame by frame: only in a
    // task's fiber. 0x140360e80.
    void begin(int picture, int count, const Course& course);
    // Every piece turns from its angle to one from `from` to `to`. 0x140361ba0 (and written out in 0x140368830).
    void aim(int from, int to);
    // The pieces begin one after another within `time` (1/1000 s), each a little off its turn. 0x140361c40 (and written out in
    // 0x140368830).
    void spread(int time);
    // Its time begins now, and all pieces that don't wait are shown. 0x140360d70.
    void start(State state);
    // Off, and what is shown goes away. 0x140361d20.
    void stop();
    // SiglusDraw's kinds Bright, Dark, MoveX and MoveY: white laid over all its pictures, this strong (0x14035c750), a grey taken
    // from them (0x14035c7b0), and all of them moved (in 0x14035e300).
    void brighten(int level);
    void darken(int level);
    void shiftTo(int x);
    void shiftToY(int y);

    // Once a frame. Slot 1, 0x140361da0.
    virtual void step();
    // Its time goes on by so many frames. Slot 2, 0x140363980.
    virtual void skipFrames(int frames);
    // Its time is so many 1/1000 s. Slot 3, 0x140363a10.
    virtual void setTime(int64_t milliseconds);

    // ---- set by the owner. begin() leaves the first group alone and puts the others back to what stands here.
    bool ownScales = false;            // +0x14 == 1: each piece keeps the scale it has drawn; else all have 1000
    int columns = 0, rows = 0;         // +0xb4: of a sheet the picture is; 0 = it is none
    bool turns = false;                // +0xcc: from angle to angleTo; aim() sets it

    float stretchX = 1.0f, stretchY = 1.0f;  // +0x28: of all places (about baseX, baseY) and sizes
    int shiftX = 0, shiftY = 0;        // +0x20: what shiftTo() and shiftToY() were told last
    int baseX = 0, baseY = 0;          // +0x30
    int gatherX = 960, gatherY = 0;    // +0x40; begin() takes the second from the Course
    bool aboutPoint = false;           // +0x90 == 2: scaled and turned about the picture's own point (as with ownScales), not its middle
    int onceCount = 0;                 // +0xbc: how many Once moves; begin() makes it `count`
    bool fades = false;                // +0xc0: from 255 to 0
    bool shrinks = false;              // +0xc4: from its scale to 0
    int alphaPoints = 0;               // +0xd0: 1 or 2: `alpha` with one or two turning points
    Shape alpha;                       // +0xd4
    int scalePoints = 0;               // +0xf4: the same for the scales
    Shape scaleX, scaleY;              // +0xf8, +0x10c, +0x120, +0x12c
    uint8_t strength = 0xff;           // +0x167: the alpha all are multiplied with
    uint8_t strength2 = 0xff;          // +0x16b: SiglusDraw's

    int count() const { return count_; }
    int state() const { return state_; }
    std::span<Image* const> pictures() const { return pictures_; }
    const std::vector<Piece>& pieces() const { return pieces_; }
    std::vector<Piece>& pieces() { return pieces_; }
    int64_t frames() const { return frames_; }

private:
    void put(size_t number, int x, int y);  // 0x140360cb0
    // Strength, sizes and turn at `t` of its time: what the three states of step() have in common.
    void look(size_t number, int t);
    // 0x140364950, 0x1403649b0.
    static int along(int t, int length, int points, const Shape& shape);

    Services& services_;
    std::vector<Image*> pictures_;  // +0x08, +0x10
    int count_ = 0;                 // +0x1c; +0x18 the picture's number
    std::vector<Piece> pieces_;     // +0x138
    int64_t frames_ = 0;            // +0x150: 1/60 s since `since_`
    double since_ = 0.0;            // +0x158: the clock, in milliseconds
    int state_ = Off;               // +0x160
};

}  // namespace nyan::luca
