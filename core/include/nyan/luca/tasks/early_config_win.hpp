#pragma once

// The settings of LITBUS_WIN32.exe, the task ConfigWin (class cConfigWin, vtable 0x79de0c, object 0xf6a7c8): nine pages of rows
// (class cConfigPage, vtable 0x796c9c) side by side, which turn round at both ends. A row changes its setting at once. The later
// games' page is OptionsMenu (tasks/options_menu.hpp).
//
// early_config_win.cpp:      the window: tabs, turning, hints, the notes below the rows, the sample text
// early_config_win_page.cpp: one page: its rows, what the player does with them, how they look
// early_config_win_rows.cpp: what stands on the nine pages

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;

namespace early_config {

constexpr int kNameWidth = 280, kChoicesWidth = 880, kRowsTop = 60, kFirstRow = 76, kPageX = 56;
constexpr int kViewHeight = 720 - 28 - kRowsTop - 11;  // 0x9c4cf8

enum class RowKind { Choices = 0, Steps = 1, Slider = 2, LinedSlider = 3 };

// A row as the pages' code hands it over. Addresses are those of the texts in the exe, 0 = an empty one.
struct RowSpec {
    RowKind kind = RowKind::Choices;
    int& (*value)(Options&) = nullptr;
    int character = -1;      // whose volume it is, instead of `value`
    int most = 1, step = 1;  // the values go from 0 to `most`
    bool reversed = false;   // the choices stand for them from behind
    bool wraps = false;      // a row of steps that goes on at the other end
    bool arrows = false;     // two pictures of arrows instead of texts
    std::array<std::array<uint32_t, 2>, 2> name{};  // by language: the text, and a smaller one below it
    std::array<std::vector<uint32_t>, 2> choices;
    std::array<bool, 2> byWidth{};                  // the choices are as wide as their texts ask for

    int count() const { return most / step + 1; }
    int smallSize() const { return kind == RowKind::Steps || kind == RowKind::LinedSlider ? 24 : 28; }
};

// The nine pages, in their order (0x52a690).
std::vector<std::vector<RowSpec>> pageRows();

struct Cells {
    int step = 0;    // +0x150: from one tick to the next
    int indent = 0;  // +0x978: of the first
    struct Span {
        int x = 0, width = 0;
    };
    std::vector<Span> touch;  // from the row's names on
};
// Choices of one width (0x4cbf40; the English ones 0x4ccff0), or as wide as their texts (0x4cc3e0, 0x4cd280).
Cells choiceCells(int count);
Cells choiceCells(const std::vector<int>& textWidths);
Cells stepCells(int count, bool english);    // 0x4cc850, 0x4cd520
Cells sliderCells(int count, bool english);  // 0x4cccb0, 0x4cd7b0

// The next value of a row with a key to the right (1) or left (-1), in 0x4c67d0.
int moved(const RowSpec& row, int value, int direction);
// The place whose choice is the value, and the other way round.
inline int placeOf(const RowSpec& row, int value) { return (row.reversed ? row.most - value : value) / row.step; }
inline int valueAt(const RowSpec& row, int place) { return row.reversed ? row.most - place * row.step : place * row.step; }

}  // namespace early_config

class EarlyConfigWin : public Task {
public:
    explicit EarlyConfigWin(Engine& engine);
    ~EarlyConfigWin() override;

    void init() override;                      // 9, 0x529f30
    void onStart() override;                   // 12, 0x52a690
    void main() override;                      // 10, 0x52cd60
    void draw(DrawStep step) override;         // 14, 0x52d750
    void frameStartSecond() override;          // 17, 0x52a3a0
    void resetFields() override;
    void listFiles(FileList& files) override;
    void beforeFibers() override;              // 1, 0x52a650

private:
    struct Row {
        early_config::RowSpec spec;
        std::array<std::array<std::u16string, 2>, 2> name;
        std::array<std::vector<std::u16string>, 2> choices;
        std::array<early_config::Cells, 2> cells;
        int y = 0, height = 0;
        int kept = 0;  // +0x964: the value the finger began with
    };
    struct Page {
        explicit Page(Services& services);
        std::vector<Row> rows;
        int count = 0;       // +0x1bba8: how many of them there are now
        int rowHeight = 60;  // +0x1bba4
        int bottom = 0;      // +0x1bbb0
        int x = 0;           // +0x1bb9c
        int chosen = 0, first = 0;  // +0x1bbb8, bbc
        double lightSince = 0.0;    // +0x1bbc8
        TaskOffsets::Fade scroll;   // +0x1ff60
        TouchAreas::Box bar, thumb;  // +0x1ffc8, +0x1ffd8
        float barFrom = 0.0f, barScroll = 0.0f;  // +0x1ffe8, ec
        int barHeld = 0;     // +0x2007c: 1 jumped to, 2 drawn
        int scrolling = 0;   // +0x2005c: a finger moves the rows; -1 they are at an end
        float scrollFrom = 0.0f, speed = 0.0f;  // +0x20060, +0x2006c
        bool holdsValue = false;     // +0x20080
        int heldRow = -1;            // +0x201cc
        double soundAt = -4.0;       // +0x20340
        GuideButtons hints;          // +0x201d0
    };

    Options& options() const;
    int language() const;
    int& valueOf(const Row& row) const;
    std::u16string text(uint32_t address) const;
    void sound(int number) const;
    void changeSound(Page& page);                 // 0x4c5f00
    void save();
    bool scrolls(const Page& page) const;

    // The window
    void openPictures();
    void makePages();
    void addHints();
    bool turnByTab();
    bool snapToChoice();
    void turn(int by);
    void drawTabs();
    void drawPageFrame(int x);
    void drawArrows();

    // One page
    void openPage(Page& page);                    // 0x4c8db0
    void stepPage(Page& page);                    // 0x4c67d0
    void dragBar(Page& page, float most);
    bool dragRows(Page& page, float most);
    void touchRows(Page& page);
    void setByTouch(Page& page, int row);
    void keepValues(Page& page);
    void scrollByStick(Page& page, float most);
    void scrollByWheel(Page& page, float most);
    void keys(Page& page);
    void changeByKey(Page& page, int direction);
    void moveUp(Page& page);
    void moveDown(Page& page);
    void backToDefaults(Page& page);
    void playSample(int character);               // 0x512990
    bool inView(Page& page, const Row& row);
    int placeUnder(const Row& row, float x, float y, float scroll) const;
    int rowUnder(const Page& page, float x, float y, float scroll) const;  // its name
    void light(Page& page);
    void drawPage(Page& page, int number, int x);  // 0x4c90e0
    void drawNames(Page& page, int scroll);
    void drawRow(Page& page, int number, int y);
    void drawChoices(Page& page, int number, int y);
    void drawSteps(Page& page, const Row& row, int y);
    void drawSlider(Page& page, const Row& row, int y);
    void drawHandle(int x, int y);
    void drawNote(Page& page, int number);
    void drawSample(int x, int y);                // 0x4cb810
    void restartSample();

    Engine& engine_;
    std::unique_ptr<OptionsPage::Host> host_;
    ImageList pictures_;                          // +0xa58
    ImageList parts_;                             // what the exe keeps as globals (0xc5d168 and on)
    PicturePointer<Image> tabs_, chosenTab_, sheet_, leftArrow_, rightArrow_, toRight_, toLeft_, faces_, sampleGround_;
    std::vector<std::unique_ptr<Page>> pages_;    // +0xdc8
    GuideButtons hints_;                          // +0xe18
    SlideScreen slide_;                           // +0xff4
    TaskOffsets::Fade mover_;                     // +0xf8c
    TouchAreas areas_;                            // +0xc68
    int page_ = 0, row_ = -1;                     // +0xf84, +0xf88: kept while it is closed
    bool shown_ = false;                          // +0xf80
    bool tabHeld_ = false;                        // +0x1048
    double arrowsSince_ = 0.0;                    // +0x1040
    int soundOutput_ = -1;                        // 0x88e754: the one that was in use when the game started
    int nextMale_ = 0, nextFemale_ = 0;           // 0xa64e08, 0xa64e04: which of the others' samples comes next

    // The notes below the rows: page 0's, those of page 2 (two rows), 6, 7 (four rows), 8; by language
    struct Note {
        int page, row, gap, size, lines;
        std::array<uint32_t, 2> address;
        std::array<std::unique_ptr<Text>, 2> text;
    };
    std::vector<Note> notes_;

    Text sample_;                                 // 0xf08820
    TextReveal reveal_;                           // 0x84e130
    std::array<uint32_t, 2> sampleColours_{};
    int samplePhase_ = 0, sampleNext_ = 0;        // 0x9c4c94, 0x9c4c90
    double sampleUntil_ = 0.0, sampleDrawn_ = -1.0;  // 0xcf28d8, 0x892658
};

}  // namespace nyan::luca
