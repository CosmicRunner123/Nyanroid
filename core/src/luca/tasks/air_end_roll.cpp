#include "nyan/luca/tasks/air_end_roll.hpp"

#include <algorithm>
#include <string_view>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

namespace {

// The films' names, in the order INIT enters them: AIR.exe 0x140358a40, CARTAGRA.exe 0x1403c80f0.
constexpr std::array<uint64_t, 4> kAirFilms{0x140498a5c, 0x140498a58, 0x140498a68, 0x140498a60};
constexpr std::array<uint64_t, 4> kCartagraFilms{0x140510e80, 0x140510e8c, 0x140510e84, 0x140510e90};

constexpr std::array<uint64_t, 4> kPlanetFilms{ExeImage::kHere | 0x1404af5a8, ExeImage::kHere | 0x1404af5b4, ExeImage::kHere | 0x1404af5ac,
                                               ExeImage::kHere | 0x1404af5b8};  // planetarian_SnowGlobe.exe 0x14036c710

constexpr double kFramesPerSecond = 59.94;  // 0x14049ce20
constexpr int kEdge = 30;                   // 0x14049d080
constexpr int kFadeOut = 60;
constexpr size_t kStack = 0x100000;  // CreateFiber(0): the exe's own size, 1 MB

void show(const PicturePointer<Image>& p, int frames) {
    if (p) p->show(frames);
}

void fadeOut(const PicturePointer<Image>& p, int frames) {
    if (p) p->fadeOut(frames);
}

// Without regard to the case of A to Z, as the exe compares names.
bool sameFilm(std::string_view a, std::string_view b) {
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return low(x) == low(y); });
}

// What AIR.exe 0x14013a620 asks of a list: does a picture appear, go, move or change its cells for ever? The slow wave and
// what restless() asks beyond that don't count.
bool changes(const ImageList& list) {
    for (const auto& node : list.nodes()) {
        if (const Image* const image = node->image(); image && image->stateNow() != -1 && image->visible &&
                                                      (image->alpha.state != Fader<int>::Rising || image->alpha.delay == 0.0f)) {
            if (image->alpha.edgeLength != 0.0f || image->gliding()) return true;
            if (image->cells.loop == 0 && image->cells.first != image->cells.last) return true;
        }
        if (const Layer* const layer = node->layer()) {
            for (const Turn& t : layer->turn) {
                if (t.frames != 0.0f || t.swings > 0) return true;
            }
            for (const Arc& a : layer->arc) {
                if (a.frames != 0 || a.forEver) return true;
            }
            const Zoom& z = layer->scale;
            if (z.frames != 0.0f || z.quake != 0.0f || z.breath != 0.0f) return true;
            if (layer->shakesWaited() || layer->custom.move) return true;
        }
    }
    return false;
}

}  // namespace

// AIR.exe 0x140358650.
AirEndRoll::AirEndRoll(Engine& engine) : AirEndRoll(engine, kAirFilms) {}

// CARTAGRA.exe 0x1403c7d00.
CartagraEndRoll::CartagraEndRoll(Engine& engine) : AirEndRoll(engine, kCartagraFilms) {}

PlanetEndRoll::PlanetEndRoll(Engine& engine) : AirEndRoll(engine, kPlanetFilms) {}

KousaiEndRoll::KousaiEndRoll(Engine& engine) : AirEndRoll(engine, {}) {}

AirEndRoll::AirEndRoll(Engine& engine, const std::array<uint64_t, 4>& films)
    : Task(*engine.tasks), engine_(engine), films_(films), list_(engine), overList_(engine) {
    rule(TaskRule::Selection) = true;         // +0xda7
    rule(TaskRule::NoSkipping) = true;        // +0xda8
    rule(TaskRule::NoLanguageChange) = true;  // +0xdbc
    cover_.skips = edges_.skips = true;       // the faders' +0x50
}

// Slot 1.
void AirEndRoll::beforeFibers() { halfFrame_ = static_cast<double>(static_cast<int32_t>(frame_ * 0.5)); }

// Slot 3: the credits go up; the last page leaves the screen at scrollEnd_.
void AirEndRoll::prepareDraw() {
    Task::prepareDraw();
    if (!shown_ || !(0.0 < frame_ - static_cast<double>(scrollFrom_))) return;
    int32_t all = 0;
    for (int32_t i = 0; i < pageCount_; ++i) {
        if (const auto& page = pages_[static_cast<size_t>(i)]) all += page->canvasHeight();
    }
    double way = static_cast<double>(height + all);
    const double now = ((frame_ - static_cast<double>(scrollFrom_)) * way) / static_cast<double>(scrollEnd_ - scrollFrom_);
    if (now <= way) way = now;
    for (int32_t i = 0; i < pageCount_; ++i) {
        if (const auto& page = pages_[static_cast<size_t>(i)]) page->place[0].y.put(static_cast<float>(static_cast<double>(height) - way));
    }
}

// Slot 11: MOVIE with one of these names starts this task, and the names get numbers as films have them (0x14035c0e0).
void AirEndRoll::init() {
    if (!identifyExe(*engine_.exe).knownBuild) fail("Luca System: the end roll's films can't be read from this build of the exe");
    for (const uint64_t address : films_) {
        const std::string name = engine_.exe->string(address);
        engine_.files->movieNumber(name);
        engine_.script().commands().filmTasks.emplace_back(name, this);
    }
}

// 0x14008c190.
void AirEndRoll::playFilm(const std::string& name, int32_t picture) {
    name_ = name;
    picture_ = picture != 0 ? picture : 65001;  // 0x14008c360
    if (!engine_.script().runsQuietly()) start();
}

void AirEndRoll::startFromScript(ScriptVm&) {
    if (!engine_.script().runsQuietly()) start();
}

// Slot 14.
void AirEndRoll::onStart() {
    Script& script = engine_.script();
    engine_.sound->voice(0).stop(0);  // 0x140f8ba90
    takesInput = true;
    engine_.tasks->findActive();
    shown_ = false;
    savedVolume_ = engine_.options->musicVolume;
    pageCount_ = 1;
    script.marks.windowBusy = 1;
    script.marks.filmRuns = true;
    script.stopSkipping();
    script.marks.skipAsked = false;
    Keys& keys = engine_.input->keys;
    keys.use(keys.held & (keys.of(Action::SkipWhileHeld) | bit(Key::Ctrl)));
    slept_ = running_ = false;
}

// Slot 56.
void AirEndRoll::onSleep() { slept_ = true; }

bool AirEndRoll::stillCovers() {
    return (cover_.state == Fader<int>::Rising && cover_.delay != 0.0f) || cover_.state == Fader<int>::Off;
}

bool AirEndRoll::covering() {
    cover_.look(engine_.motion, engine_.motionRules);
    return cover_.state == Fader<int>::Rising || cover_.state == Fader<int>::Falling ||
           (cover_.state == Fader<int>::Holding && cover_.length != 0.0f);
}

void AirEndRoll::hidePages() {
    for (int32_t i = 0; i < pageCount_; ++i) fadeOut(pages_[static_cast<size_t>(i)], 0);
}

// Slot 12.
void AirEndRoll::main() {
    Input& input = *engine_.input;
    SoundChannel& music = engine_.sound->music();
    cursorGoes_ = !(input.mouse.cursorMode == 0 && input.pointers.isMouse);
    input.setCursor(1);  // (left out while the program is closing)
    while (music.busy()) {
        music.stop(0);
        Fiber::yield();
    }
    shown_ = true;
    filmNumber_ = -1;
    if (const auto number = engine_.files->findMovie(name_)) filmNumber_ = *number;
    // The music gets the level a film of this name would have, through the options: 0x14050f81c.
    int32_t volume = static_cast<int32_t>(static_cast<float>(engine_.options->musicVolume));
    const std::vector<int>& levels = engine_.sound->settings.movieQuarterDb;
    if (filmNumber_ >= 0) {
        const size_t n = static_cast<size_t>(filmNumber_);
        volume = static_cast<int32_t>(quarterDbGain(n < levels.size() ? levels[n] : 0) * static_cast<float>(volume));
    }
    engine_.options->musicVolume =
        static_cast<int32_t>(static_cast<uint32_t>(volume) << 15) / optionsRulesFor(engine_.game, 0, 1).defaults.musicVolume;
    engine_.fillSettings();
    SoundChannel::Request request;  // id 0: AIR.exe plays nothing here (LUNARiA.exe has a piece of music)
    request.volume = 1.0f;
    music.play(request);
    musicFrame_ = 0.0;
    engine_.script().stopSkipping();

    withMusic_ = false;
    if (music.busy()) {
        withMusic_ = true;
        for (bool first = true;; first = false) {
            if (!first) Fiber::yield();
            if (!music.busy()) {
                withMusic_ = false;
                break;
            }
            if (0.0 < music.position()) break;
        }
    }
    running_ = true;
    stopped_ = false;
    int32_t top = 0;
    for (int32_t i = 0; i < pageCount_; ++i) {
        const auto& page = pages_[static_cast<size_t>(i)];
        if (!page) continue;
        page->show(0);
        page->setPlace((width - page->canvasWidth()) / 2, height);
        page->setPlace2(0, top);
        top += page->canvasHeight();
    }
    const bool covers = cover_.state == Fader<int>::Rising ? cover_.delay == 0.0f : cover_.state != Fader<int>::Off;
    if (covers) hidePages();
    scrollEnd_ = static_cast<int32_t>(static_cast<double>(scrollTo_) - musicFrame_);
    frame_ = kNotStarted;
    halfFrame_ = kNotStarted;
    if (covers) cover_.switchOff();

    Fiber beside;
    beside.create(kStack, [this] { timeline(); });
    for (bool first = true;; first = false) {
        const bool goesOn = stillCovers() || covering();
        if (!goesOn) break;
        if (!first) Fiber::yield();
        beside.run();
        if (static_cast<double>(end_) <= frame_ + musicFrame_) break;
        if (frame_ == kNotStarted) {
            frame_ = musicFrame_;
            startedAt_ = engine_.clock->now() - static_cast<double>(static_cast<int32_t>((musicFrame_ * 1000.0) / 59.939998626708984));
        } else {
            frame_ = ((engine_.clock->now() - startedAt_) * kFramesPerSecond) / 1000.0;
        }
        if (frame_ <= 0.0) frame_ = 0.0;
    }

    if (!cursorGoes_) {
        input.setCursor(0);
        input.pointers.isMouse = true;
    }
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        if (covering()) continue;
        if (cover_.state != Fader<int>::Off || !changes(list_)) break;
    }
    leave();
}

// The rest of slot 12.
void AirEndRoll::leave() {
    Script& script = engine_.script();
    Screen& screen = engine_.screen();
    screen.endOpening();
    screen.showPicture(picture_, 0);
    if (script.startedWithParents()) script.goOn();
    shown_ = false;
    engine_.options->musicVolume = savedVolume_;
    engine_.fillSettings();
    script.marks.windowBusy = 0;
    script.marks.filmRuns = false;
    if (script.startedWithParents() && script.context().textPending) {
        const Context& c = script.context();
        if (c.textNumber >= 0) engine_.scriptMachine().readFlags.mark(c.scriptNumber(), c.textNumber);
        script.lastNumber = script.lastScript = -1;
    }
}

// 0x140359800. The two clocks: the first film goes by whole frames, the others by half of them.
void AirEndRoll::timeline() {
    const auto is = [&](size_t film) { return films_[film] != 0 && sameFilm(name_, engine_.exe->string(films_[film])); };
    const auto until = [](const double& clock, double time) {
        while (clock < time) Fiber::yield();
    };
    const auto middle = [&](const PicturePointer<Image>& p) {
        if (p) p->setMiddle(width / 2, height / 2);
    };
    if (is(0)) {
        show(beside_[0], 270);
        middle(beside_[0]);
        until(frame_, 660.0);
        fadeOut(beside_[0], 270);
        until(frame_, 930.0);
        show(beside_[1], 210);
        until(frame_, 1200.0);
        fadeOut(beside_[1], 210);
        until(frame_, 13200.0);
        show(beside_[2], 180);
        until(frame_, 13680.0);
        fadeOut(beside_[2], 180);
    }
    const double& now = halfFrame_;
    if (is(1)) {
        until(now, 15.0);
        show(beside_[0], 240);
        middle(beside_[0]);
        until(now, 350.0);
        fadeOut(beside_[0], 120);
        until(now, 410.0);
        show(beside_[1], 70);
        until(now, 660.0);
        fadeOut(beside_[1], 70);
        until(now, 7447.0);
        show(beside_[2], 180);
        until(now, 7642.0);
        fadeOut(beside_[2], 180);
    }
    if (is(2)) {
        show(beside_[0], 300);
        middle(beside_[0]);
        until(now, 360.0);
        fadeOut(beside_[0], 240);
        until(now, 490.0);
        show(beside_[1], 120);
        until(now, 690.0);
        fadeOut(beside_[1], 100);
        until(now, 10245.0);
        show(beside_[3], 60);
        while (beside_[3] && beside_[3]->fades()) Fiber::yield();
        show(beside_[4], 240);
        until(now, 10620.0);
        if (beside_[3]) beside_[3]->drop();
        fadeOut(beside_[4], 180);
        until(now, 10710.0);
        show(beside_[2], 180);
        until(now, 10980.0);
        fadeOut(beside_[2], 240);
    }
    if (!is(3)) return;
    show(beside_[5], 240);
    if (beside_[5]) beside_[5]->setPlace(width / 2, height / 2 + 0x128);
    until(now, 202.0);
    fadeOut(beside_[5], 180);
    until(now, 307.0);
    show(beside_[0], 240);
    middle(beside_[0]);
    until(now, 562.0);
    fadeOut(beside_[0], 120);
    until(now, 622.0);
    show(beside_[1], 70);
    until(now, 712.0);
    fadeOut(beside_[1], 70);
    until(now, 5137.0);
    // Two pictures come down from above while they shrink from five times their size.
    for (const size_t i : {size_t{6}, size_t{7}}) {
        Image* const p = beside_[i].get();
        if (!p) continue;
        p->setScale(5.0f, 0, 0);
        p->setPlace(width / 2, height / 2 - 0x2ac);
        p->slideToY(height / 2 + 0x128);
        p->move[0].kind = 2;
        p->scale.set(engine_.motion, 1.1f, 1.1f, 0.0f, 0.0f, 0xff0, 0, 2, false, 0);
    }
    show(beside_[6], 1800);
    show(beside_[7], 300);
    edges_.fall(kFadeOut);
    until(now, 6457.0);
    if (beside_[7] && beside_[7]->visible && !beside_[7]->fadesOut()) beside_[7]->leavesAtEnd = true;
    fadeOut(beside_[7], 1200);
    until(now, 7357.0);
    fadeOut(beside_[6], 420);
    until(now, 7567.0);
    show(beside_[2], 180);
    until(now, 7627.0);
    fadeOut(beside_[2], 180);
}

// Slot 15: Cancel ends it at once; Decide and a tap only where the options or an earlier reading allow it.
void AirEndRoll::afterFibers() {
    if (!running_) return;
    Input& input = *engine_.input;
    if ((hasFocus() || engine_.game == LucaGame::SnowGlobe) && stillCovers()) {  // planetarian_SnowGlobe.exe 0x14036f4d0 doesn't ask
        bool ends = input.keys.isPressed(bits(Key::Cancel, Key::X));
        if (!ends) {
            Script& script = engine_.script();
            const Context& c = script.context();
            const bool may = !script.startedWithParents() ||
                             (c.textPending && mainTextRead(c)) ||
                             engine_.options->skipAll == 1;
            ends = (may && (input.keys.isPressed(bit(Key::Decide)) || input.pointers.tapped(0))) || slept_;
        }
        if (ends) {
            cover_.put(255);
            cover_.rise(kFadeOut);
            engine_.sound->music().stop(kFadeOut);
            stopped_ = true;
        }
    }
    if ((input.mouse.cursorMode == 0 && input.pointers.isMouse) || (input.mouse.moved && !input.mouse.ignorePosition)) cursorGoes_ = false;
    // (SetThreadExecutionState(2): the display stays on. The host's business.)
}

// Slot 18: steps 1 and 5 of AIR.exe.
void AirEndRoll::draw(DrawStep step) {
    Canvas& canvas = *engine_.canvas;
    const float w = static_cast<float>(width);
    const auto alphaOf = [&](Fader<int>& fader) {
        fader.look(engine_.motion, engine_.motionRules);
        return static_cast<uint32_t>(std::min(fader.value(), 0xff)) << 24;
    };
    if (step == DrawStep::Scene) {
        if (!shown_) return;
        list_.draw();
        if (const uint32_t dark = alphaOf(edges_); edges_.value() != 0) {
            canvas.fillRectAtTask(0.0f, 0.0f, w, static_cast<float>(kEdge), {dark, dark, 0, 0}, kModeNormal);
            canvas.fillRectAtTask(0.0f, static_cast<float>(height - kEdge), w, static_cast<float>(kEdge), {0, 0, dark, dark}, kModeNormal);
        }
        overList_.draw();
    } else if (step == DrawStep::SceneTop) {
        if (const uint32_t dark = alphaOf(cover_); cover_.value() != 0) {
            canvas.fillRectAtTask(0.0f, 0.0f, w, static_cast<float>(height), dark, kModeNormal);
        }
    }
}

}  // namespace nyan::luca
