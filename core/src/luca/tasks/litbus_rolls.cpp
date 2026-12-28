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
    slept_ = false;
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
        for (bool first = true;; first = false) {
            if (!first) Fiber::yield();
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

bool LitbusRoll::goesOn(bool& first) {
    if (covered()) return false;
    if (!first) Fiber::yield();
    first = false;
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

void LitbusRoll::closing(ImageList& list, const Fader<int>* also) {
    Input& input = *engine_.input;
    if (!cursorGoes_) input.setCursor(0);
    const SoundChannel& music = engine_.sound->music();
    const auto runs = [&](const Fader<int>& fader) {
        return fader.state == Fader<int>::Rising || fader.state == Fader<int>::Falling || (fader.state == Fader<int>::Holding && fader.length != 0);
    };
    while (music.busy() || runs(cover_) || (also && runs(*also)) || stillMoves(list)) {
        Fiber::yield();
        valueOf(cover_);  // its time goes on although nothing draws it
    }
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

void LitbusRoll::afterFibers() {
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
    for (bool first = true; goesOn(first);) {
        endWithSong();
        if (offset_ + now_ >= real(length_)) {
            for (Image* page : pages_) fadeAfter(*page, kWaitAtEnd, kFadeAtEnd);
            stopMusic(kFadeAtEnd);
            break;
        }
        tick(0.0);
    }
    closing(list_, nullptr);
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
    for (bool first = true; goesOn(first);) {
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
            slot.image->setSource(0, real(std::max(now.y - 1, 0)), pageWidth, now.height - 1);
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
    closing(list_, nullptr);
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
    white_.skips = true;
}

void LitbusSceneRoll::onStart() {
    LitbusRoll::onStart();
    scene_ = 0;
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
    for (bool first = true; goesOn(first);) {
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
    closing(under_, &white_);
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
            image.smooth = true;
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
    const int side = scene_ < static_cast<int>(kSides.size()) ? kSides[static_cast<size_t>(scene_)] : -1;
    Way way = side >= 0 ? kWays[static_cast<size_t>(side)] : Way{0, 0};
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
constexpr int kSky = 149, kFirstLine = 25882, kSentences = 9;
}  // namespace

LitbusChapterEnd::LitbusChapterEnd(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusChapterEnd::listFiles(FileList& list) {
    list.add(FileKind::Images, kSky);
    for (int i = 0; i < kSentences; ++i) list.add(FileKind::Images, kFirstLine + 2 * i);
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

void LitbusChapterEnd::pass(int frames) {
    for (int gone = 0; gone < frames;) {
        Fiber::yield();
        gone += frameStep();
        if (cut()) gone += frameStep() * 4;
    }
}

void LitbusChapterEnd::main() {
    constexpr int kLast = kSentences - 1;
    constexpr int kVoice = 32379;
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
    pass(120);
    engine_.messageWin().close(60, false);
    pass(180);

    for (bool goes = false;;) {  // +0x9fc: the line that stands goes, or the next one comes
        Fiber::yield();
        const bool hurries = cut();
        if (hurries)
            for (Image* line : lines) hurryOn(*line);
        if (stillMoves(list_)) continue;
        if (wait_ != 0) {
            --wait_;
            if (hurries) wait_ = std::max(wait_ - 4, 0);
            continue;
        }
        if (!goes) {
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
            goes = true;
            continue;
        }
        if (line_ >= kLast) break;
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
        goes = false;
    }
    wait_ = 300;
    while (wait_ > 0) {
        Fiber::yield();
        wait_ -= cut() ? 5 : 1;
    }
    fadeOutAll(list_, 60);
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

}  // namespace nyan::luca
