#pragma once

// The message window (class task::cMessageWin, Kanon.exe object 0x141117650, 0x420f8 bytes, vtable 0x14048f078; CARTAGRA.exe
// object 0x1412324f0, vtable 0x1404ff020; LUNARiA.exe vtable 0x14048c0d0; AIR.exe vtable 0x1404873f0). The script hands it a
// text and stops; the window lays it out in all three languages, types it, waits for the player, the auto mode or skipping, and
// lets the script go on with endMessage(). While a message waits it also has the keys for the menus, for jumping, for going back
// and for hiding itself, and once a frame it turns the player's input into the script's RunMarks.
//
// Offsets are Kanon.exe's; where two stand, the second is CARTAGRA.exe's. script.md 13.10, 13.11, 13.15, text.md 12,
// framework.md 6.7, tasks-message-1.md, tasks-message-2.md.

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/context.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_layout.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;
class MessageButtons;  // tasks/message_buttons.hpp
class MessageLook;  // tasks/message_look.hpp
struct RunMarks;  // tasks/script.hpp

// Where the exes' message windows differ. Whoever ports a function adds its differences here.
struct MessageWinRules {
    // ==== message_win.cpp ================================================================================================

    // The voice of a new message is also dropped while RunMarks::hurrying. All but Kanon.exe: LUNARiA.exe 0x1401ce000 (0x140095410),
    // AIR.exe 0x1401d5f40 (0x140095d40), CARTAGRA.exe 0x140233fb0 (0x1400ed7f0).
    bool voiceDropsWhenHurrying = false;
    // A message that goes on by itself lets the script on as soon as its voice starts, if Style::waitsForTyping is set; without
    // it at the next frame, as in the other games. The texts of the next place are emptied then. CARTAGRA.exe 0x140236e8c on.
    bool goesOnWithVoice = false;
    // A message that was laid out while a state was put back does not wait at the ends of its pages (restoredText).
    // CARTAGRA.exe 0x140236fab on.
    bool restoredPagesGoOn = false;
    // A save also needs that no EndingList runs, no jump, no quiet run and no message that starts a script; Kanon.exe only the last.
    // CARTAGRA.exe 0x140233610, 0x1402308f0.
    bool savingNeedsRest = false;
    // The typing speed (variable 30020) counts from 0 on when the text is typed anew for another language; else any but 0, and only
    // with Style::value2615. CARTAGRA.exe 0x1402338b0.
    bool typingSpeedFromZero = false;
    // The text typed anew for another language counts as laid out now: the pages that turn by themselves (variable 26025) wait anew.
    // CARTAGRA.exe 0x1402338b0 (+0x28f90), only without Style::value2615.
    bool languageRestartsPages = false;
    // The switch for skipping at a set speed uses its key up, and a step at a page's end only opens the next page. CARTAGRA.exe
    // 0x1402308f0.
    bool fastestSkipByPages = false;
    // Skipping and going back also work while the choices have the input, and the swipe that skips while a task lets the keys for
    // skipping through (runsDuring[1]). CARTAGRA.exe 0x1402311f0, 0x140231860.
    bool choicesTakeInputToo = false;
    // Variable 26006 refuses the key for the quick save, too. CARTAGRA.exe 0x1402308f0.
    bool quickSaveByVariable = false;
    // The sign "skip" is there as soon as skip mode is asked for, whoever has the keys. CARTAGRA.exe 0x14023d2b0; Kanon.exe
    // 0x1401d9190, LUNARiA.exe 0x1401d6810 and AIR.exe 0x1401de7b0 ask first whether something is being skipped.
    bool skipAskedShowsFirst = false;
    // Skip mode that is asked for while nothing can be skipped shows the sign "skip", too. Not in HarmoniaFHD.exe 0x1401d31d0 and
    // KOUSAI_TOSHI.exe 0x140212270.
    bool skipAskedHasSign = true;
    // A swipe shows the sign "skip" whoever has the keys. Not in HarmoniaFHD.exe 0x1401d31d0.
    bool swipeSignWithoutFocus = true;
    // The time between the steps of a swipe falls by a sine and not by a parabola. CARTAGRA.exe 0x1402308f0.
    bool swipeStepsBySine = false;
    // The picture with the shortcut menu's strips, 0 = the game has none. CARTAGRA.exe 0x1403bf790: 0xf879.
    int shortcutPicture = 0;
    // A page's scroll is only waited for while the text is still typed, and "the next message whole" makes run mode 2 of it.
    // CARTAGRA.exe 0x140237500 on.
    bool scrollWaitsForTyping = false;

    // ==== message_win_draw.cpp ===========================================================================================

    // The key "last choice" ends a run mode in the log's words (0x1400a1180) before anything else is asked. Kanon.exe 0x1401d6c00.
    bool backKeyEndsRunMode = false;
    // Before a jump is asked for, the window notes whether the block has been read (+0x2e7bb, +0x2e7bc). CARTAGRA.exe 0x14023a870.
    bool jumpNotesUnread = false;
    // No question for a jump while a key for the fastest skipping or rewinding is held. All but Kanon.exe: CARTAGRA.exe 0x14023a870,
    // LUNARiA.exe 0x1401d4290, AIR.exe 0x1401dc170.
    bool fastKeysStopJumps = false;
    // Going back needs an undo step (not only one that is kept ready), and both jumps a message that waits, or that is followed
    // by a text. AIR.exe 0x1401dc170 with 0x1401e35c0.
    bool backNeedsWait = false;
    // A question for a jump ends skipping first, and "next choice" may have a question of the script's own: string variable 4.
    // CARTAGRA.exe 0x14023b760, 0x14023bc80.
    bool jumpEndsSkipping = false;
    bool jumpHasOwnText = false;
    // The question leaves "skip" asked for. LUNARiA.exe 0x1401d5070, 0x1401d5260.
    bool jumpKeepsSkipAsked = false;
    // "Back to the chapter" is offered only if variable 30003 has its bit 2. AIR.exe 0x1401dd180.
    bool backToChapterByVariable = false;
    // No question for a jump while a task keeps the menus shut, and "next choice" needs the window on show (textReady()).
    // HarmoniaFHD.exe 0x1401d0c70.
    bool noMenusNoJumps = false;
    bool jumpForwardNeedsWindow = false;
    // Variables 26010 and 26043 refuse the log and the system menu; 26037 lets the menu open inside a block. CARTAGRA.exe
    // 0x14023ad60.
    bool menusByVariables = false;
    // While a message stands 26010 refuses the log and 26005, the quick save's, the system menu. planetarian_SnowGlobe.exe
    // 0x1401dc740 only there.
    bool standingMenusByVariables = false;
    // The look for an empty text asks variable 26019, and a message's end notes that a film comes next (26017). Not in
    // HarmoniaFHD.exe 0x1401d1e50.
    bool emptyTextAsksDialogs = true;
    bool notesMovie = true;
    // The empty closing message of a block needs the mark "wait" for the sign "go on". CARTAGRA.exe 0x140241ad0, AIR.exe
    // 0x1401e2890.
    bool endNeedsWait = false;
    // The look for the next picture ends where a music follows one that was stopped; else it goes on. CARTAGRA.exe 0x14023be90
    // (AIR.exe 0x1401dd3a0 goes on, as Kanon.exe).
    bool musicEndsLook = false;
    // Variable 30020, the typing speed, is unset (-1) when a block is over. CARTAGRA.exe 0x14023be90.
    bool typingSpeedUnset = false;
    // close() forgets that the window stays open unless both variables for it are set. KOUSAI_TOSHI.exe 0x140214931.
    bool secondStaysOpen = false;

    // ==== message_win_show.cpp ===========================================================================================

    // A message whose block ends without a wait (0x1401e35c0) is not one with the next: the menus need not wait, and quick load
    // is not asked for there. AIR.exe 0x1401dc640. Nor may the quick save be made then: its slot 22, 0x1401d2cb0.
    bool blockEndLooksAhead = false;
    // Skipping and rewinding at a set speed: slot 22 runs them, and their clocks (fastSkipFor, fastRewindFor) bring up the signs, too. CARTAGRA.exe
    // 0x14023d2b0, LUNARiA.exe 0x1401d6810, AIR.exe 0x1401de7b0; not in Kanon.exe 0x1401d9190.
    bool fastestModes = false;
    // What the option for the colour of read texts says when messages have it (coloursReadTexts()). LUNARiA.exe 0x1401d7080: 0.
    int32_t readTextsOn = 2;
    // LOG_END waits for the voices of the log without a window: the sign "go on" stands there. LUNARiA.exe 0x1401d7080.
    bool signAtLogEnd = false;
    // The text is ahead of a window that fades out if the fade takes no more frames than this. AIR.exe 0x1401df020 (at
    // 0x1401df54e: 90); the others don't ask.
    float textAheadUpTo = std::numeric_limits<float>::infinity();
    // The name stands left of the text (the text is vertical) and not above it. CARTAGRA.exe 0x14023daa0.
    bool nameStandsBeside = false;
    int32_t nameLeft = 0;  // the name begins so far left of the text. KOUSAI_TOSHI.exe 0x140212a40: 43
    int32_t nameGap = -5;
    int32_t nameGapEnglish = -8;  // between name and text, English; LUNARiA.exe 0x1401d7080: -7
    // A message ends run modes by CARTAGRA.exe's rules (its modes 4 and 5, the texts read at once). 0x140240110.
    bool messageEndsRunModes = false;
    // A block that ends without a wait puts the undo step that is kept ready on the list, and the state that waits to be saved
    // learns the text on show. Not in HarmoniaFHD.exe 0x1401d5cf0.
    bool startKeepsUndo = true;
    // At the end of the layout a run mode shows a page whole only if something is on show that is still typed; else the run mode
    // and its marks stay as they are. CARTAGRA.exe 0x140236b8e; the other three ask, too, and pass over the answer.
    bool hurryNeedsTyping = false;

    // ==== message_win_text.cpp ===========================================================================================

    // A new face gets its third place anew: 106 to the right, the window's height down. All but LUNARiA.exe 0x1401da5f0.
    bool facesArePlaced = true;
    float faceX = 106.0f, faceY = 0.0f;  // that place; y 0: the screen's height
    // A mask the script gave the first face counts for all of them, in the place of the window's own. CARTAGRA.exe 0x140241570.
    bool faceMaskByScript = false;
    // New faces lie in the scenario's layer 9 whatever list they had; else only if theirs has so many. CARTAGRA.exe 0x140241570.
    bool facesInScenarioLayer = false;

    // ==== message_win_main2.cpp ==========================================================================================

    // "Go on" while the auto mode runs only ends that (not with the cursor key to the right or the wheel). LUNARiA.exe
    // 0x1401d365b.
    bool goOnEndsAutoMode = false;
    // The log also comes down from above while the pad's Y is only held. LUNARiA.exe 0x1401d2796.
    bool heldYOpensLogAbove = false;
    // Run modes know the block's waits (RunMarks::kToNextWait, kPastOneWait): a wait ends more of them and shows the text whole
    // first, and "the next message whole" needs a text that was typed when the frame began. CARTAGRA.exe 0x140238ba0,
    // 0x1402390f0, 0x140239520.
    bool runModesKnowWaits = false;
    // Log, system menu and quick load open without a message and without variable 26037; while a skip mode runs the menu waits
    // for the next message. A task of the game's that holds the script keeps the jumps shut. CARTAGRA.exe 0x140237b60.
    bool menusWithoutMessage = false;
};
MessageWinRules messageWinRulesFor(LucaGame game);
// Whether a run mode shows the page of a message that has just been laid out whole (Kanon.exe, before 0x1401d3637). `place`:
// of the message in its block; `emptyText`: it has no text in the first language; `finish`: it ends the block.
bool hurriesOverPage(const MessageWinRules& rules, int place, bool emptyText, bool finish, bool onShow, bool typed);

class MessageWin : public Task {
public:
    explicit MessageWin(Engine& engine);  // Kanon.exe 0x1401cd450
    ~MessageWin() override;

    // How far the message on show is: +0x20d0.
    enum MessageState : int32_t {
        kWhole = -1,    // as kNew, and it is shown whole at once
        kNone = 0,
        kNew = 1,       // handed over, not laid out yet
        kLaidOut = 2,
        kVoice = 3,     // the window is open, the voice has begun
        kMayEnd = 4,
    };
    // What the dialog in front of the window asks: +0x212c.
    enum Question : int32_t { kNoQuestion = 0, kJumpForward = 2, kJumpBack = 3 };

    // What follows the message on show, for the sign "go on" and for the end of a run mode: 0x1401dd4e0 / 0x140241ad0.
    struct Following {
        bool onlyEnd = false;     // out[0]: the block's empty closing message, or the message ends the block itself
        bool goesOn = false;      // out[1]: nothing the player waits for comes before the next text
        bool closes = false;      // out[2]: CLOSE_WINDOW comes
        bool typing = false;      // out[3]: a text is still typed
        // CARTAGRA.exe only: out[0], out[5] to [9]; see 0x140241ad0.
        bool before = false;
        MessageMarks last;
        // CARTAGRA.exe 0x1402424a0, out[1], a look ahead of its own along the same way: this message or an empty one behind it
        // has "wait" or "finish".
        bool waitComes = false;
    };

    // ==== message_win.cpp ================================================================================================

    void init() override;              // slot 11, 0x1401d0790 / 0x140233cd0
    void beforeFibers() override;      // slot 1, 0x1401d0180
    // Slot 58, LUNARiA.exe 0x14034f1d0, CARTAGRA.exe 0x1403bce00, AIR.exe 0x140350290; nothing in Kanon.exe, which has no such mark.
    void onScriptInit() override { pageRestored = false; }
    void main() override;              // slot 12, 0x1401d0a80 / 0x140233fb0
    void onStart() override;           // slot 14, 0x1401d0a70
    void afterFibers() override;       // slot 15, 0x1401d0390
    void frameStartSecond() override;  // slot 22, 0x1401cdb50 / 0x1402308f0: input becomes RunMarks
    void onLanguageChange() override;  // slot 68, 0x1401d03b0: the text on show starts anew in the other language
    void stop();                       // MAIN's part for a window that is stopped: 0x1401d0b93 to 0x1401d0d0e

    // ---- MAIN's parts (0x1401d0a80), in the order main() calls them once a frame. The split between the two files is the
    // exe's label 0x1401d48fb, where every path of a frame that isn't over yet comes together:
    //   message_win.cpp       0x1401d0a80 to 0x1401d48fb but for the frame behind the gate
    //   message_win_main2.cpp frameBehindGate() and frameRest(): 0x1401d0dd0 to 0x1401d0e7a, and 0x1401d48fb to the end
    // State 1 or -1, 0x1401d0e7b to 0x1401d3664: the text is laid out in the three languages and the typing begins.
    // False: again in the next frame (the old voice still fades out).
    bool layOut(bool restoring);
    // In the layout, 0x1401d1a8f to 0x1401d1e8a: the next message of this block is its empty closing one.
    bool closingMessageComes();
    // In the layout, 0x1401d2d13 on: the typing of the text on show begins (or it is there at once).
    void beginTyping(bool onlyWaits, const std::array<int32_t, kMostLanguages>& startLine, const std::array<int32_t, kMostLanguages>& startGlyph);
    // In the layout: what comes behind a message that goes on by itself: voiceFollows, choiceFollows, choiceIsTask.
    void lookBehindMessage();
    // State 2, 0x1401d3664 to 0x1401d3929: waits for the window and starts the voice. True: it stays in state 2, and of
    // this frame only frameRest() follows.
    bool waitForWindow(bool restoring);
    void letScriptOn(bool heedsBlock);  // in both: the script runs on behind a message that goes on by itself
    // 0x1401d3929 to 0x1401d48fb: state 3 of a message that goes on by itself, the wait at a page's end and its scrolling,
    // the menus' keys, the reading time. False: the frame is over.
    bool frameMiddle(bool restoring);
    // In it, 0x1401d3ca4 to 0x1401d3dbd: how long the auto mode waits after this text (LogVoice::readingTime()).
    void countReadingTime();
    // In it, 0x1401d3a24 to 0x1401d4297: the text waits at the end of a page. False: the frame is over.
    bool frameOfPageEnd();
    // In it, 0x1401d42f2 to 0x1401d48eb: the menus' keys while no message holds the script, but its text stands and the script
    // has the focus. True: something was opened or asked for, the frame is over.
    bool menusOfEndedMessage(bool restoring);
    bool ownTypingSpeed() const;       // the script has set a typing speed (variable 30020)
    void setRevealOptions();           // the typing objects' copies of the player's text speed and language
    // The frame while a question about a jump is open or the game's window is minimised (the gate at 0x1401d0db0 is shut): the
    // auto mode's rest alone. message_win_main2.cpp.
    void frameBehindGate();
    // 0x1401d48fb to the end: the hidden window, going back, the menus, the jump questions, the block that goes on, the
    // auto mode, skipping, "go on", the end of the message. `stays`: waitForWindow() said so (the exe's local at
    // 0x1401d48fb, bl). message_win_main2.cpp.
    void frameRest(bool stays, bool restoring);

    // Something of the menus was asked for and waits until the message can be left. 0x1401cd030 / 0x14022fc90.
    bool menuAsked() const;
    void forgetAsked();                // the four bytes from +0x2114 on: 0x1401cd020
    // A question is open, or the script runs quietly. 0x1401cd080 / 0x14022fce0.
    bool questionOrQuiet() const { return question != kNoQuestion || quiet; }
    // The text is higher than its box and waits at the end of a page. 0x1401cd0a0 / 0x14022fd00.
    virtual bool pageWaits();

    // ==== message_win_draw.cpp ===========================================================================================

    void prepareDraw() override;                  // slot 3, 0x1401d8c90
    void afterCapture() override;                 // slot 17, 0x1401d8ff0
    void draw(DrawStep step) override;            // slot 18, 0x1401d9190
    void drawForCapture(DrawStep step) override;  // slot 19, 0x1401d8c60
    void onEnd() override;                        // slot 25, 0x1401dad50
    bool rebuild() override;                      // slot 53, 0x1401dd300
    void onBackToTitle() override;                // slot 67, 0x1401daf30
    void onSkipAsked() override;                  // slot 75, 0x1401dafa0

    virtual void askToJump();    // the keys and flicks for "next choice", "last choice": 0x1401d6c00 / 0x14023a870
    // The keys for the menus while a message waits; notMenu: all but the system menu. True: quick load was asked for, and what
    // follows is no longer the message's business. 0x1401d70b0 / 0x14023ad60.
    bool menus(bool notMenu = false);
    void askJumpForward();       // 0x1401d79d0 / 0x14023b760
    void askJumpBack();          // 0x1401d7bd0 / 0x14023bc80
    virtual void endMessage();   // the message on show is over, the script goes on: 0x1401d7de0 / 0x14023be90

    // The script hands over a text in all languages. 0x1401dbd50 / 0x140240110.
    virtual void show(const std::array<std::u16string, kMostLanguages>& texts);
    virtual void prepareText();  // 0x1401dafb0 / 0x14023f3c0
    // The window closes in so many frames; below 1 at once. withText: +0xddc is left alone. False: it wasn't open.
    // 0x1401db360 / 0x14023f760.
    virtual bool close(int frames, bool withText);
    bool clear(int how, bool withText) { return close(how, withText); }  // the same, as AllOut calls it
    virtual void textsOff();     // 0x1401dc400 / 0x140240920
    virtual void takeTextsAway();  // its first part: 0x1401dc520
    virtual void resetLines(int language);  // the typing and the text of a language start anew: 0x1401dc870

    bool textReady();            // its task runs and is open, the window is shown and doesn't fade out: 0x1401dcbc0 / 0x140241160
    // Ends the typing. With `shown` the rest is there at once (up to the end of a page), without it stays invisible. True:
    // something was still to come. 0x1401dcc50 / 0x1402411f0.
    virtual bool showAll(bool shown);
    virtual bool endPageWait();  // 0x1401dcda0 / 0x140241340
    bool typed() const;          // nothing left to type, and no page waits: 0x1401dcf30 / 0x1402414c0
    bool typing() const { return textOnShow && !typed(); }  // 0x1401dcfb0 / 0x140241540
    void takeFaces();            // the faces take the pictures of the records: 0x1401dcfe0
    virtual void markRead();     // MESSAGE_AR_SET, 0x1401dd400
    void forgetRead();           // 0x1401dd3e0
    // `start`: the marks to begin with, nullptr = the window's own. 0x1401dd4e0 / 0x140241ad0.
    Following following(const MessageMarks* start = nullptr);

    // ---- the parts of the game's own class (Kanon.exe 0x1403505e0 to 0x140354000)
    void makeLook();             // 0x1403505e0 / 0x1403bc1a0: the pictures, buttons and children
    void applyTextOptions();     // 0x140351f80 / 0x1403bce10: the texts' sizes and places for `pageMode`
    void readySign();            // the sign "go on" is made ready: 0x140353570
    void drawSign(int alpha, bool ends);  // 0x140353620
    // All of them and more: textX(), textY(), drawWindow(), drawSwipeSign(), prepareDraw(), faceMask. message_look_<game>.cpp.
    MessageLook& look() { return *look_; }

    // ==== wanted by others ===============================================================================================

    bool windowHidden();                              // the player has hidden it (0x140593b2c): ImageWorld::lookingAtCg
    // CARTAGRA.exe +0x5be00 (0x14128e2f0, made in 0x140230160): the picture of the shortcut menu's strips. Wanted by
    // ShortcutMenuMinimum, which draws one strip per row with it (0x14037b540).
    Image& shortcutIcons();
    // 0x1401d99f0 / 0x14023daa0 with its second argument 0: the window WITHOUT its faces, into the picture of the scenario's old
    // side (Screen::scene(), for Kanon.exe 0x1401e8930 with variable 26032). The name is from before the function was read. | Screen
    virtual void drawFaces();
    // Not in Kanon.exe; CARTAGRA.exe +0x290c0 (0x14125b5b0), set by slot 22 (framework.md 6.7.3): ms since rewinding at a set
    // speed began, 0 = it doesn't run. LOG_END (case 45 of the big switch) waits while it isn't 0. | ScriptCommands
    double fastRewindFor = 0.0;
    double fastSkipFor = 0.0;  // the same for skipping: CARTAGRA.exe +0x290b0 (0x14125b5a0), LUNARiA.exe +0x27b80, AIR.exe +0x279b8
    double fastSkipClock = 0.0;  // ms since its last step: LUNARiA.exe +0x27b88, AIR.exe +0x279c0, CARTAGRA.exe +0x290b8
    // A state without a window on show was read into the main context (in 0x140186480 at 0x140188f4e, C in 0x1401e6aa0):
    // if the task is started with its parents, its slot 10 doesn't give -1, 0x14111a99c isn't 0 and not (0x14111a938 == 1 and
    // the float 0x14111a944 != 0): close(-1, ...) = 0x1401db360(this, -1). Wanted by SavedState::read (saves).
    void closeAfterLoad();
    // CARTAGRA.exe only: the clock of the fastest rewinding begins anew: 0x14125b5b8 = 0, 0x14125b5b0 = [0x14189c360] *
    // [0x140518388] / [0x140518278] + 0.0 (in 0x140212890 at 0x140213222; LogVoiceStage::restartRewindClock). Wanted by ClearSave.
    void restartRewindClock();
    // CARTAGRA.exe +0x290c8 (0x14125b5b8; LUNARiA.exe 0x14118d9f8, AIR.exe 0x1411a1ec0): ms since the last step of rewinding
    // at a set speed; LogVoice steps when skipStepMs(fastRewindFor) <= this, and sets it to 0. Slot 22 counts it up
    // (framework.md 6.7.3). Wanted by the stage (LogVoiceStage::fastestRewindDue).
    double fastRewindClock = 0.0;
    // The drawing in LogVoice's slot 18 (Kanon.exe 0x1401bb170; the same lines as the end of drawSign()): the sign +0x2b988
    // at (0x420, 0x290), its second place (0x14, 0x14), +0xeb8 and +0xebc = 20.0, turned (+0x6d0) by
    // (float)(int)(((float)((int)(clock's counter - signSince) % 0x168) / [0x1404a5870]) * [0x1404a5870] / [0x1404a5708]) *
    // [0x1404a5708] + [0x1404a53f0], drawn with alpha 0xff (0x140119f30). Wanted by the stage (LogVoiceStage::drawGoOnSign).
    void drawSignAlone();

    // ==== fields =========================================================================================================

    LanguageTexts texts;               // +0x1080 / +0x1048
    // +0xdf8 / +0xd78: the line with the speaker's name, by language. In the exe three lines of the window's own, which its texts
    // point to (cText +0x178); here every text has that line itself (TextLayout::nameLine), so these are the texts'.
    struct Names {
        LanguageTexts& of;
        TextLine& operator[](size_t language) { return of[static_cast<int>(language)].nameLine; }
    } names{texts};
    // +0x20e8 / +0x27d4: the texts' palette: [1] the text's colour, [2] the one for text read before (text.md 12.4).
    std::array<uint32_t, 5> palette{};
    Image shortcutPicture;             // CARTAGRA.exe +0x5be00, see shortcutIcons()
    Image namePlate;                   // +0x216e8: behind the speaker's name
    bool value24f4c = false;           // +0x24f4c: 0 when a block begins; nothing seen to read it
    ImageRef window;                   // +0x21c0 / +0x28a8: the window itself
    std::vector<std::unique_ptr<Image>> faces;  // +0x38e8: 16 pictures beside the text; the ten in use are the window's plates, not portraits

    bool showsRestLater = false;       // +0x20a0 / +0x2788: the typing was ended without showing the rest: that comes next frame
    // +0x20a4 / +0x278c: variable 30009 when the text was taken over: 0 the window with a few lines, else text over the screen.
    int32_t pageMode = 0;
    int32_t boxLines = 0;              // +0x20a8 / +0x2790
    std::array<int32_t, kMostLanguages> lineCounts{};     // +0x20ac / +0x2794: of the text on show
    int32_t value20bc = 0, value20c0 = 0;    // +0x20bc, +0x20c0: only ever 0
    int32_t endsIn = 0;                // +0x20c4 / +0x27ac: frames until the message ends; 0 = it doesn't yet
    double autoLeft = 0.0;             // +0x20c8 / +0x27b0: auto mode: what is left of the reading time, frames
    int32_t state = kNone;             // +0x20d0 / +0x27b8
    int32_t nameShown = 0;             // +0x20d4: 2 the name plate is shown, 3 it goes with the message, 0 none
    int32_t held = 0;                  // +0x20d8 / +0x27c4: a message holds the script
    int32_t voice = 0;                 // +0x20dc / +0x27c8: to start with the text
    float voiceLevel = 0.0f;           // +0x20e4: how loud the speaker is, for the faces' mouths
    int32_t letters = 0;               // +0x20fc / +0x27e8: of the text on show
    std::array<int32_t, kMostLanguages> lettersBefore{};  // +0x2100 / +0x27ec: of the block's earlier texts
    bool swipeSignDrawn = false;       // +0x210c
    // +0x24f2f, +0x24f30 / +0x29117, 18: what the finger does now, for the sign at the top: worked out by draw() at step Menu.
    bool swipeSkips = false, swipeRewinds = false;
    int32_t value2110 = 0;             // +0x2110: nothing reads it

    // +0x2114 / +0x2800: what the player has asked for; it opens when the message stands.
    struct Asked {
        uint8_t log = 0;               // 2 = by a flick
        uint8_t menu = 0;
        uint8_t quickSave = 0;
        uint8_t manual = 0;
        uint8_t jumpForward = 0;
        uint8_t jumpBack = 0;
        uint8_t quickLoad = 0;
    };
    Asked asked;
    int32_t value211c = 0x10, value2120 = 0x10;  // +0x211c, +0x2120
    int32_t autoFor = -1;              // +0x2124 / +0x2810: the reading time autoLeft was set from; -1 = none yet
    bool quiet = false;                // +0x2128 / +0x2814: the script runs without anything to see (0x141119778)
    int32_t question = kNoQuestion;    // +0x212c / +0x2818 (0x14111977c)
    bool startsScript = false;         // +0x2130 (0x141119780)
    double rewindSince = 0.0;          // +0x2138 / +0x2820 (0x141119788): FrameClock::counter() when rewinding was last held
    bool startAsked = false;           // +0x2140 / +0x2828: the window's task is started
    std::array<std::u16string, kMostLanguages> toShow;    // +0x2148 / +0x2830

    double signSince = 0.0;            // +0x24db0
    double value24db8 = 0.0;           // +0x24db8
    double autoSince = 0.0;            // +0x24dc0: when the auto mode began
    double laidOutAt = 0.0;            // +0x24dc8 / +0x28f90
    // +0x24dd0 / +0x28f98: area 0 is the strip above the window, 1 and 2 the window.
    TouchAreas areas;
    Timer swipeStepped;                // +0x24e98 (0x14113c4e8): since the last step of a swipe that skips or rewinds
    Timer swipeBegan;                  // +0x24ec0 (0x14113c510): since its first step
    double value24f20 = 0.0;           // +0x24f20: the clock's count when the window was made (0x1401cd450); nothing else seen to use it
    int32_t value24f3c = 0;            // +0x24f3c: not 0: slot 22 lets the waiting sign fade. Only ever set to 0 (0x1401cd450, 0x1401dad50)
    std::array<TouchAreas::Box, 3> areaBoxes{};  // +0x24f5c, +0x24f7c, +0x24f6c
    bool notLaidOut = false;           // +0x24f2c / +0x29114: a text was taken over, but not laid out
    // +0x24f2d / +0x29115: only while restoring, of a message that goes on by itself: the block's empty closing message does NOT
    // come next, so this text isn't laid out and the index stays (0x1401d1e8a: the exe skips it when closingMessageComes() is false).
    bool closingFollows = false;
    bool signOnShow = false;           // +0x24f2e / +0x29116
    int32_t finishNextPage = 0;        // +0x24f32 / +0x2911a: becomes RunMarks::finishText when a page starts to scroll
    MessageMarks marks;                // +0x24f33 / +0x2911b: of the message on show
    int32_t messageFace = 0;           // LITBUS_WIN32.exe 0xc3a500: the picture of a face that comes with the message, 0 = none
    int32_t facePicture = 0;           // +0x24f38 / +0x29120: the last picture that was asked for a face; nothing reads it
    // +0x24f48 to +0x24f4a / +0x29130: what a look ahead has found: a later message of this block has a voice; a choice comes
    // next; it is a task's.
    bool voiceFollows = false, choiceFollows = false, choiceIsTask = false;
    bool ranWhenBegun = false;         // +0x24f4b / +0x29134: skipping ran when the block began
    bool textOnShow = false;           // +0x24f4d / +0x29136
    // LUNARiA.exe +0x3c988, for the script's value 24006: the page on show was laid out while a state was put back. The look sets it in
    // applyTextOptions() (0x14034f1e0) while fewer than two texts are in the block; 0x1401d5460, 0x1401d89c0 and slot 58 clear it.
    bool pageRestored = false;
    bool facesGo = false;              // +0x24f4e: the faces go with the texts
    bool facesTaken = false;           // +0x24f4f / +0x29138: takeFaces() was called for the text on show
    std::array<int32_t, kMostLanguages> linesPerPage{};   // +0x24f50 / +0x29154
    std::array<std::array<float, 4>, kMostLanguages> clips{};  // +0x24f8c: a rectangle of the text's own, by language; 0 wide = none
    int32_t index = 0;                 // +0x24fbc / +0x291c0: of the message in its block (ShownBlock::index)
    int32_t laidOutIndex = 0;          // +0x24fc0 / +0x291c4
    std::array<ShownText, ShownBlock::kTexts> blockTexts;    // +0x24fc8 / +0x291c8: copies, when it was laid out
    std::array<int32_t, ShownBlock::kTexts> blockNumbers{};  // +0x25748 / +0x29948

    // +0x25788 to 8a / +0x29988: asked for anew in every frame by a task of the game that is open in front of the window: the
    // keys for going on [0], for skipping [1] and for rewinding [2] work all the same. Slot 22 clears them.
    std::array<bool, 3> runsDuring{};
    std::array<bool, 3> ranDuring{};   // +0x2578c to 8e: [1], [2] and goesOnUnheld as they were when the frame began
    bool goesOnUnheld = false;         // +0x2578b: nothing sets it
    bool linesTogether = false;        // +0x2578f / +0x29993: lines are typed at the same time ($w)
    bool linesWhole = false;           // +0x25790 / +0x29994: they are shown whole

    Fader<float> pageScroll;           // +0x25798 / +0x29998: pixels
    // +0x25858: buttons on the window, if the game's look (makeLook) has made any; +0x27bf8: places that count as buttons for
    // a finger.
    ItemSelect buttons;
    TouchAreas buttonAreas;
    // CARTAGRA.exe +0x29a50 on: its two lists of buttons and what they do; null in the other games, which have `buttons`.
    std::unique_ptr<MessageButtons> bar;
    // The list that is on the window now, null = none: `buttons` with a page in it, or the bar's list that the player chose.
    ItemSelect* shownButtons();
    int32_t firstLine = 0;             // +0x25828 / +0x29a20: on show
    bool moreLines = false;            // +0x2582c / +0x29a24: than fit
    float pageWaited = 0.0f;           // +0x25830 / +0x29a28: frames at the end of a page
    int32_t placeX = 0, placeY = 0;    // +0x25834, +0x25838: the plate's own place, added to the text's
    double messageBegan = 0.0;         // +0x25840 / +0x29a38: MESSAGE_WAIT's clocks: this message
    double blockBegan = 0.0;           // +0x25848 / +0x29a40: this block
    int32_t typingSpeed = 0;           // +0x25850 / +0x29a48: variable 30020
    bool choiceNext = false;           // +0x27c08: a choice takes the window's place
    bool staysOpen = false;            // +0x27c09
    bool variable26036 = false;        // +0x27c0a

    std::array<TextReveal, kMostLanguages> reveals;  // +0x41fc0 / +0x666f8

    // ==== the fields of message_win_draw.cpp's functions =================================================================

    bool value2131 = false;          // +0x2131: keeps the window out of a capture at its own step (0x1401d8c60)
    // CARTAGRA.exe +0x2e7bb, +0x2e7bc: the block on show has unread text, and that has been looked up (0x14023a870).
    bool blockUnread = false, blockUnreadKnown = false;
    // CARTAGRA.exe +0x29133: the key for the log does nothing (0x14023ad60 reads it). The exe sets it only where it reads Steam's
    // own controller input (0x1400a85b0), and clears it at the end of each frame; there is no such input here, so it stays false.
    bool value29133 = false;

    // ==== the fields of message_win_main2.cpp's functions ================================================================

    // CARTAGRA.exe, main()'s local at [rbp-0x34]: a text was still typed when the frame began (behind the layout, 0x140236c1b).
    bool typingWhenFrameBegan = false;
    // CARTAGRA.exe +0x27bc: laid out while a state was put back: its page waits end at once. Until the message may end.
    bool restoredText = false;

    const MessageWinRules& rules() const { return rules_; }

protected:  // for EarlyMessageWin (tasks/early_message_win.hpp)
    RunMarks& runMarks();

    // ==== message_win_main2.cpp: the parts of frameRest()
    void playMenuSound();
    bool stands() const;             // this message and the next are not one: menus and questions can open
    void beginAutoRest();
    void countAutoRest();
    void stopVoiceAtEnd();
    bool textAndVoiceOver() const;
    bool systemMenuAsked() const;
    bool logAsked() const;
    bool quickLoadPressed() const;
    void openLog(bool standing = false);  // standing: from 0x1401d4e15, the message waits
    bool menusOfStandingMessage(bool back, bool restoring);  // 0x1401d4b14: true: something has opened, the frame is over
    bool runModeGoesOn();                                    // 0x1401d5203
    void settleRunMode();                                    // 0x1401d51ea
    void skipOrGoBack(bool back, bool lineRead);             // 0x1401d55a4
    void goOnByPlayer(bool back, int tappedArea);            // 0x1401d5d37
    bool frameOfStandingMessage(bool restoring, bool& gone);  // 0x1401d4a47
    bool textComesNext();                                    // 0x1401d61d9
    void frameWithoutMessage(bool restoring);                // 0x1401d64c3
    // CARTAGRA.exe 0x140237c00 to 0x14023a851 (rule menusWithoutMessage).
    void menusWhileNothingStands(bool restoring);
    bool menuWaitsForMessage(bool restoring);  // 0x14023a57a
    void askMenuForNextMessage();              // 0x14023a3cd
    bool gameTaskHolds() const;                // 0x140237ba0

    // ==== message_win_draw.cpp
    bool nothingAsked() const;       // written out wherever one of `asked` is set
    void finishForMenu();            // the text on show is finished, so that what was asked for can open
    bool blockGoesOn() const;        // this message and what follows it are one: menus have to wait
    bool endsWithoutWait();          // AIR.exe 0x1401e35c0
    bool wantsToHide();              // the keys, buttons and fingers that hide the window
    friend class MessageButtons;      // asks maySkipFastest()
    friend class SelectWin;           // wanted by others: asks jumpsToChoicesOnly() before its jumps, too
    friend class CustomSelect;        // wanted by others: as SelectWin
    friend class Script;              // wanted by others: asks maySkipFastest() (Script::maySkipCommands())
    bool jumpsToChoicesOnly() const;  // Options +0xc8 (0x140514d88) == 1
    void beginQuestion();            // the common start of 0x1401d79d0 and 0x1401d7bd0
    bool lookForPicture();           // the two looks ahead of 0x1401d7de0 (message_win_show.cpp)
    void lookForEmptyText();
    void drawSigns();                // slot 18's step Menu: the sign at the top right (message_win_show.cpp)
    // Slot 22's part for the two modes at a set speed; `focus` as it is there. True: one of them goes on, and nothing else skips or
    // goes back in this frame.
    bool stepFastestModes(bool focus);
    void endFastestModes(bool skip, bool rewind);
    bool savingAllowed();
    bool maySkipFastest();           // CARTAGRA.exe 0x1400ed090, LUNARiA.exe 0x140094d60, AIR.exe 0x1400954e0
    // 0x1401d99f0 / 0x14023daa0: the window, its texts and the sign "go on", with the faces or without them.
    void drawWindow(bool faces);
    void drawOpenWindow(bool faces);  // its part for a window that is on show
    void forgetTexts();
    void markBlockRead();            // the block's texts up to the one on show count as read
    // What the game's own class does at the end of slot 3: CARTAGRA.exe 0x1403bd790, LUNARiA.exe 0x14034f920; nothing in Kanon.exe
    // and AIR.exe. Beside makeLook().
    void prepareLook();

    Engine& engine_;
    MessageWinRules rules_;
    bool shortcutsOpen_ = false;
    std::unique_ptr<MessageLook> look_;  // made with the window, by the game
};

}  // namespace nyan::luca
