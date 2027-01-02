#pragma once

// The title (class task::cTitleMenu, Kanon.exe vtable 0x14049e7e0, object 0x141693a20): the picture with the game's name and
// the list of what can be done, and everything that opens from it. It also remembers what the player has chosen, for the main
// loop (App), and which page a scene was started from, for the way back (BackToTitle).
//
// What a game's title looks like, its entries and how it appears the first time differ in every exe; that is in a TitleLook
// for each game (title_look.hpp). What the four have in common is here.

#include <cstdint>
#include <memory>
#include <string_view>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class StartEffect;  // start_effect.hpp
class TitleLook;    // title_look.hpp
class TitleMovie;   // title_movie.hpp

class TitleMenu : public Task {
public:
    explicit TitleMenu(Engine& engine);
    ~TitleMenu() override;

    // ---- what others ask and set

    // What has been chosen, a page of the title or the script; the main loop starts it when the title is over, and opens the
    // title again as long as there is nothing (+0x5d58, Kanon.exe 0x141699778). A load and a page's scene set the script.
    FiberTask* chosen = nullptr;
    // The page a scene was started from for good: BackToTitle leads there, and the title opens it by itself (+0x5d60,
    // 0x141699780). It is in every save file.
    Task* pageBehind = nullptr;
    // 0: the title itself is used; 1: something that was opened from it (+0x5d68, 0x141699788).
    int step = 0;
    // The picture under the list has to be drawn again as soon as the page over it covers it (+0x5d6c).
    bool retakeLater = false;
    // The first time since the program was started: the title appears with more effort (+0x5c2c, 0x14169964c).
    bool firstTime = true;
    // The system data are to be written as soon as the title is there (+0x5d50). Nothing in the exes sets it.
    bool savesSystemData = false;
    // The launch parameter for a demonstration: after a quarter of a minute without input the game's movie plays (Kanon.exe
    // 0x140593b42, CARTAGRA.exe 0x1405c1dd5, LUNARiA.exe 0x140599182, AIR.exe 0x14058d5c3). Players have no use for it.
    bool demo = false;

    // Slot 39: the next opening is like the first one, with the cursor at its beginning. Kanon.exe 0x140322a70.
    virtual void forgetPlace();
    // The title's music, whatever the player has heard: pages that have played others call it when they close. Kanon.exe
    // 0x1403231b0, LUNARiA.exe 0x1403222c0, AIR.exe 0x1403237e0, CARTAGRA.exe 0x14038e6e0.
    virtual void playMusic();
    // One of the tracks the title can have, or none (0): what sounds goes in 8 frames, unless it is this one. The choice of the
    // title's music (BGMSelect) uses it, too. Kanon.exe 0x140323280, LUNARiA.exe 0x140322390, AIR.exe 0x1403238a0, CARTAGRA.exe
    // 0x14038e7f0. `delayMs` before it starts: only CARTAGRA.exe has it. AIR.exe's title has a sound in its place, see there.
    virtual void playTrack(int id, int delayMs = 0);
    // Draws itself and keeps that as the picture under what is opened from it. Kanon.exe 0x140322670, CARTAGRA.exe
    // 0x14038da40, LUNARiA.exe 0x140321720, AIR.exe 0x140322ac0.
    virtual void keepPicture();
    // The same after something has changed what is to be seen (a load, the language), without its shaking and its steps.
    // Kanon.exe 0x1403227b0, CARTAGRA.exe 0x14038db90, LUNARiA.exe 0x140321860, AIR.exe 0x140322c00.
    virtual void retakePicture(bool onlyIfPointerChanged);

    // ---- the task's slots
    void init() override;            // 11, Kanon.exe 0x14031d020
    void main() override;            // 12, 0x14031fdc0
    void onStart() override;         // 14, 0x14031fac0
    void beforeFibers() override;    // 1, 0x14031fcb0
    void prepareDraw() override;     // 3, 0x140322340
    void draw(DrawStep step) override;  // 18, 0x1403223b0
    void onEnd() override;           // 25, 0x140322a00
    void listFiles(FileList& files) override;  // 31, 0x14031d6a0
    // 33 and 34 with its pages' files, too: 0x140313180, 0x1403131c0. (AIR.exe and CARTAGRA.exe share them with others.)
    void queueFiles() override;
    void requestFiles() override;
    void writeSave(Bytes& out) override;       // 51, 0x140322ab0
    void readSave(ByteReader& in) override;    // 52, 0x140322b60
    void onBackToTitle() override;             // 67, 0x140322a90
    void onLanguageChange() override;          // 68, 0x140322d30

    // ---- what the look, the start effect and the movie work with
    Engine& engine() const { return engine_; }
    StartEffect& startEffect() { return *startEffect_; }
    TitleLook& look() { return *look_; }
    ItemSelect list;               // +0xdf8
    // KOUSAI_TOSHI.exe has two lists (+0xea0, +0x2480), and the number of the one that is used (+0xd70); the others have no second one.
    std::unique_ptr<ItemSelect> second;
    int listNumber = 0;
    ItemSelect& used() { return listNumber == 1 && second ? *second : list; }
    ItemSelect::Where place;       // +0x3198: of the cursor, when something was opened
    ImageList back;                // +0x31b0: the background and the game's name
    ImageList front;               // +0x3408: over the list
    ImageList menuPictures;        // +0x3660
    bool shown = false;            // +0x5bf8
    bool itemsShown = false;       // +0x5bf9
    // The picture behind everything; the title waits until it is there (+0x5bb0).
    PicturePointer<Image> ground;
    // Lets go of the pictures and of the files. Kanon.exe 0x140322d80.
    void dropParts();
    // The step's drawing goes into a RenderPicture, not into the frame.
    bool drawingRender() const;
    // Its picture stands in for it from now on, and a copy of that is kept, for the list goes on behind the page that opens. In
    // MAIN, before whatever was chosen starts. CARTAGRA.exe (in 0x14038aaa0) waits a frame between the two.
    void standAside(bool waitsAFrame = false);
    // Kanon.exe 0x1400c6040: draws the task into the picture that stands in for it from then on.
    void capture();

private:
    friend class EarlyTitleMenu;  // early_title_menu.hpp: LITBUS_WIN32.exe's
    void open();          // MAIN's first part, step 0
    void useList();       // until something has been chosen
    void leave();
    void comeBack();      // step 1
    void startScenario(const ItemSelect::Choice& choice);
    void addPages();
    void nowCaptured();
    bool captureIsMine() const;

    Engine& engine_;
    std::unique_ptr<TitleLook> look_;
    std::unique_ptr<StartEffect> startEffect_;  // +0x5e10
    std::unique_ptr<TitleMovie> movie_;         // +0x104e0
    RenderPicture own_;                         // +0x3b40: a copy of its own, for when others use the shared one
    uint64_t captured_ = 0;                     // RenderPicture::stamp() of the shared one with this task in it (0x141045fe8)
    Device deviceThen_ = Device::Keys;          // +0x5d70: what the player used when the picture was drawn
    int itemThen_ = 0;                          // +0x5d74: and where the cursor was
    bool voiceMayPlay_ = false;                 // +0xfb10
    bool afterMovie_ = false;                   // +0x5d78 is -1
};

}  // namespace nyan::luca
