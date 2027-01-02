#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

// A picture on the screen (classes cImageCore and cImage, Kanon.exe 0x1de0 bytes, CARTAGRA.exe 0x2100): the scene's, a menu's,
// the parts of windows and buttons. Offsets are Kanon.exe's.
//
// It is changed in two ways. The setters (setPlace, setAlpha, moveTo ...) act at once: that is what the engine's own screens
// call. The script's commands write into `asked`, and apply() takes all of that over when the next DRAW begins; ask() with
// ready() does the same for a single picture.
//
// A frame: update() steps everything that moves, prepareDraw() draws what has to be merged first, draw() draws.
//
// The code lies in three files; each section below names its own.
class OwnPicture;  // own_pictures.hpp

class Image : public ImageLayer {
public:
    static constexpr int kMiddle = -0x10000;        // setPlace: in the middle of the screen
    static constexpr float kMiddleF = -65536.0f;
    static constexpr int kOwnSize = 0x10000;        // setSize: the picture's own

    explicit Image(Services& services);  // Kanon.exe 0x1401075c0 (cImage), 0x14010f020 (cImageCore)
    ~Image() override;                   // 0x140107690

    // ---- what it shows ----------------------------------------------------------------------------------------------

    // +0x1728 (0x118 each). Alone: [0] is the picture, or [0..languages) its versions for the languages. With an extra
    // part: [0] is the part and the picture follows behind it; with two: [0] and [1] the parts, [2] the picture.
    std::array<TextureRef, 6> textures;
    // +0xd38: the one that is shown; of an ImageRef the other image's. nullptr = none.
    const TextureRef* texture = nullptr;
    // What the game draws itself in place of a file (LITBUS_WIN32.exe +0x1784); it has no texture then.
    std::shared_ptr<OwnPicture> own;
    TextureRef* extras = nullptr;        // +0xd40: textures.data() of whoever holds them; draw asks it for the parts
    int picture = 0;                     // +0xd48: its id; may be a plain colour (Canvas::addSolid)
    int8_t state = -1;                   // +0xeb0: -1 no picture, else 5: loaded (slot 10)
    bool loadedNow = false;              // +0xeb1: see load()
    bool paused = true;                  // +0xeb2: it stands still while its task is paused
    int8_t depthStep = 0;                // +0xeb3
    int16_t ownWidth = 0, ownHeight = 0; // +0xeb4: the picture's own size
    int8_t languages = 0;                // +0xf64: how many versions for languages it has, 0 or 1 = no others
    int8_t onlyLanguage = -1;            // +0xf65: it is shown in this language alone; negative = in all
    uint16_t extra = 0, extra2 = 0;      // +0x12b0, +0x12b2: ids of the parts drawn with it, 0 = none; without a sign (movzx), as ids go beyond 0x7fff

    // The layers it can lie in (+0xd50, the 32 of its list) and the one it lies in (+0xeaa, -1 = none).
    Layer* layers = nullptr;
    int16_t layerIndex = -1;
    int16_t homeLayer = -1;   // +0xeac: what a reset goes back to
    int16_t layerCount = 0;   // +0xeae
    // nullptr if it lies in none.
    Layer* layer() const { return layers && layerIndex >= 0 ? &layers[layerIndex] : nullptr; }

    // ---- its place and look -----------------------------------------------------------------------------------------
    // The position's five parts are ImageLayer::place: [0] MOVE and setPlace, [1] to [3] the script's other slots and
    // setPlace1 to setPlace3, [4] a fifth part nothing in the exe's plain code writes. The script's nudge is one more:
    Place nudge;                                 // +0xd58

    float width = 0.0f, height = 0.0f;           // +0xe78, +0xe84: as drawn
    float fullWidth = 0.0f, fullHeight = 0.0f;   // +0xe7c, +0xe80: of the canvas, for mirroring; 0 = as the texture says
    float sourceX = 0.0f, sourceY = 0.0f;        // +0xe88
    float sourceWidth = 0.0f, sourceHeight = 0.0f;  // +0xe90
    std::array<uint32_t, 4> color{0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};  // +0xe98: TL, TR, BL, BR
    int16_t order = 0;                           // +0xea8: PRIORITY, larger = in front
    // +0xeb8, +0xebc: the point the place counts from and turns and scaling count around. CARTAGRA.exe keeps one for each
    // language (+0x1070, +0x107c; ImageRules::anchorPerLanguage), the others use [0] alone.
    std::array<float, 5> centreX{}, centreY{};
    size_t centreIndex() const;
    // +0xec8. Only its clip (clip, clipTriangles, clipKind), tone, toneOverride, color2, mode, linear (+0xee5: the place
    // keeps its fractions; prepare() sets it), depthMode and zOffset keep their values; prepare() writes the rest.
    DrawParams params;
    int layerAlpha = 0;                          // +0xf40: of its layer; -1 = not known yet
    float cameraX = 0.0f, cameraY = 0.0f;        // +0xf44: taken from the place
    float quakeX = 0.0f, quakeY = 0.0f;          // +0xf4c: how far it is from quakeOwner
    bool leadsQuake = false;                     // +0xf58: others take its scale2 (quakeOwner)
    bool fromList = false;                       // +0xf61: an ImageList made it: dropping the picture leaves it linked
    int8_t flag1288 = 1;                         // +0x1288: always 1, nothing asks for another value
    uint8_t flip = 0;                            // +0xf5c: 1 left-right, 2 upside down, 4 turned by a quarter
    bool locked = false;                         // +0xf5e: nothing changes its picture (apply, open)
    int8_t smooth = 1;                           // +0xf63: linear filter 0 or 1; negative = while it moves
    bool shown = true;                           // +0xf66: DISP
    uint8_t sepia = 0;                           // +0xf6b
    bool noLayer = false;                        // +0xf69: its layer does not move it
    uint8_t flag88 = 0;                          // +0x1088
    uint8_t group = 0;                           // +0x1089: the first part of its order in a list
    uint8_t above = 0;                           // +0x108a: before the group: above the windows
    bool updated = false;                        // +0x108b: update() has run early in this frame
    uint8_t saturation = 0x80, saturation2 = 0x80;  // +0x10bc, +0x10bd: multiplied; 0x80 = as it is
    uint8_t contrast = 0x80;                     // +0x10be
    float distance = 0.0f;                       // +0x10c8: never other than 0 (screen.md 13.4)
    std::array<std::array<float, 2>, kMostLanguages> languagePlace{};  // +0x10d0: added to the place, x and y for each language
    int16_t offsetX = 0, offsetY = 0;            // +0x1620: added to the place: the list animation's
    int8_t scaleOff = 0;                         // +0x1284: neither its own nor its layer's scale
    int8_t shakesOff = 0;                        // +0x1285
    int8_t noLayerClip = 0;                      // +0x1286
    bool clipFromLayer = false;                  // +0x12a9: params' clip is what Layer::giveTo() gave it

    // ---- tone and colour (screen.md 13.7)

    // The levels of TONE as the exe keeps them, in 16-bit floats (+0x1718).
    std::array<uint16_t, 3> toneLevel{0x3c00, 0x3c00, 0x3c00};
    uint8_t addKind = 0;                         // +0xf67: 0 none, 1 ADDCOLOR, 2 SUBCOLOR
    std::array<uint8_t, 4> addColor{};           // +0x1710: r, g, b
    bool negative = false, layerNegative = false;  // +0x1091, +0x1092: its own NEGA, and because its layer has it
    // +0xf08: the picture's own table, 256 entries R, G, B, A; it wins over params.tone. params.toneOverride points to it.
    std::array<uint32_t, 256> toneEntries{};
    TextureRef toneTable;
    bool hasToneTable = false;                   // +0xf08 is not 0
    uint64_t toneTableLife = 0;                  // counts up when one is made: the table's address there
    uint8_t curve = 0;                           // +0xf00: the number of its tone curve, 0 = none; params.tone is it

    // ---- showing and hiding

    Fader<int> alpha;                            // +0x10f8
    bool standsStill = false;                    // LITBUS_WIN32.exe +0x46a and its task's +0x9e8: its moves and films wait
    bool visible = false;                        // +0x118c: between show() and hide()
    bool leaving = false;                        // +0x118d: fadeOut() was called
    bool neverDrawn = false;                     // +0x118f: a mask picture
    bool dropAfterFade = false;                  // +0x1190
    int16_t steps = 0;                           // +0x1188: how wide an appearing's strips are
    uint16_t appearing = 0;                      // +0x118a: how it appears: 0 fades, 11 by rows (render.md 8)
    double drawnAt = 0.0;                        // +0x1198: FrameClock::now() of the last DRAW, 0 after show()
    double updatedAt = -1.0;                     // +0x10e8: of the last update()
    float wait = 0.0f;                           // +0x10f0: frames before anything moves
    float delay = 0.0f;                          // +0x10f4: DELAY
    bool followsSkipping = false;                // +0x1283
    bool leavesAtEnd = false;                    // +0x1282: it goes away instead of only being hidden
    uint8_t speed = 0;                           // +0x1287: above 1: the next step is so many times as long

    // ---- everything else that moves
    // ImageLayer has the moves, turns, scale, shakes, path, second alpha and the custom move.

    std::array<Arc, 2> arc;                      // +0x11b0
    PictureWave wave;                            // +0x1364: MCFADE
    Zoom scale2;                                 // +0x1548: QUAKE's
    int16_t spinFrames = 0;                      // +0x1660: MCROT, frames for one turn
    double spinStart = 0.0;                      // +0x1668: FrameClock::counter()
    // What is drawn of `scale` (+0x128c): update() fills it.
    float scaleX = 1.0f, scaleY = 1.0f;          // +0x128c
    int scaleMode = 0;                           // +0x1294
    float scaleCentreX = 0.0f, scaleCentreY = 0.0f;  // +0x1298

    // The cells of a sheet, one after another (+0x11a0).
    struct Cells {
        int16_t ms = 0;            // +0x11a0: for each
        int16_t first = 0, last = 0;  // +0x11a2
        int16_t width = 0, height = 0;  // +0x11a6
        int8_t atEnd = 0;          // +0x11aa: 0 stays, 1 drops the picture, 2 hides it
        float x = 0.0f, y = 0.0f;  // +0x126c: where it was then
        double changed = 0.0;      // +0x1278: FrameClock::now() of the last change, whole milliseconds
        int8_t now = 0;            // +0x1280
        int8_t loop = 0;           // +0x1281
    } cells;
    // A row of pictures shown one after another (+0x12a0).
    struct Frames {
        int16_t count = 0;         // +0x12a0
        int16_t now = 0;           // +0x12a2
        int16_t frames = 0;        // +0x12a4: 1/60 s for each
        int8_t loop = 0;           // +0x12a6
        bool stopped = false;      // +0x12a7
        float elapsed = 0.0f;      // +0x12ac
    } frames;
    // RASTER (+0x12b4).
    struct Raster {
        bool on = false;
        int16_t period = 0;        // +0x12b6
        int16_t waveLength = 0;    // +0x12b8
        Fader<float> amplitude;    // +0x12c0
        double start = 0.0;        // +0x1350: FrameClock::counter()
    } raster;
    // A list of parts of the picture, one after another (+0x1628); the tables belong to the caller.
    struct ListPart {
        int16_t anchorX = 0, anchorY = 0, x = 0, y = 0, width = 0, height = 0;
        int16_t shownWidth = 0, shownHeight = 0;  // only if `sized`
    };
    struct ListKey {
        int16_t part = -1, x = 0, y = 0, ms = 0, alpha = 0, last = 0;
    };
    struct ListAnimation {
        const ListPart* parts = nullptr;  // +0x1628, or +0x1630 for those with a size
        bool sized = false;
        const ListKey* next = nullptr;    // +0x1638: nullptr = none
        const ListKey* again = nullptr;   // +0x1640: where it starts again
        int16_t firstPart = 0;            // +0x1624
        int16_t hideAtEnd = 0;            // +0x1626
        double until = 0.0;               // +0x1648: FrameClock::now() of the next key
        int alpha = 255;                  // +0x1650
    } list;
    // Two pages of a picture in turn (+0x1418).
    struct Pages {
        float frames = 0.0f, elapsed = 0.0f;  // +0x141c
        int now = 0;                          // +0x1424
        int count = 0;                        // +0x1428
        TextureRef second;                    // +0x1430
    } pages;

    // +0xad0: a picture of the scene has kind 1 and its place there: its group (`layer`) and its index in it. clear() tells
    // the tasks (slot 76).
    struct {
        int8_t kind = 0, layer = -2, number = -2;
    } inScene;

    // ---- other pictures it depends on

    Image* parent = nullptr;       // +0x15d8: it moves with this one
    Image* linked = nullptr;       // +0x15e0: with this one's position ...
    int linkedSlot = -1;           // +0x1600: ... the part of that number, negative = the first four
    bool linkedShakes = false;     // +0x1604: and its shakes, arcs and path
    Image* quakeOwner = nullptr;   // +0x15e8: scale2 is this one's
    Image* mask = nullptr;         // +0x1608: a picture, or the first of an array (MaskKind)
    Image* const* maskItems = nullptr;  // that array for MaskKind::Item, by number: here the ten don't lie side by side
    int16_t maskIndex = -1;        // +0x1610
    int16_t maskKind = 0;          // +0x1612: MaskKind
    // The same pointer when it is a render of a task's own (its renders are pictures, too): the message window's faces and the
    // window itself. It wins over `mask`.
    const RenderPicture* maskRender = nullptr;
    bool maskIsTask = false;       // CARTAGRA.exe +0x17c6: a task of the script stands in for it

    // ---- what prepareDraw() made for this frame

    RenderPicture* merged = nullptr;  // +0xf5d: the render it was drawn into, nullptr = none
    uint8_t mergedAlpha = 0;          // +0xf5f
    bool mergedScaled = false;        // +0xf60: its scale is done to the render
    // Of that render: where the picture was then (+0x1f58), and how large the part of it on the screen is (+0x1f60).
    int mergedX = 0, mergedY = 0, mergedWidth = 0, mergedHeight = 0;
    bool cornersMoved = false;        // +0xf62: the last draw did not draw a plain rectangle
    bool merging = false;             // +0xf6a: it is being drawn into one
    MergedPicture maskMerge;          // +0x1614, +0x1f58 of the render: for its mask

    // ---- what the next DRAW takes over (+0xf54..) -------------------------------------------------------------------
    // The moves and the custom move are ImageLayer::askedMove, askedLoop, askedCustom.
    struct Asked {
        int picture = 0;                         // +0xf54: 0 = none
        bool init = false;                       // +0xf59: INIT: everything goes back to the start
        int8_t layer = -1;                       // +0xf5a
        int8_t flip = 0;                         // +0xf5b: of the next picture; ImageRules::flipsAtOnce: -1 = as it is
        std::array<int, 4> x{kUnset, kUnset, kUnset, kUnset};  // +0xf6c: of each slot
        std::array<int, 4> y{kUnset, kUnset, kUnset, kUnset};  // +0xf7c
        int order = kUnset;                      // +0xf8c
        int nudgeX = kUnset, nudgeY = kUnset;    // +0xf90: of `nudge`
        int16_t alphaNow = -1;                   // +0xf98
        int16_t alpha = -1;                      // +0xf9a: fade to it
        int16_t alphaWaiting = -1;               // +0xf9c: one that waits until alphaDelay is over
        int16_t alphaFrames = 0;                 // +0xf9e
        float alphaDelay = 0.0f;                 // +0xfa4
        uint8_t alphaWays = 0;                   // +0xfa9: ways there and back
        bool alphaKeep = false;                  // +0xfaa: not cut short by skipping
        bool dropAfterFade = false;              // +0xfab
        uint8_t alphaEasing = 0;                 // +0xfac
        // The picture goes on as it is, only another one is shown: IMAGEUPDATE (+0xfad), and while apply() works (+0xfae).
        bool update = false, updating = false;
        ZoomRequest zoom;                        // +0xfa0, +0xfa8, +0xfaf..+0xfd4
        std::array<int, 3> turn{kUnset, kUnset, kUnset};  // +0xffc
        std::array<int, 3> turnFrames{};         // +0x1008
        // The colour it is multiplied with, r, g, b: ImageRules::early (LITBUS_WIN32.exe +0x528, +0x57b).
        std::array<uint8_t, 3> tint{};
        bool tintAsked = false;
        std::array<uint16_t, 3> tone{};          // +0x1014: 16-bit floats
        bool toneAsked = false;                  // +0x108c
        std::array<ShakeRequest, 2> shake;       // +0x101c, +0x1034
        std::array<EndlessRequest, 2> endless;   // +0x104c, +0x1068
        int8_t loopPause = 0;                    // +0x1084: of a move of kind 20
        int16_t delay = 0;                       // +0x1086
        int8_t mode = -1;                        // +0x108d: BMODE
        uint8_t stop = 0;                        // +0x108e
        bool level = false;                      // +0x108f: COLORLEVEL
        uint32_t levelColor = 0;                 // +0x10b8
        int8_t negative = -1;                    // +0x1090
        uint8_t curve = 0xff;                    // +0x1093: TONECURVE, 0 = none
        int8_t pathLoop = 0;                     // +0x1094
        int16_t path = -1;                       // +0x1098: SPLINE
        uint8_t shown = 0xff;                    // +0x1095: DISP
        int16_t sepia = -1;                      // +0x1096
        int maskIndex = kUnset;                  // +0x109c
        int16_t maskKind = 0;                    // +0x10a0
        struct {                                 // +0x10a2: QUAKE
            int8_t type = -1;
            int8_t slot = 0;
            int16_t frames = 0, direction = 0, runs = 0, fadeRuns = 0;
            float size = 0.0f;
        } quake;
        // UVWH: +0x10b0 in pixels; CARTAGRA.exe +0x1278 in parts of the size (ImageRules::sourceInParts). Width below 0 =
        // nothing asked.
        std::array<float, 4> source{0.0f, 0.0f, -1.0f, -1.0f};
        int saturation = kUnset;                 // +0x10c0
        int contrast = kUnset;                   // +0x10c4
        int16_t spinFrames = 0x7fff;             // +0x11ac
        std::array<Arc, 2> arc;                  // +0x1208: frames -1 = nothing asked
        int shakeList = kUnset;                  // +0x1260
        int shakeListAgain = kUnset;             // +0x1264: -1 = stop it
        int shakeListMotor = 0;                  // +0x1268
        int8_t flag1288 = -1;                    // +0x1289
        struct {                                 // +0x1358: RASTER
            int16_t on = -1, period = 0, waveLength = 0;
            float amplitude = 0.0f;              // +0x1360
        } raster;
        struct {                                 // +0x136e: MCFADE
            int16_t on = -1, frames = 0, from = 0, to = 0, pause = 0;
            bool runsWhileHeld = false;
        } wave;
        float pageFrames = 0.0f;                 // +0x1418: of a page; its picture is `pages.second`
        std::array<int16_t, 4> clip{-1, -1, -1, -1};  // +0x1618
        Image* linked = nullptr;                 // +0x15f8
        int linkedSlot = -1;                     // +0x15f0
        bool linkedShakes = false;               // +0x1605
        uint8_t addKind = 0;                     // +0xf68: 0 nothing asked, 1 ADDCOLOR, 2 SUBCOLOR
        std::array<uint8_t, 4> addColor{};       // +0x1714
    } asked;

    // ================================================================================================================
    // image.cpp: making and clearing it, its picture, copies, setters, requests
    // ================================================================================================================

    // ---- its picture

    // Takes over the picture that is asked for (asked.picture) once its files are there, or makes ready the one it has.
    // False: not yet, ask again in the next frame. `now`: files that are missing are read without letting a frame pass; the
    // picture has no other languages then (exe). Slot 8, Kanon.exe 0x140107b40.
    virtual bool load(bool now = false);
    // Takes a picture, at once if it can; else asks for its files. False: load() has to be called again. Kanon.exe
    // 0x140107800.
    bool open(int id, bool now = false);
    // A picture made from memory instead of a file: one byte for each pixel, top row first, and 256 x R, G, B, A. Its state starts anew, but
    // it is not shown yet. KOUSAI_TOSHI.exe 0x14013e350.
    void openMade(int madeWidth, int madeHeight, const uint8_t* pixels, const uint8_t* palette);
    // A row of `count` pictures, each for so many frames, again and again or once. False: call it again with the same.
    // Kanon.exe 0x140107fa0.
    bool openFrames(int id, int count, float framesEach, bool loop);
    // The files of a picture and of what is drawn with it: all there; asks for them. Kanon.exe 0x14010c8b0, 0x14010ca30.
    static bool filesReady(Services& services, int id);
    static void askForFiles(Services& services, int id);
    bool playsFrames() const { return frames.count != 0 && frames.loop != 0; }  // 0x140108220
    // Lets the picture go; place, order and colours stay. Slot 9, Kanon.exe 0x140109410.
    virtual void drop();
    // -1 = it has no picture. Slot 10, Kanon.exe 0x14010cbd0.
    virtual int stateNow() const { return state; }
    // Slot 11, Kanon.exe 0x140107730, 0x1401107e0.
    bool hasPicture() const { return stateNow() >= 0; }
    // Puts the picture down; keepLook: tone, flip and amounts stay for the next one. Kanon.exe 0x140109500.
    void letGo(bool keepLook);

    void unlink() override;  // slot 4, 0x1401094f0: drops the picture and stays in its list (exe)
    // Slots 5 and 6, 0x14010cbe0, 0x14010ce20: the device's pictures go and come back.
    void pause() override;
    void resume() override;
    // Slot 7, Kanon.exe 0x1400244c0.
    bool gliding() const override;

    // ---- clearing

    // Everything but the picture and what is asked for goes back to the start. Kanon.exe 0x14010fac0.
    void reset();
    // drop(), reset(), and no custom move. Kanon.exe 0x14010fa60.
    void clear();
    // clear(), and nothing is asked for, unless a picture is. Kanon.exe 0x140110610, 0x140107710.
    void init();
    void clearAsked();  // Kanon.exe 0x1401102d0
    // Something is asked for beside a picture. Kanon.exe 0x14010d0e0, CARTAGRA.exe 0x140166e70; with picture and INIT
    // 0x14010d0b0.
    bool anythingAsked() const;
    bool drawWaits() const { return asked.picture != 0 || asked.init || anythingAsked(); }
    // Takes over what is asked for. Kanon.exe 0x14010d430, CARTAGRA.exe 0x1401671f0.
    void apply();

    // Shows and does what the other one does now, but stays in its layer's list and in its tasks' one. What is asked for goes
    // along, or, for a window that takes over another one's picture, only what goes on moving. Kanon.exe 0x140109ea0,
    // CARTAGRA.exe 0x140163740.
    void copyFrom(const Image& other, bool movesOnly = false);
    // Place, size, colours, alpha and everything that moves. Kanon.exe 0x14010b5e0, CARTAGRA.exe 0x1401650c0.
    void copyMotion(const Image& other);
    // The two change places; each stays in its layer and order. Kanon.exe 0x14010c750. ImageWorld::swapping is copied to in
    // between.
    void swapWith(Image& other);

    // ---- showing and hiding

    // Kanon.exe 0x140119a30; kind: how it appears. Only Kanon.exe's has one, and only its title gives another than 0
    // (11, 0x14031f200): the others' (CARTAGRA.exe 0x140174520, AIR.exe 0x140118c40, LUNARiA.exe 0x140114cf0) make it 0.
    void show(int inFrames = 0, int kind = 0);
    // The same in LITBUS_WIN32.exe, 0x4588c0: from 0 whatever ran before, and `strips` says how wide the strips are (`steps`).
    void showEarly(int inFrames, int kind = 0, int strips = 0);
    // 0 = hide() or drop() at once. Kanon.exe 0x140119af0, always of kind 0; with one AIR.exe 0x140118cf0.
    void fadeOut(int inFrames, int kind = 0);
    void hide();                 // Kanon.exe 0x140119870

    // ---- setters. Whole numbers and fractions are in the running task's own pixels (Task::ownWidth) if it has some.

    // The position: slot 0. Kanon.exe 0x140112c80 (ends its move), 0x140113150 (fractions: leaves the move alone),
    // 0x140113300 (x whole, y a fraction).
    void setPlace(int x, int y);
    void setPlace(float x, float y);
    void setPlaceMixed(int x, float y);
    void setPlaceMixed(float x, int y);  // only CARTAGRA.exe 0x14016dcd0, LUNARiA.exe 0x14010e730
    // Its middle there. Only CARTAGRA.exe 0x14016de90, AIR.exe 0x1401126b0.
    void setMiddle(int x, int y);
    void setPlace2(int x, int y);      // slot 2: 0x140112e10
    void finishMoveEarly();            // MOVE is over, and it stands where it was going: LITBUS_WIN32.exe 0x45e160
    void setPlace3(float x, float y);  // slot 3: 0x140112fa0
    // Kanon.exe 0x1401134a0.
    void setCentre(float x, float y);
    // As drawn; the source stays. Kanon.exe 0x140113510.
    void setSize(int w, int h);
    // The part of the picture that is shown, and the size with it. Below 0: u and v stay (cut to whole pixels).
    // Kanon.exe 0x140113640; in screen pixels 0x1401135b0.
    void setSource(float u, float v, float w, float h);
    void setSourceOnScreen(float u, float v, float w, float h);
    void setPart(float x, float y, float u, float v, int w, int h);  // both: 0x140113790
    // Below 0: stays. Above 255: 255. Kanon.exe 0x140112b80.
    void setColor(int a, int r, int g, int b);
    void setAlpha(int a) { setColor(a, -1, -1, -1); }

    // Moves of slot 0 from where it is (or where it is asked to be) in whole pixels 0x140122210, in fractions 0x1401224e0;
    // of any slot 0x140122760. Below 1 frame: at once. startDelay below 0: as it is.
    void moveTo(int x, int y, int inFrames, int startDelay);
    void moveTo(float x, float y, int inFrames);
    void moveSlotTo(int slot, float x, float y, int inFrames, int startDelay);
    // Sideways within 16 frames, kMiddle: to the middle. Kanon.exe 0x140122360.
    void slideTo(int x);
    // Up or down, within 4080 frames. Only CARTAGRA.exe 0x14017db30 and AIR.exe 0x140121c70 have it.
    void slideToY(int y);
    // Again and again; 0 frames end it. Kanon.exe 0x1401236e0.
    void moveAgain(int inFrames, float x, float y, int pauseFrames);
    // The move's end, now: 0x140122e40 (slot 0), 0x140122fb0 (any). Its beginning: 0x140122f10.
    void finishMove();
    void finishMove(int slot);
    void undoMove(int slot);
    // Before another picture: the moves that go on through skipping stay. Kanon.exe 0x1401230d0.
    void finishShortMove();

    // ARC, now or with the next DRAW. frames 0: ends it, or moves the position by the arc's way. mode as Layer::setArc.
    // Kanon.exe 0x1401231b0, 0x140123410.
    void setArc(int inFrames, int from, int to, float radiusX, float radiusY, int slot, int mode);
    void askArc(int inFrames, int from, int to, float radiusX, float radiusY, int slot, int mode);
    void askEndlessArc(int inFrames, int from, int to, float radiusX, float radiusY, int slot, int pauseFrames);  // 0x1401238c0
    void askMoveAgain(int16_t inFrames, float x, float y, int8_t pauseFrames);  // 0x140123860
    // MCFADE at once, 0 frames: off. Kanon.exe 0x140123970.
    void setWave(int inFrames, int from, int to, int pauseFrames);
    // RASTER at once. Kanon.exe 0x140124200.
    void setRaster(bool on, float amplitude, int waveLength, int period, bool restart);
    // The picture and another one in turn, each for so many frames; id 0 ends it. False: the file is not there yet, ask
    // again. Kanon.exe 0x140124270.
    bool askPages(int id, float framesEach);

    // At once, both ways alike: about a point of the picture 0x1401234d0, about its middle 0x140123550.
    void setScale(float s, int x, int y);
    void setScale(float s);
    // What a zoom that a task steps itself makes of the picture, until the picture's own is stepped again. LITBUS_WIN32.exe 0x485770.
    void wear(const Zoom& zoom);
    // Shows the cells first to last of a sheet, so many milliseconds each. Kanon.exe 0x1401235e0. CARTAGRA.exe's (0x14017ef90)
    // is always called with 120 here; its 0x14017eef0 shows 15 to 0 in 49 ms each, once.
    void setCells(int w, int h, int first, int last, int ms, bool again = true);
    // The cell it shows stays (exe: the last one if they lie in one column). Only CARTAGRA.exe 0x14017f060.
    void endCells();
    // CONTRAST's level, 0 = as it is. Kanon.exe 0x1401236a0.
    void askContrast(float level);
    void askSaturation(float level);  // 1 = as it is. LUNARiA.exe 0x14011ee50
    // SCALE for the next DRAW; mode kUnset: the centre as it is.
    void askZoom(int inFrames, float sx, float sy, int keep, int cx, int cy, int startDelay, int easing, int mode);  // 0x140124120
    void setPath(int id, int loop);                    // SPLINE, 0x140123a20
    // STOP. Kanon.exe 0x140123ec0.
    void stopEndless();
    // Both shakes are off; while only another picture is shown (asked.updating) they swing out. Kanon.exe 0x140139090,
    // CARTAGRA.exe 0x140194540, LUNARiA.exe 0x140133950, AIR.exe 0x140138880.
    void stopShakes();

    // ---- tone and colour, at once

    void setTone(float r, float g, float b);           // TONE, 0x140124bd0
    void addColors(int r, int g, int b);               // ADDCOLOR, 0x1401255d0
    void subtractColors(int r, int g, int b);          // SUBCOLOR, 0x1401258d0
    void setNegative(bool on, bool ofLayer = false);   // NEGA, 0x140125bf0
    // TONECURVE; the added or subtracted colour comes on top again (ImageRules::curveKeepsSubtract). In Kanon.exe 0x140109500
    // and 0x14010d430; CARTAGRA.exe 0x14017f1b0, AIR.exe 0x140122f80.
    void setCurve(uint8_t number);
    float toneLevelOf(int channel) const;              // 0x1401394a0

    // ================================================================================================================
    // image_update.cpp: a frame of it, and where it is (Kanon.exe 0x1401107f0..0x1401138d0, 0x140119b80, 0x140119c80, 0x14011a930)
    // ================================================================================================================

    // The picture's canvas, or what it is drawn as. Kanon.exe 0x1401107f0, 0x1401108c0; CARTAGRA.exe 0x14016aa10, 0x14016aab0.
    int canvasWidth() const;
    int canvasHeight() const;
    // What the places (setPlace, slideTo) take for the middle: the same, but in LITBUS_WIN32.exe, 0x451d50, 0x451d90.
    int placedWidth() const;
    int placedHeight() const;
    // Where the stored part sits in it, mirrored if the picture is. Kanon.exe 0x140110990, 0x140110a40.
    float insetX() const;
    float insetY() const;
    // Where it is drawn. Kanon.exe 0x140110af0, 0x140111320; CARTAGRA.exe 0x14016ad10, 0x14016b6a0.
    float drawX() const;
    float drawY() const;
    // Its position without the anchor's part: 0x140111c60, 0x1401123f0; as a whole number unless it is smooth: 0x140111b60,
    // 0x140111be0.
    float placeX(bool withInset) const;
    float placeY(bool withInset) const;
    float left() const;
    float top() const;

    // One frame of everything that moves. Returns 0 when there is nothing to draw, 1 after a step, and the alpha of 255 when
    // this frame's step was already done; the exe takes a `base` and never looks at it. Kanon.exe 0x14011a930, CARTAGRA.exe
    // 0x140175600, LUNARiA.exe 0x140115bd0, AIR.exe 0x140119bd0.
    int update(int base = 255);
    // What it is drawn with, of `base`. Kanon.exe 0x140119b80.
    int alphaNow(int base) const;
    // WAIT waits for it. Kanon.exe 0x140119c80.
    bool moving() const;
    // Something turns or scales it, or its layer: it is not a plain rectangle. Kanon.exe 0x140122110 (in image.cpp).
    bool reshaped() const;
    // It is already fading out. Kanon.exe 0x140138e70.
    bool fadesOut() const;
    // It is there and fades in or out (or has begun to: the exe doesn't look at where the fade is). Kanon.exe 0x1400568e0.
    bool fades() const { return stateNow() != -1 && alpha.edgeLength != 0.0f && visible; }
    // Fills `params` from everything above. Kanon.exe 0x1401138d0, CARTAGRA.exe 0x14016e230; with an alpha 0x140113c30.
    void prepare();
    void prepare(int withAlpha);

    // ================================================================================================================
    // image_draw.cpp: drawing (Kanon.exe 0x140113cd0..0x140119780, 0x140119f30..0x140121f30)
    // ================================================================================================================

    // Slot 3, before the frame's passes: a picture with a mask, or a half transparent one with parts, is drawn into a render
    // first. Kanon.exe 0x14011fd80, CARTAGRA.exe 0x14017ace0.
    void prepareDraw() override;
    // Draws it: what everybody calls. Returns the alpha. Kanon.exe 0x140119f30.
    int draw(int base = 255);
    // Without mask and merged render: 0x14011a4e0; the picture itself with all its turns: 0x14011c7e0.
    int drawUnmasked(int base);
    int drawTurned(int base);
    // The same as a plain rectangle, without turns and scale. Kanon.exe 0x140114220; with prepare() done and its own colours
    // 0x140113cd0; with other colours for the corners 0x140113e10.
    void drawPlain(int withAlpha);
    void drawRect();
    void drawRect(const std::array<uint32_t, 4>& corners);
    // With corners of its own, x, y, z of TL, TR, BL, BR. Kanon.exe 0x140114380.
    void drawCorners(int withAlpha, const std::array<float, 12>& points, bool is3D);
    // One rectangle of it. Kanon.exe 0x140119780.
    void drawStrip(int withAlpha, float x, float y, float u, float v, int w, int h);
    // What wipes and masks need of it, prepared.
    EffectPicture view();
    // Shows the version for the present language; the size and anchor follow while the whole picture is shown at its own size.
    // canvasWidth() and canvasHeight() call it, too. Kanon.exe 0x140121f30.
    void chooseLanguage();
    // Some of it is on the screen, or in its clip. Kanon.exe 0x1401070e0.
    bool usable() const;

protected:
    // The running task's own design size (0x140633c58, +0xc68); false = it has none.
    bool ownPixels(int& w, int& h) const;
    // Opens the files of `picture` and takes size, anchor and versions from them, then what is asked for. Kanon.exe
    // 0x140108240, CARTAGRA.exe 0x140161780.
    bool takePicture(bool now);

private:
    // What pause() closes and resume() opens again (+0x1db8).
    struct Parked {
        int picture = 0, count = 0, shown = 0;
    };
    std::array<Parked, 6> parked_;

    bool isSolid(int id) const;
    bool isOwn(int id) const;  // of ImageWorld::ownPictures
    int8_t noFlip() const { return world_.rules.flipsAtOnce ? -1 : 0; }
    // The texture that is the picture itself, behind the parts drawn with it; its anchor is the image's.
    size_t mainTexture() const { return extra == 0 ? 0 : extra2 == 0 ? 1 : 2; }
    void reopen();
    bool openTextures(bool now);
    void showFrame();
    void takeAnchor(const PicturePlace& place);
    void takeWholeSource();
    void takeLayer();
    void takePlaces();
    void takeAlpha();
    void takeTurns();
    void takeMoves();
    void takeEndless();
    void takeSource();
    void copyAsked(const Image& other);
    void copyAskedMoves(const Image& other);
    void toScreen(int& x, int& y) const;
    void toScreen(float& x, float& y) const;
    int middleX() const;
    int middleY() const;
    float middleXF() const;
    float middleYF() const;
    void moveStarts(int slot);
    void firstKind(Move& m) const;
    void endAt(int slot, bool slip);
    void putAlphaOf(Fader<int>& fader, int value) const;
    bool toneIsPlain() const;
    void dropToneTable();
    void sendToneTable();
    std::array<std::array<int, 3>, 256> toneBase() const;
    // What is drawn of `scale`. Kanon.exe 0x14017cec0, CARTAGRA.exe 0x1401dca60.
    void takeScaleNow();

    // ---- image_update.cpp: the parts of update()
    void takeShownSize(const PicturePlace& place);
    void takeAnchor(int x, int y);
    void startWaitingAlpha();
    void stepPictures(bool still = false);
    bool stepCells(bool still = false);
    bool stepList();
    bool stepMotions(double dt);
    struct Shape;
    // With ImageRules::early (image_early.cpp).
    void applyEarly();
    int updateEarly();
    bool stepMotionsEarly(int step, bool still);
    void turnShapeEarly(Shape& shape);  // image_draw_early.cpp
    int drawTurnedEarly(int base);
    void drawAppearingEarly(int withAlpha, Shape& shape);
    void drawRowsEarly(int withAlpha);
    void showMergedEarly();
    void stepMoveEarly(int step, bool still);
    void moveAgainEarly(int inFrames, float x, float y, int pauseFrames);

private:
    // ---- image_draw.cpp
    void take(Shape& shape) const;                // the plain rectangle, if no step has moved it yet
    float centreFromLeft(float size) const, centreFromTop(float size) const;  // the anchor, mirrored if the picture is
    void turnShape(Shape& shape);                 // every scale and turn: the first half of Kanon.exe 0x14011c7e0
    void drawShape(int withAlpha, const Shape& shape, bool mayBe3D);
    void drawAppearing(int withAlpha, Shape& shape);
    void drawRows(int withAlpha);                 // RASTER
    void followQuake();
    void showMerged(int base);
    EffectPicture viewAsLeft();                   // view() without preparing it: as the last drawing left it
    const RenderPicture* maskTask() const;        // the render that is the mask (maskRender or a task's), else nullptr
    Image* maskPicture() const;                   // the picture that is the mask, else nullptr
    bool maskView(EffectPicture& out, bool prepared = true);  // false: it has no mask
    void mergeUnderMask(const EffectPicture& mask);
    void mergeWithParts();

protected:
    // A stand-in for a render: it has this picture instead of `texture`.
    const RenderPicture* ofRender_ = nullptr;
};

// Another image's picture with a place, alpha and movements of its own (class cImageRef): one picture that is drawn in several
// places. The other image has to live as long as it is shown.
class ImageRef : public Image {
public:
    explicit ImageRef(Services& services) : Image(services) {}

    Image* source = nullptr;  // +0x1720

    // Shows the other one's picture where that one is. Nothing if it has none. Kanon.exe 0x140126000.
    void refer(Image& other);
    // Only the picture, its source and size again. Kanon.exe 0x140126400.
    void follow(Image& other);
    // The same with a render, which is an image in the exes, too (LUNARiA.exe 0x14034f920 gives it one).
    void follow(const RenderPicture& other);

    bool load(bool now = false) override;                        // slot 8, 0x140126520
    void drop() override;                                        // slot 9, 0x1401264c0
    int stateNow() const override { return source ? source->state : ofRender_ ? 5 : -1; }  // slot 10, 0x140126540
    void unlink() override { ObjectLink::unlink(); }
    void pause() override {}
    void resume() override {}
};

}  // namespace nyan::luca
