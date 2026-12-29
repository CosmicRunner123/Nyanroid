// The game of the two gauges in Little Busters! English Edition: tasks/litbus_swing.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_swing.hpp"

#include <algorithm>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kSides = 0x63d2, kFirstPicture = 0x63d3;
constexpr int kFrame = 0x63e0, kCover = 0x63e2, kGauge = 0x63e4;  // two each, the second one behind the first
constexpr int kTitle = 0x6442, kHelp = 0x63d0;
constexpr int kFirstSound = 0x314a2, kLastSound = 0x314a6;

constexpr int kVarResult = 0x1775;
constexpr int kShakeList = 2;

constexpr int kLeftX = 0x12, kLeftY = 0x98, kRightX = 0x2f5, kRightY = 0x6d;
constexpr std::array<int, 2> kFrameX{0x17a, 0x330}, kGaugeX{0x195, 0x34d};
constexpr int kFrameY = 0x48, kGaugeFoot = 0x17b;

// Which pictures come for a result, and how many with the first: 0x5938a7, 0x592178.
struct Pictures {
    int first = 0, count = 4;
};
Pictures picturesOf(int32_t result) {
    return result == 1 ? Pictures{0x63d7, 4} : result == 2 ? Pictures{0x63db, 5} : Pictures{kFirstPicture, 4};
}

void writeHeight(Bytes& out, const LitbusSwing::Gauge& gauge) {
    const auto shown = static_cast<uint16_t>(gauge.shown());
    out.push_back(static_cast<uint8_t>(shown));
    out.push_back(static_cast<uint8_t>(shown >> 8));
}

int readHeight(ByteReader& in) { return in.remaining() >= 2 ? static_cast<int16_t>(in.u16()) : 0; }

}  // namespace

LitbusSwing::LitbusSwing(Engine& engine) : LitbusEffect(engine), sheets_(engine), back_(engine), front_(engine) {
    usesPhases = true;
    flash_.skips = true;  // 0x1027f88
    stepsItself(flash_);
    if (engine.exe) heights_ = readExeNumbers(*engine.exe, little_busters::kResultHeights);
}

// ---- arithmetic

void LitbusSwing::Gauge::step(int units, RandomGenerator& random) {
    if (passed == 0) period = random.next() % 18 * 2 + 24;
    const int half = period / 2;
    value = height * (passed > half ? period - passed : passed) / half;
    passed = passed + units >= period ? 0 : passed + units;
}

int LitbusSwing::resultOf(int first, int second) {
    const int a = std::min(first, kTop), b = std::min(second, kTop);
    if (a >= 270 && b >= 270) return 0;
    if (a >= 94 && b >= 94) return 1;
    if (a < 94 && b >= 243) return 3;
    if (a >= 243 && b < 94) return 4;
    return 2;
}

// ---- the task

int32_t LitbusSwing::result() const { return variable(kVarResult); }

void LitbusSwing::listFor(FileList& files, int mode, int32_t result) const {
    if (mode == 0 || mode == 2) {
        for (const int id : {kSides, 0x63e0, 0x63e1, 0x63e2, 0x63e3, kFirstPicture, 0x63e4, 0x63e5, kTitle, kHelp}) files.add(FileKind::Images, id);
        for (int id = kFirstSound; id <= kLastSound; ++id) files.add(FileKind::Effects, id);
    }
    if (mode != 1) return;
    const Pictures pictures = picturesOf(result);
    for (int i = 1; i < pictures.count; ++i) files.add(FileKind::Images, pictures.first + i - 1);
}

void LitbusSwing::startFromScript(ScriptVm& vm) {
    mode_ = vm.operands().i16();
    if (mode_ == 0) {
        holdFrom(vm);
        if (!startedWithParents()) start();
        first_ = second_ = {0, kTop + 1, 0, 0};
        script().marks.skipping = false;
        script().tellOthers();
        return;
    }
    if (mode_ != 1) return;
    if (jumping()) {  // (it also lets go of the files that were read ahead)
        end();
        clearRecords(1, -1);
        script().commands().draw(script().context(), 0, 0, -1, -1, -1, -1, false);  // 0x5170b0
        vm.running = false;
        return;
    }
    if (!startedWithParents()) return;
    holdFrom(vm);
    phase_ = 100;
    filesOfResult_.clear(*engine_.loader);
    listFor(filesOfResult_, mode_, result());
    filesOfResult_.complete(*engine_.loader);
    filesOfResult_.request(*engine_.loader);
    takesInput = true;
    tasks().findActive();
}

void LitbusSwing::filesOfWalk(Context& walker, FileList& list) {
    const int mode = walker.operands().i16();
    listFor(list, mode, walker.read(kVarResult));
}

void LitbusSwing::onStart() {
    pause_ = count_ = 0;
    drawn_ = false;  // (and +0xd28, that nothing reads)
    random_.seed(seedNow());
}

bool LitbusSwing::onOpen() {
    Image& sides = open(sheets_, kSides);
    left_ = &back_.add(sides);
    right_ = &back_.add(sides);
    const auto two = [&](std::array<Image*, 2>& images, int id) {
        for (int i = 0; i < 2; ++i) images[static_cast<size_t>(i)] = &open(front_, id + i);
    };
    two(frame_, kFrame);
    two(gauge_, kGauge);
    two(cover_, kCover);
    title_ = &open(front_, kTitle);
    help_ = &open(front_, kHelp);
    scene_.fill(nullptr);
    scene_[0] = &open(back_, kFirstPicture);
    left_->setSource(0.0f, 0.0f, 466.0f, 682.0f);
    right_->setSource(682.0f, 0.0f, 586.0f, 682.0f);
    scene_[0]->setPlace(Image::kMiddle, 0);
    scene_[0]->place[2].put(-10.0f, -48.0f);
    showAs(*scene_[0], 0, 0, 0);
    clearRecords(1, -1);
    drawRecords(0);  // 0x592909
    drawn_ = true;
    if (mode_ == 0) titles();
    if (mode_ == 2) standing();
    return false;
}

void LitbusSwing::titles() {
    title_->delay = 15;
    showAs(*title_, 30, 0, 0);
    title_->setPlace(0, Image::kMiddle);
    help_->delay = 15;
    showAs(*help_, 0, 0, 0);
    help_->setPlace(engine_.width, Image::kMiddle);
    slideX(*help_, 0, 30);
    showAs(*left_, 0, 0, 0);
    left_->setPlace(kLeftX - engine_.width, kLeftY);
    slideX(*left_, kLeftX, 15);
    showAs(*right_, 0, 0, 0);
    right_->setPlace(engine_.width + kRightX, kRightY);
    slideX(*right_, kRightX, 15);
    for (size_t i = 0; i < 2; ++i)
        for (Image* image : {frame_[i], cover_[i]}) {
            showAs(*image, 15, 0, 0);
            image->setPlace(kFrameX[i], kFrameY);
        }
    for (const auto& [image, gauge] : {std::pair{gauge_[0], &first_}, std::pair{gauge_[1], &second_}})
        image->setSource(0.0f, static_cast<float>(kTop - gauge->shown()), 38.0f, static_cast<float>(gauge->shown()));
    phase_ = 0;
    takesInput = true;
    tasks().findActive();
}

void LitbusSwing::showGauge(Image& image, const Gauge& of, int x) {
    image.setPlace(x, kGaugeFoot - of.shown());
    image.setSource(0.0f, static_cast<float>(kTop - of.shown()), 38.0f, static_cast<float>(of.shown()));
}

void LitbusSwing::standing() {
    showAs(*left_, 0, 0, 0);
    left_->setPlace(kLeftX, kLeftY);
    showAs(*right_, 0, 0, 0);
    right_->setPlace(kRightX, kRightY);
    engine_.screen().initPicture(1, -1);                // 0x4b6d80
    engine_.screen().startDraw(0, 0, -1, -1, -1, false);  // 0x4b7200
    for (size_t i = 0; i < 2; ++i)
        for (Image* image : {frame_[i], cover_[i]}) {
            showAs(*image, 0, 0, 0);
            image->setPlace(kFrameX[i], kFrameY);
        }
    showAs(*gauge_[0], 0, 0, 0);
    showAs(*gauge_[1], 0, 0, 0);
    showGauge(*gauge_[0], first_, kGaugeX[0]);
    showGauge(*gauge_[1], second_, kGaugeX[1]);
    phase_ = 5;
}

bool LitbusSwing::stopped() const {
    // 0x434370(1); the other keys are 0x4000 and, above, 0x40002.
    const Keys& keys = engine_.input->keys;
    return keys.isPressed(Action::GoOn) || keys.isPressed(bits(Key::Cancel, Key::Space, Key::X));
}

bool LitbusSwing::onContinue() {
    if (pause_ != 0) {
        --pause_;
        return true;
    }
    switch (phase_) {
        case 0:
            if (mode_ == 0) {
                if (changesInAnyWay(*frame_[0])) return true;
                playSound(0x314a2);
                Screen& screen = engine_.screen();
                for (int i = 0; i < 3; ++i) screen.shakeList(-1, i, false, kShakeList, 0);
                screen.startDraw(0, 0, -1, -1, -1, false);
            }
            ++phase_;
            [[fallthrough]];
        case 1:
            if (stillMoves(back_)) return true;
            ++phase_;
            takesInput = true;
            tasks().findActive();
            [[fallthrough]];
        case 2:
            languageKey();  // 0x432da0
            if (!stopped() && !tapped()) return true;
            for (Image* image : {title_, help_}) {
                slideX(*image, -engine_.width, 30);
                image->fadeOut(30);
            }
            ++phase_;
            return true;
        case 3:
            if (stillMoves(sheets_)) return true;
            showAs(*gauge_[0], 0, 0, 0);
            showAs(*gauge_[1], 0, 0, 0);
            first_ = second_ = {0, kTop + 1, 0, 0};
            ++phase_;
            [[fallthrough]];
        case 4: {
            first_.step(frameStep(), random_);
            second_.step(frameStep(), random_);
            showGauge(*gauge_[0], first_, kGaugeX[0]);
            showGauge(*gauge_[1], second_, kGaugeX[1]);
            Pointers& pointers = engine_.input->pointers;
            if (!stopped() && !pointers.pressed(0)) return true;
            setVariable(kVarResult, resultOf(first_.value, second_.value));
            pointers.use(0);
            takesInput = false;
            tasks().findActive();
            goOn();
            script().startReadingAhead(true);  // 0x4c1510
            ++phase_;
            return true;
        }
        case 100:
            if (filesOfResult_.wait(*engine_.loader)) return true;
            openResult();
            ++phase_;
            [[fallthrough]];
        case 101:
            if (stillMoves(sheets_)) return true;
            slideYBy(*left_, 0x28, 15);
            slideYBy(*right_, 0x28, 15);
            playSound(0x314a3);
            if (result() == 0) slideYBy(*scene_[0], 0x6a, 60);
            else slideYBy(*scene_[0], result() == 2 ? 0x35 : 0x50, 30);
            ++phase_;
            count_ = 0;
            [[fallthrough]];
        case 102: fly(); return true;
        case 103:
            playSound(result() == 2 ? 0x314a6 : 0x314a5);
            count_ = 0;
            pause_ = 2;
            for (const auto& [side, by] : {std::pair{left_, -engine_.width}, std::pair{right_, engine_.width}})  // 0x45d5d0
                side->moveSlotTo(0, static_cast<float>(static_cast<int>(side->place[0].x.value() + static_cast<float>(by))), side->place[0].y.value(), 15, 0);
            ++phase_;
            return true;
        case 104: {
            scene_[static_cast<size_t>(count_)]->drop();
            if (++count_ >= pictures_) {
                drawn_ = false;
                takesInput = false;
                tasks().findActive();
                return false;
            }
            Image& image = *scene_[static_cast<size_t>(count_)];
            if (result() == 3) turnBy(image, -15.0f);
            if (result() == 4) turnTo(image, 15.0f, image.placedWidth() / 2, image.placedHeight());  // 0x5942c8, 0x5942dc
            image.setPlace(Image::kMiddle, 0);
            showAs(image, 0, 0, 0);
            pause_ = 2;
            return true;
        }
        default: return true;
    }
}

void LitbusSwing::openResult() {
    const int32_t what = result();
    const Pictures pictures = picturesOf(what);
    pictures_ = pictures.count;
    for (int i = 1; i < pictures_; ++i) {
        Image& image = open(back_, pictures.first + i - 1);
        scene_[static_cast<size_t>(i)] = &image;
        const size_t row = static_cast<size_t>(what) * 5 + static_cast<size_t>(i) - 1;
        const int32_t height = what >= 0 && row < heights_.size() ? heights_[row] : 0;
        image.place[2].put(-12.0f, static_cast<float>((height - 0x22) * 1280 / 960));
    }
    showAs(*left_, 0, 0, 0);
    left_->setPlace(kLeftX, kLeftY);
    showAs(*right_, 0, 0, 0);
    right_->setPlace(kRightX, kRightY);
    count_ = 0;
    for (size_t i = 0; i < 2; ++i)
        for (Image* image : {frame_[i], cover_[i], gauge_[i]}) image->fadeOut(15);
}

void LitbusSwing::turnBy(Image& image, float degrees) {
    turnTo(image, degrees, image.placedWidth() / 2, engine_.height - static_cast<int>(scene_[0]->place[2].y.value()));  // 0x593fad
}

void LitbusSwing::fly() {
    ++count_;
    if (result() == 0 && !stillMoves(back_)) {
        playSound(0x314a4);
        flash_.put(0xff);
        flash_.fall(9);
        pause_ = 30;
    }
    if (result() == 3) turnBy(*scene_[0], static_cast<float>(-count_) * 0.5f);
    if (result() == 4) turnBy(*scene_[0], static_cast<float>(count_) * 0.5f);
    if (!stillMoves(back_)) ++phase_;
}

void LitbusSwing::draw(DrawStep step) {
    if (step != DrawStep::Scene || engine_.images->framesStandStill) return;  // (a page covers it: [0xee00e2], 0x594540)
    if (drawn_) {
        back_.draw();
        sheets_.draw();
        front_.draw();
    }
    if (const int alpha = valueOf(flash_); alpha != 0) plate(0xffffff, std::min(alpha, 0xff));
}

// ---- a save: whether it runs and how high the gauges stand

void LitbusSwing::writeState(Bytes& out) {
    out.push_back(startedWithParents() ? 1 : 0);
    writeHeight(out, first_);
}

void LitbusSwing::readState(ByteReader& in) {
    saved_ = in.remaining() >= 1 ? in.u8() : 0;  // nothing left: 0
    first_ = {readHeight(in), kTop + 1, 0, first_.period};
}

void LitbusSwing::writeStateLate(Bytes& out) { writeHeight(out, second_); }

void LitbusSwing::readStateLate(ByteReader& in) { second_ = {readHeight(in), kTop + 1, 0, second_.period}; }

bool LitbusSwing::rebuild() {
    if (saved_ != 0) {
        mode_ = 2;
        if (!startedWithParents()) {
            script().marks.skipping = false;
            script().tellOthers();
            start();
        }
    } else if (startedWithParents()) {
        end();
    }
    return false;
}

}  // namespace nyan::luca
