#include "nyan/luca/tasks/harmonia_end_roll.hpp"

#include <algorithm>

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
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/scene_stage.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

// Every address here is HarmoniaFHD.exe's.

namespace {

constexpr uint64_t kFilm = ExeImage::kHere | 0x140487e18;
constexpr int kTitle = 0x62a6, kPageOne = 0x62a8, kPageTwo = 0x62aa, kLast = 0x62ad;  // all but the title: one more in another language
constexpr int kLastFile = 0x62ae;
constexpr int kMusic = 0x186b8, kFirstMusic = 100000;
constexpr int kScrollFrom = 1652, kScrollTo = 0x1ef0, kEnd = 0x206a;
constexpr double kFramesPerSecond = 59.94;
constexpr double kTitleStays = 68.0;    // 0x14048c210: the names go up so far before the title goes along
constexpr float kMusicPart = 0.6875f;   // 0x14048bfa0
constexpr int kFadeOut = 60;
constexpr int kGroups = 8;
constexpr int kEndingSeen = 0x2ee1;     // 12001
constexpr size_t kStack = 0x100000;  // CreateFiber(0): the exe's own size, 1 MB

bool changes(const ImageList& list) {
    for (const auto& node : list.nodes()) {
        const Image* const image = node->image();
        if (!image || image->stateNow() == -1 || !image->visible) continue;
        if (image->alpha.state == Fader<int>::Rising && image->alpha.delay != 0.0f) continue;
        if (image->alpha.edgeLength != 0.0f || image->gliding()) return true;
        if (image->cells.loop == 0 && image->cells.first != image->cells.last) return true;
    }
    return false;
}

}  // namespace

HarmoniaEndRoll::HarmoniaEndRoll(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::NoSkipping) = true;    // +0xda8
    white_.skips = cover_.skips = true;   // the faders' +0x50
}

void HarmoniaEndRoll::init() {
    if (!identifyExe(*engine_.exe).knownBuild) fail("Luca System: the end roll's film can't be read from this build of the exe");
    const std::string name = engine_.exe->string(kFilm);
    engine_.files->movieNumber(name);
    engine_.script().commands().filmTasks.emplace_back(name, this);
}

void HarmoniaEndRoll::playFilm(const std::string& name, int32_t picture) {
    name_ = name;
    picture_ = picture != 0 ? picture : 65001;
    if (!engine_.script().runsQuietly()) start();
}

void HarmoniaEndRoll::startFromScript(ScriptVm&) {
    if (!engine_.script().runsQuietly()) start();
}

void HarmoniaEndRoll::listFiles(FileList& files) { listFilmFiles(files, name_); }

void HarmoniaEndRoll::listFilmFiles(FileList& files, const std::string&) {
    for (int id = kTitle; id <= kLastFile; ++id) files.add(FileKind::Images, id);
    files.add(FileKind::Music, kMusic);
}

void HarmoniaEndRoll::onStart() {
    Script& script = engine_.script();
    engine_.sound->voice(0).stop(0);
    takesInput = true;
    engine_.tasks->findActive();
    shown_ = false;
    savedVolume_ = engine_.options->musicVolume;
    script.marks.windowBusy = 1;
    script.marks.filmRuns = true;
    script.stopSkipping();
    script.marks.skipAsked = false;
    Keys& keys = engine_.input->keys;
    keys.use(keys.held & (keys.of(Action::SkipWhileHeld) | bit(Key::Ctrl)));
    slept_ = running_ = false;
    script.setVariable(0x6597, 0);
}

bool HarmoniaEndRoll::stillCovers() {
    return (cover_.state == Fader<int>::Rising && cover_.delay != 0.0f) || cover_.state == Fader<int>::Off;
}

bool HarmoniaEndRoll::covering() {
    cover_.look(engine_.motion, engine_.motionRules);
    return cover_.busy();
}

void HarmoniaEndRoll::prepareDraw() {
    Task::prepareDraw();
    if (!shown_ || !(0.0 < frame_ - static_cast<double>(scrollFrom_))) return;
    int32_t all = 0;
    for (const auto& page : pages_) {
        if (page) all += page->canvasHeight();
    }
    const double whole = static_cast<double>(height + all);
    const double way =
        std::min(whole, ((frame_ - static_cast<double>(scrollFrom_)) * whole) / static_cast<double>(scrollEnd_ - scrollFrom_));
    for (const auto& page : pages_) {
        if (page) page->place[0].y.put(static_cast<float>(static_cast<double>(height) - way));
    }
    if (kTitleStays < way && title_) title_->place[1].y.put(static_cast<float>(-(way - kTitleStays)));
}

void HarmoniaEndRoll::main() {
    Input& input = *engine_.input;
    Script& script = engine_.script();
    SoundChannel& music = engine_.sound->music();
    if (!stillCovers()) cover_.switchOff();
    cursorGoes_ = !(input.mouse.cursorMode == 0 && input.pointers.isMouse);
    input.setCursor(1);
    white_.put(255);
    if (script.startedWithParents()) {
        SceneStage& stage = engine_.stage();
        stage.initScene(kGroups);
        stage.commitScene();
    }
    while (music.busy()) {
        music.stop(0);
        Fiber::yield();
    }
    scrollFrom_ = kScrollFrom;
    scrollTo_ = kScrollTo;
    end_ = kEnd;
    const int other = static_cast<int>(engine_.language) != 0 ? 1 : 0;
    const auto open = [&](int id) {
        Image* const image = list_.open(id);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    title_ = open(kTitle);
    pages_[0] = open(kPageOne + other);
    pages_[1] = open(kPageTwo + other);
    last_ = open(kLast + other);
    shown_ = true;
    filmNumber_ = -1;
    if (const auto number = engine_.files->findMovie(name_)) filmNumber_ = *number;
    // The music is played at 11/16 of the options' level, and with what a film of this name would have on top.
    int32_t volume = static_cast<int32_t>(static_cast<float>(engine_.options->musicVolume) * kMusicPart);
    const std::vector<int>& levels = engine_.sound->settings.movieQuarterDb;
    if (filmNumber_ >= 0) {
        const size_t n = static_cast<size_t>(filmNumber_);
        volume = static_cast<int32_t>(quarterDbGain(n < levels.size() ? levels[n] : 0) * static_cast<float>(volume));
    }
    engine_.options->musicVolume =
        static_cast<int32_t>(static_cast<uint32_t>(volume) << 15) / optionsRulesFor(engine_.game, 0, 1).defaults.musicVolume;
    engine_.fillSettings();
    SoundChannel::Request request;
    request.id = kMusic;
    request.volume = 1.0f;
    music.play(request);
    engine_.systemData().hearMusic(kMusic - kFirstMusic);
    musicFrame_ = 0.0;
    script.stopSkipping();

    // Until it sounds, or doesn't.
    for (bool first = true; music.busy(); first = false) {
        if (!first) Fiber::yield();
        if (!music.busy() || 0.0 < music.position()) break;
    }
    running_ = true;
    stopped_ = false;
    int32_t top = 0;
    for (const auto& page : pages_) {
        if (!page) continue;
        page->show(0);
        page->setPlace((width - page->canvasWidth()) / 2, height);
        page->setPlace2(0, top);
        top += page->canvasHeight();
    }
    if (!stillCovers()) {
        for (const auto& page : pages_) {
            if (page) page->fadeOut(0);
        }
    }
    scrollEnd_ = static_cast<int32_t>(static_cast<double>(scrollTo_) - musicFrame_);
    frame_ = kNotStarted;
    if (!stillCovers()) cover_.switchOff();

    bool ended = false;
    Fiber beside;
    beside.create(kStack, [&] {
        timeline();
        ended = true;
    });
    for (bool first = true;; first = false) {
        const bool goesOn = stillCovers() || covering();
        if (!first && goesOn) Fiber::yield();
        if (!goesOn) break;
        if (!ended) beside.run();
        if (static_cast<double>(end_) <= frame_ + musicFrame_ && ended) break;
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
        if (music.busy() || covering() || changes(list_)) continue;
        break;
    }
    leave();
}

// The rest of slot 11.
void HarmoniaEndRoll::leave() {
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
    script.setVariable(kEndingSeen, 1);
}

void HarmoniaEndRoll::timeline() {
    const auto until = [&](double frame) {
        while (frame_ < frame) Fiber::yield();
    };
    until(300.0);
    white_.fall(240);
    until(740.0);
    if (title_) {
        const int cx = static_cast<int>(title_->width) / 2, cy = static_cast<int>(title_->height) / 2;
        title_->show(300);
        title_->setPlace((width - static_cast<int>(title_->width)) / 2, (height - static_cast<int>(title_->height)) / 2);
        title_->setScale(1.8f, cx, cy);
        title_->scale.set(engine_.motion, 1.0f, 1.0f, static_cast<float>(cx), static_cast<float>(cy), 300, 4, 0, false, 0);
        title_->setMiddle(width / 2, height / 2);
        title_->place[1].y.put(0.0f);
    }
    until(7905.0);
    if (last_) {
        last_->setPlace((width - static_cast<int>(last_->width)) / 2, (height - static_cast<int>(last_->height)) / 2);
        last_->show(195);
    }
    const double since = engine_.clock->counter();
    while (frame_ < static_cast<double>(end_) || engine_.clock->counter() - since < 600.0) Fiber::yield();
    if (!last_) return;
    if (last_->visible && !last_->fadesOut()) last_->fadeOut(150);
    while (last_->stateNow() != -1 && last_->alpha.edgeLength != 0.0f && last_->visible) Fiber::yield();
}

// Cancel ends it at once; Decide and a tap only after it was seen to its end, or where the options skip what is unread. Not while the
// dialog is open.
void HarmoniaEndRoll::afterFibers() {
    if (!running_) return;
    Input& input = *engine_.input;
    if (!engine_.stage().dialog().startedWithParents() && stillCovers()) {
        bool ends = input.keys.isPressed(bits(Key::Cancel, Key::X));
        if (!ends) {
            const bool may = engine_.script().variable(kEndingSeen) != 0 || engine_.options->skipAll == 1;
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
}

void HarmoniaEndRoll::draw(DrawStep step) {
    if (step == DrawStep::Scene) {
        if (shown_) list_.draw();
        return;
    }
    if (step != DrawStep::SceneOver) return;
    const auto fill = [&](Fader<int>& fader, uint32_t color) {
        fader.look(engine_.motion, engine_.motionRules);
        if (fader.value() == 0) return;
        const uint32_t alpha = static_cast<uint32_t>(std::min(fader.value(), 0xff)) << 24;
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), alpha | color, kModeNormal);
    };
    fill(white_, 0xffffff);
    fill(cover_, 0);
}

}  // namespace nyan::luca
