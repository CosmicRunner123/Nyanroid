#pragma once

// The page to save and load (class task::cSaveLoad, Kanon.exe vtable from 0x14048edb0, object 0x141101b60; CARTAGRA.exe
// 0x1404fed70, LUNARiA.exe 0x14048be00, AIR.exe 0x140487110): ten pages of small pictures, above them what is known of the
// one under the cursor. With mode 2 it is no page at all: it makes the quick save. With mode 3 it is only the question
// whether the quick save is to be loaded.
//
// save_load.cpp: what it does; save_load_draw.cpp: how it looks, which is another thing in each game.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/png_cache.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/edit_box.hpp"
#include "nyan/luca/tasks/page_render.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

// Where the exes differ.
struct SaveLoadRules {
    int columns = 5, rows = 4;  // of a page
    int places = 200;           // ten pages; the quick save comes behind them, on a page of its own
    int cellWidth = 0xe5, cellHeight = 0x83;
    int cutMargin = 9;          // the pages are cut to the cells and so much more at both sides
    // The head: four lines of text (in the text's size, by language) and so much around them.
    std::array<int, 3> textSize{0x1c, 0x1b, 0x1c};
    std::array<int, 3> letterSpacing{0, 0, 0};
    std::array<int, 3> lineSpacing{2, 3, 2};
    int headMargin = 0x1f;
    int marksGap = 0xc;         // +0xe3c, by the screen's width; nothing ported reads it
    // The row of marks for the pages (ItemSelect::setMarks): how high one is, how wide at most, what is free beside the row.
    // LUNARiA.exe 0x1401c43d6, CARTAGRA.exe 0x140229770, AIR.exe 0x1401cc251.
    int markHeight = 0x1e, markWidest = 0x9c, markMargin = 0xc;
    // Opened by something else than the system menu, the running modes end (skipping, auto mode). CARTAGRA.exe 0x1402280b0.
    bool endsRunModes = false;
    // The player can write a comment to each save, in a task of the page's own (EditBox). CARTAGRA.exe.
    bool comments = false;
    // The frame kept for a save is taken anew when the language is another one, too; only in the page to save, and not
    // before the script goes on from a save. CARTAGRA.exe 0x14022caf0.
    bool retakesByLanguage = false;
    bool early = false;       // it takes its input itself: save_load_early.cpp. LITBUS_WIN32.exe 0x4a3f50
    bool languageKey = true;  // LITBUS_WIN32.exe: the page doesn't ask for it (no call of 0x432da0 in the class at 0x795ad8)
    // The text of a save is so wide at most.
    int textWidth = 0x40c;
    // The pages stand so much lower than the middle between head and foot (Kanon.exe and AIR.exe: 1).
    int pagesDown = 1;
    // Fixed instead: where the pages' upper edge is, and the middle of the buttons that turn them. LITBUS_WIN32.exe 0x4a3150. 0 = not.
    int pagesTop = 0, turnMiddle = 0;
    // The pictures of a broken save and of the marks' numbers go by number. 0 = as in the others.
    int brokenPicture = 0, numbersPicture = 0;
    int lightBoxPicture = 0;  // white cells for the head and the marks
    // The picture of an empty place is so much larger than the place at each side: LUNARiA.exe 0x1401c7230 2, CARTAGRA.exe
    // 0x14022c7a0 4, Kanon.exe 0x1401ca060 and AIR.exe 0x1401cf050 1.
    int emptyMargin = 1;
    // The mark of a broken save stands in the middle of its place, not at its corner. CARTAGRA.exe 0x14022c600.
    bool brokenInMiddle = false;
    // The place under the menus' extra shade is drawn over it, too. CARTAGRA.exe 0x14022e460.
    bool usesExtraShade = false;
    // After a save the page stays: a notice says so for 60 frames and the list goes on. CARTAGRA.exe 0x14022cf60. In the
    // others a message with a button says so, and the page and the system menu go.
    bool staysAfterSaving = false;
    // After a load the script counts as standing at its place, too, when a TASK command that waits comes again and a text has gone
    // before it (its number is 0 or more). In the others only a command that doesn't come again ends that run. CARTAGRA.exe 0x14022d9c8.
    bool loadEndsAtWaitingTask = false;
    // LITBUS_WIN32.exe: a quick load without a quick save is refused by a sound alone (0x4a30f0), and the new scene fades in as soon
    // as everything of the save is back, without the script running on (0x4a6ef0).
    bool refusesBySound = false;
    bool loadWaitsForScript = true;
    bool placesBeforeMouse = false;  // 0x1402292f0: the newest save's page is placed at once, then the mouse goes to it
    // The cursor's sound is another one on a place with a save (13), and the decision has its own (11). CARTAGRA.exe 0x1403785f0.
    bool ownSounds = false;
    // Where the exe has the names of its pictures: the numbers on the marks ("%d" is the screen's width) and the arrows that turn
    // the pages, for saving and for loading. They are read from the player's exe.
    uint64_t numbersName = 0, saveArrowsName = 0, loadArrowsName = 0;
    int saveArrows = 0, loadArrows = 0;  // LOOPERS.exe: the arrows' numbers, as its plain data has no names for them
    // How the page is drawn, see save_load_draw.cpp.
    enum class Look { Kanon, Air, Lunaria, Cartagra, SummerPockets, Loopers, LittleBusters } look = Look::Kanon;

    int quick() const { return places + 1; }
    int perPage() const { return columns * rows; }
    int pages() const { return places / perPage(); }
};
// Throws nyan::Error for a game whose page is not known.
SaveLoadRules saveLoadRulesFor(LucaGame game);
// In Kanon.exe 0x1401cae30 and CARTAGRA.exe 0x14022d630, after the script has run on from a save: it stands where the player
// left it, and the page may let go of it.
bool loadedScriptStands(const SaveLoadRules& rules, const ScriptVm& context);

// The pictures of the saves are decoded by threads while the page is open (class cSaveLoad::cPngThread, Kanon.exe vtable
// 0x14048ed98: one object for each place in the exe, all run by its pool 0x140572a90).
class PngThreads {
public:
    explicit PngThreads(PngCache& cache);
    ~PngThreads();
    PngThreads(const PngThreads&) = delete;
    PngThreads& operator=(const PngThreads&) = delete;

    void start(int number, int picture);  // Kanon.exe 0x14024d400; nothing if it runs already
    bool running(int number) const;       // 0x14014a3f0
    bool anyRuns() const;                 // for runs that don't go by real time
    // Waits for all of them; those that haven't begun don't begin any more. 0x14024d5a0 for each.
    void finish();

private:
    struct State;
    std::unique_ptr<State> state_;
};

class SaveLoad : public Task {
public:
    enum Mode { kSave = 0, kLoad = 1, kQuickSave = 2, kQuickLoad = 3 };

    explicit SaveLoad(Engine& engine);
    ~SaveLoad() override;

    // The middle of the icon the page opens from, set by the system menu (0x140521838). The page would grow from there if the
    // task it belongs to had +0xdcd = 0, but in all four exes the constructor sets that to 1 and nothing ever changes it. So
    // it always slides in, and nothing reads this. See main().
    std::array<int, 2> opensFrom = {kUnset, kUnset};

    // The place that was loaded last, from where the page begins; -1 = the newest one. +0x8b2c, also set by SaveDataMan
    // (0x1401e28c0).
    int lastLoaded = -1;

    // ---- wanted by others
    // SaveDataMan after a quick save (in Kanon.exe 0x1401e28c0): the newest saves are looked up again, and the page begins at
    // the newest one. +0x8b3c, +0x8b40, +0x8b38, +0x8b2c.
    void quickSaved(int newestOfAll, int newestPlace, bool quickLoadFound) {
        newestOfAll_ = newestOfAll;
        newestPlace_ = newestPlace;
        newest_ = mode() != 0 && quickLoadFound ? newestOfAll : newestPlace;
        lastLoaded = -1;
    }
    // SaveDataMan, for the chapter of a save: the size of the page's texts in the first language, 0 before INIT. The exe reads
    // +0xe00 whatever the language is (Kanon.exe 0x1402f80b6, CARTAGRA.exe 0x14035b5d7).
    int textSizeForSave() const { return textSize_[0]; }
    // A question is open that the save under the cursor belongs to (+0x8b48, 49, 4a).
    bool asking() const { return asksToSave_ || asksToLoad_ || asksToDelete_; }
    // A save is being loaded, and its picture grows over the screen (+0x101f8). Pictures don't move meanwhile (screen.md 973).
    bool loading() const { return loading_; }
    // The mode is a page or the question before a quick load; +0x4fcc.
    bool shown() const { return shown_; }
    // For runs that don't go by real time: a thread is still at a picture.
    bool decoding() const { return threads_.anyRuns(); }

    void beforeFibers() override;                 // 1, Kanon.exe 0x1401c65d0, CARTAGRA.exe 0x140228a00
    void prepareDraw() override;                  // 3, 0x1401cb830, 0x14022e170
    void startWithMode(int mode) override;        // 7, 0x1401c5cc0, 0x1402280b0
    void main() override;                         // 12, 0x1401c6d10, 0x1402292f0, LUNARiA.exe 0x1401c3fa0, AIR.exe 0x1401cbdf0
    void afterAllInits() override;                // 13, 0x1401c59f0, 0x140227ca0
    void onStart() override;                      // 14, 0x1401c5d80, 0x140228190
    void afterFibers() override;                  // 15, 0x1401ca390, 0x14022caf0
    void draw(DrawStep step) override;            // 18, 0x1401cbb40, 0x14022e460
    void resetFields() override;                  // 26, 0x1401ca670, 0x14022ceb0
    void requestFiles() override;                 // 34, 0x1401cc880, 0x14022f2b0
    void onLanguageChange() override;             // 68, 0x1401c6cf0

private:
    static constexpr int kDeleteHint = 0, kNewestHint = 1;  // asked for in both rows of hints
    static constexpr int kCloseHint = 2;                    // in the right one

    // ---- save_load.cpp
    SaveFile& save(int number) const;
    SaveState stateOf(int number) const;
    bool written(int number) const;               // Valid or Broken
    int firstPicture() const;                     // the picture of place 0
    std::string exeName(uint64_t address, int number) const;
    PicturePointer<Image> track(Image* image);
    bool canBeDeleted(int number);                // its picture is there, or it is broken
    int chosenPlace();                            // under the cursor; the quick save with mode 3
    int pageOf(int number) const;                 // where the page begins
    void askForPage(int page, bool now);          // 0x1401cc060
    void askAround(int page, bool now);
    void findNewest();                            // 0x1401cc910
    struct Spot {
        int item = 0, page = 0;
    };
    Spot spotOf(int number);                      // 0x1401cc970
    void putCursorOn(const Spot& spot);
    bool openPicture(int page, int column, int row);  // 0x1401cc290
    bool mayDecide(ItemSelect::Item& item);       // 0x1401c9e50

    void makePages();
    void relightCursors();                        // page.cursor.fresh in all pages
    bool listBusy() const;                        // 0x140026950
    bool closeAsked();
    void close();
    void leave();
    bool askToSave();                             // true: it has saved, the page is gone
    bool askToLoad();                             // true: it has loaded
    bool askQuickLoad();                          // true: it has loaded
    void readFailed(int number);
    void askToDelete(bool byHint);
    void showNewest(bool byHint);
    void shadeOn(int frames);
    void shadeOff(int frames);
    void waitForShade(bool relight);
    void waitForDialog();
    void waitForAnswer(bool relight);
    void saveTo(int number);                      // 0x1401ca720
    void loadFrom(int number);                    // 0x1401cae30
    void scaleToOwn(float& wide, float& high) const;
    void drawSceneInto(RenderPicture& picture);   // 0x1401cc400
    void freeze();                                // 0x1400c6210 for this task
    void hint(int id, GuideButtons::State state);
    void prepareHints();
    const LanguageStrings& text(FixedText which);

    // ---- save_load_early.cpp: LITBUS_WIN32.exe
public:
    // Which page is shown, and where the cursor stands on each of them (+0x1354 to +0x13b0).
    struct EarlyPages {
        struct Cell {
            int column = 0, row = 0;
            bool operator==(const Cell&) const = default;
        };
        int count = 10;               // +0x1354
        int page = 0;                 // +0x1358: one more or less than there are while the last and the first one change
        std::array<Cell, 11> cells{};  // +0x135c, +0x1388
        int hover = -1;               // +0x1200: the area under the mouse or the finger
        int pressed = -1;             // +0x1204: where the finger came to rest
        int dragMark = -1;            // +0x1208: the pages are drawn along with their marks
        bool dragBegins = false;      // +0x120c
        int dragPage = 0;             // +0x13f4
        double light = 0.0;           // +0x13b8: since when the light pulses, FrameClock::counter()
        int flashes = 0;              // +0x13b4
        bool saved = false;
        int marksX = 0, marksWidth = 0;  // +0x13ec, +0x13f0

        int shownPage() const { return page < 0 ? count - 1 : page >= count ? 0 : page; }
        int pageAfter(int page) const;
        int pageBefore(int page) const;
        int number() const;           // of the place under the cursor
        void put(int number);         // the cursor goes to it, or to the first one
        void up();
        void down();
        void left();
        void right();
        float drawn(float drag, int marksWidth, int width) const;
    };
    static int earlyNumberKey(const Keys& keys);  // the page a number key stands for, 10 = the quick save's

private:
    static constexpr int kShadeEarly = 200;
    void mainEarly();
    int earlyArea(Point p) const;     // 0 to 19 the places, 20 and 21 what turns the page
    int earlyMark(Point p) const;
    Point earlyPoint() const;
    int earlyTouched() const;
    bool earlyCursorTo(int area);
    void earlyShow();
    int earlyGlow();
    void earlyLight(double from);
    void earlyArrows();
    void earlyFlash();
    void earlySlide(int to, int frames, int ease);
    void earlyTurn(int by);           // 0x4a62f0, 0x4a65e0
    void earlyToPage(int to);
    bool earlyDrawsMarks();
    void earlyFollow();
    void earlyMove();
    bool earlyDecides() const;
    void earlyShade(int frames);
    void earlyAskToSave();
    bool earlyAskToLoad();
    void earlyAskToDelete(bool byHint);
    void earlyShowNewest(bool byHint);
    void earlyMouseToCursor();
    void prepareHintsEarly();         // 0x4a75a0
    EarlyPages early_;

    // ---- save_load_draw.cpp
    struct Look;                                  // the colours and pictures of one game
    const Look& look() const;
    std::string exeText(uint64_t address) const;
    void drawInfoBox(int top);
    void openLook();                              // 0x1403102a0, CARTAGRA.exe 0x140374570, LUNARiA.exe 0x14030f220, AIR.exe 0x14030fa70
    void prepareLook();                           // slot 3: LUNARiA.exe 0x14030fae0, CARTAGRA.exe 0x140375950
    void addTurnButtons(int y);                   // 0x140312020, 0x140376fe0, 0x140311170, 0x1403116e0
    void drawMarks(int current, int count, int x, int y, int w, int h, float at, int markWidth);  // 0x140312400, 0x140377830, 0x140311620, 0x140311b90
    void drawTurnButton(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x14007dc70, 0x1403784a0, 0x14007d6e0, 0x14007e5c0
    void drawCell(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x1401cccb0
    void drawEmptyCells(ItemSelect::Page& page);  // 0x1401ca060
    void drawBroken(int left, int top);
    void drawHead(int x);                         // 0x140311d10, no function in CARTAGRA.exe, 0x140310da0, 0x140311380
    void drawInfo(int number, bool known);        // 0x140310ae0, 0x140375dc0, 0x14030fdd0, 0x140310270
    void placeMemo();                             // the end of CARTAGRA.exe 0x140374570
    void keepMemo();                              // the second half of CARTAGRA.exe 0x140375950
    void prepareMemo(int number, bool shown);     // in CARTAGRA.exe 0x140375dc0: the pen, and what the box writes to
    void drawMemo();                              // CARTAGRA.exe 0x140377510
    bool writing() const { return memo_ && memo_->inFront(); }
    // save_load_glass.cpp: the same of LITBUS_WIN32.exe
    void drawInfoEarly(int number, bool known);
    void drawStripsEarly(int x);
    void drawFrameEarly(int x, int y, int alpha);
    void drawTurnButtonEarly(ItemSelect::Item& item);
    void drawMarksEarly(int count, int x, int w, float at);
    void drawFrame(int x, int y, int alpha);      // 0x140311e60, 0x140376e90, 0x140310f00, 0x1403114f0

    Engine& engine_;
    SaveLoadRules rules_;

    int headHeight_ = 0;                          // +0xdf8
    int marksGap_ = 0;                            // +0xe3c: SaveLoadRules::marksGap for this screen's width
    int footHeight_ = 0;                          // +0x8058: hints and marks
    std::array<int, 3> textSize_{}, letterSpacing_{}, lineSpacing_{};  // +0xe00, +0xe0c, +0xe18
    uint32_t footColour_ = 0;                     // +0xe28: a bar behind the hints; 0 = none
    uint32_t markColour_ = 0, nowColour_ = 0;     // +0xe2c, +0xe30: the row of marks, the light one
    uint32_t markColourBelow_ = 0;                // LUNARiA.exe +0xe34: the row's lower edge
    uint32_t nowNumber_ = 0, markNumber_ = 0;     // +0xe34, +0xe38: the numbers on them
    Image frame_;                                 // +0xe40: around the cell under the cursor
    Image underFrame_;                            // CARTAGRA.exe +0x2eb0: under frame_
    ItemSelect list_;                             // +0x2c20
    int pagesX_ = 0, pagesY_ = 0;                 // +0x4fc0, +0x4fc4
    int turnY_ = 0;                               // +0x4fc8: the middle of the buttons that turn the pages
    bool shown_ = false;                          // +0x4fcc
    ImageList images_;                            // +0x4fd0
    PicturePointer<Image> turns_;                 // +0x5228: arrows
    std::vector<PicturePointer<Image>> pictures_;  // +0x5260: of the saves, by number
    PicturePointer<Image> background_;            // +0x7e90
    PicturePointer<Image> background2_;           // +0x7ec8: drawn over it
    Image* lookA_ = nullptr;                      // +0x7f00, +0x7f08: two pictures of the look (openLook), forgotten at START and
    Image* lookB_ = nullptr;                      //   when the task closes
    PicturePointer<Image> empty_;                 // +0x7f10: a place without a save
    PicturePointer<Image> savedFrame_;            // CARTAGRA.exe +0x19720: over each valid save
    PicturePointer<Image> cellFrame_;             // +0x7f48: or a picture for every place that is known
    PicturePointer<Image> broken_;                // +0x7f80
    double arrowsSince_ = -1.0;                   // LITBUS_WIN32.exe +0x13c0: since when the arrows pulse, FrameClock::counter()
    PicturePointer<Image> lightBox_;              // SaveLoadRules::lightBoxPicture
    PicturePointer<Image> numbers_;               // +0x7fb8: on the marks
    PicturePointer<Image> growing_;               // +0x7ff0: the picture of a new save, shrinking into its place
    PicturePointer<ImageRef> loaded_;             // +0x8028: that of a loaded one, growing over the screen
    Image* loadedOver_ = nullptr;                 // +0x8030: cleared when the task closes; nothing ported here sets it
    double loadSince_ = 0.0, saveSince_ = 0.0;    // +0x8038, +0x8040
    std::array<int, 2> loadFrom_{}, saveTo_{};    // +0x8048, +0x8050
    Text oneLine_;                                // +0x8060: nothing is ever set or drawn (exe)
    Text words_;                                  // +0x85c0: what the save says
    int wordsOf_ = -1;                            // +0x8b28: the place words_ has the text of ...
    int wordsLanguage_ = -1;                      // +0x8b44: ... and in which language
    int pages_ = 10;                              // +0x8b20
    int count_ = 0;                               // +0x8b24: places and perhaps the quick save
    int newest_ = -1;                             // +0x8b38
    int newestOfAll_ = -1, newestPlace_ = -1;     // +0x8b3c, +0x8b40
    bool asksToSave_ = false, asksToLoad_ = false, asksToDelete_ = false;  // +0x8b48, 49, 4a
    SlideScreen slide_;                           // +0x8b58
    PageRender render_;                           // +0x8bc8: the page as one picture; only the way of opening that never runs
                                                  //   (see main()) puts something into it
    GuideButtons leftHints_, rightHints_;         // +0xab60, +0xb6c8
    std::vector<ItemSelect::Item*> turnButtons_;  // +0xc230: the two that turn the pages (addTurnButtons)
    bool closing_ = false;                        // +0xc2c0
    RenderPicture infoBox_;                       // +0xc2c8, LUNARiA.exe +0xb5f0: the head's box, drawn once; only LUNARiA.exe's
    int infoBoxFor_ = -1;                         // LUNARiA.exe +0xdfc: the headHeight_ it was drawn for
    RenderPicture scene_;                         // +0xe260: what a loaded save shows, over its own picture
    RenderPicture frozen_;                        // 0x141697560: the page as it was when loading began (0x1400c6210) ...
    bool frozenShown_ = false;                    // ... which shows in the menus' step from then on (task +0xbf8 = 7)
    int sceneAlpha_ = 0;                          // the exe keeps it in the picture's four corner colours (+0xf0f8)
    bool loading_ = false;                        // +0x101f8
    bool keepsScreen_ = false;                    // +0x101f9
    PngCache cache_;                              // +0x10200
    PngThreads threads_;                          // +0x10240
    bool cuts_ = false;                           // +0x15ae0: the pages are cut to their box (set by the look)
    std::unique_ptr<EditBox> memo_;               // CARTAGRA.exe +0x2a120, "MemoEdit": what writes the comments
    Image pen_;                                   // CARTAGRA.exe +0x4fb0
    int memoOf_ = -1;                             // CARTAGRA.exe +0x14088: the place whose comment shows
};

}  // namespace nyan::luca
