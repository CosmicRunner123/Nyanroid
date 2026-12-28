#pragma once

// What the choices of LITBUS_WIN32.exe (EarlySelectWin) work out without the engine: the items of a SELECT, where the rows stand, where
// the cursor goes, the lamps of the time limit. Addresses without a name are LITBUS_WIN32.exe's.

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace nyan::luca {

namespace early_select {

constexpr int kRows = 16;

struct Piece {
    std::u16string text;
    int place = 0;       // among all pieces, those left out as well: the answer
    bool usable = true;
};
struct Pieces {
    std::vector<Piece> shown;
    int all = 0;              // with those left out
    bool conditions = false;  // one of them says whether it is shown
};
// The text of a SELECT, "[shown,locked]text$d...". 0x4c4de0.
Pieces split(std::u16string_view text, const std::function<int32_t(std::u16string_view)>& evaluate);

// How the rows stand.
struct Stairs {
    int x = 0, y = 0;   // of the first row
    int width = 0;      // of the middle piece; the ends are 32 pixels each
};
struct StairsFor {
    int screenWidth = 1280, screenHeight = 720;
    int rows = 0;
    int pieces = 0;       // with those left out
    int widest = 0;       // the widest Japanese text
    int size = 32;        // of that text's characters
    int textWidth = 0;    // of the language on show
    bool overGame = false;     // the task cGm runs
    bool widens = false;       // for a longer text; only before the time limit's pictures are there
    bool atBottom = false;
};
Stairs stairs(const StairsFor& s);

struct Row {
    int x = 0, y = 0, alpha = 0;
};
struct RowMoves {
    int cursor = 0;
    int left = 0;           // frames since the answer, 20 down to 1; 0 = none yet
    bool rising = false;
    float risen = 0.0f;     // frames of the fade in
    int alpha = 0xff;
};
// One row now: it slides from the one above when the choices come, and to the chosen one when they go.
Row row(const Stairs& s, int index, const RowMoves& m);

// Where the cursor goes: `keyColumns` of `perColumn` rows.
int moved(int cursor, int rows, int keyColumns, int perColumn, int dx, int dy);

struct Lamp {
    int x = 0, y = 0;    // from the first one
    int column = 0;      // of the picture, 16 pixels each
};
// The 130 lamps around the time limit's sign, the first `on` of them dark. 0x609590.
std::vector<Lamp> lamps(int on);

}  // namespace early_select

}  // namespace nyan::luca
