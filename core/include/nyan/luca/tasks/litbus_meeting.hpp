#pragma once

// The line-up before a match of Little Busters!: who plays where and who bats when. The player exchanges positions on the field and
// rows of the list; in two of its four forms it is only shown. class cGmMeeting. Addresses without a name are LITBUS_WIN32.exe's.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/litbus_cuts.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class LitbusMeeting final : public LitbusEffect {
public:
    explicit LitbusMeeting(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 38: 0x5858a0
    void listFiles(FileList& list) override;          // 0x585a80
    void filesAhead(OperandReader& in, FileList& list) override { listWith(mode_, int{in.i16()}, list); }  // 0x585920
    void onStart() override;                          // 0x585bb0
    bool onOpen() override;                           // 0x585ea0
    bool onContinue() override;                       // 0x5875b0
    bool onClose() override;                          // 0x589910
    void draw(DrawStep step) override;                // 0x589bb0

    // ---- arithmetic
    // The way through the field and the list. A cell is a column (0 to 3 on the field, 4 the list) and a row; -1, -1 is the pitcher or
    // the catcher, whom nobody moves.
    struct Cell {
        int column = 0, row = 0;
        bool operator==(const Cell&) const = default;
    };
    using Neighbours = std::array<int, 16>;  // the position in a cell: two forms (without and with the ninth player) of two rows of four
    // Left (-1) or right (+1) from a cell; `withList`: over the list, too. As long as `position` stays the same the cell goes on: in the
    // upper row two cells may be one. In 0x5875b0.
    static Cell sideways(Cell from, int step, int position, bool withList, bool ninth, const Neighbours& neighbours);
    static int positionAt(Cell cell, bool ninth, const Neighbours& neighbours);
    // Up and down; from the pitcher and the catcher `position` changes first.
    static Cell upDown(Cell from, int step, int& position, int count);
    // The row of the list that a finger at `y` drags to; `under`: the one it is over, below 0 none.
    static int rowFor(float y, float listY, int under, int count);

private:
    struct Place {
        int x = 0, y = 0;
    };
    static constexpr int kPositions = 9, kNobody = 0x13;
    using Order = std::array<int, kPositions>;

    std::vector<Place> places(uint64_t table, const std::array<int, kPositions>& x) const;
    Place placeOf(int position) const { return at_[static_cast<size_t>(position)]; }
    bool playerChooses() const { return mode_ < 2; }
    void touched() { since_ = clock(); }

    void openPictures();
    void write();
    void ask();
    void leave();

    void choose();         // phase 0
    void choosePartner();  // phase 1
    void moveRow();        // phase 0x14
    void rowKeys();
    void rowMoved(int step);  // phases 0x1e and 0x28

    void exchange(int other);  // the two players change places
    void backToPlace(int position);
    void pointAt(Image& hand, int position);
    void placeRows(const Order& numbers);  // 0x58ace0, 0x58b070
    void slideRows(int from, int to);      // the pictures of one go to where those of another are
    void drawCard();
    void drawNumber(int32_t value, int x, int y);  // 0x58b430

    LitbusCuts cuts_;
    Neighbours neighbours_{};
    std::vector<Cell> cells_;
    std::vector<Place> at_, home_, away_;

    int mode_ = 0, variant_ = 0;     // +0xb78, +0xb7c
    int openStep_ = 0;               // +0x9f8
    int phase_ = 0;                  // +0x9fc
    int resumes_ = -1;               // +0x1e7c
    bool drawn_ = false;             // +0x1e48
    int count_ = 8;                  // +0x1e4c
    int position_ = 2;               // +0x1e50: on the field
    int partner_ = -1;               // +0x1e54: a position or a row, -1 none
    int finger_ = -1;                // +0x1e58: what a finger has taken: a position, a row + 10, -1 nothing
    Cell cell_{3, 1};                // +0x1e5c, +0x1e60
    int row_ = 0, grabbed_ = 0;      // +0x1e64, +0x1e68: of the list
    int64_t since_ = 0;              // +0x1e70
    float drag_ = 0.0f;              // +0x1f58: how far the row's place is from where the finger took it
    Order players_{}, order_{}, kept_{};  // +0xc54, +0xc9c, +0xcc0

    ImageList list_;                 // +0xac8
    std::array<Text, 2> texts_;      // +0xd08, +0x1080
    Fader<int> black_;               // +0x1418
    TouchAreas field_, rows_;        // +0x1e80, +0x1eec
    GuideButtons hints_;             // +0x1f5c

    Image *title_ = nullptr, *card_ = nullptr;                                    // +0xb80, +0xb88
    Image *name_ = nullptr, *kana_ = nullptr, *line_ = nullptr;                   // +0xb8c, +0xb90, +0xb94
    Image *turn_ = nullptr, *role_ = nullptr, *digits_ = nullptr;                 // +0xb98, +0xb9c, +0xba0
    Image *orderList_ = nullptr, *cursor_ = nullptr;                              // +0xba4, +0xba8
    std::array<Image*, kPositions> rowNames_{}, rowNumbers_{}, rowLines_{};       // +0xbac, +0xbd0, +0xbf4
    Image *headline_ = nullptr, *hand_ = nullptr, *hand2_ = nullptr;              // +0xc18, +0xc1c, +0xc20
    std::array<Image*, kPositions> onField_{};                                    // +0xc24
    Image* absent_ = nullptr;                                                     // +0xc48
    std::array<Image*, 2> fixed_{};                                               // +0xc4c, +0xc50
    Image* window_ = nullptr;                                                     // +0x1e78
};

}  // namespace nyan::luca
