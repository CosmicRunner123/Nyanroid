#pragma once

// The pictures of the message window of LITBUS_WIN32.exe: the window with its three plates, the face beside the text, the signs behind
// the text and in the corner, the arrows of a swipe. tasks/early_message_win.hpp has the window itself.
// Addresses without a name are LITBUS_WIN32.exe's.

#include <array>

#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/message_look.hpp"
#include "nyan/luca/frame_clock.hpp"

namespace nyan::luca {

class EarlyMessageWin;

// What its constructor and its style (cDefine, 0x42b730, 0x513180) say about the window. Two numbers: Japanese, English.
struct EarlyWindowRules {
    std::array<int, 2> textSize{30, 28};      // 0xf5e8c8
    std::array<int, 2> lineSpacing{13, 15};   // 0xf5e8d8
    int textWidth = 900;                      // 0xf5e8d0
    int textLines = 3;                        // 0xf5e8e0
    int keptLines = 20, keptPerLine = 100;    // 0x4aa190, 0xf5e8fc
    int pageWidth = 1050, pageHeight = 654;   // 0xf5e8e8, 0xf5e8ec: text over the whole screen
    int pageLessSpacing = 4;                  // 0x546dd0
    int mostIndent = 6;                       // characters
    int wordLetters = 12;                     // so many letters wide a word may be to go to the next line whole; English only
    int windowUp = 200;                       // 0xf5e8e4: the window begins so far above the screen's lower edge
    float textX = 190.0f, textY = 56.0f;      // 0x7bfc74, 0x7bfbc8: the text in it
    int openFrames = 20;
    bool nameLeavesWithPicture = true;        // 0xf5e900: with the picture that follows the name goes, too
    bool nameInOwnLine = true;                // 0xf5e902
    bool pageNameInOwnLine = false;           // 0xf5e903
    uint32_t textColour = 0xffffffff;         // 0xf5e934
};

// The parts that only count (tests/luca/early_window_tests.cpp).
namespace early_window {
// 0x4aa350 behind the layout: more lines than fit stand closer together. `height`: of the text, in a box of `box`.
int squeezedSpacing(int spacing, int textHeight, int box, int lines);
// 0x547550: which of the three plates a name `width` pixels wide has. 0 the window without one.
int plateFor(int nameWidth);
// 0x4aa350, state 3: how long the auto mode waits, in sixtieths of a second. `wait`, `perLetter`: the player's settings.
int readingTime(int wait, int perLetter, int letters);
// 0x4ad4d0: the text's alpha while the window, which has `alpha`, fades out: it is ahead of it.
int fadingTextAlpha(int alpha);
// 0x4a9050: ms between two steps of a swipe whose way is so far gone, 0 to 1.
float swipeStepMs(float way);
}  // namespace early_window

class EarlyMessageLook final : public MessageLook {
public:
    EarlyMessageLook(MessageWin& window, Engine& engine);

    void make() override;              // 0x546930
    void applyTextOptions() override;  // 0x546dd0
    int textX() override;              // 0x5470e0
    int textY() override;              // 0x547140; text over the screen: the window's own y
    int drawWindow(int x, int y) override;  // 0x547550
    bool drawSwipeSign() override;     // 0x547180
    void readySign() override;         // 0x5479d0
    void drawSign(int alpha, bool ends) override;  // 0x547ad0
    void drawSignAlone() override { drawSign(0xff, false); }

    // The face. 0x4aed30: `alpha` below 0 = the one it has, `flip` as Image::flip.
    void showFace(int picture, int alpha, int flip);
    void faceAway();                   // 0x451bf0 and its +0x4c8
    void fadeFace(int frames);
    bool faceOnShow() const;           // 0x462880
    Image& face() { return face_; }
    void drawFace(int alpha, int textX);  // 0x5477e0
    void drawName(int textX, int textY, int alpha);  // 0x547930

    void stopMotions();                // 0x460060: the face's
    const EarlyWindowRules& rules() const { return rules_; }
    int windowTop() const;             // 0xf5e8e4

    int windowX = 0, windowY = 0;      // +0x23fec, +0x23ff0

private:
    void giveIcons();
    void lieInLayer(Image& image);
    int windowAlpha();

    EarlyWindowRules rules_;
    std::array<Image, 3> plates_;      // +0x2b28, +0x6da0, +0xb018
    int plate_ = 1;                    // the one the window shows
    int plateSet_ = 0;                 // variable 6071
    Image face_;                       // +0x1fd70
    Image waiting_;                    // +0x240e0: the sign behind the last line of the window
    Image atText_;                     // +0x2c5d0: the same behind text over the screen
    Image endLower_, endUpper_;        // +0x30848, +0x34ac0: at the end of a page
    Image skipArrows_, rewindArrows_;  // +0x38d38, +0x3cfb0
    Image userLetters_, emoji_;        // each text's own in the exe, +0x238 there
    ImageRef arrows_;
    Timer sinceMade_;
    double arrowsDrawnAt_ = 0.0;       // +0x1fd40
    float arrowsBy_ = 0.0f;            // +0x1fd20
};

}  // namespace nyan::luca
