#pragma once

// What the message windows of Kanon.exe, AIR.exe and LUNARiA.exe have in common beyond tasks/message_look.hpp: the texts' sizes, the
// arrows of a swipe and the sign behind the text. Each exe has its own copy of these functions; what differs is in LookRules.
// (CARTAGRA.exe has the arrows and little else in common with them: message_look_cartagra.cpp.)

#include <array>
#include <string_view>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/message_look.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

constexpr int kWindowLayer = 9;  // of the scenario: the window goes along with it

struct LookRules {
    // How far a small word may stand out over the one it belongs to, percent of its size; over the whole screen always 100.
    int rubyOverhang = 100;
    // applyTextOptions() notes MessageWin::pageRestored while the block has fewer than two texts.
    bool marksRestored = false;

    // ---- the arrows of a swipe
    int arrowsX = 0xa0;
    bool arrowsByLanguage = false;  // where the window's strip begins is looked up by language (LUNARiA.exe 0x140350690);
                                    // else always the first
    std::array<int, kMostLanguages> arrowsDown{};  // from there, by language
    bool arrowsCentred = false;        // the four pictures stand in the middle of the screen, and `arrowsX` isn't asked (HarmoniaFHD.exe 0x14033b1b0)
    // ---- text over the screen
    bool pageSizes = false;       // it has sizes, spacing and indent of its own (planetarian_SnowGlobe.exe 0x140363640); else the window's, moved in by a letter
    double pageRightLetters = 0;  // so many letters are left free at the right of lines that end there (HarmoniaFHD.exe 0x140339c70)
    int arrowsY = -1;                  // 0 or more: always there instead, wherever the window is (CARTAGRA.exe)
    // ---- the buttons beside the text (Kanon.exe and AIR.exe)
    int plates = 0;           // pictures of the window, from 0xfa63 on: none, a name, other plates for some names
    bool signTurns = false;   // the sign in the corner turns; else it floats up and down
    int beside = 0;           // so many pixels at both sides of the window are not the message's own place
};

LookRules lookRulesFor(LucaGame game);

// The two are the same; letters A to Z count as small ones. (Names are compared so, each time written out.)
bool sameWord(std::u16string_view shown, std::string_view word);

class CommonMessageLook : public MessageLook {
public:
    CommonMessageLook(MessageWin& window, Engine& engine);

    void applyTextOptions() override;
    bool drawSwipeSign() override;

protected:
    size_t language() const;
    // The exe reads its tables by language with "below 3 (planetarian_SnowGlobe.exe 5), else 0".
    size_t tableLanguage() const;
    bool commandsRunThrough();
    // Opens the two pictures. (Numbers from 0xfa00 on are the engine's own pictures, which the exe brings along.)
    void openArrows(int skip, int rewind);
    // It moves with the scenario's layer 9. Written out wherever it is done.
    void lieInLayer(Image& image);
    // Its middle is the point it turns about, and half its size what it is moved by.
    void turnAboutMiddle(Image& sign, int lower = 0);
    bool windowOnShow();
    // MessageWin::window's alpha now, 0 while it isn't on show.
    int windowAlpha();

    // ---- drawSign(), in the exes' order of questions
    bool signsMayShow();  // false while a page rises or falls
    // The sign behind the last line that has letters, of the lines before `below`; `less`: so much further to the left. If there is no
    // room, it stands at the start of the next line. `lower`: so much further down.
    void putAtLine(const Text& text, int below, int less, int lower = 0);
    // The one that fades in and out. (The exes draw it twice.)
    void drawWaiting(int alpha);
    // More than four lines, the last one on show is full or the typing waits, and there are some below: the sign stands in the corner.
    bool drawMoreBelow(const Text& text, int alpha);

    LookRules rules_;
    Image turning_;            // Kanon.exe +0x2b988, LUNARiA.exe +0x2eae0, AIR.exe +0x2ea18: the sign at the window's corner
    Image atText_;             // +0x2d768, +0x30b18, +0x30a38: the one behind the text
    bool lineRead_ = false;    // +0x3e08c, AIR.exe +0x4279c: the line on show may be skipped, for the buttons

private:
    bool swipeShows(float amount);

    Image skipArrows_, rewindArrows_;  // +0x2f548, +0x31328
    ImageRef arrows_;                  // +0x33108: the one of the two that is on show
    Timer sinceMade_;                  // +0x24ef0
    double arrowsDrawnAt_ = 0.0;       // +0x24f18: whole units of 16.675 ms
    float arrowsBy_ = 0.0f;            // +0x24ee8: pixels
};

}  // namespace nyan::luca
