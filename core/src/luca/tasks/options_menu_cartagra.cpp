// What only CARTAGRA.exe does in its options (class task::cOptions, vtable 0x14050cd68, object 0x1417cceb0): how it draws the
// rows, its start, its turn buttons, its rules and texts. See options_menu.cpp for the rest.

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/shortcut_menu.hpp"

namespace nyan::luca {

namespace {

constexpr ExeTexts at(uint32_t japanese, uint32_t english, uint32_t chinese) { return exeTexts(japanese, english, chinese); }

float number(int value) { return static_cast<float>(value); }

// A colour with `units` of 255 of its alpha.
uint32_t faded(uint32_t colour, int units) {
    return std::min((colour >> 24) * static_cast<uint32_t>(units) / 0xff, 0xffu) << 24 | (colour & 0xffffff);
}

// 0x140366a70 (called by 0x140373330): behind a row's name, a band of light that fades at both ends when the row is selected. (No edges and no
// round corners.)
void nameBox(OptionsPage& page, Parts::Rectangles* plain, int x, int y, int w, int h, int light, bool grey, bool joined) {
    const OptionsDrawing& look = page.layout.look;
    if (plain == nullptr) return;
    const int alpha = grey ? 0x46 : 0xff, edge = look.edgeWidth;
    x += look.insetX;
    y += look.insetY;
    w -= look.insetX * 2;
    h -= look.insetY * 2;
    OptionsDrawing::Colours back = look.back[joined ? 1 : 0];
    for (uint32_t& colour : back) colour = faded(colour, alpha);
    plain->add(number(x), number(edge + y), number(w), number(h - edge * 2), back);
    if (light <= 0) return;
    if (look.steadyLight) light = alpha;
    const uint32_t clear = 0x00808080;
    const uint32_t bright = static_cast<uint32_t>(std::min((light * 0x7f / 0xff + 0x80) / 2, 0xff)) << 24 | clear;
    plain->add(number(x), number(y), 160.0f, number(h), {clear, bright, clear, bright});
    plain->add(number(x + 0xa0), number(y), number(page.nameWidth - 0x140), number(h), bright);
    plain->add(number(page.nameWidth - 0xa0 + x), number(y), 160.0f, number(h), {bright, clear, bright, clear});
}

// 0x140373210: a line over the whole width, fading at both ends.
void rowLine(OptionsPage& page, Canvas& canvas, int x, int y) {
    constexpr uint32_t kClear = 0x00323232, kLine = 0xff323232;
    const int middle = page.layout.viewWidth - 340;
    canvas.fillRectAtTask(number(x), number(y), 170.0f, 2.0f, OptionsDrawing::Colours{kClear, kLine, kClear, kLine}, kModeNormal);
    canvas.fillRectAtTask(number(x + 170), number(y), number(middle), 2.0f, kLine, kModeNormal);
    canvas.fillRectAtTask(number(x + 170 + middle), number(y), 170.0f, 2.0f, OptionsDrawing::Colours{kLine, kClear, kLine, kClear}, kModeNormal);
}

// 0x140372ff0 (steps) and 0x140372e70 (sliders): a groove with round ends, the part up to the value filled. A slider's is
// longer by the half of its knob.
void track(Parts& parts, int x, int y, int w, float part, bool slider) {
    parts.frame(6, number(slider ? x - 6 : x + 6), number(y), number(slider ? w + 12 : w - 12), 14.0f, 1, 0xff3c3c3c);
    if (part != 0.0f) parts.frame(4, number(slider ? x - 3 : x + 9), number(y + 3), number(slider ? w + 6 : w - 18) * part, 8.0f, 1, 0xffc87d1e);
}

}  // namespace

// What CARTAGRA.exe 0x140365f80 puts into the globals of the rows' drawing. The two pictures it also opens there, 0x140c415c0
// and 0x140c436c0, are only drawn by the functions these take the place of: they are left out.
void cartagraDrawing(OptionsDrawing& look, Services& services, Image& knob) {
    look.drawBack = nameBox;
    look.drawRowLine = [&services](OptionsPage& page, int x, int y) { rowLine(page, *services.canvas, x, y); };
    // 0x140373190: a line between two choices.
    look.drawBehindChoice = [&services](OptionsPage&, int x, int y, int, int h, int, int index, bool) {
        if (index > 0) services.canvas->fillRectAtTask(number(x), number((h - 0x3c) / 2 + y), 2.0f, 60.0f, 0xff323232, kModeNormal);
    };
    look.noChoiceBox = true;
    look.drawTrackOfSteps = [&services](OptionsPage&, int x, int y, int w, float part, bool) { track(*services.parts, x, y, w, part, false); };
    look.drawTrackOfSlider = [&services](OptionsPage&, int x, int y, int w, float part, bool) { track(*services.parts, x, y, w, part, true); };
    // 0x140372d90, for both.
    look.drawKnobOfSteps = look.drawKnobOfSlider = [&knob](OptionsPage&, int x, int y, bool grey) {
        knob.setPlace(x - knob.canvasWidth() / 2, (y - knob.canvasHeight() / 2) + 10);
        knob.drawPlain(grey ? 0x80 : 0xff);
    };
}

void optionsMenuRulesOfCartagra(OptionsMenuRules& r) {
    // ---- pictures: START 0x1403641a0, INIT 0x140365f80, slot 78 0x140363fa0
    r.backgroundName = 0x509708;
    r.tabs = {0xf8a9, 0xf8a7, 0xf8ab};
    r.tabsOver = {0xf8aa, 0xf8a8, 0xf8ac};
    r.preview = 0x5096b8;
    r.sampleBackground = 0x509680;
    r.sampleWindows = {0x509758, 0x509738};
    r.sheet = 0x509720;
    r.knob = 0x5097c0;
    // The names of 0x140371c20, 0x140371ce0 and 0x140371d90 (sample, preview, sheet) have the screen's width in them.
    r.platform = 0x505c00;  // through the pointer 0x1405a0c08
    r.longSteps = {0x509680, 0x5096b8, 0x5096a0, 0x5096f0, 0x5096d8, 0x509720};

    // ---- tabs: 0x1405a0c70, and the cuts of 0x14001ef10 (copied by 0x140371e40)
    r.tabsFrom = {390, 390, 390};
    r.tabWidths = {{{125, 169, 177, 151, 194, 204, 180, 150, 120},
                    {152, 138, 143, 166, 147, 219, 170, 159, 173},
                    {212, 174, 175, 155, 152, 153, 155, 157, 149}}};
    r.tabHeight = 99;
    r.tabsCutFromZero = true;
    r.tabsStayDark = true;
    r.turn = OptionsMenuRules::Turn::OwnPicture;

    // ---- opening and closing
    r.childLanguageList = false;
    r.swipeNeedsTop = true;
    r.aloneOverMessage = true;
    r.stopsRunningAtStart = true;
    r.mouseTakesNoRow = true;
    r.shortcutsRow = true;

    // ---- what INIT puts into the task's fields
    r.notePad = 12;                          // +0xa93c
    r.noteGap = 18;                          // +0xa940
    r.noteRadius = 12;                       // +0x3bff8
    r.basicRowHeight = 92;                   // +0xa948
    r.mouseRowHeight = 81;                   // +0xa950
    r.voicePage = {204, 70, 18, 16, 45, 69}; // +0x3bfdc to +0x3bfec and +0x3bff4

    // ---- the notes: 40 of 1280 of the screen narrower than the rows (START), their text 42 narrower than the box; the
    // letters: 0x141808f10 (static data 0x14001f130)
    r.noteNarrower = 40;
    r.noteTextNarrower = 0x2a;
    r.noteSize = {42, 40, 42};
    r.noteLineSpacing = {10, 10, 10};
    r.noteTextColour = 0xffffffff;           // 0x1404eeb8c
    // 0x140366d40 and 0x1403682c0: an English text stands 5 lower, but for the first note.
    r.basic[0].text = at(0x509d40, 0x509c90, 0x509eb0);
    r.basic[2] = {at(0x509e10, 0x509fb0, 0x509f50), {0, 0, 0, 5}};
    r.basic[3] = {at(0x50a080, 0x50a020, 0x50a1b0), {0, 0, 0, 5}};
    r.basic[4] = {at(0x50a110, 0x50a290, 0x50a210), {0, 0, 0, 5}};

    // 0x140369030 and 0x140369df0
    r.drag = {at(0x50a460, 0x50a410, 0x50a580), at(0x50a4f0, 0x50a640, 0x50a5e0)};
    r.flickBoth = {at(0x50a700, 0x50a690, 0x50a820), at(0x50a7a0, 0x50a8d0, 0x50a880)};
    r.flickPoint = {at(0x50a990, 0x50a920, 0x50aaa0), at(0x50aa30, 0x50ab40, 0x50aaf8)};
    r.flickChoice = {at(0x50ac10, 0x50ab90, 0x50ad10), at(0x50aca0, 0x50adb0, 0x50ad68)};
    r.arrowRight = {560, 3, 112, 92};        // 0x14059ffa8
    r.arrowLeft = {683, 3, 106, 92};         // 0x1405a0038
    r.touchLanguages = false;

    // 0x14036a0c0, 0x14036b700, 0x1403722e0
    r.text1Notes = {at(0x50b0c0, 0x50b270, 0x50b1b0), at(0x50b360, 0x50b300, 0x50b3f0)};
    r.whiteWindowEnd = at(0x50adfc, 0x50adf4, 0x50ae04);
    r.otherWindowEnd = at(0x50ae00, 0x50ae20, 0x50ae00);
    r.readColourHiddenAt = 0;

    r.complete = true;
}

// In CARTAGRA.exe's INIT 0x140365f80.
void OptionsMenu::setCartagraDrawing() {
    if (const std::optional<int> id = engine_.files->find(FileKind::Images, pictureName(rules.knob)); id && *id >= 0) knob_.open(*id);
    cartagraDrawing(layout_.look, engine_, knob_);
}

// Slot 3, only in CARTAGRA.exe: 0x140365cf0. The first row of the page Text 1 offers the languages that are switched on, and
// the sample has the window the player chose.
void OptionsMenu::prepareDraw() {
    // planetarian_SnowGlobe.exe 0x140310b70 and KOUSAI_TOSHI.exe 0x1403558f0 only have the languages, the other exes an empty one.
    if (rules.sampleWindows[0] == 0 && !rules.offersShownLanguages) return;
    if (list_.pages.size() > 1) {
        const ItemSelect::Page& page = *list_.pages[1];
        if (page.options != nullptr && !page.options->rows().empty()) {
            OptionsPage::Row& row = page.options->row(0);
            for (size_t l = 0; l < options().languageShown.size(); ++l) row.usable[l] = options().languageShown[l];
        }
    }
    if (rules.sampleWindows[0] == 0) return;
    // The exe copies the picture's size and its cut in every frame, as here. (Another number than 0 and 1 would be read
    // from behind the two.)
    const std::vector<int>& own = options().own;
    const size_t which = own.empty() ? 0 : static_cast<size_t>(own[0]);
    Image* chosen = which < sampleWindows_.size() ? sampleWindows_[which].get() : nullptr;
    sampleWindowShown_ = chosen != nullptr ? static_cast<int>(which) : -1;
    if (chosen != nullptr) sample_.chosenWindow.follow(*chosen);
    else sample_.chosenWindow.source = nullptr;
}

// In CARTAGRA.exe 0x1403641a0.
void OptionsMenu::openTabsOfCartagra() {
    for (size_t l = 0; l < tabs_.size(); ++l) {
        if (Image* picture = pictures_.open(rules.tabs[l])) tabs_[l] = pictures_.track(*picture);
        if (Image* picture = pictures_.open(rules.tabsOver[l])) tabsOver_[l] = pictures_.track(*picture);
    }
    for (size_t i = 0; i < sampleWindows_.size(); ++i)
        if (Image* picture = pictures_.open(pictureName(rules.sampleWindows[i]))) sampleWindows_[i] = pictures_.track(*picture);
}

// In 0x140365120: in the middle between the rows and the edges of the screen, each a half of one picture. (0x140c41578, which
// would move them, is 0: nothing writes it.)
OptionsMenu::TurnPlaces OptionsMenu::turnPlacesOfCartagra(const OptionsLayout& layout, int height, float pictureWidth) {
    const int half = static_cast<int>(pictureWidth) / 2;
    const auto side = static_cast<int16_t>(half);
    const int left = layout.viewLeft - layout.marginX;
    const int rows = layout.viewWidth + layout.marginX * 2;
    const int x = (left - side) / 2, y = (height - side) / 2;
    return {{x, y}, {x + rows + left, y}, {ItemCut{0, 0, side, side}, ItemCut{side, 0, side, side}}};
}

// 0x140365120
void OptionsMenu::placeTurnButtonsOfCartagra() {
    Image* const picture = pictures_.open(width == 0x500 ? 0xf80d : 0xf813);
    if (picture == nullptr) return;  // the exe goes on with an empty picture
    turnPicture_ = pictures_.track(*picture);
    picture->color = OptionsDrawing::all(0xffc8c8c8);
    const TurnPlaces places = turnPlacesOfCartagra(layout_, height, picture->width);
    turnBackAt_ = places.back;
    turnOnAt_ = places.on;

    std::vector<ItemSelect::ItemSource> buttons(2);
    for (size_t i = 0; i < 2; ++i) {
        ItemSelect::ItemSource& source = buttons[i];
        const std::array<int, 2>& place = i == 0 ? turnBackAt_ : turnOnAt_;
        source.used = true;
        source.x = place[0];
        source.y = place[1];
        source.normal = picture;
        source.normalCut = places.cut[i];
        source.value = source.value2 = kUnset;
    }
    list_.setTurnButtons(buttons);
    for (ItemSelect::Item& button : list_.turnButtons) {
        button.draw = [this](ItemSelect::Item& item, ItemSelect::Cursor&) { drawTurnButton(item); };
        button.circle = {0, 0, 0};
        // It reacts in a larger box than its picture. (The exe stores whole numbers here.)
        button.touchX = -10.0f;
        button.touchY = -16.0f;
        button.touchW = static_cast<float>(static_cast<int>(button.width) + 0x14);
        button.touchH = static_cast<float>(static_cast<int>(button.height) + 0x20);
    }
}

// CARTAGRA.exe 0x140366d40 from 0x14036808b on; onAction 0x140372430, onTap 0x1403723a0, onDefaults 0x140372c40, onPrepareDraw
// 0x140372d10.
void OptionsMenu::openShortcuts(OptionsPage& page) {
    int index = 0;
    for (const auto& row : page.rows()) {
        if (row->value == &options().shortcutMenu) break;
        ++index;
    }
    if (index < static_cast<int>(page.rows().size())) {
        OptionsPage::Row& row = page.row(index);
        // OptionsPage calls this only while the hint can be used.
        row.onAction = [this](OptionsPage::Row&) {
            ShortcutMenuMinimum& menu = engine_.shortcutMenuMinimum();
            menu.start();
            while (menu.startedWithParents()) Fiber::yield();
        };
        row.actionSound = 4;
        row.onTap = [this, &page](OptionsPage::Row&) {
            if (options().shortcutMenu != 1) return;
            engine_.sound->playSystem(4);
            page.hints.press(OptionsPage::kRowAction);
        };
        row.tapSound = 0;
    }
    page.addHint(OptionsPage::kDefaults);
    page.addHint(OptionsPage::kRowAction, bit(Key::Decide), words(at(0x50a320, 0x50a314, 0x50a340)));
    page.onPrepareDraw = [this, &page, index] {
        const bool now = page.selected == index && options().shortcutMenu == 1;
        page.hints.setState(OptionsPage::kRowAction, now ? GuideButtons::kUsable : GuideButtons::kHidden);
    };
    // Its switches are not on the page: the page doesn't know that they go back, too.
    page.onDefaults = [this] {
        const std::vector<int>& from = pageHost().startValues().own;
        std::vector<int>& to = options().own;
        for (size_t i = 1; i <= static_cast<size_t>(ShortcutMenuMinimum::kItems) && i < from.size() && i < to.size(); ++i) to[i] = from[i];
    };
}

}  // namespace nyan::luca
