// How a menu's items are drawn, with the marks of its pages, and what is remembered of where it stands.
// The part of class cItemSelect at Kanon.exe 0x1402380d0 to 0x14023eff0.

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {

using Page = ItemSelect::Page;
using Item = ItemSelect::Item;
using Cursor = ItemSelect::Cursor;
using Caption = ItemSelect::Caption;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr double kPi = 3.1415927410125732;  // 0x1404a54c0: the float's value in a double

// The exe's functions for boxes and strings take NaN for "not given", and kUnset stands for it in whole numbers.
float given(int value) { return value == kUnset ? kNaN : static_cast<float>(value); }
int orZero(int value) { return value == kUnset ? 0 : value; }

// What cvttss2si makes of it: 0x80000000 of NaN and of what is too large.
int whole(float value) { return value >= -2147483648.0f && value < 2147483648.0f ? static_cast<int>(value) : std::numeric_limits<int>::min(); }

// A colour's alpha less strong, never above 255.
uint32_t dimmed(uint32_t colour, int by) {
    const uint32_t alpha = std::min((colour >> 24) * static_cast<uint32_t>(by) / 0xff, 0xffu);
    return alpha << 24 | (colour & 0xffffff);
}

// Where a coordinate will be when what moves it has come to its end. Written out wherever the exe measures a page.
int restingPlace(AskedFader<float>& place, const Services& services) {
    const float now = place.now(services);
    if (!place.moving(services)) return whole(now);
    const bool glides = place.state == Fader<float>::Holding && place.length != 0.0f;
    return whole(glides ? place.to : place.held);
}

// The character the exe's own loops read as UTF-8 at `i`; past the end 0.
uint32_t takeUtf8(std::string_view text, size_t& i) {
    const auto byte = [&](size_t at) { return at < text.size() ? static_cast<uint32_t>(static_cast<uint8_t>(text[at])) : 0u; };
    const uint32_t first = byte(i++);
    if (first < 0x80) return first;
    const uint32_t second = byte(i++) & 0x3f;
    if ((first & 0xf0) < 0xe0) return (first & 0x3f) << 6 | second;
    return ((first & 0xf) << 6 | second) << 6 | (byte(i++) & 0x3f);
}

// Kanon.exe 0x1400adba0: looks for an ASCII string without regard to case.
bool findsInBytes(std::string_view text, std::string_view wanted) {
    const auto lower = [](uint32_t c) { return c - 'A' < 26u ? c + 0x20 : c; };
    const auto want = [&](size_t i) { return lower(static_cast<uint8_t>(wanted[i])); };
    for (size_t start = 0; start < text.size();) {
        if (lower(takeUtf8(text, start)) != want(0)) continue;
        size_t at = start, matched = 1;
        while (at < text.size() && matched < wanted.size() && lower(takeUtf8(text, at)) == want(matched)) ++matched;
        if (matched == wanted.size()) return true;
    }
    return false;
}

// The bytes those loops go over. They take every text for UTF-8: in one that is UTF-16 a line break is any byte 0x0a, also
// half of a character like U+300A, and two characters are only found across the halves of others.
std::string bytesOf(const Caption& caption, int language) {
    const std::u16string& text = caption.text[static_cast<size_t>(language)];
    if (!caption.utf16[static_cast<size_t>(language)]) return utf16ToUtf8(text);
    std::string bytes;
    for (const char16_t c : text) {
        bytes.push_back(static_cast<char>(c & 0xff));
        bytes.push_back(static_cast<char>(c >> 8));
    }
    return bytes;
}

// The text has something in it that only the engine's own layout can do.
bool needsLayout(std::string_view text) {
    for (const std::string_view tag : {"$S", "$C", "$[", "$I", "$d", "\n"})
        if (findsInBytes(text, tag)) return true;
    return false;
}

// A character with a Shift-JIS code of 0x829f to 0x8396. AIR.exe 0x14023dcc0 has the codes from its table 0x14058d5e0.
bool hasKana(std::string_view text) {
    for (size_t i = 0; i < text.size();) {
        size_t at = i;
        const uint32_t c = takeUtf8(text, at);
        if ((c >= 0x3041 && c <= 0x3093) || (c >= 0x30a1 && c <= 0x30f6)) return true;
        i = at;
    }
    return false;
}

const std::u16string& textOf(const Caption& caption, int language) {
    return caption.text[static_cast<size_t>(languageWithText(caption.text, language))];
}

// The colours of a caption for the lines there are now. Kanon.exe 0x1401b94a0, LUNARiA.exe 0x1401b6380,
// AIR.exe 0x1401bdb20, CARTAGRA.exe 0x14021aaf0.
void colour(Text& text, const Caption& caption) {
    text.baseColour = caption.colour;
    switch (caption.style) {
        case 1: text.setStyle(Text::kShadow, caption.backColour, -2); break;
        case 2: text.setStyle(caption.backColour >> 24 != 0 ? Text::kOutline : Text::kPlain, caption.backColour, -1); break;
        case 3:
        case 4: {
            // Goes by the alpha of the colour the line had until now, so it takes two calls to get the outline.
            const auto style = [&](TextLine& line) {
                const int8_t wide = caption.style == 3 ? Text::kWideOutline : Text::kWiderOutline;
                line.style = line.styleColour >> 24 != 0 ? wide : static_cast<int8_t>(Text::kPlain);
                line.styleColour = caption.backColour;
                line.ownShadow = -1;
            };
            if (text.separateName) style(text.nameLine);
            for (const TextLine& line : text.ring()) style(const_cast<TextLine&>(line));
            break;
        }
        default: break;
    }
}

struct Box {
    int minX = kUnset, minY = kUnset, maxX = kUnset, maxY = kUnset;

    // Kanon.exe 0x1402380d0 and the two behind it.
    void take(int x, int y, float width, float height) {
        const float right = static_cast<float>(x) + width, bottom = static_cast<float>(y) + height;
        minX = minX == kUnset ? x : std::min(minX, x);
        minY = minY == kUnset ? y : std::min(minY, y);
        if (maxX == kUnset || static_cast<float>(maxX) < right) maxX = whole(right);
        if (maxY == kUnset || static_cast<float>(maxY) < bottom) maxY = whole(bottom);
    }
    bool wide() const { return minX != kUnset && maxX != kUnset; }
    bool there() const { return wide() && minY != kUnset && maxY != kUnset; }
};

Box around(Page& page) {
    Box box;
    for (Item& item : page.items) {
        const int x = restingPlace(item.placeX, page.services());
        const int y = restingPlace(item.placeY, page.services());
        box.take(page.layout.x + x, page.layout.y + y, item.width, item.height);
    }
    return box;
}

// An options page's scrolling, moved on if this frame hasn't yet.
float scrolled(OptionsPage& options, const Services& services) {
    options.scroll.step(services.motion, services.motionRules);
    return options.scroll.value();
}

// So many of the 1280 pixels a screen has at least.
int part(int value, int of1280) { return value * of1280 / 0x500; }

}  // namespace

// ---- A page's box ---------------------------------------------------------------------------------------------------

// Kanon.exe 0x1402380d0, CARTAGRA.exe 0x14029e660, LUNARiA.exe 0x140233500, AIR.exe 0x14023b4e0.
ItemSelect::Box ItemSelect::Page::bounds() {
    const auto box = around(*this);
    if (!box.there()) return {};
    return {box.minX, box.minY, box.maxX - box.minX, box.maxY - box.minY};
}

// Kanon.exe 0x1402384b0, CARTAGRA.exe 0x14029ea30, LUNARiA.exe 0x1402338c0, AIR.exe 0x14023b8b0.
void ItemSelect::Page::fitToItems() {
    const auto box = around(*this);
    if (!box.there()) return;
    const float left = static_cast<float>(box.minX - layout.x), up = static_cast<float>(box.minY - layout.y);
    width = box.maxX - box.minX;
    height = box.maxY - box.minY;
    layout.x = box.minX;
    layout.y = box.minY;
    for (Item& item : items) {
        item.placeX.put(item.placeX.held - left);
        item.placeY.put(item.placeY.held - up);
    }
}

// Kanon.exe 0x140238910, CARTAGRA.exe 0x14029eeb0, LUNARiA.exe 0x140233d00, AIR.exe 0x14023bd00.
void ItemSelect::Page::fitWidth() {
    const auto box = around(*this);
    if (box.wide()) width = box.maxX - box.minX;
}

// ---- Pictures -------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140238ba0, CARTAGRA.exe 0x14029f120, LUNARiA.exe 0x140233f60, AIR.exe 0x14023bf70. The exe takes
// the page's list of pictures without looking whether there is one.
bool ItemSelect::Item::setPictures(const Image* normalPicture, Cut normalCut, const Image* overPicture, Cut overCut, const Image* pressedPicture,
                                   Cut pressedCut, int atX, int atY) {
    if (!normalPicture) return false;
    // Only for a picture it doesn't have yet or loses: turn and page buttons have no page, but all their pictures.
    const auto images = [&]() -> ImageList& { return *page->pictures; };
    const auto show = [&](Image*& own, const Image& picture) {
        if (own)
            static_cast<ImageRef*>(own)->follow(const_cast<Image&>(picture));
        else
            own = &images().add(picture);
    };
    const auto cutTo = [](Image& own, Cut c) {
        if (!c.empty()) own.setSource(c.x, c.y, c.w, c.h);
    };
    const auto forget = [&](Image*& own) {
        if (own) images().remove(*own);
        own = nullptr;
    };

    show(normal, *normalPicture);
    cutTo(*normal, normalCut);
    normal->setPlace2(atX, atY);

    // Without a picture of its own `over` stays the one it is, and only its cut changes.
    if (overPicture) show(over, *overPicture);
    if (!overPicture && overCut.w == 0 && overCut.h == 0) {
        forget(over);
    } else if (over) {  // (The exe crashes if there is none yet.)
        cutTo(*over, overCut);
        over->setPlace2(atX, atY);
    }

    if (!pressedPicture) {
        if (pressedCut.empty()) {
            forget(pressed);
            return true;
        }
        pressedPicture = normalPicture;
    }
    show(pressed, *pressedPicture);
    cutTo(*pressed, pressedCut);
    pressed->setPlace2(atX, atY);
    return true;
}

// ---- Drawing --------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140026a60, CARTAGRA.exe 0x1400314f0.
bool ItemSelect::turnsNow() {
    return target != kUnset || slideX.moving(services_) || slideNeighbour.moving(services_) || fadesBetweenPages();
}

// Inlined in Kanon.exe 0x140238f70 and 0x14023d240.
bool ItemSelect::slides() const {
    if (!task) return false;
    for (ObjectLink* one = task->parts.first; one; one = one->next()) {
        const auto* screen = dynamic_cast<const SlideScreen*>(one);
        if (screen && (screen->state != SlideScreen::Resting || (screen->mover && screen->mover->y[0].busy()))) return true;
    }
    return false;
}

bool ItemSelect::onScreen(const Page& one) const {
    const int screen = pageWidth != 0 ? pageWidth : services_.width;
    int left = one.areaX != kUnset ? one.areaX : one.x;
    int width = one.areaW != 0 ? one.areaW : one.width != 0 ? one.width : screen;
    if (one.options) {
        left -= one.options->layout.viewLeft;
        width = screen;
    } else if (rules_.goesByFarthestItem && one.layout.arrangement != kFree && !one.inOrder) {
        float from = kNaN, to = kNaN;
        for (const Item& item : one.items) {
            const int x = whole(item.x);
            const auto start = static_cast<float>(x), end = static_cast<float>(whole(item.width) + x);
            if (std::isnan(from) || start < from) from = start;
            if (std::isnan(to) || to < end) to = end;
        }
        left = whole(from);
        width = whole(to - from);
        // (Without items both are INT_MIN, and their sum is 0 in 32 bits.)
        const auto end = static_cast<int32_t>(static_cast<uint32_t>(width) + static_cast<uint32_t>(left));
        return page == one.index || (0 < end && left < screen);
    }
    return page == one.index || (0 < width + left && left < screen);
}

// Kanon.exe 0x140238f70, CARTAGRA.exe 0x14029f4f0, LUNARiA.exe 0x140234330, AIR.exe 0x14023c340.
void ItemSelect::draw(int alpha) {
    if (pages.empty() || !entered) return;
    Canvas& canvas = *services_.canvas;
    const bool isCut = cut.w != 0 && cut.h != 0;
    drawnAlpha = alpha;
    const bool sliding = rules_.waitsForSlides && slides();
    for (const auto& one : pages) one->place(!(one->placed || sliding));
    if (beforeDraw) beforeDraw(*this);
    if (isCut) canvas.clipRect(cut.x, cut.y, cut.w, cut.h);

    bool anyOptions = false;
    for (const auto& one : pages) {
        if (one->options) {
            if (!anyOptions) optionHintsDrawn_ = false;
            anyOptions = true;
        }
        if (onScreen(*one) && one->beforeDraw) one->beforeDraw(*one);
    }
    drawnOptions = false;
    for (const auto& one : pages)
        if (!rules_.goesByFarthestItem || onScreen(*one)) drawPage(*one, alpha);
    for (const auto& one : pages)
        if (onScreen(*one) && one->afterDraw) one->afterDraw(*one);
    if (afterDraw) afterDraw(*this);

    if (pageCount_ > 1) {
        if (isCut) canvas.clipShape(0, 0, 0, 0, 0);
        for (Item& button : turnButtons)
            if (button.index >= 0 && !button.hidden) drawTurnButton(button);
        for (Item& button : buttonsNow())
            if (button.index < pageCount_ && !button.hidden) drawPageButton(button);
        drawMarks();
    }
    if (const OptionsPage* options = currentPage().options) {
        if (ImageList* own = options->pictures[static_cast<size_t>(services_.language)]) own->draw();
    }
    if (isCut) canvas.clipShape(0, 0, 0, 0, 0);
    runsThisFrame = 0;
    mouseCounts = false;
}

// One page: its items in their order, and its scroll bars. Kanon.exe 0x140239380, CARTAGRA.exe 0x14029fd30, LUNARiA.exe
// 0x1402346b0, AIR.exe 0x14023c760.
void ItemSelect::drawPage(Page& one, int alpha) {
    one.drawnAlpha = alpha;
    const int x = one.areaX != kUnset ? one.areaX : one.x;
    // (Not the page's own width, as onScreen() has it.)
    const int width = one.areaW != 0 ? one.areaW : pageWidth != 0 ? pageWidth : services_.width;
    if (one.options) {
        drawOptions(one, x);
        return;
    }
    if (width + x < 1 || width <= x) return;

    Canvas& canvas = *services_.canvas;
    std::vector<Item*>& order = one.drawOrder;
    order.clear();
    for (Item& item : one.items) order.push_back(&item);
    std::sort(order.begin(), order.end(), [](const Item* a, const Item* b) {
        return a->reserved2a4 != b->reserved2a4 ? a->reserved2a4 < b->reserved2a4 : a->index < b->index;
    });

    const bool isCut = cut.w != 0 && cut.h != 0;
    const auto cutToPage = [&] {
        if (one.cut)
            canvas.clipRect(x, one.y, width, one.height);
        else if (isCut)
            canvas.clipRect(cut.x, cut.y, cut.w, cut.h);
        else
            canvas.clipRect(0, 0, 0, 0);
    };
    if (one.cut || isCut) cutToPage();
    const auto drawIt = [&](Item& item) {
        if (item.draw)
            item.draw(item, one.cursor);
        else if (one.drawItem)
            one.drawItem(item, one.cursor);
        else if (drawItem)
            drawItem(item, one.cursor);
        else
            drawOneItem(item, one.cursor);
    };
    bool inInner = false;
    for (Item* item : order) {
        if (one.cut) {
            const bool across = static_cast<float>(x) <= item->x + item->width && item->x < static_cast<float>(width + x);
            const bool down = static_cast<float>(one.y) <= item->y + item->height && item->y < static_cast<float>(one.height + one.y);
            if (!across || !down) continue;
        }
        if (item->hidden) continue;
        // CARTAGRA.exe 0x14029fd30.
        if (item->inInner && !inInner && one.inner.w != 0 && one.inner.h != 0) {
            canvas.clipRect(one.inner.x + one.x, one.inner.y + one.y, one.inner.w, one.inner.h);
            inInner = true;
        } else if (!item->inInner && inInner) {
            // (The exe goes back to the numbers its last clipRect() left, which have the task's offset in them already.)
            cutToPage();
            inInner = false;
        }
        drawIt(*item);
    }
    one.cursor.fresh = false;
    if (one.cut || inInner) {
        if (isCut)
            canvas.clipRect(cut.x, cut.y, cut.w, cut.h);
        else
            canvas.clipShape(0, 0, 0, 0, 0);
    }
    for (Item* item : order) drawCarried(*item, drawIt);
    drawBars(one);
    if (one.cut && isCut) canvas.clipRect(cut.x, cut.y, cut.w, cut.h);
}

// An item that is being carried is drawn a second time, where the finger has taken it. In CARTAGRA.exe 0x14029fd30.
void ItemSelect::drawCarried(Item& item, const std::function<void(Item&)>& drawIt) {
    Item::Carried& carried = item.carried;
    if (carried.state != Item::Carried::kNow && carried.state != Item::Carried::kLetGo) return;
    if (carried.state == Item::Carried::kNow) {
        carried.byX = services_.input->pointers.dragX();
        carried.byY = services_.input->pointers.dragY();
    }
    if (carried.byX == 0.0f && carried.byY == 0.0f) return;
    const AskedFader<float> placeX = item.placeX, placeY = item.placeY;
    const AskedFader<int> alpha = item.alpha;
    item.placeX.put(item.placeX.held + carried.byX);
    item.placeY.put(item.placeY.held + carried.byY);
    item.page->place(false);
    item.alpha.put((item.alpha.now(services_) * carried.alpha) / 0xff);
    if (carried.draw)
        carried.draw(item, carried.pointer);
    else
        drawIt(item);
    item.placeX = placeX;
    item.placeY = placeY;
    item.alpha = alpha;
    item.page->place(false);
}

// The scroll bars: the second half of Kanon.exe 0x140239380.
void ItemSelect::drawBars(Page& one) {
    Canvas& canvas = *services_.canvas;
    one.barTouch = {};
    // How long the thumb is: as much of the groove as the page is of its items, at least 20 pixels.
    const auto thumbLength = [](int seen, float all, int groove) {
        const int length = std::min(whole((static_cast<float>(seen) / all) * static_cast<float>(groove)), groove);
        return std::max(length, 0x14);
    };
    // Where it begins.
    const auto thumbAt = [](int groove, int thumb, float scrolled, int seen, float all, int start) {
        return (static_cast<float>(groove - thumb) * scrolled) / static_cast<float>(whole(all - static_cast<float>(seen))) + static_cast<float>(start);
    };
    // How far the items go.
    const bool farthest = rules_.goesByFarthestItem;
    const auto extent = [&](bool across, int seen, float reach) {
        float all = 0.0f;
        const auto end = [&](Item& item) { return (across ? item.placeX : item.placeY).now(services_) + (across ? item.width : item.height); };
        if (farthest) {
            for (Item& item : one.items)
                if (!item.hidden && (!across || item.inInner) && all < end(item)) all = end(item);
            return all == 0.0f ? static_cast<float>(seen) + reach : all;
        }
        all = static_cast<float>(whole(end(one.items.back())));
        return all == 0.0f ? static_cast<float>(whole(static_cast<float>(seen) + reach)) : all;
    };
    // The groove is dark at its left or upper side.
    const auto shade = [&](int strength) { return static_cast<uint32_t>(std::min(one.drawnAlpha * strength / 0xff, 0xff)) << 24; };

    const auto drawY = [&] {
        canvas.clipShape(0, 0, 0, 0, 0);
        const int groove = (one.height - one.barY.after) - one.barY.before;
        const float all = extent(false, one.height, one.barY.reach);
        const float scrolled = one.scrollY.now(services_);
        if (farthest && !(static_cast<float>(one.height) < all)) return;
        const int length = thumbLength(one.height, all, groove);
        const int top = one.barY.y + one.y + one.barY.before;
        const int left = one.barY.x + one.width + one.x;
        const float at = thumbAt(groove, length, scrolled, one.height, all, top);
        const int w = one.barY.width;
        if (one.drawBarY) {
            one.drawBarY(one, left, top, w, groove, at, length);
        } else {
            Parts& parts = *services_.parts;
            const float middle = given((left - 4) + w / 2);
            parts.frame(4, middle, given(top), 8.0f, given(groove), 1, {shade(0xd0), shade(0x30), shade(0xd0), shade(0x30)});
            parts.frame(4, middle, given(top), 8.0f, given(groove), 3, {shade(0x9e), shade(0x58), shade(0x9e), shade(0x58)});
            const uint32_t strong = static_cast<uint32_t>(std::min(one.drawnAlpha, 0xff)) << 24;
            parts.frame(8, given(left + 2), at, given(w - 4), static_cast<float>(length), 1, strong | 0xffffff);
            parts.frame(8, given(left + 2), at, given(w - 4), static_cast<float>(length), 3, strong);
        }
        one.barTouch = {left - 0x10, top, w + 0x32, groove};
        one.thumb = {left, whole(at), w + 0x32, length};
    };

    // (This one is as strong as ever, however faint the page is.)
    const auto drawX = [&] {
        if (farthest)
            canvas.clipShape(0, 0, 0, 0, 0);
        else
            canvas.setDepth(1);
        const int groove = (one.width - one.barX.after) - one.barX.before;
        const float all = extent(true, one.width, one.barX.reach);
        const float scrolled = one.scrollX.now(services_);
        if (farthest && !(static_cast<float>(one.width) < all)) return;
        const int length = thumbLength(one.width, all, groove);
        const int left = one.barX.x + one.x + one.barX.before;
        const int top = one.barX.y + one.height + one.y;
        const float at = thumbAt(groove, length, scrolled, one.width, all, left);
        const int h = one.barX.width;
        if (one.drawBarX) {
            one.drawBarX(one, left, top, groove, h, at, length);
        } else {
            Parts& parts = *services_.parts;
            const float middle = given((top - 4) + h / 2);
            parts.frame(4, given(left), middle, given(groove), 8.0f, 1, {0xd0000000, 0xd0000000, 0x30000000, 0x30000000});
            parts.frame(4, given(left), middle, given(groove), 8.0f, 3, {0x9e000000, 0x9e000000, 0x58000000, 0x58000000});
            parts.frame(8, at, given(top + 2), static_cast<float>(length), given(h - 4), 1, 0xffffffff);
            parts.frame(8, at, given(top + 2), static_cast<float>(length), given(h - 4), 3, 0xff000000);
        }
        one.barTouch = {left, top - 0x10, groove, h + 0x32};
        // (`at` has `left` in it already: the thumb is taken hold of too far to the right. CARTAGRA.exe has put that right.)
        one.thumb = {whole(farthest ? at : static_cast<float>(left) + at), top, length, h};
    };
    if (one.barY.reach != 0.0f && one.barY.width != 0 && (farthest || !one.items.empty())) drawY();
    if (one.barX.reach != 0.0f && one.barX.width != 0 && (farthest || !one.items.empty())) drawX();
}

// A page of the options: the first half of Kanon.exe 0x140239380.
void ItemSelect::drawOptions(Page& one, int x) {
    OptionsPage& options = *one.options;
    const int left = x - options.layout.viewLeft;
    const int screen = services_.width;
    if (!turnsNow() ? left <= -screen || screen <= left : left < -screen || screen < left) return;

    options.extraWidth = x;  // +0x2f28 is where the page is drawn, which the mouse is compared with
    if (0 < screen + x && x < screen) drawBehindOptions(options, x);
    options.draw(left);  // Kanon.exe 0x140046800: the rows, their names and values, the scroll bar
    if (optionHintsDrawn_) return;
    if (turnsNow() && (target == kUnset || page != one.index || !pages[static_cast<size_t>(target)]->options)) return;

    if (!one.hintsAdded) {
        if (!options.hints.has(OptionsPage::kDefaults) && !options.hints.has(OptionsPage::kDefaultsToo)) options.addHint(OptionsPage::kDefaults);
        if (options.helpPage[static_cast<size_t>(services_.language)] != 0 && !options.hints.has(OptionsPage::kHelp))
            options.addHint(OptionsPage::kHelp);
        one.hintsAdded = true;
    }
    options.hints.draw(0xff);
    optionHintsDrawn_ = true;
}

void ItemSelect::drawBehindOptions(OptionsPage& options, int x) {
    if (!optionsLook) return;
    const OptionsLook& look = *optionsLook;
    const OptionsLayout& view = options.layout;
    if (look.picture && look.picture->stateNow() != -1) {
        look.picture->setPlace(x - view.viewLeft, 0);
        look.picture->drawRect();
        return;
    }
    const int left = (x - look.wider / 2) - view.marginX, top = view.viewTop - view.marginY;
    const int w = view.viewWidth + view.marginX * 2 + look.wider, h = view.viewHeight + view.marginY * 2;
    Parts& parts = *services_.parts;
    if (look.frame && look.frameCells[0].w != 0) {
        std::array<Parts::Cell, 9> cells;
        for (size_t i = 0; i < cells.size(); ++i) cells[i] = {look.frameCells[i].x, look.frameCells[i].y, look.frameCells[i].w, look.frameCells[i].h};
        parts.windowFrame(*look.frame, cells, look.frameEdge, left, top, w, h, look.frameAlpha);
        return;
    }
    if (look.ring >> 24 != 0) parts.frame(look.radius, given(left), given(top), given(w), given(h), 4, look.ring);
    parts.frame(look.radius, given(left), given(top), given(w), given(h), 1, look.colours);
}

// An item as it is drawn when nobody else does it: its pictures, the one under the cursor glowing, and its text.
// Kanon.exe 0x14023a340, CARTAGRA.exe 0x1402a1720, LUNARiA.exe 0x140235680, AIR.exe 0x14023d710.
void ItemSelect::drawOneItem(Item& item, Cursor& cursor) {
    const Page* on = item.page;
    const int own = (item.usable ? item.alpha : item.greyAlpha).now(services_);
    int strong = (own * (on ? on->drawnAlpha : 0xff)) / 0xff;
    if (on && rules_.pageHasStrength) strong = (item.page->strength.now(services_) * strong) / 0xff;
    item.alpha.put(strong);
    const bool grey = !item.usable && item.greyNormal;
    Image* normal = grey ? item.greyNormal : item.normal;
    Image* over = grey ? item.greyOver : item.over;
    Image* pressed = grey ? item.greyPressed : item.pressed;

    const bool shown = !on || on->index == (turnsNow() ? target : page);
    if (!shown || item.index != cursor.item) {
        if (normal) normal->draw(item.alpha.now(services_));
    } else {
        int light = glow(cursor);
        if (on && services_.input->device == Device::Mouse && hoverOnly != 0 && decided == kNothing) light = 0xff;
        if (cursor.waits == 0.0f) {
            if (services_.clock->counter() - cursor.since < 0.0) light = 0xff;
        } else {
            light = whole(static_cast<float>(whole(cursor.waits) & 4) * 0.25f * 127.0f + 128.0f);
        }
        if ((on || item.list) && !inFront()) light = 0;

        if (pressed) {
            // It comes over the others, unless `over` is the same picture.
            const bool other = over && (over->picture != pressed->picture || over->sourceX != pressed->sourceX || over->sourceY != pressed->sourceY);
            Image* below = other ? over : normal;
            if (below) below->draw(item.alpha.now(services_));
            pressed->draw((item.alpha.now(services_) * light) / 0xff);
        } else if (Image* image = over ? over : normal) {
            const bool coloured = item.glowColour >> 24 != 0;
            if (coloured) {
                const uint32_t with = dimmed(item.glowColour, item.glowInverted ? 0xff - light : light);
                image->params.color2 = with >> 24 != 0 ? with : 0;
            }
            image->draw(item.alpha.now(services_));
            if (coloured) image->params.color2 = 0;
        }
    }

    drawItemText(item);
}

// Kanon.exe 0x1400620c0; in the function above it is written out.
void ItemSelect::drawItemText(Item& item) {
    if (!item.usable && !textOf(item.caption2, -1).empty()) {
        drawCaption(item, item.caption2);
        return;
    }
    if (textOf(item.caption, -1).empty()) return;
    if (item.usable) {
        drawCaption(item, item.caption);
        return;
    }
    Caption faint = item.caption;
    const uint32_t alpha = ((faint.colour >> 24) * static_cast<uint32_t>(item.greyAlpha.now(services_))) / 0xff;
    faint.colour = alpha << 24 | (faint.colour & 0xffffff);
    drawCaption(item, faint);
}

// A text in its item. What the engine's layout is needed for (tags, more than one line, spacing) goes through a Text; a
// plain string that is too long is made narrower instead. Kanon.exe 0x14023a8f0, CARTAGRA.exe 0x1402a1ca0, LUNARiA.exe
// 0x140235c30, AIR.exe 0x14023dcc0.
void ItemSelect::drawCaption(Item& item, const Caption& caption) {
    Text box(services_);
    const PlacedCaption placed = placeCaption(item, caption, box);
    if (placed.laidOut) {
        box.x = placed.x;
        box.y = placed.y;
        box.draw(placed.alpha);
        return;
    }
    FontStore& fonts = *services_.fonts;
    const float x = given(placed.x), y = given(placed.y);
    StringLook look = StringLook::plain(placed.width, placed.height, placed.back);
    look.spaceWidth = placed.spaceWidth;
    look.language = placed.language;
    // With narrowTextLosesWidest the exe takes the text's x for the language, its y for x and the size for y, and scales by size /
    // spaceWidth: nothing is seen, for the captions in this style have the space width 0. (The BGM list's chosen title has one, but
    // the rows there are as wide as the widest title, so it is never made narrower.)
    const bool lost = caption.style == 4 && rules_.narrowTextLosesWidest && !caption.drawFont;
    if (caption.style >= 2 && caption.style <= 4 && !lost) fonts.drawOutline(*placed.font, x, y, look, *placed.text, caption.style);
    look.colors.fill(placed.colour);
    fonts.draw(*placed.font, x, y, look, *placed.text);
}

const TextFont* ItemSelect::ownFont(const Caption& caption, int language) const {
    if (!caption.drawFont) return nullptr;
    if (!rules_.drawFontByLanguage) return static_cast<const TextFont*>(caption.drawFont);
    const auto* const all = static_cast<const TextFont* const*>(caption.drawFont);
    return language >= 0 && language < int(kMostLanguages) && all[language] ? all[language] : all[0];
}

ItemSelect::PlacedCaption ItemSelect::placeCaption(Item& item, const Caption& caption, Text& box) const {
    FontStore& fonts = *services_.fonts;
    const int gameLanguage = static_cast<int>(services_.language);
    const int from = languageWithText(caption.text, gameLanguage);
    const std::u16string& text = caption.text[static_cast<size_t>(from)];
    const std::string bytes = bytesOf(caption, from);
    // Whose sizes and spacing it has, and whose text and font it is when it is drawn as a plain string.
    int as = rules_.captionByItsText ? from : gameLanguage;
    int plainText = from, plainFont = from;
    if (rules_.captionPicksLanguage) {
        if (caption.drawnAs[static_cast<size_t>(as)] >= 0) as = caption.drawnAs[static_cast<size_t>(as)];
        if (as == rules_.chineseWithKana && hasKana(bytes)) as = 0;
        // (So a Chinese text with kana is laid out as it is, but as a plain string it is the Japanese one, if there is one.)
        plainText = languageWithText(caption.text, as);
        plainFont = gameLanguage;
    }
    const auto language = static_cast<size_t>(as);
    int pageAlpha = item.page ? item.page->drawnAlpha : 0xff;
    if (rules_.captionFaintTwice) pageAlpha = pageAlpha * pageAlpha / 0xff;

    int width = (whole(item.width) - caption.right) - caption.left;
    int y = orZero(caption.shiftY) + caption.top + whole(item.y);
    int x = whole(item.x) + orZero(caption.shiftX) + caption.left;
    const float room = static_cast<float>(width);
    const bool tags = needsLayout(bytes);
    const int size = caption.size[language];
    const auto font = [&](int inLanguage) -> const TextFont& {
        const TextFont* found = fonts.find(whole(given(size)), inLanguage);
        if (!found) fail("the game has no font for a menu's text");
        return *found;
    };
    int measured = fonts.width(font(as), given(size), text, 0, caption.spaceWidth[language]);

    width -= orZero(caption.shiftX);
    box.create(width, 2, 200, 0);
    box.baseSize = size;
    if (size > 14) ++y;
    box.lineSpacing = caption.lineSpacing[language];
    box.baseSpacing = caption.spacing[language];
    box.spaceWidth = caption.spaceWidth[language];
    colour(box, caption);
    box.baseColour |= 0xff000000;
    box.language = rules_.captionPicksLanguage ? as : from;
    box.rubyOverhang = caption.fontArgument;
    if (caption.alignX == 0) box.centred = true;
    box.values = caption.font;
    if (caption.font)
        box.setText(text, -1);
    else
        box.setRawText(text, -1);
    colour(box, caption);

    const float full = static_cast<float>(size);
    float fitted = full;
    if (width < measured) {
        fitted = (static_cast<float>(width) * full) / static_cast<float>(measured);
        measured = width;
    }
    const bool laidOut = tags || caption.spacing[language] != 0 || fitted == full || caption.font;
    if (laidOut && !caption.drawFont) {
        const float height = static_cast<float>(box.textHeight() - 2);
        if (caption.alignX == 1) x = whole((room - static_cast<float>(box.widest)) + static_cast<float>(x));
        if (caption.alignY == 0) y = whole((item.height - height) * 0.5f + static_cast<float>(y));
        if (caption.alignY == 1) y = whole((item.height - height) + static_cast<float>(y));
        const auto own = static_cast<uint32_t>(item.alpha.now(services_)) * (caption.colour >> 24) / 0xff;
        PlacedCaption placed;
        placed.laidOut = true;
        placed.x = x, placed.y = y;
        placed.alpha = static_cast<int>(own * static_cast<uint32_t>(pageAlpha) / 0xff);
        return placed;
    }

    if (caption.alignX == 0) x = whole((room - static_cast<float>(measured)) * 0.5f + static_cast<float>(x));
    if (caption.alignX == 1) x = whole((room - static_cast<float>(measured)) + static_cast<float>(x));
    if (caption.alignY == 0) y = whole((item.height - full) * 0.5f + static_cast<float>(y));
    if (caption.alignY == 1) y = whole((item.height - full) + static_cast<float>(y));
    // (The item's own alpha doesn't count here.)
    PlacedCaption placed;
    placed.x = x, placed.y = y;
    placed.font = caption.drawFont ? ownFont(caption, as) : &font(plainFont);
    if (!placed.font) fail("a menu's text has no font of its own");
    placed.text = caption.drawFont ? &text : &caption.text[static_cast<size_t>(plainText)];
    placed.width = fitted;
    placed.height = caption.drawFont ? full : given(size);
    placed.spaceWidth = caption.spaceWidth[language];
    if (rules_.captionPicksLanguage && !caption.drawFont) placed.language = gameLanguage;  // (-1 isn't quite the same: outline 3)
    placed.colour = dimmed(caption.colour, pageAlpha);
    placed.back = dimmed(caption.backColour, pageAlpha);
    return placed;
}

// Where drawCaption() puts the text, from the item's corner: the same arithmetic, but with the size and spacing of the
// language the text is from. Kanon.exe 0x14023b7e0, CARTAGRA.exe 0x1402a2bd0, LUNARiA.exe 0x140236b50, AIR.exe 0x14023ebf0.
ItemSelect::Box ItemSelect::captionBox(const Item& item) const {
    const Caption& caption = item.caption;
    FontStore& fonts = *services_.fonts;
    const int from = languageWithText(caption.text, static_cast<int>(services_.language));
    const auto language = static_cast<size_t>(from);
    const std::u16string& text = caption.text[language];
    const int shiftX = orZero(caption.shiftX);
    const int size = caption.size[language];

    Box box{shiftX + caption.left, orZero(caption.shiftY) + caption.top, (whole(item.width) - caption.right) - caption.left,
            (whole(item.height) - caption.bottom) - caption.top};
    const bool tags = needsLayout(bytesOf(caption, from));
    // (The font is the game's language's, though the size is the text's.)
    const TextFont* font = caption.drawFont ? ownFont(caption, from) : fonts.find(size);
    if (!font) fail("the game has no font for a menu's text");
    int width = fonts.width(*font, static_cast<float>(size), text, from);

    Text laid(services_);
    laid.create(box.w - shiftX, 2, 200, 0);
    laid.baseSize = size;
    laid.language = from;
    if (size > 14) ++box.y;
    laid.lineSpacing = caption.lineSpacing[language];
    laid.baseSpacing = caption.spacing[language];
    laid.spaceWidth = caption.spaceWidth[language];
    colour(laid, caption);
    laid.baseColour |= 0xff000000;
    laid.values = caption.font;
    if (caption.font)
        laid.setText(text, -1);
    else
        laid.setRawText(text, -1);

    const float full = static_cast<float>(size);
    float fitted = full;
    if (box.w - shiftX < width) fitted = (static_cast<float>(box.w - shiftX) * full) / static_cast<float>(width);
    int height = size;
    if (tags || caption.spacing[language] != 0 || fitted == full || caption.font) {
        width = laid.widest;
        height = laid.textHeight() - 2;
    }
    if (caption.alignX == 0) box.x = whole((item.width - static_cast<float>(width)) * 0.5f + static_cast<float>(box.x));
    if (caption.alignX == 1) box.x = whole((item.width - static_cast<float>(width)) + static_cast<float>(box.x));
    if (caption.alignY == 0) box.y = whole((item.height - static_cast<float>(height)) * 0.5f + static_cast<float>(box.y));
    if (caption.alignY == 1) box.y = whole((item.height - static_cast<float>(height)) + static_cast<float>(box.y));
    box.w = width;
    box.h = height;
    return box;
}

// Kanon.exe 0x14023bef0, CARTAGRA.exe 0x1402a3290, LUNARiA.exe 0x1402371f0, AIR.exe 0x14023f290.
int ItemSelect::glow(Cursor& cursor, float period) {
    if (cursor.hidden) return 0;
    const double now = services_.clock->counter();
    if (cursor.page && std::isnan(period)) period = cursor.page->glowPeriod;
    if (std::isnan(period)) period = static_cast<float>(rules_.glowPeriod);
    // One that begins now is a period further on already: at its darkest.
    const double start = now - static_cast<double>(whole(period));
    if (cursor.page) {
        const ItemSelect& list = cursor.page->list;
        if ((list.pressedMark != kUnset ? list.pressedMark : list.page) != cursor.page->index) {
            cursor.since = start;
            return 0;
        }
    }
    if (cursor.fresh) cursor.since = start;
    int light = 0xff;
    if (period != 0.0f) light = whole(std::cos(static_cast<float>(((now - cursor.since) * kPi) / static_cast<double>(period))) * 127.0f + 128.0f);
    // After a decision it flickers.
    if (cursor.waits != 0.0f) return whole(static_cast<float>(whole(cursor.waits) & 4) * 0.25f * 127.0f + 128.0f);
    return now - cursor.since < 0.0 ? 0xff : light;
}

// ---- What stands beside the pages -----------------------------------------------------------------------------------

// The beginning of Kanon.exe 0x14023c080 and 0x14023c230: these have no page that works out where they are.
void ItemSelect::placeButton(Item& item) {
    item.x = item.placeX.now(services_);
    item.y = item.placeY.now(services_);
    for (Image* image : {item.normal, item.over, item.pressed})
        if (image) image->setPlace(item.x, item.y);
    const auto cutOff = [](float value) { return static_cast<float>(whole(value)); };
    if (item.touchW == 0.0f || item.touchH == 0.0f) {
        item.touchFrom = {cutOff(item.x), cutOff(item.y)};
        item.touchSize = {cutOff(item.width), cutOff(item.height)};
    } else {
        item.touchFrom = {cutOff(cutOff(item.touchX) + item.x), cutOff(cutOff(item.touchY) + item.y)};
        item.touchSize = {item.touchW, item.touchH};
    }
}

// Kanon.exe 0x14023c080, CARTAGRA.exe 0x1402a3440, LUNARiA.exe 0x140237380, AIR.exe 0x14023f440.
void ItemSelect::drawTurnButton(Item& item) {
    if (item.index != 0 && item.index != 1) return;
    if (!wraps && (item.index == 0 ? page == 0 : pageCount_ - 1 <= page)) return;
    placeButton(item);
    if (item.draw) {
        item.draw(item, buttonCursor);
        return;
    }
    const int light = glow(buttonCursor, 30.0f);
    if (!item.normal) return;
    if (item.over) {
        item.over->draw(light);
        item.normal->draw(0xff);
    } else {
        item.normal->draw(light);
    }
}

// Kanon.exe 0x14023c230, CARTAGRA.exe 0x1402a3600, LUNARiA.exe 0x140237520, AIR.exe 0x14023f600.
void ItemSelect::drawPageButton(Item& item) {
    placeButton(item);
    if (item.draw) {
        item.draw(item, buttonCursor);
        return;
    }
    const int current = target != kUnset ? target : pressedPageButton >= 0 ? pressedPageButton : page;
    if (current == item.index && item.over)
        item.over->draw(0xff);
    else if (item.normal)
        item.normal->draw((current == item.index || item.over ? item.alpha : item.greyAlpha).now(services_));
}

// Kanon.exe 0x14023cda0, CARTAGRA.exe 0x1402a4210, LUNARiA.exe 0x140238090, AIR.exe 0x140240190.
void ItemSelect::setTurnButtons(const std::vector<ItemSource>& buttons) {
    link();
    if (buttons.size() < 2) return;
    for (size_t i = 0; i < 2; ++i) {
        turnButtons[i].index = static_cast<int>(i);
        fillItem(turnButtons[i], *pictures, buttons[i], 0, 0);
    }
}

// Kanon.exe 0x14023cff0, CARTAGRA.exe 0x1402a4400, LUNARiA.exe 0x1402386b0, AIR.exe 0x140240b80.
ItemSelect::Item& ItemSelect::addPageButton(int language, const ItemSource& source) {
    link();
    std::deque<Item>& own = pageButtons[static_cast<size_t>(language)];
    Item& item = own.emplace_back();
    item.index = static_cast<int>(own.size()) - 1;
    fillItem(item, *pictures, source, 0, 0);
    return item;
}

// ---- The marks: a row of numbers, one for each page, with a light one that slides with the pages ---------------------

// Kanon.exe 0x14023d130, CARTAGRA.exe 0x1402a4670, LUNARiA.exe 0x1402387f0, AIR.exe 0x140240e00.
void ItemSelect::setMarks(GuideButtons* left, GuideButtons* right, int y, int height, DrawMarks draw, int gap, int widest) {
    link();
    if (!rules_.marksAsAsked) gap = 0xc, widest = 0x9c;
    marks.left = left;
    marks.right = right;
    marks.gap = gap;
    const int from = (left ? left->extent() : 0) + gap, to = (right ? right->extent() : 0) - gap;
    if (marks.from != from || marks.to != to || marks.widest != widest || marks.height != height) marks.changed = 1;
    marks.height = height;
    marks.y = y;
    marks.from = from;
    marks.to = to;
    marks.pressed = -1;
    marks.leftOne = false;
    marks.widest = widest;
    marks.draw = std::move(draw);
}

// Kanon.exe 0x14023d240, CARTAGRA.exe 0x1402a47d0, LUNARiA.exe 0x140238910, AIR.exe 0x140240f60.
void ItemSelect::drawMarks() {
    const int fromBefore = marks.from, toBefore = marks.to;
    const int screen = services_.width;
    int to = toBefore;
    if (marks.left && !marks.left->empty()) {
        marks.from = marks.gap + marks.left->extent();
        marks.to = to = screen - marks.from;
    }
    if (marks.right && !marks.right->empty()) marks.to = to = marks.right->extent() - marks.gap;
    int from = marks.from;
    const int width = pageWidth != 0 ? pageWidth : screen;
    const int count = pageCount_;
    if (count == 0) return;
    if (static_cast<float>(marks.widest) < static_cast<float>(to - from) / static_cast<float>(count)) {
        // In the middle of the screen, or of the room there is if that lies too far to the right.
        const int all = marks.widest * count;
        const int middle = (width - all) / 2;
        if (to < middle + all) {
            from += ((to - all) - from) / 2;
            to = all + from;
        } else if (from <= middle) {
            from = middle;
            to = middle + all;
        }
    }
    const int all = to - from;
    const int one = (count - 1 + all) / count;
    const int now = target != kUnset ? target : page;
    float at = (static_cast<float>(now) * static_cast<float>(all)) / static_cast<float>(count) + static_cast<float>(from);
    if (!marks.held && marks.pressed > -1)
        at = (static_cast<float>(slideX.now(services_)) * static_cast<float>(all)) / static_cast<float>(width * count) + static_cast<float>(from);
    if (static_cast<float>(to) < static_cast<float>(one) + at) at = static_cast<float>((all - one) + from);
    marks.width = all;
    marks.at = whole(at);

    // What a finger can hit. While a slide screen moves the row does, too: until two frames after it.
    if (slides()) marks.changed = 2;
    if (marks.changed != 0 || marks.shownCount != count || fromBefore != from || toBefore != to) {
        marks.touch.unlink();
        const int up = slideLevel > 1 ? (slideLevel - 1) * services_.height : 0;
        for (int i = 0; i < count; ++i) {
            const TouchAreas::Box box{static_cast<float>((i * all) / count + from), static_cast<float>(marks.y - up), static_cast<float>(one),
                                      static_cast<float>(marks.height)};
            if (services_.tasks && !marks.touch.linked() && !marks.touch.noAutoLink && services_.tasks->current()) services_.tasks->link(marks.touch);
            marks.touch.add(static_cast<int16_t>(i), box);
        }
        marks.changed = static_cast<int8_t>(std::max(marks.changed - 1, 0));
        marks.shownCount = count;
    }

    const int current = whole((at - static_cast<float>(from)) / (static_cast<float>(all) / static_cast<float>(count)) + 0.5f);
    if (marks.draw) {
        marks.draw(current, count, from, marks.y, all, marks.height, at, whole(static_cast<float>(one) + 0.5f));
        return;
    }
    Parts& parts = *services_.parts;
    const auto shade = [&](size_t i) { return static_cast<uint32_t>(marks.shown[i]); };
    const int radius = width == 1280 ? 0xc : 0x10;
    parts.frame(radius, given(from), given(marks.y), given(all), given(marks.height), 1, shade(0), shade(1));
    services_.canvas->clipRect(from - part(screen, 0xc), marks.y, part(screen, 0x18) + all, marks.height);
    const int edge = part(screen, 2), edges = part(screen, 4);
    parts.frame(radius, static_cast<float>(edge) + at, given(edge + marks.y), given(one - edges), given(marks.height - edges), 1, shade(4), shade(5));
    services_.canvas->clipShape(0, 0, 0, 0, 0);
    const int size = part(width, 0x14);
    const int lower = screen == 1920 ? 1 : 0;
    for (int i = 0; i < count; ++i)
        parts.number(size, from + (i * all) / count, marks.y + lower + (marks.height - size) / 2, one, static_cast<unsigned>(i + 1),
                     shade(i == current ? 3 : 2));
}

// How much of the item under a page's cursor is on the screen: 1 = all of it; 0 with the mouse, or if there is none.
float ItemSelect::seenPart(const Page& one) const {
    const int at = one.cursor.item;
    if (services_.input->device == Device::Mouse || at < 0 || static_cast<size_t>(at) >= one.items.size()) return 0.0f;
    const Item& item = one.items[static_cast<size_t>(at)];
    const auto width = static_cast<float>(pageWidth != 0 ? pageWidth : services_.width);
    float seen = 1.0f;
    if (item.width != 0.0f) {
        if (item.x < 0.0f) seen = (item.x + item.width) / item.width;
        if (width <= item.x + item.width) seen = (width - item.x) / item.width;
    }
    return seen;
}

// The page changes without anything sliding in.
void ItemSelect::arrive(Page& from, int to) {
    target = to;
    carryCursor(from, *pages[static_cast<size_t>(to)], false, 0);
    if (onTurn) onTurn(from, *pages[static_cast<size_t>(target)]);
    if (onTurned) onTurned(from, *pages[static_cast<size_t>(target)]);
}

// Kanon.exe 0x14023db10, CARTAGRA.exe 0x1402a4fe0, LUNARiA.exe 0x140239120, AIR.exe 0x140241770.
bool ItemSelect::pressMarks(bool letGo) {
    if (pageCount_ < 2 || (allFlags() & kNoTurning) != 0) return false;
    if (target != kUnset && slideNeighbour.moving(services_)) return false;
    Page& from = currentPage();
    const int width = pageWidth != 0 ? pageWidth : services_.width;
    const double counter = services_.clock->counter();
    Input& input = *services_.input;
    Pointers& pointers = input.pointers;
    Pointer& finger = pointers[0];
    Point task;
    if (const FiberTask* now = services_.tasks ? services_.tasks->current() : nullptr)
        task = {now->x() + (now->drawnX ? now->drawnX->value() : 0.0f), now->y() + (now->drawnY ? now->drawnY->value() : 0.0f)};
    // The mark where the press began. Kanon.exe 0x1401b1680.
    const auto pressedOn = [&] { return finger.start == Point{-1.0f, -1.0f} ? -1 : marks.touch.at(finger.start, task); };

    if (!letGo && pointers.down()) {
        constexpr uint64_t kSkips = bits(Key::PadR1, Key::PageDown, Key::C), kRewinds = bits(Key::PadL1, Key::PageUp, Key::Z);
        if (!input.keys.isHeld(kSkips) && !input.keys.isHeld(kRewinds) && marks.touch.under(pointers, task) > -1 && pressedOn() > -1) {
            marks.pressed = marks.touch.under(pointers, task);
            if (pointers.pressed()) {
                marks.leftOne = true;
                marks.over = marks.pressed;
            }
            finger.usedTap = true;
            finger.usedFlick = true;
        }
    } else {
        if (marks.pressed > -1) {
            // The pages slide on to the one that is nearest.
            const int home = width * page;
            if (!turnsNow() || slideX.to != home) {
                const int off = home - slideX.now(services_);
                const int frames = marks.held ? 0 : std::min((std::abs(off) * 0xc) / width, 0xc);
                slideX.glide(home, frames, 0);
            }
            from.cursor.since = counter + static_cast<double>(glowLead);
            from.cursor.moved = counter;
            arrive(from, page);
            Page& here = *pages[static_cast<size_t>(target)];
            if (here.onMove) here.onMove(here, here.cursor.item, here.cursor.item, -1);
            target = kUnset;
            if (!rules_.marksSoundAtOnce && pressedMark != kUnset && pressedMark != page) from.sound(7);
        }
        marks.pressed = -1;
        pressedMark = kUnset;
    }

    // (Where the sound comes at once, the marks go on as if one were pressed until the first one has made its sound.)
    const bool goesOn = marks.pressed > -1 || (rules_.marksSoundAtOnce && marks.sounded == 0);
    if (goesOn && pressedMark == kUnset) pressedMark = page;
    const int over = goesOn && pointers.down() ? pressedOn() : -1;
    if (over < 0) {
        // The digits: 1 is the first page, 0 the tenth.
        constexpr uint64_t kDigits = bits(Key::Digit0, Key::Digit1, Key::Digit2, Key::Digit3, Key::Digit4, Key::Digit5, Key::Digit6, Key::Digit7,
                                          Key::Digit8, Key::Digit9);
        if ((allFlags() & 0x180) != 0 || (input.keys.pressed & ~input.keys.used & kDigits) == 0) return false;
        int to = input.keys.digitPressed() - 1;
        if (to == -1) to = 9;
        if (to < 0 || pageCount_ <= to) return false;
        turnTo(to, true, true, false);
        while (turning()) Fiber::yield();
        return false;
    }

    // The pages follow the finger, from the mark it was put on.
    marks.over = over;
    float place = (pointers.dragX() * static_cast<float>(width)) / static_cast<float>(marks.width / pageCount_) + static_cast<float>(width * marks.over);
    if (!(place >= 0.0f)) place = 0.0f;
    place = std::min(place, static_cast<float>((pageCount_ - 1) * width));
    const int to = std::min(whole(place / static_cast<float>(width) + 0.5f), pageCount_ - 1);
    if (marks.leftOne) {
        if (static_cast<float>(slideX.now(services_)) != place) slideX.glide(whole(place), marks.held ? 0 : 0xc, 2);
        marks.leftOne = false;
        marks.sounded = 0;
    } else if (!turnsNow()) {
        slideX.put(whole(place));
    }
    if (page != to) {
        arrive(from, to);
        page = to;
        target = kUnset;
    }

    // The page whose cursor glows is the one that shows more of its item.
    Page& next = *pages[static_cast<size_t>(to)];
    const float seen = seenPart(*pages[static_cast<size_t>(pressedMark)]);
    float seenThere = 0.0f;
    if (!next.items.empty() && input.device != Device::Mouse && next.cursor.item > -1) {
        carryCursor(*pages[static_cast<size_t>(pressedMark)], next, false, 0);
        seenThere = seenPart(next);
    }
    bool changes = seen < seenThere && pressedMark != to;
    if (seen == 0.0f && seenThere == 0.0f && pressedMark != to) {
        carryCursor(*pages[static_cast<size_t>(pressedMark)], next, false, 0);
        changes = true;
    }
    const bool otherMark = pressedMark != to;
    if (changes) {
        pressedMark = to;
        if (next.onMove) next.onMove(next, next.cursor.item, next.cursor.item, -1);
        // (Not if the sound was made when the finger came here, unless neither page had an item to show.)
        if (!rules_.marksSoundAtOnce || marks.sounded != 2 || (seen == 0.0f && seenThere == 0.0f)) from.sound(6);
        marks.sounded = 1;
    } else if (rules_.marksSoundAtOnce && otherMark && marks.sounded == 0) {
        marks.sounded = 2;
        from.sound(6);
    }
    buttonCursor.since = counter;
    return true;
}

// ---- Where it stands ------------------------------------------------------------------------------------------------

// Kanon.exe 0x14023c3d0, CARTAGRA.exe 0x1402a37a0, LUNARiA.exe 0x1402376b0, AIR.exe 0x14023f7a0.
bool ItemSelect::showPage(int number) {
    if (number < 0 || pageCount_ <= number) return false;
    page = number;
    if (pagesBelow == 0) slideX.put((pageWidth != 0 ? pageWidth : services_.width) * number);
    if (pagesBelow == 1) slideY.put(number * services_.height);
    last.page = -1;
    return true;
}

// Kanon.exe 0x14023c490, CARTAGRA.exe 0x1402a3880, LUNARiA.exe 0x140237770, AIR.exe 0x14023f860.
ItemSelect::Where ItemSelect::where(int number) {
    Where place;
    if (pages.empty()) return place;
    if (number < 0 || pageCount_ <= number) number = page;
    Page& one = *pages[static_cast<size_t>(number)];
    place.page = number;
    if (one.options) {
        place.item = one.options->lastSelected;
        if (rules_.whereTakesSelected && place.item < 0) place.item = one.options->selected;
        place.scrollY = whole(scrolled(*one.options, services_));
        place.options = static_cast<int>(one.options->rows().size());
        return place;
    }
    // (The item is the one of the page that is shown, whichever was asked for.)
    const Page& shown = currentPage();
    place.item = shown.cursor.item >= 0 && shown.cursor.item < shown.count ? shown.cursor.item : -1;
    place.scrollX = whole(one.scrollX.now(services_));
    place.scrollY = whole(one.scrollY.now(services_));
    return place;
}

// The cursor and the scrolling of a page of items: what goTo() and restoreWhere() share.
void ItemSelect::restore(Page& one, const Where& place) {
    if (place.item < 0 || one.count <= place.item) return;
    one.cursor.item = place.item;
    last.item = -1;
    one.scrollY.put(static_cast<float>(std::max(place.scrollY, 0)));
    one.scrollX.put(static_cast<float>(std::max(place.scrollX, 0)));
}

// Kanon.exe 0x14023c590, CARTAGRA.exe 0x1402a39a0, LUNARiA.exe 0x1402378a0, AIR.exe 0x14023f980.
bool ItemSelect::goTo(const Where& place) {
    if (!showPage(place.page)) return false;
    Page& one = currentPage();
    if (one.options) {
        OptionsPage& options = *one.options;
        const bool same = static_cast<size_t>(place.options) == options.rows().size();
        options.selected = options.changedRow = options.lastSelected = same ? place.item : 0;
        options.scroll.put(same ? static_cast<float>(std::max(place.scrollY, 0)) : 0.0f);
    } else {
        restore(one, place);
    }
    one.place(false);
    return true;
}

// Kanon.exe 0x14023c810, CARTAGRA.exe 0x1402a3c60, LUNARiA.exe 0x140237b10, AIR.exe 0x14023fc00.
void ItemSelect::saveWhere(std::vector<Where>& places) {
    if (places.size() < pages.size()) places.resize(pages.size());
    for (const auto& one : pages) {
        if (static_cast<size_t>(one->index) >= places.size()) continue;
        Where& place = places[static_cast<size_t>(one->index)];
        place.page = one->index;
        if (one->options) {
            place.item = one->options->selected;
            place.scrollY = whole(scrolled(*one->options, services_));
            place.options = static_cast<int>(one->options->rows().size());
        } else if (!one->items.empty()) {
            place.item = one->cursor.item;
            place.scrollY = whole(one->scrollY.now(services_));
            place.scrollX = whole(one->scrollX.now(services_));
        }
    }
}

// Kanon.exe 0x14023cb30, CARTAGRA.exe 0x1402a3f70, LUNARiA.exe 0x140237e30, AIR.exe 0x14023ff20.
bool ItemSelect::restoreWhere(std::vector<Where>& places) {
    const std::vector<Where> from = std::exchange(places, {});
    if (from.size() != pages.size()) return false;
    const bool nowhere = services_.input->device == Device::Mouse && hoverOnly == 1;
    for (const auto& one : pages) {
        if (static_cast<size_t>(one->index) >= from.size()) continue;
        const Where& place = from[static_cast<size_t>(one->index)];
        if (one->options) {
            OptionsPage& options = *one->options;
            const bool same = static_cast<size_t>(place.options) == options.rows().size();
            options.selected = options.lastSelected = !same ? 0 : nowhere ? -1 : place.item;
            options.scroll.put(same ? static_cast<float>(std::max(place.scrollY, 0)) : 0.0f);
        } else if (nowhere) {
            one->cursor.item = -1;
            last.item = -1;
        } else {
            restore(*one, place);
        }
    }
    return true;
}

// ---- The rest -------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14023ea50, CARTAGRA.exe 0x1402a5b40, LUNARiA.exe 0x14023a0f0, AIR.exe 0x1402426f0.
OptionsPage& ItemSelect::addOptionsPage(const std::array<std::u16string, kMostLanguages>& names) {
    if (!makeOptionsPage) fail("a list has no way to make a page of options");
    Page& one = addPage();
    OptionsPage& options = *optionsPages.emplace_back(makeOptionsPage());
    options.name = names;
    one.x = options.layout.viewLeft;
    one.y = options.layout.viewTop;
    one.width = options.layout.viewWidth;
    one.height = options.layout.viewHeight;
    one.options = &options;
    if (!task && services_.tasks) task = services_.tasks->current();
    return options;
}

// Kanon.exe 0x14023ebe0, CARTAGRA.exe 0x1402a5cd0, LUNARiA.exe 0x14023a290, AIR.exe 0x1402428c0.
bool ItemSelect::Page::putMouseOnCursor(bool always) {
    Services& all = services();
    Input& input = *all.input;
    const bool jumps = all.options && all.options->snapPointer != 0;
    const bool withMouse = input.pointers.isMouse, toPlaceNow = list.rules_.mouseToPlaceNow;
    if (!always && !(jumps && (toPlaceNow || list.rules_.mouseAlsoBehind || list.inFront()))) {
        list.mouseMoved = true;
        return false;
    }
    if (jumps && withMouse) input.setCursor(0);
    bool moved = false;
    if (!options) {
        const Item* item = at(cursor.item < 0 ? ~cursor.item : cursor.item);
        if (!item) return false;
        if (withMouse) {
            const float dx = std::isnan(mouseX) ? item->width * 0.5f : mouseX, dy = std::isnan(mouseY) ? item->height * 0.5f : mouseY;
            float x = item->seenX + dx, y = item->seenY + dy;
            if (toPlaceNow) {
                // At 0 it takes the item for one that hasn't been placed, and goes by the part that reacts.
                const auto place = [](float now, float offset, float touched, float size) {
                    const auto cut = [](float value) { return static_cast<float>(whole(value)); };
                    return cut(now) == 0.0f ? cut(touched) + size * 0.5f : offset + cut(now);
                };
                x = place(item->x, dx, item->touchX, item->width);
                y = place(item->y, dy, item->touchY, item->height);
            }
            input.moveCursor({static_cast<float>(whole(x) % all.width), static_cast<float>(whole(y) % all.height)});
            moved = true;
        }
    } else if (options->selected >= 0 && static_cast<size_t>(options->selected) < options->rows().size()) {
        // On the choice or the place of the slider that the row stands at.
        const OptionsPage::Row& row = options->row(options->selected);
        const int value = row.reversed ? (row.span - *row.value) - row.lowest : *row.value - row.lowest;
        const TouchAreas::Box box = row.areas[static_cast<size_t>(all.language)].boxOf(std::max(value / row.step, 0));
        if (box.width != 0.0f && withMouse) {
            input.moveCursor({box.width * 0.5f + box.x, box.height * 0.5f + box.y});
            moved = true;
        }
    }
    list.mouseMoved = true;
    return moved;
}

// Kanon.exe 0x14023ee50, CARTAGRA.exe 0x1402a5f50, LUNARiA.exe 0x14023a530, AIR.exe 0x140242b40.
void ItemSelect::clearPages() {
    pages.clear();
    optionsPages.clear();
    for (auto& ofLanguage : pageButtons) ofLanguage.clear();
    for (Item& button : turnButtons) {
        button.index = -1;
        button.x = button.y = button.width = button.height = 0.0f;
    }
    pageCount_ = 0;
    page = 0;
    target = kUnset;
    if (fiber_.canRun() && fiber_.created()) fiber_.remake();
    decided = kNothing;
    running = false;
    entered = false;
    slideX.put(0);
    slideY.put(0);
}

}  // namespace nyan::luca
