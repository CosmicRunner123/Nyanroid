// Text on the screen: strings drawn with a font, text boxes, rows of key hints. The font is made up here, and the canvas only
// records. Where each character has to go was worked out by hand from the exes' arithmetic (notes: text.md 4.6, 8, 9 and
// framework.md 6.8).

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/text_object.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

// ---- the font ----

constexpr int kColumns = 16;

// Letters and digits are half as wide as the font is high, "i" and signs a third, everything Japanese is square and stands
// one pixel lower. Of the exes' kerning only one rule applies to the texts here: behind a letter comes one pixel more, of the
// font's size, unless another letter follows.
Bytes fontFile(int size) {
    Bytes out;
    const auto u16 = [&](size_t v) {
        out.push_back(static_cast<uint8_t>(v & 0xff));
        out.push_back(static_cast<uint8_t>(v >> 8));
    };
    std::vector<uint16_t> map(0x10000);
    Bytes numbers{0, 0, 0};  // of glyph 0, which no character has
    const auto add = [&](int first, int last, int shift, const std::function<int(int)>& width) {
        for (int c = first; c <= last; ++c) {
            map[static_cast<size_t>(c)] = static_cast<uint16_t>(numbers.size() / 3);
            numbers.push_back(0);
            numbers.push_back(static_cast<uint8_t>(width(c)));
            numbers.push_back(static_cast<uint8_t>(shift));
        }
    };
    add(0x21, 0x7e, 0, [&](int c) { return (c >= 'a' && c <= 'z' && c != 'i') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? size / 2 : size / 3; });
    add(0x2014, 0x2026, 1, [&](int) { return size; });
    add(0x3001, 0x3011, 1, [&](int) { return size; });
    add(0x3041, 0x30fe, 1, [&](int) { return size; });
    add(0x4e00, 0x4e1f, 1, [&](int) { return size; });
    u16(static_cast<size_t>(size));
    u16(static_cast<size_t>(size + 2));
    u16(kColumns);
    u16(numbers.size() / 3);
    out.insert(out.end(), numbers.begin(), numbers.end());
    for (uint16_t g : map) u16(g);
    return out;
}

// The number of a character's picture in it.
int glyphNumber(char16_t c) {
    if (c < 0x7f) return c - 0x21 + 1;
    if (c < 0x3000) return c - 0x2014 + 95;
    if (c < 0x3012) return c - 0x3001 + 114;
    if (c < 0x3100) return c - 0x3041 + 131;
    return c - 0x4e00 + 321;
}
float cellX(char16_t c, int size) { return static_cast<float>(glyphNumber(c) % kColumns * (size + 2)); }
float cellY(char16_t c, int size) { return static_cast<float>(glyphNumber(c) / kColumns * (size + 2)); }

// ---- what was drawn ----

struct Quad {
    float x, y, width, height, u, v, sourceWidth, sourceHeight;
    uint32_t color;  // of the top left corner
    uint32_t last = 0;  // of the bottom right one
};

bool near(float a, float b) { return std::fabs(a - b) < 1.0f / 256.0f; }

class Stage {
public:
    explicit Stage(LucaGame game, int width = 1280, int height = 720)
        : canvas(width, height, game == LucaGame::Cartagra ? DrawRules::cartagra() : DrawRules::kanon()) {
        services.game = game;
        services.width = width;
        services.height = height;
        services.canvas = &canvas;
        sheet.id = 7;
        sheet.width = 1024;
        sheet.height = 1024;
        sheet.format = kFormatAlpha;
        fonts = std::make_unique<FontStore>(services);
        TextFonts all;
        all.kern = fonts->fonts().kern;
        for (int size : {21, 27}) {
            const Bytes file = fontFile(size);
            for (TextFonts::List list : {TextFonts::kMain, TextFonts::kVertical, TextFonts::kChinese}) {
                TextFont font = TextFont::read(ByteSpan(file.data(), file.size()), size);
                font.sheet = &sheet;
                font.vertical = list == TextFonts::kVertical;
                all.add(list, std::move(font));
            }
        }
        fonts->use(std::move(all));
        services.fonts = fonts.get();
        canvas.beginPass(nullptr);
    }

    // The characters and pictures drawn since the last call.
    std::vector<Quad> drawn() {
        canvas.endPass();
        std::vector<Quad> out;
        for (const DrawPass& pass : canvas.takePasses()) {
            for (const DrawCommand& c : pass.commands) {
                if (c.kind != DrawCommand::Kind::Draw || c.pair == kPairFill || c.topology != Topology::Quads) continue;
                CHECK_EQ(vertexStride(shaderPair(c.pair).vertex), 24);
                for (uint32_t i = 0; i < c.count; ++i) {
                    TextureVertex v[4];
                    std::memcpy(v, pass.vertices.data() + c.offset + i * sizeof v, sizeof v);
                    const float w = sheet.width, h = sheet.height;
                    out.push_back({v[0].x, v[0].y, v[3].x - v[0].x, v[3].y - v[0].y, v[0].u * w, v[0].v * h, (v[3].u - v[0].u) * w,
                                   (v[3].v - v[0].v) * h, v[0].color, v[3].color});
                }
            }
        }
        canvas.beginPass(nullptr);
        return out;
    }

    const TextFont& font(int size) const { return *fonts->find(size); }

    Canvas canvas;
    Services services;
    Texture sheet;
    std::unique_ptr<FontStore> fonts;
};

// One character where the whole of its picture is shown.
Quad whole(char16_t c, int size, float x, float y, float scale = 1.0f, uint32_t color = 0xffffffff, int border = 0) {
    const float s = static_cast<float>(size), b = static_cast<float>(border);
    return {x, y, s * scale, s * scale, cellX(c, size) + b, cellY(c, size) + b, s, s, color, color};
}

void same(const char* what, const std::vector<Quad>& got, const std::vector<Quad>& expected) {
    bool ok = got.size() == expected.size();
    if (!ok) std::printf("%s: %zu quads, expected %zu\n", what, got.size(), expected.size());
    for (size_t i = 0; ok && i < got.size(); ++i) {
        const Quad &a = got[i], &b = expected[i];
        ok = near(a.x, b.x) && near(a.y, b.y) && near(a.width, b.width) && near(a.height, b.height) && near(a.u, b.u) && near(a.v, b.v) &&
             near(a.sourceWidth, b.sourceWidth) && near(a.sourceHeight, b.sourceHeight) && a.color == b.color && a.last == b.last;
        if (!ok)
            std::printf("%s, quad %zu: %g %g %g %g of %g %g %g %g in %08x..%08x, expected %g %g %g %g of %g %g %g %g in %08x..%08x\n", what, i,
                        double(a.x), double(a.y), double(a.width), double(a.height), double(a.u), double(a.v), double(a.sourceWidth),
                        double(a.sourceHeight), a.color, a.last, double(b.x), double(b.y), double(b.width), double(b.height), double(b.u),
                        double(b.v), double(b.sourceWidth), double(b.sourceHeight), b.color, b.last);
    }
    CHECK(ok);
}

// ---- plain strings ----

void strings() {
    Stage s(LucaGame::Kanon);
    FontStore& fonts = *s.fonts;
    const TextFont& f = s.font(21);
    for (int size : {21, 42}) {
        CHECK_EQ(fonts.fonts().kern(u'n', u'm', size, kTextJapanese), 0);
        CHECK_EQ(fonts.fonts().kern(u'm', u'\u3042', size, kTextJapanese), -1);
    }

    // Letters fill their cell, whatever their width is; Japanese stands one pixel lower.
    fonts.draw(f, 100, 50, 21, 0x80402010, u"nm\u3042");
    same("string", s.drawn(), {whole(u'n', 21, 100, 50, 1, 0x80402010), whole(u'm', 21, 110, 50, 1, 0x80402010), whole(u'\u3042', 21, 121, 51, 1, 0x80402010)});
    // Twice as large: the font's widths are scaled, but the pixel behind a letter is the one of the drawn size.
    fonts.draw(f, 100, 50, 42, 0xffffffff, u"nm\u3042");
    same("larger", s.drawn(), {whole(u'n', 21, 100, 50, 2), whole(u'm', 21, 120, 50, 2), whole(u'\u3042', 21, 141, 52, 2)});
    // Narrower than high: one column more of the picture, on the left.
    fonts.draw(f, 100, 50, StringLook::plain(42, 21, 0xffffffff), u"nm");
    same("wider", s.drawn(),
         {{98, 50, 44, 21, cellX(u'n', 21) - 1, cellY(u'n', 21), 22, 21, ~0u, ~0u}, {118, 50, 44, 21, cellX(u'm', 21) - 1, cellY(u'm', 21), 22, 21, ~0u, ~0u}});
    // ... but with four colours the column is taken from the right.
    StringLook four = StringLook::four(21, {0xff000001, 0xff000002, 0xff000003, 0xff000004});
    four.width = 42;
    fonts.draw(f, 100, 50, four, u"n");
    same("four colours", s.drawn(), {{98, 50, 44, 21, cellX(u'n', 21) - 1, cellY(u'n', 21), 21, 21, 0xff000001, 0xff000004}});
    // An opening bracket at the beginning: half a character to the left, in whole pixels.
    fonts.draw(f, 100, 50, 21, ~0u, u"\u300cn");
    same("bracket", s.drawn(), {whole(u'\u300c', 21, 90, 51), whole(u'n', 21, 111, 50)});
    // Two dashes: their soft ends in the middle are left out. (Not by the simplest of the functions.)
    const float dash = cellX(u'\u2015', 21), dashY = cellY(u'\u2015', 21);
    fonts.draw(f, 100, 50, StringLook::plain(21, ~0u), u"\u2015\u2015");
    same("dashes", s.drawn(), {{100, 51, 21, 21, dash + 1, dashY, 19, 21, ~0u, ~0u}, {121, 51, 21, 21, dash + 1, dashY, 20, 21, ~0u, ~0u}});
    fonts.draw(f, 100, 50, 21, ~0u, u"\u2015\u2015");
    same("dashes, simple", s.drawn(), {whole(u'\u2015', 21, 100, 51), whole(u'\u2015', 21, 121, 51)});
    // Spaces: 15 of 35 of the size, in English 9 of 33; or as wide as asked for. Spacing counts in the drawn size.
    fonts.draw(f, 100, 50, 21, ~0u, u" n");
    same("space", s.drawn(), {whole(u'n', 21, 109, 50)});
    StringLook spaced = StringLook::plain(42, ~0u);
    spaced.spaceWidth = 4;
    fonts.draw(f, 100, 50, spaced, u" n");
    same("own space", s.drawn(), {whole(u'n', 21, 108, 50, 2)});
    spaced.spacing = 3;
    fonts.draw(f, 100, 50, spaced, u"nm");
    same("spacing", s.drawn(), {whole(u'n', 21, 100, 50, 2), whole(u'm', 21, 123, 50, 2)});

    // The outline of 2: 24 copies of each character, the outer ones a quarter as strong and at most 0x3f.
    const uint32_t color = 0xc0102030, far = 0x30102030;
    fonts.drawOutline(f, 100, 50, StringLook::plain(21, color), u"n", 2);
    struct Copy {
        int x, y;
        bool near;
    };
    const Copy copies[] = {{-2, -2, false}, {0, -2, false}, {2, -2, false}, {-2, 0, false}, {2, 0, false}, {-2, 2, false}, {0, 2, false}, {2, 2, false},
                           {-2, -1, false}, {2, -1, false}, {-2, 1, false}, {2, 1, false}, {-1, -2, false}, {1, -2, false}, {-1, 2, false}, {1, 2, false},
                           {-1, -1, true},  {0, -1, true},  {1, -1, true},  {-1, 0, true}, {1, 0, true},   {-1, 1, true},  {0, 1, true},  {1, 1, true}};
    std::vector<Quad> outline;
    for (const Copy& c : copies) outline.push_back(whole(u'n', 21, 100.0f + static_cast<float>(c.x), 50.0f + static_cast<float>(c.y), 1, c.near ? color : far));
    same("outline", s.drawn(), outline);
    for (int reach : {3, 4}) {
        fonts.drawOutline(f, 100, 50, StringLook::plain(21, color), u"n", reach);
        CHECK_EQ(s.drawn().size(), reach == 3 ? 32u : 40u);
    }
    StringLook uneven = StringLook::plain(21, color);
    uneven.heavyRight = true;
    fonts.drawOutline(f, 100, 50, uneven, u"n", 2);
    CHECK_EQ(s.drawn().size(), 26u);

    // Widths: a bracket at the beginning and a stop at the end count half.
    CHECK_EQ(fonts.width(f, 21, u"\u300cn\u3002"), 21 + 10 + 1 + 21 - 10 - 10);
    CHECK_EQ(fonts.width(f, 42, u"\u300cn\u3002"), 42 + 20 + 2 + 42 - 21 - 21);
    CHECK_EQ(fonts.width(f, 21, u"nm", 3, 0), 26);
    CHECK_EQ(fonts.width(f, 21, u"n m", 0, 4), 10 + 1 + 4 + 10);
    CHECK_EQ(fonts.width(f, 21, u"n m", kTextJapanese), 10 + 1 + 9 + 10);
    CHECK_EQ(fonts.width(f, 21, u"n m", kTextEnglish), 10 + 1 + 5 + 10);
    CHECK_EQ(fonts.width(f, 21, u""), 0);
    fonts.drawCentred(f, 100, 50, 21, ~0u, u"nm");
    same("centred", s.drawn(), {whole(u'n', 21, 90, 50), whole(u'm', 21, 100, 50)});

    // Without its picture a font still takes its room.
    TextFont bare = f;
    bare.sheet = nullptr;
    fonts.draw(bare, 100, 50, 21, ~0u, u"nm");
    CHECK(s.drawn().empty());
    CHECK_EQ(fonts.width(bare, 21, u"nm"), 20);
    // An empty string and one that ends early.
    fonts.draw(f, 100, 50, 21, ~0u, u"");
    fonts.draw(f, 100, 50, 21, ~0u, std::u16string_view(u"n\0m", 3));
    CHECK_EQ(s.drawn().size(), 1u);
}

void exeDifferences() {
    // The picture one pixel further inside its cell: CARTAGRA.exe, AIR.exe.
    for (LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Air, LucaGame::Lunaria}) {
        const bool inner = game == LucaGame::Cartagra || game == LucaGame::Air;
        Stage s(game);
        s.fonts->draw(s.font(21), 100, 50, 21, ~0u, u"n");
        same("cell", s.drawn(), {whole(u'n', 21, 100, 50, 1, ~0u, inner ? 1 : 0)});
        // U+00A0 is a space to all but Kanon.exe, where it is a character the font lacks: a square.
        CHECK_EQ(s.fonts->width(s.font(21), 21, u"n\u00a0n"), 10 + 1 + (game == LucaGame::Kanon ? 21 : 9) + 10);
        // ... and a dash of the other kind joins the one before it only in CARTAGRA.exe, which has a rule for its texts.
        CHECK_EQ(s.fonts->rules().emDashJoins, game == LucaGame::Cartagra);
    }
}

// ---- text boxes ----

std::unique_ptr<Text> textBox(Stage& s, int lines = 3) {
    auto t = std::make_unique<Text>(s.services);
    t->create(400, lines, 0);
    t->baseSize = 21;
    t->x = 100;
    t->y = 200;
    return t;
}

void boxes() {
    Stage s(LucaGame::Kanon);
    auto t = textBox(s);
    t->setRawText(u"nm");
    t->setRawText(u"\u3042");
    CHECK_EQ(t->lineCount, 2);
    t->draw(255);
    // The second line stands a line and the spacing (4) lower.
    same("two lines", s.drawn(), {whole(u'n', 21, 100, 200), whole(u'm', 21, 110, 200), whole(u'\u3042', 21, 100, 226)});
    CHECK(t->box().x == 100.0f && t->box().y == 200.0f && t->box().height == 46.0f);
    CHECK_EQ(t->lineTop(1), 225);
    t->lineTop(-1);  // a line that isn't there may be asked for (the log does while its lines are made)
    t->lineTop(100000);
    CHECK_EQ(t->lineEnd(0), 120);
    CHECK_EQ(t->lineWidth(0), 20);
    CHECK_EQ(t->textHeight(), 48);  // two pixels more than the lines have
    CHECK(t->lineAt(0.0f) == 0.0f && t->lineAt(12.5f) == 0.5f && t->lineAt(25.0f) == 1.0f && t->lineAt(50.0f) == -1.0f);
    t->height = 47;
    CHECK_EQ(t->firstLineToFit(), 0);
    t->height = 46;  // a box they fill to the last pixel is too small
    CHECK_EQ(t->firstLineToFit(), 1);
    t->height = 0;

    // Half of the strength is in the alpha of the characters.
    t->draw(128);
    CHECK_EQ(s.drawn()[0].color, 0x80ffffffu);
    t->draw(0);
    CHECK(s.drawn().empty());
    // The gradient of a line is multiplied with the colour of the characters.
    t->line(1).corners = {0xffffffff, 0xff00ff00, 0xff0000ff, 0x80808080};
    t->draw(255);
    CHECK_EQ(s.drawn()[2].last, 0x80808080u);
    t->line(1).corners.fill(~0u);

    // Every line in the middle.
    t->centred = true;
    t->draw(255);
    same("centred lines", s.drawn(), {whole(u'n', 21, 290, 200), whole(u'm', 21, 300, 200), whole(u'\u3042', 21, 289, 226)});
    t->centred = false;

    // Scrolled by a line and a half: whole pixels, and what is above the box is left out from the first line on.
    t->setRawText(u"o");
    t->scroll.put(0.5f);
    t->draw(255);
    same("half a line", s.drawn(), {whole(u'n', 21, 100, 187), whole(u'm', 21, 110, 187), whole(u'\u3042', 21, 100, 213), whole(u'o', 21, 100, 237)});
    t->scroll.put(1.0f);
    t->draw(255);
    same("one line", s.drawn(), {whole(u'\u3042', 21, 100, 201), whole(u'o', 21, 100, 225)});
    CHECK(t->drawnScroll() == 1.0f);
    CHECK(t->scrollPixels() == 25.0f);
    t->scroll.put(0.0f);

    // Lines that end above the clip are not drawn at all: the first one ends at 221.
    t->clip[1] = 222;
    t->draw(255);
    CHECK_EQ(s.drawn().size(), 2u);
    t->clip[1] = 0;

    // Only the lines that begin inside the box: the third one begins at 50.
    t->height = 51;
    t->draw(255);
    CHECK_EQ(s.drawn().size(), 4u);
    t->height = 50;
    t->draw(255);
    CHECK_EQ(s.drawn().size(), 3u);

    // A text that waits is laid out by the next drawing.
    auto waiting = textBox(s);
    waiting->queued = true;
    waiting->setRawText(u"nm");
    CHECK_EQ(waiting->lineCount, 0);
    waiting->draw(255);
    CHECK_EQ(waiting->lineCount, 1);
    CHECK_EQ(s.drawn().size(), 2u);
    waiting->scroll.glide(1.0f, 8);
    waiting->clear();
    // A cleared text holds its first line, whatever moved it.
    CHECK(waiting->drawnScroll() == -1.0f);
    CHECK_EQ(waiting->scroll.state, static_cast<int>(Fader<float>::Holding));
    CHECK(!waiting->scroll.busy());
    waiting->draw(255);
    CHECK(s.drawn().empty());
}

void styles() {
    Stage s(LucaGame::Kanon);
    auto t = textBox(s);
    t->setRawText(u"n");
    const auto count = [&](int8_t style, int size) {
        auto other = textBox(s);
        other->baseSize = size;
        other->setRawText(u"n");
        other->setStyle(style, 0xff000000);
        other->draw(255);
        return s.drawn().size();
    };
    // The copies behind a character: the outer rings only from size 24 on.
    CHECK_EQ(count(Text::kPlain, 21), 1u);
    CHECK_EQ(count(Text::kOutline, 21), 17u);
    CHECK_EQ(count(Text::kOutline, 27), 25u);
    CHECK_EQ(count(Text::kWideOutline, 21), 25u);
    CHECK_EQ(count(Text::kWideOutline, 27), 33u);
    CHECK_EQ(count(Text::kWiderOutline, 27), 41u);
    CHECK_EQ(count(Text::kShadow, 21), 12u);
    CHECK_EQ(count(Text::kSoftShadow, 21), 6u);
    CHECK_EQ(count(Text::kGlow, 21), 9u);

    // The outline: 170 = 255 / 1.5; the copies further out have 255 (1 - sin((255 - 127) pi / 510)) = 74, where 127 is
    // 255 (1 - sin(21 pi / 126)) and 21 comes from 170.
    t->setStyle(Text::kOutline, 0xff203040);
    t->draw(255);
    const uint32_t far = 0x4a203040, close = 0xaa203040;
    std::vector<Quad> expected;
    const auto copy = [&](float dx, float dy, uint32_t color) { expected.push_back(whole(u'n', 21, 100 + dx, 200 + dy, 1, color)); };
    copy(-2, -1, far), copy(2, -1, far), copy(-2, 1, far), copy(2, 1, far), copy(-1, -2, far), copy(1, -2, far), copy(-1, 2, far), copy(1, 2, far);
    copy(-1, -1, close), copy(0, -1, close), copy(1, -1, close), copy(-1, 0, close), copy(1, 0, close), copy(-1, 1, close), copy(0, 1, close), copy(1, 1, close);
    copy(0, 0, ~0u);
    same("outline", s.drawn(), expected);

    // The window's shadow: alpha 63 / 1.65 * 255 / 111 = 87, the weak copies 87 / 2.9 = 29, the last one (5 + 76) & 0xff = 81.
    t->setShadow(0x40, 0x30, 0x20);
    t->draw(255);
    expected.clear();
    const uint32_t dark = 0x57203040, weak = 0x1d203040;
    const auto shade = [&](float dx, float dy, uint32_t color) { copy(2 + dx, 2 + dy, color); };
    shade(1, 1, weak), shade(0, 1, dark), shade(-1, 0, dark), shade(2, 0, weak), shade(0, 2, weak), shade(2, 2, weak);
    shade(0, -2, dark), shade(-3, 0, dark), shade(-4, 0, dark), shade(-2, -3, dark), shade(0, 0, 0x51203040);
    copy(0, 0, ~0u);
    same("shadow", s.drawn(), expected);

    // Two styles are left out while the game hurries.
    t->setStyle(Text::kSoftShadow, 0xff000000);
    bool skipping = true;
    s.fonts->skips = [&] { return skipping; };
    t->draw(255);
    CHECK_EQ(s.drawn().size(), 1u);
    skipping = false;
    t->draw(255);
    CHECK_EQ(s.drawn().size(), 6u);

    // A colour laid over the line.
    t->setStyle(Text::kPlain, 0);
    t->line(0).tint = 0x80ff0000;
    t->draw(255);
    CHECK_EQ(s.drawn()[0].color, 0xffff7f7fu);
}

// CARTAGRA.exe's vertical text: the box's right top corner, lines from right to left.
void vertical() {
    Stage s(LucaGame::Cartagra);
    auto t = std::make_unique<Text>(s.services);
    t->create(400, 2, 0);
    t->family = 1;
    t->baseSize = 21;
    t->x = 500;
    t->y = 100;
    t->setRawText(u"\u4e00\u4e01");
    t->setRawText(u"\u4e02");
    t->draw(255);
    // The picture's shift goes to the left here.
    same("vertical", s.drawn(),
         {whole(u'\u4e00', 21, 478, 100, 1, ~0u, 1), whole(u'\u4e01', 21, 478, 121, 1, ~0u, 1), whole(u'\u4e02', 21, 453, 100, 1, ~0u, 1)});
    CHECK(t->box().x == 454.0f && t->box().y == 100.0f && t->box().width == 46.0f && t->box().height == 42.0f);
}

void languages() {
    using Texts = std::array<std::u16string, kMostLanguages>;
    CHECK_EQ(languageWithText(Texts{u"a", u"b", u"c"}, 2), 2);
    CHECK_EQ(languageWithText(Texts{u"a", u"b", u""}, 2), 1);  // English for Chinese
    CHECK_EQ(languageWithText(Texts{u"a", u"", u""}, 2), 0);
    CHECK_EQ(languageWithText(Texts{u"", u"", u"c"}, 0), 2);
    CHECK_EQ(languageWithText(Texts{u"", u"b", u"c"}, 0), 1);

    Stage s(LucaGame::Kanon);
    LanguageTexts t(s.services);
    for (int l = 0; l < 3; ++l) {
        t[l].create(400, 3, 0);
        t[l].baseSize = 21;
        t[l].x = 100;
        t[l].y = 200;
    }
    t.setTexts({u"n", u"nm", u"nmo"});
    for (int l = 0; l < 3; ++l) {
        s.fonts->setLanguage(l);
        t.draw(255);
        CHECK_EQ(s.drawn().size(), static_cast<size_t>(l + 1));
    }
}

// ---- rows of key hints. (Their drawing needs the shared pictures, parts.hpp; here only what can be asked.) ----

// LITBUS_WIN32.exe: half a character between the hints, 8 behind the picture and 4 behind the text; the end is told 6 short.
void earlyHints() {
    Stage s(LucaGame::LittleBusters);
    GuideButtons left(s.services);
    left.setUp(GuideButtons::kLeft);
    CHECK(left.place.y.value() == 720.0f - 28.0f);
    CHECK_EQ(left.extent(0), 6 + 5 - 6);
    left.add(1, bit(Key::Delete), u"");
    CHECK_EQ(left.extent(0), 5 + 12 + 31 + 12);
    left.add(2, bit(Key::Up), u"");
    CHECK_EQ(left.extent(0), 5 + 12 + 31 + 12 + 12 + 24 + 12);
    CHECK_EQ(left.extent(1), 5 + 10 + 31 + 12 + 10 + 24 + 12);
    GuideButtons right(s.services);
    right.setUp(GuideButtons::kRight);
    right.add(1, bit(Key::Cancel), u"");
    CHECK_EQ(right.extent(0), 1274 + 7 - 12 - (22 + 12) - 6);
}

void hints() {
    earlyHints();
    Stage s(LucaGame::Kanon);
    // Right: ends at 1280 - 6; each hint is its picture, 8, its text and 12 on both sides, 4 between them. F1 is 22 wide, and
    // Up counts 24 here, though its picture is 22 wide, too.
    GuideButtons right(s.services);
    right.setUp(GuideButtons::kRight);
    CHECK_EQ(right.extent(), 1274);
    right.add(1, bit(Key::F1), u"nm");
    CHECK_EQ(right.extent(), 1274 - (22 + 8 + 26 + 24));
    right.add(2, bit(Key::Up), u"\u3042");
    CHECK_EQ(right.extent(), 1274 - (22 + 8 + 26 + 24) - 4 - (24 + 8 + 27 + 24));
    CHECK(right.place.y.value() == 720.0f - 41.0f);

    GuideButtons left(s.services);
    left.setUp(GuideButtons::kLeft);
    left.add(1, bits(Key::Left, Key::Right), GuideButtons::Texts{u"nm", u"n", u""});
    CHECK_EQ(left.extent(0), 6 + 22 + 22 + 8 + 26 + 24);
    CHECK_EQ(left.extent(1), 6 + 22 + 22 + 8 + 13 + 24);
    CHECK_EQ(left.extent(2), left.extent(1));
    // A width that was given, and a picture for two keys with "/" (a third of the size) between them.
    left.add(2, 0, u"nm", 0, 0, {50, 60, 70});
    CHECK_EQ(left.extent(1), 6 + 22 + 22 + 8 + 13 + 24 + 4 + 60 + 24);
    GuideButtons pair(s.services);
    pair.setUp(GuideButtons::kLeft);
    pair.add(1, bits(Key::PadY, Key::Cancel), u"nm");
    CHECK_EQ(pair.extent(), 6 + 22 + 8 + 22 + 9 + 26 + 24);
    // Text that begins with a lenticular bracket: half a character less and half of the 8 more.
    GuideButtons marked(s.services);
    marked.setUp(GuideButtons::kLeft);
    marked.add(1, bit(Key::F1), u"\u3010n\u3011m");
    CHECK_EQ(marked.extent(), 6 + static_cast<int>(22 + 8 + 27 - 13 + 13 + 1 + 27 + 13 - 13.5f) + 4 + 24);
    // The hook: another width.
    GuideButtons::widthHook() = [](const GuideButtons&, const TextFont& font, int language, const GuideButtons::Texts&, bool&) {
        return language == 1 ? font.size * 2 : 0;
    };
    CHECK_EQ(marked.extent(1), 6 + static_cast<int>(22 + 8 + 54 - 13.5f) + 4 + 24);
    GuideButtons::widthHook() = nullptr;
    // One text is the Japanese one; the other languages have none of their own.
    int seen = 0;
    GuideButtons::widthHook() = [&seen](const GuideButtons&, const TextFont&, int, const GuideButtons::Texts& texts, bool&) {
        seen += texts[0] == u"m" && texts[1].empty() && texts[2].empty();
        return 0;
    };
    GuideButtons single(s.services);
    single.add(4, bit(Key::F1), u"m");
    single.extent(1);
    CHECK_EQ(seen, 1);
    single.setSkipText(u"n");
    single.extent(1);
    CHECK_EQ(seen, 1);
    single.setSkipText(u"m");
    single.extent(1);
    CHECK_EQ(seen, 2);
    GuideButtons::widthHook() = nullptr;

    // F5 to F8 have pictures only in Kanon.exe; 24 is the room for none.
    for (LucaGame game : {LucaGame::Kanon, LucaGame::Air}) {
        Stage other(game);
        GuideButtons row(other.services);
        row.setUp(GuideButtons::kLeft);
        row.add(1, bit(Key::F5), u"nm");
        CHECK_EQ(row.extent(), 6 + (game == LucaGame::Kanon ? 22 : 24) + 8 + 26 + 24);
    }
    // The larger games.
    Stage large(LucaGame::Lunaria, 1920, 1080);
    GuideButtons row(large.services);
    row.setUp(GuideButtons::kLeft);
    CHECK(row.place.y.value() == 1080.0f - 58.0f && row.place.x.value() == 9.0f);

    CHECK(right.has(2) && !right.has(3) && right.usable(1) && !right.pressed(1));
    right.setState(1, GuideButtons::kGrey);
    CHECK(!right.usable(1));
    right.setSkipText(u"n");  // there is none here
    CHECK_EQ(right.extent(), 1274 - (22 + 8 + 26 + 24) - 4 - (24 + 8 + 27 + 24));
    right.unlink();
    CHECK(right.empty());
}

// Taking a face uses up what is held, even when it is the face there was.
void faceTakesInput() {
    Stage s(LucaGame::Kanon);
    Input input(InputRules::kanon(), 1280, 720);
    TouchAreas areas;
    InputFrame frame;
    frame.messageAreas = &areas;
    const auto run = [&] {
        frame.now += 1000.0 / 60.0;
        input.readMouse(frame);
        input.readKeysAndTouch(frame);
    };
    s.services.input = &input;
    FontStore none(s.services);  // no fonts, so the face never changes
    for (int i = 0; i < 2; ++i) {
        input.keys.setKey(1, bit(Key::Decide), true);
        input.pointers.touchDown(1, 300, 300);
        run();
        CHECK(input.keys.isHeld(bit(Key::Decide)) && !input.pointers[0].used);
        none.setFace(0);
        CHECK(!input.keys.isHeld(bit(Key::Decide)) && input.pointers[0].used);
        CHECK(input.keys.used == bit(Key::Decide));
        input.keys.setKey(1, bit(Key::Decide), false);
        input.pointers.touchUp(1);
        run(), run(), run();
        CHECK(input.keys.used == 0);
    }
}

}  // namespace

void textObjectTests() {
    strings();
    faceTakesInput();
    exeDifferences();
    boxes();
    styles();
    vertical();
    languages();
    hints();
}

}  // namespace luca_tests
