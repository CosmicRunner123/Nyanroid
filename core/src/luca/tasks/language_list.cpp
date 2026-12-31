#include "nyan/luca/tasks/language_list.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/shortcut_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kStrip = 0x34;            // where the window can be pulled down
constexpr int kShade = 0xaa;            // how dark everything behind it gets
constexpr int kShadeFrames = 12;
constexpr int kBeside = 32;             // of the question in its box
constexpr int kTitleRadius = 32;
constexpr int kCloseHint = 0;
constexpr uint64_t kCloseKeys = 0x4000;       // the hint's picture
constexpr uint64_t kClose = 0x4000800004000;  // Escape and the pad's buttons for it
constexpr int kCloseSound = 2, kRefused = 5;  // of SYSSE.PAK

}  // namespace

// Read in Kanon.exe, AIR.exe and LUNARiA.exe: the hint in INIT 0x1402fed70, 0x1402fdd00, 0x1402fb760; the rows, the question's
// sizes and the shade in MAIN 0x1402feee0, 0x1402fde60, 0x1402fb8e0 (edges 0x1404a5bb0, 0x14049d5e0, 0x1404a30f0); a row's
// colours, box and tick in 0x1402fffa0, 0x1402feeb0, 0x1402fca40; the boxes and the window in slot 18.
LanguageListRules languageListRulesFor(LucaGame game) {
    LanguageListRules rules;
    switch (game) {
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x1402e5440, 0x1402e5560, 0x1402e67e0, 0x1402e6d70: LUNARiA.exe's sizes
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x14034eff0, 0x14034f120, 0x140350310, 0x140350950: likewise
            rules.nameSize = 52;
            rules.nameRoom = 150;
            rules.rowHeight = 105;
            rules.rowStep = 111;
            rules.captionEdge = {102, 0, 48, 0};
            rules.radius = 12;
            rules.rowGlow = 0xffffaa64;
            rules.rowGlowMost = 40;
            rules.shineStyle = 9;
            rules.shine = 0xffffaa64;
            rules.shineMost = 200;
            rules.boxSize = 52;
            rules.boxRight = 4;
            rules.boxColour = 0xff808080;
            rules.tickRight = 8;
            rules.tickColour = 0xff72e205;
            rules.titleColour = 0xffdcdcdc;
            rules.titleEdge = 0xc8696969;
            rules.titleBox = 0xc83c3c3c;
            rules.windowSide = 15;
            rules.windowTop = 72;
            rules.windowBelow = 15;
            rules.hintDown = 15;
            rules.hintAbove = 48;
            if (game == LucaGame::Harmonia) {
                rules.tickPicture = 64056;
                rules.titleSize = {48, 48, 48};
                rules.titleLineSpacing = 12;
                rules.window = 0xffc8c8c8;  // 0x14046d870
                rules.line = 0xff808080;    // 0x14046d874
                rules.hintBox = {0xffededed, 0xffededed};
                rules.hintOver = {0x3c000000, 0x3c000000};
                rules.hintGreyBox = {0x28ededed, 0x28ededed};
                rules.hintGreyText = {0x28000000, 0x28000000, 0};
                rules.ownGreyText = true;
                rules.hintLineHeight = 62;
                rules.hintsRaised = false;
                rules.hintAsWide = true;
                rules.hintMayLeaveScreen = false;
                break;
            }
            rules.tickPicture = 63581;
            rules.titleSize = {48, 44, 48};
            rules.titleLineSpacing = 18;
            rules.window = 0xff808080;  // 0x1404ead6c
            rules.line = 0xff505050;    // 0x1404ead88
            rules.hintBox = {0xff505050, 0xff505050};
            rules.hintText = 0;
            rules.hintHighlight = 0;
            rules.hintLineHeight = 57;
            rules.titleUp = 12;
            rules.seesOptions = true;
            rules.note = {ExeImage::kHere | 0x140508c70, ExeImage::kHere | 0x140508c10, ExeImage::kHere | 0x140508ce0};
            break;
        case LucaGame::Cartagra:
            rules.present = false;  // its object 0x1417c5680 is built (0x14001eca0) and let go (0x1404be6f0), never used
            break;
        // Not checked in LOOPERS.exe and SummerPocketsRB.exe, whose code can't be read. guess: LUNARiA.exe's sizes, which are CARTAGRA.exe's
        // (0x140360850, 0x140361a00, 0x140361f70), too: the readable exes for 1920 pixels.
        case LucaGame::SummerPocketsRB:
        case LucaGame::Loopers:
        case LucaGame::Lunaria:
            rules.nameSize = 52;
            rules.nameRoom = 150;
            rules.rowHeight = 105;
            rules.rowStep = 111;
            rules.captionEdge = {102, 0, 48, 0};
            rules.radius = 12;
            rules.rowGlow = 0xffffaa64;
            rules.rowGlowMost = 40;
            rules.shineStyle = 9;
            rules.shine = 0xffffaa64;
            rules.shineMost = 200;
            rules.boxSize = 52;
            rules.boxRight = 4;
            rules.boxColour = 0xff808080;
            rules.tickPicture = 64048;
            rules.tickRight = 8;
            rules.tickColour = 0xff72e205;
            rules.titleSize = {48, 44, 48};
            rules.titleLineSpacing = 18;
            rules.titleColour = 0xffdcdcdc;
            rules.titleEdge = 0xc8696969;
            rules.titleBox = 0xc83c3c3c;
            rules.window = 0xffc8c8c8;
            rules.windowSide = 15;
            rules.windowTop = 72;
            rules.windowBelow = 15;
            rules.hintDown = 15;
            rules.hintAbove = 48;
            rules.line = 0xff808080;
            rules.hintBox = {0xffd7462d, 0xffd7462d};
            rules.hintGreyBox = {0x20ededed, 0x20ededed};
            rules.hintText = 0xffffffff;
            rules.hintGreyText = {0x20000000, 0x20555555, 0};
            rules.ownGreyText = true;
            rules.hintHighlight = 0;
            rules.hintLineHeight = 57;
            rules.hintMayLeaveScreen = false;
            if (game == LucaGame::SummerPocketsRB) {
                // Data: 0x1406dd27c, 0x1406dd288, 0x1406dd280 for LUNARiA.exe's 0x14048027c, 0x140480298, 0x140480290.
                rules.window = 0xbf8b7f00;
                rules.rowGlow = rules.shine = 0xffdacc8d;
                rules.line = 0x00776b00;
                rules.nameColour = 0xffffffff;  // Data: 0x1406dd28c for 0x14048029c
                // guess: no box. The others keep their white in .data behind BGMSelect's colour of the shade (0x1407ef8fc in this exe),
                // where nothing follows here, as with a variable that begins as 0.
                rules.row = 0;
                // Data: a row's drawing (0x140359eb0, 1314 bytes) is as long as CARTAGRA.exe's, and what a decision asks (0x14035abc0, 140) is
                // like CARTAGRA.exe's 130 and not like the others' 77 to 79.
                rules.currentStays = true;
                rules.tickPicture = 64037;  // Data: the archive's names
                rules.tickColour = 0xffc0b00b;  // guess: the options' own, the plate of a chosen one
                // guess: the game's own hints
                const GuideStyle style = guideStyleFor(game);
                rules.hintBox = style.box;
                rules.hintGreyBox = style.greyBox;
                rules.hintText = style.text;
                rules.hintGreyText = style.greyText;
            }
            if (game == LucaGame::Loopers) {
                // Data: window and line are in 0x14042ea54 and 0x14042ea68, too. guess: that they are these, and the row's colour, 0x14042ea5c.
                rules.rowGlow = rules.shine = 0xff5afac8;
                rules.tickPicture = 63504;  // Data: the archive's names
                rules.tickColour = 0xff9600e6;  // guess
                rules.hintBox = {0xff9600e6, 0xff9600e6};  // guess: its other pages'
            }
            break;
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x14030a810, 0x14030a8a0, 0x14030bc00, 0x14030c200: Kanon.exe's sizes
            rules.rowGlow = 0xffe6646e;  // 0x14048c888
            rules.rowGlowMost = 40;
            rules.shineStyle = 9;
            rules.shine = 0xffe6646e;
            rules.shineMost = 200;
            rules.boxColour = 0xff808080;
            rules.tickPicture = 64032;
            rules.tickColour = 0xffd2ff69;
            rules.titleSize = {32, 30, 30, 32, 32};
            rules.titleLines = 3;
            rules.titleSpacings = {20, 22, 12, 20, 20};
            rules.titleColour = 0xffdcdcdc;
            rules.titleEdge = 0xc8696969;
            rules.titleBox = 0xc83c3c3c;
            rules.window = 0xffc8c8c8;  // 0x14048c86c
            rules.line = 0xff808080;    // 0x14048c880
            rules.hintGreyText = {0xff555555, 0xff555555, 0};
            rules.hintGreyFromBox = true;
            rules.hintHighlight = 0;
            rules.hintLineHeight = 39;
            rules.hintsRaised = false;
            rules.titleUp = 12;
            rules.down1280 = 107;
            rules.downOverOptions1280 = 40;
            rules.seesOptions = true;
            rules.note = {ExeImage::kHere | 0x1404a6990, ExeImage::kHere | 0x1404a6a60, ExeImage::kHere | 0x1404a6a00,
                          ExeImage::kHere | 0x1404a6b20, ExeImage::kHere | 0x1404a6ac0};
            break;
        case LucaGame::Air:
            rules.rowGlow = 0xfffaf0e1;
            rules.rowGlowMost = 40;
            rules.shine = 0xffdcbe82;
            rules.boxColour = 0xffdcc3b4;
            rules.tickColour = 0xffd28c28;
            rules.titleEdge = 0xffa5462d;
            rules.titleBox = 0xc83c3c3c;
            rules.window = 0xd8be644b;
            break;
        default: break;
    }
    return rules;
}

LanguageList::LanguageList(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(languageListRulesFor(engine.game)),
      languages_(optionsRulesFor(engine.game, 0, 1).languages), slide_(engine), list_(engine), hint_(engine), tick_(engine), title_(engine) {
    if (!rules_.present) fail("Luca System: this game has no list of languages");
    if (languages_.empty()) {
        for (int i = 0; i < languageCount(engine.game); ++i) languages_.push_back(i);
    }

    // INIT, Kanon.exe 0x1402fed70, LUNARiA.exe 0x1402fb760, AIR.exe 0x1402fdd00: the hint's look.
    GuideStyle& style = hint_.style;
    style.lineHeight = rules_.hintLineHeight;
    const float up = engine.width == 1280 ? 2.0f : 4.0f;
    for (size_t i = 0; rules_.hintsRaised && i < kMostLanguages; ++i) {
        style.iconOffset[i].y -= up;
        style.textOffset[i].y -= up;
    }
    style.box = rules_.hintBox;
    style.greyBox = rules_.hintGreyBox;
    if (rules_.hintText != 0) style.text = rules_.hintText;
    if (rules_.hintHighlight != 0) style.highlight = rules_.hintHighlight;
    if (rules_.ownGreyText) {
        style.greyText = rules_.hintGreyText;
        style.over = rules_.hintOver;
        style.shine = 0;
    }
}

void LanguageList::beforeFibers() {
    if (hasFocus() && slide_.state == SlideScreen::Resting) engine_.languageIndicator().nextLanguage();
}

// The shade is stepped here alone, once a frame. (It also empties +0x6b70 and +0x6b78, which nothing reads.)
void LanguageList::prepareDraw() {
    shade_.stepsWhenAsked = false;
    shade_.step(engine_.motion, engine_.motionRules);
}

void LanguageList::resetFields() { open_ = false; }

// CARTAGRA.exe 0x140592a08, the place among the languages offered; the games with three of them keep the language itself.
int LanguageList::chosenRow() const {
    const auto at = std::find(languages_.begin(), languages_.end(), engine_.options->language);
    return at != languages_.end() ? static_cast<int>(at - languages_.begin()) : kUnset;
}

ItemSelect::Box LanguageList::rows() const {
    const ItemSelect::Page& page = *list_.pages[static_cast<size_t>(list_.page)];
    if (page.width == 0 || page.height == 0) return {page.x, page.y, engine_.width, engine_.height};
    return {page.x, page.y, page.width, page.height};
}

void LanguageList::openParts() {
    hint_.setUp(GuideButtons::kRight);
    hint_.add(kCloseHint, kCloseKeys, fixedText(*engine_.exe, FixedText::HintClose));
    hint_.mayLeaveScreen = rules_.hintMayLeaveScreen;
    if (rules_.hintGreyFromBox) {  // planetarian_SnowGlobe.exe 0x14030a9be
        hint_.setColours(rules_.hintBox[0], rules_.hintBox[1]);
        hint_.style.text = rules_.hintText;
        hint_.style.greyText = rules_.hintGreyText;
    }
    if (rules_.hintAsWide) {  // HarmoniaFHD.exe: as wide as the longest word for it
        const LanguageStrings words = fixedText(*engine_.exe, FixedText::HintClose);
        int widest = 0;
        for (size_t i = 0; i < static_cast<size_t>(languageCount(engine_.game)); ++i) {
            const int size = engine_.style->guide.size[i];
            if (const TextFont* font = engine_.fonts->find(size))
                widest = std::max(widest, size + engine_.fonts->width(*font, static_cast<float>(size), words[i], static_cast<int>(i)));
        }
        std::array<int, kMostLanguages> widths{};
        widths.fill(widest);
        hint_.setWidths(kCloseHint, widths);
    }

    names_ = fixedText(*engine_.exe, FixedText::LanguageName);
    columnWidth_ = 0;
    if (const TextFont* font = engine_.fonts->find(rules_.nameSize)) {
        for (const int language : languages_) {
            const std::u16string& name = names_[static_cast<size_t>(languageWithText(names_, language))];
            columnWidth_ = std::max(columnWidth_, engine_.fonts->width(*font, static_cast<float>(rules_.nameSize), name) + rules_.nameRoom);
        }
    }

    tick_.open(rules_.tickPicture + (width != 1280 ? 1 : 0));

    for (int language = 0; language < languageCount(engine_.game); ++language) {
        Text& text = title_[language];
        text.create(width, rules_.titleLines, engine_.style->keptLines);
        text.baseColour = rules_.titleColour;
        text.baseSize = rules_.titleSize[static_cast<size_t>(language)];
        text.baseSpacing = 0;
        text.lineSpacing = rules_.titleSpacings[0] != 0 ? rules_.titleSpacings[static_cast<size_t>(language)] : rules_.titleLineSpacing;
    }
    title_.setTitleStyle(rules_.titleEdge);
    title_.setTexts(fixedText(*engine_.exe, FixedText::ChooseLanguages));
    if (rules_.seesOptions && !overOptions_) {
        // Below it what the choice does to the options; the question loses its edge by this, too.
        LanguageStrings line;
        line.fill(u"\n");
        title_.setTexts(line);
        title_.setTitleStyle(0);
        title_.setTexts(exeTexts(*engine_.exe, rules_.note));
    }
}

void LanguageList::addRows() {
    ItemSelect::Page& page = list_.addPage();
    page.standInRows(static_cast<int>(languages_.size()), columnWidth_, rules_.rowHeight, columnWidth_, rules_.rowStep);

    for (const int language : languages_) {
        ItemSelect::Item& item = page.add(kUnset, kUnset, nullptr);
        ItemSelect::Caption& caption = item.caption;
        caption.clear();
        // Each in its own language, whichever the game's is.
        caption.text[static_cast<size_t>(language)] = names_[static_cast<size_t>(languageWithText(names_, language))];
        // AIR.exe 0x1402fde60, CARTAGRA.exe 0x140360850: drawn as its own language, too (their lists alone look at this).
        caption.drawnAs.fill(language);
        caption.size.fill(rules_.nameSize);
        caption.colour = rules_.nameColour;
        caption.style = 0;
        caption.backColour = 0xff000000;
        caption.alignX = -1;
        caption.alignY = 0;
        caption.left = rules_.captionEdge.x;
        caption.top = rules_.captionEdge.y;
        caption.right = rules_.captionEdge.w;
        caption.bottom = rules_.captionEdge.h;
        if (rules_.currentStays) {
            item.mayDecide = [this](ItemSelect::Item& one) {  // CARTAGRA.exe 0x1403627b0
                const bool may = one.index != chosenRow();
                engine_.sound->system().play({.id = may ? 6 : kRefused, .mode = -1});
                return may;
            };
        }
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawRow(one, cursor); };
    }
    page.fitToItems();
    page.layout.x = (width - columnWidth_) / 2;
    page.layout.y = (height - (page.width == 0 || page.height == 0 ? engine_.height : page.height)) / 2 +
                    (rules_.down1280 != 0 ? width * rules_.down1280 / 1280 : rules_.down);
    if (overOptions_) page.layout.y += width * rules_.downOverOptions1280 / 1280;
    page.place(false);
    list_.waitAfter = list_.waitAfterTouch = 0;
    // Kanon.exe 0x1403008f0: ticking sounds like a switch of the options.
    page.playSound = [this](ItemSelect::Item&, int sound) {
        engine_.sound->system().play({.id = sound == 4 ? 6 : sound, .mode = -1});
    };
}

// What closes the window: the key, the hint, a flick down or the wheel beside the rows, the right button.
bool LanguageList::closeAsked() {
    Input& input = *engine_.input;
    if (input.keys.isPressed(kClose)) return true;
    if (hint_.pressed(kCloseHint)) return true;
    if (input.pointers.flicksDown()) {  // written out in Kanon.exe 0x1402feee0: the early flick, 0x141632f98 and 0x141632f70
        // Kanon.exe 0x1402a6ac0: where the finger is now, 0x14163256c.
        const Point at = input.pointers[0].position;
        const ItemSelect::Box area = rows();
        const float left = static_cast<float>(area.x) + x(), top = static_cast<float>(area.y) + y();
        const bool on = !(at.x < left) && !(left + static_cast<float>(area.w) <= at.x) && !(at.y < top) && at.y < static_cast<float>(area.h) + top;
        if (!on) return true;
    }
    return input.mouse.right.clicked();
}

void LanguageList::main() {
    overOptions_ = rules_.seesOptions && ShortcutMenuMinimum::overOptionsNow(engine_);
    openParts();
    takesInput = true;
    tasks().findActive();
    shade_.put(kShade);
    shade_.rise(kShadeFrames);
    slide_.slideInAlone(kStrip);
    addRows();
    open_ = true;
    list_.start();

    const auto closingSound = [&] { engine_.sound->system().play({.id = kCloseSound, .mode = -1}); };
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            closingSound();  // pulled off the screen
            break;
        }
        hint_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided != ItemSelect::kNothing) {
            while (list_.running || list_.inCallback) Fiber::yield();
            const int row = list_.cursorItem();
            if (row >= 0) {
                bool& shown = engine_.options->languageShown[static_cast<size_t>(row)];
                shown = !shown;
            }
            list_.start();
            continue;
        }
        if (!closeAsked()) continue;
        engine_.input->pointers.use();
        closingSound();
        slide_.slideOut();
        break;
    }

    shade_.fall(kShadeFrames);
    while (slide_.step(true)) Fiber::yield();
    while (shade_.moving(engine_)) Fiber::yield();
    engine_.app().writeSettings();
}

uint32_t LanguageList::fainter(uint32_t colour, int amount) {
    const uint32_t alpha = (colour >> 24) * static_cast<uint32_t>(std::min(amount, 255)) / 255;
    return alpha << 24 | (colour & 0xffffff);
}

// Kanon.exe writes it out in 0x1402fffa0; CARTAGRA.exe 0x140362910.
uint32_t LanguageList::over(uint32_t base, uint32_t colour) {
    const uint32_t alpha = colour >> 24, rest = (255 - alpha) * (base >> 24) / 255;
    if (alpha + rest == 0) return base & 0xffffff;
    const auto mixed = [&](int shift) {
        return std::min<uint32_t>(((base >> shift & 0xff) * rest + (colour >> shift & 0xff) * alpha) / (alpha + rest), 255) << shift;
    };
    return (alpha + rest) << 24 | mixed(16) | mixed(8) | mixed(0);
}

void LanguageList::drawRow(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const int across = static_cast<int>(item.width), down = static_cast<int>(item.height);
    const auto box = [&](int style, uint32_t colour) {
        engine_.parts->frame(rules_.radius, static_cast<float>(left), static_cast<float>(top), static_cast<float>(across),
                             static_cast<float>(down), style, colour);
    };
    if (item.index == cursor.item) {
        box(1, over(rules_.row, fainter(rules_.rowGlow, list_.glow(cursor) * rules_.rowGlowMost / 255)));
        box(rules_.shineStyle, fainter(rules_.shine, list_.glow(cursor) * rules_.shineMost / 255));
    } else {
        box(1, rules_.row);
    }

    const int markX = (width << 4) / 1280 + left;
    const int boxY = top + (down - rules_.boxSize) / 2;
    drawTexts(*engine_.fonts, static_cast<float>(width * rules_.boxRight / 1280 + markX), static_cast<float>(boxY),
              static_cast<float>(rules_.boxSize), rules_.boxColour, {u"\u25a1", u"", u""});
    if (engine_.options->languageShown[static_cast<size_t>(item.index)]) {
        if (tick_.stateNow() == -1) tick_.load();
        tick_.setPlace(width * rules_.tickRight / 1280 + markX, boxY - width * 4 / 1280);
        const bool stays = rules_.currentStays && item.index == chosenRow();
        tick_.color.fill(stays ? rules_.tickOfCurrent : rules_.tickColour);
        tick_.drawRect();
    }
    list_.drawCaption(item, item.caption);
}

void LanguageList::draw(DrawStep step) {
    if (step != DrawStep::Popup || !open_) return;
    Parts& parts = *engine_.parts;
    const auto box = [&](int radius, int x, int y, int w, int h, uint32_t colour) {
        parts.frame(radius, static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h), 1, colour);
    };
    // Its own shade, unless there is one behind the menus already.
    if (engine_.app().menuShade().value() == 0) {
        const int shade = shade_.now(engine_);
        if (shade != 0 && overOptions_) {
            ShortcutMenuMinimum::drawShadeOverOptions(engine_, shade, [this] { return shade_.now(engine_); });
        } else if (shade != 0) {
            const uint32_t colour = static_cast<uint32_t>(std::min(shade, 255)) << 24;
            engine_.canvas->fillRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), colour, kModeNormal);
        }
    }

    const ItemSelect::Box at = rows();
    Text& title = title_.current();
    int titleY = (at.y - (rules_.titleUp != 0 ? width * rules_.titleUp / 1280 : 32) - title.textHeight()) / 2;
    if (overOptions_) titleY += width * 44 / 1280;
    box(kTitleRadius, (width - title.widest) / 2 - kBeside, titleY - 17, title.widest + 2 * kBeside, title.textHeight() + 34, rules_.titleBox);
    title.x = 0;
    title.y = titleY;
    title_.draw(255);

    box(rules_.radius, at.x - rules_.windowSide, at.y - rules_.windowTop, at.w + 2 * rules_.windowSide,
        at.h + rules_.windowTop + rules_.windowBelow, rules_.window);

    float hintX = static_cast<float>(at.x + at.w + rules_.windowSide - width * 2 / 1280 - hint_.style.gap);
    if (hint_.style.over[0] >> 24 != 0 || hint_.style.over[1] >> 24 != 0) hintX -= static_cast<float>(width * 2 / 1920);
    hint_.place.put(hintX, static_cast<float>(at.y - rules_.hintAbove) - static_cast<float>(rules_.hintDown));
    hint_.draw(255);

    if (rules_.line != 0) {
        const int around = width * 4 / 1280, wider = width * 8 / 1280;
        engine_.canvas->fillRectAtTask(static_cast<float>(at.x - around), static_cast<float>(at.y - around), static_cast<float>(at.w + wider),
                                       static_cast<float>(at.h + wider), rules_.line, kModeNormal);
    }
    list_.draw(255);
}

}  // namespace nyan::luca
