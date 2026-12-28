#pragma once

// The dictionary of LITBUS_WIN32.exe, the task Keyword (class cKeyword, vtable 0x79dfb4, object 0xa64e10 with its table before it):
// three columns of seven words a page under their first letters, with what a word means above them; and a small window with the
// words of the scene, which a tap on a marked word in the message window opens. No later game has one.

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/tasks/early_extra.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class OperandReader;

// The table `_KEYWORD` and where each word stands.
struct KeywordTable {
    static constexpr int kMost = 200, kRows = 7, kColumns = 3, kPerPage = kRows * kColumns;

    struct Word {
        std::array<std::u16string, 2> name, text;  // 0xa65470, 0xa64e30: Japanese, English
        bool there = false;
    };

    // One TASK command's operands behind the task's number. 0x52fdb0.
    void read(OperandReader& in);
    // Puts the words in their places: by number, but `moved` (0x79) stands at `movedTo` (0x28); a new first letter of the English
    // name begins a new column. In 0x52fa10.
    void arrange(int moved = 0x79, int movedTo = 0x28);
    int at(int page, int column, int row) const;
    int placeOf(int number) const;

    std::array<Word, kMost> words;
    int count = 0;                       // 0xa64e18: how many commands there were
    int pages = 0;                       // 0xa64e14
    std::vector<int> places;             // +0x2004: numbers, -1 = left free, 0 = behind the last
    std::vector<char16_t> letters;       // +0x200c: of a column, 0 = it goes on with the one before
    std::array<int, kMost + 1> place{};  // +0x2014
};

class EarlyKeywords : public EarlyExtra {
public:
    explicit EarlyKeywords(Engine& engine);

    enum Kind { kList = 0, kWord = 1, kNewest = 2, kOver = 3 };

    // Slot 6, 0x52fe60. 0: the whole list; above 0: that word in the small window; below 0: the scene's first one, or the box that
    // says there is none.
    void open(int number);

    void beforeFibers() override {}            // 1: main() asks for the language's key itself
    void init() override;                      // 11, 0x52fa10
    void onStart() override;                   // 12, 0x530050
    void main() override;                      // 10, 0x530090
    void draw(DrawStep step) override;         // 14, 0x5320d0
    void resetFields() override;
    void startFromScript(ScriptVm& script) override;       // 31, 0x52fdb0
    bool hasItem(int page, int column, int row) override;  // 62, 0x533110
    int total() override { return table_.count; }          // 63, 0x5332e0
    int unseen() override;                                 // 64, 0x5332f0
    void onPageComing(int page) override;                  // 65, 0x5331b0
    void onPageShown(int page) override;                   // 66, 0x533280

    // The words of the scene stand in the variables 28014 on, up to a 0; at most as many as there are.
    int sceneWord(int index) const;
    const KeywordTable& table() const { return table_; }

    int kind = kList;                          // +0x1378 (nothing in the exe sets kOver, but it is all there)

private:
    static constexpr int kStepX = 0x188, kStepY = 0x32, kCellWidth = 0x17c, kCellHeight = 0x30;

    bool known(int number) const;              // 0x533160
    int wordUnderCursor() const;
    bool show(int number);                     // 0x531f80; false: it is there already
    void goTo(int number);                     // 0x532020
    void openPictures();
    void openList();
    void takeCell();                           // the word under the cursor, and its place among the scene's
    void sceneStep(int by, int sound);
    void mark(int number);
    bool windowFrame(bool& closes);            // true: this frame is done
    bool listFrame();
    bool closeAsked();
    void drawPage(int x, int page);            // 0x5326c0
    void drawRing(Image& image, float percent, float centre, float radius);  // 0x532d20
    void drawLetters(int x, int y, int width, int page, int now);            // 0x5325e0

    KeywordTable table_;
    int left_ = 0;                             // 0xa64e10
    int chosen_ = 0;                           // 0xa64e1c: among the scene's
    uint32_t blocks_ = 0;                      // Context::endedBlocks when that was
    int word_ = 0;                             // 0xa64e20
    int ofScene_ = 0;                          // +0x1fec
    int shownWord_ = 0;                        // +0x1ff0
    int underPointer_ = 0;                     // +0x1ff4
    int hovered_ = -1;                         // +0x1ffc
    bool shown_ = false;                       // +0x2000
    AskedFader<int> dim_, box_;                // +0x1380, +0x1f84
    std::array<Text, 2> texts_;                // +0x1708, +0x1a80
    ImageList pictures_;                       // +0x1df8
    TouchAreas cells_;                         // +0x1ec8
    std::array<PicturePointer<Image>, 3> cell_;  // +0x1f60: a word's, under the cursor, under the mouse
    PicturePointer<Image> textBox_, window_, digits_, ring_;  // +0x1f6c, +0x1f70, +0x1f74, +0x1f78
};

}  // namespace nyan::luca
