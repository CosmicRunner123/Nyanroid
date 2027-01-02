// The scenario's picture, part one: how the screen is made, how one change of the picture runs (the opening phase), the
// transition's fader, and what is drawn into renders before the frame's picture. Kanon.exe 0x1401e6bf0 and 0x1401e7200 to
// 0x1401eb260, and the loader 0x140355680. The other half of the class is in screen_draw.cpp and screen_requests.cpp.
//
// private/docs/luca-trace/screen.md 15 and 21, tasks-screen-1.md.

#include "nyan/luca/tasks/screen.hpp"

#include <algorithm>
#include <string>
#include <string_view>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/ogg_tags.hpp"
#include "nyan/luca/pak_archive.hpp"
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
constexpr EngineVar kFilmsGoOn{30025};   // CARTAGRA.exe's variable 0x7549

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

// What the transition's drawing reads of the fader.
void tellTransition(TransitionState& state, const Fader<float>& fader) {
    state.passed = fader.edgeElapsed;
    state.length = fader.edgeLength;
    state.value = fader.value();
}

// Large and small letters count as the same.
bool beginsWith(std::string_view text, std::string_view word) {
    return text.size() >= word.size() && std::equal(word.begin(), word.end(), text.begin(), [](char a, char b) { return lower(a) == lower(b); });
}

}  // namespace

bool Screen::inFirstArchive(std::string_view prefix, int id) const { return engine_.files->inFirstArchive(prefix, id); }

ScreenRules screenRulesFor(LucaGame game) {
    ScreenRules rules;
    switch (game) {
        case LucaGame::Harmonia:
            rules.aboveIsPlainGroup = 2;  // its table: 0x1404875c0, as Kanon.exe's
            rules.figureWord = ExeImage::kHere | 0x140487460;
            rules.wideNames = {{ExeImage::kHere | 0x140487500, 4},  {ExeImage::kHere | 0x140487520, 8}, {ExeImage::kHere | 0x140487550, 2},
                               {ExeImage::kHere | 0x140487540, 10}, {ExeImage::kHere | 0x140487568, 6}};
            rules.eventPicturesScroll = false;
            break;
        case LucaGame::Kanon:
        case LucaGame::Unknown:  // as the scripts' rules and the records have it
            break;
        case LucaGame::LittleBusters:
            rules.early = true;
            rules.groups = 5;
            rules.listed = {1, 2, 3, 4};  // 0x79ffc0
            rules.layerScaleWaits = true;
            rules.optionalPicture = 40;  // +0x1ed814, set in 0x547d90; the option 0x88e75c
            break;
        case LucaGame::KousaiToshi:  // 0x1403b44f0; its table: 0x14050f390, as Kanon.exe's
            rules.eventPicturesScroll = false;
            rules.figuresY = -484.0f;
            rules.layerScaleWaits = true;           // 0x14022c3a0 by [0x14182cbc9] = 0, set in 0x140331130
            rules.filmsGoOnByVariable = true;       // the end of 0x140222570
            rules.endsSnow = true;                  // 0x140221290, the list 0x1416caf10
            rules.oldMovesBySecondVariable = true;  // 0x140229620, 0x140228f90
            rules.layerMoveKeptByBit = true;        // 0x14022c830
            break;
        case LucaGame::Cartagra:
            rules.listed = {1, 2, 3, 4, 5, 6, 7};  // 0x140510180
            rules.aboveIsGroup = true;
            rules.layerScaleWaits = rules.filmsGoOnByVariable = rules.endsSnow = true;
            rules.oldMovesBySecondVariable = true;  // screen_draw.cpp
            rules.layerMoveKeptByBit = true;        // screen_requests.cpp
            rules.keepsSepia = false;
            rules.optionalPicture = -1;
            rules.eventPicturesScroll = false;
            rules.orderedByNumber = {4, 5};
            rules.eventPicturesMiddle = rules.placesByName = true;
            break;
        case LucaGame::Lunaria:
            rules.listed = {1, 2, 3, 4, 5, 8};  // 0x14049db10
            rules.groups = 9;
            rules.optionalPicture = -1;
            rules.eventPicturesScroll = false;
            rules.middleGroup = 1;
            rules.anchoredMiddle = true;
            rules.customMoveDrops = false;  // screen_requests.cpp
            break;
        case LucaGame::SnowGlobe:
            rules.listed = {1, 2, 3, 4, 5, 6, 7};  // 0x1404aec40
            rules.aboveIsPlainGroup = 1;
            rules.flickering = 22;
            rules.flickers = ExeImage::kHere | 0x1404f69d0;
            rules.stillEvents = ExeImage::kHere | 0x1404909b8;  // in 0x1403677b0
            rules.layerScaleWaits = true;      // 0x1401fe140 by [0x141812841] = 0, set in 0x1402faa00
            rules.filmsGoOnByVariable = true;  // the end of 0x1401f5230
            rules.endsSnow = true;             // 0x1401f40c0, the list 0x1416b31d0
            rules.layerMoveKeptByBit = true;   // 0x1401fe5e0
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
            // Data: 0x140237980 has 204 bytes like Kanon.exe's, LUNARiA.exe's and AIR.exe's, CARTAGRA.exe's 232.
            rules.oldMovesBySecondVariable = false;
            rules.layerMoveKeptByBit = true;        // screen_requests.cpp
            rules.keepsSepia = false;
            rules.optionalPicture = -1;
            rules.eventPicturesScroll = false;
            // not checked in SummerPocketsRB.exe: CARTAGRA.exe's. A list of names like CARTAGRA.exe's would lie in its
            // code, which is encrypted: it has none here.
            rules.orderedByNumber = {4, 5};
            // Data: its scripts place an event picture as large as the screen at 0, 0 and one of 2880x1620 at -480, -270, so
            // their x counts from the left edge (CARTAGRA.exe's from the middle).
            rules.eventPicturesMiddle = false;
            break;
        case LucaGame::Loopers:
            // guess: LUNARiA.exe's. Not checked in LOOPERS.exe.
            rules.listed = {1, 2, 3, 4, 5, 6, 7};  // Data: 0x140445470. So the faces are group 8, as all its scripts have it.
            rules.perGroup = 40;  // Data: RecordForm::loopers()
            rules.optionalPicture = -1;
            rules.eventPicturesScroll = false;
            // Data: its scripts place the figures of group 1 at 0, -260 (LUNARiA.exe's at 0, 370) and one as large as the screen
            // at -960, -540: both of their numbers count from the screen's middle.
            rules.middleGroup = -1;
            rules.anchoredMiddle = true;
            rules.customMoveDrops = false;  // screen_requests.cpp
            break;
    }
    // HarmoniaFHD.exe 0x1401eb1e0 writes 0x40 like Kanon.exe; KOUSAI_TOSHI.exe 0x14022c110 and planetarian_SnowGlobe.exe 0x1401fdeb0 take it.
    rules.wipeTakesEdge = game != LucaGame::Kanon && game != LucaGame::Harmonia && game != LucaGame::Unknown && !rules.early;  // screen_requests.cpp
    return rules;
}

// Kanon.exe 0x1401e6bf0, CARTAGRA.exe 0x14024bb50. The exe makes 90 pictures and 21 more for each side (LUNARiA.exe and AIR.exe
// 100): the groups, the faces, and the extras with one that nothing uses.
Screen::Screen(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(screenRulesFor(engine.game)), list_(engine), oldList_(engine) {
    const size_t count = static_cast<size_t>(rules_.groups + 1) * perGroup() + kExtras + 1;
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
    newNumbers.assign(static_cast<size_t>(rules_.groups) * perGroup(), 0);
    oldNumbers.assign(static_cast<size_t>(rules_.groups) * perGroup(), 0);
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
        const size_t at = static_cast<size_t>(group * perGroup() + index);
        Image& now = *pictures_[at];
        Image& old = *oldPictures_[at];
        list_.link(now);
        oldList_.link(old);
        now.inScene = {1, static_cast<int8_t>(group), static_cast<int8_t>(index)};
        old.inScene = {2, static_cast<int8_t>(group), static_cast<int8_t>(index)};
    };
    // The backgrounds, then the tasks that draw themselves into the scene, then the other groups in the exe's order.
    for (int i = 0; i < perGroup(); ++i) place(0, i);
    list_.add(tasksNode());
    oldList_.add(renderedTasksNode());
    for (const int group : rules_.listed) {
        const uint8_t above = rules_.aboveIsGroup ? static_cast<uint8_t>(group == 4 ? 5 : group) : rules_.aboveIsPlainGroup != 0 ? static_cast<uint8_t>(group) : 0;
        for (int i = 0; i < perGroup(); ++i) {
            place(group, i);
            const size_t at = static_cast<size_t>(group * perGroup() + i);
            pictures_[at]->above = above;
            if (rules_.aboveIsGroup || rules_.aboveIsPlainGroup == 2) oldPictures_[at]->above = above;
        }
    }

    if (rules_.early) {
        // LITBUS_WIN32.exe 0x547d90: no group of masks, no extras in the lists; the third layer goes while a CG is looked at.
        layers[2].hiddenWithCg = oldLayers[2].hiddenWithCg = true;
        optional_ = pictures_.at(static_cast<size_t>(rules_.optionalPicture)).get();
        return;
    }

    // The last group are the mask pictures: never drawn by themselves. Every picture of the other groups can have one of
    // them for its mask (MASK says which).
    const int masks = rules_.groups - 1;
    for (auto* side : {&pictures_, &oldPictures_}) {
        std::vector<Image*>& items = maskPictures[side == &pictures_ ? 0 : 1];
        items.resize(static_cast<size_t>(perGroup()));
        for (int i = 0; i < perGroup(); ++i) {
            items[static_cast<size_t>(i)] = (*side)[static_cast<size_t>(masks * perGroup() + i)].get();
            items[static_cast<size_t>(i)]->neverDrawn = true;
        }
        for (int group = 0; group < rules_.groups; ++group) {
            if (group == masks) continue;
            for (int i = 0; i < perGroup(); ++i) {
                Image& p = *(*side)[static_cast<size_t>(group * perGroup() + i)];
                p.mask = items[0];
                p.maskItems = items.data();
                p.maskKind = static_cast<int16_t>(MaskKind::Item);
            }
        }
    }

    // The extras lie over everything. The faces are in no list: the message window draws them.
    const size_t extras = static_cast<size_t>(rules_.groups + 1) * perGroup();
    for (size_t i = 0; i < kExtras; ++i) {
        list_.link(*pictures_[extras + i]);
        oldList_.link(*oldPictures_[extras + i]);
    }

    if (rules_.optionalPicture >= 0) optional_ = pictures_.at(static_cast<size_t>(rules_.optionalPicture)).get();
    if (rules_.placesByName) readPlacesByName();
    if (rules_.flickers != 0 && engine_.exe) {
        for (uint64_t at = rules_.flickers; flickers_.empty() || flickers_.back().last == 0; at += 12) {
            const Bytes key = engine_.exe->read(at, 12);
            const auto n = [&key](size_t i) { return static_cast<int16_t>(readLE16(key.data() + 2 * i)); };
            flickers_.push_back({n(0), n(1), n(2), n(3), n(4), n(5)});
        }
    }
}

// ScreenRules::placesByName: the end of CARTAGRA.exe's set-up, 0x1403c3151 to 0x1403c3476, puts 35 names with a number each
// into the map 0x14187cfd0 (0x1403c38c0; a name given twice keeps the later number). Each is 23 bytes of code: the number
// (C7 45 67, 32 bits), the number's address (4C 8D 45 67), the name's address (48 8D 15, relative) and the call.
void Screen::readPlacesByName() {
    constexpr uint64_t kFirst = 0x1403c3151, kEnd = 0x1403c3476, kInsert = 0x1403c38c0;
    constexpr size_t kStep = 23;
    placesByName_.clear();
    if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild)
        fail("Luca System: this build of the game's exe is not known, its list of pictures' places can't be found");
    const ExeImage& exe = *engine_.exe;
    const Bytes code = exe.read(kFirst, static_cast<size_t>(kEnd - kFirst));
    for (size_t at = 0; at + kStep <= code.size(); at += kStep) {
        const uint8_t* b = code.data() + at;
        const uint64_t next = kFirst + at + kStep;
        const bool fits = b[0] == 0xc7 && b[1] == 0x45 && b[2] == 0x67 && b[11] == 0x48 && b[12] == 0x8d && b[13] == 0x15 &&
                          b[18] == 0xe8 && next + static_cast<int32_t>(readLE32(b + 19)) == kInsert;
        if (!fits) fail("Luca System: the exe's list of pictures' places is not where it was read");
        const int number = static_cast<int32_t>(readLE32(b + 3));
        std::string name = exe.string(kFirst + at + 18 + static_cast<int32_t>(readLE32(b + 14)));
        for (char& c : name) c = lower(c);
        bool known = false;
        for (auto& entry : placesByName_) {
            if (entry.first == name) entry.second = number, known = true;
        }
        if (!known) placesByName_.emplace_back(std::move(name), number);
    }
}

// What is asked of one picture of the groups. KOUSAI_TOSHI.exe 0x140222120; in line in the others' 41st slots.
void Screen::takeChange(size_t number) {
    Script& script = engine_.script();
    const size_t grouped = static_cast<size_t>(rules_.groups) * perGroup();
    Image& p = *pictures_[number];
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
        return;
    }
    if (p.stateNow() == -1 || p.asked.picture == 0) return;
    if (p.picture == p.asked.picture) {
        // Shown already: while a state is put back it is not loaded again.
        if (script.restoringOrLoaded() && !rules_.early) p.asked.picture = 0;
        return;
    }
    const bool replaced = !p.asked.update;
    const uint8_t sepia = p.sepia;
    if (replaced) {
        if (!rules_.early && busy() && p.inScene.kind == 1 && p.inScene.layer >= 0 && p.inScene.number >= 0)
            engine_.tasks->layersSwapped(p.inScene.layer, p.inScene.number, engine_.motion.replaying());
        p.letGo(false);
    } else {
        updates = true;
    }
    if (rules_.keepsSepia) p.sepia = sepia;
    if (replaced || rules_.early) {
        // What hangs on it goes with it, and the script forgets it. In LITBUS_WIN32.exe it goes with every new picture, and is
        // not forgotten (0x4b3020).
        for (size_t j = 0; j < grouped; ++j) {
            Image& other = *pictures_[j];
            if (other.linked != &p) continue;
            other.drop();
            if (rules_.early) continue;
            script.context().records.picture(static_cast<int>(j / perGroup()), static_cast<int>(j % perGroup())).reset();
        }
    }
    if (evScroll_->picture() == &p) evScroll_->reset();
}

// Slot 41: one change of the picture. True: not done, call again in the next frame. Kanon.exe 0x1401e7340, CARTAGRA.exe
// 0x14024c260, LUNARiA.exe 0x1401e4930, AIR.exe 0x1401ecd70.
//
// Left out: AIR.exe ends the phase at once when the program is closing (its run counter 0x14056c810 below 1). A callback that
// answers no in every exe (Kanon.exe 0x140053670 through 0x140521d18) would mark the old side's picture (+0x12a8) where a
// picture goes.
bool Screen::onOpen() {
    Script& script = engine_.script();
    const size_t grouped = static_cast<size_t>(rules_.groups) * perGroup();

    if (step == 0) {
        // The files of what is asked for. Not waited for where time must not pass, unless the wait has begun.
        const bool waits = rules_.early || ((!script.restoring || script.fromSave) && !script.jumpedBack && !script.maySkipScene() &&
                                             script.variable(kVarPicturesAtOnce) == 0 && !filmIsOn);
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
            if (rules_.early && i < static_cast<size_t>(perGroup()) && p.asked.picture != 0) firstChanges = true;
            if ((p.asked.picture != 0 && p.asked.picture != p.picture) || p.asked.init) {
                if (p.stateNow() != -1) oldNumbers[i] = static_cast<int16_t>(p.picture);
                if (!rules_.early && i < static_cast<size_t>(perGroup()) && (!p.asked.init || p.stateNow() != -1)) firstChanges = true;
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

        for (size_t i = 0; i < grouped; ++i) takeChange(i);

        // Once in a time step, and not in the first kind of quiet run: the tasks that come or go with the picture are there.
        const double counter = engine_.clock->counter();
        if (!rules_.early && static_cast<double>(toldAt) != counter && engine_.motion.replay != 1) {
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

        if (rules_.early || (!script.restoring && !script.fromSave && !goOn)) {  // LITBUS_WIN32.exe 0x472500: always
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
            if (missing && rules_.early) return;  // LITBUS_WIN32.exe asks for one after the other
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
            if (!rules_.early && (frames != 0 || goOn)) engine_.tasks->pictureFrame();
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
            if (rules_.early) break;  // no task of LITBUS_WIN32.exe comes or goes with the picture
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
            if (!rules_.early) engine_.tasks->pictureFrame();
            if (waitingDraw.there) {
                const WaitingDraw w = waitingDraw;
                startDraw(w.frames, w.param, w.kind, w.a, w.b, w.goOn);
                waitingDraw.there = false;
            }
        }
        tellTransition(transition, fader);
        // LITBUS_WIN32.exe 0x4b34d0: in the second half of kind 27 the new picture takes the place of the old one, once.
        if (rules_.early && transition.kind == 27 && !echoesTurned && static_cast<float>(static_cast<int>(transition.length) / 2) < transition.passed) {
            transition.oldSide = kNone;
            keepOldPicture(true, false);
            echoesTurned = true;
        }
        // The waves' phase, and the new screen for kinds 19, 20 and 29.
        wipe().update(transition, scene(), engine_.clock->units());
    }

    list_.updates = false;
    Movie& movie = engine_.movie();
    const bool filmCovers = movie.startedWithParents() && movie.coversScene() &&
                            !(rules_.filmsGoOnByVariable && script.variable(kFilmsGoOn) != 0);
    if (filmCovers) return;
    // A page stands over the scene and the pictures stand still (+0x222d8c, the global 0x1414ccf2c), and so do the films in
    // them: nobody says that they are not shown (TextureRef::setInUse), so the frame's end would let them go on.
    const ImageWorld& world = ImageWorld::of(engine_);
    if (!engine_.canvas->drawingRender() && !world.prepareAgain && world.framesStandStill) {
        list_.holdMovies();
        if (transition.running) oldList_.holdMovies();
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
// What CARTAGRA.exe and LUNARiA.exe do on their own is in the rules orderedByNumber, eventPicturesMiddle, placesByName and
// middleGroup. "Half the screen's width" is a whole number, (W / 2), in both.
bool Screen::load(Image& image) {
    const int asked = image.asked.picture;
    // LUNARiA.exe: 0x140353004 and 0x140352d1f.
    const auto toMiddle = [&](bool loaded) {
        if (rules_.middleGroup >= 0 && image.inScene.layer == rules_.middleGroup) {
            image.place[1].x.put(static_cast<float>(width / 2));
            if (loaded) image.place[1].y.put(0.0f);  // the exe writes the state and the value as one 64-bit 2
        } else if (rules_.anchoredMiddle && (image.centreX[0] != 0.0f || image.centreY[0] != 0.0f)) {
            image.place[1].put(static_cast<float>(width / 2), static_cast<float>(height / 2));
        }
    };
    if (asked < 1) {
        if (asked != 0 || image.asked.init || image.anythingAsked()) {
            image.apply();
            toMiddle(false);
        }
        image.setPlace3(0.0f, 0.0f);
        return true;
    }
    if (!image.asked.update) image.drop();
    const bool there = image.load();
    // Not needed: the exe asks each of its six textures whether Direct3D failed to make it (+0x17a3 and five more, unless
    // +0xf5e); then it writes "TextureOpenError!", lets go of the picture (slot 4) and says it is done. TextureStore fails
    // with nyan::Error for a picture it can't make.
    if (!there) {
        image.asked.picture = asked;
        return false;
    }

    const GameFiles& files = *engine_.files;
    toMiddle(true);
    if (rules_.figuresY != 0.0f) {
        if (image.inScene.layer == 1 || files.inFirstArchive("CHARCG", image.picture)) {
            image.place[1].put(static_cast<float>(width / 2), rules_.figuresY);
        } else if (static_cast<int>(image.centreX[0]) != 0 || static_cast<int>(image.centreY[0]) != 0) {
            image.place[1].put(static_cast<float>(width / 2), static_cast<float>(height / 2));
        }
    }
    if (rules_.figureWord != 0) placeByWords(image);
    // CARTAGRA.exe 0x1403c3586 to 0x1403c35fa. The archive is asked about the number that was asked for.
    for (int group : rules_.orderedByNumber) {
        if (image.inScene.layer == group) image.order = image.inScene.number;
    }
    if (rules_.eventPicturesMiddle && files.inFirstArchive("EVENTCG", asked)) image.place[1].x.put(static_cast<float>(width / 2));
    // A picture of the GENCG archives counts as the one its first value names (all four exes).
    int id = image.picture;
    if (files.inFirstArchive("GENCG", id))
        id = static_cast<int>(files.value(FileKind::Images, image_value::kSeenAs, image.picture));
    // The plain colours from black on, as large as the screen, are not moved by a quake.
    image.shakesOff = id >= kBlack && id < kBlack + 99 && static_cast<int>(image.width) == width &&
                      static_cast<int>(image.height) == height;
    image.noLayerClip = 0;

    // LITBUS_WIN32.exe 0x548280: the pictures of the figures are drawn with the tone curve this variable has: the light of the day.
    constexpr int32_t kVarFigureCurve = 6531;
    if (rules_.early && image.picture > 9999 && image.picture < 20000) {
        if (const int curve = engine_.script().context().read(kVarFigureCurve); curve != 0) image.setCurve(static_cast<uint8_t>(curve));
    }

    // "scale" and a number in the picture's name: hundredths, kept as a 16-bit float is.
    image.distance = 0.0f;
    const std::string name = files.name(FileKind::Images, id);
    if (!placesByName_.empty()) {
        // CARTAGRA.exe 0x1403c3676: the longest name of the map that the picture's name begins with (0x14011b270 looks the whole
        // name up, then without its last letter, and so on), A to Z as small letters.
        const std::pair<std::string, int>* longest = nullptr;
        for (const auto& entry : placesByName_) {
            const bool begins = !entry.first.empty() && name.size() >= entry.first.size() &&
                                std::equal(entry.first.begin(), entry.first.end(), name.begin(), [](char a, char b) { return a == lower(b); });
            if (begins && (!longest || entry.first.size() > longest->first.size())) longest = &entry;
        }
        if (longest) image.place[1].x.put(static_cast<float>(longest->second));
    }
    if (const size_t at = rules_.early ? std::string::npos : findWord(name, "scale"); at != std::string::npos) {
        std::string_view text = std::string_view(name).substr(at + 5);
        const int number = readDecimal(text, 0);
        image.distance = halfToFloat(SaveWriter::toHalf(static_cast<float>(static_cast<double>(number) / 100.0)));
    }

    if (rules_.flickering != 0 && image.picture == rules_.flickering && !flickers_.empty()) {
        image.list.parts = nullptr;
        image.list.next = image.list.again = flickers_.data();
        image.list.until = engine_.motion.now;
    }

    bool scrolls = rules_.eventPicturesScroll;
    if (scrolls && rules_.stillEvents != 0) {
        scrolls = engine_.script().variable(2) == 0 && !beginsWith(name, engine_.exe->string(rules_.stillEvents));
    }
    if (scrolls && files.inFirstArchive("EVENTCG", id)) {
        // planetarian_SnowGlobe.exe 0x140367ace, 0x140367aef: no start is given.
        const int start = engine_.game == LucaGame::SnowGlobe ? EvScroll::kNone : static_cast<int>(files.value(FileKind::Images, image_value::kStartY, id));
        if (!rules_.early && image.canvasWidth() > width && image.canvasHeight() >= height) evScroll_->setWide(true, &image, start);
        else if (image.canvasHeight() > height) evScroll_->setTall(&image, start);
    }
    // Unless it is on show already (0x140032170).
    const bool onShow = image.stateNow() != -1 && image.visible &&
                        (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
    if (!onShow) image.show(0, 0);
    image.leavesAtEnd = true;
    if (rules_.figureWord != 0 && image.picture > 10000 && image.picture < 12000 && engine_.script().context().notAtEnd)
        image.centreX.fill(static_cast<float>(image.canvasWidth() / 2));
    image.setPlace3(0.0f, 0.0f);
    return true;
}

// ScreenRules::figureWord, 0x14033d7e6 to 0x14033dbbb.
void Screen::placeByWords(Image& image) {
    const ExeImage& exe = *engine_.exe;
    const std::string name = engine_.files->name(FileKind::Images, image.picture);
    if (beginsWith(name, exe.string(rules_.figureWord)) || (!image.asked.updating && (image.centreX[0] != 0.0f || image.centreY[0] != 0.0f)))
        image.place[1].put(static_cast<float>(width / 2), static_cast<float>(height / 2));
    if (name.size() < 6 || !beginsWith(name, "CG") || !beginsWith(std::string_view(name).substr(3), "_SI")) return;
    int part = 0;
    for (const auto& [word, times] : rules_.wideNames) {
        if (beginsWith(name, exe.string(word))) {
            part = width * times / 1280;
            break;
        }
    }
    image.place[1].x.put(static_cast<float>(part));
}

}  // namespace nyan::luca
