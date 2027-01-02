#pragma once

// The page of the title's extras that plays the game's music (class task::cMusic, Kanon.exe vtable 0x140487af0, object
// 0x140f291c0; CARTAGRA.exe 0x1404f7030, LUNARiA.exe 0x140484af8, AIR.exe 0x14047fc70): a list of all pieces, two columns of
// six, those not heard yet without their titles. Choosing one plays it, choosing the one that plays stops it. While the page is
// open the music is louder than the options say.
//
// Not here: its child task::cMusic::cVolumeSetting (vtable 0x140487850, 0x1400841f0 to 0x140085a4f), sliders for the loudness
// of every piece, which only opens with the developers' switch 0x140583b0c (CARTAGRA.exe 0x1405c1de8, LUNARiA.exe 0x14058914c,
// AIR.exe 0x14057d58c), and the hint for it.
//
// LOOPERS.exe has another class (cMusicMode), which can't be read. SummerPocketsRB.exe has this one, but where it keeps the
// titles isn't known (not checked in SummerPocketsRB.exe): there MAIN fails with a clear message.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/music_tracks.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/extra_look.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;

// Where the exes differ.
struct MusicRules {
    // How a piece is drawn.
    enum class Rows {
        Painted,  // Kanon.exe 0x140083de0, AIR.exe 0x1400844c0: strips of one sheet
        Frames,   // CARTAGRA.exe 0x1400db570: strips of one sheet, frames of another one
        Bars,     // LUNARiA.exe 0x140084090: bars of three cells, as long as the title needs
        Sheet,    // HarmoniaFHD.exe 0x140082d50: strips of one sheet, and a panel beside the list
        Lines,    // planetarian_SnowGlobe.exe 0x140089430: the titles alone, with a line under the one that is chosen
        Whole,    // KOUSAI_TOSHI.exe 0x1400b9bc0: pictures of bars in three lengths
        Panel,    // guess, from the pictures alone: SummerPocketsRB.exe's lists of painted titles on one panel
    } rows = Rows::Painted;
    bool titlesPainted = false;            // Painted: a strip of the sheet with the title lies under the text (Kanon.exe)
    int page = 1;                          // its number among the pages of the common look (ExtraLook::open)
    std::vector<int> files;                // slot 31, beyond the ones all pages need
    // Behind everything; 0 = the common look has it. The second and third when the variables 12076 and 12077 are set.
    std::array<int, 3> backgrounds{};
    int cells = 0;                         // the sheet of the strips or bars
    int frames = 0;                        // Frames: the one of the frames
    std::array<int, 3> barRows{200, 274, 348};  // Bars: where the bar, the one of what plays and the light begin
    bool longTitles = true;                // Bars: the last ones have longer bars in English
    uint32_t hintColour = 0xffd7462d;      // Bars
    int plateX = 0;
    int mark = 0;                          // Bars: beside the piece that plays
    int plate = 0;                         // Bars: behind the title at the bottom
    uint64_t unheardText = 0;              // where the exe has what stands for the title of a piece not heard yet
    // ---- the list
    bool inRows = false;                   // the pieces go from the left to the right, then to the next row (HarmoniaFHD.exe)
    int columns = 2, rowCount = 6;
    int stepX = 0, stepY = 0, itemWidth = 0, itemHeight = 0;
    int listWidth = 0, listY = 0;          // the list stands in the middle
    int listX = -1;                        // or here
    int turnY = 0;                         // of the buttons that turn the pages
    bool pageMarks = false;                // the marks between the hints say which page it is
    // ---- the titles
    std::array<int, kMostLanguages> textSizes{};  // 0 = textSize
    int top = 0;
    int unheardSize = 0;                   // 0 = as the others
    int textSize = 30, spaceWidth = 9, alignX = 0, left = 40, right = 40;
    int shiftX = kUnset, shiftY = kUnset;
    uint32_t textColour = 0xffffffff, unheardColour = 0x50ffffff;
    // ---- the rest
    int trophy = 0;                        // given when everything has been heard, 0 = none
    // Nothing counts as chosen when the page opens, even if a piece sounds (AIR.exe 0x140082be0).
    bool opensWithNone = false;
    // The language key works on the page, and a finger on a list that is being turned is used up by the change (slots 1 and 69 of
    // CARTAGRA.exe 0x1400d9cb0, 0x1400d9cf0, LUNARiA.exe 0x1400820d0, 0x140082110, AIR.exe 0x140082c10, 0x140082c50).
    bool languageKey = false;
    bool secondChannel = false;            // SoundPlayer::playSystem() picks the channel of the page's sounds (CARTAGRA.exe)
    bool drawsPageNumber = false;          // ExtraBase::drawPageNumber
    // The title and the credits of the piece that plays stand at the bottom; and variable 12013 opens the pieces 100029 and
    // 100030 (LUNARiA.exe 0x140083d30, 0x140081f20).
    bool showsCredits = false;
    bool seenShown = true;                 // drawSeen(); planetarian_SnowGlobe.exe has none here
    // What the titles are cleaned of, and what stands in its place, from the player's exe: two addresses each
    // (planetarian_SnowGlobe.exe 0x140088b70).
    std::array<std::array<uint64_t, 2>, 3> replaced{};
    uint64_t noteSign = 0;                 // Lines: beside the piece that plays
    };
MusicRules musicRulesFor(LucaGame game);

class Music : public ExtraBase {
public:
    explicit Music(Engine& engine);
    ~Music() override;                         // 0, Kanon.exe 0x140082010 (0x140081af0)

    void init() override;                      // 11, 0x140082050
    void main() override;                      // 12, 0x1400822d0
    void onStart() override;                   // 14, 0x140082280
    void beforeFibers() override;              // 1, only in the others
    void afterFibers() override;               // the loudness goes on; in the exe the sound channel does that itself
    void draw(DrawStep step) override;         // 18, 0x140083d50
    void resetFields() override;               // 26, 0x140084120
    void listFiles(FileList& files) override;  // 31, 0x1400821f0
    void onLanguageChange() override;          // 68, 0x1400822c0
    int total(int group) override;             // 83, 0x140084130
    int unseen(int group) override;            // 84, 0x140084140

    // The loudness of a piece as the script's volume: 10 to the power of tenths of a dB / 10 / 20, in single precision (in
    // 0x1400822d0). The page's own is that of kPageTenths times the option.
    static float gainOf(int tenths);
    static constexpr int kPageTenths = 39;     // +0xc750, set in 0x140081cb0

private:
    // Parts of 0x1400822d0.
    void openPictures();
    void addItems();
    void addPiece(int index);
    void openSound();
    void choose();
    void playSystem(int sound);
    bool closeAsked();
    bool listBusy() const;                     // 0x140026950
    void findShown();                          // LUNARiA.exe 0x140081f20 and in 0x140082160

    bool heard(int number) const;
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);        // 0x140083de0, AIR.exe 0x1400844c0
    void drawFramed(ItemSelect::Item& item, ItemSelect::Cursor& cursor);      // CARTAGRA.exe 0x1400db570
    void drawBar(ItemSelect::Item& item, ItemSelect::Cursor& cursor);         // LUNARiA.exe 0x140084090
    void drawOnPanel(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawPanel();
    void drawShown();                          // in LUNARiA.exe 0x140083d30
    // ---- music_newer.cpp: HarmoniaFHD.exe, planetarian_SnowGlobe.exe and KOUSAI_TOSHI.exe
    void openSheet();                          // in HarmoniaFHD.exe 0x140080e20
    void openTitleBox();                       // in planetarian_SnowGlobe.exe 0x140087170
    void openBars();                           // in KOUSAI_TOSHI.exe 0x1400b7b60
    void addNewerHint();                       // the hint that closes the page, in the page's colours
    void drawOfSheet(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawOnLine(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawWhole(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawWritten();                        // HarmoniaFHD.exe 0x140082fe0
    void drawTitleBox();                       // in planetarian_SnowGlobe.exe 0x140088b70
    static std::u16string withoutTags(std::u16string title);  // in KOUSAI_TOSHI.exe 0x1400b97e0
    const std::u16string& inLanguage(const std::array<std::u16string, kMostLanguages>& texts) const;

    Engine& engine_;
    MusicRules musicRules_;
    std::vector<MusicTrack> pieces_;           // 0x1410f1f70
    std::array<std::u16string, kMostLanguages> unheardTitle_;
    ExtraLook look_;
    ImageList basePictures_;                   // +0x5ba8
    ImageList pictures_;                       // +0x8b38
    ImageList itemPictures_;                   // +0x8d90
    ItemSelect list_;                          // +0x8fe8
    int count_ = 0;                            // +0xb38c
    int gaps_ = 0;                             // +0xb390: of them no pieces, only free places in the list
    int playing_ = 0;                          // +0xb394: the number of the piece that was chosen
    // Cuts of the sheets. Painted: +0xb4e8 a row, +0xb520 the one that plays, +0xb558 the light of the cursor, +0xb600 the sign
    // beside the one that plays, +0xb638 the titles. Frames: CARTAGRA.exe +0xbbe8, +0xbc90, +0xbc58, -, -, and two more.
    std::array<std::array<PicturePointer<Image>, 2>, kMostLanguages> painted_, paintedNow_;  // Rows::Panel, by language: the titles; what plays
    PicturePointer<Image> row_, playingRow_, light_, sign_, titles_;
    PicturePointer<Image> unheardRow_;         // CARTAGRA.exe +0xbbb0
    PicturePointer<Image> frame_;              // CARTAGRA.exe +0xbc20
    PicturePointer<Image> panel_, panelPlaying_, rule_;  // HarmoniaFHD.exe +0xb458, +0xb490, +0xb4c8
    // KOUSAI_TOSHI.exe +0x9940, +0x99e8, +0x9a90, +0x9b38: a bar, the one that plays, the lights of both; short, long, long in English.
    std::array<std::array<PicturePointer<Image>, 3>, 4> bars_;
    PicturePointer<Image> cells_;              // LUNARiA.exe +0xb588 to +0xb668: the same picture five times
    PicturePointer<Image> mark_;               // LUNARiA.exe +0xb6d8
    PicturePointer<Image> plate_;              // LUNARiA.exe +0xb710
    std::vector<int> tenths_;                  // +0xc758: the loudness of every piece in tenths of a dB
    bool shown_ = false;                       // +0x5ba0
    Fader<int> loudness_;                      // the music channel's +0x20, see SoundChannel::ownVolume
    bool ownLoudness_ = false;
    int shownPiece_ = 0;                       // LUNARiA.exe +0x10598: its place in the table with the empty first record
    Text title_;                               // LUNARiA.exe +0x105a0
    std::array<Text, 2> credits_;              // LUNARiA.exe +0x10b00, +0x11060
};

}  // namespace nyan::luca
