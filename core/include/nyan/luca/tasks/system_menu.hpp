#pragma once

// The menu of the running story (class task::cSystemMenu, Kanon.exe vtable 0x14049def0, object 0x4e08 bytes; CARTAGRA.exe
// 0x14037cf10 on, LUNARiA.exe 0x140312dd0 on, AIR.exe 0x1403157d0 on): two rows of four big icons over the scenario. Each opens
// another task, and the menu waits behind it until that has closed.
//
// Not ported, because only the developers' switches reach it (launch flag 1, Kanon.exe 0x141034f28, and 0x140583b0c): the pages
// of settings beside the icons, the icons 8 and 9, the hint at the left and DebugScriptValEdit. In Kanon.exe 0x140317dc0 to
// 0x14031a520 and the parts of slots 3 and 12 that belong to them.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/engine_var.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

// KOUSAI_TOSHI.exe 0x140368880: eight icons in a ring, clockwise from the top, and the way out in the middle; each has pictures
// of its own, drawn for the whole screen.
namespace ring {
constexpr int kIcons = 8;  // the ninth item is the middle
// Does the pointer touch this icon? The corners of each are written in the code. 0x14036bd80.
bool touches(int icon, Point at);
// Where a key moves the cursor: `now` is the icon (-1 none, 8 the middle); `repeated` and `held` are Keys::repeated and held
// without what is used. 0x14036c230.
int byKeys(int now, uint64_t repeated, uint64_t held);
// The icon the stick points at, or `now` while it is near the middle; both ways from -1 to 1. 0x14036bfe0.
int byStick(int now, float x, float y);
}  // namespace ring

// Where the exes differ. The defaults are Kanon.exe's, and AIR.exe's but for `keepsAfterScene`.
struct SystemMenuRules {
    static constexpr size_t kMostIcons = 9;
    // ---- the two pictures: by number, or where the exe has their names (only good for the build that was read)
    int background = 64395;  // Kanon.exe 0x1403152dc, LUNARiA.exe 65000 (plain white)
    int icons = 64396;       // Kanon.exe 0x1403155e4, LUNARiA.exe 64394
    int iconsOther = 0;      // guess, SummerPocketsRB.exe: the same with English words, for every language but the first
    uint64_t backgroundName = 0, iconsName = 0;  // CARTAGRA.exe 0x14037d389, 0x14037d7d4
    // The background is made as large as the screen, in this colour: alpha, red, green, blue.
    bool backgroundFills = false;
    std::array<int, 4> backgroundColour{255, 255, 255, 255};
    bool backgroundAdds = false;    // it is added to the scene (planetarian_SnowGlobe.exe 0x140325990: its mode is 2)
    bool backgroundShades = false;  // and two shades lie under it (planetarian_SnowGlobe.exe 0x14032cad0)
    int secondBackground = 0;       // KOUSAI_TOSHI.exe +0x1030: a picture over the first
    int backgroundAlpha = 0xeb;  // what it is drawn with: Kanon.exe 0x14031ab30, AIR.exe 0x14031b330; the others 0xff

    // ---- the icons: cells of one picture
    bool chapterSelect = false;  // LUNARiA.exe: a ninth one behind "load"
    bool ring = false;           // KOUSAI_TOSHI.exe: see above; then only `greyAlpha`, `look` and `icons` of this part count
    std::array<int, 2> rowX{};   // not 0: where each row begins, instead of in the middle
    // An icon behind "load" for this page (LOOPERS.exe: the chapters, SummerPocketsRB.exe: the records). Not there: it can't be chosen.
    const char* third = nullptr;
    int cellWidth = 230, cellHeight = 200;  // Kanon.exe 0x140314780
    int firstRow = 4;                       // icons in the first row; the others are in the second
    std::array<int, 2> rowWidth{980, 980};  // of each row, to put it in the middle
    int stepX = 250, stepY = 210;           // from one to the next
    int top = 100;                          // of the first row
    // Where the icons' own cells begin in the picture, by row; false: the second row goes on in the first one's.
    std::array<int, 2> cellY{0, 0};
    bool rowsHaveCells = false;
    std::array<int, kMostIcons> columns{};  // or the column of each icon's cell, if the last one isn't 0
    int exitColumn = 7;
    bool hasOver = true;         // a picture of its own under the cursor, one cell below
    int overBelow = 0;           // or so far below, if it isn't 0
    int pressedBelow = 400;      // the light, or what lies over the icon: so far below its own cell
    // The way out leads back to a page of the title.
    ItemCut toPage{920, 400, 230, 200}, toPageOver{}, toPagePressed{920, 600, 230, 200};
    int greyAlpha = 128;         // of an icon that can't be chosen
    enum class Look {
        Light,         // Kanon.exe 0x14031b810, AIR.exe 0x14031c060
        Glow,          // CARTAGRA.exe 0x140383ca0
        FrameOfLight,  // LUNARiA.exe 0x140316020
        Over,          // HarmoniaFHD.exe 0x140302c60
        PlainGlow,     // planetarian_SnowGlobe.exe 0x14032dab0, KOUSAI_TOSHI.exe 0x1403700c0
    } look = Look::Light;

    // ---- the rest
    bool greyHints = false;  // the hint is dark grey with white letters (CARTAGRA.exe, LUNARiA.exe)
    std::array<uint32_t, 2> hintGround{0xff3c3c3c, 0xff3c3c3c};  // or these colours in place of the grey
    uint32_t hintText = 0xffffffff, hintGreyText = 0x50ffffff;
    bool hintWidest = false;  // as wide in every language as in the widest (HarmoniaFHD.exe 0x1402fc450)
    // Where the exe has the three texts of the hint that closes the menu; 0 = the ones that the exe's pages share.
    std::array<uint64_t, kMostLanguages> closeText{};
    // The frame for a save's picture is kept when the scene is done (slot 20), not after a screen capture (slot 17).
    bool keepsAfterScene = false;
    // Or at once when the menu begins (HarmoniaFHD.exe 0x1402fc450), and without waiting a frame when it is taken anew.
    bool keepsAtOnce = false;
    int waitAfterTouch = 20;  // the list's: kUnset in HarmoniaFHD.exe, 0x140026200
    // Skipping, going back and the swipes end when the menu opens, not when it closes (CARTAGRA.exe 0x1400edda0).
    bool stopsRunningAtStart = false;
    EngineVar noTitleVariable;    // a script variable that switches the way to the title off (26045: CARTAGRA.exe, and by its scripts SummerPocketsRB.exe)
    int moveSound = 4;           // of the cursor (CARTAGRA.exe 0x140383c30: 11)
};
SystemMenuRules systemMenuRulesFor(LucaGame game);

// How strong the pictures of an icon are drawn: the icon (or its picture under the cursor), what lies over it there, and the
// frame around it (LUNARiA.exe). `alpha`: the icon's own, of the two faders the one that counts; `pageAlpha`: Page::drawnAlpha;
// `strength`: the menu's. Kanon.exe 0x14031b810, AIR.exe 0x14031c060, CARTAGRA.exe 0x140383ca0, LUNARiA.exe 0x140316020.
struct EntryAlphas {
    int icon = 0, over = 0, frame = 0;
};
inline EntryAlphas entryAlphas(SystemMenuRules::Look look, int alpha, int pageAlpha, int strength, int glow, bool atCursor, bool canBeChosen) {
    const int own = (alpha * pageAlpha) / 0xff;
    EntryAlphas out;
    out.icon = look == SystemMenuRules::Look::Light || look == SystemMenuRules::Look::Over ? own : (strength * own) / 0xff;
    if (!atCursor) return out;
    switch (look) {
        case SystemMenuRules::Look::Light:  // strongest where the glow is weakest
            out.over = static_cast<int>(static_cast<float>(0xff - glow) / 255.0f * 192.0f);
            if (!canBeChosen) out.over /= 3;
            break;
        case SystemMenuRules::Look::Glow: out.over = (glow * own) / 0xff; break;
        case SystemMenuRules::Look::FrameOfLight:
            out.over = (strength * (canBeChosen ? 0xff : 0x50)) / 0xff;
            out.frame = (strength * glow) / 0xff;
            if (!canBeChosen) out.frame = static_cast<int>(static_cast<float>(out.frame) / 3.5f);
            break;
        case SystemMenuRules::Look::Over: out.over = (glow * 100) / 0xff + (own * 0x9b) / 0xff; break;
        case SystemMenuRules::Look::PlainGlow:
            out.over = (strength * glow) / 0xff;
            if (!canBeChosen) out.over = static_cast<int>(static_cast<float>(out.over) / 3.5f);
            break;
    }
    return out;
}

class SystemMenu : public Task {
public:
    enum class Entry : uint8_t { Save, Load, ChapterSelect, Options, Title, QuickSave, QuickLoad, Manual, Exit, Close };

    explicit SystemMenu(Engine& engine);

    // Set by the message window right before it opens the menu, for this once: nothing can be saved from it, and no frame is
    // kept for a save's picture. CARTAGRA.exe +0x4d89 (written by 0x140233fb0); the others have no such field.
    bool withoutSaving = false;

    // Not in the exes, for the program around the engine: opens with this page of its own already open, and goes when that has
    // closed.
    void startWith(Task& page);

    // Slots 39 and 40: the cursor is on the first icon when the menu opens again. Kanon.exe 0x14031acb0, CARTAGRA.exe
    // 0x140383100, LUNARiA.exe 0x1403194e0, AIR.exe 0x14031b520.
    virtual void forgetPlace();
    // ---- wanted by others (OptionsMenu::main, Kanon.exe 0x14030351e and 0x140303814; CARTAGRA.exe 0x140365b7a): the options
    // close or are pulled away, and the menu's list gets its cursor back. With a mouse (0x141034ba8 == 2) it is on no icon
    // (0x140235a80). Else it is on the one that was chosen: the list's `chosen`, or an empty Choice while the list runs
    // (0x1400795b0); if that item is one of the shown page's, the page's cursor.item is it and the list's last.item is -1.
    virtual void cursorAfterOptions();
    // ---- wanted by others (SaveLoad, Kanon.exe 0x1401c6d10 and 0x1401ca390): the save page does the same when it closes, and
    // after a quick save it slides the menu away and ends it (0x1416920c0); it keeps the frame anew after a change of
    // language (0x141693a10).
    SlideScreen& slide() { return slide_; }
    // It is on the screen and doesn't slide. Kanon.exe 0x1401758f0, CARTAGRA.exe 0x140023980 | the texts (FontStore::logMoves).
    bool atRest() const {
        return startedWithParents() && (!usesPhases || phase() == Phase::Run) && shown_ && slide_.state == SlideScreen::Resting;
    }
    bool& retakeAsked() { return retakeScreen_; }
    // The save page slides out after a save: the menu under it isn't drawn any more (0x141692130 = 0, Kanon.exe 0x1401ca720).
    void hideAtOnce() { shown_ = false; }
    // The quick save was deleted while the menu is open: the sixth item of the list's page can't be used any more (its +0x2a1
    // = 0; Kanon.exe 0x1401c8d2b on). Nothing if the page has no more than five.
    virtual void quickSaveGone();

    void init() override;           // 11, Kanon.exe 0x140314f00
    void main() override;           // 12, Kanon.exe 0x140315270
    void onStart() override;        // 14, Kanon.exe 0x1403151a0
    void afterCapture() override;   // 17, Kanon.exe 0x14031aaa0
    void draw(DrawStep step) override;  // 18, Kanon.exe 0x14031ab30
    void afterScene() override;     // 20, CARTAGRA.exe 0x140382e70, LUNARiA.exe 0x1403192c0, AIR.exe 0x14031b2a0
    void onEnd() override;          // 25, Kanon.exe 0x14031abc0
    void resetFields() override;    // 26, Kanon.exe 0x14031ac00
    void onLanguageChange() override { retakeScreen_ = true; }  // 68, Kanon.exe 0x140315260

private:
    void openPictures();
    void addHints();
    void addEntries();
    void addRing();
    void drawShades();
    void switchEntriesOff(ItemSelect::Page& page);
    void drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void keepFrame();
    void playOpenSound();
    // One frame of the open menu; false: it closes.
    bool frame();
    bool closeAsked();
    void openChosen();
    void retakeScreen();
    void leave();

protected:  // LITBUS_WIN32.exe's own menu uses these: early_system_menu.hpp
    Engine& engine_;
    ImageList pictures_;             // +0xdf8
    SlideScreen slide_;              // +0x34b0
    bool shown_ = false;             // +0x3520
    GuideButtons hints_;             // +0x4090, at the right; the one at the left (+0x3528) is the developers'
    Task* startsWith_ = nullptr;     // startWith()

private:
    SystemMenuRules rules_;
    std::vector<Entry> entries_;     // in the order of the icons
    PicturePointer<Image> background_;  // +0x1050
    PicturePointer<Image> second_;      // KOUSAI_TOSHI.exe +0x1000
    PicturePointer<Image> icons_;    // +0x1088
    ItemSelect list_;                // +0x10f8
    std::vector<ItemSelect::Where> places_;  // +0x3498: where the list was when the menu was closed
    Task* opened_ = nullptr;         // +0x4bf8
    bool takeScreen_ = false;        // +0x4c00: the frame on show is kept for a save's picture
    AskedFader<int> strength_;       // +0x4d58
    bool closes_ = false;            // KOUSAI_TOSHI.exe: the middle of the ring was chosen
    bool retakeScreen_ = false;      // +0x4e00: the same, drawn anew without the menu
};

}  // namespace nyan::luca
