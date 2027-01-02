// The help pages of the options (class task::cManualHelp): what its lists call back while they run and draw. These are
// the lambdas and the bound method that MAIN (Kanon.exe 0x1400271d0) and 0x14002a820 hand to their ItemSelects.
//
// The rest of Kanon.exe 0x14002c4f0..0x140032fa0 needs no port here. It is the exe's printf for its own strings
// (0x14002c4f0 with the numbers 0x14002d3b0..0x14002e350, reached only from the developers' log lines 0x14002bbd0 and
// 0x14002bd40), members of that string class, the C++ library's streams and locale, and vector and std::function helpers.
// Elsewhere: 0x140032340, the next picture of a group of archives, is in GameFiles::filesOfGroup(); 0x140032700 is a touch
// list's constructor; 0x140032900 and 0x140032b60 are the message log's destructor and constructor (message_log.cpp).

#include "nyan/luca/tasks/manual_help.hpp"

#include <limits>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/style.hpp"

namespace nyan::luca {

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

// The exe's whole numbers for a frame's place: "not set" (0xcccccccc) becomes NaN.
float orNaN(int value) { return value != kUnset ? static_cast<float>(value) : kNaN; }

}  // namespace

ManualHelpDrawRules manualHelpDrawRulesFor(LucaGame game) {
    ManualHelpDrawRules rules;
    switch (game) {
        case LucaGame::Harmonia:  // 0x1402e7580
            rules.wrapHidesMouse = false;  // 0x14002c740
            rules.marksDown = 0;
            rules.marksTrack = 0xff3c1e0f;
            rules.marksThumb = 0xffdcdcdc;
            rules.marksNumberShown = 0xff1e1e1e;
            rules.marksNumber = 0xffdcdcdc;
            rules.marksThumbTwice = true;
            break;
        case LucaGame::SnowGlobe:
            rules.marksDown = 0;
            rules.marksTrack = 0x3cc85000;
            rules.marksThumb = 0xffff7800;
            rules.marksNumberShown = 0xffffffff;
            rules.marksNumber = 0xffff8c3c;
            rules.marksRing = true;
            break;
        case LucaGame::KousaiToshi:  // 0x140351540, 0x14005c120
        case LucaGame::Cartagra:
            rules.bandBehindHints = true;
            rules.marksDown = 0;
            rules.marksTrack = 0xff1e1e1e;
            rules.marksThumb = 0xffdcdcdc;
            rules.marksNumberShown = 0xff1e1e1e;
            rules.marksNumber = 0xffdcdcdc;
            break;
        // LOOPERS.exe: its nextItem is a function without a frame and at most 48 bytes long, so it calls nothing, like
        // LUNARiA.exe's of 36; what it calls after a list is empty. guess: the marks, as LUNARiA.exe's; not checked in
        // LOOPERS.exe.
        case LucaGame::Loopers:
        case LucaGame::Lunaria:
            rules.wrapHidesMouse = false;
            rules.marksDown = 0;
            rules.marksTrack = 0xffffffff;
            rules.marksThumb = 0xffd7c323;
            rules.marksNumberShown = 0xffffffff;
            rules.marksNumber = 0xffd7c323;
            rules.marksThumbTwice = true;
            // guess: the pink of its other pages instead of LUNARiA.exe's blue
            if (game == LucaGame::Loopers) rules.marksThumb = rules.marksNumber = 0xff9600e6;
            break;
        case LucaGame::SummerPocketsRB:
            // Data: 0x14035aef0 has the 836 bytes of LUNARiA.exe's 0x1402fd7b0 (Kanon.exe and CARTAGRA.exe 609, AIR.exe 586), and nextItem is
            // Kanon.exe's own (the same lambda, 107 bytes). guess: the colours, Kanon.exe's.
            rules.marksDown = 0;
            rules.marksThumbTwice = true;
            break;
        default:
            // Kanon.exe, AIR.exe.
            break;
    }
    return rules;
}

// An item of the lists at the side (set as Item::draw by 0x14002a820): only the one under the cursor draws its picture,
// as bright as the cursor's glow. Kanon.exe 0x14002cfd0, CARTAGRA.exe 0x1400383c0, LUNARiA.exe 0x14002eea0, AIR.exe
// 0x14002e2f0.
void ManualHelp::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    ItemSelect::Cursor copy = cursor;  // the exe asks about a copy: what glow() notes in it is lost
    if (item.index != copy.item) return;
    item.normal->draw(item.page->list.glow(copy, kNaN));
}

// Where the cursor goes from an item of a page (Page::nextItem): down from the last one to the first, up from the first
// one to the last, else one further; left and right stay. Kanon.exe 0x14002d330, CARTAGRA.exe 0x1400387a0, AIR.exe
// 0x14002e660; LUNARiA.exe 0x14002f200.
int ManualHelp::nextItem(ItemSelect::Page& page, int item, ItemSelect::Direction direction) {
    const int count = static_cast<int>(page.items.size());  // +0x38
    if (direction == ItemSelect::kDown) {
        if (drawRules_.wrapHidesMouse) engine_.input->hideCursor();  // 0x1402856c0
        if (++item >= count) return 0;
    } else if (direction == ItemSelect::kUp) {
        if (drawRules_.wrapHidesMouse) engine_.input->hideCursor();
        if (--item < 0) return count - 1;
    }
    return item;
}

// Before a page of the middle list draws (Page::beforeDraw): the page's picture, in the language of the texts, is taken
// if it isn't there, shown at once and drawn at the page's place. Kanon.exe 0x14002d170, CARTAGRA.exe 0x1400385d0,
// LUNARiA.exe 0x14002f040, AIR.exe 0x14002e4a0.
void ManualHelp::drawPagePicture(ItemSelect::Page& page) {
    const auto index = static_cast<size_t>(page.index);
    // +0xc930 (LUNARiA.exe +0xcb58): pointers, 0x38 bytes each. For an empty one the exe uses its stand-in picture
    // 0x14104a930, which the port has not: MAIN makes a picture for every page.
    Image* picture = pagePictures_[index].get();
    if (!picture) return;
    // +0xf8a0 (LUNARiA.exe +0xfaa8, AIR.exe +0xfe20): the pictures' numbers, a list for each language.
    picture->open(pagePictureIds_[static_cast<size_t>(engine_.language)][index]);
    picture->show();  // 0x140119a30, inlined
    picture->smooth = 0;
    picture->params.linear = false;
    picture->setPlace(page.x, page.y);
    picture->draw(255);
}

// After a list has drawn (ItemSelect::afterDraw). Kanon.exe, LUNARiA.exe and AIR.exe: nothing. CARTAGRA.exe 0x140038450.
void ManualHelp::afterList(ItemSelect&) {
    if (!drawRules_.bandBehindHints) return;
    const GuideStyle& guide = engine_.style->guide;
    engine_.canvas->fillRectAtTask(0.0f, static_cast<float>(height - guide.bottomMargin - guide.lineHeight),
                                   static_cast<float>(width), static_cast<float>(guide.lineHeight), drawRules_.band,
                                   kModeNormal);
}

// The row of marks between the hints (ItemSelect::DrawMarks, bound to the task by MAIN): a box behind all, a box for the
// page that is shown and the pages' numbers. Kanon.exe 0x140300990, CARTAGRA.exe 0x140362c20, LUNARiA.exe 0x1402fd7b0,
// AIR.exe 0x1402ff8d0.
void ManualHelp::drawMarks(int current, int count, int x, int y, int boxWidth, int boxHeight, float at, int markWidth) {
    Parts& parts = *engine_.parts;
    const int radius = width == 1280 ? 8 : 12;
    y += drawRules_.marksDown;
    parts.frame(radius, orNaN(x), orNaN(y), orNaN(boxWidth), orNaN(boxHeight), 1, drawRules_.marksTrack);
    if (drawRules_.marksRing)
        parts.frameWithMode(kModeAdd, radius, orNaN(x), orNaN(y), orNaN(boxWidth), orNaN(boxHeight), 9, 0x20ffffff);
    const int smaller = width * 4 / 1280, in = width * 2 / 1280;
    const auto thumb = [&](int less) {
        parts.frame(radius, static_cast<float>(in) + at, orNaN(in + y), orNaN(markWidth - less), orNaN(boxHeight - less), 1,
                    drawRules_.marksThumb);
    };
    thumb(smaller);
    for (int i = 0, across = 0; i < count; ++i, across += boxWidth) {
        // LUNARiA.exe divides by -1280 here and adds: the same box again.
        if (drawRules_.marksThumbTwice && i == current) thumb(-(width * 4 / -1280));
        int size = width == 1280 ? 14 : 20;
        if (drawRules_.marksRing && (i + 1) % 10 != 0) size = width == 1280 ? 15 : 24;
        parts.number(size, x + across / count, (boxHeight - size) / 2 + y, markWidth, static_cast<unsigned>(i + 1),
                     i == current ? drawRules_.marksNumberShown : drawRules_.marksNumber);
    }
}

}  // namespace nyan::luca
