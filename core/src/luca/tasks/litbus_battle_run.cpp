// The battle page of Little Busters!, frame by frame: what the last command has begun goes on until the script may. Addresses are
// LITBUS_WIN32.exe's.

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/litbus_battle.hpp"
#include "nyan/luca/tasks/litbus_battle_pages.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kVarPerson = 0x1818, kVarDrumCount = 0x186e, kVarThing = 0x1fe2, kVarDrumThings = 0x566a;
constexpr int kPlacesPerDrum = 30, kThingPictures = 0x7648, kBlackPicture = 65001;
constexpr int kDrumSound = 0x314fb, kDrumStopSound = 0x314fc;
constexpr int kRestsFor = 0x28;      // 0x572529: how long a finger has to rest for the auto mode
constexpr int kFirstShout = 0x30d5a, kLastShout = 0x312b2;  // effects that 111 waits for

constexpr uint32_t kPersonNames = 0x769770, kItemNames = 0x7697f0;
constexpr uint32_t kScriptOfThing = 0x7a2ae0;
constexpr uint64_t kGiveUp = 0x7a2afc, kGiveUpEnglish = 0x7a2aec;

// What is said of a thing: the forms, each with the person's name and the thing's. In 0x5733d5.
struct Form {
    uint32_t japanese, english;
};
constexpr Form kGroup{0x7a29a4, 0x7a2a48}, kOne{0x7a29c4, 0x7a2a68}, kThree{0x7a29e4, 0x7a2a68}, kHe{0x7a2a28, 0x7a2ac0}, kShe{0x7a2a08, 0x7a2a9c};

Form formOf(int thing, int person) {
    if (thing >= 0x62 && thing <= 0x6d) return kGroup;
    if (thing == 0x6e) return kOne;
    if (thing >= 0x73 && thing <= 0x75) return kThree;
    // The bytes at 0x574d70 and 0x574d88.
    static constexpr std::array<bool, 15> second{false, false, false, false, false, false, true, true, true, true, true, false, false, true, true};
    return person >= 0 && person < 15 && !second[static_cast<size_t>(person)] ? kHe : kShe;
}

std::u16string filled(std::u16string form, const std::u16string& first, const std::u16string& second) {
    size_t from = 0;
    for (const std::u16string* const word : {&first, &second}) {
        const size_t at = form.find(u"%s", from);
        if (at == std::u16string::npos) break;
        form.replace(at, 2, *word);
        from = at + word->size();
    }
    return form;
}

}  // namespace

// 0x573c91: the keys 0x4000 and, above, 0x40000 are asked for themselves, whatever the settings gave them.
bool LitbusBattle::nextPressed() const { return engine_.input->keys.isPressed(bits(Key::Cancel, Key::X)) || goOnPressed(); }

bool LitbusBattle::nextPressedWithWhole() const { return goOnPressed() || engine_.input->keys.isPressed(Action::NextWholeMessage); }

void LitbusBattle::hideMark() {
    if (mark_->visible) mark_->leavesAtEnd ? mark_->drop() : mark_->hide();  // 0x458710: its picture stays
}

void LitbusBattle::hideDescriptions() {
    for (ImageRef* const box : descriptionBoxes_)
        if (isThere(*box)) box->fadeOut(30);
}

void LitbusBattle::idle() {
    goOn();
    state_ = kIdle;
}

// ---- what runs beside the page

// The scripts of the two things: each in a context of its own, as long as they don't wait.
void LitbusBattle::runPrivateScripts() {
    for (const std::unique_ptr<Context>& context : private_) {
        if (!context || !context->started) continue;
        context->running = true;
        while (context->running && context->notAtEnd && context->started) {
            context->fetch();
            context->run();
        }
    }
}

void LitbusBattle::autoModeKeys() {
    RunMarks& marks = script().marks;
    Keys& keys = engine_.input->keys;
    Pointers& pointers = engine_.input->pointers;
    const Pointer& finger = pointers[0];
    const bool rests = marks.swipe == 0 && !finger.used && areas_.under(pointers) == 1 && !(finger.stillFor < kRestsFor) && !finger.usedLongPress &&
                       !(engine_.input->device == Device::Mouse && engine_.options->gestures == 0);
    if (!rests && !keys.isPressedAlone(Action::AutoMode)) return;
    if (marks.autoMode == 0) engine_.messageWin().autoSince = engine_.clock->counter();
    marks.autoMode = marks.autoMode == 0 ? 1 : 0;
    pointers.use(0);
}

void LitbusBattle::moveThird(Image& image, float x, float y) {
    image.place[2].x.put(x);
    image.place[2].y.put(y);
}

void LitbusBattle::whiten(Image& image, int white) {
    image.params.color2 = white == 0 ? 0 : static_cast<uint32_t>(std::min(white, 255)) << 24 | 0xffffff;
}

void LitbusBattle::shake() {
    // True: the last one was the end.
    const auto shakes = [&](Shaking& it, int least, auto&& what) {
        if (!it.steps) return false;
        if (it.at >= it.steps->size()) {
            it.steps = nullptr;
            return false;
        }
        const BattleShake& now = (*it.steps)[it.at];
        what(static_cast<float>(engine_.width * now.x) / 800.0f, static_cast<float>(engine_.height * now.y) / 600.0f, now.white);
        if (milliseconds() - it.since <= least) return false;
        ++it.at;
        it.since = milliseconds();
        if (it.at < it.steps->size()) return false;
        it.steps = nullptr;
        return true;
    };
    shakes(victimShakes_, 16, [&](float x, float y, int white) {
        moveThird(*victim_, x, y);
        whiten(*victim_, white);
    });
    shakes(groundShakes_, 16, [&](float x, float y, int white) {
        for (Image* const image : {groundFrame_, ground_, attacker_}) moveThird(*image, x, y);
        whiten(*groundFrame_, white);
        whiten(*ground_, white);
    });
    if (shakes(thingShakes_, 45, [&](float x, float y, int white) {
            moveThird(*things_[1], x, y);
            whiten(*things_[1], white);
        }))
        goOn();
}

// 0x572c44: frames until it goes on by itself; the voice is heard to its end.
void LitbusBattle::countDownAuto() {
    const int reading = engine_.logVoice().readingTime();
    if (script().marks.autoMode == 0 || reading == 0) {
        autoLeft_ = 0;
        return;
    }
    if (autoLeft_ == 0) {
        autoLeft_ = reading;
    } else {
        --autoLeft_;
        if (engine_.sound->voice(0).busy() && autoLeft_ < 12) autoLeft_ = 12;
    }
    autoLeft_ = std::max(autoLeft_, 1);
}

bool LitbusBattle::onContinue() {
    RunMarks& marks = script().marks;
    Keys& keys = engine_.input->keys;
    runPrivateScripts();
    autoModeKeys();
    if (state_ >= 0 && (state_ < kDrumsRun || state_ > kDrumsDone)) {
        engine_.messageWin().runsDuring[1] = true;
        if (keys.isPressed(Action::NextWholeMessage)) script().setRunMode(RunMarks::kNextWhole);
    }
    followSkipping(scene_);
    followSkipping(front_);
    shake();
    // This frame's step of a drum, and of what is written.
    const double units = engine_.clock->units();
    switch (state_) {
        case kIdle:
            reveal_.step(units);
            if (hurried()) {
                if (slides(*victim_)) victim_->finishMove();
                if (victim_->fades()) showAs(*victim_, 0, 0, 0);
                reveal_.finish(true);
            }
            break;
        case kLeaves:
            if (changes(black_) && !hurried()) break;
            engine_.screen().showPicture(kBlackPicture, 1);
            shows_ = false;
            return false;
        case kLettersMove:
            reveal_.step(units);
            if (letterStep_ != 1 && letterStep_ != 3 && letterStep_ != 4) idle();
            break;
        case kDrumsRun: drumsRun(); break;
        case kDrumsStop: drumsStop(); break;
        case kDrumsDone: drumsDone(); break;
        case kScrollFirst: case kFirstLines: case kScrollMore: case kFullLine: case kScrollLast: linesScroll(); break;
        case kWaits: case kWaits + 1: waitDone(); break;
        case kAsksToGiveUp: case kAsksToGiveUp + 1: givenUp(); break;
        case kPicturesMove:
            if (!stillMoves(*victim_)) idle();
            break;
        case kCounts: countOne(); break;
        case kGauge: gaugeOne(); break;
        case kVictory: {
            const int64_t since = clock() - victorySince_;
            const float x = since < 40 ? std::fabs(static_cast<float>(std::sin(static_cast<double>(static_cast<float>(since) * 3.14159274f / 80.0f)))) * 800.0f - 800.0f : 0.0f;
            victoryWord_->place[2].x.put(x);
            if (!victoryRuns()) idle();
            break;
        }
        default: break;
    }
    (void)marks;
    return true;
}

// ---- 10 to 12: the drums

// 0x572d23, 0x572ff6: what the mark says already stays.
void LitbusBattle::nextWholeMode() {
    if (engine_.input->keys.isPressed(Action::NextWholeMessage)) script().setRunMode(RunMarks::kNextWhole);
}

void LitbusBattle::drumsRun() {
    nextWholeMode();
    const int step = hurried() ? frameStep() * 4 : frameStep();
    drumsTurn_ = true;
    reveal_.step(engine_.clock->units());
    for (int side = 0; side < 2; ++side) {
        const size_t s = static_cast<size_t>(side);
        const int count = variable(kVarDrumCount + side);
        if (count == 0) continue;
        const int before = battle_drum::thingAt(drumPlace_[s]);
        drumPlace_[s] = battle_drum::moved(drumPlace_[s], drumSpeed_[s], step, count);
        if (battle_drum::thingAt(drumPlace_[s]) != before && side == 0) playSound(kDrumSound);
    }
    drumsLeft_ -= step;
    if (drumsLeft_ > 0 && !engine_.input->keys.isPressed(Action::GoOn) && !engine_.input->pointers.pressed(0)) return;
    const float way = battle_drum::wayToStop(static_cast<float>(step));
    for (size_t s = 0; s < 2; ++s) drumWaits_[s] = battle_drum::sixteenths(drumPlace_[s], way) * 3 / 2 + (s == 0 ? 0 : 60);
    drumStopped_ = {};
    ++state_;
}

void LitbusBattle::drumsStop() {
    engine_.messageWin().runsDuring[1] = true;
    nextWholeMode();
    const int step = hurried() ? frameStep() * 4 : frameStep();  // 0x57301e: of the waits and the braking as well
    reveal_.step(engine_.clock->units());
    for (size_t s = 0; s < 2; ++s) {
        if (drumSpeed_[s] == 0.0f || variable(kVarDrumCount + static_cast<int>(s)) == 0) {
            drumSpeed_[s] = 0.0f;
            continue;
        }
        drumWaits_[s] -= step;
        if (drumWaits_[s] < 0) drumSpeed_[s] = battle_drum::slower(drumSpeed_[s], step);
    }
    for (int side = 0; side < 2; ++side) {
        const size_t s = static_cast<size_t>(side);
        const int count = variable(kVarDrumCount + side);
        if (count == 0) continue;
        const int before = battle_drum::thingAt(drumPlace_[s]);
        drumPlace_[s] = battle_drum::moved(drumPlace_[s], drumSpeed_[s], step, count);
        if (battle_drum::thingAt(drumPlace_[s]) != before && (side == 0 || drumSpeed_[0] == 0.0f)) playSound(kDrumSound);
        if (battle_drum::stops(drumSpeed_[s], drumPlace_[s], step) && !drumStopped_[s]) thingChosen(side, step);
    }
    if (drumSpeed_[0] != 0.0f || drumSpeed_[1] != 0.0f) return;
    for (int side = 0; side < 2; ++side) {
        const size_t s = static_cast<size_t>(side);
        if (variable(kVarDrumCount + side) <= 0) continue;
        const int thing = variable(kVarThing + side);
        take(*things_[s], kThingPictures + thing);
        showThing(side, true);
        for (int l = 0; l < 2; ++l) {
            Text& text = nameText(side, l);
            text.clear();
            text.baseSize = l == 1 && variable(kVarThing + side) == 0x43 ? 16 : 20;
            text.setText(wideAt(kItemNames, variable(kVarThing + side) * 2 + l), 0);
            placeName(side, l);
        }
    }
    ++state_;
    script().startReadingAheadIn(script().context(), false);  // 0x4c1510(0): the main script's again
    drumsTurn_ = false;
    drumsLeft_ = -3000;
    showAs(*mark_, 0, 0, 0);
    mark_->setCells(32, 32, 0, 7, 40);
}

// A drum stands: what it stands at goes into the script's variable, is told, and has a script of its own.
void LitbusBattle::thingChosen(int side, int step) {
    const size_t s = static_cast<size_t>(side);
    drumSpeed_[s] = 0.0f;
    drumPlace_[s] = battle_drum::edge(drumPlace_[s]);
    const int thing = variable(kVarDrumThings + kPlacesPerDrum * side + battle_drum::thingAt(drumPlace_[s]));
    setVariable(kVarThing + side, thing);
    const int person = variable(kVarPerson + side);
    const Form form = formOf(thing, person);
    const size_t now = english() ? 1 : 0;
    const int before = says_[now].lineCount;
    int first = before;
    for (int l = 0; l < 2; ++l) {
        Text& text = says_[static_cast<size_t>(l)];
        const int lines = text.setText(filled(wide(l == 0 ? form.japanese : form.english), wideAt(kPersonNames, person * 2 + l), wideAt(kItemNames, thing * 2 + l)), 0);
        if (lines > 3 || (lines == 3 && text.lineWidth(2) >= text.width - 0x20)) {
            text.dropFirstLine();
            --first;
        }
        if (static_cast<size_t>(l) != now || hurried()) continue;
        reveal_.finish(true);
        hideLines(text, first, lines);
    }
    if (!hurried()) {
        const int count = before - first + 1;
        reveal_.start(says_[now], first, count, count, speed());
    }
    private_[s] = std::make_unique<Context>(script().context());
    Context& own = *private_[s];
    own.started = false;
    own.load(engine_.exe->string(kScriptOfThing));
    own.variables.callDepth = 0;
    own.write(0x4e2b, side);
    own.write(0x4e2c, person);
    // Its files are asked for before those of the main script (0x4c1640, 0x4c16d0).
    script().startReadingAheadIn(own, false);
    script().readAheadSome();
    if (thing >= 0 && thing <= 0x7f) {
        for (int l = 0; l < 2; ++l) {
            Text& text = descriptionText(side, l);
            text.clear();
            const std::u16string words = description(side, l);
            if (words.empty()) continue;
            showAs(*descriptionBoxes_[s], 20, 0, 0);
            text.setText(words, -1);
        }
    }
    // (Always the right one's, and into the left one's wait: 0x573878.)
    drumWaits_[0] = battle_drum::sixteenths(drumPlace_[1], battle_drum::wayToStop(static_cast<float>(step)));
    playSound(kDrumStopSound);
    drumStopped_[s] = true;
}

void LitbusBattle::drumsDone() {
    engine_.messageWin().runsDuring[1] = true;
    reveal_.step(engine_.clock->units());
    script().setRunMode(RunMarks::kNone);
    countDownAuto();
    if (!hurried()) {
        if (nextPressed()) {
            if (!playerGoesOn()) return;
        } else {
            if (autoLeft_ != 1 || engine_.sound->voice(0).busy()) return;
            if (reveal_.finish(true)) return;
        }
    }
    hideDescriptions();
    hideMark();
    idle();
}

// 0x573d09, 0x574751: false: the auto mode ends, and nothing else.
bool LitbusBattle::playerGoesOn() {
    if (engine_.input->keys.isPressed(Action::GoOn)) engine_.input->hideCursor();
    RunMarks& marks = script().marks;
    if (marks.autoMode == 1) {
        marks.autoMode = 0;
        return false;
    }
    if (engine_.input->keys.isPressed(bits(Key::Cancel, Key::X))) script().setRunMode(RunMarks::kNextWhole);
    return true;
}

// ---- 101 to 105: what is said scrolls through the pane

bool LitbusBattle::scrolls() {
    scrolled_ += 2 * frameStep();
    if (scrolled_ < 15 && !hurried()) return true;
    scrolled_ = 0;
    return false;
}

void LitbusBattle::linesScroll() {
    const size_t now = english() ? 1 : 0;
    Text& text = says_[now];
    const auto appears = [&] {  // true: still
        reveal_.step(engine_.clock->units());
        if (reveal_.running() && !hurried()) return true;
        reveal_.finish(true);
        ++state_;
        return false;
    };
    if (state_ == kScrollFirst) {
        if (scrolls()) return;
        playShout();
        if (text.lineCount >= 3) text.dropFirstLine();
        const int first = text.lineCount;
        const int lines = text.setText(toSay_[now], 0);
        hideLines(text, first, lines);
        reveal_.start(text, 2, 1, 1, speed());
        if (lines > 3) {
            ++state_;
        } else if (lines == 3 && text.lineWidth(2) > text.width - 0x10) {
            state_ = kFullLine;
        } else {
            scrolling_ = false;
            state_ = kIdle;
            goesOnIfHurried();
            return;
        }
    }
    if (state_ == kFirstLines && appears()) return;
    if (state_ == kScrollMore) {
        if (scrolls()) return;
        text.dropFirstLine();
        reveal_.start(text, 2, 1, 1, speed());
        if (text.lineCount > 3) {
            --state_;
            return;
        }
        playShout();
        scrolling_ = false;
        state_ = kIdle;
        goesOnIfHurried();
        return;
    }
    if (state_ == kFullLine && appears()) return;
    if (state_ == kScrollLast) {
        if (scrolls()) return;
        text.dropFirstLine();
        scrolling_ = false;
        state_ = kIdle;
    }
}

// ---- 111, 112: until the player goes on, or gives up

void LitbusBattle::waitDone() {
    if (reveal_.running() || engine_.sound->voice(0).busy()) autoLeft_ = 0;
    for (int i = 0; i < 24; ++i) {
        const SoundChannel& channel = engine_.sound->effect(i);
        if (channel.busy() && channel.id() >= kFirstShout && channel.id() <= kLastShout) autoLeft_ = 0;
    }
    countDownAuto();
    // The pad's X alone (0x434290), or a finger that flicks upwards (0x4feeb0).
    const Keys& keys = engine_.input->keys;
    const bool leaves = ((keys.held & ~bits(Key::PadX)) == 0 && keys.isPressed(bits(Key::PadX))) || engine_.input->pointers.flicksUp();
    if (hurried() || nextPressed()) {
        if (!hurried() && !playerGoesOn()) return;
        state_ = kIdle;
        scrolling_ = false;
        goOn();
        hideMark();
    } else if (autoLeft_ == 1 && !engine_.sound->voice(0).busy() && !leaves && !reveal_.finish(true)) {
        hideDescriptions();
        hideMark();
        idle();
    }
    // 0x5747f9: the one whose story it is may give up, unless a script forbids it.
    if (variable(0x135) != 0 || variable(0x138) != 0) return;
    if (script_->read(kVarPerson) != 6 && script_->read(kVarPerson + 1) != 6) return;
    if (!leaves) return;
    Dialog& dialog = engine_.dialog();
    dialog.shadeAtOnce(0xb4000000);
    dialog.ask(Dialog::kQuestion, exeTexts(*engine_.exe, {kGiveUp, kGiveUpEnglish, 0}));
    dialog.slideY = static_cast<float>(engine_.height);
    state_ += 10;
}

void LitbusBattle::givenUp() {
    const Dialog& dialog = engine_.dialog();
    if (dialog.startedWithParents()) return;
    if (dialog.answer == 1) {
        setVariable(0x135, 1);
        setVariable(0x138, 1);
        idle();
        hideMark();
    } else {
        state_ -= 10;
    }
    clearMarks();
}

// ---- 400, 420, 500

void LitbusBattle::countOne() {
    if (countLeft_ <= 0) {
        if (countArrow_->visible) countArrow_->leavesAtEnd ? countArrow_->drop() : countArrow_->hide();
        idle();
        return;
    }
    const int number = 0x2000 + countSide_ + 2 * countRow_;
    int value = variable(number);
    if (hurried()) {
        value += countSign_ * countLeft_;
        countLeft_ = 0;
    } else {
        value += countSign_;
    }
    setVariable(number, std::max(value, 0));
    countArrow_->place[2].y.put(static_cast<float>(std::sin(static_cast<double>(static_cast<float>(milliseconds() - countSince_) * 3.14159274f / 250.0f))) * -8.0f);
    --countLeft_;
}

void LitbusBattle::gaugeOne() {
    int value = variable(0x1ffc + gauge_) + (hurried() ? 11 : 1);
    if (value >= gaugeGoal_) {
        idle();
        value = gaugeGoal_;
    }
    setVariable(0x1ffc + gauge_, value + 1);  // (one more than is meant, at the end, too: 0x574c20)
}

bool LitbusBattle::victoryRuns() {
    if (victoryStep_ != 0) {
        for (size_t i = 0; i < petal_.size(); ++i) {
            ImageRef& petal = *petal_[i];
            const float x = petal.place[0].x.value() + (i < 12 ? 8.333333f : i < 14 ? 12.121212f : 19.047619f);
            petal.place[0].x.put(x);
            if (x < static_cast<float>(engine_.width)) continue;
            petal.place[0].x.put(static_cast<float>(-petals_->canvasWidth()));
            petal.place[0].y.put(banner_->place[0].y.value() + static_cast<float>(below(static_cast<int>(banner_->height))));
        }
    }
    if (victoryStep_ == 1) {
        showAs(*victoryStar_, 0, 0, 0);
        victoryStar_->setPlace(300, 90);
        const auto stop = [&](float frames, int x, int y) {
            return MoveKey{frames, static_cast<float>(engine_.width * x / 640), static_cast<float>(engine_.height * y / 448), 0.0f};
        };
        starWay_ = {stop(15, 224, 125), stop(15, 488, 300), stop(15, 417, 84), stop(15, 164, 336), MoveKey{24, 1122, 302, 0}, MoveKey{-1, 1122, 302, 0}};
        victoryStar_->moveSlotTo(0, starWay_[0].x, starWay_[0].y, static_cast<int>(starWay_[0].frames), 0);
        victoryStar_->move[0].kind = 0;
        victoryStar_->move[0].keys = std::span<const MoveKey>(starWay_).subspan(1);
        ++victoryStep_;
        return true;
    }
    if (victoryStep_ == 2) {
        if (slides(*victoryStar_)) return true;
        ++victoryStep_;
        flashSince_ = milliseconds();
        victoryStar_->setPlace(1122, 302);
        showAs(*victoryFlash_, 0, 0, 0);
        victoryFlash_->setPlace(1122, 302);
        victoryFlash_->setCentre(static_cast<float>(victoryFlash_->canvasWidth() / 2), static_cast<float>(victoryFlash_->canvasHeight() / 2));
    }
    if (victoryStep_ == 3) {
        const int64_t since = milliseconds() - flashSince_;
        const float size = (1.0f - static_cast<float>(since % 250) / 250.0f) * 0.8f + 0.5f;
        zoomAt(victoryFlash_->scale, size, size, 0.0f, 0.0f);
        if (since < 1000) return true;
        banner_->drop();
        victoryWord_->drop();
        for (ImageRef* const petal : petal_) petal->drop();
        victoryStar_->drop();
        victoryFlash_->drop();
        victoryStep_ = 0;
    }
    return victoryStep_ != 0;
}

// ---- the end

bool LitbusBattle::onClose() {
    for (int i = 0; i < 24; ++i)
        if (SoundChannel& channel = engine_.sound->effect(i); channel.busy()) channel.stop(0);
    if (SoundChannel& voice = engine_.sound->voice(0); voice.busy()) voice.stop(0);
    if (const int picture = script_->records.picture(0, 0).picture; picture != 0 && picture != kBlackPicture)
        engine_.screen().showPicture(picture, hurried() ? 0 : 30);
    while (screenChanges()) {
        waits();
        Fiber::yield();
    }
    files.clear(*engine_.loader);
    script().waiting = 0;
    front_.unlink();
    scene_.unlink();
    script().startReadingAhead();  // 0x574ff8 on: what is read ahead begins again here
    goOn();
    if (LitbusRankWindow* const ranks = battlePage<LitbusRankWindow>(engine_)) ranks->refresh();  // 0x57c5a0
    return false;
}

}  // namespace nyan::luca
