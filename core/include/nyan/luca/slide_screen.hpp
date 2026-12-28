#pragma once

// How a page comes onto the screen and leaves it: it slides in from below, and what it covers slides up with it. While it is
// open, the strip at its top can be pulled down with a finger or the mouse, which closes it. Class cSlideScreen (Kanon.exe
// vtable 0x140484118, 0x140247e40 to 0x140249900).

#include <array>
#include <cstdint>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

// The faders that say where a task stands (its +0x178 to +0xa77: eight pairs of x and y, added up) and by how much what it
// draws itself is moved in addition (+0xa78, +0xb08). In the exe every task has them. Here a task gets them when something
// moves it for the first time, as its offsetsX, offsetsY, drawnX and drawnY.
class TaskOffsets {
public:
    static constexpr size_t kPairs = 8;

    // The task's own; made if there are none yet. They live as long as the task.
    static TaskOffsets& of(FiberTask& task, const Services& services);

    explicit TaskOffsets(const Services& services);
    TaskOffsets(const TaskOffsets&) = delete;
    TaskOffsets& operator=(const TaskOffsets&) = delete;

    struct Fade final : Glide {
        const Services* services = nullptr;
        Fader<float> fader;

        // These faders take their step when they are asked, once a frame, unless byte +0x7c says otherwise.
        // Kanon.exe 0x14003e730.
        float value() override;
        void reset() override { fader.reset(); }
        // Kanon.exe 0x140025480.
        bool busy();
        void step();
        bool stepsWhenAsked = true;  // +0x7c
    };

    std::array<Fade, kPairs> x, y;
    Fade drawnX, drawnY;

};

// What the lists of a page (class cItemSelect) and its slide screen have to do with each other. A list that has gone one
// level deeper (slideDeeper()) remembers the slide screen and the level (its +0x2008, +0x2010).
class SlideScreen;
class SlidingList {
public:
    virtual ~SlidingList() = default;
    // The list has a group of its own open or is about to leave one: the page isn't pulled down meanwhile
    // (+0x184 and one of +0x185, +0x186).
    virtual bool holdsSlide() const = 0;
    // A level is being left. If it is this list's own: it goes back to where it came from (Kanon.exe 0x1400624c0).
    virtual void slidBack(const SlideScreen& screen, int level) = 0;
};

// Where the exes differ.
struct SlideRules {
    // The strip a page can be pulled down by when it names none: Kanon.exe and AIR.exe have the number in the code,
    // LUNARiA.exe and CARTAGRA.exe among cDefine's (0x140509a6c, 0x1405859f8), one and a half times as much.
    int strip = 28;
    // A finger that is down when the page stands, or that let it go before it moved, is used up. LITBUS_WIN32.exe leaves it alone
    // (0x4d2870, states -1 and 1): such a tap counts for the page.
    bool usesFinger = true;
};
SlideRules slideRulesFor(LucaGame game);

class SlideScreen : public ObjectLink {
public:
    enum State {
        Opening = -1,
        Resting = 0,     // or a motion that nobody has to follow
        Pulled = 1,      // under the finger
        SpringBack = 2,  // let go too early
        SlidingOut = 3,
        SlidingBack = 4,  // one level up
    };

    explicit SlideScreen(Services& services);

    // ---- the opening motions, called by the page that opens. `strip`: the height of the strip at the top where it can be
    // pulled down, 0 = SlideRules::strip.

    // Slides the running task in from below; the page it belongs to is pushed out at the top with it. Kanon.exe 0x140247e40,
    // CARTAGRA.exe 0x1402aad20, LUNARiA.exe 0x14023ee50, AIR.exe 0x140247940.
    void slideIn(int strip);
    // One level deeper in the same task: what it shows moves up by one screen, and what it draws from now on stands one
    // screen lower. Kanon.exe 0x140247fb0, CARTAGRA.exe 0x1402aaeb0, LUNARiA.exe 0x14023efd0, AIR.exe 0x140247ac0.
    void slideDeeper(int strip);
    // Slides in alone: a small window over a page that stays where it is. Kanon.exe 0x1402480e0, CARTAGRA.exe 0x1402ab000,
    // LUNARiA.exe 0x14023f110, AIR.exe 0x140247c10.
    void slideInAlone(int strip);

    // Once a frame. mayPull: the page takes input, so that it can be pulled down. True while something still moves or is
    // held. A page waits for the end of its opening with it, and closes when it has pulled itself out (state()).
    // Kanon.exe 0x140248220, CARTAGRA.exe 0x1402ab160, LUNARiA.exe 0x14023f250 (with 0x140240940), AIR.exe 0x140247d50.
    bool step(bool mayPull);

    // Out at the bottom. Kanon.exe 0x140249280, CARTAGRA.exe 0x1402ac540, LUNARiA.exe 0x140240190, AIR.exe 0x140248f30.
    void slideOut();
    // One level up, from the first one out. Kanon.exe 0x140249630, CARTAGRA.exe 0x1402ac970, LUNARiA.exe 0x140240540,
    // AIR.exe 0x1402492d0.
    void slideBack();

    // Slot 4: the page is closed, everything stands where it belongs. Kanon.exe 0x1402498f0, CARTAGRA.exe 0x1402acc70.
    void unlink() override;

    // ---- the exe's fields, which the pages read and write
    FiberTask* task = nullptr;    // +0x30: whose place is moved in the first place; nullptr: only `mover` counts
    FiberTask* parent = nullptr;  // +0x38: the page it came from
    bool parentIsRoot = false;    // no parent, or cApp: the exe keeps the run order's first task in +0x38 then
    float home = 0.0f;            // +0x40: where the mover's y was
    int side = 0;                 // +0x44: a strip so wide at the left (> 0) or right (< 0) side pulls the page away
                                  // sideways. Nothing in the exes sets it
    int strip = 0;                // +0x48
    int pair = 1;                 // +0x4c: the pair of offsets the finger moves
    int state = Resting;          // +0x50
    bool mayBePulled = true;      // +0x54
    TaskOffsets* mover = nullptr;  // +0x58: the task whose place is moved: the page it came from, or itself
    int level = 0;                // +0x60: 1 = open, more after slideDeeper()
    int width = 0;                // +0x64: of a sideways motion. Nothing in the exes sets it
    int height = 0;               // +0x68
    bool deepening = false;       // +0x6c: slideDeeper() is still on its way
    bool open = false;            // +0x6d

private:
    FiberTask* current() const;
    TaskOffsets& offsets() const;  // of the current task
    bool pressedIn(int left, int top, int w, int h) const;
    // The parts of step(), by the state the frame begins with. True: whatever moved has come to its end.
    void rest(bool mayPull);
    bool pull(bool mayPull);
    bool letGo();
    bool springBack();
    bool slidOut();
    bool slidOneBack();
    void mouseMoved();  // what is under the mouse now is another thing than before

    Services& services_;
    SlideRules rules_;
};

}  // namespace nyan::luca
