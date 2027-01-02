// The page to save and load: what it does. Addresses without a name are Kanon.exe's.
//
// The exe keeps the textures of the saves' pictures in a store of their own (0x141227050, beside SaveDataMan), which it gives to each
// picture here (Image +0x1448, +0x1740 and every 0x118 on). Their ids are the saves' own, so one TextureStore does for all.

#include "nyan/luca/tasks/save_load.hpp"

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/texture_store.hpp"
#include "save_load_early.hpp"

namespace nyan::luca {

namespace {

Engine& checked(Engine& engine) {
    if (!engine.tasks || !engine.files) fail("Luca System: a save page without a task list or files");
    return engine;
}

int languageIndex(const Services& services) {
    const int language = static_cast<int>(services.language);
    return language < int(kMostLanguages) ? language : 0;
}

}  // namespace

// ---- rules ----------------------------------------------------------------------------------------------------------

// Slot 13 (afterAllInits), slot 1 (beforeFibers) and slot 14 (onStart) of each exe: Kanon.exe 0x1401c59f0, 0x1401c65d0,
// 0x1401c5d80; AIR.exe 0x1401caa20, 0x1401cb690, 0x1401cae50; LUNARiA.exe 0x1401c2c40, 0x1401c3870, 0x1401c3030; CARTAGRA.exe
// 0x140227ca0, 0x140228a00, 0x140228190.
SaveLoadRules saveLoadRulesFor(LucaGame game) {
    SaveLoadRules rules;
    switch (game) {
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x1401c06c0, 0x1401c1280, 0x1401c0a50, 0x1401c1900
            rules.look = SaveLoadRules::Look::Harmonia;
            rules.columns = 4, rules.rows = 3, rules.places = 120;
            rules.cellWidth = 388, rules.cellHeight = 228;
            rules.pagesX = 194, rules.pagesY = 304;
            rules.cutMargin = 10;
            rules.textSize = {40, 40, 40};
            rules.lineSpacing = {3, 3, 3};
            rules.headMargin = 0x58;
            rules.textWidth = 1480;
            rules.emptyMargin = 2;  // 0x1401c4bd0
            rules.markHeight = 49;
            rules.brokenPicture = 0xfa29;
            rules.numbersName = 0x14048ec70, rules.saveArrowsName = 0x14048ec90, rules.loadArrowsName = 0x14048eca0;
            return rules;
        case LucaGame::Kanon:
            rules.look = SaveLoadRules::Look::Kanon;
            rules.numbersName = 0x14048ec70, rules.saveArrowsName = 0x14048ec90, rules.loadArrowsName = 0x14048eca0;
            return rules;
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x1401d1590, 0x1401d2190, 0x1401d1950, 0x1401d2710
            rules.look = SaveLoadRules::Look::SnowGlobe;
            rules.columns = 4, rules.rows = 3, rules.places = 120;
            rules.cellWidth = 293, rules.cellHeight = 168;
            rules.textSize = {30, 28, 28, 30, 30};
            rules.lineSpacing = {8, 11, 11, 8, 8};
            rules.pagesDown = 0;
            rules.textWidth = 1020;
            rules.emptyMargin = 0;  // 0x1401d58f0
            rules.brokenPicture = 0xfa1f;  // 0x1401d1950: 0xfa1e at 1280
            rules.markHeight = 30;
            rules.numbersName = ExeImage::kHere | 0x14049b108, rules.saveArrowsName = ExeImage::kHere | 0x14049b128;
            rules.loadArrowsName = ExeImage::kHere | 0x14049b138;
            return rules;
        case LucaGame::Air:
            rules.look = SaveLoadRules::Look::Air;
            rules.numbersName = 0x140486fd0, rules.saveArrowsName = 0x140486ff0, rules.loadArrowsName = 0x140487000;
            return rules;
        case LucaGame::Lunaria:
            rules.look = SaveLoadRules::Look::Lunaria;
            rules.columns = 4, rules.rows = 3, rules.places = 120;
            rules.cellWidth = 0x1a6, rules.cellHeight = 0xf8;
            rules.cutMargin = 0xe;
            rules.textSize = {0x28, 0x28, 0x28};
            rules.lineSpacing = {3, 3, 3};
            rules.headMargin = 0x30;
            rules.pagesDown = 0;
            rules.emptyMargin = 2;
            rules.markHeight = 0x3e, rules.markMargin = 0x12;
            rules.textWidth = 0x5c8;
            rules.numbersName = 0x14048bcc0, rules.saveArrowsName = 0x14048bce0, rules.loadArrowsName = 0x14048bcf0;
            return rules;
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x1403ab810, 0x1403ac6d0, 0x1403abe60, 0x1403ac9a0
            rules.look = SaveLoadRules::Look::Kousai;
            rules.columns = 1, rules.rows = 5;
            rules.places = 100;
            rules.cellWidth = 781, rules.cellHeight = 187;
            rules.itemWidth = 687, rules.itemHeight = 154;
            rules.pictureX = 55, rules.pictureY = 11;
            rules.pagesX = 346, rules.pagesY = 55;
            rules.cutMargin = 14;  // (and 715 wide; its look never cuts)
            // +0xd78 is the size of the chapter's line; the words' own, 38, is in setRowTexts().
            rules.textSize = {35, 35, 35};
            rules.lineSpacing = {3, 3, 3};
            rules.headHeight = 2 * 38 + 75 + 58;
            rules.textWidth = 870;
            rules.markHeight = 49, rules.markMargin = 18;
            rules.brokenPicture = 0xf856;  // 0xf855, and one more unless the screen is 1280 wide
            rules.brokenInMiddle = true;
            rules.usesExtraShade = true;
            rules.loadEndsAtWaitingTask = true;
            rules.placesBeforeMouse = true;
            rules.endsRunModes = true;
            rules.retakesByLanguage = true;
            rules.numbersName = ExeImage::kHere | 0x14050ee40;
            rules.saveArrowsName = ExeImage::kHere | 0x14050ee70, rules.loadArrowsName = ExeImage::kHere | 0x14050ee80;
            return rules;
        case LucaGame::Cartagra:
            rules.look = SaveLoadRules::Look::Cartagra;
            rules.cellWidth = 0x153, rules.cellHeight = 0xc3;
            rules.cutMargin = 0xe;
            rules.textSize = {0x28, 0x28, 0x28};
            rules.lineSpacing = {3, 3, 3};
            rules.headMargin = 0x30;
            rules.pagesDown = 0;
            rules.textWidth = 0x578;
            rules.emptyMargin = 4;
            rules.markHeight = 0x2f, rules.markMargin = 0x12;
            rules.brokenPicture = 0xf82b;  // 0x1402282d7: 0xf82a, and one more unless the screen is 1280 wide
            rules.brokenInMiddle = true;
            rules.usesExtraShade = true;
            rules.staysAfterSaving = true;
            rules.loadEndsAtWaitingTask = true;
            rules.placesBeforeMouse = true;
            rules.ownSounds = true;
            rules.endsRunModes = true;
            rules.comments = rules.retakesByLanguage = true;
            rules.numbersName = 0x1404feb00, rules.saveArrowsName = 0x1404feb20, rules.loadArrowsName = 0x1404feb30;
            return rules;
        case LucaGame::SummerPocketsRB:
            // guess: Kanon.exe's page, a month older, with CARTAGRA.exe's cells, the other game of 1920 pixels with five columns (its
            // saves' pictures are 320 wide, CARTAGRA.exe's 328). Not checked in SummerPocketsRB.exe. Data: the pictures' names stand in
            // its plain data beside each other as Kanon.exe's do.
            rules.look = SaveLoadRules::Look::SummerPockets;
            rules.cellWidth = 0x153, rules.cellHeight = 0xc3;
            rules.cutMargin = 0xe;
            rules.textSize = {0x28, 0x28, 0x28};
            rules.lineSpacing = {3, 3, 3};
            rules.headMargin = 0x30;
            rules.pagesDown = 0;
            rules.emptyMargin = 4;  // Data: the picture of an empty place is 8 larger than a save's
            rules.markHeight = 0x3e, rules.markMargin = 0x12;
            rules.textWidth = 0x5c8;
            rules.numbersName = 0x1406ea280, rules.saveArrowsName = 0x1406ea2a0, rules.loadArrowsName = 0x1406ea2b0;
            return rules;
        case LucaGame::Loopers:
            // guess: LUNARiA.exe's page, the nearest in age. Not checked in LOOPERS.exe, which is of an older generation. Data: the
            // pictures; between the edges of the page's background is room for four columns of its saves' pictures.
            rules = saveLoadRulesFor(LucaGame::Lunaria);
            rules.look = SaveLoadRules::Look::Loopers;
            rules.cellWidth = 0x186, rules.cellHeight = 0xe6;
            rules.numbersName = 0x140433418;
            rules.saveArrowsName = rules.loadArrowsName = 0;
            rules.saveArrows = 63667, rules.loadArrows = 63536;
            return rules;
        case LucaGame::LittleBusters:  // LITBUS_WIN32.exe 0x4a3150, 0x4a7bd0
            rules.look = SaveLoadRules::Look::LittleBusters;
            rules.refusesBySound = true;
            rules.loadWaitsForScript = false;
            rules.cellWidth = 0xec, rules.cellHeight = 0x88;
            rules.textSize = {0x18, 0x18, 0x18};
            rules.lineSpacing = {4, 4, 4};
            rules.headMargin = 0x1c;
            rules.textWidth = 0x3d8;
            rules.emptyMargin = 0;
            rules.shade = 200;
            rules.brokenPicture = 0xfa06, rules.numbersPicture = 0xfa53, rules.lightBoxPicture = 64038;
            rules.saveArrows = 0xfa52, rules.loadArrows = 0xfa31;
            return rules;
        default:
            fail("Luca System: the save page of this game is not known");
    }
}

// ---- the threads that decode the saves' pictures --------------------------------------------------------------------

// The exe has one cPngThread for each place, run by a pool as large as there are places (0x14024cea0 with 0xc9). Each waits
// until the loader has the file (0x1400cdae0) and then has the cache decode it. Here the cache reads the file itself, so a
// job doesn't wait for the loader, and two threads do all of them.
struct PngThreads::State {
    explicit State(PngCache& cache) : cache(cache) {}

    PngCache& cache;
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::array<int, 2>> waiting;  // number, picture
    std::vector<int> busy;                   // numbers that wait or are being decoded
    std::vector<std::thread> threads;
    bool ending = false;                     // +0x15ad8 of the page (0x141117638)
    std::atomic<bool> stopped{false};        // +0x15aa0 (0x141117600): nothing is decoded any more

    void run();
};

// Slot 1 of cSaveLoad::cPngThread, Kanon.exe 0x1401cca40 (CARTAGRA.exe 0x14022f500, the same): up to two tries.
void PngThreads::State::run() {
    for (;;) {
        std::array<int, 2> job{};
        {
            std::unique_lock<std::mutex> hold(lock);
            wake.wait(hold, [this] { return ending || !waiting.empty(); });
            if (ending) return;
            job = waiting.front();
            waiting.pop_front();
        }
        if (!stopped.load()) {
            for (int tries = 0; tries < 2; ++tries) {
                if (cache.decode(job[1])) break;
                std::this_thread::yield();  // 0x140273a50
            }
        }
        const std::lock_guard<std::mutex> hold(lock);
        std::erase(busy, job[0]);
    }
}

PngThreads::PngThreads(PngCache& cache) : state_(std::make_unique<State>(cache)) {}

PngThreads::~PngThreads() { finish(); }

// Kanon.exe 0x14024d400.
void PngThreads::start(int number, int picture) {
    State& state = *state_;
    {
        const std::lock_guard<std::mutex> hold(state.lock);
        for (const int one : state.busy) {
            if (one == number) return;
        }
        state.busy.push_back(number);
        state.waiting.push_back({number, picture});
        state.ending = false;
        state.stopped.store(false);
        constexpr size_t kThreads = 2;
        if (state.threads.size() < kThreads) state.threads.emplace_back([&state] { state.run(); });
    }
    state.wake.notify_one();
}

// Kanon.exe 0x14014a3f0.
bool PngThreads::running(int number) const {
    const std::lock_guard<std::mutex> hold(state_->lock);
    for (const int one : state_->busy) {
        if (one == number) return true;
    }
    return false;
}

bool PngThreads::anyRuns() const {
    const std::lock_guard<std::mutex> hold(state_->lock);
    return !state_->busy.empty();
}

// Kanon.exe 0x14024d5a0 for each of them, after +0x15ad8 = 1.
void PngThreads::finish() {
    State& state = *state_;
    {
        const std::lock_guard<std::mutex> hold(state.lock);
        state.ending = true;
        state.stopped.store(true);
        state.waiting.clear();
    }
    state.wake.notify_all();
    for (std::thread& thread : state.threads) thread.join();
    state.threads.clear();
    state.busy.clear();
}

// ---- the task -------------------------------------------------------------------------------------------------------

SaveLoad::SaveLoad(Engine& engine)
    : Task(*checked(engine).tasks),
      engine_(engine),
      rules_(saveLoadRulesFor(engine.game)),
      frame_(engine),
      underFrame_(engine),
      list_(engine),
      images_(engine),
      oneLine_(engine),
      words_(engine),
      slide_(engine),
      render_(engine),
      leftHints_(engine),
      rightHints_(engine),
      infoBox_(engine),
      scene_(engine),
      frozen_(engine),
      cache_(*engine.files),
      threads_(cache_),
      sides_(engine),
      pen_(engine) {
    // Kanon.exe 0x1401c5520, CARTAGRA.exe 0x140227610, LUNARiA.exe 0x1401c2750, AIR.exe 0x1401ca540. A load ends all tasks but
    // this one, which shows it.
    survivesEndAll = true;                 // +0xda5
    rule(TaskRule::NoSkipping) = true;     // +0xda8
    rule(TaskRule::HoldsScene) = true;     // +0xdaf
    if (rules_.comments) memo_ = std::make_unique<EditBox>(engine);
    if (early()) early_ = std::make_unique<Early>();
}

SaveLoad::~SaveLoad() { threads_.finish(); }

SaveFile& SaveLoad::save(int number) const { return engine_.saveDataMan().save(number); }

// Kanon.exe 0x14028c0c0 on the record.
SaveState SaveLoad::stateOf(int number) const { return save(number).state(); }

bool SaveLoad::written(int number) const {
    const SaveState state = stateOf(number);
    return state == SaveState::Valid || state == SaveState::Broken;
}

int SaveLoad::firstPicture() const { return GameFiles::kFirstSavePicture; }  // 0x141222f48

const LanguageStrings& SaveLoad::text(FixedText which) { return engine_.dialog().fixedText(which); }

// The picture names the exe holds. The one of the numbers has the screen's width in it ("%d").
std::string SaveLoad::exeName(uint64_t address, int number) const {
    const LucaExe exe = engine_.exe ? identifyExe(*engine_.exe) : LucaExe{};
    if (!exe.knownBuild || address == 0) fail("Luca System: the save page's pictures can't be read from this build of the exe");
    std::string name = engine_.exe->string(address);
    if (const size_t at = name.find("%d"); at != std::string::npos) name.replace(at, 2, std::to_string(number));
    return name;
}

// Slot 13, Kanon.exe 0x1401c59f0. The exe also makes the pool of the threads here (0x14024cea0) and a lock (+0x15aa0).
// CARTAGRA.exe 0x140227ca0 makes the task "MemoEdit" here, too, and the four pictures it writes comments into (0x140378e60 on
// +0x91a0, +0xb4a8 and on), which drawMemo() doesn't need.
void SaveLoad::afterAllInits() {
    marksGap_ = width * rules_.marksGap / 0x500;
    textSize_ = rules_.textSize;
    letterSpacing_ = rules_.letterSpacing;
    lineSpacing_ = rules_.lineSpacing;

    SaveDataMan& saves = engine_.saveDataMan();
    newestOfAll_ = saves.newestFound[0];
    newestPlace_ = saves.newestFound[1];
    if (lastLoaded < 0) lastLoaded = newestOfAll_;
    int page = 0;
    int number = lastLoaded;
    bool counts = true;
    if (number == rules_.quick() && saves.quickLoad() == 0) {
        // The quick save is gone: the newest place instead.
        number = newestPlace_ - 1;
        lastLoaded = newestPlace_;
        if (number < 0) {
            lastLoaded = 0;
            counts = false;
        }
    } else if (number == rules_.quick() || number >= 1) {
        if (number < 0 || count_ < number) number = newest_;
        number = number - 1;
    } else {
        counts = false;
    }
    if (counts) page = number / rules_.perPage();
    if (memo_) tasks().registerTask(*memo_, "MemoEdit");
    askAround(page, false);
    for (int i = 1; i <= rules_.quick() + 1; ++i) saves.askInfo(i, false);
}

// The page and the two beside it.
void SaveLoad::askAround(int page, bool now) {
    askForPage(page, now);
    askForPage(page + 1, now);
    askForPage(page - 1, now);
}

// Kanon.exe 0x1401cc060: what is known of the saves of a page is asked for, and for those that are written a thread begins
// to decode the picture, unless the renderer has it already.
void SaveLoad::askForPage(int page, bool now) {
    if (pages_ == 0) pages_ = 10;
    if (page < 0) page += pages_;
    if (page == -1) page = pages_ - 1;
    if (page == pages_) page = 0;
    const int first = page * rules_.perPage();
    for (int i = 1; i <= rules_.perPage(); ++i) {
        const int number = first + i;
        if (number >= rules_.quick() + 1) continue;
        engine_.saveDataMan().askInfo(number, now);
        if (!startedWithParents()) continue;
        if (!written(number)) continue;
        Image* const picture = number < static_cast<int>(pictures_.size()) ? pictures_[static_cast<size_t>(number)].get() : nullptr;
        if (!picture || picture->stateNow() != -1) continue;
        const int id = firstPicture() + number;
        // 0x1400cdd90: the picture's file is known to the loader's table.
        if (!engine_.files->has(FileKind::Images, id)) continue;
        // (0x141227190: the table of the textures made for the saves' pictures, by picture.)
        if (id == 0 || id > 0xffff || !engine_.textures->hasPicture(id)) threads_.start(number, id);
    }
}

// Slot 34, Kanon.exe 0x1401cc880. (A place that was loaded counts without the 1 taken off: exe.)
void SaveLoad::requestFiles() {
    if (early()) return askInitialEarly(true);
    int number = lastLoaded;
    int page = 0;
    if (number < 0) {
        number = newestOfAll_;
        if (static_cast<unsigned>(number - 1) > 200u) {
            askAround(0, true);
            return;
        }
        if (number < 0 || count_ < number) number = newest_;
        number = number - 1;
    }
    page = number / rules_.perPage();
    askAround(page, true);
}

// Kanon.exe 0x1401cc910.
void SaveLoad::findNewest() {
    SaveDataMan& saves = engine_.saveDataMan();
    newestOfAll_ = saves.newest(rules_.quick());
    newestPlace_ = saves.newest(rules_.places);
    newest_ = mode() != kSave && saves.quickLoad() != 0 ? newestOfAll_ : newestPlace_;
}

// Kanon.exe 0x1401cc970, CARTAGRA.exe 0x14022f3e0: the item and the page of a place.
SaveLoad::Spot SaveLoad::spotOf(int number) {
    if (number < 1 || count_ < number) number = newest_;
    Spot spot;
    spot.page = (number - 1) / rules_.perPage();
    if (list_.pageCount() == 0) return spot;
    ItemSelect::Page* const page = list_.pageAt(spot.page);
    if (!page) return spot;
    for (ItemSelect::Item& item : page->items) {
        if (item.choice.value2 == number) {
            spot.item = item.index;
            return spot;
        }
    }
    return spot;
}

// Kanon.exe 0x1401cc290: the picture of a valid save is taken once its file is there and no thread is at it any more. True:
// it has been taken in this frame.
bool SaveLoad::openPicture(int page, int column, int row) {
    const unsigned index = static_cast<unsigned>(column + (row + page * rules_.rows) * rules_.columns);
    if (index >= static_cast<unsigned>(rules_.quick())) return false;
    const int number = static_cast<int>(index) + 1;
    // LITBUS_WIN32.exe 0x4a8370: also that of a broken save.
    if (stateOf(number) != SaveState::Valid && !(early() && stateOf(number) == SaveState::Broken)) return false;
    Image* const picture = pictures_[static_cast<size_t>(number)].get();
    if (!picture) return false;  // (the exe asks an empty picture, which has none)
    const int id = firstPicture() + number;
    if (picture->stateNow() != -1 || !engine_.loader->pictureLoaded(id)) return false;
    if (!threads_.running(number)) {
        // 0x140107800 with (id, 0, 2).
        if (!picture->open(id, false)) engine_.saveDataMan().setBroken(number);
    }
    picture->setSize(engine_.style->thumbnailWidth, engine_.style->thumbnailHeight);
    return true;
}

// Slot 7, Kanon.exe 0x1401c5cc0. (LUNARiA.exe 0x1401c2f70 hands the dialog whatever its fourth register holds as the frames.)
// CARTAGRA.exe 0x1402280b0.
void SaveLoad::startWithMode(int mode) {
    if (rules_.endsRunModes && parent() != &engine_.systemMenu()) engine_.script().stopSkippingForPage();
    if (mode == kQuickLoad) {
        const int quick = engine_.saveDataMan().quickLoad();
        if (quick != 1 && rules_.refusesBySound) {
            engine_.sound->playSystem(5);
            return;
        }
        if (quick != 1) {
            Dialog& dialog = engine_.dialog();
            dialog.ask(Dialog::kButton, text(quick == 2 ? FixedText::QuickSaveBroken : FixedText::NoQuickSave), -1, 0);
            dialog.shade = Dialog::kMenuShade;
            return;
        }
        engine_.sound->playSystem(engine_.sound->rules().openSound);
    }
    setMode(mode);
    start();
}

// Slot 14, Kanon.exe 0x1401c5d80.
void SaveLoad::onStart() {
    takesInput = true;
    tasks().findActive();
    SaveDataMan& saves = engine_.saveDataMan();
    if (mode() == kQuickSave) {
        shown_ = false;
        saves.startSave(rules_.quick(), kQuickSave);
        return;
    }
    keepsScreen_ = false;
    // Not from the system menu, which has kept the frame itself.
    if (mode() == kSave && !engine_.systemMenu().startedWithParents()) keepsScreen_ = saves.keepScreen(false);
    saves.holdJobs();
    shown_ = true;
    pages_ = rules_.pages();
    if (mode() != kSave && saves.quickLoad() != 0) pages_ = rules_.pages() + 1;
    lookA_ = lookB_ = nullptr;
    hasSides_ = false;
    if (Image* empty = empty_.get()) empty->color = {0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};

    broken_ = track(images_.open(rules_.brokenPicture != 0 ? rules_.brokenPicture : width != 0x500 ? 0xfa20 : 0xfa1f));
    numbers_ = track(rules_.numbersPicture != 0 ? images_.open(rules_.numbersPicture) : images_.open(exeName(rules_.numbersName, width)));
    if (rules_.lightBoxPicture != 0) {
        lightBox_ = track(images_.open(rules_.lightBoxPicture));
        if (Image* cells = lightBox_.get()) cells->hide();  // only its cells are drawn
    }
    pictures_.clear();
    for (int i = 0; i < rules_.quick() + 1; ++i) {
        pictures_.push_back(images_.track(images_.add()));
    }
    growing_ = images_.track(images_.add());
    loaded_ = images_.track(images_.addRef());
    const int arrows = mode() == kSave ? rules_.saveArrows : rules_.loadArrows;
    turns_ = track(arrows != 0 ? images_.open(arrows) : images_.open(exeName(mode() == kSave ? rules_.saveArrowsName : rules_.loadArrowsName, 0)));

    const size_t language = static_cast<size_t>(languageIndex(engine_));
    oneLine_.create(rules_.textWidth, 1, 100, 1);
    oneLine_.baseSize = textSize_[language];
    words_.create(rules_.textWidth, 4, 400, 3);
    words_.baseSize = textSize_[language];
    words_.lineSpacing = lineSpacing_[language];
    words_.trimTail = false;
    words_.noRuby = !early();  // LITBUS_WIN32.exe 0x4a3683 sets trimTail alone
    words_.nameBeside = false;
    words_.newLineTagIsSpace = !early();
    wordsOf_ = -1;
    openLook();
    asksToSave_ = asksToLoad_ = asksToDelete_ = false;
    wordsLanguage_ = -1;

    cache_.open(firstPicture(), rules_.quick() + 1);
    engine_.textures->setPngCache(&cache_);

    count_ = rules_.places;
    if (mode() != kSave && saves.quickLoad() != 0) {
        count_ = rules_.quick();
        newest_ = newestOfAll_;
    } else {
        newest_ = newestPlace_;
    }
    askAround(pageOf(mode() != kQuickLoad ? lastLoaded : rules_.quick()), true);
    closing_ = false;
}

// In Kanon.exe 0x1401c5d80: where the page begins. CARTAGRA.exe 0x140228190 has the page of the quick
// save written out as 10, which is what this gives; 0x14022f3a0 is the same by itself.
int SaveLoad::pageOf(int number) const {
    if ((mode() != kQuickLoad && number < 1) || static_cast<unsigned>(count_) < static_cast<unsigned>(number)) number = newest_;
    return (number - 1) / rules_.perPage();
}

PicturePointer<Image> SaveLoad::track(Image* image) { return image ? images_.track(*image) : PicturePointer<Image>(); }

// Slot 1, Kanon.exe 0x1401c65d0. (The exe then goes through the two turn buttons and gives a copy of each its place at
// turnY_; the copies are dropped, so nothing comes of it. 0x1401c6a50 is that copy.)
void SaveLoad::beforeFibers() {
    if (early()) return;
    const Style& style = *engine_.style;
    footHeight_ = style.guide.bottomMargin + style.guide.lineHeight;
    headHeight_ = 0;
    for (size_t i = 0; i < static_cast<size_t>(languageCount(engine_.game)); ++i) {
        const int high = textSize_[i] + rules_.headMargin + ((textSize_[i] + lineSpacing_[i]) * 3 - lineSpacing_[i]);
        if (headHeight_ < high) headHeight_ = high;
    }
    if (rules_.headHeight != 0) headHeight_ = rules_.headHeight;
    pagesX_ = (width - rules_.columns * rules_.cellWidth) / 2 + (rules_.cellWidth - style.thumbnailWidth) / 2;
    pagesY_ = (rules_.cellHeight - style.thumbnailHeight) / 2 + rules_.pagesDown + headHeight_ +
              (height - headHeight_ - footHeight_ - style.taskD2c - rules_.rows * rules_.cellHeight) / 2 + style.taskD2c;
    if (rules_.pagesX != 0) pagesX_ = rules_.pagesX, pagesY_ = rules_.pagesY;
    for (const std::unique_ptr<ItemSelect::Page>& page : list_.pages) {
        page->layout.x = pagesX_;
        page->layout.y = pagesY_;
        page->place(false);
    }
    turnY_ = (height - headHeight_ - footHeight_) / 2 + headHeight_;
    if (cuts_) {
        list_.cut = {pagesX_ - rules_.cutMargin, headHeight_,
                     style.thumbnailWidth + (rules_.columns - 1) * rules_.cellWidth + 2 * rules_.cutMargin, height - headHeight_ - footHeight_};
    }
}

// 0x140026950 for a list without option pages: it is being turned, dragged or pressed.
bool SaveLoad::listBusy() const {
    if (!list_.running && !list_.inCallback) return false;
    return list_.target != kUnset || list_.dragging != 0 || list_.edgeY != 0 || list_.edgeX != 0 || list_.marks.pressed > -1;
}

// Slot 15, Kanon.exe 0x1401ca390: the key for the next language, the frame for the saves' pictures after such a change, and up
// to six pictures a frame (two while the page slides in or out): this page's first, then the one before from its right
// side and the one after from its left.
void SaveLoad::afterFibers() {
    bool moving = slide_.state != SlideScreen::Resting;
    if (slide_.state > SlideScreen::Resting && slide_.mover) {
        TaskOffsets::Fade& y = slide_.mover->y[static_cast<size_t>(slide_.pair)];
        if (y.stepsWhenAsked) y.step();
        if (y.fader.value() == 0.0f) moving = false;
    }
    // (LITBUS_WIN32.exe: the page doesn't ask for it, no call of 0x432da0 in the class at 0x795ad8.)
    if (!early() && hasFocus() && !moving && !listBusy()) engine_.languageIndicator().nextLanguage();

    SystemMenu& menu = engine_.systemMenu();
    const bool otherLanguage = rules_.retakesByLanguage && engine_.saveDataMan().screenLanguage() != engine_.language;
    const bool may = !rules_.retakesByLanguage || (mode() == kSave && !engine_.script().fromSave);
    if ((menu.retakeAsked() || otherLanguage) && may && !engine_.saveDataMan().screenWaits()) {
        engine_.saveDataMan().keepScreen(true);
        menu.retakeAsked() = false;
    }

    if (asksToSave_ || !shown_ || closing_ || asksToLoad_) return;
    const int page = early() ? early_->page : list_.page;
    const int before = page - 1 < 0 ? pages_ - 1 : page - 1;
    const int after = page + 1 < pages_ ? page + 1 : 0;
    const bool rests = slide_.state == SlideScreen::Resting;
    const int most = rests ? 6 : 2;
    int taken = 0;
    for (int row = 0; row < rules_.rows; ++row) {
        for (int column = 0; column < rules_.columns; ++column) {
            if (openPicture(page, column, row) && ++taken >= most) return;
        }
    }
    if (!rests) return;
    for (int column = rules_.columns - 1; column >= 0; --column) {
        for (int row = 0; row < rules_.rows; ++row) {
            if (openPicture(before, column, row) && ++taken >= most) return;
        }
    }
    for (int column = 0; column < rules_.columns; ++column) {
        for (int row = 0; row < rules_.rows; ++row) {
            if (openPicture(after, column, row) && ++taken >= most) return;
        }
    }
}

// The sizes of drawInfo().
void SaveLoad::expectLetters() {
    if (rules_.look == SaveLoadRules::Look::LittleBusters) return;
    const int language = static_cast<int>(engine_.language);
    engine_.fonts->find(textSize_[static_cast<size_t>(language < int(kMostLanguages) ? language : 0)], language);
    for (const int size : {32 * width / 0x500, width == 0x500 ? 0x18 : 0x26}) engine_.fonts->find(size);
}

// Slot 26, Kanon.exe 0x1401ca670.
void SaveLoad::resetFields() {
    if (keepsScreen_) {
        engine_.saveDataMan().forgetScreen();
        keepsScreen_ = false;
    }
    turnButtons_.clear();
    opensFrom = {kUnset, kUnset};
    render_.drop();    // slot 9 of the picture at +0x8bc8
    frozenShown_ = false;
    infoBox_.release();  // slot 4 of the picture at +0xc2c8
    infoBoxFor_ = -1;
    loaded_.reset();
    loadedOver_ = nullptr;
    lookA_ = lookB_ = nullptr;
}

// Slot 68, Kanon.exe 0x1401c6cf0: a pointer that is down when the language changes can't drag any more.
// Gestures +0x34 (down) and +0x19c (tap) of the first pointer, +0xe98 its "drag is used" (the sixth of the marks from +0xdd0
// on, 0x28 apart: used, press, long press, flick, tap, drag).
void SaveLoad::onLanguageChange() {
    Pointer& first = engine_.input->pointers[0];
    if (first.down || first.tap) first.usedDrag = true;
}

bool SaveLoad::canBeDeleted(int number) {
    Image* const picture = pictures_[static_cast<size_t>(number)].get();
    const SaveState state = stateOf(number);
    if (!picture || picture->stateNow() == -1) return state == SaveState::Broken;
    return state == SaveState::Valid || state == SaveState::Broken;
}

// 0x140235c30: what the item under the cursor stands for.
int SaveLoad::chosenPlace() {
    if (early()) return chosenPlaceEarly();
    return mode() == kQuickLoad ? rules_.quick() : list_.choice().value2;
}

std::array<int, 2> SaveLoad::chosenCorner() {
    if (early()) return cornerEarly();
    const ItemSelect::Item& item = list_.item();
    return {static_cast<int>(item.x) + rules_.pictureX, static_cast<int>(item.y) + rules_.pictureY};
}

void SaveLoad::hint(int id, GuideButtons::State state) {
    leftHints_.setState(id, state);
    rightHints_.setState(id, state);
}

// Slot 3, Kanon.exe 0x1401cb830: which of the two hints can be used: "the newest" (1) and "delete" (0). In LUNARiA.exe
// 0x1401c8b00 and CARTAGRA.exe 0x14022e170 the look has its own part behind it, whatever the hints did.
void SaveLoad::prepareDraw() {
    prepareHints();
    // The exes set +0xc55 for the look's part alone: it is drawn as if the page stood at 0.
    fixedY = true;
    prepareLook();
    fixedY = false;
}

void SaveLoad::prepareHints() {
    if (early()) return prepareHintsEarly();
    if (mode() == kQuickSave) return;
    const int number = chosenPlace();
    bool onItem = true;
    if (engine_.input->device == Device::Mouse) {
        const Mouse& mouse = engine_.input->mouse;
        onItem = list_.currentPage().itemAt({mouse.x, mouse.y}) >= 0;
        // The cursor's mode 0x14170ae20, and 0x1416335a0: the first pointer is the mouse (framework.md 6).
        if (mouse.cursorMode != 0 || !engine_.input->pointers.isMouse || list_.page == rules_.pages() || number == newest_) onItem = true;
    }
    if (number < 0 || !hasFocus()) return;
    // 0x1401b2e30: a decision is waiting.
    if (!list_.pages.empty() && list_.currentPage().cursor.waits != 0.0f) return;
    const bool atNewest = newest_ < 0 || ((number == newest_ || asksToSave_) && onItem);
    hint(kNewestHint, atNewest ? GuideButtons::kGrey : GuideButtons::kUsable);
    hint(kDeleteHint, canBeDeleted(number) && !asksToSave_ ? GuideButtons::kUsable : GuideButtons::kGrey);
}

// Kanon.exe 0x1401c9e50, the items' question before a decision counts: saving goes everywhere but onto a save whose picture
// isn't there yet; loading needs a save with its picture, or a broken one, which is refused with a message later.
// CARTAGRA.exe 0x14022c410 is the same (0x1400b5200 is its function for the glow).
bool SaveLoad::mayDecide(ItemSelect::Item& item) {
    const int number = item.choice.value2;
    Image* const picture = pictures_[static_cast<size_t>(number)].get();
    const bool noPicture = !picture || picture->stateNow() == -1;
    const SaveState state = stateOf(number);
    if (rows() && engine_.input->device != Device::Keys) {
        // KOUSAI_TOSHI.exe 0x1403afc20: a stretch under the words takes no click.
        const Point at = engine_.input->pointers[0].position;
        const float x = static_cast<float>(static_cast<int>(item.x)) + 315.0f, y = static_cast<float>(static_cast<int>(item.y)) + 115.0f;
        if (x <= at.x && at.x < x + 376.0f && y <= at.y && at.y < y + 28.0f) return false;
    }
    const int waits = rows() ? 0 : 30;
    bool refused = false;
    if (mode() == kSave) {
        if (state != SaveState::Missing && (noPicture || !written(number)) && state != SaveState::Broken) {
            refused = true;
        } else {
            list_.waitAfter = list_.waitAfterTouch = waits;
            list_.currentPage().sound(4);
        }
    }
    if (!refused && mode() == kLoad) {
        if (state == SaveState::Broken) {
            list_.waitAfter = list_.waitAfterTouch = 0;
            engine_.sound->playSystem(engine_.sound->rules().openSound);
        } else if (noPicture || state != SaveState::Valid) {
            refused = true;
        } else {
            list_.waitAfter = list_.waitAfterTouch = waits;
            list_.currentPage().sound(4);
        }
    }
    if (!refused) return true;
    list_.currentPage().sound(5);
    // 0x140062530: the glow of the cursor begins anew.
    if (ItemSelect::Page* page = list_.pageAt(list_.page)) page->cursor.since = engine_.clock->counter() + static_cast<double>(list_.glowLead);
    return false;
}

// ---- drawing --------------------------------------------------------------------------------------------------------

namespace {

// Kanon.exe 0x140032170: the picture is there and seen, and doesn't wait before it appears.
bool seen(const Image* image) {
    return image && image->stateNow() != -1 && image->visible && (image->alpha.state != Fader<int>::Rising || image->alpha.delay == 0.0f);
}

}  // namespace

// Slot 18, Kanon.exe 0x1401cbb40. The page in the menus' step; in the step above it, while a question is open, the save the
// question is about once more over the question's shade, and the pictures that fly.
void SaveLoad::draw(DrawStep step) {
    if (!shown_) return;
    if (step == DrawStep::Menu) {
        if (frozenShown_) {  // the exe's list of tasks does this in place of slot 18 (0x140119f30)
            frozen_.draw(255);
            return;
        }
        if (seen(loaded_.get())) return;
        // (0x140593b5c: not inside another render's pass.)
        if (!engine_.canvas->drawingRender() && render_.shown()) {
            render_.draw(255);
            return;
        }
        if (early()) return drawEarly();
        if (Image* picture = background_.get()) picture->draw(255);
        if (Image* picture = background2_.get()) picture->draw(255);
        drawHead(pagesX_);
        // While the save is being written its place shows what it had.
        const bool known = !asksToSave_ || !engine_.saveDataMan().startedWithParents();
        drawInfo(list_.choice().value2, known);
        if (footColour_ != 0) {
            const GuideStyle& guide = engine_.style->guide;
            engine_.canvas->fillRectAtTask(0.0f, static_cast<float>(height - guide.bottomMargin - guide.lineHeight), static_cast<float>(width),
                                           static_cast<float>(guide.lineHeight), footColour_, kModeNormal);
        }
        if (mode() != kQuickLoad) leftHints_.draw(255);
        rightHints_.draw(255);
        if (!writing()) drawMemo();
        list_.draw(255);
        if (hasSides_ && slide_.state == SlideScreen::Resting) drawSides();
        if (Image* picture = growing_.get()) picture->draw(255);
        return;
    }
    if (step != DrawStep::Popup) return;
    // CARTAGRA.exe 0x14022e460: also while its second shade is there, which counts from 0 to 140.
    const int extra = rules_.usesExtraShade ? engine_.app().extraShade().value() : 0;
    if (writing()) drawMemo();
    if (!asking() && extra == 0) return;
    if (rows()) {
        drawChosenPicture(list_.item());
        if (Image* growing = growing_.get()) growing->draw(255);
        ImageRef* const loaded = loaded_.get();
        if (!seen(loaded)) return;
        loaded->draw(255);
        scene_.draw(sceneAlpha_);
        return;
    }
    const auto [left, top] = chosenCorner();
    const int number = chosenPlace();
    int shade = engine_.app().menuShade().value();
    if (rules_.shade != 255) shade = shade * 0xff / rules_.shade;
    if (shade == 0 && extra != 0) shade = extra * 0xff / 0x8c;
    Image* const picture = pictures_[static_cast<size_t>(number)].get();
    if (!picture || picture->stateNow() == -1) {
        if (mode() == kSave) {
            // The part of the background that lies there, then the empty place itself.
            const float x = static_cast<float>(left), y = static_cast<float>(top);
            if (Image* back = background_.get()) back->drawStrip(shade, x, y, x, y, engine_.style->thumbnailWidth, engine_.style->thumbnailHeight);
            if (Image* empty = empty_.get(); empty && empty->stateNow() > 4) {
                empty->prepare(shade);
                engine_.canvas->drawRect(empty->params, static_cast<float>(left - rules_.emptyMargin), static_cast<float>(top - rules_.emptyMargin),
                                         empty->width, empty->height, empty->sourceX, empty->sourceY, empty->sourceWidth, empty->sourceHeight);
            }
        }
    } else {
        picture->drawPlain(shade);
    }
    if (stateOf(number) == SaveState::Broken) drawBroken(left, top);
    drawFrame(left, top, 255);
    if (Image* growing = growing_.get()) growing->draw(255);
    ImageRef* const loaded = loaded_.get();
    if (seen(loaded)) loaded->draw(255);
    if (!loaded || loaded->stateNow() == -1 || !seen(loaded)) return;
    scene_.draw(sceneAlpha_);
}

void SaveLoad::drawBroken(int left, int top) {
    Image* const broken = broken_.get();
    if (!broken) return;
    if (rules_.brokenInMiddle) {
        left += (engine_.style->thumbnailWidth - broken->canvasWidth()) / 2;
        top += (engine_.style->thumbnailHeight - broken->canvasHeight()) / 2;
    }
    broken->setPlace(left, top);
    broken->drawRect();
}

// Kanon.exe 0x1401cccb0, CARTAGRA.exe 0x14022c600, LUNARiA.exe 0x1401c9f70, AIR.exe 0x1401d1df0, an item: the save's picture, the mark of a broken one, and under the cursor the frame.
void SaveLoad::drawCell(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int number = item.choice.value2;
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    if (Image* picture = pictures_[static_cast<size_t>(number)].get()) {
        picture->setPlace(left, top);
        picture->drawRect();
    }
    if (Image* saved = savedFrame_.get(); saved && stateOf(number) == SaveState::Valid) {
        saved->setPlace(left - rules_.emptyMargin, top - rules_.emptyMargin);
        saved->drawRect();
    }
    if (stateOf(number) == SaveState::Broken) drawBroken(left, top);
    if (item.index == cursor.item) drawFrame(left, top, list_.glow(cursor));  // 0x14023bef0 with a period of NaN (0x1404a5934): the list's own
}

// Kanon.exe 0x1401ca060, before a page's items: the picture of an empty place under every place without a save, in one batch
// (0x1401cce30 is one of them); or, in the games that have one, a frame under every place that is known.
void SaveLoad::drawEmptyCells(ItemSelect::Page& page) {
    Image* const frame = cellFrame_.get();
    Image* const picture = frame ? frame : empty_.get();
    if (!picture) return;
    picture->prepare();
    engine_.canvas->beginBatch(picture->params, picture->params.texture, page.count);
    for (const ItemSelect::Item& item : page.items) {
        const SaveState state = stateOf(item.choice.value2);
        if (frame ? state == SaveState::Unread : state != SaveState::Missing) continue;
        const uint32_t colour = picture->color[0];
        engine_.canvas->batchRect(picture->params, colour, colour, colour, colour, picture->drawX() + static_cast<float>(static_cast<int>(item.x) - rules_.emptyMargin),
                                  picture->drawY() + static_cast<float>(static_cast<int>(item.y) - rules_.emptyMargin), picture->width, picture->height, picture->sourceX,
                                  picture->sourceY, picture->sourceWidth, picture->sourceHeight);
    }
    engine_.canvas->endBatch(picture->params);
}

// Kanon.exe 0x1401cc400: the scene as the loaded save shows it, without the menus: the steps of the scene, of what lies over
// it and of the message, drawn into a picture of its own.
void SaveLoad::drawSceneInto(RenderPicture& picture) {
    picture.resize(0, 0);  // 0x140287c10
    // (0x1414c9b6a = 1: written here and read nowhere.)
    ImageWorld& world = ImageWorld::of(engine_);
    tasks().prepareDraw();
    picture.sepia() = engine_.script().context().sepia;  // 0x1414d4330, twelve bytes, to +0x1f84
    picture.begin(true);  // 0x140287f10
    world.prepareAgain = true;  // 0x140593b5a
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0xff000000, kModeNormal);
    tasks().draw(DrawStep::Scene);
    tasks().draw(DrawStep::SceneOver);
    world.shiftX = world.shiftY = 0.0f;
    tasks().draw(DrawStep::Message);
    world.zoom = 1.0f;
    picture.end(true);    // 0x1402715f0
    picture.visible = true;
    world.prepareAgain = false;
}

// Kanon.exe 0x1400c6210 for this task and the picture 0x141697560 (nobody else fills that one; 0x14031c8c0 only makes it): the
// page as it is now, which shows from here on instead of the page.
void SaveLoad::freeze() {
    if (!startedWithParents()) return;
    FiberTask* const before = tasks().current();
    tasks().setCurrent(this);
    frozenShown_ = false;
    frozen_.begin(true);
    drawForCapture(DrawStep::Menu);
    ImageWorld::of(engine_).zoom = 1.0f;
    frozen_.end(true);
    frozenShown_ = startedWithParents();
    tasks().setCurrent(before);
}

// ---- saving and loading ---------------------------------------------------------------------------------------------

void SaveLoad::shadeOff(int frames) { engine_.app().menuShade().fall(frames); }

// Kanon.exe 0x1401ca720: writes the save, then its new picture comes from the whole screen down into its place, the message
// that it is saved, and the page goes.
void SaveLoad::saveTo(int number) {
    SaveDataMan& saves = engine_.saveDataMan();
    if (Image* picture = pictures_[static_cast<size_t>(number)].get()) picture->drop();
    saves.holdJobs();
    saves.startSave(number, kSave);
    while (saves.startedWithParents()) Fiber::yield();

    const int id = firstPicture() + number;
    Image* const growing = growing_.get();
    if (!growing) fail("Luca System: the save page has lost its pictures");
    while (!growing->open(id, false)) {  // 0x140107800 with (id, 0, -1)
        Image::askForFiles(engine_, id);
        Fiber::yield();
    }
    lastLoaded = early() ? number : -1;  // LITBUS_WIN32.exe 0x4a69c7
    findNewest();
    engine_.app().buildSettings(false);

    saveTo_ = chosenCorner();
    growing->setPlace(saveTo_[0], saveTo_[1]);
    growing->show(20);  // written out in the exe: the fader rises in 20 frames, the picture is visible
    growing->smooth = 1;
    growing->params.linear = true;
    saveSince_ = engine_.clock->counter();
    engine_.clock->countNextAsOne();

    const Style& style = *engine_.style;
    constexpr double kFrames = 20.0;
    for (bool first = true;; first = false) {
        if (!growing->fades()) break;
        if (!first) Fiber::yield();
        if (kFrames < engine_.clock->counter() - saveSince_) saveSince_ = engine_.clock->counter() - kFrames;
        // 0 at first, 1 at the end. (0x140445700 is the C runtime's sin for doubles; pi is the float's.)
        const float t = std::fabs(static_cast<float>(std::sin((engine_.clock->counter() - saveSince_) * static_cast<double>(3.14159274f) / 40.0)));
        const int x0 = saveTo_[0], y0 = saveTo_[1];
        const int restX = width - x0 - style.thumbnailWidth, endX = style.thumbnailWidth + x0;
        const int restY = height - y0 - style.thumbnailHeight, endY = style.thumbnailHeight + y0;
        growing->setPlace(static_cast<float>(x0) * t, static_cast<float>(y0) * t);
        float high = (static_cast<float>(restY) * (1.0f - t) + static_cast<float>(endY)) - static_cast<float>(y0) * t;
        float wide = (static_cast<float>(restX) * (1.0f - t) + static_cast<float>(endX)) - static_cast<float>(x0) * t;
        scaleToOwn(wide, high);
        growing->width = wide;
        growing->height = high;
    }
    // (With the picture's +0x1282 set the exe drops it here instead; nothing in this page sets that.)
    if (growing->visible) growing->hide();
    wordsOf_ = -1;
    if (Image* picture = pictures_[static_cast<size_t>(number)].get()) picture->open(id, false);  // 0x140107800 with (id, 0, 2)

    Dialog& dialog = engine_.dialog();
    if (rules_.staysAfterSaving) {
        constexpr double kNoticeFrames = 60.0;  // CARTAGRA.exe 0x140518278
        dialog.ask(Dialog::kNotice, text(FixedText::Saved));
        const double since = engine_.clock->counter();
        while (engine_.clock->counter() - since < kNoticeFrames) Fiber::yield();
        dialog.end();
        engine_.images->framesStandStill = false;
        shadeOff(12);
        growing->drop();
        return;
    }
    dialog.ask(Dialog::kButton, text(FixedText::Saved));
    while (dialog.startedWithParents()) Fiber::yield();
    hasSides_ = false;
    engine_.images->framesStandStill = false;
    shadeOff(12);
    slide_.slideOut();
    engine_.systemMenu().hideAtOnce();
    while (slide_.step(true)) Fiber::yield();
    engine_.systemMenu().end();
    growing->drop();
}

// In Kanon.exe 0x1401ca720 and 0x1401cae30: a task with a design size of its own (+0xc68) draws in that.
void SaveLoad::scaleToOwn(float& wide, float& high) const {
    const FiberTask* const current = tasks().current();
    if (!current || current->ownWidth == 0) return;
    wide = (static_cast<float>(engine_.width) * wide) / static_cast<float>(current->ownWidth);
    high = (static_cast<float>(engine_.height) * high) / static_cast<float>(current->ownHeight);
}

bool loadedScriptStands(const SaveLoadRules& rules, const ScriptVm& context) {
    if (context.next != context.position) return true;
    return rules.loadEndsAtWaitingTask && !context.running && context.command() == static_cast<int>(Op::TASK) && context.lastTextNumber >= 0;
}

// Kanon.exe 0x1401cae30: the scenario goes on from the save, and while it does the save's picture grows from its place over
// the whole screen, with the new scene fading in over it.
void SaveLoad::loadFrom(int number) {
    loading_ = true;
    SaveDataMan& saves = engine_.saveDataMan();
    saves.releaseJobs();
    // The save's first state is read into the context for looks ahead, so that its pictures are asked for early.
    engine_.script().lookAtSave(saves.content(number));

    Dialog& dialog = engine_.dialog();
    // 0x1400d5000: files that tasks asked for are still to be read.
    while ((!dialog.list.pages.empty() && dialog.list.currentPage().cursor.waits != 0.0f) || engine_.loader->urgentWaiting()) Fiber::yield();
    Fiber::yield();
    slide_.unlink();
    saves.load(number);
    // Until the waiting sign is off or has yet to begin, the script has put its tasks and the screen back, all tasks are ready
    // and nothing asked for is still to be read; then the script runs until it stops at something other than a
    // command it has to repeat.
    Script& script = engine_.script();
    const Fader<int>& sign = engine_.app().waitingSign();
    while (!(sign.state == Fader<int>::Off || (sign.state == Fader<int>::Rising && sign.delay != 0.0f)) || script.rebuildStep == 1 ||
           script.rebuildStep == 2 || !engine_.screen().startedWithParents() || !tasks().scriptMayGoOn() || engine_.loader->urgentWaiting()) {
        Fiber::yield();
    }
    while (rules_.loadWaitsForScript && script.mainContext.notAtEnd) {
        script.runCommands();
        if (loadedScriptStands(rules_, script.mainContext)) break;
        Fiber::yield();
    }
    lastLoaded = number;
    engine_.app().buildSettings(false);
    // (0x14107e16b: and on until no started task has +0xdcb set. The constructor clears it and nothing sets it.)
    Fiber::yield();
    freeze();

    ImageRef* const loaded = loaded_.get();
    Image* const picture = pictures_[static_cast<size_t>(number)].get();
    if (!loaded || !picture) fail("Luca System: the save page has lost its pictures");
    loaded->refer(*picture);
    loadFrom_ = chosenCorner();
    loaded->setPlace(loadFrom_[0], loadFrom_[1]);
    loaded->show(0);  // written out in the exe
    loaded->layerAlpha = -1;
    loaded->smooth = 1;
    loaded->params.linear = true;
    engine_.images->framesStandStill = false;
    drawSceneInto(scene_);
    engine_.images->framesStandStill = true;
    scene_.setPosition(static_cast<float>(loadFrom_[0]), static_cast<float>(loadFrom_[1]));
    scene_.smooth = 1;
    scene_.params.linear = true;
    sceneAlpha_ = 0;  // the exe: the four corners' colours 0x00ffffff
    dialog.staysAnswered = false;
    while (dialog.startedWithParents()) {
        engine_.clock->countNextAsOne();
        Fiber::yield();
    }

    const Style& style = *engine_.style;
    constexpr double kFrames = 20.0;
    loadSince_ = engine_.clock->counter();
    for (bool first = true;; first = false) {
        if (kFrames <= engine_.clock->counter() - loadSince_) break;
        if (!first) {
            Fiber::yield();
            // (The exe asks again only at the top of the loop: the last frame is drawn with what follows.)
        }
        if (kFrames < engine_.clock->counter() - loadSince_) loadSince_ = engine_.clock->counter() - kFrames;
        const double elapsed = engine_.clock->counter() - loadSince_;
        // 0 at first, 1 at the end.
        const float t = 1.0f - std::fabs(static_cast<float>(std::sin(((kFrames - elapsed) * static_cast<double>(3.14159274f)) / 40.0)));
        const int x0 = loadFrom_[0], y0 = loadFrom_[1];
        const int restX = width - x0 - style.thumbnailWidth, endX = style.thumbnailWidth + x0;
        const int restY = height - y0 - style.thumbnailHeight, endY = style.thumbnailHeight + y0;
        const float left = static_cast<float>(x0) * (1.0f - t), top = static_cast<float>(y0) * (1.0f - t);
        loaded->setPlace(left, top);
        const float high = ((static_cast<float>(restY) * t + static_cast<float>(endY)) - top) + 1.0f;
        const float wide = ((static_cast<float>(restX) * t + static_cast<float>(endX)) - left) + 1.0f;
        float ownWide = wide, ownHigh = high;
        scaleToOwn(ownWide, ownHigh);
        loaded->width = ownWide;
        loaded->height = ownHigh;
        scene_.setPosition(left, top);
        scene_.shownWidth = ownWide;
        scene_.shownHeight = ownHigh;
        const int alpha = static_cast<int>((elapsed * 255.0) / kFrames);  // 0x1404a5618
        sceneAlpha_ = alpha > 255 ? 255 : alpha < 0 ? 0 : alpha;
    }

    scene_.release();  // slot 4 of the picture
    static_cast<Task&>(engine_.messageWin()).rules[static_cast<size_t>(TaskRule::NoSaving)] = false;  // 0x1411183f6
    saves.dropContent(number);
    shadeOff(-1);
    engine_.images->framesStandStill = false;
    frozenShown_ = false;  // +0xbf8 = -1
    frozen_.release();     // (the exe keeps it; it is drawn anew before it shows again)
    // Written out in the exe: down, tap or flick of the first pointer (gestures +0x34, +0x19c, +0xa60, +0xa88) -> used (+0xdd0),
    // which is 0x1402a6970 for pointer 0.
    engine_.input->pointers.use(0);
    engine_.input->keys.use(engine_.input->keys.held);  // 0x141075708 |= 0x141073fd8
    loading_ = false;
    engine_.script().marks.skipKeyHeld = false;  // 0x140593b40
}

// ---- MAIN -----------------------------------------------------------------------------------------------------------

namespace {

constexpr uint64_t kBack = 0x4000800004000;     // Escape, the pad's B, and its button for the menu
constexpr uint64_t kDeleteKeys = 0x20000001000;
constexpr uint64_t kNewestKeys = 0x400008000;
constexpr uint64_t kNewestAlone = 0xfffffffbfff07fff;  // none of these may be down with it
constexpr uint64_t kPageKeys = 1ull << 0x2b;    // a number key, or the key for the quick save's page

// Kanon.exe 0x14014b980: the number key that was pressed, "0" as 0; -1 = none.
int numberKey(const Keys& keys) {
    for (int i = 0; i < 8; ++i) {
        if (keys.isPressed(1ull << (0x34 + i))) return i;
    }
    if (keys.isPressed(2)) return 8;
    return keys.isPressed(4) ? 9 : -1;
}

}  // namespace

void SaveLoad::shadeOn(int frames) {
    // Written out in the exe: it holds 255 and rises to it from 0.
    Fader<int>& shade = engine_.app().menuShade();
    shade.held = rules_.shade;
    shade.rise(frames);
}

void SaveLoad::waitForShade(bool relight) {
    Fader<int>& shade = engine_.app().menuShade();
    for (;;) {
        shade.look(engine_.motion, engine_.motionRules);
        if (!shade.busy()) return;
        if (relight) relightCursors();
        Fiber::yield();
    }
}

void SaveLoad::waitForDialog() {
    while (engine_.dialog().startedWithParents()) Fiber::yield();
}

// The question stays on the screen after its answer (staysAnswered), so this waits for the answer and not for its end.
void SaveLoad::waitForAnswer(bool relight) {
    Dialog& dialog = engine_.dialog();
    while (dialog.answer < 0 || (!dialog.leaving && dialog.startedWithParents())) {
        if (relight) relightCursors();
        Fiber::yield();
    }
}

void SaveLoad::relightCursors() {
    for (const std::unique_ptr<ItemSelect::Page>& page : list_.pages) page->cursor.fresh = true;
}

// The first part of MAIN: twenty places a page, and the quick save alone on the last one.
void SaveLoad::makePages() {
    const Style& style = *engine_.style;
    list_.next.arrangement = rows() ? ItemSelect::kColumns : ItemSelect::kRows;
    list_.next.skipsGaps = 0;  // +0x2c of the layout
    list_.next.columns = rules_.columns;
    list_.next.rows = rules_.rows;
    list_.next.itemWidth = rules_.itemWidth != 0 ? rules_.itemWidth : style.thumbnailWidth;
    list_.next.itemHeight = rules_.itemHeight != 0 ? rules_.itemHeight : style.thumbnailHeight;
    list_.next.stepX = rules_.cellWidth;
    list_.next.stepY = rules_.cellHeight;
    for (int i = 0; i < count_; ++i) {
        ItemSelect::Page* page = list_.pageAt(list_.pageCount() - 1);
        if (!page || (page->layout.arrangement != ItemSelect::kFree && page->count == page->layout.columns * page->layout.rows)) page = &list_.addPage();
        ItemSelect::Item& item = page->add(kUnset, kUnset, nullptr);
        item.choice.value2 = i + 1;
        item.mayDecide = [this](ItemSelect::Item& one) { return mayDecide(one); };
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { rows() ? drawRow(one, cursor) : drawCell(one, cursor); };
    }
    if (rows()) {
        // KOUSAI_TOSHI.exe 0x1403b43e0: under the rows, the picture of the one under the cursor.
        list_.beforeDraw = [this](ItemSelect& list) {
            const ItemSelect::Item* const item = list.currentPage().at(list.currentPage().cursor.item);
            if (item && (mode() == kSave || stateOf(item->choice.value2) == SaveState::Valid)) drawChosenPicture(*item);
        };
    }
    for (const std::unique_ptr<ItemSelect::Page>& page : list_.pages) {
        page->beforeDraw = [this](ItemSelect::Page& one) { drawEmptyCells(one); };
        if (!rules_.ownSounds) continue;
        // CARTAGRA.exe 0x1403785f0, given to the pages at the start of slot 12.
        page->playSound = [this](ItemSelect::Item&, int sound) {
            constexpr int kMoved = 3, kDecided = 4;
            if (sound == kDecided) sound = 11;
            else if (sound == kMoved && stateOf(chosenPlace()) == SaveState::Valid) sound = 13;
            engine_.sound->system().play({.id = sound, .mode = -1});
        };
    }
    const int line = style.guide.lineHeight;
    list_.setMarks(&leftHints_, &rightHints_, ((line - rules_.markHeight) / 2 + height - style.guide.bottomMargin) - line, rules_.markHeight,
                   [this](int current, int count, int x, int y, int w, int h, float at, int markWidth) { drawMarks(current, count, x, y, w, h, at, markWidth); },
                   rules_.markMargin, rules_.markWidest);
    if (mode() == kQuickLoad) {
        list_.flags = 2;
    } else {
        list_.flags = 0;
        addTurnButtons(turnY_);
    }
    list_.wraps = true;
}

void SaveLoad::putCursorOn(const Spot& spot) {
    ItemSelect::Page* const page = list_.pageAt(spot.page);
    if (!page || spot.item < 0 || spot.item >= page->count) return;
    page->cursor.item = spot.item;
    list_.last.item = -1;
}

// What closes the page: the keys, a quick pull downwards (0x1402a68e0, less than 600 ms from the press on), the hint, the right
// mouse button. Kanon.exe 0x1401c829c to 0x1401c8321, CARTAGRA.exe 0x14022ab26, LUNARiA.exe 0x1401c55b0, AIR.exe 0x1401cd486.
bool SaveLoad::closeAsked() {
    const Input& input = *engine_.input;
    return input.keys.isPressed(kBack) || input.pointers.pullsDown() || rightHints_.pressed(kCloseHint) || input.mouse.right.clicked();
}

// Kanon.exe 0x1401c8fda on: the page behind it is told, and this one slides away.
void SaveLoad::close() {
    if (parent() == &engine_.titleMenu()) engine_.titleMenu().retakePicture(true);
    if (parent() == &engine_.systemMenu()) engine_.systemMenu().cursorAfterOptions();
    slide_.slideOut();
    engine_.sound->playSystem(engine_.sound->rules().openSound);
    leave();
}

// Kanon.exe 0x1401c9cb4 on.
void SaveLoad::leave() {
    hasSides_ = false;
    if (!parent() || parent() == &engine_.messageWin()) engine_.saveDataMan().releaseJobs();
    closing_ = true;
    engine_.images->framesStandStill = false;
    while (slide_.step(true)) Fiber::yield();
    threads_.finish();
    engine_.textures->setPngCache(nullptr);
    cache_.close();
}

// Saving, once a place is decided: Kanon.exe 0x1401c7742 on. True: it has saved, and the page is gone.
bool SaveLoad::askToSave() {
    if (memo_) memo_->end();
    while (list_.running || list_.inCallback) Fiber::yield();
    const int number = chosenPlace();
    Dialog& dialog = engine_.dialog();
    if (stateOf(number) == SaveState::Missing) dialog.ask(Dialog::kQuestion, text(FixedText::AskSave));
    if (written(number)) dialog.ask(Dialog::kQuestion, text(FixedText::AskOverwrite));
    if (dialog.startedWithParents()) {
        shadeOn(16);
        asksToSave_ = true;
        waitForDialog();
        if (dialog.answer == 1) {
            saveTo(number);
            if (!rules_.staysAfterSaving) return true;
        } else {
            shadeOff(16);
        }
        waitForShade(false);
        asksToSave_ = false;
        if (memo_) memo_->startWithMode(16);
    }
    list_.start();
    return false;
}

// The save's content can't be read: the message, and the question's shade goes. In Kanon.exe 0x1401c6d10, twice.
void SaveLoad::readFailed(int number) {
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kButton, text(FixedText::ReadError));
    engine_.saveDataMan().dropContent(number);
    waitForDialog();
    shadeOff(16);
    waitForShade(false);
}

// Loading, once a place is decided: Kanon.exe 0x1401c7a1b on. True: it has loaded.
bool SaveLoad::askToLoad() {
    if (memo_) memo_->end();
    while (list_.running || list_.inCallback) Fiber::yield();
    const int number = chosenPlace();
    Dialog& dialog = engine_.dialog();
    SaveDataMan& saves = engine_.saveDataMan();
    Image* const picture = pictures_[static_cast<size_t>(number)].get();
    if (stateOf(number) == SaveState::Broken) {
        asksToLoad_ = true;
        shadeOn(16);
        dialog.ask(Dialog::kButton, text(FixedText::SaveBroken));
        waitForDialog();
        shadeOff(16);
        waitForShade(false);
        asksToLoad_ = false;
    } else if (picture && picture->stateNow() != -1 && stateOf(number) == SaveState::Valid) {
        shadeOn(16);
        asksToLoad_ = true;
        dialog.ask(Dialog::kQuestion, text(FixedText::AskLoad));
        dialog.staysAnswered = true;
        waitForAnswer(true);
        if (dialog.answer == 1) {
            saves.readInfo(number);
            if (saves.readContent(number)) {
                loadFrom(number);
                return true;
            }
            // CARTAGRA.exe 0x1402292f0 lets the question go here. Kanon.exe (0x1401c7a1b on), LUNARiA.exe and AIR.exe forget to and
            // wait for it for ever; a damaged file must not end the game here.
            dialog.staysAnswered = false;
            waitForDialog();
            readFailed(number);
        } else {
            dialog.staysAnswered = false;
            waitForDialog();
            shadeOff(16);
            waitForShade(false);
        }
        asksToLoad_ = false;
    }
    if (memo_) memo_->startWithMode(16);
    list_.start();
    relightCursors();
    return false;
}

// Mode 3, Kanon.exe 0x1401c76a5 and 0x1401c94fb on: only the question whether the quick save is to be loaded. True: loaded.
bool SaveLoad::askQuickLoad() {
    const int number = rules_.quick();
    Dialog& dialog = engine_.dialog();
    SaveDataMan& saves = engine_.saveDataMan();
    dialog.fromBelow = true;
    shadeOn(16);
    // Until its picture is there, unless it is broken.
    while (stateOf(number) != SaveState::Broken) {
        Image* const picture = pictures_[static_cast<size_t>(number)].get();
        if (picture && picture->stateNow() != -1) break;
        Fiber::yield();
    }
    asksToLoad_ = true;
    dialog.ask(Dialog::kQuestion, text(FixedText::AskLoad), -1);
    dialog.cancelAsked = false;
    dialog.staysAnswered = true;
    waitForAnswer(false);
    if (dialog.answer == 1) {
        list_.stop();
        saves.readInfo(number);
        if (stateOf(number) == SaveState::Broken) {
            dialog.fromBelow = true;
            dialog.ask(Dialog::kButton, text(FixedText::SaveBroken), -1);
            dialog.staysAnswered = false;
            waitForAnswer(false);
            shadeOff(16);
        } else if (saves.readContent(number)) {
            loadFrom(number);
            // (The exe then waits for a thread, 0x1412a9150, and closes its handle: the screen's, which here has none.)
            return true;
        } else {
            dialog.staysAnswered = false;  // as above
            readFailed(number);
        }
    } else {
        dialog.staysAnswered = false;
        while (!dialog.list.pages.empty() && dialog.list.currentPage().cursor.waits != 0.0f) Fiber::yield();
        shadeOff(16);
    }
    asksToLoad_ = false;
    slide_.slideOut();
    return false;
}

// Kanon.exe 0x1401c8581 on: the save under the cursor is deleted, after a question.
void SaveLoad::askToDelete(bool byHint) {
    const int number = chosenPlace();
    if (!canBeDeleted(number)) return;
    asksToDelete_ = true;
    if (!byHint) engine_.sound->playSystem(4);
    shadeOn(12);
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kQuestion, text(FixedText::AskDelete));
    waitForDialog();
    if (dialog.answer == 1) {
        if (engine_.saveDataMan().deleteSave(number)) {
            shadeOff(16);
            asksToDelete_ = false;
            engine_.clock->countNextAsOne();
            if (number == rules_.quick()) {
                // Its page goes: the next one slides in first.
                const int page = list_.page;
                list_.turnTo(page + 1, false, false, false);
                while (list_.pagesSlide()) Fiber::yield();
                list_.removePage(page);
                if (engine_.systemMenu().startedWithParents()) engine_.systemMenu().quickSaveGone();
            }
            if (Image* picture = pictures_[static_cast<size_t>(number)].get()) picture->drop();
            findNewest();
            if (lastLoaded == number) lastLoaded = -1;
            return;
        }
        dialog.ask(Dialog::kButton, text(FixedText::DeleteForbidden));
        waitForDialog();
    }
    shadeOff(16);
    waitForShade(true);
    asksToDelete_ = false;
}

// Kanon.exe 0x1401c8565 on: the cursor goes to the newest save.
void SaveLoad::showNewest(bool byHint) {
    if (chosenPlace() == newest_ || newest_ < 0) return;
    if (!byHint) engine_.sound->playSystem(3);
    const Spot spot = spotOf(newest_);
    const int page = list_.page;
    if (spot.page != page) {
        // From the last page to the first one it goes on, not all the way back.
        const int to = page == list_.pageCount() - 1 && spot.page == 0 ? page + 1 : spot.page;
        list_.turnTo(to, false, false, false);
        while (list_.pagesSlide()) {
            relightCursors();
            Fiber::yield();
        }
    }
    putCursorOn(spot);
    if (ItemSelect::Page* shown = list_.pageAt(list_.page)) shown->cursor.since = engine_.clock->counter() + static_cast<double>(list_.glowLead);  // 0x140062530
    engine_.saveDataMan().forgetAsked();
    // (0x140633c98 = 4: the loader forgets its queue 6, the pictures the saves' threads wait for, 0x1400d17b0. Here those threads
    // read the files themselves.)
    askAround(spot.page, true);
    if (mode() == kLoad && lastLoaded > -1 && lastLoaded != newest_) lastLoaded = -1;
    if (ItemSelect::Page* there = list_.pageAt(spot.page)) {
        if (rules_.placesBeforeMouse) there->place(true);
        there->putMouseOnCursor(true);
    }
}

// Slot 12, Kanon.exe 0x1401c6d10 (CARTAGRA.exe 0x1402292f0, the same but for its comments; LUNARiA.exe 0x1401c3fa0, AIR.exe 0x1401cbdf0).
//
// Left out: the page growing out of the system menu's icon (opensFrom) instead of sliding in, for a parent whose +0xdcd is
// 0. Every task's constructor sets that to 1 in all four exes and nothing clears it, so that half of the function, with its
// picture of the page (+0x8bc8, render_) and the zoom at +0x92f0, never runs.
void SaveLoad::main() {
    if (mode() == kQuickSave) {
        // The quick save is being written by SaveDataMan; then the menu it came from goes.
        while (engine_.saveDataMan().startedWithParents()) Fiber::yield();
        SystemMenu& menu = engine_.systemMenu();
        menu.slide().slideOut();
        while (menu.slide().step(true)) Fiber::yield();
        menu.end();
        return;
    }
    if (early()) return mainEarly();
    beforeFibers();
    makePages();
    const Spot spot = spotOf(mode() != kQuickLoad ? lastLoaded : rules_.quick());
    list_.showPage(spot.page);  // CARTAGRA.exe 0x14022982a: at once, as a slide would be forgotten by start()
    putCursorOn(spot);
    list_.start();
    if (parent() == &engine_.messageWin()) {
        slide_.slideInAlone(0);
    } else {
        slide_.slideIn(0);
    }

    Input& input = *engine_.input;
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        // 0x140026950, whole: something of the list is being turned or dragged.
        if (listBusy()) {
            relightCursors();
            if (memo_) memo_->waits = true;
            continue;
        }
        if (slide_.step(true)) {
            if (slide_.state >= 0) {
                if (parent() == &engine_.titleMenu()) engine_.titleMenu().retakePicture(true);
                if (parent() == &engine_.systemMenu()) engine_.systemMenu().cursorAfterOptions();
            }
            engine_.images->framesStandStill = false;
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            engine_.sound->playSystem(engine_.sound->rules().openSound);  // pulled off the screen
            return leave();
        }
        if (rows()) {
            if (!hasSides_) {
                // KOUSAI_TOSHI.exe 0x1403ad46c on, once the page has come.
                sides_.resize(0, 0);
                sides_.begin(true);
                drawForCapture(DrawStep::Menu);
                ImageWorld::of(engine_).zoom = 1.0f;
                sides_.end(true);
                hasSides_ = true;
            }
            // KOUSAI_TOSHI.exe 0x1403ad69b: the wheel turns the pages.
            const int wheel = input.mouse.wheel, last = list_.pageCount() - 1;
            if (last > 0 && wheel > 0 && (list_.wraps || list_.page != last)) list_.turnTo(list_.page + 1, true, false, false);
            if (last > 0 && wheel < 0 && (list_.wraps || list_.page != 0)) list_.turnTo(list_.page - 1, true, false, false);
        }
        if (mode() == kQuickLoad) {
            if (askQuickLoad()) return;
            return leave();
        }
        engine_.images->framesStandStill = true;
        // The exe: every row of hints among the running task's parts that is set up (+0x9ad), 0x14021fe10.
        leftHints_.update(true);
        rightHints_.update(true);
        if (GuideButtons::anyBusy(engine_)) {
            if (memo_) memo_->waits = true;
            continue;
        }
        if (memo_) {
            // While a comment is being written the page takes nothing.
            if (!hasFocus()) continue;
            if (stateOf(chosenPlace()) == SaveState::Broken) memo_->waits = true;
        }

        if (list_.decided != ItemSelect::kNothing) {
            if (mode() == kSave && askToSave()) return;
            if (mode() == kLoad && askToLoad()) return;
        }
        if (closeAsked()) {
            if (memo_) memo_->end();
            return close();
        }

        if (input.keys.isPressed(kPageKeys) && engine_.saveDataMan().quickLoad() == 1) {
            // "1" to "9" and "0" show the pages one to ten, the key alone the quick save's.
            int page = numberKey(input.keys) - 1;
            if (page == -1) {
                page = 9;
            } else if (page == -2) {
                if (pages_ == rules_.pages()) continue;
                page = rules_.pages();
            }
            list_.turnTo(page, true, true, false);
            continue;
        }

        // (0x1416324c8 = 1, and 0x1416324c9 = 1 if it was 0: that somebody asked for the pointers. Nothing in the port reads it.)
        // A long press on a save deletes it (the exe has Pointers::longPress() written out, with 80 units); a press so long also
        // ends a run mode's line in the log (0x1400a1180).
        const bool longPress = input.pointers.longPress(80.0f);
        if (80.0f <= input.pointers[0].stillFor) engine_.script().noteRunModeOver();
        bool deletes = longPress && list_.currentPage().touch.under(input.pointers) >= 0;
        if (!deletes) deletes = input.keys.isPressed(kDeleteKeys);
        bool byHint = false;
        if (!deletes && (leftHints_.pressed(kDeleteHint) || rightHints_.pressed(kDeleteHint))) deletes = byHint = true;
        if (deletes) {
            // (With nothing to delete the exe leaves the box ended until the page asks something else or opens anew.)
            const bool asks = canBeDeleted(chosenPlace());
            if (memo_) memo_->end();
            askToDelete(byHint);
            if (memo_ && asks) memo_->startWithMode(0);
            continue;
        }
        if (mode() == kQuickLoad) continue;
        if ((input.keys.held & kNewestAlone) != 0 || !input.keys.isPressed(kNewestKeys)) {
            if (leftHints_.pressed(kNewestHint) || rightHints_.pressed(kNewestHint)) {
                showNewest(true);
                continue;
            }
            if (!input.mouse.middle.clicked()) continue;
        }
        showNewest(false);
    }
}

}  // namespace nyan::luca
