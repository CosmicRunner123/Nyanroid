#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "nyan/cs2/anm.hpp"
#include "nyan/cs2/message_text.hpp"

namespace nyan::cs2 {

// An image's parts' ANM scripts as they run (cs2.exe gives each image part with a `<part>.anm` its
// own ANM object, 0x650560): stepped by the scene player each frame.
struct StageAnm {
    std::vector<std::string> parts;                   // the parts they were made for
    std::vector<std::unique_ptr<AnmPlayer>> players;  // per part; null: the part has no script
    // Whether they run: sscript's load (0x096acd) plays an image's animation only while the config's
    // enable_sceneanm is on (native 1050), else stops it, and a stopped one keeps the part's frame.
    bool playing = true;
    const AnmPlayer* player(size_t part) const { return part < players.size() ? players[part].get() : nullptr; }
};

class EmotePlayer;
class EmoteInertia;
class ParticleEffect;

// Image layers, in back-to-front draw order. Mpl: E-mote character banks (`mpl <n> ...`).
enum class Layer : uint8_t { Bg, Cg, Eg, Fg, Fw, Mpl };
constexpr size_t kLayerCount = 6;
const char* toString(Layer layer);

// A moment to draw the stage at: a frame of the game, or with smooth motion a part of the way from it to
// the next. What the engine works out from its frame count is worked out for the time between as well.
// At part 0 everything is the engine's own, bit for bit; past it values are left unrounded, and what
// jumps from one frame to the next (a new picture, a loop's wrap, a hold's end) stays as at the frame.
// Not the engine's: the rules for part > 0 are fitted.
struct Moment {
    uint64_t frame = 0;
    float part = 0;  // 0 .. 1 towards the next frame
    Moment before(uint64_t frames) const { return {frame - frames, part}; }
    Moment whole() const { return {frame, 0}; }
};

// Linear interpolation of a value over a number of frames.
struct Tween {
    int32_t from = 0;
    int32_t to = 0;
    uint64_t start = 0;
    uint32_t frames = 0;
    // The curve, as mot.int's motion scripts compute it: 0 linear (motMove); 1 eases out,
    // sin(pi/2 t) (motAMove1); 2 eases in, 1 - cos(pi/2 t) (motAMove2); 3 eases in and out,
    // (1 - cos(pi t)) / 2 (motAMove3); 4 there and back, the motion engine's triangle wave peaking
    // halfway and ending at `from` again (motFade2).
    uint8_t ease = 0;

    int32_t value(uint64_t now) const;
    // The same at a moment: between frames not cut to a whole number. A change made at once, or in a
    // single frame, jumps as it does from frame to frame.
    float at(Moment m) const;
    // Whether it changes on the way from this frame to the next, jumps left out.
    bool moves(uint64_t now) const { return frames > 1 && from != to && now >= start && now < start + frames; }
    bool done(uint64_t now) const { return now >= start + frames; }
    static Tween constant(int32_t v) { return {v, v, 0, 0}; }
};

// A time-driven offset/scale/rotation animation (`arc`, `mcmove`, `mcarc`, `mcscalecos`, `mcrot`).
// Values are evaluated at render time from the frame counter.
struct Motion {
    enum class Kind : uint8_t { None, Move, Arc, ScaleCos, Rotate, Shake, Settle, Path, Pendulum, ScaleSaw, Fade, AddPos, AddScale, CFade, Disp, SwingScale };
    Kind kind = Kind::None;
    bool loop = false;     // mc*: repeats every `period` frames until stopped
    uint64_t start = 0;
    uint32_t period = 1;
    // Move: fromX, fromY, toX, toY.  Arc: angle0, angle1 (deg), radiusX, radiusY, radiusZ (a plane's depth).
    // ScaleCos: fromX%, fromY%, toX%, toY%.  Rotate: frames per turn about z, x, y (a[0], a[1],
    // a[2]; negative turns the other way, 0 not at all).
    // Shake: amplitudeX, amplitudeY, count (the wave's period 2 * frames / count), hold (a[3]: the
    // still frames after each sway of a six-parameter mcShake, else 0); `period` is frames + hold.
    // Settle: an animated change already applied to the target: starting scale factors x, y and
    // rotation offsets (deg; a[2] z, a[3] x, a[4] y), easing to none over the period along the
    // curve a[5] (Tween::ease: 0 linear, 1-3 motAScale1-3).
    // SwingScale (mcScaleCos / mcScaleSin): what it adds to the object's scale (1 = 100%): a[0], a[1] at one end of the
    // swing, a[2], a[3] at the other; a[4] the y cycle's frames (`period` is x's); a[5] = 1: mcScaleSin, which starts
    // halfway. (ScaleCos multiplies instead: only in saves made before it.)
    // Pendulum (motPend / mcPend): a[0] swing period in frames, a[1] z amplitude (deg); the angle is
    // sin(triangle(t) * pi/2) * amplitude. One-shot ones last `period` frames.
    // ScaleSaw (mcScale): fromX%, fromY%, toX%, toY%, from -> to over each cycle, then from again;
    // a[4], a[5] the x and y cycle lengths.
    // Fade (mcFade): from, to, hold; the opacity goes from -> to -> from over `period` frames, then
    // stays at `from` for `hold` more (newer mcFade; older ones have no hold).
    // AddPos / AddScale: a relative motion (move, amoveN / mscale, ascaleN) started while another
    // one of the object still runs. The engine runs all of an object's motions each frame and adds
    // their contributions (mot.int `addset`), so the two add up. a[0], a[1] the change in x and y
    // (pixels; scale with 1 for 100%), already counted in the object's own value: the motion adds
    // (curve - 1) x change, curve a[5] (Tween::ease), from minus the change to nothing.
    // CFade (mcCFade): the colour's bytes (blue, green, red, alpha: keys[0..3], each {from, to, 0})
    // go from -> to -> from over `period` frames, as mcFade's opacity does, without a hold.
    // Disp (mcDisp): keys[i][0] the phase lengths in frames, shown, hidden, shown, ... over `period`
    // (their sum) frames, again and again; it sets the display flag each frame.
    float a[6] = {0, 0, 0, 0, 0, 0};
    // Path: keyframes (frames to get there, x, y). a[0] = 1: positions (`spline`, the engine's
    // cubic spline from a[1], a[2]; `mcspline` round the keys), else offsets from the resting place
    // (`quake`, straight steps from 0,0). a[3] = 1: the spline sets the scale instead, in percent
    // (`spline_s`, motSpline_s: motSpline on the scale fields). a[3] = 2: an angle spline
    // (`spline_r`, motSpline_r), keys[i][1] the angle in degrees from where the object was on axis
    // a[4] (0 x, 1 y, 2 z), added; a[2] the one-shot's end, already in the object's own angle.
    // a[5] = 1: motSplinep (`m2splinep`), which a stop ends where it is instead of at its last key.
    std::vector<std::array<float, 3>> keys;

    bool active(uint64_t now) const { return kind != Kind::None && (loop || now < start + period); }
    // The engine motion's group (sscript passes it to native 535): 1 for mc* and m2* ones, 0 for the
    // classic ones. `marked`: the group is set. Both are saved (from save version 39), so a running
    // m2* one-shot is still group 1 after a load or a return from the backlog.
    uint8_t group = 0;
    bool marked = false;
    // 0..1 progress through the current cycle.
    float phase(uint64_t now) const { return phase(Moment{now}); }
    float phase(Moment m) const;
};

// The engine's default draw depth (base z) of an image slot or a plane (sscript.kcs); lower is
// further back.
float defaultDepth(Layer layer, int32_t index, int32_t mplFaceFrom = 10);
inline float defaultPlaneDepth(int32_t plane) { return 5000.0f + 1000.0f * static_cast<float>(plane); }

// The 2D camera (`cam`, Happiness 2), kept among the planes under this index so that it takes the
// plane subcommands. It is sscript's slot 79 (keyword 21 -> 0x0714d6 -> the image command
// 0x01b28f): its position, scale and rotation go to the camera task (kcTask2DCamera, task type
// 65; natives 84 / 101 / 344 -> messages 0x33 / 0x42 / 0x39, 0x0cc57a), and every plane vram.xml
// defines is drawn through it (0x08fbe7 -> native 1066, message 0x250), as are particles on no
// plane; E-mote banks and the window are not. The draw (cs2.exe 0x5825c0) takes each vertex v to
// C - P + (S (v - C)) R: C the screen's centre, P the camera's position, S its scale, R its
// rotation. Never drawn as a plane.
constexpr int32_t kCameraPlane = 9999;

// The engine's one random generator (cs2.exe 0x5aed60: the 1999 MT19937, see MersenneTwister),
// shared by every random pick. The exe seeds it at startup with the sum of the local time's fields,
// year down to milliseconds (0x7669e0); seedRandomFromClock does the same. A fixed seed set with
// fixRandomSeed replaces the clock's from then on (headless runs that must repeat). Fitted: the
// exe also reseeds it around its key-file and volume-key draws (0x5c47d0, 0x623650); left out.
void seedRandom(uint32_t seed);
void seedRandomFromClock();
void fixRandomSeed(uint32_t seed);
// A random whole number in [lo, hi] as the scripts' `rand` takes it (FE and scene command lines
// share the handler, 0x722440): lo + genrand % (hi - lo + 1), in unsigned arithmetic.
int32_t randomBetween(int32_t lo, int32_t hi);

// The day of the week of a date, 0 for Sunday (cs2.exe 0x6a7440).
int32_t weekday(int32_t year, int32_t month, int32_t day);

// Evaluated transform contributions of a set of motions at a given frame.
struct MotionState {
    float dx = 0, dy = 0;          // added offset
    float dz = 0;                  // added to a plane's position z (shake, arc)
    bool hasPos = false;           // Move overrides position
    float x = 0, y = 0;
    float scaleX = 1, scaleY = 1;  // multiplied
    float addScaleX = 0, addScaleY = 0;  // AddScale: added to the object's own scale (1 = 100%) first
    float rotation = 0;            // degrees, added
    float rotX = 0, rotY = 0;      // degrees of x/y tilt, added
    // mcscale sets the scale outright (percent / 100); negative: not set.
    float setScaleX = -1, setScaleY = -1;
    int32_t setAlpha = -1;  // mcfade sets the opacity outright (0..255); negative: not set
    float fineAlpha = -1;   // the same between two frames, not rounded
    // The opacity it leaves an object of its own opacity `own` with, 0 .. 255.
    float alpha(const Tween& own, Moment m) const {
        if (setAlpha >= 0) return m.part > 0 ? fineAlpha : static_cast<float>(setAlpha);
        return std::clamp(own.at(m), 0.0f, 255.0f);
    }
    int32_t setVisible = -1;  // mcdisp sets the display flag (0 / 1); negative: not set
    // mccfade sets the colour outright (0xAARRGGBB; its alpha also goes to setAlpha).
    bool hasColor = false;
    uint32_t color = 0xFFFFFFFF;
};
MotionState evaluate(const std::vector<Motion>& motions, Moment m);
inline MotionState evaluate(const std::vector<Motion>& motions, uint64_t now) { return evaluate(motions, Moment{now}); }
// Tween::ease's curves over progress p (0..1): 0 linear (motMove, motScale), 1 eases out (motAMove1,
// motAScale1), 2 eases in (motAMove2), 3 in and out (motAMove3).
float easeCurve(float p, int ease);
// What the running AddPos / AddScale motions (`kind`) add on `axis` (0 x, 1 y) at `now`.
float addedValue(const std::vector<Motion>& motions, Motion::Kind kind, int axis, uint64_t now);

// The engine's object rotation (D3DX RotationX * RotationY * RotationZ, row vectors, degrees) as
// drawn flat: the 2x2 that takes a local offset (x, y) to (x m00 + y m10, x m01 + y m11). Positive
// z turns clockwise on the y-down screen; a y tilt narrows by cos, 180 mirrors.
std::array<float, 4> rotation2x2(float degX, float degY, float degZ);
// The whole matrix, row by row (its first two rows' first two columns are rotation2x2's).
std::array<float, 9> rotation3x3(float degX, float degY, float degZ);
// What a vertex's z makes of its distance from the plane's position (grisaia.exe 0x52e8c0, cs2.exe
// 0x57ca10): 1000 / (1000 - z), nothing from 1000 on.
float planePerspective(float z);

// Which channel of a mask picture its number (StageImage::maskChannel, 1..4) reads, as 0-3 red, green,
// blue, alpha: the engine takes the pixel's byte number - 1 of B, G, R, A (cs2.exe 0x58e3c0).
constexpr uint8_t maskByteChannel(int number) { return number <= 1 ? 2 : number == 2 ? 1 : number == 3 ? 0 : 3; }

// Where an area of the scene's video memory shows on the screen, through one of its planes.
struct VramView {
    float dx = 0, dy = 0;  // the area's corner on the screen
    float alpha = 1;
    float a = 1, b = 0, c = 0, d = 1;  // the plane's turn and scale: x' = a x + c y, y' = b x + d y
};

// One image slot, e.g. `cg 0`. Everything is in virtual-screen pixels.
struct StageImage {
    std::string spec;                // name as written in the script (for saves/debugging)
    std::vector<std::string> parts;  // asset names (without .hg3), drawn in order
    bool solid = false;              // `$AARRGGBB` solid colour rectangle
    uint32_t solidColor = 0;
    int32_t solidWidth = 0, solidHeight = 0;

    Tween x, y;                 // anchor position (image BaseX/BaseY lands here)
    // Where the engine last settled the image (its sscript record's +124): the position, motions
    // included, from the last update in which nothing on it moved, as of this frame's first line
    // (ScenePlayer::settlePositions). `@` in a load's or `pos`'s coordinates counts from it. A new
    // or cleared slot starts at its default place; NaN (a loaded save): the position itself.
    float settledX = std::numeric_limits<float>::quiet_NaN(), settledY = std::numeric_limits<float>::quiet_NaN();
    // The engine motion group (1: m2* commands) of the last motion on the position, the opacity and
    // the scale tweens: skipping finishes group 0 at once (see ScenePlayer::setSkipping). Saved.
    uint8_t posGroup = 0, alphaGroup = 0, scaleGroup = 0;
    // `base <x> <y>`: the point of the image's canvas that lands on its position, in place of the
    // HG base point. INT32_MIN: the image's own base.
    int32_t baseX = INT32_MIN, baseY = INT32_MIN;
    Tween alpha = Tween::constant(255);
    bool visible = true;

    int32_t plane = 0;                // plane this image is drawn through
    // The slot's default plane from `cg 1 def 4` (record +268), until the slot is cleared.
    // INT32_MIN: vram.xml's.
    int32_t planeDef = INT32_MIN;
    // `\mr` `\mg` `\mb` `\ma` after the image's numbers (sscript's load, Amakano 0x01cfb6: object
    // field +760 = 1..4, native 728 -> kcImage +0x4c): the image is a mask on its plane, limiting
    // what the images under it show where it lies (StageRenderer::maskedSurface); it is not drawn
    // itself. 0: an ordinary image.
    uint8_t maskChannel = 0;
    // `\lr` `\ud` `\r90` `\r180` `\r270` after the image's numbers (sscript's load, Amakano
    // 0x01cd75: object +756 |= 1, 2, 0x10, 0x20, 0x30; then 0x095931 calls native 727 with 1 / 0 and
    // native 723 with the angle, cs2.exe 0x61fa50 / 0x6201f0): the image's pixels are mirrored or
    // turned about its base point (canvas, offsets, base and attribute points with them), mirrors
    // first. 0: as loaded.
    uint8_t turn = 0;
    // E-mote banks, `mpl <n> touch [on] [table]` (Nekopara's sscript 0x054482: object +936 = !on,
    // +940 = table, defaults 1 and 0, then native 965 hands them to the bank's model): whether the
    // character can be touched in touch mode, and which of the .inc #touch action tables answers.
    bool touchable = true;
    int32_t touchTable = 0;
    // `mode` (the engine's codes): 0 none, 1 mono, 2 sepia, 3 np (negative), kept in the slot's
    // record (+688). An image loads from its file with that mode's conversion (native 737). In every
    // sscript after Fruit's, `mode` on a loaded image also marks it (record bit 64), and the next
    // frame converts the pixels as they are (so conversions stack) or, for 0, loads the image again
    // from its file (Happiness 2 0x08aabd -> 737 / 0x0959c1). Fruit's applies it only at a load.
    uint8_t filter = 0;
    std::string filterApplied;        // the conversions on the shown pixels, in order ("3", "21")
    bool filterPending = false;       // record bit 64: a `mode` the next frame applies
    int16_t blurX = 0, blurY = 0;     // `blur <x> <y>`: blur radius in pixels (0: sharp)
    Tween scaleX = Tween::constant(100), scaleY = Tween::constant(100);  // percent, about the anchor
    // What the shown picture of an image slot (bg .. fw) got at its load. sscript's `scale` and
    // `blur` only write the slot's record (+212, +748 / +752: Fruit 0x01bd89 / 0x035862, Amakano 2
    // 0x044ec0, Cyanotype 0x045670), scale motions only once they settle (recordScaleX); the load, run by the frame's update for a slot its load command
    // marked (record bit 1: Fruit 0x015e59 -> 0x064d6f, Cyanotype 0x01c1fd -> 0x08a7df), resizes the
    // picture by the record's scale and then blurs it (Fruit 0x06e5d8: native 730 at 0x06edea, 726 at
    // 0x06efef), and the image is drawn at its own size (native 732's last argument 0: grisaia.exe
    // 0x5c3f30 / 0x5c0d10, Nekopara 0x7468c0 / 0x747570): scale motions (mscale, ascaleN, m2scale,
    // spline_s, mcscale...) move the engine object's scale, which that draw never reads. So a
    // `scale` or `blur` given while a picture shows waits for the next load; one given in the
    // frame of a load is the load's. Not
    // saved: a load from a save loads every slot again from its record (ScenePlayer::restore).
    // The record's scale (+212) as the engine keeps it: written by `scale` at once, and by the
    // per-frame update with a scale motion's result once nothing on the object moves (natives 311,
    // 296, then 302 given +212: Fruit 0x066456 / 0x066668, Cyanotype 0x08c654 / 0x08c866; Amakano
    // 1's amakanoPE.exe 0x543d30), as of this frame's first line (ScenePlayer::settlePositions); a motion
    // still running leaves it as it was. Scale motions themselves are not drawn on an image slot
    // (the draw takes no scale: above), only through a later load. NaN: the `scale` value itself
    // (a new slot, a loaded save).
    float recordScaleX = std::numeric_limits<float>::quiet_NaN(), recordScaleY = std::numeric_limits<float>::quiet_NaN();
    float loadScaleX = 1, loadScaleY = 1;
    int16_t loadBlurX = 0, loadBlurY = 0;
    int32_t loadCanvasW = 0, loadCanvasH = 0;  // the picture's canvas as it loaded (native 714)
    bool loadPending = false;                  // loaded this frame: the record still counts
    bool loadScaled = false;                   // an image slot (E-mote banks scale as they draw)
    std::vector<Motion> motions;
    // `delay <frames>`: motions and property changes given later start that much later (the
    // engine's per-object start offset, kept until `stop` or the slot is cleared).
    int32_t delay = 0;
    // `pri <depth>`: draw order (the engine's base z); lower is further back. NaN: the slot's default
    // (bg n: 10n, cg n: 60 + 30n, fg n: 70 + 30n, eg n: 80 + 30n, fw n: 990 + 10n).
    float depth = std::numeric_limits<float>::quiet_NaN();
    // `tone <r%> <g%> <b%>` or a named tone: the slot's colour scale, applied to each channel of an
    // image when it is loaded (min(255, c * pct / 100)). `toneLoaded` is what the shown image got.
    std::array<int16_t, 3> tone{100, 100, 100}, toneLoaded{100, 100, 100};

    // E-mote banks: the model (.psz) and its variables, whose pose is drawn in place of HG parts.
    // Placement (cs2.exe 0x574070 each frame): the model's origin is at the anchor plus (emoteX,
    // emoteY), the view's centre plus the .dif's #position, plus (emoteScaleOffX, emoteScaleOffY)
    // (#scaleoffset) x (1 - zoom); the model is drawn at emoteScale (#scale) x zoom, the zoom being
    // the bank's own scale.
    std::string emote;
    std::map<std::string, float> emoteVars;
    int32_t emoteX = 0, emoteY = 0;
    float emoteScale = 1;
    float emoteScaleOffX = 0, emoteScaleOffY = 0;
    std::map<int32_t, std::array<int32_t, 3>> emoteAttributes;  // the .dif's #attribute (`m2att`)
    // Variables cs2 sends again every frame, so timelines can't move them: a value applied without
    // its chain's move (mode 0: a load, a hidden or crossfading bank, a `fix` chain) stays in the
    // sender's records and is re-sent each frame (0x56d280; Amakano 0x4cd9d0) until a moved change
    // replaces it. Their values are emoteVars'.
    std::set<std::string> emotePinned;
    // What the spec's arguments add to variables whatever sets them (EmoteProfiles::Resolved::shifts); emoteVars
    // are without it. Not saved: read from the spec again.
    std::map<std::string, float> emoteShifts;
    // An E-mote bank's turn (`mpl <n> rot` / `mrot`), degrees; motions add to it. kcTaskM2Plane takes
    // the plane message's z (0x37 -> 0x574480) and hands it to the player each frame (0x574070,
    // SetRot), which turns the model's root layer (emotedriver 0x1001bb90 -> node 0's angle).
    float rotation = 0;
    // Animation: the bank's E-mote player (variables, timelines, blinking), stepped by the scene
    // player each frame and shared by the stage's copies; not saved (rebuilt from the fields here,
    // its idle timeline `emoteIdle` restarting). Blinking and lip sync switches (`m2enable_blink` /
    // `m2enable_lip`), the voice the mouth follows and when it started.
    std::shared_ptr<EmotePlayer> emotePlayer;
    std::shared_ptr<EmoteInertia> emoteInertia;  // cs2.exe's springs for this model (none: empty)
    // `m2fspeed` / `m2prmscale` (Nekopara's sscript 0x05306a / 0x053388, kept at bank +804/+808 and
    // their scale twins): the speed and size of the host's variable changes, a default and per
    // variable (cs2.exe 0x56d830 / 0x56d9b0, used at 0x56d280: frames / speed, target x scale).
    float emoteSpeedAll = 1, emoteScaleAll = 1;
    std::map<std::string, float> emoteSpeedVars, emoteScaleVars;
    // `m2iner pause <var>` (0x053955, bank +884): springs held at rest; bare, none.
    std::vector<std::string> emoteInerPaused;
    // Crossfade from the previous pose (cs2.exe 0x4dae30 / 0x4f81d0 / 0x4f9430): when a shown bank
    // changes model (m2view.cnf #fade frames) or an argument whose .inc #chain is `fade`, a frozen
    // copy of the old player, drawn at its old offset, and the new pose are mixed pixel by pixel
    // (straight colour and alpha, transparent pixels taking the other's colour) over
    // emoteFadeFrames from emoteFadeStart; the bank's player does not run meanwhile. Not saved.
    std::shared_ptr<const EmotePlayer> emoteFadeFrom;
    int32_t emoteFadeX = 0, emoteFadeY = 0;
    float emoteFadeScale = 1, emoteFadeScaleOffX = 0, emoteFadeScaleOffY = 0;
    uint64_t emoteFadeStart = 0;
    int32_t emoteFadeFrames = 0;
    // `mpl <n> m2draw [frames]` asks for that crossfade whatever the change is (0x5743f0): the pose as it was
    // drawn before the changes of frame emoteBeforeFrame. Not saved.
    std::shared_ptr<const EmotePlayer> emoteBefore;
    uint64_t emoteBeforeFrame = UINT64_MAX;
    struct EmotePlace {
        int32_t x = 0, y = 0;
        float scale = 1, scaleOffX = 0, scaleOffY = 0;
    } emoteBeforePlace;
    // `mpl <n> m2eff 0`: no crossfades, no springs and no moves on this bank (the engine's +0x10c).
    bool emoteEffects = true;
    // `mpl <n> m2splay <name>`: the named course running on the springs' variables (EmoteProfiles::Course),
    // and the frame it began (UINT64_MAX: at its first step).
    std::string emoteCourse;
    uint64_t emoteCourseStart = UINT64_MAX;
    bool emoteFading(uint64_t now) const { return emoteFadeFrom && now < emoteFadeStart + static_cast<uint64_t>(std::max(0, emoteFadeFrames)); }
    // `mpl <n> m2body` (Nekopara): the bank's body digits (sscript object +820, merged by native 904,
    // `@` keeping a digit) and the body profile they go through (.pfl #motname's fifth column). A
    // digit that changes on a shown bank moves its variables along the profile's #chain (the
    // player's host tweens); their end values are in emoteVars.
    std::string emoteBodyDif, emoteBody;
    std::string emoteIdle, emoteVoice;
    uint64_t emoteVoiceStart = 0;
    bool emoteBlink = true, emoteLip = true;
    // The expression's lip sync settings (see EmoteProfiles::Resolved); no variable: no lip sync.
    std::string emoteLipVar;
    float emoteLipRest = 0;
    std::array<float, 6> emoteLipWeights{};
    int32_t emoteLipLatency = 0, emoteLipSmooth = 1;
    // The parts' ANM scripts (blinking, mouths, animated CGs), shared by the stage's copies; not
    // saved (after a load they start again).
    std::shared_ptr<StageAnm> anm;
};

// An image slot's `mode` as sscript runs it (see StageImage::filter).
// `mode <m>` (Happiness 2's 0x03af3b): the mode goes into the slot's record; on a loaded image the
// sscripts after Fruit's also mark it (bit 64) when `eachFrame` (Fruit's 0x02c3a0 only keeps it).
void setImageMode(StageImage& img, uint8_t mode, bool eachFrame);
// The image's load (Happiness 2's 0x0959c1): the file's pixels, converted by the mode (native 737),
// and the mark cleared (0x0969c2).
void loadImageMode(StageImage& img);
// The per-frame step (0x08aabd), once a frame for the 27 image slots: a marked image's pixels are
// converted as they are, on top of earlier conversions (native 737), or for mode 0 the image is
// loaded again from its file (0x0959c1). The mark is cleared either way.
void stepImageMode(StageImage& img);

// How an image slot's picture is loaded (StageImage::loadScaleX): the record's scale and blur while
// its load is pending, else what it loaded with; `width` / `height` the canvas it is resized to (0:
// as it is), sscript's floor(canvas x scale + 0.5) (Fruit 0x06ecd9..0x06ed88, natives 714 and 319;
// Nekopara 0x0920f9, Amakano 2 0x095479, REBELLIONS 0x07f0d9 the same); `width2` / `height2`
// REBELLIONS' second resize after a blur (its sscript 0x07f2f6..0x07f458 sizes the blurred
// picture's canvas by the scale again; 0: none).
struct ImageLoad {
    float scaleX = 1, scaleY = 1;
    int16_t blurX = 0, blurY = 0;
    int32_t width = 0, height = 0, width2 = 0, height2 = 0;
    // Resized to no pixels on an axis (a scale of 0, or under half a pixel): an empty picture
    // (grisaia.exe 0x5441a0 / 0x53d810, Cyanotype 0x594db0 / 0x58d700); a negative size is taken
    // as empty too (fitted: not traced).
    bool empty = false;
};
ImageLoad imageLoad(const StageImage& img, uint64_t frame, bool resizeAfterBlur);
// The record's scale (StageImage::recordScaleX) as a fraction, axis 0 x, 1 y.
float recordScale(const StageImage& img, uint64_t frame, int axis);
// sscript's size of a canvas side at a scale: floor((float)side x scale + 0.5) (native 319).
int32_t loadSide(int32_t side, float scale);

// `pl N raster <dir> <amp> <cycle> <speed>` (Task_Eff_Raster): the plane's mesh vertices sway
// along a sine. dir 1 moves x by sin over y, otherwise y by sin over x; the wave scrolls one
// pixel per 60 fps frame and repeats every <cycle> pixels. <speed> only matters for the
// normalised form (negative dir), which no game uses.
struct Raster {
    int32_t dir = 1;
    float amplitude = 0, cycle = 1, speed = 0;
    uint64_t start = 0;
    // `raster fade <frames> <amp> <cycle> <speed>` (Happiness 2's sscript 0x03c132, the plane's
    // raster fields +328): the wave goes from these values to the ones above over the frames
    // (linearly: fitted; sscript's per-frame step behind message 0x10e was not traced).
    float fromAmplitude = 0, fromCycle = 1, fromSpeed = 0;
    uint64_t fadeStart = 0;
    uint32_t fadeFrames = 0;
    // The wave as it is at a frame.
    Raster at(uint64_t frame) const {
        Raster r = *this;
        if (fadeFrames == 0 || frame >= fadeStart + fadeFrames) return r;
        const float t = frame <= fadeStart ? 0.0f : static_cast<float>(frame - fadeStart) / static_cast<float>(fadeFrames);
        r.amplitude = fromAmplitude + (amplitude - fromAmplitude) * t;
        r.cycle = fromCycle + (cycle - fromCycle) * t;
        r.speed = fromSpeed + (speed - fromSpeed) * t;
        return r;
    }
    // Between frames. (While a `raster fade` changes the wave's length its place jumps about from frame
    // to frame, the whole cycles taken off being another number each time: held.)
    bool held(uint64_t frame) const { return frame < fadeStart + fadeFrames && fromCycle != cycle; }
    Raster at(Moment m) const {
        Raster r = at(m.frame);
        // (A fade of one frame is a jump.)
        if (m.part <= 0 || fadeFrames <= 1 || held(m.frame) || m.frame < fadeStart) return r;
        const float next = at(m.frame + 1).amplitude;
        r.amplitude += (next - r.amplitude) * m.part;
        return r;
    }
};

// `pl N after <count> <interval> <dx> <dy> <dz> <alpha> <sx> <sy> <sz> <mode> <pri>`: afterimages.
// sscript (Happiness 2 0x03b561; Amakano 1 calls at 0x03662c) hands them to native 398 (cs2.exe 0x542830,
// amakanoPE 0x548b70) with the plane's engine object (record +680, which only planes have: an
// image slot's `after` does nothing), and the plane task (kcTaskSimplePlane, message 0x4f; set-up
// 0x4ea3c0, copies made 0x4e6800, update 0x4e70c0) keeps N + 1 snapshots of the plane (N = count x
// interval; the interval is 2 in mode 1 and 1 in modes 2-5), shifting them one per frame: snapshot
// k is where the plane was k frames ago, moved k (dx, dy, dz) further. Each snapshot k >= 1 is a
// plane of its own (a copy) showing the same VRAM window; afterCopy gives how each mode draws it.
// Each snapshot also holds whether the plane was shown (record +8): the set-up writes 0 for every
// copy and the plane's own flag for snapshot 0 (0x4ea3c0 via 0x57af00), each update shifts it one
// on with the rest and puts the plane's flag in snapshot 0 again (0x4e70c0), and every mode shows
// a copy by it (0x57be80(copy, record +8)). So copy k first shows once k updates have run since the
// `after` (shows()), and only if the plane was shown k frames ago; the snapshots not yet filled
// (the set-up's trail back from where the plane was, k steps back) are only the shown copies'
// neighbours. Hiding the plane (messages 0x2f / 0x30) hides every copy at once (0x4eaa20(0)) and
// stops the updates (task +0x14c), so a hidden plane shows no copies either.
struct AfterImage {
    int32_t count = 0, interval = 1, mode = 0, priority = -10;
    float dx = 0, dy = 0, dz = 0;
    int32_t alpha = 255;
    // sscript's <sx> / <sy>: a percentage of the plane's width / height made pixels, then divided by
    // it (trunc(p x W / 100) / W; 0x03b9e8, native 46 = 0x544720).
    float scaleX = 1, scaleY = 1;
    uint64_t start = 0;
    int32_t every() const { return mode == 1 ? 2 : mode >= 2 && mode <= 5 ? 1 : std::max(1, interval); }
    int32_t steps() const { return count * every(); }
    // Copy k (1..steps()) is shown `age` updates after the `after` (see above); fitted: the first
    // update is the frame after the command's (the same model as the snapshots' positions).
    static bool shows(int32_t k, int64_t age) { return k <= age; }
    bool splits() const { return mode == 4 || mode == 5; }
};

// A plane as an afterimage snapshot holds it (cs2.exe 0x4e70c0: base, position, scale, the matrix
// sscript sets (native 344, message 0x39) and the colour word's opacity byte).
struct AfterSnap {
    float x = 0, y = 0, z = 0;  // position
    float baseX = 0, baseY = 0;
    float m00 = 1, m01 = 0, m10 = 0, m11 = 1;  // row vectors: v' = (v - base) * scale * M + pos
    float m02 = 0, m12 = 0, m20 = 0, m21 = 0, m22 = 1;  // the matrix's z column and row
    float scaleX = 1, scaleY = 1;
    float alpha = 255;
    uint32_t color = 0xFFFFFFFF;  // the plane's `color` then: a copy keeps its snapshot's (0x4e8dd0's 0x57b940)
    bool shown = true;  // record +8: the plane was shown then, and the updates have filled it
};
// How one afterimage copy (or, in modes 4 and 5, the plane itself) is drawn. crop: only the plane's
// surface [x0, x1) x [y0, y1) (plane-local), moved so that (ox, oy) is its local origin: the
// engine moves the copy's inner (VRAM) model by that much (flag 1 of 0x57bb60 / 0x57bce0), and its
// kc2DDivModel shows the part relative to the inner model's position (0x587dea, 0x586fc0 on it).
struct AfterDraw {
    AfterSnap xf;
    bool crop = false;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float ox = 0, oy = 0;
};
// Copy k (1..steps()) from its snapshot and its neighbours' (next is unused for the last copy);
// w x h is the plane's surface (its VRAM window: the task's +0x164 / +0x168, made by native 78 from
// the record's size). Nothing for a copy the engine does not show.
//  - Mode 0 (0x4e9bb0): every interval-th copy as its snapshot, the scale going from the plane's to
//    S times it and the opacity to <alpha> (linearly in k / N).
//  - Mode 1 (0x4e9e60): every copy. The odd ones are turned by the way the plane went between
//    their neighbours (atan2 of next - prev, on top of the snapshot's matrix) and stretched along
//    it: x scale (w + d) / w, d the neighbours' distance (with z); their y scale goes from the
//    snapshot's to S. The even ones as their snapshot, the scale going to S (not S times it).
//  - Modes 2 / 3 (0x4e8dd0 / 0x4e9140): copies 1..N-1 as mode 1's odd ones, the stretch with half
//    the distance in mode 2; copy N is made hidden and never updated.
//  - Modes 4 / 5 (0x4e94b0, split 0x4e6c90): see afterHead. Copies 1..N-1 show the middle strip
//    (1 row / column for an odd size, else 2) based at (snapshot base x, strip / 2), turned by
//    atan2(cur - prev) - 90 degrees, x scale going to S, y scale (strip + d) / strip; copy N shows
//    the rest, based at (snapshot base x, 0), turned the same, both scales going to S. Mode 5
//    splits the columns but the update is mode 4's (the strip base and stretch stay in y).
// Every copy's opacity goes from the snapshot's to <alpha> and is cut to a whole number (0x6ac450).
// `way`: the angle to use for atan2's (afterWay).
bool afterCopy(const AfterImage& a, int32_t k, const AfterSnap& prev, const AfterSnap& cur, const AfterSnap& next,
               float w, float h, AfterDraw& out, std::optional<float> way = {});
// Modes 4 / 5, the plane itself: from the start (0x4e6c90) it shows only its first rows (mode 4)
// or columns (mode 5), h / 2 of them (one less for an even size), and each update turns it by
// atan2(snapshot 1 - snapshot 0) - 90 degrees on top of its matrix (0x4e94b0).
AfterDraw afterHead(const AfterImage& a, const AfterSnap& s0, const AfterSnap& s1, float w, float h, std::optional<float> way = {});
// Smooth motion: the way from one snapshot to another between two frames, turning from the frame's own to
// the next one's (`nextTo`, `nextFrom`). Nothing where it bends by more than 30 degrees (as mcrot's turns): it
// would point where no frame's does. Not the engine's: fitted.
std::optional<float> afterWay(const AfterSnap& to, const AfterSnap& from, const AfterSnap& nextTo, const AfterSnap& nextFrom, float part);

// A plane: a group of images transformed together (`pl N ...`). Images are placed in
// plane-local coordinates; the plane maps its base point to `pos` with rotation/scale/alpha.
struct Plane {
    Tween x, y;  // where the base point lands on screen
    Tween z;     // the position's z: what an `arc` with a depth radius left (StageRenderer::planeXform)
    float settledX = std::numeric_limits<float>::quiet_NaN(), settledY = std::numeric_limits<float>::quiet_NaN();  // see StageImage
    int32_t baseX = 0, baseY = 0;
    Tween alpha = Tween::constant(255);
    bool visible = true;
    // `color $AARRGGBB` (pColor): the colour the plane's images are drawn with, which modulates them
    // (Himawari's `pl 1 color $ff505050` darkens a flashback plane); bare `color` is white again.
    uint32_t color = 0xFFFFFFFF;
    // Degrees about z (positive turns clockwise on screen), and the x/y tilts. The engine builds
    // scale * RotX * RotY * RotZ (D3DX, row vectors) and draws the result flat: a y tilt narrows
    // the plane by cos, 90 is edge-on, 180 mirrors it.
    float rotation = 0, rotX = 0, rotY = 0;
    float scaleX = 1, scaleY = 1;
    // Solid colour fill (`pl N $AARRGGBB w h`), drawn above the image layers (flashes).
    bool fill = false;
    uint32_t fillColor = 0;
    int32_t fillWidth = 0, fillHeight = 0;
    // `pl N <w> <h>`: the plane is its own w x h surface (local 0,0 at its top-left); what is drawn
    // on it is clipped to it. 0: the whole screen, unclipped.
    int32_t width = 0, height = 0;
    // `pl N <mesh>`: the plane is drawn only inside this KX2 mesh's triangles (empty: everywhere).
    std::string shape;
    std::vector<Motion> motions;
    // The engine motions behind the plane's values: sscript starts one for every subcommand (native
    // 535), a property set (pos, scale, blend, ...) being one that applies at the next update and
    // ends, in group 0 like the classic motions; mc* and m2* ones are group 1. For each value (pos,
    // alpha, scale, rotation, colour, base, depth): the group of the last one and the frame it ends.
    // A bare `pl N` keeps what group 0 still drives (ScenePlayer::planeCommand). Saved.
    struct ValueMotion {
        bool set = false;
        uint8_t group = 0;
        uint64_t until = 0;
        // A timed motion (`fade 20 ...`) has had its last update once its frame has come; a property
        // set (`blend`, or a motion of 0 frames) waits for the engine's update of the frame it was
        // given in (ScenePlayer::resetPlane).
        bool timed = false;
        bool running(uint64_t now) const { return set && (timed ? until > now : until >= now); }
    };
    std::array<ValueMotion, 7> valueMotions{};
    int32_t delay = 0;  // see StageImage::delay
    float depth = std::numeric_limits<float>::quiet_NaN();  // `pri`; NaN: 5000 + 1000 * plane
    // `vram <x> <y>`: where the plane's window sits in the engine's VRAM canvas. Planes whose
    // windows overlap show the same pixels (Fruit draws one leaf on plane 10 and shows it through
    // planes 10-14 at `vram 0 1500`). hasVram false: vram.xml's place, shared with nothing.
    bool hasVram = false;
    int32_t vramX = 0, vramY = 0;
    // `bmode <n>`: how the plane is blended (the engine's D3D table): 0 alpha, 1 additive,
    // 2 premultiplied, 3 multiply, 4 inverse (1 - screen) x src, 5 screen x src added.
    uint8_t blendMode = 0;
    bool raster = false;
    Raster wave;
    AfterImage after;  // count 0: none
    // `video <name>` (planes only): the plane shows an MPEG-1 clip from movie.int instead of images.
    // `vcom play [n]` plays it n times (-1: for ever) from `videoStart`; `vcom stop` (plays 0) holds
    // the picture where it is.
    std::string video;
    int32_t videoPlays = 0;
    uint64_t videoStart = 0;
};

// `particle3 <n> <plugin> <texture> <count> <depth> <plane> <floats>` (sscript 0x07f418): a
// particle plugin (see particle.hpp) drawn on a plane at a depth among its images. `alpha` and
// `fade <frames> <from> <to>` set the layer's opacity, which scales every particle's.
struct ParticleLayer {
    // A plugin (`particle3`, ptclpi/<plugin>.ppi) or, with `script`, the old commands' script
    // (`particle` / `particle2`, ptcl/<plugin>.kcs; sscript's record +368 is 0 for them).
    std::string plugin, texture;
    bool script = false;
    int32_t count = 0;
    float depth = 0;
    int32_t plane = 0;  // -1: on no plane
    std::array<float, 32> f{};
    Tween alpha = Tween::constant(255);
    uint64_t start = 0;  // frame the command ran; the effect is created on the next update
    // The running plugin, shared by the stage's copies and stepped once per frame by the player;
    // not saved (a loaded game starts it afresh).
    std::shared_ptr<ParticleEffect> effect;
};

struct Choice {
    std::string target;  // scene to jump to
    std::string prompt;  // UTF-8
    // The option's id word through the calculator, for its screen (local 100 + i; see
    // ScenePlayer::chooseOption). Not saved: a load reads the option lines again.
    int32_t id = 0;
};

struct MessageWindow {
    bool visible = false;
    Tween alpha = Tween::constant(0);
    // `view 1 <style>`; the engine starts with "default" (Eden sscript 0x0df877, as a bare `view`).
    std::string style = "default";
    bool novel = false;            // full-screen novel mode
    // Novel mode: where each message of the page starts in `text` (span index) and who speaks it.
    struct NovelLine {
        size_t at = 0;
        std::string name;  // after the line breaks that take it down to its text's line
    };
    std::vector<NovelLine> novelLines;
    bool textVisible = true;       // `mesdraw`
    std::string name;              // UTF-8 speaker, empty for narration
    // The speaker's name line as the scene itself writes it (UTF-8, untranslated, markup kept):
    // the name table's key (sscript's MES_SETNAME id, 0x00135c).
    std::string speaker;
    MessageText text;
    // The same message in the sub language (`lang_text_sub`), shown under it (meswnd.fes `strsub`:
    // MES_SETSTRING appends $str1002); empty without one. Not saved: a load shows it from the next
    // message on.
    MessageText subText;
    size_t revealed = 0;           // characters of `text` shown so far (typewriter effect)
    // Both texts type out at the same speed and the message is drawn once the longer one is
    // (meswnd.fes MES_ISDRAW ors `str isdraw` with `strsub isdraw`).
    size_t revealTotal() const { return std::max(text.length(), subText.length()); }
    // The wipe reveal (`layout scrolltype 1`): the frame the new text started at and the characters
    // already shown before it (a continuation keeps what was there).
    uint64_t wipeStart = 0;
    size_t wipeFrom = 0;
    // When the characters of `text` / `subText` from wipeFrom on show (MessageText::dueTimes), and
    // the time reached: `\w` lets a later line show along with an earlier one, so those shown need
    // not be the first `revealed` ones (the count up to the first one still to come). Not saved.
    std::vector<uint32_t> due, subDue;
    uint32_t dueNow = 0;
};

// Which characters of a message are shown.
struct TextReveal {
    size_t count = 0;  // the first ones
    size_t from = 0;   // and from here on those with a time up to `now`
    const std::vector<uint32_t>* due = nullptr;
    uint32_t now = 0;
    size_t at = 0;  // where the part asked about starts (a novel page's paragraph)
    bool shows(size_t i) const {
        i += at;
        return i < count || (due && i >= from && i - from < due->size() && (*due)[i - from] <= now);
    }
};

// How newly committed stage contents replace what was on screen.
struct Stage;

// A render transition's task runs by itself: it goes on over the lines after it, the new stage changing under it, until
// its time is over or a page is left or skipped (ScenePlayer::endEffects).
struct Transition {
    enum class Kind : uint8_t { Cut, Fade, Wipe, Mosaic, PageFlip, Break, FadeMosaic, CellFlip };
    Kind kind = Kind::Cut;
    uint32_t frames = 0;
    int32_t mosaic = 1;  // Kind::Mosaic / FadeMosaic: largest block size in pixels (`rwmos` / `rfmos <frames> <size> ...`)
    // `rwmos` / `rfmos ... <mode>`, not 0: each level is the shrunk picture stretched over the screen, blended between
    // its pixels, instead of square blocks (StageRenderer::mosaic).
    bool mosaicSoft = false;
    std::string mask;  // wipe mask image (Kind::Wipe)
    // `wipe2` (Task_Eff2D_Wipe2): a hard edge, a pixel switching when its mask value reaches
    // 256 - 256 t, instead of the soft half-length fade of `wipe` / `rwipe`.
    bool hard = false;
    // Kind::PageFlip (`rpflip`, cs2.exe kcTaskRenderPFlip): the old screen turns away like a page.
    // angle: the direction the fold moves (radians), radius: the curl's, fold: how far the page
    // turns over (radians).
    float flipAngle = 0, flipRadius = 0, flipFold = 1.5707964f;
    // Kind::CellFlip (`rcflip`, cs2.exe kcTaskRenderCFlip): the screen in flipCellW x flipCellH
    // cells that turn over one after another, the old screen on their fronts and the new one on
    // their backs, as a line sweeps across; flipAngle and flipAxis (radians) set the sweep's and the
    // turn's direction, flipBand how far behind the line a cell is turned over, flipColor what
    // shows behind them.
    int32_t flipCellW = 256, flipCellH = 256;
    float flipBand = 200, flipAxis = 0;
    uint32_t flipColor = 0xFF000000u;
    // Kind::Break (`wbreak`, cs2.exe kcTaskRenderWBreak): the old screen breaks into triangles, two
    // to each breakCellW x breakCellH cell, that fly outwards (up to breakSpeed pixels a frame) and
    // spin (up to breakSpin / 2 degrees a frame about each axis) as they fade.
    int32_t breakCellW = 32, breakCellH = 32;
    float breakSpeed = 30.0f, breakSpin = 6.0f;
    uint64_t start = 0;
    uint64_t id = 0;  // increments on every commit; renderers snapshot on change
    // The commit the old picture is from: the one the transition began at, or a later one that took it again. (Before
    // each run of lines sscript looks ahead for a transition keyword and has the old picture drawn anew, the running
    // transition left out: Cyanotype 0x01330f -> 0x0875cd -> native 568, cs2.exe 0x5854a0 with the render callbacks'
    // flag +0x20; Fruit 0x062fc4, Nekopara 0x084356, Amakano 2 0x086b37, Ikinari 0x0612fe.) `redrawn`: it is `from`'s
    // picture at frame `fromFrame`, not what was on screen.
    uint64_t pictured = 0;
    bool redrawn = false;
    uint64_t fromFrame = 0;
    // `rdraw` / `rwipe` ... `[from] [to]`: the depths it works on. The callbacks (Cyanotype 0x501a30 / 0x502440, Nekopara
    // 0x5f8f40, Fruit 0x4c7f30) draw the new layers below `to`, the old picture, which holds the old ones in [from, to)
    // (native 568 gets the same two), then the new layers from `to` up, whole.
    float depthFrom = 0, depthTo = 45000;
    // Stage::planeFades only: the plane whose images change, from how they were in `from` (the stage before the
    // commit). -1: the whole screen.
    int32_t plane = -1;
    // One of sscript's render transitions (`rdraw`, `rwipe` / `rwipe2`, `rwmos`, `rfmos`, `wbreak`,
    // `rpflip`, `rcflip`: its effect kinds 2-8); the others are the 2D ones (`draw`, `wipe`, `wipe2`, `wipe3`:
    // Stage::planeFades).
    bool render = false;
    // A render transition's frames from its keyword to the frame its time counts from; the old picture shows until
    // then (ScenePlayer::commit).
    uint32_t delay = 0;
    std::shared_ptr<const Stage> from;

    // The frames of its time gone by.
    uint64_t elapsed(uint64_t now) const { return now > start + delay ? now - start - delay : 0; }
    // Whether it is part of the picture. (`rwmos` still shows a mosaic when its time is over, the others nothing of the
    // old screen: Cyanotype 0x504320 / 0x504500.)
    bool active(uint64_t now) const {
        return kind != Kind::Cut && frames > 0 && now < start + delay + frames + (render && kind == Kind::Mosaic ? 1 : 0);
    }
    // Whether the scene still finds a render transition up (sscript 0x0bce46, Cyanotype): its callback clears the task's
    // running mark as it draws the last picture (0x501a30, step 5), and the update of the frame after, which runs behind
    // that frame's lines, drops the record (0x0bd76d: native 520, then 0x0bc4dd).
    bool up(uint64_t now) const { return render && kind != Kind::Cut && frames > 0 && now < start + delay + frames + 2; }
};

// Snapshot of everything the renderer needs to draw a frame.
struct Stage {
    std::array<std::map<int32_t, StageImage>, kLayerCount> layers;
    std::map<int32_t, Plane> planes;  // only planes that differ from the default
    std::map<int32_t, ParticleLayer> particles;  // by slot (0-7)
    MessageWindow window;
    std::vector<Choice> choices;
    // `fselect <screen>`: the FE script that shows these choices (Labyrinth's dave_select); empty:
    // the window style's choice screen.
    std::string choiceScript;
    Transition transition;
    // `draw` / `wipe` / `wipe2` / `wipe3` running: each belongs to its plane (Task_Eff2D_Fade / Wipe / Wipe2 on the
    // plane's record, Cyanotype 0x071780, 0x072069; stepped by 0x09ca3e), several planes' run side by side and beside
    // the screen's transition, whatever the story does meanwhile. Not saved.
    std::vector<Transition> planeFades;
    // The tone of each image slot as sscript keeps it in the slot's record (+276 / +280 / +284,
    // Nekopara): set by `tone` and the tone table, kept when the slot or its layer is cleared
    // (the clear 0x00ef1d leaves it), taken by each image loaded into the slot. Only slots whose
    // tone is not 100 100 100; by (layer, index).
    std::map<std::pair<int32_t, int32_t>, std::array<int16_t, 3>> slotTones;

    std::map<int32_t, StageImage>& layer(Layer l) { return layers[static_cast<size_t>(l)]; }
    const std::map<int32_t, StageImage>& layer(Layer l) const { return layers[static_cast<size_t>(l)]; }

    // What is left of it under a screen the scene runs (ScenePlayer::screenHidesStory): no images,
    // planes, E-mote banks or transition; the particle layers, the camera they follow, the window.
    Stage withoutPictures() const {
        Stage s;
        s.particles = particles;
        if (auto camera = planes.find(kCameraPlane); camera != planes.end()) s.planes.insert(*camera);
        s.window = window;
        s.choices = choices;
        s.choiceScript = choiceScript;
        s.transition.id = transition.id;
        return s;
    }
};

// Whether something the stage draws may lie outside the depths [from, to) (Transition::depthFrom): a plane that is set or
// has a picture, an E-mote bank before the window's faces, a particle layer. In doubt yes.
bool drawsOutside(const Stage& stage, float from, float to, int32_t mplFaceFrom);

// The pictures `rwmos` and `rfmos` run through (kcTaskRenderWMosaic 0x5032f0, kcTaskRenderFMosaic 0x505200 in
// Cyanotype's cs2.exe): the screen itself, then for each frame i (of the first half, `rwmos`; of all, `rfmos`) where the
// block size (int)(i / n x (size - 1) + 1) changes, the one before shrunk to (w - 1 + block) / block + 1 pixels a side. `rwmos`
// then goes back through the new screen's.
struct MosaicLevel {
    int32_t block = 1;
    uint32_t time = 0;    // the frame it comes at
    int32_t picture = 0;  // 0 the old screen, 1 the new one
    int32_t alpha = 255;  // `rfmos`: its opacity over the new screen
    int32_t w = 0, h = 0;
};
std::vector<MosaicLevel> mosaicLevels(const Transition& tr, int32_t width, int32_t height);
// The one shown at frame t (0x504500 / 0x504320, 0x505dc0 / 0x505be0): the one before the first that is still to come, so
// never the last; -1 (`rfmos` once the last one's time is there): the new screen alone.
int32_t mosaicLevelAt(const std::vector<MosaicLevel>& levels, uint32_t t);

// Whether anything smooth motion shows between frames changes on the way from this frame to the next:
// a picture, plane, camera or E-mote bank on a motion, a fade, a transition, afterimages catching up, a
// raster wave, an E-mote pose or a particle (where ScenePlayer::foreseeEmotes and foreseeParticles have looked
// ahead). (Animations and videos keep the game's frames; what the scripts draw, the window with it, is
// Game::foreseeMenus's.) In doubt it says yes: the picture between is then the frame's own.
bool moves(const Stage& stage, uint64_t frame);
// Whether a motion moves the object on the way from this frame to the next. `turns`: it is drawn with its motions'
// turns and scales (a plane, an E-mote bank; an image slot's picture is not).
bool motionMoves(const Motion& m, uint64_t frame, bool turns);

}  // namespace nyan::cs2
