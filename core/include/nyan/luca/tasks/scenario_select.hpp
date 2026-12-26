#pragma once

// AIR.exe's choice of the scenario (class task::cScenarioSelect, AIR.exe vtable 0x140495a10, object 0x141736110): the title's
// first entry opens it, and as many of the four parts as the player has reached can be begun from here.
//
// Kanon.exe (0x140313140 to 0x140314ec0, object 0x141683820) and CARTAGRA.exe (0x140379120, 0x14180e210) hold a class of this
// name, too, but no list of tasks gets their objects and nothing but the class itself touches them: a player never sees it
// there. The same goes for SummerPocketsRB.exe by its startup log (not checked in its code). LUNARiA.exe has none.

#include <array>
#include <cstdint>
#include <string>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/page_render.hpp"

namespace nyan::luca {

class Engine;

class ScenarioSelect : public ExtraBase {
public:
    static constexpr int kScenarios = 4;

    explicit ScenarioSelect(Engine& engine);

    void main() override;                      // 12, AIR.exe 0x140312c80
    void beforeFibers() override;              // 1, 0x140312c30
    void onStart() override;                   // 14, 0x140312be0
    void draw(DrawStep step) override;         // 18, 0x1403149e0
    void onEnd() override;                     // 25, 0x140314b60
    void listFiles(FileList& files) override;  // 31, 0x140312ad0

    // How many of the scenarios are there, by the script's variables: the head of main().
    int reached();
    // Where the entries stand and what part of their picture they are, `count` of them being there. The tables of main().
    struct Place {
        int x = 0, y = 0;
        ItemCut normal, over, pressed;
    };
    static Place place(int index, int count, Language language);
    // How faint the other entries are while the chosen one's scenario is about to begin, `left` frames before it does.
    static int fadingAlpha(float left);

    // Its own files and those of its fibers.
    void queueFiles() override;    // 33, 0x140312b60
    void requestFiles() override;  // 34, 0x140312ba0

private:
    void openPictures();
    void addEntries();
    void placeItem(ItemSelect::Item& item, const ItemSelect::Cursor& cursor);  // 0x140314760
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);         // 0x140314b80
    void comeFromScene();
    void opened();
    bool closeAsked();
    void begin();
    void leave();

    Engine& engine_;
    PageRender render_;                 // +0x3c08
    PicturePointer<Image> background_;  // +0x6050
    PicturePointer<Image> front_;       // +0x8db0
    PicturePointer<Image> entries_;     // +0x8de8: the cells of all entries
    ImageList pictures_;                // +0x8eb0
    ImageList itemPictures_;            // +0x9108
    ItemSelect list_;                   // +0x9360
    GuideButtons hints_;                // +0x1960, at the right (the other three rows stay empty)
    ItemSelect::Where last_;            // +0xb810: kept when the page closes; nothing reads it
    bool ready_ = false;                // +0xb824: there is something to draw
    int count_ = 0;                     // +0xb828
    float left_ = 0.0f;                 // +0xb82c: frames until the chosen scenario begins
    bool chosen_ = false;               // +0xb830
    bool busy_ = false;                 // +0xb831: opening or closing
    std::string script_;                // +0xb838: of the chosen one
    AskedFader<int> cover_;             // +0xb870: white over the page
};

}  // namespace nyan::luca
