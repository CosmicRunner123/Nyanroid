#pragma once

// The small window over the picture gallery in which the player chooses the music that plays there (class task::cBGMSelect,
// Kanon.exe vtable 0x14048e620, object 0x1410edff0; CARTAGRA.exe 0x1404fe490, LUNARiA.exe 0x14048b660, AIR.exe 0x140486970): a
// numbered list of tracks, those that haven't been heard yet left out. A choice plays at once, and the window stays open.
// A child of the gallery. (The exes' list of voices would open it, too, but none of them registers that task.)

#include <array>
#include <string>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/music_tracks.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

// Where the exes differ. Kanon.exe's stand here.
struct BGMSelectRules {
    bool ownTrackIsTitles = true;           // the track of nobody's choice is the title's; else (AIR.exe) it is silence
    // ---- the rows
    int rows = 10, rowHeight = 64;          // as many as are seen
    int textSize = 30, textSpaceWidth = 9;  // 0x141651480, 0x1416514c8
    std::array<int, kMostLanguages> numberSize{28, 28, 28, 28, 28};     // 0x140572f00, by language; the third comes from the start-up code (0x14001c2b0)
    std::array<int, kMostLanguages> numberDown{-2, -2, -2};     // 0x140572f10, 0x14001c300
    int rowRoom = 37;                       // beside number and name
    int headingSize = 27;
    int headingRoom = 40;                   // between heading and hint. (Kanon.exe adds 40.5 and cuts the sum: the same)
    bool headingByItsLanguage = true;       // the heading is measured in the font of its language; else in the one in use
    int scrollRoom = 16;                    // for the scroll bar
    // ---- a row's look. A pair: for any row and for the chosen one
    int radius = 8, inset = 4;              // of the box in the row
    // Kanon.exe 0x140522078, CARTAGRA.exe 0x14059fe38, LUNARiA.exe 0x140523d38, AIR.exe 0x14051c288; alpha 0 = no box
    std::array<uint32_t, 2> row{0x00ffffff, 0x00ffffff};
    std::array<uint32_t, 2> glow{0x4cffc850, 0x4cffc850};   // 0x1405225a8: under the cursor
    std::array<uint32_t, 2> shine{};        // and over that once more in style 9; hasShine
    bool hasShine = false;
    uint32_t ring = 0xffe1b450;             // around the chosen one, three times
    int noteSize = 29;                      // the note before the chosen one
    uint32_t note = 0xffe1b450, number = 0xffe1b450;
    // KOUSAI_TOSHI.exe 0x140203600: a picture before every track but the silence, one for the chosen one and one for the others, in
    // place of ring, note and number; and under the cursor a border of four bars in place of the boxes.
    std::array<int, 2> mark{};              // 0 = none
    bool glowIsBorder = false;
    struct NameLook {
        uint32_t colour = 0xffffffff;
        int style = 0;
        uint32_t back = 0xff000000;
    };
    std::array<NameLook, 2> name{};         // 0x140572f30, 0x140572f20
    // ---- the scroll bar
    int barFromRow = 4;                     // from the bar's place to its thumb
    int barGroove = 3;                      // the groove's left edge is so much left of that ...
    float barGrooveWidth = 4.0f;
    int barThumbInset = 1;                  // of the thumb at each side ...
    int barThumbLess = 0;                   // ... and so much narrower still
    int barThumbRadius = 4;                 // of 1280
    uint32_t barGrooveColour = 0xff501e00, barThumbColour = 0xffffffff;
    // ---- the window
    uint32_t shade = 0xbe000000;            // behind it
    int windowRadius = 8, windowSide = 8, windowTop = 47, windowBelow = 11;
    uint32_t window = 0xbf823c14;
    int headingUp = 35;
    uint32_t heading = 0xffffffff;
    int hintUp = 38;
    std::array<int, 2> hintUpMore{8, 6};    // on a screen 1280 wide, on others
    bool hintInWindow = false;              // the hint ends at the window's edge less the gap; else at the rows'
    uint32_t line = 0;                      // a box right behind the rows, 0 = none ...
    int lineAround = 2;                     // ... and so much larger, of 1280
    int up = 40, down = 38;                 // how the rows stand on the screen: less `up`, in the middle, and `down` lower
    // ---- the hints' look (slot 11)
    int hintLineHeight = 0;                 // 0 = the game's
    int hintLift = 0;                       // of 1280, half of it: pictures and texts of the hints higher ...
    std::array<float, kMostLanguages> hintTextLower{};  // only the texts, by language (planetarian_SnowGlobe.exe 0x1401c6d40)
    bool hintWidest = false;                // the closing hint is as wide as in its widest language (Harmonia's 0x1401b6e70)
    bool hintLowerAt35 = true;              // ... or lower, if the game's rows are 35 high (Kanon.exe 0x1401bc020, AIR.exe 0x1401c0d60)
    std::array<uint32_t, 2> hintBox{0xfff0f0f0, 0xffe6e6e6}, hintOver{}, hintGreyBox{0x50f0f0f0, 0x50e6e6e6};
    bool hintNoShine = false;
    uint32_t hintText = 0xff000000;
    std::array<uint32_t, 3> hintGreyText{0x50000000, 0x50000000, 0};
    bool ownHintText = true, ownHintOver = false;
    uint32_t hintHighlight = 0xffe6d296;
    bool hintMayLeaveScreen = true;         // byte 0x14048399f, asked at 0x1401bc594: `line` is none; CARTAGRA.exe 0x14021dd80, LUNARiA.exe
                                            // 0x1401b94dd and AIR.exe 0x1401c1257 ask the same of theirs
};
BGMSelectRules bgmSelectRulesFor(LucaGame game);

class BGMSelect : public Task {
public:
    explicit BGMSelect(Engine& engine);

    // Opens it under a heading of its own, with a second hint that goes back to the title's track. `chosen` holds the number of
    // the track, below 0 = the title's; it has to outlive the window. Kanon.exe 0x1401bc260, AIR.exe 0x1401c0ff0; written out in
    // the gallery's MAIN of CARTAGRA.exe (0x1400c0e00) and LUNARiA.exe (0x14006d0e0).
    void open(int& chosen);
    // Under another heading and without that hint: below 0 is silence then. Kanon.exe 0x1401bc1e0, LUNARiA.exe 0x1401b91f0,
    // AIR.exe 0x1401c0f50. Only the list of voices calls it, which no game has.
    void open(const std::array<std::u16string, kMostLanguages>& heading, int& chosen);

    void beforeFibers() override;       // 1, Kanon.exe 0x1401bc2e0, CARTAGRA.exe 0x14021db20, LUNARiA.exe 0x1401b9270, AIR.exe 0x1401c1090
    void prepareDraw() override;        // 3, 0x1401be870, 0x140220220, 0x1401bb850, 0x1401c3540
    void main() override;               // 12, 0x1401bc320, 0x14021db60, 0x1401b92b0, 0x1401c10d0
    void listFiles(FileList& files) override;  // 31, KOUSAI_TOSHI.exe 0x140201b50
    void draw(DrawStep step) override;  // 18, 0x1401bea20, 0x1402204a0, 0x1401bba00, 0x1401c3700

private:
    size_t languageNow() const;
    int ownTrack() const;
    int current() const;       // the track that counts as chosen
    int shownWidth() const;    // of the rows, in the language of now
    void measure();
    void addRows();
    bool closeAsked();
    bool ownTrackAsked();
    void backToOwnTrack();
    void drawRow(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x1401bdcd0, 0x14021f560, 0x1401bab90, 0x1401c29d0
    void drawNumber(int number, int x, int y);                         // in it
    void drawBar(int x, int y, int w, int h, float thumbAt, int thumbLength);  // 0x1401bf310, 0x140220f20, 0x1401bc300, 0x1401c3ff0

    Engine& engine_;
    BGMSelectRules rules_;
    std::vector<MusicTrack> tracks_;  // the first one stands for silence
    SlideScreen slide_;                     // +0xdf8
    ItemSelect list_;                       // +0xe68
    GuideButtons hints_;                    // +0x3208
    std::array<Image, 2> marks_;            // rules_.mark: KOUSAI_TOSHI.exe 0x1412a21b0, 0x1412a4370
    bool hasOwnTrack_ = false;              // +0x3d70: `chosen` below 0 is the title's track, and the second hint is there
    std::array<std::u16string, kMostLanguages> heading_;  // +0x3d78
    AskedFader<int> shade_;                 // +0x3df0
    std::array<int, kMostLanguages> rowWidth_{};         // +0x3e80, by language
    std::array<int, kMostLanguages> numberWidth_{};      // +0x3f98
    int* chosen_ = nullptr;                 // +0x3e90
};

}  // namespace nyan::luca
