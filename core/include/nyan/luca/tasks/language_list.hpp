#pragma once

// The small window over the options in which the player ticks the languages the language key goes through (class
// task::cLanguageList, Kanon.exe vtable 0x1404998b8, object 0x141651510; a child of the options). CARTAGRA.exe has the class,
// too (vtable 0x1405093d0, object 0x1417c5680, MAIN 0x140360850), but nothing except the object's making and unmaking names it:
// the window can't be opened there.

#include <array>
#include <string>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;

// Where the exes differ: Kanon.exe 0x1402fed70, 0x1402feee0, 0x1402fffa0, 0x1403004e0; LUNARiA.exe 0x1402fb760, 0x1402fb8e0,
// 0x1402fca40, 0x1402fd060; AIR.exe 0x1402fdd00, 0x1402fde60, 0x1402feeb0, 0x1402ff410. Kanon.exe's stand here.
struct LanguageListRules {
    bool present = true;  // not in CARTAGRA.exe, where the class is there without a user (0x1417c5680)
    // The rows.
    int nameSize = 35, nameRoom = 100;      // the widest name and so much more is their width
    int rowHeight = 70, rowStep = 74;
    ItemSelect::Box captionEdge{68, 0, 32, 0};  // left, top, right, bottom: what stays free of a row
    int radius = 8;
    uint32_t nameColour = 0xff000000;
    uint32_t row = 0xffffffff;              // Kanon.exe 0x140507fdc, LUNARiA.exe 0x140509c8c
    uint32_t rowGlow = 0xfffaf0d7;          // laid over that of the row under the cursor ...
    int rowGlowMost = 255;                  // ... at most so strong
    int shineStyle = 8;                     // and drawn over it once more
    uint32_t shine = 0xffdcbe78;
    int shineMost = 255;
    // The box and its tick.
    int boxSize = 35;
    int boxRight = 0;                       // of 1280, from where both would stand
    uint32_t boxColour = 0xffd2bea0;
    int tickPicture = 64033;                // the one for a picture 1280 pixels wide, the next one for larger ones
    int tickRight = 4;                      // the same
    uint32_t tickColour = 0xffd29600;
    // CARTAGRA.exe 0x140361a00, 0x1403627b0: the language chosen in the options can't be taken off the list. Its tick is grey, and
    // deciding on it sounds like a refusal and changes nothing.
    bool currentStays = false;
    uint32_t tickOfCurrent = 0xff808080;
    // The question above them.
    std::array<int, kMostLanguages> titleSize{32, 30, 32};
    int titleLines = 2;
    int titleLineSpacing = 12;
    std::array<int, kMostLanguages> titleSpacings{};  // instead, by language; 0 = none
    int titleUp = 0;                        // of 1280, between the question and the window; 0 = 32 pixels
    uint32_t titleColour = 0xffffffff;
    uint32_t titleEdge = 0xff782800;  // Kanon.exe 0x140172270, LUNARiA.exe 0x14016e1a0, AIR.exe 0x1401730e0
    uint32_t titleBox = 0xd8823c14;
    // The window around the rows, and the hint below them.
    uint32_t window = 0xd8823c14;
    int down = 37, down1280 = 0;            // the rows stand so much below the middle; the second, of 1280, counts if there is one
    int downOverOptions1280 = 0;
    int windowSide = 10, windowTop = 49, windowBelow = 10;
    int hintDown = 10;                      // from the window's top edge ...
    int hintAbove = 33;                     // ... and how far that is above the rows
    uint32_t line = 0;                      // a box right behind the rows, 4 of 1280 larger; 0 = none
    std::array<uint32_t, 2> hintBox{0xfff0f0f0, 0xffe6e6e6}, hintGreyBox{0, 0};
    uint32_t hintText = 0xff000000;
    std::array<uint32_t, 3> hintGreyText{};  // only with ownGreyText
    bool ownGreyText = false;                // LUNARiA.exe 0x1402fb760, where the hint has no shine and no box on top, too
    uint32_t hintHighlight = 0xffe6d296;    // 0 = the game's
    int hintLineHeight = 36;
    bool hintMayLeaveScreen = true;
    bool hintsRaised = true;                 // their pictures and texts stand higher
    bool hintAsWide = false;                 // as wide in every language as in the one with the longest word
    bool hintGreyFromBox = false;            // the grey box is the usual one's colours, 80 of 255 strong (0x14022c600)
    std::array<uint32_t, 2> hintOver{};      // only with ownGreyText
    // planetarian_SnowGlobe.exe 0x14030a8e2, KOUSAI_TOSHI.exe 0x14034f166: over the second page of the options the sample of the texts
    // above the rows stays visible; anywhere else a second line says that the choice counts for the options, too.
    bool seesOptions = false;
    std::array<uint64_t, kMostLanguages> note{};
};
LanguageListRules languageListRulesFor(LucaGame game);

class LanguageList : public Task {
public:
    explicit LanguageList(Engine& engine);

    void beforeFibers() override;       // 1, Kanon.exe 0x1402fee90, LUNARiA.exe 0x1402fb890, AIR.exe 0x1402fde10
    void prepareDraw() override;        // 3, 0x1403004a0, 0x1402fd020, 0x1402ff3d0
    void main() override;               // 12, 0x1402feee0, 0x1402fb8e0, 0x1402fde60
    void draw(DrawStep step) override;  // 18, 0x1403004e0, 0x1402fd060, 0x1402ff410
    void resetFields() override;        // 26, 0x1403008d0, 0x1402fd4e0, 0x1402ff810

    // One colour laid over another.
    static uint32_t over(uint32_t base, uint32_t colour);
    // The colour alone, so much fainter.
    static uint32_t fainter(uint32_t colour, int amount);

private:
    void openParts();
    void addRows();
    bool closeAsked();
    void drawRow(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x1402fffa0, 0x1402fca40, 0x1402feeb0
    ItemSelect::Box rows() const;
    int chosenRow() const;  // the language that is on

    Engine& engine_;
    LanguageListRules rules_;
    std::vector<int> languages_;  // 0x140514d6c: the ones the game offers
    std::array<std::u16string, kMostLanguages> names_;
    SlideScreen slide_;        // +0xdf8
    ItemSelect list_;          // +0xe68
    GuideButtons hint_;        // +0x3208
    Image tick_;               // +0x3d70
    LanguageTexts title_;      // +0x5b50
    AskedFader<int> shade_;    // +0x6b88: black over everything behind the window
    int columnWidth_ = 0;
    bool open_ = false;        // +0x6c18
    bool overOptions_ = false;  // planetarian_SnowGlobe.exe +0x8819
};

}  // namespace nyan::luca
