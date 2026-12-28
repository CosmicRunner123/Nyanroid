// The end rolls of Little Busters! English Edition: tasks/litbus_rolls.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_rolls.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace {

constexpr uint32_t kBlack = 0, kWhite = 0xffffff;
constexpr int kDark = 65001, kBright = 65000;  // the screen's own plain pictures
constexpr int kFirstSong = 100000;
constexpr int kFade = 60, kFadeAtEnd = 120, kWaitAtEnd = 300;
constexpr int kBeginning = 600;  // the scene has gone by then
constexpr float kPi = std::numbers::pi_v<float>;

float real(int value) { return static_cast<float>(value); }

// How far in a cosine something is that runs out within `length` steps.
float cosine(int at, float length) { return static_cast<float>(std::cos(static_cast<double>((real(at) * kPi) / length))); }

}  // namespace

// ---- what they have in common ---------------------------------------------------------------------------------------------

LitbusRoll::LitbusRoll(Engine& engine) : LitbusEffect(engine) {
    stepsItself(cover_);
    cover_.skips = true;
    rule(TaskRule::NoSkipping) = true;  // +0x9e0
}

void LitbusRoll::startFromScript(ScriptVm& vm) {
    const int32_t number = vm.operands().i16(0);
    if (jumping()) return;
    number_ = number;
    vm.running = false;
    hold();
    if (!startedWithParents()) start();
}

void LitbusRoll::onStart() {
    engine_.sound->voice(0).stop(0);  // 0xa6bcf0
    takesInput = true;
    engine_.tasks->findActive();
    shown_ = false;
    savedVolume_ = engine_.options->musicVolume;
    script().marks.windowBusy = 1;     // 0x8bbf78
    script().marks.filmRuns = true;    // 0x8bbf74
    clearMarks();
    Keys& keys = engine_.input->keys;
    keys.use(keys.held & (keys.of(Action::SkipWhileHeld) | bit(Key::Ctrl)));
    slept_ = looped_ = false;
    cover_.switchOff();  // 0x438540: the end of the task takes back its fades
}

void LitbusRoll::silence() {
    Input& input = *engine_.input;
    cursorGoes_ = !(input.mouse.cursorMode == 0 && input.pointers.isMouse);
    input.setCursor(1);
    SoundChannel& music = engine_.sound->music();
    while (music.busy()) {
        music.stop(0);
        Fiber::yield();
    }
}

void LitbusRoll::begin(int song) {
    // As loud as a film would be with the options' level: +0x138 of the usual settings over +0x134.
    const Options& usual = optionsRulesFor(engine_.game, 0, 1).defaults;
    engine_.options->musicVolume = static_cast<int32_t>(static_cast<int64_t>(usual.videoVolume) * engine_.options->musicVolume / usual.musicVolume);
    engine_.fillSettings();
    engine_.systemData().hearMusic(song - kFirstSong);
    SoundChannel& music = engine_.sound->music();
    SoundChannel::Request request;
    request.id = song;
    music.play(request);
    clearMarks();
    withSong_ = false;
    if (music.busy()) {
        withSong_ = true;
        for (;;) {
            nextTurn();
            if (!music.busy()) {
                withSong_ = false;
                break;
            }
            if (0.0 < music.position()) break;
        }
    }
    running_ = true;
}

void LitbusRoll::changeScene(int picture, bool silentGoesOn) {
    engine_.screen().showPicture(picture, kBeginning);
    recordOnly(picture);
    while (screenChanges() && !covered()) {
        if (silentGoesOn && withSong_ && !engine_.sound->music().busy()) {
            engine_.screen().endOpening();
            break;
        }
        Fiber::yield();
    }
    now_ = unset_;
}

// +0x9c0: a loop's first turn comes at once, but not where the loop before it was left from its middle, which leaves the mark.
void LitbusRoll::nextTurn() {
    if (looped_) Fiber::yield();
    looped_ = true;
}

// 0x498ca0
bool LitbusRoll::goesOn() {
    if (covered()) return looped_ = false;
    nextTurn();
    return true;
}

void LitbusRoll::endWithSong() {
    if (!withSong_ || engine_.sound->music().busy()) return;
    cover_.put(255);
    cover_.rise(kFade);
}

void LitbusRoll::tick(double silentFrom) {
    const SoundChannel& music = engine_.sound->music();
    if (now_ != unset_) {
        now_ = (engine_.clock->now() - startedAt_) * kStepsPerSecond / 1000.0;
    } else if (withSong_ && music.busy()) {
        const double position = music.position();
        now_ = position * kStepsPerSecond / 1000.0 - offset_;
        startedAt_ = engine_.clock->now() - static_cast<double>(static_cast<int>(position - offset_ * 1000.0 / kStepsPerSecond));
    } else {
        // (The exe takes 10010 ms off for 600 steps.)
        startedAt_ = engine_.clock->now() - (silentFrom != 0.0 ? 10010.0 : 0.0);
        now_ = silentFrom;
    }
    now_ = std::max(now_, 0.0);
}

void LitbusRoll::fadeAfter(Image& image, int wait, int frames) {
    image.wait = real(wait);  // +0x58c
    image.fadeOut(frames);
}

void LitbusRoll::pointerBack() {
    if (!cursorGoes_) engine_.input->setCursor(0);
}

// 0x5600fa, 0x56183d
void LitbusRoll::closing(ImageList& list) {
    pointerBack();
    do nextTurn();
    while (engine_.sound->music().busy() || changes(cover_) || stillMoves(list));
}

void LitbusRoll::stopMusic(int frames) {
    auto& record = script().context().sounds.music;
    SoundChannel& music = engine_.sound->music();
    if (music.busy()) music.stop(record.id != 0 && frames != 0 && script().maySkipScene() ? 0 : frames);
    record.id = 0;
}

void LitbusRoll::giveBack() {
    shown_ = false;
    engine_.options->musicVolume = savedVolume_;
    engine_.fillSettings();
    script().marks.windowBusy = 0;
    script().marks.filmRuns = false;
}

void LitbusRoll::afterFibers() { takeKeys(); }

void LitbusRoll::takeKeys() {
    if (!running_) return;
    Input& input = *engine_.input;
    if (!covered() && (input.keys.isPressed(bits(Key::Cancel, Key::X)) || goOnPressed() || slept_)) {
        cover_.put(255);
        cover_.rise(kFade);
        stopMusic(kFade);
    }
    if ((input.mouse.cursorMode == 0 && input.pointers.isMouse) || (input.mouse.moved && !input.mouse.ignorePosition)) cursorGoes_ = false;
}

// ---- ED00 -----------------------------------------------------------------------------------------------------------------

namespace {
constexpr int kMainSong = 9501, kOtherSong = 9504;  // the script's numbers
constexpr int kEdges = 25031;                       // lies over the pages
}  // namespace

LitbusNameRoll::LitbusNameRoll(Engine& engine) : LitbusRoll(engine), list_(engine) {}

void LitbusNameRoll::onStart() {
    LitbusRoll::onStart();
    // Any other number keeps what the last roll had.
    if (number_ == kMainSong) {
        length_ = 12945;
        pages_.assign(english() ? 6 : 5, nullptr);
    } else if (number_ == kOtherSong) {
        length_ = 14199;
        pages_.assign(5, nullptr);
    }
}

void LitbusNameRoll::listFiles(FileList& list) {  // 0x55f350
    const bool mainSong = number_ == kMainSong;
    const int from = mainSong ? 25020 : 25066, to = mainSong ? 25030 : 25075;
    for (int id = from; id <= to; ++id) list.add(FileKind::Images, id);
    list.add(FileKind::Images, kEdges);
    list.add(FileKind::Music, mainSong ? 100037 : 100031);
}

void LitbusNameRoll::main() {
    silence();
    const bool mainSong = number_ == kMainSong;
    const int firstPage = english() ? (mainSong ? 25025 : 25071) : (mainSong ? 25020 : 25066);
    for (size_t i = 0; i < pages_.size(); ++i) pages_[i] = &open(list_, firstPage + static_cast<int>(i));
    Image& edges = open(list_, kEdges);
    shown_ = true;
    offset_ = kBeginning;
    unset_ = -1.0;
    begin(mainSong ? 100037 : 100031);
    changeScene(kDark, false);

    int32_t below = 0;
    for (Image* page : pages_) {
        showAs(*page, 0, 0, 0);
        page->setPlace((width - page->canvasWidth()) / 2, 0);
        page->setPlace2(0, below);
        below += page->canvasHeight();
    }
    if (!covered()) {
        showAs(edges, 0, 0, 0);
        edges.setPlace(0, 0);
    }
    way_ = static_cast<int32_t>(real(length_) - offset_);
    now_ = unset_;
    while (goesOn()) {
        endWithSong();
        if (offset_ + now_ >= real(length_)) {
            for (Image* page : pages_) fadeAfter(*page, kWaitAtEnd, kFadeAtEnd);
            stopMusic(kFadeAtEnd);
            break;
        }
        tick(0.0);
    }
    closing(list_);
    engine_.screen().endOpening();
    engine_.screen().showPicture(kDark, 0);
    goOn();
    giveBack();
}

void LitbusNameRoll::prepareDraw() {
    if (!shown_ || !(now_ > 0.0) || way_ == 0) return;
    int32_t all = -height;
    for (const Image* page : pages_)
        if (page) all += page->canvasHeight();
    const double up = std::min(now_ * all / way_, static_cast<double>(all));
    for (Image* page : pages_)
        if (page) page->place[0].y.put(static_cast<float>(-up));
}

void LitbusNameRoll::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene && shown_) list_.draw();
    if (drawStep == DrawStep::SceneOver) plate(kBlack, valueOf(cover_));
}

// ---- ED01 -----------------------------------------------------------------------------------------------------------------

namespace {

constexpr int kLinesEnd = 11302;
constexpr float kGoAt = 80.0f;  // 0x7bfbec: a line that is this near to the top goes
constexpr int kNoLine = 6;      // empty ones behind the last

// Each page's lines from the top: '.' is 36 pixels high, '+' one that stands apart, 49 or, in English, 48.
constexpr std::array<std::string_view, 6> kLines = {".+...+....+......+.......+............+...+....+.....",
                                                    "+.............+....+...+....+....+...+...+....+....+.",
                                                    "...+........+......+.....+.................+...+......",
                                                    ".+.....+...+...+.......+....+.....+...+...+....+...+",
                                                    "......+....+....+......+....+...+.....+....+....+....",
                                                    "....+.."};
constexpr std::array<std::string_view, 6> kEnglishLines = {".+...+....+......+.......+............+...+....+.....",
                                                           "+.............+....+...+....+...+...+...+....+....+..",
                                                           "..+........+......+.....+.................+...+.......",
                                                           "+.....+...+...+.......+....+.....+...+...+....+...+..",
                                                           "....+....+....+......+....+....+...+.....+....+....+.",
                                                           "...........+.."};

}  // namespace

LitbusLineRoll::LitbusLineRoll(Engine& engine) : LitbusRoll(engine), list_(engine) {}

std::vector<LitbusLineRoll::Line> LitbusLineRoll::lines(bool english) {
    std::vector<Line> lines;
    int32_t page = 0;
    for (const std::string_view marks : english ? kEnglishLines : kLines) {
        int32_t y = page == 0 ? 12 : 0;
        for (const char mark : marks) {
            const int32_t height = mark == '.' ? kLineHeight : english ? 48 : 49;
            lines.push_back({page, y, height});
            y += height;
        }
        ++page;
    }
    lines.insert(lines.end(), kNoLine, {5, english ? 1000 : 800, 38});
    return lines;
}

void LitbusLineRoll::onStart() {
    LitbusRoll::onStart();
    lines_ = lines(english());
    turn_ = 0.0f;
    // The pictures of the last time are gone, and prepareDraw() may come before main() has the new ones.
    pages_.clear();
    mark_ = nullptr;
    slots_.fill({});
    whole_ = 0;
    for (const Line& line : lines_) whole_ += line.height;
    bottom_ = real(height - kLineHeight - 40);
}

float LitbusLineRoll::wayNow() const { return static_cast<float>((now_ - kBeginning) * whole_) / real(length_ - kBeginning); }

void LitbusLineRoll::listFiles(FileList& list) {  // 0x560740
    for (int i = 0; i < 6; ++i) list.add(FileKind::Images, 25032 + i);
    for (int i = 0; i < 6; ++i) list.add(FileKind::Images, 25039 + i);
    list.add(FileKind::Images, 25038);
    if (number_ == 3) list.add(FileKind::Images, 25045);
    if (number_ == 5) list.add(FileKind::Images, 25046);
    list.add(FileKind::Music, 100036);
}

void LitbusLineRoll::main() {
    silence();
    pages_.clear();
    for (int i = 0; i < 6; ++i) pages_.push_back(&open(list_, (english() ? 25039 : 25032) + i));
    Image& ground = open(list_, 25038);
    mark_ = &open(list_, number_ == 3 ? 25045 : 25046);
    for (Slot& slot : slots_) slot.image = &list_.addRef();
    offset_ = 0.0;
    unset_ = 0.0;
    begin(100036);
    changeScene(kBright, false);

    showAs(ground, kFade, 0, 0);
    ground.setPlace(0, 0);
    showAs(*mark_, kFade, 0, 0);
    mark_->setPlace(8, 8);
    if (number_ == 3) mark_->setColor(0x40, 255, 255, 255);
    if (number_ == 5) mark_->setColor(0x80, 255, 255, 255);
    length_ = static_cast<int32_t>(kLinesEnd - offset_);
    now_ = 0.0;
    size_t line = 0;      // +0xc38
    int32_t above = 0;    // +0xc44: the lines before it
    int32_t x = 0;        // +0xc3c
    bool flies = false;   // +0x9fc
    bool ended = false;
    while (goesOn()) {
        endWithSong();
        if (now_ >= length_) {
            ended = true;
            break;
        }
        tick(kBeginning);
        const int frames = kLineHeight * (length_ - kBeginning) / whole_;  // +0xc4c
        const float way = wayNow();
        if (line >= lines_.size()) continue;
        const Line& now = lines_[line];
        const int32_t lower = now.height - kLineHeight;  // +0xc48
        if (way < real(above + lower)) continue;
        Slot& slot = slots_[line % kSlots];
        if (!flies && !isThere(*slot.image)) {
            Image& page = *pages_[static_cast<size_t>(now.page)];
            const int pageWidth = page.canvasWidth();
            x = (width - pageWidth) / 2;
            slot.image->refer(page);
            // 0x561444: from the row above it; at the page's top one row less.
            slot.image->setSource(0, real(std::max(now.y - 1, 0)), pageWidth, now.y > 0 ? now.height : now.height - 1);
            showAs(*slot.image, frames, 0, 0);
            flies = true;
        }
        if (!flies) continue;
        if (slot.image->stateNow() != -1 && slot.image->alpha.edgeLength != 0 && slot.image->visible) {
            const float left = (real(frames) - slot.image->alpha.edgeElapsed) * kPi / real(2 * frames);
            slot.image->setPlace(real(width) - static_cast<float>(std::cos(static_cast<double>(left))) * real(width - x), bottom_ - real(lower));
            continue;
        }
        slot.image->place[0].x.put(real(x));
        if (way < real(now.height + above)) continue;
        slot.leftAt = way - real(lower);
        above += now.height;
        ++line;
        if (line >= lines_.size()) continue;
        slots_[line % kSlots].leftAt = -1.0f;
        flies = false;
    }
    if (ended) {
        fadeAfter(ground, kWaitAtEnd, kFadeAtEnd);
        fadeAfter(*mark_, kWaitAtEnd, kFadeAtEnd);
        for (Slot& slot : slots_)
            if (isThere(*slot.image)) fadeAfter(*slot.image, kWaitAtEnd, kFadeAtEnd);
        cover_.put(255);
        cover_.rise(kFade);
        cover_.delay = 360.0f;
    }
    closing(list_);
    engine_.screen().endOpening();
    engine_.screen().showPicture(kDark, 0);
    goOn();
    stopMusic(0);
    giveBack();
}

void LitbusLineRoll::onEnd() {
    if (!startedWithParents()) return;
    goOn();
    stopMusic(0);
    giveBack();
}

void LitbusLineRoll::resetFields() {
    pages_.clear();
    mark_ = nullptr;
    slots_ = {};
}

void LitbusLineRoll::prepareDraw() {
    if (mark_ && mark_->stateNow() != -1) {
        turnTo(*mark_, turn_, mark_->canvasWidth() / 2, mark_->canvasHeight() / 2);
        turn_ += 1.6f;
    }
    if (whole_ == 0 || length_ <= kBeginning) return;
    const float way = wayNow();
    for (Slot& slot : slots_) {
        if (!slot.image || !isThere(*slot.image) || !(way < real(whole_))) continue;
        Image& image = *slot.image;
        if (slot.leftAt >= 0.0f) image.place[0].y.put(std::min(slot.leftAt - way + bottom_, bottom_));
        const bool fades = image.alpha.edgeLength != 0;
        if (image.place[0].y.value() <= kGoAt && !fades) image.fadeOut(kFade);
    }
}

void LitbusLineRoll::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
    if (drawStep == DrawStep::SceneOver) plate(kBlack, valueOf(cover_));
}

// ---- ED02 and ED04 --------------------------------------------------------------------------------------------------------

namespace {

using Entry = LitbusSceneRoll::Entry;
using Rules = LitbusSceneRoll::Rules;

constexpr int kSceneSteps = 708;
constexpr std::array<int, 7> kSides = {0, 1, 3, 2, 0, 1, 2};  // 0x769640, 0x769680: which way the colour before the scene leaves
constexpr int kColours = 25065;                               // the four of them
constexpr int kBars = 25062, kStrips = 25054;                 // what covers the change to the pages; the names
constexpr int kComes = 80, kGoes = 67;                        // frames of a strip
constexpr Entry kNone{-1, -1, -1};

// 0x803d30: each one a small part of the picture, as large as the screen.
constexpr int kColourWidth = 256, kColourHeight = 124, kFirstColour = 2, kColourStep = 128;

// 0x803d50, 0x803df8, 0x803ea0
constexpr std::array<Rules::Set, 3> kFirstSets = {{
    {4, {{{5, 1, 224}, kNone, {0, 0, 224}, kNone, {2, 3, 160}, {7, 2, 480}, {8, 2, 160}, {11, 3, 480}, {13, 1, 164}, {15, 0, 284}, {16, 3, 160}, {18, 2, 160}, {21, 1, 318}, kNone}}},
    {2, {{{9, 1, 224}, kNone, {2, 0, 224}, kNone, {4, 3, 160}, {7, 2, 480}, {0, 2, 160}, {11, 3, 480}, {13, 1, 164}, {15, 0, 284}, {16, 3, 160}, {18, 2, 160}, {21, 1, 318}, kNone}}},
    {0, {{{1, 1, 224}, kNone, {2, 0, 224}, kNone, {4, 3, 160}, {7, 2, 480}, {8, 2, 160}, {11, 3, 480}, {13, 1, 164}, {15, 0, 284}, {16, 3, 160}, {18, 2, 160}, {21, 1, 318}, kNone}}},
}};
// 0x804018, 0x8040c0
constexpr std::array<Rules::Set, 2> kSecondSets = {{
    {20, {{{14, 1, 224}, kNone, {0, 0, 224}, kNone, {2, 3, 160}, {5, 2, 480}, {6, 2, 160}, {9, 3, 480}, {11, 1, 164}, {13, 0, 284}, {16, 3, 160}, {18, 2, 160}, {21, 1, 318}, kNone}}},
    {0, {{{13, 1, 224}, kNone, {0, 0, 224}, kNone, {2, 3, 160}, {5, 2, 480}, {6, 2, 160}, {8, 3, 480}, {10, 1, 164}, {14, 0, 284}, {16, 3, 160}, {18, 2, 160}, {21, 1, 318}, kNone}}},
}};

}  // namespace

const LitbusSceneRoll::Rules& LitbusSceneRoll::first() {
    static const Rules rules{10976, 100035, 25053, 25063, 25047, 25056, 1020, 1620, 2070, 2328, 630, {83, 10, 21, 54, 79, 46, 106}, kFirstSets};
    return rules;
}

const LitbusSceneRoll::Rules& LitbusSceneRoll::second() {
    static const Rules rules{11460, 100070, 25082, 25089, 25076, 25083, 660, 1260, 1650, 1938, 600, {87, 14, 78, 57, 75, 53, 107}, kSecondSets};
    return rules;
}

LitbusSceneRoll::LitbusSceneRoll(Engine& engine, bool second)
    : LitbusRoll(engine), rules_(second ? LitbusSceneRoll::second() : first()), under_(engine), over_(engine) {
    stepsItself(white_);
    white_.skips = true;
}

void LitbusSceneRoll::onStart() {
    LitbusRoll::onStart();
    scene_ = 0;
}

void LitbusSceneRoll::listFiles(FileList& list) {  // 0x562160, 0x564dd0
    for (const int id : {rules_.back, kStrips, kBars, rules_.sign, kColours}) list.add(FileKind::Images, id);
    for (int i = 0; i < kPages; ++i) list.add(FileKind::Images, rules_.pages + i);
    for (int i = 0; i < kPages; ++i) list.add(FileKind::Images, rules_.pagesEnglish + i);
    for (const int id : rules_.scenes) list.add(FileKind::Images, id);
    list.add(FileKind::Music, rules_.song);
}

void LitbusSceneRoll::main() {
    silence();
    // The message window's frame has to be there or gone.
    while (engine_.messageWin().startedWithParents() && isThere(engine_.messageWin().window)) Fiber::yield();
    back_ = &open(under_, rules_.back);
    page_ = &under_.add(*back_);
    sign_ = &open(under_, rules_.sign);
    Image& colours = open(under_, kColours);
    for (size_t i = 0; i < sides_.size(); ++i) {
        sides_[i] = &under_.add(colours);
        sides_[i]->setSource(0, real(kFirstColour + kColourStep * static_cast<int>(i)), kColourWidth, kColourHeight);
        sides_[i]->setSize(width, height);
    }
    int32_t below = 1;
    for (size_t i = 0; i < pages_.size(); ++i) {
        Image& page = open(under_, (english() ? rules_.pagesEnglish : rules_.pages) + static_cast<int>(i));
        const int pageHeight = page.canvasHeight();
        page.setSource(0, 1, page.canvasWidth(), pageHeight - 2);
        page.setPlace2(0, below);
        below += pageHeight;
        pages_[i] = &page;
    }
    top_ = &open(over_, kBars);
    bottom_ = &over_.add(*top_);
    sheet_ = &open(over_, kStrips);
    // The echoes lie below: the last ones first.
    for (Strip& strip : strips_) strip.echoes[1] = &over_.addRef();
    for (Strip& strip : strips_) strip.echoes[0] = &over_.addRef();
    for (Strip& strip : strips_) strip.image = &over_.addRef();
    offset_ = 0.0;
    unset_ = 0.0;
    begin(rules_.song);
    changeScene(kBright, true);
    shown_ = true;

    double since = 0.0;  // +0xc80: when the pages began
    int state = 0;
    bool ended = false;
    while (goesOn()) {
        endWithSong();
        tick(kBeginning);
        if (state == 0 && now_ >= 300.0) {
            showAs(*back_, 480, 0, 0);
            back_->setPlace(0, height - static_cast<int>(back_->canvasHeight()));
            ++state;
        }
        if (state == 1 && now_ >= rules_.signAt) {
            showAs(*sign_, kFade, 0, 0);
            const int x = width - sign_->canvasWidth() - 16;
            sign_->setPlace(x, height - sign_->canvasHeight());
            slideX(*sign_, x + 16, kFade);
            ++state;
        }
        if (state == 2 && now_ >= rules_.whiteAt) {
            white_.put(255);
            white_.rise(kFade);
            showAs(*top_, kFade, 0, 0);
            top_->setPlace(0, 0);
            showAs(*bottom_, kFade, 0, 0);
            bottom_->setPlace(0, height - bottom_->canvasHeight());
            scene_ = 0;
            ++state;
        }
        if (state == 3 && stateOf(white_) != Fader<int>::Rising) {
            beginScene();
            ++state;
        } else if (state == 4) {
            if (!sceneRuns()) state = scene_ < static_cast<int>(rules_.scenes.size()) ? 3 : 5;
            if (state == 5) {
                slideY(*top_, -top_->canvasHeight(), kFade);
                slideY(*bottom_, height, kFade);
            }
        } else if (state == 5 && stateOf(white_) != Fader<int>::Rising) {
            top_->drop();
            bottom_->drop();
            showAs(*page_, 0, 0, 0);
            page_->setPlace(0, 0);
            white_.fall(kFade);
            for (Image* page : pages_) {
                showAs(*page, 0, 0, 0);
                page->setPlace((width - static_cast<int>(page->width)) / 2, 0);
            }
            since = now_;
            rest_ = static_cast<int32_t>(rules_.length - now_);
            ++state;
        }
        if (state == 6) {
            const double at = now_ - since;
            if (at >= rest_) {
                ended = true;
                break;
            }
            float all = 0;
            for (const Image* page : pages_) all += real(page->canvasHeight());
            const double way = static_cast<double>(all - real(height));
            const float up = static_cast<float>(-std::min(at * way / rest_, way));
            for (Image* page : pages_) page->place[0].y.put(up);
            const double hidden = static_cast<int>(page_->height) - height;
            page_->place[0].y.put(static_cast<float>(at * hidden / (rest_ + kBeginning) - hidden));
        }
    }
    if (ended) {
        fadeAfter(*page_, kWaitAtEnd, kFadeAtEnd);
        for (Image* page : pages_) fadeAfter(*page, kWaitAtEnd, kFadeAtEnd);
        engine_.screen().showPicture(kBright, 1);
    }
    // 0x563b14, 0x566594: the song first, then the pictures and what still rises.
    pointerBack();
    while (engine_.sound->music().busy()) Fiber::yield();
    while (stillMoves(under_) || stateOf(white_) == Fader<int>::Rising || stateOf(cover_) == Fader<int>::Rising) Fiber::yield();
    engine_.screen().endOpening();
    engine_.screen().showPicture(kBright, 1);
    goOn();
    stopMusic(0);
    giveBack();
}

void LitbusSceneRoll::beginScene() {
    sign_->drop();
    back_->hide();
    const size_t scene = static_cast<size_t>(scene_);
    engine_.screen().showPicture(rules_.scenes[scene], 1);
    white_.fall(kFade);
    for (Image* side : sides_) side->hide();
    for (Strip& strip : strips_) {
        strip.image->drop();
        for (ImageRef* echo : strip.echoes) echo->drop();
    }
    Image& side = *sides_[static_cast<size_t>(kSides[scene])];
    showAs(side, 0, 0, 0);
    side.setPlace(0, 0);
    const Rules::Set* set = &rules_.sets.back();
    for (const Rules::Set& one : rules_.sets)
        if (one.number == number_) set = &one;
    for (size_t i = 0; i < strips_.size(); ++i) {
        Strip& strip = strips_[i];
        strip.entry = set->entries[2 * scene + i];
        if (strip.entry.strip < 0) continue;
        strip.frame = 0;
        // 0x803c80, 0x803f48: two in a row, the right one is a little wider.
        const bool right = strip.entry.strip % 2 != 0;
        const auto show = [&](ImageRef& image) {
            image.refer(*sheet_);
            image.setSource(right ? 256.0f : 0.0f, real(strip.entry.strip / 2 * 92), right ? 258 : 256, 92);
            showAs(image, 0, 0, 0);
        };
        show(*strip.image);
        const int w = static_cast<int>(strip.image->width), h = static_cast<int>(strip.image->height);
        const int x = strip.entry.place * width / 640 - w / 2, y = strip.entry.place * height / 448 - h / 2;
        switch (strip.entry.from) {
            case 0: strip.image->setPlace(width, y); break;
            case 1: strip.image->setPlace(-w, y); break;
            case 2: strip.image->setPlace(x, height); break;
            case 3: strip.image->setPlace(x, -h); break;
            default: break;
        }
        for (size_t k = 0; k < strip.echoes.size(); ++k) {
            show(*strip.echoes[k]);
            strip.echoes[k]->setPlace(strip.image->place[0].x.value(), strip.image->place[0].y.value());
            strip.echoes[k]->setColor(k == 0 ? 0x80 : 0x40, 255, 255, 255);
        }
        strip.before.fill(strip.entry.from < 2 ? strip.image->place[0].x.value() : strip.image->place[0].y.value());
    }
}

bool LitbusSceneRoll::sceneRuns() {
    const int way = kSides[static_cast<size_t>(scene_)];
    Image& side = *sides_[static_cast<size_t>(way)];
    if (now_ >= scene_ * kSceneSteps + rules_.sceneLeaves && isThere(side) && !slides(side)) {
        switch (way) {
            case 0: slideX(side, width, kFade); break;
            case 1: slideX(side, -width, kFade); break;
            case 2: slideY(side, height, kFade); break;
            default: slideY(side, -height, kFade); break;
        }
        side.fadeOut(1);
        side.alpha.delay = real(kFade);
    }
    if (now_ < scene_ * kSceneSteps + rules_.sceneEnds) return true;
    white_.put(255);
    white_.rise(kFade);
    ++scene_;
    return false;
}

void LitbusSceneRoll::move(Strip& strip) {
    if (!strip.image || !isThere(*strip.image) || strip.entry.strip < 0) return;
    struct Way {
        int in, out;
    };
    constexpr std::array<Way, 4> kWays = {{{500, 400}, {280, 140}, {320, 320}, {128, 128}}};
    // Behind the last scene the table goes on with a 0: 0x76965c, 0x76969c.
    const int side = scene_ < static_cast<int>(kSides.size()) ? kSides[static_cast<size_t>(scene_)] : 0;
    Way way = kWays[static_cast<size_t>(side)];
    const int from = strip.entry.from;
    if (from == 1 && side == 2) way.in = 480;
    const bool across = from < 2;
    const bool back = from == 0 || from == 2;  // to the left or up
    const int size = static_cast<int>(across ? strip.image->width : strip.image->height);
    const float drift = real(frameStep()) * 0.125f;
    auto& place = across ? strip.image->place[0].x : strip.image->place[0].y;
    const auto echo = [&](size_t k) -> auto& { return across ? strip.echoes[k]->place[0].x : strip.echoes[k]->place[0].y; };
    // The exe's own sizes: it was made for 640x448.
    const float scale = across ? real(width) / 640.0f : real(height) / 448.0f;
    const auto trail = [&] {
        echo(1).put(strip.before[3]);
        strip.before[3] = strip.before[2];
        strip.before[2] = echo(0).value();
        echo(0).put(strip.before[1]);
        strip.before[1] = strip.before[0];
        strip.before[0] = place.value();
    };
    const auto go = [&](float by) { place.put(place.value() + (back ? -by : by)); };
    const int left = rules_.stays;
    if (strip.frame < kComes) {
        const float in = real(from == 0 ? 640 - way.out : from == 2 ? 448 - way.out : way.in);
        const float by = std::max(cosine(kComes - 1 - strip.frame, 160.0f) * in - cosine(kComes - strip.frame, 160.0f) * in, drift);
        trail();
        go(by * scale);
    } else if (strip.frame < left) {
        go(drift);
        strip.before.fill(place.value());
        echo(1).put(place.value());
        echo(0).put(place.value());
    } else if (strip.frame < left + kGoes) {
        const float out = real(std::max(across ? size / 2 - way.in + size + 640 : size - way.in + 448, way.out + size));
        const float by = std::max(cosine(strip.frame - left, 134.0f) * out - cosine(strip.frame - left + 1, 134.0f) * out, drift);
        trail();
        go(by * scale);
    } else {
        strip.image->visible = false;
    }
    ++strip.frame;
}

void LitbusSceneRoll::prepareDraw() {
    if (!shown_) return;
    if (back_ && isThere(*back_)) {
        const float y = back_->place[0].y.value();
        back_->place[0].y.put(y < 0.0f ? y + real(height) / 1380.0f * real(frameStep()) : 0.0f);
    }
    for (int i = 0; i < frameStep(); ++i)
        for (Strip& strip : strips_) move(strip);
}

void LitbusSceneRoll::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::SceneOver || !shown_) return;
    under_.draw();
    plate(kWhite, valueOf(white_));
    over_.draw();
    plate(kWhite, valueOf(cover_));
}

void LitbusSceneRoll::onEnd() {
    if (!startedWithParents()) return;
    engine_.screen().showPicture(kBright, 1);
    white_.switchOff();
    cover_.switchOff();
    goOn();
    stopMusic(0);
    giveBack();
}

// ---- Seen4003 -------------------------------------------------------------------------------------------------------------

namespace {
constexpr int kSky = 149, kFirstLine = 25882, kSentences = 9, kVoice = 32379;
}  // namespace

LitbusChapterEnd::LitbusChapterEnd(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusChapterEnd::listFiles(FileList& list) {
    list.add(FileKind::Images, kSky);
    for (int i = 0; i < kSentences; ++i) list.add(FileKind::Images, kFirstLine + 2 * i);
    list.add(FileKind::Voices, kVoice);  // 0x55aab3
}

void LitbusChapterEnd::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    // The exe's script asks for the files long before (slot 60, 0x548d50): the sky's height has to be known at once.
    if (!askForFiles(vm)) return;
    vm.running = false;
    hold();
    if (!startedWithParents()) start();
}

void LitbusChapterEnd::onStart() { wait_ = line_ = 0; }

// It can't be cut: while the player hurries, everything runs five times as fast.
void LitbusChapterEnd::hurryOn(Image& image) {
    image.alpha.delay = 0.0f;
    image.wait = 0.0f;
    if (image.alpha.edgeLength > 0.0f) image.alpha.edgeElapsed = std::min(image.alpha.edgeElapsed + real(frameStep() * 4), image.alpha.edgeLength);
}

void LitbusChapterEnd::passFrames(int frames) {
    for (int gone = 0; gone < frames;) {
        pass();
        gone += frameStep();
        if (cut()) gone += frameStep() * 4;
    }
}

void LitbusChapterEnd::main() {
    constexpr int kLast = kSentences - 1;
    // How long a line stays, and what comes after it: ms, 0x7a1e70 and 0x7a1e50.
    constexpr std::array<int, kLast> kStays = {4000, 3000, 3000, 3000, 3000, 3000, 3000, 0};
    constexpr std::array<int, kLast> kPauses = {2000, 800, 800, 1600, 800, 800, 800, 0};
    std::array<Image*, kSentences> lines{};
    for (int i = 0; i < kSentences; ++i) lines[static_cast<size_t>(i)] = &open(list_, kFirstLine + 2 * i);
    script().setRunMode(RunMarks::kNone);
    Image& scene = engine_.screen().picture(0, 0);
    recordPicture(0, 0, kSky, kUnset, kUnset);
    drawRecords(0);
    scene.setPlace(0.0f, real(height) - scene.height);
    scene.move[0].kind = 10;
    slideY(scene, 0, 3108);
    passFrames(120);
    engine_.messageWin().close(60, false);
    passFrames(180);

    for (int state = 0; state < 3;) {  // +0x9fc: 0 the next line comes, 1 the one that stands goes, 2 all go
        pass();
        const bool hurries = cut();
        if (hurries)
            for (Image* line : lines) hurryOn(*line);
        if (stillMoves(list_)) continue;
        if (wait_ != 0) {
            --wait_;
            if (hurries) wait_ = std::max(wait_ - 4, 0);
            continue;
        }
        if (state == 2) {
            fadeOutAll(list_, 60);
            break;
        }
        if (state == 0) {
            for (int i = 0; i < line_; ++i) {
                Image& line = *lines[static_cast<size_t>(i)];
                if (!isThere(line) || line.alpha.state != Fader<int>::Falling) continue;
                line.alpha.delay = 0.0f;
                line.hide();
            }
            Image& line = *lines[static_cast<size_t>(line_)];
            showAs(line, 60, 0, 0);
            line.setPlace(Image::kMiddle, Image::kMiddle);
            // The last two stand together.
            const float y = line.place[0].y.value();
            if (line_ == kLast - 1) {
                line.place[0].y.put(y - 28.0f);
                ++line_;
                wait_ = 48;
                continue;
            }
            if (line_ == kLast) line.place[0].y.put(y + 28.0f);
            state = 1;
            continue;
        }
        if (line_ >= kLast) {
            state = 2;
            wait_ = 300;
            continue;
        }
        if (line_ == 0) {
            SoundChannel::Request request;
            request.id = kVoice;
            engine_.sound->voice(0).play(request);
        }
        const size_t at = static_cast<size_t>(line_);
        if (kStays[at] != 0) {
            lines[at]->fadeOut(60);
            lines[at]->alpha.delay = real(framesOf(kStays[at]));
        }
        wait_ = framesOf(kPauses[at]);
        ++line_;
        state = 0;
    }
    while (stillMoves(list_)) Fiber::yield();
    goOn();
}

void LitbusChapterEnd::prepareDraw() {
    Image& scene = engine_.screen().picture(0, 0);
    if (slides(scene) && cut()) scene.move[0].elapsed += real(frameStep() * 4);
}

void LitbusChapterEnd::afterFibers() { languageKeyFocused(); }

void LitbusChapterEnd::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

// ---- ED05 -----------------------------------------------------------------------------------------------------------------

namespace {

constexpr int kLastSong = 100068, kLastSound = 200018;
constexpr int kLastFirst = 25091;  // its pictures, one behind the other
constexpr int kPicMeadow = kLastFirst, kPicSky = kLastFirst + 1, kPicEnd = kLastFirst + 2, kPicEndOver = kLastFirst + 3, kPicFrame = kLastFirst + 4,
              kPicShows = kLastFirst + 5, kPicStill = kLastFirst + 12, kPicBehind = kLastFirst + 13, kPicSheet = kLastFirst + 14,
              kPicSwing = kLastFirst + 16, kPicLeaf = kLastFirst + 19, kPicCredits = kLastFirst + 20, kPicWords = 25135, kPicOtherWords = 25153;
constexpr int kLastPictures = 80;
constexpr int kLeafSize = 24;

struct Span {
    int from, to;
};
// The song's words and the credits in ms: 0x567510 computes them from the bars.
constexpr std::array<Span, 18> kWordTimes{{{21787, 32015}, {32015, 42243}, {42243, 52471}, {52471, 61421}, {61421, 66535}, {66535, 71649},
                                           {71649, 81877}, {81877, 92105}, {92105, 102333}, {103611, 108725}, {108725, 116396}, {116396, 121510},
                                           {121510, 131738}, {150916, 156030}, {156030, 161144}, {161144, 171372}, {171372, 181600}, {181600, 191828}}};
constexpr std::array<Span, 12> kCreditTimes{{{21787, 32015}, {32015, 42243}, {42243, 52471}, {52471, 62699}, {103611, 115756}, {115756, 126902},
                                             {126902, 138048}, {138048, 149194}, {196106, 202777}, {202777, 209448}, {209448, 216119}, {216119, 999999999}}};
// Which way each picture slides: across 0x7a27b0, down 0x7a2790.
constexpr std::array<int, 7> kAcross{-1, 0, 1, -1, 1, 0, 0}, kDown{0, -1, 0, 0, 0, 1, -1};
constexpr std::array<int, 4> kCutTimes{0, 4000, 9000, 14000};  // 0x7a2770

struct Swing {
    int picture, x, y;
    float part;      // when it comes, of the way to the next state
    float aside;     // and how far it goes to the side meanwhile
    bool other;      // turns the other way
};
constexpr std::array<Swing, 3> kSwings{{{kPicSwing + 1, 360, 362, 0.0f, 0.0f, false}, {kPicSwing, 120, 265, 0.25f, 60.0f, true}, {kPicSwing + 2, 400, 208, 0.5f, -60.0f, false}}};

}  // namespace

LitbusLastRoll::LitbusLastRoll(Engine& engine) : LitbusRoll(engine), list_(engine), over_(engine), random_(seedNow()) {
    leafAlpha_.skips = white_.skips = true;
    stepsItself(leafAlpha_), stepsItself(white_);
    for (Leaf& leaf : leaves_) stepsItself(leaf.alpha), leaf.alpha.skips = true;  // 0x56a4dd
}

int LitbusLastRoll::beat(int number) { return kFirstBeat + number * kBeat - (number > 18 ? kBeat / 2 : 0); }

void LitbusLastRoll::listFiles(FileList& list) {
    for (int i = 0; i < kLastPictures; ++i) list.add(FileKind::Images, kLastFirst + i);
    list.add(FileKind::Music, kLastSong);
    list.add(FileKind::Effects, kLastSound);
}

void LitbusLastRoll::startFromScript(ScriptVm&) {
    if (!startedWithParents()) start();
    hold();
}

void LitbusLastRoll::onStart() {
    LitbusRoll::onStart();
    plays_ = false;
}

void LitbusLastRoll::begin(Leaf& leaf) {
    leaf.speed = real(height) * 1000.0f / 600.0f * 60.0f / 3000.0f / 3.0f;
    leaf.size = real(random_.next() % 501 + 500) / 1000.0f;
    goFrom(leaf, static_cast<int>(random_.next() % 70) + 190);
    leaf.x = real(random_.next() % static_cast<uint32_t>(width + 1));
    leaf.y = real(random_.next() % static_cast<uint32_t>(height + 1));
    leaf.falls = true;
    leaf.since = milliseconds();
    leaf.alpha.put(255);
    leaf.alpha.rise(60);
}

void LitbusLastRoll::goFrom(Leaf& leaf, int degrees) {
    const float speed = leaf.speed * leaf.size;
    leaf.angle = real(degrees) * kPi / 180.0f;  // 0x56a741
    leaf.byX = cosineOf(leaf.angle) * speed;
    leaf.byY = -(sineOf(leaf.angle) * speed);
}

void LitbusLastRoll::draw(Leaf& leaf, int alpha) {
    if (!leaf.falls) return;
    const int64_t now = milliseconds();
    if (now < leaf.since) return;
    const float size = leaf.size * real(kLeafSize) * 0.8f;
    const float sway = static_cast<float>(std::sin(static_cast<double>(real(static_cast<int>(now - leaf.since) * 2) * kPi / 10000.0f))) * 24.0f * leaf.size;
    const float across = leaf.angle + kPi / 2;
    leafSheet_->setSource(0.0f, 0.0f, kLeafSize, kLeafSize);  // the exe never shows another of its cells
    leafSheet_->width = leafSheet_->height = size;
    leafSheet_->setPlace(cosineOf(across) * sway + leaf.x - size * 0.5f, sineOf(across) * sway + leaf.y - size * 0.5f);
    leafSheet_->drawPlain(std::min(valueOf(leaf.alpha) * alpha / 255, 255));
    leaf.x += leaf.byX;
    leaf.y += leaf.byY;
    if (leaf.byY <= 0.0f ? 0.0f <= leaf.y - size * 0.5f : leaf.y + size * 0.5f < real(height)) return;
    // A new one, from above or from the right.
    const int from = static_cast<int>(random_.next() % static_cast<uint32_t>(width + height + 1));
    if (from < width) {
        leaf.x = real(from), leaf.y = 0.0f;
        goFrom(leaf, 260 - static_cast<int>(random_.next() % 35));
    } else {
        leaf.x = real(width), leaf.y = real(from - width);
        goFrom(leaf, 200 + static_cast<int>(random_.next() % 25));
    }
    leaf.since = now;
    leaf.size = real(random_.next() % 501 + 500) / 1000.0f;
}

void LitbusLastRoll::changePicture() {
    Image*& shows = shows_[0];
    if (shows->stateNow() == -1) return;
    before_->refer(*shows);
    before_->copyMotion(*shows);
    before_->visible = true;
    before_->fadeOut(kFade);
    std::swap(shows_[0], shows_[1]);
    if (shows_[1]->visible) shows_[1]->hide();  // 0x568550: the one that has just been shown
}

void LitbusLastRoll::slideUp(Image& image, int fromMs, int toMs) {
    image.setPlace(0, height - image.canvasHeight());
    slideY(image, 0, framesOf(toMs - fromMs));
}

void LitbusLastRoll::swingIn(size_t number, double since) {
    const Swing& swing = kSwings[number];
    Image& image = *swings_[number];
    if (!image.visible) {
        take(image, swing.picture);
        showAs(image, 0, 0, 0);
        image.setCentre(149.0f, 198.0f);
        image.setPlace(swing.x, 966);
        slideY(image, swing.y, 180);
        image.move[0].kind = 2;
    }
    if (since >= 3000.0) return;
    const float part = std::fabs(static_cast<float>(std::sin(since * std::numbers::pi / 6000.0)));
    if (swing.aside != 0.0f) image.place[2].x.put(part * swing.aside);
    image.turn[2].set(swing.other ? 45.0f - part * 45.0f : part * 45.0f - 45.0f, 0.0f, 0.0f, 0);
}

void LitbusLastRoll::drift() {
    for (Image* image : swings_)
        if (isThere(*image) && !slides(*image)) image->place[0].y.put(image->place[0].y.value() + 0.35f);
}

void LitbusLastRoll::cutOut(int number) {
    struct Cut {
        size_t sheet;
        std::array<int, 4> source;
        int right, bottom;    // where it begins: at the left and top edge, or as far right and down as it reaches (1)
        int toRight, toBottom, frames;
    };
    constexpr std::array<Cut, 4> kCuts{{{0, {1482, 0, 1333, 925}, 0, 1, 1, 0, 300},
                                        {0, {533, 0, 1552, 1090}, 0, 0, 1, 1, 450},  // 0x569242: across, too
                                        {1, {1240, 66, 1546, 906}, 1, 1, 0, 0, 400},
                                        {1, {466, 317, 1546, 906}, 1, 1, 0, 0, 500}}};
    if (number > 0) cuts_[static_cast<size_t>(number - 1)]->fadeOut(30);
    const Cut& cut = kCuts[static_cast<size_t>(number)];
    ImageRef& image = *cuts_[static_cast<size_t>(number)];
    image.refer(*sheets_[cut.sheet]);
    image.setSource(real(cut.source[0]), real(cut.source[1]), real(cut.source[2]), real(cut.source[3]));
    showAs(image, 0, 0, 0);
    const int right = width - static_cast<int>(image.width), bottom = height - static_cast<int>(image.height);
    image.setPlace(cut.right * right, cut.bottom * bottom);
    image.moveSlotTo(0, real(cut.toRight * right), real(cut.toBottom * bottom), cut.frames, 0);
}

// 0x5681da: the next stage is looked at at once, in the same frame.
bool LitbusLastRoll::stage() {
    constexpr int kShrinksAt = 17722;
    const int meadow = beat(0), pictures = beat(8), sky = beat(16), swings = beat(22), cuts = beat(26), ending = beat(34), over = beat(38);
    Image*& shows = shows_[0];
    switch (state_) {
        case 0:
            if (at_ < meadow - 1000) return false;
            engine_.messageWin().end();
            white_.fall(kFade);
            take(*shows, kPicMeadow);
            showAs(*shows, 0, 0, 0);
            slideUp(*shows, meadow - 1000, pictures);
            for (Leaf& leaf : leaves_) begin(leaf);
            leafAlpha_.put(255);
            break;
        case 1:
            if (at_ < pictures) return false;
            leafAlpha_.fall(kFade);
            break;
        case 2:
            count_ = 0;
            take(*front_, kPicFrame);
            front_->setPlace(0, 0);
            showAs(*front_, kFade, 0, 0);
            break;
        case 3: {
            if (at_ < pictures + count_ * kBeat) return false;
            const auto number = static_cast<size_t>(count_);
            if (number >= kAcross.size()) break;
            changePicture();
            Image& image = *shows;
            take(image, kPicShows + count_);
            image.setPlace(0, 0);
            showAs(image, 0, 0, 0);
            const int right = width - image.canvasWidth(), bottom = height - image.canvasHeight();
            if (kAcross[number] < 0) image.setPlace(right, 0), slideX(image, 0, 366);
            if (kAcross[number] > 0) slideX(image, right, 366);
            if (kDown[number] < 0) image.setPlace(0, bottom), slideY(image, 0, 486);
            if (kDown[number] > 0) slideY(image, bottom, 486);
            ++count_;
            return false;
        }
        case 4:
            if (at_ < sky - 3000) return false;
            if (front_->visible && !front_->fadesOut()) front_->fadeOut(kFade);
            changePicture();
            leafAlpha_.rise(kFade);
            take(*shows, kPicSky);
            showAs(*shows, 0, 0, 0);
            slideUp(*shows, sky - 1000, swings);
            break;
        case 5:
            if (at_ < swings - 1000) return false;
            before_->refer(*shows);
            before_->copyMotion(*shows);
            showAs(*before_, 0, 0, 0);
            before_->fadeOut(kFade);
            if (shows->visible) shows->hide();
            showAs(*still_, 0, 0, 0);
            still_->setPlace(0, 0);
            leafAlpha_.fall(kFade);
            count_ = 0;
            break;
        case 6:
            for (size_t i = 0; i < kSwings.size(); ++i) {
                const double since = at_ - (swings + static_cast<int>(real(cuts - swings) * kSwings[i].part));
                if (since >= 0.0) swingIn(i, since);
            }
            drift();
            if (at_ < cuts - 1000) return false;
            white_.rise(kFade);
            break;
        case 7:
            drift();
            if (at_ < cuts) return false;
            white_.fall(kFade);
            shows->hide();
            still_->hide();
            for (Image* image : swings_) image->hide();
            count_ = 0;
            take(*front_, kPicBehind);
            front_->setPlace(0, 0);
            showAs(*front_, 0, 0, 0);
            break;
        case 8:
            if (at_ < cuts - 1278 + kCutTimes[static_cast<size_t>(count_)]) return false;
            cutOut(count_);
            if (++count_ < static_cast<int>(kCutTimes.size())) return false;
            break;
        case 9:
            if (at_ < cuts + kShrinksAt) return false;
            if (cuts_[3]->visible && !cuts_[3]->fadesOut()) cuts_[3]->fadeOut(kFade);
            shrinks_->refer(*sheets_[1]);
            shrinks_->setPlace(-576, -326);
            shrunk_ = 1.0f;
            break;
        case 10: {
            const int since = cuts + kShrinksAt, length = ending - since - 4278;
            shrunk_ = real(static_cast<int>(length - (at_ - since))) / real(length);
            if (at_ < since + length) return false;
            if (!changes(white_)) white_.rise(360);
            break;
        }
        case 11:
            if (changes(white_)) return false;
            shrinks_->drop();
            front_->hide();
            white_.fall(0);
            break;
        case 12: {
            if (at_ < ending) return false;
            Image& last = *shows_[1];
            const int frames = framesOf(over - ending);
            take(*shows, kPicEnd);
            showAs(*shows, 180, 0, 0);
            shows->setPlace(0, height - last.canvasHeight());  // (the exe takes the other one's height, of the picture before)
            slideY(*shows, 0, frames);
            take(last, kPicEndOver);
            // 0x569864: there at once with nothing of it to be seen, and then its value rises.
            showAs(last, 0, 0, 0);
            last.alpha.put(0);
            last.alpha.delay = real(frames - 300);
            last.alpha.glide(255, 600);
            last.setPlace(0, height - shows->canvasHeight());
            slideY(last, 0, frames);
            leafAlpha_.rise(180);
            break;
        }
        case 13:
            if (changes(leafAlpha_)) return false;
            leafAlpha_.fall(180);
            leafAlpha_.delay = 420.0f;
            break;
        case 14:
            if (at_ < 223004.0) return false;
            stopMusic(0);
            engine_.sound->effect(0).play({.id = kLastSound, .mode = 2});  // 0x5699f4: 0xa66dd0
            break;
        case 15:
            if (at_ < 228004.0) return false;
            white_.rise(kFadeAtEnd);
            if (title_->visible && !title_->fadesOut()) title_->fadeOut(kFadeAtEnd);
            break;
        default: return false;
    }
    ++state_;
    return true;
}

void LitbusLastRoll::main() {
    silence();
    for (Image*& image : shows_) image = &list_.add();
    still_ = &open(list_, kPicStill);
    for (Image*& image : swings_) image = &list_.add();
    before_ = &list_.addRef();
    for (size_t i = 0; i < sheets_.size(); ++i) sheets_[i] = &open(list_, kPicSheet + static_cast<int>(i));
    shrinks_ = &list_.addRef();
    for (auto image = cuts_.rbegin(); image != cuts_.rend(); ++image) *image = &list_.addRef();  // 0x567d9c: the first of them on top
    front_ = &list_.add();
    for (Image*& image : lines_) image = &over_.add();
    title_ = &over_.add();
    leafSheet_ = &open(list_, kPicLeaf);
    state_ = count_ = line_ = credit_ = 0;
    lineShown_ = creditShown_ = false;
    at_ = 0.0;
    white_.put(0);
    shown_ = true;
    LitbusRoll::begin(kLastSong);
    white_.put(255);
    white_.rise(kBeginning);
    const double startedAt = engine_.clock->now();
    plays_ = true;
    while (goesOn()) {
        const SoundChannel& music = engine_.sound->music();
        at_ = music.busy() && withSong_ ? std::max(music.position(), 0.0) : engine_.clock->now() - startedAt;
        while (stage()) {}
        if (state_ > 15 && !changes(white_)) break;
    }
    pointerBack();
    engine_.sound->effect(0).stop(kFade);  // 0x569b1e: 0xa66dd0
    while (engine_.sound->music().busy()) Fiber::yield();
    while (!hurried() && changes(cover_)) Fiber::yield();
    engine_.messageWin().end();
    engine_.messageWin().start();
    plays_ = false;
    goOn();
    giveBack();
}

void LitbusLastRoll::words() {
    const auto line = static_cast<size_t>(line_);
    if (line < kWordTimes.size()) {
        // Both are there, or neither: not in the task's own fiber, so there is no waiting.
        if (!lineShown_ && at_ >= kWordTimes[line].from - 1000 && lines_[0]->open(kPicWords + line_) &&
            (!english() || lines_[1]->open(kPicOtherWords + line_))) {
            for (size_t i = 0; i < (english() ? 2u : 1u); ++i) {
                lines_[i]->setPlace((width - 768) / 2, height - (english() && i == 0 ? 70 : 40));
                showAs(*lines_[i], 30, 0, 0);
            }
            lineShown_ = true;
        }
        if (lineShown_ && at_ >= kWordTimes[line].to - 1500) {
            if (lines_[0]->visible && !lines_[0]->fadesOut()) lines_[0]->fadeOut(30);
            if (english()) lines_[1]->fadeOut(30);
            ++line_;
            lineShown_ = false;
        }
    }
    const auto credit = static_cast<size_t>(credit_);
    if (credit < kCreditTimes.size()) {
        if (!creditShown_ && at_ >= kCreditTimes[credit].from - 1000 && title_->open(kPicCredits + 2 * credit_)) {
            showAs(*title_, 30, 0, 0);
            creditShown_ = true;
        }
        if (creditShown_ && at_ >= kCreditTimes[credit].to - 1500) {
            if (title_->visible && !title_->fadesOut()) title_->fadeOut(30);
            ++credit_;
            creditShown_ = false;
        }
    }
}

void LitbusLastRoll::beforeFibers() { takeKeys(); }

void LitbusLastRoll::afterFibers() {
    if (plays_) words();
}

void LitbusLastRoll::draw(DrawStep drawStep) {
    switch (drawStep) {
        case DrawStep::Scene: plate(kWhite, 255); break;
        case DrawStep::SceneOver: {
            if (!shown_) return;
            if (shrinks_->stateNow() != -1) {
                // From twice the screen and more down to the screen itself.
                const float w = real(width), h = real(height);
                const auto between = [this](float from, float to) { return (from - to) * shrunk_ + to; };
                const float left = between(-576.0f, 0.0f), top = between(-326.0f, 0.0f), right = between(1536.0f, w), bottom = between(871.0f, h);
                shrinks_->drawCorners(255, {left, top, 0.0f, right, top, 0.0f, left, bottom, 0.0f, right, bottom, 0.0f}, false);
            }
            list_.draw();
            if (const int alpha = valueOf(leafAlpha_); stateOf(leafAlpha_) != Fader<int>::Off)
                for (Leaf& leaf : leaves_) draw(leaf, alpha);
            break;
        }
        case DrawStep::Popup:
            if (const int alpha = valueOf(white_); alpha != 0) plate(kWhite, std::min(alpha, 255));
            if (shown_) over_.draw();
            if (const int alpha = valueOf(cover_); alpha != 0) plate(kWhite, std::min(alpha, 255));
            break;
        default: break;
    }
}

}  // namespace nyan::luca
