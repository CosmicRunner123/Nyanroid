#pragma once

// The choices of the story (class task::cSelectWin, Kanon.exe object 0x1414e7470, vtable 0x140490478; CARTAGRA.exe object
// 0x141664c20, vtable 0x140500458; LUNARiA.exe vtable 0x14048d500, AIR.exe 0x140488820). The script's SELECT fills it and
// starts it; it lets the player choose, writes the answer into the script's variable and sends the script on. From it the
// player can also jump to the next or the last choice, go one message back and save quickly.
//
// Offsets are Kanon.exe's. private/docs/luca-trace/tasks-choices.md, script.md ("SELECT (40)").

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/engine_var.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/dialog.hpp"

namespace nyan::luca {

class Context;

// What the games set for themselves (slot 11).
struct SelectWinRules {
    int barPicture = 0;    // the number of the bars' picture
    uint64_t barName = 0;  // or where the exe holds its name; 0 = none
    std::array<int, kMostLanguages> textSize{32, 28, 32};  // by language
    // What stands behind an item's text. Each game has its own function for it, bound to the items in setup().
    enum class Look {
        Bars,    // two ends of one picture, as wide as the longest text needs. Kanon.exe 0x1403690d0, AIR.exe 0x140363970
        Frames,  // drawn boxes with round corners, no picture. LUNARiA.exe 0x140369a70
        Strip,   // one picture in its own width. CARTAGRA.exe 0x1403cfb30
        Plate,   // one picture as wide as the screen with two rows, the second is the glow. Data: SummerPocketsRB.exe's picture
    };
    Look look = Look::Bars;
    int frameRadius = 44;   // Look::Frames: of the corners
    bool slidesIn = true;   // the items come from the top (0x140368ae0, AIR.exe 0x140363620); else they are just there
    int itemWidth = 0x500, itemHeight = 0x4a;  // an item's own size. Kanon.exe 0x140216980, AIR.exe 0x14021bb8c
    int itemStep = 100;     // from one item to the next, before the page is laid out
    int bottomPlace = 0x28b;  // Options::choicePlace 1: the items end here
    EngineVar systemMenuVariable;  // while this variable is set the system menu's keys do nothing here; 0 = there is none
    bool autoLooksOn = false;    // the auto mode takes the next item that can be chosen if the one under the cursor can't
    // The key for rewinding at a set speed counts the window's clocks for that already here. CARTAGRA.exe 0x14027913f.
    bool countsFastRewind = false;
    // What Options::readTexts says when what was chosen before has no colour of its own. Kanon.exe 0x1402185d0, AIR.exe
    // 0x14021d4b3: 0; LUNARiA.exe 0x140214873: 1.
    int readTextsOff = 0;
    // Skip mode while the choices wait. In all but LUNARiA.exe its key asks for it.
    enum class SkipMode {
        AnyKeyEnds,    // and any key but those for the cursor ends it, or a press beside the items. Kanon.exe 0x140212ebe, AIR.exe 0x140217d62
        ReadAnswer,    // only if the text behind the answer under the cursor is read; a finger beside the items ends it, at the
                       // end of the frame. CARTAGRA.exe 0x140278156, 0x14027a0bb
        NotHere,       // nothing of it: LUNARiA.exe 0x14020f62f, HarmoniaFHD.exe 0x14020aff0, planetarian_SnowGlobe.exe 0x14021f180
        OnlyEnds,      // the end of CARTAGRA.exe's frame alone, and there a finger ends only skipping at a set speed: KOUSAI_TOSHI.exe
                       // 0x140251b98
    };
    SkipMode skipMode = SkipMode::AnyKeyEnds;
    bool questionEndsSkipMode = true;  // the question before a jump; CARTAGRA.exe 0x140277660: only the answer "yes"
    bool goOnNeedsUsable = false;      // "go on" does nothing on an item that can't be chosen. CARTAGRA.exe 0x140277660 (+0xef4)
    // The auto mode's choice also begins skipping at a set speed if the key for that is pressed. CARTAGRA.exe 0x140278d85.
    bool autoBeginsFastestSkip = false;
    // Skipping at a set speed goes on when the choices begin. CARTAGRA.exe 0x1402773e0; LUNARiA.exe 0x14020e950 and AIR.exe
    // 0x140217040 end it.
    bool startKeepsFastestSkip = false;
    uint32_t readBackColour = 0xff000000;  // the edge's colour of what was chosen before
    // The mouse goes along with what the keys choose already with Options::snapPointer 1. LUNARiA.exe 0x14020ebb0, CARTAGRA.exe
    // 0x140277660; in Kanon.exe 0x1402122f0 and AIR.exe 0x1402172b0 only with 2.
    int mouseFollows = 0;
    // It is put below the text, and not to the right of it. CARTAGRA.exe 0x140277660.
    bool mouseBelowText = false;
    // For that the items are laid out before the first frame, and it is put there while and as soon as they have come in. Not in
    // LUNARiA.exe 0x14020ebb0, 0x140211970.
    bool placedForMouse = true;
};
SelectWinRules selectWinRulesFor(LucaGame game);

// The letters of a choice's text as the bar's width counts them (in Kanon.exe 0x1403690d0): as if it were UTF-8.
int choiceLetters(std::u16string_view text, bool utf16);

// Splits the text of a SELECT into what its items say, without conditions, readings and "$S"; returns how many there are.
// `leaveOut`: an item whose first condition is 0 doesn't count. The exe's object is not used, and `evaluate` is the context's.
// Kanon.exe 0x140216f80, LUNARiA.exe 0x1402131d0, AIR.exe 0x14021be70, CARTAGRA.exe 0x14027c390 | MessageLog.
int splitChoice(std::array<std::u16string, 16>& items, std::u16string_view text,
                const std::function<int32_t(std::u16string_view)>& evaluate, bool leaveOut);

class SelectWin : public Task {
public:
    explicit SelectWin(Engine& engine);  // Kanon.exe 0x140211c80, CARTAGRA.exe 0x140276f90

    // How an item's text is written: colour, kind of edge, the edge's colour (ItemSelect::Caption +0xd8 to +0xe0).
    struct Ink {
        uint32_t colour = 0xffffffff;
        int style = 0;
        uint32_t backColour = 0xff000000;
    };

    // ---- for the script's SELECT (script.md)
    // Makes the items from the command's text, one per piece between "$d", and opens. `number`: the place of the choice's
    // flags, below 0 = none; `firstText`: the text number of the first item. Kanon.exe 0x140215b20, CARTAGRA.exe 0x14027b070.
    virtual bool setup(int32_t variable, int32_t number, int32_t firstText, const std::array<std::u16string, kMostLanguages>& texts);
    // Puts the cursor on the item that gives this answer, if there is one. Kanon.exe 0x14017e990.
    virtual void select(int32_t answer);
    // The player has so many frames to choose. Only LITBUS_WIN32.exe, see EarlySelectWin.
    virtual void limitTime(int /*frames*/) {}

    // ---- slots
    void prepareDraw() override;        // 3: Kanon.exe 0x140215670, CARTAGRA.exe 0x14027abd0
    void init() override;               // 11: Kanon.exe 0x140212090 (0x140368c40), CARTAGRA.exe 0x1402773d0 (0x1403cf7e0)
    void main() override;               // 12: Kanon.exe 0x1402122f0, CARTAGRA.exe 0x140277660
    void onStart() override;            // 14: Kanon.exe 0x1402120a0, CARTAGRA.exe 0x1402773e0
    void draw(DrawStep step) override;  // 18: Kanon.exe 0x1402157b0, CARTAGRA.exe 0x14027ad10
    void onEnd() override;              // 25: Kanon.exe 0x140215930, CARTAGRA.exe 0x14027ae90
    void resetFields() override;        // 26: Kanon.exe 0x1402159d0, CARTAGRA.exe 0x14027af30
    // 55 and 67 are one function: Kanon.exe 0x14020ff60, CARTAGRA.exe 0x140274fd0, LUNARiA.exe 0x14020c880, AIR.exe 0x140215550
    void onJump() override;
    void onBackToTitle() override { onJump(); }
    // The class's own slots. 83: starts it and lets it fade in (Kanon.exe 0x140215a00; no partner in CARTAGRA.exe); 85: the
    // items go (Kanon.exe 0x140215b00, CARTAGRA.exe 0x14027af40).
    virtual bool open();
    virtual bool clearItems();

    // ---- wanted by others
    // True: no choice is being made: it is not started (with its parents), it is closing, or holdsJumpEnd. Kanon.exe
    // 0x1401cd100 | MessageWin.
    virtual bool notChoosing();
    // +0x6e0f (0x1414ee27f): the end of a jump waits for it (script.md, the frame function's step 5) | Script.
    bool holdsJumpEnd = false;

    // ---- fields init() and the game's own code fill
    std::array<int, kMostLanguages> textSize{}, textSpacing{}, textLineSpacing{}, textSpaceWidth{};  // +0x6d60, 78, 90, a8: by language
    Ink ink;           // +0x6dc0
    Ink readInk;       // +0x6dcc: of an item chosen before, see prepareDraw()
    Ink lockedInk;     // +0x6dd8: of an item that can't be chosen
    int32_t operand = 0;  // +0x6de4: SELECT's last operand but one; nothing reads it
    // The impl pointers are at +0x71a8, +0x71e8, +0x7228, +0x7268, +0x72a8. No code of Kanon.exe that was found sets them.
    std::function<void(int alpha)> drawUnder, drawOver;  // around the items
    std::function<void()> whenStarted;                   // at the end of onStart()
    std::function<void()> whenAnswered, whenKept;        // before the undo state, after the history

    // wanted by others (MessageWin::drawWindow, 0x1414ee27c): the open choice is the script's SELECT.
    bool bySelect() const { return bySelect_; }
    // For the tools: how many items there are to choose from.
    virtual int itemCount() { return list_.pageCount() == 0 ? 0 : static_cast<int>(list_.currentPage().items.size()); }
    virtual int cursorPlace() { return list_.item().index; }
    // wanted by others (MessageButtons, CARTAGRA.exe 0x1400b4fc0): the item under the cursor, an empty one if there is none.
    ItemSelect::Item& itemUnderCursor() { return list_.item(); }

protected:
    bool swipesBack(bool sideways);
    void goBackBySwipe();
    void switchOff();
    void quickSave();
    static void waitWhileOpen(const FiberTask& other);
    void lookAhead();
    void playSound(int id);                      // Kanon.exe 0x140154f20 on the system's sounds
    bool restoring();                            // Kanon.exe 0x1414dffcd or 0x1414db449

    Engine& engine_;
    int32_t asked_ = 0;          // +0x6de8
    int32_t menusOff_ = 0;       // +0x6df0: not 0: no system menu and no log; setup() makes it 0, nothing found sets it
    int32_t number_ = 0;         // +0x6dfc
    int32_t firstText_ = 0;      // +0x6e00
    int32_t variable_ = 0;       // +0x6e04
    bool bySelect_ = false;      // +0x6e0c: setup() has filled it
    bool drawn_ = false;         // +0x6e0e: MAIN has begun
    AskedFader<int> alpha_;      // +0x6e88

private:
    void noteSelected();                         // Kanon.exe 0x140218470
    void inkFor(ItemSelect::Item& item);         // Kanon.exe 0x1402185d0: an item's onPrepareDraw
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // Kanon.exe 0x1403690d0: an item's draw
    void drawBars(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int alpha);
    void drawFrames(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int alpha);
    void drawPlate(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int alpha);
    void drawStrip(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int alpha);
    // While the items move, the lower ones are not drawn where the uppermost one's bar lies. False: nothing to leave out.
    bool leaveOutTop(ItemSelect::Item& item, float barWidth);
    int barWidth();                              // in Kanon.exe 0x1403690d0
    void itemComes(ItemSelect::Item& item, int x, int y, int frames, int delay);  // Kanon.exe 0x140368ae0
    void itemGoes(ItemSelect::Item& item);       // Kanon.exe 0x140368fb0
    void itemsGo();
    void placePage(ItemSelect::Page& page);      // written out in prepareDraw() and main()
    void restartGlow();                          // Kanon.exe 0x140062530
    void begin();                                // main() up to its loop
    // The loop, 0x140212b06 to 0x140214e3a, in pieces.
    enum class Turn { GoesOn, Takes, Leaves };   // undecided(): nothing; decide() comes; one message back
    Turn undecided();
    bool menus();
    bool jumps();  // true: one was asked for, or refused by the item under the cursor
    bool answerRead();
    void endSkipMode();
    void jumpForward();
    void askToJump(FixedText text, bool fromLeft);
    void takeItem();
    bool wantsToHide();
    bool pointerOnItem();
    bool pointIn(int px, int py, float left, float top, float w, float h);
    void askHistoryAhead();
    void writeAnswer(bool jumping);
    void decide();                               // main() from 0x140214e3a: the auto mode takes the item under the cursor
    void leave();                                // main() from 0x14021518a: it fades out and the script goes on

    SelectWinRules rules_;
    ItemSelect list_;            // +0xdf8
    Image bar_;                  // +0x31a0: the bars of the items, in three rows
    int32_t width_ = 0;          // +0x3198: of all items together
    int32_t height_ = 0;         // +0x319c
    int firstCursor_ = 0;  // where the cursor was when MAIN began
    int32_t selected_ = -1;      // +0x6dec: the number of the item the cursor is on
    int32_t mode_ = 0;           // +0x6e08: 1 while the player chooses (main() sets it); 2: see prepareDraw()
    bool flag6e0d_ = false;      // +0x6e0d
    std::array<std::u16string, kMostLanguages> texts_;  // +0x6e10: the command's
    ImageList pictures_;         // +0x6f18: nothing found puts a picture in
};

}  // namespace nyan::luca
