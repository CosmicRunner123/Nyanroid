#include "nyan/luca/tasks/chapter_select_newer.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/language_list.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kBackHint = 0;
constexpr uint64_t kBackKeys = 0x4000;     // the hint's picture
constexpr int kCloseSound = 2;

// The list still turns to another page: planetarian_SnowGlobe.exe 0x140028d60, KOUSAI_TOSHI.exe 0x14004f8f0.
bool turning(ItemSelect& list) { return (list.running || list.inCallback) && list.pagesSlide(); }

// planetarian_SnowGlobe.exe 0x1403099a0, KOUSAI_TOSHI.exe 0x14034d790.
void toFirstItem(ItemSelect& list) {
    ItemSelect::Page* const page = list.pageAt(list.page);
    if (!page || page->count <= 0) return;
    page->cursor.item = 0;
    list.last.item = -1;
}

// ---- planetarian_SnowGlobe.exe

struct PlanetChapter {
    uint64_t script;
    std::array<uint64_t, kMostLanguages> title;
};
// 0x14001efe0
constexpr PlanetChapter kPlanet[] = {
    {0x1404a6010, {0x1404a6000, 0x1404a6048, 0x1404a6038, 0x1404a6064, 0x1404a605c}},
    {0x1404a6090, {0x1404a6070, 0x1404a60c8, 0x1404a60b0, 0x1404a60e8, 0x1404a60d8}},
    {0x1404a6118, {0x1404a60f8, 0x1404a6158, 0x1404a6138, 0x1404a61a0, 0x1404a6180}},
    {0x1404a61d8, {0x1404a61c0, 0x1404a6218, 0x1404a61f8, 0x1404a6240, 0x1404a6230}},
    {0x1404a6268, {0x1404a6250, 0x1404a62a0, 0x1404a6288, 0x1404a62c8, 0x1404a62b8}},
    {0x1404a62f8, {0x1404a62d8, 0x1404a6340, 0x1404a6318, 0x1404a6380, 0x1404a6360}},
    {0x1404a63b8, {0x1404a63a0, 0x1404a63f0, 0x1404a63d8, 0x1404a6428, 0x1404a6428}},
    {0x1404a6408, {0x1404a6448, 0x1404a6438, 0x1404a6468, 0x1404a6458, 0x1404a6458}},
    {0x1404a6498, {0x1404a6480, 0x1404a64d8, 0x1404a64c8, 0x1404a64f8, 0x1404a64e8}}};
constexpr std::array<uint64_t, kMostLanguages> kPlanetQuestion = {0x1404a6508, 0x1404a6588, 0x1404a6548, 0x1404a65c8, 0x1404a65a8};
constexpr uint64_t kPlanetMainStory = 0x1404a6538;    // how the names of the main story's scripts begin
constexpr uint64_t kPlanetWhiteStart = 0x1404a65e8;   // the script that begins out of white
constexpr uint64_t kPlanetBack = 0x4000800004000;
constexpr int kRowHeight = 66, kRowTop = 0x59;
constexpr uint32_t kRowGlow = 0xc39128;

// ---- KOUSAI_TOSHI.exe

struct KousaiScene {
    uint64_t script;                 // +0x00
    std::array<uint64_t, 3> title;   // +0x20
    int x, y;                        // +0x08
    int page, chapter;               // +0x18, +0x19
    bool white;                      // +0x1c is 65000: the way there is white
};
// 0x14001ef10
constexpr KousaiScene kScenes[] = {
    {0x140507f50, {0x140507f70, 0x140507f60, 0x140507f90}, 255, 567, 0, 0, false},
    {0x140507f80, {0x140507fb0, 0x140507fa0, 0x140507fd0}, 255, 662, 0, 0, true},
    {0x140507fc0, {0x140507ff0, 0x140507fe0, 0x140508010}, 255, 757, 0, 0, false},
    {0x140508000, {0x140508030, 0x140508020, 0x140508050}, 255, 852, 0, 0, false},
    {0x140508040, {0x140508070, 0x140508060, 0x140508090}, 750, 567, 0, 1, false},
    {0x140508080, {0x1405080b0, 0x1405080a0, 0x1405080d0}, 750, 662, 0, 1, false},
    {0x1405080c0, {0x1405080f0, 0x1405080e0, 0x140508110}, 750, 757, 0, 1, false},
    {0x140508100, {0x140508130, 0x140508120, 0x140508150}, 750, 852, 0, 1, false},
    {0x140508140, {0x140508178, 0x140508160, 0x140508198}, 1245, 567, 0, 2, false},
    {0x140508188, {0x1405081c0, 0x1405081a8, 0x1405081e0}, 1245, 662, 0, 2, false},
    {0x1405081d0, {0x140508208, 0x1405081f0, 0x140508228}, 1245, 757, 0, 2, false},
    {0x140508218, {0x140508248, 0x140508238, 0x140508268}, 255, 567, 1, 3, false},
    {0x140508258, {0x140508288, 0x140508278, 0x1405082a8}, 255, 662, 1, 3, false},
    {0x140508298, {0x1405082c8, 0x1405082b8, 0x1405082e8}, 255, 757, 1, 3, false},
    {0x1405082d8, {0x140508308, 0x1405082f8, 0x140508328}, 255, 852, 1, 3, false},
    {0x140508318, {0x140508350, 0x140508338, 0x140508370}, 750, 567, 1, 4, false},
    {0x140508360, {0x140508398, 0x140508380, 0x1405083b8}, 750, 662, 1, 4, false},
    {0x1405083a8, {0x1405083e0, 0x1405083c8, 0x140508400}, 750, 757, 1, 4, false},
    {0x1405083f0, {0x140508428, 0x140508410, 0x140508448}, 750, 852, 1, 4, false},
    {0x140508438, {0x140508468, 0x140508458, 0x140508488}, 1245, 567, 1, 5, false},
    {0x140508478, {0x1405084a8, 0x140508498, 0x1405084c8}, 1245, 662, 1, 5, false},
    {0x1405084b8, {0x1405084e8, 0x1405084d8, 0x140508508}, 1245, 757, 1, 5, false},
    {0x1405084f8, {0x140508528, 0x140508518, 0x140508548}, 1245, 852, 1, 5, false},
    {0x140508538, {0x140508570, 0x140508558, 0x140508590}, 255, 567, 2, 6, false},
    {0x140508580, {0x1405085b8, 0x1405085a0, 0x1405085d8}, 255, 662, 2, 6, false},
    {0x1405085c8, {0x140508600, 0x1405085e8, 0x140508620}, 255, 757, 2, 6, false},
    {0x140508610, {0x140508648, 0x140508630, 0x140508668}, 255, 852, 2, 6, false},
    {0x140508658, {0x140508690, 0x140508678, 0x1405086b0}, 750, 567, 2, 7, false},
    {0x1405086a0, {0x1405086d8, 0x1405086c0, 0x1405086f8}, 750, 662, 2, 7, false},
    {0x1405086e8, {0x140508720, 0x140508708, 0x140508740}, 750, 757, 2, 7, false},
    {0x140508730, {0x140508768, 0x140508750, 0x140508788}, 750, 852, 2, 7, false},
    {0x140508778, {0x1405087b0, 0x140508798, 0x1405087d0}, 1245, 567, 2, 8, false},
    {0x1405087c0, {0x1405087f8, 0x1405087e0, 0x140508838}, 1245, 662, 2, 8, true},
};
constexpr std::array<uint64_t, 3> kKousaiQuestion = {0x140508808, 0x140508868, 0x140508848};
constexpr uint64_t kKousaiNewGame = 0x140508888;
constexpr int kPageX = 0xff, kPageY = 0x237;  // of every page: the first scene of the first one

// Where the sheet has a chapter's two buttons, dark and light, and its name (0x1404d0560: 0 to 17, and 20 to 28).
constexpr ItemCut kButtons[] = {{1, 343, 420, 80}, {2263, 1, 420, 80}, {423, 165, 420, 80}, {1, 84, 420, 80}, {1797, 1, 420, 80}, {1, 166, 420, 80},
                                {845, 165, 420, 80}, {472, 1, 420, 80}, {1, 2, 420, 80}, {529, 83, 420, 80}, {503, 247, 420, 80}, {939, 1, 420, 80},
                                {1374, 1, 420, 80}, {50, 248, 420, 80}, {951, 247, 420, 80}, {951, 83, 420, 80}, {951, 329, 420, 80}, {529, 330, 420, 80}};
struct NameCut {
    int u, v, y;  // y: in a sheet of screens one below the other, 1080 high each
};
constexpr NameCut kNames[] = {{1373, 83, 21734}, {1, 425, 22814}, {1373, 1109, 23894}, {1, 1451, 24974}, {1373, 767, 26054},
                              {1373, 425, 27134}, {1373, 1451, 28214}, {1, 767, 29294}, {1, 1109, 30374}};
constexpr int kNameX = 275, kNameWidth = 1370, kNameHeight = 340;

}  // namespace

// ---- planetarian_SnowGlobe.exe ------------------------------------------------------------------------------------------

ChapterSelectPlanet::ChapterSelectPlanet(Engine& engine) : ChapterSelect(engine), wide_(engine) {}

bool ChapterSelectPlanet::wideNow() const { return engine_.language == Language::English || static_cast<int>(engine_.language) == 2; }

void ChapterSelectPlanet::readChapters() {
    if (!chapters_.empty()) return;
    const ExeImage* const exe = engine_.exe.get();
    if (!exe || !identifyExe(*exe).knownBuild) fail("Luca System: the chapters can't be read from this build of the exe");
    for (const PlanetChapter& one : kPlanet) {
        Chapter chapter;
        chapter.script = exe->string(exe->here(one.script));
        for (size_t l = 0; l < one.title.size(); ++l) {
            chapter.question[l] = exe->string(exe->here(one.title[l]));
            chapter.title[l] = utf8ToUtf16(chapter.question[l]);
        }
        chapters_.push_back(std::move(chapter));
    }
}

void ChapterSelectPlanet::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    for (const int picture : {64034, 64036, 64048}) files.add(FileKind::Images, picture);
}

void ChapterSelectPlanet::onStart() {
    shown_ = false;
    takesInput = true;
    tasks().findActive();
}

// 0x1403076f0: not while a row has been chosen in either list.
void ChapterSelectPlanet::beforeFibers() {
    const bool chosen = list_.decided != ItemSelect::kNothing || wide_.decided != ItemSelect::kNothing;
    if (hasFocus() && slide_.state == SlideScreen::Resting && !turning(currentList()) && !chosen) engine_.languageIndicator().nextLanguage();
}

bool ChapterSelectPlanet::inMainStory() const {
    const std::string begins = engine_.exe->string(engine_.exe->here(kPlanetMainStory));
    return engine_.scriptMachine().scripts().nameOf(engine_.script().context().scriptNumber()).starts_with(begins);
}

// 0x140307600: the page that is kept goes by the scenario. (Page 1, for anything but the main story, doesn't exist: nothing is kept then.)
void ChapterSelectPlanet::frameStartSecond() {
    if (!engine_.script().startedWithParents() || !engine_.exe || !identifyExe(*engine_.exe).knownBuild) return;
    keptNarrow_.page = keptWide_.page = inMainStory() ? 0 : 1;
}

void ChapterSelectPlanet::onBackToTitle() {
    toFirstItem(list_);
    toFirstItem(wide_);
}

void ChapterSelectPlanet::addRows(ItemSelect& list, int itemWidth, int x) {
    // How many are open: up to the last one that the player has reached.
    int open = 1;
    for (int i = 2; i <= 10; ++i) {
        if (engine_.script().variable(11999 + i) != 0) open = i;
    }
    open = std::min(open, static_cast<int>(std::size(kPlanet)));

    list.clearPages();
    list.next = {};
    list.next.arrangement = ItemSelect::kColumns;
    list.next.columns = 1;
    list.next.rows = static_cast<int>(std::size(kPlanet));
    list.next.itemWidth = list.next.stepX = itemWidth;
    list.next.itemHeight = list.next.stepY = kRowHeight;
    list.next.x = x;
    list.next.y = kRowTop;
    ItemSelect::Page& page = list.addPage();
    page.beforeDraw = [this](ItemSelect::Page& one) {  // 0x140309b50: the plate slides with the page
        Image* const plate = rowsPlate_.get();
        if (!plate) return;
        plate->setPlace(one.x - one.layout.x, one.y - one.layout.y);
        plate->drawRect();
    };
    for (int i = 0; i < open; ++i) {
        ItemSelect::Item& item = page.add(kUnset, kUnset, nullptr);
        ItemSelect::Caption& caption = item.caption;
        caption.clear();
        caption.text = chapters_[static_cast<size_t>(i)].title;
        caption.size.fill(30);
        caption.spacing.fill(0);
        caption.lineSpacing.fill(0);
        caption.spaceWidth.fill(0);
        caption.colour = 0xff000000;
        caption.style = 0;
        caption.backColour = 0xff000000;
        caption.alignX = -1;
        caption.alignY = 0;
        item.draw = [this, &list](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawRow(list, one, cursor); };
    }
}

void ChapterSelectPlanet::drawRow(ItemSelect& list, ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const bool on = item.index == cursor.item;
    const uint32_t glow = on ? static_cast<uint32_t>(std::min(list.glow(cursor), 255)) << 24 | kRowGlow : 0;
    item.caption.colour = on ? LanguageList::over(0xff000000, glow) : 0xff000000;
    item.caption.style = 0;
    item.caption.backColour = 0xff000000;
    list.drawItemText(item);
    if (!on) return;
    const int size = item.caption.size[static_cast<size_t>(engine_.language)];
    const int below = static_cast<int>(item.y) + 2 + (static_cast<int>(item.height) - (kRowHeight - size) / 2);
    engine_.canvas->fillRectAtTask(item.x, static_cast<float>(below), item.width, 2.0f, LanguageList::over(0xffa0a0a0, glow), 1);
}

// In 0x1403077a0, for each list: where its cursor begins.
void ChapterSelectPlanet::openList(ItemSelect& list, ItemSelect::Where& kept) {
    const bool inScenario = engine_.script().startedWithParents();
    if (inScenario) {
        list.showPage(inMainStory() ? 0 : 1);
        list.flags = ItemSelect::kNoTurning;
    } else {
        list.goTo(kept);
        list.flags = 0;
    }
    list.start();
    if (!inScenario) return;
    const int at = engine_.script().context().scriptNumber() - numberOf(chapters_.front().script);
    ItemSelect::Page* const page = list.pageAt(list.page);
    if (!page || at < 0 || at >= page->count) return;
    page->cursor.item = at;
    list.last.item = -1;
}

// In the page's loop: the list that isn't seen shows the same page with the cursor on the same row. (The exe also scrolls it there; all nine
// rows are always seen.)
void ChapterSelectPlanet::followCurrent() {
    ItemSelect &now = currentList(), &other = wideNow() ? list_ : wide_;
    other.showPage(now.page);
    const ItemSelect::Page* const from = now.pageAt(now.page);
    ItemSelect::Page* const to = other.pageAt(other.page);
    if (!from || !to || from->cursor.item == to->cursor.item) return;
    if (from->cursor.item < 0 || from->cursor.item >= to->count) return;
    to->cursor.item = from->cursor.item;
    other.last.item = -1;
}

int ChapterSelectPlanet::currentChapter() {
    const int at = engine_.script().context().scriptNumber() - numberOf(chapters_.front().script);
    return at + (engine_.clearSave().startedWithParents() ? 1 : 0);
}

LanguageStrings ChapterSelectPlanet::questionFor(int chapter) {
    LanguageStrings question;
    for (size_t i = 0; i < question.size(); ++i) {
        question[i] = filledIn(engine_.exe->string(engine_.exe->here(kPlanetQuestion[i])), 0, chapters_[static_cast<size_t>(chapter)].question[i]);
    }
    return question;
}

// In 0x1403077a0: as LUNARiA.exe, but one chapter less is jumped over, and the start may be out of white.
void ChapterSelectPlanet::startNewGame(int chapter) {
    Script& script = engine_.script();
    // (The names are compared without regard to ASCII case, as they are looked up.)
    const bool white = numberOf(engine_.exe->string(engine_.exe->here(kPlanetWhiteStart))) == numberOf(newGameScript());
    ChapterSelect::startNewGame(chapter);
    script.startColour = white ? 65000 : 65001;
    if (chapter != 0) script.jumpsLeft = chapter;
}

void ChapterSelectPlanet::leavePage(bool slides) {
    if (slides) slide_.slideOut();
    engine_.sound->system().play({.id = kCloseSound, .mode = -1});
    while (slide_.step(true)) Fiber::yield();
    keptNarrow_ = list_.where();
    keptWide_ = wide_.where();
    list_.stop();
    wide_.stop();
}

void ChapterSelectPlanet::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_) return;
    pictures_.draw();
    engine_.canvas->clipRect(0x25, 0x57, 0x4a7, 0x256);
    currentList().draw(255);
    engine_.canvas->clipRect(0, 0, 0, 0);
    // (The exe has a second list of pictures here and one more picture, neither of which ever gets anything.)
    right_.draw(255);
}

void ChapterSelectPlanet::main() {
    if (!stage) fail("Luca System: a page without a stage");
    readChapters();
    left_.setUp(GuideButtons::kLeft);
    right_.setUp(GuideButtons::kRight);
    right_.setColours(0xffffd269, 0xffaa7300);
    right_.setTextColours({0xffffffff, 0xffffffff, 0}, std::array<uint32_t, 3>{0x50ffffff, 0x50ffffff, 0});
    right_.add(kBackHint, kBackKeys, engine_.dialog().fixedText(FixedText::HintClose), 0, -1);
    engine_.clock->countNextAsOne();

    if (Image* background = pictures_.open(64034)) background->show(0);
    if (Image* title = pictures_.open(64048)) {
        title->setPart(0.0f, 0.0f, 0.0f, 2.0f, 554, 82);
        title->show(0);
    }
    Image* const plate = pictures_.open(64036);
    rowsPlate_ = plate ? pictures_.track(*plate) : PicturePointer<Image>();
    // (The exe opens 64037 too; nothing that was read draws it.)
    addRows(list_, 448, (width - 0x40e) / 2);
    addRows(wide_, 1064, (width - 1064) / 2 + 13);
    openList(list_, keptNarrow_);
    openList(wide_, keptWide_);
    slide_.slideIn(60);
    shown_ = true;

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        ItemSelect& list = currentList();
        if (!hasFocus() || turning(list)) continue;
        if (slide_.step(true)) {
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            return leavePage(false);  // pulled off the screen
        }
        followCurrent();
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        const Input& input = *engine_.input;
        if (input.keys.isPressed(kPlanetBack) || right_.pressed(kBackHint) || input.mouse.right.clicked()) return leavePage(true);
        if (list.decided == ItemSelect::kNothing) continue;
        if (const int chapter = list.cursorItem(); chapter >= 0 && goTo(chapter)) return;
        list_.start();
        wide_.start();
    }
}

// ---- KOUSAI_TOSHI.exe -----------------------------------------------------------------------------------------------------

ChapterSelectKousai::ChapterSelectKousai(Engine& engine) : ChapterSelect(engine) {}

void ChapterSelectKousai::readChapters() {
    if (!chapters_.empty()) return;
    const ExeImage* const exe = engine_.exe.get();
    if (!exe || !identifyExe(*exe).knownBuild) fail("Luca System: the chapters can't be read from this build of the exe");
    for (const KousaiScene& one : kScenes) {
        Chapter chapter;
        chapter.script = exe->string(exe->here(one.script));
        for (size_t l = 0; l < one.title.size(); ++l) {
            chapter.question[l] = exe->string(exe->here(one.title[l]));
            chapter.title[l] = utf8ToUtf16(chapter.question[l]);
        }
        chapters_.push_back(std::move(chapter));
    }
    chapters_.emplace_back().script = exe->string(exe->here(kKousaiNewGame));
}

void ChapterSelectKousai::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    for (const int picture : {63578, 63575, 63576, 63694}) files.add(FileKind::Images, picture);
}

void ChapterSelectKousai::onStart() {
    shown_ = false;
    takesInput = true;
    tasks().findActive();
}

void ChapterSelectKousai::beforeFibers() {
    if (hasFocus() && slide_.state == SlideScreen::Resting && !turning(list_)) engine_.languageIndicator().nextLanguage();
}

void ChapterSelectKousai::onBackToTitle() { toFirstItem(list_); }

void ChapterSelectKousai::openSheets() {
    left_.setUp(GuideButtons::kLeft);
    right_.setUp(GuideButtons::kRight);
    right_.setTextColours({0xff000000, 0xff000000, 0}, std::array<uint32_t, 3>{0x50000000, 0x50000000, 0});
    right_.add(kBackHint, kBackKeys, engine_.dialog().fixedText(FixedText::HintClose), 0, -1);
    engine_.clock->countNextAsOne();

    Image* const sheet = pictures_.open(63578);
    sheet_ = sheet ? pictures_.track(*sheet) : PicturePointer<Image>();
    if (Image* background = pictures_.open(63575)) background->show(0);
    Image* const column = pictures_.open(63576);
    column_ = column ? pictures_.track(*column) : PicturePointer<Image>();
    if (column) column->show(0);
    common_.openMarks(pictures_);
    for (size_t i = 0; i < names_.size(); ++i) {
        names_[i] = PicturePointer<ImageRef>();
        if (!sheet) continue;
        ImageRef& name = pictures_.add(*sheet);
        name.setSource(static_cast<float>(kNames[i].u), static_cast<float>(kNames[i].v), static_cast<float>(kNameWidth), static_cast<float>(kNameHeight));
        name.setPlace(kNameX, kNames[i].y % 1080 + 3);
        names_[i] = pictures_.track(name);
    }
}

void ChapterSelectKousai::addScenes() {
    // All up to the last one that the player has reached. (With the developers' switch 0x1405c297c: all there are.)
    int open = 0;
    for (int i = 0; i < static_cast<int>(std::size(kScenes)); ++i) {
        if (engine_.script().variable(12004 + i) != 0) open = i + 1;
    }
    const int pages = open >= 24 ? 3 : open >= 12 ? 2 : 1;

    list_.clearPages();
    list_.next = {};
    list_.next.arrangement = ItemSelect::kColumns;
    list_.next.skipsGaps = 1;
    list_.next.columns = 3;
    list_.next.rows = 4;
    list_.next.itemWidth = 420;
    list_.next.itemHeight = 80;
    list_.next.stepX = 495;
    list_.next.stepY = 95;
    for (int i = 0; i < pages; ++i) {
        ItemSelect::Page& page = list_.addPage();
        page.layout.x = kPageX;
        page.layout.y = kPageY;
        page.place(false);
    }
    const Image* const sheet = sheet_.get();
    for (int i = 0; i < open; ++i) {
        const KousaiScene& scene = kScenes[i];
        ItemSelect::Page* const page = list_.pageAt(scene.page);
        if (!page) continue;
        if (!page->pictures) page->pictures = std::make_unique<ImageList>(engine_);
        const ItemCut dark = kButtons[scene.chapter * 2], light = kButtons[scene.chapter * 2 + 1];
        ItemSelect::Item& item = page->add(scene.x - kPageX, scene.y - kPageY, sheet, dark, sheet, dark, sheet, light);
        item.sound = item.soundAfter = 0;
        item.choice.value = i;
        item.alpha.put(255);
        item.greyAlpha.put(0x50);
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawScene(one, cursor); };
    }

    const GuideStyle& guide = engine_.style->guide;
    list_.setMarks(&left_, &right_, (guide.lineHeight - 0x31) / 2 + height - guide.bottomMargin - guide.lineHeight - 0x28, 0x31,
                   [this](int current, int count, int x, int y, int w, int h, float at, int markWidth) {
                       common_.drawPlatedMarks(current, count, x, y, w, h, at, markWidth);
                   },
                   0x12, 0xea);
    list_.wraps = true;
    addArrows();
}

// The part that reacts is larger by 10 and 16 on every side.
void ChapterSelectKousai::addArrows() {
    Image* const sheet = sheet_.get();
    std::vector<ItemSelect::ItemSource> arrows(2);
    for (ItemSelect::ItemSource& arrow : arrows) {
        arrow.used = true;
        arrow.y = 0x1fa;
        arrow.normal = sheet;
        arrow.value = arrow.value2 = kUnset;
    }
    arrows[0].x = 0x26;
    arrows[0].normalCut = {0x8ab, 0x17, 0x28, 0x36};
    arrows[1].x = 0x732;
    arrows[1].normalCut = {1, 0xf8, 0x28, 0x36};
    list_.setTurnButtons(arrows);
    for (ItemSelect::Item& arrow : list_.turnButtons) {
        arrow.draw = [](ItemSelect::Item& one, ItemSelect::Cursor&) {  // 0x14034ddd0
            if (one.normal) one.normal->drawRect();
        };
        arrow.circle = {};
        arrow.touchX = -10.0f;
        arrow.touchY = -16.0f;
        arrow.touchW = static_cast<float>(static_cast<int>(arrow.width) + 20);
        arrow.touchH = static_cast<float>(static_cast<int>(arrow.height) + 32);
    }
}

void ChapterSelectKousai::drawScene(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    if (item.normal) {
        item.normal->color.fill(0xffffffff);
        item.normal->drawRect();
    }
    if (item.index == cursor.item && item.pressed) {
        const int alpha = std::clamp(127 + list_.glow(cursor) * 128 / 255, 0, 255);
        item.pressed->color.fill(static_cast<uint32_t>(alpha) << 24 | 0xffffff);
        item.pressed->drawRect();
        if (Image* column = column_.get()) column->setPlace(static_cast<int>(item.x) - 0xff, 0);
    }
    const KousaiScene& scene = kScenes[item.choice.value];
    const bool english = engine_.language == Language::English;
    ItemSelect::Caption caption;
    caption.clear();
    caption.text = chapters_[static_cast<size_t>(item.choice.value)].title;
    caption.size.fill(english ? 42 : 46);
    caption.colour = 0xff000000;
    caption.style = 0;
    caption.backColour = 0xff000000;
    caption.alignX = -1;
    caption.alignY = 0;
    caption.right = english ? 12 : 0;
    caption.shiftX = scene.x == 255 ? 83 : scene.x == 750 ? 84 : 85;  // (+0x10 of the record, which goes by the column)
    caption.shiftY = 1;
    list_.drawCaption(item, caption);
}

void ChapterSelectKousai::showChapter(int chapter) {
    for (int i = 0; i < kChapters; ++i) {
        ImageRef* const name = names_[static_cast<size_t>(i)].get();
        if (!name) continue;
        if (i == chapter) name->show(0);
        else if (name->visible) name->hide();
    }
}

// The cursor begins where the scenario is.
void ChapterSelectKousai::showCurrentScene() {
    const int scene = currentChapter();
    if (scene < 0 || scene >= static_cast<int>(std::size(kScenes))) return;
    const int number = kScenes[scene].page;
    std::vector<ItemSelect::Where> places;
    list_.saveWhere(places);
    if (number < static_cast<int>(places.size())) {
        places[static_cast<size_t>(number)].item = static_cast<int>(std::count_if(kScenes, kScenes + scene, [&](const KousaiScene& one) { return one.page == number; }));
    }
    list_.turnTo(number);
    list_.restoreWhere(places);
    showChapter(kScenes[scene].chapter);
}

// The scripts stand one behind the other; one in front of them counts as the last scene.
int ChapterSelectKousai::currentChapter() {
    const int first = numberOf(chapters_.front().script), now = engine_.script().context().scriptNumber();
    return (now >= first ? now : numberOf(chapters_[std::size(kScenes) - 1].script)) - first;
}

LanguageStrings ChapterSelectKousai::questionFor(int chapter) {
    LanguageStrings question;
    for (size_t i = 0; i < kKousaiQuestion.size(); ++i) {
        question[i] = filledIn(engine_.exe->string(engine_.exe->here(kKousaiQuestion[i])), kScenes[chapter].chapter + 1,
                               chapters_[static_cast<size_t>(chapter)].question[i]);
    }
    return question;
}

// 0x14034c9bd on: always to black, and for some scenes from there to white.
void ChapterSelectKousai::fadeOut(int chapter) {
    engine_.sound->music().stop(60);
    raise(stage->black());
    const bool white = kScenes[chapter].white;
    if (white) {
        raise(stage->white());
        stage->black().fall(-1, engine_.motionRules);
    }
    capturedStep.reset();
    stage->clearPicture(white ? 65000 : 65001);
}

void ChapterSelectKousai::leavePage(bool slides) {
    if (slides) slide_.slideOut();
    engine_.sound->system().play({.id = kCloseSound, .mode = -1});
    while (slide_.step(true)) Fiber::yield();
    list_.stop();
}

void ChapterSelectKousai::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_) return;
    pictures_.draw();
    list_.draw(255);
    right_.draw(255);
}

void ChapterSelectKousai::main() {
    if (!stage) fail("Luca System: a page without a stage");
    readChapters();
    openSheets();
    addScenes();
    list_.start();
    if (engine_.script().startedWithParents()) showCurrentScene();
    else if (list_.cursorItem() >= 0) showChapter(kScenes[list_.item().choice.value].chapter);
    slide_.slideIn(60);
    shown_ = true;

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            return leavePage(false);  // pulled off the screen
        }
        showChapter(list_.cursorItem() >= 0 ? kScenes[list_.item().choice.value].chapter : -1);
        if (const int wheel = engine_.input->mouse.wheel; wheel != 0) list_.turnByNumber(wheel > 0 ? 1 : -1, true);
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        const Input& input = *engine_.input;
        if (input.keys.isPressed(kBackKeys) || right_.pressed(kBackHint) || input.mouse.right.clicked()) return leavePage(true);
        if (list_.decided == ItemSelect::kNothing) continue;
        if (goTo(list_.item().choice.value)) return;
        list_.start();
    }
}

}  // namespace nyan::luca
