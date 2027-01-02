#include "nyan/luca/tasks/chapter_select.hpp"

#include <algorithm>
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
#include "nyan/luca/tasks/trophy.hpp"

namespace nyan::luca {

// Addresses without a name are LUNARiA.exe's.

namespace {

constexpr int kColumns = 3, kRows = 2;
constexpr int kPerPage = kColumns * kRows;

constexpr int kBackHint = 0;
constexpr uint64_t kBackKeys = 0x4000;           // the hint's picture
constexpr uint64_t kBack = 0x4000800004000;      // Escape, the pad's B, and its button for the menu
constexpr int kCloseSound = 2;                   // of SYSSE.PAK
constexpr int kLeaveFrames = 60;
constexpr int kBlack = 65001;

// Where the exe has them. The script each chapter begins with, and as an eleventh the one of a new game (0x14001e7c0).
constexpr std::array<uint64_t, 11> kScripts = {
    0x140497020, 0x140497018, 0x140497028, 0x140497040, 0x140497058, 0x140497070,
    0x140497084, 0x1404970a0, 0x1404970b4, 0x1404970cc, 0x1404970f0};
// The chapters' titles, the same for all languages (0x14001e7c0), and as the question has them (0x14001ede0).
constexpr std::array<uint64_t, 10> kTitles = {0x140496708, 0x140497030, 0x140497048, 0x140497060, 0x140497078,
                                                                    0x140497090, 0x1404970a8, 0x1404970c0, 0x1404970d8, 0x140497108};
constexpr std::array<uint64_t, 10> kQuestionTitles = {0x140497128, 0x140497118, 0x140497158, 0x140497140, 0x140497180,
                                                                            0x140497170, 0x1404971a0, 0x140497190, 0x1404971c0, 0x1404971b0};
// "Go to %s?" by language.
constexpr std::array<uint64_t, kMostLanguages> kQuestion = {0x1404971e0, 0x140497248, 0x140497228};

// LOOPERS.exe. Data: the texts of its plain part, which stand in the order of the chapters; the titles by language.
struct LoopersChapter {
    uint64_t script;
    std::array<uint64_t, kMostLanguages> title;
};
constexpr LoopersChapter kLoopers[] = {
    {0x14043f230, {0x14043f218, 0x14043f258, 0x14043f248}},
    {0x14043f298, {0x14043f268, 0x14043f2d0, 0x14043f2b0}},
    {0x14043f320, {0x14043f2f8, 0x14043f358, 0x14043f338}},
    {0x14043f3b0, {0x14043f380, 0x14043f3f0, 0x14043f3c8}},
    {0x14043f448, {0x14043f418, 0x14043f488, 0x14043f460}},
    {0x14043f4c8, {0x14043f4a8, 0x14043f500, 0x14043f4e0}},
    {0x14043f568, {0x14043f538, 0x14043f5a0, 0x14043f580}},
    {0x14043f5f0, {0x14043f5c0, 0x14043f630, 0x14043f608}},
    {0x14043f690, {0x14043f660, 0x14043f6d0, 0x14043f6a8}},
    {0x14043f720, {0x14043f6f0, 0x14043f760, 0x14043f738}},
    {0x14043f7b8, {0x14043f788, 0x14043f7f0, 0x14043f7d0}},
    {0x14043f840, {0x14043f818, 0x14043f880, 0x14043f858}},
    {0x14043f8d0, {0x14043f8a8, 0x14043f910, 0x14043f8e8}},
    {0x14043f968, {0x14043f938, 0x14043f9a8, 0x14043f980}},
    {0x14043fa00, {0x14043f9d0, 0x14043fa40, 0x14043fa18}},
    {0x14043fa98, {0x14043fa68, 0x14043fad0, 0x14043fab0}},
    {0x14043fb18, {0x14043fb00, 0x14043fb48, 0x14043fb30}}};
constexpr uint64_t kLoopersNewGame = 0x14043fb88;
constexpr std::array<uint64_t, kMostLanguages> kLoopersQuestion = {0x14043fba0, 0x14043fc08, 0x14043fbe8};

// HarmoniaFHD.exe 0x14001c780: the scripts and the titles by language. The pictures stand in the order of the chapters.
constexpr LoopersChapter kHarmonia[] = {
    {0x140480898, {0x1404808d0, 0x1404808c0, 0x140480910}}, {0x1404808e8, {0x140480930, 0x140480920, 0x140480964}},
    {0x140480940, {0x140480980, 0x140480970, 0x1404809b4}}, {0x140480990, {0x1404809d8, 0x1404809c0, 0x140480a10}},
    {0x1404809e8, {0x140480a30, 0x140480a20, 0x140480a70}}, {0x140480a48, {0x140480a90, 0x140480a80, 0x140480ac8}},
    {0x140480aa0, {0x140480ae0, 0x140480ad8, 0x140480b0c}}, {0x140480ae8, {0x140480b30, 0x140480b18, 0x140480b58}},
    {0x14047fab8, {0x140480b48, 0x140480b78, 0x140480b68}}};
constexpr std::array<uint64_t, kMostLanguages> kHarmoniaQuestion = {0x140480b90, 0x140480c08, 0x140480be0};  // in 0x1402e1f80

Engine& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: a choice of chapters without a task list");
    return engine;
}

}  // namespace

// The page is LUNARiA.exe's alone: the pictures 0x1402f8130 and 0x1402f8600 (which has their pieces and the places, too), the
// variables 0x1402f84c0, the plate and the title 0x1402fa0a0, a chapter's picture 0x1402fa320.
ChapterSelectRules chapterSelectRulesFor(LucaGame game) {
    ChapterSelectRules r;
    if (game == LucaGame::Harmonia) {
        // HarmoniaFHD.exe 0x1402e1f80: the pictures, their pieces and the places; the variables and the title's place 0x1402e3a80;
        // a chapter 0x1402e3cf0; the files 0x1402e1e40.
        r.chapters = static_cast<int>(std::size(kHarmonia));
        r.firstPicture = 64044;
        r.files = {60009};
        r.background = 64053;
        r.arrows = 60009;
        r.digits = r.frames = r.plate = 64067;
        r.seenFrom = 12003;
        r.frame = {0, 102, 526, 302};
        r.cover = {526, 102, 526, 302};
        r.light = {1052, 102, 526, 302};
        r.glow = {1578, 102, 526, 302};
        r.lightGlows = true;
        r.plateCut = {0, 0, 1200, 102};
        r.digitCut = {1200, 0, 220, 30};
        r.digitAt = {0x24, 0x1f};
        r.item = {526, 302};
        r.first = {141, 334};
        r.ownNames = r.noneIsFirst = true;
        r.hintColour = 0xff50707e;
        r.commonLook = 5;
        r.arrowsY = 0x28b;
        r.titleSize = 48;
        r.titleBox = {0x16d, 0xb2, 0x4a6, 0x5c};
        r.countsSeen = false;  // 0x1402e1ebf: nine are to be seen, and nothing ever counts them down
        return r;
    }
    if (game != LucaGame::Loopers) {
        r.files = {64061, 64062, 64063, 64060};
        return r;
    }
    // LOOPERS.exe, whose code can't be read. guess: LUNARiA.exe's page. Not checked in LOOPERS.exe. Data: the pictures and their
    // cuts; the class's name and its texts. Data: each chapter's script sets the variable of its own chapter at its end, so the
    // chapter behind it is open then, and the first one always.
    r.chapters = static_cast<int>(std::size(kLoopers));
    r.firstPicture = 60006;
    r.background = 60023;
    r.digits = r.frames = r.plate = 63518;
    r.arrows = 63536;
    r.arrowsHaveLight = false;
    r.seenFrom = 12000;
    r.firstAlwaysOpen = true;
    r.frame = {0, 104, 526, 300};
    r.light = {1056, 104, 526, 300};
    r.glow = {1584, 104, 526, 300};
    r.plateCut = {0, 0, 1200, 102};
    r.digitCut = {1202, 0, 220, 32};
    r.twoDigits = 22;
    r.pictureInset = 6;
    r.first = {149, 327};
    r.ownNames = true;
    r.hintColour = 0;
    return r;
}

ChapterSelect::ChapterSelect(Engine& engine)
    : ExtraBase(checked(engine)), look_(chapterSelectRulesFor(engine.game)), engine_(engine), common_(engine), pictures_(engine), list_(engine),
      left_(common_.hints[ExtraLook::kLeft]), right_(common_.hints[ExtraLook::kRight]), title_(engine) {}

// LUNARiA.exe 0x14001e7c0, 0x14001ede0: the exe puts both lists together when it starts.
void ChapterSelect::readChapters() {
    if (!chapters_.empty()) return;
    const LucaExe exe = engine_.exe ? identifyExe(*engine_.exe) : LucaExe{};
    if (!exe.knownBuild) fail("Luca System: the chapters can't be read from this build of the exe");
    const auto read = [this](const LoopersChapter& one) {
        const ExeImage& image = *engine_.exe;
        Chapter chapter;
        chapter.script = image.string(image.here(one.script));
        for (size_t l = 0; l < one.title.size(); ++l) {
            if (one.title[l] != 0) chapter.question[l] = image.string(image.here(one.title[l]));
            chapter.title[l] = utf8ToUtf16(chapter.question[l]);
        }
        chapters_.push_back(std::move(chapter));
    };
    if (exe.game == LucaGame::Harmonia) {
        for (const LoopersChapter& one : kHarmonia) read(one);
        // HarmoniaFHD.exe 0x1402e1f80, its end: a new game begins with the first chapter's script.
        const std::string first = chapters_.front().script;
        chapters_.emplace_back().script = first;
        return;
    }
    if (exe.game == LucaGame::Loopers) {
        for (const LoopersChapter& one : kLoopers) read(one);
        chapters_.emplace_back().script = engine_.exe->string(kLoopersNewGame);
        return;
    }
    if (exe.game != LucaGame::Lunaria) fail("Luca System: this game has no chapters to choose from");
    for (size_t i = 0; i < kScripts.size(); ++i) {
        Chapter chapter;
        chapter.script = engine_.exe->string(kScripts[i]);
        if (i < kTitles.size()) {
            chapter.title.fill(utf8ToUtf16(engine_.exe->string(kTitles[i])));
            chapter.question.fill(engine_.exe->string(kQuestionTitles[i]));
        }
        chapters_.push_back(std::move(chapter));
    }
}

// LUNARiA.exe 0x1402f8130. Of the pictures 64060 to 64063 nothing shows any.
void ChapterSelect::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    for (int i = 0; i < look_.chapters; ++i) files.add(FileKind::Images, look_.firstPicture + i);
    files.add(FileKind::Images, look_.background);
    for (const int picture : look_.files) files.add(FileKind::Images, picture);
    for (const int picture : {look_.arrows, look_.digits, look_.frames, look_.plate}) files.add(FileKind::Images, picture);
}

bool ChapterSelect::seen(int chapter) { return (chapter == 0 && look_.firstAlwaysOpen) || engine_.script().variable(look_.seenFrom + chapter) != 0; }

// LUNARiA.exe 0x1402f84c0.
void ChapterSelect::onStart() {
    shown_ = false;
    takesInput = true;
    tasks().findActive();
    unseen_ = look_.chapters;
    for (int i = 0; i < look_.chapters; ++i) {
        if (look_.countsSeen && seen(i)) --unseen_;
    }
    title_.create(width, 2, 200, 0);
    title_.baseSize = look_.titleSize;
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
    if (look_.commonLook >= 0) {
        common_.open(pictures_, look_.commonLook);
    } else {
        left_.setUp(GuideButtons::kLeft);
        right_.setUp(GuideButtons::kRight);
    }

    if (Image* background = pictures_.open(look_.background)) background->show(0);
    Image* const frames = pictures_.open(look_.frames);
    Image* const digits = pictures_.open(look_.digits);
    digits_ = digits ? pictures_.track(*digits) : PicturePointer<Image>();
    Image* const plate = pictures_.open(look_.plate);
    plate_ = plate ? pictures_.track(*plate) : PicturePointer<Image>();
    if (plate_ && look_.plateCut[2] != 0) {
        const std::array<float, 4>& cut = look_.plateCut;
        plate_->setPart(0.0f, 0.0f, cut[0], cut[1], static_cast<int>(cut[2]), static_cast<int>(cut[3]));
    }
    const auto piece = [&](const std::array<float, 4>& cut) {
        if (!frames) return PicturePointer<ImageRef>();
        ImageRef& part = pictures_.add(*frames);
        part.setSource(cut[0], cut[1], cut[2], cut[3]);
        return pictures_.track(part);
    };
    frame_ = piece(look_.frame);
    if (look_.cover[2] != 0) cover_ = piece(look_.cover);
    light_ = piece(look_.light);
    glow_ = piece(look_.glow);

    right_.add(kBackHint, kBackKeys, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
    if (look_.hintColour != 0) right_.setColours(look_.hintColour, look_.hintColour);
    if (engine_.game == LucaGame::Harmonia) {  // in 0x1402e1f80
        right_.setTextColours({0xffffffff, 0xffffffff, 0}, std::array<uint32_t, 3>{0x50ffffff, 0x50ffffff, 0});
        common_.widen(right_, kBackHint, fixedText(*engine_.exe, FixedText::HintClose));
    }
}

void ChapterSelect::addItems() {
    list_.clearPages();
    list_.hoverOnly = 1;
    list_.next.arrangement = ItemSelect::kRows;
    list_.next.skipsGaps = 1;
    list_.next.columns = kColumns;
    list_.next.rows = kRows;
    list_.next.itemWidth = look_.item[0];
    list_.next.itemHeight = look_.item[1];
    list_.next.stepX = look_.step[0];
    list_.next.stepY = look_.step[1];
    list_.next.x = look_.first[0];
    list_.next.y = look_.first[1];
    for (int i = 0; i < look_.chapters; ++i) {
        // LUNARiA.exe 0x14006a630: a new page when the last one is full.
        ItemSelect::Page* page = list_.pageAt(list_.pageCount() - 1);
        if (!page || (page->layout.arrangement != ItemSelect::kFree && page->count == page->layout.columns * page->layout.rows)) page = &list_.addPage();
        if (!page->pictures) page->pictures = std::make_unique<ImageList>(engine_);
        ItemSelect::Item& item = page->add(kUnset, kUnset, page->pictures->open(look_.firstPicture + i));
        item.choice.value = 0;
        item.choice.value2 = i;
        // (With the developers' switch 0x140589144 all of them can be chosen.)
        item.onFrame = [this](ItemSelect::Item& one) { one.usable = seen(one.choice.value2); };
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawItem(one, cursor); };
    }
    list_.wraps = true;
    if (look_.commonLook >= 0) {  // HarmoniaFHD.exe 0x14007ac60, 0x14007adb0
        common_.setMarks(list_);
        common_.addTurnButtons(list_, look_.first[0], look_.arrowsY, look_.commonLook);
        return;
    }
    // LUNARiA.exe 0x14007c230 with 0: the marks between the hints say which page it is.
    constexpr int kMarkHeight = 0x2b;
    const int line = engine_.style->guide.lineHeight;
    list_.setMarks(&left_, &right_, height + (line - kMarkHeight) / 2 - line, kMarkHeight, {}, 0x12, 0xea);
    list_.marks.shown = {-1, -1, static_cast<int>(0xffd7c323), -1, static_cast<int>(0xffd7c323), static_cast<int>(0xffd7c323)};
    addTurnButtons();
}

// LUNARiA.exe 0x1402fa5c0. The part of a button that reacts lies beside it: the exe takes 10 and 16 more than the place itself,
// but the place is added to it once more, as everywhere (0x140237380).
void ChapterSelect::addTurnButtons() {
    Image* const arrows = pictures_.open(look_.arrows);
    std::vector<ItemSelect::ItemSource> buttons(2);
    for (ItemSelect::ItemSource& button : buttons) {
        button.used = true;
        button.y = 614;
        button.normal = button.over = arrows;
    }
    buttons[0].x = 37;
    buttons[0].normalCut = {0, 0, 60, 60};
    buttons[0].overCut = look_.arrowsHaveLight ? ItemCut{0, 60, 60, 60} : ItemCut{0, 0, 60, 60};
    buttons[1].x = 1823;
    buttons[1].normalCut = {60, 0, 60, 60};
    buttons[1].overCut = look_.arrowsHaveLight ? ItemCut{60, 60, 60, 60} : ItemCut{60, 0, 60, 60};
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
        item.normal->setPlace2(look_.pictureInset, look_.pictureInset);
        item.normal->draw(255);
        if (ImageRef* cover = cover_.get()) {
            cover->setPlace(left, top);
            cover->drawRect();
        }
    }
    if (item.index == cursor.item) {
        const int glow = list_.glow(cursor);
        if (ImageRef* light = light_.get()) {
            light->setPlace(left, top);
            if (look_.lightGlows) light->drawPlain(glow);
            else light->drawRect();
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
    const bool cut = look_.digitCut[2] != 0;
    const float digitWidth = static_cast<float>(static_cast<int>((cut ? look_.digitCut[2] : digits->width) / 10.0f));
    const float digitHeight = static_cast<float>(static_cast<int>(cut ? look_.digitCut[3] : digits->height));
    const float from = cut ? look_.digitCut[0] : 0.0f, down = cut ? look_.digitCut[1] : static_cast<float>(static_cast<int>(digits->sourceY));
    const auto digit = [&](int value, int x) {
        engine_.canvas->batchRect(digits->params, ~0u, ~0u, ~0u, ~0u, digits->drawX() + static_cast<float>(left + look_.digitAt[0] + x),
                                  digits->drawY() + static_cast<float>(top + look_.digitAt[1]), digitWidth, digitHeight,
                                  from + static_cast<float>(value * static_cast<int>(digitWidth)), down, digitWidth, digitHeight);
    };
    if (look_.twoDigits == 0) {
        digit(item.choice.value2 % 10, 0);
    } else {
        digit((item.choice.value2 + 1) / 10, look_.pictureInset);
        digit((item.choice.value2 + 1) % 10, look_.pictureInset + look_.twoDigits);
    }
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
    if (!look_.ownNames) engine_.language = Language::English;
    title_.setRawText(chapters_[static_cast<size_t>(chapter)].title[static_cast<size_t>(language)], -1);
    if (const auto& [boxX, boxY, boxW, boxH] = look_.titleBox; boxW != 0) {
        title_.y = (boxH - title_.textHeight()) / 2 + boxY;
        title_.x = (boxW - title_.widest) / 2 + boxX;
    } else {
        title_.y = title_.textHeight() / 2 + look_.titleMiddle;
        title_.x = (width - title_.widest) / 2;
    }
    title_.draw(255);
    engine_.language = language;
}

// LUNARiA.exe 0x1402fa0a0.
void ChapterSelect::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_) return;
    pictures_.draw();
    if (Image* plate = plate_.get()) {
        plate->setPlace(look_.plateAt[0], look_.plateAt[1]);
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
    if (digits.empty() && !look_.ownNames) return;
    for (int i = 0; i < look_.chapters; ++i) {
        const std::string& first = chapters_[static_cast<size_t>(i)].script;
        if (look_.ownNames ? first != script : !first.starts_with(digits)) continue;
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
    const int number = numberOf(newGameScript());
    if (number >= 0) script.startAt(number, 0, true);
    if (chapter != 0) {
        // A new game that jumps over the chapters before it.
        script.marks.windowBusy = 1;
        script.jumpsLeft = chapter + 1;
    }
}

int ChapterSelect::currentChapter() {
    std::vector<std::string> names;
    for (const Chapter& one : chapters_) names.push_back(one.script);
    const std::string script = engine_.scriptMachine().scripts().nameOf(engine_.script().context().scriptNumber());
    if (!look_.noneIsFirst) return chapterOf(script, names);
    const auto found = std::find(names.begin(), names.end() - 1, script);  // HarmoniaFHD.exe 0x1402e1f80
    return found == names.end() - 1 ? 0 : static_cast<int>(found - names.begin());
}

std::u16string ChapterSelect::filledIn(std::string text, int number, const std::string& name) {
    if (const size_t at = text.find("%d"); at != std::string::npos) text.replace(at, 2, std::to_string(number));
    if (const size_t at = text.find("%s"); at != std::string::npos) text.replace(at, 2, name);
    return utf8ToUtf16(text);
}

// LUNARiA.exe 0x1402fabe0: "%s" is the title. HarmoniaFHD.exe 0x1402e4320: the number in front of it, as the digits show it.
LanguageStrings ChapterSelect::questionFor(int chapter) {
    const auto& texts = engine_.game == LucaGame::Loopers ? kLoopersQuestion : engine_.game == LucaGame::Harmonia ? kHarmoniaQuestion : kQuestion;
    LanguageStrings question;
    for (size_t i = 0; i < question.size(); ++i) {
        if (texts[i] == 0) continue;
        question[i] = filledIn(engine_.exe->string(engine_.exe->here(texts[i])), chapter, chapters_[static_cast<size_t>(chapter)].question[i]);
    }
    return question;
}

int ChapterSelect::numberOf(const std::string& script) { return engine_.scriptMachine().scripts().numberOf(script); }

void ChapterSelect::raise(Fader<int>& fade) {
    fade.put(255);
    fade.rise(kLeaveFrames, engine_.motionRules);
    for (;;) {
        fade.look(engine_.motion, engine_.motionRules);
        if (!fade.busy()) return;
        Fiber::yield();
    }
}

void ChapterSelect::fadeOut(int /*chapter*/) {
    engine_.sound->music().stop(kLeaveFrames);
    raise(stage->black());
    capturedStep.reset();
    stage->clearPicture(kBlack);
}

// LUNARiA.exe 0x1402f924d to 0x1402f9f54.
bool ChapterSelect::goTo(int chapter) {
    Script& script = engine_.script();
    const int current = currentChapter();
    while (currentList().running || currentList().inCallback) Fiber::yield();

    if (script.startedWithParents()) {
        Dialog& dialog = engine_.dialog();
        dialog.shadeAtOnce(engine_.style->pageShade);
        dialog.ask(Dialog::kQuestion, questionFor(chapter));
        while (dialog.startedWithParents()) Fiber::yield();
        if (dialog.answer != 1) return false;
    }

    fadeOut(chapter);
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

void ChapterSelect::main() {
    if (!stage) fail("Luca System: a page without a stage");
    readChapters();
    openPictures();
    shown_ = true;
    engine_.clock->countNextAsOne();
    slide_.slideIn(60);
    // (LOOPERS.exe: not checked, what it gives isn't known.) The exe asks for the same thing again when the list is there, and then
    // names a trophy that LUNARiA doesn't have: that only looks whether the first one, for all the others, is due.
    const bool allSeen = engine_.game == LucaGame::Lunaria && total(-1) != 0 && (total(-1) - unseen(-1)) * 100 / total(-1) == 100;
    if (allSeen) engine_.trophy().startWithMode(11);
    addItems();
    showCurrentChapter();
    engine_.clock->countNextAsOne();
    list_.enter();
    list_.start();
    if (allSeen) engine_.trophy().startWithMode(18);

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
