// The lettering of Little Busters! English Edition: tasks/litbus_letters.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_letters.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {
namespace {

constexpr int kMiddle = Image::kMiddle;
constexpr uint32_t kBlack = 0, kWhite = 0xffffff;

constexpr int kTextPictures = 0x6445;  // cMoji's and cMojiKm's: two for each

OperandReader& operandsOf(ScriptVm& script) { return script.asContext()->operands(); }

// A picture of 16 rows shows this one alone.
int rowHeight(const Image& image) { return image.canvasHeight() / LitbusMoji::kRows; }

void showLastRow(Image& image) {
    const int row = rowHeight(image);
    image.setSource(0.0f, static_cast<float>(row * 15), static_cast<float>(image.canvasWidth()), static_cast<float>(row));
}

// A rise of an own fader to what it holds: 0x45fae0.
void rise(Fader<int>& fader, int frames) { fader.rise(frames); }

}  // namespace

// ---- cMoji

LitbusMoji::LitbusMoji(Engine& engine) : LitbusEffect(engine), list_(engine) {
    stepsItself(plate_);
    usesPhases = true;
    asksOnce = true;
    plate_.skips = true;
}

void LitbusMoji::filesAhead(OperandReader& in, FileList& list) {
    in.i16();
    if (const int number = in.s8(); number != 0) list.add(FileKind::Images, number * 2 + kTextPictures);
}

void LitbusMoji::onStart() {
    openStep_ = 0;
    first_ = &list_.add();
    second_ = &list_.add();
}

void LitbusMoji::resetFields() {
    next_ = ms_ = 0;
    files.clear(*engine_.loader);
    list_.unlink();
    first_ = second_ = nullptr;
    if (plate_.state != Fader<int>::Off) plate_.switchOff();
}

// i16 ms, i8 number, i8 kind, i8 next, i16 plate. A number of 0 lets the text on show go.
void LitbusMoji::startFromScript(ScriptVm& vm) {
    OperandReader& operands = operandsOf(vm);
    const int ms = operands.i16(), number = operands.s8(), run = operands.s8(), more = operands.s8(), behind = operands.i16();
    if (jumping()) {
        if (number == 0) end();
        return;
    }
    holdFrom(vm);
    if (number == 0) {
        if (!startedWithParents()) goOn();
        else ms_ = run == 2 ? -ms : ms;
        return;
    }
    number_ = number;
    ms_ = ms;
    kind_ = run;
    next_ = more;
    plateAlpha_ = behind;
    if (behind != 0) plate_.put(std::abs(behind));
    appearing_ = run == 0 || run == 2 || run == 4 ? 6 : 0;
    const int picture = number * 2 + kTextPictures;
    files.clear(*engine_.loader);
    files.add(FileKind::Images, picture);
    if (!askForFiles(vm)) return;
    if (startedWithParents()) {
        if (first_->stateNow() != -1 && first_->visible) {
            second_->open(picture);
            return;
        }
        openAgain();
        openStep_ = step = 0;
    } else {
        start();
    }
    first_->open(picture);
}

void LitbusMoji::showRows(Image& image, int frames, int rowMs) {
    showAs(image, frames, appearing_, 0);
    image.setCells(image.canvasWidth(), rowHeight(image), 0, kRows - 1, rowMs, false);
}

// The exe opens a picture whose file has been read at once.
bool LitbusMoji::opened(Image& image) const { return image.stateNow() != -1 || image.open(number_ * 2 + kTextPictures); }

bool LitbusMoji::onOpen() {
    const auto off = [&] { return plate_.state == Fader<int>::Off || (plate_.state == Fader<int>::Rising && plate_.delay != 0.0f); };
    if (openStep_ == 0) {
        if (files.wait(*engine_.loader) || !opened(*first_)) return true;
        followSkipping(list_);
        const int frames = framesOf(ms_);
        if (hurried()) {
            engine_.messageWin().close(1, false);
            showAs(*first_, 0, 0, 0);
            showLastRow(*first_);
            if (off()) rise(plate_, 0);
        } else {
            engine_.messageWin().close(-1, false);
            showRows(*first_, appearing_ == 6 ? frames : frames / 2, ms_ / kRows);
            if (off()) rise(plate_, frames);
        }
        first_->setPlace(kMiddle, kMiddle);
        if (kind_ == 3) first_->place[0].y.put(first_->place[0].y.held - static_cast<float>((rowHeight(*first_) - 12) / 2));
        ++openStep_;
    }
    if (stillMoves(list_)) return true;
    clearHurry();
    ms_ = 0;
    goOn();
    return Task::goOn();
}

// The player wanted this line alone to be over.
void LitbusMoji::hurryLineOver() {
    if (script().marks.runMode == RunMarks::kUntilMessage) script().setRunMode(RunMarks::kNone);
}

bool LitbusMoji::onContinue() {
    followSkipping(list_);
    if (step == 1) {
        if (stillMoves(list_)) return true;
        ms_ = next_ = 0;
        goOn();
        files.clear(*engine_.loader);
        step = 0;
        return true;
    }
    if (step != 0) return true;
    if (ms_ == 0) {
        if (jumping()) end();
        return true;
    }
    hurryLineOver();
    if (next_ == 0) {
        if (ms_ < 0) {
            step = 1;
            ms_ = -ms_;
        }
        const bool cut = hurried();
        const int frames = framesOf(ms_);
        for (Image* image : {first_, second_}) {
            if (image->stateNow() == -1) continue;
            if (appearing_ != 0) {
                // The exe takes the first one's size for both when they run off.
                if (cut) showLastRow(*image);
                else image->setCells(first_->canvasWidth(), rowHeight(*first_), kRows - 1, kRows - 1, 0, false);
            }
            image->fadeOut(frames, appearing_);
        }
        if (step != 0) return true;
        if (plateAlpha_ != 0) plate_.fall(cut ? 0 : frames);
        return Task::goOn();
    }
    if (!opened(*second_)) return true;
    if (hurried()) {
        showAs(*second_, 0, 0, 0);
        showLastRow(*second_);
    } else {
        const int frames = framesOf(ms_);
        showRows(*second_, appearing_ == 6 ? frames : frames / 2, ms_ / kRows);
    }
    second_->setPlace(kMiddle, kMiddle);
    if (kind_ == 3 && first_->stateNow() != -1 && first_->visible)
        second_->place[0].y.nudge(static_cast<float>((second_->canvasHeight() / kRows - 12) / 2));
    ++step;
    return true;
}

bool LitbusMoji::onClose() {
    if (stillMoves(list_)) return true;
    if (plateAlpha_ != 0) {
        plate_.look(engine_.motion, engine_.motionRules);
        if (plate_.busy()) return true;
    }
    goOn();
    hurryLineOver();
    return Task::goOn();
}

void LitbusMoji::beforeFibers() {
    if (!focused()) return;
    wholeKey();
    if (goOnPressed()) script().setRunMode(RunMarks::kUntilMessage);
    languageKey();
}

void LitbusMoji::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    if (plateAlpha_ != 0) plate(plateAlpha_ > 0 ? kWhite : kBlack, std::min(valueOf(plate_), 255));
    list_.draw();
}

// ---- cMojiKm

LitbusMojiKm::LitbusMojiKm(Engine& engine) : LitbusEffect(engine), list_(engine) {
    usesPhases = true;
    asksOnce = true;
}

void LitbusMojiKm::filesAhead(OperandReader& in, FileList& list) {
    in.i16();
    if (const int number = in.s8(); number != 0) list.add(FileKind::Images, number * 2 + kTextPictures);
}

void LitbusMojiKm::onStart() {
    last_ = openStep_ = 0;
    for (Image*& line : lines_) line = &list_.add();
}

void LitbusMojiKm::resetFields() {
    ms_ = 0;
    list_.unlink();
    lines_.fill(nullptr);
    files.clear(*engine_.loader);
}

// i16 ms, i8 number, i8 place (not used), i8 how many lines come below it.
void LitbusMojiKm::startFromScript(ScriptVm& vm) {
    OperandReader& operands = operandsOf(vm);
    const int ms = operands.i16(), number = operands.s8();
    operands.s8();
    const int below = operands.s8();
    if (jumping()) {
        if (startedWithParents()) end();
        return;
    }
    holdFrom(vm);
    if (number == 0) {
        if (startedWithParents()) ms_ = ms;
        else goOn();
        return;
    }
    ms_ = ms;
    below_ = below;
    number_ = number;
    files.clear(*engine_.loader);
    files.add(FileKind::Images, number * 2 + kTextPictures);
    if (!askForFiles(vm)) return;
    if (startedWithParents()) {
        if (lines_[0]->stateNow() != -1 && lines_[0]->visible) {
            ++last_;
            step = 2;
        }
        return;
    }
    start();
    constexpr int kGround = 197;
    if (engine_.screen().coveringPicture() != kGround) engine_.screen().showPicture(kGround, 20);
}

namespace {
constexpr int kLineHeight = 52, kLineRise = 34, kSlowRow = 62;
}

bool LitbusMojiKm::onOpen() {
    Image& line = *lines_[0];
    if (openStep_ == 0) {
        if (files.wait(*engine_.loader)) return true;
        if (!line.open(number_ * 2 + kTextPictures)) return true;
        followSkipping(list_);
        const int y = (engine_.height - 64) / 2 - below_ * kLineHeight / 2;
        if (hurried()) {
            showAs(line, 0, 0, 0);
            showLastRow(line);
            line.setPlace(kMiddle, y);
        } else {
            showAs(line, 60, 0, 0);
            line.setCells(line.canvasWidth(), rowHeight(line), 0, 15, kSlowRow, false);
            line.setColor(255, 255, 255, 255);
            line.setPlace(kMiddle, y + kLineRise);
            slideY(line, y, framesOf(ms_));
        }
        ++openStep_;
    }
    if (stillMoves(list_)) return true;
    if (below_ == 0) clearHurry();
    ms_ = below_ = 0;
    goOn();
    return Task::goOn();
}

bool LitbusMojiKm::onContinue() {
    followSkipping(list_);
    switch (step) {
    case 0:  // until the page is to go
        if (ms_ == 0) return true;
        for (int i = 0; i <= last_; ++i) {
            Image& line = *lines_[static_cast<size_t>(i)];
            if (line.stateNow() == -1 || hurried()) continue;
            line.setCells(line.canvasWidth(), rowHeight(line), 15, 15, 0, false);
            line.fadeOut(60);
            slideYTo(line, line.place[0].y.value() - static_cast<float>(kLineRise), framesOf(ms_));
        }
        ++step;
        return true;
    case 1:
        if (stillMoves(list_)) return true;
        return Task::goOn();
    case 2: {  // one more line
        if (files.wait(*engine_.loader)) return true;
        const auto at = static_cast<size_t>(last_);
        Image& line = *lines_[at];
        if (!line.open(number_ * 2 + kTextPictures)) return true;
        const auto below = [&](size_t i) { return static_cast<int>(lines_[i - 1]->place[0].y.value()) + kLineHeight; };
        if (hurried()) {
            for (size_t i = 0; i < at; ++i) {
                Image& above = *lines_[i];
                showAs(above, 0, 0, 0);
                // The exe shows this line's rows of it.
                const int row = rowHeight(line);
                above.setSource(0.0f, static_cast<float>(row * 15), static_cast<float>(above.canvasWidth()), static_cast<float>(row));
                above.finishMove();
                if (i > 0) above.setPlace(kMiddle, below(i));
            }
            showAs(line, 0, 0, 0);
            showLastRow(line);
            if (last_ > 0) line.setPlace(kMiddle, below(at));
        } else {
            showAs(line, 60, 0, 0);
            line.setCells(line.canvasWidth(), rowHeight(line), 0, 15, kSlowRow, false);
            const int y = below(at);
            line.setPlace(kMiddle, y + kLineRise);
            slideY(line, y, framesOf(ms_));
        }
        line.setColor(255, 0, 0, 0);
        ++step;
        [[fallthrough]];
    }
    case 3:
        if (stillMoves(list_)) return true;
        if (last_ == 3) clearHurry();
        ms_ = below_ = 0;
        goOn();
        step = 0;
        return true;
    default: return true;
    }
}

bool LitbusMojiKm::onClose() {
    goOn();
    return Task::goOn();
}

void LitbusMojiKm::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cMojiKm9510

LitbusMojiKm9510::LitbusMojiKm9510(Engine& engine) : LitbusEffect(engine), list_(engine) { asksOnce = true; }

void LitbusMojiKm9510::filesAhead(OperandReader& in, FileList& list) {
    const int text = in.i16(), number = in.s8();
    if (number == 0) return;
    if (text == 2) list.add(FileKind::Images, number * 2 + 0x6299);
    if (text == 0) list.add(FileKind::Images, number * 2 + 0x6287);
}

// i16 kind: 0 or 2, i8 number.
void LitbusMojiKm9510::startFromScript(ScriptVm& vm) {
    OperandReader& operands = operandsOf(vm);
    const int text = operands.i16(), number = operands.s8();
    if (jumping()) return;
    holdFrom(vm);
    if (number == 0) return;
    kind_ = text;
    number_ = number;
    if (text == 2) files.add(FileKind::Images, number * 2 + 0x6299);
    else if (text == 0) files.add(FileKind::Images, number * 2 + 0x6287);
    if (askForFiles(vm)) start();
}

void LitbusMojiKm9510::main() {
    followSkipping(list_);
    Image& text = list_.add();
    if (kind_ == 2) text.open(number_ * 2 + 0x6299);
    if (kind_ == 0) text.open(number_ * 2 + 0x6287);
    const bool cut = hurried();
    if (cut) showAs(text, 0, 0, 0);
    text.setPlace(kMiddle, kMiddle);
    if (!cut && kind_ == 2)
        showAs(text, static_cast<int>(static_cast<float>(text.canvasWidth()) / 3.0f), 3, 16);  // written from the left
    if (!cut && kind_ == 0) {
        showAs(text, 60, 0, 0);
        slideYBy(text, -28, 0);
        slideYBy(text, 56, 0);
        slideYBy(text, -56, 300);
    }
    clearHurry();
    int passed = 0;
    while (true) {
        if (hurried()) {
            goOn();
            break;
        }
        passed += frameStep();
        if (passed >= 240 || hurried()) break;
        Fiber::yield();
    }
    text.fadeOut(60);
    waitWhileMoving(list_, true);
    goOn();
}

void LitbusMojiKm9510::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cMojiKm9510_03

LitbusMojiKm951003::LitbusMojiKm951003(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusMojiKm951003::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    text_ = operandsOf(vm).i16();
    if (!startedWithParents()) start();
    holdFrom(vm);  // 0x554d20, its slot 12
}

void LitbusMojiKm951003::listFiles(FileList& list) {
    for (int id = 0x62a5; id <= 0x62bb; id += 2) list.add(FileKind::Images, id);
}

void LitbusMojiKm951003::main() {
    struct Span { int first, last; };
    static constexpr std::array<Span, 4> kTexts{{{0x62a5, 0x62a7}, {0x62a9, 0x62af}, {0x62b1, 0x62b5}, {0x62b7, 0x62bb}}};
    constexpr int kApart = 45;
    if (text_ < 0 || text_ > 3) {
        goOn();
        return;
    }
    const Span span = kTexts[static_cast<size_t>(text_)];
    const int count = (span.last - span.first) / 2 + 1;
    std::vector<Image*> lines;
    for (int i = 0; i < count; ++i) {
        Image& line = open(list_, span.first + i * 2);
        line.setPlace(kMiddle, kMiddle);
        line.place[0].y.put(line.place[0].y.value() - static_cast<float>((count * kApart - kApart) / 2) + static_cast<float>(i * kApart));
        lines.push_back(&line);
    }
    followSkipping(list_);
    int64_t since = milliseconds();
    int shown = 0;
    for (int state = 0; !jumping(); Fiber::yield()) {
        if (state == 0) {
            if (milliseconds() < since && !hurried()) continue;
            showAs(*lines[static_cast<size_t>(shown)], 60, 7, 0);  // 0x555069: +0x666 is 7
            state = 1;
        }
        if (state == 1) {
            if (stillMoves(list_)) continue;
            ++shown;
            clearHurry();
            since = milliseconds() + (shown >= count ? 2000 : 1000);
            state = shown >= count ? 2 : 0;
            if (state == 0) continue;
        }
        if (state == 2) {
            if (milliseconds() < since && !hurried()) continue;
            for (Image* line : lines) line->fadeOut(60, 7);
            state = 3;
        }
        if (!stillMoves(list_)) break;
    }
    goOn();
}

void LitbusMojiKm951003::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cMojiSs

LitbusMojiSs::LitbusMojiSs(Engine& engine) : LitbusEffect(engine), list_(engine) {}

// i16 number, i16 ms in, i16 ms there, i16 ms out.
void LitbusMojiSs::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    OperandReader& operands = operandsOf(vm);
    number_ = operands.i16();
    in_ = framesOf(operands.i16());
    hold_ = framesOf(operands.i16());
    out_ = framesOf(operands.i16());
    holdFrom(vm);
    if (!startedWithParents()) start();
}

void LitbusMojiSs::listFiles(FileList& list) { list.add(FileKind::Images, number_ * 2 + 0x6563); }

void LitbusMojiSs::main() {
    Image& text = open(list_, number_ * 2 + 0x6563);
    followSkipping(list_);
    showAs(text, in_, 0, 0);
    text.setPlace(engine_.width / 2, engine_.height / 2);
    waitWhileMoving(list_, false);
    clearHurry();
    waitFrames(hold_);
    text.fadeOut(out_);
    waitWhileMoving(list_, false);
    goOn();
}

void LitbusMojiSs::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cMojiSsFilm

LitbusMojiSsFilm::LitbusMojiSsFilm(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusMojiSsFilm::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    number_ = operandsOf(vm).i16();
    if (!startedWithParents()) start();
    hold();
}

void LitbusMojiSsFilm::listFiles(FileList& list) { list.add(FileKind::Images, number_ * 2 + 0x6559); }

void LitbusMojiSsFilm::main() {
    // The cell the film stops at, and its last one, 0x769630.
    static constexpr std::array<int, 4> kStops{19, 19, 20, 22};
    static constexpr std::array<int, 4> kEnds{41, 40, 40, 49};
    constexpr int kWide = 160, kHigh = 60, kMs = 48;
    const auto at = static_cast<size_t>(std::clamp(number_, 0, 3));
    Image& film = open(list_, number_ * 2 + 0x6559);
    showAs(film, 0, 0, 0);
    film.setCells(kWide, kHigh, 0, kStops[at], kMs, false);
    film.setPlace(kMiddle, kMiddle);
    film.setColor(255, 255, 255, 255);
    int stood = 0;
    for (int state = 0;; Fiber::yield()) {
        if (state == 0) {
            if (cellsRun(film) && !hurried()) continue;
            if (hurried()) film.setCells(kWide, kHigh, kStops[at], kStops[at], 1, false);
            state = 1;
            clearHurry();
            stood = 0;
            continue;
        }
        if (state == 1) {
            if (++stood < 60 && !hurried()) continue;
            film.setCells(kWide, kHigh, kStops[at], kEnds[at], kMs, false);
            state = 2;  // and on with it in the same frame, 0x555a48
        }
        if (!cellsRun(film) || hurried()) break;
    }
    goOn();
}

void LitbusMojiSsFilm::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cMojiSsKuro

LitbusMojiSsKuro::LitbusMojiSsKuro(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusMojiSsKuro::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    holdFrom(vm);
    if (!startedWithParents()) start();
}

void LitbusMojiSsKuro::listFiles(FileList& list) { list.add(FileKind::Images, 0x6539); }

int LitbusMojiSsKuro::writtenEnglish(int frames) {
    static constexpr std::array<int, 8> kWide{40, 67, 100, 126, 146, 159, 178, 210};  // 0x7c0520, 0x7c05a0
    return kWide[static_cast<size_t>(std::clamp(frames / 20, 0, 7))];
}

void LitbusMojiSsKuro::main() {
    Image& text = open(list_, 0x6539);
    const bool whole = hurried();
    showAs(text, 0, 0, 0);
    text.setPlace(engine_.width / 2, engine_.height / 2);
    if (!whole) text.setSource(0.0f, 0.0f, 28.0f, static_cast<float>(text.canvasHeight()));
    text.setColor(255, 255, 255, 255);
    int passed = 0;
    for (;; Fiber::yield()) {
        passed += frameStep();
        // The first wish shows what is left, the second one ends it.
        if ((script().marks.runMode != RunMarks::kNone || script().marks.emptyTexts != 0) && passed < 140) {
            passed = 140;
            clearHurry();
        } else if (passed >= 200) {
            break;
        }
        if (hurried()) break;
        if (!english()) {
            const int wide = std::min(writtenJapanese(passed), text.canvasWidth());
            text.setSource(0.0f, 0.0f, static_cast<float>(wide), static_cast<float>(text.canvasHeight()));
        } else {
            text.setSource(0.0f, 0.0f, static_cast<float>(writtenEnglish(passed)), static_cast<float>(static_cast<int>(text.height)));
        }
    }
    text.fadeOut(60);
    waitWhileMoving(list_, true);
    goOn();
}

void LitbusMojiSsKuro::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cMojiSsKuro2

LitbusMojiSsKuro2::LitbusMojiSsKuro2(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusMojiSsKuro2::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    holdFrom(vm);
    if (!startedWithParents()) {
        cut_ = false;
        part_ = 0;
        text_ = nullptr;
        start();
    }
}

void LitbusMojiSsKuro2::listFiles(FileList& list) { list.add(FileKind::Images, 0x6567); }

void LitbusMojiSsKuro2::cells(int first, int last, int ms) { text_->setCells(text_->canvasWidth(), 66, first, last, ms, false); }

void LitbusMojiSsKuro2::waitForCells() {
    while (cellsRun(*text_) && !hurried()) Fiber::yield();
}

void LitbusMojiSsKuro2::beforeFibers() {
    if (!focused()) return;
    wholeKey();
    if (goOnPressed()) script().marks.emptyTexts = 1;
    if (!engine_.languageIndicator().nextLanguage() || !text_) return;
    half_ = english() ? 8 : 4;
    if (part_ == 0) {
        script().setRunMode(RunMarks::kNextWhole);
        cut_ = true;
    } else if (part_ == 1) {
        cells(half_, -1, 0);
    } else if (part_ == 2) {
        cells(english() ? 13 : 8, -1, 0);
    }
}

void LitbusMojiSsKuro2::main() {
    text_ = &open(list_, 0x6567);
    followSkipping(list_);
    Fiber::yield();
    half_ = english() ? 8 : 4;
    cells(0, half_, english() ? 128 : 200);
    showAs(*text_, 0, 0, 0);
    text_->setPlace(kMiddle, kMiddle);
    waitForCells();
    cells(half_, -1, 0);
    if (cut_) clearHurry();
    part_ = 1;
    waitFrames(60);
    part_ = 2;
    cells(half_, english() ? 13 : 8, english() ? 320 : 500);
    waitForCells();
    // The last cell stays.
    cells(english() ? 13 : 8, -1, 0);
    clearHurry();
    text_->fadeOut(120);
    waitWhileFading(*text_, false);
    goOn();
}

void LitbusMojiSsKuro2::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cMojiYk

LitbusMojiYk::LitbusMojiYk(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusMojiYk::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    holdFrom(vm);
    if (!startedWithParents()) start();
}

void LitbusMojiYk::listFiles(FileList& list) {
    for (int i = 0; i < kLines; ++i) list.add(FileKind::Images, 0x62bd + i * 2);
}

void LitbusMojiYk::main() {
    std::vector<Image*> lines;
    for (int i = 0; i < kLines; ++i) lines.push_back(&open(list_, 0x62bd + i * 2));
    size_t next = 0;
    for (const Group& group : kGroups) {
        for (int i = 0; i < group.lines; ++i, ++next) {
            Image& line = *lines[next];
            line.setPlace(engine_.width * group.x / 640, engine_.height * group.y / 448);
            showAs(line, 60, 0, 0);
            line.alpha.delay = static_cast<float>(group.first + i * 180);
            line.setColor(255, 0, 0, 0);
        }
    }
    engine_.messageWin().close(60, false);
    Fiber::yield();
    const auto cut = [&] { return focused() && hurried(); };
    const auto there = [](const Image& line) {
        return line.stateNow() != -1 && line.visible && (line.alpha.state != Fader<int>::Rising || line.alpha.delay == 0.0f);
    };
    const auto away = [](Image& line) {
        if (line.leavesAtEnd) line.drop();
        else line.hide();
    };
    if (cut()) {
        lines[0]->alpha.finishWhole();
        clearHurry();
        lines[0]->followsSkipping = true;
    }
    for (;; Fiber::yield()) {
        bool any = false, taken = false;
        Image* soonest = nullptr;
        int least = 0;
        for (Image* image : lines) {
            Image& line = *image;
            any = any || line.visible;
            if (there(line) && cut()) away(line);
            if (line.alpha.delay != 0.0f && (least == 0 || static_cast<float>(least) > line.alpha.delay)) {
                soonest = image;
                least = static_cast<int>(line.alpha.delay);
            }
            if (!taken && cut() && line.visible && !there(line)) {  // the next one comes at once
                taken = true;
                line.alpha.finishWhole();
                continue;
            }
            if (!there(line)) continue;
            if (line.fades()) {
                if (line.alpha.state == Fader<int>::Falling && cut()) away(line);
                continue;
            }
            line.wait = 90.0f;
            line.alpha.delay = 90.0f;
            slideYBy(line, 42, 90);
            line.fadeOut(90);
        }
        if (cut() && soonest) {
            soonest->followsSkipping = true;
            for (Image* line : lines) {
                if (line->alpha.delay != 0.0f) line->alpha.delay -= static_cast<float>(least);
                if (there(*line) && line->wait == 0.0f) line->followsSkipping = true;
            }
        }
        if (taken) clearHurry();
        if (!any) break;
    }
    waitWhileMoving(list_, false);
    goOn();
}

void LitbusMojiYk::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cTnr

LitbusTnr::LitbusTnr(Engine& engine) : LitbusEffect(engine), list_(engine) {
    stepsItself(plate_);
    usesPhases = true;
    plate_.skips = true;
}

void LitbusTnr::filesAhead(OperandReader& in, FileList& list) {
    list.add(FileKind::Images, in.i16() * 2 + 0x63e4);
    in.i16();
    if (const int voice = in.u16(); voice != 0) list.add(FileKind::Voices, voice);
}

void LitbusTnr::onStart() {
    rest_ = openStep_ = 0;
    lines_.fill(nullptr);
}

// i16: 0 begins the page, below 0 ends it, else the line that comes; i16 is not used; u16 its voice.
void LitbusTnr::startFromScript(ScriptVm& vm) {
    holdFrom(vm);
    OperandReader& operands = operandsOf(vm);
    const int number = operands.i16();
    operands.i16();
    const int voice = operands.u16();
    if (number == 0) {
        if (jumping()) {
            goOn();
            return;
        }
        line_ = 0;
        start();
        return;
    }
    if (number < 0) {
        if (!jumping()) {
            if (!startedWithParents() || phase() != Phase::Run) return;
            complete_ = clock();
            step = 4;
            return;
        }
        if (startedWithParents()) end();
        goOn();
        return;
    }
    if (jumping()) {
        goOn();
        return;
    }
    voice_ = voice;
    number_ = number;
    files.add(FileKind::Images, number * 2 + 0x63e4);
    if (voice_ != 0) files.add(FileKind::Voices, voice_);
    step = 1;
    files.complete(*engine_.loader);
    files.request(*engine_.loader);
}

bool LitbusTnr::onOpen() {
    if (openStep_ == 0) {
        plate_.put(160);
        rise(plate_, hurried() ? 0 : 60);
        ++openStep_;
    }
    wholeKeyFocused();
    if (stateOf(plate_) == Fader<int>::Rising) return true;
    goOn();
    return Task::goOn();
}

bool LitbusTnr::onContinue() {
    const auto at = static_cast<size_t>(line_);
    SoundChannel& voice = engine_.sound->voice(0);
    if (step == 1) {
        if (files.wait(*engine_.loader)) return true;
        if (!lines_[at]) lines_[at] = &list_.add();
        Image& line = *lines_[at];
        if (!line.open(number_ * 2 + 0x63e4)) return true;
        if (cutShort()) showAs(line, 0, 0, 0);
        else if (line_ == 5) showAs(line, 15, 0, 0);
        else showAs(line, line.canvasHeight() / 32 * 10, 5, 64);
        const int left = (engine_.width - 960) / 2, top = (engine_.height - 544) / 2;
        const int y = line_ == 5 ? engine_.height - line.canvasHeight() - 16 : top + 6;
        line.setPlace(left - line_ * 144 - line.canvasWidth() + 828, y);
        if (voice_ != 0) {
            SoundChannel::Request request;
            request.id = voice_;
            request.mode = -1;
            voice.play(request);
        }
        step = 2;
        clearHurry();
    }
    if (step == 2) {
        rest_ = 30;
        if (cutShort()) showAs(*lines_[at], 0, 0, 0);
        if (cutShort()) {
            voice.stop(0);
            rest_ = 0;
        }
        if (focused() && engine_.input->keys.isPressed(Action::NextWholeMessage)) {
            voice.stop(0);
            script().setRunMode(RunMarks::kNextWhole);
            rest_ = 0;
        } else if (stillMoves(list_) || voice.busy()) {
            return true;
        }
        step = 3;
    }
    if (step == 3) {
        if (focused() && engine_.input->keys.isPressed(Action::NextWholeMessage)) script().setRunMode(RunMarks::kNextWhole);
        if (rest_ > 0 && !cutShort()) {
            --rest_;
            return true;
        }
        if (line_ + 1 < 6) ++line_;
        goOn();
        step = 0;
        return true;
    }
    if (step != 4 || !focused()) return true;
    // The page is complete: until the player or the auto mode goes on.
    if (engine_.input->keys.isPressed(Action::NextWholeMessage)) script().setRunMode(RunMarks::kNextWhole);
    const bool asked = hurried() || engine_.input->keys.isPressed(bit(Key::PadR1)) || engine_.input->keys.isPressed(Action::GoOn) ||
                       engine_.input->pointers.pressed(0);
    if (!asked && !(script().marks.autoMode == 1 && clock() - complete_ >= engine_.logVoice().readingTime() * 60)) return true;
    fadeOutAll(list_, hurried() ? 0 : 20);
    return Task::goOn();
}

bool LitbusTnr::onClose() {
    if (stillMoves(list_)) return true;
    goOn();
    return Task::goOn();
}

void LitbusTnr::afterFibers() {
    if (engine_.input->keys.isPressed(Action::NextWholeMessage) || script().marks.runMode != RunMarks::kNone) {
        for (int i = 0; i <= line_; ++i) {
            Image* line = lines_[static_cast<size_t>(i)];
            if (line && line->alpha.busy()) line->alpha.finishWhole();
        }
    }
    languageKeyFocused();
}

void LitbusTnr::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    plate(kBlack, std::min(valueOf(plate_), 255));
    list_.draw();
}

// ---- cVcName

LitbusVcName::LitbusVcName(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusVcName::startFromScript(ScriptVm& vm) {
    const int number = operandsOf(vm).i16();
    if (jumping()) return;
    if (number < 0) {
        end();
        return;
    }
    number_ = number;
    start();
}

void LitbusVcName::listFiles(FileList& list) { list.add(FileKind::Images, number_ + 0x6271); }

void LitbusVcName::main() {
    Image& name = open(list_, number_ + 0x6271);
    showAs(name, hurried() ? 0 : 60, 0, 0);
    name.setPlace(engine_.width - name.canvasWidth(), messageY() - 10);
    for (int i = 1; i < 240; ++i) Fiber::yield();
    name.fadeOut(60);
    waitWhileMoving(list_, false);
}

void LitbusVcName::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- cTuAn

LitbusTuAn::LitbusTuAn(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusTuAn::startFromScript(ScriptVm&) {
    if (jumping()) return;
    if (!startedWithParents()) start();
    hold();
}

void LitbusTuAn::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x6442);
    list.add(FileKind::Images, 0x6443);
}

void LitbusTuAn::main() {
    Image& ground = open(list_, 0x6442);
    Image& text = open(list_, 0x6443);
    if (hurried()) {
        showAs(ground, 0, 0, 0);
        showAs(text, 0, 0, 0);
        text.setPlace(0, kMiddle);
    } else {
        showAs(ground, 30, 0, 0);
        showAs(text, 20, 0, 0);
        text.setPlace(engine_.width, kMiddle);
        slideX(text, 0, 30);
    }
    ground.setPlace(0, kMiddle);
    waitWhileMoving(list_, false);
    clearMarks();
    clearHurry();
    const auto& keys = engine_.input->keys;
    while (!(focused() && (keys.isPressed(bit(Key::PadR1)) || goOnPressed() || keys.isPressed(Action::NextWholeMessage) || hurried())))
        Fiber::yield();
    wholeKey();
    showAs(text, 0, 0, 0);
    if (!hurried()) {
        text.setPlace(0, kMiddle);
        slideX(text, -text.canvasWidth(), 30);
        text.fadeOut(30);
        ground.fadeOut(30);
        waitWhileMoving(list_, false);
    }
    goOn();
}

void LitbusTuAn::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

}  // namespace nyan::luca
