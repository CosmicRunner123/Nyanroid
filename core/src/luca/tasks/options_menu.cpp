#include "nyan/luca/tasks/options_menu.hpp"

#include <algorithm>
#include <optional>
#include <utility>
#include <string_view>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/language_list.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/stage.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

using Colours = OptionsDrawing::Colours;
constexpr Colours all(uint32_t colour) { return OptionsDrawing::all(colour); }

}  // namespace

// ---- how the pages look ---------------------------------------------------------------------------------------------
//
// The exes put these numbers into global variables in the options' INIT; every page of rows of a game reads them there.
// `foot`: the height of the row of hints with its margin (task +0xcb8 and +0xd30). Some of what INIT writes is read by nobody
// and is left out: Kanon.exe 0x1404e7ce4, e8, ec and f8, 0x140507ff0 to 0x140507ffc, 0x140bfb480 to 0x140bfb48c.

// Kanon.exe 0x140303b90. AIR.exe 0x140302eb0 has the same but for some colours.
static void lookOfKanon(OptionsLayout& layout, ItemSelect::OptionsLook& list, int height, int foot) {
    layout.bottomGap = foot + 2;
    layout.marginX = 16;
    layout.marginY = 12;
    layout.givenHeight = (height - layout.bottomGap) + layout.topExtra - 98;
    layout.nameWidth = 348;
    layout.columnGap = 10;
    layout.choicesWidth = 708;
    layout.top = 74;
    layout.rowHeight = 72;
    layout.rowGap = 6;

    list.radius = 6;
    list.frameEdge = 2;
    list.colours = all(0x00463f3d);  // nothing is seen of it

    OptionsDrawing& look = layout.look;
    look.radius = 0;
    look.back = {all(0xffffffff), all(0xff46b4ff)};
    look.light = {all(0xfffaf0d7), all(0xfff5ebb4)};
    look.edge[0] = all(0xfffaf0d7);
    look.line = 0xfffaf0d7;
    look.name = {0xff000000, 0xff32449e};
    look.choiceDown = -1;
    look.choice = all(0xff000000);
    look.chosen = all(0xffffffff);
    look.label = all(0xff000000);
    look.numberX = 0;
    look.numberY = -3;
    look.box = {{{0x4e, 2, 0x20, 0x4c}, {0x6e, 2, 8, 0x4c}, {0x76, 2, 0x20, 0x4c}}};
    look.boxX = 0;
    look.knobOfSteps = look.knobOfSlider = {0x120, 0x54, 0x24, 0x24};
    look.knobW = 16;
    look.knobH = 28;
    look.knobRadius = 8;
    look.knob = all(0xffc8aa8c);
    look.tickLength = 10;
    look.tickMarkLength = 12;
    look.groove = {0xffaaaaaa, 0x00aaaaaa, 0xffaaaaaa};
    look.tick = 0xffaaaaaa;
    look.tickMark = 0xffc8c8c8;
    look.tickOver = 0xffc8c8c8;
    look.filled = {0x50ffd782, 0xffffd782, 0x50ffd782};
    look.barWidth = 12;
    look.barX = -7;
    look.barY = 0;
    look.barKnobX = look.barKnobY = 0;
    look.barLine = 0xffb4a096;
    look.barKnob = 0xffffffff;
    look.barKnobRing = 0xffaa6432;
}

// AIR.exe 0x140302eb0.
static void lookOfAir(OptionsLayout& layout, ItemSelect::OptionsLook& list, int height, int foot) {
    lookOfKanon(layout, list, height, foot);
    OptionsDrawing& look = layout.look;
    look.light[0] = all(0xfffaf0e1);
    look.edge[0] = all(0xffebe1d7);
    look.line = 0xffebe1d7;
    look.filled = {0x50ffd796, 0xffffd796, 0x50ffd796};
    look.barLine = 0xffc8b9b4;
    look.barKnobRing = 0xffc8785f;
}

// LUNARiA.exe 0x140300d00.
static void lookOfLunaria(OptionsLayout& layout, ItemSelect::OptionsLook& list, int foot) {
    layout.nameWidth = 534;
    layout.columnGap = 24;
    layout.choicesWidth = 1170;
    layout.top = 0;
    layout.bottomGap = foot + 18;
    layout.givenHeight = 849;
    layout.marginX = 24;
    layout.marginY = 18;
    layout.rowHeight = 108;
    layout.rowGap = 7;

    list.radius = 8;
    list.colours = all(0xccffffff);
    list.ring = 0xcce6e6e6;
    list.frameCells = {{{0, 0, 26, 26},
                        {26, 0, 24, 26},
                        {126, 0, 26, 26},
                        {0, 26, 26, 24},
                        {26, 26, 24, 24},
                        {126, 26, 26, 24},
                        {0, 126, 26, 26},
                        {26, 126, 24, 26},
                        {126, 126, 26, 26}}};
    list.frameEdge = layout.marginY;
    list.frameAlpha = 0xdc;

    OptionsDrawing& look = layout.look;
    look.boxHeight = 64;    // 0x1404e8cc4
    look.boxRadius = 30;    // 0x1404e8cc8
    look.edgeWidth = 3;     // 0x1404e8ccc
    look.barKnobRadius = 6; // 0x1404e8cd8
    look.boxColours = all(0xebd7c323);  // 0x140509c90; 0x140c026c0 and 0x140c026d0 stay 0
    look.steadyLight = true;  // 0x1405890e9: only LUNARiA.exe sets it
    // INIT also has a function draw the sliders' knob (0x140c02730, 0x14030e250). It does what the rows' drawing does with a
    // knob from a picture, to the pixel, so it is left out.
    look.radius = 0;
    look.back = {all(0xffffffff), all(0xff46b4ff)};
    look.light = {all(0xffffe1dc), all(0xfff5ebb4)};
    look.edge[0] = all(0xff867c75);
    look.lightEdge[0] = all(0x00ffffff);
    look.line = 0xff867c75;
    look.name = {0xff000000, 0xff000000};
    look.choiceDown = -2;
    look.choice = all(0xff000000);
    look.chosen = all(0xffffffff);
    look.label = all(0xff000000);
    look.numberX = 0;
    look.numberY = -3;
    look.boxX = 0;
    look.knobOfSteps = look.knobOfSlider = {0x352, 1, 0x42, 0x3e};
    look.knobW = 24;
    look.knobH = 42;
    look.knobRadius = 12;
    look.knob = all(0xffc8aa8c);
    look.tickLength = 15;
    look.tickMarkLength = 18;
    look.groove = {0xffd7c869, 0x00d7c869, 0x50d7c869};
    look.tick = look.tickMark = look.tickOver = 0xff3b3b3b;
    look.filled = {0xffd7c323, 0xffd7c323, 0xffd7c323};
    look.barWidth = 18;
    look.barX = -10;
    look.barY = 0;
    look.barKnobX = look.barKnobY = 0;
    look.barLine = 0xffb4a096;
    look.barKnob = 0xffffffff;
}

// fitted: the colours of the two, from their sheets of parts, as LUNARiA.exe's are those of its sheet. Not checked in
// SummerPocketsRB.exe, not checked in LOOPERS.exe.
static void lookOfSummerPockets(OptionsLayout& layout, ItemSelect::OptionsLook& list, int foot) {
    // fitted: a PC screenshot of the first page, to the pixel. What is not on it is LUNARiA.exe's (guess).
    lookOfLunaria(layout, list, foot);
    layout.nameWidth = 512;
    layout.columnGap = 32;
    layout.choicesWidth = 1188;
    layout.marginX = 20;
    layout.marginY = 14;
    layout.rowHeight = 94;

    list.radius = 0;
    list.ring = 0;
    list.frameCells = {};
    list.colours = all(0xffffffff);

    OptionsDrawing& look = layout.look;
    look.insetY = 10;
    look.edgeWidth = 2;
    look.boxHeight = 52;
    look.boxRadius = 24;
    look.boxColours = all(0xebbeaf00);
    look.steadyLight = false;
    look.back[0] = all(0xffffffeb);
    look.light = {all(0xfff5f5aa), all(0xfff5f0b4)};  // Data: the sheet's lit plate
    look.edge[0] = all(0xffdcdca0);
    look.line = 0xffdcdca0;
    look.name[0] = 0xff1e1e1e;
    look.choice = look.label = all(0xff8c8c8c);
    look.knobOfSteps = look.knobOfSlider = {848, 2, 64, 68};
    look.tick = 0xff968250;
    look.tickMark = look.tickOver = 0xffaa9128;
    look.groove = {0xffcbc1a8, 0x00cbc1a8, 0xa0ffffff};
    look.filled = {0xffbfac00, 0xffbfac00, 0xffbfac00};
}

static void lookOfLoopers(OptionsLayout& layout, ItemSelect::OptionsLook& list, int foot) {
    lookOfLunaria(layout, list, foot);
    layout.givenHeight = 827;  // its tabs are 22 higher
    OptionsDrawing& look = layout.look;
    constexpr uint32_t magenta = 0xff8200d2, lime = 0xff5afac8;
    list.colours = all(0xf0202020);
    look.boxColours = all(magenta);
    look.boxRadius = 8;                             // Data: the sheet's plate, whose white corners are left out here
    look.choice = look.label = all(0xffffffff);     // fitted: the rows stand on a dark ground
    look.back = {all(0xffffffff), all(magenta)};
    look.light = {all(0xffc8ffee), all(lime)};
    look.edge[0] = all(0xff505050);
    look.line = 0xff505050;
    look.groove = {0xffa0a0a0, 0x00a0a0a0, 0x50a0a0a0};
    look.filled = {lime, lime, lime};
}

// CARTAGRA.exe 0x140365f80.
static void lookOfCartagra(OptionsLayout& layout, ItemSelect::OptionsLook& list, int foot) {
    layout.nameWidth = 534;
    layout.columnGap = 24;
    layout.choicesWidth = 1088;
    layout.top = 0;
    layout.bottomGap = foot + 30;
    layout.givenHeight = 840;
    layout.marginX = 24;
    layout.marginY = 18;
    layout.rowHeight = 92;
    layout.rowGap = 7;

    list.radius = 8;
    list.colours = all(0xff0c0c0c);

    OptionsDrawing& look = layout.look;
    look.boxHeight = 60;
    look.boxRadius = 24;
    look.edgeWidth = 3;
    look.barKnobRadius = 6;
    look.boxColours = all(0xebbe825a);  // nothing is seen of the box: noChoiceBox
    look.radius = 0;
    look.back = {Colours{0xff0c0c0c, 0xff181818, 0xff0c0c0c, 0xff181818}, all(0xff46b4ff)};
    look.light = {all(0xffc8c8c8), all(0xfff5ebb4)};
    look.edge[0] = all(0);
    look.lightEdge[0] = all(0xffffffff);
    look.line = 0;
    look.name = {0xffffffff, 0xff32449e};
    look.choiceDown = -2;
    look.choice = all(0xff787878);
    look.chosen = all(0xffffbe69);
    look.label = all(0xff787878);
    look.numberX = 0;
    look.numberY = 5;
    look.boxX = 0;
    look.knobW = 24;
    look.knobH = 42;
    look.knobRadius = 12;
    look.knob = all(0xffc8aa8c);
    look.trackShift = 6;
    look.trackDown -= 2;
    look.tickLength = 15;
    look.tickMarkLength = 18;
    look.groove = {0xffaaaaaa, 0x00aaaaaa, 0xffaaaaaa};
    look.tick = look.tickMark = look.tickOver = 0xff3c3c3c;
    look.filled = {0x50ff7e39, 0xffffba39, 0x50ff7e39};
    look.barWidth = 18;
    look.barX = -10;
    look.barY = 0;
    look.barKnobX = look.barKnobY = 0;
    look.barLine = 0xff333333;
    look.barKnob = 0xff959595;
}

// ---- the games --------------------------------------------------------------------------------------------------------

namespace {

constexpr uint64_t kBase = 0x140000000;
constexpr int kPlainPicture = 65000;  // of one colour, made by the engine
constexpr int kCloseHint = 0;
constexpr int kTwoFingersRow = 4;     // of the page Touch: the row the hint for the languages belongs to (0x14030f2c0)
// Pad B, Escape and X (0x4000800004000).
constexpr uint64_t kClose = bits(Key::Cancel, Key::Escape, Key::X);

constexpr ExeTexts at(uint32_t japanese, uint32_t english, uint32_t chinese) { return exeTexts(japanese, english, chinese); }

Services& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: the options without a task list");
    return engine;
}

template <size_t... I>
std::array<LanguageTexts, sizeof...(I)> notesOf(Services& services, std::index_sequence<I...>) {
    return {((void)I, LanguageTexts(services))...};
}
template <size_t N>
std::array<LanguageTexts, N> notes(Services& services) {
    return notesOf(services, std::make_index_sequence<N>{});
}

// The row that changes a setting; the number of rows if there is none. (The exes look for the row's Japanese name, letter
// by letter, without the case of Latin letters: Kanon.exe 0x140305410 has it three times.)
int rowOf(const OptionsPage& page, const int* setting) {
    int i = 0;
    for (const auto& row : page.rows()) {
        if (row->value == setting) break;
        ++i;
    }
    return i;
}

// Kanon.exe 0x140285d20 (the mouse) and 0x1402a6ac0 (the first pointer): the point is in the box, which stands where the
// running task does.
bool inBox(const Services& services, Point point, int x, int y, int w, int h) {
    float left = static_cast<float>(x) - 0.0f, top = static_cast<float>(y) - 0.0f;
    if (const FiberTask* task = services.tasks->current()) {
        left += task->x();
        top += task->y();
    }
    if (point.x < left || static_cast<float>(w) + 0.0f + left <= point.x || point.y < top) return false;
    return point.y < static_cast<float>(h) + 0.0f + top;
}

// What Kanon.exe and AIR.exe share: the code of all functions of this file is the same in both but for the numbers.
void rulesOfKanonAndAir(OptionsMenuRules& r) {
    r.turn = OptionsMenuRules::Turn::BesideRows;
    r.turnBack = {9, 43};
    r.turnOn = {19, 43};
    r.turnCut = {ItemCut{203, 2, 30, 30}, ItemCut{235, 2, 30, 30}};
    r.turnCutOver = {ItemCut{203, 32, 30, 30}, ItemCut{235, 32, 30, 30}};
    r.tabHeight = 60;
    r.noteNarrower = 0;
    r.noteTextNarrower = 28;
    r.noteSize = {27, 27, 27};
    r.noteLineSpacing = {7, 7, 7};
    r.noteTextColour = 0xff000000;
    r.notePad = 12;
    r.noteGap = 7;
    r.noteRadius = 8;
    r.basicRowHeight = r.mouseRowHeight = 57;  // task +0x60c4, AIR.exe +0x6424
    r.voicePage = {64, 60, 9, -1, 30, 46};
    r.arrowRight = {266, 2, 76, 61};
    r.arrowLeft = {346, 2, 76, 61};
    r.touchLanguages = true;
    r.childLanguageList = true;
}

}  // namespace

// Throws nothing: a game whose screen isn't written yet says so when the screen is opened (OptionsMenuRules::complete).
OptionsMenuRules optionsMenuRulesFor(LucaGame game) {
    OptionsMenuRules r;
    switch (game) {
        case LucaGame::Harmonia: optionsMenuRulesOfHarmonia(r); break;
        case LucaGame::SnowGlobe: optionsMenuRulesOfSnowGlobe(r); break;
        case LucaGame::KousaiToshi: optionsMenuRulesOfKousai(r); break;
        case LucaGame::Kanon:
            rulesOfKanonAndAir(r);
            r.look = lookOfKanon;
            r.background = 64119;
            r.allTabs = 64132;
            r.tabsOver = {64135, 0, 0};
            r.tabsPressed = 64138;
            r.plainTitle = 0x499c60;
            r.preview = 0x499bc8;
            r.sampleBackground = 0x499be8;
            r.sampleWindow = 0x499c68;
            r.sheet = 0x499c30;
            r.longSteps = {0x499be8, 0x499bc8, 0x499c18, 0x499c00, 0x499c48, 0x499c30};
            // Static data 0x14001cf10; INIT makes each width the distance to the next tab.
            r.tabsFrom = {220, 244, 246};
            r.tabWidths = {{{78, 134, 140, 120, 100, 148, 98, 98, 120},
                            {106, 96, 102, 114, 104, 152, 118, 108, 150},
                            {150, 118, 118, 104, 102, 102, 102, 104, 102}}};
            r.basic[0].text = at(0x49a0b0, 0x49a240, 0x49a1a0);
            r.basic[2].text = at(0x49a360, 0x49a2f0, 0x49a490);
            r.basic[3].text = at(0x49a400, 0x49a560, 0x49a500);
            r.drag = {at(0x49a6e0, 0x49a690, 0x49a800), at(0x49a770, 0x49a8c0, 0x49a860)};
            r.flickBoth = {at(0x49a980, 0x49a910, 0x49aaa0), at(0x49aa20, 0x49ab70, 0x49ab00)};
            r.flickPoint = {at(0x49ac30, 0x49abc0, 0x49ad40), at(0x49acd0, 0x49ade0, 0x49ad98)};
            r.flickChoice = {at(0x49aeb0, 0x49ae30, 0x49afb0), at(0x49af40, 0x49b050, 0x49b008)};
            r.text1Notes = {at(0x49b320, 0x49b4d0, 0x49b410), at(0x49b5c0, 0x49b560, 0x49b650)};
            r.whiteWindowEnd = at(0x49b09c, 0x49b094, 0x49b0a4);
            r.otherWindowEnd = at(0x49b0a0, 0x49b0c0, 0x49b0a0);
            r.complete = true;
            break;
        case LucaGame::Air:
            rulesOfKanonAndAir(r);
            r.look = lookOfAir;
            r.background = 64120;
            r.allTabs = 64133;
            r.tabsOver = {64136, 0, 0};
            r.tabsPressed = 64139;
            r.plainTitle = 0x4920f8;
            r.preview = 0x492060;
            r.sampleBackground = 0x492080;
            r.sampleWindow = 0x492100;
            r.sheet = 0x4920c8;
            r.longSteps = {0x492080, 0x492060, 0x4920b0, 0x492098, 0x4920e0, 0x4920c8};
            // Static data 0x14001d500.
            r.tabsFrom = {244, 244, 246};
            r.tabWidths = {{{81, 130, 136, 117, 96, 143, 96, 95, 142},
                            {106, 96, 102, 114, 104, 152, 118, 108, 125},
                            {150, 118, 118, 104, 102, 102, 102, 104, 102}}};
            r.arrowRight = {266, 2, 76, 61};  // 0x14056c4d8
            r.basic[0].text = at(0x492640, 0x492590, 0x4927b0);
            r.basic[2].text = at(0x492710, 0x4928c0, 0x492850);
            r.basic[3].text = at(0x492990, 0x492930, 0x492a30);
            r.drag = {at(0x492b40, 0x492c40, 0x492be0), at(0x492ce0, 0x492c90, 0x492e10)};
            // AIR.exe 0x1403053d0, read at 0x140305c6e to 0x140305dc8: the first pair if the goal is 0 or has bit 1 without
            // bit 0, the second with both bits, the third without bit 1. (Run in the interpreter the goal is 0, hence the
            // first pair there.)
            r.flickPoint = {at(0x492d70, 0x492ed0, 0x492e70), at(0x492f90, 0x492f40, 0x4930a0)};
            r.flickBoth = {at(0x493000, 0x493140, 0x4930e0), at(0x493200, 0x4931b0, 0x493310)};
            r.flickChoice = {at(0x493280, 0x4933c0, 0x493360), at(0x493490, 0x493440, 0x493500)};
            r.flickNothingIsPoint = true;
            r.text1Notes = {at(0x493870, 0x4937e0, 0x4939d0), at(0x493950, 0x493b00, 0x493a90)};
            // AIR.exe 0x140307c20, the same code as Kanon.exe 0x140308540 (qd.py: ratio 1.000), read in its order.
            r.whiteWindowEnd = at(0x4934f8, 0x493548, 0x493540);
            r.otherWindowEnd = at(0x493558, 0x493550, 0x493558);
            // AIR.exe 0x140304770 (the notes of Basic) has a fourth note, for the row of the skipping speed, as LUNARiA.exe
            // 0x1403023d0 does; its page has no such row and AIR.exe 0x140303620 gives the note no text, so nothing is seen
            // of it. An English one would stand 5 lower.
            r.basic[4].box.englishDown = 5;
            // The left arrow's cut, the turn buttons' places and cuts (0x14056c718, 0x14056c768, 0x14047a910) are the same
            // numbers as Kanon.exe's.
            r.complete = true;
            break;
        case LucaGame::Lunaria:
            r.look = [](OptionsLayout& layout, ItemSelect::OptionsLook& list, int, int foot) { lookOfLunaria(layout, list, foot); };
            optionsMenuRulesOfLunaria(r);
            break;
        case LucaGame::Cartagra:
            r.look = [](OptionsLayout& layout, ItemSelect::OptionsLook& list, int, int foot) { lookOfCartagra(layout, list, foot); };
            optionsMenuRulesOfCartagra(r);
            break;
        case LucaGame::SummerPocketsRB:
            r.look = [](OptionsLayout& layout, ItemSelect::OptionsLook& list, int, int foot) { lookOfSummerPockets(layout, list, foot); };
            optionsMenuRulesOfSummerPockets(r);
            break;
        case LucaGame::Loopers:
            r.look = [](OptionsLayout& layout, ItemSelect::OptionsLook& list, int, int foot) { lookOfLoopers(layout, list, foot); };
            optionsMenuRulesOfLoopers(r);
            break;
        case LucaGame::LittleBusters:  // not used: it has its own page, early_config_win.hpp
        case LucaGame::Unknown: break;
    }
    return r;
}

// ---- the task ---------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140301e20 (it sets no flags of the task; the place the list was at begins as page -1).
OptionsMenu::OptionsMenu(Engine& engine)
    : Task(*checked(engine).tasks),
      rules(optionsMenuRulesFor(engine.game)),
      pagesRules(optionsPagesRulesFor(engine.game)),
      engine_(engine),
      host_(makeOptionsHost(engine)),
      pictures_(engine),
      sheet_(engine),
      knob_(engine),
      list_(engine),
      hints_(engine),
      slide_(engine),
      sample_(engine),
      text1Notes_(notes<2>(engine)),
      basicNotes_(notes<5>(engine)),
      touchNotes_(notes<5>(engine)),
      touchOther_(engine),
      soundNotes_(notes<6>(engine)),
      voiceNotes_(notes<2>(engine)),
      keyboardNotes_(notes<8>(engine)),
      keyboardOther_(engine),
      mouseNotes_(notes<2>(engine)),
      systemNote_(engine) {
    if (!engine.exe || !identifyExe(*engine.exe).knownBuild) fail("Luca System: the options can't be read from this build of the exe");
}

// Kanon.exe 0x140302200 (slot 0) and 0x140301b90.
OptionsMenu::~OptionsMenu() = default;

OptionsPage::Host& OptionsMenu::pageHost() { return *host_; }
Options& OptionsMenu::options() const { return *engine_.options; }

void OptionsMenu::furnish(ItemSelect& list) {
    list.optionsLook = &listLook_;
    list.makeOptionsPage = [this] { return std::make_unique<OptionsPage>(engine_, *host_, layout_); };
}

std::string exeString(const ExeImage& exe, uint32_t where) {
    const bool own = (where & OptionWords::kOwn) != 0;
    return exe.string((kBase + (where & ~OptionWords::kOwn)) | (own ? ExeImage::kHere : 0));
}

OptionsPage::Texts OptionsMenu::words(const ExeTexts& where) const {
    OptionsPage::Texts texts;
    for (size_t l = 0; l < texts.size(); ++l)
        if (where.at[l] != 0) texts[l] = utf8ToUtf16(exeString(*engine_.exe, where.at[l]));
    return texts;
}

std::string OptionsMenu::pictureName(uint32_t where) const { return exeString(*engine_.exe, where); }

bool OptionsMenu::helpOpen() const {
    for (const auto& page : list_.optionsPages)
        if (page->helpOpen) return true;
    return false;
}

// Kanon.exe 0x14008fa90 of 0x1416406b8, written out in 0x140305d50: what a jump goes to, bit 0 choices and bit 1 jump points.
// It is the script's variable while the script or the save page runs, else 1.
int OptionsMenu::jumpGoal() {
    if (engine_.script().startedWithParents() || engine_.saveLoad().startedWithParents()) return engine_.script().variable(kVarJumpGoal);
    return 1;
}

// Kanon.exe 0x140303b90, CARTAGRA.exe 0x140365f80, LUNARiA.exe 0x140300d00, AIR.exe 0x140302eb0. The widths of the tabs,
// which the exes work out here from where the tabs begin, are in the rules as they come out.
void OptionsMenu::init() {
    // The task's size is the screen's here (+0xc70, +0xc74).
    const int w = engine_.width, h = engine_.height;
    if (rules.look) rules.look(layout_, listLook_, h, engine_.style->guide.lineHeight + engine_.style->guide.bottomMargin);
    smallRowHeight_ = rules.mouseRowHeight;
    notePadX_ = rules.notePad;
    noteGap_ = rules.noteGap;
    noteRadius_ = rules.noteRadius;
    value264cc_ = rules.voicePage[0];
    value264d0_ = rules.voicePage[1];
    value264d4_ = rules.voicePage[2];
    value264d8_ = rules.voicePage[3];
    value264dc_ = rules.voicePage[4];
    value264e4_ = rules.voicePage[5];
    // (The inset of the sample text's window, 0x140507fe0, is TextSampleRules'.)

    // Kanon.exe and AIR.exe; with the numbers of Kanon.exe (9, 43), (19, 43) and 1280 x 720 this gives (8, 346) and
    // (1240, 346), as its INIT leaves them when it is run in the interpreter.
    if (rules.turn == OptionsMenuRules::Turn::BesideRows) {
        turnBackAt_ = {rules.turnBack[0] - 1, (h - 0x50) / 2 + rules.turnBack[1] - 0x11};
        turnOnAt_ = {w + rules.turnOn[0] - 0x3b, (h - 0x50) / 2 + rules.turnOn[1] - 0x11};
    }

    if (rules.knob != 0) setCartagraDrawing();
    if (rules.namePicture != 0) setKousaiDrawing();

    if (rules.childLanguageList) tasks().add(engine_.languageList(), "task::LanguageList");
    // Those the engine has (tasks/registry.cpp): CARTAGRA.exe 0x140365f80 has the first in place of the list of languages;
    // the voices' volumes are Kanon.exe's object 0x14167e6b0. task::ManualHelp is 0x140bd23e0.
    for (const char* name : {"task::ShortcutMenuMinimum", "task::OptionsSampleVoiceAdjust", "task::ManualHelp"})
        if (Task* task = engine_.findTask(name)) tasks().add(*task, name);
}

// Slot 1. Kanon.exe 0x140302240, CARTAGRA.exe 0x140363f30, LUNARiA.exe 0x1402ff240, AIR.exe 0x140301370: the key for the
// next language, while the screen stands still.
void OptionsMenu::beforeFibers() {
    if (!hasFocus() || slide_.state != SlideScreen::Resting) return;
    for (const auto& page : list_.optionsPages)
        if (page->openedSomething) return;  // 0x140583aad
    if (engine_.languageIndicator().nextLanguage()) sample_.restart();
}

// Slot 77. Kanon.exe 0x1403022b0, AIR.exe 0x1403013e0 (the same), LUNARiA.exe's 78: 0x1402ff2b0 (eight pictures, two of them
// named with the platform and the screen's width: longStepName()): a long piece of work elsewhere has time to bring one of
// the screen's pictures into memory; it makes a picture, opens it and lets it go.
void OptionsMenu::onLongStep(int step, int /*percent*/) {
    if (step < 0 || step >= static_cast<int>(rules.longSteps.size())) return;
    Image picture(engine_);
    const std::optional<int> id = engine_.files->find(FileKind::Images, longStepName(rules.longSteps[static_cast<size_t>(step)]));
    // Opening it asks for its files (0x140107750); then it lets them go (slot 9, 0x140109410), and they stay read.
    if (!id || *id < 0) return;
    picture.open(*id);
    picture.drop();
}

// Slot 68. Kanon.exe 0x1403033e0, CARTAGRA.exe 0x140365630, AIR.exe 0x140302730: the title takes its picture anew.
void OptionsMenu::onLanguageChange() {
    TitleMenu& title = engine_.titleMenu();
    if (title.startedWithParents()) title.retakePicture(false);
}

// ---- START ------------------------------------------------------------------------------------------------------------

// Slot 14. Kanon.exe 0x1403023e0, AIR.exe 0x140301510 (the same but for the numbers of the pictures). LUNARiA.exe
// 0x1402ff5a0: no picture for the sample's window and none for a pressed tab, narrower notes, hints of its own colour, the
// turn buttons placed here; it also works out the tabs' widths here, which the rules hold as they come out.
void OptionsMenu::onStart() {
    if (!rules.complete) fail("Luca System: the options screen of this game is not written yet (see optionsMenuRulesFor)");
    // CARTAGRA.exe 0x1403641e5
    if (rules.stopsRunningAtStart && parent() != &engine_.systemMenu()) engine_.script().stopSkippingForPage();
    takesInput = true;
    tasks().findActive();
    // (The exe reads the clock here and does nothing with it.)
    openPictures();
    noteWidth_ = rules.noteWidth != 0 ? rules.noteWidth : layout_.viewWidth - width * rules.noteNarrower / 0x500;  // LUNARiA.exe 0x1402ffb4b: 20 of 1280

    furnish(list_);
    makeBasicPage();
    makeText1Page();
    makeText2Page();
    makeSoundPage();
    makeVoicePage();
    makeKeyboardPage();
    makeMousePage();
    makeTouchPage();
    makeSystemPage();
    addTabs();

    hints_.setUp(GuideButtons::kRight, true);
    hints_.add(kCloseHint, bit(Key::X), engine_.dialog().fixedText(FixedText::HintClose));
    if (rules.hintColour != 0) hints_.setColours(rules.hintColour, rules.hintColour);  // LUNARiA.exe 0x14021bbb0
    if (rules.hintColours[0] != 0) hints_.setColours(rules.hintColours[0], rules.hintColours[1]);
    if (rules.hintText[0] != 0) hints_.setTextColours(rules.hintText, rules.hintGreyText);
    if (rules.closeHintWidest) {  // HarmoniaFHD.exe 0x1402e91a0, its end
        const auto texts = engine_.dialog().fixedText(FixedText::HintClose);
        int widest = 0;
        for (int l = 0; l < languageCount(engine_.game); ++l) {
            const int size = engine_.style->guide.size[static_cast<size_t>(l)];
            const TextFont* font = engine_.fonts->find(size, l);
            if (font != nullptr)
                widest = std::max(widest, size + engine_.fonts->width(*font, static_cast<float>(size), texts[static_cast<size_t>(l)], l));
        }
        std::array<int, kMostLanguages> widths{};
        widths.fill(widest);
        hints_.setWidths(kCloseHint, widths);
    }
    // The pages' own hints get the colours of this row (0x14021fd80, written out).
    for (const auto& page : list_.optionsPages) page->hints.copyColours(hints_);

    drawsRows_ = true;
    engine_.clock->countNextAsOne();
    list_.wraps = true;
    placeTurnButtons();
    list_.goTo(lastPlace_);
    if (rules.mouseTakesNoRow && engine_.input->device == Device::Mouse) {  // CARTAGRA.exe 0x14036508c
        for (const auto& page : list_.pages) {
            page->cursor.item = -1;
            list_.last.item = -1;
            if (page->options != nullptr) page->options->selected = -1;
        }
    }
    list_.hoverOnly = 1;
    list_.start();
}

// The first part of Kanon.exe 0x1403023e0.
void OptionsMenu::openPictures() {
    const auto find = [this](uint32_t where) {
        const std::optional<int> id = engine_.files->find(FileKind::Images, longStepName(where));
        return id && *id >= 0 ? *id : 0;
    };
    sample_.background.open(rules.sampleBackgroundNumber != 0 ? rules.sampleBackgroundNumber : find(rules.sampleBackground));
    sample_.background.setPlace2(0, -1);
    if (rules.sampleWindow != 0) {  // LUNARiA.exe has none: the window is a plain box
        sample_.window.open(find(rules.sampleWindow));
        sample_.window.setPlace2(0, -1);
    }
    if (rules.sampleWindowNumbers[0] != 0) sample_.window.open(rules.sampleWindowNumbers[0]);
    if (rules.sampleWindowNumbers[1] != 0) sample_.windowOver.open(rules.sampleWindowNumbers[1]);
    if (Image* picture = rules.previewNumber != 0 ? pictures_.open(rules.previewNumber) : pictures_.open(longStepName(rules.preview))) picturePreview_ = pictures_.track(*picture);

    if (Image* picture = rules.backgroundName != 0 ? pictures_.open(pictureName(rules.backgroundName)) : pictures_.open(rules.background)) {
        background_ = pictures_.track(*picture);
        picture->show();
        // CARTAGRA.exe 0x14016dfb0, planetarian_SnowGlobe.exe 0x140118e60
        if (rules.backgroundName != 0 || engine_.game == LucaGame::SnowGlobe) picture->setSize(width, height);
    }
    if (rules.allTabs != 0) {
        if (Image* picture = pictures_.open(rules.allTabs)) tabsShown_ = pictures_.track(*picture);
    }
    if (rules.strip != 0) {
        if (Image* picture = pictures_.open(rules.strip)) strip_ = pictures_.track(*picture), picture->hide();
    }
    if (rules.namePicture != 0) {
        if (Image* picture = pictures_.open(rules.namePicture)) namePicture_ = pictures_.track(*picture), picture->hide();
    }
    if (rules.tabs[0] != 0) {
        openTabsOfCartagra();
    } else if (rules.tabsOver[0] == 0) {
        // KOUSAI_TOSHI.exe's are written
    } else if (Image* picture = pictures_.open(rules.tabsOver[0])) {
        tabsOver_[0] = pictures_.track(*picture);
    }
    if (rules.tabsPressed != 0) {  // LUNARiA.exe has none
        if (Image* picture = pictures_.open(rules.tabsPressed)) tabsPressed_ = pictures_.track(*picture);
    }
    if (tabsShown_) tabsShown_->show();
    if (tabsShown_ && rules.tabsStart.w != 0) {
        ImageRef& start = pictures_.add(*tabsShown_);
        start.setSource(rules.tabsStart.x, rules.tabsStart.y, rules.tabsStart.w, rules.tabsStart.h);
        start.show();
    }

    layout_.place(width, height);  // 0x14003eaf0, which also forgets that a voice was tried (0x140583aac)
    for (const auto& page : list_.optionsPages) page->voiceTried = false;
    sample_.setUp();
    sheet_.open(rules.sheetNumber != 0 ? rules.sheetNumber : find(rules.sheet));
    layout_.look.sheet = &sheet_;
}

// In Kanon.exe 0x1403023e0: a tab for every page, in each language's own widths. A tab has no picture of its own at rest:
// the row of all tabs is one picture behind them. CARTAGRA.exe 0x1403641a0 has pictures of the tabs alone, at rest and shown,
// for each language.
void OptionsMenu::addTabs() {
    if (rules.textTabs.size != 0) return addTextTabs();
    const bool ownPictures = rules.tabs[0] != 0;
    const Image* pressed = tabsPressed_.get();
    for (int language = 0; language < languageCount(engine_.game); ++language) {
        const size_t l = static_cast<size_t>(language);
        const Image* over = tabsOver_[ownPictures ? l : 0].get();
        int x = rules.tabsFrom[l];
        const int cutFrom = rules.tabsCutFromZero ? x : 0;
        for (int i = 0; i < kOptionsTabs; ++i) {
            const int16_t w = rules.tabWidths[l][static_cast<size_t>(i)];
            const ItemCut cut{static_cast<int16_t>(x - cutFrom), 0, w, static_cast<int16_t>(rules.tabHeight)};
            ItemSelect::ItemSource source;
            source.used = true;
            source.x = x;
            source.y = 0;
            if (ownPictures) {
                source.normal = tabs_[l].get();
                source.normalCut = cut;
            }
            source.over = over;
            source.pressed = pressed;
            source.overCut = cut;
            if (rules.tabsPressed != 0) source.pressedCut = cut;  // LUNARiA.exe 0x1402ff5a0 leaves both empty
            list_.addPageButton(language, source);
            x += w;
        }
        for (ItemSelect::Item& tab : list_.pageButtons[l])
            tab.draw = [this](ItemSelect::Item& item, ItemSelect::Cursor&) { drawTab(item); };
    }
}

// Kanon.exe 0x140302fe0, AIR.exe 0x140302260, LUNARiA.exe 0x140300130.
void OptionsMenu::placeTurnButtons() {
    if (rules.turn == OptionsMenuRules::Turn::OwnPicture) {
        placeTurnButtonsOfCartagra();
        return;
    }
    if (rules.turn == OptionsMenuRules::Turn::OwnPictures) return placeTurnPictures();
    const bool inMargin = rules.turn == OptionsMenuRules::Turn::InMargin;
    if (inMargin) placeTurnButtonsInMargin();
    std::vector<ItemSelect::ItemSource> buttons(2);
    for (size_t i = 0; i < 2; ++i) {
        ItemSelect::ItemSource& source = buttons[i];
        const std::array<int, 2>& place = i == 0 ? turnBackAt_ : turnOnAt_;
        source.used = true;
        source.x = place[0];
        source.y = place[1];
        source.normal = &sheet_;
        if (inMargin) source.over = &sheet_;  // Kanon.exe gives none: the item takes the other cut of the same picture
        source.normalCut = rules.turnCut[i];
        source.overCut = rules.turnCutOver[i];
        source.value = source.value2 = kUnset;
    }
    list_.setTurnButtons(buttons);
    for (ItemSelect::Item& button : list_.turnButtons) {
        button.draw = [this](ItemSelect::Item& item, ItemSelect::Cursor&) { drawTurnButton(item); };
        button.circle = {0, 0, 0};
        // It reacts in a larger box than its picture. (The exe stores whole numbers here.)
        button.touchX = static_cast<float>(static_cast<int>(button.x) + 10);
        button.touchY = static_cast<float>(static_cast<int>(button.y) + 0x10);
        button.touchW = static_cast<float>(static_cast<int>(button.width) + 10);
        button.touchH = static_cast<float>(static_cast<int>(button.height) + 0x10);
    }
}

// The page whose tab is the light one: the one that is sliding in, else the one whose tab is held, else the one shown.
int OptionsMenu::shownTab() const {
    if (list_.target != kUnset) return list_.target;
    return list_.pressedPageButton >= 0 ? list_.pressedPageButton : list_.page;
}

// Kanon.exe 0x14030ecd0, AIR.exe 0x140302100, LUNARiA.exe 0x14030dc30 (the same); CARTAGRA.exe 0x1403725b0 puts no grey over it.
void OptionsMenu::drawTab(ItemSelect::Item& item) {
    if (rules.textTabs.size != 0) return drawTextTab(item);
    const bool pressedWhenTouched = rules.tabHover == OptionsMenuRules::TabHover::PressedWhenTouched;
    // Kanon.exe 0x140062070, CARTAGRA.exe 0x1400b4b90. A tab belongs to no page; only CARTAGRA.exe has tabs with a picture at rest,
    // and asks for that.
    const auto strength = [&] {
        const int own = (item.usable ? item.alpha : item.greyAlpha).now(engine_);
        return item.page != nullptr ? own * item.page->drawnAlpha / 0xff : own;
    };
    if (shownTab() == item.index) {
        if (item.over == nullptr) {
            if (item.normal != nullptr) item.normal->draw(strength());
            return;
        }
        if (!rules.tabsStayDark) item.over->params.color2 = 0;
        item.over->draw(0xff);
        return;
    }
    if (pressedWhenTouched && item.touched) {
        if (item.pressed != nullptr) item.pressed->draw(0xff);
        return;
    }
    if (item.normal != nullptr) item.normal->draw(strength());
    if (pressedWhenTouched) return;
    // Under the mouse, while the screen stands where it belongs, it is the light one with grey over it.
    const Input& input = *engine_.input;
    if (input.device != Device::Mouse) return;
    if (!inBox(engine_, {input.mouse.x, input.mouse.y}, static_cast<int>(item.x), static_cast<int>(item.y), static_cast<int>(item.width),
               static_cast<int>(item.height)))
        return;
    if (!hasFocus() || slide_.mover == nullptr) return;
    if (slide_.mover->y[static_cast<size_t>(slide_.pair)].value() != 0.0f) return;
    if (rules.tabHover == OptionsMenuRules::TabHover::PressedUnderMouse) {
        if (item.pressed != nullptr) item.pressed->draw(0xff);
        return;
    }
    if (item.over == nullptr) return;  // the exe would crash
    if (!rules.tabsStayDark) item.over->params.color2 = 0x80dcdcdc;
    item.over->draw(0xff);
}

// Kanon.exe 0x14030ec20, LUNARiA.exe 0x14007d6e0, AIR.exe 0x14030e4b0: its other cut while the pointer is on it, or the first pointer is held down on it.
void OptionsMenu::drawTurnButton(ItemSelect::Item& item) {
    bool over = item.touched;
    if (!over) {
        const Pointers& pointers = engine_.input->pointers;
        over = pointers.down() && inBox(engine_, pointers[0].position, static_cast<int>(item.touchFrom.x), static_cast<int>(item.touchFrom.y),
                                        static_cast<int>(item.touchSize.x), static_cast<int>(item.touchSize.y));
    }
    if (rules.turn == OptionsMenuRules::Turn::OwnPicture) {  // CARTAGRA.exe 0x1403724c0: its own picture, lighter
        if (item.normal == nullptr) return;
        item.normal->color = OptionsDrawing::all(over ? 0xffffffff : 0xffbababa);
        item.normal->drawRect();
        return;
    }
    Image* picture = over ? item.over : item.normal;
    if (picture == nullptr) return;
    if (rules.turn != OptionsMenuRules::Turn::InMargin) {
        picture->draw(0xff);
        return;
    }
    const auto colour = picture->color;  // the sheet serves the pages, too
    if (!over && rules.turnRestAlpha != 0xff) picture->color = OptionsDrawing::all(static_cast<uint32_t>(rules.turnRestAlpha) << 24 | 0xffffff);
    picture->drawRect();  // LUNARiA.exe 0x14010ef80
    picture->color = colour;
}

// ---- MAIN -------------------------------------------------------------------------------------------------------------

// Slot 12. Kanon.exe 0x140303430, LUNARiA.exe 0x140300590 and AIR.exe 0x140302780 (the same); CARTAGRA.exe 0x140365680
// slides in alone over the message window, and a page that is scrolled down isn't closed by pulling.
void OptionsMenu::main() {
    if (rules.aloneOverMessage && parent() == &engine_.messageWin()) {
        slide_.slideInAlone(0);
    } else {
        slide_.slideIn(0x28);
    }
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        if (!slide_.step(hasFocus() && !helpOpen())) {
            engine_.images->framesStandStill = true;  // 0x1414ccf2c
            if (!hasFocus() || !mayClose()) continue;
            GuideButtons::updateAll(engine_, true);
            if (GuideButtons::anyBusy(engine_)) continue;
            if (!closeAsked()) continue;
            tellParent();
            slide_.slideOut();
            break;
        }
        engine_.images->framesStandStill = false;
        // It is being pulled away, or goes: what opened it shows itself as it will be.
        if (slide_.state >= SlideScreen::Resting) tellParent();
        if (slide_.state == SlideScreen::SlidingOut || slide_.state == SlideScreen::SlidingBack) break;
    }
    // CARTAGRA.exe takes its second channel for it if the system sounds' table 7 says so (0x1401284f0): playSystem().
    engine_.sound->playSystem(2);
    engine_.images->framesStandStill = false;
    bool voiceTried = false;
    for (const auto& page : list_.optionsPages) voiceTried = voiceTried || page->voiceTried;
    if (voiceTried) engine_.sound->systemVoice(1).fadeOut(12);  // 0x140f46b20
    while (slide_.step(true)) Fiber::yield();
}

// In Kanon.exe 0x140303430: nothing on the page is in the player's hand.
bool OptionsMenu::mayClose() {
    if (!list_.running && !list_.inCallback) return true;
    if (ItemSelect::Page* page = list_.pageAt(list_.page)) {
        if (page->options != nullptr && (page->options->inHand() || helpOpen())) return false;
    }
    return list_.target == kUnset && list_.dragging == 0 && list_.edgeY == 0 && list_.edgeX == 0 && list_.marks.pressed < 0;
}

// In Kanon.exe 0x140303430: a key, a quick pull downwards, the hint, or the right mouse button.
bool OptionsMenu::closeAsked() {
    const Input& input = *engine_.input;
    if (input.keys.isPressed(kClose)) return true;
    bool mayPull = true;
    if (rules.swipeNeedsTop) {
        // CARTAGRA.exe 0x140365680: only while the rows fit into their window (OptionsPage::scrollable(), written out there
        // with +0x358c, +0x6e80 and the layout's 0x1405b1d74, 0x1405b1d78) or stand at their top (the fader +0x5f00).
        const ItemSelect::Page* page = list_.pageAt(list_.page);
        if (page != nullptr && page->options != nullptr) {
            OptionsPage& rows = *page->options;
            const bool fits = rows.contentBottom <= (layout_.outerHeight - rows.insetBottom) + layout_.viewTop;
            mayPull = fits || rows.scroll.value() == 0.0f;
        }
    }
    if (mayPull && input.pointers.pullsDown()) return true;
    if (hints_.pressed(kCloseHint)) return true;
    return input.mouse.right.clicked();
}

// In Kanon.exe 0x140303430, at 0x14030350b and at 0x140303801: the title takes its picture anew, the system menu gets its
// cursor back.
void OptionsMenu::tellParent() {
    const FiberTask* opener = parent();
    if (opener == &engine_.titleMenu()) engine_.titleMenu().retakePicture(true);
    if (opener == &engine_.systemMenu()) engine_.systemMenu().cursorAfterOptions();
}

// Slot 18. Kanon.exe 0x1403039b0, AIR.exe 0x140302ce0, LUNARiA.exe 0x140300b10 (the same; LUNARiA.exe's drawing step has
// the number 8 where the others have 7).
void OptionsMenu::draw(DrawStep step) {
    if (step != DrawStep::Menu) return;
    // (+0x4118, a picture the screen could have been drawn into, is drawn instead if it is shown; nothing ever makes it.)
    if (!drawsRows_) return;
    pictures_.draw();
    if (background_ && background_->picture == kPlainPicture && rules.plainTitle != 0) {
        // A background of one colour has no title in it: it is written.
        const int size = width == 0x500 ? 0x26 : 0x38;
        const int y = (layout_.viewTop - layout_.marginY - size) / 2;
        if (const TextFont* font = engine_.fonts->find(size)) {
            engine_.fonts->draw(*font, static_cast<float>(size), static_cast<float>(y), static_cast<float>(size), 0xffffffff,
                                utf8ToUtf16(pictureName(rules.plainTitle)));
        }
    }
    drawStripSides();
    hints_.draw(0xff);
    listLook_.frame = sheet_.texture;  // 0x140bf2b60 is the sheet itself
    list_.draw(0xff);
}

// Slot 26. Kanon.exe 0x140303b00, AIR.exe 0x140302e30, LUNARiA.exe 0x140300c60.
void OptionsMenu::resetFields() {
    lastPlace_ = list_.where();
    sample_.unlink();
    engine_.saveLoad().opensFrom = {kUnset, kUnset};
}

// Those of the first tab and of the notes.
void OptionsMenu::expectLetters() {
    const int language = static_cast<int>(engine_.language);
    const auto expect = [&](const OptionRow::Letters& letters) {
        if (const int size = textLooks(letters)[static_cast<size_t>(language)].size; size != 0) engine_.fonts->find(size, language);
    };
    for (const OptionRow& row : optionsTabRows(engine_.game, OptionsTab::Basic).rows) expect(row.nameLetters), expect(row.choiceLetters);
    engine_.fonts->find(rules.noteSize[static_cast<size_t>(language < int(kMostLanguages) ? language : 0)], language);
}

// ---- the notes under the rows -------------------------------------------------------------------------------------------

// In every maker of a page (Kanon.exe 0x140304340 and on): the three texts are made noteWidth less 28 wide, with the
// letters of 0x14167e680 (static data 0x14001d1a0: size 27, spacing 0, 7 between the lines, for each language).
void OptionsMenu::setUpNote(LanguageTexts& note, int lines) {
    for (int l = 0; l < languageCount(engine_.game); ++l) {
        Text& text = note[l];
        text.create(noteWidth_ - rules.noteTextNarrower, lines, engine_.style->keptLines * lines, lines);
        text.baseSize = rules.noteSize[static_cast<size_t>(l)];
        text.baseSpacing = 0;
        text.lineSpacing = rules.noteLineSpacing[static_cast<size_t>(l)];
        text.baseColour = rules.noteTextColour;
    }
}

// In Kanon.exe 0x140305410, three times: the box is as high as the text in the current language, and the widest of all
// languages stands in its middle.
void OptionsMenu::drawNote(OptionsPage& page, LanguageTexts& note, const OptionsPagesRules::NoteBox& how) {
    int widest = 0;
    for (int l = 0; l < languageCount(engine_.game); ++l) widest = std::max(widest, note[l].widest);
    Text& text = note.current();
    drawNoteBox(page, text, text.textHeight(), widest, how);
}

// ---- Basic --------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140304340, AIR.exe 0x140303620, LUNARiA.exe 0x140301560. The first two make the page's rows as low as those of
// the page Mouse (0x1403043f5); LUNARiA.exe doesn't, and has a fourth note, which has no English or Chinese text.
void OptionsMenu::makeBasicPage() {
    OptionsPage& page = makePage(OptionsTab::Basic, [this](OptionsPage& p) {
        if (rules.basicRowHeight != 0) p.rowHeight = rules.basicRowHeight;
    });
    for (size_t i = 0; i < rules.basic.size(); ++i) {
        if (rules.basic[i].text.empty()) continue;
        setUpNote(basicNotes_[i], 3);
        basicNotes_[i].setTexts(words(rules.basic[i].text));
    }
    if (rules.shortcutsRow) openShortcuts(page);
    page.onDraw = [this](OptionsPage& p) { drawBasicNotes(p); };
}

// Kanon.exe 0x140305410; LUNARiA.exe 0x1403023d0 and AIR.exe 0x140304770 also have a note for the row of the skipping speed,
// which is on neither's page.
void OptionsMenu::drawBasicNotes(OptionsPage& page) {
    const int rows = static_cast<int>(page.rows().size());
    const int rumble = rowOf(page, &options().rumble);
    // Without a controller the row is grey. (The exe doesn't ask whether the row is there, either.)
    if (rumble < rows) page.row(rumble).grey = engine_.parts->pad() == PadKind::None;  // 0x140bfb528
    const std::array<const int*, 5> settings{&options().keepVoice, nullptr, &options().firstCursor, &options().rumble, &options().skipSpeed};
    // In the exe's order: the voice, the cursor, the rumble, the skipping speed.
    for (const size_t i : {size_t{0}, size_t{2}, size_t{3}, size_t{4}}) {
        if (rules.basic[i].text.empty() || page.selected != rowOf(page, settings[i])) continue;
        drawNote(page, basicNotes_[i], rules.basic[i].box);
    }
}

// ---- Touch --------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140305d50, AIR.exe 0x1403053d0, LUNARiA.exe 0x1403030f0.
void OptionsMenu::makeTouchPage() {
    OptionsPage& page = makePage(OptionsTab::Touch);
    page.addHint(OptionsPage::kHelp);
    page.addHint(OptionsPage::kDefaults);
    if (rules.touchLanguages) page.addHint(OptionsPage::kRowAction, bit(Key::Decide), engine_.dialog().fixedText(FixedText::HintLanguages));

    for (LanguageTexts& note : touchNotes_) setUpNote(note, 4);
    touchNotes_[0].setTexts(words(rules.drag[0]));
    touchNotes_[1].setTexts(words(rules.drag[1]));
    // What a flick outside of the message window jumps to.
    const uint32_t goal = static_cast<uint32_t>(jumpGoal());
    // (AIR.exe looks at the low 16 bits for "nothing", 0x140305c6e.)
    const bool nothingIsPoint = rules.flickNothingIsPoint && (goal & 0xffff) == 0;
    const std::array<ExeTexts, 2>& flick = nothingIsPoint                        ? rules.flickPoint
                                           : (goal & 2) != 0 && (goal & 1) != 0 ? rules.flickBoth
                                           : (goal & 2) == 0                    ? rules.flickChoice
                                                                                : rules.flickPoint;
    touchNotes_[2].setTexts(words(flick[0]));
    touchNotes_[3].setTexts(words(flick[1]));

    page.arrowRight.refer(sheet_);
    page.arrowRight.setSource(static_cast<float>(rules.arrowRight.x), static_cast<float>(rules.arrowRight.y), static_cast<float>(rules.arrowRight.w),
                              static_cast<float>(rules.arrowRight.h));
    page.arrowLeft.refer(sheet_);
    page.arrowLeft.setSource(static_cast<float>(rules.arrowLeft.x), static_cast<float>(rules.arrowLeft.y), static_cast<float>(rules.arrowLeft.w),
                             static_cast<float>(rules.arrowLeft.h));
    page.onDraw = [this](OptionsPage& p) { drawTouchNotes(p); };
    // Kanon.exe 0x14030f2c0.
    page.onPrepareDraw = [this, &page] { showLanguagesHint(page); };
    // The page of the help that belongs here: the exes ask Steam whether this is a Steam Deck, and for us the answer is no.
    page.helpPage[0] = 1;
}

// Kanon.exe 0x14030f2c0 and the end of 0x140306a50: the hint for the choice of languages is there on the fifth row while two
// fingers switch the language. (The page of Kanon.exe has four rows.)
void OptionsMenu::showLanguagesHint(OptionsPage& page) {
    const bool shown = page.selected == kTwoFingersRow && options().twoFingers == 1;
    page.hints.setState(OptionsPage::kRowAction, shown ? GuideButtons::kUsable : GuideButtons::kHidden);
}

// Kanon.exe 0x140306a50, AIR.exe 0x140306070, LUNARiA.exe 0x140303ee0: each of the first four rows has its note. The widest text of all of them, in
// any language, stands in the middle of the box.
void OptionsMenu::drawTouchNotes(OptionsPage& page) {
    if (static_cast<uint32_t>(page.selected) < 4) {
        int widest = 0;
        for (size_t i = 0; i < 4; ++i)
            for (int l = 0; l < languageCount(engine_.game); ++l) widest = std::max(widest, touchNotes_[i][l].widest);
        Text& text = touchNotes_[static_cast<size_t>(page.selected)].current();
        drawNoteBox(page, text, text.textHeight(), widest, rules.touchBox);
    }
    showLanguagesHint(page);
}

// ---- Text 1 -------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140306d20, AIR.exe 0x140306340, LUNARiA.exe 0x140304200.
void OptionsMenu::makeText1Page() {
    const std::vector<OptionRow>& rows = optionsTabRows(engine_.game, OptionsTab::Text1).rows;
    // The second row of the font stands where the first one does: after the first the exes step back by a row
    // (Kanon.exe 0x140306d20 at "+0x2f48 -= +0x2f30 + rowGap", CARTAGRA.exe 0x14036a0c0, LUNARiA.exe 0x140304200,
    // AIR.exe 0x140306340 the same).
    OptionsPage& page = makePage(OptionsTab::Text1, {}, [&rows](OptionsPage& p, size_t row) {
        if (rows[row].maker == OptionRow::Maker::ChoicesByWidth) p.nextY -= p.rowHeight + p.rowGap;
    });
    // The font has two rows, of which one is there: the first for Japanese and English, the one below it for Chinese
    // (Kanon.exe 0x14030ebf0, 0x14030ebc0).
    for (size_t i = 0; i + 1 < rows.size(); ++i) {
        if (rows[i].maker != OptionRow::Maker::ChoicesByWidth) continue;
        page.row(static_cast<int>(i)).hidden = [this] { return static_cast<uint32_t>(engine_.language) - 2u < 2u; };
        page.row(static_cast<int>(i) + 1).hidden = [this] { return static_cast<uint32_t>(engine_.language) - 2u >= 2u; };
        break;
    }
    // The rows with steps show where they stand at first (row +0xd94, Kanon.exe 0x140307984 and 0x14030815e; the others the same).
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].maker == OptionRow::Maker::Steps) page.row(static_cast<int>(i)).mark = pageHost().startValues().*rows[i].setting;
    // The colour of texts read before, only while they have one (0x14030eb60, LUNARiA.exe 0x14030db50); the words at its ends follow the window.
    const int colour = rowOf(page, &options().readColour);
    if (colour < static_cast<int>(page.rows().size())) {
        OptionsPage::Row& row = page.row(colour);
        row.hidden = [this] { return options().readTexts == rules.readColourHiddenAt; };
        row.onFrame = [this](OptionsPage::Row& r) { nameReadColours(r); };
    }

    setUpNote(text1Notes_[0], 4);
    text1Notes_[0].setTexts(words(rules.text1Notes[0]));
    setUpNote(text1Notes_[1], 3);
    text1Notes_[1].setTexts(words(rules.text1Notes[1]));
    list_.pages.back()->afterDraw = [this](ItemSelect::Page& p) { drawSample(p, 1); };  // 0x14030ea10
}

// Kanon.exe 0x140308540, AIR.exe 0x140307c20, LUNARiA.exe 0x140305d30: the first and the twenty-first choice of the row are its two ends.
void OptionsMenu::nameReadColours(OptionsPage::Row& row) {
    const bool white = engine_.style->box[0] == 0xffffffff;  // 0x14164072c
    const OptionsPage::Texts ends = words(white ? rules.whiteWindowEnd : rules.otherWindowEnd);
    if (!row.choices.empty()) row.choices.front() = ends;
    if (row.choices.size() > 20) row.choices[20] = ends;
    // (The exe also sets a number behind each of the two texts to 0, choice +0x78.)
}

}  // namespace nyan::luca
