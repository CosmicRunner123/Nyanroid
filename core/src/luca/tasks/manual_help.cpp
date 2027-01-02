// The help pages of the options (class task::cManualHelp): the task itself. Kanon.exe 0x140027000 to 0x14002c4f0. What its
// lists call back is in manual_help_draw.cpp.
//
// No port: the developers' log lines (Kanon.exe 0x14002bbd0, 0x14002bd40, 0x14002beb0, called by slot 15 after a page's links
// were made), and vector and std::function helpers (0x14002b640 to 0x14002bb50, 0x14002bfc0 to 0x14002c3e0).

#include "nyan/luca/tasks/manual_help.hpp"

#include <algorithm>

#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

constexpr uint64_t kCloseKeys = 0x4000;       // the hint's picture: the pad's B
constexpr uint64_t kBack = 0x4000800004000;   // Escape, the pad's B, and its button for the menu

// Of the system's sounds.
constexpr int kSoundClose = 2, kSoundLink = 4, kSoundBack = 6;

}  // namespace

ManualHelpRules manualHelpRulesFor(LucaGame game) {
    ManualHelpRules rules;
    switch (game) {
        case LucaGame::Harmonia:
        case LucaGame::SnowGlobe: {
            // The arrows are the manual's: HarmoniaFHD.exe 0x1402e78d0, planetarian_SnowGlobe.exe 0x14030d070.
            const ManualRules manual = manualRulesFor(game);
            rules.turnPicture = manual.arrows;
            rules.turnName = manual.arrowName;
            rules.turnX = manual.arrowLeft;
            rules.turnFromRight = manual.arrowRight;
            rules.turnUp = manual.arrowUp;
            rules.turnNormal = manual.arrowPlain;
            rules.turnOver = manual.arrowOver;
            rules.hintLook = manual.hintLook;
            if (game == LucaGame::Harmonia) {
                rules.marksHeight = 0x2b;
                rules.marksGap = 0;
                rules.marksWidest = 0xd6;
                rules.closeWidth = 0x9a;
            }
            break;
        }
        case LucaGame::KousaiToshi:  // 0x140057e40, 0x140351340
        case LucaGame::Cartagra:
            rules.turnPicture = 0;
            rules.marksHeight = 0x2b;
            rules.marksGap = 0;
            rules.marksWidest = 0xd6;
            rules.closeWidth = 0x9a;
            break;
        // guess: as LUNARiA.exe, its neighbour in date; not checked in LOOPERS.exe.
        case LucaGame::Loopers:
        case LucaGame::Lunaria:  // 0x1402fdb00
            // Data: LOOPERS.exe has a slot 14 of its own for this page (0x140021b80, 50 bytes; its manual's has 282): as CARTAGRA.exe's
            // 0x140031b30, 43 bytes, too short for opening a sheet of arrows.
            rules.turnPicture = game == LucaGame::Loopers ? 0 : 0xfa6a;
            rules.turnX = 5;
            rules.turnFromRight = 0x37;
            rules.turnUp = 0x19;
            rules.turnNormal = {{{0, 0, 50, 50}, {50, 0, 50, 50}}};
            rules.turnOver = {{{0, 50, 50, 50}, {50, 50, 50, 50}}};
            rules.marksHeight = 0x2b;
            rules.marksGap = 0;
            rules.marksWidest = 0xd6;
            rules.hintBox = game == LucaGame::Loopers ? 0xff9600e6 : 0xffd7462d;  // guess: the pink of its system menu
            rules.closeWidth = 0x9a;
            break;
        case LucaGame::Air: rules.turnPicture = 0xfa79; break;  // 0x1402ffb20 has Kanon.exe's numbers
        // guess: SummerPocketsRB.exe as Kanon.exe, its neighbour in date; not checked in SummerPocketsRB.exe.
        case LucaGame::SummerPocketsRB: {
            // Data: slot 14 is the same function as its manual's (0x140063710). guess: the places, see manualRulesFor.
            const ManualRules manual = manualRulesFor(game);
            rules.turnPicture = manual.arrows;
            rules.turnX = manual.arrowLeft;
            rules.turnFromRight = manual.arrowRight;
            rules.turnUp = manual.arrowUp;
            rules.turnNormal = manual.arrowPlain;
            rules.turnOver = manual.arrowOver;
            rules.marksHeight = 0x2b;  // guess: LUNARiA.exe's and CARTAGRA.exe's
            rules.marksGap = 0;
            rules.marksWidest = 0xd6;
            break;
        }
        default: break;
    }
    return rules;
}

void ManualHelpPages::find(const std::vector<int>& files, int languages, const Names& nameOf) {
    // The pages: "[deck_][language]HELP<number>", from 1 on. MAIN empties the ids only at its end.
    for (const int id : files) {
        const std::string name = nameOf(id);
        size_t at = 0;
        ManualName::take(name, at, "deck_");
        ManualName::take(name, at, ManualName::prefix(languages, 0));
        size_t language = 0;
        for (int l = 1; l < languages; ++l)
            if (ManualName::take(name, at, ManualName::prefix(languages, l))) language = static_cast<size_t>(l);
        if (ManualName::take(name, at, "ZT_") || !ManualName::take(name, at, "HELP")) continue;
        int number = ManualName::number(name, at);
        if (number == 0) number = 1;
        if (at < name.size()) continue;
        if (number < 0 || number > ManualChapters::kPages) fail("Luca System: the manual has a help page with the number " + std::to_string(number));
        std::vector<int>& list = ids[language];
        // Kanon.exe 0x14002801d adds places while its counter is below what is still missing, which it asks for anew each time: if a
        // number is left out the list stays too short, and the id goes behind its end. No game has such pages; here it is right.
        if (list.size() < static_cast<size_t>(number)) list.resize(static_cast<size_t>(number), 0);
        list[static_cast<size_t>(number) - 1] = id;
    }

    // The links of the first page say where the chapters begin.
    for (size_t l = 0; l < ids.size(); ++l) {
        chapters[l].starts = {};
        chapters[l].counts = {};
        // CARTAGRA.exe 0x140032cc0 leaves such a language out (it has no Japanese pages); the others would read a null pointer.
        if (ids[l].empty()) continue;
        int last = 0;
        for (int id = ids[l][0] + 1;; ++id) {
            const std::string name = nameOf(id);
            int chapter = 0, target = 0;
            if (name.empty() || !ManualName::link(name, languages, static_cast<int>(l), true, chapter, target)) break;
            // One place behind the last chapter is needed for the end.
            if (chapter < 0 || chapter >= ManualChapters::kChapters - 1) fail("Luca System: the manual has a chapter " + std::to_string(chapter));
            last = std::max(last, chapter);
            chapters[l].starts[static_cast<size_t>(chapter)] = target - 1;
        }
        chapters[l].finish(last, static_cast<int>(ids[l].size()));
    }
}

std::vector<ManualHelpPages::Link> ManualHelpPages::links(size_t language, size_t page, int count, int languages, const Names& nameOf) const {
    std::vector<Link> found;
    for (int id = ids[language][page] + 1;; ++id) {
        const std::string name = nameOf(id);
        if (name.empty()) break;
        // Only here the exe doesn't skip the mark that the names of the hand-held PC's archive begin with (which is never
        // opened here).
        size_t at = 0;
        if (ManualName::take(name, at, "deck_")) break;
        int chapter = 0, target = 0;
        if (!ManualName::link(name, languages, static_cast<int>(language), false, chapter, target)) break;
        if (target <= count) found.push_back({id, target});
    }
    return found;
}

// Kanon.exe 0x140026c70, CARTAGRA.exe up to 0x140031ae0, LUNARiA.exe up to 0x140028f60, AIR.exe up to 0x1400277e0. (CARTAGRA.exe
// also sets +0xd48 = 1, the set of actions Steam's pad gets, which the port has none of.)
ManualHelp::ManualHelp(Engine& engine)
    : Task(*engine.tasks),
      engine_(engine),
      rules_(manualHelpRulesFor(engine.game)),
      drawRules_(manualHelpDrawRulesFor(engine.game)),
      leftHints_(engine),
      rightHints_(engine),
      slide_(engine),
      pictures_(engine) {
    rule(TaskRule::NoSkipping) = true;
    rule(TaskRule::KeepsAutoMode) = true;
    setMode(0);
    for (auto& list : lists_) list = std::make_unique<ItemSelect>(engine);
}

ManualHelp::~ManualHelp() = default;  // slot 0, 0x140027000

// Slot 14. Kanon.exe 0x140027040, CARTAGRA.exe 0x140031b30, LUNARiA.exe 0x140028fb0, AIR.exe 0x140027830.
void ManualHelp::onStart() {
    takesInput = true;
    tasks().findActive();
    shown_ = false;
    const int sheet = manualArrowSheet(engine_, rules_.turnPicture, rules_.turnName, width);
    if (sheet == 0) return;
    if (Image* picture = pictures_.open(sheet)) turnPicture_ = pictures_.track(*picture);
    else turnPicture_.reset();
}

// Slot 31: every picture of the manual's archives. Kanon.exe 0x140027160 (0x1400e8870).
void ManualHelp::listFiles(FileList& files) {
    for (const int id : engine_.files->filesOfGroup(FileKind::Images, "manual")) files.add(FileKind::Images, id);
}

// Slot 68. Kanon.exe 0x140027170: the title behind it takes its own picture anew, and the finger that touched the hint drags
// nothing.
void ManualHelp::onLanguageChange() {
    // A game's title is there from the start; one that this build has no class for can't be started.
    Task* title = engine_.findTask("task::TitleMenu");
    if (title && title->startedWithParents()) engine_.titleMenu().retakePicture(false);
    Pointer& first = engine_.input->pointers[0];
    if (first.down || first.tap) first.usedDrag = true;
}

// Slot 26. Kanon.exe 0x14002a4e0, CARTAGRA.exe 0x140035060, LUNARiA.exe 0x14002c590, AIR.exe 0x14002aeb0. (They also unset the
// place the save page grows from, 0x140521838, which nobody reads: SaveLoad::opensFrom.)
void ManualHelp::resetFields() {
    for (size_t l = 0; l < kLanguages; ++l) {
        linksMade_[l].clear();
        linkCounts_[l].clear();
        links_[l].clear();
    }
}

ItemSelect& ManualHelp::listNow() { return *lists_[static_cast<size_t>(engine_.language)]; }

ManualHelpPages::Names ManualHelp::names() const {
    return [this](int id) { return engine_.files->name(FileKind::Images, id); };
}

int ManualHelp::pageComing(ItemSelect& list) {
    if (!list.pagesSlide()) return list.page;
    if (list.slideX.elapsed == 0.0f && list.slideNeighbour.elapsed == 0.0f) return list.page;
    return list.target != kUnset ? list.target : list.page;
}

bool ManualHelp::listBusy(const ItemSelect& list) {
    if (!list.running && !list.inCallback) return false;
    return list.target != kUnset || list.dragging != 0 || list.edgeY != 0 || list.edgeX != 0 || list.marks.pressed > -1;
}

void ManualHelp::setCursor(ItemSelect::Page& page, int item) {
    if (item < 0 || item >= page.count) return;
    page.cursor.item = item;
    page.list.last.item = -1;
}

// Slot 15. Kanon.exe 0x14002a160, CARTAGRA.exe 0x140034d00, LUNARiA.exe 0x14002c1f0, AIR.exe 0x14002aac0: the links of the
// pages that are seen, and which hints can be used. (What follows on new links in the exe is only for its log.)
void ManualHelp::afterFibers() {
    for (size_t l = 0; l < kLanguages; ++l) makeLinks(static_cast<int>(l), pageComing(*lists_[l]));

    const auto now = static_cast<size_t>(engine_.language);
    leftHints_.setState(kBackHint, stepCounts_[now] != 0 ? GuideButtons::kUsable : GuideButtons::kGrey);
    const auto page = static_cast<size_t>(lists_[now]->page);
    const bool links = page < linkCounts_[now].size() && !lists_[now]->pages.empty() && linkCounts_[now][page] != 0;
    leftHints_.setState(kLinkHint, links ? GuideButtons::kUsable : GuideButtons::kGrey);
}

// Kanon.exe 0x14002a820, CARTAGRA.exe 0x1400352f0, LUNARiA.exe 0x14002c8d0, AIR.exe 0x14002b140. The pictures of a page's
// links follow its own in the archive. They are drawn where they stand in the page's picture, and react there.
bool ManualHelp::makeLinks(int language, int page) {
    const auto l = static_cast<size_t>(language), p = static_cast<size_t>(page);
    ItemSelect& list = *lists_[l];
    ItemSelect::Page* on = list.pageAt(page);
    if (!on || p >= linksMade_[l].size() || p >= pagePictureIds_[l].size() || linksMade_[l][p]) return false;
    linkCounts_[l][p] = 0;
    for (const auto& [id, target] : found_.links(l, p, pageCounts_[l], languageCount(engine_.game), names())) {
        // Slot 31 had it loaded, so that nothing waits here (this is no fiber).
        Image* picture = on->pictures->open(id);
        if (!picture) fail("Luca System: the picture " + std::to_string(id) + " of a help page's link is missing");
        ItemSelect::Item& item = on->add(0, 0, picture);
        const auto whole = [](float value) { return static_cast<float>(static_cast<int>(value)); };
        const Image& shown = *item.normal;
        item.x = item.touchX = whole(shown.left());
        item.y = item.touchY = whole(shown.top());
        item.width = item.touchW = whole(shown.width);
        item.height = item.touchH = whole(shown.height);
        item.circle = {};
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawItem(one, cursor); };
        const int number = linkCounts_[l][p];
        if (number >= kLinks) fail("Luca System: a help page has more links than the exe has room for");
        links_[l][p][static_cast<size_t>(number)] = target - 1;
        ++linkCounts_[l][p];
    }
    linksMade_[l][p] = true;
    if (p < places_.size()) setCursor(*on, places_[p].item);
    return true;
}

// Slot 18. Kanon.exe 0x14002a740, CARTAGRA.exe 0x140035210, LUNARiA.exe 0x14002c7f0, AIR.exe 0x14002b060. (Before all this the
// exe would show a picture of the whole page, +0x3c08, which nothing makes.)
void ManualHelp::draw(DrawStep step) {
    if (!shown_ || step != DrawStep::Menu) return;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0xff000000, kModeNormal);
    listNow().draw(0xff);
    leftHints_.draw(0xff);
    rightHints_.draw(0xff);
}

// ---- MAIN: Kanon.exe 0x1400271d0, CARTAGRA.exe 0x140031bd0, LUNARiA.exe 0x140029140, AIR.exe 0x1400279c0 ----------------

void ManualHelp::setUpHints() {
    rightHints_.setUp(GuideButtons::kRight, true);
    const int w = rules_.closeWidth;
    const bool snow = rules_.hintLook == ManualRules::HintLook::SnowGlobe;
    rightHints_.add(kCloseHint, kCloseKeys, engine_.dialog().fixedText(FixedText::HintClose), 0, -1,
                    snow ? std::array<int, kMostLanguages>{0, width == 0x500 ? 0x73 : 0xa8} : std::array<int, kMostLanguages>{w, w, w});
    leftHints_.setUp(GuideButtons::kLeft, true);
    // LUNARiA.exe 0x1402fd5a0. (It and CARTAGRA.exe 0x140362a20 also have widths for the hints 1 and 2, which are not there.)
    if (rules_.hintBox != 0) {
        rightHints_.setColours(rules_.hintBox, rules_.hintBox);
        // The grey box is the one setColours() just made.
        const uint32_t grey = 0x50000000 | (rules_.hintBox & 0xffffff);
        rightHints_.setTextColours({0xffffffff, 0xffffffff, 0}, {grey, grey}, {0x50ffffff, 0x50ffffff, 0});
        leftHints_.copyColours(rightHints_);
    }
    const std::array<uint32_t, 3> white{0xffffffff, 0xffffffff, 0}, faint{0x50ffffff, 0x50ffffff, 0};
    if (rules_.hintLook == ManualRules::HintLook::Harmonia) {
        rightHints_.setColours(0xffa05050, 0xffa05050);
        rightHints_.setTextColours(white, {0, 0}, faint);
        leftHints_.copyColours(rightHints_);
    }
    if (snow) {
        rightHints_.setColours(0xffffd269, 0xffaa7300);
        rightHints_.setTextColours(white, faint);
        leftHints_.copyColours(rightHints_);
    }
}

void ManualHelp::findPages() {
    found_.find(engine_.files->filesOfGroup(FileKind::Images, "manual"), languageCount(engine_.game), names());
    for (size_t l = 0; l < kLanguages; ++l) pageCounts_[l] = static_cast<int>(pagePictureIds_[l].size());
}

void ManualHelp::makeLists() {
    const int most = *std::max_element(pageCounts_.begin(), pageCounts_.end());
    pagePictures_.clear();
    for (int i = 0; i < most; ++i) pagePictures_.push_back(pictures_.track(pictures_.add()));

    const GuideStyle& guide = engine_.style->guide;
    for (size_t l = 0; l < kLanguages; ++l) {
        ItemSelect& list = *lists_[l];
        for (int i = 0; i < pageCounts_[l]; ++i) {
            ItemSelect::Page& page = list.addPage();
            page.nextItem = [this](ItemSelect::Page& on, int item, ItemSelect::Direction way) { return nextItem(on, item, way); };
            page.beforeDraw = [this](ItemSelect::Page& on) { drawPagePicture(on); };
            linksMade_[l].push_back(false);
            linkCounts_[l].push_back(0);
            links_[l].push_back({});
        }
        list.wraps = false;
        list.waitAfter = 0;
        list.waitAfterTouch = 0x14;
        const int y = (guide.lineHeight - rules_.marksHeight) / 2 - guide.bottomMargin - guide.lineHeight + height;
        list.setMarks(
            &leftHints_, &rightHints_, y, rules_.marksHeight,
            [this](int current, int count, int x, int top, int boxWidth, int boxHeight, float at, int markWidth) {
                drawMarks(current, count, x, top, boxWidth, boxHeight, at, markWidth);
            },
            rules_.marksGap, rules_.marksWidest);
        if (rules_.turnPicture != 0 || rules_.turnName != 0) addTurnButtons(list);
        list.afterDraw = [this](ItemSelect& one) { afterList(one); };
    }
}

// Kanon.exe 0x140300c00, LUNARiA.exe 0x1402fdb00, AIR.exe 0x1402ffb20.
void ManualHelp::addTurnButtons(ItemSelect& list) {
    const Image* const picture = turnPicture_.get();
    std::vector<ItemSelect::ItemSource> buttons(2);
    for (size_t i = 0; i < 2; ++i) {
        ItemSelect::ItemSource& button = buttons[i];
        button.used = true;
        button.x = i == 0 ? rules_.turnX : width - rules_.turnFromRight;
        button.y = height / 2 - rules_.turnUp;
        button.normal = button.over = picture;
        button.normalCut = rules_.turnNormal[i];
        button.overCut = rules_.turnOver[i];
        button.value = button.value2 = kUnset;
    }
    list.setTurnButtons(buttons);
    // Kanon.exe 0x140300fc0: lit while the pointer is on it.
    for (ItemSelect::Item& button : list.turnButtons) {
        if (rules_.turnName != 0) {
            button.draw = [this](ItemSelect::Item& item, ItemSelect::Cursor&) { drawFaintTurnButton(engine_, item); };
            continue;
        }
        button.draw = [](ItemSelect::Item& item, ItemSelect::Cursor&) {
            if (item.normal && item.over) (item.touched ? item.over : item.normal)->draw(0xff);
        };
    }
}

// From the options: the page that belongs to theirs, which is the task's mode.
void ManualHelp::startLists() {
    const Task* const options = engine_.findTask("task::Options");
    for (auto& list : lists_) {
        if (options && options->startedWithParents()) list->showPage(mode());
        list->start();
    }
}

// The lists of the other languages go where the one that is seen is going: to the page of the same chapter that is as far on in
// it, with the cursor on the same item.
void ManualHelp::followLanguages() {
    for (size_t l = 0; l < kLanguages; ++l) {
        const auto now = static_cast<size_t>(engine_.language);
        if (l == now) continue;
        ItemSelect& list = *lists_[l];
        list.begins = true;
        const int page = chapters_[now].same(pageComing(*lists_[now]), chapters_[l]);
        if (page >= 0) list.showPage(page);
        // (For a list without pages the exe has an empty page that all share.)
        const ItemSelect::Page* const from = lists_[now]->pageAt(lists_[now]->page);
        ItemSelect::Page* const to = list.pageAt(list.page);
        if (!from || !to) continue;
        if (from->cursor.item == -1) {
            to->cursor.item = -1;
            list.last.item = -1;
        } else {
            setCursor(*to, from->cursor.item);
        }
    }
}

// The item under the cursor was chosen, or the key to the right pressed on a page with links.
bool ManualHelp::linkAsked() {
    const auto now = static_cast<size_t>(engine_.language);
    const auto page = static_cast<size_t>(lists_[now]->page);
    if (page >= linkCounts_[now].size() || linkCounts_[now][page] <= 0) return false;
    return lists_[now]->decided != ItemSelect::kNothing || engine_.input->keys.rightRepeated() || leftHints_.pressed(kLinkHint);
}

// Kanon.exe 0x14002970d on.
void ManualHelp::followLink() {
    if (listNow().decided != ItemSelect::kNothing)
        while (listNow().running || listNow().inCallback) Fiber::yield();
    if (engine_.input->keys.rightRepeated()) engine_.sound->playSystem(kSoundLink);

    for (size_t l = 0; l < kLanguages; ++l) {
        if (stepCounts_[l] != kSteps - 1) continue;
        std::move(steps_[l].begin() + 1, steps_[l].end(), steps_[l].begin());  // the oldest goes
        --stepCounts_[l];
    }
    for (size_t l = 0; l < kLanguages; ++l) {
        ItemSelect& list = *lists_[l];
        const ItemSelect::Page* const page = list.pageAt(list.page);
        if (!page || page->items.empty()) continue;
        const int item = page->cursor.item >= 0 && page->cursor.item < page->count ? page->cursor.item : -1;
        steps_[l][static_cast<size_t>(stepCounts_[l])] = {list.page, item};
        stepEnds_[l] = ++stepCounts_[l];

        // With the cursor on no item the exe reads the number in front of the page's links: the last place of the page before,
        // which is 0 unless that has 32 links. For the first page that is whatever stands before the memory; here 0, too.
        const auto on = static_cast<size_t>(list.page);
        const int target = item >= 0 ? links_[l][on][static_cast<size_t>(item)] : on > 0 ? links_[l][on - 1][kLinks - 1] : 0;
        if (l == static_cast<size_t>(engine_.language)) list.turnTo(target, false, true, false);
        const ItemSelect::Page* const there = list.pageAt(target);
        // The exe would read past its pages.
        if (!there) fail("Luca System: a link of a help page leads to page " + std::to_string(target + 1) + ", which is not there");
        steps_[l][static_cast<size_t>(stepCounts_[l])] = {target, there->cursor.item};
    }
    engine_.input->pointers.use();
    listNow().start();
}

bool ManualHelp::backAsked() { return engine_.input->keys.leftRepeated() || leftHints_.pressed(kBackHint); }

// Kanon.exe 0x140029ae2 on: to the page the last link was on, or, if the player has turned the pages since, to the one it led to.
void ManualHelp::goBack() {
    if (engine_.input->keys.leftRepeated()) engine_.sound->playSystem(kSoundBack);
    for (size_t l = 0; l < kLanguages; ++l) {
        if (stepCounts_[l] <= 0) continue;
        ItemSelect& list = *lists_[l];
        Step step = steps_[l][static_cast<size_t>(stepCounts_[l])];
        if (step.page == list.page) step = steps_[l][static_cast<size_t>(--stepCounts_[l])];
        if (step.page < 0) continue;
        if (ItemSelect::Page* page = list.pageAt(step.page)) setCursor(*page, step.item);
        if (l == static_cast<size_t>(engine_.language)) list.turnTo(step.page, false, true, false);
    }
    engine_.input->pointers.use();
}

bool ManualHelp::closeAsked() {
    const Input& input = *engine_.input;
    return input.keys.isPressed(kBack) || input.pointers.flicksDown() || rightHints_.pressed(kCloseHint) || input.mouse.right.clicked();
}

// Kanon.exe 0x140029eb9 on.
void ManualHelp::leave() {
    listNow().saveWhere(places_);
    while (slide_.step(true)) Fiber::yield();
    for (auto& ids : pagePictureIds_) ids.clear();
}

void ManualHelp::main() {
    setUpHints();
    findPages();
    makeLists();
    startLists();
    shown_ = true;
    slide_.slideIn(0);

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        followLanguages();
        if (listNow().pagesSlide()) continue;
        if (slide_.step(true)) {
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            engine_.sound->playSystem(kSoundClose);  // pulled off the screen
            return leave();
        }
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (linkAsked()) {
            followLink();
            continue;
        }
        if (backAsked() && stepCounts_[static_cast<size_t>(engine_.language)] != 0) {
            goBack();
            continue;
        }
        if (hasFocus() && !listBusy(listNow()) && engine_.languageIndicator().nextLanguage()) continue;
        if (closeAsked()) break;
    }
    engine_.sound->playSystem(kSoundClose);
    slide_.slideOut();
    leave();
}

}  // namespace nyan::luca
