#pragma once

// What makes one game's title its own: pictures, entries, music, how it appears, how it goes over into the scenario. In the
// exes this is written out in the functions of TitleMenu and its StartEffect; here the places where they differ are methods,
// and each game has a class for them (title_look_<game>.cpp). What the methods do by themselves is what most games do.

#include <memory>
#include <vector>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class SaveReader;  // save_stream.hpp
class SaveWriter;
class StartEffect;
class TitleMenu;

class TitleLook {
public:
    explicit TitleLook(TitleMenu& title);
    virtual ~TitleLook() = default;
    TitleLook(const TitleLook&) = delete;
    TitleLook& operator=(const TitleLook&) = delete;

    // ---- the title's slots
    virtual void listFiles(FileList& files) = 0;  // part of slot 31
    virtual void reset() {}                       // in slot 14: a new opening of the title
    virtual void beforeFibers() {}                // in slot 1, behind the key for the language
    virtual void prepareDraw() {}                 // in slot 3, unless the scenario runs
    virtual void draw() = 0;                      // in slot 18: everything
    virtual void ended() {}                       // slot 26
    // The items and pictures of the language that is used now; the title asks for it before every drawing.
    virtual void applyLanguage() {}

    // ---- music
    virtual int music() = 0;
    // What pages that have played others leave behind (TitleMenu::playMusic()).
    virtual int musicAfterPages() { return music(); }
    // When the title is opened, before anything is seen.
    virtual void startMusic();
    virtual float volumeOf(int /*track*/) const { return 1.0f; }
    // TitleMenu::playTrack(): true if the game has something else than music there and has played it.
    virtual bool playsItself(int /*track*/) { return false; }

    // ---- where the cursor was: TitleMenu::place. (CARTAGRA.exe keeps the places of all pages.)
    virtual void keepPlace();
    virtual void forgetPlace();
    virtual void setPlace(int page, int item);
    // The same in a save whose scene was started from a page of the title: the page of the list, and its item.
    virtual void writePlace(SaveWriter& out);
    virtual void readPlace(SaveReader& in);

    // ---- the opening, in MAIN's order
    virtual void mainBegins() {}
    virtual void beginning() {}   // before StartEffect starts
    // Opens the pictures, fills the list. Also after everything that has covered the title.
    virtual void layOut() = 0;
    virtual void laidOut() {}     // right behind the first time
    // The screen shows one colour behind the title, which StartEffect lets appear now.
    virtual void coverReady();
    virtual void opened();        // the screen is there, and StartEffect goes on
    // MAIN of StartEffect.
    virtual void appear(StartEffect& effect) = 0;
    virtual void effectStarts(StartEffect&) {}     // its slot 14
    virtual void stepEffect(StartEffect&) {}       // its slot 1
    virtual void prepareEffect(StartEffect&) {}    // its slot 3
    virtual void drawEffect(StartEffect& effect);  // its slot 18, the scene's step
    virtual void effectEnds(StartEffect&) {}       // its slot 25
    // While StartEffect works nothing can be chosen, once a frame; and from then on.
    virtual void effectRuns();
    virtual void effectIsOver() {}

    // ---- the choice
    // Something was chosen; the list waits before it says so.
    virtual void deciding() {}
    // The title makes room for what was chosen: keeps its picture and isn't drawn any more.
    virtual void makeRoom(const ItemSelect::Choice& choice);
    // The list has nothing more to wait for. false: what was chosen only turned it, and the title goes on.
    virtual bool leavesFor(const ItemSelect::Choice& /*choice*/) { return true; }
    // A page has just been started.
    virtual void pageOpened(const Task& /*page*/) {}
    // MAIN stands behind the page that was opened, and will wait until it is closed.
    virtual void pageSlidesIn(FiberTask& /*page*/) {}
    // Everything goes dark, or white, and the music out; the scenario begins behind it. Waits until that is done.
    virtual void leaveForScenario() = 0;
    // The colour a scenario begins with if the entry doesn't say another one: a picture number, 65000 white, 65001 black.
    virtual int startColour() const { return kBlack; }
    // The script has just been put at its beginning; it runs from the next frame on.
    virtual void scenarioStarted(const ItemSelect::Choice& /*choice*/) {}

    static void colourFadeOff(Fader<int>& fade);

    static constexpr int kWhite = 65000;  // pictures of one colour, made by the engine
    static constexpr int kBlack = 65001;

protected:
    // A picture the running task waits for: it has one, it is to be seen, and it still fades. (The exes ask for the fader's
    // length alone, so a picture that waits before it appears counts, too.)
    static bool fading(const Image* image);
    // An entry of the list with all its looks cut from one sheet. Kanon.exe 0x14031bbf0 and 0x14031bf60, LUNARiA.exe
    // 0x14031a550.
    struct Entry {
        Task* task = nullptr;       // what it opens
        int value = kUnset;         // what that is started with
        std::u16string text;        // the scenario's script
        int x = 0, y = 0;
        ItemCut normal, over, pressed;
    };
    ItemSelect::Item& add(ItemSelect::Page& page, const Image* sheet, const Entry& entry);
    // The script a new game begins with: the first one of the archive (Kanon.exe 0x1400cf050 with 1).
    std::u16string firstScript() const;
    int32_t variable(int32_t number) const;

    // The colour fades over everything go away as they are, but one that still waits to rise stays (as BackToTitle does it).
    void colourFadesOff();
    // A finger, or the button of the mouse, is held on a button beside the pages. Kanon.exe 0x1402a53b0, 0x1402a6ac0.
    bool underFinger(const ItemSelect::Item& button) const;
    void yield() const;

    TitleMenu& title_;
    Engine& engine_;
};

std::unique_ptr<TitleLook> kanonTitleLook(TitleMenu& title);
std::unique_ptr<TitleLook> cartagraTitleLook(TitleMenu& title);
std::unique_ptr<TitleLook> lunariaTitleLook(TitleMenu& title);
std::unique_ptr<TitleLook> airTitleLook(TitleMenu& title);
std::unique_ptr<TitleLook> planetTitleLook(TitleMenu& title);
std::unique_ptr<TitleLook> harmoniaTitleLook(TitleMenu& title);
std::unique_ptr<TitleLook> kousaiTitleLook(TitleMenu& title);
// Put together from the title pictures in the archives and Kanon.exe's steps (title_look_data.cpp): these exes can't be read.
std::unique_ptr<TitleLook> loopersTitleLook(TitleMenu& title);
std::unique_ptr<TitleLook> summerPocketsTitleLook(TitleMenu& title);
std::unique_ptr<TitleLook> titleLookFor(TitleMenu& title);  // Kanon.exe's for an unknown game

}  // namespace nyan::luca
