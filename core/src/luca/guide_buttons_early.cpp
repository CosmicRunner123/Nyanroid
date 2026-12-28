// The key hints at the bottom of LITBUS_WIN32.exe's pages (GuideRules::early): an older form of the class. What they do is the same
// (0x4d0c30 update, 0x4d11a0 pressed, 0x4d0f10 anyBusy), only the row looks different: 0x4d0730 (setUp), 0x4d17a0 (draw),
// 0x4d1200 (extent).

#include <algorithm>
#include <array>

#include "nyan/luca/font_store.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/parts.hpp"

namespace nyan::luca {

namespace {

// 0x7e1800, for the pad's sheet: the others are never named by a page of the game.
Parts::Cell padCell(uint64_t keys) {
    switch (keys) {
        case bit(Key::PadX): return {48, 0, 24, 24};
        case bit(Key::Cancel): return {24, 0, 24, 24};
        case bit(Key::PadY): return {72, 0, 24, 24};
        case bit(Key::Decide): return {0, 0, 24, 24};
        case bit(Key::PadSelect): return {312, 0, 54, 24};
        case bit(Key::PadStart): return {240, 0, 54, 24};
        default: return {96, 0, 24, 24};  // cell 0: nothing is drawn, but room is left for a letter
    }
}
constexpr uint64_t kPadCells = bits(Key::PadX, Key::Cancel, Key::PadY, Key::Decide, Key::PadSelect, Key::PadStart);
bool hasPadCell(uint64_t keys) { return keys != 0 && (keys & (keys - 1)) == 0 && (keys & kPadCells) != 0; }

uint32_t withAlpha(uint32_t alpha, uint32_t color) { return std::min(alpha, 0xffu) << 24 | (color & 0xffffff); }

// 0x4a0e50: mixes the colours by the alpha of `over`; the own alpha stays.
uint32_t mixed(uint32_t color, uint32_t over) {
    const uint32_t a = over >> 24;
    uint32_t out = color & 0xff000000;
    for (int s = 0; s < 24; s += 8) out |= std::min(((over >> s & 0xff) * a + (color >> s & 0xff) * (0xff - a)) / 0xff, 0xffu) << s;
    return out;
}

}  // namespace

int GuideButtons::widthEarly(const Entry& e) const {
    const int language = static_cast<int>(services_.language);
    return padCell(e.keys).width + 12 + measured(font(language), e.texts[static_cast<size_t>(language)], language);
}

int GuideButtons::extentEarly() const {
    const int half = size_[static_cast<size_t>(services_.language)] / 2;
    int x = static_cast<int>(place.x.value()) + (side_ == kLeft ? 5 : 7);
    for (const Entry& e : entries_) x += (side_ == kRight ? -1 : 1) * (half + widthEarly(e));
    return x - 6;
}

void GuideButtons::drawEarly() {
    const int language = static_cast<int>(services_.language);
    const size_t l = static_cast<size_t>(language);
    const int half = size_[l] / 2, line = lineHeight_ - 4;
    int x = static_cast<int>(place.x.value()) + (side_ == kLeft ? 5 : 7);
    const int y = static_cast<int>(place.y.value());
    const TextFont* const f = font(language);
    for (Entry& e : entries_) {
        if (e.state == kHidden) continue;
        const bool grey = e.state == kGrey;
        std::array<uint32_t, 2> box = grey ? greyBox_ : box_;
        const uint32_t ink = grey ? greyText_[0] : text_[0];
        if (0.0f < e.glow) {
            const int glow = static_cast<int>(e.glow);
            const uint32_t over = withAlpha(static_cast<uint32_t>(static_cast<float>(glow & 4) * 0.25f * 127.0f + 128.0f), highlight);
            for (uint32_t& c : box) c = mixed(c, over);
            e.glow = std::max(static_cast<float>(static_cast<double>(e.glow) - services_.motion.step), 0.0f);
        }
        if (e.glow < 0.0f) box = {highlight, highlight};
        services_.canvas->clipRect(0, y - 4, services_.width, lineHeight_ + 4);
        const Parts::Cell cell = padCell(e.keys);
        const int icon = cell.width + 8;
        const int width = widthEarly(e);
        const bool atEdge = x == services_.width;
        if (side_ == kRight) x -= half + width;

        const uint32_t strength = box[0] >> 24;
        const float left = static_cast<float>(x - 2), top = static_cast<float>(y + 1);
        const auto layer = [&](int style, uint32_t above, uint32_t below) {
            services_.parts->earlyFrame(Parts::EarlyFrame::Round4, style, left, top, width + 4, line, {above, above, below, below});
        };
        const uint32_t shade = withAlpha(strength * 0x3c / 0xff, 0), shine = withAlpha(strength * 200 / 0xff, 0xffffff);
        layer(3, shade, shade);
        layer(1, box[0], box[1]);
        layer(2, shine, shine);

        if (hasPadCell(e.keys)) {
            services_.parts->key(0, 0, cell, static_cast<float>(x), static_cast<float>(y + 2), static_cast<int>(ink >> 24));
        } else if (e.letter != 0) {
            const float at = static_cast<float>(x), down = static_cast<float>(y + 3);
            Parts::Cell cap{1, 1, 22, 22};
            services_.parts->key(1, 0, cap, at, down, static_cast<int>((ink >> 24) * 0x46 / 100));
            if (e.letter >= 'A' && e.letter <= 'P') cap = {static_cast<int16_t>(1 + 24 * (e.letter - 'A')), 49, 22, 22};
            if (e.letter >= 'Q' && e.letter <= 'Z') cap = {static_cast<int16_t>(1 + 24 * (e.letter - 'Q')), 73, 22, 22};
            services_.parts->key(1, 0, cap, at, down, static_cast<int>(ink >> 24));
        }
        if (f) services_.fonts->draw(*f, static_cast<float>(x + icon), static_cast<float>(y + (language == 0 ? 2 : 3)), static_cast<float>(size_[l]), ink, e.texts[l]);

        e.area = {static_cast<float>(x), static_cast<float>(y - touchAbove_), static_cast<float>(width + (atEdge ? half : 0)),
                  static_cast<float>(touchAbove_ + lineHeight_)};
        if (side_ == kLeft) x += half + width;
        services_.canvas->clipRect(0, 0, 0, 0);
    }
}

}  // namespace nyan::luca
