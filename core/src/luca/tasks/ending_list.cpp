#include "nyan/luca/tasks/ending_list.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

// All addresses are CARTAGRA.exe's.

namespace {

constexpr int kBars = 60029, kFrame = 60027;  // pictures, 0xea7d and 0xea7b
constexpr int kPageNumber = 3;                // of the extras: the row of its title
constexpr int kBarWidth = 732, kBarHeight = 82;
constexpr int kFrameWidth = 764, kFrameHeight = 116;
constexpr int kFrameX = -16, kFrameY = -17;   // the cursor stands out so far
constexpr int kListWidth = 1482, kListTop = 226;

constexpr int kCloseHint = 1;
constexpr uint64_t kCloseHintKeys = 0x4000;
constexpr uint64_t kCloseKeys = 0x4000000004000;  // X and the pad's B, not Escape
constexpr int kCloseSound = 2;                    // of SYSSE.PAK
constexpr int kSlideStrip = 60;
constexpr int kSceneFade = 60;
// A script finds the number of the ending, from 1, in it.
constexpr EngineVar kEndingPlayed{30021};  // 0x7545

constexpr int kFirstVariable = 12032;  // 0x2f00
constexpr uint64_t kNone = 0x1404ef51c, kEndLabel = 0x1404f5d3c, kSharedTitle = 0x1404f6050;
constexpr uint64_t kUnknown = 0x1404f17bc;  // the title of an ending that hasn't been reached

struct Source {
    uint64_t script, label;
    std::array<uint64_t, kMostLanguages> title;
};
// Where 0x1400160e0 has the texts from.
constexpr std::array<Source, 18> kSources{{
    {0x1404f5cf8, kNone, {0x1404f5d08, 0x1404f5d18, 0x1404f5d24}},
    {0x1404f5d30, kEndLabel, {0x1404f5d48, 0x1404f5d58, 0x1404f5d68}},
    {0x1404f5d78, kNone, {0x1404f5d88, 0x1404f5d90, 0x1404f5d88}},
    {0x1404f5da0, kEndLabel, {0x1404f5db0, 0x1404f5dc0, 0x1404f5dd0}},
    {0x1404f5de0, kNone, {0x1404f5df0, 0x1404f5e00, 0x1404f5e10}},
    {0x1404f5e20, kNone, {0x1404f5e30, 0x1404f5e40, 0x1404f5e50}},
    {0x1404f5e60, kNone, {0x1404f5e70, 0x1404f5e78, 0x1404f5e84}},
    {0x1404f5e90, kNone, {0x1404f5ea0, 0x1404f5eb0, 0x1404f5ec0}},
    {0x1404f5ed0, kEndLabel, {0x1404f5ee0, 0x1404f5ef0, 0x1404f5f08}},
    {0x1404f5f18, kEndLabel, {0x1404f5f28, 0x1404f5f38, 0x1404f5f48}},
    {0x1404f5f58, kEndLabel, {0x1404f5f68, 0x1404f5f78, 0x1404f5f84}},
    {0x1404f5f90, kNone, {0x1404f5fa0, 0x1404f5fc0, 0x1404f5fd0}},
    {0x1404f5fe0, kNone, {0x1404f5fe8, 0x1404f5ff0, 0x1404f5ff8}},
    {0x1404f6000, 0x1404f6008, {0x1404f6010, 0x1404f6020, 0x1404f602c}},
    {0x1404f6000, kEndLabel, {0x1404f6038, kSharedTitle, kSharedTitle}},
    {0x1404f6060, kNone, {0x1404f6070, 0x1404f6080, 0x1404f6088}},
    {0x1404f6090, kNone, {0x1404f60a0, 0x1404f60b0, 0x1404f60c8}},
    {0x1404f60d8, kNone, {0x1404f60e8, 0x1404f60f8, 0x1404f6110}},
}};

}  // namespace

// 0x1400160e0.
std::vector<Ending> endings(const ExeImage& exe) {
    const LucaExe which = identifyExe(exe);
    if (which.game != LucaGame::Cartagra) return {};
    if (!which.knownBuild) fail("Luca System: the list of endings can't be read from this build of the exe");
    std::vector<Ending> all;
    all.reserve(kSources.size());
    for (const Source& source : kSources) {
        Ending& one = all.emplace_back();
        one.number = static_cast<int32_t>(all.size()) - 1;
        one.variable = kFirstVariable + one.number;
        one.script = exe.string(source.script);
        one.label = exe.string(source.label);
        for (size_t i = 0; i < one.title.size(); ++i) one.title[i] = utf8ToUtf16(exe.string(source.title[i]));
    }
    return all;
}

EndingList::EndingList(Engine& engine)
    : ExtraBase(engine),
      engine_(engine),
      look_(engine),
      list_(engine),
      front_(engine),
      captions_(engine),
      endings_(engine.exe ? endings(*engine.exe) : std::vector<Ending>{}) {
    if (!endings_.empty()) unknown_ = utf8ToUtf16(engine.exe->string(kUnknown));
}

void EndingList::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    files.add(FileKind::Images, kBars);
    files.add(FileKind::Images, kFrame);
}

void EndingList::onStart() {
    takesInput = true;
    tasks().findActive();
}

int EndingList::total(int group) { return group < 1 ? static_cast<int>(endings_.size()) : 0; }

int EndingList::unseen(int group) {
    if (group >= 1) return 0;
    int count = 0;
    for (size_t i = 0; i < endings_.size(); ++i) count += seen(static_cast<int>(i)) ? 0 : 1;
    return count;
}

// (With App's debug switch 0x1405c1de0 every ending counts as seen.)
bool EndingList::seen(int ending) {
    if (ending < 0 || ending >= static_cast<int>(endings_.size())) return false;
    return stage->variable(endings_[static_cast<size_t>(ending)].variable) != 0;
}

bool EndingList::listBusy() const {
    if (!list_.running && !list_.inCallback) return false;
    return list_.target != kUnset || list_.dragging != 0 || list_.edgeX != 0 || list_.edgeY != 0 || list_.marks.pressed > -1;
}

void EndingList::beforeFibers() {
    if (!hasFocus() || slide_.state != SlideScreen::Resting || listBusy()) return;
    engine_.languageIndicator().nextLanguage();
}

// The finger that has changed the language goes on moving nothing.
void EndingList::onLanguageChange() {
    Pointers& pointers = engine_.input->pointers;
    if (listBusy() && (pointers[0].down || pointers[0].tap)) pointers[0].usedDrag = true;
}

// The first part of 0x1400d0510.
void EndingList::openPictures() {
    look_.open(front_, kPageNumber);
    openSeenPictures(captions_, front_);
    const auto opened = [&](int id) {
        Image* const made = front_.open(id);
        return made ? front_.track(*made) : PicturePointer<Image>();
    };
    const auto part = [&](const PicturePointer<Image>& sheet, int row, int w, int h) {
        if (!sheet) return PicturePointer<ImageRef>();
        ImageRef& made = front_.add(*sheet);
        made.setSource(0.0f, static_cast<float>(row * h), static_cast<float>(w), static_cast<float>(h));
        return front_.track(made);
    };
    bars_ = opened(kBars);
    frame_ = opened(kFrame);
    closed_ = part(bars_, 0, kBarWidth, kBarHeight);
    open_ = part(bars_, 1, kBarWidth, kBarHeight);
    cursor_ = part(frame_, 0, kFrameWidth, kFrameHeight);
    if (cursor_) cursor_->setPlace2(kFrameX, kFrameY);
    cursorLight_ = part(frame_, 1, kFrameWidth, kFrameHeight);
    if (cursorLight_) cursorLight_->setPlace2(kFrameX, kFrameY);
    look_.hints[ExtraLook::kRight].add(kCloseHint, kCloseHintKeys, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
}

void EndingList::addEndings() {
    ItemSelect::Layout& next = list_.next;
    next.arrangement = ItemSelect::kColumns;
    next.skipsGaps = 0;
    next.columns = 2;
    next.rows = 6;
    next.itemWidth = kBarWidth;
    next.itemHeight = kBarHeight;
    next.stepX = 750;
    next.stepY = 120;
    next.x = left_;
    next.y = kListTop;
    for (size_t i = 0; i < endings_.size(); ++i) {
        const Ending& ending = endings_[i];
        // 0x1400bc530.
        ItemSelect::Page* page = list_.pageAt(list_.pageCount() - 1);
        if (page == nullptr || (page->layout.arrangement != ItemSelect::kFree && page->count == page->layout.rows * page->layout.columns)) {
            page = &list_.addPage();
        }
        ItemSelect::Item& item = page->add(kUnset, kUnset, nullptr);
        ItemSelect::Caption& title = item.caption;
        title.text = ending.title;
        title.size = {44, 44, 44};
        title.spaceWidth = {9, 9, 9};
        title.left = title.right = 16;
        ItemSelect::Caption& unknown = item.caption2;
        unknown.clear();
        unknown.text[0] = unknown_;
        unknown.size = {44, 44, 44};
        unknown.spacing = {4, 4, 4};
        unknown.spaceWidth = {9, 9, 9};
        unknown.colour = 0x50ffffff;
        unknown.left = unknown.right = 16;
        item.choice.value = static_cast<int>(i);
        item.choice.value2 = ending.number;
        item.choice.more[0] = ending.variable;
        item.choice.text[0] = utf8ToUtf16(ending.script);
        item.choice.text[1] = utf8ToUtf16(ending.label);
        item.onFrame = [this](ItemSelect::Item& one) { one.usable = seen(one.choice.value); };  // 0x1400d2350
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawItem(one, cursor); };
    }
}

void EndingList::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y);
    const bool open = !item.hidden && item.usable;
    if (ImageRef* const bar = (open ? open_ : closed_).get()) {
        bar->setPlace(x, y);
        bar->drawRect();
    }
    if (cursor.item == item.index) {
        // 0x1400b4b90: how faint the item, its page and the page's strength make it.
        int own = 255;
        if (!open) {
            own = (item.usable ? item.alpha : item.greyAlpha).now(engine_);
            if (item.page) own = item.page->strength.now(engine_) * (own * item.page->drawnAlpha / 255) / 255;
        }
        if (ImageRef* const frame = cursor_.get()) {
            frame->setPlace(x, y);
            if (open) frame->drawRect();
            else frame->drawPlain(own);
        }
        if (ImageRef* const light = cursorLight_.get()) {
            light->setPlace(x, y);
            const int glow = list_.glow(cursor);
            light->drawPlain(open ? glow : glow * own / 255);
        }
    }
    list_.drawItemText(item);  // 0x1400b4c50
}

void EndingList::draw(DrawStep step) {
    if (step != DrawStep::Scene || !shown_) return;
    front_.draw();
    list_.draw(255);
    drawSeen(0, 0, -1);
    for (GuideButtons& row : look_.hints) row.draw(255);
}

bool EndingList::closeAsked() {
    const Input& input = *engine_.input;
    if (input.keys.isPressed(kCloseKeys)) return true;
    if (input.pointers.flicksDown()) return true;
    if (look_.hints[ExtraLook::kRight].pressed(kCloseHint)) return true;
    return input.mouse.right.clicked();
}

// 0x1400d16d0 to 0x1400d18f3.
void EndingList::playChosen() {
    while (list_.running || list_.inCallback) Fiber::yield();
    const ItemSelect::Choice& choice = list_.choice();
    SceneCall call;
    call.variable = kEndingPlayed.number;
    call.value = choice.value2 + 1;
    call.script = utf16ToUtf8(choice.text[0]);
    call.label = utf16ToUtf8(choice.text[1]);
    call.backToPage = true;  // (as the exe has it; without forGood nobody asks)
    call.fadeFrames = kSceneFade;
    playScene(call);
    list_.start();
}

void EndingList::main() {
    if (!stage) fail("Luca System: a page without a stage");
    openPictures();
    shown_ = true;
    engine_.clock->countNextAsOne();
    slide_.slideIn(kSlideStrip);
    left_ = (width - kListWidth) / 2;
    list_.reset();
    if (endings_.empty()) return;  // (Not in CARTAGRA.exe.)
    addEndings();
    look_.setMarks(list_);
    look_.addTurnButtons(list_, left_, 567);
    list_.wraps = true;
    list_.hoverOnly = 1;
    engine_.clock->countNextAsOne();
    list_.enter();
    slide_.slideIn(kSlideStrip);
    list_.start();

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state == SlideScreen::SlidingOut || slide_.state == SlideScreen::SlidingBack) break;  // pulled off the screen
            continue;
        }
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided != ItemSelect::kNothing) {
            playChosen();
            continue;
        }
        if (closeAsked()) {
            TitleMenu& title = engine_.titleMenu();
            if (engine_.input->device == Device::Mouse && slide_.state >= SlideScreen::Resting && parent() == &title) title.retakePicture(true);
            slide_.slideOut();
            break;
        }
    }
    engine_.sound->playSystem(kCloseSound);
    list_.stop();
    while (slide_.step(true)) Fiber::yield();
}

}  // namespace nyan::luca
