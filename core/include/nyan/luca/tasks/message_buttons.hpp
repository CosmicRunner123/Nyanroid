#pragma once

// The buttons on CARTAGRA's message window (CARTAGRA.exe 0x1403bf790 to 0x1403c18e0, a part of its cMessageWin). There are two lists,
// of which Options::shortcutMenu (0x140592ad0) picks one: 1 = a bar of up to four big buttons at the right, which the player fills
// (Options::shortcuts), 2 = the older row of thirteen small ones, 0 = none.
//
// The member MessageWin::bar; null in the other games, whose windows have MessageWin::buttons. Offsets are CARTAGRA.exe's
// cMessageWin's.
//
// What the look (message_look_cartagra.cpp) calls: make() at the end of its make(), windowLaidOut() at the end of
// applyTextOptions(), draw() where 0x1403bdfd0 and 0x1403bf710 draw the list. MessageWin::frameStartSecond() calls frameStart().

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"

namespace nyan::luca {

class Engine;
class MessageWin;

class MessageButtons {
public:
    // What a button does: Choice::value2 of its item. The comments: what the exe does with it, 0x1403c0b90.
    enum Button : int {
        kGoBack = 0,        // back through the messages, one after the other
        kSkip = 1,
        kAuto = 2,
        kSave = 3,
        kLoad = 4,
        kOptions = 5,
        kExit = 6,
        kLastChoice = 7,
        kNextChoice = 8,
        kVoice = 9,         // again
        kLookAtPicture = 10,
        kLog = 11,
        kSystemMenu = 12,
    };
    static constexpr int kButtons = 13;

    MessageButtons(MessageWin& window, Engine& engine);

    // The pictures and both lists. CARTAGRA.exe 0x1403bf790.
    void make();
    // The end of 0x1403bce10: whether the message has a voice and whether something of the history may be gone back to.
    void windowLaidOut();

    // The list Options::shortcutMenu picks (+0x29a50); null = the buttons are switched off.
    ItemSelect* current();
    // Is one of current()'s items under this point? 0x1402272a0 on its page.
    bool under(Point point);
    // The same, or the place of current(): there a tap doesn't switch the auto mode. In 0x1402308f0, before its key for that.
    bool covers(Point point);
    // Draws current(), if there is one. The caller says 0xff while a choice has the window's place (MessageWin::choiceNext, staysOpen).
    void draw(int alpha);
    // In MessageWin's slot 22 (0x1402308f0), before anything else but its first test: the list's frame, and who has the input.
    void frameStart();

    // Asked for by a button while the choices have the input; SelectWin does it (0x140272c20, 0x140277660). +0x2e7b8, b9, ba,
    // forgotten at the start of every slot 22.
    bool goBackAsked = false, nextChoiceAsked = false, lastChoiceAsked = false;

private:
    enum Set { kBar = 0, kRow = 1 };  // which list: Options::shortcutMenu - 1

    void makeBar();
    void makeRow();
    // What both have: their items' functions.
    void finishList(Set set);
    void itemFrame(ItemSelect::Item& item);                          // 0x1403c01f0
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x1403c0960
    bool decide(ItemSelect::Item& item);                             // 0x1403c0b90
    void drawBack(Set set);                                          // 0x1403c1770, 0x1403c15b0
    void updateLineRead();                                           // in 0x1403c01f0
    bool mayBeUsed(const ItemSelect::Item& item);                    // in it, by button, without what holds for all
    bool chosenAnswerRead() const;                                   // in it
    void jump(Button which);                                         // in 0x1403c0b90: its cases 7 and 8
    bool mayLeaveText() const;                                       // in it: the log and the options may open
    void openSaves(int mode);                                        // in it: its cases 3 and 4
    // How strong a back is behind a window that is `window` of 255 opaque; `most`: without one.
    static int backAlpha(int window, int most);
    void playSound(int id);
    // Something moves the text already: skipping (with commands) or a swipe.
    bool runsThrough() const;
    // The script, the message window or the choices have the input.
    bool textHasFocus() const;
    bool choicesOrStays() const;                                     // 0x14022fd60

    MessageWin& win_;
    Engine& engine_;
    std::array<std::unique_ptr<ItemSelect>, 2> lists_;       // +0x29a50, 0x2698 bytes each
    std::array<std::vector<ItemSelect::Box>, 2> places_;     // +0x2e780: a finger there counts as on the buttons
    std::array<std::unique_ptr<Image>, 2> backs_;            // behind each list: +0x55b18 (0xf87a), +0x53a20 (0xf876)
    std::unique_ptr<Image> upper_, lower_;                   // of the row: +0x59d08 (0xf878), +0x57c10 (0xf877)
    bool nextCouldBeUsed_ = false;  // +0x666c0: kNextChoice, when it was last asked; holds while a state is put back
    bool mayGoBack_ = false;       // +0x62128: Script::somethingToGoBackTo() when the text was laid out
    bool lineRead_ = false;        // +0x62129: the line on show was read before, or Ctrl is held
    int voiceLit_ = 0;             // +0x2e7c4: kVoice is lit: 1 the message has a voice, 2 it speaks
};

// Null for a game whose message window has none of them. SummerPocketsRB: its code can't be read, so none.
std::unique_ptr<MessageButtons> makeMessageButtons(MessageWin& window, Engine& engine);

}  // namespace nyan::luca
