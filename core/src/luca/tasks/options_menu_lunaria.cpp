// What only LUNARiA.exe's options screen does (0x1402ff240 to 0x140305d30): its numbers, where its turn buttons stand, and the
// names of the pictures it brings into memory beforehand. The rest of it is the code of options_menu.cpp; its colours and
// sizes are there, too (lookOfLunaria).

#include <string>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/tasks/options_menu.hpp"

namespace nyan::luca {

namespace {

constexpr uint64_t kBase = 0x140000000;

constexpr ExeTexts at(uint32_t japanese, uint32_t english, uint32_t chinese) { return {japanese, english, chinese}; }

}  // namespace

void optionsMenuRulesOfLunaria(OptionsMenuRules& r) {
    // ---- pictures: START 0x1402ff5a0, slot 78 0x1402ff2b0, slot 18 0x140300b10
    r.background = 64125;
    r.allTabs = 64137;
    r.tabsOver = {64140, 0, 0};
    r.tabsPressed = 0;
    r.plainTitle = 0x497a88;
    r.preview = 0x497a38;
    r.sampleBackground = 0x497a58;
    r.sampleWindow = 0;
    r.sheet = 0x497a20;
    r.platform = 0x4914f8;  // through the pointer 0x140574b88
    r.longSteps = {0x497990, 0x497970, 0x4979c0, 0x4979a8, 0x4979f8, 0x4979e0, 0x497a20, 0x497a10};
    r.hintColour = 0xffd7462d;

    // ---- tabs. Where they begin: 0x140574d20 (static data 0x14001f670). Their cuts: static data 0x14001f6f0; each is as wide
    // as it is far to the next one, which START and INIT both work out.
    r.tabsFrom = {432, 432, 432};
    r.tabWidths = {{{110, 188, 192, 172, 142, 210, 140, 140, 172},
                    {142, 140, 150, 162, 146, 220, 168, 158, 180},
                    {216, 174, 180, 154, 152, 154, 150, 154, 132}}};
    r.tabHeight = 98;

    // ---- turn buttons: 0x140300130, which has the cuts in its code
    r.turn = OptionsMenuRules::Turn::InMargin;
    r.turnCut = {ItemCut{0x1a6, 0x20, 60, 60}, ItemCut{0x1e2, 0x20, 60, 60}};
    r.turnCutOver = {ItemCut{0x1a6, 0x5c, 60, 60}, ItemCut{0x1e2, 0x5c, 60, 60}};

    // ---- what INIT 0x140300d00 puts into the task's fields
    r.notePad = 16;             // +0x62c4
    r.noteGap = 28;             // +0x62c8
    r.noteRadius = 12;          // +0x27718
    r.basicRowHeight = 0;       // 0x140301560 leaves the page's rows as high as the others
    r.mouseRowHeight = 81;      // +0x62d4
    r.voicePage = {192, 108, 0, 0, 45, 69};  // +0x276fc to +0x2770c and +0x27714

    // ---- the notes. Their box is 20 of 1280 of the screen narrower than the rows (START, at 0x1402ffb4b), their text 42
    // narrower than the box; the letters: 0x14171f110 (static data 0x14001f9a0).
    r.noteNarrower = 20;
    r.noteTextNarrower = 0x2a;
    r.noteSize = {40, 40, 40};
    r.noteLineSpacing = 10;
    r.noteTextColour = 0xff000000;
    // 0x140301560 and 0x1403023d0: 16 higher, their text 2 lower. The last one has only a Japanese text, and its row, the
    // speed of skipping, is not on the page: nothing is seen of it.
    r.basic[0] = {at(0x497e60, 0x497db0, 0x497fd0), {16, 0, 2, 0}};
    r.basic[2] = {at(0x497f30, 0x4980d0, 0x498070), {16, 0, 2, 0}};
    r.basic[3] = {at(0x4981a0, 0x498140, 0x4982d0), {16, 0, 2, 0}};
    r.basic[4] = {at(0x498230, 0, 0), {16, 0, 0, 5}};

    // 0x1403030f0 and 0x140303ee0
    r.drag = {at(0x4983f0, 0x4984f0, 0x498490), at(0x498590, 0x498540, 0x4986c0)};
    r.flickBoth = {at(0x498620, 0x498780, 0x498720), at(0x498840, 0x4987f0, 0x498960)};
    r.flickChoice = {at(0x498b60, 0x498c90, 0x498c30), at(0x498d60, 0x498d10, 0x498dd0)};
    r.flickPoint = {at(0x4988c0, 0x498a30, 0x4989d0), at(0x498af0, 0x498aa0, 0x498bf0)};
    r.touchBox = {16, 0, 2, 0};
    r.arrowRight = {560, 3, 112, 92};  // 0x1405744b8
    r.arrowLeft = {683, 3, 106, 92};   // 0x1405746a8
    r.touchLanguages = true;

    // 0x140304200, 0x140305d30, 0x14030db50
    r.text1Notes = {at(0x499130, 0x4990a0, 0x499290), at(0x499210, 0x4993c0, 0x499350)};
    r.whiteWindowEnd = at(0x498dc8, 0x498e18, 0x498e10);
    r.otherWindowEnd = at(0x498e28, 0x498e20, 0x498e28);
    r.readColourHiddenAt = 1;

    r.childLanguageList = true;
    r.complete = true;
}

// SummerPocketsRB.exe and LOOPERS.exe, whose code can't be read. Not checked in SummerPocketsRB.exe, not checked in LOOPERS.exe. Data:
// their sheets of boxes, knobs and arrows are cut as LUNARiA.exe's, their tabs too, and they have the notes' words. guess: everything
// that isn't said here is LUNARiA.exe's. The tabs' widths are measured in the pictures.
void optionsMenuRulesOfSummerPockets(OptionsMenuRules& r) {
    optionsMenuRulesOfLunaria(r);
    r.background = 64128;
    r.allTabs = 64138;
    r.tabsOver = {64141, 0, 0};
    r.plainTitle = 0x6f8a30;
    r.preview = r.sampleBackground = r.sheet = r.platform = 0;
    r.previewNumber = 64042;
    r.sampleBackgroundNumber = 64043;
    r.sheetNumber = 64129;
    r.longSteps.clear();
    r.hintColour = 0;
    r.tabsFrom = {432, 432, 432};
    r.tabWidths = {{{116, 188, 192, 167, 138, 205, 142, 141, 180},
                    {145, 143, 148, 155, 149, 221, 157, 143, 208},
                    {229, 172, 173, 150, 150, 150, 149, 151, 145}}};
    // Data: SummerPocketsRB.exe 0x1406dd2b8, where LUNARiA.exe has 0x1404802c8. fitted: the places, a PC screenshot
    r.turnCut = {ItemCut{0x19e, 1, 68, 130}, ItemCut{0x1e2, 1, 68, 130}};
    r.turnCutOver = {ItemCut{0x19e, 0x83, 68, 130}, ItemCut{0x1e2, 0x83, 68, 130}};
    r.turnBackX = 0, r.turnOnX = 1856, r.turnY = 498, r.turnRestAlpha = 97;
    r.noteTextColour = 0xff001e1e;  // Data: 0x1406dd2ac for LUNARiA.exe's 0x1404802bc
    r.basic[0].text = at(0x6f8f60, 0x6f8eb0, 0x6f90d0);
    r.basic[2].text = at(0x6f9030, 0x6f91d0, 0x6f9170);
    r.basic[3].text = at(0x6f92a0, 0x6f9240, 0x6f93d0);
    r.basic[4] = {at(0x6f9330, 0x6f94b0, 0x6f9430), r.basic[3].box};
    r.drag = {at(0x6f9670, 0x6f9620, 0x6f9790), at(0x6f9700, 0x6f9850, 0x6f97f0)};
    r.flickBoth = {at(0x6f9910, 0x6f98a0, 0x6f9a30), at(0x6f99b0, 0x6f9b00, 0x6f9a90)};
    r.flickPoint = {at(0x6f9bc0, 0x6f9b50, 0x6f9cd0), at(0x6f9c60, 0x6f9d70, 0x6f9d28)};
    r.flickChoice = {at(0x6f9e40, 0x6f9dc0, 0x6f9f40), at(0x6f9ed0, 0x6f9fe0, 0x6f9f98)};
    r.text1Notes = {at(0x6fa400, 0x6fa370, 0x6fa560), at(0x6fa4e0, 0x6fa690, 0x6fa620)};
    r.whiteWindowEnd = at(0x6fa02c, 0x6fa024, 0x6fa034);
    r.otherWindowEnd = at(0x6fa030, 0x6fa050, 0x6fa030);
    r.readColourHiddenAt = 0;  // guess: as Kanon.exe, whose rows these are
}

void optionsMenuRulesOfLoopers(OptionsMenuRules& r) {
    optionsMenuRulesOfLunaria(r);
    r.background = 63560;
    r.allTabs = 63564;
    r.tabsOver = {63567, 0, 0};
    r.plainTitle = r.preview = r.sampleBackground = r.sheet = r.platform = 0;
    r.previewNumber = 63562;
    r.sampleBackgroundNumber = 63563;
    r.sheetNumber = 63561;
    r.longSteps.clear();
    r.hintColour = 0;
    r.tabsFrom = {430, 430, 430};
    r.tabWidths = {{{112, 187, 193, 172, 140, 211, 141, 140, 170},
                    {143, 140, 151, 162, 145, 220, 168, 159, 180},
                    {216, 174, 182, 153, 153, 153, 151, 153, 123}}};
    r.tabHeight = 120;
    // Data: LOOPERS.exe 0x14042ea78
    r.turnCut = {ItemCut{0x1a6, 0x20, 52, 52}, ItemCut{0x1de, 0x20, 52, 52}};
    r.turnCutOver = {ItemCut{0x1a6, 0x5c, 52, 52}, ItemCut{0x1de, 0x5c, 52, 52}};
    r.basic[0].text = at(0x4402e0, 0x440470, 0x4403d0);
    r.basic[2].text = at(0x440580, 0x440510, 0x4406b0);
    r.basic[3].text = at(0x440620, 0x440770, 0x440710);
    r.basic[4].text = {};
    r.drag = {at(0x441b00, 0x441ab0, 0x441c20), at(0x441b90, 0x441ce0, 0x441c80)};
    r.flickBoth = {at(0x441da0, 0x441d30, 0x441ec0), at(0x441e40, 0x441f90, 0x441f20)};
    r.flickPoint = {at(0x442050, 0x441fe0, 0x442160), at(0x4420f0, 0x442200, 0x4421b8)};
    r.flickChoice = {at(0x4422d0, 0x442250, 0x4423d0), at(0x442360, 0x442470, 0x442428)};
    r.text1Notes = {at(0x440aa0, 0x440c50, 0x440b90), at(0x440d40, 0x440ce0, 0x440dc0)};
    r.whiteWindowEnd = at(0x440a4c, 0x440a44, 0x440a4c);  // its colours have no orange
    r.otherWindowEnd = r.whiteWindowEnd;
}

// LUNARiA.exe 0x140300130: in the middle between the edges of the screen and those of the rows' window with its margin.
// 0x140c026b0, which moves the right one, is 0: nothing writes it.
void OptionsMenu::placeTurnButtonsInMargin() {
    const int size = rules.turnCut[0].w;  // 60; guess: LOOPERS.exe as its own cells are large
    const int left = layout_.viewLeft - layout_.marginX;
    const int rows = layout_.viewWidth + layout_.marginX * 2;
    const int x = (left - size) / 2;
    const int y = (height - size) / 2;
    turnBackAt_ = {x, y};
    turnOnAt_ = {rows + x + left, y};
    if (rules.turnOnX != 0) turnBackAt_ = {rules.turnBackX, rules.turnY}, turnOnAt_ = {rules.turnOnX, rules.turnY};
}

// LUNARiA.exe 0x1402ff2b0: "%s" is the platform's word, "%d" the screen's width. A name without them is taken as it is.
std::string OptionsMenu::longStepName(uint32_t where) const {
    const std::string format = engine_.exe->string(kBase + where);
    if (rules.platform == 0) return format;
    std::string name;
    for (size_t i = 0; i < format.size(); ++i) {
        const char kind = format[i] == '%' && i + 1 < format.size() ? format[i + 1] : '\0';
        if (kind == 's') {
            name += engine_.exe->string(kBase + rules.platform);
        } else if (kind == 'd') {
            name += std::to_string(width);
        } else {
            name += format[i];
            continue;
        }
        ++i;
    }
    return name;
}

}  // namespace nyan::luca
