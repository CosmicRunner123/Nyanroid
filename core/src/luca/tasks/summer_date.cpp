#include "nyan/luca/tasks/summer_date.hpp"

#include <algorithm>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// Data: the class overrides more than CARTAGRA.exe's cDateEyeCatch and its MAIN has 6879 bytes (2867 there): what it does beyond that
// is not known, so only what the pictures and CARTAGRA.exe's logic give is done here.

namespace {
constexpr int kGrounds[] = {25108, 25109};  // white, black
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

// CARTAGRA.exe 0x1403c4ec0: its frames for the ground, the day, the rest and the scene that comes back.
constexpr int kGroundFrames = 120, kDayFrames = 60, kSceneFrames = 120;
constexpr double kRestFrames = 120.0;  // CARTAGRA.exe 0x1405182b8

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
    files.add(FileKind::Images, kGrounds[static_cast<size_t>(kind_)]);
    for (const Letter& letter : letters_) files.add(FileKind::Images, letter.picture);
}

// The operands: the date as a counted text, and another one, the name of whose story it is, which no picture shows.
// guess: the rest as CARTAGRA.exe 0x1403c4bb0.
void SummerDate::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context || engine_.motion.replay >= 1 || engine_.motion.quiet) return;
    letters_ = lettersOf(context->operands().text().utf8(), kind_);
    start();
    rule(TaskRule::StillMoves) = true;
    script.running = script.notAtEnd = false;
}

// guess: as CARTAGRA.exe draws it (0x140276b40).
void SummerDate::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

// guess: as CARTAGRA.exe, in its MAIN.
bool SummerDate::goesOn() {
    Script& script = engine_.script();
    if (!script.hasFocus() && !engine_.messageWin().hasFocus()) return false;
    const Input& input = *engine_.input;
    if (input.keys.isPressed(Action::NextWholeMessage)) script.setRunMode(RunMarks::kNextWhole);
    return script.mayShorten() || input.keys.isPressed(Action::GoOn) || input.pointers.tapped();
}

// guess: CARTAGRA.exe 0x1403c4ec0 with this game's pictures. That one's day is a sheet whose cells run while it appears; these letters
// have none, so nothing is waited for there.
void SummerDate::main() {
    Script& script = engine_.script();
    if (letters_.empty()) {
        script.goOn();
        return;
    }
    const auto opened = [this](int id) {
        Image* const image = list_.open(id);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    const PicturePointer<Image> ground = opened(kGrounds[static_cast<size_t>(kind_)]);
    std::vector<PicturePointer<Image>> letters;
    for (const Letter& letter : letters_) {
        letters.push_back(opened(letter.picture));
        if (letters.back() && letter.digit >= 0)
            letters.back()->setPart(static_cast<float>(letter.x), static_cast<float>(letter.y), 0, static_cast<float>(letter.digit * kDigitHeight), kDigitWidth, kDigitHeight);
    }
    if (ground) ground->show(kGroundFrames);
    while (ground && ground->fades()) {
        if (goesOn()) {
            ground->alpha.finish();
            break;
        }
        Fiber::yield();
    }
    for (const auto& letter : letters)
        if (letter) letter->show(kDayFrames);

    script.setRunMode(RunMarks::kNone);
    script.marks.finishText = 0;
    const double since = engine_.motion.time;
    while (engine_.motion.time - since < kRestFrames && !goesOn()) Fiber::yield();

    Screen& screen = engine_.screen();
    screen.forgetOldPicture();
    screen.keepOldPicture(true, false);
    screen.showPicture(screen.coveringPicture(), kSceneFrames);
    script.goOn();
}

}  // namespace nyan::luca
