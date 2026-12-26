#include "nyan/luca/tasks/air_event.hpp"

#include "nyan/common/error.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kLeafSheet = 0x61f8;
constexpr int kCell = 90;
constexpr int kLeafSize = 180;
constexpr int kCellsInRow = 32;
constexpr int kTurn = 64;

constexpr int kTallPicture = 0x48a;
constexpr int kWhitePicture = 65000;
constexpr int kAbove = -1009;       // where it starts, and how far it comes down
constexpr int kScrollFrames = 5400;
constexpr int kWhiteFrames = 120;

}  // namespace

// ---- both ---------------------------------------------------------------------------------------------------------------

AirEvent::AirEvent(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::OldPictureMoves) = true;  // +0xdae
}

// Slot 1: the key for a whole message still counts while the scene moves.
void AirEvent::beforeFibers() {
    Script& script = engine_.script();
    if (script.hasFocus() && engine_.input->keys.isPressed(Action::NextWholeMessage)) script.setRunMode(RunMarks::kNextWhole);
}

void AirEvent::draw(DrawStep step) {
    if (step == DrawStep::Scene && ready_) list_.draw();
}

void AirEvent::onEnd() { ready_ = false; }
void AirEvent::resetFields() { shown_ = 0; }
void AirEvent::writeState(Bytes& out) { out.push_back(static_cast<uint8_t>(shown_)); }
void AirEvent::readState(ByteReader& in) { shown_ = in.remaining() == 0 ? 0 : static_cast<int8_t>(in.u8()); }
void AirEvent::onStateRestored() { rebuild(); }

bool AirEvent::quiet() const { return engine_.motion.replay >= 1 || engine_.motion.quiet; }

void AirEvent::appear() {
    visible = wasVisible = false;
    leaveWithPicture = 1;
    start();
}

void AirEvent::leave() {
    if (!startedWithParents() || !visible) return;
    wasVisible = false;
    if (afterWipe == 0) afterWipe = 1;
}

void AirEvent::stay() {
    while (shown_ != 0 || visible || wasVisible) Fiber::yield();
}

// ---- the leaves ---------------------------------------------------------------------------------------------------------

Event996Leaf::Event996Leaf(Engine& engine) : AirEvent(engine) {}

// Slot 38, AIR.exe 0x140360070.
void Event996Leaf::startFromScript(ScriptVm& vm) {
    shown_ = vm.asContext()->operands().i16() != 0 ? 1 : 0;
    if (quiet()) return;
    shown_ != 0 ? appear() : leave();
}

void Event996Leaf::listFiles(FileList& files) {
    if (engine_.files->has(FileKind::Images, kLeafSheet)) files.add(FileKind::Images, kLeafSheet);
}

// Slot 53, AIR.exe 0x1403601a0.
bool Event996Leaf::rebuild() {
    if (shown_ != 0) {
        start();
    } else if (startedWithParents()) {
        end();
    }
    return false;
}

// AIR.exe 0x140400ce4.
int32_t Event996Leaf::random() {
    seed_ = seed_ * 0x343fd + 0x269ec3;
    return static_cast<int32_t>(seed_ >> 16 & 0x7fff);
}

std::array<float, 2> Event996Leaf::cell(float count) {
    const int32_t number = static_cast<int32_t>(count) / 2;
    return {static_cast<float>(number % kCellsInRow * kCell), static_cast<float>(number / kCellsInRow * kCell)};
}

void Event996Leaf::place(Image& image, const Leaf& leaf) const {
    image.setPlace(leaf.x, leaf.y);
    const auto [u, v] = cell(leaf.count);
    image.setSource(u, v, static_cast<float>(kCell), static_cast<float>(kCell));
    image.setSize(kLeafSize, kLeafSize);
}

// Slot 12, MAIN, AIR.exe 0x140360330.
void Event996Leaf::main() {
    constexpr float kSpeed = 1.3f;  // 0x14049cc3c
    for (int i = 0; i < kLeaves; ++i) {
        Image* const image = list_.open(kLeafSheet);
        if (!image) fail("Luca System: a scene's picture is missing");  // the exe would crash
        images_[static_cast<size_t>(i)] = image;
        Leaf& leaf = leaves_[static_cast<size_t>(i)];
        leaf.x = static_cast<float>(random() % width + width);
        leaf.y = static_cast<float>(-(random() % height));
        leaf.speedX = static_cast<int32_t>(static_cast<float>(-3 - random() % 4) * kSpeed);
        leaf.speedY = static_cast<int32_t>(static_cast<float>(random() % 4 + 3) * kSpeed);
        leaf.count = static_cast<float>(random() % (3 * kTurn));
        leaf.turns = static_cast<int32_t>(leaf.count) / kTurn + 1;
        place(*image, leaf);
        image->show(0);
    }
    ready_ = true;
    stay();
}

// Slot 3, AIR.exe 0x140360780. The leaves stand still behind the page to save and load.
void Event996Leaf::prepareDraw() {
    if (!ready_ || engine_.saveLoad().startedWithParents()) return;
    constexpr int kFast = 15;
    constexpr float kLeftEnd = -90.0f;  // 0x14049d324
    const double units = engine_.clock->units();
    for (int i = 0; i < kLeaves; ++i) {
        Image& image = *images_[static_cast<size_t>(i)];
        Leaf& leaf = leaves_[static_cast<size_t>(i)];
        const bool fast = engine_.script().maySkipCommands();
        const int32_t speedX = fast ? leaf.speedX * kFast : leaf.speedX;
        const int32_t speedY = fast ? leaf.speedY * kFast : leaf.speedY;
        leaf.x = static_cast<float>(static_cast<double>(speedX) * units + static_cast<double>(leaf.x));
        leaf.y = static_cast<float>(static_cast<double>(speedY) * units + static_cast<double>(leaf.y));
        leaf.count = static_cast<float>(static_cast<double>(leaf.count) + units);
        if (static_cast<int32_t>(leaf.count) - leaf.turns * kTurn >= 0) leaf.count -= static_cast<float>(kTurn);
        place(image, leaf);
        if (random() % 256 == 0) image.fadeOut(60);
        const auto comeAgain = [&image] {
            const bool waits = image.alpha.state == Fader<int>::Rising && image.alpha.delay != 0.0f;
            if (image.stateNow() == -1 || !image.visible || waits) image.show(0);
        };
        if (leaf.x <= kLeftEnd) {
            leaf.x = static_cast<float>(random() % width + width);
            comeAgain();
        }
        if (static_cast<float>(height) <= leaf.y) {
            leaf.y = static_cast<float>(-kCell - random() % height);
            comeAgain();
        }
    }
}

// ---- the tall picture ---------------------------------------------------------------------------------------------------

EventScroll::EventScroll(Engine& engine) : AirEvent(engine) {}

// Slot 38, AIR.exe 0x140361770.
void EventScroll::startFromScript(ScriptVm& vm) {
    shown_ = vm.asContext()->operands().i16();
    if (quiet()) return;
    if (shown_ == kGone) {
        leave();
    } else if (shown_ == kScrolls) {
        appear();
    } else if (shown_ == kWhite && white_) {
        white_->show(kWhiteFrames);
    }
}

void EventScroll::listFiles(FileList& files) {
    if (engine_.files->has(FileKind::Images, kTallPicture)) files.add(FileKind::Images, kTallPicture);
}

// Slot 79, AIR.exe 0x140361880: read ahead, its picture is asked for.
void EventScroll::scriptCommand(ScriptVm&) {
    if (engine_.files->has(FileKind::Images, kTallPicture)) engine_.loader->queue(FileKind::Images, kTallPicture);
}

// Slot 53, AIR.exe 0x1403618a0.
bool EventScroll::rebuild() {
    if (shown_ == kGone) {
        if (startedWithParents()) end();
        return false;
    }
    if (white_) shown_ == kWhite ? white_->show(0) : white_->fadeOut(0);
    start();
    return false;
}

// Slot 12, MAIN, AIR.exe 0x140361a10. The exe has the shared empty picture take what a missing one is asked.
void EventScroll::main() {
    engine_.systemData().seePicture(static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, kTallPicture)));
    const auto open = [this](int id) {
        Image* const image = list_.open(id);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    picture_ = open(kTallPicture);
    if (picture_) {
        picture_->show(0);
        picture_->setPlace(0, kAbove);
        picture_->moveSlotTo(0, picture_->place[0].x.value(),
                             static_cast<float>(static_cast<int>(picture_->place[0].y.value() + static_cast<float>(-kAbove))),
                             kScrollFrames, -1);
    }
    white_ = open(kWhitePicture);
    if (white_) {
        white_->setPlace(0, 0);
        white_->setSize(width, height);
        if (shown_ == kWhite) white_->show(0);
    }
    ready_ = true;
    stay();
}

}  // namespace nyan::luca
