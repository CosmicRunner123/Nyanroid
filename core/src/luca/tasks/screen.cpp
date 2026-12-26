// The scenario's picture, part one: how the screen is made, how one change of the picture runs (the opening phase), the
// transition's fader, and what is drawn into renders before the frame's picture. Kanon.exe 0x1401e6bf0 and 0x1401e7200 to
// 0x1401eb260, and the loader 0x140355680. The other half of the class is in screen_draw.cpp and screen_requests.cpp.
//
// private/docs/luca-trace/screen.md 15 and 21, tasks-screen-1.md.

#include "nyan/luca/tasks/screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kRuleWipe = 18;       // WIPE: the old picture goes by a mask picture
constexpr int kWaves = 19;          // 19 and 20
constexpr int kMosaicPlain = 35;    // what 36 turns into between two pictures that both cover the screen
constexpr int kMosaicByPicture = 36;
constexpr int kFilmsGoOn = 30025;   // CARTAGRA.exe's variable 0x7549

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; }

// Where `word` begins in `text`, letters of both made small; npos if nowhere. Kanon.exe 0x1400bf670 with 1.
size_t findWord(std::string_view text, std::string_view word) {
    if (word.empty() || text.size() < word.size()) return std::string_view::npos;
    for (size_t at = 0; at + word.size() <= text.size(); ++at) {
        size_t i = 0;
        while (i < word.size() && lower(text[at + i]) == lower(word[i])) ++i;
        if (i == word.size()) return at;
    }
    return std::string_view::npos;
}

// The id lies in the first archive whose file's name begins with `prefix` (the exe's groups of archives: 5 "EVENTCG.*",
// 6 "GENCG.*", made in Kanon.exe 0x1402d5510), and there is such a file. Kanon.exe 0x1400cea60.
bool inFirstArchive(const GameFiles& files, std::string_view prefix, int id) {
    for (const GameFiles::Archive& archive : files.archives()) {
        if (archive.kind != FileKind::Images) continue;
        const size_t slash = archive.path.find_last_of('/');
        const std::string_view name = std::string_view(archive.path).substr(slash == std::string::npos ? 0 : slash + 1);
        if (name.size() < prefix.size()) continue;
        bool same = true;
        for (size_t i = 0; i < prefix.size() && same; ++i) same = lower(name[i]) == lower(prefix[i]);
        if (!same) continue;
        // guess: that "the id belongs to this archive and has a file" (pak +4, +8 and 0x1400ce1a0) is what has() and the
        // archive's first id say; the archive's own count of files was not asked here.
        return id >= static_cast<int>(archive.firstId) && files.has(FileKind::Images, id);
    }
    return false;
}

// What the transition's drawing reads of the fader.
void tellTransition(TransitionState& state, const Fader<float>& fader) {
    state.passed = fader.edgeElapsed;
    state.length = fader.edgeLength;
    state.value = fader.value();
}

}  // namespace

ScreenRules screenRulesFor(LucaGame game) {
    ScreenRules rules;
    switch (game) {
        case LucaGame::Kanon:
            break;
        case LucaGame::Cartagra:
            rules.listed = {1, 2, 3, 4, 5, 6, 7};  // 0x140510180
            rules.aboveIsGroup = true;
            rules.layerScaleWaits = rules.filmsGoOnByVariable = rules.endsSnow = true;
            rules.oldMovesBySecondVariable = true;  // screen_draw.cpp
            rules.keepsSepia = false;
            rules.optionalPicture = -1;
            rules.eventPicturesScroll = false;
            break;
        case LucaGame::Lunaria:
            rules.listed = {1, 2, 3, 4, 5, 8};  // 0x14049db10
            rules.groups = 9;
            rules.optionalPicture = -1;
            rules.eventPicturesScroll = false;
            break;
        case LucaGame::Air:
            rules.listed = {1, 2, 4, 5, 6, 7, 8};  // 0x140498470
            rules.groups = 9;
            rules.optionalPicture = 60;  // +0x26eaa8 = the picture at +0xf96f0
            break;
        case LucaGame::SummerPocketsRB:
            // guess: CARTAGRA.exe's, with the 7 groups its data shows: its table of numbers (0x1406fefd0, Data) was not read
            // here, so the groups 1 to 6 are taken. Not checked in SummerPocketsRB.exe.
            rules.groups = 7;
            rules.listed = {1, 2, 3, 4, 5, 6};
            rules.aboveIsGroup = true;
            rules.layerScaleWaits = rules.filmsGoOnByVariable = rules.endsSnow = true;
            rules.oldMovesBySecondVariable = true;  // screen_draw.cpp
            rules.keepsSepia = false;
            rules.optionalPicture = -1;
            rules.eventPicturesScroll = false;
            break;
        case LucaGame::Loopers:
        case LucaGame::Unknown:
            // guess: LUNARiA.exe's. Not checked in LOOPERS.exe.
            rules.listed = {1, 2, 3, 4, 5, 8};
            rules.groups = 9;
            rules.optionalPicture = -1;
            rules.eventPicturesScroll = false;
            break;
    }
    return rules;
}

// Kanon.exe 0x1401e6bf0, CARTAGRA.exe 0x14024bb50. The exe makes 90 pictures and 21 more for each side (LUNARiA.exe and AIR.exe
// 100): the groups, the faces, and the extras with one that nothing uses.
Screen::Screen(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(screenRulesFor(engine.game)), list_(engine), oldList_(engine) {
    const size_t count = static_cast<size_t>(rules_.groups + 1) * 10 + kExtras + 1;
    for (auto* side : {&pictures_, &oldPictures_}) {
        side->reserve(count);
        for (size_t i = 0; i < count; ++i) side->push_back(std::make_unique<Image>(engine));
    }
    maskImage = std::make_unique<Image>(engine);
    evScroll_ = std::make_unique<EvScroll>(engine);
    stackSize = 0x100000;   // +0xe0
    usesPhases = true;      // +0xd98
    asksOnce = true;        // +0xda
    survivesEndAll = true;  // +0xda5
    newNumbers.assign(static_cast<size_t>(rules_.groups) * 10, 0);
    oldNumbers.assign(static_cast<size_t>(rules_.groups) * 10, 0);
}

// Kanon.exe 0x1401e6ab0, CARTAGRA.exe 0x14024ba00.
Screen::~Screen() = default;

EvScroll& Screen::evScroll() { return *evScroll_; }

Transition& Screen::wipe() {
    if (!wipe_) fail("Luca System: the screen's transition is asked for before its INIT");
    return *wipe_;
}

// Slot 11. Kanon.exe 0x1401e7200, CARTAGRA.exe 0x14024c120, LUNARiA.exe 0x1401e47f0, AIR.exe 0x1401ecc30: the same in all four.
void Screen::init() {
    engine_.tasks->registerTask(*evScroll_, "EvScroll");
    // The exe makes its renders here (0x140287c10): the old screen's 0x1410441f0, 0x141046190 and the two of the transition.
    // The port's make themselves when they are first drawn into.
    wipe_ = std::make_unique<Transition>(engine_, *ImageWorld::of(engine_).effects);
    setUpPictures();
    for (ImageList* list : {&list_, &oldList_}) {
        for (const auto& node : list->nodes())
            if (Image* image = node->image()) image->followsSkipping = true;
        list->followsSkipping = 1;
    }
    oldList_.oldPicture = true;
    showPicture(kBlack, 0);
}

// The groups, orders and links the pictures of this game start with, of both sides. A function of each game's own: Kanon.exe
// 0x140354110, CARTAGRA.exe 0x1403c1b10, LUNARiA.exe 0x1403516a0, AIR.exe 0x140354190. They differ in the groups that are in
// the lists (ScreenRules::listed), in what `above` gets and in the picture that an option hides.
//
// Left out: the names for the developers' log ("LAYER[%d]", "RENDER_BG[%d]", "FACE[%d]" and the like, +0xaa8).
void Screen::setUpPictures() {
    Layer* layers = list_.makeLayers();        // +0x80f68
    Layer* oldLayers = oldList_.makeLayers();  // +0x150390
    if (!layers || !oldLayers) fail("Luca System: the scenario's pictures are set up twice");

    // Every layer goes back to 0, 0 and not to the screen's middle; the script's records say so, too.
    const ImageWorld& world = ImageWorld::of(engine_);
    ScreenRecords& records = engine_.script().context().records;
    for (LayerRecord& record : records.layers) record.homeX = record.homeY = 0;
    for (int i = 0; i < ImageList::kLayers; ++i) {
        const LayerRecord& record = records.layers[static_cast<size_t>(i)];
        for (Layer* l : {&layers[i], &oldLayers[i]}) {
            l->homeX = static_cast<float>(world.toScreenX(static_cast<int>(record.homeX)));
            l->homeY = static_cast<float>(world.toScreenY(static_cast<int>(record.homeY)));
        }
        layers[i].reset();
        oldLayers[i].reset();
    }

    // A picture of the scene knows its place: kind 1 on the new side, 2 on the old one.
    const auto place = [this](int group, int index) {
        const size_t at = static_cast<size_t>(group * 10 + index);
        Image& now = *pictures_[at];
        Image& old = *oldPictures_[at];
        list_.link(now);
        oldList_.link(old);
        now.inScene = {1, static_cast<int8_t>(group), static_cast<int8_t>(index)};
        old.inScene = {2, static_cast<int8_t>(group), static_cast<int8_t>(index)};
    };
    // The backgrounds, then the tasks that draw themselves into the scene, then the other groups in the exe's order.
    for (int i = 0; i < 10; ++i) place(0, i);
    list_.add(tasksNode());
    oldList_.add(renderedTasksNode());
    for (const int group : rules_.listed) {
        const uint8_t above = rules_.aboveIsGroup ? static_cast<uint8_t>(group == 4 ? 5 : group) : 0;
        for (int i = 0; i < 10; ++i) {
            place(group, i);
            const size_t at = static_cast<size_t>(group * 10 + i);
            pictures_[at]->above = above;
            if (rules_.aboveIsGroup) oldPictures_[at]->above = above;
        }
    }

    // The last group are the mask pictures: never drawn by themselves. Every picture of the other groups can have one of
    // them for its mask (MASK says which).
    const int masks = rules_.groups - 1;
    for (auto* side : {&pictures_, &oldPictures_}) {
        Image* first = (*side)[static_cast<size_t>(masks * 10)].get();
        for (int i = 0; i < 10; ++i) (*side)[static_cast<size_t>(masks * 10 + i)]->neverDrawn = true;
        for (int group = 0; group < rules_.groups; ++group) {
            if (group == masks) continue;
            for (int i = 0; i < 10; ++i) {
                Image& p = *(*side)[static_cast<size_t>(group * 10 + i)];
                p.mask = first;
                p.maskKind = static_cast<int16_t>(MaskKind::Item);
            }
        }
    }

    // The extras lie over everything. The faces are in no list: the message window draws them.
    const size_t extras = static_cast<size_t>(rules_.groups + 1) * 10;
    for (size_t i = 0; i < kExtras; ++i) {
        list_.link(*pictures_[extras + i]);
        oldList_.link(*oldPictures_[extras + i]);
    }

    if (rules_.optionalPicture >= 0) optional_ = pictures_.at(static_cast<size_t>(rules_.optionalPicture)).get();
}

// Slot 41: one change of the picture. True: not done, call again in the next frame. Kanon.exe 0x1401e7340, CARTAGRA.exe
// 0x14024c260, LUNARiA.exe 0x1401e4930, AIR.exe 0x1401ecd70.
//
// Left out: AIR.exe ends the phase at once when the program is closing (its run counter 0x14056c810 below 1). A callback that
// answers no in every exe (Kanon.exe 0x140053670 through 0x140521d18) would mark the old side's picture (+0x12a8) where a
// picture goes.
bool Screen::onOpen() {
    Script& script = engine_.script();
    const size_t grouped = static_cast<size_t>(rules_.groups) * 10;

    if (step == 0) {
        // The files of what is asked for. Not waited for where time must not pass, unless the wait has begun.
        const bool waits = (!script.restoring || script.fromSave) && !script.jumpedBack && !script.maySkipScene() &&
                           script.variable(kVarPicturesAtOnce) == 0 && !filmIsOn;
        if (waits || list_.waitsForFiles()) {
            if (!list_.filesReady()) return true;
        }
        filmIsOn = false;

        if (transition.kind == kRuleWipe) {
            int mask = maskPicture;
            if (mask == 0) mask = transition.param1;
            if (mask == 0) {
                transition.kind = 0;
            } else if (frames < 2 || script.mayShorten()) {
                // The exe takes the file and lets it go again (0x1400cd060, 0x1400cd5c0): it is asked for, no more.
                if (engine_.loader) {
                    engine_.loader->get(FileKind::Images, mask);
                    engine_.loader->release(FileKind::Images, mask);
                }
            } else {
                maskImage->open(mask);
            }
            maskPicture = 0;
        }

        // What both sides show, and whether the first group changes or anything is shown at all.
        newNumbers.assign(grouped, 0);
        oldNumbers.assign(grouped, 0);
        bool firstChanges = false, anything = false;
        for (size_t i = 0; i < grouped; ++i) {
            const Image& p = *pictures_[i];
            if (p.asked.picture != 0) newNumbers[i] = static_cast<int16_t>(p.asked.picture);
            if ((p.asked.picture != 0 && p.asked.picture != p.picture) || p.asked.init) {
                if (p.stateNow() != -1) oldNumbers[i] = static_cast<int16_t>(p.picture);
                if (i < 10 && (!p.asked.init || p.stateNow() != -1)) firstChanges = true;
            }
            if (p.stateNow() != -1 || p.asked.picture != 0) anything = true;
        }

        keepOldPicture(frames >= 2 && !script.mayShorten(), true);
        wipe().begin(transition);
        if (firstChanges || !anything) evScroll_->reset();
        if (rules_.endsSnow) {
            for (FiberTask* flake : snow) flake->end();
            snow.clear();
        }

        for (int i = 0; i < ImageList::kLayers; ++i) {
            Layer& l = layer(i);
            if (l.anythingAsked()) l.apply();
        }

        for (size_t i = 0; i < grouped; ++i) {
            Image& p = *pictures_[i];
            if (p.asked.init) {
                p.clear();
                p.asked.init = false;
                if (evScroll_->picture() == &p) evScroll_->reset();
                for (size_t j = 0; j < grouped; ++j) {
                    Image& other = *pictures_[j];
                    if (other.linked != &p) continue;
                    other.clear();
                    other.asked.init = false;
                }
                continue;
            }
            if (p.stateNow() == -1 || p.asked.picture == 0) continue;
            if (p.picture == p.asked.picture) {
                // Shown already: while a state is put back it is not loaded again.
                if (script.restoringOrLoaded()) p.asked.picture = 0;
                continue;
            }
            const bool replaced = !p.asked.update;
            const uint8_t sepia = p.sepia;
            if (replaced) {
                if (busy() && p.inScene.kind == 1 && p.inScene.layer >= 0 && p.inScene.number >= 0)
                    engine_.tasks->layersSwapped(p.inScene.layer, p.inScene.number, engine_.motion.replaying());
                p.letGo(false);
            } else {
                updates = true;
            }
            if (rules_.keepsSepia) p.sepia = sepia;
            if (replaced) {
                // What hangs on it goes with it, and the script forgets it.
                for (size_t j = 0; j < grouped; ++j) {
                    Image& other = *pictures_[j];
                    if (other.linked != &p) continue;
                    other.drop();
                    script.context().records.picture(static_cast<int>(j / 10), static_cast<int>(j % 10)).reset();
                }
            }
            if (evScroll_->picture() == &p) evScroll_->reset();
        }

        // Once in a time step, and not in the first kind of quiet run: the tasks that come or go with the picture are there.
        const double counter = engine_.clock->counter();
        if (static_cast<double>(toldAt) != counter && engine_.motion.replay != 1) {
            for (Task* task : engine_.tasks->all()) {
                if (task->startedWithParents()) {
                    if (task->leaveWithPicture != 0 || task->showWithPicture != 0) {
                        task->visible = true;
                        task->leaveWithPicture = 0;
                        if (task->showWithPicture == 1) task->showWithPicture = 2;
                    }
                    task->onPictureShown();
                }
                task->showWithPicture = 0;
            }
            toldAt = static_cast<int32_t>(counter);
        }

        for (int i = 0; i < kExtras; ++i) {
            Image& extra = picture(extrasGroup(), i);
            if (!extra.asked.init) continue;
            extra.init();
            extra.asked.init = false;
        }
        for (int i = 0; i < ImageList::kLayers; ++i) oldLayer(i).clearAsked();

        if (!script.restoring && !script.fromSave && !goOn) {
            for (const auto& call : opened) call();
            opened.clear();
            for (Task* task : engine_.tasks->all())
                if (task->startedWithParents()) task->onPictureOpening();
        }
        ++step;
    }

    if (step == 1) {
        // Every picture takes what is asked of it. One whose file is not there asks for it, and the step begins again.
        bool missing = false;
        const auto take = [&](Image& p) {
            if (load(p)) return;
            const int id = p.asked.picture;
            if (!fileThere(id)) askForPicture(id);
            missing = true;
        };
        for (size_t i = 0; i < grouped; ++i) take(*pictures_[i]);
        for (int i = 0; i < kExtras; ++i) take(picture(extrasGroup(), i));
        if (missing) return true;
        engine_.clock->countNextAsOne();

        if (sepiaAsked) {
            engine_.canvas->sepia() = nextSepia;
            sepiaAsked = false;
        }
        if (transition.kind == kMosaicByPicture) {
            transition.mosaicMode = 0;
            const int before = oldCoveringPicture();
            if (before != 0 && before != kWhite && before != kBlack) {
                const int after = coveringPicture();
                if (after == 0 || after == kWhite || after == kBlack) transition.mosaicMode = 1;
                else transition.kind = kMosaicPlain;
            }
            if (transition.param2 > 0) transition.mosaicMode = transition.param2;
        }

        if (frames < 2 || script.mayShorten()) {
            endTransition();
            if (frames != 0 || goOn) engine_.tasks->pictureFrame();
            transition.kind = 0;
        } else {
            fader.reset();
            fader.held = 1.0f;
            fader.rise(frames);
            fader.easing = delay;  // +0x5c: see the field
            transition.running = true;
        }
        tellTransition(transition, fader);

        for (Task* task : engine_.tasks->all()) {
            if (task->startedWithParents()) {
                if (task->leaveWithPicture != 0 || task->showWithPicture != 0) {
                    task->visible = true;
                    task->leaveWithPicture = 0;
                    if (task->showWithPicture == 1) task->showWithPicture = 2;
                }
                if (task->afterWipe != 0) {
                    task->visible = false;
                    task->wasVisible = true;
                }
                task->onWipeDone();
            } else if (task->hasNumbers && task->startedInScript) {
                task->onWipeDone();
            }
            task->showWithPicture = 0;
        }

        goOn = false;
        transition.wavePhase = 0;
        transition.waveState = 0;
        if (transition.kind == kWaves || transition.kind == kWaves + 1) {
            if (onlyBlack()) transition.waveState = 2;
            if (oldOnlyBlack()) {
                // Black gives way to the new picture: that is what the waves are drawn of, from the start.
                transition.oldSide = kNone;
                wipe().captureNew(scene());
                transition.waveState = 3;
                transition.oldSide = kStill;
            }
        }
        ++step;
        engine_.clock->countNextAsOne();
    }

    if (step != 2) return false;
    if (transition.running) {
        // The auto mode that begins by itself does not count the time of a transition.
        if (script.startedWithParents()) script.noteInput();
        return true;
    }
    if (maskImage->stateNow() != -1) maskImage->drop();
    return false;
}

// Slot 3: the transition's fader, its end, and what is drawn of the new picture while it runs. Kanon.exe 0x1401e8410,
// CARTAGRA.exe 0x14024d440, LUNARiA.exe 0x1401e59f0, AIR.exe 0x1401edf00.
void Screen::prepareDraw() {
    Script& script = engine_.script();
    if (transition.running) {
        fader.stepOwn(engine_.motion, engine_.motionRules, wipeKeepsLength ? 0 : 2);
        bool ends = !fader.busy();
        bool switchOff = ends;
        if (!ends && endNow) {
            // A rise that still waits for its delay is ended as it is.
            ends = true;
            switchOff = fader.state != Fader<float>::Rising || fader.delay == 0.0f;
        }
        if (ends) {
            if (switchOff && fader.state != Fader<float>::Off) fader.switchOff();
            endTransition();
            transition.running = false;
            transition.kind = 0;
            endNow = false;
            if (!script.restoring && !script.fromSave) countdown = 2;
            for (int i = 0; i < oldList_.layerCount(); ++i) oldLayer(i).clearAsked();
            for (const auto& node : oldList_.nodes())
                if (Image* image = node->image()) image->clearAsked();
            engine_.tasks->pictureFrame();
            if (waitingDraw.there) {
                const WaitingDraw w = waitingDraw;
                startDraw(w.frames, w.param, w.kind, w.a, w.b, w.goOn);
                waitingDraw.there = false;
            }
        }
        tellTransition(transition, fader);
        // The waves' phase, and the new screen for kinds 19, 20 and 29.
        wipe().update(transition, scene(), engine_.clock->units());
    }

    list_.updates = false;
    Movie& movie = engine_.movie();
    const bool filmCovers = movie.startedWithParents() && movie.coversScene() &&
                            !(rules_.filmsGoOnByVariable && script.variable(kFilmsGoOn) != 0);
    if (filmCovers) return;
    if (!engine_.canvas->drawingRender() && !ImageWorld::of(engine_).prepareAgain && filmsOnly != 0) {
        // TODO, not ported: the films among the pictures of the list go on (Kanon.exe 0x14013ca40, CARTAGRA.exe 0x140198a40),
        // and those of the old list while a transition runs. Nothing in the exes sets filmsOnly, so nothing comes here.
        return;
    }
    if (engine_.motion.replay == 1 || engine_.motion.replay == 2 || script.jumpedBack) return;
    list_.updates = true;
    if (optional_ && engine_.options && !engine_.options->own.empty()) optional_->visible = engine_.options->own[0] != 0;
}

// Slot 16: what the transition draws into renders before the frame's own picture. Kanon.exe 0x1401e8930, CARTAGRA.exe
// 0x14024d900, LUNARiA.exe 0x1401e5ef0, AIR.exe 0x1401ee420. All of the drawing is Transition::prepare(); here is what the
// screen knows: whether the old side has to be drawn anew (0x1401ee790, inlined twice) and whether it may be (no quiet run).
void Screen::renderTextures() {
    if (!transition.running) return;
    tellTransition(transition, fader);
    transition.hasRule = maskImage->stateNow() != -1;
    if (transition.hasRule) transition.rule = maskImage->view();
    const bool keptStill = transition.oldSide == kStillAsked || transition.oldSide == kMoving;
    const bool mayCapture = engine_.motion.replay < 1 && !engine_.motion.quiet;
    wipe().prepare(transition, scene(), keptStill && oldSideMoves(), mayCapture);
}

// Puts a picture that is asked for into its place. False: its file is not there yet. A function of each game's own: Kanon.exe
// 0x140355680, AIR.exe 0x140355780 (the same), CARTAGRA.exe 0x1403c34a0, LUNARiA.exe 0x140352c30.
//
// TODO, not ported, the other exes' own parts:
// - CARTAGRA.exe 0x1403c34a0: a picture of scene group 4 or 5 gets its number in the group into its +0x1060; a picture of the
//   EVENTCG archives gets the x of its second place put to half the screen's width, and one whose name stands in the table
//   0x14187cfd0 the number from there.
// - LUNARiA.exe 0x140352c30: before the picture is taken and after it, a picture of the scene (+0xd11 == 1) gets the x of its
//   second place put to half the screen's width; any other with one of two values (+0x1108, +0x110c) not 0 gets x and y put to
//   the screen's middle.
bool Screen::load(Image& image) {
    const int asked = image.asked.picture;
    if (asked < 1) {
        if (asked != 0 || image.asked.init || image.anythingAsked()) image.apply();
        image.setPlace3(0.0f, 0.0f);
        return true;
    }
    if (!image.asked.update) image.drop();
    const bool there = image.load();
    // TODO, not ported: the exe looks at its six textures for one that could not be made (+0x17a3 and five more, unless
    // +0xf5e): it writes "TextureOpenError!", the picture lets go of everything (slot 4) and is asked for again in the next
    // frame. Image has no such mark.
    if (!there) {
        image.asked.picture = asked;
        return false;
    }

    const GameFiles& files = *engine_.files;
    // A picture of the GENCG archives counts as the one its first value names (all four exes).
    int id = image.picture;
    if (inFirstArchive(files, "GENCG", id))
        id = static_cast<int>(files.value(FileKind::Images, image_value::kSeenAs, image.picture));
    // The plain colours from black on, as large as the screen, are not moved by a quake.
    image.shakesOff = id >= kBlack && id < kBlack + 99 && static_cast<int>(image.width) == width &&
                      static_cast<int>(image.height) == height;
    image.noLayerClip = 0;

    // "scale" and a number in the picture's name: hundredths, kept as a 16-bit float is.
    image.distance = 0.0f;
    const std::string name = files.name(FileKind::Images, id);
    if (const size_t at = findWord(name, "scale"); at != std::string::npos) {
        // guess: the number's form. The exe reads it with its own reader of numbers (0x1400c2610), which was not read here.
        const int number = static_cast<int>(std::strtol(name.c_str() + at + 5, nullptr, 10));
        image.distance = halfToFloat(SaveWriter::toHalf(static_cast<float>(static_cast<double>(number) / 100.0)));
    }

    if (rules_.eventPicturesScroll && inFirstArchive(files, "EVENTCG", id)) {
        const int start = static_cast<int>(files.value(FileKind::Images, image_value::kStartY, id));
        if (image.canvasWidth() > width && image.canvasHeight() >= height) evScroll_->setWide(true, &image, start);
        else if (image.canvasHeight() > height) evScroll_->setTall(&image, start);
    }
    // Unless it is on show already (0x140032170).
    const bool onShow = image.stateNow() != -1 && image.visible &&
                        (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
    if (!onShow) image.show(0, 0);
    image.leavesAtEnd = true;
    image.setPlace3(0.0f, 0.0f);
    return true;
}

}  // namespace nyan::luca
