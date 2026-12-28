// The shared small pictures: finding their names in an exe, the cells of boxes, plain shapes, pad buttons, the sign's
// animation. The exe is made up here; the expected places and colours were worked out by hand from the exes' arithmetic
// (notes: ui.md 2).

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/tasks/options_menu.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

class MemoryFile final : public RandomAccessFile {
public:
    explicit MemoryFile(Bytes data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > data_.size() || length > data_.size() - offset) fail("Read past the end");
        if (length) std::memcpy(dst, data_.data() + offset, length);
    }

private:
    Bytes data_;
};

// An exe with nothing but strings in its .rdata.
std::shared_ptr<const ExeImage> exeWith(const std::vector<std::string>& strings) {
    Bytes text;
    for (const std::string& s : strings) {
        text.insert(text.end(), s.begin(), s.end());
        do text.push_back(0);
        while (text.size() % 8 != 0);
    }
    Bytes out(0x400);
    const auto put = [&](size_t at, uint64_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) out[at + static_cast<size_t>(i)] = static_cast<uint8_t>(value >> 8 * i);
    };
    const auto name = [&](size_t at, std::string_view s) { std::memcpy(out.data() + at, s.data(), s.size()); };
    name(0, "MZ");
    put(0x3c, 0x40, 4);
    name(0x40, "PE");
    put(0x44, 0x8664, 2);
    put(0x46, 1, 2);
    put(0x54, 240, 2);
    put(0x56, 0x22, 2);
    put(0x58, 0x20b, 2);
    put(0x58 + 24, 0x140000000, 8);
    put(0x58 + 108, 16, 4);
    const size_t section = 0x58 + 240;
    name(section, ".rdata");
    put(section + 8, text.size(), 4);
    put(section + 12, 0x1000, 4);
    put(section + 16, text.size(), 4);
    put(section + 20, 0x400, 4);
    out.insert(out.end(), text.begin(), text.end());
    return std::make_shared<const ExeImage>(std::make_shared<MemoryFile>(std::move(out)), "game.exe");
}

const std::vector<std::string> kNames = {"PARTS/other",     "PARTS/mark",      "PARTS/box%03d",   "PARTS/tab",      "PARTS/sign_%d%s", "PARTS/pad",
                                         "PARTS/keys_1280", "PARTS/keys_1920", "PARTS/dark_1280", "PARTS/dark_1920", "something",       "PARTS/digits%03d"};

void namesTests() {
    const PartsNames wide = readPartsNames(*exeWith(kNames), 1920), narrow = readPartsNames(*exeWith(kNames), 1280);
    CHECK_EQ(wide.cursor, "PARTS/mark");
    CHECK_EQ(wide.frame, "PARTS/box%03d");
    CHECK_EQ(wide.tabFrame, "PARTS/tab");
    CHECK_EQ(wide.indicator, "PARTS/sign_%d%s");
    CHECK_EQ(wide.padSheet, "PARTS/pad");
    CHECK_EQ(wide.keySheet[0], "PARTS/keys_1920");
    CHECK_EQ(wide.keySheet[1], "PARTS/dark_1920");
    CHECK_EQ(wide.number, "PARTS/digits%03d");
    CHECK_EQ(narrow.keySheet[0], "PARTS/keys_1280");
    CHECK_EQ(narrow.keySheet[1], "PARTS/dark_1280");

    // Without the black keys.
    std::vector<std::string> fewer = kNames;
    fewer.erase(fewer.begin() + 8, fewer.begin() + 10);
    const PartsNames one = readPartsNames(*exeWith(fewer), 1920);
    CHECK_EQ(one.keySheet[0], "PARTS/keys_1920");
    CHECK(one.keySheet[1].empty());
    CHECK_EQ(one.number, "PARTS/digits%03d");

    CHECK(throws([] { readPartsNames(*exeWith({"PARTS/mark", "nothing"}), 1280); }));
    CHECK(throws([] { readPartsNames(*exeWith({}), 1280); }));
}

// The older set: LITBUS_WIN32.exe.
void earlyPartsTests() {
    std::vector<std::string> names;
    for (int i = 0; i < 17; ++i) names.push_back("PARTS/p" + std::to_string(i));
    const PartsNames n = readEarlyPartsNames(*exeWith(names));
    CHECK_EQ(n.windows[3], "PARTS/p3");
    CHECK_EQ(n.cursor, "PARTS/p4");
    CHECK_EQ(n.buttons[1], "PARTS/p6");
    CHECK_EQ(n.frames[4], "PARTS/p11");
    CHECK_EQ(n.tabFrame, "PARTS/p12");
    CHECK_EQ(n.keySheet[0], "PARTS/p15");
    CHECK(n.frame.empty() && n.number.empty() && n.keySheet[1].empty());
    names.pop_back();
    CHECK(throws([&] { readEarlyPartsNames(*exeWith(names)); }));

    // A box of 100 x 50 at 10, 20 in style 2, moved by 0.75: the first cell at (int)(0.75 + 10 - 4), cells of 6, 97 and 6.
    const std::array<uint32_t, 4> c{1, 2, 3, 4};
    Parts::Pieces p = Parts::earlyFramePieces(Parts::EarlyFrame::Round4, 2, 10.0f, 20.0f, 100, 50, c, 0.75f, 0.0f);
    CHECK((p[0] == Parts::Piece{{1, 1, 1, 1}, 6, 16, 6, 6, 32, 0, 6, 6}));
    CHECK((p[1] == Parts::Piece{{1, 2, 1, 2}, 12, 16, 97, 6, 38, 0, 4, 6}));
    CHECK((p[4] == Parts::Piece{{1, 2, 3, 4}, 12, 22, 97, 47, 38, 6, 4, 4}));
    CHECK((p[5] == Parts::Piece{{2, 2, 4, 4}, 109, 22, 6, 47, 42, 6, 6, 4}));
    CHECK((p[8] == Parts::Piece{{4, 4, 4, 4}, 109, 69, 6, 6, 42, 10, 6, 6}));
    // Too low a box has one row in its middle, but one narrower than its corners goes back to the left.
    p = Parts::earlyFramePieces(Parts::EarlyFrame::Round16, 0, 0, 0, 4, 4, c, 0, 0);
    CHECK(p[4].h == 1.0f && p[4].w == -8.0f && p[5].x == 0.0f);
    p = Parts::earlyFramePieces(Parts::EarlyFrame::LongRow, 0, 100, 0, 4, 61, c, 0, 0);
    CHECK(p[0].x == 90.0f && p[0].y == -5.0f && p[4].w == 1110.0f && p[4].h == 50.0f);
    p = Parts::earlyFramePieces(Parts::EarlyFrame::Window, 0, 100, 0, 200, 122, c, 0, 0);
    CHECK(p[0].x == 80.0f && p[0].y == -8.0f && p[4].w == 204.0f && p[4].h == 100.0f);
}

// The faces beside the rows of voices: the exe's name and the table's are the same whatever the case of their ASCII letters.
void voiceFacesTests() {
    OptionsPagesRules rules;
    rules.faces = {{0x1000, 0, -1}, {0x1008, 7, 5}};
    rules.otherFace = 9;
    VoiceTable table;
    table.characters = {{{"dog"}}, {{"Ann"}}, {{"CAT"}}, {{"dot"}}};
    std::vector<VoiceRow> rows(4);
    for (int i = 0; i < 4; ++i) rows[static_cast<size_t>(i)].character = i;
    const auto exe = exeWith({"Dog", "cat"});
    int met = 0;
    const auto columns = [&] {
        std::vector<int> out;
        for (const auto& cut : optionsVoiceFaces(rules, *exe, table, rows, [&](int) { return met; }, false, 10, 10)) out.push_back(cut.x / 10);
        return out;
    };
    CHECK(columns() == (std::vector<int>{0, 9, 5, 9}));
    met = 1;
    CHECK(columns() == (std::vector<int>{0, 9, 2, 9}));
}

using Piece = Parts::Piece;
bool same(const Piece& p, std::array<float, 8> v) {
    return p.x == v[0] && p.y == v[1] && p.w == v[2] && p.h == v[3] && p.u == v[4] && p.v == v[5] && p.sw == v[6] && p.sh == v[7];
}

void frameTests() {
    // Which picture: the same size, or the next smaller one.
    CHECK_EQ(Parts::frameIndex(0), 0);
    CHECK_EQ(Parts::frameIndex(1), 0);
    CHECK_EQ(Parts::frameIndex(8), 5);
    CHECK_EQ(Parts::frameIndex(11), 5);
    CHECK_EQ(Parts::frameIndex(300), 25);

    // Corners of 8: the cells of 6, 4 and 6 are twice as large, a style is 32 wide, the box reaches 4 beyond the rectangle.
    const uint32_t c = 0x80112233;
    Parts::Pieces p = Parts::framePieces(8, 100.0f, 50.0f, 200.0f, 80.0f, 1, c, 0.0f, 0.0f);
    CHECK(same(p[0], {96, 46, 12, 12, 32, 0, 12, 12}));
    CHECK(same(p[1], {108, 46, 184, 12, 44, 0, 8, 12}));
    CHECK(same(p[2], {292, 46, 12, 12, 52, 0, 12, 12}));
    CHECK(same(p[3], {96, 58, 12, 64, 32, 12, 12, 8}));
    CHECK(same(p[4], {108, 58, 184, 64, 44, 12, 8, 8}));
    CHECK(same(p[8], {292, 122, 12, 12, 52, 20, 12, 12}));
    for (const Piece& q : p) CHECK(q.color == (std::array<uint32_t, 4>{c, c, c, c}));

    // Places are cut to whole pixels, toward 0, after the picture's own place was added.
    p = Parts::framePieces(8, 0.0f, 0.0f, 200.5f, 80.0f, 0, c, 1.75f, -2.75f);
    CHECK_EQ(p[0].x, -2.0f);  // -4 + 1.75
    CHECK_EQ(p[0].y, -6.0f);  // -4 - 2.75
    CHECK_EQ(p[1].w, 184.0f);

    // 5 has no picture: that for 4 with its own cells, but the middle and the border are 5's (1.25 times 8, cut 2.5).
    p = Parts::framePieces(5, 10.0f, 10.0f, 100.0f, 100.0f, 2, c, 0.0f, 0.0f);
    CHECK(same(p[0], {8, 8, 6, 6, 32, 0, 6, 6}));
    CHECK(same(p[4], {14, 14, 90, 90, 38, 6, 4, 4}));
    // A missing picture's place is taken by a smaller one: its own cells, in the box of the radius asked for. With one
    // colour that is what the exe does for a size it has no picture for; with four it would halve the cells.
    CHECK(Parts::framePieces(5, 10.0f, 10.0f, 100.0f, 100.0f, 2, c, 0.0f, 0.0f, 4) == p);
    CHECK(Parts::framePieces(5, 10.0f, 10.0f, 100.0f, 100.0f, 2, {c, c, c, c}, 0.0f, 0.0f, 4)[0].sw == 6.0f);
    CHECK(Parts::framePieces(5, 10.0f, 10.0f, 100.0f, 100.0f, 2, {c, c, c, c}, 0.0f, 0.0f)[0].sw == 0.0f);
    // Too small for its corners: no middle.
    p = Parts::framePieces(8, 0.0f, 0.0f, 10.0f, 10.0f, 0, c, 0.0f, 0.0f);
    CHECK_EQ(p[4].w, 0.0f);
    CHECK_EQ(p[8].x, 8.0f);

    // Two colours: 48 high with corners of 12, so the inner lines are at 1/4 and 3/4.
    p = Parts::framePieces(8, 0.0f, 0.0f, 100.0f, 40.0f, 0, 0xff008040, 0x7fff0040, 0.0f, 0.0f);
    const uint32_t upper = 0xdf3f6040, lower = 0x9fbf2040;
    CHECK(p[0].color == (std::array<uint32_t, 4>{0xff008040, 0xff008040, upper, upper}));
    CHECK(p[4].color == (std::array<uint32_t, 4>{upper, upper, lower, lower}));
    CHECK(p[8].color == (std::array<uint32_t, 4>{lower, lower, 0x7fff0040, 0x7fff0040}));

    // Four colours, 48 by 48: the inner columns are mixed from the two outer ones.
    p = Parts::framePieces(8, 0.0f, 0.0f, 40.0f, 40.0f, 0, {0xff000000, 0xff000080, 0xff008000, 0xff800000}, 0.0f, 0.0f);
    CHECK(p[0].color == (std::array<uint32_t, 4>{0xff000000, 0xff000020, 0xff002000, 0xff081818}));
    CHECK_EQ(p[2].color[1], 0xff000080u);
    CHECK_EQ(p[6].color[2], 0xff008000u);
    CHECK_EQ(p[8].color[3], 0xff800000u);
    // For a size without a picture this one alone takes cells half as large: 9 has those of 8, halved.
    p = Parts::framePieces(9, 10.0f, 10.0f, 100.0f, 100.0f, 0, {c, c, c, c}, 0.0f, 0.0f);
    CHECK(same(p[0], {6, 6, 6, 6, 0, 0, 6, 6}));
    p = Parts::framePieces(9, 10.0f, 10.0f, 100.0f, 100.0f, 0, c, 0.0f, 0.0f);
    CHECK(same(p[0], {6, 6, 12, 12, 0, 0, 12, 12}));

    // A window's frame, 2 beyond the rectangle.
    std::array<Parts::Cell, 9> cells;
    for (size_t i = 0; i < 9; ++i) cells[i] = {static_cast<int16_t>(20 * (i % 3)), static_cast<int16_t>(10 * (i / 3)), 20, 10};
    p = Parts::windowPieces(cells, 2, 100, 100, 200, 50, 0x40, 0.5f, 0.25f);
    CHECK(same(p[0], {98, 98.25f, 20, 10, 0, 0, 20, 10}));
    CHECK(same(p[4], {118, 108.25f, 164, 34, 20, 10, 20, 10}));
    CHECK(same(p[8], {282, 142.25f, 20, 10, 40, 20, 20, 10}));
    CHECK_EQ(p[0].color[0], 0x40ffffffu);
    CHECK_EQ(Parts::windowPieces(cells, 0, 0, 0, 1, 1, 400, 0, 0)[4].color[0], 0xffffffffu);
}

struct Shapes {
    std::vector<FillVertex> points;
    Topology topology = Topology::Quads;
    uint32_t count = 0;
    size_t draws = 0;
};
Shapes take(Canvas& canvas) {
    canvas.endPass();
    Shapes out;
    for (const DrawPass& pass : canvas.takePasses()) {
        for (const DrawCommand& c : pass.commands) {
            if (c.kind != DrawCommand::Kind::Draw) continue;
            ++out.draws;
            out.topology = c.topology;
            out.count = c.count;
            const size_t n = c.count * (c.topology == Topology::Lines ? 2 : 4);
            for (size_t i = 0; i < n; ++i) {
                FillVertex v;
                std::memcpy(&v, pass.vertices.data() + c.offset + i * sizeof v, sizeof v);
                out.points.push_back(v);
            }
        }
    }
    canvas.beginPass(nullptr);
    return out;
}

void shapeTests() {
    Canvas canvas(1280, 720, DrawRules::kanon());
    Services s;
    s.width = 1280;
    s.height = 720;
    s.canvas = &canvas;
    s.exe = exeWith(kNames);
    Parts parts(s, partsRulesFor(LucaGame::Kanon));
    canvas.beginPass(nullptr);
    canvas.setOrigin({true, 5, 7, 0, 0});

    parts.outline(10, 20, 30, 40, 0xff010203);
    Shapes got = take(canvas);
    CHECK_EQ(got.count, 4u);
    CHECK(got.topology == Topology::Lines);
    CHECK_EQ(got.points[0].x, 15.5f);
    CHECK_EQ(got.points[0].y, 27.5f);
    CHECK_EQ(got.points[1].x, 44.5f);
    CHECK_EQ(got.points[3].y, 66.5f);
    CHECK_EQ(got.points[7].y, 26.5f);  // the last line goes one further

    // A ball: 32 rows from above and from below, no box between.
    parts.ball(32, 100, 200, 64, 10, 0xff010203);
    got = take(canvas);
    CHECK_EQ(got.draws, 1u);
    CHECK_EQ(got.count, 64u);
    CHECK_EQ(got.points[0].x, 137.0f);  // 100 + 32 + 5, without width
    CHECK_EQ(got.points[1].x, 137.0f);
    CHECK_EQ(got.points[0].y, 208.0f);
    CHECK_EQ(got.points[2].y, 271.0f);
    CHECK_EQ(got.points[127].y, 240.0f);
    CHECK(got.points[127].x > 168.98f && got.points[127].x < 169.0f);  // the root of 1023 behind the middle
    // Wider and higher than that there is a box, too.
    parts.ball(32, 100, 200, 100, 80, 0xff010203);
    CHECK_EQ(take(canvas).draws, 2u);

    {
        Parts::Rectangles many(canvas, 2);
        many.add(1, 2, 3, 4, 0xff000001);
        many.add(10, 20, 30, 40, {1, 2, 3, 4});
        many.add(0, 0, 1, 1, 5);  // no room
    }
    got = take(canvas);
    CHECK_EQ(got.draws, 1u);
    CHECK_EQ(got.count, 2u);
    CHECK_EQ(got.points[3].x, 9.0f);
    CHECK_EQ(got.points[3].y, 13.0f);
    CHECK_EQ(got.points[6].color, 3u);
    CHECK_EQ(got.points[6].x, 15.0f);
    CHECK_EQ(got.points[6].y, 67.0f);

    // Radius 0 with style 1 is a plain box, and what can't be seen isn't drawn.
    parts.frame(0, 1, 1, 10, 10, 1, 0xff000000);
    CHECK_EQ(take(canvas).draws, 1u);
    parts.frame(0, 1, 1, 10, 10, 1, 0x00ffffff);
    parts.frame(8, 1, 1, 10, 10, 1, 0x00ffffff, 0x00ffffff);
    CHECK_EQ(take(canvas).draws, 0u);
}

void padTests() {
    Services s;
    s.exe = exeWith(kNames);
    Parts kanon(s, partsRulesFor(LucaGame::Kanon)), cartagra(s, partsRulesFor(LucaGame::Cartagra)), loopers(s, partsRulesFor(LucaGame::Loopers));
    CHECK(!kanon.padPresent());
    CHECK_EQ(kanon.padButton(bit(Key::Decide)), 0);
    kanon.setPad(PadKind::XboxOne);
    cartagra.setPad(PadKind::XboxOne);
    CHECK(kanon.padPresent());
    // Steam's numbers for an Xbox One controller: A 114, B 115, X 116, Y 117, menu 120, view 121, left 140, right 141.
    const std::pair<Key, int> buttons[] = {{Key::Decide, 114}, {Key::Cancel, 115}, {Key::X, 115},   {Key::PadX, 116}, {Key::W, 116},
                                           {Key::Delete, 116}, {Key::PadY, 117},   {Key::F1, 117},  {Key::Tab, 117},  {Key::D, 117},
                                           {Key::S, 120},      {Key::A, 121},      {Key::Left, 140}, {Key::Right, 141}, {Key::Space, 0}};
    // A key's cell on the sheet for a screen 1920 wide; whole numbers, cut off.
    CHECK((Parts::keyCell({289, 1, 31, 22}, 1280) == Parts::Cell{289, 1, 31, 22}));
    CHECK((Parts::keyCell({289, 1, 31, 22}, 1920) == Parts::Cell{433, 1, 46, 33}));
    for (const auto& [key, number] : buttons) {
        CHECK_EQ(kanon.padButton(bit(key)), number);
        CHECK_EQ(cartagra.padButton(bit(key)), number);
    }
    CHECK_EQ(kanon.padButton(bit(Key::Unnamed)), 116);
    CHECK_EQ(cartagra.padButton(bit(Key::Unnamed)), 114);
    CHECK_EQ(kanon.padButton(bit(Key::Decide) | bit(Key::Cancel)), 0);  // two keys are none it knows

    // Two pictures of the PlayStation 4 stand off, in Kanon.exe only.
    kanon.setPad(PadKind::Ps4);
    cartagra.setPad(PadKind::Ps4);
    CHECK_EQ(kanon.padKeyShift(bit(Key::S)).x, -3);
    CHECK_EQ(kanon.padKeyShift(bit(Key::A)).y, -2);
    CHECK_EQ(kanon.padKeyShift(bit(Key::Decide)).x, 0);
    CHECK_EQ(cartagra.padKeyShift(bit(Key::S)).x, 0);

    loopers.setPad(PadKind::Ps5);  // it has no such pictures
    CHECK(!loopers.padPresent());
}

void indicatorTests() {
    // Backwards from 3 to 0, a cell every 120 ms, the first at once.
    Parts::Indicator i;
    i.cellWidth = 10;
    i.cellHeight = 6;
    i.first = i.now = 3;
    i.last = 0;
    i.step(1000.0);
    CHECK_EQ(i.now, 2);
    i.step(1119.0);
    CHECK_EQ(i.now, 2);
    i.step(1120.0);
    CHECK_EQ(i.now, 1);
    i.step(1300.0);
    i.step(1500.0);
    CHECK_EQ(i.now, 3);
    i.step(1300.0);  // the time went back: that counts, too
    CHECK_EQ(i.now, 2);

    Parts::Indicator up;
    up.first = 8;
    up.last = 11;
    up.now = 11;
    up.step(1.0);
    CHECK_EQ(up.now, 8);
}

}  // namespace

void partsTests() {
    earlyPartsTests();
    namesTests();
    voiceFacesTests();
    frameTests();
    shapeTests();
    padTests();
    indicatorTests();
}

}  // namespace luca_tests
