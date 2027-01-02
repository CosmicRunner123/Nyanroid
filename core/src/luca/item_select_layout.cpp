// The layout of a menu's items: where they stand, which one the cursor goes to, how a page scrolls and turns.
// The part of class cItemSelect at Kanon.exe 0x140230c50 to 0x1402380d0 (CARTAGRA.exe 0x140295620 to 0x14029e660, LUNARiA.exe
// 0x14022c180 to 0x1402334f0, AIR.exe 0x1402333c0 to 0x14023b4e0). The helpers' addresses in the other exes are in the notes.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "exe_sort.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/sound_player.hpp"

namespace nyan::luca {

namespace {

using Page = ItemSelect::Page;
using Item = ItemSelect::Item;
using Items = std::vector<const Item*>;

// ---- Which item is next to another one ------------------------------------------------------------------------------
//
// The cursor's moves know nothing of rows and columns: they go by where the items stand at the moment. Every comparison
// is of whole pixels.

// Which side of the items is compared: -1 the left or upper one, 0 their middle, 1 the right or lower one.
struct Sides {
    int across = 0;
    int down = 0;
};

constexpr float kQuarter = 0.25f;  // 0x1404a5338: of an item, how far another one may be off and still be in its row

float sideX(const Item& item, int side) {
    if (side == -1) return item.x;
    if (side == 1) return item.x + item.width;
    return item.width * 0.5f + item.x;
}
float sideY(const Item& item, int side) {
    if (side == -1) return item.y;
    if (side == 1) return item.y + item.height;
    return item.height * 0.5f + item.y;
}
int pixelX(const Item& item, int side) { return static_cast<int>(sideX(item, side)); }
int pixelY(const Item& item, int side) { return static_cast<int>(sideY(item, side)); }

int quarter(float length) { return static_cast<int>(length * kQuarter); }

bool isItem(const Page& page, int index) { return index >= 0 && index < page.count; }

// Which sides stand in line with those of item `from` most often. The exe writes both answers into the same number: the
// second one, by height, replaces the first where it is clear, and `down` always stays 0.
// Inlined in Kanon.exe 0x140230c50 and 0x140231140.
Sides sidesInLine(const Page& page, int from) {
    Sides sides;
    const auto inLine = [&](auto pixel, int side) {
        int found = 0;
        if (from >= page.count) return found;
        const int here = pixel(page.items[static_cast<size_t>(from)], side);
        for (const Item& item : page.items) {
            if (item.hidden) continue;
            const int off = std::abs(pixel(item, side) - here);
            if (item.index != from && static_cast<float>(off) <= 2.0f) ++found;
        }
        return found;
    };
    const auto vote = [&](auto pixel) {
        const int first = inLine(pixel, -1);
        const int middle = inLine(pixel, 0);
        const int last = inLine(pixel, 1);
        if (middle < first && last < first) sides.across = -1;
        if (middle < last && first < last) sides.across = 1;
    };
    vote(pixelX);
    vote(pixelY);
    return sides;
}

// Everything of `list` whose side is at most `tolerance` pixels away from that of item `from`; `itself`: with that item.
template <class Pixel>
Items inReach(const Page& page, const Items& list, int from, int tolerance, int side, bool itself, Pixel pixel) {
    from = std::max(from, 0);
    Items found;
    if (from >= page.count) return found;
    const int here = pixel(page.items[static_cast<size_t>(from)], side);
    for (const Item* item : list) {
        if (item->hidden) continue;
        const int off = std::abs(pixel(*item, side) - here);
        if ((itself || item->index != from) && static_cast<float>(off) <= static_cast<float>(tolerance)) found.push_back(item);
    }
    return found;
}

Items allItems(const Page& page) {
    Items all;
    all.reserve(page.items.size());
    for (const Item& item : page.items) all.push_back(&item);
    return all;
}

// The items above and below item `from`. Kanon.exe 0x140234250, among a list 0x140234460.
Items column(const Page& page, const Items& list, int from, int tolerance, Sides sides, bool itself) {
    return inReach(page, list, from, tolerance, sides.across, itself, pixelX);
}
Items column(const Page& page, int from, int tolerance, Sides sides, bool itself) {
    return column(page, allItems(page), from, tolerance, sides, itself);
}
// The items left and right of it. Kanon.exe 0x1402346e0, among a list 0x1402348f0.
Items row(const Page& page, const Items& list, int from, int tolerance, Sides sides, bool itself) {
    return inReach(page, list, from, tolerance, sides.down, itself, pixelY);
}
Items row(const Page& page, int from, int tolerance, Sides sides, bool itself) {
    return row(page, allItems(page), from, tolerance, sides, itself);
}

// Those of `list` that lie on that side of item `from`. Kanon.exe 0x140233d60, of all items 0x1402339a0.
Items beyond(const Page& page, const Items& list, int from, int direction, Sides sides) {
    from = std::max(from, 0);
    Items found;
    if (from >= page.count) return found;
    const Item& start = page.items[static_cast<size_t>(from)];
    const int x = pixelX(start, sides.across);
    const int y = pixelY(start, sides.down);
    for (const Item* item : list) {
        if (item->hidden) continue;
        bool there = false;
        switch (direction) {
            case ItemSelect::kLeft: there = pixelX(*item, sides.across) < x; break;
            case ItemSelect::kUp: there = pixelY(*item, sides.down) < y; break;
            case ItemSelect::kRight: there = x < pixelX(*item, sides.across); break;
            case ItemSelect::kDown: there = y < pixelY(*item, sides.down); break;
            default: break;
        }
        if (there) found.push_back(item);
    }
    return found;
}
Items beyond(const Page& page, int from, int direction, Sides sides) {
    return beyond(page, allItems(page), from, direction, sides);
}

// The nearest to item `from` first; the weights say how much a pixel counts sideways and up or down.
// Kanon.exe 0x140234b70, its comparison 0x140234cb0.
void sortByDistance(const Page& page, Items& list, int from, Sides sides, float weightX, float weightY) {
    if (!isItem(page, from) || list.size() < 2) return;
    const Item& start = page.items[static_cast<size_t>(from)];
    const int x = pixelX(start, sides.across);
    const int y = pixelY(start, sides.down);
    const auto distance = [&](const Item& item) {
        const float dx = static_cast<float>(pixelX(item, sides.across) - x) * weightX;
        const float dy = static_cast<float>(pixelY(item, sides.down) - y) * weightY;
        return dy * dy + dx * dx;
    };
    exeSort(list, [&](const Item* a, const Item* b) { return distance(*a) < distance(*b); });
}

// The nearest in one direction only. Kanon.exe 0x140234e10 and, for the other one, inlined in 0x140231140.
void sortByColumn(const Page& page, Items& list, int from, Sides sides) {
    if (!isItem(page, from) || list.size() < 2) return;
    const int x = pixelX(page.items[static_cast<size_t>(from)], sides.across);
    const auto off = [&](const Item& item) { return std::abs(pixelX(item, sides.across) - x); };
    exeSort(list, [&](const Item* a, const Item* b) { return off(*a) < off(*b); });
}
void sortByRow(const Page& page, Items& list, int from, Sides sides) {
    if (!isItem(page, from) || list.size() < 2) return;
    const int y = pixelY(page.items[static_cast<size_t>(from)], sides.down);
    const auto off = [&](const Item& item) { return std::abs(pixelY(item, sides.down) - y); };
    exeSort(list, [&](const Item* a, const Item* b) { return off(*a) < off(*b); });
}

// The exe sorts here only if the page's own number is that of an item, which it hardly means (Kanon.exe 0x1402328e2).
template <class Before>
void sortFromStart(const Page& page, Items& list, Before before) {
    if (isItem(page, page.index) && list.size() > 1) exeSort(list, before);
}

// Which item of a neighbouring column (`list`) the cursor goes to: the nearest one, but where two are equally near, the
// one at the same place from the top. `list` is not empty. Kanon.exe 0x1402325d0.
int nextInColumn(const Page& page, Items& list, int cursor, Sides sides) {
    sortByDistance(page, list, cursor, sides, 1.0f, 1.0f);
    const Item& here = page.items[static_cast<size_t>(cursor)];
    // (The exe allows for the item's width here, not its height.)
    Items near = row(page, list, cursor, static_cast<int>(here.width), sides, false);
    const int y = pixelY(here, sides.down);
    const int first = std::abs(pixelY(*list[0], sides.down) - y);
    const int second = list.size() > 1 ? std::abs(pixelY(*list[1], sides.down) - y) : 0;
    if (near.size() != 2) return list[0]->index;
    if (std::abs(first - y) - std::abs(second - y) > 2) return list[0]->index;

    const int other = near[0]->index;
    const float otherWidth = page.items[static_cast<size_t>(other)].width;
    Items mine = column(page, cursor, quarter(here.width), sides, true);
    Items theirs = column(page, other, quarter(otherWidth), sides, true);
    Items choice = column(page, near, other, quarter(otherWidth), sides, true);
    const auto higher = [](const Item* a, const Item* b) { return a->y < b->y; };
    sortFromStart(page, mine, higher);
    sortFromStart(page, theirs, higher);
    sortFromStart(page, choice, higher);
    // (0x140232a2e: one width among the heights. The exe takes choice[1] without looking whether there is one.)
    if (!mine.empty() && !theirs.empty() && pixelY(*mine[0], sides.down) < pixelY(*theirs[0], sides.down) &&
        mine[0]->width == here.height && theirs[0]->height == here.height && choice.size() > 1) {
        return choice[1]->index;
    }
    return choice[0]->index;
}

// The same for the next row. Kanon.exe 0x140232bd0.
int nextInRow(const Page& page, Items& list, int cursor, Sides sides) {
    sortByDistance(page, list, cursor, sides, 1.0f, 1.0f);
    const Item& here = page.items[static_cast<size_t>(cursor)];
    Items near = column(page, list, cursor, static_cast<int>(here.width), sides, false);
    const int x = pixelX(here, sides.across);
    const int first = std::abs(pixelX(*list[0], sides.across) - x);
    const int second = list.size() > 1 ? std::abs(pixelX(*list[1], sides.across) - x) : 0;
    if (near.size() != 2) return list[0]->index;
    if (std::abs(first - x) - std::abs(second - x) > 2) return list[0]->index;

    const int other = near[0]->index;
    const float otherHeight = page.items[static_cast<size_t>(other)].height;
    Items mine = row(page, cursor, quarter(here.height), sides, true);
    Items theirs = row(page, other, quarter(otherHeight), sides, true);
    Items choice = row(page, near, other, quarter(otherHeight), sides, true);
    const auto lefter = [](const Item* a, const Item* b) { return a->x < b->x; };
    sortFromStart(page, mine, lefter);
    sortFromStart(page, theirs, lefter);
    sortFromStart(page, choice, lefter);
    if (!mine.empty() && !theirs.empty() && pixelX(*mine[0], sides.across) < pixelX(*theirs[0], sides.across) &&
        mine[0]->width == here.width && theirs[0]->width == here.width && choice.size() > 1) {
        return choice[1]->index;
    }
    return choice[0]->index;
}

// Before anything is selected: do the numbers run from left to right? More careful than Page::runsAcross() for a move
// sideways, where the columns may be of different lengths. The first part of Kanon.exe 0x140231140.
bool startsAcross(const Page& page, int direction, Sides sides) {
    const auto at = [&](int index) -> const Item& { return page.items[static_cast<size_t>(index)]; };
    const Items below = column(page, 0, quarter(at(0).width), sides, false);
    if (below.empty()) return true;
    if (std::abs(below[0]->index) == 1 && below.size() != page.items.size() - 1) return false;
    if (direction != ItemSelect::kLeft && direction != ItemSelect::kRight) return true;
    Items line = row(page, 0, quarter(at(0).height), sides, false);
    if (line.empty()) return true;
    Items ahead = beyond(page, line, 0, direction, sides);
    int beside = 0;
    if (!ahead.empty()) {
        sortByDistance(page, ahead, 0, sides, 1.0f, 1.5f);
        beside = ahead.front()->index;
    } else {
        if (page.layout.wrapX == 0) return true;
        sortByDistance(page, line, 0, sides, 1.0f, 1.5f);
        beside = line.back()->index;
    }
    if (beside < 0 || std::abs(beside) <= 1) return true;
    return std::abs(below[0]->index - beside) != 1;
}

// Was this point (of the frame before) on the item? The exe moves the point by the whole place of the running task and the item
// only by where it stands (AIR.exe 0x140215d30, CARTAGRA.exe 0x1402757b0).
bool heldBy(const Services& services, Point point, const Item& item) {
    float x = item.x, y = item.y;
    if (const FiberTask* task = services.tasks ? services.tasks->current() : nullptr) {
        point.x = point.x + (task->drawnX ? task->drawnX->value() : 0.0f) + task->x();
        point.y = point.y + (task->drawnY ? task->drawnY->value() : 0.0f) + task->y();
        x += task->x();
        y += task->y();
    }
    return !(point.x < x) && !(x + item.width <= point.x) && !(point.y < y) && point.y < y + item.height;
}

// The point is in the part of the page where the items with `inInner` are seen; true if the page has none (CARTAGRA.exe
// 0x14029e2d0).
bool inInner(const Page& page, Point point) {
    const ItemSelect::Box& part = page.inner;
    if (part.w == 0 || part.h == 0) return true;
    const int left = part.x + page.x, top = part.y + page.y;
    return !(point.x < static_cast<float>(left)) && point.x < static_cast<float>(part.w + left) &&
           !(point.y < static_cast<float>(top)) && point.y < static_cast<float>(part.h + top);
}

}  // namespace

// ---- The cursor -----------------------------------------------------------------------------------------------------

// Do the numbers of the items run from left to right? (false: from top to bottom.) Kanon.exe 0x140230c50,
// CARTAGRA.exe 0x140295620, LUNARiA.exe 0x14022c180, AIR.exe 0x1402333c0.
bool ItemSelect::Page::runsAcross() const {
    if (items.empty()) return true;  // (the exe has no such call)
    const Items above = column(*this, 0, quarter(items[0].width), sidesInLine(*this, 0), false);
    return above.empty() || std::abs(above[0]->index) != 1;
}

// A key moves the cursor. True if it is on another item now; it may also be that the page turns instead.
// Kanon.exe 0x140231140, CARTAGRA.exe 0x140295b00, LUNARiA.exe 0x14022c650, AIR.exe 0x1402338a0.
bool ItemSelect::Page::moveCursor(int& cursor, Direction direction) {
    if (items.empty()) return false;
    const int before = cursor;
    cursor = std::max(cursor, 0);
    const Sides sides = sidesInLine(*this, cursor);
    const auto at = [&](int index) -> const Item& { return items[static_cast<size_t>(index)]; };
    const bool sideways = direction == ItemSelect::kLeft || direction == ItemSelect::kRight;

    // Kanon.exe 0x140231f9a, 0x140232069 (with the sound), 0x1402323ca and 0x1402324c2 (without): down goes back.
    const auto turnPage = [&](bool withSound) {
        if (!list.cursorTurnsPages) return;
        const bool back = direction == ItemSelect::kLeft || direction == ItemSelect::kDown;
        if (withSound && list.pageCount_ > 1 && (list.wraps || list.page != (back ? 0 : list.pageCount_ - 1))) sound(3);
        if (back) {
            list.turnToPrevious();
        } else {
            list.turnToNext();
        }
    };

    if (before < 0) {
        // Nothing was selected yet: the first or the last item of the first column, or row if the numbers run downwards.
        if (!startsAcross(*this, direction, sides)) {
            const Items found = row(*this, 0, quarter(at(0).width), sides, true);  // (of the width, exe)
            if (direction == ItemSelect::kRight && !found.empty()) cursor = found.front()->index;
            if (direction == ItemSelect::kLeft && !found.empty()) cursor = found.back()->index;
        } else {
            const Items found = column(*this, 0, quarter(at(0).width), sides, true);
            if (direction == ItemSelect::kDown && !found.empty()) cursor = found.front()->index;
            if (direction == ItemSelect::kUp && !found.empty()) cursor = found.back()->index;
        }
        return true;
    }

    // Along the way the pages turn, the cursor stays in its row (or column) and goes on to the next page at its end; the
    // other way it goes to the next row, wherever that has its items.
    const bool pagesDown = list.pagesBelow != 0;
    if (sideways != pagesDown) {
        Items line = sideways ? row(*this, cursor, quarter(at(cursor).height), sides, false)
                              : column(*this, cursor, quarter(at(cursor).width), sides, false);
        if (line.empty()) {
            if (sideways) turnPage(true);
            return cursor != before;
        }
        Items ahead = beyond(*this, line, cursor, direction, sides);
        if (!ahead.empty()) {
            sortByDistance(*this, ahead, cursor, sides, 1.0f, 1.5f);
            cursor = ahead.front()->index;
        } else if (sideways ? layout.wrapX == 0 : list.cursorTurnsPages) {
            turnPage(sideways);
        } else if (sideways || layout.wrapY != 0) {
            sortByDistance(*this, line, cursor, sides, 1.0f, 1.5f);
            cursor = line.back()->index;
        }
        return cursor != before;
    }

    if (sideways ? list.strictLeftRight : list.strictUpDown) return cursor != before;
    Items ahead = beyond(*this, cursor, direction, sides);
    if (!ahead.empty()) {
        if (sideways) {
            sortByColumn(*this, ahead, cursor, sides);
            ahead = column(*this, ahead, ahead.front()->index, quarter(at(cursor).width), sides, true);
            cursor = nextInColumn(*this, ahead, cursor, sides);
        } else {
            sortByRow(*this, ahead, cursor, sides);
            ahead = row(*this, ahead, ahead.front()->index, quarter(at(cursor).height), sides, true);
            cursor = nextInRow(*this, ahead, cursor, sides);
        }
        return cursor != before;
    }
    if (sideways && layout.wrapX == 0) turnPage(false);
    if ((sideways ? layout.wrapX : layout.wrapY) == 0) return cursor != before;
    // From the last row to the first one: the farthest on the other side.
    if (sideways) {
        Items behind = beyond(*this, cursor, direction == ItemSelect::kLeft ? ItemSelect::kRight : ItemSelect::kLeft, sides);
        if (!behind.empty()) {
            sortByColumn(*this, behind, cursor, sides);
            behind = column(*this, behind, behind.back()->index, quarter(at(cursor).width), sides, true);
            cursor = nextInColumn(*this, behind, cursor, sides);
        }
    } else {
        Items behind = beyond(*this, cursor, direction == ItemSelect::kUp ? ItemSelect::kDown : ItemSelect::kUp, sides);
        if (!behind.empty()) {
            sortByRow(*this, behind, cursor, sides);
            behind = row(*this, behind, behind.back()->index, quarter(at(cursor).height), sides, true);
            cursor = nextInRow(*this, behind, cursor, sides);
        }
    }
    return cursor != before;
}

// ---- Scrolling ------------------------------------------------------------------------------------------------------

// Kanon.exe 0x1402331d0, CARTAGRA.exe 0x140297ae0, LUNARiA.exe 0x14022e860, AIR.exe 0x140235960.
bool ItemSelect::Page::scrollToCursor(int frames) {
    if (cursor.item < 0) return false;
    Item& item = items[static_cast<size_t>(cursor.item)];
    const Services& services = list.services_;
    // CARTAGRA.exe 0x140297ae0. (It asks whether the item lies between the end of `inner` and its beginning, which no item
    // does that is in it.)
    const bool innerOnly = list.rules_.onlyInnerScrolls;
    const bool done = innerOnly && !list.rules_.seenInPart && inner.w != 0 && inner.h != 0 && static_cast<float>(inner.x + inner.w) <= item.x &&
                      item.x + item.width < static_cast<float>(x + inner.x) && static_cast<float>(inner.y + inner.h) <= item.y &&
                      item.y + item.height < static_cast<float>(y + inner.y);
    // planetarian_SnowGlobe.exe 0x14023e0b0: nor to one that lies outside it on any side; sideways only if the item scrolls.
    const auto outside = [&] {
        if (!list.rules_.seenInPart || inner.w == 0 || inner.h == 0) return false;
        return static_cast<float>(inner.x + inner.w) <= item.x || item.x + item.width < static_cast<float>(inner.x) ||
               static_cast<float>(inner.y + inner.h) <= item.y || item.y + item.height < static_cast<float>(inner.y);
    };
    if (barY.reach != 0.0f) {
        if (done || outside()) return false;
        const int off = static_cast<int>((item.y + item.height) - static_cast<float>(layout.y + list.slideY.now(services) + list.y));
        if ((!innerOnly || item.inInner) && height < off) {
            scrollY.glide(static_cast<float>(off - height) + scrollY.now(services), frames);
            return true;
        }
        if (item.y - static_cast<float>(list.y + list.slideY.now(services) + layout.y) < 0.0f) {
            scrollY.glide(item.placeY.now(services), frames);
            return true;
        }
    }
    if (barX.reach != 0.0f) {
        if (item.inInner && (done || outside())) return false;
        const int off = static_cast<int>((item.width + item.x) - static_cast<float>(layout.x + list.slideX.now(services) + list.x));
        if ((!innerOnly || item.inInner) && width < off) {
            scrollX.glide(static_cast<float>(off - width) + scrollX.now(services), frames);
            return true;
        }
        if (item.x - static_cast<float>(list.x + layout.x + list.slideX.now(services)) < 0.0f) {
            scrollX.glide(item.placeX.now(services), frames);
            return true;
        }
    }
    return false;
}

// Kanon.exe 0x1402334c0, CARTAGRA.exe 0x140297f30, LUNARiA.exe 0x14022eb70, AIR.exe 0x140235c60.
bool ItemSelect::Page::cursorSeen(bool part) {
    if (cursor.item < 0 || items.empty()) return false;
    place();
    const Item& item = items[static_cast<size_t>(cursor.item)];
    const Services& services = list.services_;
    if (list.rules_.onlyInnerScrolls && !list.rules_.seenInPart) {
        // CARTAGRA.exe 0x140297f30. (The far edge of an area of the page's own is its size, wherever it begins.)
        const auto inView = [part](float from, float size, int corner, int near, int far) {
            const float at = static_cast<float>(corner);
            if ((part ? from + size : from) - at < static_cast<float>(near)) return false;
            return !(static_cast<float>(far) < (part ? from : from + size) - at);
        };
        const int left = list.x + layout.x + list.slideX.now(services);
        const int top = list.y + layout.y + list.slideY.now(services);
        const bool own = areaW != 0;
        const bool scrolls = barY.reach != 0.0f || barX.reach != 0.0f;
        if (scrolls && item.inInner) {
            if (barY.reach != 0.0f) return inView(item.y, item.height, top, own ? areaY - top : 0, own ? areaH : height);
            return inView(item.x, item.width, left, own ? areaX - left : 0, own ? areaW : width);
        }
        if (!own || scrolls) return inView(item.x, item.width, 0, 0, services.width);
        return inView(item.x, item.width, 0, areaX, areaX + areaW);
    }
    // planetarian_SnowGlobe.exe 0x14023e4f0: an item that doesn't scroll is looked for on the whole screen.
    const bool scrolls = !list.rules_.seenInPart || item.inInner;
    if (barY.reach != 0.0f && scrolls) {
        const float top = static_cast<float>(layout.y + list.slideY.now(services) + list.y);
        if ((item.y + item.height) - top <= 0.0f) return false;
        return item.y - top < static_cast<float>(height);
    }
    if (barX.reach != 0.0f && scrolls) {
        const float left = static_cast<float>(layout.x + list.slideX.now(services) + list.x);
        if ((item.x + item.width) - left <= 0.0f) return false;
        return item.x - left < static_cast<float>(width);
    }
    if (areaW == 0 || (!scrolls && (barY.reach != 0.0f || barX.reach != 0.0f))) {
        if (item.x + item.width <= 0.0f) return false;
        return item.x < static_cast<float>(services.width);
    }
    if (item.x + item.width <= static_cast<float>(areaX)) return false;
    return item.x < static_cast<float>(areaX + areaW);
}

// Kanon.exe 0x1402336a0, CARTAGRA.exe 0x1402983b0, LUNARiA.exe 0x14022ed50, AIR.exe 0x140235e50.
bool ItemSelect::Page::cursorIn(bool whole) {
    if (cursor.item < 0 || items.empty()) return false;
    if (barY.reach != 0.0f) {
        if (areaY == kUnset) return cursorSeen(false);
        const Item& item = items[static_cast<size_t>(cursor.item)];
        const float top = static_cast<float>(areaY);
        const float bottom = (item.y + item.height) - top;
        if (whole) return 0.0f < item.y - top && bottom < static_cast<float>(areaH);
        return bottom > 0.0f && item.y - top < static_cast<float>(areaH);
    }
    if (barX.reach == 0.0f) return true;
    if (areaX == kUnset) return cursorSeen(false);
    const Item& item = items[static_cast<size_t>(cursor.item)];
    const float left = static_cast<float>(areaX);
    if (whole) return item.x - left > 0.0f && (item.x + item.width) - left < static_cast<float>(areaW);
    return (item.x + item.width) - left > 0.0f && item.x - left < static_cast<float>(areaW);
}

// Kanon.exe 0x140233880, CARTAGRA.exe 0x1402985a0, LUNARiA.exe 0x14022ef30, AIR.exe 0x140236030.
void ItemSelect::Page::centreCursor() {
    if (cursor.item < 0 || items.empty()) return;
    place();
    if (!cursorSeen(false)) {
        Item& item = items[static_cast<size_t>(cursor.item)];
        const Services& services = list.services_;
        const auto centre = [&](AskedFader<float>& scroll, float reach, AskedFader<float>& at, float size, int seen) {
            if (reach == 0.0f) return;
            const float from = at.now(services) - static_cast<float>(seen / 2);
            int to = std::max(static_cast<int>(size * 0.5f + from), 0);
            if (reach < static_cast<float>(to)) to = static_cast<int>(reach);
            if (static_cast<float>(to) != scroll.now(services)) scroll.glide(static_cast<float>(to), 0);
        };
        if (list.rules_.onlyInnerScrolls) centre(scrollX, barX.reach, item.placeX, item.width, width);
        centre(scrollY, barY.reach, item.placeY, item.height, height);
    }
    place();
}

// ---- Where the items are --------------------------------------------------------------------------------------------

namespace {

// A list that scrolls round (Layout::wrapX or wrapY 2) shows its beginning again behind its end: an item stands a whole list
// further up or down if that puts it into the view. `at`: where it stands in the list, `end`: where the last one does.
// Kanon.exe 0x140237782, 0x1402378a9 and 0x140237a00.
void comeRound(float& where, float length, float at, float end, float base, int step, int viewFrom, int viewLength) {
    const float before = ((at + base) - end) - static_cast<float>(step);
    const float after = ((at + base) + end) + static_cast<float>(step);
    const float margin = static_cast<float>(step * 2);
    const float from = static_cast<float>(viewFrom);
    const float to = static_cast<float>(viewLength) + from;
    if (from - margin <= before && before + length < to) {
        where = before;
    } else if (from <= after && after + length < margin + to) {
        where = after;
    }
}

}  // namespace

// Kanon.exe 0x140237230, CARTAGRA.exe 0x14029cf60, LUNARiA.exe 0x140232960, AIR.exe 0x14023a610.
void ItemSelect::Page::place(bool settled) {
    const Services& services = list.services_;
    const auto step = [&](auto& fader) {
        fader.stepsWhenAsked = false;
        fader.step(services.motion, services.motionRules);
    };
    step(list.slideX);
    step(list.slideNeighbour);
    step(list.slideY);
    step(scrollX);
    step(scrollY);

    const bool innerOnly = list.rules_.onlyInnerScrolls;
    if (innerOnly) {
        // CARTAGRA.exe: the page scrolls as far as the items go that scroll and are there now.
        const auto measure = [&](Bar& bar, int lines, AskedFader<float> Item::* at, float Item::* size, int seen) {
            const bool always = list.rules_.measuresAlways;
            if (lines == 0 || (bar.reach == 0.0f && !always)) return;
            int end = 0;
            for (Item& item : items) {
                if (!item.inInner || (item.hidden && !always)) continue;
                const float itsEnd = (item.*at).now(services) + item.*size;
                if (static_cast<float>(end) < itsEnd) end = static_cast<int>(itsEnd);
            }
            if (end - seen > 0) bar.reach = static_cast<float>(end - seen);
            else if (always) bar.reach = 0.0f;
        };
        measure(barX, layout.columns, &Item::placeX, &Item::width, width);
        measure(barY, layout.rows, &Item::placeY, &Item::height, height);
    }

    const int pageWidth = list.pageWidth != 0 ? list.pageWidth : services.width;
    int slideX = list.slideX.now(services);
    const int slideY = list.slideY.now(services);
    if (list.wraps) {
        // The first page follows the last one, and the other way round.
        if (index == 0 && (list.pageCount_ - 1) * pageWidth < slideX) slideX -= list.pageCount_ * pageWidth;
        if (index == list.pageCount_ - 1 && slideX < 0) slideX += list.pageCount_ * pageWidth;
    }
    const int left = options ? options->layout.viewLeft : layout.x;
    const int top = options ? options->layout.viewTop : layout.y;
    if (list.pagesBelow == 0) {
        x = ((pageWidth * index + list.x) - slideX) + left;
    } else if (list.pagesBelow == 1) {
        x = list.x + left;
    }
    if (list.fromRight) x = -x;
    if (list.turnSide != 0) {
        if (index == list.target) {
            x = (pageWidth * list.turnSide - list.slideNeighbour.now(services)) + left;
        } else if (index == list.page) {
            x = left - list.slideNeighbour.now(services);
        }
    }
    const float scrolledX = scrollX.now(services);
    if (list.pagesBelow == 0) {
        y = list.y + top;
    } else if (list.pagesBelow == 1) {
        y = ((index * services.height + list.y) - slideY) + top;
    }
    const float scrolledY = scrollY.now(services);

    const float pageX = static_cast<float>(static_cast<int>(static_cast<float>(x) - scrolledX));
    const float pageY = static_cast<float>(static_cast<int>(static_cast<float>(y) - scrolledY));
    const bool roundY = (layout.arrangement == kRows || layout.arrangement == kRowsFromRight) && barY.reach != 0.0f && layout.wrapY == 2;
    const bool roundX = layout.arrangement == kColumns && barX.reach != 0.0f && layout.wrapX == 2;
    for (Item& item : items) {
        const float atX = item.placeX.now(services);
        const float atY = item.placeY.now(services);
        const bool scrolls = innerOnly && item.inInner;  // (it isn't brought to a whole pixel there)
        const float baseX = !innerOnly ? pageX : scrolls ? static_cast<float>(x) - scrolledX : static_cast<float>(x);
        const float baseY = !innerOnly ? pageY : scrolls ? static_cast<float>(y) - scrolledY : static_cast<float>(y);
        item.x = baseX + atX;
        item.y = baseY + atY;
        if (roundY) comeRound(item.y, item.height, atY, items.back().placeY.now(services), baseY, layout.stepY, top - slideY, height);
        if (roundX) comeRound(item.x, item.width, atX, items.back().placeX.now(services), baseX, layout.stepX, left - slideX, width);
        for (Image* image : {item.normal, item.over, item.pressed}) {
            if (image) image->setPlace(item.x, item.y);
        }
        const auto whole = [](float value) { return static_cast<float>(static_cast<int>(value)); };
        if (item.touchW == 0.0f || item.touchH == 0.0f) {
            item.touchFrom = {whole(item.x), whole(item.y)};
            item.touchSize = {whole(item.width), whole(item.height)};
        } else {
            item.touchFrom = {whole(whole(item.touchX) + item.x), whole(whole(item.touchY) + item.y)};
            item.touchSize = {item.touchW, item.touchH};
        }
        if (settled) {
            item.seenX = item.x;
            item.seenY = item.y;
        }
    }
    if (settled) placed = true;
}

// Kanon.exe 0x140237c90, AIR.exe 0x14023b050; the other two do it where they need it.
void ItemSelect::Page::addTouchAreas() {
    // The exe takes the item's number for its place among the areas that scroll, which is right only if no fixed item comes
    // before it (CARTAGRA.exe 0x14029e060).
    if (list.rules_.onlyInnerScrolls && inner.w != 0 && inner.h != 0) {
        for (int i = 0; i < count; ++i) {
            const Item& item = items[static_cast<size_t>(i)];
            if (!item.inInner) continue;
            touch.setOff(i, static_cast<float>(inner.x + x + inner.w) <= item.x || item.x + item.width < static_cast<float>(inner.x + x) ||
                                static_cast<float>(inner.h + inner.y + y) <= item.y || item.y + item.height < static_cast<float>(inner.y + y));
        }
    }
    // An area that is kept as a pointer to a box of the task stands where the task does (kinds 2 and 3 in 0x1402a6ea0). A box is
    // moved by the task once more, along with what its drawing is moved: TouchAreas::at() does that for all of them.
    const auto placeOfTask = [this] {
        const TaskList* const tasks = services().tasks;
        const FiberTask* const now = tasks ? tasks->current() : nullptr;
        return now ? Point{now->x(), now->y()} : Point{};
    };
    for (int i = touchFixed.count() + touch.count(); i < count; ++i) {
        const Item* item = &items[static_cast<size_t>(i)];
        TouchAreas::Area area;
        area.id = static_cast<int16_t>(i);
        if (item->circle[0] == 0) {
            area.box = [item, placeOfTask] {
                const Point place = placeOfTask();
                return TouchAreas::Box{item->touchFrom.x + place.x, item->touchFrom.y + place.y, item->touchSize.x, item->touchSize.y};
            };
            if (item->touches) area.inside = [item](Point point, const TouchAreas::Box&) { return item->touches(point); };
        } else {
            // Its middle, from the item's corner; set when the area is made.
            const float middleX = static_cast<float>(item->circle[1]);
            const float middleY = static_cast<float>(item->circle[2]);
            area.radius = static_cast<float>(item->circle[0]);
            area.box = [item, middleX, middleY, placeOfTask] {
                const Point place = placeOfTask();
                return TouchAreas::Box{middleX + item->x + place.x, middleY + item->y + place.y, 0.0f, 0.0f};
            };
        }
        (list.rules_.onlyInnerScrolls && !item->inInner ? touchFixed : touch).add(std::move(area));
    }
}

// ---- The items ------------------------------------------------------------------------------------------------------

namespace {

// A picture of the page in a place of its own; without a cut it is shown as it is. Inlined in Kanon.exe 0x140235d00 and
// 0x140236600.
Image* addPicture(ImageList& images, const Image& picture, int x, int y, ItemSelect::Cut cut) {
    Image& image = images.add(picture);
    image.show();
    image.setPlace2(x, y);
    if (!cut.empty()) image.setSource(cut.x, cut.y, cut.w, cut.h);
    return &image;
}

}  // namespace

// Kanon.exe 0x140236600, CARTAGRA.exe 0x14029c1c0, LUNARiA.exe 0x140231d30, AIR.exe 0x140239960.
ItemSelect::Item& ItemSelect::Page::add(int atX, int atY, const Image* normalPicture, Cut normalCut, const Image* overPicture, Cut overCut,
                                        const Image* pressedPicture, Cut pressedCut, int imageX, int imageY) {
    const int number = count++;
    Item& item = items.emplace_back();
    item.page = this;
    item.task = list.task;
    item.index = number;

    int pictureWidth = normalCut.w;
    int pictureHeight = normalCut.h;
    if (normalPicture) {
        item.normal = addPicture(*pictures, *normalPicture, imageX, imageY, normalCut);
        if (normalCut.empty()) {
            pictureWidth = static_cast<int16_t>(item.normal->canvasWidth());
            pictureHeight = static_cast<int16_t>(item.normal->canvasHeight());
        }
        // Another state is a cut, of its own picture or the first one; for `pressed` a picture alone does, too.
        if (!overCut.empty()) item.over = addPicture(*pictures, overPicture ? *overPicture : *normalPicture, imageX, imageY, overCut);
        if (!pressedPicture && !pressedCut.empty()) pressedPicture = normalPicture;
        if (pressedPicture) item.pressed = addPicture(*pictures, *pressedPicture, imageX, imageY, pressedCut);
    }
    item.imageX = static_cast<float>(imageX);
    item.imageY = static_cast<float>(imageY);

    if (atX != kUnset && atY != kUnset) {
        item.placeX.put(static_cast<float>(atX));
        item.placeY.put(static_cast<float>(atY));
        inOrder = false;
    } else if (layout.arrangement != kFree) {
        const int fromRight = (layout.columns - number) - 1;
        if (atX == kUnset) {
            if (layout.arrangement == kRows) atX = (number % layout.columns) * layout.stepX;
            if (layout.arrangement == kColumns) atX = (number / layout.rows) * layout.stepX;
            if (layout.arrangement == kRowsFromRight) atX = (fromRight % layout.columns) * layout.stepX;
        }
        if (atY == kUnset) {
            if (layout.arrangement == kRows) atY = (number / layout.columns) * layout.stepY;
            if (layout.arrangement == kColumns) atY = (number % layout.rows) * layout.stepY;
            // (After the first row both numbers are below 0, exe.)
            if (layout.arrangement == kRowsFromRight) atY = (fromRight / layout.columns) * layout.stepY;
        }
        item.placeX.put(static_cast<float>(atX));
        item.placeY.put(static_cast<float>(atY));
    }
    const bool ordered = !list.rules_.handEndsOrder || inOrder;
    item.width = static_cast<float>(ordered && layout.itemWidth != 0 ? layout.itemWidth : pictureWidth);
    item.height = static_cast<float>(ordered && layout.itemHeight != 0 ? layout.itemHeight : pictureHeight);
    item.pageIndex = index;
    item.choice.page = index;
    item.choice.item = number;
    item.hidden = false;
    item.usable = true;
    item.alpha.put(layout.alpha);
    item.greyAlpha.put(layout.greyAlpha);
    item.caption.clear();

    const Services& services = list.services_;
    if (layout.arrangement == kRows || layout.arrangement == kRowsFromRight) {
        const float reach = (item.placeY.now(services) + item.height) - static_cast<float>(height);
        if (barY.reach < reach) {
            barY.reach = reach;
            if (list.cut.w != 0 && list.cut.h != 0) cut = true;
        }
        if (ordered) layout.rows = std::max(layout.rows, number / layout.columns + 1);
    }
    if (layout.arrangement == kColumns) {
        const float reach = (item.placeX.now(services) + item.width) - static_cast<float>(width);
        if (barX.reach < reach) {
            barX.reach = reach;
            if (list.cut.w != 0 && list.cut.h != 0) cut = true;
        }
        if (ordered) layout.columns = std::max(layout.columns, number / layout.rows + 1);
    }
    return item;
}

void ItemSelect::Page::standInRows(int rows, int itemWidth, int itemHeight, int stepX, int stepY) {
    layout.arrangement = kRows;
    layout.columns = 1;
    layout.rows = rows;
    layout.itemWidth = itemWidth;
    layout.itemHeight = itemHeight;
    layout.stepX = stepX;
    layout.stepY = stepY;
    layout.skipsGaps = 0;
    width = itemWidth;
    height = (rows - 1) * stepY + itemHeight;
    touch.unlink();
    touchFixed.unlink();
    inOrder = true;
}

// A gap in the arrangement: nothing is drawn there, and the cursor passes over it. Kanon.exe 0x140236fe0,
// CARTAGRA.exe 0x14029cb20, LUNARiA.exe 0x140232710, AIR.exe 0x14023a2a0.
ItemSelect::Item& ItemSelect::Page::addPlain() {
    const int number = count++;
    Item& item = items.emplace_back();
    item.hidden = true;
    item.index = number;
    if (list.rules_.plainItemsFaint) {
        item.alpha.put(list.next.alpha);
        item.greyAlpha.put(list.next.greyAlpha);
        item.choice.page = 0;
    }
    // (The rows are stepX apart here, not stepY: 0x140237094, 0x14023712b.)
    if (layout.arrangement == kRows) {
        item.placeX.put(static_cast<float>((number % layout.columns) * layout.stepX));
        item.placeY.put(static_cast<float>((number / layout.columns) * layout.stepX));
    } else if (layout.arrangement == kRowsFromRight) {
        const int fromRight = (layout.columns - number) - 1;
        item.placeX.put(static_cast<float>((fromRight % layout.columns) * layout.stepX));
        item.placeY.put(static_cast<float>((fromRight / layout.columns) * layout.stepX));
    } else if (layout.arrangement == kColumns) {
        item.placeX.put(static_cast<float>((number / layout.rows) * layout.stepX));
        item.placeY.put(static_cast<float>((number % layout.rows) * layout.stepY));
    }
    item.width = static_cast<float>(layout.itemWidth);
    item.height = static_cast<float>(layout.itemHeight);
    return item;
}

// Kanon.exe 0x140235d00, CARTAGRA.exe 0x14029ba20, LUNARiA.exe 0x140231460, AIR.exe 0x1402390b0.
void ItemSelect::fillItem(Item& item, ImageList& images, const ItemSource& source, int imageX, int imageY) {
    item.page = nullptr;
    item.list = this;
    item.task = task;
    Cut size = source.normalCut;
    if (source.normal || source.normalCut.empty()) {
        if (source.normal) item.normal = addPicture(images, *source.normal, imageX, imageY, source.normalCut);
        else size = source.overCut;
        // Without a picture of its own another state is a cut of the first picture.
        const auto state = [&](const Image* picture, Cut stateCut) -> Image* {
            if (!picture && !stateCut.empty()) picture = source.normal;
            return picture ? addPicture(images, *picture, imageX, imageY, stateCut) : nullptr;
        };
        item.over = state(source.over, source.overCut);
        item.pressed = state(source.pressed, source.pressedCut);
    }
    item.width = static_cast<float>(size.w);
    item.height = static_cast<float>(size.h);
    item.imageX = static_cast<float>(imageX);
    item.imageY = static_cast<float>(imageY);
    item.placeX.put(static_cast<float>(source.x));
    item.placeY.put(static_cast<float>(source.y));
    item.x = item.placeX.now(services_);
    item.y = item.placeY.now(services_);
    item.pageIndex = item.index;
    item.choice.page = item.index;
    item.choice.item = item.index;
    item.hidden = false;
    item.usable = true;
    item.alpha.put(next.alpha);
    item.greyAlpha.put(next.greyAlpha);
    item.circle = {};
    item.touches = nullptr;
    item.onFrame = nullptr;
    item.onPrepareDraw = nullptr;
    item.draw = nullptr;
    item.reserved368 = nullptr;
    item.mayDecide = nullptr;
    item.onDecided = nullptr;
    item.caption.clear();
    item.reserved2a4 = 0;
    item.take(source);
}

// ---- Which one is selected ------------------------------------------------------------------------------------------

// Kanon.exe 0x140235a80, CARTAGRA.exe 0x14029b3e0, AIR.exe 0x140238b40.
void ItemSelect::takeCursorAway() {
    if (page < 0 || page >= pageCount_) return;
    Page& here = currentPage();
    here.cursor.item = -1;
    last.item = -1;
    if (here.options) here.options->selected = -1;
}

// Kanon.exe 0x140235ad0, CARTAGRA.exe 0x14029b430, LUNARiA.exe 0x140231230, AIR.exe 0x140238b90.
int ItemSelect::cursorItem() const {
    if (page < 0 || page >= pageCount_) return -1;
    const Page& here = *pages[static_cast<size_t>(page)];
    return here.cursor.item >= 0 && here.cursor.item < here.count ? here.cursor.item : -1;
}

// Kanon.exe 0x140235b10, CARTAGRA.exe 0x14029b470, LUNARiA.exe 0x140231270, AIR.exe 0x140238bd0.
bool ItemSelect::setCursor(int item) {
    if (page < 0 || page >= pageCount_ || item < 0 || item >= currentPage().count) return false;
    currentPage().cursor.item = item;
    last.item = -1;
    return true;
}

// Kanon.exe 0x140235b60, CARTAGRA.exe 0x14029b4c0, LUNARiA.exe 0x1402312c0, AIR.exe 0x140238c20.
ItemSelect::Item& ItemSelect::item() {
    static Item none;  // 0x141715ed0
    const int at = cursorItem();
    return at < 0 ? none : currentPage().items[static_cast<size_t>(at)];
}

// Kanon.exe 0x140235c30, CARTAGRA.exe 0x14029b590, LUNARiA.exe 0x140231390, AIR.exe 0x140238cf0.
ItemSelect::Choice& ItemSelect::choice() {
    static Choice none;  // 0x141716860
    const int at = cursorItem();
    return at < 0 ? none : currentPage().items[static_cast<size_t>(at)].choice;
}

// Kanon.exe 0x140237f10, LUNARiA.exe 0x140233340, AIR.exe 0x14023b1d0, CARTAGRA.exe 0x14029e2d0.
void ItemSelect::Page::sound(int id, int item, bool mayBeQuiet) {
    const Services& services = list.services_;
    const double now = services.clock->time().milliseconds();  // the time itself, not the frame's (0x140287a50)
    if (id == list.lastSound && list.soundTimer_.elapsed(now) < 60.0) return;
    if (item < 0) item = cursor.item;
    Item* const on = isItem(*this, item) ? &items[static_cast<size_t>(item)] : nullptr;
    constexpr int kMoved = 3;
    if (list.rules_.keepsSoundItem && on && id == kMoved) {
        if (soundId == kMoved && soundItem == item) return;
        if (list.slides()) return;
        if (services.input->device == Device::Mouse && mayBeQuiet) {
            // The item has come to the mouse, not the mouse to the item.
            const Mouse& mouse = services.input->mouse;
            const bool wasOnIt = heldBy(services, mouse.previous, *on) && (!on->inInner || inInner(*this, mouse.previous));
            if (!mouse.moved || mouse.ignorePosition || wasOnIt) {
                soundId = kMoved;
                soundItem = item;
                return;
            }
        }
    }
    if (on && playSound) {
        playSound(*on, id);
    } else if (on && list.playSound) {
        list.playSound(*on, id);
    } else {
        // (CARTAGRA.exe calls the list's function with an empty item here; the one it is given makes the same sound.)
        services.sound->system().play({.id = id, .mode = -1});
    }
    list.soundTimer_.restart(now);
    list.lastSound = id;
    soundId = id;
    soundItem = item;
}

// ---- From page to page ----------------------------------------------------------------------------------------------

// Kanon.exe 0x140234ed0, LUNARiA.exe 0x1402306c0, AIR.exe 0x140238040, CARTAGRA.exe 0x14029a670.
bool ItemSelect::turnTo(int to, bool sound, bool asNeighbour, bool toEdge, int frames) {
    if (pageCount_ < 2 || to == page || to == target) return false;
    if (std::abs(to - page) == 1) asNeighbour = false;
    const int width = pageWidth != 0 ? pageWidth : services_.width;
    const auto at = [&](int number) -> Page& { return *pages[static_cast<size_t>(number)]; };
    if (target != kUnset && (slideNeighbour.moving(services_) || asNeighbour)) {
        // Such a slide can't be turned round: the page that is coming arrives now.
        lastInput = services_.clock->now();
        slideX.finishNow(services_);
        slideNeighbour.finishNow(services_);
        Page& from = at(page);
        page = target;
        target = kUnset;
        slideX.put(page * width);
        slideNeighbour.put(0);
        if (onTurned) onTurned(from, at(page));
    }
    if (sound) services_.sound->system().play({.id = 7, .mode = -1});
    lastInput = services_.clock->now();
    services_.input->pointers.useFlick();

    if (!rules_.turnHasFrames || frames < 0) frames = turnFrames;
    target = to;
    turnSide = 0;
    int side = 0;
    if (asNeighbour) {
        side = page < to ? 1 : -1;
        turnSide = side;
        slideNeighbour.glide(side * width, frames);
    } else {
        if (std::abs(to - page) == 1) side = page < to ? 1 : -1;
        if (pagesBelow == 0) slideX.glide(width * to, frames);
        if (pagesBelow == 1) slideY.glide(to * services_.height, frames);
    }
    // Over the edge: page -1 is the last one, and it slides on from there.
    if (target < 0) target += pageCount_;
    if (target >= pageCount_) target -= pageCount_;

    Page& from = at(page);
    Page& next = at(target);
    const bool mouse = services_.input->device == Device::Mouse;
    if (!mouse && next.cursor.item < 0) next.cursor.item = ~next.cursor.item;
    carryCursor(from, next, toEdge, side);
    if (onTurn) onTurn(from, next);
    if (hoverOnly == 1 && mouse) {
        next.cursor.item = -1;
        if (rules_.keepsSoundItem) next.soundItem = -1;
        if (!rules_.turnShowsLastRow && next.options) next.options->selected = -1;
    }
    if (rules_.turnShowsLastRow && next.options) {
        next.options->showLastRow();
        next.options->forgetMouseBeside();
        if (!mouse && next.options->selected < 0) next.options->selected = 0;
        next.options->selectedSince = services_.clock->counter() + 15.0;
    }
    return true;
}

// Kanon.exe 0x140235720, CARTAGRA.exe 0x14029ae20, LUNARiA.exe 0x140230ef0, AIR.exe 0x1402387f0. CARTAGRA.exe can also fade from
// one page to the next (turnStyle 2), which its title does.
bool ItemSelect::turning() {
    if (fadingTurn.on) {
        // Page 0 for a number below it, as the exe's walk along its list of pages does; one behind the last is a crash there.
        const auto strengthOf = [&](int number) -> AskedFader<int>& {
            if (number >= pageCount_) fail("Luca System: a page behind the last one fades in");
            return pages[static_cast<size_t>(std::max(number, 0))]->strength;
        };
        const double passed = services_.clock->counter() - fadingTurn.since;
        if (fadingTurn.half == 0) {
            if (passed < static_cast<double>(fadingTurn.outFrames)) {
                strengthOf(page).put(static_cast<int>(255.0 - passed * 255.0 / static_cast<double>(fadingTurn.outFrames)));
                return true;
            }
            fadingTurn.since = services_.clock->counter();
            strengthOf(page).put(255);
            fadingTurn.half = 1;
            turnTo(fadingTurn.to, false, false, fadingTurn.toEdge, 0);
            strengthOf(fadingTurn.to).put(0);
            strengthOf(fadingTurn.to).glide(255, fadingTurn.inFrames);
        }
        if (fadingTurn.half == 1) {
            if (services_.clock->counter() - fadingTurn.since < static_cast<double>(fadingTurn.inFrames / 2)) return true;
            fadingTurn.half = 0;
        }
    }
    const bool faded = fadingTurn.on;
    if (target == kUnset) fadingTurn.on = false;
    if (target == kUnset) return false;
    lastInput = services_.clock->now();
    slideX.stepsWhenAsked = false;
    slideX.step(services_.motion, services_.motionRules);
    slideNeighbour.stepsWhenAsked = false;
    slideNeighbour.step(services_.motion, services_.motionRules);
    if (slideX.moving(services_) || slideNeighbour.moving(services_)) {
        Cursor& cursor = pages[static_cast<size_t>(target)]->cursor;
        cursor.since = services_.clock->counter() + static_cast<double>(glowLead);
        cursor.moved = services_.clock->counter();
        return true;
    }
    // (Pages below each other arrive at once: the exe doesn't ask for slideY.)
    Page& from = currentPage();
    page = target;
    target = kUnset;
    fadingTurn.on = false;
    if (!faded) {
        slideX.put(page * (pageWidth != 0 ? pageWidth : services_.width));
        slideNeighbour.put(0);
    }
    turnSide = 0;
    Page& here = currentPage();
    if (onTurned) onTurned(from, here);
    if (here.onMove) here.onMove(here, here.cursor.item, here.cursor.item, -1);
    return false;
}

// Kanon.exe 0x1402352a0, CARTAGRA.exe 0x14029aa50, LUNARiA.exe 0x140230a70, AIR.exe 0x140238420.
void ItemSelect::carryCursor(const Page& from, Page& to, bool toEdge, int side) {
    if (target != kUnset && target == pageCount_) return;
    const Layout& grid = to.layout;
    if (from.layout.arrangement != grid.arrangement || from.layout.columns != grid.columns || from.layout.rows != grid.rows) return;
    if (grid.arrangement == kFree && toEdge) {
        // The leftmost or the rightmost.
        Items all;
        for (const Item& item : to.items) all.push_back(&item);
        if (all.empty()) return;
        sortFromStart(to, all, [](const Item* a, const Item* b) { return a->x < b->x; });
        to.cursor.item = side < 0 ? all.back()->index : all.front()->index;
        return;
    }

    const bool rows = grid.arrangement == kRows || grid.arrangement == kRowsFromRight;
    const auto number = [&](int column, int row) { return rows ? row * grid.columns + column : column * grid.rows + row; };
    const auto free = [&](int column, int row) {
        const int at = number(column, row);
        return isItem(to, at) && !to.items[static_cast<size_t>(at)].hidden;
    };
    int found = -1;
    if (rows || grid.arrangement == kColumns) {
        const int before = from.cursor.item;
        int column = rows ? before % grid.columns : before / grid.rows;
        const int row = rows ? before / grid.columns : before % grid.rows;
        int at = row;
        // Looks through a column from this row upwards and round. (Where the row isn't one of the grid's, because the cursor is
        // below 0 or the page has more items than the grid, the exe turns for ever in a column without a free place; here it
        // ends once every row has had its turn.)
        const int most = std::max(row, 0) + grid.rows + 1;
        const auto look = [&] {
            for (int tried = 0; tried == 0 || (at != row && tried <= most); ++tried) {
                if (free(column, at)) return true;
                if (--at < 0) at = grid.rows - 1;
            }
            at = row;
            return false;
        };
        if (!toEdge || side > 0) {
            if (toEdge || !free(column, row)) column = 0;
            // (As many columns as the grid has rows, exe.)
            bool there = false;
            do {
                there = look();
            } while (!there && ++column < grid.rows);
            if (!there) column = from.layout.columns - 1;
        } else if (side < 0) {
            column = grid.columns - 1;
            bool there = false;
            do {
                there = look();
            } while (!there && --column >= 0);
            if (!there) column = 0;
        }
        found = number(column, at);
    }
    if (services_.input->device == Device::Mouse && hoverOnly != 0) {
        to.cursor.item = -1;
    } else {
        if (!isItem(to, found) || to.items[static_cast<size_t>(found)].hidden) return;
        to.cursor.item = found;
    }
    last.item = -1;
}

}  // namespace nyan::luca
