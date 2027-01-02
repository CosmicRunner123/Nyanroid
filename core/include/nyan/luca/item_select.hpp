#pragma once

// The list behind every menu page (class cItemSelect, Kanon.exe vtable 0x1404908b0, 0x140225710 to 0x140247e40): pages side by
// side, each a row, a column or a grid of items, or a page of the options. It has the cursor, the scrolling, the keys, the pad,
// the mouse and the fingers, the sounds, and it draws the items unless the page that uses it does that itself.
//
// How a page uses it: fill in `next` (how the items of the next page stand), addPage(), Page::add() for each item, the
// callbacks it wants, start(); then run() once a frame, which is true until something has been decided (`decided`, choice());
// draw() when the page draws. The exe's own names are used where it has them: Item, Page, Cursor, Direction.
//
// Offsets are those of Kanon.exe's object (0x23a0 bytes). Private functions stand in the section of the file they are in.

#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class ScriptVm;  // script_vm.hpp

class GuideButtons;  // guide_buttons.hpp
class Image;         // image.hpp
class ImageList;     // image_list.hpp: the pictures of a page
class Text;          // text_object.hpp
struct TextFont;     // text_layout.hpp
class TextureRef;    // texture_store.hpp
class OptionsPage;   // the rows of sliders and switches (class cOptionsPage)

// A fader that takes this frame's step when somebody asks for its value (byte +0x7c of cFadeCore, set by its constructor); it
// steps only once a frame, however often it is asked.
template <typename T>
class AskedFader : public Fader<T> {
public:
    bool stepsWhenAsked = true;  // +0x7c; also in Fader::step()'s place in the lists that step it themselves

    // Kanon.exe 0x14003e730 (float), 0x140023620 (int).
    T now(const Services& services) {
        if (stepsWhenAsked) this->step(services.motion, services.motionRules);
        return this->value();
    }
    // Kanon.exe 0x140025480.
    bool moving(const Services& services) {
        if (stepsWhenAsked) this->step(services.motion, services.motionRules);
        return this->busy();
    }
    // Kanon.exe 0x14003d890.
    void finishNow(const Services& services) {
        if (stepsWhenAsked) this->step(services.motion, services.motionRules);
        this->finish();
    }
};

// Position and size of a part of a picture; w or h 0 = there is none.
struct ItemCut {
    int16_t x = 0, y = 0, w = 0, h = 0;
    bool empty() const { return w == 0 || h == 0; }
};

// Where the exes differ. Filled in by itemSelectRulesFor(), which has the addresses of HarmoniaFHD.exe, planetarian_SnowGlobe.exe
// and KOUSAI_TOSHI.exe where they aren't said here.
struct ItemSelectRules {
    // ---- item_select.cpp
    // With `hoverOnly` a cursor that is on no item comes on one when the list is entered: the exe turns item into ~item
    // whichever it was (Kanon.exe 0x140226f8b); the others leave one that is on none (LUNARiA.exe 0x140222ba0, AIR.exe
    // 0x14022c2c0, CARTAGRA.exe 0x140293990).
    bool enteringFlipsNone = false;
    // A page keeps which item had the last sound (Page::soundItem, soundId): coming to the same item again makes no second
    // sound 3 (AIR.exe 0x14023b1d0). Entering forgets it (AIR.exe 0x14022c2c0, CARTAGRA.exe 0x140293990).
    bool keepsSoundItem = false;
    // Entering forgets a page that was sliding in and a mark that was held (CARTAGRA.exe 0x14028ce70).
    bool enteringForgetsTurn = false;
    // Closing the list sets `flags` to 0 (AIR.exe 0x140242e60, CARTAGRA.exe 0x1402a6290).
    bool closingClearsFlags = false;
    // The pages are placed before the fiber's step, too, not only after it (CARTAGRA.exe 0x14028d600).
    bool placesBeforeStep = false;
    // ---- item_select_main.cpp (from blockedStaysBeginning on all of them CARTAGRA.exe 0x14028da50)
    // A cursor that is on no item doesn't know where it was: `item` is -1 and not ~item, and the first key starts at the first
    // item or the last (LUNARiA.exe 0x140223710, 0x14022ac10 to 0x14022bc40).
    bool forgetsItem = false;
    // A key that has moved the cursor by Page::nextItem or on a page whose items stand anywhere hides the mouse, as on the
    // other pages (not in LUNARiA.exe 0x140223710, at 0x140228a18).
    bool freeMoveHidesMouse = true;
    // With `decided` at kBlocked the list doesn't begin: `begins` stays set, and the frame goes on.
    bool blockedStaysBeginning = false;
    // The mouse over the items is not asked while a page is in the hand (edgeX, edgeY), and an item that scrolls counts only
    // inside the page's `inner`.
    bool hoverByInner = false;
    // The sound of moving is made for the mouse only if the cursor was on another item, and not while an item is carried
    // (planetarian_SnowGlobe.exe 0x140234500, too).
    bool hoverSoundsIfMoved = false;
    // That sound is made even if it was the item that came to the mouse, not the mouse to the item.
    bool hoverSoundNeverQuiet = false;
    // The items are told when the mouse comes on them and leaves them, and where it is (Item::cameUnder, wentFrom, onMouse;
    // planetarian_SnowGlobe.exe 0x140234010, 0x140234500, too).
    bool tellsOfMouse = false;
    // Items can be picked up and carried onto others (Item::Carried; planetarian_SnowGlobe.exe 0x140234500, too).
    bool carriesItems = false;
    // A page in the hand is let go for an item that can be carried.
    bool letsPageGoForItem = false;
    // A page is only scrolled along a bar that has been drawn (Page::barTouch): by dragging, wheel and stick.
    bool scrollsByDrawnBar = false;
    // A page that goes on by itself goes by the time that has passed, and gets slower by the width of the screen; else a frame is
    // a step, and it is the height.
    bool runsByTime = false;
    // A finger scrolls a page only from its `inner`, if it has one, and not while an item is carried. (The others always go by
    // the page's own area.)
    bool dragsFromInner = false;
    // What a press is on: an item has to be under the finger where it is and where it came down, moved along with the page since;
    // nothing while the page is in the hand.
    bool pressGoesByStart = false;
    // The wheel also scrolls sideways (Page::wheelSideways), and each notch sounds (planetarian_SnowGlobe.exe 0x140234500, too).
    bool wheelAlsoSideways = false;
    // It gets no other work while it can scroll the page, and where the page has an area for it, the mouse has to be in it.
    bool wheelIsKept = false;
    // A touch on a turn button lights the turn buttons' own cursor, too, not only the page's (KOUSAI_TOSHI.exe 0x140264460).
    bool turnButtonsLight = false;
    // A key that moves the cursor from no item starts at the item under the mouse, if that is one that can't be chosen.
    bool keysStartAtMouse = false;
    // While the list waits after a decision somebody may take it back (`decided` = kNothing), which ends the wait.
    bool waitCanBeTakenBack = false;
    // A tap decides the item it is on, even if the cursor is on another.
    bool tapDecidesWhatIsHit = false;
    // ---- item_select_layout.cpp
    // The frames turnTo() is given count (LUNARiA.exe 0x1402306c0, CARTAGRA.exe 0x14029a670); the others take no notice of them
    // (Kanon.exe 0x140234ed0, AIR.exe 0x140238040).
    bool turnHasFrames = false;
    // A page of options that is turned to scrolls to the row that was selected last and selects it; else it stays as it was
    // left (LUNARiA.exe 0x1402306c0).
    bool turnShowsLastRow = true;
    // Only the items with Item::inInner scroll; the others stay where they are. How far a page can be scrolled is worked out
    // anew in every frame, `inner` counts for what is in view, and a page is also scrolled sideways to its cursor
    // (CARTAGRA.exe 0x14029cf60, 0x140297ae0, 0x140297f30, 0x1402985a0).
    bool onlyInnerScrolls = false;
    // With onlyInnerScrolls: that is worked out for hidden items, too, and also for a page that couldn't be scrolled before, and
    // it can become 0 again (planetarian_SnowGlobe.exe 0x140242f20).
    bool measuresAlways = false;
    // With onlyInnerScrolls: an item counts as seen if a part of it is, and a page isn't scrolled to an item that lies wholly outside
    // `inner` (planetarian_SnowGlobe.exe 0x14023e4f0, 0x14023e0b0).
    bool seenInPart = false;
    // An item that is put somewhere by hand ends the page's order (Page::inOrder): the layout's size of the items doesn't
    // count any more, and rows and columns grow no longer (CARTAGRA.exe 0x14029c1c0).
    bool handEndsOrder = false;
    // A key to the left or right brings a cursor that isn't seen in full to the middle too, not only one up or down.
    bool centresSideways = false;
    // Items without pictures are as faint as the list has it for the next page, too (CARTAGRA.exe 0x14029b6d0).
    bool plainItemsFaint = false;
    // ---- item_select_draw.cpp
    int glowPeriod = 40;  // of the glow under the cursor, in frames: a global number that is 40 in all four (Kanon.exe 0x14008ce11)
    // While a slide screen moves, the items' places on the screen are not kept for the mouse (Kanon.exe 0x140238f70); not in
    // LUNARiA.exe 0x140234330.
    bool waitsForSlides = true;
    // Sizes, spacing and font of a caption are those of the language its text is from (LUNARiA.exe 0x140235c30), not the
    // game's (Kanon.exe 0x14023a8f0).
    bool captionByItsText = false;
    // A caption can be drawn as another language's (Caption::drawnAs), and a Chinese one with kana in it is drawn as a
    // Japanese one (AIR.exe 0x14023dcc0, CARTAGRA.exe 0x1402a1ca0).
    bool captionPicksLanguage = false;
    int chineseWithKana = 2;  // the one Chinese this is done for (planetarian_SnowGlobe.exe 0x140247cb0: 3, the simplified one)
    // The widest outline (style 4) of a text that is made narrower isn't seen: the call leaves out the language, so that
    // everything behind it means something else (AIR.exe 0x14023ead2, CARTAGRA.exe 0x1402a1ca0).
    bool narrowTextLosesWidest = false;
    // A caption's own font is one for each language; where one is missing, the first (CARTAGRA.exe 0x1402a1ca0, 0x1402a2bd0).
    bool drawFontByLanguage = false;
    // A caption is faint twice over on a faint page (CARTAGRA.exe 0x1402a234b).
    bool captionFaintTwice = false;
    // An item is drawn as faint as its page's `strength`, too (CARTAGRA.exe 0x1400b4b90).
    bool pageHasStrength = false;
    // A page is only drawn if it can be seen, and one whose items were put in their places by hand is as wide as they are
    // (CARTAGRA.exe 0x14029f4f0). The scroll bars go by the item that lies farthest, not the last one, and are only there
    // if that is beyond the page (CARTAGRA.exe 0x14029fd30).
    bool goesByFarthestItem = false;
    // The mouse is put on where an item is now, in whole pixels, and also while another task is in front (LUNARiA.exe
    // 0x14023a290); the others go by where it is when nothing slides (Kanon.exe 0x14023ebe0).
    bool mouseToPlaceNow = false;
    bool mouseAlsoBehind = false;  // that, but to where it is when nothing slides (planetarian_SnowGlobe.exe 0x14024c7e0)
    // setMarks() goes by the gap and the width it is given (LUNARiA.exe 0x1402387f0, CARTAGRA.exe 0x1402a4670); the others
    // take 12 and 156 whatever the caller says (Kanon.exe 0x14023d130, AIR.exe 0x140240e00).
    bool marksAsAsked = false;
    // The marks make the sound of moving as soon as another one is pressed, and none when they are let go (CARTAGRA.exe
    // 0x1402a4fe0).
    bool marksSoundAtOnce = false;
    // where() on a page of options without a last row says the selected one (LUNARiA.exe 0x140237770).
    bool whereTakesSelected = false;
};
ItemSelectRules itemSelectRulesFor(LucaGame game);

class ItemSelect : public ObjectLink, public SlidingList {
public:
    // How a page's items stand (stPage +0x50).
    enum Arrangement {
        kFree = 0,         // each where it was put
        kRows = 1,         // from the left to the right, then the next row
        kColumns = 2,      // from the top down, then the next column
        kRowsFromRight = 3,
    };
    enum Direction { kLeft = 0, kUp = 1, kRight = 2, kDown = 3 };  // the exe's DIRECTION
    // What `decided` holds. With kBlocked nothing can be decided (nothing in Kanon.exe sets it).
    enum Decided : int8_t { kNothing = 0, kDecided = 1, kBlocked = 2 };

    struct Box {
        int x = 0, y = 0, w = 0, h = 0;
    };
    using Cut = ItemCut;

    struct Page;
    struct Item;
    struct ItemSource;

    // What an item stands for; a copy of the decided one stays in the list (0x2b0 bytes, item +0x440, list +0x3c8).
    // Everything but page and item is only kept for the page that uses the list.
    struct Choice {
        int page = -1;                       // +0x00
        int item = 0;                        // +0x04: its number in the page
        int value = 0;                       // +0x08: also what `task` is started with, unless kUnset
        int value2 = 0;                      // +0x0c
        std::array<int, 6> more{};           // +0x10
        std::array<std::u16string, 4> text;  // +0x28
        std::array<std::array<std::u16string, kMostLanguages>, 4> names;  // +0xc8: by language
        Task* task = nullptr;                // +0x2a8: opened while the list waits after the decision
        // How it was decided: CARTAGRA.exe +0x2f0, +0x2f1, +0x2f8. start() forgets it in every item (0x14028cd00). No page that
        // was read asks for it.
        struct How {
            bool byFinger = false, byMouse = false;
            uint64_t keys = 0;  // which of the deciding keys were pressed
        } how;
    };

    // A text drawn on an item (0x120 bytes, item +0x740 and +0x860, list +0x1ea8). Kanon.exe 0x140061e30.
    struct Caption {
        std::array<std::u16string, kMostLanguages> text;  // +0x00: by language; an empty one is another's
        std::array<int, kMostLanguages> size{};           // +0x78: of the letters, by language; 0 = the style's
        std::array<int, kMostLanguages> spacing{};        // +0x90: TextLayout::baseSpacing
        std::array<int, kMostLanguages> lineSpacing{};    // +0xa8: TextLayout::lineSpacing
        std::array<int, kMostLanguages> spaceWidth{};     // +0xc0: TextLayout::spaceWidth
        uint32_t colour = 0xffffffff;        // +0xd8
        int style = 0;                       // +0xdc: 0 none, 1 shadow, 2 outline, 3 wide outline, 4 the widest
        uint32_t backColour = 0xff000000;    // +0xe0
        int alignX = 0;                      // +0xe4: 0 in the middle, 1 right, else left
        int alignY = 0;                      // +0xe8: 0 in the middle, 1 at the bottom, else at the top
        int left = 0, top = 0, right = 0, bottom = 0;  // +0xec: what stays free of the item
        int shiftX = kUnset, shiftY = kUnset;          // +0xfc
        // +0x104
        ScriptVm* font = nullptr;            // +0x108: the script whose variables fill its tags (cText +0x2e8); null = none do
        int fontArgument = 0;                // +0x110: how far ruby may stand out (cText +0x1e8)
        const void* drawFont = nullptr;      // +0x118: a TextFont of its own; the text is then one plain line. With
                                             // drawFontByLanguage the first of three const TextFont*, by language
        // The exe's strings know whether they are UTF-8 (byte +0x10 of each is 2, like all that stand in the exe itself) or
        // UTF-16 (3). Its search for tags reads both as UTF-8, and finds something else in UTF-16.
        std::array<bool, kMostLanguages> utf16{};
        // AIR.exe, CARTAGRA.exe +0x78: the language it is drawn as, by the game's; below 0: itself.
        std::array<int, kMostLanguages> drawnAs{-1, -1, -1, -1, -1};

        // Kanon.exe 0x140225710 (item_select).
        void clear();
    };

    // The cursor of a page (the exe's stCursor, 0x38 bytes; page +0x838, and one for the buttons beside the pages, +0x1c68).
    struct Cursor {
        int item = 0;              // +0x00: the item it is on; ~item (below 0) = on none, and where it was
        int other = -1;            // +0x04
        Page* page = nullptr;      // +0x08
        double since = 0.0;        // +0x10: FrameClock::counter() from which the glow is counted
        double moved = 0.0;        // +0x18: when it came here
        float waits = 0.0f;        // +0x20: frames left to wait after the decision
        bool decided = false;      // +0x24: waits now
        double decidedAt = 0.0;    // +0x28
        bool hidden = false;       // +0x30: glow() is 0
        bool fresh = false;        // +0x31: the glow begins now
    };

    // One item, 0x988 bytes. Kanon.exe 0x140062770.
    struct Item {
        // Where it is now (Page::place()).
        float x = 0.0f, y = 0.0f;                  // +0x00
        float width = 0.0f, height = 0.0f;         // +0x08
        ItemSelect* list = nullptr;                // +0x10: of an item that belongs to no page (the buttons)
        FiberTask* task = nullptr;                 // +0x18: the list's
        Page* page = nullptr;                      // +0x20
        float touchX = 0.0f, touchY = 0.0f, touchW = 0.0f, touchH = 0.0f;  // +0x28: the part of it that reacts; 0 = all of it
        Point touchFrom, touchSize;                // +0x38, +0x40: the same on the screen
        std::array<int, 3> circle{};               // +0x48: not 0: reacts in a circle instead: radius, x, y of its middle
        std::function<bool(Point)> touches;        // KOUSAI_TOSHI.exe +0x58: asked instead, with the pointer on the screen
        uint32_t glowColour = 0;                   // +0x54: laid over the picture under the cursor; alpha 0 = nothing is
        bool glowInverted = false;                 // +0x58: strongest where the glow is weakest
        AskedFader<int> alpha;                     // +0x60
        AskedFader<int> greyAlpha;                 // +0xf0: when it can't be chosen
        AskedFader<float> placeX, placeY;          // +0x180, +0x210: in its page
        bool hidden = false;                       // +0x2a0: neither drawn nor reached
        bool usable = false;                       // +0x2a1
        int reserved2a4 = 0;                       // +0x2a4: drawn in the order of (this << 16 | index); the list sets it to 0
        std::function<void(Item&)> onFrame;               // +0x2a8: at the start, and then before each frame's input
        std::function<void(Item&, Cursor&)> onPrepareDraw;  // +0x2e8: slot 3, while its page is on the screen
        std::function<void(Item&, Cursor&)> draw;         // +0x328: instead of the page's and the list's
        std::function<void(Item&)> reserved368;           // +0x368: the list itself never calls it
        std::function<bool(Item&)> mayDecide;             // +0x3a8: asked instead of making the sound; false = no
        std::function<void(Item&)> onDecided;             // +0x3e8: called when the wait after the decision is over
        int index = 0;                             // +0x428: its number in the page
        int pageIndex = 0;                         // +0x42c
        float seenX = 0.0f, seenY = 0.0f;          // +0x430: where it stands when nothing slides
        Choice choice;                             // +0x440
        // The pictures belong to the page's ImageList, or to the list's.
        Image* normal = nullptr;                   // +0x6f0
        Image* over = nullptr;                     // +0x6f8: under the cursor
        Image* pressed = nullptr;                  // +0x700
        float imageX = 0.0f, imageY = 0.0f;        // +0x708: where the pictures stand in it
        Image* greyNormal = nullptr;               // +0x710: when it can't be chosen
        Image* greyOver = nullptr;                 // +0x718
        Image* greyPressed = nullptr;              // +0x720
        int reserved728 = 0;                       // +0x728
        int sound = 0, soundAfter = 0;             // +0x730: ids of voices or sounds played at the decision and after the wait
        double since = 0.0;                        // +0x738: its page has been opened
        Caption caption, caption2;                 // +0x740, +0x860
        bool touched = false;                      // +0x980: the pointer is on it in this frame
        // CARTAGRA.exe +0xac9 to +0xacb: `touched` of the frame before (kept by 0x14028d600), and the one frame in which the
        // pointer comes on the item and leaves it (0x14028fa5c; pages of the game ask for them).
        bool wasTouched = false, cameUnder = false, wentFrom = false;

        // CARTAGRA.exe alone: how long this item waits after its decision, instead of its page's and the list's; and the keys that
        // decide it, instead of its page's (0 = those).
        int waitAfter = kUnset, waitAfterTouch = kUnset;  // +0x454, +0x458
        uint64_t decideKeys = 0;                   // +0x460
        // CARTAGRA.exe +0x2c8: called in every frame with the place of the mouse in the item, wherever the mouse is.
        std::function<void(Item&, Point mouse)> onMouse;

        // CARTAGRA.exe alone: an item that a finger can carry onto another one.
        struct Carried {
            enum State { kNever = 0, kCan = 1, kNow = 3, kLetGo = 4 };
            int state = kNever;  // +0x468
            int alpha = 0;       // +0x46c: of the copy that is drawn beside the item itself
            int onto = 0;        // +0x470: the item it is over, -1 = none
            Point pointer;       // +0x474
            float byX = 0.0f, byY = 0.0f;                 // +0x47c: how far it has been carried
            // +0x488: called in every frame in the hand (kNow; `onto`: the item under it, below 0 = none; false = not there) and
            // once when it is let go (kLetGo, `onto`: the last one that was right).
            std::function<bool(Item&, State state, Point pointer, int onto)> move;
            std::function<void(Item&, Point pointer)> draw;  // +0x4c8: draws the copy instead of the item's own function
        } carried;
        bool inInner = true;                       // CARTAGRA.exe +0x450: cut to the page's `inner`; it alone scrolls
        int reserved984 = 0;                       // +0x984

        // Everything that comes ready made, if the source says so. Kanon.exe 0x1402258a0 (item_select).
        void take(const ItemSource& source);

        // Sets the pictures of an item that exists already; false without `normal`. Kanon.exe 0x140238ba0 (item_select_draw).
        bool setPictures(const Image* normalPicture, Cut normalCut, const Image* overPicture, Cut overCut, const Image* pressedPicture, Cut pressedCut, int atX, int atY);
    };

    // What a button or an item is made of when the pictures come ready made (0x1c8 bytes, filled in by the pages).
    // Kanon.exe 0x140235d00, 0x1402258a0.
    struct ItemSource {
        bool used = false;               // +0x00: false: only the pictures and the place count
        int x = kUnset, y = kUnset;      // +0x04
        const Image* normal = nullptr;   // +0x10
        const Image* over = nullptr;     // +0x18
        const Image* pressed = nullptr;  // +0x20
        Cut normalCut, overCut, pressedCut;  // +0x28, +0x30, +0x38
        Task* task = nullptr;            // +0x40: Choice::task
        std::array<std::u16string, 2> text;  // +0x48, +0x70: Choice::text
        int value = 0, value2 = 0;       // +0x98
        int sound = 0, soundAfter = 0;   // +0xa0
    };

    // How the items of a page stand; what addPage() gives to the next one (list +0x1dc8, page +0x48).
    struct Layout {
        int x = 0, y = 0;                    // +0x48: of the page
        int arrangement = kFree;             // +0x50
        int columns = 0, rows = 0;           // +0x54
        int stepX = 0, stepY = 0;            // +0x5c: from one item to the next
        int itemWidth = 0, itemHeight = 0;   // +0x64: 0 = the picture's
        int wrapX = 1, wrapY = 1;            // +0x6c: 1 = from the last to the first, 2 = and scrolls round
        int skipsGaps = 0;                   // +0x74
        int alpha = 255, greyAlpha = 128;    // +0x78
    };

    // How far a page can be scrolled, and the bar that shows it.
    struct Bar {
        float reach = 0.0f;  // +0x138, +0x1e8: how much longer the items are than the page; 0 = doesn't scroll
        int x = 0, y = 0;    // +0x13c, +0x1ec
        int before = 0, after = 0;  // +0x144, +0x1f4: shorter by this at its ends
        int length = 0x20;   // +0x14c, +0x1fc
        int width = 0x14;    // +0x150, +0x200
    };

    // One page, 0x870 bytes. Kanon.exe 0x1400264a0.
    struct Page {
        explicit Page(ItemSelect& owner);
        ~Page();
        Page(const Page&) = delete;
        Page& operator=(const Page&) = delete;

        int x = 0, y = 0;                    // +0x00: where it is now; 0 of a page that isn't there
        int width = 0, height = 0;           // +0x08: of what is seen of its items; 0 = the screen's
        OptionsPage* options = nullptr;      // +0x10: instead of items
        bool hintsAdded = false;             // OptionsPage +0x659b: drawPage() has given it the hints every such page has
        std::deque<Item> items;              // +0x18
        ItemSelect& list;                    // +0x40
        Layout layout;                       // +0x48
        int index = 0;                       // +0x80: which page it is
        int drawnAlpha = 255;                // +0x84: what draw() was given
        int count = 0;                       // +0x88: of its items
        float glowPeriod = std::numeric_limits<float>::quiet_NaN();  // +0x8c: NaN = the style's
        int waitAfter = kUnset;              // +0x90: instead of the list's
        int waitAfterTouch = kUnset;         // +0x94
        int areaX = kUnset, areaY = kUnset;  // +0x98: where it is seen, instead of its own place
        int areaW = 0, areaH = 0;            // +0xa0
        AskedFader<float> scrollY;           // +0xa8
        Bar barY{0.0f, 8};                   // +0x138: at the right
        AskedFader<float> scrollX;           // +0x158
        Bar barX{0.0f, 0, 8};                // +0x1e8: at the bottom
        Box barTouch;                        // +0x204: as it was drawn
        Box thumb;                           // +0x214
        bool scrolledByHand = false;         // +0x224: the cursor may be on an item that isn't seen
        std::unique_ptr<ImageList> pictures;  // +0x228
        TouchAreas touch;                    // +0x480: of the items (Kanon.exe 0x140237c90)
        std::vector<Item*> drawOrder;        // +0x548
        bool cut = false;                    // +0x560: the items are cut to the page
        int mouseFollows = 0;                // +0x564: the mouse is put on the item the keys go to
        float mouseX = std::numeric_limits<float>::quiet_NaN();  // +0x568: where on it; NaN = its middle
        float mouseY = std::numeric_limits<float>::quiet_NaN();
        int soundItem = -1, soundId = -1;    // AIR.exe +0x570, CARTAGRA.exe +0x6e8: see ItemSelectRules::keepsSoundItem
        bool placed = false;                 // +0x570: place(true) has been here
        // CARTAGRA.exe alone: the keys that decide (+0x6e0, 0 = Key::Decide), and where in the page the mouse has to be for the
        // wheel to scroll it (+0x138, from its place; without a width everywhere).
        uint64_t decideKeys = 0;
        Box wheelArea;
        bool wheelSideways = false;          // CARTAGRA.exe +0x2a4: the wheel scrolls it to the left and right
        TouchAreas touchFixed;               // CARTAGRA.exe +0x5f0: of the items without `inInner`; those come first
        AskedFader<int> strength{fullStrength()};  // CARTAGRA.exe +0x90: see ItemSelectRules::pageHasStrength
        bool inOrder = false;                // CARTAGRA.exe +0x50: every item stands where the arrangement has it
        Box inner;                           // CARTAGRA.exe +0x148: from the page's corner: where the items with `inInner` are seen
        std::function<void(Item&, Cursor&)> drawItem;               // +0x578
        std::function<int(Page&, int item, Direction)> nextItem;    // +0x5b8: where the cursor goes; below 0 = nowhere
        // KOUSAI_TOSHI.exe +0x6f8 only: asked in every frame before the keys. Another item than the cursor's: it goes there.
        std::function<int(Page&)> itemByStick;
        std::function<void(Page&, int now, int before, int direction)> onMove;  // +0x5f8; direction -1: another page
        std::function<void(Item&, int sound)> playSound;            // +0x638: instead of the list's
        std::function<bool(Page&)> takesOver;                       // +0x678: true = nothing else happens in this frame
        std::function<void(Page&)> onFrame;                         // +0x6b8
        std::function<void(Page&)> onPrepareDraw;                   // +0x6f8: slot 3, while it is on the screen
        std::function<void(Page&)> beforeDraw, afterDraw;           // +0x738, +0x778
        // Draws a scroll bar: the groove, where the thumb begins in it and how long it is.
        std::function<void(Page&, int x, int y, int w, int h, float thumbAt, int thumbLength)> drawBarY, drawBarX;  // +0x7b8, +0x7f8
        Cursor cursor;                       // +0x838

        static AskedFader<int> fullStrength() {
            AskedFader<int> one;
            one.put(255);
            return one;
        }
        Item* at(int item) { return item >= 0 && item < static_cast<int>(items.size()) ? &items[static_cast<size_t>(item)] : nullptr; }
        Services& services() const { return list.services_; }

        // One column of items without pictures: so many rows are seen, each of this size and `step` below the one before. The page
        // is as large as those rows. Kanon.exe 0x140062230, LUNARiA.exe 0x140060e20, AIR.exe 0x140062c50, CARTAGRA.exe
        // 0x1400b4dc0 (which also says that the items stand in order: 0x1400b4e4c).
        void standInRows(int rows, int itemWidth, int itemHeight, int stepX, int stepY);

        // An item with pictures. x and y kUnset: where the arrangement has it. The sizes come from the first cut or picture,
        // unless the layout has them. Kanon.exe 0x140236600 (item_select_layout).
        Item& add(int atX, int atY, const Image* normalPicture, Cut normalCut = {}, const Image* overPicture = nullptr, Cut overCut = {},
                  const Image* pressedPicture = nullptr, Cut pressedCut = {}, int imageX = 0, int imageY = 0);
        // An item without one. Kanon.exe 0x140236fe0 (item_select_layout).
        Item& addPlain();

        // Works out where the page and its items are in this frame. `settled`: nothing slides, so that seenX and seenY are
        // kept. Kanon.exe 0x140237230 (item_select_layout).
        void place(bool settled = false);

        // Scrolls until the item under the cursor is seen; false: it is already. Kanon.exe 0x1402331d0 (item_select_layout).
        bool scrollToCursor(int frames);
        // Is the item under the cursor in view? CARTAGRA.exe 0x140297f30 is told whether a part of it is enough (`part`);
        // the others always take a part. Kanon.exe 0x1402334c0 (item_select_layout).
        bool cursorSeen(bool part = true);
        // Whether an item can be seen: part of it or (whole) all of it. Kanon.exe 0x1402336a0 (item_select_layout).
        bool cursorIn(bool whole);
        // Scrolls at once until the cursor's item stands in the middle, if it isn't seen. 0x140233880 (item_select_layout).
        void centreCursor();

        // Do the numbers of the items run from left to right where they stand? false: from top to bottom (one column).
        // Kanon.exe 0x140230c50 (item_select_layout).
        bool runsAcross() const;
        // Where a key moves the cursor from `item` (below 0: it is on none), by where the items stand; true: it is another
        // one now. At the edge it may turn the page instead, with its sound. Kanon.exe 0x140231140 (item_select_layout).
        bool moveCursor(int& item, Direction direction);
        // An area of `touch` for every item that has none yet. Kanon.exe 0x140237c90 (item_select_layout).
        // In CARTAGRA.exe 0x14029e060 it also switches off those of the items that have been scrolled out of `inner`.
        void addTouchAreas();
        // The item that is touched there, -1 = none: also for a pointer that has not been anywhere yet (-1, -1).
        // Kanon.exe 0x1402a6ea0, CARTAGRA.exe 0x1402272a0 (item_select_main).
        int itemAt(Point point) const;
        // The box around all items, without what scrolls. Kanon.exe 0x1402380d0 (item_select_draw).
        Box bounds();
        // Moves the page to that box and makes it so large. Kanon.exe 0x1402384b0 (item_select_draw).
        void fitToItems();
        // The width alone. Kanon.exe 0x140238910 (item_select_draw).
        void fitWidth();

        // Plays a sound for the item under the cursor, but the same one not twice at once. Kanon.exe 0x140237f10 (item_select_layout).
        // CARTAGRA.exe 0x14029e2d0 names an item (below 0: the one under the cursor) and may say that the sound is made anyway,
        // even if the item has only come under a mouse that stands still (ItemSelectRules::keepsSoundItem).
        void sound(int id, int item = -1, bool mayBeQuiet = true);
        // Puts the mouse on the item under the cursor, if the page wants that; false: it hasn't moved.
        // Kanon.exe 0x14023ebe0 (item_select_draw).
        bool putMouseOnCursor(bool always);
    };

    // Which page and item, and how far it is scrolled (0x14 bytes).
    struct Where {
        int page = -1;      // +0x00
        int item = 0;       // +0x04
        int scrollX = 0;    // +0x08
        int scrollY = 0;    // +0x0c
        int options = 0;    // +0x10: how many rows the options page has: another number, and it is not where it was
        bool operator==(const Where&) const = default;
    };

    explicit ItemSelect(Services& services);
    ~ItemSelect() override;

    Services& services() const { return services_; }
    const ItemSelectRules& rules() const { return rules_; }

    // ---- making it -------------------------------------------------------------------------------------------------

    // Everything goes, the callbacks stay. Kanon.exe 0x1402266f0.
    void reset();
    // The pages go. Kanon.exe 0x14023ee50 (item_select_draw).
    void clearPages();

    Layout next;  // +0x1dc8: for the pages that are added from now on
    // Kanon.exe 0x140226980.
    Page& addPage();
    // Kanon.exe 0x140226bc0.
    void removePage(int page);
    // A page with a page of the options in it; `names` by language. Kanon.exe 0x14023ea50 (item_select_draw).
    OptionsPage& addOptionsPage(const std::array<std::u16string, kMostLanguages>& names);

    // The two buttons that turn the pages. Kanon.exe 0x14023cda0 (item_select_draw).
    void setTurnButtons(const std::vector<ItemSource>& buttons);
    // A button that shows a page of its own number; `language`: they are different ones for each.
    // Kanon.exe 0x14023cff0 (item_select_draw).
    Item& addPageButton(int language, const ItemSource& source);
    // The row of marks that shows which page it is, between two rows of hints. Kanon.exe 0x14023d130 (item_select_draw).
    // What a page draws in place of the row here: the page that is shown, how many there are, the box of all marks, where the
    // light one begins and how wide one is.
    using DrawMarks = std::function<void(int current, int count, int x, int y, int width, int height, float at, int markWidth)>;
    // `gap` and `widest`: what is free beside the row, and how wide one is at most (ItemSelectRules::marksAsAsked).
    void setMarks(GuideButtons* left, GuideButtons* right, int y, int height, DrawMarks draw, int gap = 0xc, int widest = 0x9c);

    // Lets the player choose (again). Does nothing while it runs. Kanon.exe 0x140226d80.
    void start();
    // Puts the pages in their places, once. start() does it; a page that is seen before it calls it itself. 0x140226e60.
    void enter();
    void lookAndPlace();  // its end, and that of wakeAgain()

    // One frame: true = nothing has been decided yet. Kanon.exe 0x140227650.
    bool run();
    void beforeFibers() override;     // slot 1, only in CARTAGRA.exe: 0x14028d100
    void afterOwnerFiber() override;  // slot 2, Kanon.exe 0x1402272c0: the same
    void prepareDraw() override;      // slot 3, Kanon.exe 0x1402272d0
    void unlink() override;           // slot 4, Kanon.exe 0x14023eff0

    // Kanon.exe 0x140238f70 (item_select_draw).
    void draw(int alpha);

    // Ends the choosing without a decision, with `chosen` as it stands: a page that closes. Kanon.exe 0x1400624c0.
    void stop();

    // ---- pages and cursor ------------------------------------------------------------------------------------------

    int pageCount() const { return pageCount_; }
    Page* pageAt(int page) { return page >= 0 && page < static_cast<int>(pages.size()) ? pages[static_cast<size_t>(page)].get() : nullptr; }
    Page& currentPage() { return *pages[static_cast<size_t>(page)]; }
    // The pages slide, or are about to. Kanon.exe 0x140026a60.
    bool pagesSlide() { return turnsNow(); }

    // Slides to a page; false: it is there or on its way. `sound`: with the sound of turning. `asNeighbour`: a page further
    // away comes from the side as if it stood beside this one. `toEdge`: the cursor goes on the side it comes from.
    // `frames` instead of turnFrames, 0 = at once; below 0: turnFrames (ItemSelectRules::turnHasFrames).
    // Kanon.exe 0x140234ed0 (item_select_layout).
    bool turnTo(int page, bool sound = false, bool asNeighbour = false, bool toEdge = false, int frames = -1);
    // Kanon.exe 0x140225c80, 0x140225cf0.
    bool turnToNext();
    bool turnToPrevious();
    // To the page numbered one higher (by = 1) or lower (-1), whichever side it stands on. CARTAGRA.exe 0x14028b510, 0x14028b5d0;
    // in the others this is written out where it is needed.
    bool turnByNumber(int by, bool sound);
    // Shows a page at once. Kanon.exe 0x14023c3d0 (item_select_draw).
    bool showPage(int page);

    // The item under the cursor, -1 = none. Kanon.exe 0x140235ad0 (item_select_layout).
    int cursorItem() const;
    // Kanon.exe 0x140235b10 (item_select_layout).
    bool setCursor(int item);
    // On no item. Kanon.exe 0x140235a80 (item_select_layout).
    void takeCursorAway();
    // The item under the cursor and what it stands for; an empty one if there is none.
    // Kanon.exe 0x140235b60, 0x140235c30 (item_select_layout).
    Item& item();
    Choice& choice();

    // Kanon.exe 0x14023c490, 0x14023c590 (item_select_draw).
    Where where(int page = -1);  // of the page that is shown, or in the others than Kanon.exe of another one
    bool goTo(const Where& place);
    // The same for all pages; false and nothing done if their number is another one; empties `places`. 0x14023c810, 0x14023cb30 (item_select_draw).
    void saveWhere(std::vector<Where>& places);
    bool restoreWhere(std::vector<Where>& places);

    // The task it belongs to has the keys now. Kanon.exe 0x1402278f0.
    bool inFront() const;

    // How bright the glow of a cursor is in this frame, 0 to 255; `period` in frames, NaN = the page's or the style's.
    // Kanon.exe 0x14023bef0 (item_select_draw).
    int glow(Cursor& cursor, float period = std::numeric_limits<float>::quiet_NaN());
    // Kanon.exe 0x14023a8f0 and 0x14023b7e0 (item_select_draw).
    void drawCaption(Item& item, const Caption& caption);
    // Its caption, or caption2 or a fainter one if it can't be chosen. Kanon.exe 0x1400620c0 | SelectWin.
    void drawItemText(Item& item);
    Box captionBox(const Item& item) const;

    // SlidingList
    bool holdsSlide() const override { return decided != kNothing && (running || inCallback); }
    void slidBack(const SlideScreen& screen, int level) override;

    // ---- what a page may read and set ------------------------------------------------------------------------------

    std::vector<std::unique_ptr<Page>> pages;             // +0x38, +0xc8
    std::deque<std::unique_ptr<OptionsPage>> optionsPages;  // +0xe0
    FiberTask* task = nullptr;                            // +0x108: the one that has added pages or started it
    int pageWidth = 0;                                    // +0x180: from page to page; 0 = the screen's
    int8_t decided = kNothing;                            // +0x184
    bool running = false;                                 // +0x185: between start() and the decision
    bool inCallback = false;                              // +0x186: Item::onDecided is at work
    bool restarts = false;                                // +0x187: start() counts even while it runs
    bool entered = false;                                 // +0x188: enter() has been here
    int turnFrames = -1;                                  // +0x18c: how long a page slides; at least 16
    int waitAfter = 30;                                   // +0x190: frames from the decision to its effect
    int waitAfterTouch = 30;                              // +0x194: the same after a tap or a click
    bool cursorTurnsPages = false;                        // +0x198: over the edge of a page to the next one
    uint32_t flags = 0;                                   // +0x19c: see item_select_main.cpp
    // CARTAGRA.exe +0x24d8: 2 = turning to the page beside (turnByNumber(), turnToNext(), turnToPrevious()) doesn't slide:
    // the page fades out in turnFrames and the next one in in turnInFrames, half of which the list waits for.
    int turnStyle = 0;
    int turnInFrames = -1;                                // CARTAGRA.exe +0x190
    // CARTAGRA.exe +0x1a4, the word behind `flags` (0x14028b4f0 and 0x14028baa0 go through both): the title sets it to 1
    // while its StartEffect lets it appear, and to 0 after that.
    uint32_t flags2 = 0;
    // One page fades out and the other in (turnStyle 2; CARTAGRA.exe +0x24d4 to +0x24f9). Counts as sliding, 0x1400314f0.
    struct FadingTurn {
        bool on = false;           // +0x24d4 == 2
        int to = 0;                // +0x24dc
        int half = 0;              // +0x24e0: 0 out, 1 in
        int outFrames = 0, inFrames = 0;  // +0x24e4, +0x24e8
        double since = 0.0;        // +0x24f0: FrameClock::counter()
        bool toEdge = false;       // +0x24f9 (+0x24f8 is always 0)
    } fadingTurn;
    bool startFadingTurn(int to, bool toEdge);
    bool fadesBetweenPages() const;
    // CARTAGRA.exe 0x140293990 called alone (in 0x14002cad0, for every list of the page): what enter() does behind goTo():
    // the cursor's item is flipped or put on 0, Page::soundItem and soundId = -1, every item, button and page looks at itself
    // (touched = false, onFrame), and every page is placed (0x14029cf60(page, 0)) with its time +0x9d0 = the clock's counter.
    void wakeAgain();
    bool begins = false;                                  // +0x1a0: the first frame after start()
    double lastRun = -1.0;                                // +0x1a8
    double lastInput = 0.0;                               // +0x1b0: FrameClock::now()
    int x = 0, y = 0;                                     // +0x1b8: moves all pages
    bool drawnOptions = false;                            // +0x1c0
    std::function<void(Item&, Cursor&)> drawItem;         // +0x1c8
    std::function<void(ItemSelect&)> onFrame;             // +0x208
    std::function<void(Page& from, Page& to)> onTurn;     // +0x248: a page begins to slide
    std::function<void(Page& from, Page& to)> onTurned;   // +0x288: it has arrived
    std::function<void(Item&, int sound)> playSound;      // +0x2c8: instead of the system sound
    std::function<void(ItemSelect&)> beforeDraw, afterDraw;  // +0x308, +0x348
    int page = 0;                                         // +0x38c
    int pressedMark = kUnset;                             // +0x390: the page whose mark is held
    int target = kUnset;                                  // +0x394: the page that is sliding in
    int turnSide = 0;                                     // +0x398: 1, -1: it comes from this side, wherever it stands
    Box touchArea;                                        // +0x39c: where swipes turn pages
    bool wraps = false;                                   // +0x3ac: from the last page to the first
    float stickSpeedX = 0.0f, stickStepX = 0.0f;          // +0x3b0: of the scrolling with a stick, for a screen of this height
    float stickSpeedY = 0.0f, stickStepY = 0.0f;          // +0x3b8
    int glowLead = 15;                                    // +0x3c0: the glow begins so many frames further on
    int glowLength = 30;                                  // +0x3c4
    Choice chosen;                                        // +0x3c8: what has been decided
    bool wasAway = false;                                 // +0x678: something else had the keys
    float runX = 0.0f, runY = 0.0f;                       // +0x67c: scrolling that goes on by itself
    std::unique_ptr<ImageList> pictures;                  // +0x688: of the buttons beside the pages
    std::array<Item, 2> turnButtons;                      // +0x8e0: back, on
    std::array<std::deque<Item>, kMostLanguages> pageButtons;          // +0x1bf0: by language; without own ones: Japanese
    Cursor buttonCursor;                                  // +0x1c68
    int pressedPageButton = -1;                           // +0x1ca0
    AskedFader<float> mouseBeforeX, mouseBeforeY;         // +0x1ca8, +0x1d38: where the mouse goes back to at the end
    Caption caption;                                      // +0x1ea8
    int lastSound = 0;                                    // +0x1fc8
    Box cut;                                              // +0x1ff8: everything is cut to it; w or h 0: not
    SlideScreen* slide = nullptr;                         // +0x2008: the one that was there at start(), and its level
    int slideLevel = 0;                                   // +0x2010
    int hoverOnly = 0;                                    // +0x2014: with a mouse the cursor is only where the mouse is
    Where last;                                           // +0x2018: where it was when it was closed
    bool fromRight = false;                               // +0x202c: the first page is the rightmost
    int pagesBelow = 0;                                   // +0x2030: 0 = the pages stand side by side, 1 = one below the other
    bool strictUpDown = false, strictLeftRight = false;   // +0x2034, +0x2035: the cursor stays in its column, in its row
    bool mouseMoved = false;                              // +0x2036: putMouseOnCursor() has been at work
    // AIR.exe +0x2147, CARTAGRA.exe +0x231f: a mouse that rests counts as one that has just come. Only a dialog sets it, once its
    // shade is there (CARTAGRA.exe 0x140214b55, AIR.exe 0x1401b808b); its list has hoverOnly, which does the same. Drawing clears
    // it (CARTAGRA.exe 0x14029fc7e, AIR.exe 0x14023c74a). Kanon.exe sets it too (0x1401b418f) and never reads it.
    bool mouseCounts = false;
    int dragging = 0;                                     // +0x2038: a scroll bar: 1 its groove, 2 its thumb was hit
    int edgeX = 0, edgeY = 0;                             // +0x203c, +0x2040
    int runsThisFrame = 0;                                // +0x2044
    bool reserved2048 = false;                            // +0x2048
    AskedFader<int> slideX;                               // +0x2050: how far the pages are slid to the left
    AskedFader<int> slideNeighbour;                       // +0x20e0: the same of a turn asNeighbour
    AskedFader<int> slideY;                               // +0x2170
    int drawnAlpha = 0;                                   // +0x2200

    // The marks (+0x2208 to +0x2398).
    struct Marks {
        int8_t changed = 0;                  // +0x2208
        GuideButtons* left = nullptr;        // +0x2210: they stand between these two
        GuideButtons* right = nullptr;       // +0x2218
        int gap = 0;                         // +0x2220
        int from = 0, to = 0;                // +0x2224
        int at = 0;                          // +0x222c: of the mark
        int y = 0;                           // +0x2230
        int width = 0;                       // +0x2234: of all
        int height = 0;                      // +0x2238
        int widest = 0;                      // +0x223c: of one
        bool held = false;                   // +0x2240
        int over = -1;                       // +0x2244
        int pressed = -1;                    // +0x2248
        bool leftOne = false;                // +0x224c
        int8_t sounded = 0;                  // CARTAGRA.exe +0x2545: 1 the cursor's page has changed, 2 only the sound was made
        int64_t reserved2250 = 0;            // +0x2250
        TouchAreas touch;                    // +0x2258
        std::array<int64_t, 4> reserved2320{};  // +0x2320
        int shownCount = 0;                  // +0x2340
        // +0x2344: the colours, set by the page: the groove's top and bottom, the numbers, the current number, the light
        // mark's top and bottom.
        std::array<int, 6> shown{};
        DrawMarks draw;                      // +0x2360
    } marks;

private:
    // ---- item_select.cpp (Kanon.exe 0x140225710 to 0x1402279d0, 0x14023eff0 to 0x140247e40) -----------------------------
    void link();
    void forgetTouched();                                      // of the buttons beside the pages: loops of 0x1402272d0, 0x140227650
    std::deque<Item>& buttonsNow();                            // the language's page buttons, or the Japanese ones

    // ---- item_select_main.cpp (0x1402279d0 to 0x140230c50) ----------------------------------------------------------------
public:
    // `flags`: what the list leaves out.
    enum Flag : uint32_t {
        kTapsOnlySelect = 0x1,   // a tap moves the cursor and plays the sound of moving; nothing is ever decided
        kNoTurning = 0x2,        // pages are not turned with keys, swipes and the turn buttons
        kNoMoveKeys = 0x4,       // direction keys and stick do nothing
        kNoPointer = 0x8,        // mouse and finger don't choose items
        kNoPointerScroll = 0x10, // mouse, finger and wheel don't scroll
        kNoPageButtons = 0x20,
        kStickNotUpDown = 0x40,  // the stick doesn't count as the up and down keys
        kNoKeys = 0x80,          // no direction keys and no decision with a key
        kKeepMouse = 0x200,      // the mouse is not put on the item under the cursor every frame
        kNoPageKeys = 0x400,     // Page Up and Page Down don't turn pages
    };
    // The cursor's step from `item` to the next one it can be on, in the order of the arrangement; it scrolls along. False:
    // it stays. At the end of a row the page may turn instead (cursorTurnsPages): true, and `item` is the old one.
    // Kanon.exe 0x14022f1e0 (left), 0x140230030 (up), 0x14022f8e0 (right), 0x1402305e0 (down).
    struct StepGrid {
        int arrangement, columns, rows, wrap, skipsGaps;
    };
    bool step(Page& on, int& item, const StepGrid& how, Direction direction);
    // Plays a menu voice (Kanon.exe 0x1402f2dd0): Item::sound at the decision, Item::soundAfter behind the wait.
    std::function<void(int event)> playVoice;

private:
    void body();  // 0x1402279d0: runs in fiber_

    // What body() keeps from one frame to the next, and what the parts of one frame tell each other.
    struct Running {
        bool startedByMouse = false;  // until the first frame that got so far: the mouse was in use when the list started
        bool overItem = false;        // the mouse is on an item that can be chosen
        bool inFront = false;         // the last frame had the keys ...
        bool wasInFront = false;      // ... and the one before
        float grabbedY = 0.0f, scrollAtGrabY = 0.0f;  // a scroll bar's thumb in the hand
        float grabbedX = 0.0f, scrollAtGrabX = 0.0f;
        float dragFromY = 0.0f, dragFromX = 0.0f;     // the scroll where the finger took hold of the page
        // One frame.
        int before = 0;  // the cursor's item at its beginning
        int old = 0;     // the same after what comes before the input
        int hit = -1;    // the item under the pointer
    };
    struct Axis;  // one direction of scrolling
    // CARTAGRA.exe's items that are carried.
    static bool carries(const Page& on);
    bool pointerInInner(const Page& on, int item) const;
    void frame(Running& run);
    void noteInput() { lastInput = services_.clock->now(); }
    // CARTAGRA.exe 0x14028b4f0: every test of the flags in the body goes through both words. The others have one.
    uint32_t allFlags() const { return flags | flags2; }
    void stopRunning() { runX = runY = 0.0f; }
    void light(Cursor& cursor) const { cursor.since = services_.clock->counter() - static_cast<double>(-glowLead); }
    void nothingTouched();      // forgetTouched(), and the pages' cursors come anew
    void rest(Running& run);
    void callEveryFrame();
    void pressPageButtons();
    void touchTurnButtons();
    void leaveHiddenItem(Page& on) const;
    bool followSlideScreens();
    bool hover(Running& run, Page& on);
    void hoverPutOn(Running& run, Page& on, int item, bool withSound, bool onlyIfMoved);
    static void goRound(const Services& services, AskedFader<float>& scroll, float reach, int size);
    bool scrollWithPointer(Running& run, Page& on, const Axis& axis);
    bool dragBar(Running& run, Page& on, const Axis& axis);
    void dragPage(Running& run, Page& on, const Axis& axis);
    void runOn(Page& on, const Axis& axis);
    void press(Running& run, Page& on);
    void letPageGoForItem(Page& on);            // CARTAGRA.exe 0x140290b1a
    void pressByStart(Running& run, Page& on);  // CARTAGRA.exe 0x140290cd3
    void carryItems(Running& run, Page& on);    // CARTAGRA.exe 0x140291150
    bool scrollWithWheel(Running& run, Page& on);
    bool scrollWithWheelKept(Page& on);         // CARTAGRA.exe 0x1402913d9
    bool scrollStep(Page& on, bool down, float goal) const;
    bool scrollWithStick(Page& on, const Axis& axis);
    bool moveWithKeys(Running& run, Page& on);
    bool moveAcross(Running& run, Page& on, bool right);
    bool moveAlong(Running& run, Page& on, bool down);
    int startAtMouse(Running& run, Page& on, bool setsHit) const;  // CARTAGRA.exe 0x140291c75
    void movedByKey(Running& run, Page& on, int direction, bool always);
    bool turnWithInput(Page& on);
    bool turnedBy(int by);
    bool decide(Running& run, Page& on);
    bool waitAfterDecision(Running& run, Page& on);
    uint64_t decideKeys(const Page& on, bool forOnlyItem) const;  // CARTAGRA.exe 0x140292e95

    // ---- item_select_layout.cpp (0x140230c50 to 0x1402380d0) --------------------------------------------------------------
    // Gives an item its pictures, its place and everything else of `source`. Kanon.exe 0x140235d00.
    void fillItem(Item& item, ImageList& images, const ItemSource& source, int imageX, int imageY);
    // The cursor of the page that comes takes the place it has on the one that goes, if both have the same grid; `toEdge`: on
    // the side it comes in from. side: 1 from the right, -1 from the left. Kanon.exe 0x1402352a0.
    void carryCursor(const Page& from, Page& to, bool toEdge, int side);
    // One frame of a page's slide: false = none is sliding (any more). Kanon.exe 0x140235720.
    bool turning();

    // ---- item_select_draw.cpp (0x1402380d0 to 0x14023eff0) ----------------------------------------------------------------
public:
    // What lies behind the rows of an options page (the rows are OptionsPage::draw()). One for a whole game: the
    // options' INIT (Kanon.exe 0x140303b90) puts its numbers in. The list only points to it.
    struct OptionsLook {
        Image* picture = nullptr;                          // 0x140bf4940: if it has a picture, it is all there is
        const TextureRef* frame = nullptr;                 // 0x140bf2b60: else a frame of nine cells ...
        std::array<ItemCut, 9> frameCells{};               // 0x140bf6720: ... if the first one has a width
        int frameEdge = 0;                                 // 0x140583adc; LUNARiA.exe 0x1402346b0: OptionsLayout::marginY
        int frameAlpha = 0xff;                             // LUNARiA.exe 0x1404e8ce4
        uint32_t ring = 0;                                 // 0x140bf6768: else a box with round corners, with a ring or not
        int radius = 8;                                    // 0x1404e7cf0
        std::array<uint32_t, 4> colours{0x80808080, 0x80808080, 0x80808080, 0x80808080};  // 0x140507f20: of its corners
        int wider = 0;                                     // 0x140bfb470: the box, for the scroll bar
    };
    const OptionsLook* optionsLook = nullptr;
    // For addOptionsPage(): a page needs more of the game than the list knows.
    std::function<std::unique_ptr<OptionsPage>()> makeOptionsPage;

private:
    void sayFor(int event) const;
    bool turnsNow();                              // a page is sliding in, or back; 0x140026a60
    bool slides() const;                          // a slide screen of the task is moving
    bool onScreen(const Page& one) const;
    void drawPage(Page& one, int alpha);          // 0x140239380
    void drawOptions(Page& one, int x);
    void drawBehindOptions(OptionsPage& options, int x);
    void drawBars(Page& one);
    void drawCarried(Item& item, const std::function<void(Item&)>& drawIt);  // in CARTAGRA.exe 0x14029fd30
    void drawOneItem(Item& item, Cursor& cursor);  // 0x14023a340
    // Where drawCaption() has the text: laid out in the `box`, or a plain string in a font, `width` wide a letter.
    struct PlacedCaption {
        bool laidOut = false;
        int x = 0, y = 0, alpha = 0, spaceWidth = 0;
        int language = -1;  // StringLook::language
        float width = 0.0f, height = 0.0f;
        uint32_t colour = 0, back = 0;
        const TextFont* font = nullptr;
        const std::u16string* text = nullptr;
    };
    const TextFont* ownFont(const Caption& caption, int language) const;  // `drawFont`, or none
    PlacedCaption placeCaption(Item& item, const Caption& caption, Text& box) const;  // the arithmetic of 0x14023a8f0
    void placeButton(Item& item);                 // the beginning of the next two
    void drawTurnButton(Item& item);              // 0x14023c080
    void drawPageButton(Item& item);              // 0x14023c230
    void drawMarks();                             // 0x14023d240
    // One frame of a finger or the mouse on the marks, and of the digit keys, which show a page too; `letGo`: the list has
    // lost the keys. True: the frame is used up. Kanon.exe 0x14023db10.
    bool pressMarks(bool letGo);
    float seenPart(const Page& one) const;        // of the item under its cursor, sideways
    void arrive(Page& from, int to);              // on another page at once
    void restore(Page& one, const Where& place);
    bool optionHintsDrawn_ = false;  // Kanon.exe 0x140583aaa: only the first options page draws them

    Services& services_;
    ItemSelectRules rules_;
    Fiber fiber_;              // +0x110
    int pageCount_ = 0;        // +0x388
    Timer soundTimer_;    // +0x1fd0: since lastSound

public:
    // For item_select_*.cpp only.
    Timer& soundTimer() { return soundTimer_; }
};

}  // namespace nyan::luca
