#pragma once

// A page of settings: rows with a name at the left and choices, a slider or a list at the right, scrolled together.
// Class cOptionsPage (Kanon.exe 0x14003ec10 to 0x140053400, object 0x6dc0 bytes, vftable 0x140484c18; CARTAGRA.exe
// 0x140048b70 on, LUNARiA.exe 0x14003ffb0 on, AIR.exe 0x14003f0c0 on). The options, the volume pages of the music and
// movie players, the sample voice window and the system menu each fill one with rows and call step() once a frame.
//
// options_page.cpp holds the page itself: rows, scrolling, selecting and changing values; options_page_rows.cpp what makes the
// rows, options_page_draw.cpp what draws them.

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

struct TextFont;  // text_layout.hpp
class ImageList;  // image_list.hpp
class OptionsPage;

// How the rows look: more globals that every page of a game shares, filled in by the options' INIT, too (Kanon.exe
// 0x140303b90). The values here are the ones the exe is linked with. Colours of four are those of the corners: top left, top
// right, bottom left, bottom right. A picture that has none loaded (Image::stateNow() -1) isn't there.
struct OptionsDrawing {
    using Colours = std::array<uint32_t, 4>;
    struct Cut {
        int16_t x = 0, y = 0, w = 0, h = 0;
        bool empty() const { return w == 0 || h == 0; }
    };
    static constexpr Colours all(uint32_t colour) { return {colour, colour, colour, colour}; }

    // ---- behind a row: [1] for a row that belongs to the one above it (Row::joined)
    int radius = 0;                                                      // 0x140583abc: 0 = a plain box
    int insetX = 0, insetY = 0;                                          // 0x140bfb460, 0x140bfb464
    std::array<Colours, 2> back{all(0xffffffff), all(0xffffffff)};       // 0x140507f30
    std::array<Colours, 2> light{all(0xffdcd2ff), all(0xffdcd2ff)};      // 0x140507f50: over the selected one
    std::array<Colours, 2> edge{};                                       // 0x140bfb420: alpha 0 = there is none
    std::array<Colours, 2> lightEdge{};                                  // 0x140bfb440
    int edgeWidth = 2;                                                   // LUNARiA.exe 0x1404e8ccc, CARTAGRA.exe 0x140564cec; else 2 in the code
    bool steadyLight = false;                                            // 0x140583aa9
    uint32_t line = 0xffc6c8b8;                                          // 0x140507e9c: below a row (Row::lineBelow)

    // ---- the texts
    std::array<uint32_t, 2> name{0xff000000, 0xff000000};                // 0x140507fe8
    int choiceDown = 0;                                                  // 0x140bfb47c
    Colours choice = all(0xff3c3c3c), chosen = all(0xff000000);          // 0x140507f70, 0x140507f80
    uint32_t choiceOutline = 0, chosenOutline = 0;                       // 0x140bfb468, 0x140bfb46c: alpha 0 = none
    Colours label = all(0);                                              // 0x140507f90: of steps; all alpha 0 = as `choice`
    int numberX = 0, numberY = 0;                                        // 0x140bfb490, 0x140bfb494: the value beside steps

    // ---- the box around the chosen one
    Image* sheet = nullptr;        // 0x140bf2b60: the picture the cuts below are from
    std::array<Cut, 3> box{};      // 0x140bf6770: left end, middle (made as wide as it takes), right end
    int boxX = 0;                  // 0x140bfb478
    int boxCloser = 0;             // 0x140583ab8
    bool boxFitsText = false;      // 0x140583aae: as wide as the text, else as its place
    // With OptionsPageRules::drawnChoiceBox there is no picture: a box of `boxHeight` with round corners in these colours, a
    // second one over it (Parts::frame style 9) and a ring (style 3), each only if one of its colours shows.
    int boxHeight = 48;            // LUNARiA.exe 0x1404e8cc4, CARTAGRA.exe 0x140564ce4; Kanon.exe and AIR.exe have 48 in the code
    int boxRadius = 24;            // LUNARiA.exe 0x1404e8cc8; the others have 24 in the page's constructor (Kanon.exe +0x2f58)
    Colours boxColours = all(0xff808080);  // LUNARiA.exe 0x140509c90, CARTAGRA.exe 0x140585c20
    Colours boxOver = all(0), boxRing = all(0);  // LUNARiA.exe 0x140c026c0, 0x140c026d0; CARTAGRA.exe 0x140c41590, 0x140c415a0

    // ---- sliders and steps
    Cut knobOfSteps, knobOfSlider;                       // 0x140bf67b8, 0x140bf67c0: a picture, or else a box of knobW x knobH
    int knobW = 0, knobH = 0;                            // 0x140bf67c8
    int knobX = 0, knobY = 0;                            // 0x140bf6810
    int knobRadius = 0;                                  // 0x140583acc
    Colours knob = all(0), knob5 = all(0), knob2 = all(0), knob3 = all(0);  // 0x140bf67d0, 0x140bf67e0, 0x140bf67f0, 0x140bf6800:
                                                         // of the frame styles 1, 5, 2 and 3 (Parts::frame), one over the other
    int trackShift = 0, trackDown = 0;                   // 0x140583ab0 (not of the knob), 0x140583ab4
    uint32_t tick = 0x80736ace, tickMark = 0xff3c3c3c, tickOver = 0;           // 0x140507fb0, 0x140507fb4, 0x140507fb8
    int tickLength = 0, tickMarkLength = 0;              // 0x140583ad0, 0x140583ad4: 0 = as the screen's size has it
    std::array<uint32_t, 3> groove{0x80736ace, 0x00736ace, 0x50ffffff};        // 0x140507fa0: top, middle, bottom
    std::array<uint32_t, 3> filled{0x50614cff, 0xff617eff, 0x50614cff};        // 0x140507fc0

    // ---- the scroll bar
    int barWidth = 8;                                    // 0x1404e7cfc
    int barX = 0, barY = 0;                              // 0x140bf2b50
    int barMargin = 0;                                   // 0x140583ad8: at its ends
    int barKnobRadius = 4;                               // LUNARiA.exe 0x1404e8cd8, CARTAGRA.exe 0x140564cf8; else 4 in the code
    int barKnobX = 0, barKnobY = 0;                      // 0x140bf2b58
    uint32_t barLine = 0xff4a5480, barKnob = 0xffc2c3dc, barKnobRing = 0;      // 0x140507fd0, 0x140507fd4, 0x140507fd8

    // Draws a knob instead: its place, and whether the row is grey. 0x140bfb4a0 (steps) and 0x140bfb4e0 (slider).
    std::function<void(OptionsPage&, int x, int y, bool grey)> drawKnobOfSteps, drawKnobOfSlider;

    // ---- only CARTAGRA.exe: its options' INIT 0x140365f80 draws these itself (options_menu_cartagra.cpp). Empty: the page's own.
    // The box behind a name, light and all, into the batch of all of them. 0x140585c30.
    std::function<void(OptionsPage&, Parts::Rectangles* plain, int x, int y, int w, int h, int light, bool grey, bool joined)> drawBack;
    // A line above the first row and below each row with OptionsPage::Row::lineBelow, over all values. 0x140585c70.
    std::function<void(OptionsPage&, int x, int y)> drawRowLine;
    // Behind a choice and all names, for every choice there is, `index` counted from 0. 0x140c457c0.
    std::function<void(OptionsPage&, int x, int y, int w, int h, int alpha, int index, bool chosen)> drawBehindChoice;
    bool noChoiceBox = false;      // 0x140585cb0 has a function that does nothing: no box around the chosen one
    // The groove of steps, and that of a slider. 0x140585d70, 0x140c45800.
    std::function<void(OptionsPage&, int x, int y, int w, float part, bool grey)> drawTrackOfSteps, drawTrackOfSlider;
    // ---- only KOUSAI_TOSHI.exe: its options' INIT 0x140355c10 (options_menu_newer.cpp)
    int grooveDown = 0;            // in 0x1403567c0: the groove stands so much below the knob's middle
    // The box around the chosen one, 0x140583cb0; the scroll bar, 0x140583cf0; a mark of steps, 0x140583d30.
    std::function<void(OptionsPage&, int x, int y, int w, int h, int alpha)> drawChoiceBox;
    std::function<void(OptionsPage&, int x, int y, int w, int h, float at, int thumb)> drawBar;
    std::function<void(OptionsPage&, Parts::Rectangles& plain, int x, int y, int kind, bool grey)> drawTick;
};

// Where the rows stand on the screen: globals that every page of a game shares (Kanon.exe 0x1404e7ce0 to 0x1404e7d10 and
// 0x140583ae0 to 0x140583b00). The values here are the ones the exe is linked with; the options' INIT (Kanon.exe
// 0x140303b90) puts the game's own in and calls place().
struct OptionsLayout {
    int bottomGap = 28;       // 0x1404e7ce0: below the rows
    int columnGap = 4;        // 0x1404e7cf4: between a row's name and its choices
    int rowHeight = 80;       // 0x1404e7d00
    int top = 57;             // 0x1404e7d04: of the first row; 0 = follows from the height
    int choicesWidth = 600;   // 0x1404e7d08
    int nameWidth = 280;      // 0x1404e7d0c
    int rowGap = 4;           // 0x1404e7d10
    int givenHeight = 0;      // 0x140583aec: of the rows' window; 0 = follows from the screen
    int marginX = 0;          // 0x140507ea0: around the rows' window
    int marginY = 0;          // 0x140507ea4
    int topExtra = 0;         // 0x140bfb474: beside `top` when the height follows from the screen
    int scrollExtra = 0;      // 0x140bf2b4c: added at the end of the scrolling

    OptionsDrawing look;

    // What place() makes of them.
    int viewTop = 0;          // 0x140583b00, 0x140583ae8, 0x140583af4
    int viewHeight = 0;       // 0x140583afc
    int viewLeft = 0;         // 0x140583af8
    int viewWidth = 0;        // 0x140583af0
    int outerHeight = 0;      // 0x140583ae0: with the margin
    int outerWidth = 0;       // 0x140583ae4

    // Kanon.exe 0x14003eaf0.
    void place(int screenWidth, int screenHeight);
};

// Where the exes differ.
struct OptionsPageRules {
    // Opening a page scrolls to the row that was selected last; else it is only selected (LUNARiA.exe 0x140046f70).
    bool showsLastRow = true;
    // A page that is drawn before it has any rows counts as opened (CARTAGRA.exe 0x1400502f0, LUNARiA.exe 0x140046f70).
    bool opensWithoutRows = false;
    // The knob of a slider that is taken hold of also takes the tap it may become; else (Kanon.exe) letting go of it at
    // once is a tap on the row (AIR.exe 0x1402a6c50, CARTAGRA.exe 0x14030b430, LUNARiA.exe 0x140295c50).
    bool knobTakesTap = true;
    // After a flick the rows roll on by the time and not by frames, with 60 of 720 of the height in 1/60 s at the most, and
    // get slower by 1280 / width in 1/60 s; else by 1 in each frame (CARTAGRA.exe 0x140049e6a).
    bool rollsByTime = false;
    // A finger on a row holds it at once and not only when it has moved, and so does one that comes down on a slider beside
    // its knob (CARTAGRA.exe 0x14004adf5, 0x14004b5eb).
    bool pressHolds = false;
    // Changing a row with the finger makes it the one that a page opens with again.
    bool touchIsRemembered = true;
    // The action called with its button at the bottom makes the row the one that a page opens with again (CARTAGRA.exe
    // 0x14004d9f7); called in any other way it does so everywhere.
    bool hintIsRemembered = false;
    // The page itself keeps no note of the row to open with (LUNARiA.exe 0x140040890 never writes its +0x3414).
    bool remembersRow = true;
    // A mouse that is over no row selects none; else the last one stays selected (LUNARiA.exe 0x140040890).
    bool mouseLeavesNone = false;
    // The scroll bar's two round ends are 32 pixels each at any size, and the knob's way is as long as the whole track
    // without the knob; else they are 24 of 1280 of the width, and no part of the way (LUNARiA.exe 0x140040e53).
    bool fixedBarEnds = false;
    // The row's help comes after everything else, and a page has an action and a help of its own for the rows that have
    // none: CARTAGRA.exe 0x14004fabe.
    bool pageHasActions = false;
    // The row of the language sets Options::languageIndex, and the page makes Options::language of it (CARTAGRA.exe
    // 0x140050239); else it sets the language itself.
    bool languageByIndex = false;
    // A row that comes under a mouse that stays where it is makes no sound (CARTAGRA.exe 0x1400494e0 with 0x140060340, AIR.exe
    // 0x14003f990 with 0x140055c00; not in Kanon.exe 0x14003f4f0 and LUNARiA.exe 0x140040890).
    bool stillMouseIsQuiet = false;
    // The boxes behind the names, and what is behind the choices, are drawn before the values (CARTAGRA.exe 0x1400509a0), and
    // for the rows outside of the window, too; else after them.
    bool backsFirst = false;
    // Kind::Steps2 has a tick in its middle only if its values begin below 0 (CARTAGRA.exe 0x1400509a0); else always.
    bool middleTickNeedsMinus = false;
    // A slider has a line below it, as steps have (CARTAGRA.exe 0x14005b480).
    bool lineBelowSlider = false;
    // The box around the chosen one is drawn in colours (OptionsDrawing::boxColours) and not put together from a picture, and
    // the scroll bar's knob has no ring of its own colour: LUNARiA.exe 0x14004ccb0, 0x14004d240, CARTAGRA.exe 0x140056d80,
    // 0x140057340.
    bool drawnChoiceBox = false;
    // The light over the selected row goes from bright to dark in so many units of time (LUNARiA.exe 0x14004a63a: 30), and
    // while another task has the input it is set back to so long before now: 45 of 45 is the darkest, -15 keeps it at its
    // brightest until 15 after (LUNARiA.exe 0x1400472e0).
    // A row's light is asked for as "as bright as it gets" (below 0) while another task has the input; else it is what
    // the time makes of it (LUNARiA.exe 0x14004a6a0).
    bool lightNeedsFront = true;
    // A name beside a picture of `icons` has only the room that the picture and OptionsPage::nameNarrower leave, when it is
    // looked at whether it is too long (CARTAGRA.exe 0x140053e2d), and so has a text with sizes in it; else all of nameWidth (Kanon.exe 0x14004a4e6).
    bool iconNarrowsName = false;
    double lightHalf = 45.0;
    double lightBehind = 45.0;
};
OptionsPageRules optionsPageRulesFor(LucaGame game);

class OptionsPage : public ObjectLink {
public:
    using Texts = std::array<std::u16string, kMostLanguages>;  // Japanese, English, Chinese

    // What a row holds at the right (row +0x7c). The names of 1, 2, 4, 6 and 8 are ours, after what step() does with them.
    enum class Kind : int {
        Choices = 0,     // Kanon.exe 0x14004d600: a few words side by side, or a list of them
        Steps1 = 1,      // like a slider, at the end from the other side if `wraps`
        Steps2 = 2,
        Steps4 = 4,      // as 1
        Slider = 5,
        Slider6 = 6,
        Wrapping = 8,    // at the end from the other side
    };

    // The hints of the row at the bottom (GuideButtons) that the page knows.
    enum Hint : int {
        kDefaults = 1000,      // everything back to the start values
        kDecide = 0x3e9,       // greyed while the selected row has no voice to try
        kHelp = 0x3ea,         // opens the pages of help
        kRowAction = 0x3eb,    // the row's own onAction
        kRowHelp = 0x3ec,      // the row's onHelp, or the help
        kRowExtra1 = 0x3ed,    // onExtra1
        kRowExtra2 = 0x3ee,    // onExtra2
        kDefaultsToo = 0x3ef,
    };

    // How a text of a row looks in one language (0x20 bytes). The makers of the rows have tables of three (Kanon.exe
    // 0x140572f60 for names, 0x140572fc0 for choices).
    struct TextLook {
        const TextFont* font = nullptr;  // +0x00: of the first of three only; null = the game's font of this size
        int size = 0;                    // +0x08
        float stretch = 1.0f;            // +0x0c: how much wider it is taken to be
        int down = 0;                    // +0x10
        int spacing = 0;                 // +0x14
        int lineSpacing = 0;             // +0x18
    };
    using TextLooks = std::array<TextLook, kMostLanguages>;
    // The start value isn't marked (row +0xd94).
    static constexpr int kNoMark = static_cast<int>(0xcccccccc);

    // One row, 0x15f8 bytes (Kanon.exe 0x14003e7d0).
    struct Row {
        int index = 0;                   // +0x00
        const TextFont* nameFont = nullptr;    // +0x08
        const TextFont* choiceFont = nullptr;  // +0x10
        std::array<int, kMostLanguages> down{};       // +0x1c: of the texts, by language like all of these
        std::array<int, kMostLanguages> nameSize{};   // +0x28
        std::array<float, kMostLanguages> nameStretch{};  // +0x34
        std::array<int, kMostLanguages> spacing{};    // +0x40
        std::array<int, kMostLanguages> lineSpacing{};  // +0x4c
        std::array<int, kMostLanguages> choiceSize{};  // +0x58
        std::array<float, kMostLanguages> choiceStretch{};  // +0x64
        Kind kind = Kind::Choices;       // +0x7c
        Texts name;                      // +0x80
        Texts help;                      // +0xf8
        int y = 0;                       // +0x170: in the page, the first one at viewTop
        float stepWidth = 0.0f;          // +0x174: from one place of a slider or of steps to the next
        int height = 0;                  // +0x178
        int places = 0;                  // +0x17c: how many a value has side by side; 0 = the row has no value
        std::array<TouchAreas, kMostLanguages> areas; // +0xdc0: of the choices or of the slider's places, by language

        int own = 0;                     // for a row that changes no setting
        int* value = &own;               // +0xd88: the setting itself
        int before = 0;                  // +0xd90: what it was before the finger that is down now
        int step = 1;                    // +0xd98
        int lowest = 0;                  // +0xd9c
        int span = 0;                    // +0xda0: from the lowest to the highest
        bool reversed = false;           // +0xda4: the highest value is at the left
        // How wide the choices are, by language (+0x180).
        std::array<std::array<int, 256>, kMostLanguages> widths{};
        float shownAs = std::numeric_limits<float>::quiet_NaN();  // +0xd80: what the number beside steps is multiplied with; NaN =
                                                                  // it is shown as it is, with its sign
        int mark = kNoMark;              // +0xd94: the value whose place is marked
        int stepsFrom = 0;               // +0xda8: where a slider's places begin, from the names' right end
        int boxWider = 0;                // +0xdac: the box around the chosen one, at both sides
        int boxLeast = 0;                // +0xdb0: it is at least so wide, 0 = 280
        bool joined = false;             // +0xdb4: belongs to the row above it: both have one name
        bool wraps = false;              // +0xdb8
        bool fixed = false;              // +0xdba: can't be changed here
        bool grey = false;               // +0xdbb: nor now
        bool greyBox = false;            // +0xdbc: only the box around the chosen one is
        bool lineBelow = false;          // +0xdbd
        int trackDown = 0;               // only LUNARiA.exe +0xdb8: a slider's track stands so much lower (0x140049ee7)
        Image* picture = nullptr;        // +0x10a8: Kind::Wrapping: the choices are parts of it
        const OptionsDrawing::Cut* cuts = nullptr;  // +0x10b0: these

        std::vector<Texts> choices;      // +0x1018: an empty one can't be chosen
        std::array<bool, 256> usable{};  // +0x12b8: of the choices
        std::function<bool()> hidden = [] { return false; };  // +0x13b8
        std::function<void(Row&)> onAction;   // +0x13f8
        std::function<void(Row&)> onHelp;     // +0x1438
        std::function<void(Row&)> onExtra1;   // +0x1478
        std::function<void(Row&)> onExtra2;   // +0x14b8
        std::function<void(Row&)> onTap;      // +0x14f8: instead of onAction, for a tap
        std::function<void(Row&)> onFrame;    // +0x1538: every frame, first thing
        std::function<void(Row&, int x, int y)> onDraw;  // +0x1578: last thing of the row's drawing, with its place
        int actionSound = 0;             // +0x15b8, 0 = none
        int helpSound = 0;               // +0x15bc
        int extra1Sound = 0;             // +0x15c0
        int extra2Sound = 0;             // +0x15c4
        int tapSound = 0;                // +0x15c8
        std::u16string numberFormat;     // +0x15d0: of the number beside steps with `shownAs`; empty = the exe's own
    };

    // The rest of the engine as a page needs it. Whoever owns the pages gives them one. All but the questions are called from
    // the task's fiber.
    class Host {
    public:
        virtual ~Host() = default;
        // Asks whether everything on the page goes back to the start values, and comes back with the answer: the dialog
        // (0x1410b69f0) with its text 0x141035930, over a dimmed screen (0x140032880), waited for with 0x14024b790.
        virtual bool askForDefaults() = 0;
        // A dialog runs already (0x1400c5c20 of 0x1410b69f0).
        virtual bool asks() = 0;
        // The texts are shown in another font now: a "please wait" box and a black fade while the glyphs are made. `second`:
        // the second font. Kanon.exe 0x1400f11b0, 0x1400f0e70, dialog 5 with 0x1410359b0, fader 0x1405221a0, at 0x140046060.
        virtual void changeFonts(bool first, bool second) = 0;
        // The sound output was changed: dialog 9 with 0x141036e20 and the same fader, at 0x140045ff0.
        virtual void soundOutputChanged() = 0;
        // Options::language is another one: Services::language follows it, and every task makes its texts new (0x14015eef0).
        virtual void languageChanged() = 0;
        // The language at this place among those the game offers, only with OptionsPageRules::languageByIndex.
        virtual int languageAt(int index) = 0;
        // The settings changed; they are written to config.dat soon (0x1402cead0).
        virtual void settingsChanged() = 0;
        // A menu voice (0x1402f2dd0): `event` 0x14 with the character who is the menus' voice now, or 0x15 with the one whose
        // volume was changed.
        virtual void playMenuVoice(int event, int character) = 0;
        // A short push of the first controller there is, to feel the new strength (0x140286cb0: strength 1, 20 frames).
        virtual void tryRumble() = 0;
        // The settings every new player has (table 0x140508140 behind 0x140093890).
        virtual const Options& startValues() = 0;
        // The page has a task with help (page +0x6680), and: open it (slot 7) at a page of it, and come back when it has closed.
        virtual bool hasHelp() = 0;
        virtual void openHelp(int page) = 0;
        // The words of the hints that every page has: kDefaults (0x141036330), kDecide (0x1410363b0), kHelp (0x141036430).
        virtual const Texts& hintTexts(int hint) = 0;
        // The manual's pictures are installed: the archive with them is there.
        virtual bool hasManual() = 0;
    };

    OptionsPage(Services& services, Host& host, const OptionsLayout& layout);

    OptionsPageRules rules;
    GuideButtons hints;                      // +0x5a30
    const OptionsLayout& layout;

    // Adds an empty row at the end; its maker fills it.
    Row& addRow();

    // ---- options_page_rows.cpp. Each adds a row with the next place on the page and gives it back, for what only some rows
    // have. `value` is the setting itself; the exe's other parameters, always 0 for its callers, are read by nobody.
    // `count` choices side by side, each with the same share of the width, or with the width that its text begins with in
    // brackets ("[120]text"). Below 0: the first choice stands for the highest value. `choices`: `count` of them, or none.
    // Kanon.exe 0x14004d600, CARTAGRA.exe 0x140058030, LUNARiA.exe 0x14004df20, AIR.exe
    // 0x14004d880.
    Row& addChoices(const TextLooks& nameLook, const TextLooks& choiceLook, const Texts& name, const Texts& help, int count, int* value,
                    const std::vector<Texts>& choices, bool lineBelow);
    // Choices that share the width by how wide their texts are. Kanon.exe 0x14004e870, CARTAGRA.exe 0x140059310, LUNARiA.exe
    // 0x14004f120, AIR.exe 0x14004eb70.
    Row& addChoicesByWidth(const TextLooks& nameLook, const TextLooks& choiceLook, const Texts& name, const Texts& help, int count, int* value,
                           const std::vector<Texts>& choices);
    // Places from 0 to `highest`, `step` apart, with a text below some of them (Kind::Steps1). Below 0: the highest is at the
    // left. Kanon.exe 0x14004f590, CARTAGRA.exe 0x140059ec0, LUNARiA.exe 0x14004fd20, AIR.exe 0x14004f830.
    Row& addSteps(const TextLooks& nameLook, const TextLooks& labelLook, const Texts& name, const Texts& help, int highest, int step, int* value,
                  bool wraps, const std::vector<Texts>& labels);
    // Places from `lowest` to `lowest + span` with a number at the left (Kind::Steps2): volumes, sample voice. `shownAs`,
    // `format`: Row::shownAs, numberFormat. Kanon.exe 0x1400501e0, CARTAGRA.exe 0x14005a9b0, LUNARiA.exe 0x140050820, AIR.exe
    // 0x1400503c0.
    Row& addLevels(const TextLooks& nameLook, const TextLooks& labelLook, const Texts& name, const Texts& help, int lowest, int span, float shownAs,
                   int* value, const std::vector<Texts>& labels, const std::u16string& format);
    // A slider from 0 to `highest` (Kind::Slider). Kanon.exe 0x140051020, CARTAGRA.exe 0x14005b480, LUNARiA.exe 0x1400512e0,
    // AIR.exe 0x140050f10.
    Row& addSlider(const TextLooks& nameLook, const Texts& name, const Texts& help, int highest, int step, int* value);
    // A hint of the page's own; its sound, if 0, is that of the last row that has such an action. Kanon.exe 0x140051c00,
    // CARTAGRA.exe 0x14005bf80, LUNARiA.exe 0x140051ce0, AIR.exe 0x140051a80. `widths`: by language, only in AIR.exe and
    // CARTAGRA.exe, whose texts bring them along.
    void addHint(int hint, uint64_t keys, const Texts& texts, int sound = 0, const std::array<int, kMostLanguages>& widths = {});

    // ---- options_page_draw.cpp
    // Draws the page; `left`: how far it stands beside its place while pages slide. False: it isn't on the screen, or hasn't
    // been opened yet. Sets `track` and `knob` for the next step(). Kanon.exe 0x140046800, CARTAGRA.exe 0x1400509a0,
    // LUNARiA.exe 0x140047230, AIR.exe 0x140046c70.
    bool draw(int left);

    const std::deque<std::unique_ptr<Row>>& rows() const { return rows_; }
    Row& row(int index) { return *rows_[static_cast<size_t>(index)]; }
    bool empty() const { return rows_.empty(); }
    // The page or its bar is in the player's hand, the help is open or a question has just come up: the list around it leaves
    // everything to it (Kanon.exe 0x140026430, and inlined in 0x1402279d0).
    // The list has turned a page: a mouse that stood beside the rows counts as new. AIR.exe 0x140238040, CARTAGRA.exe 0x14029a670.
    void forgetMouseBeside() { offMouseRow_ = -1; }
    bool inHand() const { return drag_ != Drag::None || barState_ != 0 || helpOpen || asked; }

    // One frame, in the task's fiber: reads the input, scrolls, selects, changes values and calls what the rows have. It comes
    // back later when it opens a dialog or the help. Kanon.exe 0x14003f4f0, CARTAGRA.exe 0x1400494e0, LUNARiA.exe
    // 0x140040890, AIR.exe 0x14003f990.
    void step();
    // One of the hints that every page has; nothing for another number. Kanon.exe 0x1400519e0, CARTAGRA.exe 0x14005bc20,
    // LUNARiA.exe 0x140051ac0, AIR.exe 0x140051720.
    void addHint(int hint);
    // Scrolls to the row that was selected last. Kanon.exe 0x14004b430, CARTAGRA.exe 0x140055a60.
    void showLastRow();

    void prepareDraw() override;  // slot 3, Kanon.exe 0x140046410: makes the areas a finger can hit
    void unlink() override;       // slot 4, Kanon.exe 0x14003f490: the rows go

    // ---- what the pages' owners read and set

    Texts name;               // +0x2ea8: of the page (ItemSelect::addOptionsPage())

    // The sizes a page starts with are the layout's.
    int nameWidth;            // +0x2f20
    int choicesWidth;         // +0x2f24
    int columnGap;            // KOUSAI_TOSHI.exe +0x3704: between the two; the older exes have only the layout's
    int moreLeft = 0;         // KOUSAI_TOSHI.exe +0x370c, without the layout's left edge: the rows stand so much further right
    int boxHeight, boxRadius;  // HarmoniaFHD.exe +0x2f34, +0x2f38, KOUSAI_TOSHI.exe +0x3744, +0x3748: of the chosen one's box
    // KOUSAI_TOSHI.exe +0x44, +0x48: where the picture behind the selected row's name stands (OptionsDrawing::drawBack).
    int backX = 0, backY = 0;
    int extraWidth = 0;       // +0x2f28
    int rowHeight;            // +0x2f30
    int rowGap;               // +0x2f34
    int insetTop = 0;         // +0x65ac: of the rows' window, for a head of its own
    int insetBottom = 0;      // +0x65b0
    int insetRight = 0;       // +0x65bc
    bool waits = false;       // +0x65b8: nothing reacts, and the light over the selected row stays dark
    bool busy = false;        // +0x6598: a dialog or the help is open: the hints don't react
    bool asked = false;       // +0x6599: the question about the start values came up in this frame

    int selected = 0;         // +0x2f5c: -1 = none
    int lastShown = -1;       // +0x2f60: selected with the mouse; where the keys go on
    int changedRow = -1;      // +0x2f64: whose value was changed last
    int lastSelected = 0;     // +0x2f68: where a page opens again
    int touchedRow = -1;      // +0x2f6c: under the finger
    int contentBottom = -1;    // +0x2f4c: of the last row that shows
    int nextY = 0;            // +0x2f48: where the next row goes; whoever makes the rows moves it on
    double selectedSince = 0.0;       // +0x2f78: the time from which its light goes up and down
    Fader<float> scroll;      // +0x5590
    TouchAreas::Box track{};  // +0x5620: of the scroll bar, set by whoever draws it
    TouchAreas::Box knob{};   // +0x5630
    // For rows that have none, only with OptionsPageRules::pageHasActions: CARTAGRA.exe +0x6e90, +0x6ed0, +0x6f10, +0x6f14.
    std::function<void()> onAction, onHelp;
    int actionSound = 0, helpSound = 0;
    std::function<void()> onDefaults;  // +0x65c0: after everything went back to the start values
    std::function<void(OptionsPage&)> onDraw;  // +0x6600: called last by whoever draws the page (0x140046800)
    std::function<void()> onPrepareDraw;       // +0x6640: called by the list the page is in, after its own (0x1402272d0)
    std::array<int, kMostLanguages> helpPage{};     // +0x6d9c: which page of the help belongs here, by language
    // +0x6688: pictures of its own, by language; ItemSelect::draw() draws them over everything. Only pages of CARTAGRA.exe
    // have some (0x14005c1d0, 0x140369030); they belong to whoever puts them in here.
    std::array<ImageList*, 3> pictures{};

    // ---- pictures of the page
    // For choices whose text is only an arrow, U+2190 and U+2192; one without a picture stays a text.
    ImageRef arrowLeft, arrowRight;    // +0x58, +0x1780
    // Beside the names of the rows with a character's volume: a face each, cut from one picture.
    Image icons;                       // +0x2f98
    std::vector<OptionsDrawing::Cut> iconCuts;  // +0x4d78
    int iconX = 6, iconY = 0;          // +0x5578
    int iconNameX = 0;                 // +0x5580: how much further to the right the name stands
    uint32_t iconGrey = 0xff808080;    // +0x5584: its colour in a grey row
    uint32_t iconGreyMix = 0;          // +0x5588: and what is mixed in, by its alpha
    bool noBar = false;                // +0x65a8
    uint32_t blink = 0;                // +0x2f70: not 0: the light over the selected row goes on and off with its bit 3

    bool helpOpen = false;    // Kanon.exe 0x140583aa8
    // ---- wanted by others (OptionsMenu::beforeFibers reads it): Kanon.exe 0x140583aad, which 0x14003f4f0 sets at 0x140044c78
    // and 0x140045911 and clears at 0x140044eec and 0x140045af2: something the page has opened is on the screen, and the key
    // for the next language isn't asked for meanwhile. All four places lie in the show of a page's own help pictures (Kanon.exe
    // 0x140044630 to 0x140045af0), which step() leaves out because no page gets there (see help()): so nothing sets it.
    bool openedSomething = false;

    // ---- wanted by others: set by the page Voice (tasks/options_menu_pages.cpp), read by drawName()
    std::array<int, kMostLanguages> nameNarrower{};           // only CARTAGRA.exe +0x5eec: the room of the names beside `icons`, by language

    // Kanon.exe 0x140583aac: a character's voice was tried from its volume row (cOptions' MAIN reads and clears it).
    bool voiceTried = false;

private:
    enum class Drag : int { Stopped = -1, None = 0, Moving = 1 };  // +0x56dc

    struct Gesture;  // what one step() finds out on its way, options_page.cpp

    // ---- options_page_rows.cpp
    Row& placeRow(Row& row);  // 0x14004d2d0
    int namesEnd() const;     // where the choices begin

    // ---- options_page_draw.cpp. The exe keeps the five for boxes, bar, ticks and tracks in std::functions (0x140508000 to
    // 0x140508100) that no code ever changes. `y`: of the row on the screen, `value`: of the row, from the left.
    bool inFront() const;                                  // the task that draws has the input
    int rowY(const Row& row) { return static_cast<int>(static_cast<float>(row.y) - scrolled()); }
    int valuesLeft() const;                                // where the values begin
    void drawScrollBar();
    void drawChoices(Row& row, int y, int value);          // Kind::Choices
    void drawArrow(Row& row, Image& arrow, int x, int y, int lineY, int width, bool chosen);
    void drawSteps(Row& row, int y, int value);            // Steps1, Steps2, Steps4
    void drawFirstChoice(Row& row, int y, int value);      // Steps4
    void drawNumber(const Row& row, int trackY, int value);  // Steps2
    void drawLabels(const Row& row, int y, const std::array<uint32_t, 4>& colours);
    void drawSlider(Row& row, int y, int value);           // Slider, Slider6
    void drawParts(Row& row, int y, int value);            // Wrapping
    void drawKnobBox(int x, int y);
    void drawBacks();
    void drawBehindChoices(Row& row, int y, int value);
    // The place and width of the box around choice `i` of a row, whose place begins at x.
    std::array<int, 2> choiceBox(const Row& row, int i, int x) const;
    void drawIcons();
    void drawName(Row& row, int y);
    int lightOf(const Row& row) const;
    void drawLine(int y);                                  // 0x14004ac70
    void drawBack(Parts::Rectangles* plain, int x, int y, int w, int h, int light, bool grey, bool joined);  // 0x14004b670
    void drawChoiceBox(int x, int y, int w, int h, int alpha);         // 0x14004c6a0
    void drawBar(int x, int y, int w, int h, float at, int thumb);     // 0x14004c950
    void drawTick(Parts::Rectangles& plain, int x, int y, int kind, bool grey);  // 0x14004cc80
    void drawTrack(int x, int y, int w, float part, bool grey, bool slider = false);        // 0x14004ce00

    Row& at(int index) { return *rows_[static_cast<size_t>(index)]; }
    bool valid(int index) const { return index >= 0 && static_cast<size_t>(index) < rows_.size(); }
    bool hidden(int index) { return at(index).hidden(); }
    int language() const { return static_cast<int>(services_.language); }
    float scrolled();       // 0x14003e730 on it: the first question in a frame moves it on
    void light(int units);  // 0x140025af0 on +0x2f78
    void sound(int id);
    void openingSound();
    void valueSound();      // 0x14003e9b0: at most every fifteenth of a second
    void remember();        // every row's `before`
    void noteSelected();
    bool scrolling();       // 0x140025480 on the scroll fader
    void glideTo(float to, int frames) { scroll.glide(to, frames); }
    void clampScroll(int most);
    Point placeOfTask() const;
    int underFinger(const TouchAreas& areas);
    int underMouse(const TouchAreas& areas);
    // The settings a row can stand for that need more than being changed.
    int voiceIndex(const int* value) const;
    bool isMenuVoice(const int* value) const;
    bool canChoose(const Row& row, int choice) const;

    // The parts of step(), in its order.
    bool scrollable() const;
    int mostScroll();
    void updateHints();
    void leaveHiddenRow();
    bool followScrollBar(int most);
    int followDrag(int most);
    void findTouched(Gesture& g);
    void afterTouch(const Gesture& g, int hit);
    void followMouse();
    void selectTouched();
    void changeTouched(Gesture& g);
    void changeWithFinger(Gesture& g);
    void scrollWithStickAndWheel(int most);
    void selectFirstShown();
    bool selectAnything();
    bool selectAbove();
    bool selectBelow();
    void selectionMoved(int from);
    void changeWithKeys(bool left);
    void moveValue(bool left);
    bool decides();
    void decide();
    void otherHints();
    void askForDefaults();
    void help();
    void openRowHelp();
    void pageActions();
    void extras();

    Services& services_;
    Host& host_;
    std::deque<std::unique_ptr<Row>> rows_;  // +0x30
    size_t rowsMade_ = 0;           // +0x2f40
    double hoverSince_ = 0.0;       // +0x2f90
    int hoverGlow_ = 0;             // +0x2f88
    Drag drag_ = Drag::None;        // +0x56dc
    float dragFrom_ = 0.0f;         // +0x56e0
    float slideLimit_ = -1.0f;      // +0x56e4: always -1
    float speed_ = 0.0f;            // +0x56ec: the rows roll on after a drag
    bool tapped_ = false;           // +0x56f0
    int onBar_ = -1;                // +0x56f4
    int pressedRow_ = -1;           // +0x56f8: the row under the finger or, in the gap above it, the one below
    int pressedValue_ = -1;         // +0x56fc
    int barState_ = 0;              // +0x5700: 1 jumping there, 2 dragging the knob
    float knobFrom_ = 0.0f, fingerFrom_ = 0.0f;  // +0x5640
    bool sliding_ = false;          // +0x5704: a value follows the finger
    TouchAreas barArea_;            // +0x5708
    TouchAreas rowAreas_;           // +0x57d0: with the gap above
    TouchAreas rowAreasExact_;      // +0x5898
    TouchAreas barAreaDragged_;     // +0x5960
    int heldRow_ = -1;              // +0x5a28
    int offMouseRow_ = -1;  // CARTAGRA.exe +0x35dc, AIR.exe +0x342c: the selected row when the mouse was last beside all of them
    int startRow_ = -1;             // +0x5a2c
    bool opened_ = false;           // +0x659a
    double lastValueSound_ = 0.0;   // +0x65a0
};

}  // namespace nyan::luca
