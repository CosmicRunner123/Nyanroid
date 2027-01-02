#pragma once

// What every page behind the title's "extras" shows of the pages' common look, and its four rows of hints (part of class
// task::cExtraBase: Kanon.exe +0xdf8 to +0x3b97 and +0x5fc0 to +0x6373). A page has it as a member and calls open() at the
// beginning of its MAIN; the captions and digits of "how much has been seen" are ExtraBase::openSeenPictures().
//
// Offsets are Kanon.exe's.

#include <array>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class ItemSelect;

// Where the exes differ.
struct ExtraLookRules {
    // CARTAGRA.exe 0x1400d2560 and LUNARiA.exe 0x14007b6a0 have other pictures in other places: openCartagra(), openLunaria().
    bool known = false;
    int frame = 0;  // the picture of the frame's pieces
    int parts = 0;  // of the pages' titles and other cells
    // The strip under the title of page 0: its picture (0 = a cell of `parts`), place, corner in the picture, size.
    int strip = 0;
    std::array<int, 6> stripPart{};
    // The last one: as the screen is 1280 wide, or not (AIR.exe 0x14007d048; Kanon.exe has one alone).
    std::array<int, 2> sign{};
    // openLunaria(): background, parts, titles; a title's size.
    std::array<int, 3> simple{60014, 60011, 60049};
    int titleWidth = 440, titleHeight = 100;
    int titleY = 0;  // of `bigTitle` in SummerPocketsRB.exe
};
ExtraLookRules extraLookRulesFor(LucaGame game);

class ExtraLook {
public:
    // The rows: left and right for the page, left and right for the list one screen lower.
    enum Row { kLeft, kRight, kLeftBelow, kRightBelow };

    explicit ExtraLook(Services& services);

    // `front`: the list its pictures go into. `number`: which page it is, the row of its title in the sheet; below 0: only
    // the sign and the hints. Kanon.exe 0x14007be70 without 0x14007c3a0 to 0x14007c9a0 (ExtraBase::openSeenPictures),
    // AIR.exe 0x14007c5b0.
    void open(ImageList& front, int number);
    // The title one screen lower comes up with the list: placed again and shown. Kanon.exe 0x14007cb50, in AIR.exe in line.
    void showTitleBelow(int number);

    // ---- extra_look_list.cpp: what the page's list gets.
    // The marks between the hints that show which page of the list it is; `below` = 1: the list stands one screen lower.
    // Kanon.exe 0x14007cc20, AIR.exe 0x14007d390, LUNARiA.exe 0x14007c230, CARTAGRA.exe 0x1400d3510.
    void setMarks(ItemSelect& list, int below = 0);
    // The arrows that turn its pages, cells of `sign`, so high; `left`: how much is free beside the list (LUNARiA.exe and
    // CARTAGRA.exe alone). Kanon.exe 0x14007cd70, AIR.exe 0x14007d4f0, LUNARiA.exe 0x14007c370, CARTAGRA.exe 0x1400d3670.
    // `page`: the number of the page, by which HarmoniaFHD.exe 0x14007adb0 has their places ready; KOUSAI_TOSHI.exe 0x1400b13c0 has one
    // place for all pages. planetarian_SnowGlobe.exe 0x140080d20.
    void addTurnButtons(ItemSelect& list, int left, int y, int page = 0);
    // What of the look isn't in the list of pictures, to be drawn behind it: the titles of HarmoniaFHD.exe, which are written.
    void drawWritten();
    // The hint `id` of a row as wide in every language as in the one that needs most. HarmoniaFHD.exe 0x14006baf0 and its like.
    void widen(GuideButtons& row, int id, const GuideButtons::Texts& texts);

    std::array<GuideButtons, 4> hints;   // +0xdf8, +0x1960, +0x24c8, +0x3030
    PicturePointer<ImageRef> title;      // +0x5fc0: 421 x 120
    PicturePointer<ImageRef> titleBelow; // +0x5ff8
    // Cells of `parts` that the page cuts itself. +0x6030, +0x6068, +0x60a0, +0x60d8.
    std::array<PicturePointer<ImageRef>, 4> cells;
    PicturePointer<ImageRef> strip;      // +0x6110: only on page 0
    PicturePointer<Image> frame;         // +0x6180
    PicturePointer<Image> parts;         // +0x61b8
    PicturePointer<Image> stripPicture;  // +0x61f0
    PicturePointer<Image> sign;          // +0x6340, LUNARiA.exe +0x64c8

    // CARTAGRA.exe's (extra_look_cartagra.cpp; its offsets).
    PicturePointer<Image> background;    // +0x5e68: under everything; LUNARiA.exe +0x6068
    std::array<PicturePointer<Image>, kMostLanguages> languageTitles;  // +0x5f10, +0x5f48, +0x5f80: 400 x 112, one per language
    PicturePointer<Image> bigTitle;      // LUNARiA.exe +0x6110: 440 x 100
    PicturePointer<Image> bigTitleBelow; // +0x5fb8, LUNARiA.exe +0x6148: `titleBelow`, not shown yet
    PicturePointer<Image> list;          // +0x6418

    // KOUSAI_TOSHI.exe's (its offsets): the two arrows, and what its marks are drawn with.
    PicturePointer<Image> arrowLeft, arrowRight;  // +0x6318, +0x6350
    PicturePointer<Image> markPlate, markNumbers;  // +0x63c0, +0x6388

    // The last two, for a page that has its own look otherwise, and the marks drawn with them: KOUSAI_TOSHI.exe 0x1400b2290, 0x1400b0fd0.
    void openMarks(ImageList& front);
    void drawPlatedMarks(int current, int count, int x, int y, int w, int h, float at, int markWidth);

private:
    // extra_look_newer.cpp
    void openHarmonia(ImageList& front, int number);   // HarmoniaFHD.exe 0x140079ed0
    void openSnowGlobe(ImageList& front, int number);  // planetarian_SnowGlobe.exe 0x14007fee0
    void openKousai(ImageList& front, int number);     // KOUSAI_TOSHI.exe 0x1400b0530
    void openCartagra(ImageList& front, int number);  // CARTAGRA.exe 0x1400d2560
    // LUNARiA.exe 0x14007b6a0 (extra_look_lunaria.cpp): a number of 0 or below has no title, there the pages begin with 1.
    void openLunaria(ImageList& front, int number);
    void placeTitle(PicturePointer<ImageRef>& which, int number, int y);

    Services& services_;
    ExtraLookRules rules_;
    Text written_, writtenBelow_;        // HarmoniaFHD.exe +0x5e58, +0x5e90: a picture each there, with the text written on it
    bool hasWritten_ = false, showsBelow_ = false;
};

}  // namespace nyan::luca
