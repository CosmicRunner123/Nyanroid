#include "nyan/luca/tasks/ev_scroll.hpp"

#include <cmath>
#include <cstdint>

#include "nyan/common/error.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/script.hpp"

// Arithmetic is 32-bit float in the exe's order; where the exe goes through f64 (the run-out, the keys' way per frame)
// the code does, too. Compile with -ffp-contract=off like the pictures' movements.

namespace nyan::luca {

namespace {

constexpr EngineVar kVarSceneRuns{26019};   // 0x65a3: no task holds the scene (Kanon.exe 0x14015f130)
constexpr EngineVar kVarNoScroll{26011};    // 0x659b: the picture stays where it is (CARTAGRA.exe, LUNARiA.exe)

constexpr uint64_t kFast = bits(Key::Ctrl, Key::PadR1);  // 0x100000800: ten times as far
constexpr int kHeldLong = 320;             // ms after which a held cursor key scrolls on
constexpr int kGlideBack = 6;              // frames
constexpr int kZoomGlide = 5;
// Places of the key settings (Keys::assigned): Kanon.exe 0x140521704 and 0x1405217e8 in the list at 0x1405216e4.
constexpr size_t kStickPlace = 8;
constexpr size_t kWheelUpPlace = 65;

TaskList& tasksOf(Engine& engine) {
    if (!engine.tasks || !engine.input || !engine.clock || !engine.files || !engine.images)
        fail("Luca System: the scroll of a picture needs tasks, input, clock, files and pictures");
    return *engine.tasks;
}

// The larger of a finger's movement in this frame and the mean of its last ones.
float larger(float movement, float mean) { return std::abs(movement) < std::abs(mean) ? mean : movement; }

// The second scale as slot 3 leaves it while nothing is zoomed. Kanon.exe 0x14021c7f3. (The exe also writes the
// screen's size to +0x30 and +0x34 of the scale; the port's Zoom has neither.)
void plainScale(Zoom& s, bool afterTurn) {
    s.from = s.to = s.now = {};
    s.elapsed = s.frames = 0.0f;
    s.delay = 0;
    s.centreMode = afterTurn ? Zoom::AfterTurn : Zoom::BeforeTurn;
    s.used = s.thereAndBack = false;
    s.keep = 0;
    s.breath = s.swingX = s.swingY = 0.0f;
    s.time = s.limit = 0.0f;
    s.quake = s.vibration = 0.0f;
}

// The second scale when the picture is given back. Kanon.exe 0x14021c0a1, 0x14021cb96.
void endedScale(Zoom& s) {
    s.breath = s.swingX = s.swingY = 0.0f;
    s.x0 = s.y0 = s.x1 = s.y1 = 0.0f;
    s.time = s.limit = 0.0f;
    s.from = s.to = s.now = {};
    s.elapsed = s.frames = 0.0f;
    s.used = true;
    s.thereAndBack = false;
    s.keep = 0;
}

}  // namespace

EvScrollRules evScrollRulesFor(LucaGame game) {
    EvScrollRules rules;
    const auto older = [&] {
        rules.startFromFile = false;
        rules.hidingKeepsCamera = false;
        rules.pictureMayRefuse = true;
    };
    switch (game) {
        case LucaGame::Kanon:
            break;
        case LucaGame::Harmonia:  // 0x1402110e0, 0x140211200, 0x1402114f0: LUNARiA.exe's; 0x140211a20: Kanon.exe's keys
            older();
            break;
        case LucaGame::SnowGlobe:  // 0x140225350, 0x140225490, 0x140225850, 0x140225f10
            older();
            rules.leaveKeys = 0x0ffffa0f0f007c0f;
            rules.hideWindowNumber = 19;
            rules.stillWithList = true;
            break;
        case LucaGame::Air:
            rules.leaveKeys = 0x0ffffa0f0f007c0f;
            rules.hideWindowNumber = 19;
            break;
        case LucaGame::KousaiToshi:  // 0x140255b00, 0x140255c30, 0x140256000, 0x140256660
        case LucaGame::Cartagra:
        case LucaGame::Lunaria:
            older();
            rules.leaveKeys = 0x0ffffa0f0f007c0f;
            rules.hideWindowNumber = 19;
            rules.plainAfterTurn = game == LucaGame::KousaiToshi;
            break;
        case LucaGame::Loopers:
            // guess: as LUNARiA.exe, not checked in LOOPERS.exe. Data: the functions the first three rules stand in are as long as
            // LUNARiA.exe's (0x1401d8250, 0x1401d8370, 0x1401d8660: 286, 744, 1477 bytes), and not as Kanon.exe's or AIR.exe's.
            older();
            rules.leaveKeys = 0x0ffffa0f0f007c0f;
            rules.hideWindowNumber = 19;
            break;
        case LucaGame::LittleBusters:  // LITBUS_WIN32.exe 0x4cf9b9, 0x4cfa4d
            rules.early = true;
            rules.leaveKeys = 0x0fffffcffff0fca7;
            break;
        case LucaGame::SummerPocketsRB:
            // guess: as CARTAGRA.exe, not checked in SummerPocketsRB.exe. Data: the functions around the start are as long as its (0x140263c40
            // and 0x140263dc0: 371 and 303 bytes; Kanon.exe and AIR.exe have 291 and 321 or 323); the key numbers are of its own list
            // (KeyList::fastestActions).
            older();
            rules.leaveKeys = 0x0ffffa0f0f007c0f;
            rules.hideWindowNumber = 19;
            break;
        case LucaGame::Unknown:
            rules.leaveKeys = 0x0ffffa0f0f007c0f;
            rules.hideWindowNumber = 19;
            break;
    }
    return rules;
}

// Kanon.exe 0x140218690. The base class has the screen's size as the task's own (+0xc70).
EvScroll::EvScroll(Engine& engine) : FiberTask(tasksOf(engine)), engine_(engine), rules_(evScrollRulesFor(engine.game)) {
    for (Fader<float>* fader : {&x_, &y_, &zoom_, &zoomedX_, &zoomedY_}) fader->put(0.0f);
}

// Kanon.exe 0x140218a50.
EvScroll::~EvScroll() = default;

// A value at once; CARTAGRA.exe also forgets a fall that waits, as in every such place of it.
void EvScroll::put(Fader<float>& fader, float value) const {
    fader.put(value);
    if (engine_.motionRules.newFadesDropKeep) fader.forgetFall();
}

// Kanon.exe 0x14003e730.
float EvScroll::read(Fader<float>& fader) const {
    fader.look(engine_.motion, engine_.motionRules);
    return fader.value();
}

float EvScroll::zoom() { return read(zoom_); }
float EvScroll::x() { return read(x_); }
float EvScroll::y() { return read(y_); }

// The picture's centre: CARTAGRA.exe has one for each language and clears all of them in some places, the one of the
// language in use in others; the other exes have one.
void EvScroll::zeroCentreX(Image& picture, bool all) const {
    if (all && picture.world().rules.anchorPerLanguage) picture.centreX.fill(0.0f);
    else picture.centreX[picture.centreIndex()] = 0.0f;
}
void EvScroll::zeroCentreY(Image& picture, bool all) const {
    if (all && picture.world().rules.anchorPerLanguage) picture.centreY.fill(0.0f);
    else picture.centreY[picture.centreIndex()] = 0.0f;
}

// Kanon.exe 0x14015f130.
bool EvScroll::sceneHeld() const {
    if (engine_.script().context().read(kVarSceneRuns) != 0) return false;
    return tasks().anyTask(TaskRule::HoldsScene);
}

// Kanon.exe 0x140218a90, CARTAGRA.exe 0x14027ddd0, LUNARiA.exe 0x140214d10, AIR.exe 0x14021d960.
void EvScroll::reset() {
    if (picture_) end();
    put(x_, 0.0f);
    put(zoomedX_, 0.0f);
    put(y_, 0.0f);
    put(zoomedY_, 0.0f);
    put(zoom_, 0.0f);
    moved_ = glidesBack_ = false;
    scrolls_ = 0;
    minX_ = maxX_ = minY_ = maxY_ = 0.0f;
    startX_ = startY_ = 0.0f;
    zoomAtPinch_ = 0.0f;
    zooming_ = changed_ = zoomByStick = waits = false;  // one write of four bytes in the exe
    savedX_.fill(0.0f);
    savedY_.fill(0.0f);
    savedCentreX_ = savedCentreY_ = 0.0f;
    picture_ = nullptr;
    dragging_ = -1;
}

bool EvScroll::mayScroll(const Image& picture) const { return !rules_.stillWithList || picture.list.next == nullptr; }

// Kanon.exe 0x140218bc0, CARTAGRA.exe 0x14027df50, LUNARiA.exe 0x140214e40, AIR.exe 0x14021da90.
void EvScroll::setTall(Image* picture, int y0) {
    if (rules_.early) return setTallEarly(picture, y0);
    startX_ = 0.0f;
    if (!picture) {
        scrolls_ = 0;
        minY_ = maxY_ = 0.0f;
        end();
        return;
    }
    const float h = static_cast<float>(picture->canvasHeight()) * picture->scaleY;
    minY_ = 0.0f;
    if (static_cast<float>(height) < h && mayScroll(*picture)) {
        picture_ = picture;
        scrolls_ = 2;
        startY_ = 0.0f;
        maxY_ = h - static_cast<float>(height);
        float start = 0.0f;
        if (rules_.startFromFile) {
            start = static_cast<float>(engine_.files->value(FileKind::Images, image_value::kStartY, picture->picture));
            startY_ = start;
        }
        if (y0 != kNone) {
            start = static_cast<float>(y0);
            startY_ = start;
            savedY_[0] = static_cast<float>(-y0);
        }
        picture->cameraY = start;
        put(y_, startY_);
        return;
    }
    scrolls_ = 0;
    maxY_ = 0.0f;
    end();
}

// Kanon.exe 0x140218d10, CARTAGRA.exe 0x14027e080, LUNARiA.exe 0x140214f60, AIR.exe 0x14021dbe0. Both scales the exe
// multiplies the width with are in the code as they are here (the y scale for the test of the viewer and for the way,
// the x scale for "does it scroll").
void EvScroll::setWide(bool keep, Image* picture, int x0) {
    if (!picture) fail("Luca System: a scroll without a picture");
    Image& p = *picture;
    int y0 = kNone;
    if (!keep) {
        // The viewer: what the picture's own place and centre say becomes the scroll's start.
        if (x0 == kNone && mayScroll(p) && static_cast<float>(width) < static_cast<float>(p.canvasWidth()) * p.scaleY) {
            const float own = read(p.place[0].x);
            const float centre = p.centreX[p.centreIndex()];
            put(p.place[0].x, 0.0f);
            zeroCentreX(p, true);
            x0 = static_cast<int>(centre - own);
            if (p.canvasHeight() == height) {
                put(y_, 0.0f);
                put(p.place[0].y, 0.0f);
                zeroCentreY(p, false);
            } else if (!(height < p.canvasHeight())) {
                p.place[1].y = p.place[0].y;
                put(p.place[0].y, 0.0f);
                zeroCentreY(p, true);
            }
        }
        if (static_cast<float>(height) < static_cast<float>(p.canvasHeight()) * p.scaleY && mayScroll(p)) {
            const float own = read(p.place[0].y);
            y0 = rules_.startFromFile
                     ? static_cast<int>(engine_.files->value(FileKind::Images, image_value::kStartY, p.picture))
                     : static_cast<int>(own);
            put(p.place[0].y, 0.0f);
            zeroCentreY(p, false);
            if (static_cast<float>(p.canvasWidth()) * p.scaleY <= static_cast<float>(width)) {
                p.place[1].x = p.place[0].x;
                put(p.place[0].x, 0.0f);
                zeroCentreX(p, true);
            }
        }
    }
    setTall(picture, y0);
    minX_ = 0.0f;
    if (static_cast<float>(p.canvasWidth()) * p.scaleX <= static_cast<float>(width) || !mayScroll(p)) {
        maxX_ = 0.0f;
        return;
    }
    scrolls_ |= 1;
    picture_ = picture;
    startX_ = 0.0f;
    maxX_ = static_cast<float>(p.canvasWidth()) * p.scaleY - static_cast<float>(width);
    p.cameraX = 0.0f;
    if (x0 != kNone) startX_ = static_cast<float>(x0);
    put(x_, startX_);
    savedX_[0] = static_cast<float>(-x0);  // with no start given, too (exe)
}

// open() of Kanon.exe 0x140219010 and AIR.exe 0x14021def0: the picture's four places and its centre go into the scroll.
void EvScroll::takePlaces() {
    Image& p = *picture_;
    const bool bits = engine_.motionRules.moveKinds == MotionRules::MoveKinds::Bits;
    float sumNow = 0.0f, sumEnd = 0.0f;
    for (size_t i = 0; i < 4; ++i) {
        read(p.place[i].x);
        sumNow = sumNow + read(p.place[i].y);
        const Move& m = p.move[i];
        const bool runs = p.stateNow() != -1 && p.visible && (bits ? (m.kind & 0x80) == 0 : m.kind < 20) && m.running();
        float endY;
        if (runs) {
            endY = m.toY;
            savedX_[i] = m.toX;
            savedY_[i] = m.toY;
            p.finishMove();
        } else {
            read(p.place[i].x);
            endY = read(p.place[i].y);
            savedX_[i] = read(p.place[i].x);
            savedY_[i] = read(p.place[i].y);
        }
        sumEnd = endY + sumEnd;
        put(p.place[i].x, 0.0f);
        put(p.place[i].y, 0.0f);
    }
    savedCameraY_ = p.cameraY;
    const auto fromFile = [&] { return engine_.files->value(FileKind::Images, image_value::kStartY, p.picture); };
    startY_ = static_cast<float>(fromFile()) - sumEnd;
    const float now = static_cast<float>(fromFile()) - sumNow;
    put(y_, now);
    p.cameraY = now;
    savedCentreX_ = p.centreX[p.centreIndex()];
    savedCentreY_ = p.centreY[p.centreIndex()];
    put(p.place[4].x, 0.0f);
    put(p.place[4].y, 0.0f);
    zeroCentreX(p, true);
    zeroCentreY(p, true);
}

// open() of LUNARiA.exe 0x140215250 and CARTAGRA.exe 0x14027e450.
void EvScroll::takePlacesOld() {
    Image& p = *picture_;
    const bool bits = engine_.motionRules.moveKinds == MotionRules::MoveKinds::Bits;
    float sumX = 0.0f, sumY = 0.0f;
    for (size_t i = 0; i < 4; ++i) {
        const Move& m = p.move[i];
        const bool runs = p.stateNow() != -1 && p.visible && (bits ? (m.kind & 0x80) == 0 : m.kind < 20) && m.running();
        float x, y, keptY;
        if (runs) {
            x = m.toX;
            y = m.toY;
            savedX_[i] = x;
            keptY = m.toY;
        } else {
            x = read(p.place[i].x);
            y = read(p.place[i].y);
            savedX_[i] = read(p.place[i].x);
            keptY = read(p.place[i].y);
        }
        sumY = sumY + y;
        sumX = sumX + x;
        savedY_[i] = keptY;
        put(p.place[i].x, 0.0f);
        put(p.place[i].y, 0.0f);
    }
    const size_t c = p.centreIndex();
    const float x = (read(p.place[4].x) - sumX) + p.centreX[c];
    put(x_, x);
    startX_ = x;
    const float y = (read(p.place[4].y) - sumY) + p.centreY[c];
    put(y_, y);
    startY_ = y;
    savedCentreX_ = p.centreX[c];
    savedCentreY_ = p.centreY[c];
    put(p.place[4].x, 0.0f);
    put(p.place[4].y, 0.0f);
    zeroCentreX(p, true);
    zeroCentreY(p, true);
}

// Kanon.exe 0x140219010, CARTAGRA.exe 0x14027e450, LUNARiA.exe 0x140215250, AIR.exe 0x14021def0.
void EvScroll::open(int mode) {
    if (rules_.early) return openEarly(mode);
    if (state() == State::Started && (!parent() || ignoresParent || startedWithParents())) return;
    if (tasks().anyTask(TaskRule::NoPictureLook)) return;
    look_ = mode;
    if (rules_.pictureMayRefuse) {
        noScroll_ = false;
        if (picture_) {
            // (Both exes also have a switch here that nothing sets: LUNARiA.exe 0x1416d605f, CARTAGRA.exe 0x1417c18bf.)
            noScroll_ = mode == 1 && (picture_->flag1288 == 0 || engine_.script().context().read(kVarNoScroll) != 0);
            if (look_ == 1 && !noScroll_) rules_.hidingKeepsCamera ? takePlaces() : takePlacesOld();
            moved_ = true;
        }
    } else if (mode == 1 && !noScroll_ && picture_) {
        rules_.hidingKeepsCamera ? takePlaces() : takePlacesOld();
    }
    start();

    // A finger that is down or has tapped is not a tap for anybody else.
    Pointers& fingers = engine_.input->pointers;
    for (int i = 0; i < 2; ++i) {
        if (fingers[i].down || fingers[i].tap) fingers[i].usedTap = true;
    }
    if (look_ == 1) engine_.images->lookingAtCg = true;
    else if (look_ == 0) changed_ = true;
    put(zoom_, 0.0f);
    zoomAtPinch_ = 0.0f;
    // The mouse cursor goes while the picture is looked at (Kanon.exe 0x1402857b0 with 1, written out).
    cursorWasOff_ = engine_.input->mouse.cursorMode != 0 || !fingers.isMouse;
    engine_.input->setCursor(1);
}

// Slot 14, Kanon.exe 0x1402195f0 (the same in the other three): the cursor key down, which hides the window, is nobody's
// while it is held.
// (The exe also sets a mark for a second stick, 0x141074448. Only the keys' own step 0x14014ac70 looks at it, to clear it.)
void EvScroll::onStart() {
    if (rules_.early) return;
    Keys& keys = engine_.input->keys;
    keys.used |= keys.held & bit(Key::Down);
    runOutX_ = runOutY_ = 0.0f;
}

// The arithmetic of slot 3 for a zoom below 0, Kanon.exe 0x14021c3ac to 0x14021c745. The exe asks the zoom's fader between
// the two position faders; all are stepped by then, so the order doesn't show.
EvScroll::ZoomedOut EvScroll::zoomedOut(int width, int height, int w, int h, float x, float zoom, float y, float startX,
                                        int zoomCentreX, int zoomCentreY, float shiftX, float shiftY) {
    const float placeX = (zoom + 1.0f) * (-x - shiftX);
    const float placeY = (zoom + 1.0f) * (-y - shiftY);
    float a = static_cast<float>(width) / static_cast<float>(w);   // the whole width fits at this scale
    const float b = static_cast<float>(height) / static_cast<float>(h);
    float c = b;
    if (a < 1.0f) c = b <= 1.0f ? b : 1.0f;
    float cx = static_cast<float>(w / 2);
    float cy = static_cast<float>(h / 2);
    const auto centre = [&] {
        if (zoomCentreX > -1 && zoomCentreY > -1) {
            cx = static_cast<float>(zoomCentreX) * a;
            cy = static_cast<float>(zoomCentreY) * a;
            return;
        }
        if (a < 1.0f) {
            if (c < 1.0f) {
                if (a <= c) {
                    cx = 0.0f;
                    cy = static_cast<float>(height) - static_cast<float>(h) * a;
                    if (static_cast<float>(h) * a < static_cast<float>(height)) cy = (cy / (1.0f - a)) * 0.5f;
                } else {
                    cy = 0.0f;
                    cx = static_cast<float>(width) - static_cast<float>(w) * c;
                    const bool narrow = static_cast<float>(w) * c < static_cast<float>(width);
                    a = c;
                    if (narrow) cx = (cx / (1.0f - c)) * 0.5f;
                }
                return;
            }
            if (c == 1.0f) {
                cy = static_cast<float>(height / 2);
                cx = 0.0f;
                return;
            }
        }
        if (a == 1.0f && c < 1.0f) {
            cy = 0.0f;
            cx = static_cast<float>(width / 2);
            a = c;
            return;
        }
        if (a < 1.0f && c < 2.0f) {
            cx = startX;
            cy = static_cast<float>(height) - static_cast<float>(h) * a;
            return;
        }
        if (c < a) {
            cy = 0.0f;
            a = c;
            return;
        }
        if (width < w) return;
        cx = 0.0f;
    };
    centre();

    const float scale = zoom * (1.0f - a) + 1.0f;
    return {placeX, placeY, cx, cy, scale};
}

// Slot 3, Kanon.exe 0x14021c2a0, LUNARiA.exe 0x1402184a0 (the same code), AIR.exe 0x1402211e0, CARTAGRA.exe 0x140281a20
// (the same but for the names of what it calls).
void EvScroll::prepareDraw() {
    if (rules_.early) return prepareDrawEarly();
    for (Fader<float>* fader : {&x_, &y_, &zoom_, &zoomedX_, &zoomedY_}) fader->stepOwn(engine_.motion, engine_.motionRules);
    if (!picture_) return;
    if (!moved_ && !changed_ && !glidesBack_) return;
    if (noScroll_) return;
    Image& p = *picture_;

    if (0.0f <= read(zoom_)) {
        p.setPlace3(0.0f, 0.0f);
        p.cameraX = read(x_);
        put(p.place[0].x, 0.0f);
        p.cameraY = read(y_);
        put(p.place[0].y, 0.0f);
        plainScale(p.scale2, rules_.plainAfterTurn);
        return;
    }

    // Zoomed out: the picture shrinks about a point that keeps it on the screen.
    const ZoomedOut out = zoomedOut(width, height, p.canvasWidth(), p.canvasHeight(), read(x_), read(zoom_), read(y_), startX_,
                                    zoomCentreX_, zoomCentreY_, shiftX_, shiftY_);
    p.cameraX = 0.0f;
    put(p.place[0].x, 0.0f);
    p.cameraY = 0.0f;
    put(p.place[0].y, 0.0f);
    p.setPlace3(out.placeX, out.placeY);
    Zoom& s = p.scale2;
    s.from.centreX = s.to.centreX = s.now.centreX = out.centreX;
    s.from.centreY = s.to.centreY = s.now.centreY = out.centreY;
    s.from.x = s.from.y = s.to.x = s.to.y = s.now.x = s.now.y = out.scale;
    s.breath = s.swingX = s.swingY = 0.0f;
    s.x0 = s.y0 = s.x1 = s.y1 = 0.0f;
    s.time = s.limit = 0.0f;
    s.elapsed = s.frames = 0.0f;
    s.used = true;
    s.thereAndBack = false;
    s.keep = 0;
    moved_ = false;
}

// ---- MAIN -------------------------------------------------------------------------------------------------------------

// What keys, stick and finger want of this frame. keyX, keyY: the keys' and the stick's part before it is made a way
// per frame. Kanon.exe 0x1402197e7 to 0x14021a2c4.
bool EvScroll::readMovement(float& dx, float& dy, float& keyX, float& keyY) {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& fingers = input.pointers;
    Pointer& f0 = fingers[0];
    const Pointer& f1 = fingers[1];
    const float w = static_cast<float>(width);
    const auto fast = [&] { return (~keys.used & keys.held & kFast) != 0; };
    // A cursor key: one pixel at the press, then nothing for 320 ms, then a 1280th of the width in every frame; ten times
    // that with Ctrl or R1.
    const auto arrow = [&](Key key, float sign, float& out) {
        if ((~keys.used & keys.pressed & bit(key)) != 0) {
            out = sign;
            if (fast()) out = (w * (sign * 10.0f)) / 1280.0f;
            return true;
        }
        if (keys.heldFor(bit(key)) < kHeldLong || (~keys.used & keys.held & bit(key)) == 0) return false;
        out = (w * (fast() ? sign * 10.0f : sign)) / 1280.0f;
        return true;
    };

    if (picture_ && scrolls_ >= 1 && scrolls_ <= 3) {
        if ((~keys.used & keys.held & bit(Key::PadY)) == 0) {
            bool byKey = false;
            if (look_ == 1) {
                // The stick sideways, when the picture only goes up and down, ends the look.
                if ((~keys.used & keys.pressed & bits(Key::StickLeft, Key::StickRight)) != 0 && scrolls_ == 2) return false;
            } else if (look_ == 0) {
                if ((scrolls_ & 2) != 0 && arrow(Key::Up, -1.0f, keyY)) byKey = true;
                else if ((scrolls_ & 2) != 0 && arrow(Key::Down, 1.0f, keyY)) byKey = true;
                else if ((scrolls_ & 1) != 0 && (arrow(Key::Left, -1.0f, keyX) || arrow(Key::Right, 1.0f, keyX))) byKey = true;
            }
            if (!byKey) {
                const int range = (width * 6) / 1280;
                keyX = keys.stickXUsed ? 0.0f : keys.stickXIn(range);
                keyY = keys.stickYUsed ? 0.0f : keys.stickYIn(range);
            }
            const double units = engine_.clock->unitsPerFrame();
            dx = static_cast<float>(static_cast<double>(keyX) * units);
            dy = static_cast<float>(static_cast<double>(keyY) * units);
        }

        const bool oneFinger = !f1.down || f1.used;
        const auto mostly = [&](bool sideways) {
            // The finger goes more this way than the other.
            const float mx = f0.used ? 0.0f : larger(f0.movement.x, f0.mean.x);
            const float my = f0.used ? 0.0f : larger(f0.movement.y, f0.mean.y);
            return sideways ? std::abs(my) < std::abs(mx) : std::abs(mx) < std::abs(my);
        };
        const auto dragged = [&](bool sideways) {
            const float way = sideways ? f0.drag.x - f0.previousDrag.x : f0.drag.y - f0.previousDrag.y;
            return f0.down && !f0.used && !f0.usedDrag && way != 0.0f;
        };
        const auto drag = [&](bool sideways, float& out) {
            if (!oneFinger) return;
            if ((scrolls_ & (sideways ? 1 : 2)) == 0 && !mostly(sideways)) return;
            if (!dragged(sideways)) return;
            bool sure = false;
            if (!f0.usedFlick) {
                const float mx = larger(f0.movement.x, f0.mean.x), my = larger(f0.movement.y, f0.mean.y);
                const float along = sideways ? mx : my, across = sideways ? my : mx;
                sure = !(std::abs(along) < std::abs(across)) && (sideways ? f0.earlyFlick.x : f0.earlyFlick.y) != 0.0f;
            }
            // The viewer takes the picture along only once the finger has rested on it, or flicks it.
            if (!sure && !f0.steady && look_ == 0) return;
            dragging_ = 0;
            fingers.hold();
            float way = 0.0f;
            if (f0.down && !f0.used && !f0.usedDrag) way = sideways ? f0.drag.x - f0.previousDrag.x : f0.drag.y - f0.previousDrag.y;
            out = -way;
        };
        drag(true, dx);
        drag(false, dy);

        // Zoomed in (the zoom never gets above 0, so this stays unused): the finger moves the zoomed place.
        if (0.0f < read(zoom_)) {
            if (oneFinger && dragged(true)) {
                keyX = -(f0.drag.x - f0.previousDrag.x);
                if (f0.steady) dragging_ = 0;
            }
            dx = keyX;
            dy = keyY;
            if ((~keys.used & keys.held & bit(Key::PadY)) == 0 && oneFinger && dragged(false)) {
                dy = -(f0.drag.y - f0.previousDrag.y);
                if (f0.steady) dragging_ = 0;
            }
        }
    }
    return true;
}

// The picture runs on after the finger and slows down by a 1280th of the width per frame. Kanon.exe 0x14021a2f5.
float EvScroll::runOut(float& speed, float moved) const {
    const float old = speed;
    const double slower = (static_cast<double>(width) * engine_.clock->unitsPerFrame()) / 1280.0;
    if (0.0f < old) {
        speed = static_cast<float>(static_cast<double>(old) - slower);
        if (speed <= 0.0f) speed = 0.0f;
        return old;
    }
    if (old < 0.0f) {
        speed = static_cast<float>(slower + static_cast<double>(old));
        if (0.0f <= speed) speed = 0.0f;
        return old;
    }
    return moved;
}

// Kanon.exe 0x14021a480 to 0x14021b17f.
bool EvScroll::scroll(float dx, float dy) {
    bool scrollsNow = false;
    // The picture is marked as one whose second scale counts (Image::leadsQuake).
    if (scrolls_ == 1 || scrolls_ == 3) {
        scrollsNow = true;
        if (!picture_) return false;  // the exe writes to it unasked
        picture_->leadsQuake = true;
        if (read(zoom_) <= 0.0f) {
            if (dx == 0.0f) {
                if (changed_) {
                    // At rest: on a whole pixel.
                    const float v = read(x_);
                    put(x_, v - (v - static_cast<float>(static_cast<int>(v))));
                    picture_->setPlace3(0.0f, 0.0f);
                }
            } else {
                changed_ = true;
                put(x_, read(x_) + dx);
                if (read(x_) < minX_) put(x_, minX_);
                if (maxX_ < read(x_)) put(x_, maxX_);
            }
        }
    }
    bool zoomed = scrolls_ != 2 && scrolls_ != 3;
    if (scrolls_ == 2 || scrolls_ == 3) {
        scrollsNow = true;
        if (!picture_) return false;
        picture_->leadsQuake = true;
        zoomed = true;
        if (read(zoom_) <= 0.0f) {
            if (dy == 0.0f) {
                if (changed_) {
                    const float v = read(y_);
                    put(y_, v - (v - static_cast<float>(static_cast<int>(v))));
                }
            } else {
                // The picture's own first place counts along for the limits.
                changed_ = true;
                Fader<float>& own = picture_->place[0].y;
                const float v = read(y_);
                put(y_, (v + dy) - read(own));
                if (read(y_) < minY_) put(y_, minY_);
                if (maxY_ < read(y_)) put(y_, maxY_);
                const float back = read(y_);
                put(y_, read(own) + back);
            }
        }
    }
    // Zoomed in (unused, see readMovement): the place inside the zoomed picture.
    if (zoomed && picture_ && 0.0f < read(zoom_)) {
        if (dx != 0.0f) {
            put(zoomedX_, read(zoomedX_) + dx);
            if (read(zoomedX_) < 0.0f) put(zoomedX_, 0.0f);
            const float most = static_cast<float>(picture_->canvasWidth()) * (read(zoom_) + 1.0f) - static_cast<float>(width);
            if (most < read(zoomedX_)) put(zoomedX_, most);
        }
        if (dy != 0.0f) {
            put(zoomedY_, read(zoomedY_) + dy);
            if (read(zoomedY_) < 0.0f) put(zoomedY_, 0.0f);
            const float most = static_cast<float>(picture_->canvasHeight()) * (read(zoom_) + 1.0f) - static_cast<float>(height);
            if (most < read(zoomedY_)) put(zoomedY_, most);
        }
    }
    return scrollsNow;
}

// Two fingers, in the viewer. Kanon.exe 0x14021b17f to 0x14021b7b1.
void EvScroll::pinch(bool scrollsNow) {
    Pointers& fingers = engine_.input->pointers;
    Pointer& f0 = fingers[0];
    const Pointer& f1 = fingers[1];
    const auto pinched = [&] { return fingers.pinch(300.0f, 200.0f, 10.0f); };

    if (look_ == 0 && f0.down && !f0.used && f1.down && !f1.used && scrolls_ >= 1 && scrolls_ <= 3) {
        if (f0.pressed || f1.pressed) {
            if (zoomAtPinch_ == 0.0f) {
                zoomedX_ = x_;
                zoomedY_ = y_;
            }
            zoomAtPinch_ = read(zoom_);
            zooming_ = true;
        }
        if (pinched() == 0.0f) return;
        const float from = zoomAtPinch_;
        changed_ = true;
        put(zoom_, pinched() + from);
        const auto keepAbove = [&] {
            // Not smaller than the whole picture; without anything to scroll, not at all.
            if (!scrollsNow) {
                put(zoom_, 0.0f);
                return false;
            }
            if (read(zoom_) < -1.0f) {
                put(zoom_, -1.0f);
                zoomAtPinch_ = -pinched() - 1.0f;
            }
            return true;
        };
        bool top = true;
        if (from < 0.0f) top = keepAbove();
        else if (from == 0.0f && read(zoom_) < 0.0f) top = keepAbove();
        if (top && 0.0f < read(zoom_)) {
            put(zoom_, 0.0f);
            zoomAtPinch_ = -pinched();
        }
        // The two fingers are no drag and no flick for anybody else.
        if (f0.down || f0.tap) f0.usedDrag = true;
        fingers.useFlick();
        return;
    }
    if (zooming_ && (!f0.down || f0.used)) {
        if (picture_) picture_->setPlace3(0.0f, 0.0f);
        zooming_ = false;
        zoomAtPinch_ = read(zoom_);
    }
}

// The pad's Y with the stick, the wheel, PageUp and PageDown. Kanon.exe 0x14021b7b1 to 0x14021b913.
void EvScroll::zoomByKeys() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const uint64_t held = ~keys.used & keys.held;
    float by = 0.0f;
    if (zoomByStick && (held & bit(Key::PadY)) != 0) {
        const float stick = keys.stickYUsed ? 0.0f : keys.stickYIn(1);
        by = -stick / 5.0f;
    }
    if (input.mouse.wheel != 0) by = static_cast<float>(input.mouse.wheel) / 6.0f;
    if ((held & bit(Key::PageUp)) != 0) by = -0.1f;
    if ((held & bit(Key::PageDown)) != 0) by = 0.1f;
    else if (by == 0.0f) return;

    if (!zooming_) {
        zooming_ = changed_ = true;
        zoomAtPinch_ = read(zoom_);
    }
    float to = read(zoom_) + by;
    if ((0.0f <= zoomAtPinch_ && (zoomAtPinch_ != 0.0f || 0.0f <= to)) || scrolls_ == 0) {
        to = 0.0f;
    } else {
        const float low = -1.0f <= to ? to : -1.0f;
        to = low <= 0.0f ? low : 0.0f;
    }
    zoom_.look(engine_.motion, engine_.motionRules);
    if (!zoom_.busy() || zoom_.to != to) zoom_.glide(to, kZoomGlide, 0);
}

// The picture gets back what open() took. Kanon.exe 0x14021beba (MAIN) and 0x14021ca22 (slot 25).
void EvScroll::givePictureBack(bool endMoves, float cameraY) {
    Image& p = *picture_;
    if (endMoves) p.finishMove();
    p.setPlace3(0.0f, 0.0f);
    p.cameraY = cameraY;
    p.cameraX = 0.0f;
    for (size_t i = 0; i < 4; ++i) {
        put(p.place[i].x, savedX_[i]);
        put(p.place[i].y, savedY_[i]);
    }
    if (p.world().rules.anchorPerLanguage) {
        // CARTAGRA.exe 0x140282230: the first two languages' centres, not the third's.
        p.centreX[0] = p.centreX[1] = savedCentreX_;
        p.centreY[0] = p.centreY[1] = savedCentreY_;
    } else {
        p.centreX[0] = savedCentreX_;
        p.centreY[0] = savedCentreY_;
    }
    endedScale(p.scale2);
}

// Slot 12, Kanon.exe 0x140219620, LUNARiA.exe 0x140215850 (the same but for the rules), AIR.exe 0x14021e4c0 (compiled
// differently; compared by its differences), CARTAGRA.exe 0x14027eab0 (compared but for the pinch and the zoom keys,
// which were not read there).
void EvScroll::main() {
    if (rules_.early) return mainEarly();
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& fingers = input.pointers;
    Pointer& f0 = fingers[0];
    Pointer& f1 = fingers[1];

    takesInput = true;
    tasks().findActive();
    keys.used |= keys.held & bits(Key::StickUp, Key::StickDown);
    glidesBack_ = false;

    bool byKeys = false;  // ended by a key: what is held is used up
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        if (waits || (look_ != 0 && sceneHeld())) continue;
        // (The exe notes here and below that somebody has asked for the fingers, 0x1416324c8 and c9; nothing in the port
        // needs that.)
        // A second finger: the first one's movement is no flick.
        if (f1.down && !f1.used && (f0.down || f0.tap || f0.flick.x != 0.0f || f0.flick.y != 0.0f)) f0.usedFlick = true;
        // The viewer's picture is still on its way in.
        if (picture_ && look_ == 0) {
            Place& fifth = picture_->place[4];
            fifth.x.look(engine_.motion, engine_.motionRules);
            bool busy = fifth.x.busy();
            if (!busy) {
                fifth.y.look(engine_.motion, engine_.motionRules);
                busy = fifth.y.busy();
            }
            if (busy) continue;
        }

        float dx = 0.0f, dy = 0.0f, keyX = 0.0f, keyY = 0.0f;
        if (!noScroll_) {
            if (!readMovement(dx, dy, keyX, keyY)) {
                byKeys = true;
                break;
            }
        }
        if (!f0.down || f0.used) dragging_ = -1;
        if (dragging_ < 0) {
            dy = runOut(runOutY_, dy);
            dx = runOut(runOutX_, dx);
        } else {
            runOutX_ = -(f0.used ? 0.0f : larger(f0.movement.x, f0.mean.x));
            runOutY_ = -(f0.used ? 0.0f : larger(f0.movement.y, f0.mean.y));
        }
        const bool scrollsNow = scroll(dx, dy);
        pinch(scrollsNow);
        zoomByKeys();

        // Only the look from the scenario ends by itself.
        if (look_ != 1 || sceneHeld()) continue;
        if (fingers.tapped(0) || fingers.tapped(1)) {
            if (!fingers.isMouse) cursorWasOff_ = true;
            fingers.use(0);
            fingers.use(1);
            break;
        }
        const Mouse& mouse = input.mouse;
        const uint64_t pressed = ~keys.used & keys.pressed;
        const bool quiet = engine_.motion.replay >= 1 || engine_.motion.quiet;
        const bool noKey = (pressed & rules_.leaveKeys) == 0 && (zoomByStick || (pressed & bit(Key::PadY)) == 0) &&
                           (pressed & bits(Key::Right, Key::Left)) == 0 && (pressed & bits(Key::Up, Key::Down)) == 0 &&
                           (!mouse.right.pressed || mouse.right.used) && (!mouse.middle.pressed || mouse.middle.used) &&
                           (scrolls_ != 0 || (pressed & bit(Key::PageUp)) == 0) && (pressed & bit(Key::PageDown)) == 0;
        if (noKey) {
            // The wheel towards the player shows the window again when the wheel is set to hide it and nothing is zoomed.
            const bool wheelEnds = keys.assigned[kWheelUpPlace] == rules_.hideWindowNumber && read(zoom_) == 0.0f && 0 < mouse.wheel;
            if (!wheelEnds) {
                const bool sticksUpDown = (pressed & bits(Key::StickUp, Key::StickDown)) != 0;
                const bool anyStick = (pressed & bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight)) != 0;
                const bool stickScrolls = picture_ && keys.assigned[kStickPlace] != rules_.hideWindowNumber && !noScroll_;
                if ((((scrolls_ & 2) != 0 && !noScroll_) || !sticksUpDown) && (stickScrolls || !anyStick) && !quiet) continue;
            }
        }
        // Ctrl alone (skipping) doesn't end it, unless the script runs through.
        if ((pressed & bit(Key::Ctrl)) != 0 && !quiet) continue;
        if ((pressed & bit(Key::Decide)) != 0) cursorWasOff_ = true;
        input.mouse.useAll();
        input.mouse.ignorePosition = true;
        byKeys = true;
        break;
    }
    if (byKeys) keys.used |= keys.held;

    // Back to where it was, in six frames.
    if (changed_ && (read(x_) != startX_ || read(y_) != startY_ || read(zoom_) != 0.0f)) {
        if (picture_) {
            x_.glide(startX_, kGlideBack, 0);
            y_.glide(startY_, kGlideBack, 0);
            if (read(zoom_) != 0.0f) {
                zoom_.glide(0.0f, kGlideBack, 0);
                zoomedX_.glide(startX_, kGlideBack, 0);
                zoomedY_.glide(startX_, kGlideBack, 0);  // the x start for y, too (exe)
            }
        }
        changed_ = false;
        glidesBack_ = true;
        for (;;) {
            bool busy = false;
            for (Fader<float>* fader : {&x_, &y_, &zoom_}) {
                fader->look(engine_.motion, engine_.motionRules);
                if (fader->busy()) {
                    busy = true;
                    break;
                }
            }
            if (!busy) break;
            Fiber::yield();
        }
    }
    if (picture_ && !noScroll_) givePictureBack(true, rules_.hidingKeepsCamera ? savedCameraY_ : 0.0f);
    engine_.images->lookingAtCg = false;
    if (!cursorWasOff_) input.setCursor(0);
    else input.hideCursor();
    cursorWasOff_ = false;
}

// Slot 25, Kanon.exe 0x14021ca00, CARTAGRA.exe 0x140282230, LUNARiA.exe 0x140218c00, AIR.exe 0x1402219b0: ended from
// outside. It lets go of the picture.
void EvScroll::onEnd() {
    if (rules_.early) return onEndEarly();
    if (picture_) {
        if (!noScroll_) givePictureBack(false, 0.0f);
        put(zoom_, 0.0f);
        zoomAtPinch_ = 0.0f;
        put(x_, 0.0f);
        put(zoomedX_, 0.0f);
        put(y_, 0.0f);
        put(zoomedY_, 0.0f);
        startX_ = startY_ = 0.0f;
        scrolls_ = 0;
        changed_ = false;
        picture_ = nullptr;
    }
    engine_.images->lookingAtCg = false;
    if (!cursorWasOff_) engine_.input->setCursor(0);
    cursorWasOff_ = false;
}

}  // namespace nyan::luca
