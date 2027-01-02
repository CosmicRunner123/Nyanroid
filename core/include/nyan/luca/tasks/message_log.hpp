#pragma once

// The message log (class task::cMessageLog, Kanon.exe 0x140032fa0 to 0x14003e520 and 0x14034ee30 to 0x140350600, object
// 0x140be2010): all messages of the history in one long text that the player scrolls, chooses an entry in, hears its voice
// again and goes back to. It opens over the scene by coming down from above (a finger's flick, the wheel) or by fading in
// (a key), and closes the same ways.
//
//   message_log.cpp        opening, the keys and fingers, scrolling, closing, the page's picture
//   message_log_lines.cpp  the text: laying out the history's entries, what stands behind and beside them
//   early_message_log.cpp  the page of LITBUS_WIN32.exe (tasks/early_message_log.hpp)
//   message_log_wide.cpp   the page of CARTAGRA.exe (0x1403baac0 to 0x1403bc19e), LUNARiA.exe (0x14034d270 to 0x14034eaa7),
//                          HarmoniaFHD.exe (0x140337c30 to 0x1403397f0) and planetarian_SnowGlobe.exe (0x1403601f0 to 0x140361906)
//   message_log_marked.cpp the page of KOUSAI_TOSHI.exe (0x1403a6bb0 to 0x1403a7deb, 0x14006f1f0)
//
// LOOPERS.exe has another class, cBackLog: not checked in LOOPERS.exe, whose code can't be read; it gets this one.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "nyan/luca/context.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;
class ScriptVm;

// What the exes do differently in message_log_lines.cpp.
struct MessageLogLinesRules {
    // Where an entry's empty lines are dropped, "$n" ends a line as "$d" does. CARTAGRA.exe 0x1400445c0 (the word at
    // 0x1404ef7f0); Kanon.exe, LUNARiA.exe and AIR.exe have no such word.
    bool newLineTagEndsLine = false;
    // A wrapped entry's last line goes when it has no forced width and no width (Kanon.exe 0x14003a740, LUNARiA.exe
    // 0x14003bcd0, AIR.exe 0x14003ade0: line +0xc and +6). CARTAGRA.exe 0x1400445c0 also drops it whenever it has no
    // characters (line +4), whatever its forced width.
    bool lastLineWithoutGlyphsGoes = false;
    // With the mouse, the chosen entry can be gone back to only while the mouse is in the picture, above the hints and
    // off the scroll bar, unless the going back is under way, a dialog runs or the chosen frame flickers: CARTAGRA.exe
    // 0x1400434e0 (at 0x1400442e0), LUNARiA.exe 0x14003ac10, AIR.exe 0x140039c70. Kanon.exe 0x14003d4c0 has none of it.
    bool returnLooksAtMouse = false;
    // The lines of a choice made by a task can be gone back to only if the entry has the mark "undo": CARTAGRA.exe 0x1400445c0
    // (entry +0xb44). Kanon.exe, LUNARiA.exe and AIR.exe write a 1.
    bool taskChoiceAsksUndo = false;
    // The lines of a message can be gone back to if the entry has the mark "undo", or if its variable 26019 says so. HarmoniaFHD.exe
    // 0x140039ad0 asks the mark alone.
    bool undoMarkAlone = false;
    // The mark of the voice that sounds: one picture, the lit one or the other (HarmoniaFHD.exe 0x140038af0). The others draw the
    // other one as well, with an alpha of 0.
    bool soundingMarkAlone = false;
};
MessageLogLinesRules messageLogLinesRulesFor(LucaGame game);

// The page of CARTAGRA.exe (0x1403baac0 to 0x1403bc19e), LUNARiA.exe (0x14034d270 to 0x14034eaa7), HarmoniaFHD.exe (0x140337c30) and
// planetarian_SnowGlobe.exe (0x1403601f0): one design that differs in numbers only, but for the chosen entry. Colours are ARGB.
struct MessageLogWidePage {
    enum class Chosen {
        Wide,        // CARTAGRA.exe 0x1403bb9e0, LUNARiA.exe 0x14034e290
        Harmonia,    // HarmoniaFHD.exe 0x140338f00
        SnowGlobe,   // planetarian_SnowGlobe.exe 0x140361030
    };
    Chosen chosenDesign = Chosen::Wide;
    int englishLineSpacing = 0;         // 0 = 11 for 1280 pixels of width
    bool paperFillsScreen = false;      // the background is drawn as large as the screen
    int speakerCell = 64;               // the side of one of the speakers' cells
    int speakerX = 0, speakerY = -8;    // of the speakers' mark, from an entry's corner
    uint32_t speakerOther = 0xffffffff; // the colour of the two marks of an entry that is not the chosen one
    uint32_t speakerStill = 0xffffffff; // the colour of the mark that stands still
    uint32_t thumb = 0;                 // of the scroll bar
    uint32_t groove = 0x505050;
    GuideButtons::Look hints;           // the rows of hints
    // The rows' colours through the function for them (planetarian_SnowGlobe.exe 0x14022c600), and only the texts and the grey box of
    // `hints`; 0 = all of `hints`.
    std::array<uint32_t, 2> hintColours{};
    // HarmoniaFHD.exe: the voice's hint stands at the left, and the closing one is as wide in every language as in the widest.
    bool playHintAtLeft = false, closeHintWidest = false;
    std::array<int, kMostLanguages> barShift{};  // the bar's picture stands so much further right
    std::array<int, 4> hintBox{};       // GuideButtons::boxChange
    bool hintsMayLeaveScreen = false;   // GuideButtons::mayLeaveScreen
    // The strip behind the hints: above, below. The bar's picture on it: the first of the two under a white of 0x32.
    std::array<uint32_t, 2> strip{};
    bool linesEndAboveStrip = false;    // the lines are cut off 2 above the strip, else where the hints' row would begin at the
                                        // lower edge of the screen
    // An entry's box: a shadow, then a line around it.
    uint32_t returnable = 0;            // the game can go back to it
    uint32_t others = 0;                // without its alpha
    std::array<int, 2> othersAlpha{};   // a speaker's voice; words that are no speaker's
    uint32_t sounding = 0;              // while its voice sounds
    bool soundingAlone = false;         // ... which takes the place of `returnable`
    // The chosen entry, drawn with one mode: a ring, and over it a light, without its alpha.
    int chosenMode = 1;
    uint32_t chosen = 0, chosenLight = 0;
    std::array<uint32_t, 4> jumpBox{};  // the box of the word that goes back, a corner each
    // From that box's top + 8 down to the word, the key's picture, the pad's on a screen 1920 wide.
    int wordDown = 0, keyDown = 0, padDown = 0;
};

// The page of KOUSAI_TOSHI.exe: the scene shows through the paper, the entries have no boxes, and beside each stand two marks: one plays
// its voice, one goes back to it. Each has a picture for lying there, for the pointer on it and for the moment after. Where the
// exe has the pictures' names; only for a known build.
struct MessageLogMarkedPage {
    std::array<uint64_t, 3> voiceNames{}, jumpNames{};
    int voiceX = 0, jumpX = 0, markY = 0;  // from an entry's corner
    uint32_t thumb = 0;
    GuideButtons::Look hints;
    uint32_t frame = 0;                    // of the chosen entry
};

// What the exes do differently in message_log.cpp. There are three designs of the page: Kanon.exe 0x14034ee30 with AIR.exe
// 0x14034e590, `wide` and `marked`.
struct MessageLogRules {
    std::optional<MessageLogWidePage> wide;
    std::optional<MessageLogMarkedPage> marked;
    int topMargin = 0;  // INIT: above and below the lines; 0 = 7 for 1280 pixels of width
    int textShift = 0;  // INIT: the text stands so much further right
    int touchX = -1, touchWidth = -1;  // INIT: the column in which the pointer chooses lines; below 0 = the text's own
    // INIT: the colours of a line in a box and of a title (+0x10b18, +0x10b20), and whether the page keeps the hints' lower
    // margin free above its lines, too (+0xd2c), or what the game's style says.
    uint32_t boxColour = 0xffd29600, titleColour = 0xff000000;
    bool marginAbove = true;
    bool languageWaitsForFlash = true;  // slot 1: no other language while the chosen entry flickers
    // START ends skipping and going on alone first, not last, and not if one of the game's own choices has the input.
    bool endsRunModesFirst = false;
    // The page counts as the scene's end for the pictures' cells: they stand still behind it (+0x38b4).
    bool holdsFrames = true;
    // Where the exe has the names of the page's pictures: the background, the bar at the bottom (with the screen's width
    // in it) and the speakers' moving mark. Only for a known build.
    uint64_t paperName = 0, barName = 0, speakerName = 0;
    int speakerCell = 40;  // the side of one of the speaker's cells
    // The text that goes on by itself after a drag. Kanon.exe 0x140037618, LUNARiA.exe 0x140038b98: by at most 46/544 of the
    // height in every frame, and it slows down by width / 1280 a sixtieth of a second. CARTAGRA.exe 0x140041447: by at
    // most 80/720 of the height, downwards times the frame's sixtieths, and it slows down by 1280 / width.
    bool glidesByTime = false;
    // The picture groups that going back to an entry clears: Kanon.exe 8 (0x140035b1f), AIR.exe 9 (in 0x140034030),
    // CARTAGRA.exe 8 and LUNARiA.exe 9 (in 0x14003db20 and 0x140035020).
    int pictureGroups = 8;
    // ---- the page's colours
    // The frame around the chosen entry, without its alpha. Kanon.exe 0x14034fe60, AIR.exe 0x14034f440.
    uint32_t chosenFrame = 0xaa6432;
    // The box with the word that goes back to the entry, without its alpha (0xff, or 0x7f where there is no going back).
    uint32_t jumpBox = 0xd29600;
    // The rim of the entry whose voice sounds. Kanon.exe 0x14034fa20, AIR.exe 0x14034f000.
    uint32_t soundingRim = 0xfffaf0d7;
    // The strip behind the hints: top left, top right, bottom left, bottom right. Kanon.exe 0x14034f810, AIR.exe
    // 0x14034ee10.
    std::array<uint32_t, 4> strip{0xffe1c37d, 0xffe1c37d, 0xffd7aa55, 0xffd7aa55};
    // The bar's picture on the strip takes the strip's colours for its corners (Kanon.exe, 0x140113e10). AIR.exe draws
    // it plain (its 0x1401133c0, Kanon.exe's 0x140114220) and hands `barPlain` over where the alpha goes.
    bool barInStripColours = true;
    uint32_t barPlain = 0;
    // AIR.exe 0x14034f440 (Kanon.exe 0x14034fe60 has none of it): the box of the word that goes back does not light up
    // under the mouse while a dialog runs or the chosen frame flickers.
    bool jumpBoxMindsDialog = false;
};
MessageLogRules messageLogRulesFor(LucaGame game);

class MessageLog : public Task {
public:
    explicit MessageLog(Engine& engine);
    ~MessageLog() override;

    Engine& engine() const { return engine_; }

    // Opens it, unless the history has never been there. `withKey`: it fades in; else it comes down from above. A log that is
    // on its way out begins anew. Kanon.exe 0x140033130, CARTAGRA.exe 0x14003d310.
    bool open(bool withKey);

    // ---- slots. message_log.cpp
    void init() override;          // 11, Kanon.exe 0x140032fe0
    void onStart() override;       // 14, Kanon.exe 0x1400331a0
    void beforeFibers() override;  // 1, Kanon.exe 0x1400338f0
    void main() override;          // 12, Kanon.exe 0x140033980
    void prepareDraw() override;   // 3, Kanon.exe 0x140038270
    void afterCapture() override;  // 17, Kanon.exe 0x140038590
    void draw(DrawStep step) override;  // 18, Kanon.exe 0x140038710
    // message_log_lines.cpp
    void onLanguageChange() override;   // 68, Kanon.exe 0x1400387b0
    void onEnd() override;              // 25, Kanon.exe 0x14003a660
    void resetFields() override;        // 26, Kanon.exe 0x14003a620

    // It is on the screen and neither comes nor goes. In Kanon.exe 0x140175b90, CARTAGRA.exe 0x1400239e0 | the texts
    // (FontStore::choiceMoves).
    bool atRest() { return startedWithParents() && scriptWaits && !leaving_ && !pageFade_.busy(); }

    // ---- wanted by others (CustomSelect::writeLog): the colour of a line in a box, 0x140bf2b28.
    uint32_t boxColour() const { return boxColour_; }

protected:
    // What buildLines() writes into a line's TextLine::user: [0] kFirstVoice - n for an entry whose voices begin at n of
    // `voices_` (kFirstVoice itself: no voice), -2 for the choice the player made, -1 for a line in a box (a text of kind
    // 102, a task's lines without a voice); [1] how many entries of the history lie behind it, 0 = the newest; [2] 1 = the
    // game can go back to it.
    static constexpr int kFirstVoice = -8;

    // By language, as the exe keeps them; an unknown language counts as the first one.
    using ByLanguage = std::array<int, kMostLanguages>;
    int language() const;  // 0x140514d64, 0 when it is above the game's last
    int here(const ByLanguage& numbers) const { return numbers[static_cast<size_t>(language())]; }

    // ---- message_log.cpp

    // Sizes, pictures, texts and hints of one opening. Kanon.exe 0x14034ee30 (from onStart()).
    virtual void setUpPage();
    // The page into the picture that is on show. Kanon.exe 0x14034f810.
    virtual void drawPage();
    // The same four of MessageLogRules::wide (message_log_wide.cpp).
    void setUpWidePage(const MessageLogWidePage& page);
    void drawWidePage(const MessageLogWidePage& page);
    void drawWideEntryBox(const MessageLogWidePage& page, int x, int y, int width, int height, int kind, int read);
    void drawWideChosenBox(const MessageLogWidePage& page, int x, int y, int width, int height, int alpha, bool canReturn);
    void drawHarmoniaChosenBox(int x, int y, int width, int height, int alpha, bool canReturn);
    void drawSnowGlobeChosenBox(int x, int y, int width, int height, int alpha, bool canReturn);
    // The same of MessageLogRules::marked (message_log_marked.cpp).
    struct Marked {
        explicit Marked(Engine& engine);
        Image glow;                 // +0xee28: over the mark of a voice that sounds
        double since = 0.0;         // +0x10fe0: FrameClock::now() when it began to
        std::array<Image, 3> jump;  // +0x10fe8, +0x131a0, +0x15358
        RenderPicture scene;        // +0x1b258: what lies behind the page
        std::array<TouchAreas::Box, 32> places{};  // +0x1b038: where the marks that go back stand
        int count = 0;                             // +0x1b238
    };
    void setUpMarkedPage(const MessageLogMarkedPage& page);
    void drawMarkedPage();
    void keepScene();  // KOUSAI_TOSHI.exe 0x1403a77b0
    void drawMarkedLines(Text& text, int scroll, int height);
    void drawJumpMark(const Text& text, int line, int y, bool lit);
    bool pointerOnJumpMark() const;  // KOUSAI_TOSHI.exe 0x1400735b0
    std::unique_ptr<Marked> marked_;
    // Shared by all: the texts' sizes and the box of the lines; the hints; the pictures, whose names the exe holds.
    void setUpLines(int visibleLines);
    void addHints();
    void openNamed(Image& image, uint64_t name);
    // The mouse is on the box that goes back to the entry, above the hints. Kanon.exe 0x140285d20 and what is around it.
    bool mouseOnJumpBox(bool mindsDialog) const;
    // How bright that box is after a tap: it flickers for 12 units; main() waits for the -1 at their end.
    int jumpBoxShine();
    // The page is drawn although it isn't open yet. Kanon.exe 0x140039110.
    void drawHidden();

    // The box behind an entry, in the text's pixels. `kind`: 0 words without a voice, 1 a voice that is no speaker's, 2 a
    // speaker's voice, 3 the same while it sounds, 4 the choice the player made (0 and 4 draw nothing); `read` is the first line's
    // user[2]. Kanon.exe 0x14034fa20. (Declared by "log-2", who calls it; it is message_log.cpp's.)
    void drawEntryBox(int x, int y, int width, int height, int kind, int read);
    // The chosen entry's frame, and `chosenBoxes_`. `textLeft`: how far the entry's text reaches to the left of the lines
    // (0 or less); `lineY`: the line that is being drawn; the 0 is the exe's. Kanon.exe 0x14034fe60. (As above.)
    void drawChosenBox(int x, int y, int width, int height, int textLeft, int lineY, int zero, int alpha, bool canReturn);

    // ---- message_log_lines.cpp

    // Lays out the whole history, the newest entry first: the exe's thread (Kanon.exe 0x14003a740). Here it runs in
    // `builder_` and calls builderPause() where the exe leaves its critical section, behind each entry.
    void buildLines();
    // What stands behind the lines on show: Text::onScroll. Kanon.exe 0x140039750.
    virtual void drawBehindLines(Text& text, int scroll, int height);
    // The hints for the chosen entry, usable or not, and both rows. Kanon.exe 0x140039470.
    void drawHints();
    // The chosen entry is on the screen. Kanon.exe 0x140039150.
    bool chosenIsSeen();
    // The player may go back to the chosen entry. Kanon.exe 0x14003d4c0.
    bool chosenCanBeReturnedTo();
    // The pointer is on one of the marks beside the lines (`marks_`). Kanon.exe 0x14003d3b0.
    bool pointerOnMark() const;
    bool pointerOn(const std::array<TouchAreas::Box, 32>& places) const;
    // The line that `chosenLine_`'s entry has to end above to be on show whole, and what follows from it: `hasHistory_`.
    void findChosenHistory(int scroll);

    // Small pieces the exe writes out in many places.
    const TextLine& rawLine(int place) const;    // a line by its place in the store
    const TextLine& numberedLine(int number) const;  // ... by its number from the oldest, unchecked as in the exe
    float scrollNow();                           // Kanon.exe 0x14003e730 on the text's scroll
    void putScroll(float line);
    int entryEnd(int line) const;                // the last line of the entry a line belongs to
    static int topOf(const Text& text, const TextLine& line);
    void addMark(const Image& mark);
    static void addMark(std::array<TouchAreas::Box, 32>& places, int& count, const Image& mark);
    // Parts of buildLines(): one entry of the history is laid out in `entry_`, then its lines go in front of `text_`'s.
    void lookForEntries();                      // the sizes and colours an entry's text has
    virtual int layOutMessage(Context& entry, int number, bool newest, int& glyphsBefore);  // -1: it leaves no lines
    virtual int layOutTitle(Context& entry, int number);
    virtual int layOutTaskLines(Context& entry, int number);
    virtual int layOutChoice(Context& entry, int number, int item);
    void markHead(TextLine& line);              // an entry's first line: room above it
    void frameLine(TextLine& line);             // a line in a box of its own colour
    void addVoice(int16_t gap, int32_t voice);
    void takeEntryLines(int first, int glyphsBefore);
    void placeLines(int from);                  // every line's y, from the oldest
    void setBottomLine();
    // The texts of a choice's items. splitChoice() of select_win.hpp; false: none.
    bool choiceTexts(std::array<std::u16string, 16>& items, const std::u16string& text, Context& entry);

    // Gives the frame back when the builder has worked long enough in it (not in the exes, whose thread runs beside the
    // game's); buildLines() calls it with everything in order.
    void builderPause();
    bool building() const { return builder_.created() && builder_.canRun(); }  // the thread +0x10898 still runs

    // ---- shared by both files

    Engine& engine_;

    Text text_;    // +0xdf8: all lines; 3000 at most
    Text entry_;   // +0x1358: one entry while it is laid out
    // Fields of the text only the log uses.
    float playingLine_ = -1.0f;  // +0xf2c (T +0x134): the line whose voice sounds, -1 = none
    float chosenLine_ = -1.0f;   // +0xf30 (T +0x138): the first line of the chosen entry
    double chosenAt_ = 0.0;      // +0xf40 (T +0x148): FrameClock::counter(), from which its light pulses
    int flashing_ = 0;           // +0xf48 (T +0x150): counts down while the entry the player goes back to flashes

    float scrollTo_ = 0.0f;  // +0x3858: the line the text scrolls to
    int linesReady_ = 0;     // +0x385c: all of them once the builder has finished
    int bottomLine_ = 0;     // +0x38d0: the line at the top when the text is scrolled to its end
    int touchX_ = 0;         // +0x38c0: the column in which the pointer chooses lines; below 0 = the text's own
    int touchWidth_ = 0;     // +0x38c4
    bool titlesOnly_ = false;  // +0x38b3

    enum class Lines { None = 0, Building = 1, PageReady = 2 };
    Lines lines_ = Lines::None;  // +0x10874: PageReady as soon as the entries fill the screen

    std::unique_ptr<Context> context_;   // +0x39f8: an entry's state, read from the history; there while buildLines() runs
    int contextOf_ = -1;                 // +0x3a00: which entry it is
    int contextPart_ = 0;                // +0x3a04
    std::vector<int32_t> voices_;        // +0x3a08: the voices of all entries, each entry's ended by a 0; 0x10000 of them
    std::vector<int16_t> voiceGaps_;     // +0x3a10: ms to wait behind each of them
    int voiceCount_ = 0;                 // +0x10878
    int playing_ = -1;                   // +0x3a18: which of voices_ sounds, -1 = none
    int nextPlaying_ = -1;               // +0x3a20
    int hasHistory_ = 0;                 // +0x3a38: the history number of the chosen entry if it is on show, else 0

    int topHeight_ = 0;      // +0x107e8: what the hints and the frame take at the bottom
    ByLanguage lineWidth_{};    // +0x107ec
    ByLanguage textSize_{};     // +0x107f8
    ByLanguage textSpacing_{};  // +0x10804
    ByLanguage lineSpacing_{};  // +0x10810
    ByLanguage above_{};        // +0x1081c: room above an entry's text
    ByLanguage gap_{};          // +0x10828: ... and in front of the entry
    ByLanguage closeKeep_{};    // +0x10834
    ByLanguage commaKeep_{};    // +0x10840

    bool outside_ = false;  // +0x10908: the chosen entry counts as seen
    std::array<TouchAreas::Box, 32> marks_{};  // +0x10914: where the speakers stand
    int markCount_ = 0;                        // +0x10b14
    uint32_t boxColour_ = 0xffd29600;    // +0x10b18
    uint32_t boxColour2_ = 0;            // +0x10b1c
    uint32_t titleColour_ = 0xff000000;  // +0x10b20

    Image bar_;                      // +0x3d48: at the bottom
    std::array<Image, 2> speaker_;   // +0x5b28, +0x7908: of the entry under the pointer: still, moving
    std::array<Image, 2> speaker2_;  // +0x96e8, +0xb4c8: the same
    Image paper_;                    // +0xd300: the page's background

    // ---- fields of message_log.cpp that message_log_lines.cpp writes too. Declared by "log-2", who needed them first, from
    // what its functions do with them: "log-1" may give them better names (they are used in message_log_lines.cpp's onEnd(),
    // resetFields() and drawHidden() only).
    bool pageOpen_ = false;         // +0x38b1: drawPage() draws; true while main() runs, false after END
    bool pageDrawnHidden_ = false;  // +0x38b2: set by drawHidden(), 0 at START
    bool holdsFrames_ = false;      // +0x38b4: ImageWorld::framesStandStill follows the log (0x1414ccf2c); END clears it
    Fader<int> pageFade_;           // +0x38d8: holds the task's height and rises in 12 frames when the log opens
    int at386c_ = 0;                // +0x386c: 16 at START, 0 at END
    int at3874_ = 0;                // +0x3874: 0 at START and END
    int pageY_ = 0;                 // +0x38a8: where the page stands, 0 at START
    GuideStyle guide_;              // +0xc78 to +0xd30: the task's own copy of the rows' look; INIT changes bottomMargin
    GuideButtons hints_;            // +0xf0e0: the two rows of hints at the bottom; hint 0 plays the voice, hint 1 goes back
    GuideButtons hints2_;           // +0xfc48
    std::array<std::array<int32_t, 4>, 2> chosenBoxes_{};  // +0x1084c: x, y, width, height; 0x14034fe60 fills them
    int mouseOn_ = 0;               // +0x1090c: main(): 0 nowhere, 1 on a speaker's mark, 2 on the lines
    bool skipsBlankLines_ = false;  // +0x1087c: buildLines() drops empty lines at the beginning of an entry
    int closing_ = 0;               // +0x3cb0: 0, 1 or -1 in main()
    Fader<int> closeSlide_;         // +0x3cb8: put to 0 at START and END
    int builderAsked_ = 0;          // +0x1086c: main() sets 1 and waits until it is 0 again; 0 when the task closes

    // ---- message_log.cpp alone

    // One frame of the exe's thread: runs the builder until it pauses (see builderPause()).
    void runBuilder();
    // Waits until the builder has finished. Kanon.exe 0x14003e100, and written out in 0x140033980.
    void joinBuilder();
    // The line at a height of the screen, with the fraction cut off: 0x1401703d0 and 0x140170670 as main() calls them.
    float lineAtY(float y);
    // Moves `chosenLine_` back to its entry's first line. False: it ran off the top, and stands at 0 now.
    void chosenToEntryStart();
    bool chosenToEntryStartChecked();
    bool hintPressed(int id);      // of either row; Kanon.exe 0x140220260 written out
    void scrollThere(int frames);  // the text scrolls to `scrollTo_`
    // The pointer is in the column of the lines, between the text's top and bottom.
    bool pointerInLines(int left, int width) const;
    // The pointer is in the chosen entry's box (`chosenBoxes_[0]`). Kanon.exe 0x1402a6ac0.
    bool pointerInChosenBox() const;
    // The pad's stick as a number of pixels. Kanon.exe 0x140286b30.
    float stickScroll(int range, int divisor) const;
    // The parts of main() (0x140033980) in their order.
    bool waitForPage();                 // true = the player closed it while it opened
    void closeNow();
    void goBackToChosen();              // after the question was answered with yes
    void playChosen(float top);
    // True: another entry was chosen.
    bool chooseAbove(float top);
    bool chooseBelow();
    virtual int keyFrames() const { return 8; }  // the text scrolls to the entry a key chose
    // chooseBelow(): so much under a line has to be on the page, too.
    virtual std::array<float, 2> roomBelow() const { return {static_cast<float>(here(above_)), static_cast<float>(here(gap_) / 2)}; }
    void followMouse(int left, int width);

    bool withKey_ = false;          // +0x18b8: opened with a key, so it fades; else it comes down
    RenderPicture page_;            // +0x18c0: the page while it fades
    int wait_ = 0;                  // +0x3894: counted down by main(); nothing of Kanon.exe sets it
    float dragFrom_ = -1.0f;        // +0x389c: scrollTo_ when the finger began to drag; -1 = no drag, -2 = not before it is up
    float dragPixels_ = 0.0f;       // +0x38a0: Text::scrollPixels() then
    float glide_ = 0.0f;            // +0x38a4: pixels a frame the text goes on by after a drag
    int dragState_ = 0;             // +0x38ac: 1 = dragged far while held still before, 2 = and the text has moved
    bool leaving_ = false;          // +0x38b0: main() is on its way out
    int textShift_ = 0;             // +0x38b8: the text stands so far right of the middle
    int topMargin_ = 0;             // +0x38bc
    bool windowShown_ = false;      // +0x38d4: the message window's picture was on show at START
    Fader<int> pageAlpha_;          // +0x3968: 255, rises in 16 frames when the log opens with a key
    int pointed_ = 0;               // +0x3a3c: the chosen entry was chosen by a long press
    bool noKeyAtStart_ = false;     // +0x3a40
    int barDrag_ = 0;               // +0x3a44: the scroll bar: 1 = pressed beside the thumb, 2 = the thumb is dragged
    bool startsSaveData_ = false;   // +0x3a48: SaveDataMan starts with mode 5 when the log has closed; nothing of Kanon.exe sets it
    bool atBottom_ = false;         // +0x3a49: the text stood at its end when the pointer came down
    float barGrab_ = 0.0f;          // +0x3a4c: where the thumb was taken
    float barFrom_ = 0.0f;          // +0x3a50: scrollTo_ then
    bool slidesOut_ = false;        // +0x3a54: closed with pad B or Y: it goes out upwards even if it had faded in
    TouchAreas areas_;              // +0x3a58: 2 = a strip 40 wide at the left, 1 = around the scroll bar
    TouchAreas closeAreas_;         // +0x3be8: 0 = the strip at the bottom from which the page is pushed up
    double tapFlash_ = 0.0;         // +0x10b28: drawChosenBox(): units the tapped box still flickers
    MessageLogRules pageRules_;
    int markWidth_ = 0;             // +0x10910: room for the speakers' marks right of the column
    int topInset_ = 0;              // +0xd2c: every task has it from the game's style; INIT makes it the rows' bottom margin

    Fiber builder_;
};

}  // namespace nyan::luca
