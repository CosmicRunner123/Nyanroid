// Effects of Little Busters! English Edition that live in states: tasks/litbus_states.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_states.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace {

constexpr int kMiddle = Image::kMiddle;
constexpr uint32_t kBlack = 0, kWhite = 0xffffff;
constexpr float kPi = std::numbers::pi_v<float>;
constexpr int kSmoke = 0x6570;

constexpr int kVarLift = 0x406, kVarRoomPicture = 0x1f41;

float absSine(float angle) { return std::fabs(sineOf(angle)); }

// Smoke as wide as one and a half screens, which drifts to the left for 43 seconds.
void placeSmoke(Image& smoke, int height) {
    smoke.setSize(1920, height);
    smoke.setPlace(0, 0);
}

}  // namespace

// ---- cLaser

namespace {
constexpr int kBeamDown = 90;       // below the middle
constexpr float kFallY = 589.0f;    // where the fall leads
}  // namespace

LitbusLaser::LitbusLaser(Engine& engine) : LitbusStateEffect(engine), list_(engine) {}

void LitbusLaser::filesAhead(OperandReader& in, FileList& list) {
    if (in.i16() == 0) listFiles(list);
}

void LitbusLaser::put(int frames) {
    for (Image* image : {core_, shine_}) {
        showAs(*image, frames, 0, 0);
        image->setMiddle(engine_.width / 2, engine_.height / 2 + kBeamDown);
        image->setSize(image->canvasWidth(), image->canvasHeight());
    }
}

void LitbusLaser::startWithMode(int state) {
    state_ = state;
    if (jumping()) return;
    if (!startedWithParents()) start();
    else if (state == 2 && core_ && shine_) put(0);
    if (!script().restoringOrLoaded()) hold();  // a loaded story runs or stands as it did
}

void LitbusLaser::listFiles(FileList& list) {
    for (const int id : {0xcb, 0x656e, 0x656f}) list.add(FileKind::Images, id);
}

void LitbusLaser::swell(int64_t passed) {
    float q = 1.0f - absSine(static_cast<float>(60 - passed) * kPi / 120.0f);
    for (int i = 0; i < 2; ++i) q = 1.0f - absSine((1.0f - q) * kPi * 0.5f);
    const int w = core_->canvasWidth(), h = core_->canvasHeight();
    const int width = static_cast<int>(static_cast<float>(w * 9) * q + static_cast<float>(w));
    const int height = static_cast<int>(static_cast<float>(h * 7) * q + static_cast<float>(h));
    for (Image* image : {core_, shine_}) {
        image->setSize(width, height);
        image->setPlaceMixed(engine_.width / 2 - static_cast<int>(image->width) / 2,
                             static_cast<float>(engine_.height / 2 - static_cast<int>(image->height) / 2 + kBeamDown) + q * 560.0f);
    }
}

void LitbusLaser::main() {
    fall_ = core_ = shine_ = nullptr;
    useSceneLayers(list_);
    fall_ = &open(list_, 0xcb);
    followSkipping(list_);
    core_ = &open(list_, 0x656e);
    shine_ = &open(list_, 0x656f);
    // Those two do not lie in the scene's first layer.
    for (Image* image : {core_, shine_})
        if (image->layers && image->layerCount > 1) image->layerIndex = 1;
    since_ = clock();
    Zoom& scene = engine_.screen().layer(0).scale;
    const float middle = static_cast<float>(engine_.width / 2);
    for (;; Fiber::yield()) {
        if (state_ == 0) {
            if (jumping()) {
                put(0);
                goOn();
                state_ = 2;
                continue;
            }
            if (scene.frames != 0.0f || scene.quake != 0.0f) continue;
            put(30);
            state_ = 1;
        }
        if (state_ == 1) {
            if (core_->fades()) continue;
            goOn();
            state_ = 2;
            continue;
        }
        if (state_ == 3) {
            put(0);
            continue;
        }
        if (state_ == 10) {
            if (jumping()) {
                end();
                goOn();
                return;
            }
            since_ = clock();
            zoomOver(scene, 1.0f, 1.0f, 833.0f, kFallY, 60, 1, 0);
            script().context().records.layers[0].reset();
            state_ = 11;
        }
        if (state_ == 11) {
            if (clock() - since_ > 60 || cut()) {
                core_->fadeOut(30);
                shine_->fadeOut(30);
                state_ = 12;
            } else {
                swell(clock() - since_);
            }
            continue;
        }
        if (state_ == 12) {
            if (core_->fades() && !cut()) continue;
            goOn();
            state_ = 13;
        }
        if (state_ == 13) {
            if (!jumping()) continue;
            end();
            goOn();
            return;
        }
        if (state_ == 20) {
            showAs(*fall_, 0, 0, 0);
            fall_->setPlace(0, 0);
            engine_.screen().showPicture(65001, 1);
            script().resetRecord(script().context().records.picture(0, 0));
            recordOnly(0);
            zoomAt(fall_->scale, 1.0f, 1.0f, middle, kFallY);
            zoomOver(fall_->scale, 3.0f, 3.0f, middle, kFallY, 200, 2, 0);
            turnTo(*fall_, 0.0f, engine_.width / 2, static_cast<int>(kFallY));
            turnOver(*fall_, -250.0f, engine_.width / 2, static_cast<int>(kFallY), 1000, 2, 0);
            fall_->fadeOut(60);
            state_ = 21;
            continue;
        }
        if (state_ == 21 && (cut() || !fall_->fades())) {
            goOn();
            return;
        }
    }
}

void LitbusLaser::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene && !jumping()) list_.draw();
}

// ---- cRotationRoom

LitbusRotationRoom::LitbusRotationRoom(Engine& engine) : LitbusStateEffect(engine), list_(engine) {
    black_.skips = true;
    stepsItself(black_);
}

void LitbusRotationRoom::shiftScene(int y) {
    // [0xd33410] +0x20: a part of the first layer's place of its own.
    engine_.screen().layer(0).place[1].x.put(0.0f);
    engine_.screen().layer(0).place[1].y.put(static_cast<float>(y));
}

void LitbusRotationRoom::stopRumble() { engine_.scriptSounds().stopEffect(1, 0, 0); }

void LitbusRotationRoom::showRoom(int frames) {
    showAs(*room_, frames, 0, 0);
    room_->setPlace(0, -100);
}

void LitbusRotationRoom::sceneAt(float s) {
    zoomAt(scene_->scale, s, s, static_cast<float>(engine_.width / 2), static_cast<float>(engine_.height / 2));
}

void LitbusRotationRoom::roomAt(float sx, float sy, float y) {
    zoomAt(room_->scale, sx, sy, static_cast<float>(engine_.width / 2), y);
}

void LitbusRotationRoom::zoomScene(float s, int frames) {
    zoomOver(scene_->scale, s, s, static_cast<float>(engine_.width / 2), static_cast<float>(engine_.height / 2), frames, 0,
             s == 1.0f || s == 3.0f ? 2 : 0);
}

void LitbusRotationRoom::zoomRoom(float sx, float sy, float y, int frames, int startDelay) {
    zoomOver(room_->scale, sx, sy, static_cast<float>(engine_.width / 2), y, frames, 0, startDelay);
}

void LitbusRotationRoom::startWithMode(int state) {
    state_ = state;
    done_ = 0;
    if (!startedWithParents()) {
        start();
        hold();
        return;
    }
    const auto leave = [this] {
        stopRumble();
        end();
        state_ = -1;
    };
    if (state == 0) {
        if (room_) room_->visible = false;
        if (scene_) scene_->visible = false;
    } else if (state == 4 && jumping()) {
        recordOnly(198);
        leave();
    } else if (state == 10 && jumping()) {
        recordPicture(0, 0, variable(kVarRoomPicture), 0, 0);
        leave();
    } else if (state == 1 || state == 10) {
        if (startedWithParents() && scene_ && room_) {
            if (!(scene_->stateNow() != -1 && scene_->visible)) {
                showAs(*scene_, 0, 0, 0);
                room_->setPlace(0, 0);
                sceneAt(3.0f);
            } else {
                sceneAt(1.0f);
            }
        }
        angle_ = 0.0f;
    }
    if (state_ == 25) {
        if (!jumping()) {
            since_ = clock();
            hold();
        } else {
            recordOnly(198);
            end();
            state_ = -1;
        }
    } else if (!jumping() && (state_ == 4 || state_ == 10)) {
        hold();
    }
}

void LitbusRotationRoom::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x656a);
    list.add(FileKind::Images, 0x656b);
    list.add(FileKind::Effects, 0x312d6);
}

void LitbusRotationRoom::onStart() {
    black_.put(0);
    angle_ = 0.0f;
}

void LitbusRotationRoom::finish() {
    goOn();
    black_.finishWhole();
    black_.leave(0);
    room_.reset();
    scene_.reset();
    shiftScene(0);
    state_ = 0;
}

void LitbusRotationRoom::main() {
    room_.reset();
    scene_.reset();
    useSceneLayers(list_);
    Image& room = open(list_, 0x656b);
    Image& scene = open(list_, 0x656a);
    room_ = list_.track(room);
    scene_ = list_.track(scene);
    followSkipping(list_);
    scene.setPlace(0, 0);
    sceneAt(1.0f);
    const bool begins = state_ == 0 || state_ == 10 || state_ == 20;
    if (begins) sceneAt(3.0f);
    else showRoom(0);
    if (state_ != 0) showAs(scene, 0, 0, 0);
    angle_ = state_ == 3 ? 20.0f : 0.0f;
    since_ = clock();
    roomAt(1.0f, 1.0f, static_cast<float>(engine_.height / 2));
    if (state_ < 4 || state_ >= 20) letRun();
    while (step1()) Fiber::yield();  // the first time at once: +0x9c0 is still 0, 0x5ff4c3
}

bool LitbusRotationRoom::step1() {
    constexpr float kFloorY = 640.0f;
    const float middle = static_cast<float>(engine_.height / 2);
    const auto rise = [this](int frames) {
        black_.put(255);
        black_.rise(frames);
    };
    const auto rises = [this] { return stateOf(black_) == Fader<int>::Rising; };
    switch (state_) {
        case 1:
        case 20: {
            if (done_ != 0) return true;
            if (cutOrJumping()) {
                showRoom(0);
                sceneAt(1.0f);
                roomAt(1.0f, 1.0f, middle);
            } else {
                showRoom(state_ == 1 ? 60 : 20);
                zoomScene(1.0f, 30);
                const float from = state_ == 1 ? 3.0f : 2.0f;
                roomAt(from, from, middle);
                zoomRoom(1.0f, 1.0f, middle, 30, 2);
            }
            if (state_ == 20) {
                clearRecords(1, -1);
                drawRecords(0);
            }
            ++done_;
            return true;
        }
        case 2:
            if (!isThere(*room_)) {
                showRoom(0);
                showAs(*scene_, 0, 0, 0);
                sceneAt(1.0f);
                roomAt(1.0f, 1.0f, middle);
            }
            if (room_->fades()) return true;
            angle_ += 1.0f;
            if (angle_ < 380.0f) return true;
            playSound(0x312d6);
            state_ = 3;
            return true;
        case 3: angle_ = 20.0f; return true;
        case 4:
            if (!cut()) {
                if (angle_ > 20.0f) {
                    angle_ += 1.0f;
                    if (angle_ < 380.0f) return true;
                    angle_ = 20.0f;
                }
                angle_ -= 1.0f;
                if (angle_ > 0.0f) return true;
            }
            since_ = clock();
            angle_ = 0.0f;
            stopRumble();
            state_ = 5;
            [[fallthrough]];
        case 5:
            if (!cutOrJumping()) {
                if (clock() - since_ < 60) return true;
                rise(30);
            }
            state_ = 6;
            [[fallthrough]];
        case 6:
            if (rises()) return true;
            clearRecords(0, -1);
            drawRecords(0);
            finish();
            return false;
        case 10:
            if (cutOrJumping()) {
                sceneAt(1.0f);
                showRoom(0);
                roomAt(1.0f, 1.0f, middle);
            } else {
                zoomScene(1.0f, 30);
                showRoom(60);
            }
            state_ = 11;
            angle_ = 0.0f;
            return true;
        case 11:
            if (!cutOrJumping() && room_->fades()) return true;
            angle_ += 1.0f;
            if (angle_ < 45.0f && !cutOrJumping()) return true;
            since_ = clock();
            angle_ = 45.0f;
            playSound(0x312d6);
            stopRumble();
            state_ = 12;
            return true;
        case 12:
            rise(60);
            state_ = 13;
            return true;
        case 13:
            if (rises()) return true;
            black_.leave(0);
            list_.unlink();
            engine_.screen().showPicture(65001, 0);
            recordPicture(0, 0, variable(kVarRoomPicture), 0, 0);
            drawRecords(60);  // 0x60045b
            state_ = 14;
            [[fallthrough]];
        case 14:
            if (screenChanges()) return true;
            finish();
            return false;
        case 21:
            if (!jumping()) {
                if (room_->fades()) return true;
                sceneAt(1.0f);
                zoomScene(1.2f, 30);
                roomAt(1.0f, 1.0f, middle);
                zoomRoom(1.0f, 2.0f, kFloorY, 30, 1);
            }
            state_ = 22;
            [[fallthrough]];
        case 22:
            if (zooms(*room_)) return true;
            sceneAt(1.2f);
            roomAt(1.0f, 2.0f, kFloorY);
            return true;
        case 23:
            if (!jumping()) zoomScene(3.0f, 30);
            state_ = 24;
            return true;
        case 24:
            if (zooms(*scene_)) return true;
            sceneAt(3.0f);
            roomAt(1.0f, 2.0f, kFloorY);
            return true;
        case 25:
            if (!cutOrJumping()) {
                if (clock() - since_ < 60) return true;
                rise(30);
            }
            state_ = 6;
            return true;
        case 26:
            if (!jumping()) {
                sceneAt(1.0f);
                zoomScene(1.2f, 20);
                roomAt(1.0f, 1.0f, middle);
                zoomRoom(1.1f, 1.1f, middle, 20, 0);
            }
            state_ = 27;
            [[fallthrough]];
        case 27:
            if (zooms(*room_)) return true;
            sceneAt(1.2f);
            roomAt(1.1f, 1.1f, middle);
            return true;
        case 28:
            if (!jumping()) {
                zoomScene(3.0f, 30);
                zoomRoom(1.0f, 2.0f, kFloorY, 30, 0);
            }
            state_ = 24;
            return true;
        default: return true;
    }
}

void LitbusRotationRoom::prepareDraw() {
    if (jumping() || !startedWithParents()) return;
    const bool shakes = state_ < 5 || (state_ >= 10 && state_ < 13) || (state_ >= 21 && state_ < 25);
    const float t = static_cast<float>(clock() - since_);
    shiftScene(shakes ? static_cast<int>(sineOf(t * kPi / 3.25f) * 8.0f - 4.0f) : 0);
    if (room_) turnTo(*room_, angle_, engine_.width / 2, engine_.height / 2);
}

void LitbusRotationRoom::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
    if (drawStep == DrawStep::SceneOver) plate(kBlack, valueOf(black_));
}

void LitbusRotationRoom::onEnd() { shiftScene(0); }

bool LitbusRotationRoom::rebuild() {
    const bool open = startedWithParents();
    if (saved_ == 0) {
        if (open) end();
        return false;
    }
    if (open && (state_ == 6 || state_ >= 10)) end();
    startWithMode(saved_ - 1);
    return false;
}

// ---- cM134

LitbusM134::LitbusM134(Engine& engine) : LitbusEffect(engine), list_(engine) {
    flash_.skips = true;
    stepsItself(flash_);
}

void LitbusM134::startFromScript(ScriptVm& script) {
    OperandReader& operands = script.asContext()->operands();
    const int what = operands.i16(), flashes = operands.i16();
    if (jumping()) return;
    if (startedWithParents()) {
        if (what >= 0) return;
        if (smoke_ && smoke_->visible) smoke_->fadeOut(0);
        phaseNow_ = what;
        return;
    }
    if (what < 0) return;
    phaseNow_ = what;
    flashes_ = flashes;
    start();
    hold();
}

void LitbusM134::listFiles(FileList& list) {
    list.add(FileKind::Images, kSmoke);
    list.add(FileKind::Effects, 0x31335);
}

void LitbusM134::onStart() {
    flash_.put(0);
    pictures_ = seen_ = 0;
}

// One shot after another, on one channel after another.
void LitbusM134::fire() {
    if (++shots_ > 16 || script().maySkipCommands()) {
        shots_ = -1;
        return;
    }
    SoundChannel::Request request;
    request.id = 0x31335;
    request.mode = -1;
    engine_.sound->effect(channel_).play(request);
    next_ = clock() + 3;
    channel_ = (channel_ + 1) % 24;
}

void LitbusM134::main() {
    while (screenChanges()) Fiber::yield();
    Image& smoke = open(list_, kSmoke);
    smoke_ = list_.track(smoke);
    next_ = clock();
    shots_ = channel_ = 0;
    seen_ = -1;
    for (;; Fiber::yield()) {
        if (phaseNow_ >= 1 && flashes_ != 0 && shots_ >= 0 && clock() >= next_) fire();
        if (phaseNow_ == 0) {
            showAs(smoke, 60, 0, 0);
            placeSmoke(smoke, engine_.height);
            slideX(smoke, -engine_.width, 2560);
            flash_.put(128);
            flashed_ = 0;
            goOn();
            phaseNow_ = 1;
        }
        if (phaseNow_ == 1) {
            if (seen_ < 0) continue;
            if (++flashed_ > flashes_) {
                if (isThere(smoke)) {
                    if (!smoke.fadesOut()) smoke.fadeOut(300);
                    flash_.leave(300);  // 0x5e3ccb: from the beginning, though the last flash still falls
                } else {
                    flash_.leave(0);
                }
                phaseNow_ = 2;
                continue;
            }
            if (stateOf(flash_) == Fader<int>::Falling) continue;
            flash_.finishWhole();
            flash_.rise(0);
            flash_.leave(12);
            playSound(0x31335);
            continue;
        }
        if (phaseNow_ != 2) return;
        if (shots_ >= 0) continue;
        if (smoke.fades() && !hurried() && !jumping()) continue;
        seen_ = 0;
        return;
    }
}

void LitbusM134::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::SceneOver || seen_ <= 0 || jumping()) return;
    list_.draw();
    plate(kWhite, valueOf(flash_));
}

void LitbusM134::onPictureShown() {
    if (!startedWithParents()) return;
    if (seen_ < 0) {
        seen_ = 1;
    } else if (shots_ >= 0) {
        seen_ = 0;
    } else if (pictures_ > 0 || flashes_ == 0) {
        end();
    }
    ++pictures_;
}

bool LitbusM134::rebuild() {
    if (startedWithParents()) end();
    return false;
}

// ---- cElevatorLoop

LitbusElevatorLoop::LitbusElevatorLoop(Engine& engine) : LitbusStateEffect(engine), list_(engine) {
    stepsItself(black_), stepsItself(white_);
    black_.skips = white_.skips = true;
}

void LitbusElevatorLoop::filesAhead(OperandReader& in, FileList& list) {
    if (const int state = in.i16(); state == 0 || state == 2) listFiles(list);
}

void LitbusElevatorLoop::startWithMode(int state) {
    state_ = state;
    if (state == 0) {
        if (!startedWithParents()) start();
        hold();
    } else if (state == 2) {
        start();
    } else if (state == 1 && startedWithParents()) {
        step = -1;
        hold();
    }
}

void LitbusElevatorLoop::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x6588);
    list.add(FileKind::Images, 0x6589);
}

void LitbusElevatorLoop::onStart() {
    drawn_ = false;
    round_ = 8;
    if (state_ == 0) {
        black_.put(255);
        black_.rise(0);
    }
    setVariable(kVarLift, 1);
}

void LitbusElevatorLoop::main() {
    // 0x80bb90: the shaft, the first floor and the others.
    constexpr float kPart = 680.0f;
    Image& sheet = open(list_, 0x6588);
    for (size_t i = 0; i < floors_.size(); ++i) {
        floors_[i] = &list_.add(sheet);
        floors_[i]->setSource(i == 0 ? 0.0f : kPart, i == 0 ? kPart : 0.0f, kPart, kPart);
    }
    shaft_ = &list_.add(sheet);
    shaft_->setSource(0.0f, 0.0f, kPart, kPart);
    shaft_->setPlace(kMiddle, kMiddle);
    showAs(*shaft_, 0, 0, 0);
    cabin_ = &open(list_, 0x6589);
    cabin_->setPlace(432, 0);
    showAs(*cabin_, 0, 0, 0);
    since_ = milliseconds();
    floor_ = moving_ = 0;
    drawn_ = true;
    const auto wait = [this] {
        while (changes(black_) && !jumping()) Fiber::yield();
    };
    if (state_ == 0) {
        black_.fall(30);
        wait();
        goOn();
    }
    while (step >= 0) Fiber::yield();
    black_.put(255);
    black_.rise(30);
    wait();
    goOn();
    setVariable(kVarLift, 0);
    drawn_ = false;
}

void LitbusElevatorLoop::prepareDraw() {
    if (!drawn_ || jumping()) return;
    Image& floor = *floors_[static_cast<size_t>(floor_)];
    if (moving_ == 1 && !slides(floor) && milliseconds() - floorSince_ >= 600) {
        floor.fadeOut(0);
        if (++floor_ == 4) {
            ++round_;
            floor_ = 0;
        }
        moving_ = round_ > 60 ? 2 : 0;
    } else if (moving_ == 0) {
        showAs(floor, 0, 0, 0);
        floor.setPlace(kMiddle, engine_.height);
        int frames = 30;
        int16_t kind = 0;
        if (round_ == 8) {
            constexpr std::array<int, 4> kFirst{100, 60, 40, 30};
            frames = kFirst[static_cast<size_t>(floor_)];
            if (floor_ == 0) kind = 1;
        } else if (round_ == 60) {
            constexpr std::array<int, 4> kLast{30, 40, 60, 120};
            frames = kLast[static_cast<size_t>(floor_)];
            if (floor_ == 3) kind = 2;
        }
        slideY(floor, -engine_.height, frames);
        floor.move[0].kind = kind;
        floorSince_ = milliseconds();
        moving_ = 1;
    }
    // The cabin is lit by the floor that goes by.
    int light = 0;
    const Image& passing = *floors_[static_cast<size_t>(floor_)];
    if (isThere(passing)) {
        const int middle = static_cast<int>(passing.place[0].y.value() + static_cast<float>(static_cast<int>(passing.height) / 2));
        const int away = std::min(std::abs(middle - 224), 215);
        const float near = absSine(static_cast<float>(215 - away) * 0.5f * kPi / 430.0f);
        light = static_cast<int>(absSine(near * kPi * 0.5f) * 215.0f);
        light = std::min(floor_ == 0 ? static_cast<int>(static_cast<float>(light) * 1.5f) : light / 2, 215);
    }
    if (moving_ < 2) {
        cabin_->setColor(-1, light + 40, light + 40, light * 195 / 215 + 60);  // 0x5d19aa: blue is +0x462
        const float swing = sineOf(static_cast<float>(milliseconds() - since_) * kPi / 250.0f);
        cabin_->place[2].y.put(swing * 6.0f);
        shaft_->place[2].y.put(swing * 4.0f);
    } else {
        cabin_->place[2].y.put(0.0f);
        shaft_->place[2].y.put(0.0f);
    }
    for (Image* each : floors_) {
        each->params.clipKind = 0;
        each->params.clip = {0, 30, static_cast<int16_t>(engine_.width), 650};
    }
}

void LitbusElevatorLoop::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene || !drawn_ || jumping()) return;
    list_.draw();
    plate(kBlack, valueOf(black_));
    plate(kWhite, valueOf(white_));
}

void LitbusElevatorLoop::onEnd() {
    setVariable(kVarLift, 0);
    drawn_ = false;
}

void LitbusElevatorLoop::writeState(Bytes& out) { out.push_back(startedWithParents() ? 1 : 0); }

bool LitbusElevatorLoop::rebuild() {
    if (saved_ != 0) startWithMode(2);
    else if (startedWithParents()) end();
    return false;
}

// ---- cTokikazeKinsetu

namespace {
constexpr int kFromBelow = 192;       // so much of the person stands on the screen
constexpr int kNextPicture = 0xf6;
}  // namespace

LitbusTokikazeKinsetu::LitbusTokikazeKinsetu(Engine& engine) : LitbusStateEffect(engine), list_(engine) {}

void LitbusTokikazeKinsetu::filesAhead(OperandReader& in, FileList& list) {
    if (in.i16() == 0) listFiles(list);
}

void LitbusTokikazeKinsetu::startFromScript(ScriptVm& script) {
    script.running = false;
    state_ = script.asContext()->operands().i16();
    if (state_ == 30) return end();
    if (!jumping()) start();
}

void LitbusTokikazeKinsetu::listFiles(FileList& list) {
    for (const int id : {0x638b, kSmoke, kNextPicture}) list.add(FileKind::Images, id);
    list.add(FileKind::Effects, 0x31334);
}

void LitbusTokikazeKinsetu::onStart() {
    person_ = smoke_ = nullptr;
    drawn_ = leaves_ = false;
}

void LitbusTokikazeKinsetu::wait() {
    waits();
    Fiber::yield();
}

void LitbusTokikazeKinsetu::nextScene(int frames) {
    clearRecords(1, -1);
    recordPicture(0, 0, kNextPicture, 0, 0);
    drawRecords(frames);
}

void LitbusTokikazeKinsetu::main() {
    Image& person = open(list_, 0x638b);
    Image& smoke = open(list_, kSmoke);
    person_ = &person;
    smoke_ = &smoke;
    drawn_ = true;
    const int up = engine_.height - kFromBelow;
    bool first = true;
    for (;;) {
        if (!std::exchange(first, false)) Fiber::yield();
        if (state_ == 0) {
            showAs(person, 0, 0, 0);
            person.setPlace(kMiddle, engine_.height);
            slideY(person, up, 30);
            goOn();
            ++state_;
        }
        if (state_ == 1) {
            if (slides(person) && !cutOrJumping()) {
                waits();
                continue;
            }
            ++state_;
        }
        if (state_ == 2) {
            showAs(person, 0, 0, 0);
            person.setPlace(kMiddle, up);
            continue;
        }
        if (state_ == 10) {
            showAs(person, 0, 0, 0);
            person.setPlace(kMiddle, up);
            showAs(smoke, 30, 0, 0);
            placeSmoke(smoke, engine_.height);
            slideX(smoke, -engine_.width, 2560);
            playSound(0x31334);
            ++state_;
        }
        if (state_ == 11) {
            if (smoke.fades() && !cutOrJumping()) {
                waits();
                continue;
            }
            smoke.alpha.delay = 60.0f;
            smoke.fadeOut(300);
            ++state_;
        }
        if (state_ == 12) {
            slideY(person, engine_.height, 60);
            person.alpha.delay = 60.0f;
            if (person.visible && !person.fadesOut()) person.fadeOut(1);
            ++state_;
        }
        if (state_ == 13) {
            if (isThere(person) && !cutOrJumping()) waits();
            continue;
        }
        if (state_ == 20) {
            if (cutOrJumping()) {
                nextScene(0);
                leaves_ = true;
                break;
            }
            if (smoke.stateNow() != -1 && smoke.visible) smoke.fadeOut(60);
            person.finishMove();
            if (person.stateNow() != -1 && person.visible && person.place[0].y.value() == 384.0f) {
                slideY(person, engine_.height, 60);
                person.alpha.delay = 60.0f;
            }
            if (person.visible && !person.fadesOut()) person.fadeOut(1);
            ++state_;
            hold();
        }
        if (state_ == 21) {
            if (isThere(person) || screenChanges()) {
                waits();
                continue;
            }
            nextScene(60);
            goOn();
            ++state_;
        }
        if (state_ == 22) {
            if (!isThere(smoke)) break;
            waits();
        }
    }
    if (leaves_) goOn();
    leaves_ = false;
}

void LitbusTokikazeKinsetu::draw(DrawStep drawStep) {
    if (jumping() || !drawn_) return;
    if (drawStep == DrawStep::Scene) person_->draw(255);
    if (drawStep == DrawStep::SceneOver) smoke_->draw(255);
}

void LitbusTokikazeKinsetu::writeState(Bytes& out) {
    out.push_back(startedWithParents() && state_ < 20 ? static_cast<uint8_t>(state_ + 1) : 0);
}

bool LitbusTokikazeKinsetu::rebuild() {
    if (saved_ != 0) {
        state_ = saved_ - 1;
        if (!startedWithParents()) start();
    } else if (startedWithParents()) {
        end();
    }
    return false;
}

// ---- cSword

namespace {
constexpr int kSwordFrame = 0x6596, kSwordFree = 0x6593, kSwordIn = 0x6594, kSwordIn2 = 0x6595;
}  // namespace

LitbusSword::LitbusSword(Engine& engine) : LitbusStateEffect(engine), list_(engine) {}

void LitbusSword::startWithMode(int state) {
    if (jumping()) {
        if (state == 0) return;
        state_ = state;
        if (state == 20) {
            requestFiles();
            end();
            return;
        }
    }
    if (state_ >= 20 && state <= 20) end();
    state_ = state;
    if (startedWithParents()) return;
    start();
    hold();
}

void LitbusSword::listFiles(FileList& list) {
    for (const int id : {kSwordFrame, kSwordFree, kSwordIn, kSwordIn2}) list.add(FileKind::Images, id);
    list.add(FileKind::Effects, 0x31353);
    list.add(FileKind::Effects, 0x31507);
}

void LitbusSword::onStart() {
    frame_ = sword_ = nullptr;
    x_ = (engine_.width - 352) / 2;
    y_ = (windowTop() - 296) / 2;
}

void LitbusSword::showFrame(int frames) {
    take(*frame_, kSwordFrame);
    frame_->setPlace(x_, y_);
    showAs(*frame_, frames, 0, 0);
}

void LitbusSword::showSheathed(int picture) {
    take(*sword_, picture);
    showAs(*sword_, 0, 0, 0);
    sword_->setPlace(x_ + 16, y_ + 12);
}

// It turns about its hilt and becomes half as large.
void LitbusSword::swing(float degrees, int y) {
    zoomAt(sword_->scale, 1.0f, 1.0f, 80.0f, 340.0f);
    zoomOver(sword_->scale, 0.5f, 0.5f, 80.0f, 340.0f, 60, 1, 12);
    turnOver(*sword_, degrees, 80, y, 60, 1, 12);
}

void LitbusSword::main() {
    frame_ = &list_.add();
    sword_ = &list_.add();
    if (cut()) {
        if (state_ == 0) state_ = 3;
        if (state_ == 10) state_ = 13;
    }
    if (state_ == 3 || state_ == 13 || state_ == 20) {
        showFrame(0);
        showSheathed(state_ == 3 ? kSwordIn : kSwordIn2);
        sword_->params.depthMode = 1;  // it obeys the region of draw(): 0x6053c9, 0x605517
        goOn();
    }
    if (state_ == 20) hold();
    const auto settle = [this](int picture) {
        turnTo(*sword_, 0.0f, 0, 0);
        showSheathed(picture);
    };
    bool first = true;
    for (;;) {
        if (!std::exchange(first, false)) Fiber::yield();
        if (state_ == 0 || state_ == 10) {
            const bool second = state_ == 10;
            if (jumping()) {
                showFrame(0);
                showSheathed(second ? kSwordIn2 : kSwordIn);
                if (!second) sword_->params.depthMode = 1;  // 0x605613; not in 0x605ad5
                goOn();
                state_ += 3;
                continue;
            }
            showFrame(30);
            take(*sword_, kSwordFree);
            showAs(*sword_, 30, 0, 0);
            if (second) {
                sword_->setPlace(x_ + 96, y_ - 192);
            } else {
                sword_->setPlace(x_ + 534, y_ - 68);
                slideX(*sword_, x_ + 96, 60);
                sword_->move[0].kind = 2;
            }
            sword_->params.depthMode = 1;
            if (second) turnTo(*sword_, 90.0f, 80, 340);
            else turnTo(*sword_, 90.0f, 40, 170);
            ++state_;
        }
        if (state_ == 1) {
            if (!cut()) {
                if (slides(*sword_)) continue;
                slideX(*sword_, x_ + 96, 12);
                sword_->move[0].kind = 1;
                swing(-310.0f, 170);
            }
            ++state_;
        }
        if (state_ == 11) {
            if (!cut()) swing(-950.0f, 340);
            ++state_;
        }
        if (state_ == 2 || state_ == 12) {
            if (zooms(*sword_)) continue;
            settle(state_ == 2 ? kSwordIn : kSwordIn2);
            if (state_ == 12) playSound(0x31353);
            goOn();
            ++state_;
            continue;
        }
        if (state_ == 20) {
            if (jumping()) break;
            take(*sword_, kSwordFree);
            showAs(*sword_, 0, 0, 0);
            sword_->setPlace(engine_.width / 2 - 80, -144);
            slideYTo(*sword_, sword_->place[0].y.value() - 122.0f, 60);
            sword_->move[0].kind = 2;
            sword_->params.depthMode = 1;
            turnTo(*sword_, -950.0f, 80, 340);
            turnOver(*sword_, -720.0f, 80, 340, 60, 2, 0);
            zoomAt(sword_->scale, 0.5f, 0.5f, 80.0f, 340.0f);
            zoomOver(sword_->scale, 1.0f, 1.0f, 80.0f, 340.0f, 60, 2, 0);
            ++state_;
        }
        if (state_ == 21) {
            if (cut()) break;
            if (slides(*sword_)) continue;
            slideY(*sword_, 80, 30);
            for (Image* image : {sword_, frame_}) {
                image->alpha.delay = 60.0f;
                image->fadeOut(60);
            }
            playSound(0x31507);
            ++state_;
        }
        if (state_ == 22 && (cut() || !sword_->fades())) break;
    }
    goOn();
}

void LitbusSword::draw(DrawStep drawStep) {
    if (drawStep != (state_ == 13 ? DrawStep::SceneOver : DrawStep::Scene) || jumping()) return;
    if (frame_) frame_->draw(255);
    if (!sword_) return;
    engine_.canvas->clipRect(x_ + 24, y_ + 24, 298, 248);
    sword_->draw(255);
}

void LitbusSword::onPictureShown() {
    if (state_ == 3 && frame_ && sword_ && startedWithParents()) end();
}

bool LitbusSword::rebuild() {
    if (saved_ == 0) {
        if (startedWithParents()) end();
    } else if (saved_ < 20) {
        startWithMode(saved_ - 1);
    }
    return false;
}

}  // namespace nyan::luca
