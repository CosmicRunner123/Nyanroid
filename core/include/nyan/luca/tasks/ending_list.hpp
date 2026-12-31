#pragma once

// The list of endings behind the title's "extras" (class task::cEndingList, CARTAGRA.exe vtable 0x1404f6198, MAIN 0x1400d0510):
// an ending that has been reached can be played again.
//
// CARTAGRA.exe's page. The class is also in Kanon.exe (0x140486c98), LUNARiA.exe (0x140483c80) and AIR.exe (0x14047edf8), but
// there no task is registered under its name and the table of endings is never filled: their page isn't ported.
// Kanon.exe's of it: 0x1400799e0 (MAIN), 0x14007b6b0, 0x14007b780 (item), 0x14007b970, 0x14007b9f0, 0x14007ba60; 0x14007bc50
// copies the table.
//
// task::cSceneReplay is the same page once more for scenes: Kanon.exe 0x140498e40 (0x1402fb1b0 to 0x1402fd490: MAIN 0x1402fb200,
// item 0x1402fcec0, 0x1402fd0b0, 0x1402fd130, 0x1402fd1a0, destructor 0x1402fd420), LUNARiA.exe 0x140496070, AIR.exe 0x140491208; CARTAGRA.exe hasn't
// the class. Nothing but its constructor and destructor names the object, no task is registered for it, and its table (Kanon.exe
// 0x141650428) is never filled: no player and no script gets there, and it isn't ported.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/extra_look.hpp"

namespace nyan::luca {

class Engine;
class ExeImage;

// An ending, 0xe0 bytes in the exe. The texts are read from the exe.
struct Ending {
    int32_t number = 0;                    // +0x00
    int32_t variable = 0;                  // +0x04: set by the script when it has been reached
    std::string script;                    // +0x08
    std::string label;                     // +0x30: where it begins in the script; empty: at its top
    std::array<std::u16string, kMostLanguages> title;   // +0x58: by language
};
// The endings of a game; empty for all but CARTAGRA.exe (0x1400160e0).
std::vector<Ending> endings(const ExeImage& exe);

class EndingList : public ExtraBase {
public:
    explicit EndingList(Engine& engine);

    void beforeFibers() override;              // 1, 0x1400d0490
    void main() override;                      // 12, 0x1400d0510
    void onStart() override;                   // 14, 0x1400d0480
    void draw(DrawStep step) override;         // 18, 0x1400d1ae0
    void listFiles(FileList& files) override;  // 31, 0x1400d0450
    void onLanguageChange() override;          // 69, 0x1400d04d0
    int total(int group) override;             // 85, 0x1400d1e30
    int unseen(int group) override;            // 86, 0x1400d1e90

private:
    void openPictures();
    void addEndings();
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x1400d1b80
    bool seen(int ending);   // 0x1400d1db0
    bool listBusy() const;   // 0x140031450
    bool closeAsked();
    void playChosen();

    Engine& engine_;
    ExtraLook look_;                        // +0xd70 to +0x38cf
    int left_ = 0;                          // +0x8e98
    ItemSelect list_;                       // +0x8ea0
    ImageList front_;                       // +0xb538
    ImageList captions_;                    // +0x5c10
    PicturePointer<Image> bars_;            // +0xbcb0: two bars, one above the other
    PicturePointer<Image> frame_;           // +0xbce8: the cursor and its light
    PicturePointer<ImageRef> closed_;       // +0xbd20
    PicturePointer<ImageRef> open_;         // +0xbd58
    PicturePointer<ImageRef> cursor_;       // +0xbd90
    PicturePointer<ImageRef> cursorLight_;  // +0xbdc8
    bool shown_ = false;                    // +0xbe00
    // (+0xbe04: the group, always 0. +0xbe08: a fader that MAIN sets and nothing draws with. +0xbea4: how many endings have a
    // script, counted by slot 11 (0x1400d0400); nothing reads it.)
    std::vector<Ending> endings_;           // the exe's global table, 0x140fb4620
    std::u16string unknown_;                // stands for a title not reached yet
};

}  // namespace nyan::luca
