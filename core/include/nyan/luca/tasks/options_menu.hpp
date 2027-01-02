#pragma once

// The options screen (class task::cOptions, Kanon.exe vtable 0x14049cdd8, object 0x141658130; CARTAGRA.exe 0x14050cd68, 0x1417cceb0;
// LUNARiA.exe 0x14049ac48; AIR.exe 0x1404951e8): nine pages of rows (OptionsPage) in one ItemSelect, tabs above them, hints
// below. A page changes the settings at once; what a setting does is read by whoever uses it.
//
// options_menu.cpp:       the task itself, and the pages Basic, Touch and Text 1 (Kanon.exe 0x140302200 to 0x140308900)
// options_menu_lunaria.cpp: what only LUNARiA.exe does (0x1402ff240 to 0x140305d30): its rules, its turn buttons, the names of
//                         the pictures it brings into memory beforehand
// options_menu_cartagra.cpp: the same for CARTAGRA.exe (0x140363f30 to 0x140373390), and how it draws the rows
// options_menu_pages.cpp: the pages Text 2, Sound, Voice, Keyboard, Mouse and System, and what the settings of keys, mouse and
//                         touch do to the input (Kanon.exe 0x140308900 to 0x14030f3a0)

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/options_rows.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/text_sample.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;

// A text of the exe in its languages: where its UTF-8 strings are, counted from the exe's base; 0 = an empty one. Good for the
// build whose code was read only (LucaExe::knownBuild).
using ExeTexts = OptionWords;
constexpr ExeTexts exeTexts(uint32_t japanese, uint32_t english, uint32_t chinese) { return {{japanese, english, chinese}}; }
// Those of an exe that has no older one to go by: the addresses are its own (OptionWords::kOwn). Two Chinese ones in
// planetarian_SnowGlobe.exe, with French before them.
constexpr uint32_t ownText(uint32_t address) { return address == 0 ? 0 : address | OptionWords::kOwn; }
constexpr ExeTexts ownTexts(uint32_t japanese, uint32_t english, uint32_t chinese) {
    return {{ownText(japanese), ownText(english), ownText(chinese)}};
}
constexpr ExeTexts ownTexts(uint32_t japanese, uint32_t english, uint32_t french, uint32_t simplified, uint32_t traditional) {
    return {{ownText(japanese), ownText(english), ownText(french), ownText(simplified), ownText(traditional)}};
}
// The string at such an address.
std::string exeString(const ExeImage& exe, uint32_t where);

// Where they differ in the pages of options_menu_pages.cpp.
struct OptionsPagesRules {
    // How a note's box stands below the last row, beside noteGap_ and notePadX_.
    struct NoteBox {
        int up = 0;            // so much higher
        int taller = 0;
        int textDown = 0;
        int englishDown = 0;   // an English text
        bool atPage = false;   // the text begins where the rows do, not in the middle of the box (KOUSAI_TOSHI.exe)
    };
    NoteBox text2Note, mouseNote, systemNote;
    bool englishHigher = false;   // an English text also stands 2 of 1280 of the screen's width higher
    uint32_t noteColour = 0;      // of the boxes
    int systemNoteNarrower = 0;   // the text of the note on the page System, than its box

    // The page Voice: which face stands before a character's name. voiceRows() has the names.
    struct Face {
        uint32_t tableName = 0;   // the Japanese name of the voice table, counted like ExeTexts
        int variable = 0;         // of the script: while it is 0 the player hasn't met the character; 0 = always known
        int unknown = -1;         // the face until then; else it is the character's own number
    };
    std::vector<Face> faces;
    int otherFace = -1;           // of the characters without an entry above; below 0: each its own
    uint32_t facePicture = 0;     // the name of the picture with the faces, counted like ExeTexts
    int faceSize = 0;             // each of them, side by side; 0: value264cc_ x value264d0_
    std::vector<int> faceOfRow;   // by row, instead of the character's number
    int facesAcross = 0;          // so many side by side, the rest below them; 0 = all
    bool facesMayStand = false;   // a picture higher than wide has them one below the other
    int voiceNameWidth = 0, voiceChoicesWidth = 0;  // 0 = as on the other pages
    int voiceRowHeight = 0, voiceRowGap = -1;       // 0, -1 = as on the other pages
    int lastVoiceFace = 0;        // added to the number of the last character for its face
    int mouseBoxHeight = 0, mouseBoxRadius = 0;     // OptionsPage::boxHeight, boxRadius of the page Mouse; 0 = the others'
    // KOUSAI_TOSHI.exe has these for every page but Voice: OptionsPage::nameWidth, added to moreLeft and columnGap, backX and backY.
    int pageNameWidth = 0, pageMoreLeft = 0, pageMoreGap = 0;
    std::array<int, 2> pageBack{}, voiceBack{};
    int englishVoiceNarrower = 0; // OptionsPage::nameNarrower
    int trackDown = 0;            // OptionsPage::Row::trackDown of all sliders
    bool closerLines = false;     // a name of two lines has them closer together

    bool languageRows = true;     // the row that switches the language with a key opens the choice of languages
    std::array<ExeTexts, 2> mouseNotes;  // the mouse as a finger; both buttons
    ExeTexts windowSizeNote;      // with two %d for the screen's size
    int sampleUp = 0;             // the sample text stands so much above the bottom of the rows' window
    uint32_t versionWords = 0;    // before the version, counted like ExeTexts
    uint32_t versionColour = 0;
};
OptionsPagesRules optionsPagesRulesFor(LucaGame game);

// The part of the picture with the faces that belongs to each character of the voice table, for the rows voiceRows() gives.
std::vector<OptionsDrawing::Cut> optionsVoiceFaces(const OptionsPagesRules& rules, const ExeImage& exe, const VoiceTable& table,
                                                   const std::vector<VoiceRow>& voices, const std::function<int(int)>& variable,
                                                   bool pictureStands, int width, int height);

// Where the exes differ, but for the pages of options_menu_pages.cpp. Numbers of pictures are those of their files, 0 = there
// is none; names, like all texts, stand in the exe: where, counted like ExeTexts.
struct OptionsMenuRules {
    // The colours and sizes of the rows and of what is behind them; INIT puts them into globals. `foot`: the height of the
    // row of hints with its margin.
    void (*look)(OptionsLayout& layout, ItemSelect::OptionsLook& list, int height, int foot) = nullptr;

    // ---- pictures
    int background = 0;
    uint32_t backgroundName = 0;             // instead of the number: it is made as large as the screen
    uint32_t plainTitle = 0;                 // written on the background if that has no picture, only a colour
    int allTabs = 0;                         // the row of tabs as it is without one under the cursor
    std::array<int, kMostLanguages> tabs{}, tabsOver{};   // the parts of a tab, by language: at rest and for the page that is shown
    int tabsPressed = 0;
    uint32_t preview = 0;                    // only opened, to have it in memory
    uint32_t sampleBackground = 0, sampleWindow = 0;
    std::array<uint32_t, 2> sampleWindows{}; // or one for each value of the game's own setting
    uint32_t sheet = 0;                      // boxes, knobs, arrows
    // SummerPocketsRB.exe, LOOPERS.exe: the same by number, as no name of them is in the plain part of the exe.
    int previewNumber = 0, sampleBackgroundNumber = 0, sheetNumber = 0;
    uint32_t knob = 0;                       // a slider's knob has a picture of its own
    uint32_t platform = 0;                   // names with "%s" and "%d" get this word and the screen's width
    uint32_t hintColour = 0;                 // of the row of hints, top and bottom (LUNARiA.exe 0x1402ff5a0); 0 = the game's
    std::vector<uint32_t> longSteps;         // onLongStep(): which name is opened at which step

    // ---- tabs and turn buttons
    std::array<int, kMostLanguages> tabsFrom{};           // where the first tab begins, by language
    std::array<std::array<int16_t, 9>, kMostLanguages> tabWidths{};
    int tabHeight = 60;
    bool tabsCutFromZero = false;            // the picture begins with the first tab, else with the screen's left edge
    // A tab under the mouse: the light one with grey over it, or the picture `tabsPressed` as it is (HarmoniaFHD.exe 0x1402f53a0),
    // or that while the list says the tab is touched (planetarian_SnowGlobe.exe 0x14031d450).
    enum class TabHover { Grey, PressedUnderMouse, PressedWhenTouched } tabHover = TabHover::Grey;
    ItemCut tabsStart{};                     // this part of `allTabs` once more on top of it (planetarian_SnowGlobe.exe 0x14030f040)
    // KOUSAI_TOSHI.exe 0x140353530, 0x1403540c0: the tabs are written, each as wide as its text with this at both sides and beside.
    struct TextTabs {
        int size = 0;                        // 0 = they are pictures
        std::array<int, 3> padding{}, wider{};
        int top = 0;                         // from the rows' window without its margin
        int lineHeight = 0;
        uint32_t shown = 0, other = 0, grey = 0;
    } textTabs;
    int strip = 0;                           // the picture whose sides lie over the page while one slides in (KOUSAI_TOSHI.exe)
    int namePicture = 0;                     // behind the selected row's name (KOUSAI_TOSHI.exe 0x140363070)
    std::array<int, 2> sampleWindowNumbers{};  // the sample's window and what lies over it, by number (KOUSAI_TOSHI.exe)
    bool tabsStayDark = false;               // a tab under the mouse has the colours of the one that is shown
    enum class Turn {
        BesideRows,   // small ones at the edges of the screen. Kanon.exe 0x140302fe0, AIR.exe 0x140302260
        InMargin,     // in the middle between the rows and the edges, their light is another cut. LUNARiA.exe 0x140300130
        OwnPicture,   // the same with a picture of their own. CARTAGRA.exe 0x140365120
        OwnPictures,  // each with its own, at turnBack and turnOn. KOUSAI_TOSHI.exe 0x140354830
    } turn = Turn::BesideRows;
    // The two turn buttons, back and on: where they stand before INIT moves them (Kanon.exe 0x1405729e8, 0x140572a38), and
    // their parts of `sheet` at rest and under the pointer (0x140483b10 to 0x140483b2f).
    std::array<int, 2> turnBack{}, turnOn{};
    std::array<ItemCut, 2> turnCut{}, turnCutOver{};
    // Turn::InMargin: where they stand if not in the middle of the margin, both from the left (0 = there); how strong they are at rest.
    int turnBackX = 0, turnOnX = 0, turnY = 0;
    int turnRestAlpha = 0xff;
    std::array<int, 2> turnPictures{};       // Turn::OwnPictures
    std::array<uint32_t, 2> hintColours{};   // instead of hintColour, top and bottom
    // The hints' texts, the usable ones and the grey ones (GuideButtons::setTextColours); all 0 = as they are.
    std::array<uint32_t, 3> hintText{}, hintGreyText{};
    bool closeHintWidest = false;            // the hint to close is as wide in every language as in the widest

    // ---- what of this game's screen is written. false: onStart() fails with the list of what is missing.
    bool complete = false;
    // The children INIT registers besides ManualHelp and OptionsSampleVoiceAdjust: the choice of languages (Kanon.exe,
    // LUNARiA.exe, AIR.exe); CARTAGRA.exe has "task::ShortcutMenuMinimum" in its place.
    bool childLanguageList = true;

    // ---- opening and closing
    bool swipeNeedsTop = false;              // a page that is scrolled down isn't closed by a swipe
    bool stopsRunningAtStart = false;        // skipping and going back end when it opens from the game
    bool offersShownLanguages = false;       // the first row of Text 1 offers the languages that are switched on
    bool mouseTakesNoRow = false;            // with a mouse no row is selected when it opens
    bool shortcutsRow = false;               // on the page Basic a row opens the window for the shortcut menu
    bool aloneOverMessage = false;            // called by the message window it slides in alone

    // ---- the notes under the rows
    struct Note {
        ExeTexts text;
        OptionsPagesRules::NoteBox box;
    };
    int noteWidth = 0;                       // of the box; 0 = by the next one
    int noteNarrower = 0;                    // the box than the rows' window, of 1280 of the screen's width
    int noteTextNarrower = 0;                // the text than its box
    std::array<int, kMostLanguages> noteSize{27, 27, 27, 27, 27};
    std::array<int, kMostLanguages> noteLineSpacing{7, 7, 7, 7, 7};
    uint32_t noteTextColour = 0xff000000;
    std::array<Note, 5> basic;               // of the rows keepVoice, -, firstCursor, rumble, skipSpeed
    // The two rows for dragging; and for flicking when that jumps to choices, to jump points, or to both.
    std::array<ExeTexts, 2> drag, flickChoice, flickPoint, flickBoth;
    OptionsPagesRules::NoteBox touchBox;
    std::array<ExeTexts, 2> text1Notes;
    // A size is said for pictures of arrows on the page Touch.
    OptionsDrawing::Cut arrowRight, arrowLeft;
    bool touchLanguages = true;              // two fingers can open the choice of languages: there is a hint for it
    // A flick that jumps to nothing (the goal 0) has the notes of the jump points; else those of the choices.
    // AIR.exe 0x1403053d0 at 0x140305c6e.
    bool flickNothingIsPoint = false;
    // The row for the colour of read texts is hidden while Options::readTexts is this: Kanon.exe 0x14030eb60 (0),
    // LUNARiA.exe 0x14030db50 (1), where the setting is a switch that is on at 0.
    int readColourHiddenAt = 0;
    // The words at both ends of the row for the colour of read texts, on a white window and on another.
    ExeTexts whiteWindowEnd, otherWindowEnd;

    // ---- fields that INIT sets, for the other pages
    int notePad = 12, noteGap = 7, noteRadius = 8;
    int basicRowHeight = 0, mouseRowHeight = 0;
    std::array<int, 6> voicePage{};          // +0x264cc to +0x264dc and +0x264e4
};
OptionsMenuRules optionsMenuRulesFor(LucaGame game);
// CARTAGRA.exe's: the numbers in the first, the functions that draw the rows in the second, with the picture of the sliders'
// knob (options_menu_cartagra.cpp).
void optionsMenuRulesOfCartagra(OptionsMenuRules& rules);
void cartagraDrawing(OptionsDrawing& look, Services& services, Image& knob);
// LUNARiA.exe's, but for `look` (options_menu_lunaria.cpp).
void optionsMenuRulesOfLunaria(OptionsMenuRules& rules);
void optionsMenuRulesOfSummerPockets(OptionsMenuRules& rules);
void optionsMenuRulesOfLoopers(OptionsMenuRules& rules);
// HarmoniaFHD.exe's, planetarian_SnowGlobe.exe's and KOUSAI_TOSHI.exe's, with `look` (options_menu_newer.cpp), and those of the
// pages of options_menu_pages.cpp.
void optionsMenuRulesOfHarmonia(OptionsMenuRules& rules);
void optionsMenuRulesOfSnowGlobe(OptionsMenuRules& rules);
void optionsMenuRulesOfKousai(OptionsMenuRules& rules);
void optionsPagesRulesOfHarmonia(OptionsPagesRules& rules);
void optionsPagesRulesOfSnowGlobe(OptionsPagesRules& rules);
void optionsPagesRulesOfKousai(OptionsPagesRules& rules);

class OptionsMenu : public Task {
public:
    explicit OptionsMenu(Engine& engine);
    ~OptionsMenu() override;

    void expectLetters();  // SaveLoad's

    // ---- slots (Kanon.exe, CARTAGRA.exe)
    void beforeFibers() override;     // 1: 0x140302240, 0x140363f30, LUNARiA.exe 0x1402ff240
    void init() override;             // 11: 0x140303b90, 0x140365f80, LUNARiA.exe 0x140300d00, AIR.exe 0x140302eb0
    void onStart() override;          // 14: 0x1403023e0, 0x1403641a0, LUNARiA.exe 0x1402ff5a0, AIR.exe 0x140301510
    void main() override;             // 12: 0x140303430, 0x140365680, LUNARiA.exe 0x140300590, AIR.exe 0x140302780
    void draw(DrawStep step) override;    // 18: 0x1403039b0, 0x140365e70
    void resetFields() override;      // 26: 0x140303b00, 0x140365f00
    void onLanguageChange() override;     // 68: 0x1403033e0, CARTAGRA.exe's 69: 0x140365630
    void onLongStep(int step, int percent) override;  // 77: 0x1403022b0, CARTAGRA.exe's 78: 0x140363fa0
    void prepareDraw() override;      // 3, only in CARTAGRA.exe: 0x140365cf0
    // 22: what the settings of keys, mouse and touch make of the input, every frame, open or not. 0x14030e140, 0x1403717f0,
    // AIR.exe 0x14030d8d0. (options_menu_pages.cpp)
    void frameStartSecond() override;

    // ---- wanted by others
    // The pages (CARTAGRA.exe +0x5490). ShortcutMenuMinimum asks which one is on show and where the second one's rows stand
    // (0x14037a1c0, 0x14037bc42).
    const ItemSelect& list() const { return list_; }

    // ---- for every task that has a page of rows of its own
    OptionsPage::Host& pageHost();
    const OptionsLayout& layout() const { return layout_; }
    const ItemSelect::OptionsLook& listLook() const { return listLook_; }
    // Gives a list what ItemSelect::addOptionsPage() needs: optionsLook and makeOptionsPage.
    void furnish(ItemSelect& list);

    OptionsMenuRules rules;
    OptionsPagesRules pagesRules;

private:
    friend struct OptionsMenuProbe;  // tests

    // The pages, in the order onStart() makes them.
    void makeBasicPage();     // 0x140304340, CARTAGRA.exe 0x140366d40, LUNARiA.exe 0x140301560, AIR.exe 0x140303620
    void makeText1Page();     // 0x140306d20, CARTAGRA.exe 0x14036a0c0, LUNARiA.exe 0x140304200, AIR.exe 0x140306340
    void makeText2Page();     // 0x140308900, CARTAGRA.exe 0x14036bb60, LUNARiA.exe 0x140306110, AIR.exe 0x140308080
    void makeSoundPage();     // 0x140309b60, CARTAGRA.exe 0x14036cdc0, LUNARiA.exe 0x1403075b0, AIR.exe 0x1403092f0
    void makeVoicePage();     // 0x14030a0c0, CARTAGRA.exe 0x14036d410, LUNARiA.exe 0x140307c60, AIR.exe 0x140309850
    void makeKeyboardPage();  // 0x14030a9a0, CARTAGRA.exe 0x14036df20, LUNARiA.exe 0x140309320, AIR.exe 0x14030a010
    void makeMousePage();     // 0x14030b5b0, CARTAGRA.exe 0x14036eaa0, LUNARiA.exe 0x14030a070, AIR.exe 0x14030ac30
    void makeTouchPage();     // 0x140305d50, CARTAGRA.exe 0x140369030, LUNARiA.exe 0x1403030f0, AIR.exe 0x1403053d0
    void makeSystemPage();    // 0x14030ce70, CARTAGRA.exe 0x140370260, LUNARiA.exe 0x14030bc30, AIR.exe 0x14030c5d0

    // What a page draws after its rows (OptionsPage::onDraw).
    void drawBasicNotes(OptionsPage& page);     // 0x140305410, CARTAGRA.exe 0x1403682c0, LUNARiA.exe 0x1403023d0, AIR.exe 0x140304770
    void drawTouchNotes(OptionsPage& page);     // 0x140306a50, CARTAGRA.exe 0x140369df0, LUNARiA.exe 0x140303ee0, AIR.exe 0x140306070
    void showLanguagesHint(OptionsPage& page);  // 0x14030f2c0 (the page's onPrepareDraw), and the end of 0x140306a50
    // The words at both ends of the row for the colour of read texts, by the window's colour (OptionsPage::Row::onFrame).
    // 0x140308540, CARTAGRA.exe 0x14036b700, LUNARiA.exe 0x140305d30, AIR.exe 0x140307c20.
    void nameReadColours(OptionsPage::Row& row);
    void drawText2Notes(OptionsPage& page);     // 0x1403096c0, CARTAGRA.exe 0x14036c920, LUNARiA.exe 0x140307120, AIR.exe 0x140308e40
    void drawMouseNotes(OptionsPage& page);     // 0x14030c940, CARTAGRA.exe 0x14036fd20, LUNARiA.exe 0x14030b6e0, AIR.exe 0x14030c090
    void drawSystemNotes(OptionsPage& page);    // 0x14030d9e0, CARTAGRA.exe 0x140370e10, LUNARiA.exe 0x14030c7d0, AIR.exe 0x14030d170

    // ---- for the pages of options_menu_pages.cpp, there too

    // Adds a page with a tab's name and rows. `prepare` sets what the makers of rows go by; `afterRow` is called when the
    // row of that number is made, before the next one.
    std::vector<OptionsPage::Texts> languageWords() const;
    OptionsPage& makePage(OptionsTab tab, const std::function<void(OptionsPage&)>& prepare = {},
                          const std::function<void(OptionsPage&, size_t row)>& afterRow = {});
    void markStartValues(OptionsPage& page, OptionsTab tab);
    // On Keyboard and Mouse the row of `setting` opens the choice of languages while it has the value `languages`.
    void openLanguages(OptionsPage& page, const int* setting, int languages);
    // OptionsPage::onPrepareDraw of the page Touch: its hint kRowAction can be used on the fifth row while two fingers switch
    // the language. 0x14030f2c0, CARTAGRA.exe 0x140372b50, LUNARiA.exe 0x14030e160, AIR.exe 0x14030ea40.
    void prepareTouchHints(OptionsPage& page);
    struct NotePlace {
        int x = 0, y = 0, height = 0;  // of the box, which is noteWidth_ wide
        int textX = 0, textY = 0;
    };
    struct NoteFrame {
        int viewWidth = 0, noteWidth = 0, gap = 0, padding = 0, screenWidth = 0;
        int nextY = 0, left = 0;       // OptionsPage::nextY, extraWidth
    };
    static NotePlace notePlace(const OptionsPagesRules& rules, const OptionsPagesRules::NoteBox& how, const NoteFrame& frame, int height,
                               int textWidth, bool english);
    void drawNoteBox(OptionsPage& page, Text& note, int height, int textWidth, const OptionsPagesRules::NoteBox& how);
    // The sample text below a page, unless the page `neighbour` shows it now: the pages Text 1 and Text 2 stand beside each
    // other, and while one slides to the other the sample stays where it is. Text 1 (ItemSelect::Page::afterDraw, neighbour
    // 1): 0x14030ea10, CARTAGRA.exe 0x140372150, LUNARiA.exe 0x14030da20, AIR.exe 0x14030e2a0. Text 2 (-1): the end of
    // 0x1403096c0.
    void drawSample(ItemSelect::Page& page, int neighbour);

    // ---- shared by the pages (options_menu.cpp)

    // A text of the exe, by language.
    OptionsPage::Texts words(const ExeTexts& where) const;
    // The settings all pages work on.
    Options& options() const;
    // The three texts of a note under the rows: made for noteWidth, `lines` lines, with the letters of the notes' size.
    void setUpNote(LanguageTexts& note, int lines);
    // Draws a note under the last row, in a box with round corners; the widest of its languages stands in the middle.
    void drawNote(OptionsPage& page, LanguageTexts& note, const OptionsPagesRules::NoteBox& how);

    // ---- the parts of onStart(), main() and draw() (options_menu.cpp)
    std::string pictureName(uint32_t where) const;
    void openPictures();
    void addTabs();
    void placeTurnButtons();
    void placeTurnButtonsInMargin();              // LUNARiA.exe 0x140300130: where they stand
    // The name of a picture for onLongStep(), with the platform's word and the screen's width in it. LUNARiA.exe 0x1402ff2b0.
    std::string longStepName(uint32_t where) const;
    void drawTab(ItemSelect::Item& item);         // 0x14030ecd0, CARTAGRA.exe 0x1403725b0, LUNARiA.exe 0x14030dc30, AIR.exe 0x140302100
    void placeTurnButtonsOfCartagra();            // 0x140365120, with their own picture
    struct TurnPlaces {
        std::array<int, 2> back{}, on{};
        std::array<ItemCut, 2> cut{};
    };
    static TurnPlaces turnPlacesOfCartagra(const OptionsLayout& layout, int height, float pictureWidth);
    void openTabsOfCartagra();                    // in 0x1403641a0: the tabs' and the sample window's pictures
    // The row for the shortcut menu opens the window in which the player fills it. 0x140366d40 from 0x14036808b on.
    void openShortcuts(OptionsPage& page);
    void drawTurnButton(ItemSelect::Item& item);  // 0x14030ec20, CARTAGRA.exe 0x1403724c0, LUNARiA.exe 0x14007d6e0
    int shownTab() const;
    bool mayClose();
    bool closeAsked();
    void tellParent();
    bool helpOpen() const;                        // 0x140583aa8, which the port keeps in every page
    int jumpGoal();                               // variable 30003 as 0x14008fa90 reads it
    // KOUSAI_TOSHI.exe (options_menu_newer.cpp)
    void setKousaiDrawing();                      // the hooks INIT 0x140355c10 puts into the rows' drawing
    void addTextTabs();                           // in 0x140353530
    void drawTextTab(const ItemSelect::Item& item);   // 0x1403540c0
    void placeTurnPictures();                     // 0x140354830
    void drawStripSides();                        // in 0x140355980
    void setCartagraDrawing();                    // the hooks CARTAGRA.exe's INIT puts into the rows' drawing

    Engine& engine_;
    std::unique_ptr<OptionsPage::Host> host_;
    OptionsLayout layout_;                  // globals of the exe; `look` in it holds the colours and sizes of the rows
    ItemSelect::OptionsLook listLook_;      // globals, too

    ImageList pictures_;                    // +0xdf8
    PicturePointer<> background_;           // +0x1050: picture 64119
    PicturePointer<> tabsShown_;            // +0x1088: 64132
    std::array<PicturePointer<>, kMostLanguages> tabs_;      // by language; CARTAGRA.exe +0x10e0, the others have none
    std::array<PicturePointer<>, kMostLanguages> tabsOver_;  // +0x10c0: 64135; CARTAGRA.exe +0x1188
    PicturePointer<> tabsPressed_;          // +0x10f8: 64138
    PicturePointer<> picturePreview_;       // +0x1130
    std::array<PicturePointer<>, 2> sampleWindows_;  // CARTAGRA.exe +0x1230, +0x1268
    int sampleWindowShown_ = -1;            // which of them sample_ has
    PicturePointer<> strip_, namePicture_;  // KOUSAI_TOSHI.exe +0x1000, +0x3298
    std::array<PicturePointer<>, 2> turnPictures_;  // KOUSAI_TOSHI.exe: locals of 0x140354830
    PicturePointer<> turnPicture_;          // only CARTAGRA.exe: of the turn buttons
    Image sheet_;                           // 0x140bf2b60, a global
    Image knob_;                            // CARTAGRA.exe +0x3398
    ItemSelect list_;                       // +0x11a0
    GuideButtons hints_;                    // +0x3540
    SlideScreen slide_;                     // +0x40a8
    TextSample sample_;                     // globals from 0x140bf6820 on; setUp() and its pictures belong into onStart()
    // (+0x4118: a render target that nothing makes, see draw().)
    bool drawsRows_ = false;                // +0x60b0: onStart() is through

    // The notes under the rows, each for a row or for what a row is set to; a box of its own for every language.
    int notePadX_ = 0;                      // +0x60b4: between the text and the edge of its box, and above and below it
    int noteGap_ = 0;                       // +0x60b8: between the last row and the box
    int smallRowHeight_ = 0;                // +0x60c4: of the page Mouse, which has a note under the rows (OptionsPage::rowHeight)
    std::array<LanguageTexts, 2> text1Notes_;     // +0x60c8, drawn on the page Text 2
    std::array<LanguageTexts, 5> basicNotes_;     // +0x8108, the last one only in CARTAGRA.exe and LUNARiA.exe
    std::array<LanguageTexts, 5> touchNotes_;     // +0xc188
    LanguageTexts touchOther_;                    // +0x11228
    std::array<LanguageTexts, 6> soundNotes_;     // +0x12248: not used in Kanon.exe
    std::array<LanguageTexts, 2> voiceNotes_;     // +0x18308, +0x19328: not used in Kanon.exe
    std::array<LanguageTexts, 8> keyboardNotes_;  // +0x1a348: not used in Kanon.exe
    LanguageTexts keyboardOther_;                 // +0x22448: not used in Kanon.exe
    std::array<LanguageTexts, 2> mouseNotes_;     // +0x23468
    LanguageTexts systemNote_;                    // +0x254a8
    int noteWidth_ = 0;                     // +0x264c8: of the notes' boxes, as wide as the rows
    int value264cc_ = 0, value264d0_ = 0;   // +0x264cc, +0x264d0
    int value264d4_ = 0, value264d8_ = 0, value264dc_ = 0;  // +0x264d4, d8, dc: for the page Voice
    int value264e4_ = 0;                    // +0x264e4
    int noteRadius_ = 0;                    // +0x264e8: of the box
    ItemSelect::Where lastPlace_;           // +0x264ec: where the list was when the screen was closed
    // Where the two turn buttons stand, back and on: globals that INIT works out (Kanon.exe 0x1405729e8, 0x140572a38).
    std::array<int, 2> turnBackAt_{}, turnOnAt_{};
};

}  // namespace nyan::luca
