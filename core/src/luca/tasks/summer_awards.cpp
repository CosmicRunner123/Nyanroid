#include "nyan/luca/tasks/summer_awards.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {
constexpr int kBar = 25166, kBarY = 48, kBarHeight = 103, kBarText = 38, kWonX = 150, kNameX = 500;
constexpr double kSlide = 300.0, kStay = 2600.0;
constexpr int kFirstRecordChoice = 5700;

constexpr int kWreath = 25672, kRibbon = 25673, kRay = 25674;
constexpr int kWreathWidth = 360, kWreathHeight = 340, kRibbonHeight = 76, kRays = 12, kRibbonText = 42;
constexpr int kRayWidth = 1440, kRayMiddle = 130;  // its point is at the right, in the middle
constexpr int kFrames = 20;
constexpr double kDegreesPerSecond = 12.0, kShow = 3000.0;

void put(Turn& turn, float angle, float x, float y) {
    turn.angle = turn.to = turn.nowAngle = angle;
    turn.centreX = turn.toCentreX = turn.nowCentreX = x;
    turn.centreY = turn.toCentreY = turn.nowCentreY = y;
}
}  // namespace

// ---- a record --------------------------------------------------------------------------------------------------------------------

RecordWon::RecordWon(Engine& engine) : Task(*engine.tasks), engine_(engine), names_(*engine.exe), list_(engine) {}

bool RecordWon::won(Engine& engine, int record) { return engine.systemData().chosen(kFirstRecordChoice + record) >= 0; }
void RecordWon::win(Engine& engine, int record) { engine.systemData().choose(kFirstRecordChoice + record, 0); }

void RecordWon::listFiles(FileList& files) { files.add(FileKind::Images, kBar); }

// Below 0 the script asks for what the task works out by itself (after a round of its games).
void RecordWon::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    const int record = context->operands().i16(-1);
    if (record < 0 || record >= SummerNames::kRecords || won(engine_, record)) return;
    win(engine_, record);
    if (engine_.script().runsQuietly() || engine_.script().mayShorten()) return;
    waiting_.push_back(record);
    if (state() != State::Started) start();
}

void RecordWon::main() {
    PicturePointer<Image> bar;
    if (Image* const image = list_.open(kBar)) {
        bar = list_.track(*image);
        bar->show();
    }
    while (!waiting_.empty()) {
        shown_ = waiting_.front();
        waiting_.pop_front();
        const double since = engine_.clock->now();
        for (double ms = 0.0; ms < 2 * kSlide + kStay; ms = engine_.clock->now() - since) {
            const double out = std::clamp(std::max(1.0 - ms / kSlide, (ms - kSlide - kStay) / kSlide), 0.0, 1.0);
            y_ = static_cast<float>(kBarY - out * out * (kBarY + kBarHeight));
            if (bar) bar->setPlace(0.0f, y_);
            Fiber::yield();
        }
    }
    shown_ = -1;
}

void RecordWon::draw(DrawStep step) {
    if (step != DrawStep::MessageOver || shown_ < 0) return;
    list_.draw();
    const float y = y_ + static_cast<float>(kBarHeight - kBarText) / 2 + 4;
    drawTexts(*engine_.fonts, kWonX, y, kBarText, 0xffffffff, names_.recordWon());
    drawTexts(*engine_.fonts, kNameX, y, kBarText, 0xffffffff, names_.record(shown_));
}

// ---- a title ---------------------------------------------------------------------------------------------------------------------

TitleWon::TitleWon(Engine& engine, const SummerNames* names) : Task(*engine.tasks), engine_(engine), names_(*names), list_(engine) {
    rule(TaskRule::NoSaving) = true;
}

// A text is its length and, if that isn't 0, so many UTF-16 letters and a NUL.
TitleWon::Asked TitleWon::askedBy(ByteSpan operands) {
    Asked asked;
    size_t at = 0;
    const auto word = [&]() -> uint16_t {
        const uint16_t value = at + 2 <= operands.size() ? readLE16(operands.data() + at) : uint16_t{0};
        at += 2;
        return value;
    };
    const auto text = [&] {
        std::u16string out;
        const size_t length = word();
        for (size_t i = 0; i < length && at < operands.size(); ++i) out.push_back(static_cast<char16_t>(word()));
        if (length != 0) at += 2;
        return out;
    };
    asked.texts[0] = text();
    asked.number = word();
    asked.kind = static_cast<int16_t>(word());
    asked.texts[1] = text();
    asked.texts[2] = text();
    return asked;
}

SummerNames::Texts TitleWon::textsOf(const Asked& asked, const SummerNames& names) {
    if (!asked.texts[0].empty()) return asked.texts;
    if (asked.kind == 30) return names.mayPlace(asked.number);
    return asked.kind >= 20 ? names.baitWon(asked.number) : names.titleWon(asked.number);
}

void TitleWon::listFiles(FileList& files) {
    for (const int id : {kWreath, kRibbon, kRay}) files.add(FileKind::Images, id);
}

void TitleWon::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context || engine_.script().runsQuietly()) return;
    asked_ = askedBy(context->operands().rest());
    asked_.texts = textsOf(asked_, names_);
    if (std::any_of(asked_.texts.begin(), asked_.texts.end(), [](const auto& text) { return !text.empty(); })) start();
}

void TitleWon::onStart() {
    Script& script = engine_.script();
    takesInput = true;
    engine_.tasks->findActive();
    script.context().running = script.context().notAtEnd = false;
    alpha_.put(255);
    alpha_.rise(kFrames);
    shown_ = false;
}

bool TitleWon::tapped() {
    if (engine_.script().mayShorten()) return true;
    if (!hasFocus()) return false;
    const Input& input = *engine_.input;
    return input.keys.isPressed(Action::GoOn) || input.pointers.tapped(0);
}

void TitleWon::main() {
    const auto opened = [this](int id) {
        Image* const image = list_.open(id);
        if (image) image->show(kFrames);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    std::vector<PicturePointer<Image>> rays;
    for (int i = 0; i < kRays; ++i) {
        rays.push_back(opened(kRay));
        if (rays.back()) rays.back()->setPlace(width / 2 - kRayWidth, height / 2 - kRayMiddle);
    }
    if (asked_.kind == 0 || asked_.kind == 2) {
        for (const int row : {1, 0})  // the wreath, and the crown over it
            if (const PicturePointer<Image> piece = opened(kWreath))
                piece->setPart(static_cast<float>((width - kWreathWidth) / 2), static_cast<float>((height - kWreathHeight) / 2), 0.0f, static_cast<float>(row * kWreathHeight), kWreathWidth, kWreathHeight);
    }
    if (const PicturePointer<Image> ribbon = opened(kRibbon)) ribbon->setPlace(0, (height - kRibbonHeight) / 2);
    shown_ = true;

    const double since = engine_.clock->now();
    const auto turn = [&] {
        const double seconds = (engine_.clock->now() - since) / 1000.0;
        for (size_t i = 0; i < rays.size(); ++i) {
            if (!rays[i]) continue;
            put(rays[i]->turn[2], static_cast<float>(std::fmod(static_cast<double>(i) * 360.0 / kRays + seconds * kDegreesPerSecond, 360.0)), kRayWidth, kRayMiddle);
        }
        alpha_.step(engine_.motion, engine_.motionRules);
    };
    while (engine_.clock->now() - since < kShow && !tapped()) {
        turn();
        Fiber::yield();
    }
    alpha_.fall(kFrames);
    for (const auto& node : list_.nodes())
        if (Image* const image = node->image()) image->fadeOut(kFrames);
    do {
        turn();
        Fiber::yield();
    } while (alpha_.busy());
    shown_ = false;
    if (engine_.script().startedWithParents()) engine_.script().goOn();
}

void TitleWon::draw(DrawStep step) {
    if (step != DrawStep::SceneTop || !shown_) return;
    list_.draw();
    drawTextsCentred(*engine_.fonts, static_cast<float>(width) / 2, static_cast<float>(height - kRibbonText) / 2, kRibbonText, static_cast<uint32_t>(alpha_.value()) << 24 | 0xffffff, asked_.texts);
}

}  // namespace nyan::luca
