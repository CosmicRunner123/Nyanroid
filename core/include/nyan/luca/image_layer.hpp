#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/spline.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Image;
class OwnPictures;     // own_pictures.hpp
class PictureEffects;
class RenderPicture;
struct SepiaTone;
class ImageLayer;
class Layer;

// ---- What all pictures of a game share ------------------------------------------------------------------------------

// What the exes do differently with their pictures and layers, beside MotionRules. The defaults are Kanon.exe's.
struct ImageRules {
    // A layer's position is added up slots first, then its shakes when they are asked for (CARTAGRA.exe 0x14019c650); else
    // with the shakes, which a picture that is not to shake takes off again (Kanon.exe 0x140140300). It can change the
    // last bit.
    bool layerShakesLast = false;
    // A picture that is not to shake is drawn without its layer's shake twice over and so shakes the other way (slip of
    // LUNARiA.exe 0x14010b980 and AIR.exe 0x14010f810: there the layer's position comes without it already).
    bool unshakenShakesBack = false;
    // A picture or layer turned about two axes keeps the depth of its points from one turn to the next.
    bool turnsKeepDepth = false;
    // A layer as large as the screen that is scaled or turned cuts its pictures, too (CARTAGRA.exe 0x14019af70).
    bool fullLayersCut = false;
    // The clip shapes 1, 2, 5 to 10 and the scripts' triangle lists reach the pictures of a layer (CARTAGRA.exe
    // 0x14019be10); else a picture keeps the clip it has (Kanon.exe 0x14013fb00).
    bool layersGiveAllShapes = false;
    // A new tone curve is followed by the added or subtracted colour as it was; else a subtracted one is added (exe slip).
    bool curveKeepsSubtract = false;
    // A picture's arcs, shakes, MCFADE (also one that runs while the scene is held), its DELAY and its wait stand still while a
    // task holds the scene (CARTAGRA.exe 0x140175600); else only shakes and MCFADE, which ask for themselves.
    bool heldScenesHoldPictures = false;
    // UVWH's operands are parts of the picture's size; else pixels.
    bool sourceInParts = false;
    // Each language's version of a picture has its own anchor.
    bool anchorPerLanguage = false;
    // WAIT waits for all four moves of a layer, also when the layer is not visible (CARTAGRA.exe 0x14019ef20); else for the
    // position's of a visible one (Kanon.exe 0x140142a40). The same goes for smooth edges while it moves (0x1401a47e0).
    bool layerWaitsForAllMoves = false;
    // A copy of a layer has everything of the shakes and the custom move that are asked for (CARTAGRA.exe 0x14019f100); else
    // the shakes' wave and delay and the custom move's number stay the copy's own (Kanon.exe 0x140142bd0, slip).
    bool copiesWholeRequests = false;
    // The scissor's asked-for move: "nothing asked" is kind 0 and a plain one is kind 1 (CARTAGRA.exe); else -1 and 0.
    bool moveKindsFromOne = false;
    // A picture merged into a render is scaled about its own centre and anchor (CARTAGRA.exe); else about its centre alone.
    bool mergedScaleSeesAnchor = false;
    // A mirrored movie counts its anchor from the size it is drawn at (CARTAGRA.exe 0x14016ad10, 0x1401776a0); else, as every
    // picture, from its canvas.
    bool mirroredMovieBySize = false;

    // Where a mirrored picture begins counts its anchor from its canvas, as its drawing does (CARTAGRA.exe 0x14016c030,
    // 0x14016c0f0); else from the size it is drawn at (Kanon.exe 0x140111b60, 0x140111be0).
    bool mirroredEdgeByCanvas = false;

    // Mirroring that is asked for acts on the picture there is (CARTAGRA.exe 0x1401671f0); else it waits for the next one.
    bool flipsAtOnce = false;
    // CUSTOMMOVE knows number 5 alone, a second alpha that breathes (Kanon.exe 0x1402f8ae0, CARTAGRA.exe 0x14035bfe0, AIR.exe
    // 0x1402f7b10); else the game has a table of its own, where 5 is something else (LUNARiA.exe 0x1402e4bd0).
    bool breathesByCustomMove = true;
    // An ImageRef that is dropped forgets its movements and effects as a picture does (CARTAGRA.exe 0x140182240); else only
    // whose picture it shows (Kanon.exe 0x1401264c0).
    bool refLetsGo = false;

    // SCALE's numbers for where the centre is begin with Zoom::InPlace, the others follow (KOUSAI_TOSHI.exe 0x140155830); else with
    // Zoom::BeforeTurn.
    bool zoomCentresFromOne = false;
    // A layer that was zoomed wider than the screen is cut to the screen's width at once, when full layers cut
    // (KOUSAI_TOSHI.exe 0x1401793e0).
    bool zoomedLayersCut = false;

    // Pictures and layers of an engine that counts in whole frames, before the ones above got faders in their positions: they
    // move, are placed, cut and scaled in a way of their own (LITBUS_WIN32.exe; layer_early.cpp, image_early.cpp).
    bool early = false;

    static ImageRules kanon() { return {}; }
    static ImageRules cartagra();
    static ImageRules air();
    static ImageRules lunaria();
    static ImageRules littleBusters();
    static ImageRules kousaiToshi();
    static ImageRules snowGlobe();
    // A Zoom::Centre from the number SCALE and the scene's records have for it.
    int zoomCentre(int number) const { return !zoomCentresFromOne ? number : number == 0 ? 3 : number - 1; }
};
// See image_layer.cpp for what was compared and what is taken from a sister game.
ImageRules imageRulesFor(LucaGame game);

// A movement that a game brings itself (CUSTOMMOVE): called once a frame. `on` false = the last time, something else takes
// its place. False: it is over.
struct CustomMoveState;
using CustomMove = std::function<bool(ImageLayer& object, CustomMoveState& state, bool on)>;

struct CustomMoveState {
    std::shared_ptr<const CustomMove> move;  // +0xcb8
    double start = 0.0;    // +0xcd0: FrameClock::counter() when it began
    int32_t data = 0;      // +0xcd8
    std::array<int32_t, 3> more{};  // the rest of the 16 bytes that KOUSAI_TOSHI.exe has there (0x140173b00)
    int32_t work = 0;      // +0xcdc: its own
    int32_t id = 0;        // +0xce0
    bool waited = false;   // +0xce4: WAIT waits for its end
    bool ended = false;    // +0xce5
    bool flag6 = false, flag7 = false;  // +0xce6, +0xce7: only handed on
    std::string text;      // +0xce8
};

// LUNARiA.exe's own moves by number (custom_moves_lunaria.cpp, custom_moves_lunaria2.cpp; the table is LUNARiA.exe
// 0x1402e4bd0). A move there keeps a float clock in CustomMoveState::work.
std::map<int, std::shared_ptr<const CustomMove>> lunariaCustomMoves();
// The numbers from 207 on (custom_moves_lunaria2.cpp); lunariaCustomMoves() calls it.
void addLunariaCustomMoves2(std::map<int, std::shared_ptr<const CustomMove>>& moves);
// Whether that table has the number at all; one it lacks leaves the move that runs alone.
bool lunariaHasCustomMove(int id);
// Whether CUSTOMMOVE writes the number into the record of the scene (LUNARiA.exe 0x1402e4bd0); every other number clears the
// record's. PicturesOnly: for a layer the exe writes to a picture's place all the same (exe slip): with no group, layer
// n >= 10 falls on picture n - 10 counted through the groups, a lower one in front of the records. `data`: the command's
// parameter, which number 1001 asks.
enum class CustomMoveRecording : uint8_t { None, PicturesOnly, PicturesAndLayers };
CustomMoveRecording lunariaCustomMoveRecording(int id, int64_t data);

// KOUSAI_TOSHI.exe's and what HarmoniaFHD.exe has beside number 5 (custom_moves_kousai.cpp).
std::map<int, std::shared_ptr<const CustomMove>> kousaiCustomMoves();
void addHarmoniaCustomMoves(std::map<int, std::shared_ptr<const CustomMove>>& moves);
// Whether CUSTOMMOVE writes the number into the record of the scene (KOUSAI_TOSHI.exe 0x140337aa0), by the first and the last
// word of its data; every other number clears the record's.
bool kousaiRecordsCustomMove(int id, int32_t data, int32_t last, bool ofLayer);

// The global objects that only pictures and layers use. One for each running game; it has to be there before the first
// picture is made and outlive them all.
class ImageWorld {
public:
    ImageWorld(Services& services, ImageRules rules);  // puts itself into services.images
    ~ImageWorld();
    ImageWorld(const ImageWorld&) = delete;
    ImageWorld& operator=(const ImageWorld&) = delete;
    // services.images; throws nyan::Error if there is none.
    static ImageWorld& of(Services& services);

    Services& services;
    ImageRules rules;

    // The whole picture moves (Kanon.exe [0x140b9d680], [0x140b9d67c]) and grows about a point ([0x140507dc0], [0x140bf7848],
    // [0x140bfb498]).
    float shiftX = 0.0f, shiftY = 0.0f;
    float zoom = 1.0f, zoomX = 0.0f, zoomY = 0.0f;
    // While a render is filled for a wipe, pictures count as wholly opaque ([0x140593b58]).
    bool wholeAlpha = false;
    // The player looks at the CG: layers that say so are not drawn ([0x140593b2c]).
    bool lookingAtCg = false;
    // Layers are prepared again before they are drawn ([0x140593b5a]).
    bool prepareAgain = false;
    // A layer has cut a picture since the frame began or since the last one that was not cut, and when that frame began
    // (CARTAGRA.exe [0x1405e1ebc], [0x1405a16c8]). Only with ImageRules::layersGiveAllShapes.
    bool somethingClipped = false;
    double clippedAt = 0.0;
    // The script's variables 26034 (a layer as large as the screen is cut, too), 30001 and 30002 (the size its numbers are
    // meant for).
    int cutsFullLayers = 0;
    int scriptWidth = 1280, scriptHeight = 720;
    // While this picture is shown, the others stand still: the save and load screen's (Kanon.exe [0x141109b88]). It answers
    // whether that is so now.
    std::function<bool()> allStandStill;
    // Rows of pictures (Image::frames) stand still: a menu drawn over the scene says so, the log, the save and load screen and
    // the options (Kanon.exe [0x1414ccf2c], CARTAGRA.exe [0x14164804c]).
    bool framesStandStill = false;
    // Skips one step of the messages: the list animations of pictures listen to it (Kanon.exe 0x1400955d0).
    std::function<bool()> skipsOneText;

    // The pad's vibration, which shakes start (rumble.hpp). Set before the first picture is made; nullptr = none.
    PadRumble* rumble = nullptr;

    // Wipes, masks and the renders pictures are merged into (picture_effects.hpp): image_draw.cpp needs it. Set by who makes it.
    PictureEffects* effects = nullptr;
    // Pictures the game draws itself (own_pictures.hpp), nullptr = none. The table of drawers, LITBUS_WIN32.exe 0x9c4d70.
    OwnPictures* ownPictures = nullptr;
    // The render of the script's task that stands in for the mask picture of this number, nullptr = none: of the last shown one
    // of its kind (EffectRules::maskTaskKind; empty where that is 0). CARTAGRA.exe 0x14017ace0, LUNARiA.exe 0x14011b210, AIR.exe 0x14011f050.
    std::function<RenderPicture*(int number)> maskTask;

    // What LUNARiA.exe's custom moves reach besides their picture (custom_moves_lunaria2.cpp); set by the engine, empty = left out.
    // The shown scene's picture 0 of group 0 (number 267 turns with it, [0x141375120]), and the script's sepia colours, which
    // number 1004 sets with the canvas' ([0x141567098] on).
    std::function<const Image*()> firstPicture;
    std::function<void(const SepiaTone&)> scriptSepia;
    // What KOUSAI_TOSHI.exe's and HarmoniaFHD.exe's custom moves reach (custom_moves_kousai.cpp): a variable of the script, its
    // random numbers, whether its commands are skipped, and its channels for effects.
    std::function<int(int number)> scriptVariable;
    std::function<int()> random;
    std::function<bool()> skipsCommands;
    std::function<void(int channel, int id)> playEffect;
    std::function<void(int channel)> stopEffect;

    // Lists the scripts set: SPLINE_SET, SHAKELIST_SET (Kanon.exe 0x14109e250, 0x1410a9dd0).
    std::map<int, std::vector<SplineEntry>> splines;
    std::map<int, std::vector<SplineEntry>> shakeLists;
    // CUSTOMMOVE's, by number. With ImageRules::breathesByCustomMove the constructor puts number 5 here.
    // The engine puts lunariaCustomMoves() here for LUNARiA.
    // TODO: Summer Pockets' (0..208, 34 of them used) and LOOPERS' lie in encrypted code; the list stays empty for them.
    std::map<int, std::shared_ptr<const CustomMove>> customMoves;
    // The C runtime's rand() of the engine's thread (LUNARiA.exe 0x140407d1c: seed * 0x343fd + 0x269ec3, bits 16 to 30; it
    // starts at 1, and no other code writes the seed: the exe has no srand). LUNARiA.exe's custom moves draw from it
    // (custom_moves_lunaria2.cpp); its weather and particles (0x140360e80 to 0x140368830) do, too.
    uint32_t crtRandSeed = 1;

    // The picture Image::swapWith() copies through. It is never made anew (Kanon.exe 0x14170c920), so what copyFrom() does not
    // write stays from one swap to the next: a NEGA that has gone through it is on every second picture after it, until
    // its task lets it go (exe slip).
    std::shared_ptr<ImageLayer> swapping;

    int width() const { return services.width; }
    int height() const { return services.height; }
    // Script pixels to screen pixels: of whole numbers (Kanon.exe 0x140078c10, 0x140078d00) and of fractions (0x1401ad4f0,
    // 0x1401ad460).
    int toScreenX(int v) const;
    int toScreenY(int v) const;
    int toScreenX(float v) const;
    int toScreenY(float v) const;
    // Without cutting, as the shakes take them: Kanon.exe 0x140138c90, 0x140138d20.
    float partX(int v) const;
    float partY(int v) const;
    SplinePath::Scale splineScale() const { return {width(), height(), scriptWidth, scriptHeight}; }
};

// ---- What pictures and layers have in common ------------------------------------------------------------------------

// "Not given" of the numbers a script asks for.
constexpr int32_t kUnset = static_cast<int32_t>(0xcccccccc);

// What a MOVE asks for until the next DRAW (+0xbc8, 0x30 bytes).
struct MoveRequest {
    float x = 0.0f, y = 0.0f;  // +0x00
    float frames = -1.0f;      // +0x18
    int16_t kind = -1;         // +0x1e: -1 = nothing asked
    float delay = -1.0f;       // +0x20
};
// Of slot 0 only: the movement that starts again and again, kept beside the other (+0xbd0..+0xbf0).
struct LoopRequest {
    float x = 0.0f, y = 0.0f;  // +0xbd0
    int8_t pause = 0;          // +0xbed
    int16_t kind = -1;         // +0xbee
    int16_t frames = -1;       // +0xbf0
};
struct ShakeRequest {
    int16_t frames = -1;  // -1 = nothing asked
    int16_t count = 0;
    float x = 0.0f, y = 0.0f;
    int16_t uncut = 0;
    float motor = 0.0f;
    int16_t wave = 0, delay = 0;
};
// MCSHAKE's block; kind 7 is one, kind 1 a move that starts again and again.
struct EndlessRequest {
    int8_t kind = -1;
    int16_t frames = 0, count = 0;
    float x = 0.0f, y = 0.0f;
    int16_t pause = 0;
    float motor = 0.0f;
    int16_t wave = 0;
};
struct CustomRequest {
    int32_t id = -1;  // +0xd20
    std::shared_ptr<const CustomMove> move;  // +0xcf8
    int32_t data = 0;                        // +0xd18
    std::array<int32_t, 3> more{};           // see CustomMoveState
    bool waited = false, flag6 = false, flag7 = false;  // +0xd24, +0xd26, +0xd27
    std::string text;                        // +0xd28
};
// SCALE's block.
struct ZoomRequest {
    int16_t frames = 0;
    float x = -1.0f, y = -1.0f;          // -1 = nothing asked
    float fromX = -1.0f, fromY = -1.0f;  // -1 = from what it is
    float centreX = 0.0f, centreY = 0.0f;
    float fromCentreX = 0.0f, fromCentreY = 0.0f;
    int delay = 0;
    int16_t keep = 0, easing = 0;
    int16_t centreMode = -1;             // -1 = as it is
};

// What pictures and layers have in common (class cImageLayerBase): everything that moves them. +0x30 to +0xd37 of both.
class ImageLayer : public ObjectLink {
public:
    explicit ImageLayer(Services& services);  // Kanon.exe 0x140139810
    ~ImageLayer() override = default;

    ImageWorld& world() const { return world_; }
    Services& services() const { return world_.services; }

    // Slot 7: something moves its position along (it is drawn with smooth edges then).
    // Kanon.exe 0x140147f70 (layers), 0x1400244c0 (pictures).
    virtual bool gliding() const = 0;

    std::array<Place, 5> place;       // +0x30: the position's parts; MOVE moves the first four
    SplinePath path;                  // +0x5d0
    std::array<Turn, 3> turn;         // +0x620: about the x, y and z axis
    Zoom scale;                       // +0x728
    std::array<Shake, 2> shake;       // +0x7b8
    ShakeList shakeList;              // +0x8c8
    Fader<int> alpha2;                // +0xa18: a second alpha, for custom moves; a picture's reset makes it 255
    std::array<Move, 4> move;         // +0xad8
    CustomMoveState custom;           // +0xcb8
    // What KOUSAI_TOSHI.exe's custom moves 1008 to 1010 add to the shakes (+0xa78: two places like the position's parts, of
    // which only the first is ever written).
    float customShakeX = 0.0f, customShakeY = 0.0f;
    CustomMoveState custom2;          // KOUSAI_TOSHI.exe has a second one, +80; both run in every frame, this one behind

    std::array<MoveRequest, 4> askedMove;  // +0xbc8
    LoopRequest askedLoop;
    CustomRequest askedCustom;             // +0xcf8
    CustomRequest askedCustom2;            // for custom2

    CustomMoveState& customAt(int slot) { return slot == 1 ? custom2 : custom; }
    CustomRequest& askedCustomAt(int slot) { return slot == 1 ? askedCustom2 : askedCustom; }
    // One of them runs.
    bool hasCustom() const { return custom.move || custom2.move; }

    // Takes a custom move; none: ends the one there is. Kanon.exe 0x140139db0, CARTAGRA.exe 0x140195420.
    void setCustom(int id, std::shared_ptr<const CustomMove> custom, int data, std::string text, bool waited, bool flag7, bool flag6,
                   int slot = 0, std::array<int32_t, 3> more = {});
    // Ends one, or both. Kanon.exe 0x140139520.
    void endCustom(int slot);
    void endCustom() { endCustom(0), endCustom(1); }
    // What was asked for is forgotten.
    void forgetAskedCustom();
    // What another one was asked for, but for its flags and what it has running.
    void copyAskedCustom(const ImageLayer& other);
    // One frame of it: over when it says so.
    void stepCustom();

    // STOP 1: the shakes swing out. Kanon.exe 0x1401392a0, CARTAGRA.exe 0x140194760, LUNARiA.exe 0x140133b70, AIR.exe
    // 0x140138a90.
    void letShakesDie();
    // STOP, any other number: both are off; pictures have Image::stopShakes(). Kanon.exe 0x1401545a0 twice.
    void resetShakes() { shake[0].reset(), shake[1].reset(); }
    // One of the shakes is one WAIT waits for. Kanon.exe 0x140138de0 (asks for a picture first), 0x140147fb0 (doesn't).
    bool shakesWaited() const { return shake[0].waited() || shake[1].waited(); }
    bool shaking() const { return shake[0].state != Shake::Off || shake[1].state != Shake::Off; }  // 0x140138f40
    // What the two add, in the exe's order.
    float shakeX() const { return ((shake[1].x + customShakeX) + shake[0].x) + 0.0f; }
    float shakeY() const { return ((shake[1].y + customShakeY) + shake[0].y) + 0.0f; }

    // Nothing is asked of slot 0's move, as ImageRules::moveKindsFromOne has it.
    int16_t noMove() const { return world_.rules.moveKindsFromOne ? 0 : -1; }
    bool moveAsked(int16_t kind) const { return world_.rules.moveKindsFromOne ? kind != 0 : kind >= 0; }

protected:
    // What the applies of layers and pictures have in common.
    void takeScale(ZoomRequest& asked);
    static void takeShake(ShakeRequest& asked, Shake& live);
    static void resetTurn(Turn& turn);  // the easing and the centre drawn now stay (exe)
    static void resetScale(Zoom& scale);
    // SHAKELIST: the list with this number, its places in screen pixels.
    std::vector<ShakeList::Key> shakeKeys(int id) const;

    ImageWorld& world_;
};

// ---- The scene's layers ---------------------------------------------------------------------------------------------

// The clip a layer gives its pictures, or a picture has of its own (+0xeee..+0xf18 of a picture).
struct ImageClip {
    int kind = -1;  // -1 none, 0 a rectangle, 11 corners, others Canvas::clipShape
    int16_t x = 0, y = 0, w = 0, h = 0;
};

// One of the 32 layers of the scene (class cLayer, 0x1250 bytes). The pictures of a layer move, turn, grow, shake and fade
// with it, and are cut to it. The script asks for changes (`asked`), which DRAW and WIPE take over all at once (apply()).
class Layer : public ImageLayer {
public:
    explicit Layer(Services& services);  // Kanon.exe 0x14013e070, CARTAGRA.exe 0x14019a0d0

    // ---- its state
    float width = 0.0f, height = 0.0f;                     // +0xd40
    float baseX = 0.0f, baseY = 0.0f, baseZ = 0.0f;        // +0xd48: BASE; turns and scaling count from there
    float offsetX = 0.0f, offsetY = 0.0f;                  // +0xd54: added to the position
    // +0xd5c: what a reset goes back to. The constructor says the screen's middle; the screen makes its layers' 0, 0 (Kanon.exe
    // 0x140354110). A scissor is moved by x() - homeX, so another value than 0 shifts it.
    float homeX = 0.0f, homeY = 0.0f, homeW = 0.0f, homeH = 0.0f;
    bool visible = true;                                   // +0xd74: DISP
    uint8_t sepia = 0;                                     // +0xd75: SEPIA of all its pictures, 0 = their own
    float wait = 0.0f;                                     // +0xd78: frames before anything moves
    std::array<Arc, 2> arc;                                // +0xdb0
    std::array<int16_t, 4> scissor{};                      // +0xe40
    int clipShape = 0;                                     // +0xef8: instead of the scissor
    LayerWave wave;                                        // +0xe48: MCFADE
    Fader<int> alpha;                                      // +0xf30: 255
    bool followsSkipping = true;                           // +0xfc1
    bool baseFollows = false;                              // +0xfc2: the base point is the first part of the position
    bool hiddenWithCg = false;                             // +0xfc3: ImageWorld::lookingAtCg hides it
    int fill = 0;                                          // +0xfc4: a plain colour in front of its pictures (a list of COLORBG)
    bool negative = false;                                 // +0x10bb
    int16_t saturation = 0x80, contrast = 0x80;            // +0x10ce, +0x10d2
    float delay = 0.0f;                                    // +0x10e0: DELAY
    int order = -1;                                        // +0x10e4: LAYERPRIORITY; -1 = the pictures' own order
    int16_t spinFrames = 0;                                // +0x10e8: MCROT, frames for one turn
    double spinStart = 0.0;                                // +0x10f0
    RectMove rectMove;                                     // +0x1110

    // What is drawn now.
    int scaleMode = 0;                                     // +0xd98
    float scaleX = 1.0f, scaleY = 1.0f;                    // +0xd9c
    float scaleCentreX = 0.0f, scaleCentreY = 0.0f;        // +0xda4
    std::array<float, 12> corners{};                       // +0xf00: of the clip region, x, y, z of TL, TR, BL, BR
    bool cornersUsed = false;                              // +0x10fc
    float clipX = 0.0f, clipY = 0.0f, clipW = 0.0f, clipH = 0.0f;  // +0x1100

    // ---- what the next DRAW takes over (+0xbc8, +0xdf8, +0xe54, +0xfc8..)
    struct Asked {
        bool init = false;                                 // +0xfc8
        int x = kUnset, y = kUnset;                        // +0xfcc
        int baseX = kUnset, baseY = kUnset, baseZ = kUnset;  // +0xfd4
        int width = kUnset, height = kUnset;               // +0xfe0
        int16_t alphaNow = -1;                             // +0xfe8
        int16_t alpha = -1, alphaFrames = 0, alphaDelay = 0;  // +0xfea
        int8_t alphaWays = 0, alphaKeep = 0, alphaEasing = 0;  // +0xff0: ways there and back
        ZoomRequest zoom;                                  // +0xff4, +0x1036
        std::array<int, 3> turn{kUnset, kUnset, kUnset};   // +0x1018
        std::array<int, 3> turnFrames{};                   // +0x1024
        int fill = -1;                                     // +0x1030
        int16_t loopPause = 0;                             // +0x1034: of a move of kind 20
        std::array<int, 4> scissor{kUnset, kUnset, kUnset, kUnset};  // +0x1040
        std::array<ShakeRequest, 2> shake;                 // +0x1050
        std::array<EndlessRequest, 2> endless;             // +0x1080
        std::array<Arc, 2> arc;                            // +0xdf8: frames -1 = nothing asked
        struct {                                           // +0xe54
            int16_t state = -1;                            // -1 = nothing asked, else the state it starts with
            int16_t frames = 0, from = 0, to = 0, pause = 0;  // 0 frames: it ends
            bool runsWhileHeld = false;
        } wave;
        uint8_t stop = 0;                                  // +0x10b8
        int8_t visible = -1;                               // +0x10b9
        int8_t negative = -1;                              // +0x10ba
        int16_t sepia = -1;                                // +0x10bc
        int shakeList = kUnset, shakeListMotor = 0;        // +0x10c0
        int shakeListAgain = kUnset;                       // +0x10c8: -1 = stop it
        int16_t saturation = -1, contrast = -1;            // +0x10cc, +0x10d0
        std::array<int16_t, 4> scissor2{-1, -1, -1, -1};   // +0x10d4
        int16_t delay = 0;                                 // +0x10dc
        int spinFrames = -1;                               // +0x10f8
        struct {                                           // +0x1170
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
            float frames = 0.0f;                           // +0x1188
            // +0x118e, +0x11be: the kinds of the two moves, by ImageRules::moveKindsFromOne. clearAsked() makes both 0, which
            // is a move in Kanon.exe: the first apply() after it puts the scissor to nothing (exe slip).
            int16_t kind = 0, sizeKind = 0;
            float delay = 0.0f;                            // +0x1190: read by nobody
        } rectMove;
        struct Quake {                                     // +0x11d0
            int type = -1, frames = 0;
            float size = 0.0f;
            int direction = 0, runs = 0, fadeRuns = 0;
            int motor = 0;
        };
        std::array<Quake, 2> quake;
        int swing = -1;                                    // +0x1208: SCALECOSSIN
        int swingX = 0, swingY = 0;                        // +0x1210
        float swingFrom = 0.0f, swingTo = 0.0f;            // +0x1218
        int swingSine = 0, swingLimit = -1;                // +0x1220
        struct Pend {                                      // +0x1228
            int frames = -1, count = 0;
            float amount = 0.0f;
            bool keep = false;
        };
        std::array<Pend, 3> pend;
    } asked;

    // Puts everything back; what is asked for stays. Kanon.exe 0x140140870, CARTAGRA.exe 0x14019cbe0.
    void reset();
    void clearAsked();         // Kanon.exe 0x140140e30
    bool anythingAsked() const;  // Kanon.exe 0x1401410f0, CARTAGRA.exe 0x14019d5a0
    void apply();              // Kanon.exe 0x1401413b0, CARTAGRA.exe 0x14019d860
    // Shows and does what the other one does now. Kanon.exe 0x140142bd0.
    void copyFrom(const Layer& other);

    // Once a frame. Kanon.exe 0x14013e300, CARTAGRA.exe 0x14019a350.
    void update();
    // update(), then the region its pictures are cut to. Kanon.exe 0x14013eef0, CARTAGRA.exe 0x14019af70.
    void prepare();
    // Gives a picture its clip region; returns the alpha the picture is to be drawn with.
    // Kanon.exe 0x14013fb00, CARTAGRA.exe 0x14019be10.
    int giveTo(Image& image);

    // Where it is now. withShakes counts only with ImageRules::layerShakesLast; else they are always in it.
    // Kanon.exe 0x140140300, 0x1401405c0, CARTAGRA.exe 0x14019c650, 0x14019c920.
    float x(bool withShakes = true) const;
    float y(bool withShakes = true) const;
    int alphaNow() const;  // the wave's or its own
    // Its plain colour, over its region but not beyond the screen. Kanon.exe 0x1401400e0, CARTAGRA.exe 0x14019c430.
    void drawFill();
    // WAIT waits for it. Kanon.exe 0x140142a40, CARTAGRA.exe 0x14019ef20.
    bool moving() const;
    bool gliding() const override;  // Kanon.exe 0x140147f70, CARTAGRA.exe 0x1401a47e0

    // ---- what the commands call
    // Ends the position's move where it was going to. Kanon.exe 0x140143da0, CARTAGRA.exe 0x1401a0970.
    void finishMove();
    // kind: MotionRules::MoveKinds. Kanon.exe 0x140143cc0, CARTAGRA.exe 0x1401a0840.
    void setMove(int kind, float toX, float toY, int frames, int startDelay);
    void setLoopMove(int frames, float toX, float toY, int pause);           // Kanon.exe 0x140143e50
    // ARC, now. frames 0: puts it off, or moves the position by the arc's way. mode: 1 and 3 not cut by
    // skipping, 2 for ever, others neither. Kanon.exe 0x140144790.
    void setArc(int frames, int from, int to, float radiusX, float radiusY, int slot, int mode);
    void askArc(int frames, int from, int to, float radiusX, float radiusY, int slot, int mode);  // Kanon.exe 0x1401449c0
    void askEndlessArc(int frames, int from, int to, float radiusX, float radiusY, int slot);     // Kanon.exe 0x140144aa0
    // A plain colour from the list of COLORBG; the layer takes its size. Kanon.exe 0x140144b40.
    void askFill(int id);
    void askSize(int w, int h) { asked.width = w, asked.height = h; }  // Kanon.exe 0x140144c20
    void setWave(int frames, int from, int to, int pause, bool runsWhileHeld);  // Kanon.exe 0x140144c30
    // Kanon.exe 0x140144ca0; mode kUnset = as it is.
    void askZoom(int frames, float sx, float sy, int keep, int cx, int cy, int startDelay, int easing, int mode);
    // For one of the shakes, or with a size of 0 for both. Kanon.exe 0x140144da0; motor is cut to a whole number.
    void askQuake(int type, int frames, float size, int direction, int runs, int fadeRuns, float motor, unsigned slot);
    void askSwing(int framesX, int framesY, float from, float to, int sine);     // Kanon.exe 0x140144e90
    void askPend(unsigned axis, int frames, int count, float amount, bool keep);  // Kanon.exe 0x140144ed0
    void askSaturation(float level);  // 1 = as it is; Kanon.exe 0x140144f10
    void askContrast(float level);    // 0 = as it is; Kanon.exe 0x140144f50

private:
    // With ImageRules::early (layer_early.cpp).
    void applyEarly();
    void updateEarly();
    void prepareEarly();
    int giveToEarly(Image& image);
    bool movingEarly() const;

    double lastUpdate_ = 0.0;  // +0xd80: FrameClock::now()
};

}  // namespace nyan::luca
