#pragma once

// The language's name that slides in at the right edge when the player has switched to the next language (class
// task::cLanguageIndicator, Kanon.exe vtable 0x140499138, object 0x141650440), and the switching itself.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/luca/image.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

// The look of the box and its text. The times and the way it moves are the same in all exes.
struct LanguageIndicatorRules {
    int boxWidth = 142;      // without the radius of its corners; the text stands in its middle
    float boxHeight = 32.0f;
    std::array<uint32_t, 2> colours{0x824137, 0x641e1e};  // without alpha: top, bottom
    // Which of the box functions paints them; they round differently. One: of colours[0].
    // Early: the frame of LITBUS_WIN32.exe.
    // Picture: none; KOUSAI_TOSHI.exe shows a picture.
    enum class Paint { One, Rows, Corners, Early, Picture } paint = Paint::Corners;
    uint32_t outline = 0x730f0f;
    int textSize = 25;       // font and size
    float textDown = 3.0f;   // from the box's top
    std::array<int, kMostLanguages> textLower{0, -1, 0, 0, 0};  // and so much lower, by language
    int radius = 0;          // of the corners, 0 = 16 of 1280
    float down = 0.0f;       // the box's top, 0 = 8 of 1280
    int slideRoom = 142;     // it comes so far onto the screen; the text's room, too
    int outlineReach = 2;
    double stays = 90.0;     // units
    // LITBUS_WIN32.exe has two languages and no choice of them; it asks for less, and the text lies as its font has it.
    bool early = false;
};
LanguageIndicatorRules languageIndicatorRulesFor(LucaGame game);

class LanguageIndicator : public Task {
public:
    explicit LanguageIndicator(Engine& engine);

    // The player's way to the next language: the key, both mouse buttons or a second finger, as the options have it. Every
    // task that allows it asks once a frame (only the first question of a frame counts). Switches the texts, shows the name
    // and tells every open task. `byTask`: CARTAGRA.exe only, see the .cpp. True: the language is another one now.
    // Kanon.exe 0x14009fca0, CARTAGRA.exe 0x1400f9330, LUNARiA.exe 0x14009fca0, AIR.exe 0x14009ff30.
    bool nextLanguage(bool byTask = true);

    // The language before the last switch; the message log goes back to it with its key let go. Kanon.exe 0x140514d60.
    int previousLanguage() const { return previous_; }
    void setPreviousLanguage(int language) { previous_ = language; }

    // A task that keeps the language as it is while it runs, though it doesn't say so itself: Kanon.exe's end roll
    // (0x1416e87b0) sets it to itself; the other exes ask for none.
    const Task* notDuring = nullptr;

    // ---- slots
    // 8: a box that is on the screen starts again without sliding in. Kanon.exe 0x1402fd5d0, CARTAGRA.exe 0x14035f1e0.
    void start() override;
    void onStart() override;  // 14: Kanon.exe 0x1402fd630, CARTAGRA.exe 0x14035f240
    void init() override;     // 12: KOUSAI_TOSHI.exe 0x140348e60
    void main() override;     // 12: Kanon.exe 0x1402fd640, CARTAGRA.exe 0x14035f250, LUNARiA.exe 0x1402f66b0, AIR.exe 0x1402fc790
    // 18: Kanon.exe 0x1402fdb20, CARTAGRA.exe 0x14035f6f0, LUNARiA.exe 0x1402f6b40, AIR.exe 0x1402fcc50
    void draw(DrawStep step) override;

private:
    friend struct LanguageIndicatorProbe;  // tests

    bool earlyNext();
    void usePointers();
    void drawEarly();
    void drawPicture();  // KOUSAI_TOSHI.exe 0x140349430
    bool asked();  // the key, the mouse or the second finger, not used by anything else
    const std::u16string& name();

    Engine& engine_;
    LanguageIndicatorRules rules_;
    Image box_;  // KOUSAI_TOSHI.exe +0xfa0
    // The numbers of the languages the game offers, in the order of the switch.
    std::vector<int> languages_;
    std::array<std::u16string, kMostLanguages> names_;  // every language in its own words; read with the first draw()
    bool namesRead_ = false;

    enum class Phase { New, Shown, Leaving };
    Phase phase_ = Phase::New;  // +0xdf8
    Fader<float> x_;            // +0xe00
    Fader<float> y_;            // +0xe90
    Fader<int> alpha_;          // +0xf20
    double since_ = 0.0;        // +0xfb0: when it was there, FrameClock::counter()
    double asked_ = -1.0;       // 0x140573a00: the frame of the last question
    int previous_ = 0;          // 0x140514d60
};

}  // namespace nyan::luca
