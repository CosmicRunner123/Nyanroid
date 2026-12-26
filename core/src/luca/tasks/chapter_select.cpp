#include "nyan/luca/tasks/chapter_select.hpp"

#include <array>

#include "nyan/luca/context.hpp"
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
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

// Addresses without a name are LUNARiA.exe's.

namespace {

constexpr int kFirstPicture = 64033;  // of the chapters, 0xfa21 on
constexpr int kBackground = 64043, kArrows = 64044, kDigits = 64045, kFrames = 64046, kPlate = 64047;

constexpr int32_t kChapterSeen = 12002;  // and the nine after it: the player has been there

constexpr int kColumns = 3, kRows = 2;
constexpr int kPerPage = kColumns * kRows;
constexpr float kFrameWidth = 535.0f, kFrameHeight = 311.0f;  // one below the other: the plain one, the light one

constexpr int kBackHint = 0;
constexpr uint64_t kBackKeys = 0x4000;           // the hint's picture
constexpr uint64_t kBack = 0x4000800004000;      // Escape, the pad's B, and its button for the menu
constexpr uint32_t kHintColour = 0xffd7462d;
constexpr int kCloseSound = 2;                   // of SYSSE.PAK
constexpr int kLeaveFrames = 60;
constexpr int kBlack = 65001;

// Where the exe has them. The script each chapter begins with, and as an eleventh the one of a new game (0x14001e7c0).
constexpr std::array<uint64_t, ChapterSelect::kChapters + 1> kScripts = {
    0x140497020, 0x140497018, 0x140497028, 0x140497040, 0x140497058, 0x140497070,
    0x140497084, 0x1404970a0, 0x1404970b4, 0x1404970cc, 0x1404970f0};
// The chapters' titles, the same for all languages (0x14001e7c0), and as the question has them (0x14001ede0).
constexpr std::array<uint64_t, ChapterSelect::kChapters> kTitles = {0x140496708, 0x140497030, 0x140497048, 0x140497060, 0x140497078,
                                                                    0x140497090, 0x1404970a8, 0x1404970c0, 0x1404970d8, 0x140497108};
constexpr std::array<uint64_t, ChapterSelect::kChapters> kQuestionTitles = {0x140497128, 0x140497118, 0x140497158, 0x140497140, 0x140497180,
                                                                            0x140497170, 0x1404971a0, 0x140497190, 0x1404971c0, 0x1404971b0};
// "Go to %s?" by language.
constexpr std::array<uint64_t, 3> kQuestion = {0x1404971e0, 0x140497248, 0x140497228};

Engine& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: a choice of chapters without a task list");
    return engine;
}

}  // namespace

ChapterSelect::ChapterSelect(Engine& engine)
    : ExtraBase(checked(engine)), engine_(engine), pictures_(engine), list_(engine), left_(engine), right_(engine), title_(engine) {}

// LUNARiA.exe 0x14001e7c0, 0x14001ede0: the exe puts both lists together when it starts.
void ChapterSelect::readChapters() {
    if (!chapters_.empty()) return;
    // (Where LOOPERS.exe has its own isn't known: not checked in LOOPERS.exe.)
    const LucaExe exe = engine_.exe ? identifyExe(*engine_.exe) : LucaExe{};
    if (!exe.knownBuild || exe.game != LucaGame::Lunaria) fail("Luca System: the chapters can't be read from this build of the exe");
    for (size_t i = 0; i < kScripts.size(); ++i) {
        Chapter chapter;
        chapter.script = engine_.exe->string(kScripts[i]);
        if (i < kTitles.size()) {
            chapter.title = utf8ToUtf16(engine_.exe->string(kTitles[i]));
            chapter.question = engine_.exe->string(kQuestionTitles[i]);
        }
        chapters_.push_back(std::move(chapter));
    }
}

// LUNARiA.exe 0x1402f8130. Of the pictures 64060 to 64063 nothing shows any.
void ChapterSelect::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    for (int i = 0; i < kChapters; ++i) files.add(FileKind::Images, kFirstPicture + i);
    for (const int picture : {kBackground, 64061, 64062, 64063, 64060, kArrows, kDigits, kFrames, kPlate}) files.add(FileKind::Images, picture);
}

bool ChapterSelect::seen(int chapter) { return engine_.script().variable(kChapterSeen + chapter) != 0; }

// LUNARiA.exe 0x1402f84c0.
void ChapterSelect::onStart() {
    shown_ = false;
    takesInput = true;
    tasks().findActive();
    unseen_ = kChapters;
    for (int i = 0; i < kChapters; ++i) {
        if (seen(i)) --unseen_;
    }
    title_.create(width, 2, 200, 0);
    title_.baseSize = 52;
    title_.lineSpacing = 0;
    title_.baseColour = 0xffffffff;
}

// LUNARiA.exe 0x1402f8580. (0x14006a8c0 also asks for a movie, [0x1405890e0]; nothing writes that pointer.)
void ChapterSelect::beforeFibers() {
    bool moving = slide_.state != SlideScreen::Resting;
    if (slide_.state > SlideScreen::Resting && slide_.mover) {
        TaskOffsets::Fade& y = slide_.mover->y[static_cast<size_t>(slide_.pair)];
        if (y.stepsWhenAsked) y.step();
        if (y.fader.value() == 0.0f) moving = false;
    }
    if (hasFocus() && !scenePlaying() && !moving) engine_.languageIndicator().nextLanguage();
}

// The first part of LUNARiA.exe 0x1402f8600. What it also opens and nobody ever shows here is left out: the two pictures of the
// pages' common look (0x14007b6a0 with 0) and two more pieces of the frames (+0x90e0, +0x9150).
void ChapterSelect::openPictures() {
    left_.setUp(GuideButtons::kLeft);
    right_.setUp(GuideButtons::kRight);

    if (Image* background = pictures_.open(kBackground)) background->show(0);
    Image* const frames = pictures_.open(kFrames);
    Image* const digits = pictures_.open(kDigits);
    digits_ = digits ? pictures_.track(*digits) : PicturePointer<Image>();
    Image* const plate = pictures_.open(kPlate);
    plate_ = plate ? pictures_.track(*plate) : PicturePointer<Image>();
    const auto piece = [&](float v) {
        if (!frames) return PicturePointer<ImageRef>();
        ImageRef& part = pictures_.add(*frames);
        part.setSource(0.0f, v, kFrameWidth, kFrameHeight);
        return pictures_.track(part);
    };
    frame_ = piece(0.0f);
    light_ = piece(kFrameHeight);
    glow_ = piece(kFrameHeight);

    right_.add(kBackHint, kBackKeys, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
    right_.setColours(kHintColour, kHintColour);
}

void ChapterSelect::addItems() {
    list_.clearPages();
    list_.hoverOnly = 1;
    list_.next.arrangement = ItemSelect::kRows;
    list_.next.skipsGaps = 1;
    list_.next.columns = kColumns;
    list_.next.rows = kRows;
    list_.next.itemWidth = 512;
    list_.next.itemHeight = 288;
    list_.next.stepX = 556;
    list_.next.stepY = 332;
    list_.next.x = 141;
    list_.next.y = 327;
    for (int i = 0; i < kChapters; ++i) {
        // LUNARiA.exe 0x14006a630: a new page when the last one is full.
        ItemSelect::Page* page = list_.pageAt(list_.pageCount() - 1);
        if (!page || (page->layout.arrangement != ItemSelect::kFree && page->count == page->layout.columns * page->layout.rows)) page = &list_.addPage();
        if (!page->pictures) page->pictures = std::make_unique<ImageList>(engine_);
        ItemSelect::Item& item = page->add(kUnset, kUnset, page->pictures->open(kFirstPicture + i));
        item.choice.value = 0;
        item.choice.value2 = i;
        // (With the developers' switch 0x140589144 all of them can be chosen.)
        item.onFrame = [this](ItemSelect::Item& one) { one.usable = seen(one.choice.value2); };
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawItem(one, cursor); };
    }
    // LUNARiA.exe 0x14007c230 with 0: the marks between the hints say which page it is.
    constexpr int kMarkHeight = 0x2b;
    const int line = engine_.style->guide.lineHeight;
    list_.setMarks(&left_, &right_, height + (line - kMarkHeight) / 2 - line, kMarkHeight, {}, 0x12, 0xea);
    list_.marks.shown = {-1, -1, static_cast<int>(0xffd7c323), -1, static_cast<int>(0xffd7c323), static_cast<int>(0xffd7c323)};
    addTurnButtons();
    list_.wraps = true;
}

// LUNARiA.exe 0x1402fa5c0. The part of a button that reacts lies beside it: the exe takes 10 and 16 more than the place itself,
// but the place is added to it once more, as everywhere (0x140237380).
void ChapterSelect::addTurnButtons() {
    Image* const arrows = pictures_.open(kArrows);
    std::vector<ItemSelect::ItemSource> buttons(2);
    for (ItemSelect::ItemSource& button : buttons) {
        button.used = true;
        button.y = 614;
        button.normal = button.over = arrows;
    }
    buttons[0].x = 37;
    buttons[0].normalCut = {0, 0, 60, 60};
    buttons[0].overCut = {0, 60, 60, 60};
    buttons[1].x = 1823;
    buttons[1].normalCut = {60, 0, 60, 60};
    buttons[1].overCut = {60, 60, 60, 60};
    for (ItemSelect::ItemSource& button : buttons) button.value = button.value2 = kUnset;
    list_.setTurnButtons(buttons);
    for (ItemSelect::Item& button : list_.turnButtons) {
        button.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) { drawTurnButton(one); };
        const auto whole = [](float value) { return static_cast<int>(value); };
        button.circle = {};
        button.touchX = static_cast<float>(whole(button.x) + 10);
        button.touchY = static_cast<float>(whole(button.y) + 16);
        button.touchW = static_cast<float>(whole(button.width) + 10);
        button.touchH = static_cast<float>(whole(button.height) + 16);
    }
}

// LUNARiA.exe 0x14007d6e0: light while the pointer is on it, or a finger is held on it.
void ChapterSelect::drawTurnButton(ItemSelect::Item& item) {
    bool light = item.touched;
    const Pointers& pointers = engine_.input->pointers;
    if (!light && pointers.down()) {
        const Point at = pointers[0].position;
        const float left = item.touchFrom.x + x(), top = item.touchFrom.y + y();
        light = !(at.x < left) && !(item.touchSize.x + left <= at.x) && !(at.y < top) && at.y < item.touchSize.y + top;
    }
    if (Image* picture = light ? item.over : item.normal) picture->drawRect();
}

// LUNARiA.exe 0x1402fa320: the frame, the chapter's picture if the player has been there, the light of the cursor, the number.
void ChapterSelect::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const bool open = !item.hidden && item.usable;
    if (ImageRef* frame = frame_.get()) {
        frame->setPlace(left, top);
        frame->drawRect();
    }
    if (open && item.normal) {
        item.normal->setPlace2(7, 7);
        item.normal->draw(255);
    }
    if (item.index == cursor.item) {
        const int glow = list_.glow(cursor);
        if (ImageRef* light = light_.get()) {
            light->setPlace(left, top);
            light->drawRect();
        }
        if (ImageRef* over = glow_.get()) {
            over->setPlace(left, top);
            over->drawPlain(glow);
        }
    }
    Image* const digits = digits_.get();
    if (!open || !digits) return;
    digits->prepare();
    engine_.canvas->beginBatch(digits->params, digits->params.texture, 5);
    const float digitWidth = static_cast<float>(static_cast<int>(digits->width / 10.0f));
    const float digitHeight = static_cast<float>(static_cast<int>(digits->height));
    engine_.canvas->batchRect(digits->params, ~0u, ~0u, ~0u, ~0u, digits->drawX() + static_cast<float>(left + 2), digits->drawY() + static_cast<float>(top - 2),
                              digitWidth, digitHeight, static_cast<float>(item.choice.value2 * static_cast<int>(digitWidth)),
                              static_cast<float>(static_cast<int>(digits->sourceY)), digitWidth, digitHeight);
    engine_.canvas->endBatch(digits->params);
}

// In LUNARiA.exe 0x1402fa0a0: while the pages slide, that of the page that comes.
int ChapterSelect::chapterUnderCursor() {
    const auto on = [this](int number) {
        const ItemSelect::Page* page = list_.pageAt(number);
        if (!page || page->cursor.item < 0 || page->cursor.item >= page->count) return number * kPerPage - 1;
        return number * kPerPage + page->cursor.item;
    };
    const int chapter = on(list_.page);
    return list_.target == kUnset || list_.target == list_.page ? chapter : on(list_.target);
}

// The same function: always with the English letters.
void ChapterSelect::drawTitle() {
    const int chapter = chapterUnderCursor();
    title_.clear();
    const ItemSelect::Page* page = list_.pageAt(list_.page);
    if (!page || page->cursor.item < 0 || page->cursor.item >= page->count || chapter < 0 || !seen(chapter)) return;
    const Language language = engine_.language;
    engine_.language = Language::English;
    title_.setRawText(chapters_[static_cast<size_t>(chapter)].title, -1);
    title_.y = title_.textHeight() / 2 + 171;
    title_.x = (width - title_.widest) / 2;
    title_.draw(255);
    engine_.language = language;
}

// LUNARiA.exe 0x1402fa0a0.
void ChapterSelect::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_) return;
    pictures_.draw();
    if (Image* plate = plate_.get()) {
        plate->setPlace(360, 173);
        plate->drawRect();
    }
    list_.draw(255);
    drawTitle();
    left_.draw(255);
    right_.draw(255);
}

// In LUNARiA.exe 0x1402f8600.
std::string_view ChapterSelect::leadingDigits(std::string_view script) {
    size_t length = 0;
    while (length < script.size() && script[length] >= '0' && script[length] <= '9') ++length;
    return script.substr(0, length);
}

// LUNARiA.exe 0x1400bf430 (a number with its sign, 0 if there is none) and the search behind it.
int ChapterSelect::chapterOf(std::string_view script, const std::vector<std::string>& names) {
    const bool signedName = !script.empty() && (script[0] == '-' || script[0] == '+');
    int number = 0;
    for (const char digit : leadingDigits(signedName ? script.substr(1) : script)) number = digit - '0' + number * 10;
    if (signedName && script[0] == '-') number = -number;
    const int chapter = number - 1;
    if (chapter >= 0) return chapter;
    for (size_t i = 0; i < names.size(); ++i) {
        if (names[i] == script) return static_cast<int>(i);
    }
    return chapter;
}

int ChapterSelect::stepsBack(int current, int chosen, int pending, bool endsSave) {
    return endsSave ? pending - chosen + current : current - chosen + (pending == 0 ? 1 : 0);
}

// In LUNARiA.exe 0x1402f8600: the cursor begins where the scenario is.
void ChapterSelect::showCurrentChapter() {
    if (!engine_.script().startedWithParents()) return;
    const std::string script = engine_.scriptMachine().scripts().nameOf(engine_.script().context().scriptNumber());
    const std::string_view digits = leadingDigits(script);
    if (digits.empty()) return;
    for (int i = 0; i < kChapters; ++i) {
        if (!chapters_[static_cast<size_t>(i)].script.starts_with(digits)) continue;
        const int number = i / kPerPage, item = i % kPerPage;
        list_.turnTo(number, false, false, false, 0);
        if (ItemSelect::Page* page = list_.pageAt(number); page && item < page->count) {
            page->cursor.item = item;
            list_.last.item = -1;
        }
        list_.last.page = number;
    }
}

// LUNARiA.exe 0x1402f9a87 to 0x1402f9b2f.
bool ChapterSelect::closeAsked() {
    const Input& input = *engine_.input;
    return input.keys.isPressed(kBack) || input.mouse.right.clicked() || input.pointers.flicksDown() || right_.pressed(kBackHint);
}

// LUNARiA.exe 0x1402f9fa2 on.
void ChapterSelect::leave(bool slides) {
    if (slides) {
        if (parent() == &engine_.titleMenu()) engine_.titleMenu().retakePicture(true);
        slide_.slideOut();
    }
    engine_.sound->system().play({.id = kCloseSound, .mode = -1});
    list_.stop();
    while (slide_.step(true)) Fiber::yield();
}

void ChapterSelect::jumpForward(int chapters) {
    MessageWin& window = engine_.messageWin();
    window.endMessage();
    window.close(0, false);
    if (engine_.logVoice().startedWithParents()) engine_.logVoice().endForJump();
    Script& script = engine_.script();
    script.marks.windowBusy = -1;
    script.startJump(chapters);
    engine_.dialog().end();
    engine_.systemMenu().end();
}

void ChapterSelect::startNewGame(int chapter) {
    TitleMenu& title = engine_.titleMenu();
    Script& script = engine_.script();
    title.end();
    script.openingAsked = 1;
    title.chosen = &script;
    const int number = engine_.scriptMachine().scripts().numberOf(chapters_.back().script);
    if (number >= 0) script.startAt(number, 0, true);
    if (chapter != 0) {
        // A new game that jumps over the chapters before it.
        script.marks.windowBusy = 1;
        script.jumpsLeft = chapter + 1;
    }
}

// LUNARiA.exe 0x1402f924d to 0x1402f9f54.
bool ChapterSelect::goTo(int chapter) {
    Script& script = engine_.script();
    std::vector<std::string> names;
    for (const Chapter& one : chapters_) names.push_back(one.script);
    const int current = chapterOf(engine_.scriptMachine().scripts().nameOf(script.context().scriptNumber()), names);
    while (list_.running || list_.inCallback) Fiber::yield();

    if (script.startedWithParents()) {
        Dialog& dialog = engine_.dialog();
        dialog.shadeAtOnce(engine_.style->pageShade);
        LanguageStrings question;
        for (size_t i = 0; i < question.size(); ++i) {
            // LUNARiA.exe 0x1402fabe0: "%s" is the title.
            std::string text = engine_.exe->string(kQuestion[i]);
            if (const size_t at = text.find("%s"); at != std::string::npos) text.replace(at, 2, chapters_[static_cast<size_t>(chapter)].question);
            question[i] = utf8ToUtf16(text);
        }
        dialog.ask(Dialog::kQuestion, question);
        while (dialog.startedWithParents()) Fiber::yield();
        if (dialog.answer != 1) return false;
    }

    engine_.sound->music().stop(kLeaveFrames);
    Fader<int>& black = stage->black();
    black.put(255);
    black.rise(kLeaveFrames, engine_.motionRules);
    for (;;) {
        black.look(engine_.motion, engine_.motionRules);
        if (!black.busy()) break;
        Fiber::yield();
    }
    capturedStep.reset();
    stage->clearPicture(kBlack);
    const bool endsSave = engine_.clearSave().startedWithParents();
    if (endsSave) engine_.clearSave().end();
    shown_ = false;

    if (!script.startedWithParents()) {
        startNewGame(chapter);
    } else if (current < chapter) {
        jumpForward(chapter - current);
    } else {
        engine_.messageWin().close(0, false);
        script.jumpBack(stepsBack(current, chapter, script.context().undoPending, endsSave));
        engine_.systemMenu().end();
    }
    endAndYield();
    return true;
}

// (The achievements the exe gives when all chapters have been seen, 11 and 18, are Steam's.)
void ChapterSelect::main() {
    if (!stage) fail("Luca System: a page without a stage");
    readChapters();
    openPictures();
    shown_ = true;
    engine_.clock->countNextAsOne();
    slide_.slideIn(60);
    addItems();
    showCurrentChapter();
    engine_.clock->countNextAsOne();
    list_.enter();
    list_.start();

    const bool fromTitle = parent() == &engine_.titleMenu();
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state >= 0 && fromTitle) engine_.titleMenu().retakePicture(true);
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            return leave(false);  // pulled off the screen
        }
        left_.update(true);
        right_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided == ItemSelect::kNothing) {
            if (closeAsked()) return leave(true);
            continue;
        }
        if (goTo(list_.choice().value2)) return;
        list_.start();
    }
}

}  // namespace nyan::luca
