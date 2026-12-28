// The small ones among the gun fights; see the header. Addresses without a name are LITBUS_WIN32.exe's.
#include "nyan/luca/tasks/litbus_gun_small.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/litbus_gun_clock.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace nyan::luca {
namespace {

float real(int value) { return static_cast<float>(value); }
size_t at(int index) { return static_cast<size_t>(index); }
int whole(float value) { return static_cast<int>(value); }

constexpr int kLost = 308, kHowWell = 6005, kPlace = 8001, kPlacePicture = 225;

void queueAll(Engine& engine, FileList& list) {
    list.complete(*engine.loader);
    for (const FileList::Entry& file : list.entries()) engine.loader->queue(file.kind, file.id);
}

bool anyEffect(const Engine& engine) {
    for (int i = 0; i < SoundPlayer::kEffects; ++i)
        if (engine.sound->effect(i).busy()) return true;
    return false;
}

}  // namespace

// ---- what only counts

namespace gun_noise {

int shots(int mode) {
    constexpr std::array<int, kModes> kShots{16, 16, 0, 25};
    return kShots[at(std::clamp(mode, 0, kModes - 1))];
}

int hitChance(int mode) {
    constexpr std::array<int, kModes> kChances{59, 59, 19, 99};
    return kChances[at(std::clamp(mode, 0, kModes - 1))];
}

int waitOfAny(RandomGenerator& random) {
    constexpr std::array<std::array<int, 2>, 4> kWaits{{{100, 250}, {100, 250}, {250, 600}, {100, 120}}};  // 0x897c90
    const auto& [least, most] = kWaits[at(random.next() % 4)];
    return least + random.next() % (most - least + 1);
}

int waitOf(int mode, int before, RandomGenerator& random) {
    switch (mode) {
        case 0: return random.next() % 151 + 100;
        case 1: return random.between(100, 250);
        case 2: return random.between(250, 600);
        case 3: return random.between(100, 120);
        default: return before;
    }
}

}  // namespace gun_noise

// ---- the clock is explained

LitbusGunLesson::LitbusGunLesson(Engine& engine) : LitbusGuns(engine), list_(engine) { rule(TaskRule::NoSkipping) = false; }

void LitbusGunLesson::chooseFiles(FileList& list, int hour) {
    if (hour == 0)
        for (const int id : {0x6377, 0x6394, 0x6395, 0x6391, 0x6392, 0x6389}) list.add(FileKind::Images, id);
    for (const int id : {0x31332, 0x31333}) list.add(FileKind::Effects, id);
}

void LitbusGunLesson::listFiles(FileList& list) { chooseFiles(list, hour_); }

void LitbusGunLesson::scriptCommand(ScriptVm& walker) {
    FileList list;
    chooseFiles(list, walker.operands().i16());
    queueAll(engine_, list);
}

void LitbusGunLesson::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    holdFrom(vm);
    hour_ = vm.operands().i16();
    if (hour_ < 0) {
        script().stateReady = false;  // [0xee56e8]: the block that was on show is over for the message log
        letRun();
        return;
    }
    if (hour_ == 0 || !startedWithParents()) {
        step_ = Explains;
        start();
        return;
    }
    if (!askForFiles(vm)) return;
    playSound(0x31332);
    showAs(*cross_, 0, 0, 0);
    cross_->setPlace(Image::kMiddle, Image::kMiddle);
    since_ = clock();
    step_ = Points;
}

void LitbusGunLesson::onStart() { rule(TaskRule::NoSaving) = true; }  // +0x9de

void LitbusGunLesson::onEnd() {
    script().marks.windowBusy = -1;
    script().marks.filmRuns = false;
    rule(TaskRule::NoSkipping) = false;  // [0xf2b716]
}

void LitbusGunLesson::main() {
    Script& script = engine_.script();
    clock_ = &open(list_, 0x6377);
    ring_ = &open(list_, 0x6395);
    cross_ = &open(list_, 0x6394);
    gun_ = &open(list_, 0x6389);
    line_ = &open(list_, 0x6391);
    text_ = &open(list_, 0x6392);

    showAs(*clock_, 0, 0, 0);
    clock_->setPlace(640 - clock_->canvasWidth() / 2, engine_.height);
    slideY(*clock_, 300 - clock_->canvasHeight() / 2, 30);
    clock_->move[0].kind = 2;
    while (slides(*clock_)) Fiber::yield();

    line_->wait = 15.0f;
    showAs(*line_, 30, 0, 0);
    line_->width = real(engine_.width);
    line_->setPlace(0, Image::kMiddle);
    text_->wait = 15.0f;
    showAs(*text_, 0, 0, 0);
    text_->setSource(0, 0, 1280, 108);  // 0x80c368
    text_->setPlace(engine_.width, Image::kMiddle);
    slideToX(*text_, (real(engine_.width) - text_->width) * 0.5f, 30);
    engine_.input->pointers.use();
    script.marks.windowBusy = 1;   // [0x8bbf78]
    script.marks.filmRuns = true;  // [0x8bbf74]
    followSkipping(list_);

    for (;; Fiber::yield()) {
        switch (step_) {
            case Explains: {
                if (stillMoves(list_)) break;
                clearHurry();
                const Keys& keys = engine_.input->keys;
                const bool next = keys.isPressed(Action::NextWholeMessage);
                if (!goOnPressed() && !next) break;
                if (next) script.setRunMode(RunMarks::kNextWhole);
                line_->fadeOut(30);
                text_->fadeOut(30);
                since_ = clock();
                step_ = LeavesLine;
                break;
            }
            case LeavesLine:
                if (isThere(*line_)) break;
                rule(TaskRule::NoSaving) = false;
                rule(TaskRule::NoSkipping) = true;
                takesInput = false;
                engine_.tasks->findActive();
                goOn();
                step_ = Rests;
                break;
            case Points:
                if (point()) return;
                break;
            default: break;
        }
    }
}

bool LitbusGunLesson::point() {
    Script& script = engine_.script();
    script.marks.windowBusy = 1;
    script.setRunMode(RunMarks::kNone);
    // (The exe looks nowhere while another window has the PC's keyboard.)
    const std::array<float, 2> place = pointer();
    gun_clock::Aim aim = gun_clock::aimAt(place[0], place[1]);  // the same once more
    if (aim.hour != 0.0f) {
        cross_->visible = true;
        middleAt(*cross_, aim.dx + 640.0f, aim.dy + 270.0f);
    } else {
        cross_->visible = ring_->visible = false;
    }
    if (!isThere(*cross_)) {
        since_ = clock();
    } else if (whole(aim.hour) != hour_) {
        ring_->visible = false;
        since_ = clock();
    } else {
        if (!isThere(*ring_)) {
            showAs(*ring_, 0, 0, 0);
            playSound(0x31333);
        }
        const int frames = static_cast<int>(clock() - since_);
        const float size = 3.0f - real(frames % 15) / 7.0f;
        const int width = whole(real(ring_->canvasWidth()) * size), height = whole(real(ring_->canvasHeight()) * size);
        ring_->setSize(width, height);
        ring_->setPlace((aim.dx + 640.0f) - real(width / 2), (aim.dy + 270.0f) - real(height / 2));
        ring_->setColor(frames % 15 * 255 / 14, 255, 255, 255);
        if (frames > 90 || pressed(bit(Key::Decide)) || tapped()) {
            if (hit()) return true;
            since_ = clock();
        }
    }

    if (!isThere(*gun_)) showAs(*gun_, 0, 0, 0);
    float away = std::min(aim.length, 1.0f);
    if (static_cast<double>(away) < 0.2) away = 0.0f;
    const float across = aim.dx * 0.5f;
    const float sine = static_cast<float>(std::sin(static_cast<double>(aim.turn)));
    const float less = 20.0f - away * 20.0f * sine;
    const float low = less * 96.0f / 150.0f * 0.5f;
    gun_->setSize(gun_->canvasWidth(), gun_->canvasHeight() - whole(less));
    gun_->setPlace(real(640 - gun_->canvasWidth() / 2) + across, real(engine_.height - whole(gun_->height)) + low + 30.0f);
    turnTo(*gun_, across / 9.0f, gun_->canvasWidth() / 2, gun_->canvasHeight());
    return false;
}

bool LitbusGunLesson::hit() {
    Script& script = engine_.script();
    script.marks.windowBusy = -1;
    cross_->visible = ring_->visible = false;
    const auto closeBlock = [&] {
        script.context().endBlock();      // 0x490df0
        engine_.messageWin().textsOff();  // 0x4ae8d0(-1)
    };
    if (hour_ == 11) {
        clearMarks();
        goOn();
        script.marks.filmRuns = false;
        rule(TaskRule::NoSkipping) = false;
        closeBlock();
        return true;
    }
    takesInput = false;
    engine_.tasks->findActive();
    goOn();
    closeBlock();
    engine_.input->keys.use(bit(Key::PadR1));
    step_ = Rests;
    return false;
}

void LitbusGunLesson::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

// ---- shots are heard

LitbusGunNoise::LitbusGunNoise(Engine& engine) : LitbusEffect(engine) {}

void LitbusGunNoise::chooseFiles(FileList& list, int mode) {
    if (mode == 0 || mode == 1 || mode == 3) {
        for (const int id : {0x31331, 0x31334, 0x31335, 0x3133b, 0x31341, 0x31349}) list.add(FileKind::Effects, id);
    } else if (mode == 2) {
        list.add(FileKind::Voices, 0xa101);
        for (int id = 0xa113; id < 0xa120; ++id) list.add(FileKind::Voices, id);
        for (int id = 0xa0e2; id < 0xa0e7; ++id) list.add(FileKind::Voices, id);
        for (const int id : {0x3133d, 0x3133e, 0x31340}) list.add(FileKind::Effects, id);
    }
}

void LitbusGunNoise::listFiles(FileList& list) { chooseFiles(list, mode_); }

void LitbusGunNoise::scriptCommand(ScriptVm& walker) {
    FileList list;
    chooseFiles(list, walker.operands().i16());
    queueAll(engine_, list);
}

void LitbusGunNoise::startFromScript(ScriptVm& vm) {
    mode_ = vm.operands().i16();
    if (jumping()) return;
    if (!startedWithParents()) start();
    hold();
}

void LitbusGunNoise::onStart() {
    random_.seed(seedNow());
    shots_ = 0;
}

void LitbusGunNoise::main() {
    playSound(0x31331);
    int64_t since = milliseconds();
    do {
        if (hurried()) break;
        Fiber::yield();
    } while (milliseconds() - since < 300);
    since = milliseconds();

    if (mode_ != 2) {
        int wait = 0;
        for (bool first = true; shots_ < gun_noise::shots(mode_); first = false) {
            if (!first) Fiber::yield();
            if (hurried()) break;
            if (milliseconds() - since < wait) continue;
            since = milliseconds();
            wait = gun_noise::waitOfAny(random_);
            playSound(mode_ == 3 ? 0x31335 : 0x31334);
            if (random_.next() % 100 <= gun_noise::hitChance(mode_)) playSound(0x3133b);
            ++shots_;
        }
        if (!hurried()) Fiber::yield();
    }
    while (!hurried() && anyEffect(engine_)) Fiber::yield();
    goOn();
}

// ---- the same with the end of a fight

LitbusGunBehindScene::LitbusGunBehindScene(Engine& engine) : LitbusGuns(engine), words_(engine) { rule(TaskRule::NoSkipping) = false; }

void LitbusGunBehindScene::chooseFiles(FileList& list, int mode) {
    list.add(FileKind::Images, 0x636b);
    for (const int id : {0x31331, 0x31334, 0x31335, 0x3133b, 0x3133e, 0x31349}) list.add(FileKind::Effects, id);
    if (mode != 2) return;
    // (The exe asks for the voice 0xa101 among the effects, where there is none.)
    for (int id = 0xa113; id < 0xa120; ++id) list.add(FileKind::Voices, id);
    for (int id = 0xa0e2; id < 0xa0e7; ++id) list.add(FileKind::Voices, id);
}

void LitbusGunBehindScene::listFiles(FileList& list) { chooseFiles(list, mode_); }

void LitbusGunBehindScene::scriptCommand(ScriptVm& walker) {
    const int mode = walker.operands().i16();
    walker.operands().i16();
    walker.operands().i16();
    FileList list;
    chooseFiles(list, mode);
    queueAll(engine_, list);
}

void LitbusGunBehindScene::won() {
    clearCell();
    recordOnly(kPlacePicture);
    setVariable(kPlace, kPlacePicture);
    setVariable(kLost, mode_ == 2 ? 1 : 0);
    setVariable(kHowWell, 1);
    if (resultTo_ != 0) setVariable(resultTo_, 2);
}

void LitbusGunBehindScene::startFromScript(ScriptVm& vm) {
    mode_ = vm.operands().i16();
    vm.operands().i16();  // +0x1e18, which nothing reads
    resultTo_ = vm.operands().i16();
    if (jumping()) {
        won();
        return;
    }
    if (!startedWithParents()) {
        step_ = 0;
        start();
    }
    if (mode_ != 3) stopMusic(0);
    hold();
}

void LitbusGunBehindScene::onStart() {
    takesInput = true;
    engine_.tasks->findActive();
    wordPhase_ = 0;
    call_ = mode_ == 2 ? 0 : -1;
    shots_ = calls_ = 0;
    aims_ = false;
    random_.seed(seedNow());
    engine_.input->keys.use(bit(Key::PadR1));
    engine_.input->pointers.use();
    shown_ = false;
}

void LitbusGunBehindScene::askSkipping() {
    Script& script = engine_.script();
    Input& input = *engine_.input;
    // Everything may be skipped, or Ctrl is held, or what the player sees or chooses has been read before.
    const int all = engine_.options->skipAll;
    const auto answerRead = [&] {
        SelectWin& choices = engine_.selectWin();
        return choices.startedWithParents() && mainTextRead(script.context(), choices.itemUnderCursor().choice.value2);
    };
    if (all != 1 && (all != 0 || (!input.keys.isHeld(bit(Key::Ctrl)) && !script.lineRead() && !answerRead()))) return;
    if (input.pointers.skipFlick()) {
        script.marks.skipping = true;
        script.marks.rewindMode = 0;
        input.pointers.useFlick();
        if (input.pointers.down()) script.marks.swipe = 2;  // [0x8bbf50]
    }
    if (input.keys.isPressed(Action::SkipSwitch) && !input.keys.isHeld(Action::FastestSkipWhileHeld)) {
        script.marks.skipping = true;
        script.marks.rewindMode = 0;
        input.hideCursor();
        input.keys.use(input.keys.of(Action::SkipSwitch));
    }
}

void LitbusGunBehindScene::shoot() {
    if (!aims_) {
        until_ = milliseconds() + gun_noise::waitOf(mode_, static_cast<int>(until_ - milliseconds()), random_);
        aims_ = true;
    }
    if (milliseconds() < until_) return;
    playSound(mode_ == 3 ? 0x31335 : 0x31334);
    if (random_.next() % 100 <= gun_noise::hitChance(mode_)) playSound(mode_ == 2 ? 0x3133e : 0x3133b);
    if (++shots_ > gun_noise::shots(mode_)) step_ = 1;
    else aims_ = false;
}

void LitbusGunBehindScene::callOut() {
    constexpr std::array<int, 4> kAgain{89, 59, 29, -1};  // 0x7b9f70
    const int64_t now = milliseconds();
    if (call_ == 0) {
        until_ = now + 300 + random_.next() % 301;
        call_ = 1;
    }
    if (call_ < 1 || now < until_) return;
    switch (call_) {
        case 1:
            playSound(0x3133d);
            if (random_.next() % 100 <= kAgain[at(calls_)]) {
                until_ = now + 500;
                call_ = 0;
                ++calls_;
            } else {
                call_ = 2;
                calls_ = 0;
            }
            break;
        case 2:
            playSound(0x31340);
            playSound(random_.next() % 13 + 0xa113);
            until_ = now + 500;
            call_ = 3;
            break;
        default:
            playSound(0x31341);
            playSound(random_.next() % 5 + 0xa0e2);
            call_ = 0;
    }
}

bool LitbusGunBehindScene::anySound() const { return anyEffect(engine_); }

void LitbusGunBehindScene::silence() {
    for (int i = 0; i < SoundPlayer::kEffects; ++i)
        if (engine_.sound->effect(i).active()) engine_.sound->effect(i).stop();
}

void LitbusGunBehindScene::main() {
    takeLetters(words_);
    shown_ = true;
    playSound(mode_ == 2 ? 0xa101 : 0x31331);
    until_ = milliseconds() + (mode_ == 2 ? 500 : 300);
    while (milliseconds() < until_) Fiber::yield();

    Screen& screen = engine_.screen();
    for (;; Fiber::yield()) {
        askSkipping();
        if (hurried()) step_ = 2;
        if (step_ == 0) {
            shoot();
            callOut();
            continue;
        }
        if (step_ == 1) {
            if (anySound()) continue;
            if (mode_ != 2) {
                if (mode_ != 3) playSound(0x31349);
                showWord(1);
            }
            step_ = 2;
        }
        if (step_ == 2) {
            if (wordRuns() && !hurried()) continue;
            words_.unlink();
            shown_ = false;
            if (hurried()) silence();
            won();
            screen.showPicture(kPlacePicture, hurried() ? 0 : 20);
            step_ = 3;
        }
        if (!screen.busy()) break;
    }
    silence();
    Fiber::yield();
    takesInput = false;
    engine_.tasks->findActive();
    readAheadAgain();
    goOn();
    shown_ = false;
}

void LitbusGunBehindScene::prepareDraw() {
    if (shown_) stepWord();
}

void LitbusGunBehindScene::draw(DrawStep step) {
    if (step == DrawStep::Scene && shown_) words_.draw();
}

}  // namespace nyan::luca
