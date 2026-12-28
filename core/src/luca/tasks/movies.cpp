#include "nyan/luca/tasks/movies.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

// Addresses without a name are CARTAGRA.exe's: no other game has films here. Kanon.exe's way to draw an item, 0x14007fd90, is
// other (the picture first, a light in its own colour over it), but there is no item it could draw: not ported.
// Kanon.exe's range has containers and destructors besides: 0x14007d850, 0x14007d980, 0x14007d9f0, 0x14007dab0, 0x14007dd40,
// 0x14007e0d0, 0x14007e1f0, 0x14007e440, 0x1400812c0, 0x1400813c0, 0x1400816b0, 0x1400817e0; 0x1400814e0 draws in VolumeSetting.

namespace {

constexpr int kStills = 60026, kFrame = 60025;  // pictures, 0xea7a and 0xea79
constexpr int kPageNumber = 2;                  // of the extras: the row of its title
constexpr int kStillWidth = 558, kStillHeight = 318;
constexpr int kListWidth = 1240, kListTop = 405;
constexpr std::array<int, 3> kStillRow{4, 3, 0};  // of the first films in kStills; row 0: not seen yet
constexpr int kFrameEdge = 24;                  // the cursor stands out so far

constexpr int kWhite = 65000, kBlack = 65001;
constexpr int kCloseHint = 0;
constexpr uint64_t kCloseHintKeys = 0x4000;
constexpr uint64_t kCloseKeys = 0x4000000004000;  // X and the pad's B, not Escape
constexpr int kCloseSound = 2;                    // of SYSSE.PAK
constexpr int kSlideStrip = 60;
constexpr int kFadeFrames = 60;

int colour(int32_t picture) { return picture == kWhite ? kWhite : kBlack; }

}  // namespace

// 0x140017030.
std::vector<GalleryFilm> galleryFilms(const ExeImage& exe) {
    const LucaExe which = identifyExe(exe);
    if (which.game != LucaGame::Cartagra) return {};
    if (!which.knownBuild) fail("Luca System: the films' names can't be read from this build of the exe");
    std::vector<GalleryFilm> films(2);
    films[0] = {12054, exe.string(0x1404f6498), 0.85f, kBlack, kBlack, false, 0};
    films[1] = {12030, exe.string(0x1404f64b0), 0.85f, kBlack, kBlack, false, 30};
    return films;
}

Movies::Movies(Engine& engine)
    : ExtraBase(engine),
      engine_(engine),
      look_(engine),
      list_(engine),
      front_(engine),
      captions_(engine),
      films_(engine.exe ? galleryFilms(*engine.exe) : std::vector<GalleryFilm>{}) {
    // +0xdbc: Kanon.exe 0x14007e1f0 (at 0x14007e3e5), LUNARiA.exe and AIR.exe the same; not CARTAGRA.exe 0x1400d48f0.
    rule(TaskRule::NoLanguageChange) = engine.game != LucaGame::Cartagra;
}

// 0x1400d4c90. The others have the base's own.
void Movies::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    if (engine_.game != LucaGame::Cartagra) return;
    files.add(FileKind::Images, kStills);
    files.add(FileKind::Images, kFrame);
}

// Kanon.exe 0x14007e570 looks for the plain file alone, 0x1400d4cc0 also for the English and the Chinese one. (With an empty
// list that makes no difference in the other games.) A film can also be a task of its own.
void Movies::onStart() {
    takesInput = true;
    tasks().findActive();
    left_ = (width - kListWidth) / 2;
    for (GalleryFilm& film : films_) {
        film.there = false;
        for (const char* const version : {"", "_en", "_zc"}) {
            const std::string name = film.name + version;
            if (engine_.script().commands().filmTask(name) == nullptr && !engine_.files->movieFileThere(name)) continue;
            film.there = true;
            break;
        }
    }
    shown_ = true;
}

void Movies::resetFields() { shown_ = false; }

int Movies::total(int /*group*/) { return static_cast<int>(films_.size()); }

int Movies::unseen(int /*group*/) {
    int count = 0;
    for (size_t i = 0; i < films_.size(); ++i) count += seen(static_cast<int>(i)) ? 0 : 1;
    return count;
}

// (With App's debug switch 0x1405c1de0 every film counts as seen.)
bool Movies::seen(int film) {
    if (film < 0 || film >= static_cast<int>(films_.size())) return false;
    const GalleryFilm& one = films_[static_cast<size_t>(film)];
    return stage->variable(one.variable) != 0 && one.there;
}

// Something of the list is in the player's hand, or it turns a page.
bool Movies::listBusy() const {
    if (!list_.running && !list_.inCallback) return false;
    return list_.target != kUnset || list_.dragging != 0 || list_.edgeX != 0 || list_.edgeY != 0 || list_.marks.pressed > -1;
}

// Kanon.exe 0x14007e650 doesn't look at the list.
void Movies::beforeFibers() {
    if (!hasFocus() || scenePlaying() || playing_ || slide_.state != SlideScreen::Resting) return;
    if (engine_.game != LucaGame::Kanon && listBusy()) return;
    engine_.languageIndicator().nextLanguage();
}

// 0x1400d5500: the finger that has changed the language goes on moving nothing. (LUNARiA.exe 0x140078ef0, AIR.exe 0x140079ed0; Kanon.exe has the empty one.)
void Movies::onLanguageChange() {
    if (engine_.game == LucaGame::Kanon) return;
    Pointers& pointers = engine_.input->pointers;
    if (listBusy() && (pointers[0].down || pointers[0].tap)) pointers[0].usedDrag = true;
}

// The first part of 0x1400d5540.
void Movies::openPictures() {
    look_.open(front_, kPageNumber);
    openSeenPictures(captions_, front_);
    if (engine_.game == LucaGame::Cartagra) {
        const auto opened = [&](int id) {
            Image* const made = front_.open(id);
            return made ? front_.track(*made) : PicturePointer<Image>();
        };
        const auto part = [&](const PicturePointer<Image>& sheet, float v, float w, float h) {
            if (!sheet) return PicturePointer<ImageRef>();
            ImageRef& made = front_.add(*sheet);
            made.setSource(0.0f, v, w, h);
            return front_.track(made);
        };
        stills_ = opened(kStills);
        frame_ = opened(kFrame);
        closed_ = part(stills_, 0.0f, kStillWidth, kStillHeight);
        open_ = part(stills_, 0.0f, kStillWidth, kStillHeight);
        if (frame_) {
            const int w = static_cast<int>(frame_->width), half = static_cast<int>(frame_->height) / 2;
            cursor_ = part(frame_, 0.0f, static_cast<float>(w), static_cast<float>(half));
            cursorLight_ = part(frame_, static_cast<float>(half), static_cast<float>(w), static_cast<float>(half));
        }
    }
    // (Behind the developers' switch 0x1405c1de8 there is a hint 1 at the left for VolumeSetting.)
    look_.hints[ExtraLook::kRight].add(kCloseHint, kCloseHintKeys, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
}

void Movies::addFilms() {
    list_.reset();
    ItemSelect::Layout& next = list_.next;
    next.arrangement = ItemSelect::kRows;
    next.skipsGaps = 0;
    next.columns = 2;
    next.rows = 1;
    next.itemWidth = kStillWidth;
    next.itemHeight = kStillHeight;
    next.stepX = 682;
    next.stepY = 276;
    next.x = left_;
    next.y = kListTop;
    for (size_t i = 0; i < films_.size(); ++i) {
        ItemSelect::Page* page = list_.pageAt(list_.pageCount() - 1);
        if (page == nullptr || (page->layout.arrangement != ItemSelect::kFree && page->count == page->layout.rows * page->layout.columns)) {
            page = &list_.addPage();
        }
        const int row = i < kStillRow.size() ? kStillRow[i] : 0;
        ItemSelect::Item& item = page->add(kUnset, kUnset, stills_.get(), {0, static_cast<int16_t>(row * kStillHeight), kStillWidth, kStillHeight});
        item.choice.value = static_cast<int>(i);
        item.onFrame = [this](ItemSelect::Item& one) { one.usable = seen(one.choice.value); };  // 0x1400d8f20
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawItem(one, cursor); };
    }
}

// 0x1400d6f40.
void Movies::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y);
    const bool open = !item.hidden && item.usable;
    if (ImageRef* const ground = (open ? open_ : closed_).get()) {
        ground->setPlace(x, y);
        ground->drawRect();
    }
    if (open && item.normal) item.normal->draw(255);
    if (cursor.item != item.index) return;
    if (ImageRef* const frame = cursor_.get()) {
        frame->setPlace(x - kFrameEdge, y - kFrameEdge);
        frame->drawRect();
    }
    ImageRef* const light = cursorLight_.get();
    if (light) light->setPlace(x - kFrameEdge, y - kFrameEdge);
    int alpha = list_.glow(cursor);
    if (!open) {
        // 0x1400b4b90: how faint the item, its page and the page's strength make it.
        int own = (item.usable ? item.alpha : item.greyAlpha).now(engine_);
        if (item.page) own = item.page->strength.now(engine_) * (own * item.page->drawnAlpha / 255) / 255;
        alpha = alpha * own / 255;
    }
    if (light) light->drawPlain(alpha);
}

// Kanon.exe 0x14007ff60, 0x1400d7180.
void Movies::draw(DrawStep step) {
    if (step != DrawStep::Scene || !shown_) return;
    front_.draw();
    drawSeen(0, 0, -1);
    list_.draw(255);
    look_.hints[ExtraLook::kLeft].draw(255);
    look_.hints[ExtraLook::kRight].draw(255);
}

// While the page moves over the title, the mouse may light up another entry there.
void Movies::retakeTitleIfMouse() {
    TitleMenu& title = engine_.titleMenu();
    if (engine_.input->device == Device::Mouse && slide_.state >= SlideScreen::Resting && parent() == &title) title.retakePicture(true);
}

bool Movies::closeAsked() {
    const Input& input = *engine_.input;
    const uint64_t keys = engine_.game != LucaGame::Cartagra ? kCloseHintKeys : kCloseKeys;
    if (input.keys.isPressed(keys)) return true;
    if (input.pointers.flicksDown()) return true;
    if (look_.hints[ExtraLook::kRight].pressed(kCloseHint)) return true;
    return input.mouse.right.clicked();
}

// 0x1400d6717 to 0x1400d68d0: the film itself. Comes back when it is over.
void Movies::playFilm(const GalleryFilm& film) {
    bool stopped = false;
    if (FilmTask* const own = engine_.script().commands().filmTask(film.name)) {
        own->playFilm(film.name, kBlack);
        const auto* const task = dynamic_cast<const FiberTask*>(own);
        while (task && task->startedWithParents()) Fiber::yield();
        stopped = own->filmStopped();
    } else {
        Movie& movie = engine_.movie();
        movie.play(film.name, film.volume);
        stopped = movie.stopped();
        while (movie.startedWithParents()) {
            Fiber::yield();
            stopped = movie.stopped();
        }
    }
    engine_.screen().showPicture(colour(film.after), 8);
    if (stopped) return;
    for (int i = film.wait - 1; i > 0; --i) Fiber::yield();
}

// 0x1400d6440 to 0x1400d6b30.
void Movies::playChosen() {
    while (list_.running || list_.inCallback) Fiber::yield();
    playing_ = true;
    const int number = list_.choice().value;
    if (number < 0 || number >= static_cast<int>(films_.size())) fail("Luca System: a film that isn't in the list");
    const GalleryFilm film = films_[static_cast<size_t>(number)];
    engine_.sound->music().stop(kFadeFrames);

    Fader<int>& black = engine_.app().blackUnderMenus();
    Fader<int>& white = engine_.app().whiteUnderMenus();
    Fader<int>& before = film.before == kWhite ? white : black;
    rise(before, kFadeFrames);
    while (busy(before)) Fiber::yield();
    shown_ = false;
    if (before.state != Fader<int>::Off && (before.state != Fader<int>::Rising || before.delay == 0.0f)) before.switchOff();
    TitleMenu& title = engine_.titleMenu();
    title.shown = false;
    title.capturedStep.reset();
    Screen& screen = engine_.screen();
    screen.showPicture(colour(film.before), 0);
    // The name of a language that was just chosen goes first (0x1417c4640).
    while (engine_.languageIndicator().startedWithParents()) Fiber::yield();

    playFilm(film);
    while (screen.opening()) Fiber::yield();

    title.keepPicture();
    shown_ = true;
    fall(film.after == kWhite ? white : black, kFadeFrames);
    while (busy(black)) Fiber::yield();  // (The exe waits for the black one in both cases.)
    title.playMusic();
    if (engine_.input->device == Device::Mouse) {
        // The cursor is where the mouse is, not where it was.
        if (ItemSelect::Page* const page = list_.pageAt(list_.page)) {
            page->cursor.item = -1;
            page->list.last.item = -1;
            if (page->options) page->options->selected = -1;
        }
    }
    list_.start();
    playing_ = false;
}

void Movies::main() {
    if (!stage) fail("Luca System: a page without a stage");
    openPictures();
    engine_.clock->countNextAsOne();
    slide_.slideIn(kSlideStrip);
    if (films_.empty()) {
        // Only by a script's TASK in another game than CARTAGRA.exe's. Not the exes' way: there an empty page stays until it
        // is closed; here it closes at once.
        return;
    }
    addFilms();
    look_.setMarks(list_);
    look_.addTurnButtons(list_, left_, 564);
    list_.wraps = true;
    list_.hoverOnly = 1;
    engine_.clock->countNextAsOne();
    list_.enter();
    slide_.slideIn(kSlideStrip);
    list_.start();

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            retakeTitleIfMouse();
            if (slide_.state == SlideScreen::SlidingOut || slide_.state == SlideScreen::SlidingBack) break;  // pulled off the screen
            continue;
        }
        // (0x1405b1d20 +0x16c8: the developers' console is open.)
        if (!hasFocus() || scenePlaying() || listBusy()) continue;
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided != ItemSelect::kNothing) {
            playChosen();
            continue;
        }
        if (closeAsked()) {
            retakeTitleIfMouse();
            slide_.slideOut();
            break;
        }
    }
    engine_.sound->playSystem(kCloseSound);
    list_.stop();
    while (slide_.step(true)) Fiber::yield();
}

}  // namespace nyan::luca
