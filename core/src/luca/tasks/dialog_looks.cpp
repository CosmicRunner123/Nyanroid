#include <algorithm>
#include <array>
#include <cmath>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/save_load.hpp"

// How HarmoniaFHD.exe (DialogRules::Look::Sheet), planetarian_SnowGlobe.exe (Look::Bands) and KOUSAI_TOSHI.exe
// (Look::Stretched) draw a dialog. The numbers beside the functions are theirs, in this order.

namespace nyan::luca {

namespace {

constexpr uint32_t kWhite = 0xffffffff;

uint32_t withAlpha(uint32_t colour, int alpha) { return static_cast<uint32_t>(std::min(alpha, 0xff)) << 24 | (colour & 0xffffff); }

// planetarian_SnowGlobe.exe 0x140303450; HarmoniaFHD.exe has it in 0x1402dd450. `over` over `base`.
uint32_t blend(uint32_t base, uint32_t over) {
    const uint32_t alpha = over >> 24, rest = (base >> 24) * (0xff - alpha) / 0xff, all = rest + alpha;
    if (all == 0) return base & 0xffffff;
    uint32_t out = all << 24;
    for (int shift = 0; shift < 24; shift += 8) out |= (((over >> shift & 0xff) * alpha + (base >> shift & 0xff) * rest) / all & 0xff) << shift;
    return out;
}

// KOUSAI_TOSHI.exe 0x140344780: `part` of 255 of the way from one colour to another.
uint32_t mix(uint32_t from, uint32_t to, int part) {
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        const int a = static_cast<int>(from >> shift & 0xff), b = static_cast<int>(to >> shift & 0xff);
        out |= static_cast<uint32_t>((b - a) * part / 0xff + a) << shift;
    }
    return out;
}

// KOUSAI_TOSHI.exe 0x1400ccb80: a line of one pixel around the inside of a rectangle.
void ring(Canvas& canvas, int x, int y, int w, int h, uint32_t colour) {
    const auto part = [&](int px, int py, int pw, int ph) {
        canvas.fillRectAtTask(static_cast<float>(px), static_cast<float>(py), static_cast<float>(pw), static_cast<float>(ph), colour, kModeNormal);
    };
    part(x, y, w, 1);
    part(x, y + h - 1, w, 1);
    part(x, y + 1, 1, h - 2);
    part(x + w - 1, y + 1, 1, h - 2);
}

}  // namespace

// The picture behind the box, cut to a rectangle with round corners: `fromX`, `fromY` is what of it lies at the box' corner. The
// exes draw the shape into the depth buffer first (0x140095ad0, planetarian_SnowGlobe.exe 0x14009c960): a rectangle, and above and
// below it a line for each row; here each row of the picture is cut itself.
void Dialog::drawCut(int radius, const Box& box, int fromX, int fromY, int alpha) {
    if (!frame_ || !frame_->hasPicture()) return;
    const auto piece = [&](int left, int top, int w, int h) {
        if (w <= 0 || h <= 0) return;
        frame_->drawStrip(alpha, static_cast<float>(box.x + left), static_cast<float>(box.y + top), static_cast<float>(fromX + left),
                          static_cast<float>(fromY + top), w, h);
    };
    const int inner = std::max(box.w, radius * 2) - radius * 2;
    piece(0, radius, inner + radius * 2, std::max(box.h, radius * 2) - radius * 2);
    // Rows with the same ends go together.
    for (int row = 0; row < radius;) {
        const auto reach = [radius](int at) {
            const int up = radius - at;
            return std::sqrt(static_cast<float>(radius * radius - up * up));
        };
        const auto left = [&](int at) { return static_cast<int>(std::ceil(static_cast<float>(radius) - reach(at) - 0.5f)); };
        const auto right = [&](int at) { return static_cast<int>(std::ceil(static_cast<float>(radius + inner) + reach(at) - 0.5f)); };
        int next = row + 1;
        while (next < radius && left(next) == left(row) && right(next) == right(row)) ++next;
        piece(left(row), row, right(row) - left(row), next - row);
        piece(left(row), box.h - next, right(row) - left(row), next - row);
        row = next;
    }
}

// 0x1402dcd00, and its shape 0x1402dd1f0.
void Dialog::drawSheetFrame(const Box& box, int alpha, bool mask) {
    constexpr int kRadius = 32;
    Parts& parts = *engine_.parts;
    const float x = static_cast<float>(box.x), y = static_cast<float>(box.y), w = static_cast<float>(box.w), h = static_cast<float>(box.h);
    if (mask) {
        parts.frame(kRadius, x, y, w, h, 4, 0x3cffffff);
        parts.frame(kRadius, x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, 1, kWhite);
        parts.frame(kRadius, x, y, w, h, 5, kWhite);
        return;
    }
    const int mode = intoPicture_ ? kModeOpaque : kModeNormal, most = std::min(alpha, 0xff);
    parts.frameWithMode(mode, kRadius, x, y, w, h, 4, withAlpha(0, alpha * 0x3c / 0xff));
    parts.frameWithMode(mode, kRadius, x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, 1, withAlpha(kWhite, most * alpha / 0xff));
    // The picture is as large as the screen, and lies on it as it is.
    drawCut(kRadius, box, box.x, box.y, alpha);
    parts.frame(kRadius, x, y, w, h, 5, withAlpha(0xb48246, most));
}

// 0x140302160, 0x1403024f0.
void Dialog::drawBandsFrame(const Box& box, int alpha, bool mask) {
    constexpr int kRadius = 16;
    Parts& parts = *engine_.parts;
    const float x = static_cast<float>(box.x), y = static_cast<float>(box.y), w = static_cast<float>(box.w), h = static_cast<float>(box.h);
    if (mask) {
        parts.frame(kRadius, x, y, w, h, 1, 0xe5ffffff);
        parts.frame(kRadius, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, 5, kWhite);
        parts.frame(kRadius, x, y, w, h, 5, kWhite);
        return;
    }
    drawCut(kRadius, box, 0, (box.h < 200 ? 380 : 375) - box.h / 3, intoPicture_ ? alpha : alpha * 0xe5 / 0xff);
    parts.frame(kRadius, x, y, w, h, 5,
                std::array<uint32_t, 4>{withAlpha(0xd7d7aa, alpha), withAlpha(0xb4965a, alpha), withAlpha(0xaa8c46, alpha), withAlpha(0xd7d7aa, alpha)});
}

// 0x1403448a0: the dialogs of saving and of the quick save are blue, all others brown.
bool Dialog::cool() const {
    if (neverCool) return false;
    if (alwaysCool) return true;
    const SaveLoad& saves = engine_.saveLoad();
    if (!saves.startedWithParents() || (saves.usesPhases && saves.phase() != Task::Phase::Run)) return false;
    return saves.mode() == SaveLoad::kSave || saves.mode() == SaveLoad::kQuickSave;
}

// 0x1403c5b60: a picture cut at three or five places across and down, of which those that may be stretched fill the rest.
void Dialog::drawStretched(Image& picture, const Box& box, int alpha, const std::array<int, 6>& columns, const std::array<int, 6>& rows) {
    if (!picture.hasPicture()) return;
    struct Part {
        int from, size, at, wide;
    };
    struct Line {
        std::array<Part, 5> parts{};
        int count = 0;
    };
    const auto cut = [](const std::array<int, 6>& at, int whole) {
        Line line;
        line.count = at[5] == 0 ? 3 : 5;
        int more = whole - (at[static_cast<size_t>(line.count)] - at[0]);
        if (line.count == 5) more = more / 2;
        for (int i = 0, to = 0; i < line.count; ++i) {
            const auto n = static_cast<size_t>(i);
            const int size = at[n + 1] - at[n], wide = size + (i % 2 == 1 ? more : 0);
            line.parts[n] = {at[n], size, to, wide};
            to += wide;
        }
        return line;
    };
    const Line across = cut(columns, box.w), down = cut(rows, box.h);
    picture.params.mode = intoPicture_ ? kModeOpaque : kModeNormal;
    for (int i = 0; i < down.count; ++i) {
        for (int j = 0; j < across.count; ++j) {
            const Part &r = down.parts[static_cast<size_t>(i)], &c = across.parts[static_cast<size_t>(j)];
            picture.setSource(static_cast<float>(c.from), static_cast<float>(r.from), static_cast<float>(c.size), static_cast<float>(r.size));
            picture.setSize(c.wide, r.wide);
            picture.setPlace(box.x + c.at, box.y + r.at);
            picture.drawPlain(alpha);
        }
    }
    picture.params.mode = kModeNormal;
}

// 0x140344d10, and its shape in 0x1401f9cb0.
void Dialog::drawStretchedFrame(const Box& inside, int alpha, bool mask) {
    constexpr std::array<int, 6> kColumns{0, 168, 312, 440, 584, 752};       // 0x1404d0538, 0x1404d0508
    constexpr std::array<int, 6> kRows{0, 59, 142, 310, 0, 0};               // 0x1404d04f0
    constexpr std::array<int, 6> kNoticeRows{0, 47, 88, 114, 155, 202};      // 0x1404d0520
    const int wider = inside.w < rules_.narrow ? rules_.widening * 2 : inside.w < rules_.medium ? rules_.widening : 0;
    Box box{inside.x - wider - 60, inside.y - 60, inside.w + (wider + 60) * 2, inside.h + 130};
    // (The shape of kNoticeDark is that of a question; the exe never makes it, for that box has no fade.)
    const bool notice = kind == kMessage || kind == kNotice || (kind == kNoticeDark && !mask);
    if (notice) {
        box.y -= 21;
        box.h += 26;
    }
    const auto& picture = boxes_[(cool() ? 4u : 0u) + (notice ? 2u : 0u) + (mask ? 1u : 0u)];
    if (picture) drawStretched(*picture, box, mask ? 0xff : std::min(alpha, 0xff), kColumns, notice ? kNoticeRows : kRows);
}

// 0x1402dd450.
void Dialog::drawSheetButton(ItemSelect::Item& item, int alpha, int glow) {
    uint32_t colour = 0xffb9b4af;
    if (glow >= 0) colour = blend(colour, withAlpha(0xaa8205, glow));
    const int y = static_cast<int>(item.y) + 4, h = static_cast<int>(item.height) - 8;
    engine_.parts->frame(32, static_cast<float>(static_cast<int>(item.x)), static_cast<float>(y), static_cast<float>(static_cast<int>(item.width)),
                         static_cast<float>(h), 1, withAlpha(colour, static_cast<int>(colour >> 24) * alpha / 0xff));
}

// 0x140302750.
void Dialog::drawBandsButton(ItemSelect::Item& item, int alpha, int glow) {
    const float x = static_cast<float>(static_cast<int>(item.x)), y = static_cast<float>(static_cast<int>(item.y) + 4);
    const float w = static_cast<float>(static_cast<int>(item.width)), h = static_cast<float>(static_cast<int>(item.height) - 8);
    engine_.parts->frame(16, x, y, w, h, 4, withAlpha(0, alpha * 0x26 / 0xff));
    // Whole colours: the exe forgets the box' fade here.
    uint32_t top = 0xff6b3d14, bottom = 0xff7f5128;
    if (glow >= 0) {
        const uint32_t light = withAlpha(0xe6a064, glow * alpha / 0xff);
        top = blend(blend(top, light), light);
        bottom = blend(blend(bottom, light), light);
    }
    engine_.parts->frame(16, x, y, w, h, 1, top, bottom);
}

// 0x140344e90: six lines one in the other, and what is inside them.
void Dialog::drawRingsButton(ItemSelect::Item& item, int alpha, int glow) {
    struct Colours {
        uint32_t outer, middle, inner, fill;
    };
    const bool blue = cool(), pressed = glow >= 0 && list.decided != ItemSelect::kNothing;
    Colours c;
    if (glow < 0) {
        c = blue ? Colours{0xb2b2c2, 0xd9d9e6, 0xb6b6c5, 0xd9d9e6} : Colours{0xc3bfb4, 0xe6dfd7, 0xc5c1b6, 0xe6dfd7};
    } else if (pressed) {
        c = blue ? Colours{0x8585cc, 0xeeeefd, 0x6c6cca, 0x3a3aef} : Colours{0xc6ab68, 0xfff7e4, 0xcaaf6c, 0xc49a00};
        item.caption.colour = kWhite;
        item.caption.style = 0;
        item.caption.backColour = 0xff000000;
    } else {
        c = blue ? Colours{0x8585cc, mix(0xf2f2f2, 0xeeeefd, glow), 0x6c6cca, mix(0xf2f2f2, 0xa6a6ff, glow)}
                 : Colours{0xc6ab68, mix(0xf2f2f2, 0xfff7e4, glow), 0xcaaf6c, mix(0xf2f2f2, 0xffe5a6, glow)};
        alpha = std::min(alpha * 0xff, 0xff);  // the exe forgets to divide
    }
    Canvas& canvas = *engine_.canvas;
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y), w = static_cast<int>(item.width), h = static_cast<int>(item.height);
    for (int i = 0; i < 6; ++i) ring(canvas, x + i, y + i, w - i * 2, h - i * 2, withAlpha(i == 0 ? c.outer : i < 4 ? c.middle : c.inner, alpha));
    canvas.fillRectAtTask(static_cast<float>(x + 6), static_cast<float>(y + 6), static_cast<float>(w - 12), static_cast<float>(h - 12),
                          pressed && !blue ? 0xff000000 | c.fill : withAlpha(c.fill, alpha), kModeNormal);
}

// 0x1402dd6d0, 0x140302a70, 0x140345fd0, and the shapes 0x1402ddd60, 0x140303110, 0x1403466b0. `glow` below 0: the cursor is
// elsewhere.
void Dialog::drawNewChoice(ItemSelect::Item& item, int alpha, int glow, bool mask) {
    const DialogRules::Look look = rules_.look;
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y);
    if (choices_ && choices_->hasPicture()) {
        Image& picture = *choices_;
        const int wide = picture.canvasWidth();
        if (look == DialogRules::Look::Stretched) {
            const int high = picture.canvasHeight() / 3;
            const float at = static_cast<float>(static_cast<int>(item.height * 0.5f + item.y) - high / 2);
            if (mask) {
                picture.drawStrip(0xff, 0.0f, at, 0.0f, static_cast<float>(high * 2), wide, high);
                return;
            }
            picture.params.mode = intoPicture_ ? kModeOpaque : kModeNormal;
            picture.drawStrip(alpha, 0.0f, at, 0.0f, 0.0f, wide, high);
            picture.params.mode = kModeNormal;
            if (glow >= 0) picture.drawStrip(glow * alpha / 0xff, 0.0f, at, 0.0f, static_cast<float>(high), wide, high);
            return;
        }
        const int high = picture.canvasHeight() / 2;
        const float left = look == DialogRules::Look::Sheet ? 0.0f : static_cast<float>(x), top = static_cast<float>(y);
        if (mask) picture.params.color2 = kWhite;
        picture.drawStrip(mask ? 0xff : alpha, left, top, 0.0f, 0.0f, wide, high);
        if (glow >= 0) picture.drawStrip(mask ? 0xff : glow * alpha / 0xff, left, top, 0.0f, static_cast<float>(high), wide, high);
        picture.params.color2 = 0;
        return;
    }
    const int radius = look == DialogRules::Look::Sheet ? 44 : look == DialogRules::Look::Bands ? 30 : 52;
    Parts& parts = *engine_.parts;
    const float left = static_cast<float>(x), top = static_cast<float>(y);
    const float w = static_cast<float>(static_cast<int>(item.width)), h = static_cast<float>(static_cast<int>(item.height));
    if (mask) {
        parts.frame(radius, left, top, w, h, 1, kWhite);
        parts.frame(radius, left, top, w, h, 6, kWhite);
        return;
    }
    parts.frame(radius, left, top, w, h, 1, withAlpha(0x4b3c34, alpha * 0xeb / 0xff));
    parts.frame(radius, left, top, w, h, 6, withAlpha(look == DialogRules::Look::Stretched && glow >= 0 ? 0xffffff : 0xebebeb, alpha));
    if (glow >= 0) {
        const int light = glow * alpha / 0xff;
        parts.frameWithMode(kModeAdd, radius, left, top, w, h, 1, withAlpha(0xc4a088, light * 30 / 100));
        parts.frameWithMode(kModeAdd, radius, left, top, w, h, 7, withAlpha(0xffebe1, light * 20 / 100));
        parts.frameWithMode(kModeAdd, radius, left, top, w, h, 8, withAlpha(0xffebe1, light * 40 / 100));
    }
}

}  // namespace nyan::luca
