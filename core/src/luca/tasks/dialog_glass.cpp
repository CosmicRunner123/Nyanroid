#include <algorithm>
#include <cmath>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/tasks/dialog.hpp"

// How LITBUS_WIN32.exe draws a dialog (DialogRules::Look::Glass): white cells that it colours itself.

namespace nyan::luca {

namespace {

// `alpha` of 255 parts of `most`, with a colour.
uint32_t part(int alpha, int most, uint32_t colour) { return static_cast<uint32_t>(std::min(alpha * most / 0xff, 0xff)) << 24 | colour; }

// What the clip of the lines leaves of a row: a box with corners of 17 pixels. 0x430760.
float clipInset(float fromEdge) {
    constexpr float kRadius = 17.0f;
    if (fromEdge >= kRadius) return 0.0f;
    const float up = kRadius - fromEdge;
    return kRadius - std::sqrt(std::max(kRadius * kRadius - up * up, 0.0f));
}

}  // namespace

// 0x524620.
void Dialog::drawGlassFrame(const Box& box, int alpha) {
    if (!frame_ || !frame_->texture) return;
    Parts& parts = *engine_.parts;
    const TextureRef& cells = *frame_->texture;
    const uint32_t shadow = part(alpha, 0x50, 0);
    parts.glass(cells, box.x - 0x15, box.y - 0xb, box.w + 0x26, box.h + 0x10, 4, {shadow, shadow, shadow, shadow});
    parts.glass(cells, box.x - 0x15, box.y - 0xb, box.w + 0x26, box.h + 0x10, 1,
                {part(alpha, 0xe6, 0x985214), part(alpha, 0xdc, 0xa05f19), part(alpha, 0xe6, 0xa05a19), part(alpha, 0xd2, 0x834700)});
    // Lines that can hardly be seen, over the whole box. The exe cuts them with the depth buffer; here each row is cut itself.
    if (const uint32_t line = part(alpha, 2, 0xffffff); line >> 24 != 0) {
        const int clipTop = box.y - 19, clipBottom = clipTop + box.h + 36;
        for (int i = 0; i < (box.h + 0x47) / 8; ++i) {
            for (int row = 0; row < 4; ++row) {
                const int y = box.y - 0x1f + i * 8 + row;
                if (y < clipTop || y >= clipBottom) continue;
                const float inset = clipInset(static_cast<float>(std::min(y - clipTop, clipBottom - 1 - y)));
                engine_.canvas->fillRectAtTask(static_cast<float>(box.x - 29) + inset, static_cast<float>(y),
                                               static_cast<float>(box.w + 58) - inset * 2.0f, 1.0f, line, kModeNormal);
            }
        }
    }
    const uint32_t edge = part(alpha, 100, 0xe59845);
    parts.glass(cells, box.x - 0x14, box.y - 0xa, box.w + 0x24, box.h + 0xe, 5, {edge, edge, edge, edge});
}

// 0x524ee0. (A button that can't be chosen has a third of the alpha there, 0x49b3e0; no dialog of the exe has one.)
void Dialog::drawGlassButton(ItemSelect::Item& item, int alpha) {
    if (static_cast<size_t>(item.index) < early_.areas.size())
        early_.areas[static_cast<size_t>(item.index)] = {item.x, item.y, item.width, item.height};
    if (!buttons_ || !buttons_->texture) return;
    constexpr double kPi = 3.1415927410125732;  // 0x7bf930
    Parts& parts = *engine_.parts;
    const TextureRef& cells = *buttons_->texture;
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y), w = static_cast<int>(item.width);
    // It comes later than the box, and goes sooner.
    const int seen = static_cast<int>((1.0 - std::abs(std::sin(static_cast<double>(0xff - alpha) * kPi / 510.0))) * 255.0);
    const uint32_t top = part(seen, 0x78, 0xffb149), bottom = part(seen, 0x64, 0xff801c);
    parts.glass(cells, x + 0x10, y + 0x10, w - 0x26, 0x2c, 1, {top, top, bottom, bottom});
    const uint32_t edge = part(seen, 0x64, 0xeb6b17), under = part(seen, 0x64, 0xdc5f12);
    parts.glass(cells, x + 0x10, y + 0x10, w - 0x26, 0x2c, 5, {edge, edge, under, under});
    if (item.index == early_.cursor) {
        const uint32_t light = part(seen, alpha * glowEarly() / 0xff, 0xffc825);
        parts.glass(cells, x + 0xf, y + 0xf, w - 0x24, 0x2e, 1, {light, light, light, light});
    }
    // The word comes and goes with the button.
    const int before = item.page ? item.page->drawnAlpha : 0;
    if (item.page) item.page->drawnAlpha = seen;
    list.drawCaption(item, item.caption);
    if (item.page) item.page->drawnAlpha = before;
}

// 0x524510: a strip as wide as the longest choice, whose ends and middle are cut from the picture of the script's choices (0x60ab10), and
// a second one over it for the cursor (0x60adb0).
void Dialog::drawGlassChoice(ItemSelect::Item& item, int alpha) {
    int wide = 0;
    const TextFont* font = engine_.fonts->find(rules_.choiceTextSize);
    if (const ItemSelect::Page* page = lastPage(); page && font) {
        for (const ItemSelect::Item& each : page->items) {
            const auto& words = each.caption.text;
            const std::u16string& shown = words[static_cast<size_t>(languageWithText(words, static_cast<int>(engine_.language)))];
            wide = std::max(wide, engine_.fonts->width(*font, static_cast<float>(rules_.choiceTextSize), shown));
        }
    }
    const int left = (width - wide) / 2, y = static_cast<int>(item.y);
    if (static_cast<size_t>(item.index) < early_.areas.size())
        early_.areas[static_cast<size_t>(item.index)] = {static_cast<float>(left - 0x20), static_cast<float>(y - 30), static_cast<float>(wide + 0x40), 107.0f};
    if (!choices_ || !choices_->hasPicture()) return;
    Image& picture = *choices_;
    const auto strip = [&](int from, int strength) {
        const auto piece = [&](int at, int source, int x, int w) {
            picture.setSource(static_cast<float>(from + at), 1.0f, static_cast<float>(source), 64.0f);
            picture.setSize(w, 64);
            picture.setPlace(x, y - 0xe);
            picture.drawPlain(strength);
        };
        piece(0, 0x20, left - 0x20, 0x20);
        if (wide > 0) piece(0x20, std::min(wide, 0x40), left, wide);
        piece(0x60, 0x20, left + wide, 0x20);
    };
    strip(2, alpha);
    if (item.index == early_.cursor && hasFocus()) strip(0x86, glowEarly() * alpha / 0xff * 200 / 0xff);
}

}  // namespace nyan::luca
