#include "nyan/luca/tasks/summer_date.hpp"

#include <algorithm>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
struct Look {
    int frame, lights;  // the frame with its open edge, the film
};
constexpr Look kLooks[] = {{25108, 701}, {25109, 702}};
constexpr int kFrameWidth = 2280, kLightsDown = 270;  // the lights in the middle of the strip
constexpr int kDigits = 25111, kDigitWidth = 88, kDigitHeight = 106, kDigitTop = 484, kDigitMiddle = 42, kDigitStep = 48;
constexpr int kBlackMonth = 25087, kBlackDays = 25089;  // "August", and "7th" to "24th" in one picture each

// The letters of a month with an ending, and the middle of the room between them.
struct Group {
    int first, count, middle;
    bool two;  // digits
};
constexpr Group kJulyTh{25002, 6, 1510, true}, kJulySt{25009, 6, 1508, true};
constexpr Group kAugust[] = {{25016, 8, 1537, false}, {25025, 8, 1537, false}, {25034, 8, 1537, false}, {25043, 8, 1539, false}};  // st nd rd th
constexpr Group kAugustTwo[] = {{25061, 8, 1513, true}, {25070, 8, 1513, true}, {25079, 8, 1515, true}, {25052, 8, 1515, true}};

constexpr double kVeil = 330.0, kClosing = 1200.0, kLetterFirst = 1500.0, kLetterNext = 110.0, kAll = 7000.0;
constexpr int kLetterFrames = 24, kLeaveFrames = 60, kQuickFrames = 24;

// 0 st, 1 nd, 2 rd, 3 th
int endingOf(int day) {
    if (day / 10 == 1) return 3;
    return day % 10 >= 1 && day % 10 <= 3 ? day % 10 - 1 : 3;
}
}  // namespace

SummerDate::SummerDate(Engine& engine, Kind kind) : Task(*engine.tasks), engine_(engine), kind_(kind), list_(engine) {
    rule(TaskRule::Selection) = true;
    rule(TaskRule::NoPictureLook) = true;  // (both as CARTAGRA.exe's task of the name)
}

std::vector<SummerDate::Letter> SummerDate::lettersOf(std::string_view date, Kind kind) {
    if (date.size() != 4 || !std::all_of(date.begin(), date.end(), [](char c) { return c >= '0' && c <= '9'; })) return {};
    const int month = (date[0] - '0') * 10 + date[1] - '0', day = (date[2] - '0') * 10 + date[3] - '0';
    if ((month != 7 && month != 8) || day < 1 || day > 31) return {};
    if (kind == Kind::Black && month == 8 && day >= 7 && day <= 24) return {{kBlackMonth}, {kBlackDays + day - 7}};

    const int ending = endingOf(day);
    if (month == 7 && ending != 3 && ending != 0) return {};  // no pictures: the story begins on the 25th
    if (month == 7 && day < 10) return {};
    const Group& group = month == 7 ? (ending == 0 ? kJulySt : kJulyTh) : day < 10 ? kAugust[ending] : kAugustTwo[ending];
    std::vector<Letter> letters;
    for (int i = 0; i < group.count - 2; ++i) letters.push_back({group.first + i});
    const auto digit = [&](int number, int middle) { letters.push_back({kDigits, number, middle - kDigitMiddle, kDigitTop}); };
    if (group.two) {
        digit(day / 10, group.middle - kDigitStep / 2);
        digit(day % 10, group.middle + kDigitStep / 2);
    } else {
        digit(day, group.middle);
    }
    for (int i = group.count - 2; i < group.count; ++i) letters.push_back({group.first + i});
    return letters;
}

void SummerDate::listFiles(FileList& files) {
    const Look& look = kLooks[static_cast<size_t>(kind_)];
    for (const int id : {look.frame, look.lights}) files.add(FileKind::Images, id);
    for (const Letter& letter : letters_) files.add(FileKind::Images, letter.picture);
}

// The operands: the date as a counted text, and another one, the name of whose story it is, which no picture shows.
void SummerDate::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context || engine_.script().runsQuietly()) return;
    letters_ = lettersOf(context->operands().text().utf8(), kind_);
    start();
}

void SummerDate::onStart() {
    over_ = false;
    veil_ = veilWidth_ = 0;
    Script& script = engine_.script();
    takesInput = true;
    engine_.tasks->findActive();
    script.stopSkipping();
    script.context().running = script.context().notAtEnd = false;
}

bool SummerDate::tapped() {
    if (over_ || engine_.script().mayShorten()) return over_ = true;
    if (!hasFocus()) return false;
    const Input& input = *engine_.input;
    return input.keys.isPressed(Action::GoOn) || input.pointers.tapped(0);
}

void SummerDate::main() {
    const Look& look = kLooks[static_cast<size_t>(kind_)];
    const auto opened = [this](int id) {
        Image* const image = list_.open(id);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    const PicturePointer<Image> frame = opened(look.frame);
    if (frame) {
        frame->setPlace(width, 0);  // its solid end first
        veilWidth_ = width;
        frame->show();
    }
    if (const PicturePointer<Image> lights = opened(look.lights)) {
        lights->setPlace(0, kLightsDown);
        lights->show();
    }
    std::vector<PicturePointer<Image>> letters;
    for (const Letter& letter : letters_) {
        letters.push_back(opened(letter.picture));
        if (letters.back() && letter.digit >= 0)
            letters.back()->setPart(static_cast<float>(letter.x), static_cast<float>(letter.y), 0, static_cast<float>(letter.digit * kDigitHeight), kDigitWidth, kDigitHeight);
    }

    const double since = engine_.clock->now();
    size_t shown = 0;
    bool closed = false, quick = false;
    for (;;) {
        const double ms = engine_.clock->now() - since;
        if (!closed && frame) {
            const double t = std::clamp((ms - kVeil) / kClosing, 0.0, 1.0);
            veil_ = static_cast<int>(255.0 * std::min(ms / kVeil, 1.0));
            veilWidth_ = width - static_cast<int>(t * kFrameWidth);
            frame->setPlace(static_cast<float>(veilWidth_), 0.0f);
            closed = t >= 1.0;
        }
        while (shown < letters.size() && ms >= kLetterFirst + kLetterNext * static_cast<double>(shown)) {
            if (letters[shown]) letters[shown]->show(kLetterFrames);
            ++shown;
        }
        if (ms >= kAll) break;
        if (tapped()) {
            quick = true;
            break;
        }
        Fiber::yield();
    }
    // The next day begins under it.
    if (engine_.script().startedWithParents()) engine_.script().goOn();
    const int frames = quick ? kQuickFrames : kLeaveFrames;
    for (const auto& node : list_.nodes())
        if (Image* const image = node->image(); image && image->visible) image->fadeOut(frames);
    veilWidth_ = 0;
    const double left = engine_.clock->now() + frames * 1000.0 / 60.0;
    while (engine_.clock->now() < left) Fiber::yield();
}

void SummerDate::draw(DrawStep step) {
    if (step != DrawStep::SceneTop) return;
    if (veil_ > 0 && veilWidth_ > 0) engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(veilWidth_), static_cast<float>(height), static_cast<uint32_t>(veil_) << 24 | (kind_ == Kind::White ? 0xffffffu : 0u), kModeNormal);
    list_.draw();
}

}  // namespace nyan::luca
