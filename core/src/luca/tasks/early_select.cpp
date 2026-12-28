// tasks/early_select.hpp. Addresses without a name are LITBUS_WIN32.exe's. The exe's own functions, run on made-up numbers and texts,
// give the same (private/tools/luca/emu/litbus-text/choices.cpp).

#include "nyan/luca/tasks/early_select.hpp"

#include <algorithm>

namespace nyan::luca {

namespace early_select {

Pieces split(std::u16string_view text, const std::function<int32_t(std::u16string_view)>& evaluate) {
    Pieces out;
    const size_t end = text.size();
    size_t at = 0;
    // The next "$d", as the exe looks for it: a "$" right before it hides it.
    const auto next = [&](size_t from) {
        bool half = false;
        size_t start = from;
        for (size_t i = from; i < end; ++i) {
            if (half && text[i] == u'd') return start;
            half = !half && text[i] == u'$';
            start = half ? i : i + 1;
        }
        return end;
    };
    const auto until = [&](size_t from, char16_t c) {
        while (from < end && text[from] != c) ++from;
        return from;
    };
    const auto pass = [&](size_t from, size_t by) { return std::min(from + by, end); };
    while (at < end) {
        bool usable = true;
        if (text[at] == u'[') {
            ++at;
            size_t stop = until(at, u',');
            if (stop != at) {
                out.conditions = true;
                if (evaluate(text.substr(at, stop - at)) == 0) {
                    ++out.all;
                    at = pass(next(stop), 2);
                    continue;
                }
            }
            at = pass(stop, 1);
            stop = until(at, u']');
            if (stop != at) usable = evaluate(text.substr(at, stop - at)) == 0;
            at = pass(stop, 1);
        }
        const size_t stop = next(at);
        // (The exe has room for sixteen and doesn't look.)
        if (out.shown.size() < static_cast<size_t>(kRows)) out.shown.push_back({std::u16string(text.substr(at, stop - at)), out.all, usable});
        ++out.all;
        at = pass(stop, 2);
    }
    return out;
}

namespace {

constexpr int kStepX = 20, kStepY = 80;  // from one row to the next
constexpr int kEnd = 32;                 // the pieces at both ends
constexpr int kGoFrames = 20;            // the others go to the chosen one

}  // namespace

// 0x60a130.
Stairs stairs(const StairsFor& s) {
    Stairs out;
    int width = s.overGame ? 616 : 648;
    if (s.widest <= s.size * 5 && s.pieces > 3) width /= 2;
    if (width < s.textWidth && s.widens) width = s.textWidth;
    out.width = width;
    out.y = (s.screenHeight - s.rows * kStepY + 20) / 2;
    if (s.atBottom) out.y = std::max(out.y, 668 - (s.rows * kStepY - 16));
    out.x = s.screenWidth / 2 + 43 - s.rows * kStepX / 2 - (width + kEnd) / 2;
    return out;
}

Row row(const Stairs& s, int index, const RowMoves& m) {
    Row out{s.x + index * kStepX, s.y + index * kStepY, m.alpha};
    if (index > 0 && m.rising) {
        const int t = std::clamp(static_cast<int>(m.risen - static_cast<float>(index * 3)), 0, 12);
        const int from = std::max(index - 2, 0);
        const int x = s.x + from * kStepX, y = s.y + from * kStepY;
        out.x = (out.x - x) * t / 12 + x;
        out.y = (out.y - y) * t / 12 + y;
        out.alpha = t * m.alpha / 12;
    }
    if (m.left != 0 && index != m.cursor) {
        const int x = s.x + m.cursor * kStepX, y = s.y + m.cursor * kStepY;
        out.x = (out.x - x) * m.left / kGoFrames + x;
        out.y = (out.y - y) * m.left / kGoFrames + y;
        out.alpha = m.left * 0xff / kGoFrames;
    }
    return out;
}

// In 0x4c24d0, 0x4c32d0 to 0x4c3595.
int moved(int cursor, int rows, int keyColumns, int perColumn, int dx, int dy) {
    if (rows <= 0 || perColumn <= 0) return cursor;
    int column = cursor / perColumn, place = cursor % perColumn;
    if (dy != 0) {
        do {
            place += dy;
            if (place < 0) place = perColumn - 1;
            else if (place >= perColumn) place = 0;
        } while (column * perColumn + place >= rows);
    } else if (dx != 0) {
        column += dx;
        if (column < 0) column = keyColumns - 1;
        else if (column >= keyColumns) column = 0;
        while (column * perColumn + place >= rows) {
            if (--place < 0) place = perColumn - 1;
        }
    }
    return column * perColumn + place;
}

std::vector<Lamp> lamps(int on) {
    constexpr int kX = 15, kY = 13;
    std::vector<Lamp> out;
    const auto lamp = [&](int x, int y, int kind) { out.push_back({x, y, (static_cast<int>(out.size()) < on ? 1 : 0) + kind}); };
    // To the right along the upper edge, down the slope, back along the lower edge and up again; the corners have pictures of their own.
    int i = 0;
    for (; i < 17; ++i) lamp(i * kX, 0, 0);
    for (; i < 18; ++i) lamp(i * kX, 0, 2);
    const int right = (i - 1) * kX;
    int row = 1;
    for (; row * 2 < 43; ++row) lamp(right + row * 2, row * kY, 0);
    for (; row * 2 < 45; ++row) lamp(right + row * 2, row * kY, 4);
    i -= 2;
    const int low = row - 1;
    for (; i > -10; --i) lamp(i * kX + low * 2, low * kY, 0);
    for (; i > -33; --i) lamp(i * kX + low * 2, low * kY, 6);
    for (; i > -34; --i) lamp(i * kX + low * 2, low * kY, 8);
    const int left = (i + 1) * kX;
    row -= 2;
    for (; row > 3; --row) lamp(left + row * 2, row * kY, 6);
    for (; row > 0; --row) lamp(left + row * 2, row * kY, 10);
    for (; row > -1; --row) lamp(left + row * 2, row * kY, 12);
    ++row;
    for (i += 2; i < -14; ++i) lamp(i * kX + row * 2, row * kY, 10);
    return out;
}

}  // namespace early_select

}  // namespace nyan::luca
