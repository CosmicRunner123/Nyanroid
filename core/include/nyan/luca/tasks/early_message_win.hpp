#pragma once

// The message window of LITBUS_WIN32.exe (task::cMessageWin at 0xc1a7a0, its vtable's functions 0x4aa190 to 0x4af000). It does what
// MessageWin does for the later games, in an older form: two languages, no buttons, no pages that scroll (a text that is too high gets
// closer lines), one face, a speed of typing or lines typed together, keywords in the text that can be opened, and everything the
// player asks for opens at once. The fields it shares with MessageWin are MessageWin's.
// Addresses without a name are LITBUS_WIN32.exe's.

#include <functional>

#include "nyan/luca/language.hpp"
#include "nyan/luca/tasks/early_message_look.hpp"
#include "nyan/luca/tasks/message_win.hpp"

namespace nyan::luca {

enum class FixedText;  // tasks/dialog.hpp

class EarlyMessageWin final : public MessageWin {
public:
    explicit EarlyMessageWin(Engine& engine);

    // ==== early_message_win.cpp
    void init() override;                         // slot 9, 0x4aa190
    void onStart() override;                      // slot 12, 0x546dd0
    void drawForCapture(DrawStep step) override;  // slot 15
    void draw(DrawStep step) override;            // slot 14, 0x4ad4d0
    void afterScene() override;                   // slot 16, 0x4ae1e0
    void onEnd() override;                        // slot 20, 0x4ae0c0
    bool rebuild() override;                      // slot 44, 0x4aee80
    void onBackToTitle() override;                // slot 56, 0x4ae260
    // MessageWin's slots that this exe's window doesn't have.
    void beforeFibers() override {}
    void onScriptInit() override {}
    void afterFibers() override {}
    void onLanguageChange() override {}
    void prepareDraw() override {}
    void afterCapture() override {}
    void onSkipAsked() override {}

    void show(const std::array<std::u16string, kMostLanguages>& texts) override;  // 0x4ae810
    // A task's own words, there whole at once, in LITBUS_WIN32.exe: 0x4ae870.
    void showRemark(const std::array<std::u16string, kMostLanguages>& texts);
    void prepareText() override;                  // 0x4ae270
    bool close(int frames, bool withText) override;  // 0x4ae460
    void textsOff() override;                     // 0x4ae8d0(-1)
    void takeTextsAway() override;                // 0x4ae980
    void resetLines(int language) override;       // 0x4ae8d0(language); below 0: textsOff()
    bool showAll(bool shown) override;            // 0x4aebe0: always whole
    bool pageWaits() override { return false; }
    bool endPageWait() override { return false; }
    void markRead() override;                     // 0x4aeeb0
    void drawFaces() override;

    // ==== early_message_win_main.cpp
    void main() override;                         // slot 10, 0x4aa350
    void frameStartSecond() override;             // slot 17, 0x4a9050
    void askToJump() override {}                  // the body asks itself: askJumps()
    void endMessage() override;                   // in 0x4aa350, 0x4ac7bb on

    // FW: a face now. 0x4aed30.
    void showFace(int picture, int alpha, int flip) { face().showFace(picture, alpha, flip); }
    EarlyMessageLook& face() { return static_cast<EarlyMessageLook&>(look()); }

    int32_t messageFaceFlip = 0;                  // +0x1fd68

    // task::cKeyword (0xf6b8a8), the page that explains a word. Whoever makes it sets these; without them the keywords stand in the text
    // and do nothing.
    std::function<void(int keyword)> openKeyword;  // -1 = its list
    std::function<bool()> keywordOpen;
    std::function<bool()> keywordListAsked;        // the key for the list: action 20 of this exe

private:
    // ---- the frame of 0x4aa350, in its order
    void stopEarly();
    bool layOutEarly(bool restoring);              // 0x4aa53b on. False: again in the next frame
    bool relayEarlierTexts(int language, std::array<int32_t, 2>& startLine, std::array<int32_t, 2>& startGlyph);  // true: the last text goes on
    void typeEarly(const std::array<int32_t, 2>& startLine, const std::array<int32_t, 2>& startGlyph);
    void lookForVoice();
    bool waitForWindowEarly();                     // state 2. True: it stays
    void frameMiddleEarly();                       // state 3 to 4, the reading time
    void frameRestEarly(bool stays, bool restoring);
    bool standingMessage(bool restoring);          // false: the frame is over
    bool menusOfStanding(bool back, bool restoring, int keyword);  // true: something has opened
    int keywordUnderPointer();
    void askJumps(bool back);
    void settleRunModeEarly();
    void restOfAuto(bool back);
    void skipOrGoBackEarly(bool back, bool lineRead);
    void goOnEarly(bool back, int tappedArea);
    void withoutMessage();
    void askForward();
    void askBack();
    bool forwardAsked();
    bool backAsked();
    void question_(FixedText text, bool forward);
    void lookBehindBlock();
    void beginRest();
    bool hides();
    bool optionsSkip();
    // ---- slot 17's parts
    void swipesAndKeys();
    void autoModeKeys();
    void swipeEnds();
    void answers();

    void drawText();                               // slot 14's step Message
    void drawTopSigns();                           // and Menu
    void endClosing();                             // it has closed: what it held goes
    void placeTouchAreas();
    void forgetReveals();
};

}  // namespace nyan::luca
