#pragma once

// The message log of LITBUS_WIN32.exe (class task::cBackLog, 0x492cd0 to 0x498130 and 0x5231e0 to 0x5238a5, object 0xbf2b50):
// the forerunner of MessageLog. It always comes down from above and goes the same way, stands on one paper with an orange strip
// at its lower edge, has no frame that lies beside the chosen message and no lines of other tasks, and a word of the text can be a
// keyword. The addresses in early_message_log.cpp are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/message_log.hpp"

namespace nyan::luca {

class EarlyMessageLog final : public MessageLog {
public:
    explicit EarlyMessageLog(Engine& engine);

    void init() override;              // 9, 0x492cd0
    void onStart() override;           // 12, 0x492e20
    void beforeFibers() override;
    void main() override;              // 10, 0x4934e0
    void onLanguageChange() override;  // 57, 0x4963e0

private:
    static constexpr int kNoVoice = -3;     // what kFirstVoice is there
    static constexpr int kChoiceMark = -1;  // ... and the choice the player made

    void setUpPage() override;   // 0x5231e0
    void drawPage() override;    // 0x5235e0
    int layOutMessage(Context& entry, int number, bool newest, int& glyphsBefore) override;  // these four in 0x497400
    int layOutChoice(Context& entry, int number, int item) override;
    int layOutTitle(Context&, int) override { return 0; }      // there are none of these two
    int layOutTaskLines(Context&, int) override { return 0; }
    void drawBehindLines(Text& text, int scroll, int height) override;  // 0x496ec0
    int keyFrames() const override;
    std::array<float, 2> roomBelow() const override { return {-1.0f, 0.0f}; }

    bool waitForPage();       // the first part of 0x4934e0; true: the player closed it while it opened
    void closeNow();          // 0x495fca
    bool dragBar();           // 0x493be9: the scroll bar has the finger
    bool dragText();          // 0x493f89: true: a flick closes the page
    int keywordUnderPointer();
    void openKeyword(int keyword);
    bool wayBackAsked();      // 0x494777
    void goBack();            // 0x4947f1; ends the task if the player says yes
    bool moveByKeys();        // 0x4942d0: true: the page closes
    void followPointer(float x, float y, bool always);
    void hearChosen();        // 0x495535
    void hear(int voice, float line);
    void glideOn();           // 0x495ba0
    void clampScroll();
    bool inColumn(float x, int columnWidth) const;
    int lineUnder(float y);
    bool chosenOnShow();      // 0x496a40
    void drawHintRows();      // 0x496ce0

    static int ownVoice(const Context& entry, const ShownText& text);

    std::array<Image, 2> signs_;  // +0x6578, +0x7028 and the like: pictures that stand in the text
    bool wheelMoved_ = false;
};

}  // namespace nyan::luca
