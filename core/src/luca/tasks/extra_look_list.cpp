// What the pages behind the title's "extras" give their lists: the marks between the two rows of hints that show which page
// it is, and the two arrows beside the pages.
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/extra_look.hpp"

namespace nyan::luca {

namespace {

struct ListLook {
    int markHeight = 0x1d, markGap = 0xc, markWidest = 0x9c;
    std::array<uint32_t, 6> markColours{0xc8000000, 0x64000000, 0xffc8c8c8, 0xff000000, 0xffffffff, 0xffffffff};
    // The arrows, left and right, in ExtraLook::sign: their cells, for CARTAGRA.exe from the picture's own width.
    std::array<ItemCut, 2> arrow{}, arrowOver{};
    // Left arrow at x, right one at the screen's width less `fromRight`, `up` above the asked height. With `centred` each
    // stands in the middle of what is free beside the list, `left` wide.
    int x = 0, fromRight = 0;
    std::array<int, 2> up{};
    bool centred = false;
    bool halves = false;    // CARTAGRA.exe: the picture is the two arrows side by side, square ones
    bool inParts = false;   // LUNARiA.exe: cells of ExtraLook::parts
    bool inFrame = false;   // AIR.exe: cells of ExtraLook::frame (+0x63c8)
    bool wideTouch = false; // the part that reacts begins 10 and 16 further on and is as much larger
    // An arrow only lights up while the list has the keys (Kanon.exe 0x14007dc70, AIR.exe 0x14007e5c0).
    bool lightNeedsKeys = false;
};

// Kanon.exe 0x14007cc20, 0x14007cd70; AIR.exe 0x14007d390, 0x14007d4f0; LUNARiA.exe 0x14007c230, 0x14007c370; CARTAGRA.exe
// 0x1400d3510, 0x1400d3670.
ListLook listLookFor(LucaGame game) {
    ListLook look;
    switch (game) {
        case LucaGame::SnowGlobe:  // UNREAD
        case LucaGame::Air:
            look.arrow = {{{0x160, 0x54, 0x20, 0x28}, {0x181, 0x54, 0x20, 0x28}}};
            look.arrowOver = {{{0x160, 0x2c, 0x20, 0x28}, {0x181, 0x2c, 0x20, 0x28}}};
            look.x = 10;
            look.fromRight = 0x28;
            look.up = {0x14, 0x14};
            look.lightNeedsKeys = look.inFrame = true;
            break;
        case LucaGame::Lunaria:
        case LucaGame::Loopers:  // guess: the same, its picture has the arrows in the same place. Not checked in LOOPERS.exe
            look.markHeight = 0x2b;
            look.markGap = 0x12;
            look.markWidest = 0xea;
            look.markColours = {0xffffffff, 0xffffffff, 0xffd7c323, 0xffffffff, 0xffd7c323, 0xffd7c323};
            look.arrow = {{{0x33e, 0x64, 0x38, 0x38}, {0x376, 0x64, 0x38, 0x38}}};
            look.arrowOver = {{{0x3ae, 0x64, 0x38, 0x38}, {0x3e6, 0x64, 0x38, 0x38}}};
            look.up = {0x1c, 0x1c};
            look.centred = look.wideTouch = look.inParts = true;
            if (game == LucaGame::Loopers) {
                look.markColours = {0xffffffff, 0xffffffff, 0xff5afac8, 0xffffffff, 0xff5afac8, 0xff5afac8};
                look.arrow = look.arrowOver = {{{0x33e, 0x64, 0x38, 0x4e}, {0x376, 0x64, 0x38, 0x4e}}};
            }
            break;
        case LucaGame::KousaiToshi:  // UNREAD
        case LucaGame::Cartagra:
        case LucaGame::SummerPocketsRB:  // guess: two arrows in one picture, too. Not checked in SummerPocketsRB.exe
            look.markHeight = 0x2b;
            look.markGap = 0x12;
            look.markWidest = 0xea;
            look.centred = look.wideTouch = look.halves = true;
            break;
        case LucaGame::Harmonia:  // UNREAD
        case LucaGame::Kanon:
        default:  // guess: Kanon.exe's. Not checked in other exes.
            look.arrow = {{{0xcb, 2, 0x1e, 0x1e}, {0xeb, 2, 0x1e, 0x1e}}};
            look.arrowOver = {{{0xcb, 0x20, 0x1e, 0x1e}, {0xeb, 0x20, 0x1e, 0x1e}}};
            look.x = 11;
            look.fromRight = 0x29;
            look.up = {0x10, 0xf};
            look.lightNeedsKeys = true;
            break;
    }
    return look;
}

// The first pointer is down on it: Kanon.exe 0x1402a6ac0, CARTAGRA.exe 0x14030b510.
bool underPointer(const Services& services, const ItemSelect::Item& item) {
    const Pointers& pointers = services.input->pointers;
    if (!pointers.down()) return false;
    const Point at = pointers[0].position;
    const float x = item.task ? item.task->x() : 0.0f, y = item.task ? item.task->y() : 0.0f;
    const float left = item.touchFrom.x + x, top = item.touchFrom.y + y;
    return !(at.x < left) && !(item.touchSize.x + left <= at.x) && !(at.y < top) && at.y < item.touchSize.y + top;
}

// Kanon.exe 0x14007dc70, AIR.exe 0x14007e5c0, LUNARiA.exe 0x14007d6e0, CARTAGRA.exe 0x1400d44a0.
void drawArrow(const Services& services, const ItemSelect& list, ItemSelect::Item& item, const ListLook& look) {
    const bool light = item.touched || ((!look.lightNeedsKeys || list.inFront()) && underPointer(services, item));
    if (look.halves) {
        if (!item.normal) return;
        item.normal->color.fill(light ? 0xffffffff : 0xff808080);
        item.normal->drawRect();
        return;
    }
    Image* const picture = light ? item.over : item.normal;
    if (!picture) return;
    if (look.lightNeedsKeys) {
        picture->draw(0xff);
    } else {
        picture->drawRect();  // LUNARiA.exe
    }
}

}  // namespace

// CARTAGRA.exe and LUNARiA.exe have no `below`: their list always stands on the page itself.
void ExtraLook::setMarks(ItemSelect& list, int below) {
    const ListLook look = listLookFor(services_.game);
    const int line = services_.style->guide.lineHeight;
    // (The exe takes the task's height, which is the screen's for all these pages.)
    const int y = (below + 1) * services_.height + (line - look.markHeight) / 2 - line;
    list.setMarks(&hints[kLeft], &hints[kRight], y, look.markHeight, {}, look.markGap, look.markWidest);
    for (size_t i = 0; i < look.markColours.size(); ++i) list.marks.shown[i] = static_cast<int>(look.markColours[i]);
}

void ExtraLook::addTurnButtons(ItemSelect& list, int left, int y) {
    const ListLook look = listLookFor(services_.game);
    std::vector<ItemSelect::ItemSource> buttons(2);
    const Image* const picture = look.inParts ? parts.get() : look.inFrame ? frame.get() : sign.get();
    std::array<ItemCut, 2> normal = look.arrow;
    std::array<int, 2> up = look.up;
    if (look.halves) {
        const int size = static_cast<int>(picture ? picture->width : 0.0f) / 2;
        const auto side = static_cast<int16_t>(size);
        normal = {{{0, 0, side, side}, {side, 0, side, side}}};
        up = {size / 2, size / 2};
    }
    int x = look.x, fromRight = look.fromRight;
    if (look.centred) {
        x = (left - normal[0].w) / 2;
        fromRight = x + normal[1].w;
    }
    for (size_t i = 0; i < 2; ++i) {
        ItemSelect::ItemSource& button = buttons[i];
        button.used = true;
        button.x = i == 0 ? x : services_.width - fromRight;
        button.y = y - up[i];
        button.normal = picture;
        if (!look.halves) button.over = picture;
        button.normalCut = normal[i];
        button.overCut = look.arrowOver[i];
        button.value = button.value2 = kUnset;
    }
    list.setTurnButtons(buttons);
    for (ItemSelect::Item& button : list.turnButtons) {
        button.draw = [this, &list, look](ItemSelect::Item& one, ItemSelect::Cursor&) { drawArrow(services_, list, one, look); };
        if (!look.wideTouch) continue;
        const auto whole = [](float value) { return static_cast<int>(value); };
        button.circle = {};
        button.touchX = static_cast<float>(whole(button.x) + 10);
        button.touchY = static_cast<float>(whole(button.y) + 16);
        button.touchW = static_cast<float>(whole(button.width) + 10);
        button.touchH = static_cast<float>(whole(button.height) + 16);
    }
}

}  // namespace nyan::luca
