#pragma once

// The game's manual (class task::cManual; Kanon.exe vtable 0x14048e9d8, CARTAGRA.exe 0x1404fe858, LUNARiA.exe 0x14048ba20,
// AIR.exe 0x140486d30). It opens from the title, the system menu, the message window's key and the question of ClearSave.
//
// The pages are pictures of MANUAL.PAK, whose names say everything: "[deck_][language]MANUAL<page>[_LINKTO_<place>_<page>]".
// A page has one picture of its own; the ones with LINKTO that follow it are the lit forms of its links to other pages. The
// first page is the table of contents: where its links lead is where the chapters begin.
//
// The three languages each have a list with all pages. Only the one of the current language is seen, the others follow it: a
// language may need more pages for the same text, so the place is worked out chapter by chapter.

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

// Where the exes differ. The defaults are Kanon.exe's.
struct ManualRules {
    int arrows = 0xfa78;  // the picture with the two buttons that turn the pages (slot 14)

    // ---- the hints and the marks between them
    int markHeight = 0x19;
    int markGap = 0x0c, markWidest = 0x9c;  // Kanon.exe and AIR.exe give none: the list takes these anyway
    // The hints have colours and widths of their own (LUNARiA.exe 0x1402fdef0, CARTAGRA.exe 0x140362e90).
    // HarmoniaFHD.exe 0x1402e7290, planetarian_SnowGlobe.exe 0x14030d7a0, KOUSAI_TOSHI.exe 0x1403517b0.
    enum class HintLook { Usual, Lunaria, Cartagra, Harmonia, SnowGlobe, Kousai } hintLook = HintLook::Usual;

    // The two buttons that turn the pages, only with `arrows` (Kanon.exe 0x1403013f0, LUNARiA.exe 0x1402fe450): how far they
    // stand from the sides of the screen, how far above its middle, and their pictures: plain, under the pointer.
    int arrowLeft = 8, arrowRight = 0x26, arrowUp = 0xf;
    std::array<ItemCut, 2> arrowPlain{{{203, 2, 30, 30}, {235, 2, 30, 30}}};
    std::array<ItemCut, 2> arrowOver{{{203, 32, 30, 30}, {235, 32, 30, 30}}};
    // The second button has a picture of its own, both are shown whole. KOUSAI_TOSHI.exe 0x140351f30.
    int arrowSecond = 0;
    // The two are parts of the settings' sheet, which has a name by the screen's width (this address in the exe), and half
    // transparent while no pointer is on them. planetarian_SnowGlobe.exe 0x14030dd60, 0x14030d6c0.
    uint64_t arrowName = 0;

    // ---- opening and closing
    // Skipping ends when it opens, unless the system menu is its parent (CARTAGRA.exe 0x140222690).
    bool stopsSkipping = false;
    // The key for the next language also works while a list moves. HarmoniaFHD.exe 0x1401bb9f0.
    bool languageKeyAlways = false;

    // ---- drawing
    // Going past the first or the last item with a key hides the mouse cursor (not in LUNARiA.exe 0x14002f200).
    bool wrapHidesMouse = true;
    // A key down with the cursor on no item, wherever it was, goes to the first one (CARTAGRA.exe 0x140227130).
    bool downFromNoneIsFirst = false;
    // After a list a dark band is drawn where the row of hints stands (CARTAGRA.exe 0x140038450, LUNARiA.exe 0x1401c2310).
    bool bandBehindHints = false;
    uint32_t band = 0x80000000;
    // The row of marks (Kanon.exe 0x140301010, CARTAGRA.exe 0x140363170, LUNARiA.exe 0x1402fe120, AIR.exe 0x140300010).
    enum class MarkLook {
        Usual,
        Ring,    // a faint ring around the box behind all. planetarian_SnowGlobe.exe 0x14030d980
        Shadow,  // three lines around it, no round corners, a number for the first, the last and every fifth. KOUSAI_TOSHI.exe 0x140351a80
    } markLook = MarkLook::Usual;
    int marksDown = 8;                  // the whole row stands so much lower
    uint32_t marksTrack = 0x50fa9100;   // the box behind all marks
    uint32_t marksThumb = 0xfffa9100;   // the box of the page that is shown
    uint32_t markShown = 0xffffffff;    // its number or dot
    uint32_t mark = 0xffff5f00;         // the others
};
ManualRules manualRulesFor(LucaGame game);
// The sheet with the buttons that turn the pages: `picture`, or the one with the name at `name`. 0: none.
int manualArrowSheet(const Engine& engine, int picture, uint64_t name, int width);
// Whether the pointer rests on a button or a finger holds it. planetarian_SnowGlobe.exe 0x14030d6c0.
void drawFaintTurnButton(const Engine& engine, ItemSelect::Item& button);

// What a picture's name says. Kanon.exe 0x1401c0a80 and 0x1401c40f0 have it written out five times.
struct ManualName {
    // The number as the exe reads one: a "-" or "+", digits; 0 if there is none. `at` goes behind it. Kanon.exe 0x1400c2610.
    static int number(std::string_view name, size_t& at);
    // `text` stands at `at`, whatever the case of its letters: `at` goes behind it.
    static bool take(std::string_view name, size_t& at, std::string_view text);

    // A page's own picture: its language and its number, from 1 on. False if it is something else.
    // `languages`: how many the game has. With five FR_ is the third and ZT_ the last one.
    static bool page(std::string_view name, int languages, int& language, int& number);
    // What stands in front of the names of a language.
    static std::string_view prefix(int languages, int language);
    // A link to a page: its place, which is the number of a chapter if it is on the first page, and the page it leads to, from 1 on.
    // `ofFirstPage`: only one that stands on page "01" counts, and it may lack its language.
    static bool link(std::string_view name, int languages, int language, bool ofFirstPage, int& place, int& target);
};

// Where the chapters of a language begin (this+0xf8e8 to +0xfbb7 of Kanon.exe).
struct ManualChapters {
    static constexpr int kChapters = 10, kPages = 40;  // as much as the exe has room for
    std::array<int, kChapters> starts{};  // +0xf8e8: the first page (from 0 on) of each; the last one is an end
    std::array<int, kChapters> counts{};  // +0xf960: their pages
    std::array<int, kPages> ofPage{};     // +0xf9d8

    // `last`: the highest number of a chapter that was found, whose starts are filled in; `pages`: how many there are.
    // Kanon.exe 0x1401c0a80, at 0x1401c21f5.
    void finish(int last, int pages);
    // The page of `other` that goes with page `page` of this one; -1: it stays where it is. In Kanon.exe 0x1401c0a80, at 0x1401c2a5c.
    int same(int page, const ManualChapters& other) const;
};

class Manual : public Task {
public:
    explicit Manual(Engine& engine);
    ~Manual() override;

    void beforeFibers() override;      // slot 1
    void main() override;              // 12
    void onStart() override;           // 14
    void afterFibers() override;       // 15
    void draw(DrawStep step) override;  // 18
    void resetFields() override;       // 26
    void listFiles(FileList& files) override;  // 31
    void onLanguageChange() override;  // 68

private:
    static constexpr int kLanguages = static_cast<int>(kMostLanguages);
    static constexpr int kHintBack = 1, kHintLink = 2, kHintClose = 0;
    static constexpr int kLinks = 32;     // of a page
    static constexpr int kHistory = 256;  // steps back that are kept

    // ---- parts of MAIN
    void setUpHints();
    void findPages();
    void findChapters();
    void setUpLists();
    void addTurnButtons(ItemSelect& list);
    void followLanguages();
    bool linkAsked();
    bool followLink();
    bool goBack();
    bool closeAsked();
    void setCursor(ItemSelect& list, int page, int item);
    void putCursorBack();  // of the menu it was opened from
    void leave();

    // Makes the links of a page once it is about to be seen; false if they are there. Kanon.exe 0x1401c40f0.
    bool openPage(int language, int page);
    // The page that is shown or sliding in. Written out in slot 15 and in MAIN.
    static int pageComing(ItemSelect& list);
    static bool listBusy(const ItemSelect& list);  // 0x140026950

    int languageNow() const;
    ItemSelect& listNow();

    // ---- what the lists call back
    void drawLink(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    int nextItem(ItemSelect::Page& page, int item, ItemSelect::Direction direction);
    void drawPagePicture(ItemSelect::Page& page);
    void afterList();
    void drawMarks(int current, int count, int x, int y, int boxWidth, int boxHeight, float at, int markWidth);

    Engine& engine_;
    ManualRules rules_;

    // A step back: the page and the item under its cursor.
    struct Step {
        int page = 0, item = 0;
    };

    // Kanon.exe's offsets.
    GuideButtons leftHints_;                             // +0xdf8
    GuideButtons rightHints_;                            // +0x1960
    SlideScreen slide_;                                  // +0x3b98
    std::array<std::unique_ptr<ItemSelect>, kLanguages> lists_;  // +0x5ba0, 0x23a0 bytes each
    std::vector<ItemSelect::Where> places_;              // +0xc680: where the pages stood when it was closed
    bool shown_ = false;                                 // +0xc698
    std::array<int, kLanguages> pageCounts_{};           // +0xc69c
    ImageList images_;                                   // +0xc6a8
    std::vector<PicturePointer<Image>> pagePictures_;    // +0xc900
    PicturePointer<Image> arrows_, arrowSecond_;         // +0xdee0; the second only in KOUSAI_TOSHI.exe, +0xd3d8
    std::array<std::vector<std::array<int, kLinks>>, kLanguages> links_;  // +0xdf18: by page and item: the page they lead to
    std::array<std::vector<int8_t>, kLanguages> linkCounts_;  // +0xdf60
    std::array<std::vector<bool>, kLanguages> opened_;        // +0xdfa8
    std::array<std::array<Step, kHistory>, kLanguages> history_{};  // +0xdff0
    std::array<int, kLanguages> steps_{};                // +0xf7f0 (the copy at +0xf7fc is only written)
    std::array<std::vector<int>, kLanguages> pageIds_;   // +0xf8a0
    std::array<ManualChapters, kLanguages> chapters_;    // +0xf8e8
    // +0xf808, +0xf898: a fader and the old value of 0x1405216d0, how loud sounds are that are marked for it while a manual
    // is open. No sound of any exe is (sound.md), so it is not ported.
};

}  // namespace nyan::luca
