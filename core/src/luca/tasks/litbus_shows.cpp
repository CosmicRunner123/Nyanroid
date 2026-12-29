// The larger scenes of Little Busters! English Edition: tasks/litbus_shows.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/siglus_particle.hpp"
#include "nyan/luca/tasks/litbus_shows.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <span>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace {

constexpr uint32_t kBlack = 0, kWhite = 0xffffff;
constexpr float kPi = std::numbers::pi_v<float>;

float real(int value) { return static_cast<float>(value); }

}  // namespace

// ---- cWorldAnihilation

LitbusWorldAnihilation::LitbusWorldAnihilation(Engine& engine)
    : LitbusStateEffect(engine), list_(engine), random_(seedNow()) {
    stepsItself(white_), stepsItself(there_);
    rule(TaskRule::OldPictureMoves) = true;
    white_.skips = there_.skips = true;
    kinds_[0].cells = 3;
    kinds_[0].cellsTime = 100;
    kinds_[1].cells = 5;
    kinds_[1].cellsTime = 300;
    state_ = -1;
}

float LitbusWorldAnihilation::sizeBetween(float least, float most) {
    return real(random_.between(static_cast<int>(least * 1000.0f), static_cast<int>(most * 1000.0f))) / 1000.0f;
}

void LitbusWorldAnihilation::set(Speck& speck, const Kind& kind, int slowness, int least, int most, int delay) {
    speck.cells = kind.cells;
    speck.cellTime = kind.cellsTime / (kind.cells + 1);
    speck.cellSince = milliseconds();
    speck.cell = 0;
    speck.least = real(least) / 100.0f;
    speck.most = real(most) / 100.0f;
    const float speed = real(engine_.height) * 1000.0f / 600.0f * 60.0f / real(slowness) * 0.25f;
    speck.size = sizeBetween(speck.least, speck.most);
    speck.angle = real(random_.next() % 70 + 10) * kPi / 180.0f;
    speck.dx = cosineOf(speck.angle) * (speck.size * speed);
    speck.dy = -(sineOf(speck.angle) * (speck.size * speed));
    speck.x = real(random_.between(0, engine_.width));
    speck.y = real(random_.between(0, engine_.height));
    speck.used = true;
    speck.shows.skips = true;  // 0x55cb99
    speck.shows.put(255);      // 0x55ecaa
    speck.shows.rise(60);
    speck.since = milliseconds() + delay;
}

void LitbusWorldAnihilation::fill(Kind& kind, int from, int to, int slowness, int least, int most, int delayStep) {
    kind.count = to;
    for (int i = from; i < to; ++i)
        if (Speck& speck = kind.specks[static_cast<size_t>(i)]; !speck.used) set(speck, kind, slowness, least, most, (i - from) * delayStep);
}

void LitbusWorldAnihilation::forget() {
    for (Kind& kind : kinds_) kind.specks.clear();
}

void LitbusWorldAnihilation::startWithMode(int level) {
    if (level >= 0 && kinds_[0].specks.empty() && kinds_[1].specks.empty()) {
        white_.put(0);
        for (Kind& kind : kinds_) kind.specks.assign(256, {});
    }
    state_ = level;
    struct Level {
        int small, large;
        int whiteFrom, whiteTo, frames, easing;  // whiteTo 0: as it is
        int slowSmall, leastSmall, mostSmall;
        int slowLarge, leastLarge, mostLarge;
        int delayStep;
    };
    static constexpr std::array<Level, 7> kLevels{{
        {2, 4, 0, 0, 0, 0, 6000, 50, 150, 6000, 50, 150, 0},
        {8, 16, 0, 20, 90, 0, 6000, 50, 150, 6000, 50, 150, 0},
        {12, 24, 20, 40, 90, 0, 6000, 50, 150, 6000, 50, 150, 0},
        {24, 48, 40, 60, 90, 0, 6000, 50, 150, 6000, 50, 150, 0},
        {36, 64, 60, 80, 90, 0, 6000, 50, 150, 6000, 50, 150, 0},
        {48, 80, 80, 100, 90, 0, 5000, 100, 200, 6000, 50, 150, 0},
        {255, 255, 100, 255, 240, 1, 4000, 150, 300, 5000, 150, 150, 5},
    }};
    Kind &small = kinds_[0], &large = kinds_[1];
    if (level == 0) {
        fill(small, 0, 96, 6000, 50, 150, 0);
        fill(large, 0, 32, 6000, 50, 150, 0);
    } else if (level < 8) {
        // Every level goes through those below it first.
        int hadSmall = 0, hadLarge = 0;
        for (int n = 1; n <= level; ++n) {
            const Level& l = kLevels[static_cast<size_t>(n - 1)];
            if (l.whiteTo != 0 && valueOf(white_) != l.whiteTo) {
                white_.put(l.whiteFrom);
                white_.glide(l.whiteTo, l.frames, l.easing);
            }
            fill(small, hadSmall, l.small, l.slowSmall, l.leastSmall, l.mostSmall, l.delayStep);
            fill(large, hadLarge, l.large, l.slowLarge, l.leastLarge, l.mostLarge, l.delayStep);
            hadSmall = l.small;
            hadLarge = l.large;
        }
    } else if (level == 8) {
        white_.leave(30);  // 0x55dc80
        fill(small, 48, 255, 4000, 150, 300, 5);
        fill(large, 80, 255, 5000, 150, 150, 5);
    }
    if (level == 9 || level == -1) {
        if (!startedWithParents()) return;
        hold();
        step = -1;
        there_.fall(60);
        return;
    }
    if (startedWithParents()) return;
    start();
    hold();
}

void LitbusWorldAnihilation::startFromScript(ScriptVm& script) {
    const int level = script.asContext()->operands().i16();
    if (!jumping()) {
        script.running = false;
        return startWithMode(level);
    }
    state_ = level;
    kept_ = level != 9 && level != -1;
}

void LitbusWorldAnihilation::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x6561);
    list.add(FileKind::Images, 0x6562);
}

void LitbusWorldAnihilation::onStart() {
    kept_ = true;
    for (Kind& kind : kinds_) kind.picture = nullptr;
    shown_ = state_ == 0;
    there_.put(128);
    there_.rise(jumping() ? 0 : 30);
}

void LitbusWorldAnihilation::main() {
    kinds_[0].picture = &open(list_, 0x6561);
    kinds_[1].picture = &open(list_, 0x6562);
    letRun();
    while (step >= 0) Fiber::yield();
    while (changes(there_)) {
        waits();
        Fiber::yield();
    }
    goOn();
    forget();
    state_ = -1;
    white_.fall(0);
    kept_ = false;
}

void LitbusWorldAnihilation::move(Speck& speck, const Kind& kind) {
    const int64_t now = milliseconds();
    if (now - speck.since < 0) return;
    speck.shows.stepOwn(engine_.motion, engine_.motionRules);  // 0x55ed20
    const float width = real(kind.picture->canvasWidth() / (speck.cells + 1));
    const float high = width * speck.size * 0.6f * real(engine_.width) / 640.0f * 0.5f;
    if (now - speck.cellSince >= speck.cellTime) {
        speck.cellSince = now;
        if (++speck.cell >= speck.cells) speck.cell = 0;
    }
    speck.x += speck.dx * real(frameStep());
    speck.y += speck.dy * real(frameStep());
    if (speck.dy > 0.0f ? speck.y + high >= real(engine_.height) : speck.y - high < 0.0f) speck.used = false;
    if (speck.used) return;
    // It comes in again, from below or from the left.
    if (const int at = random_.between(0, engine_.width + engine_.height); at < engine_.width) {
        speck.x = real(at);
        speck.y = real(engine_.height);
        speck.angle = real(random_.next() % 35 + 45) * kPi / 180.0f;
    } else {
        speck.y = real(at - engine_.width);
        speck.x = -width;
        speck.angle = real(random_.next() % 35 + 10) * kPi / 180.0f;
    }
    speck.since = now;
    speck.used = true;
    speck.size = sizeBetween(speck.least, speck.most);  // (its speed stays: exe)
}

void LitbusWorldAnihilation::prepareDraw() {
    if (!shown_) return;
    for (Kind& kind : kinds_) {
        if (kind.specks.empty() || !kind.picture) continue;
        for (int i = 0; i < kind.count; ++i)
            if (Speck& speck = kind.specks[static_cast<size_t>(i)]; speck.used) move(speck, kind);
    }
}

void LitbusWorldAnihilation::drawKind(Kind& kind) {
    if (kind.specks.empty() || !kind.picture || kind.picture->stateNow() == -1) return;
    Image& picture = *kind.picture;
    picture.prepare();
    engine_.canvas->beginBatch(picture.params, picture.params.texture, kind.count);
    const int there = valueOf(there_);
    const int64_t now = milliseconds();
    for (int i = 0; i < kind.count; ++i) {
        Speck& speck = kind.specks[static_cast<size_t>(i)];
        if (!speck.used || now - speck.since < 0) continue;
        const int width = picture.canvasWidth() / (speck.cells + 1);
        const float size = speck.size * real(width) * 0.6f * real(engine_.width) / 640.0f;
        // Across its way it swings once in five seconds.
        const float swing = sineOf(static_cast<float>((now - speck.since) * 2) * kPi / 5000.0f) * real(engine_.width * 800 / 8000 / 2) * speck.size;
        const float across = speck.angle + kPi * 0.5f;
        const float x = speck.x - size * 0.5f + cosineOf(across) * swing, y = speck.y - size * 0.5f + sineOf(across) * swing;
        const uint32_t colour = static_cast<uint32_t>(std::min(valueOf(speck.shows) * there / 255, 255)) << 24 | kWhite;
        engine_.canvas->batchRect(picture.params, colour, colour, colour, colour, picture.drawX() + x, picture.drawY() + y, size, size,
                                  real(speck.cell * width), 0.0f, real(width), real(picture.canvasHeight()));
    }
    engine_.canvas->endBatch(picture.params);
}

void LitbusWorldAnihilation::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    if (shown_ && !jumping())
        for (Kind& kind : kinds_) drawKind(kind);
    plate(kWhite, std::min(valueOf(white_), 255));
}

void LitbusWorldAnihilation::onEnd() {
    forget();
    state_ = -1;
    white_.fall(0);
}

void LitbusWorldAnihilation::onPictureShown() {
    if (startedWithParents()) shown_ = true;
}

void LitbusWorldAnihilation::writeState(Bytes& out) {
    out.push_back(startedWithParents() || kept_ ? static_cast<uint8_t>(state_ + 1) : 0);
}

bool LitbusWorldAnihilation::rebuild() {
    if (startedWithParents() && step == -1) end();
    if (saved_ == 0) {
        if (startedWithParents()) end();
        return false;
    }
    const int level = static_cast<int8_t>(saved_) - 1;
    saved_ = 0;
    if (startedWithParents() && level != state_) forget();
    startWithMode(level);
    return false;
}

void LitbusWorldAnihilation::onStateRestored() {
    if (!kept_) {
        if (startedWithParents()) end();
        return;
    }
    if (startedWithParents()) forget();
    startWithMode(state_);
}

// ---- cSekizou

namespace {

constexpr int kGround = 0x658b, kBurst = 0xd4, kWall = 0x658e, kWallBelow = 0x658d;
constexpr int kRoom = 0x6591, kBlackScene = 65001, kStatue = 0xf0;

}  // namespace

LitbusSekizou::LitbusSekizou(Engine& engine) : LitbusStateEffect(engine), list_(engine) {
    stepsItself(black_), stepsItself(white_);
    rule(TaskRule::OldPictureMoves) = true;
    black_.skips = white_.skips = true;
}

void LitbusSekizou::filesAhead(OperandReader& in, FileList& list) {
    switch (in.i16()) {  // 0x6038a0
        case 0: case 1: case 2:
            for (const int id : {kRoom, kGround, 0x658a}) list.add(FileKind::Images, id);
            break;
        case 10: list.add(FileKind::Images, kBurst); break;
        case 20: case 22: case 23: case 30:
            for (const int id : {kRoom, kWall, kWallBelow}) list.add(FileKind::Images, id);
            break;
        default: break;
    }
}

void LitbusSekizou::listFiles(FileList& list) {
    switch (state_) {
        case 0:
            for (const int id : {kRoom, kGround, 0x658a}) list.add(FileKind::Images, id);
            break;
        case 10: list.add(FileKind::Images, kBurst); break;
        case 20:
            for (const int id : {kRoom, kWall, kWallBelow}) list.add(FileKind::Images, id);
            break;
        case 2: case 22: case 23:  // (the exe loads them when it needs them)
            for (const int id : {kGround, kWall, kWallBelow}) list.add(FileKind::Images, id);
            break;
        case 30:
            for (const int id : {kRoom, kWall, kWallBelow}) list.add(FileKind::Images, id);
            break;
        default: break;
    }
}

void LitbusSekizou::startWithMode(int state) {
    if (startedWithParents()) {
        if (state == 23) state_ = state;
        return;
    }
    state_ = keptState_ = state;
    start();
    if (state == 10 || state == 20 || state == 30) hold();
}

void LitbusSekizou::startFromScript(ScriptVm& script) {
    script.running = false;
    const int state = script.asContext()->operands().i16();
    if (!jumping()) {
        if (!startedWithParents()) hold();
        return startWithMode(state);
    }
    if (state == 30) {
        kept_ = false;
        if (startedWithParents()) {
            scene(kStatue, 1);
            goOn();
            end();
        } else {
            recordOnly(kStatue);
            clearRecords(1, 0);
        }
        return;
    }
    if (state == -1) {
        kept_ = false;
        end();
        return;
    }
    if (state == 10) {
        recordOnly(kBlackScene);
        clearRecords(1, 0);
        keptState_ = 0;
        kept_ = false;
        return;
    }
    if (state == 0 || state == 20) {
        recordOnly(kRoom);
        clearRecords(1, 0);
    }
    keptState_ = state;
    kept_ = true;
}

void LitbusSekizou::onStart() {
    since_ = 0;
    black_.put(0);
    white_.put(0);
    kept_ = true;
}

void LitbusSekizou::scene(int picture, int frames) {
    engine_.screen().showPicture(picture, frames);
    recordOnly(picture);
}

// 0x603ebd, 0x604940: whatever is kept already, what is on the screen now is the old picture.
void LitbusSekizou::keepOld() {
    engine_.screen().forgetOldPicture();           // [0x9be2bc]
    engine_.screen().keepOldPicture(true, false);         // 0x4b59c0
}

// To and fro by eight pixels.
void LitbusSekizou::sway(Image& image, float period, bool centred) {
    const float away = sineOf(static_cast<float>(clock() - since_) * kPi / period) * 8.0f;
    if (centred) image.setPlace((real(engine_.width) - image.width) * 0.5f + away, real(engine_.height / 2) - fallen_);
    else image.setPlace(away, 0.0f);
}

void LitbusSekizou::openWall() {
    take(*ground_, kWall);
    showAs(*ground_, 0, 0, 0);
    take(*below_, kWallBelow);
    showAs(*below_, 0, 0, 0);
    below_->setPlace2(0, engine_.height);
}

void LitbusSekizou::main() {
    useSceneLayers(list_);
    burst_ = &list_.add();
    ground_ = &list_.add();
    below_ = &list_.add();
    followSkipping(list_);
    since_ = clock();
    const float middle = real(engine_.width / 2), centre = real(engine_.height / 2);
    for (;; Fiber::yield()) {
        switch (state_) {
            case 0:
                goOn();
                clearRecords(1, 0);
                keepOld();
                scene(kRoom, 120);
                engine_.messageWin().close(-1, false);
                state_ = 2;
                [[fallthrough]];
            case 1:
            case 2:
                state_ = 2;
                if (ground_->stateNow() == -1) {
                    take(*ground_, kGround);
                    showAs(*ground_, 0, 0, 0);
                }
                sway(*ground_, 3.25f, false);
                break;
            case 10:
                take(*burst_, kBurst);
                showAs(*burst_, 12, 0, 0);
                burst_->setPlace(0, 0);
                zoomAt(burst_->scale, 1.0f, 1.0f, middle, centre);
                zoomOver(burst_->scale, 3.0f, 3.0f, middle, centre, 48, 0, 0);
                turnOver(*burst_, 20.0f, engine_.width / 2, engine_.height / 2, 60, 0, 0);
                ++state_;
                since_ = clock();
                break;
            case 11:
                if (clock() - since_ < 30 && !cut()) break;
                black_.put(255);
                black_.rise(30);
                ++state_;
                break;
            case 12:
                if (stateOf(black_) == Fader<int>::Rising) break;
                scene(kBlackScene, 1);
                goOn();
                kept_ = false;
                return;
            case 20:
                engine_.screen().picture(1, 0).drop();  // [0xd5ccc8], its slot 7 (0x44eb10)
                clearRecords(1, 0);
                scene(kRoom, 12);
                openWall();
                ++state_;
                since_ = clock();
                fallen_ = real(engine_.height / 2 + engine_.height);
                [[fallthrough]];
            case 21:
                sway(*ground_, 6.0f, true);
                sway(*below_, 6.0f, true);
                if (engine_.screen().opening() && engine_.screen().step < 2) break;
                goOn();
                ++state_;
                [[fallthrough]];  // 0x604693 -> 0x6046a6 in the same frame
            case 22:
            case 23:
                if (ground_->stateNow() == -1) {
                    openWall();
                    fallen_ = 0.0f;
                }
                if (state_ == 23) fallen_ = 0.0f;
                sway(*ground_, 6.0f, true);
                sway(*below_, 6.0f, true);
                if (fallen_ > 0.0f) fallen_ -= 4.0f;
                break;
            case 30:
                keepOld();
                scene(kRoom, 12);
                openWall();
                fallen_ = 0.0f;
                white_.put(255);
                white_.fall(60);
                ++state_;
                [[fallthrough]];  // 0x604b17 follows in the same frame
            case 31:
                if (clock() - since_ <= 30) {
                    sway(*ground_, 6.0f, true);
                    sway(*below_, 6.0f, true);
                }
                if (stateOf(white_) == Fader<int>::Falling) break;
                scene(kStatue, 1);
                goOn();
                kept_ = false;
                return;
            default: break;
        }
    }
}

void LitbusSekizou::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene && !jumping()) {
        list_.draw();
        plate(kWhite, std::min(valueOf(white_), 255));
    } else if (drawStep == DrawStep::SceneOver && !jumping()) {
        plate(kBlack, std::min(valueOf(black_), 255));
    }
}

void LitbusSekizou::onPictureShown() {
    if (state_ != 2 && state_ != 22 && state_ != 23) return;
    if (engine_.motion.restoring || engine_.motion.rushing) return;
    end();
}

void LitbusSekizou::writeState(Bytes& out) {
    out.push_back(static_cast<uint8_t>(startedWithParents() ? state_ + 1 : kept_ ? keptState_ + 1 : 0));
}

void LitbusSekizou::onStateRestored() {
    if (kept_) startWithMode(keptState_);
    else if (startedWithParents()) end();
}

// ---- the lights of cHamon and cSayaLtB

void LitbusFlight::begin(Services& services, int width, int height, int64_t now) {
    at_.fill(0);
    period_.fill(1000);
    since_.fill(now - 500);
    for (auto& group : points_) {
        for (Point& point : group) {
            point.x = real(random_.next() % std::max(width, 1) - width / 2);
            point.y = real(random_.next() % std::max(height, 1) - height / 2);
            point.z = real(random_.next() % 700 - 350);
        }
    }
    // The fourth point of each lies well away from the middle, in a quarter of its own, and the way passes the player there.
    static constexpr std::array<std::array<int, 8>, 4> kQuarters{{
        {0, 2, 1, 3, 0, 2, 1, 3}, {1, 3, 2, 0, 1, 3, 2, 0}, {2, 0, 3, 1, 2, 0, 3, 1}, {3, 1, 0, 2, 3, 1, 0, 2}}};  // 0x7ba4b0
    const auto& quarters = kQuarters[static_cast<size_t>(random_.next() % 4)];
    for (size_t i = 0; i < points_.size(); ++i) {
        const auto away = [&services](int range) {  // by the C library's rand(), 0x72a50e
            const float value = real(siglusRand(services) % range - range / 2);
            return std::fabs(value) + 80.0f;
        };
        const float x = away(600), y = away(480);
        const int quarter = quarters[i];
        Point& point = points_[i][3];
        if (point.z > 0.0f) point.z *= 0.8f;
        point = {(quarter == 0 || quarter == 1 ? x : -x) * 1.2f, (quarter == 0 || quarter == 3 ? y : -y) * 1.2f, point.z * 1.2f};
        Point& next = points_[i][4];
        next = {next.x * 0.08f, next.y * 0.08f, next.z * 0.08f};
        points_[i][5] = {-point.x, -point.y, -point.z};
    }
}

int LitbusFlight::show(Engine& engine, Image& picture, const std::array<Point, 4>& way, float t, int brightness) {
    const float t2 = t * t, t3 = t2 * t;
    const std::array<float, 4> share{(t2 * 3.0f - t3 - t * 3.0f + 1.0f) / 6.0f, (t3 * 3.0f - t2 * 6.0f + 4.0f) / 6.0f,
                                     (t2 * 3.0f - t3 * 3.0f + t * 3.0f + 1.0f) / 6.0f, t3 / 6.0f};
    Point sum;
    for (size_t k = 0; k < share.size(); ++k) {
        sum.x += way[k].x * share[k];
        sum.y += way[k].y * share[k];
        sum.z += way[k].z * share[k];
    }
    const int near = std::clamp(static_cast<int>(sum.z) + 300, 0, 600);
    const float away = 400.0f - sum.z;
    const int x = engine.width / 2 - static_cast<int>(sum.x * -800.0f / away) * engine.width / 800;
    const int y = engine.height / 2 - static_cast<int>(sum.y * -700.0f / away) * engine.height / 600;
    const auto sized = [near](int whole) { return whole * near * 3 / 4 / 600 + whole / 4; };
    picture.setSize(sized(picture.canvasWidth()), sized(picture.canvasHeight()));
    picture.setPlace(real(x) - real(static_cast<int>(picture.width) / 2), real(y) - real(static_cast<int>(picture.height) / 2));
    picture.drawPlain((near * 55 / 600 + 200) * brightness / 255);
    return near;
}

void LitbusFlight::draw(Engine& engine, Image& picture, int64_t now) {
    for (size_t i = 0; i < points_.size(); ++i) {
        const auto& points = points_[i];
        std::array<Point, 4> way;
        for (size_t k = 0; k < way.size(); ++k) way[k] = points[(static_cast<size_t>(std::max(at_[i], 0)) + k) % points.size()];
        show(engine, picture, way, real(static_cast<int>((now - since_[i]) * 1000 / period_[i])) / 1000.0f, 255);
        if (now - since_[i] >= period_[i]) {
            if (++at_[i] >= kPoints) at_[i] = 0;
            since_[i] = now;
            period_[i] = 2500;
        }
        // (At its ninth point the first one draws new points beyond the end of the exe's own table; no scene lasts that long.)
    }
}

// ---- cHamon

namespace {

using Ring = LitbusHamon::Ring;

constexpr std::array<Ring, 1> kRings0{{{79, 20, -20, 0, 10000, 6500, 10000}}};
constexpr std::array<Ring, 3> kRings1{{{49, 840, 200, 0, 4000, 2000, 4000}, {49, 40, 500, 3000, 7000, 5000, 7000}, {39, 500, 400, 5000, 8500, 6500, 8500}}};
constexpr std::array<Ring, 6> kRings2{{{39, 200, 400, 0, 2000, 1500, 2000},
                                       {39, 400, 100, 1500, 3500, 3000, 3500},
                                       {39, 600, 300, 2800, 4800, 4300, 4800},
                                       {39, 300, 350, 3600, 5600, 5100, 5600},
                                       {39, 550, 200, 4400, 6400, 5400, 6400},
                                       {39, 300, 200, 5400, 7400, 6400, 7400}}};
constexpr std::array<Ring, 10> kRings3{{{39, 200, 200, 0, 2000, 1500, 2000},
                                        {39, 400, 500, 1300, 3300, 2800, 3300},
                                        {39, 600, 300, 2500, 4500, 4000, 4500},
                                        {39, 300, 250, 3000, 5000, 4500, 5000},
                                        {39, 550, 400, 3500, 5500, 4500, 5500},
                                        {39, 400, 200, 4000, 6000, 5500, 6000},
                                        {39, 300, 400, 4500, 6500, 6000, 6500},
                                        {29, 430, 280, 5500, 7000, 6500, 7000},
                                        {89, 400, 300, 6600, 9500, 8500, 9500},
                                        {89, 400, 300, 6650, 9550, 6550, 7300}}};
constexpr std::array<Ring, 2> kRings4{{{89, 400, 300, 0, 9850, 7000, 9850}, {89, 400, 300, 150, 10000, 150, 2500}}};

struct WaterScene {
    int length;
    std::span<const Ring> rings;
};

constexpr std::array<WaterScene, 5> kWaterScenes{{{2000, kRings0}, {3600, kRings1}, {6000, kRings2}, {6000, kRings3}, {2000, kRings4}}};

}  // namespace

LitbusHamon::LitbusHamon(Engine& engine) : LitbusEffect(engine), list_(engine), rings_(10), flight_(seedNow()) {
    stepsItself(black_), stepsItself(white_);
    for (Shown& ring : rings_) stepsItself(ring.alpha), ring.alpha.skips = true;  // 0x498190
    black_.skips = white_.skips = true;
}

void LitbusHamon::startFromScript(ScriptVm& script) {
    if (jumping()) {
        if (startedWithParents()) end();
        return;
    }
    which_ = script.asContext()->operands().i16();
    if (!startedWithParents()) start();
    hold();
}

void LitbusHamon::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x626e);
    list.add(FileKind::Images, 0x659b);
    if (which_ == 4) list.add(FileKind::Effects, 0x314f1);
}

void LitbusHamon::onStart() {
    drawn_ = false;
    white_.put(0);
    for (Shown& ring : rings_) ring.used = false;
}

void LitbusHamon::addRing(const Ring& ring) {
    const auto it = std::find_if(rings_.begin(), rings_.end(), [](const Shown& shown) { return !shown.used; });
    if (it == rings_.end()) return;
    const auto part = [this](int parts) { return length_ * parts / 10000; };
    it->used = true;
    it->radius = ring.radius;
    it->x = engine_.width * ring.x / 800;
    it->y = engine_.height * ring.y / 600;
    it->since = milliseconds() + part(ring.begins);
    it->growsFor = (ring.grown - ring.begins) * length_ / 10000;
    it->alpha.put(255);
    it->fadesAt = part(ring.fades) - part(ring.begins);
    if (it->fadesAt == 0) it->fadesAt = 1;
    it->fadesFor = (ring.gone - ring.fades) * length_ / 10000;
}

void LitbusHamon::main() {
    black_.put(255);
    black_.rise(60);
    while (changes(black_)) Fiber::yield();
    Image& water = open(list_, 0x626e);
    water.setPlace(0, 0);
    showAs(water, 0, 0, 0);
    if (which_ == 3) flight_.begin(water.services(), engine_.width, engine_.height, milliseconds());
    light_ = &open(list_, 0x659b);
    light_->params.mode = kModeAdd;
    black_.fall(which_ == 3 ? 90 : 60);
    drawn_ = true;
    while (changes(black_)) Fiber::yield();

    int64_t since = milliseconds();               // +0xbe0
    // +0x9fc, 0x54b9e5: 100 * n puts the rings of the n-th water in, 100 * n + 1 waits for its length, -1 a last moment, -2 and -3
    // the black that comes and goes. A number that has no water waits for good.
    for (int state = which_ * 100;;) {
        pass();
        if (state >= 0 && state % 100 == 0 && state / 100 < static_cast<int>(kWaterScenes.size())) {
            const WaterScene& scene = kWaterScenes[static_cast<size_t>(state / 100)];
            if (state == 400) playSound(0x314f1);
            length_ = scene.length;
            for (const Ring& ring : scene.rings) addRing(ring);
            ++state;
        }
        if (state > 0 && state % 100 == 1) {
            if (milliseconds() - since < length_ && !cut()) continue;
            if (state != 301) since = milliseconds() + 500;  // 0x54baa7, 0x54c233; the fourth water goes at once (0x54bfbc -> 0x54bac7)
            state = -1;
        } else if (state == -1) {
            if (milliseconds() - since < 0 && !cut()) continue;
            black_.put(255);  // (its white one, +0xb74, never shows)
            black_.rise(48);
            state = -2;
        } else if (state == -2) {
            if (changes(black_)) continue;
            drawn_ = false;
            black_.fall(60);
            state = -3;
        } else if (state == -3 && !changes(black_)) {
            break;
        }
    }
    goOn();
}

void LitbusHamon::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    if (drawn_) {
        list_.draw();
        const int64_t now = milliseconds();
        for (Shown& ring : rings_) {
            const int passed = static_cast<int>(now - ring.since);
            if (!ring.used || passed < 0) continue;
            if (valueOf(ring.alpha) == 0) continue;
            if (ring.fadesAt != 0 && passed > ring.fadesAt) {
                ring.alpha.fall(ring.fadesFor * 60 / 1000);
                ring.fadesAt = 0;
            }
            const float radius = ring.growsFor == 0 ? 0.0f : real(ring.radius * passed) / real(ring.growsFor);
            if (radius <= 88.0f)
                engine_.canvas->circleAtTask(real(ring.x), real(ring.y), radius * 3.75f * 2.0f, static_cast<uint32_t>(std::min(valueOf(ring.alpha), 255)) << 24 | 0xa88f70);
            if (passed >= ring.growsFor) ring.used = false;
        }
        if (which_ == 3 && light_) flight_.draw(engine_, *light_, now);
    }
    plate(kBlack, std::min(valueOf(black_), 255));
    plate(kWhite, std::min(valueOf(white_), 255));
}

// ---- cMuscleCarnival

namespace {

constexpr int kVarCarnival = 0x404;

}  // namespace

LitbusMuscleCarnival::LitbusMuscleCarnival(Engine& engine) : LitbusEffect(engine), list_(engine) {
    stepsItself(black_);
    rule(TaskRule::OldPictureMoves) = true;
    black_.skips = true;
}

void LitbusMuscleCarnival::startFromScript(ScriptVm& script) {
    restored_ = false;
    const int which = script.asContext()->operands().i16();
    if (!jumping()) {
        if (which != 0) {
            if (!startedWithParents()) return;
            hold();
            ++step;
        } else if (!startedWithParents()) {
            setVariable(kVarCarnival, 1);
            atOnce_ = hurried();
            start();
            hold();
        }
        return;
    }
    setVariable(kVarCarnival, which == 0 ? 1 : 0);
    if (which == 0) return;
    if (startedWithParents()) end();
    else requestFiles();
}

void LitbusMuscleCarnival::listFiles(FileList& list) {
    for (int id = 0x6535; id <= 0x6538; ++id) list.add(FileKind::Images, id);
}

void LitbusMuscleCarnival::onStart() { drawn_ = over_ = false; }

void LitbusMuscleCarnival::main() {
    for (int i = 0; i < 4; ++i) sheets_[static_cast<size_t>(i)] = &open(list_, 0x6535 + i);
    shown_ = {&list_.add(*sheets_[0]), &list_.add(*sheets_[2]), &list_.add(*sheets_[0]), &list_.add(*sheets_[3])};
    engine_.clock->countNextAsOne();
    Fiber::yield();
    const int width = engine_.width;
    for (int i = 0; i < 4; ++i) {
        Image& image = *shown_[static_cast<size_t>(i)];
        showAs(image, 0, 0, 0);
        image.setPlace(width * i / 2 - width / 2, 0);
        slideX(image, -width, (static_cast<int>(image.place[0].x.value()) + width) * 180 / width);
    }
    if (!atOnce_) {
        black_.put(255);
        black_.fall(30);
    }
    since_ = milliseconds();
    if (!restored_) goOn();
    drawn_ = true;
    while (step == 0) Fiber::yield();
    setVariable(kVarCarnival, 0);
    engine_.messageWin().close(20, true);
    black_.put(255);
    black_.rise(30);
    over_ = true;
    while (!hurried() && changes(black_)) Fiber::yield();
    goOn();
}

void LitbusMuscleCarnival::prepareDraw() {
    if (!drawn_ || engine_.images->framesStandStill) return;  // [0xee00e2], 0x557dc9
    const int64_t passed = milliseconds() - since_;
    Image& ground = *sheets_[passed / 400 % 2 != 0 ? 1 : 0];
    shown_[0]->follow(ground);
    shown_[2]->follow(ground);
    float jump = cosineOf(static_cast<float>(passed) * kPi / 540.0f) * 72.0f;
    if (jump < 0.0f) jump *= 0.5f;
    for (size_t i = 0; i < shown_.size(); ++i) {
        ImageRef& image = *shown_[i];
        if (i % 2 != 0) image.place[2].y.put(jump + 36.0f);
        if (!slides(image)) {
            image.setPlace(engine_.width, 0);
            slideX(image, -engine_.width, 360);
        }
        if (i % 2 != 0) image.follow(*sheets_[image.place[0].x.value() >= 0.0f ? 3 : 2]);
    }
}

void LitbusMuscleCarnival::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene || !drawn_ || engine_.images->framesStandStill) return;  // 0x558119
    plate(kBlack, 255);
    list_.draw();
    plate(kBlack, std::min(valueOf(black_), 255));
}

bool LitbusMuscleCarnival::rebuild() {
    if (variable(kVarCarnival) == 0) {
        if (startedWithParents()) end();
        return false;
    }
    if (startedWithParents() && over_) end();
    if (!startedWithParents()) {
        atOnce_ = restored_ = true;
        start();
    }
    return false;
}

// ---- cFinalKinniku

LitbusFinalKinniku::LitbusFinalKinniku(Engine& engine) : LitbusEffect(engine), list_(engine) {
    stepsItself(black_), stepsItself(white_), stepsItself(dark_);
    black_.skips = white_.skips = dark_.skips = true;
}

void LitbusFinalKinniku::startFromScript(ScriptVm& script) {
    const int which = script.asContext()->operands().i16();
    if (jumping()) {
        recordPicture(0, 0, 0x529, 0, 0);
    } else if (which == 0) {
        startAgain();
        hold();
    } else if (which == 1 && startedWithParents()) {
        end();
    }
}

void LitbusFinalKinniku::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x529);  // 0x54a070
    for (int id = 0x652c; id <= 0x6531; ++id) list.add(FileKind::Images, id);
}

void LitbusFinalKinniku::leavePicture() {
    recordPicture(0, 0, 0x529, 0, 0);
    drawRecords(0);
}

void LitbusFinalKinniku::main() {
    for (int i = 0; i < 6; ++i) pictures_[static_cast<size_t>(i)] = &open(list_, 0x6531 - i);
    followSkipping(list_);
    const int height = engine_.height, top = height * -22 / 544;
    auto& [ground, second, third, tinted, fifth, last] = pictures_;
    for (Image* image : {ground, tinted, fifth, last}) image->setPlace(0, top);
    second->setPlace(0, height * 22 / 448 + top);
    third->setPlace(0, height * 89 / 448 + top);
    showAs(*ground, 0, 0, 0);
    showAs(*second, 600, 0, 0);
    slideY(*second, top, 600);
    showAs(*tinted, 0, 0, 0);
    dark_.put(255);
    dark_.fall(240);
    showAs(*third, 0, 0, 0);
    third->wait = 240;
    slideY(*third, top, 480);
    showAs(*fifth, 0, 0, 0);
    fifth->wait = 240;
    slideY(*fifth, fifth->canvasHeight() * 40 / 448 + top, 480);
    showAs(*last, 120, 0, 0);
    last->alpha.delay = 660.0f;
    black_.put(255);
    black_.fall(60);
    drawn_ = true;
    const bool hurriedOnce = hurried();  // 0x54a71a: then it is over at once
    const int64_t since = milliseconds();
    enum { Shows, Whitens, Clears } state = Shows;
    for (;; Fiber::yield()) {
        // 0x54a769: looked at first in every frame, whatever is being shown.
        if (focused() && (tapped() || goOnPressed() || hurried() || hurriedOnce)) {
            black_.put(0);
            white_.put(0);
            leavePicture();
            break;
        }
        if (state == Shows) {
            if (milliseconds() - since < 9000 && !hurriedOnce) continue;
            white_.put(255);
            white_.rise(180);
            state = Whitens;
        } else if (state == Whitens) {
            if (changes(white_)) continue;
            leavePicture();
            white_.fall(12);
            state = Clears;
        } else if (!changes(white_)) {
            break;
        }
    }
    goOn();
}

void LitbusFinalKinniku::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene && drawn_) {
        const int light = std::clamp(255 - valueOf(dark_), 0, 255);
        pictures_[3]->setColor(255, light, light, light);
        list_.draw();
        plate(kBlack, std::min(valueOf(black_), 255));
    } else if (drawStep == DrawStep::SceneOver) {
        plate(kWhite, std::min(valueOf(white_), 255));
    }
}

// ---- cDensen

LitbusDensen::LitbusDensen(Engine& engine) : LitbusEffect(engine), list_(engine) {
    white_.skips = true;
    stepsItself(white_);
}

void LitbusDensen::startFromScript(ScriptVm& script) {
    if (jumping()) return;
    first_ = script.asContext()->operands().i16();
    if (!startedWithParents()) start();
}

void LitbusDensen::listFiles(FileList& list) {
    for (int i = 0; i < 3; ++i) list.add(FileKind::Images, first_ + i);
}

void LitbusDensen::onStart() {
    takesInput = true;
    engine_.tasks->findActive();
    white_.fall(0);
    pictures_ = {};
    flash_ = 0;
}

void LitbusDensen::main() {
    const bool wires = first_ == 0x6581, turned = first_ == 0x6584;
    const int width = engine_.width, height = engine_.height;
    const int64_t began = milliseconds();
    since_ = clock();
    for (int i = 0; i < 3; ++i) {
        Image& image = list_.add();
        Zoom& zoom = zooms_[static_cast<size_t>(i)];
        take(image, first_ + i);
        if (wires) {
            showAs(image, 20, 0, 0);
            image.setPlace(0, 64);
            image.setSize(width, height * 448 / 544);
            image.alpha.delay = real(i * 10);
            zoomAt(zoom, 1.0f, 1.0f, real(width), 112.0f);
            zoomOver(zoom, 1.5f, 1.5f, real(width), 112.0f, 8, 1, i * 10);
        } else if (turned) {
            showAs(image, 8, 0, 0);
            image.setPlace(width * 56 / 960, 0);
            const float middle = real(width * 736 / 960 / 2);
            zoomAt(zoom, 1.0f, 1.0f, middle, real(height / 2));
            zoomOver(zoom, 2.0f, 2.0f, middle, real(height / 2), 18, 1, 0);
        }
        pictures_[static_cast<size_t>(i)] = &image;
    }
    for (;; Fiber::yield()) {
        if (cut()) return;
        if (std::none_of(pictures_.begin(), pictures_.end(), [](const Image* image) { return isThere(*image); })) return;
        if (wires || turned) {
            if (flash_ == 0 && milliseconds() - began >= (wires ? 300 : 200)) {
                white_.put(255);
                ++flash_;
            } else if (flash_ == 1 && stateOf(white_) != Fader<int>::Rising) {
                white_.fall(30);
                ++flash_;
            }
        }
        for (int i = 0; i < 3; ++i) {
            Image& image = *pictures_[static_cast<size_t>(i)];
            if (!isThere(image) || image.leaving || stillMoves(image)) continue;
            image.fadeOut(60);
            image.alpha.delay = real(i * 10);
        }
    }
}

void LitbusDensen::prepareDraw() {
    if (first_ != 0x6581 && first_ != 0x6584) return;
    const int64_t passed = clock() - since_;
    // 0x5d08a5: twelve frames until the pictures stand upright.
    const float away = passed < 12 ? std::fabs(sineOf(real(static_cast<int>(12 - passed)) * kPi / 24.0f)) : 0.0f;
    for (size_t i = 0; i < pictures_.size(); ++i) {
        Image* const image = pictures_[i];
        if (!image) continue;
        if (first_ == 0x6584) turnTo(*image, (1.0f - away) * 180.0f, image->canvasWidth() / 2, image->canvasHeight() / 2);
        zooms_[i].step(engine_.motion, engine_.motionRules);  // 0x484b90
        image->wear(zooms_[i]);                               // 0x485770
    }
}

void LitbusDensen::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    list_.draw();
    plate(kWhite, std::min(valueOf(white_), 255));
}

// ---- cSayaLtB

namespace {

constexpr int kSpeck = 26011, kSpeckGround = 60029, kSpeckSound = 202000;
// 0x602ad0: the way of the one speck. The exe has 32 points and draws new ones later; the scene is over before the eighth.
constexpr std::array<LitbusFlight::Point, 11> kSpeckWay{{{139, -251, -309}, {43, 270, 227}, {172, 359, 147}, {-372, -300, 200},
                                                         {11, 9, -142}, {372, 300, -400}, {-356, 78, -147}, {41, 278, -296},
                                                         {-349, 8, 206}, {221, 219, -177}, {230, -85, -203}}};
constexpr int kRingFrames = 39;

}  // namespace

LitbusSaya::LitbusSaya(Engine& engine) : LitbusEffect(engine), list_(engine) {
    speckAlpha_.skips = true;
    stepsItself(speckAlpha_);
}

void LitbusSaya::startFromScript(ScriptVm&) {
    if (!startedWithParents()) start();
    hold();
}

void LitbusSaya::listFiles(FileList& list) {
    for (const int id : {kSpeck, kSpeckGround}) list.add(FileKind::Images, id);
    list.add(FileKind::Effects, kSpeckSound);  // 0x601ef0
}

void LitbusSaya::onStart() {
    if (!engine_.messageWin().startedWithParents()) engine_.messageWin().start();
    drawn_ = false;
    ring_ = {};
    dark_ = 0;
}

// The jump comes from a black scene.
void LitbusSaya::onScriptInit() {
    recordOnly(65001);
    end();
}

void LitbusSaya::main() {
    at_ = 0;
    since_ = milliseconds();
    period_ = 1250;
    speckAlpha_.put(255);
    speck_ = &open(list_, kSpeck);
    speck_->params.mode = kModeAdd;
    engine_.screen().showPicture(kSpeckGround, 60);
    drawn_ = true;
    while (screenChanges()) Fiber::yield();
    // +0xbdc counts 330 frames and then 80 down to nothing, and what comes then has a frame of its own (0x6024d8, 0x602502, 0x602565).
    for (int left = 331; left > 0; --left) Fiber::yield();
    speckAlpha_.fall(60);
    for (int left = 81; left > 0; --left) Fiber::yield();
    while (++dark_ < kDarkens) Fiber::yield();
    engine_.screen().showPicture(65001, 1);
    do Fiber::yield();
    while (screenChanges());
    dark_ = 0;
    Fiber::yield();
    goOn();
}

void LitbusSaya::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene || !drawn_) return;
    list_.draw();
    if (speck_ && speck_->stateNow() != -1) {
        if (ring_.shown) {
            const int alpha = ring_.frame <= 30 ? 255 : (kRingFrames - ring_.frame) * 255 / (kRingFrames - 30);
            engine_.canvas->circleAtTask(real(ring_.x), real(ring_.y), real(ring_.frame) * 1.875f * 2.0f, static_cast<uint32_t>(std::min(alpha, 255)) << 24 | 0xa88f70);
            if (++ring_.frame >= kRingFrames) ring_.shown = false;
        }
        const int64_t passed = milliseconds() - since_;
        std::array<LitbusFlight::Point, 4> way;
        for (size_t k = 0; k < way.size(); ++k) way[k] = kSpeckWay[(at_ + k) % kSpeckWay.size()];
        const int near = LitbusFlight::show(engine_, *speck_, way, real(static_cast<int>(passed * 1000 / period_)) / 1000.0f, valueOf(speckAlpha_));
        // A ring and a sound where it comes by, at each frame that it does.
        if (near >= 200 && near <= 220) {
            ring_ = {true, 0, static_cast<int>(speck_->place[0].x.value()), static_cast<int>(speck_->place[0].y.value())};
            playSound(kSpeckSound);
        }
        if (passed >= period_) {
            ++at_;
            since_ = milliseconds();
            period_ = 2500;
        }
    }
    if (dark_ != 0) plate(kBlack, std::min(dark_ * 255 / kDarkens, 255));
}

}  // namespace nyan::luca
