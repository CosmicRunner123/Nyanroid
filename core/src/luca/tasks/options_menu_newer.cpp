// What only the three newer exes do in their options (class task::cOptions): HarmoniaFHD.exe 0x1402e8f90 to 0x1402f5860,
// planetarian_SnowGlobe.exe 0x14030ee40 to 0x14031d9a0 and KOUSAI_TOSHI.exe 0x140353390 to 0x1403632f0: their numbers, colours
// and texts, and how KOUSAI_TOSHI.exe draws its rows and tabs. The rest is the code of options_menu.cpp. All addresses of texts
// are those of the exe itself (ownTexts).

#include <algorithm>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/tasks/options_menu.hpp"

namespace nyan::luca {

namespace {

using Colours = OptionsDrawing::Colours;
constexpr Colours all(uint32_t colour) { return OptionsDrawing::all(colour); }
float real(int value) { return static_cast<float>(value); }

// A colour with `units` of 255 of its alpha.
uint32_t faded(uint32_t colour, int units) {
    return std::min((colour >> 24) * static_cast<uint32_t>(units) / 0xff, 0xffu) << 24 | (colour & 0xffffff);
}

// The nine cells of the frame behind the rows: the corners 26, the sides 24, the last ones from `last` on.
std::array<ItemCut, 9> frameCells(int16_t last) {
    return {{{0, 0, 26, 26},
             {26, 0, 24, 26},
             {last, 0, 26, 26},
             {0, 26, 26, 24},
             {26, 26, 24, 24},
             {last, 26, 26, 24},
             {0, last, 26, 26},
             {26, last, 24, 26},
             {last, last, 26, 26}}};
}

// ---- HarmoniaFHD.exe ------------------------------------------------------------------------------------------------

// INIT 0x1402eaaf0
void lookOfHarmonia(OptionsLayout& layout, ItemSelect::OptionsLook& list, int, int foot) {
    layout.nameWidth = 512;
    layout.columnGap = 16;
    layout.choicesWidth = 1062;
    layout.top = 156;
    layout.bottomGap = foot - 14;
    layout.givenHeight = 810;
    layout.marginX = 63;
    layout.marginY = 21;
    layout.rowHeight = 98;
    layout.rowGap = 18;
    layout.topExtra = -38;
    layout.scrollExtra = 7;

    list.radius = 8;
    list.colours = all(0x80808080);
    list.frameCells = frameCells(126);
    list.frameEdge = 2;
    list.frameAlpha = 0xdc;
    list.wider = 4;

    OptionsDrawing& look = layout.look;
    look.radius = 0;
    look.boxHeight = 74;
    look.boxRadius = 36;  // 24 of 1280 of the screen
    look.edgeWidth = 2;
    look.barKnobRadius = 4;
    look.barWidth = 12;
    look.back = {all(0xc8ffffff), all(0xff46b4ff)};
    look.light = {all(0xfff0e1c8), all(0xfff5ebb4)};
    look.edge[0] = all(0xffdcc8aa);
    look.line = 0xffdcc8aa;
    look.name = {0xff000000, 0xff32449e};
    look.choiceDown = 0;
    look.choice = look.label = all(0xff1e1e1e);
    look.chosen = all(0xffffffff);
    look.boxColours = all(0xffaa8205);
    look.numberX = 0;
    look.numberY = -5;
    look.boxX = 0;
    look.knobX = 0;
    look.knobY = 3;
    look.knobOfSteps = look.knobOfSlider = {0x352, 1, 0x3e, 0x3e};
    look.knobRadius = 0;
    look.knob = all(0xffc8aa8c);
    look.tickLength = 15;
    look.tickMarkLength = 18;
    look.groove = {0xffd0ad72, 0x00d0ad72, 0x50d0ad72};
    look.tick = look.tickMark = look.tickOver = 0xff3c3c3c;
    look.filled = {0x50ebc372, 0xffebc372, 0x50ebc372};
    look.barX = 17;
    look.barY = 0;
    look.barKnobX = look.barKnobY = 0;
    look.barLine = 0xffb4a096;
    look.barKnob = 0xffffffff;
    look.barKnobRing = 0;
    // 0x1402f5860, for both: the sheet's knob, and none in a grey row.
    look.drawKnobOfSteps = look.drawKnobOfSlider = [](OptionsPage& page, int x, int y, bool grey) {
        const OptionsDrawing& own = page.layout.look;
        if (grey || own.sheet == nullptr) return;
        const OptionsDrawing::Cut& cut = own.knobOfSteps;
        own.sheet->setSource(cut.x, cut.y, cut.w, cut.h);
        own.sheet->setPlace(x - cut.w / 2, y - cut.h / 2 - 4);
        own.sheet->drawRect();
    };
}

// ---- planetarian_SnowGlobe.exe ----------------------------------------------------------------------------------------

// INIT 0x140310e20
void lookOfSnowGlobe(OptionsLayout& layout, ItemSelect::OptionsLook& list, int, int foot) {
    layout.nameWidth = 356;
    layout.columnGap = 16;
    layout.choicesWidth = 728;
    layout.top = 0;
    layout.bottomGap = foot + 8;
    layout.givenHeight = 576;
    layout.marginX = 20;
    layout.marginY = 14;
    layout.rowHeight = 66;
    layout.rowGap = 5;

    list.radius = 6;
    list.colours = all(0xdc463f3d);
    list.frameCells = frameCells(50);
    list.frameAlpha = 0xff;

    OptionsDrawing& look = layout.look;
    look.radius = 0;
    look.boxHeight = 40;
    look.boxRadius = 16;
    look.edgeWidth = 2;
    look.barKnobRadius = 4;
    look.barWidth = 12;
    look.back = {all(0xfffffffd), all(0xff46b4ff)};
    look.light = {all(0xfffad2dc), all(0xfff5ebb4)};
    look.edge[0] = all(0xffaa6e82);
    look.lightEdge[0] = all(0x00fad2dc);
    look.line = 0xff867c75;
    look.name = {0xff000000, 0xff32449e};
    look.choiceDown = -1;
    look.choice = look.label = all(0xff000000);
    look.chosen = all(0xffffffff);
    look.boxColours = all(0xffe6646e);
    look.boxX = 0;
    look.numberX = 0;
    look.numberY = -3;
    look.knobOfSteps = look.knobOfSlider = {288, 84, 36, 36};
    look.knobW = 16;
    look.knobH = 28;
    look.knobRadius = 8;
    look.knob = all(0xffc8aa8c);
    look.tickLength = 10;
    look.tickMarkLength = 12;
    look.groove = {0xffd2aeb1, 0xffe3d1d2, 0xffd2aeb1};
    look.tick = look.tickMark = look.tickOver = 0xffaa7882;
    look.filled = {0x8cd2aeb1, 0xffe3d1d2, 0x8cd2aeb1};
    look.barX = -7;
    look.barY = 0;
    look.barKnobX = look.barKnobY = 0;
    look.barLine = 0xffb4a096;
    look.barKnob = 0xffffffff;
}

// ---- KOUSAI_TOSHI.exe -------------------------------------------------------------------------------------------------

// INIT 0x140355c10
void lookOfKousai(OptionsLayout& layout, ItemSelect::OptionsLook& list, int, int foot) {
    layout.nameWidth = 379;
    layout.columnGap = 49;
    layout.choicesWidth = 1150;
    layout.top = 0;
    layout.bottomGap = foot + 18;
    layout.givenHeight = 865;
    layout.marginX = 24;
    layout.marginY = 18;
    layout.rowHeight = 102;
    layout.rowGap = 7;
    layout.scrollExtra = 19;  // 0x14035cc50, the maker of the page Voice, sets it, for all pages

    list.colours = all(0);

    OptionsDrawing& look = layout.look;
    look.radius = 0;
    look.insetX = look.insetY = 0;
    look.boxHeight = 70;
    look.boxRadius = 0;
    look.barKnobRadius = 0;
    look.barWidth = 16;
    look.edgeWidth = 2;
    look.back = {all(0), all(0xff46b4ff)};
    look.light = {all(0x00c8c8c8), all(0xfff5ebb4)};
    look.edge[0] = all(0x00867c75);
    look.lightEdge[0] = all(0x00ffffff);
    look.line = 0xff999999;
    look.name = {0xff000000, 0xff32449e};
    look.choice = look.chosen = look.label = all(0xff000000);
    look.boxColours = all(0xfff2f2f2);
    look.numberX = 0;
    look.numberY = -3;
    look.knobOfSteps = look.knobOfSlider = {0x352, 1, 0x3e, 0x32};
    look.knobW = 24;
    look.knobH = 42;
    look.knobRadius = 12;
    look.knob = all(0xffc8aa8c);
    look.trackShift = 6;
    look.tickLength = 15;
    look.tickMarkLength = 18;
    look.groove = {0xffaaaaaa, 0x00aaaaaa, 0xffaaaaaa};
    look.grooveDown = 2;
    look.tick = look.tickMark = look.tickOver = 0xff363534;
    look.filled = {0xffc49a00, 0xffc49a00, 0xffc49a00};
    look.barX = 40;
    look.barY = 11;
    look.barMargin = 4;
    look.barKnobX = look.barKnobY = 0;
    look.barLine = 0xff999999;
    look.barKnob = 0xffc49a00;
}

// 0x140356480: a grey line around the box. Both stand lower if the corners need more than the box has.
void kousaiChoiceBox(Parts& parts, OptionsPage& page, int x, int y, int w, int h, int alpha) {
    const OptionsDrawing& look = page.layout.look;
    const int high = page.boxHeight, radius = page.boxRadius;
    const int lower = look.boxHeight < radius * 2 ? (high + radius * -2) / 2 : 0;
    const int left = look.boxX - look.boxCloser + x, top = (h - high) / 2 + lower + y, wide = w + look.boxCloser * 2;
    parts.outline(real(left - 1), real(top - 1), real(wide + 2), real(high + 2), faded(0xff999999, alpha));
    Colours colours = look.boxColours;
    for (uint32_t& colour : colours) colour = faded(colour, alpha);
    parts.frame(radius, real(left), real(top), real(wide), real(high), 1, colours);
}

// 0x1403631b0
void kousaiTick(OptionsPage& page, Parts::Rectangles& plain, int x, int y, int kind, bool grey) {
    const OptionsDrawing& look = page.layout.look;
    const int alpha = grey ? 80 : 0xff, length = look.tickLength, mark = look.tickMarkLength;
    y += 2;
    if (kind == 0) plain.add(real(x), real(y - length), 1.0f, real(length - 6), faded(look.tick, alpha));
    if (kind == 1) plain.add(real(x), real(y - mark), 3.0f, real(mark - 6), faded(look.tickMark, alpha));
    if (kind == 2) plain.add(real(x), real(y - length), 3.0f, real(mark - 6), faded(look.tickOver, alpha));
}

}  // namespace

// ---- the numbers ------------------------------------------------------------------------------------------------------

void optionsMenuRulesOfHarmonia(OptionsMenuRules& r) {
    r.look = lookOfHarmonia;
    // START 0x1402e91a0, slot 76 0x1402e8f90, the drawing 0x1402ea910
    r.background = 64140;
    r.allTabs = 64152;
    r.tabsOver = {64155, 0, 0};
    r.tabsPressed = 64158;
    r.tabHover = OptionsMenuRules::TabHover::PressedUnderMouse;
    r.plainTitle = ownText(0x481390);
    r.preview = ownText(0x481328);
    r.sampleBackground = ownText(0x4812e0);
    r.sheet = ownText(0x4812f8);
    // (Its step 0 brings all of them, and the background; each of the others one.)
    r.longSteps = {ownText(0x4812f8), ownText(0x4812e0), ownText(0x481328), ownText(0x481310), ownText(0x481360), ownText(0x481348)};
    r.hintColours = {0xffaa8205, 0xffaa8205};
    r.hintText = {0xffffffff, 0xffffffff, 0};
    r.hintGreyText = {0x50ffffff, 0x50ffffff, 0};
    r.closeHintWidest = true;

    r.tabsFrom = {406, 406, 406};
    r.tabWidths = {{{120, 190, 190, 168, 136, 210, 142, 137, 173},
                    {140, 146, 146, 160, 146, 224, 168, 158, 178},
                    {216, 182, 182, 154, 152, 152, 146, 150, 132}}};
    r.tabHeight = 105;

    // 0x1402e9f70: (24, 535) and (1844, 535)
    r.turn = OptionsMenuRules::Turn::BesideRows;
    r.turnBack = {25, 52};
    r.turnOn = {-17, 52};
    r.turnCut = {ItemCut{422, 32, 52, 52}, ItemCut{478, 32, 52, 52}};
    r.turnCutOver = {ItemCut{422, 92, 52, 52}, ItemCut{478, 92, 52, 52}};

    // ---- INIT, the letters 0x14001d2a0
    r.notePad = 19;
    r.noteGap = 11;
    r.noteRadius = 12;
    r.basicRowHeight = 0;
    r.mouseRowHeight = 69;  // +0x60cc, with its own box of the chosen one +0x60d0, +0x60d4
    r.voicePage = {96, 96, 12, 3, 16, 69};
    r.noteWidth = 1578;
    r.noteTextNarrower = 28;
    r.noteSize = {44, 40, 44};
    r.noteLineSpacing = {10, 5, 10};
    r.noteTextColour = 0xff000000;
    // 0x1402eb300 and 0x1402ebed0
    r.basic[0].text = ownTexts(0x481680, 0x481810, 0x481770);
    r.basic[2] = {ownTexts(0x481930, 0x4818c0, 0x481a60), {0, 0, 0, 5}};
    r.basic[3] = {ownTexts(0x4819d0, 0x481b20, 0x481ac0), {0, 0, 0, 5}};
    // 0x1402ec8d0
    r.drag = {ownTexts(0x481c40, 0x481d40, 0x481ce0), ownTexts(0x481de0, 0x481d90, 0x481f10)};
    r.flickBoth = {ownTexts(0x481e70, 0x481fd0, 0x481f70), ownTexts(0x482090, 0x482040, 0x4821b0)};
    r.flickPoint = {ownTexts(0x482110, 0x482280, 0x482220), ownTexts(0x482340, 0x4822f0, 0x482440)};
    r.flickChoice = {ownTexts(0x4823b0, 0x4824e0, 0x482480), ownTexts(0x4825b0, 0x482560, 0x482620)};
    r.arrowRight = {0x22e, 3, 0x73, 0x5b};
    r.arrowLeft = {0x2a6, 3, 0x73, 0x5b};
    r.touchLanguages = true;
    // 0x1402ed8d0, 0x1402ef070, 0x1402f5230
    r.text1Notes = {ownTexts(0x482980, 0x4828f0, 0x482ae0), ownTexts(0x482a60, 0x482c10, 0x482ba0)};
    r.whiteWindowEnd = ownTexts(0x482618, 0x482668, 0x482660);
    r.otherWindowEnd = ownTexts(0x482678, 0x482670, 0x482678);
    r.readColourHiddenAt = 1;

    r.childLanguageList = true;
    r.complete = true;
}

void optionsPagesRulesOfHarmonia(OptionsPagesRules& r) {
    // 0x1402f0200, 0x1402f3150, 0x1402f40e0
    r.mouseNote = {1, -19, -8, 0};
    r.systemNote = {0, -6, 0, 5};  // 13 below the text, not notePadX_ (19)
    r.englishHigher = true;
    r.noteColour = 0xffe6e6e6;  // 0x14046d884
    r.systemNoteNarrower = 28;
    // 0x1402f0be0
    r.facePicture = ownText(0x482ec0);
    r.facesMayStand = true;
    r.voiceRowHeight = 103;
    r.voiceRowGap = 15;
    // 0x1402f1dc0
    r.mouseBoxHeight = 52;
    r.mouseBoxRadius = 24;
    r.mouseNotes = {ownTexts(0x483510, 0x483650, 0x4835e0), ownTexts(0x483730, 0x4836b0, 0x483800)};
    // 0x1402f35c0
    r.windowSizeNote = ownTexts(0x4839b0, 0x483c30, 0x483b10);
    r.versionWords = ownText(0x4838b8);
    r.versionColour = 0xff3c1e0f;
}

void optionsMenuRulesOfSnowGlobe(OptionsMenuRules& r) {
    r.look = lookOfSnowGlobe;
    // START 0x14030f040, slot 77 0x14030ee40, the drawing 0x140310c40. The exe's item has the picture 64142 in the place
    // called `pressed` here and shows it for the page that is on show, and 64137 for the tab that is touched.
    r.background = 64123;
    r.allTabs = 64132;
    r.tabsStart = {0, 0, 248, 68};
    r.tabsOver = {64142, 0, 0};
    r.tabsPressed = 64137;
    r.tabHover = OptionsMenuRules::TabHover::PressedWhenTouched;
    r.plainTitle = ownText(0x4a6fd0);
    r.platform = ownText(0x4a2328);  // through the pointer 0x140583cf8
    r.preview = ownText(0x4a6f60);
    r.sampleBackground = ownText(0x4a6f80);
    r.sheet = ownText(0x4a6ed0);
    r.longSteps = {ownText(0x4a6f80), ownText(0x4a6f60), ownText(0x4a6fb8), ownText(0x4a6fa0), ownText(0x4a6fd8), ownText(0x4a6ed0)};
    r.hintColours = {0xffffd269, 0xffaa7300};
    r.hintText = {0xffffffff, 0xffffffff, 0};
    r.hintGreyText = {0x50ffffff, 0x50ffffff, 0};

    r.tabsFrom = {253, 253, 253, 253, 253};
    r.tabWidths = {{{77, 124, 131, 116, 97, 149, 101, 99, 133},
                    {100, 95, 102, 113, 103, 151, 116, 110, 137},
                    {189, 102, 109, 75, 80, 109, 104, 107, 152},
                    {154, 114, 118, 104, 104, 103, 105, 104, 121},
                    {154, 114, 118, 104, 104, 103, 105, 104, 121}}};
    r.tabHeight = 68;

    // 0x14030fd50, drawn by 0x14030d6c0
    r.turn = OptionsMenuRules::Turn::InMargin;
    r.turnCut = {ItemCut{204, 4, 30, 42}, ItemCut{234, 4, 30, 42}};
    r.turnCutOver = r.turnCut;
    r.turnRestAlpha = 0x80;

    r.offersShownLanguages = true;
    r.mouseTakesNoRow = true;

    // ---- INIT, the letters 0x14001fd10
    r.notePad = 8;
    r.noteGap = 12;
    r.noteRadius = 8;
    r.basicRowHeight = 66;
    r.mouseRowHeight = 54;
    r.voicePage = {64, 60, 12, 3, 30, 46};
    r.noteNarrower = 20;
    r.noteTextNarrower = 28;
    r.noteSize = {27, 27, 27, 27, 27};
    r.noteLineSpacing = {7, 7, 7, 7, 7};
    r.noteTextColour = 0xff001e1e;  // 0x14048c8ac
    // 0x1403116a0 and 0x1403127c0
    r.basic[0].text = ownTexts(0x4a7680, 0x4a75d0, 0x4a77f0, 0x4a7750, 0x4a7960);
    r.basic[2].text = ownTexts(0x4a78c0, 0x4a7a80, 0x4a7a10, 0x4a7b60, 0x4a7af0);
    r.basic[3].text = ownTexts(0x4a7c30, 0x4a7bd0, 0x4a7d20, 0x4a7cc0, 0x4a7e40);
    r.basic[4] = {ownTexts(0x4a7da0, 0x4a7f60, 0x4a7ea0, 0x4a8070, 0x4a7ff0), {0, 0, 0, 5}};
    // 0x1403135b0
    r.drag = {ownTexts(0x4a8240, 0x4a83a0, 0x4a82e0, 0x4a8450, 0x4a83f0), ownTexts(0x4a8500, 0x4a84b0, 0x4a8630, 0x4a8450, 0x4a83f0)};
    r.flickBoth = {ownTexts(0x4a8590, 0x4a87a0, 0x4a8700, 0x4a8870, 0x4a8810), ownTexts(0x4a8920, 0x4a88d0, 0x4a89f0, 0x4a89a0, 0x4a8b10)};
    r.flickPoint = {ownTexts(0x4a8a70, 0x4a8bf0, 0x4a8b70, 0x4a8cc0, 0x4a8c60), ownTexts(0x4a8d70, 0x4a8d20, 0x4a8e20, 0x4a8de0, 0x4a8f10)};
    r.flickChoice = {ownTexts(0x4a8e80, 0x4a8fe0, 0x4a8f50, 0x4a90c0, 0x4a9060), ownTexts(0x4a9170, 0x4a9120, 0x4a9220, 0x4a91d8, 0x4a9290)};
    r.arrowRight = {0x10a, 2, 0x4c, 0x3d};
    r.arrowLeft = {0x15a, 2, 0x4c, 0x3d};
    r.touchLanguages = true;
    // 0x140314640, 0x140315ff0. The word on a white window is there in three languages only, in the older exes' order: the
    // third stands at the French one's place and the two Chinese ones are the first (exe).
    r.text1Notes = {ownTexts(0x4a96c0, 0x4a9860, 0x4a97b0, 0x4a99b0, 0x4a98f0), ownTexts(0x4a9ad0, 0x4a9a70, 0x4a9bc0, 0x4a9b50, 0x4a9c70)};
    r.whiteWindowEnd = ownTexts(0x4a9288, 0x4a92d0, 0x4a92c8, 0x4a9288, 0x4a9288);
    r.otherWindowEnd = ownTexts(0x4a92e0, 0x4a92d8, 0x4a92e8, 0x4a92e0, 0x4a92e4);
    r.readColourHiddenAt = 1;

    r.childLanguageList = true;
    r.complete = true;
}

void optionsPagesRulesOfSnowGlobe(OptionsPagesRules& r) {
    r.systemNote.taller = 5;  // 0x14031bd40: 13 below the text, not notePadX_ (8)
    r.noteColour = 0x808cffff;  // 0x14048c8a8
    r.systemNoteNarrower = 28;
    r.facePicture = ownText(0x4aa1b0);  // 0x140317e10
    r.facesMayStand = true;
    r.mouseNotes = {ownTexts(0x4aae20, 0x4aaf60, 0x4aaef0, 0x4ab030, 0x4aafc0), ownTexts(0x4ab140, 0x4ab0a0, 0x4ab2b0, 0x4ab220, 0x4ab360)};
    r.windowSizeNote = ownTexts(0x4ab5e0, 0x4ab890, 0x4ab740, 0x4abad0, 0x4ab9b0);
    r.versionWords = ownText(0x4ab430);
    r.versionColour = 0xff000000;
}

void optionsMenuRulesOfKousai(OptionsMenuRules& r) {
    r.look = lookOfKousai;
    // START 0x140353530, slot 78 0x140353400, the drawing 0x140355980. (START also opens the picture 63686 and never draws it.)
    r.background = 0xf8bb;
    r.strip = 0xf8bc;
    r.namePicture = 0xf8bd;
    r.plainTitle = ownText(0x509150);
    r.preview = ownText(0x5090a0);
    r.sampleBackground = ownText(0x5090c0);
    r.sampleWindowNumbers = {0xf8cc, 0xf8cd};
    r.sheet = ownText(0x509108);
    r.longSteps = {ownText(0x5090c0), ownText(0x5090a0), ownText(0x5090f0), ownText(0x5090d8), ownText(0x509120), ownText(0x509108)};
    r.hintText = {0xff000000, 0xff000000, 0};
    r.hintGreyText = {0x50000000, 0x50000000, 0};

    r.textTabs.size = 37;
    r.textTabs.padding = {16, 19, 32};
    r.textTabs.wider = {0, 6, 16};
    r.textTabs.top = -69;
    r.textTabs.lineHeight = 67;
    r.textTabs.shown = 0xff000000;
    r.textTabs.other = 0xffffffff;
    r.textTabs.grey = 0xff999999;
    r.tabsFrom = {351, 346, 344};
    r.tabHeight = 91;
    r.turn = OptionsMenuRules::Turn::OwnPictures;
    r.turnPictures = {0xf8c4, 0xf8c5};
    r.turnBack = {16, 496};
    r.turnOn = {1840, 496};

    // MAIN 0x140354ee0
    r.childLanguageList = true;
    r.swipeNeedsTop = true;
    r.aloneOverMessage = true;
    r.stopsRunningAtStart = true;
    r.mouseTakesNoRow = true;
    r.offersShownLanguages = true;

    // ---- INIT, the letters 0x140020690
    r.notePad = 16;
    r.noteGap = 28;
    r.noteRadius = 12;
    r.basicRowHeight = 107;
    r.mouseRowHeight = 81;
    r.voicePage = {108, 102, -17, -8, 45, 69};
    r.noteWidth = 1650;
    r.noteTextNarrower = 42;
    r.noteSize = {40, 40, 40};
    r.noteLineSpacing = {10, 10, 10};
    r.noteTextColour = 0xff000000;
    // 0x140356c70 and 0x140357b20; the third one alone stands in the middle
    r.basic[0] = {ownTexts(0x509500, 0x509690, 0x5095f0), {0, 0, 0, 0, true}};
    r.basic[2] = {ownTexts(0x5097b0, 0x509740, 0x5098e0), {0, 0, 0, 5, true}};
    r.basic[3] = {ownTexts(0x509850, 0x5099a0, 0x509940), {0, 0, 0, 5}};
    r.basic[4] = {ownTexts(0x509a90, 0x509a00, 0x509b40), {0, 0, 0, 5, true}};
    // 0x140358900 and 0x1403595d0
    r.drag = {ownTexts(0x509cf0, 0x509ca0, 0x509e10), ownTexts(0x509d80, 0x509ed0, 0x509e70)};
    r.flickBoth = {ownTexts(0x509f90, 0x509f20, 0x50a0b0), ownTexts(0x50a030, 0x50a160, 0x50a110)};
    r.flickPoint = {ownTexts(0x50a220, 0x50a1b0, 0x50a330), ownTexts(0x50a2c0, 0x50a3d0, 0x50a388)};
    r.flickChoice = {ownTexts(0x50a4a0, 0x50a420, 0x50a5a0), ownTexts(0x50a530, 0x50a640, 0x50a5f8)};
    r.touchBox.atPage = true;
    r.arrowRight = {0x230, 3, 0x70, 0x5c};
    r.arrowLeft = {0x2ab, 3, 0x6a, 0x5c};
    r.touchLanguages = true;
    // 0x140359870
    r.text1Notes = {ownTexts(0x50a950, 0x50a8c0, 0x50aab0), ownTexts(0x50aa30, 0x50abe0, 0x50ab70)};
    r.whiteWindowEnd = ownTexts(0x50a68c, 0x50a684, 0x50a694);
    r.otherWindowEnd = ownTexts(0x50a690, 0x50a6b0, 0x50a690);
    r.readColourHiddenAt = 1;

    r.complete = true;
}

void optionsPagesRulesOfKousai(OptionsPagesRules& r) {
    // 0x14035c110, 0x14035fc70, 0x140360ce0
    r.text2Note.atPage = r.mouseNote.atPage = true;
    r.systemNote = {0, -3, 0, 5};  // 13 below the text, not notePadX_ (16)
    r.englishHigher = true;
    r.noteColour = 0;  // 0x140fe8678, which nothing in the exe writes: the notes have no box
    r.systemNoteNarrower = 42;
    r.pageNameWidth = 456;
    r.pageMoreLeft = -19;
    r.pageMoreGap = -11;
    r.pageBack = {-48, 27};
    // 0x14035cc50
    r.voiceBack = {-67, 20};
    r.voiceNameWidth = 427;
    r.voiceRowHeight = 105;
    r.facePicture = ownText(0x50af38);
    r.facesMayStand = true;
    r.lastVoiceFace = -1;
    r.mouseNotes = {ownTexts(0x50b570, 0x50b6b0, 0x50b640), ownTexts(0x50b790, 0x50b710, 0x50b860)};
    r.windowSizeNote = ownTexts(0x50bb40, 0x50ba20, 0x50bc90);
    r.versionWords = ownText(0x50b918);
    r.versionColour = 0xff000000;
}

// ---- only KOUSAI_TOSHI.exe ----------------------------------------------------------------------------------------------

// In INIT 0x140355c10.
void OptionsMenu::setKousaiDrawing() {
    OptionsDrawing& look = layout_.look;
    Parts& parts = *engine_.parts;
    Canvas& canvas = *engine_.canvas;
    look.drawChoiceBox = [&parts](OptionsPage& page, int x, int y, int w, int h, int alpha) { kousaiChoiceBox(parts, page, x, y, w, h, alpha); };
    // 0x140362e60
    look.drawBar = [&parts, &canvas](OptionsPage& page, int x, int y, int w, int h, float at, int thumb) {
        const OptionsDrawing& own = page.layout.look;
        canvas.fillRectAtTask(real(x - 1 + w / 2), real(y + 3), 2.0f, real(h - 6), own.barLine, kModeNormal);
        parts.frame(own.barKnobRadius, real(own.barKnobX + x), real(own.barKnobY + y) + at + 3.0f, real(w), real(thumb - 6), 1, own.barKnob);
    };
    look.drawTick = kousaiTick;
    // 0x140363070: a picture behind the selected row's name, which moves with the page's background; else nothing.
    look.drawBack = [this](OptionsPage& page, Parts::Rectangles*, int x, int y, int, int, int light, bool, bool) {
        if (light == 0 || !namePicture_ || !background_) return;
        const OptionsDrawing& own = page.layout.look;
        namePicture_->setPlace(background_->drawX() + real(page.backX + own.insetX + x),
                               background_->drawY() + real(page.backY + own.insetY + y) + real((page.rowHeight - 107) / 2));
        namePicture_->drawPlain(0xff);
    };
}

// In START 0x140353530: a tab is as wide as the page's name, with room at both sides.
void OptionsMenu::addTextTabs() {
    const OptionsMenuRules::TextTabs& look = rules.textTabs;
    for (size_t l = 0; l < static_cast<size_t>(languageCount(engine_.game)); ++l) {
        const TextFont* font = engine_.fonts->find(look.size, static_cast<int>(l));
        int x = rules.tabsFrom[l];
        for (const auto& page : list_.pages) {
            const int text = font != nullptr ? engine_.fonts->width(*font, real(look.size), page->options->name[l], static_cast<int>(l)) : 0;
            const auto w = static_cast<int16_t>(text + look.padding[l] * 2 + look.wider[l]);
            ItemSelect::ItemSource source;
            source.used = true;
            source.x = x;
            source.y = layout_.viewTop - layout_.marginY + look.top;
            source.normalCut = {0, 0, w, static_cast<int16_t>(rules.tabHeight)};
            ItemSelect::Item& tab = list_.addPageButton(static_cast<int>(l), source);
            tab.draw = [this](ItemSelect::Item& item, ItemSelect::Cursor&) { drawTextTab(item); };
            x += w;
        }
    }
}

// 0x1403540c0
void OptionsMenu::drawTextTab(const ItemSelect::Item& item) {
    const OptionsMenuRules::TextTabs& look = rules.textTabs;
    const TextFont* font = engine_.fonts->find(look.size);
    if (font == nullptr || item.index < 0 || static_cast<size_t>(item.index) >= list_.pages.size()) return;
    const uint32_t colour = shownTab() == item.index ? look.shown : item.usable ? look.other : look.grey;
    const int y = (static_cast<int>(item.height) - look.lineHeight) / 2 + static_cast<int>(item.y);
    const int middle = static_cast<int>(item.width) / 2 + static_cast<int>(item.x);
    engine_.fonts->drawCentred(*font, real(middle), real(y), real(look.size), colour,
                               list_.pages[static_cast<size_t>(item.index)]->options->name[static_cast<size_t>(engine_.language)]);
}

// 0x140354830; 0x14034ddd0 draws one as it is.
void OptionsMenu::placeTurnPictures() {
    std::vector<ItemSelect::ItemSource> buttons(2);
    for (size_t i = 0; i < 2; ++i) {
        Image* const picture = pictures_.open(rules.turnPictures[i]);
        if (picture == nullptr) return;
        turnPictures_[i] = pictures_.track(*picture);
        picture->hide();
        picture->centreX = picture->centreY = {};  // the anchor of its texture (+0x5c, +0x5e) is cleared
        const std::array<int, 2>& place = i == 0 ? rules.turnBack : rules.turnOn;
        ItemSelect::ItemSource& source = buttons[i];
        source.used = true;
        source.x = place[0];
        source.y = place[1];
        source.normal = source.over = picture;
        source.normalCut = source.overCut = {0, 0, static_cast<int16_t>(picture->width), static_cast<int16_t>(picture->height)};
        source.value = source.value2 = kUnset;
    }
    list_.setTurnButtons(buttons);
    for (ItemSelect::Item& button : list_.turnButtons) {
        button.draw = [](ItemSelect::Item& item, ItemSelect::Cursor&) {
            if (item.normal != nullptr) item.normal->drawRect();
        };
        button.circle = {0, 0, 0};
        button.touchX = -10.0f;
        button.touchY = -16.0f;
        button.touchW = real(static_cast<int>(button.width) + 0x14);
        button.touchH = real(static_cast<int>(button.height) + 0x20);
    }
}

// In 0x140355980: while a page slides in, two parts of a picture lie over it at the edges, so that its rows come out from under them.
void OptionsMenu::drawStripSides() {
    if (!strip_ || list_.target == kUnset) return;
    strip_->setSource(115.0f, 1.0f, 113.0f, 988.0f);
    strip_->setPlace(0, 92);
    strip_->drawRect();
    strip_->setSource(1.0f, 1.0f, 112.0f, 988.0f);
    strip_->setPlace(1808, 92);
    strip_->drawRect();
}

}  // namespace nyan::luca
