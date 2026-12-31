#include "nyan/luca/tasks/dialog.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

using Item = ItemSelect::Item;
using Page = ItemSelect::Page;
using Cursor = ItemSelect::Cursor;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr uint32_t kBlack = 0xff000000, kWhite = 0xffffffff;
constexpr uint64_t kCancelKeys = bits(Key::X, Key::Escape, Key::Cancel);  // 0x4000800004000
constexpr int kGreyAlpha = 0x50;       // +0x43a4
constexpr int kWaitAfter = 0x19;       // frames from the decision to the answer
constexpr int kTextLines = 15, kTextLetters = 1500;

// Nine cells as Parts::windowFrame takes them, from three columns and three rows of a picture.
struct Span {
    int16_t at, size;
};
constexpr std::array<Parts::Cell, 9> cells(const std::array<Span, 3>& columns, const std::array<Span, 3>& rows) {
    std::array<Parts::Cell, 9> out{};
    for (size_t i = 0; i < out.size(); ++i) out[i] = {columns[i % 3].at, rows[i / 3].at, columns[i % 3].size, rows[i / 3].size};
    return out;
}

// Kanon.exe 0x1402f9b20, AIR.exe 0x1402f8ab0: +0x11af4 the box, +0x11b3c and +0x11bcc below and above the glow of the button
// under the cursor, +0x11b84 the glow and the other buttons.
constexpr std::array<Span, 3> kKanonRows{{{1, 22}, {23, 34}, {57, 22}}};
constexpr auto kKanonFrame = cells({{{1, 22}, {23, 34}, {57, 22}}}, kKanonRows);
constexpr auto kKanonOver = cells({{{81, 13}, {94, 4}, {98, 13}}}, kKanonRows);
constexpr auto kKanonButton = cells({{{113, 13}, {126, 4}, {130, 13}}}, kKanonRows);
constexpr auto kKanonOnTop = cells({{{145, 13}, {158, 4}, {162, 13}}}, kKanonRows);

// LUNARiA.exe 0x140574bc0, c10, c60, cb0.
constexpr std::array<Span, 3> kLunariaColumns{{{138, 10}, {148, 10}, {158, 10}}};
constexpr auto kLunariaFrame = cells({{{0, 46}, {46, 46}, {92, 46}}}, {{{0, 46}, {46, 46}, {92, 46}}});
constexpr auto kLunariaGlow = cells(kLunariaColumns, {{{0, 10}, {10, 10}, {20, 10}}});
constexpr auto kLunariaButton = cells(kLunariaColumns, {{{30, 10}, {40, 10}, {50, 10}}});
constexpr auto kLunariaOver = cells(kLunariaColumns, {{{60, 10}, {70, 10}, {80, 10}}});

Services& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: a dialog without a task list");
    return engine;
}

uint32_t withAlpha(uint32_t colour, int alpha) { return static_cast<uint32_t>(alpha) << 24 | (colour & 0xffffff); }

// The item's own alpha, the page's, and in CARTAGRA.exe also the page's strength (0x1400b4b90).
int alphaOf(Services& services, Item& item) {
    int alpha = (item.usable ? item.alpha : item.greyAlpha).now(services);
    if (!item.page) return alpha;
    alpha = alpha * item.page->drawnAlpha / 0xff;
    if (item.page->list.rules().pageHasStrength) alpha = item.page->strength.now(services) * alpha / 0xff;
    return alpha;
}

bool under(const Item& item, const Cursor& cursor) { return item.index == cursor.item; }

}  // namespace

DialogRules dialogRulesFor(LucaGame game) {
    DialogRules rules;
    switch (game) {
        case LucaGame::Kanon:  // 0x1402f9b20
        case LucaGame::Air:    // 0x1402f8ab0
            return rules;
        case LucaGame::Lunaria:  // 0x1402f37a0
            rules.look = DialogRules::Look::Glow;
            rules.framePicture = rules.buttonPicture = 0xfa37;
            rules.listPicture = rules.listMask = 0xfb2f;
            rules.textSize = {44, 44, 44};
            rules.lineSpacing = {17, 17, 17};
            rules.textWidth = 1800;
            rules.listWidth = 1152;
            rules.choiceHeight = 90;
            rules.choiceTextSize = 44;
            rules.choiceStep = 112;
            rules.reach = 29;
            rules.margin = 27;
            rules.marginWithButtons = 36;
            rules.gap = 33;
            rules.buttonWidth = 267;
            rules.buttonHeight = 84;
            rules.buttonStep = 306;
            rules.buttonTextSize = 40;
            rules.text = {0xffffffff, 0, 0xff000000};
            rules.button = {0xff000000, 2, 0x40b39577};
            // The message window's way with choices, as SelectWin has it from the start (0x14157f4b8, 0x14020e520).
            rules.choice = {0xffffffff, 0, 0xff000000};
            rules.narrow = 0x4b0;
            rules.medium = 0x6db;
            rules.widening = 33;
            rules.choiceBottom = 0x3d0;
            rules.choicesMerged = false;
            rules.choiceTouch = false;
            rules.slideMovesMouse = false;
            rules.framesCount = false;
            return rules;
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x1402dc840
            rules.look = DialogRules::Look::Sheet;
            rules.framePicture = 0xfa3e;
            rules.buttonPicture = 0;
            rules.listPicture = rules.listMask = 0xfb43;
            rules.textSize = {40, 40, 40};
            rules.textWidth = 1800;
            rules.listWidth = 1344;
            rules.choiceHeight = 154;
            rules.choiceTextSize = 40;
            rules.choiceStep = 142;
            rules.reach = 29;
            rules.buttonWidth = 202;
            rules.buttonHeight = 74;
            rules.buttonStep = 285;
            rules.buttonTextSize = 40;
            rules.text = {0xff965a0f, 0, 0xff000000};
            rules.button = {0xffffffff, 0, 0xff000000};
            rules.choice = {0xffffffff, 2, 0xff965a0f};
            rules.narrow = 0x4b0;
            rules.medium = 0x6db;
            rules.widening = 33;
            rules.choiceBottom = 0x3d0;  // 0x1401b0ab0
            rules.choicesMerged = false;
            rules.choiceTouch = false;  // 0x1401b23b0
            rules.slideMovesMouse = false;  // 0x1401af1b0
            return rules;
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x140301e00
            rules.look = DialogRules::Look::Bands;
            rules.framePicture = 0xfa29;
            rules.buttonPicture = 0;
            rules.listPicture = rules.listMask = 0;
            rules.listPictureName = ExeImage::kHere | 0x1404a5390;
            // It gives three numbers for five languages; the others get the first one (0x140086360).
            rules.textSize = {30, 30, 30, 30, 30};
            rules.letterSpacing = {1, 0, 1, 1, 1};
            rules.lineSpacing = {11, 11, 11, 11, 11};
            rules.choiceHeight = 96;
            rules.choiceStep = 96;
            rules.reach = 24;
            rules.margin = 12;
            rules.marginWithButtons = 16;
            rules.gap = 15;
            rules.buttonWidth = 168;
            rules.buttonHeight = 56;
            rules.buttonStep = 204;
            rules.buttonTextSize = 27;
            rules.text = {0xffffffff, 2, 0xffa06400};
            rules.button = {0xffffffff, 2, 0x40b39577};
            rules.boxesMerged = true;  // 0x1401c35b0
            rules.choicesMerged = false;
            rules.choiceTouch = false;  // 0x1401c1f60
            return rules;
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x140344910
            rules.look = DialogRules::Look::Stretched;
            rules.framePicture = rules.buttonPicture = rules.listPicture = rules.listMask = 0;
            rules.listPictureName = ExeImage::kHere | 0x140506a90;
            rules.boxPictures = {0xf864, 0xf865, 0xf866, 0xf867, 0xf868, 0xf869, 0xf86a, 0xf86b};
            rules.textSize = {47, 47, 47};
            rules.lineSpacing = {24, 24, 24};
            rules.textWidth = 1800;
            rules.listWidth = 1344;
            rules.choiceHeight = 200;
            rules.choiceTextSize = 52;
            rules.choiceStep = 200;
            rules.reach = 43;
            rules.margin = rules.marginWithButtons = 54;
            rules.gap = 66;
            rules.textLower = 20;
            rules.buttonWidth = 267;
            rules.buttonHeight = 80;
            rules.buttonStep = 315;
            rules.buttonTextSize = 46;
            rules.text = {0xff753104, 0, 0xff000000};
            rules.coolText = 0xff0a056e;  // 0x1401fdb70
            rules.button = {0xff000000, 0, 0xff000000};
            rules.choice = {0xff000000, 0, 0};
            rules.narrow = 0x4b0;
            rules.medium = 0x6db;
            rules.widening = 33;
            rules.choiceBottom = 0x3d0;  // 0x1401f9cb0
            rules.choicesMerged = false;
            rules.choiceTouch = false;
            rules.yesNoKeys = false;  // 0x1401f7f20
            return rules;
        case LucaGame::Cartagra:  // 0x14035d820
            rules.look = DialogRules::Look::Rows;
            rules.framePicture = 0xf84e;
            rules.buttonPicture = 0xf84d;
            rules.listPicture = rules.listMask = 0;
            rules.listPictureName = 0x140508a40;
            rules.textSize = {42, 40, 42};
            rules.lineSpacing = {24, 24, 24};
            rules.textWidth = 1800;
            rules.listWidth = 1080;
            rules.choiceHeight = 112;
            rules.choiceTextSize = 48;
            rules.choiceStep = 142;
            rules.reach = 43;
            rules.margin = 27;
            rules.marginWithButtons = 36;
            rules.gap = 29;
            rules.buttonWidth = 214;
            rules.buttonHeight = 84;
            rules.buttonStep = 290;
            rules.buttonTextSize = 40;
            rules.text = rules.button = {0xffffffff, 0, 0xff000000};
            rules.choice = {0xffffffff, 0, 0xff000000};  // SelectWin's again (0x14166a188, 0x140276f90)
            rules.narrow = 0x4b0;
            rules.medium = 0x6db;
            rules.widening = 33;
            rules.choiceBottom = 0x3d0;
            rules.choicesMerged = false;
            rules.choiceTouch = false;
            rules.yesNoKeys = false;
            rules.buttonsLift = true;
            rules.shadow = true;
            return rules;
        // Their setup is code that can't be read: not checked in SummerPocketsRB.exe, not checked in LOOPERS.exe. guess: the sizes and
        // ways are LUNARiA.exe's, made for a screen as large.
        case LucaGame::SummerPocketsRB:
        case LucaGame::Loopers:
            rules = dialogRulesFor(LucaGame::Lunaria);
            rules.look = DialogRules::Look::Plain;
            rules.framePicture = rules.buttonPicture = rules.listPicture = rules.listMask = 0;
            if (game == LucaGame::SummerPocketsRB) {
                rules.framePicture = 64051;                    // Data: a picture named for it, as large as the screen
                rules.listPicture = rules.listMask = 64311;    // Data: LUNARiA.exe's form, two rows of 1920 x 111
                rules.plain = {0, 0xffc8b42f, 0xffffffff, 0xffc8b42f, 0xfffaf4c8, 0xffae8f00, 111};
                rules.text = rules.button = {0xff000000, 0, 0xff000000};  // guess: Kanon.exe's black, for the picture is as light as its page
                rules.slideMovesMouse = true;  // Kanon.exe's ways, a month older
                rules.choiceTouch = true;
            } else {
                rules.plain = {0xf0000000, 0xff8200d2, 0xff262626, 0xffffffff, 0xff8200d2, 0xff5afac8, 0};
                rules.button = {0xffffffff, 0, 0xff000000};
            }
            return rules;
        case LucaGame::LittleBusters:  // LITBUS_WIN32.exe 0x49bc60, 0x49c2d0, 0x49bfd0, 0x49b3e0
            rules.look = DialogRules::Look::Glass;
            rules.framePicture = rules.buttonPicture = 64040;
            rules.listPicture = rules.listMask = 64084;
            rules.textWidth = 0x480;
            rules.choiceHeight = 32;  // the text; its strip is higher
            rules.choiceStep = 0x70;
            rules.margin = rules.marginWithButtons = rules.gap = 0x10;
            rules.buttonWidth = 220;
            rules.buttonHeight = 80;
            rules.buttonStep = 240;
            rules.text = {0xffffffff, 2, 0xffff8921};  // 0x524460
            rules.button = {0xffffffff, 0, 0xff000000};
            rules.choiceBottom = 0x29c;
            rules.choicesMerged = false;
            rules.slideMovesMouse = false;
            rules.gapAlways = true;
            rules.fadesAsPicture = false;
            rules.hasButtonKind = false;
            rules.firstBySnap = true;
            rules.noticeShade = 0x8c808080;
            rules.early = true;
            return rules;
        default: break;
    }
    fail("Luca System: the dialogs of this game are not known");
}

// Kanon.exe 0x1401b3160, CARTAGRA.exe 0x140213b30, LUNARiA.exe 0x1401b05c0, AIR.exe 0x1401b7010.
Dialog::Dialog(Engine& engine, Which which)
    : Task(*checked(engine).tasks),
      list(engine),
      engine_(engine),
      which_(which),
      rules_(dialogRulesFor(engine.game)),
      texts_(engine),
      merged_(engine),
      contents_(engine),
      mask_(engine) {
    if (!engine.exe || !identifyExe(*engine.exe).knownBuild) fail("Luca System: the dialogs' texts can't be read from this build of the exe");
    buttonWidth = rules_.buttonWidth;
    buttonStep = rules_.buttonStep;
    listWidth_ = rules_.listWidth;
    listStep_ = rules_.choiceStep;
    textWidth_ = rules_.textWidth;
    margin_ = rules_.margin;
    survivesEndAll = true;
    rule(TaskRule::KeepsAutoMode) = true;
}

Dialog::~Dialog() = default;

// Kanon.exe 0x1401b3690, CARTAGRA.exe 0x140214170, LUNARiA.exe 0x1401b0a80, AIR.exe 0x1401b7590, and the pictures of the first
// function of each game (DialogRules).
void Dialog::init() {
    middleX_ = width / 2;
    middleY_ = height / 2;
    // Read at once, so that no dialog opens without its frame. (The exe asks for them here and has them some frames later.)
    const auto open = [&](std::unique_ptr<Image>& into, int id) {
        if (id == 0) return;
        into = std::make_unique<Image>(engine_);
        into->open(id, true);
    };
    open(frame_, rules_.framePicture);
    open(buttons_, rules_.buttonPicture);
    int choices = rules_.listPicture;
    if (rules_.listPictureName != 0 && engine_.files)
        choices = engine_.files->find(FileKind::Images, engine_.exe->string(rules_.listPictureName)).value_or(0);
    open(choices_, choices);
    for (size_t i = 0; i < boxes_.size(); ++i) open(boxes_[i], rules_.boxPictures[i]);
    if (rules_.listMask != rules_.listPicture) open(choicesMask_, rules_.listMask);
}

// ---- asking ---------------------------------------------------------------------------------------------------------

const LanguageStrings& Dialog::fixedText(FixedText which) {
    auto& text = fixed_.at(static_cast<size_t>(which));
    if (!text) text = luca::fixedText(*engine_.exe, which);
    return *text;
}

void Dialog::shadeAtOnce(uint32_t colour) {
    shadeColour = colour;
    shadeFade.put(0xff);
}

bool Dialog::ask(int newKind, const LanguageStrings& text, int frames, int variable) {
    Ask how = Ask::Opened;
    if (newKind == kButton && !rules_.hasButtonKind) newKind = kMessage;
    if (open()) {
        const bool busy = rules_.early ? early_.left == 0 : list.running || list.inCallback;  // 0x49bcc1
        if (!busy || leaving || kind != newKind) {
            // It closes and opens again within this call. Its shade stays as it is, unless it was on the move.
            how = Ask::Reopened;
            const int shadeNow = shadeFade.moving(engine_) ? 0 : shadeFade.now(engine_);
            dropBox();
            replacing_ = true;
            end();
            replacing_ = false;
            if (shadeNow > 0) shadeFade.put(shadeNow);
            start();
            answer = -1;
            if (variable_ > 0) engine_.script().setVariable(variable_, 0);
        } else {
            how = Ask::Changed;
            openedAt = engine_.clock->counter();
            answer = -1;
            if (variable_ > 0) engine_.script().setVariable(variable_, 0);
        }
        if (shadeFade.moving(engine_)) shadeFade.finishNow(engine_);
    } else {
        start();
    }
    kind = newKind;
    lower = 0;
    variable_ = variable;
    list.clearPages();
    engine_.input->mouse.forward.used = engine_.input->mouse.back.used = true;
    if (setText(text) == 0) return false;
    return setUp(how, rules_.framesCount ? frames : -1);
}

// LUNARiA.exe doesn't hand the frames on, so they are always 12 there.
bool Dialog::setUp(Ask how, int frames) {
    if (texts_[0].maxLines == 0) return false;
    TaskList& all = tasks();
    FiberTask* const before = all.current();
    all.setCurrent(this);
    openedAt = engine_.clock->counter();
    firstItem = -1;
    frames_ = frames < 0 ? 12 : frames;
    slideX = slideY = 0.0f;
    shade = kOwnShade;
    margin_ = rules_.margin;
    switch (kind) {
        case kQuestion:
        case kQuestion1:
        case kButton:
            firstItem = rules_.firstBySnap ? (engine_.options->snapPointer == 0 ? 1 : 0) : engine_.options->firstCursor;
            languageKey = true;
            margin_ = rules_.marginWithButtons;
            break;
        case kMessage: languageKey = true; break;
        case kMessageAtOnce: frames_ = 0; break;
        case kNoticeAtOnce:
            frames_ = 0;
            kind = kNotice;
            break;
        case kNoticeDark:
            frames_ = 0;
            shade = kMenuShade;
            break;
        case kList:
            frames_ = 30;
            shade = kNoShade;
            firstItem = 0;
            break;
        default: break;
    }
    addButtons();
    early_.cursor = std::max(firstItem, 0);  // 0x49bf8e
    boxFade.put(0xff);
    if (how == Ask::Opened) {
        boxFade.rise(frames_, engine_.motionRules);
        shadeFade.rise(frames_, engine_.motionRules);
    }
    changed = true;
    itemsNew_ = true;
    all.setCurrent(before);
    return true;
}

ItemSelect::Caption Dialog::captionOf(const LanguageStrings& text, int size, const DialogRules::Ink& ink) const {
    ItemSelect::Caption caption;
    caption.text = text;
    caption.size.fill(size);
    caption.colour = ink.colour;
    caption.style = ink.style;
    caption.backColour = ink.back;
    return caption;
}

// The buttons of a question and of a kButton. Kanon.exe 0x1401b6a90, CARTAGRA.exe 0x1402172f0, LUNARiA.exe 0x1401b39e0, AIR.exe
// 0x1401baa30.
void Dialog::addButtons() {
    const auto add = [&](int x, FixedText caption) {
        Page* page = lastPage();
        if (!page || (page->layout.arrangement != ItemSelect::kFree && page->count == page->layout.rows * page->layout.columns)) page = &list.addPage();
        const ItemCut size{0, 0, static_cast<int16_t>(buttonWidth), static_cast<int16_t>(rules_.buttonHeight)};
        Item& item = page->add(x, 0, nullptr, size);
        item.choice.value = item.choice.value2 = kUnset;
        item.caption = captionOf(fixedText(caption), rules_.buttonTextSize, rules_.button);
    };
    if (kind == kQuestion || kind == kQuestion1) {
        add(0, FixedText::Yes);
        add(buttonStep, FixedText::No);
    } else if (kind == kButton) {
        add(0, FixedText::Close);
    } else {
        return;
    }
    changed = true;
    slideX = slideY = 0.0f;
}

void Dialog::addButton(const LanguageStrings& caption) {
    const LanguageStrings& no = fixedText(FixedText::No);
    const auto in = [](const LanguageStrings& texts, int language) -> const std::u16string& {
        return texts[static_cast<size_t>(languageWithText(texts, language))];
    };
    const int language = static_cast<int>(engine_.language);
    // A long word makes its button wider.
    const TextFont* font = engine_.fonts->find(rules_.buttonTextSize);
    int wide = buttonWidth;
    if (font) wide = std::max(wide, engine_.fonts->width(*font, static_cast<float>(rules_.buttonTextSize), in(caption, language)) + rules_.buttonTextSize);
    int x = 0, number = 0;
    if (!list.pages.empty())
        for (const Item& item : list.pages.front()->items) {
            x += (static_cast<int>(item.width) - buttonWidth) + buttonStep;
            ++number;
        }
    // With "the cursor begins on no" it begins there. (The exe compares the Japanese word with the one of the present language,
    // 0x1400569a0, and it is always the third dialog's cursor that moves.)
    if (engine_.options->firstCursor == 1 && in(caption, 0) == in(no, language)) engine_.dialog3().firstItem = number;

    Page* page = lastPage();
    if (!page || (page->layout.arrangement != ItemSelect::kFree && page->count == page->layout.rows * page->layout.columns)) page = &list.addPage();
    const ItemCut size{0, 0, static_cast<int16_t>(wide), static_cast<int16_t>(rules_.buttonHeight)};
    Item& item = page->add(static_cast<int16_t>(x), 0, nullptr, size);
    item.caption = captionOf(caption, rules_.buttonTextSize, rules_.button);
    item.alpha.put(0xff);
    item.greyAlpha.put(kGreyAlpha);
    changed = true;
    itemsNew_ = true;
}

// ---- the text -------------------------------------------------------------------------------------------------------

// Kanon.exe 0x1401b73a0, CARTAGRA.exe 0x140218560, LUNARiA.exe 0x1401b4310, AIR.exe 0x1401bbcf0. The number of lines, or of
// choices.
// CARTAGRA.exe also gives its texts two tables of 1024 places (+0xb630, +0xb6a0; cText +0x588 and +0x730: objects inside a text
// and the names for "{name}"). They stay empty: only the constructor 0x140213b30, this and slot 26 (0x140216f00, which empties
// them) ever take their address, so they aren't ported.
int Dialog::setText(const LanguageStrings& text) {
    TaskList& all = tasks();
    FiberTask* const before = all.current();
    all.setCurrent(this);
    prepareTexts();
    int lines = 0;
    if (kind == kList) {
        lines = setChoices(text);
    } else {
        for (int language = 0; language < languageCount(engine_.game); ++language) {
            Text& into = texts_[language];
            const int from = languageWithText(text, language);
            std::u16string words = text[static_cast<size_t>(from)];
            into.language = from;
            // English quotes stand lower in the games' fonts than these two.
            if (from == 1)
                for (char16_t& c : words) {
                    if (c == u'\u201c') c = u'\u275d';
                    if (c == u'\u201d') c = u'\u275e';
                }
            const int count = variable_ == 0 ? into.setRawText(words, -1) : into.setText(words, -1);
            if (language == 0) lines = count;
        }
        openedAt = engine_.clock->counter();
    }
    all.setCurrent(before);
    return lines;
}

namespace {

// Takes the text up to the next line break, and the break: CR, LF, or one behind the other. Kanon.exe 0x1401b73a0.
std::u16string_view takeLine(std::u16string_view& rest) {
    const size_t end = std::min(rest.find_first_of(u"\r\n"), rest.size());
    const std::u16string_view line = rest.substr(0, end);
    size_t next = end;
    if (next < rest.size()) {
        const char16_t first = rest[next++];
        if (next < rest.size() && rest[next] == (first == u'\r' ? u'\n' : u'\r')) ++next;
    }
    rest.remove_prefix(next);
    return line;
}

}  // namespace

int Dialog::setChoices(const LanguageStrings& text) {
    int rows = 0;
    for (int room = height; rules_.choiceHeight <= room; room -= rules_.choiceStep) ++rows;
    Page& page = list.addPage();
    page.standInRows(rows, listWidth_, rules_.choiceHeight, rules_.listWidth, rules_.choiceStep);

    std::array<std::u16string_view, kMostLanguages> rest;
    for (int i = 0; i < languageCount(engine_.game); ++i) rest[static_cast<size_t>(i)] = text[static_cast<size_t>(languageWithText(text, i))];
    while (!rest[0].empty()) {
        // An empty line is left out, and the next language's takes its place (exe).
        LanguageStrings words;
        size_t used = 0;
        for (std::u16string_view& each : rest) {
            const std::u16string_view line = takeLine(each);
            if (!line.empty()) words[used++] = line;
        }
        Item& item = page.add(kUnset, kUnset, nullptr);
        item.caption = captionOf(words, rules_.choiceTextSize, rules_.choice);
        item.caption.spacing = rules_.letterSpacing;
        // Only the script's own lists give a variable: their texts have its variables in them, and are UTF-16.
        if (variable_ != 0) {
            item.caption.font = &static_cast<ScriptVm&>(engine_.script().context());
            item.caption.utf16.fill(true);
        }
        item.alpha.put(0xff);
        item.greyAlpha.put(kGreyAlpha);
        if (rules_.choiceTouch) {
            item.touchX = 154.0f;
            item.touchY = 0.0f;
            item.touchW = static_cast<float>(rules_.listWidth - 308);
            item.touchH = static_cast<float>(rules_.choiceHeight);
            item.circle = {};
        }
    }
    return page.count;
}

// Kanon.exe 0x1401b8ca0, CARTAGRA.exe 0x14021a0c0, LUNARiA.exe 0x1401b5bd0, AIR.exe 0x1401bd390.
void Dialog::prepareTexts() {
    dropTexts();
    for (int language = 0; language < languageCount(engine_.game); ++language) {
        const size_t l = static_cast<size_t>(language);
        Text& text = texts_[language];
        text.noAutoLink = true;
        text.create(textWidth_, kTextLines, kTextLetters, 0);
        text.baseSize = rules_.textSize[l];
        text.baseSpacing = rules_.letterSpacing[l];
        text.lineSpacing = rules_.lineSpacing[l];
        // Kanon.exe 0x1401b94a0, CARTAGRA.exe 0x14021aaf0.
        DialogRules::Ink ink = rules_.text;
        if (rules_.coolText != 0 && cool()) ink.colour = rules_.coolText;
        text.baseColour = ink.colour;
        if (ink.style == 1) text.setStyle(Text::kShadow, ink.back, -2);
        if (ink.style == 2) text.setStyle(ink.back >> 24 != 0 ? Text::kOutline : Text::kPlain, ink.back);
        if (ink.style == 3) text.setStyle(Text::kWideOutline, ink.back);
        if (ink.style == 4) text.setStyle(Text::kWiderOutline, ink.back);
        text.tabKeepsWords = true;
        text.trimTail = false;
        if (kind == kMessage3) kind = kMessage;
        shownKind_ = kind;
        if (kind == kList) {
            text.baseColour = engine_.style->messageColor;
            text.baseSize = rules_.choiceTextSize;
            text.lineSpacing = listStep_ - rules_.choiceTextSize;
        }
    }
    changed = true;
    list.waitAfter = list.waitAfterTouch = kWaitAfter;
    list.hoverOnly = 1;
}

void Dialog::dropTexts() {
    for (int language = 0; language < languageCount(engine_.game); ++language) texts_[language].unlink();
    languageKey = false;
}

void Dialog::dropBox() {
    if (boxFade.state != Fader<int>::Off && (boxFade.state != Fader<int>::Rising || boxFade.delay == 0.0f)) boxFade.switchOff();
    boxFade.put(0);
}

// ---- its turn in a frame --------------------------------------------------------------------------------------------

// Kanon.exe 0x1401b39a0, CARTAGRA.exe 0x140214470, LUNARiA.exe 0x1401b0d40, AIR.exe 0x1401b78a0. (They also bring back the
// window if it was fading out.)
void Dialog::onStart() {
    Input& input = *engine_.input;
    answer = -1;
    cancelAsked = false;
    input.pointers.use(0);
    if (which_ == Which::Dialog) rule(TaskRule::NoSkipping) = true;
    takesInput = true;
    tasks().findActive();
    if (firstItem < 0) firstItem = kind > 1 ? 0 : -1;
    leaving = fadingOut = false;
    input.keys.used |= (input.keys.of(Action::JumpForward) | input.keys.of(Action::JumpBackward)) & input.keys.held;
    shadeFade.skips = boxFade.skips = false;
    shadeFade.holdsWhileRestoring = boxFade.holdsWhileRestoring = false;
    rule(TaskRule::HoldsScene) = false;
    early_ = {};
    early_.pulse = engine_.clock->counter() - 30.0;  // 0x49a190
}

// Kanon.exe 0x1401b3ae0, CARTAGRA.exe 0x1402145b0, LUNARiA.exe 0x1401b0e60, AIR.exe 0x1401b79e0.
void Dialog::beforeFibers() {
    if (hasFocus() && languageKey) engine_.languageIndicator().nextLanguage();
    if (rules_.early) {  // 0x49a2c0
        if (which_ == Which::Dialog3) engine_.input->useEverything();
        return;
    }
    if (which_ == Which::Dialog3) {
        // Nobody else gets any input while it is open, so it takes its own before the others run.
        engine_.input->freeEverything();
        list.run();
        engine_.input->useEverything();
    }
}

void Dialog::answered(int number) {
    answer = number;
    if (variable_ > 0) engine_.script().setVariable(variable_, number);
}

ItemSelect::Box Dialog::choicesBox() {
    Page* page = lastPage();
    return page ? page->bounds() : ItemSelect::Box{};
}

bool Dialog::slidesWithMouse() {
    Page* page = list.pageAt(list.page);
    return rules_.slideMovesMouse && (slideX != 0.0f || slideY != 0.0f) && page && page->count != 0 && engine_.options->snapPointer != 0;
}

namespace {

// Where the box begins: text and buttons in the middle of the screen, or choices at its bottom. In Kanon.exe 0x1401b3c00 and
// 0x1401b5910.
float topOfBox(const DialogRules& rules, bool atBottom, bool hasList, int middleY, int textHeight, const ItemSelect::Box& buttons) {
    if (rules.gapAlways) {
        if (atBottom) return static_cast<float>(rules.choiceBottom - buttons.h);
        return static_cast<float>(middleY - (textHeight + buttons.h + rules.gap) / 2);
    }
    float y = static_cast<float>(middleY) - static_cast<float>(textHeight) * 0.5f;
    if (!hasList) return y;
    y -= static_cast<float>(buttons.h + (textHeight != 0 ? rules.gap + rules.textLower : 0)) * 0.5f;
    if (atBottom) y = static_cast<float>(rules.choiceBottom - buttons.h);
    return y;
}

}  // namespace

// The list is put where it will come to rest, so that the mouse can go there before it does.
void Dialog::placeList() {
    Page& page = *list.pageAt(list.page);
    const int height = text().textHeight();
    const ItemSelect::Box buttons = page.bounds();
    const float y = topOfBox(rules_, kind == kList && engine_.options->choicePlace == 1, !list.pages.empty(), middleY_ + lower, height, buttons);
    list.x = middleX_ - buttons.w / 2;
    list.y = static_cast<int>(static_cast<float>(height != 0 ? height + rules_.gap : 0) + y);
    page.place();
    list.flags = 9;
}

// What it does with the input of a frame.
enum class Dialog::Turn { GoOn, Again, Close };

// Kanon.exe 0x1401b3c00, CARTAGRA.exe 0x1402146d0, LUNARiA.exe 0x1401b0f80, AIR.exe 0x1401b7b00.
void Dialog::main() {
    if (rules_.early) return mainEarly();
    Input& input = *engine_.input;
    leaving = fadingOut = false;
    const int cursorMode = input.mouse.cursorMode;
    placed_ = false;
    const auto mouseToMiddle = [&] {
        if (Page* page = lastPage()) {
            page->mouseFollows = 1;
            page->mouseX = page->mouseY = kNaN;
        }
        placed_ = true;
    };
    if (list.pageCount() != 0) {
        if (slideX == 0.0f && slideY == 0.0f) mouseToMiddle();
        list.setCursor(std::max(firstItem, 0));
        list.start();
        if (slidesWithMouse()) placeList();
    }
    bool arriving = true;
    for (;;) {
        // The glow under the cursor begins when the box is there.
        if (boxFade.moving(engine_))
            if (Page* page = list.pageAt(list.page)) page->cursor.since = engine_.clock->counter() - static_cast<double>(-list.glowLead);
        if (shadeFade.moving(engine_)) {
            list.flags = slidesWithMouse() ? 9 : 1;
        } else {
            if (arriving && slidesWithMouse()) list.pageAt(list.page)->putMouseOnCursor(false);
            arriving = false;
            if (input.device == Device::Mouse) list.mouseCounts = true;
            list.flags = 0;
            if (!placed_) {
                if (input.device == Device::Mouse) list.setCursor(std::max(firstItem, 0));
                mouseToMiddle();
            }
        }
        if (which_ == Which::Dialog3) input.freeEverything();
        Turn turn = Turn::GoOn;
        if (hasFocus() && (which_ != Which::Dialog2 || !engine_.messageWin().windowHidden())) {
            turn = useInput();
            if (turn == Turn::GoOn && which_ == Which::Dialog3) input.useEverything();
        }
        if (turn == Turn::Close) break;
        if (turn == Turn::GoOn && closesAfter >= 0 && engine_.clock->counter() - openedAt >= static_cast<double>(closesAfter)) break;
        Fiber::yield();
    }
    close(cursorMode);
}

Dialog::Turn Dialog::useInput() {
    if (kind == kNotice || kind == kNoticeDark) return Turn::GoOn;
    Input& input = *engine_.input;
    const bool message = kind == kMessage || kind == kMessageAtOnce;
    if (!list.pages.empty()) {
        list.run();
        Page* page = list.pageAt(list.page);
        const int last = page ? page->count : 0;
        if (list.decided != ItemSelect::kNothing) {
            changed = true;
            answered(message ? 1 : list.cursorItem() + 1);
            // After a yes it goes on to the other side, after a no it goes back.
            if (((kind == kQuestion || kind == kQuestion1) && answer != last) || kind == kList) {
                slideX = -slideX;
                slideY = 0.0f;
            }
            if (kind == kQuestion && fromBelow && answer == last) slideY = static_cast<float>(height);
            return Turn::Close;
        }
        // The keys Y and N choose the first or the second of two buttons, at once and without a sound: the list takes the
        // choice in the next frame. (Not while the box still appears: the list takes nothing then, and the exe, which doesn't ask,
        // would wait for it for ever.)
        if (rules_.yesNoKeys && !boxFade.moving(engine_) && (kind == kQuestion || kind == kQuestion1) && last == 2) {
            const int key = yesOrNo();
            if (key >= 0) {
                list.setCursor(key);
                list.decided = ItemSelect::kBlocked;
                return Turn::Again;
            }
        }
    }
    if (input.keys.isPressed(kCancelKeys) && !noCancelKey) cancelAsked = true;
    if (downCancels && input.keys.isPressed(bit(Key::Down)) && !noCancelKey) cancelAsked = true;
    if ((kind != kList || variable_ != 0) && wantsToCancel()) {
        cancel();
        return Turn::Close;
    }
    if (!list.pages.empty() || boxFade.moving(engine_)) return Turn::GoOn;
    const bool decided = !input.pointers.down() && input.keys.isPressed(bit(Key::Decide));
    if (!decided && !(message && input.pointers.tapped())) return Turn::GoOn;
    if (!silent) engine_.sound->system().play({.id = message ? 2 : 5, .mode = -1});
    if (message) answered(1);
    return Turn::Close;
}

// The keys Y and N of the keyboard's own table: Kanon.exe 0x1401b43ab (0x141074051 newly pressed and 0x141074251 not used)
// and 0x1401b4411 (0x141074046, 0x141074246); Y is asked first. LUNARiA.exe and AIR.exe alike, CARTAGRA.exe has no such keys.
int Dialog::yesOrNo() const {
    const Keys& keys = engine_.input->keys;
    if (keys.codePressed(Keys::kCodeY)) return 0;
    if (keys.codePressed(Keys::kCodeN)) return 1;
    return -1;
}

// The cancel key, the way back the box came from (a flick, Q and E, the mouse's side buttons), or the right mouse button.
bool Dialog::wantsToCancel() {
    const Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    if (cancelAsked) return true;
    if (slideX < 0.0f && pointers.flicksLeft()) return true;
    if (slideX > 0.0f && pointers.flicksRight()) return true;
    const int reversed = engine_.options->swipeReversed;
    const auto back = [&] { return input.keys.isPressed(bit(Key::Q)) || input.mouse.back.clicked(); };
    const auto forward = [&] { return input.keys.isPressed(bit(Key::E)) || input.mouse.forward.clicked(); };
    if (reversed == 0 && ((slideX < 0.0f && back()) || (slideX > 0.0f && forward()))) return true;
    if (reversed == 1 && ((slideX > 0.0f && back()) || (slideX < 0.0f && forward()))) return true;
    if (slideY < 0.0f && pointers.flicksUp()) return true;
    if ((fromBelow || slideY > 0.0f) && pointers.flicksDown()) return true;
    return input.mouse.right.clicked() && rightClickCancels;
}

void Dialog::cancel() {
    Input& input = *engine_.input;
    changed = true;
    for (const auto& page : list.pages) page->cursor.fresh = true;
    while (shadeFade.moving(engine_)) Fiber::yield();
    if (fromBelow) slideY = static_cast<float>(height);
    input.keys.used |= input.keys.held & kCancelKeys;
    if (!silent) engine_.sound->system().play({.id = 2, .mode = -1});
    list.stop();
    answered(0);
}

void Dialog::close(int cursorMode) {
    leaving = true;
    while (list.running || list.inCallback) Fiber::yield();
    while (staysAnswered) Fiber::yield();
    fadingOut = true;
    rule(TaskRule::NoSkipping) = false;
    if (boxFade.state == Fader<int>::Off || (boxFade.state == Fader<int>::Rising && boxFade.delay != 0.0f)) {
        dropBox();
    } else {
        if (boxFade.moving(engine_)) boxFade.put(boxFade.now(engine_));
        boxFade.fall(frames_, engine_.motionRules);
        shadeFade.fall(frames_, engine_.motionRules);
    }
    while (boxFade.moving(engine_)) Fiber::yield();
    firstItem = closesAfter = -1;
    takesInput = false;
    tasks().findActive();
    dropTexts();
    shadeFade.put(0);
    resetOptions();
    if (cursorMode == 2) engine_.input->setCursor(2);
}

// What a caller may set for one question.
void Dialog::resetOptions() {
    reserved4234 = false;
    alwaysCool = neverCool = false;  // KOUSAI_TOSHI.exe 0x1401faae0
    rightClickCancels = true;
    fromBelow = downCancels = noCancelKey = false;
}

// Kanon.exe 0x1401b6690, CARTAGRA.exe 0x140216e50, LUNARiA.exe 0x1401b35e0, AIR.exe 0x1401ba630.
void Dialog::onEnd() {
    if (replacing_) return;
    firstItem = -1;
    takesInput = false;
    tasks().findActive();
    dropBox();
    dropTexts();
    answer = -1;
    shadeFade.put(0);
    shadeFade.reset();
    staysAnswered = false;
    resetOptions();
}

// Kanon.exe 0x1401b6740, CARTAGRA.exe 0x140216f00, LUNARiA.exe 0x1401b3690, AIR.exe 0x1401ba6e0.
void Dialog::resetFields() {
    listWidth_ = rules_.listWidth;
    listStep_ = rules_.choiceStep;
    textWidth_ = rules_.textWidth;
    // The exe only takes the renders out of its lists. Letting go of their memory is the same to see: they are drawn anew.
    merged_.release();
    contents_.release();
    mask_.release();
    drawn_ = {};
    list.unlink();
    staysAnswered = false;
    // The script stood still for the answer.
    if (variable_ != 0) engine_.script().context().notAtEnd = true;
    variable_ = 0;
    shadeFade.put(0);
}

// ---- drawing --------------------------------------------------------------------------------------------------------

// Kanon.exe 0x1401b5910, CARTAGRA.exe 0x140216200, LUNARiA.exe 0x1401b2950, AIR.exe 0x1401b9830.
void Dialog::prepareDraw() {
    if (itemsNew_) {
        itemsNew_ = false;
        if (Page* page = lastPage())
            for (Item& item : page->items) {
                if (kind == kList) item.draw = [this](Item& one, Cursor& cursor) { drawChoice(one, cursor); };
                else item.draw = [this](Item& one, Cursor& cursor) { drawButton(one, cursor); };
            }
        // The list doesn't run there, and only draws (0x49b3e0).
        if (rules_.early) list.enter();
    }
    shadeFade.stepsWhenAsked = false;
    shadeFade.step(engine_.motion, engine_.motionRules);
    const ItemSelect::Box buttons = choicesBox();
    const bool hasList = !list.pages.empty();
    const int textHeight = text().textHeight();
    boxX_ = middleX_;
    float y = topOfBox(rules_, kind == kList && engine_.options->choicePlace == 1, hasList, middleY_ + lower, textHeight, buttons);
    const float length = shadeFade.edgeLength;
    if (length != 0.0f) {
        const float way = fadingOut ? shadeFade.edgeElapsed : length - shadeFade.edgeElapsed;
        boxX_ = static_cast<int>((static_cast<float>(static_cast<int>(slideX)) * way) / length + static_cast<float>(boxX_));
        y += (static_cast<float>(static_cast<int>(slideY)) * way) / length;
    }
    int wide = text().widest;
    if (hasList) {
        list.x = boxX_ - buttons.w / 2;
        list.y = static_cast<int>(static_cast<float>(textHeight != 0 ? textHeight + rules_.gap : 0) + y);
        wide = std::max(wide, buttons.w);
    }
    boxX_ -= wide / 2;
    boxY_ = static_cast<int>(y);
    if (rules_.buttonsLift && hasList) boxY_ += 8;

    boxFade.stepsWhenAsked = false;
    boxFade.step(engine_.motion, engine_.motionRules);
    if (boxFade.value() == 0) return;
    const Box now{boxX_, boxY_, wide, textHeight + (buttons.h != 0 ? margin_ : 0) + buttons.h};
    const bool same = now == drawn_;
    if (!changed) {
        const Page* page = list.pageAt(list.page);
        const bool still = !page || page->cursor.waits == 0.0f;
        if (still && !boxFade.busy() && same && !alwaysMerged()) return;
        if (kind != kList && same) return;
    }
    if (!rules_.fadesAsPicture) {
        changed = false;
        drawn_ = now;
        return;
    }
    // The box is drawn into a picture, and its shape into another one, which lets the first fade as a whole.
    Canvas& canvas = *engine_.canvas;
    const auto black = [&] { canvas.fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), kBlack, kModeNormal); };
    mask_.begin();
    black();
    if (kind != kList) {
        drawFrame(now, 0xff, true);
    } else if (Page* page = lastPage()) {
        for (Item& item : page->items) drawChoiceMask(item, page->cursor);
    }
    mask_.end();
    contents_.begin();
    black();
    intoPicture_ = true;
    drawBox(0xff);
    intoPicture_ = false;
    contents_.end();
    merged_.begin();
    black();
    contents_.params.mode = kModeOpaque;
    contents_.drawPlain();
    merged_.end();
    changed = false;
    drawn_ = now;
}

// Kanon.exe 0x1401b5540, CARTAGRA.exe 0x140215e00, LUNARiA.exe 0x1401b2550, AIR.exe 0x1401b9430.
void Dialog::draw(DrawStep step) {
    const DrawStep own = which_ == Which::Dialog ? DrawStep::Popup : which_ == Which::Dialog2 ? DrawStep::Message : DrawStep::Overlay;
    // Dialog2 leaves the picture a menu takes of the scene alone (0x1414ccf2c, CARTAGRA.exe 0x14164804c); with the window
    // hidden only its box stays away (drawBox()).
    if (step != own || (which_ == Which::Dialog2 && engine_.images->framesStandStill)) return;
    const int alpha = boxFade.now(engine_);
    if (alpha == 0) return;
    const auto cover = [&](uint32_t colour) {
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), colour, kModeNormal);
    };
    if (shade == kOwnShade) {
        const int strength = shadeFade.now(engine_);
        if (strength != 0) cover(withAlpha(shadeColour, static_cast<int>(shadeColour >> 24) * strength / 0xff));
    } else if (shade == kMenuShade) {
        // Not over the shade the menus have by now.
        const Fader<int>& menus = engine_.app().menuShade();
        const uint32_t colour = rules_.noticeShade != 0 && kind == kNoticeDark ? rules_.noticeShade : engine_.style->pageShade;
        if (menus.state == Fader<int>::Off || (menus.state == Fader<int>::Rising && menus.delay != 0.0f))
            cover(withAlpha(colour, std::min(static_cast<int>(colour >> 24) * alpha / 0xff, 0xff)));
    }
    if (rules_.shadow) drawShadow(alpha);
    if (merged_.filled() && mask_.filled() && (boxFade.busy() || alwaysMerged())) {
        const uint32_t colour = withAlpha(kWhite, std::min(alpha, 0xff));
        engine_.images->effects->drawMasked(merged_.view(), {colour, colour, colour, colour}, mask_.view(), MaskKind::Below, MergedPicture{});
    } else {
        // (Kanon.exe 0x1401b6390 is called before this in both branches: it asks the list for its box and does nothing with it.)
        drawBox(alpha);
    }
}

// The box's size without its frame, as the frame and the shadow take it.
Dialog::Box Dialog::boxNow() {
    const ItemSelect::Box buttons = choicesBox();
    return {boxX_, boxY_, std::max(text().widest, buttons.w), text().textHeight() + (buttons.h != 0 ? margin_ : 0) + buttons.h};
}

// Kanon.exe 0x1401b6420, CARTAGRA.exe 0x140216be0, LUNARiA.exe 0x1401b3370, AIR.exe 0x1401ba3c0.
void Dialog::drawBox(int alpha) {
    if (which_ == Which::Dialog2 && engine_.messageWin().windowHidden()) return;
    Text& words = text();
    const int widest = words.widest;
    const Box box = boxNow();
    words.width = widest;
    if (shade == kOwnShade || shade == kMenuShade) {
        drawFrame(box, alpha, false);
        words.x = box.x + (box.w - widest) / 2;
        words.y = box.y + (list.pages.empty() ? 0 : rules_.textLower);
        words.draw(-alpha);
    }
    list.draw(alpha);
}

Dialog::Box Dialog::framed(Box box) const {
    const int wider = box.w < rules_.narrow ? rules_.widening * 2 : box.w < rules_.medium ? rules_.widening : 0;
    box.x -= wider + rules_.reach;
    box.w += (wider + rules_.reach) * 2;
    box.y -= 1 + margin_;
    box.h += margin_ * 2;
    if (margin_ == rules_.marginWithButtons) ++box.h;
    if (rules_.buttonsLift && !list.pages.empty()) box.h -= 16;
    return box;
}

// `mask`: its shape alone, in white. Kanon.exe 0x1402fa320, LUNARiA.exe 0x1402f3c40 (which makes it white with a table of tone
// curves), AIR.exe 0x1402f9200, CARTAGRA.exe 0x14035dcc0 and 0x14035e230.
void Dialog::drawFrame(const Box& inside, int alpha, bool mask) {
    if (rules_.look == DialogRules::Look::Glass) return drawGlassFrame(inside, alpha);
    if (rules_.look == DialogRules::Look::Stretched) return drawStretchedFrame(inside, alpha, mask);
    const Box box = framed(inside);
    if (rules_.look == DialogRules::Look::Sheet) return drawSheetFrame(box, alpha, mask);
    if (rules_.look == DialogRules::Look::Bands) return drawBandsFrame(box, alpha, mask);
    if (rules_.look == DialogRules::Look::Plain) {
        const float x = static_cast<float>(box.x), y = static_cast<float>(box.y), w = static_cast<float>(box.w), h = static_cast<float>(box.h);
        Parts& parts = *engine_.parts;
        const auto part = [alpha](uint32_t colour) { return withAlpha(colour, static_cast<int>(colour >> 24) * std::min(alpha, 0xff) / 0xff); };
        if (mask) {
            parts.frame(0, x, y, w, h, 1, kWhite);
            return;
        }
        if (rules_.plain.box != 0) {
            parts.frame(0, x, y, w, h, 1, part(rules_.plain.box));
        } else if (frame_ && frame_->hasPicture()) {
            frame_->setSource(0.0f, 0.0f, static_cast<float>(frame_->canvasWidth()), static_cast<float>(frame_->canvasHeight()));
            frame_->setSize(box.w, box.h);
            frame_->setPlace(box.x, box.y);
            frame_->drawPlain(alpha * 0xf0 / 0xff);
        }
        parts.frame(0, x, y, w, h, 3, part(rules_.plain.line));
        return;
    }
    if (rules_.look != DialogRules::Look::Rows) {
        if (!frame_ || !frame_->texture) return;
        const auto& nine = rules_.look == DialogRules::Look::Cells ? kKanonFrame : kLunariaFrame;
        engine_.parts->windowFrame(*frame_->texture, nine, 0, box.x, box.y, box.w, box.h, alpha, mask ? kWhite : 0);
        return;
    }
    const float x = static_cast<float>(box.x), y = static_cast<float>(box.y), w = static_cast<float>(box.w), h = static_cast<float>(box.h);
    Parts& parts = *engine_.parts;
    if (mask) {
        parts.frame(0, x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, 1, 0xe6ffffff);
        parts.frame(0, x, y, w, h, 3, kWhite);
        parts.frame(0, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, 3, kWhite);
        return;
    }
    drawBackground(box, intoPicture_ ? 0xff : alpha * 0xe6 / 0xff);  // 0x140661ef4: the shape has the 0xe6 then
    const uint32_t line = withAlpha(0, std::min(alpha, 0xff));
    parts.frame(0, x, y, w, h, 3, line);
    parts.frame(0, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, 3, line);
}

// CARTAGRA.exe 0x14035dcc0: its left 255 pixels and its upper part as they are, the rest stretched, all cut to the box. (The
// exe draws the box into the depth buffer first; there is nothing left to cut but what is beside it.)
void Dialog::drawBackground(const Box& box, int alpha) {
    if (!frame_ || !frame_->hasPicture()) return;
    constexpr int kCorner = 255, kFoot = 10;
    const int pictureWidth = frame_->canvasWidth(), upper = frame_->canvasHeight() - kFoot;
    const auto piece = [&](int fromX, int fromY, int fromW, int fromH, int atX, int atY, int w, int h) {
        if (w <= 0 || h <= 0) return;
        frame_->setSource(static_cast<float>(fromX), static_cast<float>(fromY), static_cast<float>(fromW), static_cast<float>(fromH));
        frame_->setSize(w, h);
        frame_->setPlace(box.x + atX, box.y + atY);
        frame_->drawPlain(alpha);
    };
    const int left = std::min(kCorner, box.w), top = std::min(upper, box.h);
    const int across = box.w - kCorner, down = box.h - upper;
    piece(0, 0, left, top, 0, 0, left, top);
    piece(kCorner, 0, pictureWidth - kCorner, top, kCorner, 0, across, top);
    piece(0, upper, left, kFoot, 0, upper, left, down);
    piece(kCorner, upper, pictureWidth - kCorner, kFoot, kCorner, upper, across, down);
}

// CARTAGRA.exe 0x140216ac0, 0x14035db80.
void Dialog::drawShadow(int alpha) {
    if (shade != kOwnShade && shade != kMenuShade) return;
    const Box box = framed(boxNow());
    engine_.parts->frame(12, static_cast<float>(box.x), static_cast<float>(box.y), static_cast<float>(box.w), static_cast<float>(box.h), 4,
                         withAlpha(0, std::min(alpha * 0x8c / 0xff, 0xff)));
}

// Kanon.exe 0x1402fa3c0, AIR.exe the same, LUNARiA.exe 0x1402f3d40, CARTAGRA.exe 0x14035e4a0.
void Dialog::drawButton(Item& item, Cursor& cursor) {
    const int alpha = alphaOf(engine_, item);
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y);
    const bool on = under(item, cursor);
    if (rules_.look == DialogRules::Look::Glass) {
        drawGlassButton(item, alpha);
        return;
    } else if (newLook()) {
        const int glow = on ? list.glow(cursor) : -1;
        if (rules_.look == DialogRules::Look::Sheet) drawSheetButton(item, alpha, glow);
        else if (rules_.look == DialogRules::Look::Bands) drawBandsButton(item, alpha, glow);
        else drawRingsButton(item, alpha, glow);
    } else if (rules_.look == DialogRules::Look::Plain) {
        const float fx = static_cast<float>(x), fy = static_cast<float>(y + 4), w = item.width, h = item.height - 8.0f;
        Parts& parts = *engine_.parts;
        parts.frame(8, fx, fy, w, h, 1, withAlpha(rules_.plain.button, alpha));
        if (on) parts.frame(8, fx, fy, w, h, 1, withAlpha(rules_.plain.over, (0xa0 + list.glow(cursor) * 0x5f / 0xff) * alpha / 0xff));
        parts.frame(8, fx, fy, w, h, 6, withAlpha(on ? rules_.plain.overLine : rules_.plain.buttonLine, alpha));
    } else if (rules_.look == DialogRules::Look::Rows) {
        if (buttons_ && buttons_->hasPicture()) {
            const int row = buttons_->canvasHeight() / 3, wide = buttons_->canvasWidth();
            const auto draw = [&](int number, int strength) {
                buttons_->drawStrip(strength, static_cast<float>(x - 0x20), static_cast<float>(y - 0x1a), 0.0f, static_cast<float>(number * row), wide, row);
            };
            draw(on ? 1 : 0, alpha);
            if (on) draw(2, list.glow(cursor) * alpha / 0xff);
        }
    } else if (buttons_ && buttons_->texture) {
        Parts& parts = *engine_.parts;
        const TextureRef& picture = *buttons_->texture;
        const int w = static_cast<int>(item.width);
        if (rules_.look == DialogRules::Look::Cells) {
            const int h = rules_.buttonHeight;
            if (on) {
                parts.windowFrame(picture, kKanonOver, 0, x, y, w, h, alpha);
                parts.windowFrame(picture, kKanonButton, 0, x, y, w, h, static_cast<int>(static_cast<float>(list.glow(cursor) * alpha) / 255.0f * 0.4f));
                parts.windowFrame(picture, kKanonOnTop, 0, x, y, w, h, alpha);
            } else {
                parts.windowFrame(picture, kKanonButton, 0, x, y, w, h, alpha);
            }
        } else {
            const int h = static_cast<int>(item.height) - 8;
            // LUNARiA.exe 0x1402f3df2: the button itself stands under the glow, too, which goes down to nothing.
            parts.windowFrame(picture, kLunariaButton, 0, x, y + 4, w, h, alpha);
            if (on) {  // 0x1402f3e4a, 0x1402f3e6e
                parts.windowFrame(picture, kLunariaGlow, 0, x, y + 4, w, h, list.glow(cursor) * alpha / 0xff);
                parts.windowFrame(picture, kLunariaOver, 0, x, y + 4, w, h, alpha);
            }
        }
    }
    list.drawCaption(item, item.caption);
}

// ---- choices

// How wide Kanon.exe and AIR.exe draw all of them: the longest text and some room. In 0x1402fa540 and 0x1402fab50.
int Dialog::choiceWidth(Page& page) {
    int wide = 0x28c;
    const TextFont* font = engine_.fonts->find(0x20);
    if (!font) return wide;
    for (const Item& item : page.items) {
        const auto& words = item.caption.text;
        const std::u16string& shown = words[static_cast<size_t>(languageWithText(words, static_cast<int>(engine_.language)))];
        wide = std::max(wide, engine_.fonts->width(*font, 32.0f, shown) + 0xc0);
    }
    return wide;
}

// A row of the picture of the choices, its left end and its right end moved together to `wide`.
void Dialog::drawChoiceRow(Image& picture, int left, int y, int wide, int row, int alpha) {
    const int high = picture.canvasHeight() / 3, end = 0x40;
    const float v = static_cast<float>(row * high), w = static_cast<float>(wide - end), h = static_cast<float>(high);
    picture.setSource(0.0f, v, w, h);
    picture.setPlace(left, y);
    picture.drawPlain(alpha);
    // (As wide as the other half: what lies beside the picture is as its last column, which shows nothing.)
    picture.setSource(static_cast<float>(width - end), v, w, h);
    picture.setPlace(left + wide - end, y);
    picture.drawPlain(alpha);
}

// Kanon.exe 0x1402fa540, AIR.exe the same, LUNARiA.exe 0x1402f3ea0, CARTAGRA.exe 0x14035e6c0.
void Dialog::drawChoice(Item& item, Cursor& cursor) {
    const int alpha = alphaOf(engine_, item);
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y);
    const bool on = under(item, cursor), there = choices_ && choices_->hasPicture();
    const auto glow = [&] { return list.glow(cursor) * alpha / 0xff; };
    if (rules_.look == DialogRules::Look::Glass) {
        drawGlassChoice(item, alpha);
    } else if (newLook()) {
        drawNewChoice(item, alpha, on ? list.glow(cursor) : -1, false);
    } else if (rules_.look == DialogRules::Look::Cells && there) {
        const int wide = choiceWidth(*lastPage()), left = (width - wide) / 2;
        item.touchX = static_cast<float>(left - 8);
        item.touchY = 0.0f;
        item.touchW = static_cast<float>(wide + 0x10);
        item.touchH = static_cast<float>(choices_->canvasHeight() / 3);
        item.circle = {};
        drawChoiceRow(*choices_, left, y, wide, on ? 1 : 0, alpha);
        if (on) drawChoiceRow(*choices_, left, y, wide, 2, glow());
    } else if (rules_.look == DialogRules::Look::Glow && there) {
        choices_->drawStrip(alpha, 0.0f, static_cast<float>(y - 0x2c), 0.0f, 0.0f, 0x780, 0xb2);
        if (on) choices_->drawStrip(glow(), 0.0f, static_cast<float>(y - 0x2c), 0.0f, 178.0f, 0x780, 0xb2);
    } else if (rules_.look == DialogRules::Look::Plain && there) {
        const int high = rules_.plain.choiceRow, up = (high - static_cast<int>(item.height)) / 2;
        choices_->drawStrip(alpha, 0.0f, static_cast<float>(y - up), 0.0f, 0.0f, width, high);
        if (on) choices_->drawStrip(glow(), 0.0f, static_cast<float>(y - up), 0.0f, static_cast<float>(high), width, high);
    } else if (rules_.look == DialogRules::Look::Plain) {
        Parts& parts = *engine_.parts;
        parts.frame(8, item.x, item.y, item.width, item.height, 1, withAlpha(rules_.plain.button, alpha * 0xe0 / 0xff));
        if (on) parts.frame(8, item.x, item.y, item.width, item.height, 1, withAlpha(rules_.plain.over, glow()));
        parts.frame(8, item.x, item.y, item.width, item.height, 6, withAlpha(on ? rules_.plain.overLine : rules_.plain.buttonLine, alpha));
    } else if (rules_.look == DialogRules::Look::Rows && there) {
        drawChoiceOfRows(item, on ? 1 : 0, alpha);
        if (on) {
            choices_->params.mode = kModeAdd;
            drawChoiceOfRows(item, 2, glow());
            choices_->params.mode = kModeNormal;
        }
    } else if (rules_.look == DialogRules::Look::Rows) {
        Parts& parts = *engine_.parts;
        const float fx = static_cast<float>(x), fy = static_cast<float>(y - 4), w = item.width, h = item.height;
        parts.frame(16, fx, fy, w, h, 1, withAlpha(0x4b3c34, std::min(alpha * 0xeb / 0xff, 0xff)));
        parts.frame(16, fx, fy, w, h, 6, withAlpha(0xebebeb, alpha));
        if (on) {
            const int light = glow();
            parts.frameWithMode(kModeAdd, 16, fx, fy, w, h, 1, withAlpha(0xc4a088, light * 30 / 100));
            parts.frameWithMode(kModeAdd, 16, fx, fy, w, h, 7, withAlpha(0xffebe1, light * 20 / 100));
            parts.frameWithMode(kModeAdd, 16, fx, fy, w, h, 8, withAlpha(0xffebe1, light * 40 / 100));
        }
    }
    list.drawCaption(item, item.caption);
}

// CARTAGRA.exe: the picture has 100 pixels more on each side than a choice.
void Dialog::drawChoiceOfRows(const Item& item, int row, int alpha) {
    const int high = choices_->canvasHeight() / 3;
    choices_->drawStrip(alpha, static_cast<float>(static_cast<int>(item.x)), static_cast<float>(static_cast<int>(item.y) - 4), 100.0f,
                        static_cast<float>(row * high), choices_->canvasWidth() - 200, high);
}

// The shape of a choice. Kanon.exe 0x1402fab50, AIR.exe the same, CARTAGRA.exe 0x14035ed40; LUNARiA.exe has it in 0x1401b2950.
void Dialog::drawChoiceMask(Item& item, Cursor& cursor) {
    const bool on = under(item, cursor);
    const int y = static_cast<int>(item.y);
    if (newLook()) return drawNewChoice(item, 0xff, on ? 0xff : -1, true);
    Image* const picture = choicesMask_ ? choicesMask_.get() : choices_.get();
    if (rules_.look == DialogRules::Look::Glow) {
        if (!picture || !picture->hasPicture()) return;
        picture->params.color2 = kWhite;
        picture->drawStrip(0xff, 0.0f, static_cast<float>(y - 0x2c), 0.0f, 0.0f, 0x780, 0xb2);
        picture->params.color2 = 0;
        return;
    }
    if (rules_.look == DialogRules::Look::Plain && picture && picture->hasPicture()) {
        const int high = rules_.plain.choiceRow, up = (high - static_cast<int>(item.height)) / 2;
        picture->params.color2 = kWhite;
        picture->drawStrip(0xff, 0.0f, static_cast<float>(y - up), 0.0f, 0.0f, width, high);
        picture->params.color2 = 0;
        return;
    }
    if (!picture || !picture->hasPicture()) {
        const int radius = rules_.look == DialogRules::Look::Cells ? 30 : 16, up = rules_.look == DialogRules::Look::Cells ? 0 : 4;
        const float x = static_cast<float>(static_cast<int>(item.x)), top = static_cast<float>(y - up);
        const float w = static_cast<float>(static_cast<int>(item.width)), h = static_cast<float>(static_cast<int>(item.height));
        engine_.parts->frame(radius, x, top, w, h, 1, kWhite);
        engine_.parts->frame(radius, x, top, w, h, 6, kWhite);
        return;
    }
    if (rules_.look == DialogRules::Look::Cells) {
        const int wide = choiceWidth(*lastPage()), left = (width - wide) / 2;
        drawChoiceRow(*picture, left, y, wide, on ? 1 : 0, 0xff);
        if (on) drawChoiceRow(*picture, left, y, wide, 2, 0xff);
        return;
    }
    picture->params.color2 = kWhite;
    drawChoiceOfRows(item, on ? 1 : 0, 0xff);
    if (on) drawChoiceOfRows(item, 2, 0xff);
    picture->params.color2 = 0;
}

}  // namespace nyan::luca
