#pragma once

// The picture a page is drawn into while it comes in or goes: it fades as a whole, over what is there. In the exes a page has
// a cRender for it (cExtraBase +0x3c08 and others), which is a picture like any other one (class cImage); here it is a
// RenderPicture with the fader such a picture has.

#include <cstdint>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class PageRender {
public:
    explicit PageRender(Services& services);

    // Draws the page into it as it is now. From the page's fiber. `prepares`: the page's parts get this frame's values first.
    // `fresh`: the picture's place goes back to 0, 0. Kanon.exe 0x140287f10 (or, not fresh, 0x1402711e0), 0x1400c5f30, the
    // task's slot 19 for the step of the menus' pages, 0x1402715f0.
    void take(FiberTask& page, bool fresh, bool prepares = true);
    // The first half of that alone, for a page whose parts have been prepared. Kanon.exe 0x1400c5f30.
    static void prepare(FiberTask& page);

    bool there() const { return there_; }        // slot 10 isn't -1: it was made and not let go
    bool visible() const { return visible_; }    // +0x118c
    // It is seen, or begins to be: not one that waits before it appears. AIR.exe 0x140032700.
    bool shown() const { return there_ && visible_ && (alpha.state != Fader<int>::Rising || alpha.delay == 0.0f); }
    // It is still fading in or out: visible, and the fader has a length (+0x116c).
    bool fading() const { return there_ && visible_ && alpha.edgeLength != 0.0f; }

    // AIR.exe 0x140118c40, 0x140118cf0, 0x140118a80, and slot 9.
    void show(int frames);
    void fadeOut(int frames);
    void hide();
    void drop();

    // It takes a step of its fader with each frame in which it is drawn. AIR.exe 0x140119150.
    void draw(int base);

    // wanted by others: a picture the caller draws itself (the viewer's last picture, Kanon.exe 0x140074440): what is drawn
    // between begin() (0x140287f10 with 1) and end() (0x1402715f0) goes into it; and where it is drawn. | CGGallery
    void begin() {
        there_ = true;
        picture_.begin(true);
    }
    void end() { picture_.end(true); }
    void setPlace(float x, float y) { picture_.setPosition(x, y); }

    Fader<int> alpha;  // +0x10f8

private:
    Services& services_;
    RenderPicture picture_;
    bool there_ = false;
    bool visible_ = false;
    bool leaving_ = false;
    double steppedAt_ = -1.0;
};

}  // namespace nyan::luca
