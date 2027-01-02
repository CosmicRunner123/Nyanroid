#pragma once

// The gallery of the pictures the player has seen (class task::cCGGallery, Kanon.exe vtable 0x140486918, object 0x140efd5d0,
// 0x11040 bytes; CARTAGRA.exe vtable 0x1404f59f0, LUNARiA.exe 0x1404838f8, AIR.exe 0x14047ea70). A page of the title's
// extras with two levels: the tabs of the table's pages (`_cggallery`, params.hpp) and, one screen lower, the thumbnails of
// the chosen page. A thumbnail opens the viewer, which shows the pictures of the slot one after the other; a picture larger
// than the screen is moved about with the task's own EvScroll. From the thumbnails the choice of the music (task::BGMSelect)
// can be opened.
//
// Addresses without a name are Kanon.exe's. The file is shared by two agents: cg_gallery.cpp has 0x14006d310 to
// 0x140072910 (INIT, the slots 1, 14 and 31, MAIN and the viewer), cg_gallery_pages.cpp the rest of the class (0x140072910 to
// 0x1400787e0).

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/extra_look.hpp"
#include "nyan/luca/tasks/page_render.hpp"

namespace nyan::luca {

class Engine;
class ImageRef;
class PlanetSnow1;
class PlanetSnow2;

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
    // LOOPERS.exe, whose strings don't show them (guess): the thumbnails' names are the table's with the same numbers behind it, and
    // the signs of the pictures that scroll go by numbers (sideways, up and down).
    bool namesByTable = false;
    std::array<int, 2> markPictures{};
    // The beginning of a picture's name: a slot that has it shows the last thumbnail that has been seen, all others the first
    // (0x14006dec0 at 0x14006f6df).
    uint64_t specialPictureName = 0;
    int trophy = 12;         // given when everything has been seen (0x14006eba0)
    int trophyPercent = 100;
    int trophyTabs = 0;      // only with this many tabs, 0 = with any number (AIR.exe 0x14006dbc0)
    bool mainKnown = false;  // MAIN of this exe has been read
    // The gallery without a level of tabs: the thumbnails of all pages in one list, on the page itself, and the viewer one screen
    // lower (LUNARiA.exe 0x14006d0e0, CARTAGRA.exe 0x1400c0e00). `back` to `titleOfTab` don't count there.
    struct Flat {
        bool on = false;
        int page = 0;  // of the extras, for ExtraLook::open()
        int columns = 0, rows = 0, itemWidth = 0, itemHeight = 0, stepX = 0, stepY = 0, x = 0, y = 0;
        int arrowsLeft = 0, arrowsY = 0;
        // "No." and the digits of the viewer's number: u, v, width, height in the black pattern's picture, in ExtraLook::frame or in
        // ExtraLook::list.
        std::array<std::array<int, 4>, 2> number{};
        enum class NumberIn { List, Pattern, Frame } numberIn = NumberIn::List;
    } flat;
    std::array<uint32_t, 2> hintColours{};  // of the hints, 0 = the usual ones
    std::array<uint32_t, 2> hintTexts{};    // not 0: their texts alone, and the grey ones' (KOUSAI_TOSHI.exe 0x1400a18e0)
    bool wideCloseHint = false;             // the closing one is as wide as in the language that needs most (HarmoniaFHD.exe)
    int musicSound = 2;                     // when the choice of the music opens
    bool snow = false;                      // planetarian_SnowGlobe.exe 0x14006ff40: two tasks of the scenario belong to the page, too
    // Two fingers change no language while the viewer is open, and one more thing is asked (CARTAGRA.exe 0x1400c0d58 to 0x1400c0dc4).
    bool viewerKeepsLanguage = false;
    bool givesLastPictures = false;  // giveLastPictures()
    // Places in the gallery that stand for a film, in the order of CGGalleryPageRules::Thumb::specialPictures (LUNARiA.exe
    // 0x140015f80, vector 0x140f4f6a8).
    struct Film {
        uint64_t name = 0;                     // +0x00
        float volume = 1.0f;                   // +0x28
        int before = 65001, after = 65001;     // +0x2c, +0x30: the colours the page goes into and comes back from
        int wait = 0;                          // +0x38: frames the last one stays, if the film has run to its end
    };
    std::vector<Film> films;
    int back = 60007;                    // behind the tabs
    std::vector<int> backsBelow{60007};  // behind the thumbnails: one for all tabs, or one for each
    // The tabs: cells of one picture side by side, their glow in the same picture.
    struct Tabs {
        int picture = 60003;
        int width = 216, height = 510, y = 144;
        int glowX = 1080, glowY = 0;  // of the glow
        bool glowPerTab = false;      // each tab has its own, side by side like the tabs
        int perRow = 0, rowStep = 0;  // not 0: they stand in rows (SummerPocketsRB.exe, guess)
    } tabs;
    // Where the tabs stand: with three of them, and with more or fewer; empty: every 229 from 74 on.
    std::vector<int> tabsXOfThree, tabsX;
    // The thumbnails of a tab, one screen lower, and the buttons that turn their pages.
    struct Grid {
        int columns = 4, rows = 3, itemWidth = 286, itemHeight = 162, stepX = 298, stepY = 174, x = 55, y = 131, turnY = 381;
    } grid;
    std::array<int, 2> underThumb{60001, 60002};  // under each thumbnail (0 = nothing), and over the chosen one
    // SummerPocketsRB.exe (guess): what stands for a slot not seen yet, one picture for each tab from this one on; the heading of a
    // tab, three for each (by language); 0 = none. And the viewer's numbers come from the black pattern.
    int closedThumb = 0, heading = 0;
    int headingX = 0, headingY = 0;
    bool numbersInPattern = false;
    bool titleOfTab = false;           // over the title one screen lower stands the one of the tab: row 2 + tab
    std::vector<int> files;            // slot 31, besides the signs and patterns
    bool listsThumbs = false;          // and the thumbnails of the current tab (LUNARiA.exe 0x14006c510, CARTAGRA.exe 0x1400c0140)
    int viewerScreens = 2;             // how many screens lower the viewer stands: +0x11034
    bool languageWaitsForPages = false;  // the language doesn't change while the list turns its pages (slot 1)
    bool threeTabs = false;            // AIR.exe 0x14006da80: three tabs, a fourth once variable 12079 is set; they alone count
};
CGGalleryRules cgGalleryRulesFor(const Services& services);

// The same for what cg_gallery_pages.cpp has: cgGalleryPageRulesFor() there.
struct CGGalleryPageRules {
    // A name in the exe that a picture's is compared with, without regard to case: the whole of it, or its beginning.
    struct Name {
        uint64_t address = 0;
        bool whole = false;
    };
    // Pictures larger than the screen, by name: 1 = they scroll sideways, 2 = up and down (0x140074660, CARTAGRA.exe
    // 0x1400c9780). LUNARiA.exe and AIR.exe have none.
    struct Scrolling {
        Name name;
        int ways = 0;
    };
    std::vector<Scrolling> scrolling;
    // Where the viewer puts a picture that isn't put in the middle, and a second picture that lies over it (CARTAGRA.exe
    // 0x1400c5370).
    struct Place {
        Name name;
        int y = kUnset, x = kUnset;  // kUnset: in the middle
        uint64_t second = 0;      // the name of the second one, 0 = none
        int secondX = 0, secondY = 0;
        bool still = false;       // it is put there without its anchor, and it doesn't scroll (HarmoniaFHD.exe 0x1400703d0)
    };
    std::vector<Place> places;
    std::vector<std::pair<int, int>> overOther;  // a picture and the one whose file has to be there with it
    // Pictures with a half black sheet behind them (KOUSAI_TOSHI.exe 0x1400a6c70): while one comes in, the one before it stays and fades.
    std::vector<int> onBlack;
    bool fades = false;             // the viewer fades in and out over the thumbnails for a picture that moves (KOUSAI_TOSHI.exe)
    bool planetPictures = false;    // placePlanetPicture() (planetarian_SnowGlobe.exe 0x140075330)
    bool anchorAside = false;       // a picture's own anchor is its fourth place (KOUSAI_TOSHI.exe 0x1400a6c70)
    bool tallByAnchor = false;      // a picture higher than the screen stands where its own anchor says (planetarian_SnowGlobe.exe)
    bool fingersByScroll = false;   // two fingers zoom every picture that scrolls, not those with a name (planetarian_SnowGlobe.exe)
    bool placesTall = false;  // a picture higher than the screen is placed, too; else it stays where it is (CARTAGRA.exe)
    // Pictures that aren't higher than the screen stand half the screen further to the right, but not those with these names
    // (CARTAGRA.exe 0x1400c5370).
    bool placesFromMiddle = false;
    bool placesFromMiddleDown = false;  // and half the screen further down (HarmoniaFHD.exe 0x1400703d0)
    std::vector<Name> notFromMiddle;
    bool forgetsAnchor = false;     // a picture's own anchor doesn't count (LUNARiA.exe 0x140071ca0)
    bool upDownToo = false;         // the sign for up and down comes along with the one for sideways (CARTAGRA.exe)
    bool signsNearNumber = false;   // the two signs of scrolling are drawn beside the number (CARTAGRA.exe 0x1400cb1c0)
    int viewerLevel = 3;            // SlideScreen::level of the viewer; 2 where the hints of the thumbnails don't ask for tabs
    bool hintsBelowAlways = false;  // the hints one screen lower are drawn even if there is only one tab
    // Which "how much has been seen" are drawn: that of everything, that of a tab one screen lower; the group of the first one.
    bool seenOfTab = true;
    int seenX = -30, seenGroup = -1;
    // The number of a picture in its slot: from the bottom and the right of the screen; the width of its caption and digits.
    struct Number {
        int bottom = 0x30, caption = 0x44, digit = 0x1c;
        int captionAtOne = 0x70, one = 0x2a;                // with one digit
        int captionAtTwo = 0x90, ten = 0x52, unit = 0x32;   // with two
    } number;
    // A place in the grid of thumbnails (0x140075ab0, LUNARiA.exe 0x140074bb0, CARTAGRA.exe 0x1400cc310). Kanon.exe and AIR.exe
    // have whole pictures for it, titles_ and numbers_; the others cut theirs out of one (openThumbParts()).
    struct Thumb {
        struct Cut {
            int u = 0, v = 0, w = 0, h = 0;
        };
        int sheet = 0;             // the picture they are cut out of; 0 = none is; -1 = ExtraLook::list
        Cut back, over, glow;      // under the thumbnail; over the chosen one; over that one, as strong as the cursor glows
        Cut special;               // over a thumbnail whose first picture is one of `specialPictures`
        std::vector<int> specialPictures;
        int shift = -5;            // where they stand from the thumbnail, but `special`
        // Whole pictures for the same: under the thumbnail, over the chosen one as strong as the cursor glows, and over a special one.
        struct Whole {
            int picture = 0;
            int x = 0, y = 0;          // from the thumbnail
            bool dropsMargins = false;  // the margins of its file don't count
        };
        Whole wholeBack, wholeGlow, wholeSpecial;
        // The chosen one gets these colours over it, each in `strength` of 255 parts of the glow.
        struct Fill {
            int strength = 0;
            uint32_t colour = 0;  // without an amount
            int mode = 1;
            bool underGlow = false;
        };
        std::vector<Fill> fills;
        int width = 0, height = 0;  // of the thumbnail; 0 = the picture's own
        // "Seen / all": the picture its cells are cut out of (0 = framePieces_[2] has them, -1 = ExtraLook::list, -2 = ExtraLook::frame)
        // and the first one;
        // where it begins; from a digit to the next, and to a stroke; from the stroke on to the next.
        int digitSheet = 0;
        Cut digit;
        int digitStep = 0;         // from a cell to the next in the picture; 0 = a cell's width
        int digitsX = 0xd1, digitsY = 0x77, step = 0x13, stepAfterStroke = 0x13;
        int stroke = 0;            // the width of the stroke, which then stands left of the first digit; 0 = it is the cell after the 9
        bool marks = true;         // the signs of scrolling
        // From the thumbnail; sidewaysWithBothX: of a picture that scrolls both ways. In parts of a screen 1280 wide if marksGrow.
        int sidewaysX = 2, sidewaysWithBothX = 2, sidewaysY = -15, upDownX = -11, upDownY = 0;
        bool marksGrow = false;    // (only the sideways one's)
    } thumb;
    // The title's music, which sounds here if the player has chosen none (0x140076310); -1 = the one variables 12003 to 12005 say;
    // 0 = the title has a sound in its place.
    int music = 100012;
};
CGGalleryPageRules cgGalleryPageRulesFor(const Services& services);

class CGGallery : public ExtraBase {
public:
    static constexpr int kMaxPages = 32;    // +0x10f34 and +0x10fb4 have room for as many
    static constexpr int kMaxThumbs = 240;  // +0x9898 to +0xcd18
    static constexpr int kColumns = 4, kRows = 3;

    explicit CGGallery(Engine& engine);
    ~CGGallery() override;                     // 0, 0x14006d310 (0x14006c890)

    // ---- slots, cg_gallery.cpp
    void beforeFibers() override;              // 1, 0x14006de30
    void onLanguageChange() override;          // 69, in Kanon.exe the empty one
    void init() override;                      // 11, 0x14006d350
    void main() override;                      // 12, 0x14006dec0
    void onStart() override;                   // 14, 0x14006db20
    void listFiles(FileList& files) override;  // 31, 0x14006d5c0
    // ---- slots, cg_gallery_pages.cpp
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
    static int unseenOfPage(const CgGallery& table, int page, const std::function<bool(int picture)>& seen);
    // How many pages count for the whole: as many as the table says (0x140bd23b4), in AIR.exe those with a tab (+0xfebc),
    // so that the fourth one is left out for as long as it is hidden.
    static int countedPages(bool byTabs, int tabs, int counted);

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
    void waitForTab();
    void openTab();            // 0x14006ecdf: the thumbnails of the chosen tab come up from below
    void addThumbs(int tab);   // 0x14006f0e9 to 0x14006fb00
    // The level of the thumbnails. False: the page was pulled away; true: back to the tabs.
    bool chooseThumb();        // 0x14006fd30 to 0x1400707a0
    void backToTabs();         // 0x1400707a6
    void askForSlot(const ItemSelect::Choice& choice);  // its pictures are asked for while the list still waits after the decision
    void play(int sound);      // of SYSSE.PAK; CARTAGRA.exe has two channels for them (0x1400f4ec0)
    void retakeTitleIfMouse();
    // The gallery without tabs (CGGalleryRules::Flat).
    void openFlatPictures();   // LUNARiA.exe 0x14006d0e0 to 0x14006d603, CARTAGRA.exe 0x1400c0e00 to 0x1400c13a0
    void openCommonPictures(); // 0x14006e1a0 on: the thumbnails, the viewer's and the signs, alike in all exes
    void openFlatList();       // LUNARiA.exe 0x14006de60 to 0x14006ed40, CARTAGRA.exe 0x1400c1c00 to 0x1400c2c00
    void giveLastPictures();
    void flatLoop();           // LUNARiA.exe 0x14006ed54 on, CARTAGRA.exe 0x1400c2c07 on
    void playFilm(int film);   // in LUNARiA.exe 0x14006d0e0: 0x14006f0c0 to 0x14006f7d0
    void chooseMusic();        // 0x1400702bc and 0x14006ee8f: BGMSelect, and the wait for it
    bool viewFading(int tab, int slot);  // KOUSAI_TOSHI.exe 0x1400a4d00 (cg_gallery_kousai.cpp), in the place of view()
    bool musicAsked(GuideButtons& left, GuideButtons& right);
    bool backAsked(GuideButtons& first, GuideButtons* second);
    std::string thumbName(int tab, int slot) const;
    std::string thumbFormat(bool ofSet) const;
    Image* openMark(ImageList& list, uint64_t name, int number);
    void showBackOf(int tab);
    bool listBusy();
    bool flicksUpOnList();
    // The viewer: the pictures of a thumbnail, until the player leaves. False: none of them has been seen. 0x140070a10.
    bool view(int tab, int slot);
    void turnTo(int picture, int side);  // the next one comes in from this side, 1 = from the right, and pushes the last one out
    void stopFifthPlace();               // 0x1400765d0
    int nextSeen(int tab, int slot, int from, int step) const;  // the number of the next picture that has been seen, -1 = none

    // ---- cg_gallery_pages.cpp (declared here because MAIN calls them)
    void keepMusic();                  // 0x140076310: the music of the page, or the one chosen in BGMSelect, plays
    void showTab(int tab);             // 0x140075040
    bool tabReady(int tab);            // 0x140075530: false = come again in the next frame
    void drawThumb(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x140075ab0, bound in 0x14006fa60
    void drawTab(ItemSelect::Item& item, ItemSelect::Cursor& cursor);    // the lambda of 0x14007d140
    void thumbFrame(ItemSelect::Item& item);  // the lambda 0x1400787c0 set as the thumbnails' Item::onFrame

    // ---- cg_gallery_pages.cpp: the viewer's picture (view() calls them)
    // How the next picture of the viewer comes.
    enum class Arrival {
        AtOnce = 0,     // its moves are over at once
        OverOld = 1,    // the picture before it (captureView()) fades out over it, and its moves begin when that is done
        FromBelow = 2,  // the first one: the page slides one screen deeper
    };
    // Shows another picture in the viewer: waits for its files, places it, counts it as seen, and lets it move until it stands
    // still or the player presses something. keepsLook: the scroll and zoom of the one before stay. True: frames have passed
    // with it moving. The exe's last argument is the opposite of keepsLook. 0x140072910.
    bool showPicture(int picture, Arrival arrival, bool keepsLook);
    // Keeps what the viewer shows as a picture of its own, lastView_, which lies over the next one. 0x140074440.
    void captureView();
    // Which ways a picture scrolls, by its name: CGGalleryPageRules::scrolling. 0x140074660.
    int waysOf(int picture) const;
    // The same of the first picture of a slot that scrolls. 0x14006c7b0, CARTAGRA.exe 0x1400bf4b0.
    int waysOfSlot(int tab, int slot) const;
    // The viewer's picture and the eight that belong to it, in the exe's order; empty ones left out.
    std::vector<Image*> viewerPictures() const;
    void drawViewer();           // viewed_ between viewerA_ and viewerB_, written out in 0x140074440 and 0x140074950
    void drawViewerNumber();     // the end of 0x140074950
    void drawScrollSigns(int x, int y);  // the end of CARTAGRA.exe 0x1400cb1c0
    std::string thumbFileName(int tab, int slot, int number) const;
    int countedPages() const;    // how many of totals_ and unseens_ count for the whole
    void openThumbParts();       // of the games that cut them out of a picture; in LUNARiA.exe 0x14006d0e0, CARTAGRA.exe 0x1400c0e00
    int specialOfSlot(int tab, int slot) const;  // LUNARiA.exe 0x1400758f0: which special picture is its first, -1 = none
    void drawSeenOfSlot(int x, int y, int tab, int slot);
    template <typename Each>
    bool forThumbFiles(int tab, Each&& each) const;
    // The files a picture of the viewer needs: its own and, for two of them in CARTAGRA.exe, the one that lies over it.
    // 0x14006ba20, CARTAGRA.exe 0x1400bee50, 0x1400bf050, 0x1400bf250.
    template <typename Each>
    void forViewFiles(int picture, Each&& each) const {
        each(picture);
        for (const auto& [one, over] : pageRules_.overOther) {
            if (one == picture) each(over);
        }
    }
    bool named(int picture, const CGGalleryPageRules::Name& name) const;
    void placeView(int picture);  // the part of showPicture() that puts it in its place
    // cg_gallery_planet.cpp: what some of planetarian_SnowGlobe.exe's pictures have of their own. `first`: the viewer has just opened.
    void placePlanetPicture(int picture, bool first);
    void linkPlanetPicture(int picture, bool first);  // behind the links that all pictures have
    void findSnow();
    void endSnow();
    void drawSnow(float y, bool clips);
    bool liesDeeper() const;
    // cg_gallery_kousai.cpp
    bool onBlack(int picture) const;
    void copyViewed();   // 0x14009f720
    void fadeCopy();     // 0x14009f890
    void drawCopy();
    void finishSlide();
    void drawPage(bool captured);
    void drawFading();           // the second half of 0x1400a9310
    void drawScrollSheets();
    void turnFading(int picture, int side);
    CGGalleryPageRules pageRules_ = cgGalleryPageRulesFor(services_);
    PicturePointer<Image> wholeBack_, wholeGlow_, wholeSpecial_;  // KOUSAI_TOSHI.exe +0x8ab0, +0x8b20, +0x8b58
    // planetarian_SnowGlobe.exe's.
    PlanetSnow1* snow1_ = nullptr;
    PlanetSnow2* snow2_ = nullptr;
    bool leaves_ = false;        // +0x13199: the player has closed the viewer while its picture still moved
    bool deeper_ = false;        // +0x1319a: what lies over the picture is drawn by its depth
    // KOUSAI_TOSHI.exe's.
    PicturePointer<Image> copy_;                          // +0xaec8: the picture before this one, which fades out beside it
    std::array<PicturePointer<Image>, 4> copyA_, copyB_;  // +0xb600, +0xb6e0
    std::array<PicturePointer<Image>, 4> sheets_;         // +0x89d0 to +0x8a78: the signs, each as large as the screen
    int fades_ = 0;              // +0xe30c: 1 = the viewer has faded in, 2 = it is pulled away like a page
    bool fadesFirst_ = false;    // +0xe310
    bool viewGone_ = false;      // +0xe311
    PicturePointer<ImageRef> thumbBack_, thumbOver_, thumbGlow_, thumbSpecial_, thumbDigits_;  // +0x98a8, +0x9918, +0x9950, +0x9988, +0x9800
    PageRender lastView_;        // the exe takes the next of the renders for masks (0x1414f0990 + n * 0x1f98), which nobody else needs then
    bool lastViewFollows_ = false;  // its +0x15e0, +0x1600: it stands beside viewed_ and moves with that one's fifth place
    int lastViewX_ = 0;             // its first place; captureView() puts both back

    Engine& engine_;
    CGGalleryRules galleryRules_;

    // ---- what the exe's cExtraBase holds and this page uses
    ExtraLook look_;                           // +0xdf8, +0x5fc0: hints, titles, cells, the frame's sheet (tasks/extra_look.hpp)
    PageRender render_;                        // +0x3c08
    ImageList basePictures_;                   // +0x5ba8
    PicturePointer<Image> back_;               // +0x5e00: picture 60007
    std::vector<PicturePointer<Image>> backsBelow_;  // +0x5e38: one screen lower, behind the thumbnails; AIR.exe has four, +0x60b8
    // +0x6180, picture 60008: look_.frame
    PicturePointer<Image> tabCells_;           // +0x6378: picture 60003
    PicturePointer<Image> tabCellsOver_;       // +0x63b0
    ItemSelect tabs_;                          // +0x6420

    // ---- the class's own
    ImageList pictures_;                       // +0x8d90
    ImageList thumbPictures_;                  // +0x8fe8
    ImageList tabPictures_;                    // +0x9240
    std::array<PicturePointer<ImageRef>, 3> framePieces_;  // +0x96a0, +0x96d8, +0x9710: cuts of look_.frame
    PicturePointer<Image> pattern_;            // LUNARiA.exe +0x96f0: the black pattern, which has the digits, too
    PicturePointer<Image> markSideways_;       // +0x9748
    PicturePointer<Image> markUpDown_;         // +0x9780
    std::vector<PicturePointer<Image>> closed_;  // see CGGalleryRules::closedThumb
    std::array<PicturePointer<Image>, 3> headings_;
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
    int viewedNumber_ = 0;                     // +0xfc88: of the viewer's picture in its slot, from 0
    EvScroll scroll_;                          // +0xfc90, task "EvScroll"
    int music_ = -1;                           // +0x10d78: chosen in BGMSelect; 0 = none ("Off"), below 0 = the title's, as it is made (0x14006cc9e)
    // The signs of the viewer: whole when a picture comes, gone a second and a half later (prepareDraw()).
    Fader<int> numberSign_;                    // +0x10d80: the picture's number, if the slot has more than one
    Fader<int> sidewaysSign_;                  // +0x10e10: it scrolls sideways
    Fader<int> upDownSign_;                    // +0x10ea0: up and down
    bool wantsFingers_ = false;                // +0x10f30: the viewer is open: two fingers zoom
    std::array<int, kMaxPages> totals_{};      // +0x10f34: pictures of each page
    std::array<int, kMaxPages> unseens_{};     // +0x10fb4: of them not seen, as START found it
    int twoScreens_ = 0;                       // +0x11034: twice the screen's height
};

}  // namespace nyan::luca
