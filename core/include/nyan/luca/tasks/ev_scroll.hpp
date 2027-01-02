#pragma once

// Looking at a picture that is larger than the screen (class task::cEvScroll, Kanon.exe vtable 0x140490738, CARTAGRA.exe
// 0x140500728, LUNARiA.exe 0x14048d7c8, AIR.exe 0x140488ae8; a cFiber, 0x10e8 bytes in Kanon.exe). The screen has one
// for the scenario's picture: the player hides the window and moves the picture about. The CG viewer has a second one.
// Finger, two fingers for the zoom, mouse and wheel, keys, pad and stick.
//
// The task only moves the numbers; the picture shows them: its camera (Image::cameraX, cameraY), its fourth place and its
// second scale.

#include <array>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class Image;
enum class LucaGame;

// What the exes do differently.
struct EvScrollRules {
    // A tall picture starts at the height its file gives (image_value::kStartY), and the viewer starts it there, too.
    // Kanon.exe 0x140218bc0, 0x140218d10, AIR.exe 0x14021da90, 0x14021dbe0. Else it starts at the top, and in the viewer
    // at the picture's own place. CARTAGRA.exe 0x14027df50, 0x14027e080, LUNARiA.exe 0x140214e40, 0x140214f60.
    bool startFromFile = true;
    // Hiding the window ends the picture's moves, keeps its camera's height for afterwards and starts from the file's
    // height (Kanon.exe 0x140219010, AIR.exe 0x14021def0). Else the moves stay, the scroll starts from where the
    // picture's fifth place and its centre put it, and afterwards the camera is at 0 (CARTAGRA.exe 0x14027e450,
    // LUNARiA.exe 0x140215250).
    bool hidingKeepsCamera = true;
    // Hiding the window decides whether the picture scrolls at all: not when the picture says no (Image::flag1288 == 0)
    // or the script's variable 26011 is set. CARTAGRA.exe, LUNARiA.exe. Kanon.exe and AIR.exe never switch it off.
    bool pictureMayRefuse = false;
    // A picture with a list of parts (Image::list) doesn't scroll. planetarian_SnowGlobe.exe 0x140225350, 0x140225490.
    bool stillWithList = false;
    // How the second scale is left while nothing is zoomed: KOUSAI_TOSHI.exe 0x140258b60; else before the turn.
    bool plainAfterTurn = false;
    // Keys that end the look at the picture, besides those main() names. Kanon.exe 0x14021b9ce and
    // 0x14021b9da: also V, H, L and bit 23; not in CARTAGRA.exe 0x140281098, LUNARiA.exe 0x140217bde, AIR.exe 0x1402208e2.
    uint64_t leaveKeys = 0x0ffffa0fff007c0f;
    // The number "hide the window" has in the key settings (Keys::assigned). Kanon.exe 15, the others 19.
    int hideWindowNumber = 15;
    // LITBUS_WIN32.exe's own way: ev_scroll_early.cpp.
    bool early = false;
};
EvScrollRules evScrollRulesFor(LucaGame game);

class EvScroll : public FiberTask {
public:
    static constexpr int kNone = static_cast<int>(0xcccccccc);  // no start position given

    explicit EvScroll(Engine& engine);  // Kanon.exe 0x140218690
    ~EvScroll() override;               // Kanon.exe 0x140218a50

    // ---- for the screen and the viewer

    // Lets go of its picture and stands still. Kanon.exe 0x140218a90, CARTAGRA.exe 0x14027ddd0, LUNARiA.exe 0x140214d10,
    // AIR.exe 0x14021d960.
    void reset();
    // A picture higher than the screen scrolls up and down; any other, or none: nothing scrolls and the task ends.
    // y0: where it starts, kNone = as the rules say. Kanon.exe 0x140218bc0, CARTAGRA.exe 0x14027df50, LUNARiA.exe
    // 0x140214e40, AIR.exe 0x14021da90.
    void setTall(Image* picture, int y0 = kNone);
    // The same and sideways for a picture wider than the screen. keep = false (the viewer): the picture's own first
    // place and centre become the start of the scroll, or its second place where it does not scroll. x0: only Kanon.exe
    // and AIR.exe have it; with it the viewer leaves the picture's place alone. Kanon.exe 0x140218d10, CARTAGRA.exe
    // 0x14027e080, LUNARiA.exe 0x140214f60, AIR.exe 0x14021dbe0.
    void setWide(bool keep, Image* picture, int x0 = kNone);
    // START. mode 0: the viewer; 1: the player has hidden the window (message window, choices). Not while it runs, and not
    // while a started task forbids it (TaskRule::NoPictureLook). Kanon.exe 0x140219010, CARTAGRA.exe 0x14027e450,
    // LUNARiA.exe 0x140215250, AIR.exe 0x14021def0.
    void open(int mode);

    bool zoomByStick = false;  // +0x109a: the pad's Y with the stick zooms (the viewer sets it); else Y ends mode 1
    bool waits = false;        // +0x109b: MAIN does nothing (the viewer, while it changes the picture)

    // Where a zoomed-out picture stands (its fourth place) and about which point of the screen it shrinks to which scale:
    // slot 3 for a zoom below 0. width, height: the screen's; w, h: the picture's canvas; x, y: the scroll; startX: where
    // the scroll began; zoomCentre: a point given, both -1 = none; shift: taken off the place.
    struct ZoomedOut {
        float placeX, placeY, centreX, centreY, scale;
    };
    static ZoomedOut zoomedOut(int width, int height, int w, int h, float x, float zoom, float y, float startX, int zoomCentreX,
                               int zoomCentreY, float shiftX, float shiftY);

    Image* picture() const { return picture_; }
    int scrolls() const { return scrolls_; }  // 1 sideways, 2 up and down
    float zoom();                             // 0 = as it is, down to -1 = the whole picture fits
    // wanted by others: where it is scrolled to, 0x14003e730 of +0xda8 and +0xe38 (Kanon.exe 0x1401ee160 keeps them for
    // the old side of a change of the picture). | Screen
    float x();
    float y();
    // wanted by others: the viewer keeps the look at a picture over a change of the picture (Kanon.exe 0x140072910): the
    // five values as 0x14003e730 gives them (+0xee0, +0xf78, +0x1008, +0xda8, +0xe38, in the exe's order), and all five
    // put back at once; where the scroll began (+0xed8, +0xedc). | CGGallery
    struct View {
        float x = 0.0f, y = 0.0f, zoom = 0.0f, zoomedX = 0.0f, zoomedY = 0.0f;
    };
    View view() {
        View v;
        v.zoom = read(zoom_), v.zoomedX = read(zoomedX_), v.zoomedY = read(zoomedY_), v.x = read(x_), v.y = read(y_);
        return v;
    }
    void setView(const View& v) { zoom_.put(v.zoom), zoomedX_.put(v.zoomedX), zoomedY_.put(v.zoomedY), x_.put(v.x), y_.put(v.y); }
    // wanted by others: the finger moves the picture (+0x10dc is 0 or more). | CGGallery
    bool dragging() const { return dragging_ >= 0; }
    float startX() const { return startX_; }
    float startY() const { return startY_; }

    // ---- slots
    void prepareDraw() override;  // 3. Kanon.exe 0x14021c2a0, CARTAGRA.exe 0x140281a20, LUNARiA.exe 0x1402184a0, AIR.exe 0x1402211e0
    void main() override;         // 12. Kanon.exe 0x140219620, CARTAGRA.exe 0x14027eab0, LUNARiA.exe 0x140215850, AIR.exe 0x14021e4c0
    void onStart() override;      // 14. Kanon.exe 0x1402195f0
    // 18, Kanon.exe 0x14021c910: the developers' numbers on the screen (position and zoom), behind their switch. Not ported.
    void onEnd() override;        // 25. Kanon.exe 0x14021ca00, CARTAGRA.exe 0x140282230, LUNARiA.exe 0x140218c00, AIR.exe 0x1402219b0

private:
    void put(Fader<float>& fader, float value) const;
    float read(Fader<float>& fader) const;
    void zeroCentreX(Image& picture, bool all) const;
    void zeroCentreY(Image& picture, bool all) const;
    bool mayScroll(const Image& picture) const;
    bool sceneHeld() const;  // Kanon.exe 0x14015f130
    void takePlaces();       // open(): Kanon.exe's way
    void takePlacesOld();    // LUNARiA.exe's way
    // main(), one frame. What keys, stick and finger move. False: the stick ends the look.
    bool readMovement(float& dx, float& dy, float& keyX, float& keyY);
    float runOut(float& speed, float moved) const;
    bool scroll(float dx, float dy);  // true: something scrolls
    void pinch(bool scrollsNow);
    void zoomByKeys();
    void givePictureBack(bool endMoves, float cameraY);

    // ---- ev_scroll_early.cpp
public:
    static float stickEarly(float stick);
    static ZoomedOut zoomedOutEarly(int width, int height, int w, int h, float x, float zoom, float y, float startX, float startY,
                                    float shiftX, float shiftY);

private:
    static void plain(Zoom& s);
    void setTallEarly(Image* picture, int y0);
    void openEarly(int mode);
    void prepareDrawEarly();
    bool readMovementEarly(float& dx, float& dy);
    bool scrollEarly(float dx, float dy);
    void zoomEarly(bool scrollsNow);
    void givePictureBackEarly();
    void mainEarly();
    void onEndEarly();

    Engine& engine_;
    EvScrollRules rules_;

    Image* picture_ = nullptr;            // +0xd98
    int look_ = 0;                        // +0xda0: open()'s mode
    int scrolls_ = 0;                     // +0xda4
    Fader<float> x_, y_;                  // +0xda8, +0xe38
    float minX_ = 0.0f, maxX_ = 0.0f;     // +0xec8
    float minY_ = 0.0f, maxY_ = 0.0f;     // +0xed0
    float startX_ = 0.0f, startY_ = 0.0f; // +0xed8
    Fader<float> zoom_;                   // +0xee0
    float zoomAtPinch_ = 0.0f;            // +0xf70: when two fingers came down
    Fader<float> zoomedX_, zoomedY_;      // +0xf78, +0x1008: nothing reads them
    bool zooming_ = false;                // +0x1098: two fingers are down
    bool changed_ = false;                // +0x1099: the player has moved or zoomed it (always in the viewer)
    bool noScroll_ = false;               // +0x109c
    bool moved_ = false;                  // +0x109d: this frame; prepareDraw() takes it
    bool glidesBack_ = false;             // +0x109e
    bool cursorWasOff_ = false;           // +0x109f: at START the mouse cursor was hidden, or not in use
    std::array<float, 4> savedX_{};       // +0x10a0: the picture's four places
    std::array<float, 4> savedY_{};       // +0x10b0
    float savedCentreX_ = 0.0f, savedCentreY_ = 0.0f;  // +0x10c0
    float savedCameraY_ = 0.0f;           // +0x10c8
    int zoomCentreX_ = -1, zoomCentreY_ = -1;  // +0x10cc: nothing in the exes sets another
    float shiftX_ = 0.0f, shiftY_ = 0.0f; // +0x10d4: taken off the place while zoomed; nothing in the exes sets them
    int dragging_ = -1;                   // +0x10dc: 0 while the finger moves the picture
    float runOutX_ = 0.0f, runOutY_ = 0.0f;  // +0x10e0: the speed it goes on with after the finger
};

}  // namespace nyan::luca
