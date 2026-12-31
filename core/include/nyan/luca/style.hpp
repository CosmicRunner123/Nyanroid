#pragma once
// What a game's own settings object holds (classes cDefineBase and cDefine): sizes, places, colours and switches the
// engine's screens ask for. The base class gives every value a default, the game's class then puts its own over it:
//
//               object        cDefineBase   cDefine       the text's sizes and names
//   Kanon.exe     0x141640150   0x14008c1f0   0x1402f3070   0x1402f5110
//   CARTAGRA.exe  0x1417bf2a0   0x1400e30c0   0x140355d30   0x140357c50
//   LUNARiA.exe   0x1416d3a50   0x14008b700   0x1402de920   0x1402e0e70
//   AIR.exe       0x1416f0da0   0x14008c3c0   0x1402f1e50   0x1402f3f30
//
// "+0x" is a value's place in Kanon.exe's object. LUNARiA.exe and AIR.exe have the same places. CARTAGRA.exe has some
// bytes more: places from 0x34c on lie 4 further there, from 0x458 on 0x10, from 0x2620 to 0x2637 0x14, then 0x10 again.
//
// Not here, because they live elsewhere or are a game's text: the strings +0x8 to +0x147 (company, titles, version; the
// save folder and the window's title come from the player's exe), +0x4e0 (characters without a space before them,
// TextDefaults), the tables of characters and their voices (+0x460 to +0x4cf, from the game's files), the default names
// +0x2660 to +0x274f (system_data.hpp).

#include <array>
#include <cstdint>

#include "nyan/luca/game_files.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/language.hpp"

namespace nyan::luca {

class Style {
public:
    // One value per language of the game: Japanese, English, Chinese.
    using PerLanguage = std::array<int, kMostLanguages>;

    // ---- the message window's text (Kanon.exe 0x140351f80)
    PerLanguage textSize{30, 28, 30};         // +0x2d0
    PerLanguage letterSpacing{1, 0, 1};       // +0x2dc
    PerLanguage lettersPerLine{29, 31, 29};   // +0x2e8: nothing reads it
    PerLanguage textWidth{899, 899, 899};     // +0x2f4: where a line ends
    int value300 = 50;                        // +0x300: nothing reads it
    PerLanguage lineSpacing{15, 11, 15};      // +0x304
    PerLanguage textLines{3, 3, 3};           // +0x310: lines shown at once
    // +0x31c: the speaker's name stands so far above the bottom of the screen (Kanon.exe 0x140352700).
    PerLanguage nameFromBottom{240, 240, 240};
    // +0x328: here begins the strip of the message window: below it a touch belongs to the window, a page's fade works on it,
    // and the window's plain box ends 76 above it.
    PerLanguage windowTop{503, 503, 480};
    int value338 = 336;                       // +0x338: nothing reads it
    PerLanguage value340{3, 0, 3};            // +0x340: nothing reads it
    PerLanguage windowX{0, 0, 0};             // +0x2750: the text stands so much to the right, see messageX()
    PerLanguage windowY{480, 480, 480};       // +0x275c: and so far down

    // ---- small characters over a word
    int rubySize = 12;         // +0x34c
    int rubyHeight = 12;       // +0x350
    int rubyPitch = 14;        // +0x354
    int underlineOffset = -2;  // +0x358: moves the lines of $L
    int closeKeep = 75;        // +0x55c: percent a full stop keeps when a line is squeezed
    int commaKeep = 35;        // +0x560: the same for a comma

    // ---- +0x35c to +0x40c, and +0x5b8, +0x5c0: the rows of key hints
    GuideStyle guide;
    // +0x374, +0x378: the rows' "/" between two keys and the rings around a key (alpha 0 = none), of a hint that can be used.
    // GuideButtons::setUp() has the same two numbers for itself.
    std::array<uint32_t, 2> guideOther{0xff555555, 0};
    int taskD2c = 0;  // +0x5bc: goes to each task's +0xd2c; the save page takes it off its height

    // ---- text over the whole screen (the message window's second kind)
    PerLanguage pageTextSize{30, 28, 30};         // +0x410
    PerLanguage pageLetterSpacing{1, 1, 1};       // +0x41c
    PerLanguage pageTextWidth{928, 928, 928};     // +0x428: centred on the screen
    PerLanguage value434{0, 0, 0};                // +0x434: nothing reads it
    PerLanguage pageTextHeight{460, 574, 460};    // +0x440
    PerLanguage pageLineSpacing{13, 11, 13};      // +0x44c

    // ---- messages
    int voiceVolumes = 1;   // +0x458: characters with a volume of their own before the game's files are read
    int keptLines = 100;    // +0x4d0: 32 characters each: the room of a text box and the options' sample
    // +0x4d4, +0x4d5: after a message that goes on, the engine looks at the commands behind it for the next picture
    // (Kanon.exe 0x1401d7de0). It looks past CLOSE_WINDOW only without the first and with the second; the second also has a
    // picture of the window taken in each frame while a page fades (framework.md, steps 17 and 20).
    bool closeStopsLook = false;
    bool pageFadePicture = false;
    bool nameInOwnLine = true;       // +0x4d6: TextObject's nameBeside for the message window
    bool waitsForTyping = false;     // +0x4d7: a message that goes on by itself is written to its end first (Kanon.exe 0x1401d0a80)
    bool pageNameInOwnLine = false;  // +0x4d8: +0x4d6 for text over the whole screen
    uint8_t afterMark = 1;           // +0x4d9: 0 a space follows ! and ? unless one is there (TextLayout::afterMark)
    bool markSpaces = false;         // +0x4da
    bool restartStopsSounds = false; // +0x558: a script that starts over stops the sounds that don't loop
    bool smallNumbersUnsigned = false;  // +0x559: script variables 6001 and on count to 255
    bool numbersUnsigned = false;       // +0x55a: 8001 and on to 65535
    // +0x5a8: script variable 30003 until a script sets it: what "to the next choice" stops at: 1 choices, 2 jump points.
    // (+0x568 is that variable's object, +0x590 its mark, +0x5a0 its value in the script.)
    int jumpsTo = 1;
    int firstChoiceNumber = 0;       // +0x5c8: the number the first item of a choice gives
    int voiceGap = 600;              // +0x2608: ms after a voice, for script variable 30024 = -1
    int autoVoiceWait = 200;         // +0x2658: ms auto mode waits after a voice

    // ---- pages
    int thumbnailWidth = 222;   // +0x5b0: a save's picture
    int thumbnailHeight = 125;  // +0x5b4
    bool masksSwapped = false;  // +0x5c4: the three pairs of masks change places at load (Kanon.exe 0x140264b60)
    int storage = 0;            // +0x5cc: how saves are kept; 0 = files in the save folder (never anything else)
    int value5d0 = 8;           // +0x5d0: nothing reads it
    uint32_t pageShade = 0xc8141414;  // +0x5d4: behind the log, the dialogs and the way back to the title
    uint32_t boxEdge = 0x80ffffff;    // +0x5d8: the line around the message window's plain box
    // +0x5dc: the colours of the message window's plain box, in the order Parts::frame takes four.
    std::array<uint32_t, 4> box{0xff000000, 0xff000000, 0xff382318, 0xff382318};
    uint32_t messageColor = 0xffffffff;       // +0x5ec: of the text and of its shadow's place
    std::array<int, 2> value5f0{30, 30};      // +0x5f0: nothing reads them
    int glowPeriod = 40;                      // +0x5f8: frames, of the glow under a list's cursor
    float swipeScale = 0.8f;                  // +0x5fc: a drag over this part of half the screen's width counts fully
    int saveFadeFrames = 0;                   // +0x2654: the save page's picture comes in so many frames

    // ---- switches of the script and the message window
    bool debugVoiceWait = false;       // +0x2600: with a developers' switch, auto mode doesn't wait for the voice
    int value2604 = 12;                // +0x2604: nothing reads it
    bool jumpWithoutDialog = true;     // +0x260c: 0 = a jump shows a dialog while it runs
    // +0x260d, +0x260e: whether going back works at a text whose number is of kind 2, of kind 3 (number >> 14 & 3).
    bool backAtKind2 = false, backAtKind3 = false;
    bool closeKeepsFaces = false;      // +0x2610: 0 = the faces go with the window's text
    // +0x2611, +0x2612: if one is set and the script can go on by itself, the question before leaving to the title or
    // before a jump is another one (Kanon.exe 0x1401d7bd0, 0x14020dcc0, 0x1402122f0). +0x2611 set: a jump always waits.
    bool value2611 = false, value2612 = true;
    bool closeKeepsState = false;      // +0x2613: 0 = closing the window drops the state prepared for "one back"
    bool markWhileTyping = true;       // +0x2614: the sign of a waiting message also stands beside a text that isn't done
    bool value2615 = false;            // +0x2615: chooses how the message window's lines appear (Kanon.exe 0x1401d03b0)
    bool value2616 = false;            // +0x2616: a jump's dialog closes at an opcode 24 (Kanon.exe 0x1401f96a0)
    bool choiceClosesWindow = true;    // +0x2617
    // +0x2618 to +0x261c, +0x2624 to +0x2626: what a picture gives up when a script loads another one into its place
    // (IMAGELOAD, Kanon.exe 0x140109500, 0x140196b50; A to F of screen.md 21).
    bool loadA = true, loadB = true, loadC = true, loadD = true, loadE = true;
    std::array<bool, kMostLanguages> loadF{true, true, true};
    bool value261d = true;             // +0x261d: goes to the sound player's start (Kanon.exe 0x14001f570)
    bool value261e = true;             // +0x261e: a character's volume is put back (Kanon.exe 0x14019ee50, script.md)
    bool value261f = false;            // +0x261f: cMovie (Kanon.exe 0x1402d2580)
    int cellsAtOnce = 0x50;            // +0x2620: cells of a mask that fade at the same time
    // +0x2628 to +0x2633: what a script begins with: the sepia colours (Kanon.exe 0x14017ea70 to the context's +0x2578).
    uint32_t sepia = 0xffc6c8b8;
    std::array<uint8_t, 8> sepiaRest{0x40, 0x14, 0x06, 0x00, 0, 0, 0, 0};
    // +0x2650: while a message window is kept ready beside the screen, its picture stands 66 (at 1280) to the right.
    int windowPictureKind = 1;
    int movieSkipDelay = 60;           // +0x265c: frames, for the movies of the title screen and of scripts

    // +0x2768: the colours the player can choose for texts already read, 20 in a set (cDefine's slot 0, Kanon.exe
    // 0x1402f4700). Sets 0 to 2 are the bright ones, 3 to 5 the same at 80 percent. Every exe uses set 0.
    std::array<std::array<uint32_t, 20>, 6> readColors{};
    uint32_t readColor(int choice, int set = 0) const;

    // +0x2948 to +0x2983: sizes for a fifth kind of text, in every exe; nothing reads them.
    std::array<PerLanguage, 5> value2948{{{34, 33, 34}, {1, 1, 1}, {1189, 1189, 1189}, {645, 663, 645}, {13, 9, 13}}};

    // Only CARTAGRA.exe asks for these, at places of its own.
    std::array<bool, kMostLanguages> messageFlag{};    // its +0x34c, by language: a flag of the message's text (0x1403bce10)
    bool hiddenWindowKeepsPicture = false;  // its +0x261f: a picture larger than the screen stays where it is while the
                                            // window is hidden (0x14027e450)
    bool waitCountsMovies = true;         // its +0x2630: WAIT also waits for a picture's movie (0x140174790)
    bool scaleAtOnce = false;             // its +0x2631: a layer's zoom begins without waiting for DRAW (0x140256310)
};

// cDefineBase's constructor and then the game's. Kanon.exe, CARTAGRA.exe, LUNARiA.exe and AIR.exe as above. LOOPERS has
// LUNARiA.exe's values, Summer Pockets CARTAGRA.exe's, the exes nearest in age and with the same size of screen, but for the
// message window's sizes, which are fitted to their pictures: a guess, not checked in LOOPERS.exe and in SummerPocketsRB.exe, whose constructors can't be read.
Style styleFor(LucaGame game);

}  // namespace nyan::luca
