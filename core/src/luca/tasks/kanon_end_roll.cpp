#include "nyan/luca/tasks/kanon_end_roll.hpp"

#include <algorithm>
#include <bit>
#include <chrono>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kWhite = 65000;  // a picture of one colour, made by the engine
constexpr int kCardPicture = 0x61a9, kFirstNames = 0x61ab, kSecondNames = 0x61ae, kPetalPicture = 0x61b1;
constexpr int kNamesMusic = 0x186b5, kCardMusic = 0x186b6;

constexpr int kNamesHeight = 235;    // both long pictures are placed as if this were the height of what stays in the middle
constexpr int kNamesFrames = 0x4c68;  // +0x18a8: how long they rise
constexpr int kFadeFrames = 60;

// The names' steps.
enum : int { kWhiteFirst = 0, kNamesComeIn = 1, kNamesRise = 2, kNamesGo = 3, kMusicEnds = 4, kWaitMusic = 100, kWindowGoes = 101, kAtOnce = 102 };

uint32_t clockSeed() {
    // The exe: the low half of the performance counter.
    return static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
}

}  // namespace

// ---- the petals -----------------------------------------------------------------------------------------------------

// In 0x1403591c0, from 0x140359ba0 on.
void EndRollPetals::chooseTurns() {
    for (Petal& p : petals) {
        for (float& s : p.spin) s = static_cast<float>(turns->next() % 700) / 100.0f;
        p.centreX = static_cast<float>(turns->next() % 100) / 100.0f;
        p.centreY = static_cast<float>(turns->next() % 100) / 100.0f;
    }
}

// In 0x1403591c0, from 0x14035b790 on.
void EndRollPetals::place(int i) {
    Petal& p = petals[static_cast<size_t>(i)];
    p.x = static_cast<float>(places->next() % width - 22);
    p.y = static_cast<float>(places->next() % height - 22);
    p.speedX = -(static_cast<float>(places->next() % 60) / 20.0f) - 1.5f;
    p.speedY = static_cast<float>(places->next() % 40) / 20.0f + 1.5f;
    p.size = static_cast<float>(places->next() % 7);
}

void EndRollPetals::moveOrReturn(int i, float x, float y, float startY, int spins) {
    Petal& p = petals[static_cast<size_t>(i)];
    p.x = x;
    p.y = y;
    if (!(static_cast<float>(height) < y || x < -40.0f)) {
        places->next();  // drawn and not used (exe)
        return;
    }
    p.y = startY;
    p.x = static_cast<float>(places->next() % static_cast<int>(static_cast<float>(width) * 1.5f));
    p.speedX = -(static_cast<float>(places->next() % 60) / 20.0f) - 1.5f;
    p.speedY = static_cast<float>(places->next() % 40) / 20.0f + 1.5f;
    p.size = static_cast<float>(places->next() % 70) / 10.0f;
    for (float& s : p.spin) s = static_cast<float>(turns->next() % spins) / 100.0f;
    p.centreX = static_cast<float>(turns->next() % 100) / 100.0f;
    p.centreY = static_cast<float>(turns->next() % 100) / 100.0f;
}

// In 0x1403591c0: from 0x14035bd9c, 0x14035ad00 and 0x14035a330 on, for the three phases of the card.
void EndRollPetals::fall(int i, double units, float startY, int spins) {
    Petal& p = petals[static_cast<size_t>(i)];
    moveOrReturn(i, static_cast<float>(static_cast<double>(p.speedX) * units + static_cast<double>(p.x)),
                 static_cast<float>(static_cast<double>(p.speedY) * units + static_cast<double>(p.y)), startY, spins);
    for (size_t axis = 0; axis < 3; ++axis) {
        p.angle[axis] = static_cast<float>(static_cast<double>(p.spin[axis]) * units + static_cast<double>(p.angle[axis]));
    }
}

// In 0x1403591c0: from 0x14035c260, 0x14035b180 and 0x14035a810 on.
void EndRollPetals::fallOver(int i, float units) {
    Petal& p = petals[static_cast<size_t>(i)];
    moveOrReturn(i, units * p.speedX + p.x, units * p.speedY + p.y, -22.0f, 700);
    for (size_t axis = 0; axis < 3; ++axis) p.angle[axis] = units * p.spin[axis] + p.angle[axis];
}

// ---- the task -------------------------------------------------------------------------------------------------------

// (Not in the port: +0x1809, that a run mode was on when it started, which nobody reads, and the fader +0x1818, which START
// resets and nobody uses.)
KanonEndRoll::KanonEndRoll(Engine& engine)
    : Task(*engine.tasks), engine_(engine), list_(engine), spare_(engine), places_(clockSeed()), turns_(clockSeed()) {
    black_.skips = white_.skips = true;  // Kanon.exe 0x1416ea0b0, 0x1416ea140
    asksOnce = true;
    overMessages = true;
    rule(TaskRule::NoSaving) = true;
    rule(TaskRule::NoSkipping) = true;
}

KanonEndRoll::~KanonEndRoll() = default;

// Kanon.exe 0x140358e70.
void KanonEndRoll::listFiles(FileList& files) {
    for (int id : {kCardPicture, kFirstNames, kSecondNames, kPetalPicture}) files.add(FileKind::Images, id);
    for (int id : {kNamesMusic, kCardMusic}) files.add(FileKind::Music, id);
}

// Kanon.exe 0x1403588a0. (While the script runs quietly the second operand is left; the command's length passes it.)
void KanonEndRoll::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    if (engine_.messageWin().held != 0) engine_.messageWin().endMessage();
    withWait_ = context.operands().i16();
    petalImages_.fill(nullptr);
    waitMs_ = 0;
    if (engine_.motion.replay > 0 || engine_.motion.quiet) return;
    if (withWait_ != 0) waitMs_ = context.operands().i16();
    Task::start();
    Script& s = engine_.script();
    s.stopSkipping();
    context.running = false;
    context.textPending = false;
    cardShown_ = false;
    phaseRuns_ = false;
    goOn_ = secondHalf_ = skipped_ = stops_ = false;
    step_ = -1;
    s.marks.windowBusy = 1;
    s.marks.filmRuns = true;
    s.marks.skipAsked = false;
}

// Kanon.exe 0x140358a40: the first operand is read, and the files are asked for when nothing else is wanted.
void KanonEndRoll::scriptCommand(ScriptVm& script) {
    withWait_ = script.operands().i16();
    Task::scriptCommand(script);
}

// Kanon.exe 0x1401b2410: it doesn't come back with a state.
bool KanonEndRoll::rebuild() {
    end();
    return false;
}

// Kanon.exe 0x14035cfb0.
void KanonEndRoll::resetFields() {
    engine_.script().marks.windowBusy = 0;
    engine_.script().marks.filmRuns = false;
    list_.unlink();
    // The list has let go of them.
    petalImages_.fill(nullptr);
    card_ = petal_ = nullptr;
}

// Kanon.exe 0x14035cf20.
void KanonEndRoll::onEnd() {
    for (Fader<int>* fader : {&black_, &white_}) {
        if (fader->state != Fader<int>::Off && (fader->state != Fader<int>::Rising || fader->delay == 0.0f)) fader->switchOff();
    }
}

// The first half goes white and ends; the second one goes to its last step.
void KanonEndRoll::skipNow() {
    if (!secondHalf_) {
        white_.put(255);
        white_.rise(kFadeFrames);
        engine_.scriptSounds().stopMusic(kFadeFrames, true);
        goOn_ = false;
        return;
    }
    if (step_ < 1 ? !phaseRuns_ : step_ == 2) return;
    step_ = 2;
    wait_ = 0.0f;
    engine_.scriptSounds().stopMusic(kFadeFrames, true);
    phaseRuns_ = false;
    skipped_ = true;
}

// Kanon.exe 0x140358ee0. (At its end the exe keeps Windows from switching the display off, once a frame.)
void KanonEndRoll::beforeFibers() {
    if (static_cast<uint32_t>(step_) > 50 && step_ != kWindowGoes) return;
    // (Both would have to run, exe; the white one alone holds the keys back only once it shows.)
    black_.look(engine_.motion, engine_.motionRules);
    if (black_.busy()) {
        white_.look(engine_.motion, engine_.motionRules);
        if (white_.busy()) return;
    }
    white_.look(engine_.motion, engine_.motionRules);
    if (white_.value() != 0) return;
    if (engine_.dialog3().startedWithParents()) return;

    Input& input = *engine_.input;
    if (input.keys.isPressed(bits(Key::Cancel, Key::X))) skipNow();

    Script& script = engine_.script();
    Context& context = script.context();
    const int option = engine_.options->skipAll;
    if (option != 1 && (option != 0 || !context.machine().readFlags.isRead(context.scriptNumber(), context.textNumber))) return;
    if (!input.keys.isPressed(bit(Key::Decide)) && !input.pointers.tapped()) return;
    if (!script.mayShorten()) skipNow();
}

// Kanon.exe 0x14035cfd0: once, a little louder than the script's.
void KanonEndRoll::playMusic(int id) {
    SoundChannel& channel = engine_.sound->music();
    if (channel.busy() && channel.id() != id) {
        if (const auto kind = engine_.files->soundKind(id)) engine_.loader->request(*kind, id);
        channel.fadeOutStop(8, 0);
    }
    engine_.scriptSounds().playMusic(id, 0, std::bit_cast<float>(0x3f900901u));  // 1.1252748
}

bool KanonEndRoll::fadesRun() {
    black_.look(engine_.motion, engine_.motionRules);
    if (black_.busy()) return true;
    white_.look(engine_.motion, engine_.motionRules);
    return white_.busy();
}

bool KanonEndRoll::screenOpens() { return engine_.screen().opening(); }

void KanonEndRoll::endBlock() {
    Context& context = engine_.script().context();
    if (context.shown.texts[0].text[0].empty()) return;
    engine_.script().pushHistory();
    context.endBlock();
}

void KanonEndRoll::emptyScene() {
    engine_.screen().loadPicture(0, 0, kWhite, 0, 0, 0, 0, 0);
}

// Kanon.exe 0x1403591c0.
void KanonEndRoll::main() {
    takesInput = true;
    tasks().findActive();
    for (int i = 0; i < SoundPlayer::kVoices; ++i) engine_.sound->voice(i).fadeOutStop(8);
    while (engine_.dialog().startedWithParents()) Fiber::yield();
    engine_.input->setCursor(1);

    names();
    betweenHalves();
    card();
    leave();
}

// 0x1403593b3 to 0x1403594bc.
void KanonEndRoll::names() {
    wait_ = 0.0f;
    step_ = withWait_ == 0 ? kAtOnce : kWaitMusic;
    for (bool first = true;; first = false) {
        white_.look(engine_.motion, engine_.motionRules);
        if (white_.value() >= 255 || step_ < 0) return;
        if (!first) Fiber::yield();
        if (0.0f < wait_) {
            wait_ = static_cast<float>(static_cast<double>(wait_) - engine_.clock->units());
            continue;
        }
        if (goOn_) {
            ++step_;
            goOn_ = false;
        }
        if (namesStep()) ++step_;
    }
}

// The switch at 0x140359593. True: the next step follows.
bool KanonEndRoll::namesStep() {
    Screen& screen = engine_.screen();
    Script& script = engine_.script();
    switch (step_) {
        case kWaitMusic:
            wait_ = static_cast<float>(waitMs_ * 60 / 1000);
            playMusic(kNamesMusic);
            return true;
        case kWindowGoes:
            wait_ = static_cast<float>((15000 - waitMs_) * 60 / 1000);
            engine_.messageWin().close(kFadeFrames, true);
            endBlock();
            step_ = kWhiteFirst;
            return false;
        case kAtOnce:
            wait_ = 900.0f;
            playMusic(kNamesMusic);
            step_ = kWhiteFirst;
            return false;
        case kWhiteFirst:
            wait_ = 720.0f;
            script.commands().loadPicture(script.context(), 0, 0, kWhite, 0, 0, 0.0f, 0.0f, 0, false);
            script.commands().draw(script.context(), 720, 0, -1, -1, -1, -1, false);
            return true;
        case kNamesComeIn:
            wait_ = 180.0f;
            screen.loadPicture(0, 1, kFirstNames, 0, 0, 0, height, 0);
            screen.loadPicture(0, 2, kSecondNames, 0, 0, 0, height + 0x1612, 0);
            screen.startDraw(180, 0, -1, -1, -1, false);
            return true;
        case kNamesRise:
            screen.move(0, 1, 0, 0, kNamesFrames, 0, (height - kNamesHeight) / 2 - 0x29c5, 0);
            screen.move(0, 2, 0, 0, kNamesFrames, 0, (height - kNamesHeight) / 2 - 0x13b3, 0);
            screen.startDraw(kNamesFrames, 0, -1, -1, -1, false);
            wait_ = 20220.0f;
            goOn_ = true;
            return false;
        case kNamesGo:
            wait_ = 240.0f;
            screen.initPicture(0, 1);
            screen.initPicture(0, 2);
            screen.startDraw(120, 0, -1, -1, -1, false);
            return true;
        case kMusicEnds:
            if (!engine_.sound->music().busy()) step_ = -1;
            return false;
        default:
            return false;
    }
}

// 0x1403594bc to 0x140359d60: the first half is over, by itself or under the white.
void KanonEndRoll::betweenHalves() {
    Screen& screen = engine_.screen();
    white_.look(engine_.motion, engine_.motionRules);
    if (white_.value() == 0) {
        for (;;) {
            const bool opens = screenOpens();
            if (!opens && !fadesRun()) break;
            if (!fadesRun() && opens) screen.endNow = true;
            Fiber::yield();
        }
    } else {
        for (;;) {
            white_.look(engine_.motion, engine_.motionRules);
            if (!white_.busy()) break;
            Fiber::yield();
        }
        if (screenOpens()) screen.endNow = true;
        wait_ = 30.0f;
    }

    emptyScene();
    screen.initPicture(0, 1);
    screen.initPicture(0, 2);
    screen.startDraw(0, 0, -1, -1, -1, false);
    engine_.scriptSounds().stopMusic(0, true);
    engine_.messageWin().close(0, false);
    endBlock();
    white_.put(0);
    step_ = 0;
    secondHalf_ = true;

    petals_.width = width;
    petals_.height = height;
    petals_.places = &places_;
    petals_.turns = &turns_;
    petals_.chooseTurns();
}

// 0x140359d60 to 0x140359f67.
void KanonEndRoll::card() {
    int phaseFrames = 0;  // (in the exe two values that are always the same)
    float elapsed = 0.0f;
    for (bool first = true;; first = false) {
        if (step_ < 0 || stops_) return;
        if (!first) Fiber::yield();
        if (0.0f < wait_) {
            wait_ = static_cast<float>(static_cast<double>(wait_) - engine_.clock->units());
            continue;
        }
        cardStep(phaseFrames, elapsed);
    }
}

// Where it is, how large, and how far it has turned. The exe writes width and height in the running task's own pixels, of
// which this one has none.
void KanonEndRoll::applyPetal(int i) {
    const EndRollPetals::Petal& p = petals_.petals[static_cast<size_t>(i)];
    Image& image = *petalImages_[static_cast<size_t>(i)];
    image.setPlace(p.x, p.y);
    image.width = p.width();
    image.height = p.height();
    image.setCentre(p.width() * p.centreX, p.height() * p.centreY);
    for (size_t axis = 0; axis < 3; ++axis) image.turn[axis].angle = p.angle[axis];
}

// 0x14035b5bd to 0x14035bbac.
void KanonEndRoll::showCard() {
    playMusic(kCardMusic);
    card_ = list_.open(kCardPicture);
    if (!card_) fail("Luca System: the end roll's card is missing");
    card_->setPart(518.0f, 263.0f, 0.0f, 266.0f, 242, 194);
    card_->color.fill(0x00ffffff);
    card_->show();
    for (int i = 0; i < EndRollPetals::kCount; ++i) {
        petals_.place(i);
        petals_.petals[static_cast<size_t>(i)].angle = {};
        petal_ = list_.open(kPetalPicture);  // once more for each (exe)
        if (!petal_) fail("Luca System: the end roll's petal is missing");
        petalImages_[static_cast<size_t>(i)] = &list_.add(*petal_);
        applyPetal(i);
        petalImages_[static_cast<size_t>(i)]->color.fill(0x00ffffff);
        petalImages_[static_cast<size_t>(i)]->show();
    }
    cardShown_ = true;
}

// One frame of the second half: 0 card and petals appear, 1 they stay, 2 they go.
void KanonEndRoll::cardStep(int& phaseFrames, float& elapsed) {
    const double units = engine_.clock->units();
    if (step_ < 0 || step_ > 2) return;
    if (phaseRuns_) {
        elapsed = static_cast<float>(static_cast<double>(elapsed) + units);
    } else {
        if (step_ == 0) showCard();
        phaseFrames = step_ == 0 ? 90 : step_ == 1 ? 2970 : skipped_ ? 60 : 83;
        elapsed = 0.0f;
        phaseRuns_ = true;
    }

    const auto colourAll = [&](uint32_t colour) {
        card_->color.fill(colour);
        for (Image* image : petalImages_) image->color.fill(colour);
    };
    const float length = static_cast<float>(phaseFrames);
    if (length < elapsed) {
        const float over = elapsed - length;
        if (step_ != 1) colourAll(step_ == 0 ? 0xffffffff : 0x00ffffff);
        if (0.0f < over) {
            for (int i = 0; i < EndRollPetals::kCount; ++i) {
                petals_.fallOver(i, over);
                applyPetal(i);
            }
        }
        if (step_ == 2) {
            step_ = -1;  // phaseRuns_ stays (exe)
        } else {
            phaseRuns_ = false;
            ++step_;
        }
        return;
    }

    if (step_ != 1) {
        const float part = elapsed * 255.0f / length;
        const int alpha = std::min(static_cast<int>(step_ == 0 ? part : 255.0f - part), 255);
        // One below 0 would leave the alpha as it is.
        card_->setColor(alpha, 255, 255, 255);
        for (Image* image : petalImages_) image->setColor(alpha, 255, 255, 255);
    }
    for (int i = 0; i < EndRollPetals::kCount; ++i) {
        petals_.fall(i, units, step_ == 0 ? -22.0f : -11.0f, step_ == 2 ? 600 : 700);
        applyPetal(i);
    }
}

// 0x140359f67 and from 0x14035c6d3 on: the scene is empty and white, and the script goes on.
void KanonEndRoll::leave() {
    while (screenOpens() || fadesRun()) Fiber::yield();
    float passed = 0.0f;
    do {
        passed = static_cast<float>(static_cast<double>(passed) + engine_.clock->units());
        Fiber::yield();
    } while (passed <= 90.0f);

    Screen& screen = engine_.screen();
    Script& script = engine_.script();
    screen.initPicture(0, -1);
    emptyScene();
    screen.startDraw(0, 0, -1, -1, -1, false);
    engine_.scriptSounds().stopMusic(0, true);
    script.goOn();  // (marks the text as read; the exe does that once more behind the next lines, if the script is open)
    script.startReadingAhead();
    engine_.messageWin().start();
    black_.put(0);
    white_.put(0);
    // The exe gives the music the options' volume back (0x140f440f8), which nothing has taken away since the title.
    engine_.sound->music().ownVolume.reset();
    onEnd();
    script.setVariable(26019, 1);
    script.setVariable(26007, 1);
    script.setVariable(26003, 1);
    script.setVariable(26008, 1);
    engine_.input->setCursor(0);
}

// Kanon.exe 0x14035cc70. (Behind it a developers' switch, 0x140583b0c, writes the step and the wait on the screen.)
void KanonEndRoll::draw(DrawStep step) {
    if (step == DrawStep::Scene) {
        if (cardShown_) list_.draw();
        return;
    }
    if (step != DrawStep::MessageOver) return;
    for (Fader<int>* fader : {&black_, &white_}) {
        if (fader->stepOwn(engine_.motion, engine_.motionRules, 1) == 0) continue;
        const uint32_t colour = static_cast<uint32_t>(std::min(fader->value(), 255)) << 24 | (fader == &white_ ? 0xffffffu : 0u);
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), colour, kModeNormal);
    }
}

}  // namespace nyan::luca
