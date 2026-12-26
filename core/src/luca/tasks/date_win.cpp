#include "nyan/luca/tasks/date_win.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// Every address here is CARTAGRA.exe's.
namespace {
constexpr int kStripPicture = 25045, kDatesPicture = 25046, kEnglishPicture = 25047;
constexpr int kVarMonth = 6066, kVarDay = 6067;
constexpr int kDays = 24;
constexpr int kTop = 26, kStripHeight = 76, kLeft = 20, kFadeWidth = 220;

// Puts a number where the text has its next %d.
void fillIn(std::string& text, int number) {
    if (const size_t at = text.find("%d"); at != std::string::npos) text.replace(at, 2, std::to_string(number));
}
}  // namespace

DateWin::DateWin(Engine& engine) : ImageLinkedTask(engine), list_(engine) {
    rule(TaskRule::OldPictureMoves) = false;  // the only one of the class: 0x14001fb70 takes it back
}

// The constructor 0x14001fb70 has the texts in a list of its own, from which it makes a map text -> line.
void DateLines::read(const Engine& engine) {
    if (!days_.empty()) return;
    if (!engine.exe || !identifyExe(*engine.exe).knownBuild) fail("Luca System: this build of the game's exe is not known, so its list of days can't be read");
    format_ = engine.exe->string(0x140510450);
    for (uint64_t i = 0; i < kDays; ++i) days_.push_back(engine.exe->string(0x140510720 + i / 2 * 0x20 - i % 2 * 0x10));
}

int DateLines::lineOf(int month, int day) const {
    std::string text = format_;
    fillIn(text, month);
    fillIn(text, day);
    for (size_t i = days_.size(); i-- > 0;) {  // of two alike the later one counts, as in the exe's map
        if (days_[i] == text) return static_cast<int>(i);
    }
    return -1;
}

void DateWin::readVariables() {
    month_ = engine_.script().variable(kVarMonth);
    day_ = engine_.script().variable(kVarDay);
}

void DateWin::listFiles(FileList& files) {
    for (const int picture : {kStripPicture, kDatesPicture, kEnglishPicture}) files.add(FileKind::Images, picture);
}

void DateWin::main() {
    lines_.read(engine_);
    const auto shown = [this](int id) {
        Image* const image = list_.open(id);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    strip_ = shown(kStripPicture);
    dates_ = shown(kDatesPicture);
    english_ = shown(kEnglishPicture);
    readVariables();
    hadDate_ = false;
    for (;;) Fiber::yield();
}

void DateWin::prepareDraw() {
    if (!readAgain_ || engine_.script().restoringOrLoaded()) return;
    readVariables();
    readAgain_ = false;
}

bool DateWin::rebuild() {
    hadDate_ = month_ != 0 || day_ != 0;
    readAgain_ = true;
    return ImageLinkedTask::rebuild();
}

int DateWin::stripWidth(bool english, int month, int day) {
    if (!english) {
        int width = month == 12 ? 230 : 180;
        if (day >= 10) width += 50;
        if (day >= 21) width += 50;
        return width;
    }
    if (month == 2) return day < 10 ? 230 : day > 10 ? 280 : 180;
    if (month == 3) return day == 10 ? 230 : 180;
    return month == 12 ? 280 : 180;
}

void DateWin::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    if (engine_.images->lookingAtCg) return;  // [0x1405c1db8]
    if (engine_.script().restoringOrLoaded() && !hadDate_) return;
    const int line = lines_.lineOf(month_, day_);
    if (line < 0) return;

    const bool english = engine_.language == Language::English;
    Image* const strip = strip_.get();
    Image* const dates = english ? english_.get() : dates_.get();
    if (!strip || !dates) return;  // the exe takes an empty picture for one that is gone

    const int width = stripWidth(english, month_, day_);
    strip->setPart(0.0f, kTop, 0.0f, 0.0f, width, kStripHeight);
    strip->drawRect();
    strip->setPart(static_cast<float>(width), kTop, static_cast<float>(width), 0.0f, kFadeWidth, kStripHeight);
    strip->drawRect({0xffffffff, 0x00ffffff, 0xffffffff, 0x00ffffff});

    const int cell = dates->canvasHeight() / kDays;
    // (The English one begins a line of pixels further down.)
    const int from = cell * line + (english ? 1 : 0);
    dates->setPart(kLeft, static_cast<float>((kStripHeight - cell) / 2 + kTop), 0.0f, static_cast<float>(from), dates->canvasWidth(), cell);
    dates->drawRect();
}

}  // namespace nyan::luca
