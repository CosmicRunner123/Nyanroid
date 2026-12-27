#include "nyan/luca/tasks/scenario_select.hpp"

#include <algorithm>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

// Addresses without a name are AIR.exe's: no other game opens this page.

namespace {

constexpr int kBackground = 60041, kFront = 60042, kEntries = 60043;  // pictures, 0xea89 and on

// What the player has seen: the first scenario's three ways, the second scenario, the third one.
constexpr std::array<int32_t, 3> kWaysSeen = {12073, 12074, 12075};
constexpr int32_t kSecondSeen = 12076;
constexpr int32_t kThirdSeen = 12077;
constexpr EngineVar kScenarioChosen{26001};  // the script knows by it that it was begun here

// Where the exe has the scripts' names (0x1403132fc to 0x14031332d).
constexpr std::array<uint64_t, ScenarioSelect::kScenarios> kScriptNames = {0x140495978, 0x140495988, 0x140495980, 0x140495990};
// The colour each begins with: 65000 white, 65001 black (0x140460298).
constexpr std::array<int32_t, ScenarioSelect::kScenarios> kStartColours = {65000, 65000, 65001, 65000};

constexpr int kBackHint = 1;
constexpr uint64_t kBackKeys = 0x4000;             // the hint's picture
constexpr uint64_t kBack = 0x4000000004000;        // X and the pad's B, not Escape
constexpr int kCloseSound = 2;                     // of SYSSE.PAK
constexpr int kCoverFrames = 60;                   // the white over the page goes and comes
constexpr int kUnderFrames = 30;                   // the same of the shades a scene has left
constexpr int kBeginFrames = 120;
constexpr double kBeginWait = 120.0;               // 0x14049ce68
constexpr int kItemHeight = 70;

Engine& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: a choice of scenarios without a task list");
    return engine;
}

// A shade over everything that is still there makes room for the same one under the menus, and is off itself.
void handOver(const Services& services, Fader<int>& over, Fader<int>& under) {
    over.look(services.motion, services.motionRules);
    if (over.value() == 0) return;
    if (over.state != Fader<int>::Off && (over.state != Fader<int>::Rising || over.delay == 0.0f)) over.switchOff();
    under.put(255);
}

void fallFromNow(const Services& services, Fader<int>& fader, int frames) {
    fader.look(services.motion, services.motionRules);
    if (fader.value() != 0) fader.fall(frames);
}

// Kanon.exe 0x14003d890, only for one that moves.
void finishNow(TaskOffsets::Fade& fade) {
    if (!fade.fader.busy()) return;
    if (fade.stepsWhenAsked) fade.step();
    fade.fader.finish();
}

std::string narrow(const std::u16string& name) {
    std::string out;
    for (const char16_t c : name) out += static_cast<char>(c);
    return out;
}

}  // namespace

ScenarioSelect::ScenarioSelect(Engine& engine)
    : ExtraBase(checked(engine)),
      engine_(engine),
      render_(engine),
      pictures_(engine),
      itemPictures_(engine),
      list_(engine),
      hints_(engine) {}

// AIR.exe 0x140312ad0.
void ScenarioSelect::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    for (const int picture : {kBackground, kFront, kEntries}) files.add(FileKind::Images, picture);
}

// AIR.exe 0x140312be0.
void ScenarioSelect::onStart() {
    takesInput = true;
    tasks().findActive();
    script_.clear();
    ready_ = false;
    chosen_ = busy_ = false;
}

void ScenarioSelect::queueFiles() {
    ExtraBase::queueFiles();
    for (FiberTask* child : children()) child->queueFiles();
}

void ScenarioSelect::requestFiles() {
    ExtraBase::requestFiles();
    for (FiberTask* child : children()) child->requestFiles();
}

// AIR.exe 0x140312c30, 0x14006c690. (The movie it also asks for, [0x14057d520], is never there: nothing writes that pointer.)
void ScenarioSelect::beforeFibers() {
    if (hasFocus() && !scenePlaying() && slide_.state == SlideScreen::Resting && !busy_ && !chosen_) {
        engine_.languageIndicator().nextLanguage(false);
    } else {
        list_.begins = true;
    }
}

// The head of AIR.exe 0x140312c80. (The switch 0x14057d584 for developers makes it all four.)
int ScenarioSelect::reached() {
    if (stage->variable(kThirdSeen) != 0) return 4;
    if (stage->variable(kSecondSeen) != 0) return 3;
    for (const int32_t way : kWaysSeen) {
        if (stage->variable(way) == 0) return 1;
    }
    return 2;
}

// AIR.exe 0x140312c80 with the tables 0x14049d390 to 0x14049d910, and 0x140314760.
ScenarioSelect::Place ScenarioSelect::place(int index, int count, Language language) {
    static constexpr int kX[kScenarios][kScenarios] = {{500, 0, 0, 0}, {500, 502, 0, 0}, {500, 502, 500, 0}, {500, 502, 500, 500}};
    static constexpr int kY[kScenarios][kScenarios] = {{211, 0, 0, 0}, {164, 268, 0, 0}, {107, 211, 315, 0}, {60, 164, 268, 372}};
    Place at;
    at.x = kX[count - 1][index];
    at.y = kY[count - 1][index];
    int width = 280;
    if (index == 3 && language == Language::English) {  // a longer name
        width = 390;
        at.x = 444;
    }
    const auto cell = [&](int row) {
        return ItemCut{static_cast<int16_t>(index * 282 + 1), static_cast<int16_t>(row), static_cast<int16_t>(width), kItemHeight};
    };
    at.normal = cell(1);
    at.over = cell(73);
    at.pressed = cell(145);
    return at;
}

// In AIR.exe 0x140314760.
int ScenarioSelect::fadingAlpha(float left) { return left < 0.0f ? 0 : static_cast<int>((left * 255.0f) / 120.0f); }

// The first part of AIR.exe 0x140312c80. The exe also opens two pictures of the pages' common look (0x14007c5b0), which nobody
// shows here, and sets up four rows of hints, of which only one gets a hint.
void ScenarioSelect::openPictures() {
    hints_.setUp(GuideButtons::kRight);
    hints_.add(kBackHint, kBackKeys, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
    count_ = reached();

    Image* const background = pictures_.open(kBackground);
    background_ = background ? pictures_.track(*background) : PicturePointer<Image>();
    if (background) background->show(0);
    Image* const front = pictures_.open(kFront);
    front_ = front ? pictures_.track(*front) : PicturePointer<Image>();
    if (front) front->show(0);
    Image* const entries = itemPictures_.open(kEntries);
    entries_ = entries ? itemPictures_.track(*entries) : PicturePointer<Image>();
}

void ScenarioSelect::addEntries() {
    const LucaExe exe = engine_.exe ? identifyExe(*engine_.exe) : LucaExe{};
    if (!exe.knownBuild || exe.game != LucaGame::Air) fail("Luca System: the scenarios' names can't be read from this build of the exe");
    ItemSelect::Page& page = list_.addPage();
    for (int i = 0; i < count_; ++i) {
        const Place at = place(i, count_, engine_.language);
        Image* const cells = entries_.get();
        ItemSelect::Item& item = page.add(at.x, at.y, cells, at.normal, cells, at.over, cells, at.pressed);
        const std::string name = engine_.exe->string(kScriptNames[static_cast<size_t>(i)]);
        item.choice.text[0] = utf8ToUtf16(name);
        item.usable = !name.empty() && engine_.scriptMachine().scripts().numberOf(name) > 0;
        item.onPrepareDraw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { placeItem(one, cursor); };
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawItem(one, cursor); };
    }
    list_.hoverOnly = 1;
    list_.pageAt(0)->glowPeriod = 0.0f;
    list_.enter();
}

// AIR.exe 0x140314760: the language may have changed, and with it the width of the last entry.
void ScenarioSelect::placeItem(ItemSelect::Item& item, const ItemSelect::Cursor& cursor) {
    const int alpha = chosen_ && item.index != cursor.item ? fadingAlpha(left_) : 255;
    item.alpha.put(alpha);
    item.greyAlpha.put(alpha / 2);
    const Place at = place(item.index, count_, engine_.language);
    item.placeX.put(static_cast<float>(at.x));
    item.placeY.put(static_cast<float>(at.y));
    item.x = static_cast<float>(at.x);
    item.y = static_cast<float>(at.y);
    item.width = static_cast<float>(at.normal.w);
    item.height = static_cast<float>(at.normal.h);
    const auto cut = [](Image* picture, const ItemCut& part) {
        if (picture) picture->setSource(part.x, part.y, part.w, part.h);
    };
    cut(item.normal, at.normal);
    cut(item.over, at.over);
    cut(item.pressed, at.pressed);
}

// AIR.exe 0x140314b80.
void ScenarioSelect::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    AskedFader<int>& fader = item.usable ? item.alpha : item.greyAlpha;
    const int alpha = fader.now(engine_) * item.page->drawnAlpha / 255;
    if (!item.normal || !item.over || !item.pressed) return;
    if (item.index != cursor.item) {
        item.normal->drawPlain(alpha);
        return;
    }
    item.pressed->drawPlain(alpha);
    item.over->drawPlain(list_.glow(cursor) * alpha / 255);
}

// AIR.exe 0x1403136f7 to 0x140313984: the scenario has ended, or it was left for the title.
void ScenarioSelect::comeFromScene() {
    handOver(engine_, stage->black(), engine_.app().blackUnderMenus());
    handOver(engine_, stage->white(), engine_.app().whiteUnderMenus());
    while (engine_.saveDataMan().startedWithParents() || engine_.dialog().startedWithParents() || engine_.saveLoad().startedWithParents()) {
        Fiber::yield();
    }
    setMode(0);
    fallFromNow(engine_, engine_.app().blackUnderMenus(), kUnderFrames);
    fallFromNow(engine_, engine_.app().whiteUnderMenus(), kUnderFrames);
    engine_.titleMenu().pageBehind = nullptr;
}

// The page has faded in: from here on it stands as if it had slid in, so that it can be pulled down.
void ScenarioSelect::opened() {
    slide_.slideIn(0);
    // AIR.exe 0x1400772b0, twice.
    for (size_t pair = 0; pair < 2; ++pair) {
        finishNow(slide_.mover->x[pair]);
        finishNow(slide_.mover->y[pair]);
    }
    slide_.step(true);
    render_.hide();
}

// AIR.exe 0x140313c3c to 0x140313c80.
bool ScenarioSelect::closeAsked() {
    if (mode() >= 1) return false;
    if (engine_.input->keys.isPressed(kBack)) return true;
    if (hints_.pressed(kBackHint)) return true;
    return engine_.input->mouse.right.clicked();
}

// AIR.exe 0x140313d00 to 0x1403142a5. Doesn't come back.
void ScenarioSelect::begin() {
    const ItemSelect::Choice& choice = list_.choice();
    const int index = list_.cursorItem();
    script_ = narrow(choice.text[0]);
    while (list_.running || list_.inCallback) Fiber::yield();
    if (Image* front = front_.get()) front->fadeOut(kBeginFrames);
    chosen_ = true;
    left_ = static_cast<float>(kBeginWait - engine_.clock->units());
    while (0.0f < left_) {
        Fiber::yield();
        left_ = static_cast<float>(static_cast<double>(left_) - engine_.clock->units());
    }
    engine_.script().startColour = kStartColours[static_cast<size_t>(std::max(index, 0))];
    SceneCall call;
    call.variable = kScenarioChosen.number;
    call.value = 1;
    call.script = script_;
    call.forGood = true;
    call.mayBeSaved = true;
    call.fadeFrames = kBeginFrames;
    playScene(call);
}

// AIR.exe 0x1403142b7 on.
void ScenarioSelect::leave() {
    list_.stop();
    busy_ = true;
    cover_.put(255);
    cover_.rise(kCoverFrames);
    while (cover_.moving(engine_)) Fiber::yield();

    slide_.slideOut();
    if (!engine_.input->pointers.pullsDown()) {
        // Nobody pulls it: it fades out where it is. (With a place in 0x14051b788, where an icon of the system menu was that
        // it came from, it would shrink into that; the title sets none.)
        render_.take(*this, true, false);
        render_.show(0);
        render_.fadeOut(engine_.style->saveFadeFrames);
        slide_.unlink();
    }
    while (slide_.step(true)) Fiber::yield();
    while (render_.fading()) Fiber::yield();
    render_.drop();
    busy_ = false;
    last_ = list_.where();
}

void ScenarioSelect::main() {
    if (!stage) fail("Luca System: a page without a stage");
    openPictures();
    addEntries();
    slide_.mayBePulled = false;
    engine_.clock->countNextAsOne();
    ready_ = true;
    busy_ = true;
    cover_.put(255);
    if (mode() == 1) comeFromScene();
    list_.start();

    bool first = true;
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state == SlideScreen::SlidingOut || slide_.state == SlideScreen::SlidingBack) break;  // pulled off the screen
            continue;
        }
        if (!render_.there()) {
            // Its first frame. (The zoom from an icon of the system menu, 0x14051b788, isn't for a page of the title.)
            render_.take(*this, true);
            render_.show(engine_.style->saveFadeFrames);
            continue;
        }
        if (render_.fading()) {
            render_.take(*this, false);
            continue;
        }
        if (render_.shown()) opened();
        if (first) {
            engine_.titleMenu().retakePicture(false);
            cover_.fall(kCoverFrames);
            while (cover_.moving(engine_)) Fiber::yield();
            first = busy_ = false;
        }
        hints_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided == ItemSelect::kNothing) {
            if (closeAsked()) break;
            continue;
        }
        begin();
        leave();
        return;
    }
    engine_.sound->system().play({.id = kCloseSound, .mode = -1});
    leave();
}

// AIR.exe 0x1403149e0. (Before the hints the exe draws a band of the pages' common look, when it was opened without a mode;
// this page has none, so that nothing is seen.)
void ScenarioSelect::draw(DrawStep step) {
    const bool intoRender = engine_.canvas->drawingRender();
    if (step == DrawStep::Menu) {
        if (!intoRender && render_.shown()) render_.draw(255);
        return;
    }
    if (step != DrawStep::Scene || (!intoRender && render_.shown())) return;
    if (ready_) {
        pictures_.draw();
        list_.draw(255);
        // The hints are as faint as the front picture was drawn.
        const int alpha = front_ ? static_cast<int>(front_->params.color[0] >> 24) : 0;
        hints_.draw(alpha);
    }
    if (const int cover = cover_.now(engine_); cover != 0) {
        const uint32_t color = static_cast<uint32_t>(cover > 255 ? 255 : cover) << 24 | 0xffffff;
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), color, kModeNormal);
    }
}

// AIR.exe 0x140314b60.
void ScenarioSelect::onEnd() { render_.drop(); }

}  // namespace nyan::luca
