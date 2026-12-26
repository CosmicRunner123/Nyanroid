#pragma once

// The gallery of the pictures the player has seen (class task::cCGGallery, Kanon.exe vtable 0x140486918, object 0x140efd5d0,
// 0x11040 bytes; CARTAGRA.exe vtable 0x1404f59f0, LUNARiA.exe 0x1404838f8, AIR.exe 0x14047ea70). A page of the title's
// extras with two levels: the tabs of the table's pages (`_cggallery`, params.hpp) and, one screen lower, the thumbnails of
// the chosen page. A thumbnail opens the viewer, which shows the pictures of the slot one after the other; a picture larger
// than the screen is moved about with the task's own EvScroll. From the thumbnails the choice of the music (task::BGMSelect)
// can be opened.
//
// Addresses without a name are Kanon.exe's. The file is shared by two agents: cg_gallery.cpp has 0x14006d310 to
// 0x140072910 (INIT, the slots 1, 14 and 31, MAIN and the viewer), cg_gallery_draw.cpp the rest of the class (0x140072910 to
// 0x1400787e0).

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/page_render.hpp"

namespace nyan::luca {

class Engine;
class ImageRef;

// What only the exe holds, by address in the player's exe, and where the exes differ. Filled per game in
// cgGalleryRulesFor() (cg_gallery.cpp); 0 = this build has none.
struct CGGalleryRules {
    // The formats of picture names, each with one number: the screen's width (0x14006d5c0, 0x14006dec0).
    uint64_t patternBlackName = 0;  // 0x140486728
    uint64_t patternWhiteName = 0;  // 0x140486740
    uint64_t markSidewaysName = 0;  // 0x140486758: the sign of a picture that scrolls sideways
    uint64_t markUpDownName = 0;    // 0x140486780
    // The formats of the thumbnails' names: tab, slot; and tab, slot, number in the slot (0x14006dec0).
    uint64_t thumbName = 0;
    uint64_t thumbOfSetName = 0;
    // A name a slot's first seen picture is compared with in 0x14006dec0 at 0x14006f6a0 (Kanon.exe only).
    uint64_t specialPictureName = 0;
    int trophy = 12;         // given when everything has been seen (0x14006eba0)
    int trophyPercent = 100;
};
CGGalleryRules cgGalleryRulesFor(const Services& services);

class CGGallery : public ExtraBase {
public:
    static constexpr int kMaxPages = 32;    // +0x10f34 and +0x10fb4 have room for as many
    static constexpr int kMaxThumbs = 240;  // +0x9898 to +0xcd18
    static constexpr int kColumns = 4, kRows = 3;

    explicit CGGallery(Engine& engine);
    ~CGGallery() override;                     // 0, 0x14006d310 (0x14006c890)

    // ---- slots, cg_gallery.cpp
    void beforeFibers() override;              // 1, 0x14006de30
    void init() override;                      // 11, 0x14006d350
    void main() override;                      // 12, 0x14006dec0
    void onStart() override;                   // 14, 0x14006db20
    void listFiles(FileList& files) override;  // 31, 0x14006d5c0
    // ---- slots, cg_gallery_draw.cpp
    void prepareDraw() override;               // 3, 0x1400747a0
    void draw(DrawStep step) override;         // 18, 0x140074950
    void resetFields() override;               // 26, 0x1400762e0
    void writeConfig(Bytes& out) override;     // 62, 0x1400762f0
    int total(int group) override;             // 83, 0x140076470: of a tab, -1 = of all
    int unseen(int group) override;            // 84, 0x140076520

    // ---- the table, as the exe's small functions read it. Static, so that they can be checked alone.
    // How many pictures a slot has: 1, or those of its set; 0 for a slot that isn't there or a page that doesn't count
    // (0x14001f130, written out in INIT and START).
    static int picturesOf(const CgGallery& table, int page, int slot);
    // The same for a whole page. The loop of INIT, 0x14006d350.
    static int picturesOfPage(const CgGallery& table, int page);

    // The picture has been seen: its CG number is one, and the system data has its flag (0x1400cf9c0 with 2, 0x14015da70).
    bool seen(int picture) const;
    // Of the pictures of a page, how many haven't been seen. The loop of START, 0x14006db20.
    int unseenOfPage(int page) const;

    // ---- wanted by others
    // (nothing yet)

private:
    // ---- cg_gallery.cpp
    void openPictures();       // the head of MAIN, to 0x14006eb8d
    void addHints();           // 0x14006e9b0 to 0x14006eb60
    void giveTrophy();         // 0x14006eb8d
    void restoreTab();         // the tab under the cursor is the one that was left; written out three times in MAIN
    // The level of the tabs, one frame after the other. False: the page closes (pulled away or left).
    bool chooseTab();          // 0x14006ec10 to 0x14006ef80
    void openTab();            // 0x14006ecdf: the thumbnails of the chosen tab come up from below
    void addThumbs();          // 0x14006f0e9 to 0x14006fb00
    // The level of the thumbnails. False: the page was pulled away; true: back to the tabs.
    bool chooseThumb();        // 0x14006fd30 to 0x1400707a0
    void backToTabs();         // 0x1400707a6
    void chooseMusic();        // 0x1400702bc and 0x14006ee8f: BGMSelect, and the wait for it
    bool musicAsked(GuideButtons& left, GuideButtons& right);
    bool backAsked(GuideButtons& first, GuideButtons* second);
    std::string thumbName(int tab, int slot, int number) const;
    // The viewer: the pictures of a thumbnail, until the player leaves. True: the page was pulled away meanwhile.
    bool view(int tab);        // 0x140070a10

    // ---- cg_gallery_draw.cpp (declared here because MAIN calls them)
    void keepMusic();                  // 0x140076310: the music of the page, or the one chosen in BGMSelect, plays
    void showTab(int tab);             // 0x140075040
    bool tabReady(int tab);            // 0x140075530: false = come again in the next frame
    void drawThumb(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x140075ab0, bound in 0x14006fa60
    void drawTab(ItemSelect::Item& item, ItemSelect::Cursor& cursor);    // the lambda of 0x14007d140
    void thumbFrame(ItemSelect::Item& item);  // the lambda 0x1400787c0 set as the thumbnails' Item::onFrame

    Engine& engine_;
    CGGalleryRules galleryRules_;

    // ---- what the exe's cExtraBase holds and this page uses
    std::array<GuideButtons, 4> hints_;        // +0xdf8, +0x1960, +0x24c8, +0x3030: left and right for the tabs, then for the thumbnails
    PageRender render_;                        // +0x3c08
    ImageList basePictures_;                   // +0x5ba8
    PicturePointer<Image> back_;               // +0x5e00: picture 60007
    PicturePointer<Image> backBelow_;          // +0x5e38: the same one screen lower, behind the thumbnails
    PicturePointer<Image> frame_;              // +0x6180: picture 60008 of the pages' common look (0x14007be70)
    PicturePointer<Image> tabCells_;           // +0x6378: picture 60003
    PicturePointer<Image> tabCellsOver_;       // +0x63b0
    ItemSelect tabs_;                          // +0x6420

    // ---- the class's own
    ImageList pictures_;                       // +0x8d90
    ImageList thumbPictures_;                  // +0x8fe8
    ImageList tabPictures_;                    // +0x9240
    std::array<PicturePointer<ImageRef>, 3> framePieces_;  // +0x96a0, +0x96d8, +0x9710: cuts of frame_
    PicturePointer<Image> markSideways_;       // +0x9748
    PicturePointer<Image> markUpDown_;         // +0x9780
    PicturePointer<Image> titles_;             // +0x97b8: picture 60001
    PicturePointer<Image> numbers_;            // +0x9828: picture 60002
    std::vector<PicturePointer<Image>> thumbs_;  // +0x9898, 0x38 bytes each: as many as the fullest page has slots
    PicturePointer<Image> viewed_;             // +0xcd18: the viewer's picture
    std::array<PicturePointer<Image>, 4> viewerA_;  // +0xd450
    std::array<PicturePointer<Image>, 4> viewerB_;  // +0xd530
    ItemSelect list_;                          // +0xd680: the thumbnails
    ItemSelect::Where listWhere_;              // +0xfa20: where the thumbnails were left
    int pages_ = 0;                            // +0xfa34: how many tabs there are
    bool ready_ = false;                       // +0xfa38: there is something to draw
    int only_ = -1;                            // +0xfa3c: below 0 the whole gallery; else one of 0x140468680's kinds, each a single tab
    int firstPage_ = 0;                        // +0xfa40: the table's page the first tab stands for
    int tab_ = 0;                              // +0xfa44
    EvScroll scroll_;                          // +0xfc90, task "EvScroll"
    int music_ = 0;                            // +0x10d78: chosen in BGMSelect; 0 = the page's, below 0 = none
    bool wantsFingers_ = false;                // +0x10f30: the viewer is open: two fingers zoom
    std::array<int, kMaxPages> totals_{};      // +0x10f34: pictures of each page
    std::array<int, kMaxPages> unseens_{};     // +0x10fb4: of them not seen, as START found it
    int twoScreens_ = 0;                       // +0x11034: twice the screen's height
};

}  // namespace nyan::luca
