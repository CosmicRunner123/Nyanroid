#pragma once

// What a game's own choice screens share (class task::cCustomSelectBase, Kanon.exe vtable 0x14048fe50; CARTAGRA.exe 0x1404ffe00,
// LUNARiA.exe 0x14048cec8, AIR.exe 0x1404881e8): the script's TASK command starts such a screen like a SELECT, with the texts of
// the choice as operands. The base reads them, keeps count of the choice, waits with the menus, jumps and ways back at hand, and
// sends the script on; the screen itself comes from the derived class.
//
// In the four exes that can be read the only class derived from it is the developers' cDebugSelect, which no player's start makes
// (registry.cpp), and it is not ported. SummerPocketsRB.exe and LOOPERS.exe can't be read: whether their map screens derive
// from it is not known.
//
// Offsets are Kanon.exe's. private/docs/luca-trace/tasks-bgm-custom.md.

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Context;
class Engine;
enum class FixedText;
enum class LucaGame;

// One item of a choice's text, "[show,lock]text$d..." (see splitTaskChoice()).
struct TaskChoiceItem {
    std::array<std::u16string, kMostLanguages> text;  // by language
    int number = 0;                      // +0x78: its place among all, those that are not shown counted, too
    bool usable = true;                  // +0x7c: it can be chosen
};
// Splits the three texts of a choice. An item whose first condition is 0 is left out, one whose second isn't 0 is locked; only the
// first language's conditions count. In MAIN, Kanon.exe 0x14020c6a0 to 0x14020d5a0.
std::vector<TaskChoiceItem> splitTaskChoice(const std::array<std::u16string, kMostLanguages>& texts,
                                            const std::function<int32_t(std::u16string_view)>& evaluate);
// Item `number` of one language's text; empty if there is none. In slot 81, Kanon.exe 0x14020ffb0.
std::u16string taskChoiceText(std::u16string_view text, int number, bool firstLanguage,
                              const std::function<int32_t(std::u16string_view)>& evaluate);

// Where the waiting loops differ: Kanon.exe 0x14020dcc0, CARTAGRA.exe 0x140272c20 (its own where no other is named), LUNARiA.exe
// 0x14020a650, AIR.exe 0x1402132e0.
struct CustomSelectRules {
    bool screensWithoutList = false;   // a screen without a page in list_ is asked by decidesNow() and answerState(), and has a sound
    bool eachFrameUnlessDone = false;  // eachFrame() is only called if reserved85() is false
    bool fastestRewindHeld = false;    // the key that rewinds at a set speed while it is held
    // The key that switches that on. LUNARiA.exe 0x14020c0e9 (in 0x14020a650) and AIR.exe 0x140214e4b (in 0x1402132e0) have it, but
    // not the held one.
    bool fastestRewindSwitch = false;
    bool windowButtonsAsk = false;     // the message window's buttons ask for the way back and both jumps
    bool upDownStopJumps = false;      // no jump while up or down is held, nor L1 behind the first page: they move the cursor
    bool stickIsNoJump = false;        // a jump key doesn't count in the frame in which the stick goes to its side
    bool notesUnread = false;          // tells the message window's buttons whether the item under the cursor was read
    bool jumpNeedsReadBlock = false;   // only on from a message block that was read (Script::blockRead())
    bool logSeesFlick = false;         // the log is told that a flick opens it; one that can't open it isn't used up
    // SaveLoad finds out whether there is a quick save, not the choice. CARTAGRA.exe 0x14027460d, LUNARiA.exe in 0x14020a650.
    bool quickLoadAsksItself = false;
    bool questionEndsSkipMode = true;  // a question before a jump ends skip mode; not in LUNARiA.exe
    bool swipeNeedsFinger = false;     // the mouse only swipes back where it may make gestures
};
CustomSelectRules customSelectRulesFor(LucaGame game);

class CustomSelect : public Task {
public:
    explicit CustomSelect(Engine& engine);  // Kanon.exe 0x14020ba10, CARTAGRA.exe 0x140270f20, LUNARiA.exe 0x1402087d0, AIR.exe 0x140211430

    // The operands of the TASK command; the texts go to the context.
    struct Command {
        int variable = 0;   // +0x00: gets the answer
        int number = 0;     // +0x04: the place of the choice's flags, below 0 = none
        int operand = 0;    // +0x08: nothing in the base reads it
        int firstText = 0;  // +0x0c: the text number of the first item
        int items = 0;      // +0x10
    };
    // Kanon.exe 0x14020bb70, CARTAGRA.exe 0x140271090, LUNARiA.exe 0x140208930, AIR.exe 0x140211590.
    static Command readCommand(Context& context);

    void init() override;                              // 11, Kanon.exe 0x14020c510
    void main() override;                              // 12, 0x14020c520, CARTAGRA.exe 0x1402715f0, LUNARiA.exe 0x140208e90, AIR.exe 0x140211af0
    void resetFields() override;                       // 26, 0x14020feb0, 0x140274ef0, 0x14020c7d0, 0x140215470
    void startFromScript(ScriptVm& script) override;   // 38, 0x14020c140, 0x140271210, 0x140208ab0, 0x140211710
    void onBackToTitle() override;                     // 67, 0x14020ff60, LUNARiA.exe 0x14020c880, AIR.exe 0x140215550
    void scriptCommand(ScriptVm& script) override;     // 78, 0x14020c280, 0x140271350, 0x140208bf0, 0x140211850
    void scriptCommandAhead(ScriptVm& into, ScriptVm& look) override;  // 80, 0x14020c390, 0x140271460, 0x140208d00, 0x140211960
    void writeLog(Text& into, ScriptVm& context, int language) override;  // 81, 0x14020ffb0, 0x140275020, 0x14020c8d0, 0x1402155a0
    // 53: it ends when a state is put back; the scenario starts it again if it is to be there. Kanon.exe 0x1401b2410, CARTAGRA.exe
    // 0x140213530, LUNARiA.exe 0x1401af870, AIR.exe 0x1401b69f0.
    bool rebuild() override {
        end();
        return false;
    }

protected:
    // ---- the derived class's part, Kanon.exe's slots 83 to 88 (CARTAGRA.exe 85 to 91, LUNARiA.exe and AIR.exe 84 to 89)
    // 83: makes the items in list_ and lets them come; it may take frames. `loaded`: a save that was loaded stands at the choice.
    virtual void showItems(const std::vector<TaskChoiceItem>& /*items*/, int /*selected*/, bool /*loaded*/) {}
    virtual void eachFrame() {}                 // 84: at the end of every turn of the loop
    // 85: nothing in Kanon.exe's base calls it. CARTAGRA.exe's 87 (0x14005d860): called at the end of every turn, and true leaves out
    // eachFrame(); in a screen without a list also at Decide or a tap, where true says that the tap hit an answer.
    virtual bool reserved85() { return false; }
    // 86: the items go; it may take frames. (Between them the exe writes the time to +0x31e0, which nothing found reads.)
    virtual void hideItems() {}
    // 87: the item under the cursor is the answer. CARTAGRA.exe's 89 (0x14024d430) says whether it is taken; false: the choice goes on.
    // The others' gives nothing back: a derived class returns true for them.
    virtual bool decided() { return true; }
    // 88: the item under the cursor counts as the answer for now, so that a jump may go on from it. False: it may not.
    virtual bool mayJumpFromItem() { return true; }  // CARTAGRA.exe 91, 0x14024d430
    // CARTAGRA.exe alone, for a screen without a list. 90 (0x14002e060): 1 there is an answer to take, 0 there is one that can't be
    // taken (the sound of refusing), anything else: none.
    virtual int answerState() { return 1; }
    // 92 (0x140274e80): it has been taken; plays the sound of deciding. The screen stays for waitAfter_ frames.
    virtual void onTaken();

    Engine& engine_;
    const CustomSelectRules rules_;
    std::vector<TaskChoiceItem> items_;  // +0xdf8
    ItemSelect list_;                    // +0xe10
    Command command_;                    // +0x31b0
    int flagNumber_ = 0;                 // +0x31c4: the place of the flags with the repeats counted in, -1 = none
    // What the derived class sets for itself.
    bool isChoice_ = true;               // +0x31c8: a step of the story: an undo step and a line of the history are kept
    bool noJumps_ = false;               // +0x31c9: no "next choice" and "last choice"
    bool noFlickJumps_ = false;          // +0x31ca: not by a flick
    bool noJumpForward_ = false;         // +0x31cb
    bool leftRightOwn_ = false;          // +0x31cc: left and right belong to it
    TouchAreas::Box swipeArea_;          // +0x31d0: where a swipe that goes back may begin
    GuideButtons hints_;                 // +0x3200
    bool decidesBeforeQuestion_ = false;  // CARTAGRA.exe +0x343d: decided() is called before the question of a jump, not behind it
    int waitAfter_ = 20;                 // CARTAGRA.exe +0x3450: frames behind onTaken()

private:
    enum class Turn { GoesOn, FromTheTop };  // the rest of the frame, or at once the next one
    int countRepeats();
    void forgetRunMarks();
    void choose();  // 0x14020dcc0, CARTAGRA.exe 0x140272c20, LUNARiA.exe 0x14020a650, AIR.exe 0x1402132e0
    bool takesWithoutList(bool& taken);
    bool cursorKeysHeld();
    void goBackByKey();
    void jumps();
    bool jumpAsked(bool forward);
    void jumpForward();
    void jumpBackward();
    void askToJump(FixedText text, bool fromLeft);
    Turn menus();
    void quickLoad();
    void waysBack();
    void rewindOn(int32_t& mode, Action key);
    void askHistoryAhead();
    void playSound(int id);
    void waitWhileOpen(const FiberTask& other, bool listBegins);
};

}  // namespace nyan::luca
