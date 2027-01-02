#pragma once

// The sample below the text options: a piece of the message window in which two texts appear by turns, as fast as the
// settings have it, and stay as long as automatic play would wait. Globals of the exes, used by the pages Text 1 and Text 2
// of the options only (Kanon.exe 0x140bf6820 to 0x140bf9630 and 0x140507eb0; CARTAGRA.exe 0x140c3c280 on, LUNARiA.exe
// 0x140bfd5a0 on, AIR.exe 0x140c02bf0 on).

#include <array>
#include <cstdint>

#include "nyan/luca/image.hpp"
#include "nyan/luca/text_layout.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;
enum class LucaGame;  // exe_image.hpp

// Where the exes differ.
struct TextSampleRules {
    int insetX = 15, insetY = 15;   // from the background to the window. Kanon.exe 0x140507fe0
    int radius = 4;                 // of the plain window. 0x140583ac8
    bool windowInset = false;       // the window's picture begins at the inset, not at the background's corner
    bool ownCorners = false;        // the plain window has all four colours of the message window's; else the first and the second
    int textDown = 0;               // below the middle of the window. 1 in all but Kanon.exe (0x14004b315)
    int readTextsOff = 0;           // Options::readTexts with this value: the text has no colour of its own
};
TextSampleRules textSampleRulesFor(LucaGame game);

class TextSample {
public:
    explicit TextSample(Engine& engine);

    // The options' START loads them: Image::open(). Without a picture `background` gives no size, and nothing is seen of
    // it; without one in `window` the window is a plain box.
    Image background;  // 0x140bf7850
    Image window;      // 0x140bf9630
    Image windowOver;  // only KOUSAI_TOSHI.exe 0x140c8cce0: over the window, at the same place
    // Only CARTAGRA.exe (0x140c3fad0): shows one of the options' own pictures as the window, in place of the one above.
    ImageRef chosenWindow;

    // The part of START with the texts (Kanon.exe 0x1403023e0, CARTAGRA.exe 0x1403641a0, AIR.exe 0x140301510), and of
    // slot 26, which gives them back (0x140303b00).
    void setUp();
    void unlink();

    int width() const { return static_cast<int>(background.width); }    // 0x140bf86c8
    int height() const { return static_cast<int>(background.height); }  // 0x140bf86d4
    // With its left top corner there. Kanon.exe 0x140172060 and 0x14004ad00, CARTAGRA.exe 0x1401d0870 and 0x140055330,
    // LUNARiA.exe 0x14016dfa0 and 0x14004b450, AIR.exe 0x14004af50.
    void draw(int x, int y);
    // ---- wanted by others (OptionsMenu::beforeFibers, Kanon.exe 0x140302240): the language was changed with the key while
    // the options are open: the phase 0x140583ac4 = New, and the text that is appearing is there at once (0x14024a7a0 of
    // 0x140507eb0 with `show`).
    void restart();

    TextSampleRules rules;

private:
    friend struct TextSampleProbe;  // tests

    enum class Phase { New, Appears, Waits };  // 0x140583ac4

    void advance();        // what comes once a frame
    double waitUnits();    // how long the text stays when it is there

    Engine& engine_;
    LanguageTexts texts_;             // 0x140bf6820
    TextReveal reveal_;               // 0x140507eb0
    std::array<uint32_t, 2> colours_{};  // 0x140bfb410: the texts' palette
    Phase phase_ = Phase::New;
    int next_ = 0;                    // 0x140583ac0: which of the two texts comes next
    double until_ = 0.0;              // 0x140bf7840
    int drawnAt_ = -1;                // 0x1404e7cd0: FrameClock::counter() of the last drawing
};

}  // namespace nyan::luca
