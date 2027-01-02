#pragma once

// The help pages of the options, one per page of the options (class task::cManualHelp; Kanon.exe vtable 0x140484408, object
// 0x140bd23e0; CARTAGRA.exe MAIN 0x140031bd0, LUNARiA.exe 0x140029140, AIR.exe 0x1400279c0). They open from a page of the
// options with its hint for the help, startWithMode(page), and slide in over it.
//
// It is the manual's twin (tasks/manual.hpp): pages that are pictures of the manual's archives, whose names say which language
// and page they are and where the lit links on them lead; a list for each language, of which the current one is seen and the
// others follow it. Only the word at the beginning of the pages' names is another one.
//
// Drawing and what the lists call back is in manual_help_draw.cpp, the rest in manual_help.cpp.

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/manual.hpp"  // ManualName, ManualChapters: the same code in both classes
#include "nyan/luca/tasks/manual_help_draw.hpp"

namespace nyan::luca {

class Engine;

// Where the exes differ. The defaults are Kanon.exe's.
struct ManualHelpRules {
    // The picture with the two buttons that turn the pages, 0 = there are none (CARTAGRA.exe 0x140031b30, whose MAIN sets up
    // none, either). Kanon.exe 0x140027040, LUNARiA.exe 0x140028fb0, AIR.exe 0x140027830.
    int turnPicture = 0xfa78;
    uint64_t turnName = 0;  // ManualRules::arrowName
    int turnX = 8;           // of the first one from the left, of its box below the middle of the page: -turnUp
    int turnFromRight = 0x26;
    int turnUp = 0xf;
    std::array<ItemCut, 2> turnNormal{{{203, 2, 30, 30}, {235, 2, 30, 30}}};
    std::array<ItemCut, 2> turnOver{{{203, 32, 30, 30}, {235, 32, 30, 30}}};
    // The row of marks: how high, what is free beside it, and how wide one is at most.
    int marksHeight = 0x19;
    int marksGap = 0xc;      // Kanon.exe and AIR.exe name none; their list takes these anyway
    int marksWidest = 0x9c;
    // The hints have a colour of their own (LUNARiA.exe 0x1402fd5a0). 0 = the game's.
    uint32_t hintBox = 0;
    // All of ManualRules::hintLook: HarmoniaFHD.exe calls the manual's function, planetarian_SnowGlobe.exe 0x14030cb50 is its double.
    ManualRules::HintLook hintLook = ManualRules::HintLook::Usual;
    // How wide the text of the hint for closing is, 0 = as it comes (LUNARiA.exe 0x1402fd5a0, CARTAGRA.exe 0x140362a20).
    int closeWidth = 0;
};
ManualHelpRules manualHelpRulesFor(LucaGame game);

// The pages and the links on them, as the names of the archives' pictures give them.
struct ManualHelpPages {
    // A picture's name by its id, "" if there is none.
    using Names = std::function<std::string(int id)>;
    struct Link {
        int id = 0;      // of its picture
        int target = 0;  // the page it leads to, from 1 on
    };

    std::array<std::vector<int>, kMostLanguages> ids;       // +0xf8a0: by language and page: the page's picture
    std::array<ManualChapters, kMostLanguages> chapters{};  // +0xf8e8, +0xf960, +0xf9d8

    // `files`: all pictures of the archives. The first part of MAIN, Kanon.exe 0x1400272a9 to 0x14002893e.
    void find(const std::vector<int>& files, int languages, const Names& name);
    // The links of a page of a language that has `count` pages. In Kanon.exe 0x14002a820.
    std::vector<Link> links(size_t language, size_t page, int count, int languages, const Names& name) const;
};

class ManualHelp : public Task {
public:
    explicit ManualHelp(Engine& engine);
    ~ManualHelp() override;

    void main() override;                      // slot 12
    void onStart() override;                   // 14
    void afterFibers() override;               // 15
    void draw(DrawStep step) override;         // 18
    void resetFields() override;               // 26
    void listFiles(FileList& files) override;  // 31
    void onLanguageChange() override;          // 68

private:
    static constexpr size_t kLanguages = kMostLanguages;
    static constexpr int kLinks = 32;                     // of a page
    static constexpr int kSteps = 256;                    // back that are kept
    enum Hint { kCloseHint = 0, kBackHint = 1, kLinkHint = 2 };

    // ---- the parts of MAIN, in their order (manual_help.cpp)
    void setUpHints();
    void findPages();
    void makeLists();
    void addTurnButtons(ItemSelect& list);     // Kanon.exe 0x140300c00
    void startLists();
    void followLanguages();
    bool linkAsked();
    void followLink();
    bool backAsked();
    void goBack();
    bool closeAsked();
    void leave();

    // The links of a page, once it is about to be seen: false if there is nothing to do. Kanon.exe 0x14002a820.
    bool makeLinks(int language, int page);
    // The page that slides in, else the one that is shown. Written out in slot 15 and in MAIN.
    static int pageComing(ItemSelect& list);
    static bool listBusy(const ItemSelect& list);  // 0x140026950
    // A page's cursor goes on one of its items, if there is such a one; the list forgets where it was.
    static void setCursor(ItemSelect::Page& page, int item);
    ItemSelect& listNow();
    ManualHelpPages::Names names() const;

    // ---- what the lists call back (manual_help_draw.cpp)
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    int nextItem(ItemSelect::Page& page, int item, ItemSelect::Direction direction);
    void drawPagePicture(ItemSelect::Page& page);
    void afterList(ItemSelect& list);
    void drawMarks(int current, int count, int x, int y, int boxWidth, int boxHeight, float at, int markWidth);

    Engine& engine_;
    ManualHelpRules rules_;
    ManualHelpDrawRules drawRules_;

    // A step back: the page, and the item under its cursor.
    struct Step {
        int page = 0, item = 0;
    };

    // Kanon.exe's offsets. (Two more rows of hints, +0x24c8 and +0x3030, and two references to pictures, +0xfbb8 and +0xfbf0,
    // are used by nobody. +0x3c08 is a picture of the page, which draw() would show instead if anything ever drew into it.
    // +0xf808 fades 0x1405216d0, the volume while a manual is open, to 0 and back: no sound is marked for it, sound.md.)
    GuideButtons leftHints_;                                      // +0xdf8: no exe gives it a hint
    GuideButtons rightHints_;                                     // +0x1960
    SlideScreen slide_;                                           // +0x3b98
    std::array<std::unique_ptr<ItemSelect>, kLanguages> lists_;   // +0x5ba0, 0x23a0 bytes each
    std::vector<ItemSelect::Where> places_;                       // +0xc680: where the pages stood when it was closed
    bool shown_ = false;                                          // +0xc698
    std::array<int, kLanguages> pageCounts_{};                    // +0xc69c
    ImageList pictures_;                                          // +0xc6a8
    std::vector<PicturePointer<Image>> pagePictures_;             // +0xc930, 0x38 bytes each
    PicturePointer<Image> turnPicture_;                           // +0xdee0
    std::array<std::vector<std::array<int, kLinks>>, kLanguages> links_;  // +0xdf18: by page and item: the page it leads to
    std::array<std::vector<int8_t>, kLanguages> linkCounts_;      // +0xdf60
    std::array<std::vector<bool>, kLanguages> linksMade_;         // +0xdfa8
    std::array<std::array<Step, kSteps>, kLanguages> steps_{};    // +0xdff0; nothing empties it when the page closes
    std::array<int, kLanguages> stepCounts_{};                    // +0xf7f0
    std::array<int, kLanguages> stepEnds_{};                      // +0xf7fc: the same after a link; nobody reads it
    ManualHelpPages found_;                                       // +0xf8a0 to +0xfbb7; the chapters stay when the page closes
    std::array<std::vector<int>, kMostLanguages>& pagePictureIds_ = found_.ids;
    std::array<ManualChapters, kLanguages>& chapters_ = found_.chapters;
};

}  // namespace nyan::luca
