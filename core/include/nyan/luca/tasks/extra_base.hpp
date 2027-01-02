#pragma once

// What the pages behind the title's "extras" have in common (class task::cExtraBase, Kanon.exe vtable 0x140483c48): the CG
// gallery, music, movies, endings, scenes and scenarios. The exe's class also holds the parts most of them use (four
// GuideButtons at +0xdf8, a cItemSelect at +0x6420, a cRender at +0x3c08, a cImageList at +0x5ba8 and some 40 picture
// handles up to +0x8a98); here a page has its own as members, and only what the base works with itself is in it.

#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/scene_stage.hpp"

namespace nyan::luca {

// Where the exes differ.
struct ExtraRules {
    // The pictures all pages need while the system menu isn't open (slot 31).
    std::array<int, 8> pictures{60024, 60008, 60009};
    // Music of the pages. -1: one of three by the variables 12003 to 12005 (CARTAGRA.exe 0x14002dec0). -2: 100002 or, as long as
    // variable 12013 is 0, 100006 (HarmoniaFHD.exe 0x140023000).
    int music = 100012;
    int sceneGroups = 8;  // of pictures that INIT clears
    // The screen goes black, or white if the scenario would begin with white, in as many frames as the page asks for
    // (AIR.exe 0x140022420); else always black in 60.
    bool ownFade = false;
    // The variable a page hands over is written even if it is number 0 (AIR.exe 0x140022420).
    bool writesVariable0 = false;
    // How the pages show what has been seen (extra_base_look.cpp).
    enum class SeenLook {
        Unknown,          // nothing is shown
        TwoCaptions,      // Kanon.exe, AIR.exe: the caption's place says whether all or one group is meant
        LanguageCaption,  // LUNARiA.exe: a caption for everything, one per language for a group
        TopRight,         // CARTAGRA.exe: everything alone, caption and digits in the corner
        LanguageRows,     // SummerPocketsRB.exe, Data: a picture per language with two rows, everything and one group
        InBar,            // HarmoniaFHD.exe: in the bar at the top
        BesideCaption,    // planetarian_SnowGlobe.exe: the digits stand where the caption of one group leaves room for them
        WholeCaption,     // KOUSAI_TOSHI.exe: a caption as wide as it needs to be to lie at the page's corner
    } seenLook = SeenLook::Unknown;
    int captionPicture = 0, digitPicture = 0;
    // LanguageCaption: how far the caption and its digits stand below the page's edge, and the last digit's x; -1: LUNARiA.exe's.
    int seenY = 0, lastDigitX = -1;
    // The captions have a second cut for English, 60 wider, that stands 56 further left (Kanon.exe 0x14007d290).
    bool englishCaption = false;
    bool digitsMove = false;  // drawSeen()'s x counts (Kanon.exe; AIR.exe 0x14007db60 leaves it out)
    // The lists of the page look for the mouse again when the title is back (CARTAGRA.exe 0x140293990).
    bool wakesLists = false;
};
ExtraRules extraRulesFor(LucaGame game);

class ExtraBase : public Task {
public:
    explicit ExtraBase(Services& services);

    // A scene, an ending or a scenario to be played from a page.
    struct SceneCall {
        int32_t variable = 0;  // set for the script to know what it is played for, 0 = none
        int32_t value = 0;
        std::string script;
        std::string label;     // empty: from the beginning
        // The page and the title close, and the scenario runs as if it had been chosen in the title. Else it runs on top of
        // both, which come back when it is over. (LUNARiA.exe 0x140023ee0 has only the second way.)
        bool forGood = false;
        bool mayBeSaved = false;    // variable 26007 = not that
        bool backToPage = false;    // forGood: this page is to open again afterwards
        int fadeFrames = 60;        // only with ExtraRules::ownFade
        std::function<void()> prepare;  // called when the script has been reset
    };
    // Plays it; comes back when it is over and the page is on the screen again. With forGood it never comes back: the task
    // ends. From the task's own fiber only.
    // Kanon.exe 0x140021f20, CARTAGRA.exe 0x14002cad0, LUNARiA.exe 0x140023ee0, AIR.exe 0x140022420.
    void playScene(const SceneCall& call);
    // A scene is being played (+0x5ba1); the page doesn't take anything in meanwhile.
    bool scenePlaying() const { return scenePlaying_; }

    // Slot 83 (CARTAGRA.exe and the others 84 or 85): how much there is on the page, in one of its groups or (-1) in all.
    // Kanon.exe 0x1400233a0.
    virtual int total(int /*group*/) { return 1; }
    // Slot 84: how much of it hasn't been seen yet. Kanon.exe 0x1400233a0.
    virtual int unseen(int /*group*/) { return 1; }
    // Slot 85: the scene is over, the page is about to be seen again.
    virtual void afterPlaying() {}
    // Slot 86: the music of the page; -1 = the usual one. Kanon.exe 0x1400232f0, CARTAGRA.exe 0x14002dec0, LUNARiA.exe
    // 0x140025280, AIR.exe 0x140023a40.
    virtual void playMusic(int number);

    // Slot 31. Kanon.exe 0x140079930, CARTAGRA.exe 0x1400d24d0, LUNARiA.exe 0x14007b600, AIR.exe 0x140079e10.
    void listFiles(FileList& files) override;
    // The base's slot 29 (Kanon.exe 0x140021e30) also ends the fibers of its cItemSelects, which here do that themselves
    // when they leave the task.
    //
    // Slot 68 of CARTAGRA.exe, LUNARiA.exe and AIR.exe (0x14002e050, 0x140025330, 0x140023ae0); Kanon.exe has none, and
    // TaskRules::afterBackToTitle is false for it.
    void afterBackToTitle() override { scenePlaying_ = false; }

    // ---- extra_base_look.cpp: what every page's slot 18 draws of the base's own pictures.

    // Opens them: from the page's MAIN, in the frame in which it opens its other pictures. `pictures`: the page's list for
    // everything (+0x5ba8), `front`: the one that the page hands to the exe's function. Kanon.exe, part of 0x14007be70; AIR.exe
    // 0x14007c5b0, LUNARiA.exe 0x14007b6a0, CARTAGRA.exe 0x1400d2560.
    void openSeenPictures(ImageList& pictures, ImageList& front);
    // How much has been seen, in percent (percentSeen), with its caption: the one for everything (group -1) or the one for
    // a single group, at y; x moves the digits alone. Kanon.exe 0x14007d290, AIR.exe 0x14007db60 and LUNARiA.exe 0x14007cb70
    // (x is always 0), CARTAGRA.exe 0x1400d3b00 (takes nothing: all of it, in the corner).
    void drawSeen(int x, int y, int group);
    // "page / pages" under a list of more than one page; y: the height the row is counted from. Kanon.exe 0x14007d770,
    // AIR.exe 0x14007df50. The others have none; it draws nothing there.
    void drawPageNumber(int y, int page, int pages);
    // One cell of a row of cells `width` wide in a picture, the cell `index`, at x, y; afterwards the picture's source
    // begins where it did. Kanon.exe 0x14007d600, AIR.exe 0x14007dde0, LUNARiA.exe 0x14007ce70,
    // CARTAGRA.exe 0x1400d3d30.
    static void drawCell(Image* picture, int x, int y, int width, int index);

    // Set by the engine before the first frame.
    SceneStage* stage = nullptr;

protected:
    // How far the player has got, in percent: more than nothing is never 0. In Kanon.exe 0x14007d290.
    int percentSeen(int group);

    // Kanon.exe's offsets.
    PicturePointer<Image> captionOfAll_;    // +0x6298
    PicturePointer<Image> captionOfGroup_;  // +0x62d0
    // LUNARiA.exe +0x63e8, CARTAGRA.exe +0x62f8.
    std::array<PicturePointer<Image>, kMostLanguages> languageCaptions_;
    PicturePointer<Image> hundred_;         // CARTAGRA.exe +0x6370: the "1" of 100, narrower than the digits
    PicturePointer<Image> digits_;          // +0x6308: ten of 30 x 32; not there while the system menu is open
    PicturePointer<Image> pageDigits_;      // +0x6260: ten of 32 x 40, the "/" behind them

    Services& services_;
    ExtraRules rules_;
    SlideScreen slide_;  // +0x3b98

    // A colour over everything goes up from nothing (rise) or down from the full (fall): Movies::main() has both in line.
    void rise(Fader<int>& fade, int frames) const;
    void fall(Fader<int>& fade, int frames) const;
    bool busy(Fader<int>& fade) const;

private:
    void fadeOut(int frames);
    void startForGood(bool backToPage);
    void leaveTitle(bool forGood);
    void setUpScript(const SceneCall& call);
    void waitForScene();
    void clearScene();
    void showTitleAgain(int frames);
    // It isn't black, nor on its way: off, or still waiting to begin.
    static bool idle(const Fader<int>& fade);

    bool scenePlaying_ = false;  // +0x5ba1
};

}  // namespace nyan::luca
