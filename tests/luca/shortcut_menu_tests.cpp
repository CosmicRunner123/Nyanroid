// CARTAGRA.exe's window for the items of the shortcut menu: what it computes. The expected colours are the answers of the
// exe's own function (0x140362910) in the interpreter; the places follow the arithmetic of 0x14037bbc0 and 0x14037b540, which
// the same interpreter confirmed on random inputs.

#include <array>

#include "check.hpp"
#include "nyan/luca/tasks/shortcut_menu.hpp"

namespace luca_tests {

using nyan::luca::ShortcutMenuMinimum;

namespace {
bool same(const ShortcutMenuMinimum::Rect& a, const ShortcutMenuMinimum::Rect& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
}  // namespace

void shortcutMenuTests() {
    using S = ShortcutMenuMinimum;

    const std::array<std::array<uint32_t, 3>, 5> mixes{{{0xff191308, 0x28ffaa64, 0xff3d2a16},
                                                       {0xff191308, 0x00000000, 0xff191308},
                                                       {0x80204060, 0x40ff8000, 0x9f795939},
                                                       {0x00123456, 0x00abcdef, 0x00123456},
                                                       {0x10ffffff, 0xff010203, 0xff010203}}};
    for (const auto& mix : mixes) CHECK_EQ(S::mixed(mix[0], mix[1]), mix[2]);

    // At most four can be ticked: with four, the others can't be chosen, the ticked ones can.
    std::array<int, S::kItems> switches{};
    CHECK(S::usable(switches.data(), 5));
    switches[0] = switches[3] = switches[12] = 1;
    CHECK_EQ(S::ticked(switches.data()), 3);
    CHECK(S::usable(switches.data(), 5));
    switches[7] = 200;  // any value but 0 counts
    CHECK_EQ(S::ticked(switches.data()), 4);
    CHECK(!S::usable(switches.data(), 5));
    CHECK(S::usable(switches.data(), 7));
    CHECK(S::usable(switches.data(), 12));

    // Every row has the strip of its own number.
    for (size_t i = 0; i < S::kItems; ++i) CHECK_EQ(S::kStrip[static_cast<size_t>(S::kKind[i])], static_cast<int>(i));

    S::Layout l = S::layout({700, 200, 520, 852}, 1920, 600, 100, 4, false);
    CHECK(same(l.titleBox, {624, -1, 672, 132}));
    CHECK_EQ(l.titleY, 15);
    CHECK(same(l.window, {685, 128, 550, 939}));
    CHECK_EQ(l.hintX, 1228.0f);
    CHECK_EQ(l.hintY, 137.0f);
    CHECK(same(l.line, {694, 194, 532, 864}));
    // A short question: its box is as wide as the window. A third box over the hints moves them 2 of 1920 to the left.
    l = S::layout({700, 200, 520, 852}, 1920, 100, 100, 4, true);
    CHECK(same(l.titleBox, {685, -1, 550, 132}));
    CHECK_EQ(l.hintX, 1226.0f);
    l = S::layout({380, 100, 520, 500}, 1280, 100, 40, 4, true);
    CHECK_EQ(l.hintX, 908.0f);  // 520 - 2 - 4 + 15 + 380, less 2 * 1280 / 1920 = 1
    CHECK(same(l.line, {376, 96, 528, 508}));

    const std::array<S::Rect, 5> shade = S::shadeRects(1920, 1080, {100, 150, 1500, 0}, 80);
    CHECK(same(shade[0], {0, 0, 1920, 150}));
    CHECK(same(shade[1], {0, 150, 100, 80}));
    CHECK(same(shade[2], {1600, 150, 320, 80}));
    CHECK(same(shade[3], {0, 230, 1920, 850}));
    CHECK(same(shade[4], {100, 150, 1500, 80}));

    CHECK(S::markPlace(1920, 700, 300, 60) == (std::array<int, 2>{724, 309}));
    CHECK(S::markPlace(1280, 0, 0, 41) == (std::array<int, 2>{16, 0}));  // -1 / 2 is 0
}

}  // namespace luca_tests
