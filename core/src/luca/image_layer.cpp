#include "nyan/luca/image_layer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"

// Compile with -ffp-contract=off, as image_motion.cpp.

namespace nyan::luca {

namespace {

constexpr float kPi = 3.1415927410125732f;
constexpr double kPi64 = 3.1415927410125732;  // the exe's f64 is the float's value (Kanon.exe 0x1404a54c0)

// The exe's own cosf and sinf work in f64 and round once (Kanon.exe 0x140441900, 0x140445c70).
float cosine(float v) { return static_cast<float>(std::cos(static_cast<double>(v))); }
float sine(float v) { return static_cast<float>(std::sin(static_cast<double>(v))); }

// cvttss2si: toward 0, and of NaN and what doesn't fit the smallest int.
int cut(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : std::numeric_limits<int>::min(); }
int16_t cut16(float v) { return static_cast<int16_t>(cut(v)); }

}  // namespace

// ---- What the exes do differently -----------------------------------------------------------------------------------

// CARTAGRA.exe. The addresses stand at the fields.
ImageRules ImageRules::cartagra() {
    ImageRules rules;
    rules.layerShakesLast = true;
    rules.turnsKeepDepth = true;
    rules.fullLayersCut = true;
    rules.layersGiveAllShapes = true;
    rules.curveKeepsSubtract = true;
    rules.heldScenesHoldPictures = true;
    rules.sourceInParts = true;
    rules.anchorPerLanguage = true;
    rules.layerWaitsForAllMoves = true;
    rules.copiesWholeRequests = true;
    rules.moveKindsFromOne = true;
    rules.mergedScaleSeesAnchor = true;
    rules.mirroredMovieBySize = true;
    rules.mirroredEdgeByCanvas = true;
    rules.flipsAtOnce = true;
    rules.refLetsGo = true;
    return rules;
}

// All of K's layer and picture functions these rules speak of were compared with it; what is not named here is K's.
ImageRules ImageRules::air() {
    ImageRules rules;
    rules.layerShakesLast = true;     // 0x1401403b0
    rules.unshakenShakesBack = true;  // 0x14010f810
    rules.turnsKeepDepth = true;      // 0x14011bac0
    rules.curveKeepsSubtract = true;  // 0x140122f80
    return rules;
}

ImageRules ImageRules::littleBusters() {
    ImageRules rules;
    rules.early = true;
    rules.breathesByCustomMove = false;  // it has no CUSTOMMOVE
    return rules;
}
ImageRules ImageRules::lunaria() {
    ImageRules rules;
    rules.layerShakesLast = true;     // 0x14013b190
    rules.unshakenShakesBack = true;  // 0x14010b980
    rules.sourceInParts = true;       // 0x1401080e0
    rules.breathesByCustomMove = false;
    return rules;
}

ImageRules ImageRules::kousaiToshi() {
    ImageRules rules = cartagra();
    rules.breathesByCustomMove = false;    // 0x140337aa0
    rules.heldScenesHoldPictures = false;  // 0x1401537a0
    rules.zoomCentresFromOne = true;       // 0x140155830
    rules.zoomedLayersCut = true;          // 0x1401793e0
    return rules;
}

// CARTAGRA.exe's layers (0x140147290, 0x140145ae0, 0x140146a70, 0x140149b10, 0x140149cf0) and pictures (0x14012d030, 0x14012a030,
// 0x140122700, 0x140117060), but for these.
ImageRules ImageRules::snowGlobe() {
    ImageRules rules = cartagra();
    rules.heldScenesHoldPictures = false;  // 0x1401204f0
    rules.sourceInParts = false;           // 0x140112450
    rules.mergedScaleSeesAnchor = false;   // 0x14011faf0
    return rules;
}

ImageRules imageRulesFor(LucaGame game) {
    switch (game) {
    case LucaGame::Harmonia:  // the same functions: 0x14013c950, 0x14013b540, 0x14013f1d0, 0x140109640
    case LucaGame::Kanon: return ImageRules::kanon();
    case LucaGame::KousaiToshi: return ImageRules::kousaiToshi();
    case LucaGame::Cartagra: return ImageRules::cartagra();
    case LucaGame::SnowGlobe: return ImageRules::snowGlobe();
    case LucaGame::Air: return ImageRules::air();
    case LucaGame::Lunaria: return ImageRules::lunaria();
    // Its layer is of CARTAGRA.exe's making: in the table of functions the ones from 0x14017f280 on have the same order and,
    // up to a few bytes, the same sizes (update 3101, 3100; reset 1789, 1789; the move's step 1047, 1047), unlike Kanon.exe's,
    // and its MOVE kinds are bits (Data). guess: what is said of pictures is taken from there too, not checked in
    // SummerPocketsRB.exe. Data: its scripts use custom moves from 0 to 208, so it has a table of its own.
    case LucaGame::SummerPocketsRB: {
        ImageRules rules = ImageRules::cartagra();
        rules.breathesByCustomMove = false;
        return rules;
    }
    // guess: from the game closest to it in age, not checked in LOOPERS.exe. The sizes of its functions that give a layer's
    // position (725, 715) are LUNARiA.exe's.
    case LucaGame::Loopers: return ImageRules::lunaria();
    case LucaGame::LittleBusters: return ImageRules::littleBusters();
    case LucaGame::Unknown: break;
    }
    fail("Luca: no picture rules for this game");
}

// ---- The shared state -----------------------------------------------------------------------------------------------

namespace {

// CUSTOMMOVE 5: the second alpha goes up and down, a round in 24/60 s. Kanon.exe 0x1402f8ae0, CARTAGRA.exe 0x14035bfe0,
// AIR.exe 0x1402f7b10.
bool breathingAlpha(ImageLayer& object, CustomMoveState& state, bool on) {
    if (!on) return false;
    const double t = ((object.services().motion.time - state.start) + 12.0) * kPi64 / 12.0;
    object.alpha2.put(cut(cosine(static_cast<float>(t)) * 127.0f + 128.0f));
    return true;
}

}  // namespace

ImageWorld::ImageWorld(Services& s, ImageRules r) : services(s), rules(r) {
    if (s.images) fail("these services have an ImageWorld already");
    s.images = this;
    if (rules.breathesByCustomMove) customMoves[5] = std::make_shared<const CustomMove>(breathingAlpha);
}

ImageWorld::~ImageWorld() {
    if (services.images == this) services.images = nullptr;
}

ImageWorld& ImageWorld::of(Services& services) {
    if (!services.images) fail("no ImageWorld was made for these services");
    return *services.images;
}

namespace {

int toScreen(int v, int size, int scriptSize) {
    if (scriptSize == 0) return v;
    // A 32-bit product, divided as 64 bits.
    const int32_t product = static_cast<int32_t>(static_cast<uint32_t>(v) * static_cast<uint32_t>(size));
    return static_cast<int>(static_cast<int64_t>(product) / scriptSize);
}
int toScreen(float v, int size, int scriptSize) {
    return cut((static_cast<float>(size) * v) / static_cast<float>(scriptSize));
}

}  // namespace

int ImageWorld::toScreenX(int v) const { return toScreen(v, width(), scriptWidth); }
int ImageWorld::toScreenY(int v) const { return toScreen(v, height(), scriptHeight); }
int ImageWorld::toScreenX(float v) const { return toScreen(v, width(), scriptWidth); }
int ImageWorld::toScreenY(float v) const { return toScreen(v, height(), scriptHeight); }
float ImageWorld::partX(int v) const {
    return (static_cast<float>(width()) * static_cast<float>(v)) / static_cast<float>(static_cast<int16_t>(scriptWidth));
}
float ImageWorld::partY(int v) const {
    return (static_cast<float>(height()) * static_cast<float>(v)) / static_cast<float>(static_cast<int16_t>(scriptHeight));
}

// ---- What pictures and layers have in common ------------------------------------------------------------------------

// Kanon.exe 0x140139810.
ImageLayer::ImageLayer(Services& services) : world_(ImageWorld::of(services)) {
    askedMove.fill(MoveRequest{.kind = noMove()});
    shake[0].rumble = shake[1].rumble = scale.rumble = shakeList.rumble = world_.rumble;
}

// Kanon.exe 0x140139db0, CARTAGRA.exe 0x140195420, LUNARiA.exe 0x1401346d0, AIR.exe 0x1401397a0. The one there was is called
// a last time. Beside it the exes keep a second kind of function that nothing ever sets.
void ImageLayer::setCustom(int id, std::shared_ptr<const CustomMove> move, int data, std::string text, bool waited, bool flag7,
                           bool flag6, int slot, std::array<int32_t, 3> more) {
    CustomMoveState& state = customAt(slot);
    if (state.move) (*std::shared_ptr<const CustomMove>(state.move))(*this, state, false);
    if (!move) {
        if (state.move) {
            const double start = state.start;
            const auto flag7 = state.flag7;
            state = {};
            state.start = start;
            state.flag7 = flag7;
        }
        return;
    }
    state.move = std::move(move);
    state.start = services().motion.time;
    state.data = data;
    state.more = more;
    state.work = 0;
    state.id = id;
    state.waited = waited;
    state.ended = false;
    state.flag6 = flag6;
    state.flag7 = flag7;
    state.text = std::move(text);
}

// Kanon.exe 0x140139520.
void ImageLayer::endCustom(int slot) { setCustom(0, nullptr, 0, {}, false, false, false, slot); }

// Asked to end (custom.ended): the call says so, as a last time. In Kanon.exe 0x14011a930, LUNARiA.exe 0x140115bd0 (pictures).
void ImageLayer::stepCustom() {
    for (const int slot : {0, 1}) {
        CustomMoveState& state = customAt(slot);
        if (!state.move) continue;
        const std::shared_ptr<const CustomMove> move = state.move;
        if (!(*move)(*this, state, !state.ended)) endCustom(slot);
    }
}

void ImageLayer::forgetAskedCustom() {
    for (CustomRequest* asked : {&askedCustom, &askedCustom2}) {
        asked->id = -1;
        asked->move.reset();
        asked->text.clear();
    }
}

void ImageLayer::copyAskedCustom(const ImageLayer& other) {
    const auto copy = [&](CustomRequest& to, const CustomRequest& from, const CustomMoveState& running) {
        to.id = from.id;
        to.move = from.move;
        to.waited = from.waited;
        if (world_.rules.copiesWholeRequests) to.data = from.data, to.more = from.more;
        // The exe looks whether the running one has a text (slip).
        to.text = running.text.empty() ? std::string() : from.text;
    };
    copy(askedCustom, other.askedCustom, other.custom);
    copy(askedCustom2, other.askedCustom2, other.custom2);
}

// Kanon.exe 0x1401392a0, CARTAGRA.exe 0x140194760.
void ImageLayer::letShakesDie() {
    for (Shake& s : shake) s.letDie(services().motion, services().motionRules);
}

// In Kanon.exe 0x1401413b0 (layers) and 0x14010d430 (pictures).
void ImageLayer::takeScale(ZoomRequest& asked) {
    if (asked.x == -1.0f || asked.y == -1.0f) return;
    if (asked.fromX != -1.0f) {
        scale.from = scale.to = scale.now = {asked.fromX, asked.fromY, asked.fromCentreX, asked.fromCentreY};
        scale.elapsed = scale.frames = 0.0f;
        scale.used = true;
        scale.thereAndBack = false;
        scale.keep = 0;
        scale.breath = scale.swingX = scale.swingY = 0.0f;
        scale.x0 = scale.y0 = scale.x1 = scale.y1 = 0.0f;
        scale.time = scale.limit = 0.0f;
    }
    if (asked.centreMode >= 0) scale.centreMode = asked.centreMode;
    scale.set(services().motion, services().motionRules, asked.x, asked.y, asked.centreX, asked.centreY, asked.frames, asked.delay, asked.easing, false,
              asked.keep);
    asked = {};
}

void ImageLayer::takeShake(ShakeRequest& asked, Shake& live) {
    if (asked.frames < 0) return;
    if (asked.x != 0.0f || asked.y != 0.0f)
        live.set(asked.uncut != 0, asked.frames, asked.count, asked.x, asked.y, asked.motor, asked.wave, asked.delay);
    asked.frames = -1;
}

void ImageLayer::resetTurn(Turn& turn) {
    const Turn old = turn;
    turn = {};
    turn.easing = old.easing;
    turn.nowCentreX = old.nowCentreX;
    turn.nowCentreY = old.nowCentreY;
}

void ImageLayer::resetScale(Zoom& scale) {
    scale.from = scale.to = scale.now = {};
    scale.elapsed = scale.frames = 0.0f;
    scale.delay = 0;
    scale.centreMode = Zoom::BeforeTurn;
    scale.used = scale.thereAndBack = false;
    scale.keep = 0;
    scale.breath = scale.swingX = scale.swingY = 0.0f;
    scale.time = scale.limit = 0.0f;
    scale.quake = scale.vibration = 0.0f;
}

// Kanon.exe 0x140152530, 0x140138c90, 0x140138d20.
std::vector<ShakeList::Key> ImageLayer::shakeKeys(int id) const {
    std::vector<ShakeList::Key> keys;
    const auto found = world_.shakeLists.find(id);
    if (id < 0 || id >= 1000 || found == world_.shakeLists.end()) return keys;
    const float w = static_cast<float>(world_.width()), h = static_cast<float>(world_.height());
    const float sw = static_cast<float>(world_.scriptWidth), sh = static_cast<float>(world_.scriptHeight);
    for (const SplineEntry& e : found->second) {
        if (e.frames == 0) break;
        keys.push_back({e.frames, (w * static_cast<float>(e.x)) / sw, (h * static_cast<float>(e.y)) / sh});
    }
    return keys;
}

// ---- The scene's layers ---------------------------------------------------------------------------------------------

// Kanon.exe 0x14013e070, CARTAGRA.exe 0x14019a0d0.
Layer::Layer(Services& services) : ImageLayer(services) {
    const double now = services.motion.time;
    wave.until = spinStart = now;
    const int w = world_.width(), h = world_.height();
    homeX = static_cast<float>(w / 2);
    homeY = static_cast<float>(h / 2);
    homeW = static_cast<float>(w);
    homeH = static_cast<float>(h);
    clearAsked();
    reset();
}

// Kanon.exe 0x140140870, CARTAGRA.exe 0x14019cbe0, LUNARiA.exe 0x14013b740, AIR.exe 0x140140940. The part of the position that
// no MOVE has (place[4]), the second alpha, the path, the order and what the constructor alone sets stay.
void Layer::reset() {
    place[0].put(homeX, homeY);
    baseX = homeX, baseY = homeY, baseZ = 0.0f;
    for (size_t i = 1; i < 4; ++i) place[i].put(0.0f, 0.0f);
    alpha.putAlpha(255, services().motionRules);
    width = homeW, height = homeH;
    offsetX = offsetY = 0.0f;
    scaleMode = 0;
    scaleX = scaleY = 1.0f;
    scaleCentreX = scaleCentreY = 0.0f;
    wait = 0.0f;
    const auto clearMove = [](Move& m) {
        const int8_t againDelay = m.againDelay;
        m = {};
        m.againDelay = againDelay;
    };
    for (Move& m : move) clearMove(m);
    clearMove(rectMove.corner);
    clearMove(rectMove.size);
    for (Arc& a : arc) {
        const int8_t keep = a.keep;
        a = {};
        a.keep = keep;
    }
    spinFrames = 0;
    scissor = {};
    fill = 0;
    resetScale(scale);
    for (Turn& t : turn) resetTurn(t);
    resetShakes();
    shakeList.stop();
    shakeList.again = false;
    clipShape = 0;
    wave.state = 0;
    visible = true;
    sepia = 0;
    saturation = contrast = 0x80;
    delay = 0.0f;
    negative = false;
    endCustom();
}

// Kanon.exe 0x140140e30, CARTAGRA.exe 0x14019d2e0, LUNARiA.exe 0x14013bd70, AIR.exe 0x140140f70. SEPIA, SATURATION and CONTRAST
// stay asked for (exe).
void Layer::clearAsked() {
    const int16_t sepiaAsked = asked.sepia, saturationAsked = asked.saturation, contrastAsked = asked.contrast;
    asked = {};
    asked.sepia = sepiaAsked, asked.saturation = saturationAsked, asked.contrast = contrastAsked;
    for (Arc& a : asked.arc) a.frames = -1;
    askedMove[0].kind = noMove();
    askedMove[0].frames = askedMove[0].delay = -1.0f;
    forgetAskedCustom();
}

// Kanon.exe 0x1401410f0, CARTAGRA.exe 0x14019d5a0, LUNARiA.exe 0x14013c030, AIR.exe 0x140141230.
bool Layer::anythingAsked() const {
    const Asked& a = asked;
    if (a.init || a.x != kUnset || a.y != kUnset || a.baseX != kUnset || a.baseY != kUnset || a.baseZ != kUnset || a.width != kUnset ||
        a.height != kUnset)
        return true;
    if (a.alphaNow >= 0 || a.alpha >= 0 || a.zoom.x != -1.0f || a.zoom.y != -1.0f || a.scissor[0] != kUnset) return true;
    for (const EndlessRequest& e : a.endless)
        if (e.kind >= 0) return true;
    for (const ShakeRequest& s : a.shake)
        if (s.frames >= 0) return true;
    if (moveAsked(askedMove[0].kind)) return true;
    // (LITBUS_WIN32.exe 0x464d00 knows no moving scissor; the zero of clearAsked() would open its scene again with every text.)
    if (!world_.rules.early && (moveAsked(a.rectMove.kind) || moveAsked(a.rectMove.sizeKind))) return true;
    if (a.wave.state >= 0 || a.arc[0].frames >= 0 || a.arc[1].frames >= 0) return true;
    for (int t : a.turn)
        if (t != kUnset) return true;
    if (a.stop != 0 || a.visible >= 0 || a.sepia >= 0 || a.saturation >= 0 || a.contrast >= 0 || a.fill >= 0) return true;
    if (a.shakeList != kUnset || a.shakeListAgain != kUnset || a.quake[0].type >= 0 || a.quake[1].type >= 0) return true;
    if (a.swing >= 0 || a.swingLimit >= 0 || a.pend[0].frames >= 0 || a.pend[1].frames >= 0 || a.pend[2].frames >= 0) return true;
    if (a.spinFrames >= 0 || askedCustom.id >= 0 || askedCustom2.id >= 0) return true;
    return (a.scissor2[2] >= 0 && a.scissor2[3] >= 0) || a.delay >= 1 || a.negative >= 0;
}

// Kanon.exe 0x1401413b0, CARTAGRA.exe 0x14019d860, LUNARiA.exe 0x14013c2f0, AIR.exe 0x1401414f0. In the exe's order.
void Layer::apply() {
    if (world_.rules.early) return applyEarly();
    const MotionFrame& frame = services().motion;
    const MotionRules& motionRules = services().motionRules;
    Asked& a = asked;
    if (a.init) {
        reset();
        a.init = false;
    }
    const auto take = [](int& from, float& to) {
        if (from != kUnset) to = static_cast<float>(std::exchange(from, kUnset));
    };
    if (a.x != kUnset) place[0].x.put(static_cast<float>(std::exchange(a.x, kUnset)));
    if (a.y != kUnset) place[0].y.put(static_cast<float>(std::exchange(a.y, kUnset)));
    take(a.baseX, baseX), take(a.baseY, baseY), take(a.baseZ, baseZ);
    take(a.width, width), take(a.height, height);

    // A scissor without a height is the number of a shape.
    const auto setScissor = [this](int x, int y, int w, int h) {
        const bool shape = x > 0 && h == 0;
        clipShape = shape ? x : 0;
        if (shape) scissor = {};
        else scissor = {static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h)};
    };
    if (a.scissor[0] != kUnset) {
        setScissor(a.scissor[0], a.scissor[1], a.scissor[2], a.scissor[3]);
        a.scissor.fill(kUnset);
    }

    if (a.alphaNow >= 0) alpha.putAlpha(std::exchange(a.alphaNow, int16_t{-1}), motionRules);
    if (a.alpha >= 0) {
        if (a.alphaWays == 0) {
            alpha.glide(a.alpha, a.alphaFrames, a.alphaEasing);
        } else {
            alpha.swing(a.alpha, a.alphaFrames, a.alphaWays);
            alpha.keep = a.alphaKeep;
        }
        if (a.alphaDelay != 0) alpha.delay = static_cast<float>(a.alphaDelay);
        a.alpha = -1;
        a.alphaFrames = a.alphaDelay = 0;
        a.alphaWays = a.alphaKeep = a.alphaEasing = 0;
    }

    for (size_t i = 0; i < 3; ++i) {
        if (a.turn[i] == kUnset) continue;
        turn[i].set(static_cast<float>(a.turn[i]), 0.0f, 0.0f, frame.skipping ? 0 : a.turnFrames[i]);
        a.turn[i] = kUnset;
        a.turnFrames[i] = 0;
    }
    takeScale(a.zoom);
    if (a.fill >= 0) fill = std::exchange(a.fill, -1);
    for (size_t i = 0; i < 2; ++i) takeShake(a.shake[i], shake[i]);

    MoveRequest& m = askedMove[0];
    if (moveAsked(m.kind)) {
        // Only 20 itself begins a move that starts again (Kanon.exe): 21 to 29 are set like any other and go on as one that does.
        const bool loop = motionRules.moveKinds == MotionRules::MoveKinds::Bits ? (m.kind & 0x80) != 0 : m.kind == 20;
        if (loop) setLoopMove(cut(m.frames), m.x, m.y, a.loopPause);
        else setMove(m.kind, m.x, m.y, cut(m.frames), cut(m.delay));
        m.kind = noMove();
        m.frames = m.delay = -1.0f;
    }
    if (world_.rules.moveKindsFromOne ? a.rectMove.kind != 0 : a.rectMove.kind >= 0) {
        // The kind goes to the position's move (exe slip); this one's is plain, and it starts where the scissor that was asked
        // for lies, not the one there is (exe slip).
        move[0].kind = a.rectMove.sizeKind;
        const auto whole = [](float v) { return static_cast<float>(cut(v)); };
        if (cut(a.rectMove.frames) == 0) {
            a.scissor2 = {cut16(a.rectMove.x), cut16(a.rectMove.y), cut16(a.rectMove.w), cut16(a.rectMove.h)};
        } else {
            const auto start = [&](Move& r, size_t at, float toX, float toY) {
                r.fromX = a.scissor2[at];
                r.fromY = a.scissor2[at + 1];
                r.toX = whole(toX);
                r.toY = whole(toY);
                r.elapsed = 0.0f;
                r.kind = world_.rules.moveKindsFromOne ? 1 : 0;
                r.frames = cut16(a.rectMove.frames);
            };
            start(rectMove.corner, 0, a.rectMove.x, a.rectMove.y);
            start(rectMove.size, 2, a.rectMove.w, a.rectMove.h);
        }
        a.rectMove.kind = a.rectMove.sizeKind = noMove();
        a.rectMove.frames = -1.0f;
    }

    for (size_t i = 0; i < 2; ++i) {
        EndlessRequest& e = a.endless[i];
        if (e.kind == 7) shake[i].setEndless(e.frames, e.count, e.x, -e.y, e.pause, e.motor, e.wave);
        if (e.kind == 1) setLoopMove(e.frames, e.x, e.y, 0);
        e.kind = -1;
    }
    if (a.wave.state >= 0) {
        if (a.wave.frames == 0) {
            wave.fader.finish();
            wave.state = 0;
        } else if (wave.state == 0 || wave.frames != a.wave.frames || wave.from != a.wave.from || wave.to != a.wave.to ||
                   wave.pause != a.wave.pause || wave.runsWhileHeld != a.wave.runsWhileHeld) {
            wave.from = a.wave.from;
            wave.to = a.wave.to;
            wave.pause = a.wave.pause;
            wave.runsWhileHeld = a.wave.runsWhileHeld;
            wave.state = a.wave.state;
            wave.frames = a.wave.frames;
        }
        a.wave.state = -1;
    }
    for (size_t i = 0; i < 2; ++i) {
        if (a.arc[i].frames < 0) continue;
        arc[i] = a.arc[i];
        arc[i].elapsed = 0.0f;
        arc[i].stopAtStart = 0;
        a.arc[i].frames = -1;
    }

    if (a.stop != 0) {
        if (a.stop == 1) letShakesDie();
        else resetShakes();
        scale.breath = scale.swingX = scale.swingY = 0.0f;
        scale.withSine = false;
        if (scale.quake != 0.0f) {
            scale.quake = scale.vibration = 0.0f;  // the pad is not told: it vibrates for as long as it was to (exe)
            scale.now.x = scale.now.y = 1.0f;
        }
        shakeList.stop();
        shakeList.again = false;
        spinFrames = 0;
        for (Turn& t : turn) t.stopSwing();
        a.stop = 0;
        for (Arc& r : arc) {
            const int8_t keep = r.keep;
            r = {};
            r.keep = keep;
        }
    }

    if (a.visible >= 0) visible = std::exchange(a.visible, int8_t{-1}) != 0;
    if (a.sepia >= 0) sepia = static_cast<uint8_t>(std::exchange(a.sepia, int16_t{-1}));
    if (a.saturation >= 0) saturation = static_cast<int16_t>(std::exchange(a.saturation, int16_t{-1}) & 0xff);
    if (a.contrast >= 0) contrast = static_cast<int16_t>(std::exchange(a.contrast, int16_t{-1}) & 0xff);
    if (a.shakeList >= 0) {
        shakeList.set(shakeKeys(a.shakeList), false, static_cast<float>(a.shakeListMotor));
        a.shakeList = kUnset;
    }
    if (a.shakeListAgain >= 0) shakeList.set(shakeKeys(a.shakeListAgain), true);
    if (a.shakeListAgain == -1) shakeList.stop();
    a.shakeListAgain = kUnset;
    a.shakeListMotor = 0;
    for (size_t i = 0; i < 2; ++i) {
        Asked::Quake& q = a.quake[i];
        if (q.type < 0) continue;
        shake[i].setQuake(motionRules, q.type, q.frames, q.size, q.direction, q.runs, q.fadeRuns, static_cast<float>(q.motor));
        q.type = -1;
    }
    const auto swing = [&](float limit) {
        scale.swingX = static_cast<float>(a.swingX) * 0.25f;
        scale.swingY = static_cast<float>(a.swingY) * 0.25f;
        scale.x0 = scale.y0 = a.swingFrom;
        scale.x1 = scale.y1 = a.swingTo;
        scale.withSine = a.swingSine != 0;
        scale.time = 0.0f;
        scale.limit = limit;
        a.swing = -1;
    };
    if (a.swingLimit >= 0) swing(static_cast<float>(std::exchange(a.swingLimit, -1)));
    if (a.swing >= 0) swing(0.0f);
    for (size_t i = 0; i < 3; ++i) {
        Asked::Pend& p = a.pend[i];
        if (p.frames < 0) continue;
        turn[i].pend(p.frames, p.count, p.amount, p.keep);
        p.frames = -1;
    }
    if (a.spinFrames >= 0) {
        spinFrames = static_cast<int16_t>(std::exchange(a.spinFrames, -1));
        spinStart = frame.time;
    }
    for (const int slot : {0, 1}) {
        CustomRequest& c = askedCustomAt(slot);
        if (c.id < 0) continue;
        setCustom(c.id, std::move(c.move), c.data, std::move(c.text), c.waited, c.flag7, c.flag6, slot, c.more);
        c.id = -1;
        c.move.reset();
        c.text.clear();
        c.waited = false;
    }
    if (a.scissor2[2] >= 0 && a.scissor2[3] >= 0) {
        setScissor(a.scissor2[0], a.scissor2[1], a.scissor2[2], a.scissor2[3]);
        a.scissor2.fill(-1);
    }
    if (a.delay > 0) delay = static_cast<float>(std::exchange(a.delay, int16_t{0}));
    if (a.negative >= 0) negative = std::exchange(a.negative, int8_t{-1}) != 0;
}

// Kanon.exe 0x140142bd0, CARTAGRA.exe 0x14019f100, LUNARiA.exe 0x14013da90, AIR.exe 0x140142d30. What is not named here goes
// back to the start or stays, as in the exe: the base point's depth, the offset, the wait, the path; of SHAKELIST only what it
// adds now is taken over, while the list that goes on is the one this layer had (exe slip).
void Layer::copyFrom(const Layer& other) {
    reset();
    for (size_t i = 0; i < 4; ++i) place[i] = other.place[i];
    width = other.width, height = other.height;
    baseX = other.baseX, baseY = other.baseY;
    lastUpdate_ = other.lastUpdate_;
    const auto copyMove = [](Move& to, const Move& from) {
        const int8_t againDelay = to.againDelay;
        to = from;
        to.againDelay = againDelay;
    };
    copyMove(move[0], other.move[0]);
    clipShape = other.clipShape;
    scissor = other.scissor;
    fill = other.fill;
    alpha = other.alpha;
    copyMove(rectMove.corner, other.rectMove.corner);
    copyMove(rectMove.size, other.rectMove.size);
    for (size_t i = 0; i < 2; ++i) {
        const int8_t stopAtStart = arc[i].stopAtStart;
        arc[i] = other.arc[i];
        arc[i].stopAtStart = stopAtStart;
    }
    if (!other.asked.init) {
        askedMove[0] = other.askedMove[0];
        asked.rectMove = other.asked.rectMove;
        for (size_t i = 0; i < 2; ++i) {
            const ShakeRequest old = asked.shake[i];
            asked.shake[i] = other.asked.shake[i];
            if (!world_.rules.copiesWholeRequests) asked.shake[i].wave = old.wave, asked.shake[i].delay = old.delay;
        }
        asked.endless = other.asked.endless;
        asked.loopPause = other.asked.loopPause;
        asked.delay = other.asked.delay;
        asked.turn = other.asked.turn;
        asked.turnFrames = other.asked.turnFrames;
        asked.shakeList = other.asked.shakeList;
        asked.shakeListMotor = other.asked.shakeListMotor;
    }
    wave = other.wave;
    const bool runsWhileHeld = asked.wave.runsWhileHeld;
    asked.wave = other.asked.wave;
    asked.wave.runsWhileHeld = runsWhileHeld;
    shake = other.shake;
    turn = other.turn;
    scale = other.scale;
    scaleMode = other.scaleMode;
    scaleX = other.scaleX, scaleY = other.scaleY;
    scaleCentreX = other.scaleCentreX, scaleCentreY = other.scaleCentreY;
    shakeList.x = other.shakeList.x, shakeList.y = other.shakeList.y;
    shakeList.active = other.shakeList.active;
    if (world_.rules.early) {  // LITBUS_WIN32.exe 0x465e20
        shakeList = other.shakeList;
        asked.arc[0] = other.asked.arc[0];
    }
    spinFrames = other.spinFrames;
    visible = other.visible;
    sepia = other.sepia;
    saturation = other.saturation, contrast = other.contrast;
    negative = other.negative;
    spinStart = other.spinStart;
    endCustom();
    custom = other.custom;
    custom2 = other.custom2;
    customShakeX = other.customShakeX, customShakeY = other.customShakeY;
    copyAskedCustom(other);
}

// ---- A frame of it --------------------------------------------------------------------------------------------------

// Kanon.exe 0x14013e300, CARTAGRA.exe 0x14019a350, LUNARiA.exe 0x140138fd0, AIR.exe 0x14013e310.
void Layer::update() {
    if (world_.rules.early) return updateEarly();
    const MotionFrame& frame = services().motion;
    const MotionRules& motionRules = services().motionRules;
    if (world_.rules.layersGiveAllShapes && world_.clippedAt != frame.time) {
        world_.clippedAt = frame.time;
        world_.somethingClipped = false;
    }
    double dt = frame.firstStep;
    if (lastUpdate_ > 0.0) dt = frame.step;
    if (lastUpdate_ == frame.now) dt = 0.0;
    if (followsSkipping && frame.skipping) {
        if (alpha.keep == 0 || frame.hurrying) alpha.finish();
        wait = 0.0f;
        for (Arc& a : arc) a.cut();
    }
    for (Shake& s : shake) s.step(frame, motionRules);
    shakeList.step(frame);
    bool delayed = false;
    if (delay != 0.0f) {
        if (wave.state == 1) wave.fader.put(wave.from);
        // While a task holds the scene, DELAY neither runs nor holds anything (CARTAGRA.exe).
        if (!motionRules.sceneHoldsAll || !frame.sceneHeld) {
            delay = static_cast<float>(static_cast<double>(delay) - dt);
            if (delay < 0.0f) delay = 0.0f;
            delayed = true;
        }
    }
    lastUpdate_ = frame.now;
    if (wait == 0.0f) {
        const Move::Hold hold = delayed ? Move::Hold::Delayed : Move::Hold::None;
        if (move[0].step(frame, motionRules, dt, followsSkipping, hold, false, place[0])) finishMove();
        if (rectMove.step(frame, motionRules, dt, followsSkipping, delayed, scissor)) finishMove();
        stepLayerArcs(arc, frame, place[0]);
    }
    if (baseFollows) baseX = place[0].x.value(), baseY = place[0].y.value();
    for (Turn& t : turn) t.step(frame, motionRules);
    if (!delayed) scale.step(frame, motionRules);
    if (scale.plain() && !scale.endless() && scale.quake == 0.0f) {
        scaleX = scaleY = 1.0f;
        scaleCentreX = width * 0.5f;
        scaleCentreY = height * 0.5f;
    } else {
        scaleX = scale.now.x;
        scaleY = scale.now.y;
        scaleCentreX = static_cast<float>(cut(scale.now.centreX));
        scaleCentreY = static_cast<float>(cut(scale.now.centreY));
    }
    scaleMode = scale.centreMode;
    alpha.stepOwn(frame, motionRules);
    wave.step(frame, motionRules, alpha);
    if (!delayed) stepCustom();
}

// Its position, in the exes' two orders (the assembly was read for both).
// Kanon.exe 0x140140300, 0x1401405c0; CARTAGRA.exe 0x14019c650, 0x14019c920; LUNARiA.exe 0x14013b190, 0x14013b470; AIR.exe
// 0x1401403b0, 0x140140680.
float Layer::x(bool withShakes) const {
    float v = (((place[0].x.value() + 0.0f) + place[1].x.value()) + place[2].x.value()) + place[3].x.value();
    v = v + offsetX;
    if (world_.rules.layerShakesLast) {
        v = (v - baseX) + shakeList.x;
        if (withShakes) v = v + shakeX();
    } else {
        v = ((v + shakeX()) - baseX) + shakeList.x;
    }
    if (arc[0].frames != 0) v = v + arc[0].x;
    if (arc[1].frames != 0) v = v + arc[1].x;
    return v;
}

float Layer::y(bool withShakes) const {
    float v = (((place[0].y.value() + 0.0f) + place[1].y.value()) + place[2].y.value()) + place[3].y.value();
    v = v + offsetY;
    if (world_.rules.layerShakesLast) {
        v = (v - baseY) + shakeList.y;
        if (withShakes) v = v + shakeY();
    } else {
        v = ((v + shakeY()) - baseY) + shakeList.y;
    }
    if (arc[0].frames != 0) v = v + arc[0].y;
    if (arc[1].frames != 0) v = v + arc[1].y;
    return v;
}

// The region its pictures are cut to: its own rectangle, or its scissor, which moves with it. Scaled or turned it has four
// corners. Kanon.exe 0x14013eef0, CARTAGRA.exe 0x14019af70, LUNARiA.exe 0x140139bb0, AIR.exe 0x14013eea0.
void Layer::prepare() {
    if (world_.rules.early) return prepareEarly();
    update();
    const float screenW = static_cast<float>(world_.width()), screenH = static_cast<float>(world_.height());
    const bool cutsFull = world_.cutsFullLayers != 0;
    const bool fullToo = world_.rules.fullLayersCut;
    float atX = x(), atY = y();  // what the turns and the scale go by, before the base point
    float rx = atX, ry = atY, w = width, h = height;
    if (scissor[2] != 0 && scissor[3] != 0) {
        rx = scissor[0], ry = scissor[1], w = scissor[2], h = scissor[3];
        if (w != screenW || h != screenH) {
            rx = rx + (atX - homeX);
            ry = ry + (atY - homeY);
        }
    }
    const auto isFull = [&] { return w == screenW && h == screenH; };
    const float angle = turn[2].nowAngle;
    const bool turned = std::fmod(angle, 360.0f) != 0.0f;
    bool withCorners = false, uncut = false;
    if (!isFull() || cutsFull || (fullToo && (scaleX != 1.0f || scaleY != 1.0f || spinFrames != 0 || turned))) {
        if (fullToo && isFull() && cutsFull) {
            // Its own movements do not count (CARTAGRA.exe).
            for (size_t i = 0; i < 4; ++i) {
                rx = rx - place[i].x.value();
                ry = ry - place[i].y.value();
            }
            atX = rx, atY = ry;
        }
        const auto makeCorners = [&] {
            corners = {rx, ry, 0.0f, w + rx, ry, 0.0f, rx, h + ry, 0.0f, w + rx, h + ry, 0.0f};
        };
        const auto scaleCorners = [&](float cx, float cy) {
            for (size_t i = 0; i < 12; i += 3) {
                corners[i] = (corners[i] - cx) * scaleX + cx;
                corners[i + 1] = (corners[i + 1] - cy) * scaleY + cy;
            }
        };
        const auto turnCorners = [&](float radians) {
            if (!withCorners) makeCorners();
            const float cx = atX + baseX, cy = atY + baseY;
            const float s = sine(radians), c = cosine(radians);
            for (size_t i = 0; i < 12; i += 3) {
                const float dx = corners[i] - cx, dy = corners[i + 1] - cy;
                corners[i] = (c * dx - dy * s) + cx;
                corners[i + 1] = (dy * c + s * dx) + cy;
            }
            withCorners = uncut = true;
        };
        const auto fromCorners = [&] {
            rx = corners[0], ry = corners[1];
            w = corners[3] - rx, h = corners[7] - ry;
            withCorners = true;
        };
        const auto cutWide = [&] {
            // The height is never cut: it is asked for when the width is still too great (exe).
            if (!world_.rules.zoomedLayersCut || !cutsFull || !(w > screenW)) return;
            corners[3] = corners[9] = screenW + rx;
            w = screenW;
        };
        const bool scaled = scaleX != 1.0f || scaleY != 1.0f;
        if (scaleMode == Zoom::BeforeTurn && scaled) {
            makeCorners();
            scaleCorners(atX + baseX, atY + baseY);
            fromCorners();
            cutWide();
        }
        if (spinFrames != 0) {
            const double rounds = (services().motion.time - spinStart) / static_cast<double>(spinFrames);
            turnCorners((static_cast<float>(rounds * 360.0) * kPi) / 180.0f);
        }
        if (turned) turnCorners((angle * kPi) / 180.0f);
        if (scaleMode != Zoom::BeforeTurn && scaled) {
            if (!withCorners) makeCorners();
            const bool given = scaleMode == Zoom::Given;
            if (given || scaleMode == Zoom::AfterTurn)
                scaleCorners(given ? scaleCentreX : atX + baseX, given ? scaleCentreY : atY + baseY);
            fromCorners();
            cutWide();
        }
        if (fullToo && isFull() && cutsFull && withCorners) {
            if (rx < 0.0f) w = w + rx, rx = 0.0f;
            if (ry < 0.0f) h = h + ry, ry = 0.0f;
            if (!(h <= screenH)) h = screenH;
            if (!(w <= screenW)) w = screenW;
            uncut = true;
        }
    }
    if (!uncut) {
        if (isFull() && (fullToo || !cutsFull)) {
            rx = fullToo && cutsFull ? shakeX() : 0.0f;
            ry = fullToo && cutsFull ? shakeY() : 0.0f;
        } else {
            if (rx < 0.0f) w = w + rx, rx = 0.0f;
            if (ry < 0.0f) h = h + ry, ry = 0.0f;
            if (w != screenW && screenW < static_cast<float>(cut(rx)) + w) w = static_cast<float>(world_.width() - cut(rx));
            if (h != screenH && screenH < static_cast<float>(cut(ry)) + h) h = static_cast<float>(world_.height() - cut(ry));
        }
    }
    clipX = rx, clipY = ry, clipW = w, clipH = h;
    cornersUsed = withCorners;
}

int Layer::alphaNow() const { return wave.state != 0 ? wave.fader.value() : alpha.value(); }

// The alpha is always the layer's own, also while a wave runs (exe).
void Layer::drawFill() {
    if (fill == 0 || !services().canvas) return;
    Canvas& canvas = *services().canvas;
    const Canvas::Solid* solid = canvas.solid(fill);
    const uint32_t rgba = solid ? solid->color : 0;
    alpha.look(services().motion, services().motionRules);
    const uint32_t a = static_cast<uint32_t>(alpha.value()) * (rgba >> 24) / 255;
    const float screenW = static_cast<float>(world_.width()), screenH = static_cast<float>(world_.height());
    float left = x(), top = y(), w = width, h = height;
    if (scissor[2] != 0 && scissor[3] != 0) left = scissor[0], top = scissor[1], w = scissor[2], h = scissor[3];
    // The exe adds +0xd6c, +0xd70 to all but a full-screen one; nothing ever sets them.
    left = std::max(0.0f, left);
    top = std::max(0.0f, top);
    if (w != screenW && w + left > screenW) w = screenW - left;
    if (h != screenH && h + top > screenH) h = screenH - top;
    if (w == 0.0f) w = screenW;
    if (h == 0.0f) h = screenH;
    canvas.clipShape(0, 0, 0, 0, 0);
    canvas.fillRectAtTask(left, top, w, h, a << 24 | (rgba & 0xffffff), 1);
}

// Kanon.exe 0x14013fb00, CARTAGRA.exe 0x14019be10, LUNARiA.exe 0x14013aa00, AIR.exe 0x14013fc20. With layers that only have a
// circle or a rhombus the clip of the others stays what it is, but counts as the layer's from now on (exe).
int Layer::giveTo(Image& image) {
    if (world_.rules.early) return giveToEarly(image);
    DrawParams& p = image.params;
    const auto give = [&](int kind, int cx, int cy, int cw, int ch) {
        // A picture that its layer does not cut gets the empty region.
        if (image.noLayerClip != 0) kind = cx = cy = cw = ch = 0;
        p.clipKind = kind;
        p.clip = {static_cast<int16_t>(cx), static_cast<int16_t>(cy), static_cast<int16_t>(cw), static_cast<int16_t>(ch)};
        p.clipTriangles.clear();
    };
    const auto giveCorners = [&] {
        p.clipTriangles.resize(4);
        for (size_t i = 0; i < 4; ++i) p.clipTriangles[i] = {corners[3 * i], corners[3 * i + 1], corners[3 * i + 2]};
    };
    bool clipped = true;
    const int screenW = world_.width();
    if (clipShape == 3) {
        int radius = (screenW * 198) / 1280;
        if (scaleX != 1.0f || scaleY != 1.0f) radius = cut(static_cast<float>(radius) * scaleX);  // x for both (exe)
        give(3, cut(x() + baseX), cut(y() + baseY), radius, radius);
    } else if (clipShape == 4) {
        const float cx = x() + baseX, cy = y() + baseY;
        const float radius = static_cast<float>((screenW * 150) / 960);
        float px = radius + x(), py = radius + y();
        if (scaleX != 1.0f) px = (px - cx) * scaleX + cx;
        if (scaleY != 1.0f) py = (py - cy) * scaleY + cy;
        give(4, cut(px), cut(py), cut(radius * scaleX), cut(radius * scaleY));
    } else if (clipShape == 0) {
        const auto nothingToCut = [&] {
            if (clipW == 0.0f || clipH == 0.0f) return true;
            if (clipW != static_cast<float>(screenW) || clipH != static_cast<float>(world_.height())) return false;
            if (world_.cutsFullLayers == 0) return true;
            return (x() == 0.0f && y() == 0.0f) || !(shaking() || hasCustom());
        };
        if (cornersUsed) {
            give(11, 0, 0, 0, 0);
            if (image.noLayerClip == 0) {
                // The rectangle is not written here (Kanon.exe), nothing reads it with corners.
                giveCorners();
            }
        } else if (nothingToCut()) {
            if (image.clipFromLayer || world_.somethingClipped) {
                p.clipKind = 0;
                p.clip = {};
                p.clipTriangles.clear();
                image.clipFromLayer = false;
                world_.somethingClipped = false;
            }
            clipped = false;
        } else {
            give(0, cut(clipX), cut(clipY), cut(clipW), cut(clipH));
        }
    } else if (world_.rules.layersGiveAllShapes) {
        give(clipShape, cut(x()), cut(y()), 0, 0);
    } else if (image.clipFromLayer && p.clipKind == 11) {
        giveCorners();  // the exe's image has their address and not a copy
    }
    if (clipped) {
        image.clipFromLayer = true;
        if (world_.rules.layersGiveAllShapes) world_.somethingClipped = true;
    }
    alpha.look(services().motion, services().motionRules);
    if (wave.state != 0) wave.fader.look(services().motion, services().motionRules);
    return alphaNow();
}

// Kanon.exe 0x140142a40, CARTAGRA.exe 0x14019ef20, LUNARiA.exe 0x14013d900, AIR.exe 0x140142ba0. A kept PEND about the x axis
// is waited for all the same (exe).
bool Layer::moving() const {
    if (world_.rules.early) return movingEarly();
    const MotionRules& motionRules = services().motionRules;
    if (turn[0].frames != 0.0f || turn[0].swings >= 1) return true;
    if (turn[1].frames != 0.0f || (turn[1].swings >= 1 && !turn[1].keep)) return true;
    const bool customWaited = custom.move && custom.waited;
    const auto waited = [&](const Move& m) { return moveMode(motionRules, m.kind).waited && m.running(); };
    if (world_.rules.layerWaitsForAllMoves) {
        if (customWaited) return true;
        for (const Move& m : move)
            if (waited(m)) return true;
    } else if (!(hiddenWithCg && world_.lookingAtCg) && visible && moveMode(motionRules, move[0].kind).waited) {
        if (move[0].running() || customWaited) return true;
    }
    for (const Arc& a : arc)
        if (a.frames != 0 && !a.forEver && !a.keep) return true;
    if (turn[2].frames != 0.0f || (turn[2].swings >= 1 && !turn[2].keep)) return true;
    if (scale.frames != 0.0f && scale.keep == 0) return true;
    if (scale.quake != 0.0f || shakesWaited()) return true;
    return shakeList.active && !shakeList.again;
}

// Kanon.exe 0x140147f70, CARTAGRA.exe 0x1401a47e0, LUNARiA.exe 0x1401431a0, AIR.exe 0x1401485e0.
bool Layer::gliding() const {
    if (world_.rules.early)  // LITBUS_WIN32.exe 0x466a20
        return !(hiddenWithCg && world_.lookingAtCg) && visible && move[0].kind < 10 && move[0].running();
    if (world_.rules.layerWaitsForAllMoves) {
        for (const Move& m : move)
            if (!moveMode(services().motionRules, m.kind).again && m.running()) return true;
        return false;
    }
    return !(hiddenWithCg && world_.lookingAtCg) && visible && move[0].kind < 20 && move[0].running();
}

// ---- What the commands call -----------------------------------------------------------------------------------------

// Kanon.exe 0x140143da0, CARTAGRA.exe 0x1401a0970, LUNARiA.exe 0x14013f260, AIR.exe 0x140144510.
void Layer::finishMove() {
    Move& m = move[0];
    if (m.frames != 0) {
        if (asked.x == kUnset) place[0].x.put(m.toX);
        else asked.x = cut(m.toX);
        if (asked.y == kUnset) place[0].y.put(m.toY);
        else asked.y = cut(m.toY);
    }
    m.clear();
}

// Kanon.exe 0x140143cc0 (its callers write the kind), CARTAGRA.exe 0x1401a0840, LUNARiA.exe 0x14013f180, AIR.exe 0x140144420.
void Layer::setMove(int kind, float toX, float toY, int frames, int startDelay) {
    if (!world_.rules.moveKindsFromOne) move[0].kind = static_cast<int16_t>(kind);
    move[0].set(place[0], toX, toY, frames, startDelay);
    if (world_.rules.moveKindsFromOne && frames >= 1) {
        if (kind != 0) move[0].kind = static_cast<int16_t>(kind);
        if (move[0].kind == 0) move[0].kind = 1;
    }
}

// Kanon.exe 0x140143e50, CARTAGRA.exe 0x1401a0a40, LUNARiA.exe 0x14013f310, AIR.exe 0x1401445c0.
void Layer::setLoopMove(int frames, float toX, float toY, int pause) {
    move[0].setAgain(place[0], services().motionRules, toX, toY, frames, pause);
}

namespace {

// What ARC's mode says: 1 and 3 not cut by skipping, 2 for ever, others neither.
void startArc(Arc& arc, int frames, int from, int to, float radiusX, float radiusY, int mode) {
    arc.frames = static_cast<int16_t>(frames);
    arc.forEver = mode == 2;
    arc.keep = static_cast<int8_t>(mode == 1 || mode == 3 ? mode : 0);
    arc.elapsed = 0.0f;
    arc.x = arc.y = 0.0f;
    arc.from = static_cast<float>(from);
    arc.to = static_cast<float>(to);
    arc.radiusX = radiusX;
    arc.radiusY = radiusY;
}

}  // namespace

// Always the first arc: the exe has the slot as an argument and does not use it.
// Kanon.exe 0x140144790, CARTAGRA.exe 0x1401a1380, LUNARiA.exe 0x14013fc50, AIR.exe 0x140144f00.
void Layer::setArc(int frames, int from, int to, float radiusX, float radiusY, int /*slot*/, int mode) {
    Arc& a = arc[0];
    a.forEver = false;
    if (frames == 0) {
        if (from == 0 && to == 0 && radiusX == 0.0f && radiusY == 0.0f) {
            const int8_t stopAtStart = a.stopAtStart;
            a = {};
            a.stopAtStart = stopAtStart;
        }
        const float start = (static_cast<float>(from) * kPi) / 180.0f, end = (static_cast<float>(to) * kPi) / 180.0f;
        place[0].nudge(static_cast<float>(cut(cosine(end) * radiusX - cosine(start) * radiusX)),
                       static_cast<float>(cut(sine(start) * radiusY - sine(end) * radiusY)));
    } else {
        startArc(a, frames, from, to, radiusX, radiusY, mode);
    }
    a.stopAtStart = 0;
}

// Kanon.exe 0x1401449c0, CARTAGRA.exe 0x1401a15d0, LUNARiA.exe 0x14013fe80, AIR.exe 0x140145130.
void Layer::askArc(int frames, int from, int to, float radiusX, float radiusY, int slot, int mode) {
    Arc& a = asked.arc.at(static_cast<size_t>(slot));
    if (frames != 0) {
        startArc(a, frames, from, to, radiusX, radiusY, mode);
    } else {
        a.frames = 0;
        a.forEver = false;
    }
}

// Kanon.exe 0x140144aa0, CARTAGRA.exe 0x1401a16a0, LUNARiA.exe 0x14013ff60, AIR.exe 0x140145210.
void Layer::askEndlessArc(int frames, int from, int to, float radiusX, float radiusY, int slot) {
    askArc(frames, from, to, radiusX, radiusY, slot, 2);
    // LITBUS_WIN32.exe 0x4667a0 keeps "for ever" as the low byte of the frames (exe slip).
    if (world_.rules.early && (frames & 0xff) == 0) asked.arc.at(static_cast<size_t>(slot)).forEver = false;
}

// Kanon.exe 0x140144b40, CARTAGRA.exe 0x1401a1740, LUNARiA.exe 0x14013fff0, AIR.exe 0x1401452b0.
void Layer::askFill(int id) {
    asked.fill = id;
    const Canvas::Solid* solid = services().canvas ? services().canvas->solid(id) : nullptr;
    asked.width = solid && solid->width != 0 ? solid->width : world_.width();
    asked.height = solid && solid->height != 0 ? solid->height : world_.height();
}

// Kanon.exe 0x140144c30, CARTAGRA.exe 0x1401a1830, AIR.exe 0x1401453a0.
void Layer::setWave(int frames, int from, int to, int pause, bool runsWhileHeld) {
    if (frames != 0) {
        wave.pause = static_cast<int16_t>(pause);
        wave.runsWhileHeld = runsWhileHeld;
        wave.state = 1;
        wave.frames = static_cast<int16_t>(frames);
        wave.from = static_cast<int16_t>(from);
        wave.to = static_cast<int16_t>(to);
        return;
    }
    if (wave.state != 0) wave.fader.finish();
    wave.state = 0;
}

// Asked for twice, the second one starts where the first was to go. Kanon.exe 0x140144ca0, CARTAGRA.exe 0x1401a18a0, AIR.exe
// 0x140145410.
void Layer::askZoom(int frames, float sx, float sy, int keep, int cx, int cy, int startDelay, int easing, int mode) {
    ZoomRequest& z = asked.zoom;
    const bool again = z.x != -1.0f && z.y != -1.0f;
    z.frames = static_cast<int16_t>(frames);
    if (z.x != -1.0f) z.fromX = z.x;
    if (z.y != -1.0f) z.fromY = z.y;
    z.x = sx, z.y = sy;
    z.fromCentreX = again ? z.centreX : scaleCentreX;
    z.fromCentreY = again ? z.centreY : scaleCentreY;
    z.delay = startDelay;
    z.keep = static_cast<int16_t>(keep);
    z.easing = static_cast<int16_t>(easing);
    z.centreX = static_cast<float>(cx);
    z.centreY = static_cast<float>(cy);
    z.centreMode = mode == kUnset ? int16_t{-1} : static_cast<int16_t>(world_.rules.zoomCentre(mode));
}

// Kanon.exe 0x140144da0, CARTAGRA.exe 0x1401a19b0, AIR.exe 0x140145520.
void Layer::askQuake(int type, int frames, float size, int direction, int runs, int fadeRuns, float motor, unsigned slot) {
    if (slot >= 2) return;
    const Asked::Quake quake{type, frames, size, direction, runs, fadeRuns, cut(motor)};
    if (size == 0.0f) asked.quake = {quake, quake};
    else asked.quake[slot] = quake;
}

// Kanon.exe 0x140144e90, CARTAGRA.exe 0x1401a1a90, AIR.exe 0x140145600.
void Layer::askSwing(int framesX, int framesY, float from, float to, int sine) {
    asked.swingX = framesX;
    asked.swingY = framesY;
    asked.swingFrom = from;
    asked.swingTo = to;
    asked.swingSine = sine;
    asked.swing = 1;
}

// Kanon.exe 0x140144ed0, CARTAGRA.exe 0x1401a1ad0, AIR.exe 0x140145640.
void Layer::askPend(unsigned axis, int frames, int count, float amount, bool keep) {
    if (axis < 3) asked.pend[axis] = {frames, count, amount, keep};
}

namespace {

int16_t level(float v) {
    const int16_t whole = cut16(v);
    return whole > 0xff ? int16_t{0xff} : whole < 0 ? int16_t{0} : whole;
}

}  // namespace

// Kanon.exe 0x140144f10, CARTAGRA.exe 0x1401a1b10, AIR.exe 0x140145680.
void Layer::askSaturation(float v) { asked.saturation = level(v * 128.0f); }
// Kanon.exe 0x140144f50, CARTAGRA.exe 0x1401a1b50, AIR.exe 0x1401456c0.
void Layer::askContrast(float v) { asked.contrast = level(v * 127.0f + 128.0f); }

}  // namespace nyan::luca
