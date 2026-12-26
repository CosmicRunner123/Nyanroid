#include "nyan/luca/tasks/lunaria_end_roll.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

namespace {

constexpr int kFirstPage = 0x639d;  // every other picture from here on
constexpr int kLastFile = 0x63df;
constexpr int kMusic = 0x186bb;
constexpr int kFirstMusic = 100000;  // [0x140f9d3a4]: the archive's numbers begin behind it
constexpr int kScrollFrom = 0x92784, kScrollTo = 0x32dc, kEnd = 0x3652;

constexpr double kFramesPerSecond = 59.94;  // 0x1404a28d0
constexpr int kPageFade = 60;
constexpr int kFadeOut = 60;         // when the player ends it
constexpr int kFadeAtEnd = 120;      // when it ends by itself
constexpr int kSceneFades = 900;
constexpr size_t kStack = 0x100000;  // CreateFiber(0): the exe's own size, 1 MB

// A page stands for 5 s, and the next one comes a second after it began to go. The last one comes 800 ms later than that. In the
// exe every line is written out (0x140359c10).
constexpr std::array<LunariaEndRoll::Turn, LunariaEndRoll::kTurns> kPageTurns = [] {
    std::array<LunariaEndRoll::Turn, LunariaEndRoll::kTurns> turns{};
    for (int page = 0; page < LunariaEndRoll::kPages; ++page) {
        const bool last = page == LunariaEndRoll::kPages - 1;
        turns[static_cast<size_t>(2 * page)] = {page, last ? 217800 : 19000 + 6000 * page, true};
        if (!last) turns[static_cast<size_t>(2 * page + 1)] = {page, 24000 + 6000 * page, false};
    }
    return turns;
}();

// What LUNARiA.exe 0x1401352d0 asks of a list: does a picture appear, go, move or change its cells for ever? The slow wave and
// what restless() asks beyond that don't count.
bool changes(const ImageList& list) {
    for (const auto& node : list.nodes()) {
        if (const Image* const image = node->image(); image && image->stateNow() != -1 && image->visible &&
                                                      (image->alpha.state != Fader<int>::Rising || image->alpha.delay == 0.0f)) {
            if (image->alpha.edgeLength != 0.0f || image->gliding()) return true;
            if (image->cells.loop == 0 && image->cells.first != image->cells.last) return true;
        }
        if (const Layer* const layer = node->layer()) {
            for (const nyan::luca::Turn& t : layer->turn) {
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

// LUNARiA.exe 0x140358bd0.
LunariaEndRoll::LunariaEndRoll(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    cover_.skips = true;  // LUNARiA.exe 0x141782218
    rule(TaskRule::Selection) = true;         // +0xda7
    rule(TaskRule::NoSkipping) = true;        // +0xda8
    rule(TaskRule::NoLanguageChange) = true;  // +0xdbc
}

std::span<const LunariaEndRoll::Turn, LunariaEndRoll::kTurns> LunariaEndRoll::turns() { return kPageTurns; }

// Slot 3: the credits would go up, see the header.
void LunariaEndRoll::prepareDraw() {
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

// Slot 38, as every task that stands for a film has it.
void LunariaEndRoll::startFromScript(ScriptVm&) {
    if (!engine_.script().runsQuietly()) start();
}

// 0x14008b6a0.
void LunariaEndRoll::playFilm(const std::string& name, int32_t picture) {
    name_ = name;
    picture_ = picture != 0 ? picture : 65001;
    if (!engine_.script().runsQuietly()) start();
}

// Slots 31 and 84. Files that don't exist are left out by who reads the list. (0x1405b9270, tasks that draw in a picture's
// place, is always empty.)
void LunariaEndRoll::listFiles(FileList& files) { listFilmFiles(files, name_); }

void LunariaEndRoll::listFilmFiles(FileList& files, const std::string&) {
    for (int id = kFirstPage; id <= kLastFile; ++id) files.add(FileKind::Images, id);
}

// Slot 14.
void LunariaEndRoll::onStart() {
    Script& script = engine_.script();
    engine_.sound->voice(0).stop(0);  // 0x140f86d10
    takesInput = true;
    engine_.tasks->findActive();
    shown_ = false;
    savedVolume_ = engine_.options->musicVolume;
    pageCount_ = kPages;
    script.marks.windowBusy = 1;
    script.marks.filmRuns = true;
    script.stopSkipping();
    script.marks.skipAsked = false;
    Keys& keys = engine_.input->keys;
    keys.use(keys.held & (keys.of(Action::SkipWhileHeld) | bit(Key::Ctrl)));
    slept_ = running_ = false;
    script.context().notAtEnd = false;  // 0x141564c19
}

// Slot 56.
void LunariaEndRoll::onSleep() { slept_ = true; }

bool LunariaEndRoll::stillCovers() {
    return (cover_.state == Fader<int>::Rising && cover_.delay != 0.0f) || cover_.state == Fader<int>::Off;
}

bool LunariaEndRoll::covering() {
    cover_.look(engine_.motion, engine_.motionRules);
    return cover_.state == Fader<int>::Rising || cover_.state == Fader<int>::Falling ||
           (cover_.state == Fader<int>::Holding && cover_.length != 0.0f);
}

// Slot 12.
void LunariaEndRoll::main() {
    Input& input = *engine_.input;
    SoundChannel& music = engine_.sound->music();
    cursorGoes_ = !(input.mouse.cursorMode == 0 && input.pointers.isMouse);
    input.setCursor(1);  // (left out while the program is closing)
    while (music.busy()) {
        music.stop(0);
        Fiber::yield();
    }
    scrollFrom_ = kScrollFrom;
    scrollTo_ = kScrollTo;
    end_ = kEnd;
    engine_.systemData().hearMusic(kMusic - kFirstMusic);
    for (int i = 0; i < kPages; ++i) {
        Image* const page = list_.open(kFirstPage + 2 * i);
        pages_[static_cast<size_t>(i)] = page ? list_.track(*page) : PicturePointer<Image>();
    }
    shown_ = true;
    // (+0x1a90, the film's number, stays -1.) The music's level is the options' over the usual one.
    engine_.options->musicVolume = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int32_t>(static_cast<float>(engine_.options->musicVolume))) << 15) /
                                   optionsRulesFor(engine_.game, 0, 1).defaults.musicVolume;
    engine_.fillSettings();
    SoundChannel::Request request;
    request.id = kMusic;
    request.volume = 1.0f;
    music.play(request);
    musicFrame_ = 0.0;
    engine_.script().stopSkipping();
    // INIT for the scene's pictures and a DRAW of 900 frames, which the script's records don't hear of.
    Screen& screen = engine_.screen();
    screen.initPicture(0, -1);
    screen.startDraw(kSceneFades, 0, -1, -1, -1, false);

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
    for (int32_t i = 0; i < pageCount_; ++i) {
        if (const auto& page = pages_[static_cast<size_t>(i)]) page->fadeOut(0);
    }
    scrollEnd_ = static_cast<int32_t>(static_cast<double>(scrollTo_) - musicFrame_);
    frame_ = kNotStarted;
    startedAt_ = engine_.clock->now() - 0.0;
    if (!stillCovers()) cover_.switchOff();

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

    if (stillCovers()) {
        cover_.put(255);
        cover_.rise(kFadeAtEnd);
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
void LunariaEndRoll::leave() {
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

// 0x140359c10.
void LunariaEndRoll::timeline() {
    for (const Turn& turn : kPageTurns) {
        while (engine_.clock->now() - startedAt_ < static_cast<double>(turn.time)) Fiber::yield();
        const auto& page = pages_[static_cast<size_t>(turn.page)];
        if (!page) continue;
        if (turn.comes) page->show(kPageFade);
        else page->fadeOut(kPageFade);
    }
}

// Slot 15: Cancel ends it at once; Decide and a tap only where the options or an earlier reading allow it.
void LunariaEndRoll::afterFibers() {
    if (!running_) return;
    Input& input = *engine_.input;
    if (hasFocus() && stillCovers()) {
        bool ends = input.keys.isPressed(bits(Key::Cancel, Key::X));
        if (!ends) {
            Script& script = engine_.script();
            const Context& c = script.context();
            const bool may = !script.startedWithParents() ||
                             (c.textPending && engine_.scriptMachine().readFlags.isRead(c.scriptNumber(), c.textNumber)) ||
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

// Slot 18.
void LunariaEndRoll::draw(DrawStep step) {
    if (step == DrawStep::Scene) {
        if (shown_) list_.draw();
    } else if (step == DrawStep::SceneTop) {
        cover_.look(engine_.motion, engine_.motionRules);
        if (cover_.value() == 0) return;
        const uint32_t dark = static_cast<uint32_t>(std::min(cover_.value(), 0xff)) << 24;
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), dark, kModeNormal);
    }
}

}  // namespace nyan::luca
