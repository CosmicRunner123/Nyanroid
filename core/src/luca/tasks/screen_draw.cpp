// The scenario's picture, part two: how it is drawn, the old side of a change, and the questions the script asks about it.
// Kanon.exe 0x1401eb260 to 0x1401f02c0 (class cScreen, object 0x1412aa1a0), with CARTAGRA.exe's, LUNARiA.exe's and AIR.exe's
// partners compared function by function. private/docs/luca-trace/tasks-screen-draw.md has the table.

#include "nyan/luca/tasks/screen.hpp"

#include <algorithm>
#include <string>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/pak_archive.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr EngineVar kVarOldPictureMoves2{26046};  // CARTAGRA.exe: as kVarOldPictureMoves
constexpr EngineVar kVarFilmsGoOn{30025};         // CARTAGRA.exe: the scenario's picture is drawn under a film
constexpr uint32_t kOpaqueBlack = 0xff000000, kOpaqueWhite = 0xffffffff;

// A picture that is there and to be seen: not hidden, and not still waiting to fade in. Kanon.exe 0x140032170.
bool shows(const Image& image) {
    return image.hasPicture() && image.visible && !(image.alpha.state == Fader<int>::Rising && image.alpha.delay != 0.0f);
}

// Something waits for this fader: Kanon.exe 0x1401f5bc0.
bool fadeWaitedFor(Fader<int>& alpha, const Engine& engine) {
    alpha.look(engine.motion, engine.motionRules);
    return alpha.keep == 0 && alpha.busy();
}

// The file name of an archive's path, in capitals.
std::string fileNameOf(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return name;
}

// The tasks that draw themselves into the scene (class cScreen::Draw0Node, Kanon.exe 0x1401e6fa0, CARTAGRA.exe 0x14024bec0).
class TasksNode final : public DrawNode {
public:
    explicit TasksNode(TaskList& tasks) : tasks_(tasks) {}
    void draw(bool, int) override { tasks_.draw(DrawStep::Behind); }

private:
    TaskList& tasks_;
};

// The same as they were when the old picture was kept (class cScreen::Render0Node, Kanon.exe 0x1401e7080, CARTAGRA.exe
// 0x14024bfa0).
class RenderedTasksNode final : public DrawNode {
public:
    explicit RenderedTasksNode(TaskList& tasks) : tasks_(tasks) {}
    void draw(bool, int) override { tasks_.drawOldBehind(); }

private:
    TaskList& tasks_;
};

// One task inside the picture, at its own place in the order (class cScreen::DrawFiber, Kanon.exe 0x1401e7140, CARTAGRA.exe
// 0x14024c060). The exe's line for the developers' log is left out.
class TaskNode final : public DrawNode {
public:
    explicit TaskNode(FiberTask& task) : own_(task) { this->task = dynamic_cast<Task*>(&task); }
    void draw(bool oldPicture, int) override {
        if (!own_.startedWithParents()) return;
        if (!(oldPicture ? own_.wasVisible : own_.visible)) return;
        own_.draw(DrawStep::InPicture);
    }

private:
    FiberTask& own_;
};

}  // namespace

// ---- pictures and layers ------------------------------------------------------------------------------------------------

// The exe counts from the first picture of a side: group * perGroup() + index, which reaches the faces as the group behind the last
// one and the extras as the one behind that.
Image& Screen::picture(int group, int index) {
    if (rules_.early && group == extrasGroup()) group = facesGroup();  // LITBUS_WIN32.exe has the face under the number 6
    const int at = group * perGroup() + index;
    if (group < 0 || index < 0 || at >= static_cast<int>(pictures_.size())) fail("Luca System: the scenario has no picture " + std::to_string(group) + ", " + std::to_string(index));
    return *pictures_[static_cast<size_t>(at)];
}

Image& Screen::oldPicture(int group, int index) {
    const int at = group * perGroup() + index;
    if (group < 0 || index < 0 || at >= static_cast<int>(oldPictures_.size())) fail("Luca System: the scenario has no old picture " + std::to_string(group) + ", " + std::to_string(index));
    return *oldPictures_[static_cast<size_t>(at)];
}

Layer& Screen::layer(int index) {
    if (index < 0 || index >= list_.layerCount()) fail("Luca System: the scenario has no layer " + std::to_string(index));
    return list_.layers()[index];
}

Layer& Screen::oldLayer(int index) {
    if (index < 0 || index >= oldList_.layerCount()) fail("Luca System: the scenario has no old layer " + std::to_string(index));
    return oldList_.layers()[index];
}

std::unique_ptr<DrawNode> Screen::tasksNode() { return std::make_unique<TasksNode>(*engine_.tasks); }
std::unique_ptr<DrawNode> Screen::renderedTasksNode() { return std::make_unique<RenderedTasksNode>(*engine_.tasks); }
std::unique_ptr<DrawNode> Screen::taskNode(FiberTask& task) { return std::make_unique<TaskNode>(task); }

// What Transition's functions call where the exe has these calls written out.
TransitionScene Screen::scene() {
    TransitionScene s;
    s.oldList = [this] { oldList_.draw(); };
    s.newList = [this] { list_.draw(); };
    s.tasks = [this] { engine_.tasks->drawOldPicture(this); };
    s.everything = [this] { engine_.tasks->drawOldPicture(nullptr); };
    // Kanon.exe 0x1401d99f0(window, 1) in slot 16, only with variable 26032.
    s.windowFaces = [this] {
        if (!rules_.early && engine_.script().variable(kVarOldPictureMoves) != 0) engine_.messageWin().drawFaces();
    };
    return s;
}

// The fader's own numbers, where the exe reads them: +0x21fe18, +0x21fe1c and 0x14003e730(+0x21fda8).
void Screen::readFader() {
    fader.look(engine_.motion, engine_.motionRules);
    transition.value = fader.value();
    transition.passed = fader.edgeElapsed;
    transition.length = fader.edgeLength;
}

// ---- slots -----------------------------------------------------------------------------------------------------------

// Slot 18. Kanon.exe 0x1401eb260, CARTAGRA.exe 0x14024ff80, LUNARiA.exe 0x1401e8770, AIR.exe 0x1401f0eb0. The steps are Kanon.exe's
// 1, 4 and 5 (CARTAGRA.exe 2, 5, 7; LUNARiA.exe and AIR.exe 1, 4, 6). What each kind of transition draws is Transition's
// (picture_effects.cpp); the lines for the developers' log around the list (0x14024c300) are left out.
void Screen::draw(DrawStep step) {
    Movie& movie = engine_.movie();
    ImageWorld& world = *engine_.images;
    Canvas& canvas = *engine_.canvas;

    if (step == DrawStep::Scene) {
        const bool film = movie.startedWithParents();
        // A film covers everything. CARTAGRA.exe: unless variable 30025 says the picture goes on under it.
        if (film && movie.coversScene() && (!rules_.filmsGoOnByVariable || engine_.script().variable(kVarFilmsGoOn) == 0)) return;
        // A menu has taken a picture of the scene and stands in front of it ([0x1414ccf2c]).
        if (!canvas.drawingRender() && !world.prepareAgain && world.framesStandStill) return;
        Script& script = engine_.script();
        if (script.jumping()) return;   // [0x1414e0010] is 1 to 5
        if (script.jumpedBack) return;  // [0x1414db448]

        if (transition.running) readFader();
        const Transition::Under under = wipe().under(transition);
        if (under.black) {  // kinds 19 and 20 outside of a render
            canvas.fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), kOpaqueBlack, kModeNormal);
            return;
        }
        // Kinds 21 to 24: the new picture comes in from the side. The exe changes the offset and leaves it so until step 4.
        world.shiftX += under.shiftX;
        world.shiftY += under.shiftY;

        bool layerShakes = false;
        for (int i = 0; i < ImageList::kLayers; ++i) layerShakes |= layer(i).shaking();
        const int covering = coveringPicture();
        bool clear = covering == 0;
        if (!clear) {
            clear = evScroll().zoom() != 0.0f;  // +0x222b20
        }
        clear = clear || (transition.running && (oldSideMoves() || (transition.kind >= 21 && transition.kind <= 24)));
        clear = clear || list_.quakes || layerShakes;
        // CARTAGRA.exe: not under a film that the variable lets the picture stay under.
        if (clear && rules_.filmsGoOnByVariable && film && engine_.script().variable(kVarFilmsGoOn) != 0) clear = false;
        if (clear) canvas.clear();

        if (under.newList) list_.draw();
        return;
    }

    if (step == DrawStep::SceneOver) {
        // CARTAGRA.exe 0x14024ff80, step 5: not when variable 30025 lets the picture go over the film.
        if (movie.startedWithParents() && movie.shown() &&
            (!rules_.filmsGoOnByVariable || engine_.script().variable(kVarFilmsGoOn) == 0))
            return;
        const int kind = transition.kind;
        const bool mosaic = kind == 31 || (kind >= 35 && kind <= 37) || (effectRulesFor(engine_.game).mosaicFadesApart && (kind == 40 || kind == 41));
        if ((transition.oldSide >= 0 || transition.oldSide == kStillInPhase) && !mosaic) return;
        world.shiftX = world.shiftY = 0.0f;
        // Before the fader runs the exe counts with 0 for its value and for the time that has passed: the old picture is
        // there in full.
        TransitionState state = transition;
        if (transition.running) {
            readFader();
            state = transition;
        } else {
            state.running = true;
            state.value = 0.0f;
            state.passed = 0.0f;
            state.length = fader.edgeLength;
        }
        wipe().drawOver(state, scene());
        return;
    }

    // Never: nothing in the four exes makes the old side kStillInPhase.
    if (step == DrawStep::Message && transition.oldSide == kStillInPhase) capture().drawPlain();
}

// Slot 19. Kanon.exe 0x1401edc10, CARTAGRA.exe 0x1402529e0.
void Screen::drawForCapture(DrawStep step) {
    if (step == DrawStep::Scene && transition.oldSide < 0) draw(step);
}

// Slot 20. Kanon.exe 0x1401edc30, CARTAGRA.exe 0x140252a00, LUNARiA.exe 0x1401eb180, AIR.exe 0x1401f3aa0. Two frames after a change of
// the picture the text that was waiting for it counts as read.
void Screen::afterScene() {
    if (countdown <= 0 || --countdown != 0) return;
    Context& context = engine_.script().context();
    if (rules_.early) {  // LITBUS_WIN32.exe 0x4b5510: every text that waits for it, and the numbers of the last one go
        if (context.olderText > 0 || (context.textNumber >= 0 && ((context.textNumber >> 14) & 3) == 2)) context.leaveText();
        return;
    }
    if (context.olderText > 0) {  // the text before the picture (DRAW put it there)
        // The exe sets the flag in the record of the main context's script (0x1414d1e08) and leaves the number as it is.
        context.machine().readFlags.mark(context.scriptNumber(), context.olderText);
        return;
    }
    if (context.textNumber >= 0 && ((context.textNumber >> 14) & 3) == 2) context.host().textLeft(context);
}

// Slot 25. Kanon.exe 0x1401edc80, CARTAGRA.exe 0x140252a50.
void Screen::onEnd() {
    for (const std::unique_ptr<DrawNode>& node : list_.nodes()) {
        if (Image* image = node->image()) image->drop();
    }
    transition.oldSide = kNone;
}

// Slot 53. Kanon.exe 0x1401efc10, CARTAGRA.exe 0x140254670.
bool Screen::rebuild() {
    evScroll().end();  // its slot 10
    opened.clear();  // 0x14015fc70
    return false;
}

// Slot 55. Kanon.exe 0x1401efc40, CARTAGRA.exe 0x1402546a0, LUNARiA.exe 0x1401ecf50, AIR.exe 0x1401f5850.
void Screen::onJump() {
    const ScreenRecords& records = engine_.script().context().records;
    for (int i = 0; i < ImageList::kLayers; ++i) {
        const uint16_t kind = records.layers[static_cast<size_t>(i)].motion[0].kind;
        if (rules_.early ? kind == 6 || kind == 7 : kind == 9 || kind == 10) continue;
        for (Turn& turn : layer(i).turn) turn.stopSwing();
    }
    // Ninety pictures in all four exes: with the faces in Kanon.exe and CARTAGRA.exe, without them in the other two.
    // LITBUS_WIN32.exe 0x4b6a00: fifty; its kinds are 6 and 7.
    for (int group = 0; group < (rules_.early ? rules_.groups : 9); ++group) {
        for (int index = 0; index < perGroup(); ++index) picture(group, index).clearAsked();
    }
}

// ---- one picture in place of everything ---------------------------------------------------------------------------------

// Kanon.exe 0x1401edcf0, CARTAGRA.exe 0x140252ac0.
void Screen::showPicture(int number, int inFrames) {
    for (int group = 0; group < rules_.groups; ++group) initPicture(group, -1);
    for (int i = 0; i < ImageList::kLayers; ++i) {
        Layer& l = layer(i);
        const uint8_t stop = rules_.early ? 0 : l.asked.stop;  // LITBUS_WIN32.exe forgets it (0x4b5670), here and below
        if (l.anythingAsked()) l.clearAsked();
        l.asked.stop = stop;
        l.asked.init = true;
        l.asked.x = l.asked.y = kUnset;
    }
    transition.param1 = transition.param2 = -1;
    delay = 0;
    frames = inFrames;
    transition.kind = -1;
    if (inFrames == 0) frames = 1;

    Image& first = picture(0, 0);
    first.asked.picture = number;
    for (size_t slot = 0; slot < 3; ++slot) first.asked.x[slot] = first.asked.y[slot] = 0;
    first.asked.layer = 0;
    for (int index = 1; index < perGroup(); ++index) {
        Image& image = picture(0, index);
        image.asked.toneAsked = false;
        const uint8_t stop = rules_.early ? 0 : image.asked.stop;
        if (image.asked.picture != 0 || image.asked.init || image.anythingAsked()) image.clearAsked();
        image.asked.stop = stop;
        image.asked.init = true;
        image.asked.x[0] = image.asked.y[0] = kUnset;
    }
    for (int group = 1; group < rules_.groups; ++group) initPicture(group, -1);

    // Unless the script runs, which asks for its pictures itself.
    if (!engine_.script().startedWithParents()) {
        for (int group = 0; group < rules_.groups; ++group) {
            for (int index = 0; index < perGroup(); ++index) {
                const int asked = picture(group, index).asked.picture;
                if (asked > 0) askForPicture(asked);
            }
        }
    }
    if (startedWithParents()) {
        openAgain();
        this->step = 0;
    } else {
        start();
    }
    runPhases();  // 0x14015deb0
}

// ---- a picture's file ---------------------------------------------------------------------------------------------------

// What 0x1400e8ab0 puts on the list: the picture if there is one, and what belongs to it (0x1400e85f0). (Its table of pictures that draw themselves, 0x1405b3c30,
// is never filled.)
void Screen::listPicture(int number) {
    if (number < kWhite && engine_.files->has(FileKind::Images, number)) files.add(FileKind::Images, number);
    files.complete(engine_.tasks->host().files());
}

// Kanon.exe 0x1401edff0, CARTAGRA.exe 0x140252db0.
bool Screen::fileThere(int number) {
    FileLoader& loader = engine_.tasks->host().files();
    listPicture(number);
    const bool there = files.allLoaded(loader);
    files.clear(loader);
    return there;
}

// Kanon.exe 0x1401ee0e0, CARTAGRA.exe 0x140252ea0.
bool Screen::askForPicture(int number) {
    FileLoader& loader = engine_.tasks->host().files();
    listPicture(number);
    const bool all = files.requestOnly(loader);
    files.clear(loader);
    return all;
}

// Kanon.exe 0x1401ee070 (its list is 0x1414cced0, +0x222d30 too), CARTAGRA.exe 0x140252e30. The exe returns whether every
// file could be queued (0x1400d0c90), false for a picture without a file; FileLoader::queue() gives no answer, so this says
// whether there was a file to queue. No caller in Kanon.exe looks at it.
bool Screen::queuePicture(int number) {
    FileLoader& loader = engine_.tasks->host().files();
    listPicture(number);
    const bool any = !files.empty();
    files.complete(loader);
    for (const FileList::Entry& entry : files.entries()) loader.queue(entry.kind, entry.id);
    files.clear(loader);
    return any;
}

// ---- the old side -------------------------------------------------------------------------------------------------------

// The answer 0x14107e15e: a started task wants the old picture drawn anew in every frame (+0xdae), or hides or ends when the
// change is over (+0xdbf). The exe keeps the whole answer until the tasks' answers are forgotten; here the second half is
// asked each time.
bool Screen::tasksMoveOldSide() {
    if (engine_.tasks->anyTask(TaskRule::OldPictureMoves)) return true;
    for (const Task* task : engine_.tasks->all()) {
        if (task->startedWithParents() && task->afterWipe != 0) return true;
    }
    return false;
}

// Kanon.exe 0x1401ee790, CARTAGRA.exe 0x140253580 (which asks a second variable), LUNARiA.exe 0x1401ebcd0, AIR.exe 0x1401f45e0.
bool Screen::oldSideMoves() {
    if (!transition.oldMoves && !oldList_.restless()) {
        if (!tasksMoveOldSide() && rules_.early) return false;  // LITBUS_WIN32.exe 0x4b5c10
        if (!tasksMoveOldSide() && engine_.script().variable(kVarOldPictureMoves) == 0 &&
            (!rules_.oldMovesBySecondVariable || engine_.script().variable(kVarOldPictureMoves2) == 0))
            return false;
    }
    return true;
}

// Kanon.exe 0x1401ee160, CARTAGRA.exe 0x140252f20.
void Screen::keepOldPicture(bool keepOld, bool toCapture) {
    if (transition.oldSide != kNone) return;
    // LITBUS_WIN32.exe 0x4b59c0 tells the tasks here, before the old side is made (0x4724b0); the others do when the new pictures come.
    if (rules_.early && static_cast<double>(toldAt) != engine_.clock->counter() && !engine_.script().jumping()) {
        for (Task* task : engine_.tasks->all())
            if (task->startedWithParents()) task->onPictureShown();
        toldAt = static_cast<int32_t>(engine_.clock->counter());
    }
    // Once a frame: tasks that leave with the old picture are not part of the new one any more.
    const double now = engine_.clock->counter();
    if (static_cast<double>(tasksHiddenAt) != now && engine_.script().jumpState != 1) {
        for (Task* task : engine_.tasks->all()) {
            if (task->startedWithParents() && task->afterWipe != 0) {
                task->visible = false;
                task->wasVisible = true;
            }
        }
        tasksHiddenAt = static_cast<int32_t>(now);
    }
    if (!keepOld) return;

    transition.scrollX = transition.scrollY = 0.0f;
    EvScroll& scroll = evScroll();
    if (scroll.picture() != nullptr) {  // +0x2229d8
        transition.scrollX = scroll.x();
        transition.scrollY = scroll.y();
    }
    for (int i = 0; i < oldList_.layerCount(); ++i) oldLayer(i).copyFrom(layer(i));

    // Both lists hold the same nodes in the same order (setUpPictures()). Pictures of the list's own (+8 of the node) are
    // copied; a picture that is fixed to another one is fixed to that one's partner.
    const auto& olds = oldList_.nodes();
    const auto& news = list_.nodes();
    auto n = news.begin();
    for (auto o = olds.begin(); o != olds.end(); ++o) {
        Image* old = (*o)->image();
        Image* cur = n != news.end() ? (*n)->image() : nullptr;
        if (old && cur) {
            old->copyFrom(*cur, true);
            if (cur->linked) {
                auto o2 = olds.begin();
                for (auto n2 = news.begin(); n2 != news.end(); ++n2) {
                    if ((*n2)->image() && (*n2)->image() == cur->linked) {
                        const int slot = cur->linkedSlot;
                        // As the exe: the node's picture, which is nullptr if the old list ended early.
                        old->linked = o2 != olds.end() ? (*o2)->image() : nullptr;
                        old->linkedSlot = slot;
                        old->linkedShakes = false;
                        break;
                    }
                    if (o2 != olds.end()) ++o2;
                }
            }
        }
        if (n != news.end()) ++n;
    }
    oldList_.quakes = list_.quakes;  // +0x21fb30 to +0x21fb47, the list's own QUAKE

    // A picture of one colour that is not wholly opaque (or that nobody has named): flag +0x1088 of the capture stays off
    // then. Nothing reads that flag (render.md 8.2), so it is not kept here.
    if (!toCapture) {
        transition.oldSide = kStill;
    } else {
        oldList_.apply();
        if (oldSideMoves()) {
            transition.oldMoves = true;
            capture().sepia() = engine_.script().context().sepia;
            transition.oldSide = kMoving;
            return;
        }
        transition.oldSide = kStillAsked;
    }
    FiberTask* const before = engine_.tasks->current();
    engine_.tasks->setCurrent(this);
    capture().sepia() = engine_.script().context().sepia;
    wipe().captureScreen(scene());
    capture().steps = 0;
    capture().visible = true;
    engine_.tasks->setCurrent(before);
}

// Kanon.exe 0x1401ee860, CARTAGRA.exe 0x140253670, LUNARiA.exe 0x1401ebda0 (one group more).
void Screen::endTransition() {
    transition.oldSide = kNone;
    for (int group = 0; group < rules_.groups; ++group) {
        for (int index = 0; index < perGroup(); ++index) {
            Image& image = oldPicture(group, index);
            image.init();
            image.asked.init = false;
        }
    }
    for (int index = 0; index < kExtras; ++index) {
        Image& image = oldPicture(extrasGroup(), index);
        image.init();
        image.asked.init = false;
    }
    for (int i = 0; i < ImageList::kLayers; ++i) oldLayer(i).reset();
    // The capture's own fade is put to rest (+0x1128 = 2, +0x1130 = 1, +0x1168, +0x1154, +0x10f4, +0x10f6 = 0): RenderPicture
    // has none.
    transition.oldMoves = false;
}

// Kanon.exe 0x1401ef7e0, CARTAGRA.exe 0x140254260.
void Screen::endOpening() {
    if (startedWithParents() && usesPhases && phase() == Phase::Open) endNow = true;
}

// ---- questions ------------------------------------------------------------------------------------------------------------

// A file of the archive of backgrounds and CGs (the first one named BGCG.*, Kanon.exe 0x140f57ea8, filled by 0x1402d5510).
// The exe asks a second list (0x140f57f08) that nothing fills.
bool Screen::isBackground(int number) const {
    // LITBUS_WIN32.exe 0x4b60d0: the lists 0x89bf2c and 0x89bf28.
    if (rules_.early && engine_.files->inFirstArchive("EVENTCG", number)) return true;
    for (const GameFiles::Archive& archive : engine_.files->archives()) {
        if (archive.kind != FileKind::Images || fileNameOf(archive.path).rfind("BGCG.", 0) != 0) continue;
        const int64_t place = static_cast<int64_t>(number) - static_cast<int64_t>(archive.firstId);
        return place >= 0 && place < static_cast<int64_t>(archive.pak->count()) && engine_.files->length(FileKind::Images, number) != 0;
    }
    return false;
}

// One picture of coveringPicture(): it lies over the whole screen, plain and opaque.
bool Screen::covers(Image& image, int group) {
    if (!image.hasPicture()) return false;
    if (image.picture >= kWhite || !isBackground(image.picture)) {
        // Of the other groups only the two plain colours count.
        if ((group != 0 || rules_.early) && static_cast<uint32_t>(image.picture - kWhite) > 1) return false;
    }
    if (image.left() > 0.0f) return false;
    if (image.top() > 0.0f) return false;
    if (static_cast<float>(width) > image.left() + static_cast<float>(static_cast<int>(image.width))) return false;
    if (static_cast<float>(height) > image.top() + static_cast<float>(static_cast<int>(image.height))) return false;
    return !image.reshaped() && !image.raster.on && image.alphaNow(0xff) == 0xff;
}

// Kanon.exe 0x1401ee980, CARTAGRA.exe 0x1402537a0, LUNARiA.exe 0x1401ebec0. The last one that covers counts, and after the
// pictures the last layer whose colour is white or black.
int Screen::coveringPicture() {
    int found = 0;
    for (int group = 0; group < rules_.groups; ++group) {
        for (int index = 0; index < perGroup(); ++index) {
            Image& image = picture(group, index);
            if (covers(image, group)) found = image.picture;
        }
    }
    if (rules_.early) return found;  // LITBUS_WIN32.exe 0x4b60d0
    for (int i = 0; i < ImageList::kLayers; ++i) {
        const Canvas::Solid* solid = engine_.canvas->solid(layer(i).fill);
        if (!solid) continue;
        if (solid->color == kOpaqueWhite) found = kWhite;
        if (solid->color == kOpaqueBlack) found = kBlack;
    }
    return found;
}

// Kanon.exe 0x1401eefa0, CARTAGRA.exe 0x140253aa0: the pictures alone, each after its frame's step.
int Screen::oldCoveringPicture() {
    int found = 0;
    for (int group = 0; group < rules_.groups; ++group) {
        for (int index = 0; index < perGroup(); ++index) {
            Image& image = oldPicture(group, index);
            if (!image.hasPicture()) continue;
            image.update(0xff);
            if (covers(image, group)) found = image.picture;
        }
    }
    return found;
}

// Kanon.exe 0x1401ef260 (old side 0x1401ef520), CARTAGRA.exe 0x140253cc0 (0x140253f90), LUNARiA.exe 0x1401ec550, AIR.exe
// 0x1401f4e70. Group 0 first, then picture by picture through the other groups, then the layers' colours: the last one that
// shows anything decides.
bool Screen::onlyBlackOf(bool old) {
    int found = kBlack;
    const auto look = [&](const Image& image) {
        if (shows(image)) found = image.picture == kBlack ? kBlack : 0;
    };
    for (int index = 0; index < perGroup(); ++index) look(old ? oldPicture(0, index) : picture(0, index));
    for (int index = 0; index < perGroup(); ++index) {
        for (int group = 1; group < rules_.groups; ++group) look(old ? oldPicture(group, index) : picture(group, index));
    }
    for (int i = 0; i < ImageList::kLayers; ++i) {
        const int fill = (old ? oldLayer(i) : layer(i)).fill;
        if (fill == kBlack)
            found = kBlack;
        else if (fill != 0)
            found = 0;
    }
    return found == kBlack;
}

bool Screen::onlyBlack() { return onlyBlackOf(false); }
bool Screen::oldOnlyBlack() { return onlyBlackOf(true); }

// 0x1400c5c20 of the screen's EvScroll (0x1414cbde0), as 0x1401d6c00 has it written out.
bool Screen::evScrollStarted() { return evScroll().startedWithParents(); }

// Kanon.exe 0x140060910, CARTAGRA.exe 0x1400b10b0.
bool Screen::busy() { return opening(); }

// Kanon.exe 0x14005bf30, CARTAGRA.exe 0x1400ac810.
bool Screen::takenOver() const { return phase() == Phase::Open ? step >= 2 : phase() == Phase::Run; }

// Kanon.exe 0x1401ef830, CARTAGRA.exe 0x1402542b0.
bool Screen::stillMoves(int group, int index, int flag) {
    Script& script = engine_.script();
    if (group >= 0 && index >= 0) {
        Image& image = picture(group, index);
        if (!image.hasPicture()) return false;
        if (image.moving()) return true;
        return shows(image) && !script.mayShorten() && fadeWaitedFor(image.alpha, engine_);
    }
    // While the picture opens everything counts as moving, unless the caller says otherwise.
    if (flag == 0 && opening()) return true;

    for (int i = 0; i < ImageList::kLayers; ++i) {
        if (layer(i).moving()) return true;
    }
    const auto waited = [&](Image& image) {
        if (!image.hasPicture()) return false;
        if (image.moving()) return true;
        return shows(image) && !script.maySkipScene() && fadeWaitedFor(image.alpha, engine_);
    };
    for (int g = 0; g < rules_.groups; ++g) {
        for (int i = 0; i < perGroup(); ++i) {
            if (waited(picture(g, i))) return true;
        }
    }
    // The faces, while the message window is to be seen (its picture 0x141119810).
    if (shows(engine_.messageWin().window)) {
        for (int i = 0; i < (rules_.early ? 1 : perGroup()); ++i) {
            if (waited(picture(facesGroup(), i))) return true;
        }
    }
    if (rules_.early) return false;  // LITBUS_WIN32.exe 0x4b6690 asks no task
    return engine_.tasks->anyTask(TaskRule::StillMoves);
}

}  // namespace nyan::luca
