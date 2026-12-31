#pragma once

// What a game shows before its title (class task::cBootLogo, Kanon.exe vtable 0x140498b30, object 0x141642ae0): a word about
// the story and the law, then the makers' logos, one after the other on white. App starts it once and waits for its end.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;

// The order, the pictures and the times of a game's logos: they are written out in its MAIN.
struct BootLogoRules {
    // One picture that comes, stays and goes.
    struct Logo {
        int picture = 0;
        uint64_t name = 0;    // where the exe has its name instead, with "%s" for a word and "%d" for the task's width
        int holdUnits = 120;  // how long it stays when it is there
        int fadeOut = 60;     // frames
        bool pauses = true;    // pauseUnits come after it
        bool toBlack = false;  // goes to black instead of white, and what covers it when it is skipped is black, too
        bool says = false;     // the text comes with this one, and not with the first
    };
    std::vector<Logo> logos;
    int fadeIn = 60;       // frames
    int pauseUnits = 0;    // between two logos, on white
    // The last logo goes to white if this variable is set, else to black. 0 = none. HarmoniaFHD.exe 0x1402dba7d.
    int whiteIfSet = 0;
    uint64_t nameWord = 0;  // where the exe has the word for the names' "%s"

    // Where the exe has the text that is shown with the first one: Japanese, English, Chinese. 0 = none.
    std::array<uint64_t, kMostLanguages> texts{};
    bool wideTexts = false;           // they are UTF-16
    uint32_t textColour = 0xff000000;
    bool textsShown = true;           // false: they are only filled in; a picture shows what they say
    // The picture before the one that says something is kept once more. planetarian_SnowGlobe.exe 0x14030124e
    bool keepsBeforeWords = false;
    bool takesInput = false;          // also without LanguageKey::WithInput. KOUSAI_TOSHI.exe 0x140343c4c
    int textWidth = 0;                // 0: 1155 pixels of a task 1280 wide
    int lineSpacing = -1;             // -1: the style's
    // A picture that lies over everything from the beginning to the end; 0 = none.
    int overlay = 0;
    // The key for the language: not at all, while a text is shown, or as long as the task has the input.
    enum class LanguageKey { None, WithText, WithInput } languageKey = LanguageKey::None;
    DrawStep overStep = DrawStep::SceneTop;  // where the overlay and the fade of skipping are drawn

    std::vector<int> files;            // the pictures its MAIN waits for
    std::vector<uint64_t> fileNames;   // and those with a name in the exe, as above
};
BootLogoRules bootLogoRulesFor(LucaGame game);

class BootLogo : public Task {
public:
    explicit BootLogo(Engine& engine);

    // Kanon.exe 0x1402f8d00, CARTAGRA.exe 0x14035c620, LUNARiA.exe 0x1402f2740, AIR.exe 0x1402f7d40.
    void listFiles(FileList& files) override;
    void onStart() override;       // Kanon.exe 0x1402f8d40
    void beforeFibers() override;  // LUNARiA.exe 0x1401b9270
    // Kanon.exe 0x1402f8d50, CARTAGRA.exe 0x14035c880, LUNARiA.exe 0x1402f2940, AIR.exe 0x1402f7d90.
    void main() override;
    void afterFibers() override;        // Kanon.exe 0x1402f9080, CARTAGRA.exe 0x14035ce40
    void draw(DrawStep step) override;  // Kanon.exe 0x1402f98a0, CARTAGRA.exe 0x14035d610, LUNARiA.exe 0x1402f3420
    void onEnd() override;              // Kanon.exe 0x1402f9a80

private:
    enum class Skip { No, Asked, Now };

    void prepareTexts();
    void fillTexts();
    void show(const BootLogoRules::Logo& logo);
    void waitForScreen();
    void waitUnits(int units);
    bool screenOpening() const;
    std::string nameOf(uint64_t address) const;

    Engine& engine_;
    BootLogoRules rules_;
    ImageList list_;            // +0xdf8
    PicturePointer<Image> overlay_;  // CARTAGRA.exe +0x28a8
    double until_ = 0.0;        // +0x1058, FrameClock::counter()
    Fader<int> cover_;          // +0x10f0: what covers a logo that is skipped
    bool blackCover_ = false;   // LITBUS_WIN32.exe: +0xbec is 65001, and the cover its other fade +0xb18
    Skip skip_ = Skip::No;      // +0x1180
    bool shows_ = false;        // +0x1184, the colour of that cover: 65000 as soon as there is a logo
    std::array<Text, kMostLanguages> texts_;  // +0x11a0, by language
};

}  // namespace nyan::luca
