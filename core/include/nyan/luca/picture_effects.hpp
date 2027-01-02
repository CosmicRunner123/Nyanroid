#pragma once

// What the engine does with whole pictures beside drawing them: mask pictures and the renders they are merged into, wipes with
// a rule picture, wipes in strips, and the transition of the scene (render.md 8.2 to 8.5, screen.md 15.10, 15.11).

#include <array>
#include <cstdint>
#include <functional>
#include <memory>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/services.hpp"

namespace nyan::luca {

// What the exes do differently here. The defaults are Kanon.exe's.
struct EffectRules {
    // ---- mask pictures
    // How the place of a masked picture is worked out: Kanon.exe 0x140120d90, AIR.exe 0x1401202c0, CARTAGRA.exe 0x14017bfc0.
    // LUNARiA.exe 0x14011c2f0 is as AIR.exe.
    enum class MaskPlaces : uint8_t { Kanon, Air, Cartagra };
    MaskPlaces maskPlaces = MaskPlaces::Kanon;
    // While a picture is merged for its mask, the shakes of both are switched off: never, always (LUNARiA.exe 0x14011b210,
    // AIR.exe 0x14011f050) or only under a mask larger than the screen (CARTAGRA.exe 0x14017ace0).
    enum class MergedShakes : uint8_t { Stay, Off, OffWhenBig };
    MergedShakes mergedShakes = MergedShakes::Stay;
    // A mask larger than the screen, or one of kind 3, leaves the picture in its place; and the render keeps its source
    // corner as well (CARTAGRA.exe 0x14017ace0).
    bool bigMasks = false;
    // The group of the script's tasks that may stand in for a mask picture (0 = none do): a task of the script's list that is
    // shown, of this kind (Kanon.exe has none; LUNARiA.exe +0xdf8 == 8, AIR.exe the same, CARTAGRA.exe +0xd70 == 7) and
    // with the mask's number (+0xdfc, +0xd74). The last one that fits is taken.
    int maskTaskKind = 0;
    // A merged picture is drawn under its mask with the neutral amounts (KOUSAI_TOSHI.exe 0x14015a880 writes 0x00, 0x80, 0x80 over
    // them).
    bool mergedIsPlain = false;
    // Extra parts are only merged scaled when they lie on the screen (CARTAGRA.exe 0x14017cac0).
    bool partsMustFit = false;
    // The window's own mask for its faces: how many columns are wholly open (180; LUNARiA.exe 0x14034eab0: 300), and whether
    // the edge follows a sine (CARTAGRA.exe 0x1403bc1a0) or a parabola (Kanon.exe 0x1403505e0, AIR.exe 0x14034fb80).
    int faceMaskOpen = 180;
    bool faceMaskIsSine = false;
    int faceMaskShare = 5;           // the mask is so many times narrower than the screen
    bool faceMaskIsLong = false;     // it fades over 120 columns, not 60

    // ---- wipes
    // Three of the soft edges start at the picture's source corner (CARTAGRA.exe 0x14016ee10, 0x14016f0c0, 0x14016f3d0).
    bool softEdgesFromSource = false;
    // The nested frames fade by a sine (CARTAGRA.exe 0x140171120, 0x140171960) and not by a parabola.
    bool framesAreSine = false;
    // The strips from the right are narrower and start further apart (AIR.exe 0x140114c00).
    bool narrowRightStrips = false;

    // ---- the transition
    // Kind 18 sets how soft the rule picture's edge is (CARTAGRA.exe 0x14024ff80, LUNARiA.exe 0x1401e8770, AIR.exe
    // 0x1401f0eb0). Kanon.exe leaves it at a half.
    bool setsMaskWidth = false;
    // Kind 20 without a length jumps into the page turn of kind 29, behind its question for the length (Kanon.exe
    // 0x1401eb260 case 0x14, LUNARiA.exe 0x1401e8770, AIR.exe 0x1401f0eb0). CARTAGRA.exe 0x14024ff80 draws nothing then.
    bool wavesWithoutLengthTurnPage = false;
    // Kind 44: the old screen goes in nine slats, all at once, each towards its lower edge (AIR.exe 0x1401f0eb0).
    bool slats = false;
    // Kinds 40 and 41 without a length draw nothing, and go on where the old picture takes part in the scene (KOUSAI_TOSHI.exe 0x140225ac0;
    // CARTAGRA.exe 0x14024ff80 doesn't know them there).
    bool mosaicFadesApart = false;
    // The oldest engine, LITBUS_WIN32.exe 0x4b34d0, 0x4b3a70 and 0x454c70 to 0x457e50. It counts in whole numbers: frames, widths of
    // strips, what is left of the old picture. Strips are 30 pixels wide and 34 high and soft edges 128 unless the script says so, and
    // a parameter below 0 makes an edge hard. A rule picture is never a sheet. The waves run at one speed. Kind 27 has three
    // echoes of whatever is captured, kind 31 its own numbers. The kinds are given by our numbers (Screen::startDraw).
    bool early = false;
};
EffectRules effectRulesFor(LucaGame game);

// What an effect needs to know of the picture it draws. Image (image.hpp) and RenderPicture fill one in, for one draw.
// Offsets of Kanon.exe's image class.
struct EffectPicture {
    // +0xec8, prepared (0x1401138d0): texture, the picture's own colours with their alpha, amounts, tone, clip, mode, linear.
    DrawParams params;
    float x = 0.0f, y = 0.0f;            // where it is drawn (0x140110af0, 0x140111320)
    float width = 0.0f, height = 0.0f;   // +0xe78, +0xe84
    float sourceX = 0.0f, sourceY = 0.0f, sourceWidth = 0.0f, sourceHeight = 0.0f;  // +0xe88..+0xe94
    int canvasWidth = 0, canvasHeight = 0;  // 0x1401107f0, 0x1401108c0
    bool loaded = true;                  // +0xf66
    int16_t steps = 0;                   // +0x1188
    // Single parts of the place, which some effects take instead of the whole: the first position (value(+0x30),
    // value(+0xc0)), the sum of the first four, and the place without shakes (0x140111b60, 0x140111be0).
    float firstX = 0.0f, firstY = 0.0f;
    float movesX = 0.0f, movesY = 0.0f;
    float stillX = 0.0f, stillY = 0.0f;

    // Only masks look at these.
    bool scaling = false;                // +0x74c, +0x778, +0x7a0 are not all 0: SCALE runs
    float scaleX = 1.0f, scaleY = 1.0f;  // +0x128c, +0x1290
    bool shakesOff = false;              // +0x1285
    std::array<float, 2> shakeX{}, shakeY{};  // +0x7b8, +0x840 (with what the exe adds in front)
    bool inLayer = false;                // +0xd50 and +0xeaa are not 0
    float layerShakeX = 0.0f;
};

// Is any of it in its clip, or without one on the screen? Kanon.exe 0x1401070e0.
bool onScreen(const Canvas& canvas, const EffectPicture& picture);

// Which mask a picture has (+0x1608..+0x1612).
enum class MaskKind : int16_t {
    None = 0,
    Item = 1,   // one of an array: MASK, a picture of the group of masks
    Below = 2,  // it lies on the screen at its own place, the picture moves under it: the message window's faces
    Fixed = 3,  // it is fixed to the picture; only CARTAGRA.exe has users
};

// How a picture was merged into a render for its mask.
struct MergedPicture {
    RenderPicture* render = nullptr;  // nullptr: not merged, the picture itself is drawn. What follows is its `merge` then
    int x = 0, y = 0;                 // +0x1f58, +0x1f5c
    int sourceX = 0, sourceY = 0;     // CARTAGRA.exe +0x2280, +0x2284
};

// By what PictureEffects::mergeForMask() knows a merged picture again, beside what the two EffectPictures say.
struct MergeOf {
    int picture = 0, mask = 0;  // their numbers (+0xd48; -1 = a render); 0 = never the same
    bool steady = true;         // no row of pictures (+0x12a0 below 2) and no movie
    uint64_t tone = 0;          // which tone table it has (+0xf08, else +0xf00)
    int language = 0;           // the language in use (Kanon.exe 0x140514d64)
    bool versions = false;      // it has pictures for the languages (+0xf64)
    bool maskIsTask = false;    // CARTAGRA.exe +0x17c6, LUNARiA.exe +0x185e, AIR.exe +0x1846
    uint64_t maskStamp = 0;     // the render's stamp() when a task's render is the mask
};

class PictureEffects {
public:
    PictureEffects(Services& services, EffectRules rules);
    ~PictureEffects();
    PictureEffects(const PictureEffects&) = delete;
    PictureEffects& operator=(const PictureEffects&) = delete;

    const EffectRules& rules() const { return rules_; }

    // ---- the ten renders pictures are merged into (Kanon.exe 0x1414f0990, CARTAGRA.exe 0x14166cbf0)

    // The next one that is free in this frame, or nullptr: the picture is drawn as it is then. `passTaken` = false: also one that
    // was taken again in this frame (RenderPicture::Merged::again), as some of the exe's users have it.
    RenderPicture* nextRender(bool passTaken = true);
    // The next one was drawn into by somebody who does not take it: nothing in it can be taken again (Kanon.exe 0x140074440).
    void forgetNextRender();
    // All are free again: after the frame's passes were made (Kanon.exe 0x1402719a0). Renders that have not been used for
    // ten seconds and hold nothing that could be taken again give their memory back (fitted: the exe keeps them all).
    void endFrame();

    // ---- mask pictures

    // How the picture has to draw itself into the render: with alpha 255 for all colours, kModeCopy, no clip (its triangles
    // neither; tone and second colour stay) and no layer's shading (+0xf6a).
    struct MergeDraw {
        // Its first position is now (its own aim - left, its own aim - top) and stands still.
        bool moved = false;
        float left = 0.0f, top = 0.0f;
        bool shakesOff = false;  // its own and the mask's (+0x1285)
    };
    // Before the frame's passes (slot 3 of the image class; Kanon.exe 0x14011fd80, CARTAGRA.exe 0x14017ace0): draws
    // the picture into a render, for a mask of any kind but Fixed. `picture` and `mask` as they are now. `draw` returns where the
    // picture stood while it was drawn (0x140110af0, 0x140111320). False: no render is free, the picture shows unmerged.
    // A render that still has the same picture for the same mask is taken again without drawing. What is not compared
    // (saturation, contrast, the part that is shown, a turn, a flip, new values in the same tone table) is then seen only when
    // something that is compared changes.
    bool mergeForMask(MergedPicture& out, const EffectPicture& picture, const EffectPicture& mask, MaskKind kind,
                      const std::function<std::array<float, 2>(const MergeDraw&)>& draw, const MergeOf& of = {});
    // Draws a picture under its mask. `colors` as top left, top right, bottom left, bottom right, with the alpha it is to
    // have. Kanon.exe 0x140120d90, LUNARiA.exe 0x14011c2f0, AIR.exe 0x1401202c0, CARTAGRA.exe 0x14017bfc0.
    void drawMasked(const EffectPicture& picture, const std::array<uint32_t, 4>& colors, const EffectPicture& mask, MaskKind kind,
                    const MergedPicture& merged);

    // A picture with extra parts that is half transparent: all of them are drawn into a render, which is then drawn with the
    // alpha. Kanon.exe 0x1401214e0, CARTAGRA.exe 0x14017cac0, LUNARiA.exe 0x14011cc80, AIR.exe 0x140120c60.
    struct PartsPlace {
        int x = 0, y = 0, width = 0, height = 0;  // the part of the picture that is on the screen
        bool scaleLater = false;  // its scale is left out while it is drawn into the render (+0x1284) and done to the render (+0xf60)
        int mode = kModeNormal;   // the picture's; the render is drawn with it
    };
    // shownScaleX, shownScaleY: +0x768, +0x76c.
    PartsPlace partsPlace(const EffectPicture& picture, float shownScaleX, float shownScaleY) const;
    // Draws them with `draw(place)` (alpha 255, kModeCopy, no clip; tone and second colour stay). The render is placed and cut to the part on
    // the screen unless `cornersMoved` says that the draw moved the picture's corners (+0xf62). nullptr: none is free.
    RenderPicture* mergeParts(const PartsPlace& place, const std::function<void(const PartsPlace&)>& draw, const std::function<bool()>& cornersMoved);

    // The message window's mask for faces: `into` is resized to a fifth of the window's width. Kanon.exe 0x1403505e0,
    // CARTAGRA.exe 0x1403bc1a0.
    void drawFaceMask(RenderPicture& into, int windowWidth, int windowHeight);

    // ---- wipes with a rule picture

    // The picture goes away as `amount` goes from 255 to 0. A rule smaller than two pictures by two is one soft rule, drawn
    // with `mode` (kModeMask1 to kModeMaskRev1 + 2); a larger one is a sheet of cells, one step each. `merged`: the render the
    // picture was merged into, or nullptr. Kanon.exe 0x140118480, CARTAGRA.exe 0x140172f00. (The
    // latter has it as a picture's own appearing kind 14, too, but nothing ever gives a picture the rule for it, +0x1830.)
    void ruleWipe(const EffectPicture& picture, const EffectPicture& rule, float amount, int mode, const RenderPicture* merged = nullptr);
    // Makes one soft mask of a sheet's cells: nullptr when it is no sheet, when amount is 255 or no render is free.
    // Kanon.exe 0x140118dc0, CARTAGRA.exe 0x140173830.
    RenderPicture* sheetMask(const EffectPicture& picture, const EffectPicture& rule, float amount);
    // Draws a picture through that mask. Kanon.exe 0x1401192c0, CARTAGRA.exe 0x140173cb0.
    void drawThrough(const EffectPicture& picture, const EffectPicture& mask);
    // How many cells of a sheet fade at the same time (Kanon.exe [0x141642770]; 0 = one hard step after another).
    int sheetOverlap = 0x50;

    // ---- wipes in strips. `time` goes from `length` to 0 for a picture that goes away. EffectPicture::steps = the size of a
    //      strip or of the soft edge. Kanon.exe's addresses; the others' are in render.md 8.5.

    // Strips of columns: from the left (0x1401156c0), from the right (0x1401159c0); `otherSide`: each grows from its other
    // edge. From the middle outwards (0x140115cd0).
    void columnsFromLeft(const EffectPicture& picture, float time, int length, bool otherSide);
    void columnsFromRight(const EffectPicture& picture, float time, int length, bool otherSide);
    void columnsFromMiddle(const EffectPicture& picture, float time, int length);
    // Of rows: 0x1401160b0, 0x1401163f0.
    void rowsFromTop(const EffectPicture& picture, float time, int length, bool otherSide);
    void rowsFromBottom(const EffectPicture& picture, float time, int length, bool otherSide);
    // A soft edge: 0x1401144f0, 0x140114770, 0x140114a40, 0x140114cc0; from top and bottom at once 0x140114f90.
    void softFromLeft(const EffectPicture& picture, float time, int length);
    void softFromRight(const EffectPicture& picture, float time, int length);
    void softFromTop(const EffectPicture& picture, float time, int length);
    void softFromBottom(const EffectPicture& picture, float time, int length);
    void softFromBothEnds(const EffectPicture& picture, float time, int length);
    // The pictures' own appearing kind 5: a soft edge from the top that starts at once (0x140115450, CARTAGRA.exe 0x14016fe90).
    void softAppear(const EffectPicture& picture, float time, int length);
    // All strips at once, each growing from its left, right, upper or lower edge (parts of the transition, 0x1401eb260).
    void allColumns(const EffectPicture& picture, float time, int length, bool fromRight);
    void allRows(const EffectPicture& picture, float time, int length, bool fromBottom);
    // Lines in a random order, always the same: 0x140117760, 0x1401179d0.
    void randomRows(const EffectPicture& picture, float time, int length);
    void randomColumns(const EffectPicture& picture, float time, int length);
    // Nested frames, from the edge inwards (0x140116730) and from the middle outwards (0x140116f30).
    void framesFromEdge(const EffectPicture& picture, float time, int length);
    void framesFromMiddle(const EffectPicture& picture, float time, int length);
    // The diagonal wipe, here with the time that has passed (0x140117c40).
    void diagonal(const EffectPicture& picture, float passed, int length);

    // ---- the common parts

    // One rectangle of the picture, at its own size. Kanon.exe 0x140119780.
    void strip(const EffectPicture& picture, int alpha, float x, float y, float u, float v, int width, int height);
    // The picture as it is, whole. Kanon.exe 0x140114220, 0x140113cd0.
    void drawWhole(const EffectPicture& picture, int alpha = 255);

private:
    struct Pool;

    bool shown(const EffectPicture& picture, int length) const;
    bool ready(const EffectPicture& picture, int length) const;
    void softEdge(const EffectPicture& picture, float time, int length, bool rows, bool fromEnd, float size, bool half);
    void line(DrawParams& p, const EffectPicture& picture, uint32_t color, float x, float y, float w, float h, float u, float v, float sw, float sh);
    uint32_t frameColor(uint32_t color, int amount) const;
    struct MaskPlace;
    MaskPlace placeUnderMask(const EffectPicture& picture, const EffectPicture& mask, MaskKind kind, const MergedPicture& merged) const;
    void frames(const EffectPicture& picture, float time, int length, bool fromMiddle);

    Services& services_;
    EffectRules rules_;
    std::unique_ptr<Pool> pool_;
};

// ---- The transition -------------------------------------------------------------------------------------------------

// What the screen (class cScreen) knows of a running transition. Offsets of Kanon.exe's object.
struct TransitionState {
    bool running = false;           // +0x21fe38
    int kind = 0;                   // +0xdfc
    int param1 = -1, param2 = -1;   // +0xe00, +0xe04
    float passed = 0.0f;            // +0x21fe18: frames
    float length = 0.0f;            // +0x21fe1c
    float value = 0.0f;             // the fader's: 0 to 1
    // [0x140b9d6b0]: 0 = nothing, -1 and -2 = the old screen is a still picture, 2 = it is drawn again every frame.
    int oldSide = 0;
    bool oldMoves = false;          // +0x222d88
    int mosaicMode = 0;             // +0x222da0: kind 36
    int wavePhase = 0, waveState = 0;  // +0x222da4, +0x222da8: kinds 19, 20
    int ruleMode = kModeMask1;      // +0x221c38: WIPE's kind, 10 to 15
    bool hasRule = false;           // +0x21fe58 has a picture
    EffectPicture rule;             // it; its source is set here
    float scrollX = 0.0f, scrollY = 0.0f;  // of the old picture, or of its movement (+0x2229e8, +0x222a78, else +0x222d28, 2c)
};

// What the screen draws for it. All of them draw into the pass that is open.
struct TransitionScene {
    std::function<void()> oldList, newList;  // the pictures, 0x14013a590
    std::function<void()> tasks;             // every other task that is drawn into renders, 0x14015e820
    std::function<void()> everything;        // the same with the screen's own pictures in their place (0x14015e820 without exception)
    // The faces of the message window, when variable 26032 is set (0x1401d99f0); may be empty.
    std::function<void()> windowFaces;
};

// How the old screen gives way to the new one. The new one is always drawn first, then what this draws lies over it.
class Transition {
public:
    Transition(Services& services, PictureEffects& effects);
    ~Transition();
    Transition(const Transition&) = delete;
    Transition& operator=(const Transition&) = delete;

    // The old screen's picture (Kanon.exe 0x1410441f0). Its sepia is set by the screen.
    RenderPicture& capture() { return capture_; }
    // The screen's two renders for the kinds that need more than one picture (+0x222e50, +0x224de8).
    RenderPicture& first() { return first_; }
    RenderPicture& second() { return second_; }
    // When a transition starts: everything that is on the screen, over black (Kanon.exe 0x1401ee160, second half).
    void captureScreen(const TransitionScene& scene);
    // The new screen instead: kinds 19 and 20 in their second half, or from the start when the old screen is only black
    // (Kanon.exe 0x1401e8410, 0x1401e7340).
    void captureNew(const TransitionScene& scene);
    // Step 0 of every start, after captureScreen (0x1401e7340): kinds 27, 42 and 43 begin with a copy of the old screen.
    void begin(const TransitionState& state);

    // Once a time step, after the fader (slot 3, 0x1401e8410): the waves' phase, and the new screen for kinds 19, 20 and 29.
    // `step` = the frames that have passed ([0x14170b1e0]).
    void update(TransitionState& state, const TransitionScene& scene, double step);
    // Before the frame's own pass (slot 16, 0x1401e8930). `oldSideMoves`: the old pictures move, or a task or variable 26032
    // asks for it: the old screen is captured again unless a replay forbids it (`mayCapture`); state.oldSide and oldMoves are
    // changed then.
    void prepare(TransitionState& state, const TransitionScene& scene, bool oldSideMoves, bool mayCapture = true);

    // In the frame's pass (slot 18, 0x1401eb260). First, under everything: false = the new list is not drawn at all
    // this time. `shiftX`, `shiftY` are added to the whole screen's offset while it is drawn; `clear`: the canvas is cleared
    // before, whatever the screen shows.
    struct Under {
        bool newList = true;
        float shiftX = 0.0f, shiftY = 0.0f;
        bool clear = false;
        bool black = false;  // the waves: only black, 0 to the whole screen
    };
    Under under(const TransitionState& state) const;
    // Then over it. The screen's offset is 0 from here on.
    void drawOver(const TransitionState& state, const TransitionScene& scene);

    // Lets go of the memory of what it does not need between transitions.
    void rest();

private:
    int width() const { return services_.width; }
    int height() const { return services_.height; }
    struct Mosaic;
    float mosaicWidth(const TransitionState& state, const Mosaic& m) const;
    void shrink(RenderPicture& from, RenderPicture* into, float w, float h, bool smooth);
    void mosaics(const TransitionState& state, const TransitionScene& scene);
    void waves(const TransitionState& state);
    void echo(RenderPicture& picture, int step, int half);
    void earlyEchoes(const TransitionState& state, float left);
    void zoomBlur(RenderPicture& picture, float amount);
    void pageTurn(const TransitionState& state);
    EffectPicture placedRule(const TransitionState& state);
    void slats(const TransitionState& state);

    Services& services_;
    PictureEffects& effects_;
    RenderPicture capture_;                 // 0x1410441f0
    RenderPicture first_, second_;          // +0x222e50, +0x224de8
    RenderPicture* near_ = nullptr;         // +0x222d98: of the effects' renders, made anew for every frame
    RenderPicture* far_ = nullptr;          // +0x222d9c
    RenderPicture* sheet_ = nullptr;        // +0x226d80
    // The rule picture's source corner, and whether it was set since the transition began (placedRule).
    bool ruleSet_ = false;
    float ruleX_ = 0.0f, ruleY_ = 0.0f;
};

}  // namespace nyan::luca
