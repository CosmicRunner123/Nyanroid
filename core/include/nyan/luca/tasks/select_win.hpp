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
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Context;

// Splits the text of a choice into its items (Kanon.exe 0x140216f80; the save's description and the message log call it).
// TODO: not ported, see tasks-choices.md.

class SelectWin : public Task {
public:
    explicit SelectWin(Engine& engine);  // TODO: the constructor (CARTAGRA.exe 0x140276f90; Kanon.exe's was not looked for)

    // How an item's text is written: colour, kind of edge, the edge's colour (ItemSelect::Caption +0xd8 to +0xe0).
    struct Ink {
        uint32_t colour = 0xffffffff;
        int style = 0;
        uint32_t backColour = 0xff000000;
    };

    // ---- for the script's SELECT (script.md)
    // Makes the items from the command's text, one per piece between "$d", and opens. `number`: the place of the choice's
    // flags, below 0 = none; `firstText`: the text number of the first item. Kanon.exe 0x140215b20, CARTAGRA.exe 0x14027c390.
    bool setup(int32_t variable, int32_t number, int32_t firstText, const std::array<std::u16string, 3>& texts);
    // Puts the cursor on the item that gives this answer, if there is one. Kanon.exe 0x14017e990.
    void select(int32_t answer);

    // ---- slots
    void prepareDraw() override;        // 3: Kanon.exe 0x140215670, CARTAGRA.exe 0x14027abd0
    void main() override;               // 12: Kanon.exe 0x1402122f0, CARTAGRA.exe 0x140277660
    void onStart() override;            // 14: Kanon.exe 0x1402120a0, CARTAGRA.exe 0x1402773e0
    void draw(DrawStep step) override;  // 18: Kanon.exe 0x1402157b0, CARTAGRA.exe 0x14027ad10
    void onEnd() override;              // 25: Kanon.exe 0x140215930, CARTAGRA.exe 0x14027ae90
    void resetFields() override;        // 26: Kanon.exe 0x1402159d0, CARTAGRA.exe 0x14027af30
    // The class's own slots. 83: starts it and lets it fade in (Kanon.exe 0x140215a00; no partner in CARTAGRA.exe); 85: the
    // items go (Kanon.exe 0x140215b00, CARTAGRA.exe 0x14027af40).
    virtual bool open();
    virtual bool clearItems();

    // ---- wanted by others
    // True: no choice is being made: it is not started (with its parents), it is closing, or holdsJumpEnd. Kanon.exe
    // 0x1401cd100 | MessageWin.
    bool notChoosing();
    // +0x6e0f (0x1414ee27f): the end of a jump waits for it (script.md, the frame function's step 5) | Script.
    bool holdsJumpEnd = false;

    // ---- fields the constructor and the game's own code fill
    std::array<int, 3> textSize{}, textSpacing{}, textLineSpacing{}, textSpaceWidth{};  // +0x6d60, 78, 90, a8: by language
    Ink ink;           // +0x6dc0
    Ink readInk;       // +0x6dcc: of an item chosen before, see prepareDraw()
    Ink lockedInk;     // +0x6dd8: of an item that can't be chosen
    int32_t operand = 0;  // +0x6de4: SELECT's last operand but one; nothing reads it
    std::function<void(int alpha)> drawUnder, drawOver;  // +0x71a8, +0x71e8: around the items
    std::function<void()> whenStarted;                   // +0x7228: at the end of onStart()
    std::function<void()> whenAnswered, whenKept;        // pointers +0x7268, +0x72a8: before the undo state, after the history

private:
    void noteSelected();                         // Kanon.exe 0x140218470
    void inkFor(ItemSelect::Item& item);         // Kanon.exe 0x1402185d0: an item's onPrepareDraw
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // Kanon.exe 0x1403690d0: an item's draw. TODO
    void placePage(ItemSelect::Page& page);      // written out in prepareDraw() and main()
    void restartGlow();                          // Kanon.exe 0x140062530
    void begin();                                // main() up to its loop
    void decide();                               // main() from 0x140214e3a: the item under the cursor is the answer
    void leave();                                // main() from 0x14021518a: it fades out and the script goes on
    void playSound(int id);                      // Kanon.exe 0x140154f20 on the system's sounds
    bool restoring();                            // Kanon.exe 0x1414dffcd or 0x1414db449

    Engine& engine_;
    ItemSelect list_;            // +0xdf8
    int32_t width_ = 0;          // +0x3198: of all items together
    int32_t height_ = 0;         // +0x319c
    int32_t asked_ = 0;          // +0x6de8
    int32_t selected_ = -1;      // +0x6dec: the number of the item the cursor is on
    int32_t number_ = 0;         // +0x6dfc
    int32_t firstText_ = 0;      // +0x6e00
    int32_t variable_ = 0;       // +0x6e04
    int32_t mode_ = 0;           // +0x6e08: 1 while the player chooses (main() sets it); 2: see prepareDraw()
    bool bySelect_ = false;      // +0x6e0c: setup() has filled it
    bool flag6e0d_ = false;      // +0x6e0d
    bool drawn_ = false;         // +0x6e0e: MAIN has begun
    std::array<std::u16string, 3> texts_;  // +0x6e10: the command's
    AskedFader<int> alpha_;      // +0x6e88
};

}  // namespace nyan::luca
