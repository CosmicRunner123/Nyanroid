#pragma once

// A page of settings: rows with a name at the left and choices, a slider or a list at the right, scrolled together.
// Class cOptionsPage (Kanon.exe 0x14003ec10 to 0x140053400, object 0x6dc0 bytes, vftable 0x140484c18; CARTAGRA.exe
// 0x140048b70 on, LUNARiA.exe 0x14003ffb0 on, AIR.exe 0x14003f0c0 on). The options, the volume pages of the music and
// movie players, the sample voice window and the system menu each fill one with rows and call step() once a frame.
//
// This file and options_page.cpp hold the page itself: rows, scrolling, selecting and changing values. What makes the rows
// (Kanon.exe 0x14004ce00 to 0x140051020) and what draws them (0x140046800, 0x14004ac70, 0x14004ad00, 0x14004b670, 0x14004c6a0
// to 0x14004cc80) is not in them yet: TODO.

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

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
    // A row that comes under a mouse that stays where it is makes no sound.
    bool stillMouseIsQuiet = false;
};
OptionsPageRules optionsPageRulesFor(LucaGame game);

class OptionsPage : public ObjectLink {
public:
    using Texts = std::array<std::u16string, 3>;  // Japanese, English, Chinese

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

    // One row, 0x15f8 bytes (Kanon.exe 0x14003e7d0).
    struct Row {
        int index = 0;                   // +0x00
        Kind kind = Kind::Choices;       // +0x7c
        Texts name;                      // +0x80
        Texts help;                      // +0xf8
        int y = 0;                       // +0x170: in the page, the first one at viewTop
        int height = 0;                  // +0x178
        int places = 0;                  // +0x17c: how many a value has side by side; 0 = the row has no value
        std::array<TouchAreas, 3> areas; // +0xdc0: of the choices or of the slider's places, by language

        int own = 0;                     // for a row that changes no setting
        int* value = &own;               // +0xd88: the setting itself
        int before = 0;                  // +0xd90: what it was before the finger that is down now
        int step = 1;                    // +0xd98
        int lowest = 0;                  // +0xd9c
        int span = 0;                    // +0xda0: from the lowest to the highest
        bool reversed = false;           // +0xda4: the highest value is at the left
        bool wraps = false;              // +0xdb8
        bool fixed = false;              // +0xdba: can't be changed here
        bool grey = false;               // +0xdbb: nor now

        std::vector<Texts> choices;      // +0x1018: an empty one can't be chosen
        std::array<bool, 256> usable{};  // +0x12b8: of the choices
        std::function<bool()> hidden = [] { return false; };  // +0x13b8
        std::function<void(Row&)> onAction;   // +0x13f8
        std::function<void(Row&)> onHelp;     // +0x1438
        std::function<void(Row&)> onExtra1;   // +0x1478
        std::function<void(Row&)> onExtra2;   // +0x14b8
        std::function<void(Row&)> onTap;      // +0x14f8: instead of onAction, for a tap
        std::function<void(Row&)> onFrame;    // +0x1538: every frame, first thing
        int actionSound = 0;             // +0x15b8, 0 = none
        int helpSound = 0;               // +0x15bc
        int extra1Sound = 0;             // +0x15c0
        int extra2Sound = 0;             // +0x15c4
        int tapSound = 0;                // +0x15c8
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
    const std::deque<std::unique_ptr<Row>>& rows() const { return rows_; }
    Row& row(int index) { return *rows_[static_cast<size_t>(index)]; }
    bool empty() const { return rows_.empty(); }
    // The page or its bar is in the player's hand, the help is open or a question has just come up: the list around it leaves
    // everything to it (Kanon.exe 0x140026430, and inlined in 0x1402279d0).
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
    std::array<int, 3> helpPage{};     // +0x6d9c: which page of the help belongs here, by language

    bool helpOpen = false;    // Kanon.exe 0x140583aa8

    // Kanon.exe 0x140583aac: a character's voice was tried from its volume row (cOptions' MAIN reads and clears it).
    bool voiceTried = false;

private:
    enum class Drag : int { Stopped = -1, None = 0, Moving = 1 };  // +0x56dc

    struct Gesture;  // what one step() finds out on its way, options_page.cpp

    Row& at(int index) { return *rows_[static_cast<size_t>(index)]; }
    bool valid(int index) const { return index >= 0 && static_cast<size_t>(index) < rows_.size(); }
    bool hidden(int index) { return at(index).hidden(); }
    int language() const { return static_cast<int>(services_.language); }
    float scrolled();       // 0x14003e730 on it: the first question in a frame moves it on
    void light(int units);  // 0x140025af0 on +0x2f78
    void sound(int id);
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
    int offMouseRow_ = -1;  // CARTAGRA.exe +0x35dc: the selected row when the mouse was last beside all of them
    int startRow_ = -1;             // +0x5a2c
    bool opened_ = false;           // +0x659a
    double lastValueSound_ = 0.0;   // +0x65a0
};

}  // namespace nyan::luca
