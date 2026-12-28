// What stands on the nine pages of LITBUS_WIN32.exe's settings, and where the choices of a row stand (early_config_win.hpp).
// The texts are the exe's own, read from it when the pages are made (0x52a690).
#include <algorithm>
#include <initializer_list>

#include "nyan/luca/tasks/early_config_win.hpp"

namespace nyan::luca::early_config {

namespace {

using Text2 = std::array<uint32_t, 2>;
using Value = int& (*)(Options&);

struct Words {
    Text2 name;
    std::vector<uint32_t> choices;
    bool byWidth = false;
};

template <int Options::*Field>
int& field(Options& options) { return options.*Field; }

int& dateDisplay(Options& options) {
    if (options.own.empty()) options.own.resize(1);
    return options.own[0];
}

RowSpec row(RowKind kind, Value value, int most, int step, const Words& japanese, const Words& english) {
    RowSpec r;
    r.kind = kind;
    r.value = value;
    r.most = most;
    r.step = step;
    r.name = {japanese.name, english.name};
    r.choices = {japanese.choices, english.choices};
    r.byWidth = {japanese.byWidth, english.byWidth};
    return r;
}

RowSpec choices(Value value, const Words& japanese, const Words& english) {
    return row(RowKind::Choices, value, static_cast<int>(japanese.choices.size()) - 1, 1, japanese, english);
}
RowSpec reversed(RowSpec r) {
    r.reversed = true;
    return r;
}
RowSpec arrows(RowSpec r) {
    r.arrows = true;
    return r;
}
RowSpec slider(Value value, int most, int step, uint32_t japanese, Text2 english) {
    return row(RowKind::Slider, value, most, step, {{japanese, 0}, {}}, {english, {}});
}
RowSpec voice(int character, uint32_t japanese, uint32_t english) {
    RowSpec r = slider(nullptr, 0x8000, 0x800, japanese, {english, 0});
    r.character = character;
    return r;
}
// Texts at every `gap`-th of `count` ticks.
std::vector<uint32_t> spread(int count, int gap, std::initializer_list<uint32_t> texts) {
    std::vector<uint32_t> all(static_cast<size_t>(count));
    size_t at = 0;
    for (const uint32_t text : texts) {
        if (at < all.size()) all[at] = text;
        at += static_cast<size_t>(gap);
    }
    return all;
}
RowSpec steps(Value value, const Words& japanese, const Words& english) {
    return row(RowKind::Steps, value, static_cast<int>(japanese.choices.size()) - 1, 1, japanese, english);
}

}  // namespace

std::vector<std::vector<RowSpec>> pageRows() {
    std::vector<std::vector<RowSpec>> pages;
    // 0: basic. Only texts read before are skipped, or all; where the choices stand; the voice goes on; the date is shown.
    pages.push_back({
        choices(field<&Options::skipAll>, {{0x79c87c, 0}, {0x79c86c, 0x79c860}}, {{0x79c904, 0}, {0x79c8f8, 0x79c8f4}}),
        choices(field<&Options::choicePlace>, {{0x79c894, 0}, {0x79c88c, 0x79c888}}, {{0x79c930, 0x79c91c}, {0x79c914, 0x79c90c}}),
        choices(field<&Options::keepVoice>, {{0x79b338, 0}, {0x79c8b8, 0x79c8a8}}, {{0x79c968, 0}, {0x79c954, 0x79c948}}),
        reversed(choices(dateDisplay, {{0x79c8e4, 0}, {0x79c8dc, 0x79c8d4}}, {{0x79c978, 0}, {0x79c974, 0x79c970}})),
    });
    // 1: texts, one
    RowSpec colour = steps(field<&Options::readColour>, {{0x79cbf4, 0}, spread(21, 4, {0x79cbe0, 0x79cbf0, 0x79cbec, 0x79cbe8, 0x79cbe4, 0x79cbe0})},
                           {{0x79cce8, 0}, spread(21, 4, {0x79ccc4, 0x79cce0, 0x79ccd8, 0x79ccd0, 0x79cccc, 0x79ccc4})});
    colour.wraps = true;
    RowSpec transparency = slider(field<&Options::windowTransparency>, 0x100, 0x10, 0x79cb54, {0x79cc60, 0x79cc4c});
    transparency.kind = RowKind::LinedSlider;
    pages.push_back({
        choices(field<&Options::language>, {{0x79cb04, 0}, {0x79b8e4, 0x79b8f0}}, {{0x79cc10, 0}, {0x79b8e4, 0x79b8f0}}),
        choices(field<&Options::font>, {{0x79cb44, 0}, {0x79cb34, 0x79cb24, 0x79cb18, 0x79cb0c}, true},
                {{0x79cc44, 0}, {0x79cc38, 0x79cc2c, 0x79cc24, 0x79cc1c}}),
        transparency,
        choices(field<&Options::readTexts>, {{0x79cba0, 0}, {0x79cb90, 0x79cb80, 0x79cb70}},
                {{0x79cc9c, 0x79cc88}, {0x79c974, 0x79c970, 0x79cc78}}),
        reversed(choices(field<&Options::keywordMarks>, {{0x79cbc4, 0x79cbb4}, {0x79cb90, 0x79cb80}},
                         {{0x79ccb8, 0x79ccb0}, {0x79c974, 0x79c970}})),
        colour,
    });
    // 2: texts, two
    pages.push_back({
        reversed(steps(field<&Options::textSpeed>, {{0x79cf94, 0}, spread(18, 17, {0x79cf8c, 0x79cf84})},
                       {{0x79d020, 0}, spread(18, 17, {0x79d018, 0x79d010})})),
        steps(field<&Options::characterWait>, {{0x79cfc4, 0}, spread(16, 15, {0x79cfb8, 0x79cfa8})},
              {{0x79d05c, 0x79d048}, spread(16, 15, {0x79d03c, 0x79d02c})}),
        steps(field<&Options::baseWait>, {{0x79cffc, 0}, spread(7, 2, {0x79cff4, 0x79cfec, 0x79cfe4, 0x79cfdc})},
              {{0x79d08c, 0}, spread(7, 2, {0x79d084, 0x79d07c, 0x79d074, 0x79d06c})}),
    });
    // 3: volumes
    pages.push_back({
        slider(field<&Options::masterVolume>, 0x8000, 0x800, 0x79d09c, {0x79d0d8, 0}),
        slider(field<&Options::voiceVolume>, 0x8000, 0x800, 0x79d0b0, {0x79c968, 0}),
        slider(field<&Options::musicVolume>, 0x4000, 0x400, 0x794a40, {0x794a40, 0}),
        slider(field<&Options::effectVolume>, 0x8000, 0x800, 0x79d0bc, {0x794a64, 0}),
        slider(field<&Options::systemVolume>, 0x2000, 0x200, 0x79d0c8, {0x79d0e8, 0}),
    });
    // 4: the characters' voices
    pages.push_back({
        voice(4, 0x79d0f4, 0x79d190), voice(3, 0x79d0fc, 0x79d198), voice(6, 0x79d100, 0x79d19c), voice(7, 0x79d10c, 0x79d1a4),
        voice(5, 0x79d114, 0x79d1a8), voice(8, 0x79d120, 0x79d1b4), voice(10, 0x79d128, 0x79d1b8), voice(9, 0x79d134, 0x79d1c0),
        voice(11, 0x79d140, 0x79d1c8), voice(0, 0x79d148, 0x79d1d0), voice(2, 0x79d150, 0x79d1dc), voice(1, 0x79d158, 0x79d1e4),
        voice(14, 0x79d160, 0x79d1ec), voice(12, 0x79d168, 0x79d1f4), voice(13, 0x79d17c, 0x79d200),
    });
    // 5: keyboard
    const std::vector<uint32_t> hold{0x79d230, 0x79d220}, holdEnglish{0x79d364, 0x79d354};
    pages.push_back({
        choices(field<&Options::skipKeyToggles>, {{0x79d244, 0}, hold}, {{0x79d374, 0}, holdEnglish}),
        choices(field<&Options::rewindKeyToggles>, {{0x79d25c, 0}, hold}, {{0x79d380, 0}, holdEnglish}),
        choices(field<&Options::rightKey>, {{0x79d298, 0}, {0x79d284, 0x79d274}}, {{0x79d3a4, 0}, {0x79d394, 0x79d38c}}),
        choices(field<&Options::leftKey>, {{0x79d2bc, 0}, {0x79d2a8, 0x79d274}}, {{0x79d3bc, 0}, {0x79d3b0, 0x79d38c}}),
        choices(field<&Options::upKey>, {{0x79d2e4, 0}, {0x79d2cc, 0x79cbc4, 0x79d274}}, {{0x79d3d0, 0}, {0x79d3c8, 0x79ccb8, 0x79d38c}}),
        choices(field<&Options::pageUpKey>, {{0x79d320, 0}, {0x79d310, 0x79d2f4}}, {{0x79d3e8, 0}, {0x79d3c8, 0x79d3dc}}),
        choices(field<&Options::saveKey>, {{0x79d34c, 0}, {0x79d330, 0x79d274}}, {{0x793918, 0}, {0x79d3f0, 0x79d38c}}),
    });
    // 6: mouse
    pages.push_back({
        reversed(choices(field<&Options::wheelUp>, {{0x79d424, 0}, {0x79d2f4, 0x79d410, 0x79d2a8, 0x79d3fc}, true},
                         {{0x79d4e0, 0}, {0x79d3dc, 0x79d3c8, 0x79d3b0, 0x79d38c}})),
        reversed(choices(field<&Options::wheelDown>, {{0x79d43c, 0}, {0x79d284, 0x79d3fc}, true}, {{0x79d4ec, 0}, {0x79d394, 0x79d38c}})),
        reversed(choices(field<&Options::snapPointer>, {{0x79d4a0, 0x79d488}, {0x79d470, 0x79d454, 0x79d3fc}, true},
                         {{0x79d528, 0}, {0x79d51c, 0x79d508, 0x79d4f8}, true})),
        reversed(choices(field<&Options::gestures>, {{0x79d4cc, 0}, {0x79d4c4, 0x79d4bc}}, {{0x79d538, 0}, {0x79c974, 0x79c970}})),
    });
    // 7: touch. Two rows each show one setting, forwards and backwards.
    const std::vector<uint32_t> ways{0x79d668, 0x79d664};
    pages.push_back({
        arrows(choices(field<&Options::dragReversed>, {{0x79c87c, 0}, ways}, {{0x79c904, 0}, ways})),
        arrows(reversed(choices(field<&Options::dragReversed>, {{0x79d66c, 0}, ways}, {{0x79d6dc, 0}, ways}))),
        arrows(choices(field<&Options::swipeReversed>, {{0x79d67c, 0}, ways}, {{0x79d6e4, 0}, ways})),
        arrows(reversed(choices(field<&Options::swipeReversed>, {{0x79d698, 0}, ways}, {{0x79d6f4, 0}, ways}))),
        choices(field<&Options::twoFingers>, {{0x79d6c8, 0}, {0x79d2f4, 0x79d6b4}}, {{0x79d710, 0}, {0x79d3dc, 0x79d700}}),
    });
    // 8: system. (The exe hands ten English sizes over for the window, up to 350 %, and shows nine.)
    const std::vector<uint32_t> sizes{0x79dad4, 0x79dacc, 0x79dac4, 0x79dabc, 0x79dab4, 0x79daac, 0x79daa4, 0x79da9c};
    std::vector<uint32_t> japanese{0x79dadc}, english{0x79dbac};
    japanese.insert(japanese.end(), sizes.begin(), sizes.end());
    english.insert(english.end(), sizes.begin(), sizes.end());
    pages.push_back({
        choices(field<&Options::fullScreen>, {{0x79da8c, 0}, {0x79da7c, 0x79da64}}, {{0x79db98, 0}, {0x79db90, 0x79db84}}),
        steps(field<&Options::windowSize>, {{0x79dae4, 0}, japanese}, {{0x79dbb4, 0}, english}),
        choices(field<&Options::lowResolutionMovies>, {{0x79db18, 0}, {0x79db10, 0x79db00}}, {{0x79dbdc, 0}, {0x79dbd0, 0x79dbc0}}),
        choices(field<&Options::processPriority>, {{0x79db48, 0}, {0x79db40, 0x79db30, 0x79db2c}},
                {{0x79dc0c, 0}, {0x79dc04, 0x79dbf4, 0x79dbec}}),
        choices(field<&Options::soundOutput>, {{0x79db74, 0}, {0x79db6c, 0x79db60}}, {{0x79dc20, 0}, {0x79db6c, 0x79db60}}),
    });
    return pages;
}

// ---- where the choices stand ----------------------------------------------------------------------------------------

namespace {

Cells evenly(int count, int width, int first) {
    Cells cells;
    cells.step = width;
    for (int i = 0; i < count; ++i) cells.touch.push_back({first + i * width, width});
    return cells;
}

}  // namespace

// The Japanese row is made first, 4 to the right of the names; the English ones begin where its first place does.
Cells choiceCells(int count) { return count > 0 ? evenly(count, kChoicesWidth / count, kNameWidth + 4) : Cells{}; }

Cells choiceCells(const std::vector<int>& textWidths) {
    int all = 0;
    for (const int width : textWidths) all += width;
    if (all <= 0) return choiceCells(static_cast<int>(textWidths.size()));
    Cells cells;
    int x = kNameWidth + 4;
    for (const int width : textWidths) {
        const int wide = width * kChoicesWidth / all;
        cells.touch.push_back({x, wide});
        x += wide;
    }
    cells.step = cells.touch.front().width;
    return cells;
}

Cells stepCells(int count, bool english) {
    if (count <= 0) return {};
    Cells cells;
    cells.step = (kChoicesWidth + ((kChoicesWidth - (count - 1) * (kChoicesWidth / count)) / 2 - 45) * 2) / count;
    cells.indent = (kChoicesWidth - (count - 1) * cells.step) / 2 + 4;
    // Around the ticks. The first and the last one of the Japanese row reach further.
    const int half = cells.step / 2;
    for (int i = 0; i < count; ++i) cells.touch.push_back({kNameWidth + cells.indent + i * cells.step - half, cells.step});
    if (!english) {
        cells.touch.front() = {kNameWidth - half, cells.indent + cells.step};
        if (count > 1) cells.touch.back().width = half + cells.step;
    }
    return cells;
}

Cells sliderCells(int count, bool english) {
    if (count <= 0) return {};
    Cells cells = evenly(count, kChoicesWidth / count, kNameWidth);
    if (!english && count > 1) cells.touch.back().width *= 2;
    return cells;
}

int moved(const RowSpec& row, int value, int direction) {
    value += (row.reversed ? -direction : direction) * row.step;
    const bool round = row.kind == RowKind::Choices || (row.kind == RowKind::Steps && row.wraps);
    if (value > row.most) return round ? 0 : row.most;
    if (value < 0) return round ? row.most : 0;
    return value;
}

}  // namespace nyan::luca::early_config
