// The message window of LITBUS_WIN32.exe, the parts that only count (tasks/early_message_look.hpp), and the keyword under the pointer
// (0x47d050), on made-up texts.

#include <cmath>

#include "check.hpp"
#include "early_text_cases.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/early_message_look.hpp"
#include "nyan/luca/text_object.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

void parts() {
    // Three lines of 43 fit into a box of 129; a fourth moves them closer together, never below one pixel.
    CHECK_EQ(early_window::squeezedSpacing(13, 118, 129, 3), 13);
    CHECK_EQ(early_window::squeezedSpacing(13, 129, 129, 3), 13);
    CHECK_EQ(early_window::squeezedSpacing(13, 161, 129, 4), 13 - (4 + 32) / 4);
    CHECK_EQ(early_window::squeezedSpacing(13, 400, 129, 5), 1);
    CHECK_EQ(early_window::squeezedSpacing(13, 400, 129, 0), 13);

    CHECK_EQ(early_window::plateFor(0), 0);
    CHECK_EQ(early_window::plateFor(1), 1);
    CHECK_EQ(early_window::plateFor(186), 1);
    CHECK_EQ(early_window::plateFor(187), 2);

    CHECK_EQ(early_window::readingTime(2, 3, 20), 60 + 45);
    CHECK_EQ(early_window::readingTime(2, 0, 20), 60);
    CHECK_EQ(early_window::readingTime(0, 1, 2), 2);   // 24 / 16 = 1: at least two frames
    CHECK_EQ(early_window::readingTime(0, 0, 0), 2);

    CHECK_EQ(early_window::fadingTextAlpha(255), 255);
    CHECK_EQ(early_window::fadingTextAlpha(0), 0);
    int before = 256;
    for (int alpha = 255; alpha >= 0; --alpha) {  // it falls all the way and is never behind the window
        const int text = early_window::fadingTextAlpha(alpha);
        CHECK(text <= before && text <= alpha);
        before = text;
    }

    // The colours of a text read before are its own; another game keeps its list.
    const Style style = styleFor(LucaGame::LittleBusters);
    CHECK_EQ(style.readColor(0), 0xff50ffffu);
    CHECK_EQ(style.readColor(7), 0xfffbe492u);
    CHECK_EQ(style.readColor(7, 2), 0xfff8e45cu);
    CHECK_EQ(style.readColor(20), 0xff50ffffu);
    CHECK_EQ(styleFor(LucaGame::Kanon).readColor(7), 0xfffad867u);

    CHECK_EQ(early_window::swipeStepMs(0.0f), 700.0f);
    CHECK(std::fabs(early_window::swipeStepMs(1.0f)) < 0.001f);
    CHECK(std::fabs(early_window::swipeStepMs(1.0f / 3.0f) - 350.0f) < 0.01f);
}

void keywordUnderThePointer() {
    Canvas canvas(1280, 720, DrawRules::kanon());
    Services services;
    services.game = LucaGame::LittleBusters;
    services.width = 1280, services.height = 720;
    services.canvas = &canvas;
    Options options;
    services.options = &options;
    TextFonts fonts = early_cases::fonts();
    FontStore store(services);
    store.defaults = early_cases::defaults();
    store.use(fonts);
    services.fonts = &store;

    Text t(services);
    t.create(600, 5, 100);
    t.baseSize = 30;
    CHECK_EQ(t.keywordAt(10.0f, 10.0f), 0);  // no text yet
    t.clear();
    t.setText(u"\u3042$K7\u3044\u3046$K0\u3048$K9\u304a$K0", -1);
    TextLine& l = t.line(0);
    l.x = 100, l.top = 50.0f;
    const TextGlyph* g = t.glyphs(l);
    CHECK_EQ(static_cast<int>(l.glyphs), 5);
    CHECK_EQ(g[1].keyword(), 7);
    CHECK_EQ(g[4].keyword(), 9);
    const auto at = [&](int x, int y) { return t.keywordAt(static_cast<float>(x), static_cast<float>(y)); };
    const int left = l.x + g[1].x, right = l.x + g[2].x + g[2].width, top = 50 + l.y;
    // 16 pixels to every side of a character count, too.
    CHECK_EQ(at(left, top), 7);
    CHECK_EQ(at(left - 16, top - 16), 7);
    CHECK_EQ(at(left - 17, top), 0);
    CHECK_EQ(at(left, top - 17), 0);
    CHECK_EQ(at(right + 15, top), 7);
    CHECK_EQ(at(left, top + l.height + 15), 7);
    CHECK_EQ(at(left, top + l.height + 16), 0);
    CHECK_EQ(at(l.x + g[4].x + g[4].width + 15, top), 9);
    CHECK_EQ(at(l.x + g[4].x + g[4].width + 16, top), 0);
}

}  // namespace

void earlyWindowTests() {
    parts();
    keywordUnderThePointer();
}

}  // namespace luca_tests
