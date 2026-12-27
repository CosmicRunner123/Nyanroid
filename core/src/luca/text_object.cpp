#include "nyan/luca/text_object.hpp"

#include "nyan/luca/script_vm.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

namespace {

constexpr float kUpright = std::numeric_limits<float>::quiet_NaN();

// How alpha is bent for outlines and shadows (Kanon.exe 0x140b9dac0 and 0x140b9d6c0, both filled by 0x140161b80; the exe
// leaves entry 255 alone).
struct Curves {
    std::array<float, 256> soft{}, hard{};

    Curves() {
        const float pi = 3.1415927410125732f;
        for (int i = 0; i < 255; ++i) {
            soft[static_cast<size_t>(i)] = 1.0f - std::fabs(std::cos(static_cast<float>(0xff - i - 0xc0) * pi / 126.0f));
            hard[static_cast<size_t>(i)] = 1.0f - std::fabs(std::cos(static_cast<float>(0xff - i) * pi / 510.0f));
        }
    }
};
const Curves& curves() {
    static const Curves c;
    return c;
}

uint32_t withAlpha(uint32_t color, uint32_t alpha) { return alpha << 24 | (color & 0xffffff); }
uint32_t dimmed(uint32_t color, uint32_t by) { return withAlpha(color, (color >> 24) * by / 0xff); }
uint32_t dimmedAtMost(uint32_t color, uint32_t by) { return withAlpha(color, std::min((color >> 24) * by / 0xff, 0xffu)); }
// A box with round corners, 0x1400969a0 (CARTAGRA.exe 0x1400eebd0, LUNARiA.exe 0x140096730, AIR.exe 0x140097040).
void roundBox(Services& services, int radius, float x, float y, float w, float h, int style, uint32_t color) {
    services.parts->frame(radius, x, y, w, h, style, color);
}

// Lays `over` on a colour, by its alpha. Kanon.exe 0x14017b580.
uint32_t tinted(uint32_t color, uint32_t over) {
    const uint32_t a = over >> 24, rest = (0xff - a) * (color >> 24) / 0xff, sum = rest + a;
    if (sum == 0) return color;
    uint32_t r = sum << 24;
    for (int s = 0; s < 24; s += 8) r |= std::min(((over >> s & 0xff) * a + (color >> s & 0xff) * rest) / sum, 0xffu) << s;
    return r;
}

uint32_t colourOf(const TextLine& line, const TextGlyph& glyph) {
    const int entry = glyph.marks & TextGlyph::kPalette;
    if (entry == 0 || line.palette == nullptr) return glyph.colour;
    const uint32_t p = line.palette[entry];
    return withAlpha(p, (p >> 24) * (glyph.colour >> 24) / 0xff);
}

bool hasRuby(const TextGlyph* glyphs, int count) {
    return std::any_of(glyphs, glyphs + std::max(count, 0), [](const TextGlyph& g) { return g.ruby != 0; });
}

// Quotation marks that stand at the top of a larger character beside them.
bool isHangingQuote(char16_t c) { return c == 0x300c || c == 0x8177 || c == 0x275d || c == 0x275e; }

// The characters Shift-JIS has at 0x8250 to 0x8491: full-width digits but 0, full-width letters, kana, Greek, Cyrillic.
// (Kanon.exe and CARTAGRA.exe look the code up.)
bool fillsCell(char16_t c) {
    constexpr std::array<std::array<char16_t, 2>, 12> ranges = {{{0x391, 0x3a1}, {0x3a3, 0x3a9}, {0x3b1, 0x3c1}, {0x3c3, 0x3c9},
        {0x401, 0x401}, {0x410, 0x44f}, {0x451, 0x451}, {0x3041, 0x3093}, {0x30a1, 0x30f6}, {0xff11, 0xff19}, {0xff21, 0xff3a},
        {0xff41, 0xff5a}}};
    return std::any_of(ranges.begin(), ranges.end(), [c](const auto& r) { return c >= r[0] && c <= r[1]; });
}

size_t glyphOf(const TextFont& font, char16_t c) { return c < font.glyphs.size() ? font.glyphs[c] : 0; }
int numberOf(const std::vector<int8_t>& numbers, size_t glyph) { return glyph < numbers.size() ? numbers[glyph] : 0; }
int advanceOf(const TextFont& font, char16_t c) {
    const int a = numberOf(font.advance, glyphOf(font, c));
    return a != 0 ? a : font.size;
}

int visibleWidth(const TextLine& line) { return line.forcedWidth != 0 ? line.forcedWidth : line.width; }

// Line i from the oldest, also behind the last one that is written: the exes look there too.
const TextLine& placeOf(const TextLayout& text, int i) {
    static const TextLine none;
    const std::vector<TextLine>& ring = text.ring();
    return ring.empty() ? none : ring[static_cast<size_t>(std::max(text.ringStart + i, 0)) % ring.size()];
}

bool ask(const std::function<bool()>& question) { return question && question(); }

}  // namespace

// ---- The box ----

Text::Text(Services& services) : TextLayout(services.fonts->fonts(), services.fonts->defaults), services_(services) {
    clip = {0, 0, static_cast<int16_t>(services.width), static_cast<int16_t>(services.height)};
}

Text::~Text() = default;

void Text::create(int boxWidth, int lines, int capacity, int visibleLines) {
    scrollToTop();
    TextLayout::create(boxWidth, lines, capacity, visibleLines);
    if (services_.tasks != nullptr && !linked() && !noAutoLink && services_.tasks->current() != nullptr) services_.tasks->link(*this);
}

void Text::clear() {
    scrollToTop();
    TextLayout::clear();
}

// In Kanon.exe 0x140162d40 (CARTAGRA.exe 0x1401c04c0, which also forgets a fall that waits): the scrolling holds 0, but its
// time goes on. (What waits to be laid out, see `queued`, is not touched.)
void Text::scrollToTop() {
    scroll.put(0.0f);
    if (services_.motionRules.newFadesDropKeep) scroll.forgetFall();
    drawnScroll_ = -1.0f;
}

void Text::unlink() {
    clear();
    TextLayout::create(0, 0, 0, 0);
    colour = baseColour;
    separateName = false;
    for (TextIcons& i : icons) i = {};
    ObjectLink::unlink();
}

// With the names and values the text's own fields ask for. The head of Kanon.exe 0x140173dc0.
std::u16string Text::filled(std::u16string_view text) const {
    TextFill fill = services_.fonts->fill;
    fill.rules = services_.fonts->defaults.rules;
    fill.language = language == kTextDefaultLanguage ? static_cast<int>(services_.language) : language;
    fill.nameColour = nameColour;
    fill.nameInBrackets = nameInBrackets;
    if (values) {
        fill.variable = [vm = values](int number, int of) { return vm->strings.get(number, of); };
        fill.value = [vm = values](std::u16string_view expression) { return vm->evaluate(expression); };
    }
    return fillText(text, fill);
}

int Text::setText(std::u16string_view text, int more) {
    if (text.empty()) return lineCount;
    if (queued) {
        queue_.push_back({std::u16string(text), false});
        return 1;
    }
    if (scrolls) more = written ? 1 : 0;
    return layout(filled(text), more);
}

int Text::setRawText(std::u16string_view text, int more) {
    if (queued) {
        queue_.push_back({std::u16string(text), true});
        return 1;
    }
    return layout(text, more);
}

void Text::layoutQueued() {
    if (!queued) return;
    const std::vector<Queued> waiting = std::exchange(queue_, {});
    for (const Queued& q : waiting) layout(q.raw ? q.text : filled(q.text), -1);
    if (scrolls && !waiting.empty() && textHeight() > height) scroll.put(static_cast<float>(firstLineToFit()));
}

void Text::setStyle(int8_t style, uint32_t colour, int16_t ownShadow) {
    const auto set = [&](TextLine& l) {
        l.style = style;
        l.styleColour = colour;
        l.ownShadow = ownShadow;
    };
    if (separateName) set(nameLine);
    for (const TextLine& l : ring()) set(const_cast<TextLine&>(l));
}

void Text::setShadow(uint8_t red, uint8_t green, uint8_t blue) {
    setStyle(kShadow, 0xff000000u | static_cast<uint32_t>(blue) << 16 | static_cast<uint32_t>(green) << 8 | red);
}

void Text::setLinePalette(int number, int entry) {
    const TextLine& l = line(number);
    TextGlyph* g = const_cast<TextGlyph*>(glyphs(l));
    for (int i = 0; g != nullptr && i < l.glyphs; ++i)
        g[i].marks = static_cast<uint8_t>((g[i].marks & ~TextGlyph::kPalette) | (entry & TextGlyph::kPalette));
}

void Text::setLineAlpha(int number, uint8_t alpha) {
    TextLine& l = line(number);
    TextGlyph* g = const_cast<TextGlyph*>(glyphs(l));
    if (g == nullptr) return;
    l.alpha = alpha;
    for (int i = 0; i < l.glyphs; ++i) g[i].colour = withAlpha(g[i].colour, alpha);
}

// ---- Questions ----

// Kanon.exe 0x14016fff0: any place of the store may be asked for, also one that holds no line (the log asks for line -1 while
// its lines are still being made, and doesn't use the answer).
int Text::lineTop(int number) const {
    int place = ringStart + number;
    if (place >= maxLines) place -= maxLines;
    const int at = place >= 0 && static_cast<size_t>(place) < ring().size() ? ring()[static_cast<size_t>(place)].y : 0;
    return static_cast<int>(static_cast<float>(at + y) - scrollPixels());
}

int Text::lineEnd(int number) const {
    if (number < 0 || number >= lineCount) return 0;
    const TextLine& l = line(number);
    const TextGlyph* g = glyphs(l);
    if (g == nullptr || l.glyphs < 1) return l.x;
    return g[l.glyphs - 1].x + g[l.glyphs - 1].width + l.x;
}

int Text::lineWidth(int number) const { return number < 0 || number >= lineCount ? 0 : visibleWidth(line(number)); }

int Text::lineHeightOf(int number) const { return number < 0 || number >= lineCount ? 0 : lineHeight(line(number)); }

int Text::lineUser(int number, int n) const {
    return number < 0 || number >= lineCount || n < 0 || n > 3 ? 0 : line(number).user[static_cast<size_t>(n)];
}

int Text::textHeight() const {
    int count = lineCount;
    if (count == 0) return 0;
    if (boxLines != 0 && boxLines < count) count = boxLines;
    int sum = 0, spacing = 0;
    for (int i = 0; i < count; ++i) {
        const TextLine& l = ring()[static_cast<size_t>(i)];  // (the exe does not begin at the oldest line)
        sum += spacing + lineHeight(l);
        spacing = l.spacing;
    }
    return sum + 2;
}

int Text::bottom() const {
    if (lineCount < 1) return 0;
    const TextLine& l = line(lineCount - 1);
    return l.y + lineHeight(l);
}

int Text::visibleGlyphs(const TextLine& l) const {
    const TextGlyph* g = glyphs(l);
    int n = 0;
    for (int i = 0; g != nullptr && i < l.glyphs; ++i)
        n += g[i].ruby == 0 && g[i].ch != 0x20 && g[i].ch != 0x3000 && (l.lowLineBlank == 0 || g[i].ch != 0xff3f);
    return n;
}

std::u16string Text::lineText(const TextLine& l) const {
    const TextGlyph* g = glyphs(l);
    std::u16string text;
    for (int i = 0; g != nullptr && i < l.glyphs; ++i)
        if (g[i].ruby == 0) text += g[i].ch;
    return text;
}

float Text::scrollPixels() const {
    if (ring().empty()) return 0.0f;
    const float at = scroll.value();
    float whole = 0.0f;
    const float part = std::modf(at, &whole);
    const TextLine& l = placeOf(*this, static_cast<int>(at));
    return static_cast<float>(l.y) + part * static_cast<float>(lineHeight(l) + l.spacing);
}

float Text::lineAt(float at) const {
    for (int i = 0; i < lineCount; ++i) {
        const TextLine& l = line(i);
        const int slot = static_cast<int>(&l - ring().data());
        const float top = static_cast<float>(l.y), half = static_cast<float>(l.spacing) * 0.5f;
        const float before = slot != 0 ? static_cast<float>(ring()[static_cast<size_t>(slot - 1)].spacing) * 0.5f : half;
        const float tall = static_cast<float>(lineHeight(l)) + half + before;
        if (at >= top && tall + top > at) return (at - top) / tall + static_cast<float>(i);
    }
    return -1.0f;
}

int Text::firstLineToFit(int extra) const {
    const int count = boxLines < 1 ? lineCount : boxLines;
    const int room = height != 0 ? height : (baseSize + lineSpacing) * count - lineSpacing;
    int sum = 0, spacing = 0;
    for (int i = lineCount - 1; i >= 0; --i) {
        const TextLine& l = line(i);
        sum += spacing + lineHeight(l);
        if (sum + extra >= room) return i + 1;
        spacing = l.spacing;
    }
    return 0;
}

void Text::scrollTo(float at) {
    for (int i = 0; i < lineCount; ++i) {
        const TextLine& l = line(i);
        const int tall = lineHeight(l) + l.spacing;
        if (static_cast<float>(l.y + tall) > at) {
            scroll.glide((at - static_cast<float>(l.y)) / static_cast<float>(tall) + static_cast<float>(i), 0);
            return;
        }
    }
}

// ---- Drawing the box ----

void Text::draw(int alpha) {
    if (queued) layoutQueued();
    box_ = {};
    scroll.step(services_.motion, services_.motionRules);
    drawBox(alpha);
}

void Text::drawBox(int alpha, bool lively) {
    if (services_.fonts->rules().vertical && family == 1)
        drawVertical(alpha, lively);
    else
        drawHorizontal(alpha, lively);
}

void Text::drawHorizontal(int alpha, bool lively) {
    Canvas& canvas = *services_.canvas;
    int lines = boxLines < 1 ? lineCount : boxLines;
    int boxHeight = height;
    if (boxHeight == 0)
        boxHeight = (baseSize + lineSpacing) * lines - lineSpacing;
    else
        lines = (lineSpacing + boxHeight) / (baseSize + lineSpacing);

    int top = y;
    if (verticalAlign >= 0) {
        int tall = verticalLines < 1 ? 0 : verticalLines * baseSize + (verticalLines - 1) * lineSpacing;
        if (tall == 0) tall = textHeight();
        if (tall < boxHeight) top += verticalAlign == 1 ? (boxHeight - tall) / 2 : verticalAlign == 2 ? boxHeight - tall : 0;
    }

    const int depth = canvas.depth();
    barTouch_ = thumb_ = {};
    if (bar.shown != 0 && services_.fonts->rules().barBehindText) {
        drawScrollBar(alpha, boxHeight, top);
        canvas.setDepth(depth);
    }
    const Canvas::Origin& origin = canvas.origin();
    if (lineCount > 0 && !ring().empty()) {
        float whole = 0.0f;
        const float part = std::modf(scroll.value(), &whole);
        const int from = static_cast<int>(scroll.value());
        const TextLine& first = placeOf(*this, from);
        const float down = -part * static_cast<float>(lineHeight(first) + first.spacing);
        if (onScroll) onScroll(*this, from, boxHeight, lines);
        const float firstY = static_cast<float>(first.y);
        float used = down - firstY;
        for (int i = from; (used + 0.0f < static_cast<float>(boxHeight) || boxHeight == 0) && i < lineCount; ++i) {
            TextLine& l = line(i);
            const int w = l.glyphs == 0 && services_.fonts->rules().emptyLineHasNoWidth ? 0 : visibleWidth(l);
            int left = shiftX + x;
            if (centred)
                left += (width - w) / 2;
            else if (l.align == 1 && fullScreen)
                left = (services_.width - w) / 2 + shiftX;
            else if (l.align == 1 && width - w >= 0)
                left += (width - w) / 2;
            l.x = static_cast<int16_t>(left);
            l.top = static_cast<float>(shiftY) + ((static_cast<float>(top) + down) - firstY);
            const float onScreen = static_cast<float>(static_cast<int>(l.top) + l.y) + (origin.task ? origin.y : 0.0f);
            if (static_cast<float>(lineHeight(l)) + onScreen >= static_cast<float>(clip[1]) && onScreen < static_cast<float>(services_.height))
                drawLineOf(l, alpha, lively, false);
            used += static_cast<float>(lineHeight(l) + l.spacing);
        }
        box_ = {static_cast<float>(x), static_cast<float>(top), static_cast<float>(widest), static_cast<float>(boxHeight)};
        if (height == 0) box_.height = static_cast<float>((baseSize + lineSpacing) * (boxLines < 1 ? lineCount : boxLines) - lineSpacing);
    }
    canvas.flushGlyphs();
    drawnScroll_ = scroll.value();
    if (bar.shown != 0 && !services_.fonts->rules().barBehindText) drawScrollBar(alpha, boxHeight, top);
    canvas.setDepth(depth);
}

// The second half of Kanon.exe 0x140170a30.
void Text::drawScrollBar(int alpha, int boxHeight, int boxTop) {
    Canvas& canvas = *services_.canvas;
    const int from = bar.firstLine == -1 ? firstLineToFit() : bar.firstLine;
    const float fromY = static_cast<float>(placeOf(*this, from).y);
    int tall = bottom();
    // (Here the exe takes the line at that place of the ring, not counted from the oldest.)
    if (from != 0 && !ring().empty()) tall += ring()[static_cast<size_t>(from) % ring().size()].y;
    if (bar.shown == 3) tall = (baseSize + lineSpacing) * maxLines;
    if (boxHeight >= tall) return;
    if (!bar.keepDepth) canvas.setDepth(1);

    const int screen = services_.width;
    const int wide = bar.width != 0 ? bar.width : screen * 20 / 1280;
    const int16_t track = static_cast<int16_t>(bar.height != 0 ? bar.height : boxHeight);
    int16_t thumb = static_cast<int16_t>(static_cast<int>(static_cast<float>(track) / static_cast<float>(tall) * static_cast<float>(track)));
    thumb = std::min(thumb, track);
    if (thumb < screen * 22 / 1280) thumb = static_cast<int16_t>(screen * 22 / 1280);
    if (from == 0) return;

    const float at = scrollPixels();
    const float free = static_cast<float>(track - thumb);
    const float offset = fromY == 0.0f || fromY < at ? free : free * at / fromY;
    const int16_t left = static_cast<int16_t>((bar.atScreenEdge ? screen - wide : x + width) + bar.x);
    const int16_t top = static_cast<int16_t>(boxTop + bar.y);
    if (bar.shown == 1) {
        canvas.fillRectAtTask(static_cast<float>(left + (wide - 4) / 2), static_cast<float>(top + 4), 4.0f, static_cast<float>(track - 8),
                              dimmed(bar.groove, static_cast<uint32_t>(alpha)), kModeNormal);
    } else if (bar.shown > 0 && drawBar) {
        int a = alpha;
        float w = static_cast<float>(wide);
        drawBar(*this, a, w);
    } else if (bar.shown > 0) {
        const uint32_t none = bar.groove & 0xffffff, some = withAlpha(none, static_cast<uint32_t>(alpha * 0x40 / 0xff));
        const float half = static_cast<float>(wide / 2);
        canvas.fillRectAtTask(left, top, half, track, {some, none, some, none}, bar.inverted != 0 ? kModeAdd + 1 : kModeAdd);
        canvas.fillRectAtTask(static_cast<float>(left + wide / 2), top, half, track, {none, some, none, some},
                              bar.inverted != 0 ? kModeAdd : kModeAdd + 1);
    }

    const int radius = bar.radius != 0 ? bar.radius : screen == 1280 ? 4 : 8;
    const float px = static_cast<float>(left), py = static_cast<float>(top) + offset;
    const float w = static_cast<float>(wide - 1), h = static_cast<float>(thumb - 1);
    const uint32_t a = static_cast<uint32_t>(alpha);
    roundBox(services_, radius, px + 1.0f, py + 1.0f, w, h, 1, dimmed(bar.thumb, a));
    roundBox(services_, radius, px + 1.0f, py + 1.0f, w, h, 2, withAlpha(0xffffff, std::min(static_cast<uint32_t>(alpha * bar.shine / 0xff), 0xffu)));
    if (bar.edge >> 24 != 0) roundBox(services_, radius, px + 1.0f, py + 1.0f, w, h, 6, dimmedAtMost(bar.edge, a));
    thumb_ = {px, py, static_cast<float>(wide), static_cast<float>(thumb)};
    const float s = static_cast<float>(screen);
    barTouch_ = {px - bar.touchX * 0.5f * s / 1280.0f, static_cast<float>(top) - bar.touchY * 0.5f * s / 1280.0f,
                 s * bar.touchX / 1280.0f + static_cast<float>(wide), s * bar.touchY / 1280.0f + static_cast<float>(track)};
}

// CARTAGRA.exe 0x14002a960. The box's right top corner is at x, y; `width` is the length of a line downwards, `height` the
// width of all lines, which go from right to left.
void Text::drawVertical(int alpha, bool lively) {
    Canvas& canvas = *services_.canvas;
    const int lines = boxLines < 1 ? lineCount : boxLines;
    const int across = height != 0 ? height : (baseSize + lineSpacing) * lines - lineSpacing;
    if (lineCount < 1 || ring().empty()) return;
    const Canvas::Origin& origin = canvas.origin();
    float whole = 0.0f;
    const float at = scroll.value(), part = std::modf(at, &whole);
    const int from = static_cast<int>(at);
    const TextLine& first = placeOf(*this, from);
    const float off = static_cast<float>(lineHeight(first) + first.spacing) * -part;
    float used = off - static_cast<float>(first.y);
    const float right = static_cast<float>(x) + off - static_cast<float>(first.y) - static_cast<float>(lineHeight(first));
    for (int i = from; (used < static_cast<float>(across) || across == 0) && i < lineCount; ++i) {
        TextLine& l = line(i);
        const int w = l.glyphs == 0 ? 0 : visibleWidth(l);
        int down = y;
        if (centred)
            down += (width - w) / 2;
        else if (l.align == 1 && fullScreen)
            down = (services_.height - w) / 2;
        else if (l.align == 1 && width - w >= 0)
            down += (width - w) / 2;
        l.x = static_cast<int16_t>(static_cast<int>(right));
        l.top = static_cast<float>(down);
        const float left = static_cast<float>(l.x - (l.family == 1 ? l.y : 0)) + (origin.task ? origin.x : 0.0f);
        if (left + static_cast<float>(lineHeight(l)) >= static_cast<float>(clip[0]) && left < static_cast<float>(services_.width))
            drawLineOf(l, alpha, lively, true);
        used += static_cast<float>(lineHeight(l) + l.spacing);
    }
    canvas.flushGlyphs();
    box_ = {static_cast<float>(x - across), static_cast<float>(y), static_cast<float>(across), static_cast<float>(widest)};
    drawnScroll_ = at;
}

// ---- Drawing a line ----

struct Text::Pen {
    TextLine& line;
    const TextGlyph* first;
    int count;      // glyphs of the line
    int index = 0;  // of the one drawn
    int alpha = 0, strength = 0;
    bool lively = true, vertical = false;
    int top = 0;
    const TextFont* font = nullptr;
    // Two digits side by side in vertical text: where the second begins, and the width of both.
    int pairX = 0, pairWidth = 0;
    // Where the character goes and what of the font's picture it is.
    float x = 0, y = 0, width = 0, height = 0, u = 0, v = 0, sourceWidth = 0, sourceHeight = 0, slant = kUpright;

    const TextGlyph& glyph() const { return first[index]; }
};

void Text::drawLine(TextLine& l, int alpha, bool lively) {
    drawLineOf(l, alpha, lively, services_.fonts->rules().vertical && l.family == 1);
}

void Text::drawLineOf(TextLine& l, int alpha, bool lively, bool vertical) {
    const TextGlyph* g = glyphs(l);
    const int n = l.glyphs;
    if (g == nullptr || l.width == 0 || n == 0 || alpha == 0) return;
    const FontStore& store = *services_.fonts;
    const TextDrawRules& rules = store.rules();

    Pen pen{l, g, n};
    pen.alpha = std::abs(alpha);
    pen.lively = lively;
    pen.vertical = vertical;
    const bool outline = l.style == kOutline || l.style == kWideOutline || (l.style == kWiderOutline && !vertical);
    if (outline && alpha >= 0)
        pen.strength = static_cast<int>(static_cast<float>(alpha * alpha * alpha / 0xfe01 * alpha / 0xff) / 1.5f);
    else if (outline)
        pen.strength = static_cast<int>((1.0f - std::fabs(std::cos(static_cast<float>(alpha + 0xff) * 3.1415927410125732f / 510.0f))) * 255.0f / 1.5f);
    else if (l.style == kShadow || l.style == kSoftShadow || l.style == 4)
        pen.strength = pen.alpha / 4;
    pen.top = static_cast<int>(l.top);
    if (hasRuby(g, n)) pen.top += l.rubyFull ? l.rubyHeight : l.rubyHalf != 0 && !l.nameBeside ? l.rubyHeight / 2 : 0;

    const auto fontFor = [&](int family, const TextGlyph& c, bool withCharacter) {
        return store.fonts().find(family, c.size, withCharacter ? static_cast<int>(c.ch) : -1, l.language);
    };
    bool underlined = false;
    for (int i = 0; i < n; ++i) {
        const TextGlyph& c = g[i];
        underlined = underlined || c.underline != 0;
        if (c.colour >> 24 == 0) continue;
        pen.index = i;
        if (c.source > 0) {
            paintIcon(pen);
            continue;
        }
        if (c.ch == 0x20 || c.ch == 0x3000 || (l.lowLineBlank != 0 && c.ch == 0xff3f)) continue;
        const TextFont* f = l.font;
        if (vertical) {
            if (l.verticalFont != nullptr && glyphOf(*l.verticalFont, c.ch) != 0) f = l.verticalFont;
            if (f == nullptr) f = fontFor(c.style & TextGlyph::kSideways ? 0 : l.family, c, true);
        } else {
            if (c.ruby != 0 && l.rubyFont != nullptr) f = l.rubyFont;
            if (f == nullptr) f = fontFor(0, c, rules.fontByCharacter || l.language == kTextChinese);
        }
        if (f == nullptr) continue;
        pen.font = f;
        if (vertical)
            placeBelow(pen);
        else
            placeUpright(pen);
        paint(pen);
    }
    if (underlined) underline(l, pen.alpha, pen.top, vertical);
}

void Text::placeUpright(Pen& p) {
    const TextLine& l = p.line;
    const TextGlyph& g = p.glyph();
    const TextFont& f = *p.font;
    const int border = services_.fonts->rules().innerCell ? 1 : 0;
    const float shift = services_.fonts->sceneShift != nullptr ? *services_.fonts->sceneShift : 0.0f;
    const int index = static_cast<int>(glyphOf(f, g.ch)), em = f.size;
    const int cellX = f.columns != 0 ? index % f.columns * f.cell : 0, cellY = f.columns != 0 ? index / f.columns * f.cell : 0;
    const float room = static_cast<float>(l.height - l.above);

    p.u = static_cast<float>(static_cast<uint8_t>(g.crop) + cellX + border);
    p.v = static_cast<float>(cellY + border);
    p.sourceWidth = static_cast<float>(g.srcWidth);
    p.width = static_cast<float>(g.width);
    p.sourceHeight = static_cast<float>(em);
    p.height = static_cast<float>(g.size * em) / static_cast<float>(em);
    p.x = static_cast<float>(g.x + l.x);
    const float base = static_cast<float>(l.above + l.y + p.top) + shift;
    p.slant = g.style & TextGlyph::kItalic ? static_cast<float>(l.height) + base : kUpright;
    // What takes a whole cell is drawn with the whole cell, whatever its advance says.
    if (fillsCell(g.ch) && p.width == p.sourceWidth && p.sourceWidth == static_cast<float>(advanceOf(f, g.ch))) p.sourceWidth = p.width = p.sourceHeight;
    if (g.ch < 0x100 && p.sourceWidth == p.width && p.width != static_cast<float>(em))
        p.sourceWidth = p.width = static_cast<float>(em - static_cast<uint8_t>(g.crop));

    if (g.ruby == 0) {
        p.y = base + (static_cast<float>(numberOf(f.shift, static_cast<size_t>(index)) * g.size) / static_cast<float>(em) + (room - p.height));
    } else {
        const TextGlyph* under = &g;  // what it stands above
        while (under < p.first + p.count && under->ruby != 0) ++under;
        const TextFont* bf = l.font;
        const int size = under < p.first + p.count ? under->size : 0;
        if (bf == nullptr)
            bf = services_.fonts->fonts().find(under < p.first + p.count && under->source < 0 ? -under->source : 0, size, -1, l.language);
        const int e = bf != nullptr ? bf->size : 1;
        p.y = ((room - static_cast<float>(size * e) / static_cast<float>(e)) + base) - static_cast<float>(l.rubyHeight);
    }
    if (static_cast<float>(em) < p.sourceWidth) {
        p.sourceWidth = static_cast<float>(em);
        p.width = static_cast<float>(g.size);
    }
    if (g.raise != 0 && g.ruby == 0) {
        const bool lower = static_cast<float>(l.height) > p.height;
        if (g.raise == TextGlyph::kRaiseTop) {
            if (lower) p.y = static_cast<float>(l.y + l.above + p.top);
        } else if (g.raise == TextGlyph::kRaiseMiddle) {
            if (lower) p.y = static_cast<float>(l.above + (l.height - g.height + 1) / 2 + l.y + p.top);
        } else {
            p.y += static_cast<float>(g.raise);
        }
    }
    if (isHangingQuote(g.ch)) {
        const int beside = p.index < p.count - 1 ? (&g)[1].height : p.index > 0 ? (&g)[-1].height : 0;
        if (beside > g.height) p.y = static_cast<float>(l.above + l.y + p.top) + shift;
    }
}

// CARTAGRA.exe 0x140023a40. The lines were laid out along x as always; here that goes down the screen.
void Text::placeBelow(Pen& p) {
    const TextLine& l = p.line;
    const TextGlyph& g = p.glyph();
    const TextFont& f = *p.font;
    const float shift = services_.fonts->sceneShift != nullptr ? *services_.fonts->sceneShift : 0.0f;
    const int index = static_cast<int>(glyphOf(f, g.ch)), em = f.size, size = g.size;
    const int cellX = f.columns != 0 ? index % f.columns * f.cell : 0, cellY = f.columns != 0 ? index / f.columns * f.cell : 0;
    const int crop = static_cast<uint8_t>(g.crop);
    const float e = static_cast<float>(em);
    const float left = static_cast<float>(l.x - l.y + l.above) + shift;

    // The width of a digit or mark that stands beside another one. Spaces are as wide as the player's language has them.
    const auto wide = [&](char16_t c, bool spaces) {
        if (c == 0xa0 || (spaces && c == 0x20)) return (services_.fonts->fonts().language & ~2) == 0 ? em * 15 / 35 : em * 9 / 33;
        return advanceOf(f, c);
    };

    p.u = static_cast<float>(cellX + 1);
    p.v = static_cast<float>(cellY + 1 + crop);
    p.y = static_cast<float>(g.x + p.top);
    p.x = left;
    p.sourceHeight = static_cast<float>(g.srcWidth);
    p.height = static_cast<float>(g.width);
    p.sourceWidth = e;
    p.width = static_cast<float>(size * em) / e;
    p.slant = g.style & TextGlyph::kItalic ? static_cast<float>(l.height) + p.y : kUpright;
    if (g.ch < 0x100 && p.sourceHeight == p.height && p.height != e) p.sourceHeight = p.height = static_cast<float>(em - crop);
    if ((g.style & TextGlyph::kSideways) == 0) {
        p.pairX = 0;
        if (g.ruby == 0)
            p.x += (static_cast<float>(l.height - l.above) - p.width) - static_cast<float>(numberOf(f.shift, static_cast<size_t>(index)) * size) / e;
        else
            p.x += static_cast<float>(l.rubyHeight - size + l.height);
    } else {
        const bool second = p.pairX != 0;
        const TextGlyph* after = p.index + 1 < p.count ? &g + 1 : nullptr;
        p.sourceHeight = p.height = e;
        if (!second && (after == nullptr || (after->style & TextGlyph::kSideways) == 0)) {
            p.sourceWidth = p.width = static_cast<float>(wide(g.ch, false));
            p.x += (static_cast<float>(size) - p.width) * 0.5f - static_cast<float>((size + size) / 42);
        } else {
            const int limit = size * 24 / 42;
            p.sourceWidth = static_cast<float>(wide(g.ch, false));
            if (!second) {
                int a = wide(g.ch, true), b = wide(after->ch, true);
                if (g.ch == u'1') a = a * 11 / 10;
                if (after->ch == u'1') b = b * 9 / 10;
                if (g.ch == u'!') {
                    a = a * 9 / 10;
                    p.sourceWidth = static_cast<float>(a);
                    p.pairX = size * 3 / 41;
                }
                if (after->ch == u'!') b = b * 9 / 10;
                p.pairWidth = std::min(a, limit) + std::min(b, limit);
            }
            p.width = std::min(p.sourceWidth, static_cast<float>(limit));
            p.x += static_cast<float>((size - p.pairWidth) / 2 - size / 41 + p.pairX);
            p.pairX = static_cast<int>(static_cast<float>(p.pairX) + p.width);
        }
    }
    if (e < p.sourceHeight) {
        p.sourceHeight = e;
        p.height = static_cast<float>(size);
    }
    if (g.raise != 0 && g.ruby == 0) {
        const bool lower = static_cast<float>(l.height) > p.height;
        if (g.raise == TextGlyph::kRaiseTop) {
            if (lower) p.y = static_cast<float>(l.above - l.y + p.top);
        } else if (g.raise == TextGlyph::kRaiseMiddle) {
            if (lower) p.y = static_cast<float>((l.height - g.height + 1) / 2 + l.above - l.y + p.top);
        } else {
            p.y += static_cast<float>(g.raise);
        }
    }
    if (isHangingQuote(g.ch)) {
        const int beside = p.index < p.count - 1 ? (&g)[1].height : p.index > 0 ? (&g)[-1].height : 0;
        if (beside > g.height) p.x = left;
    }
}

// What of a character lies behind it, and the character. Everything has its size and its piece of the font's picture.
void Text::paint(const Pen& p) {
    Canvas& canvas = *services_.canvas;
    const FontStore& store = *services_.fonts;
    TextLine& l = p.line;
    const TextGlyph& g = p.glyph();
    const TextFont& f = *p.font;
    const int style = l.style, size = g.size;
    const uint32_t alpha = static_cast<uint32_t>(p.alpha), strength = static_cast<uint32_t>(p.strength), glyphAlpha = g.colour >> 24;
    const bool outline = style == kOutline || style == kWideOutline || (style == kWiderOutline && !p.vertical);
    const bool hasTint = l.tint >> 24 != 0;
    uint32_t c = colourOf(l, g);
    if (hasTint) c = tinted(c, l.tint);

    const bool leaning = (g.style & TextGlyph::kItalic) != 0;
    const bool linear = p.width != p.sourceWidth || p.height != p.sourceHeight || leaning;
    const Canvas::Slant slant{p.slant, static_cast<float>(f.size)};
    const Canvas::Origin& origin = canvas.origin();
    const float x = p.x + (origin.task ? origin.x : 0.0f), y = p.y + (origin.task ? origin.y : 0.0f);

    // Into the picture selected before.
    const auto quadAt = [&](const std::array<uint32_t, 4>& colors, float left, float top, float part = 1.0f) {
        const float us = canvas.uScale(), vs = canvas.vScale();
        canvas.addGlyph(colors, left, top, p.width, p.height * part, us * p.u, vs * p.v, us * p.sourceWidth, vs * (p.sourceHeight * part), &slant);
    };
    const auto quad = [&](const std::array<uint32_t, 4>& colors, float dx, float dy, float part = 1.0f) { quadAt(colors, x + dx, y + dy, part); };
    const auto copy = [&](uint32_t color, float dx, float dy, float part = 1.0f) { quad({color, color, color, color}, dx, dy, part); };
    const auto select = [&] { return canvas.select(f.sheet, linear, kModeNormal, false); };
    // The line's gradient with the character's colour in it.
    std::array<uint32_t, 4> own{};
    const uint32_t a = std::min((c >> 24) * alpha / 0xff, 0xffu);
    for (size_t k = 0; k < 4; ++k) {
        const uint32_t m = l.corners[k];
        own[k] = (m >> 24) * a / 0xff << 24;
        for (int s = 0; s < 24; s += 8) own[k] |= (m >> s & 0xff) * (c >> s & 0xff) / 0xff << s;
    }
    if (f.sheet == nullptr) return;

    if (outline) {
        uint32_t o = l.styleColour;
        if (hasTint) o = tinted(o, l.tint);
        const uint32_t by = c >> 24 == 0xff ? (o >> 24) * strength
                                            : static_cast<uint32_t>(static_cast<int>(curves().hard[c >> 24] * 255.0f)) * (o >> 24) * strength / 0xff;
        const uint32_t near = withAlpha(o, by / 0xff & 0xff);
        if (!select()) return;
        const float q = curves().soft[near >> 26];
        const uint32_t second = withAlpha(
            o, static_cast<uint32_t>(static_cast<int>(style == kWideOutline ? q * 150.0f : curves().hard[static_cast<size_t>(static_cast<int>(q * 255.0f))] * 255.0f)));
        const uint32_t third = (second >> 2 & 0x3f000000) | (o & 0xffffff), fourth = (second >> 3 & 0x1f000000) | (o & 0xffffff);
        // Nothing of a dash behind a dash may lie on the one before it.
        const bool dash = (g.ch == 0x2015 || (store.rules().emDashJoins && !p.vertical && g.ch == 0x2014)) && p.index > 0 && (&g)[-1].ch == g.ch;
        const auto ring = [&](uint32_t color, float d) {
            copy(color, -d, -d, dash ? 0.5f : 1.0f), copy(color, 0, -d), copy(color, d, -d);
            copy(color, dash ? 0 : -d, 0), copy(color, d, 0);
            copy(color, dash ? 0 : -d, d), copy(color, 0, d), copy(color, d, d);
        };
        const bool large = size > 0x17;
        if (style == kWiderOutline && large) ring(dash ? second : fourth, 4);
        if (style >= kWideOutline && large) ring(dash || p.vertical ? second : third, 3);
        if (style >= kWideOutline || large) ring(second, 2);
        if (!dash) copy(second, -2, -1);
        copy(second, 2, -1);
        if (!dash) copy(second, -2, 1);
        copy(second, 2, 1);
        copy(second, -1, -2, dash ? 0.5f : 1.0f), copy(second, 1, -2);
        copy(second, -1, 2), copy(second, 1, 2);
        if (dash) {
            copy(near, 0, -1), copy(near, 0, -1), copy(near, 1, -1);
            copy(near, 0, 0), copy(near, 1, 0);
            copy(near, 0, 1), copy(near, 0, 1), copy(near, 1, 1);
        } else {
            ring(near, 1);
        }
        quad(own, 0, 0);
        return;
    }

    const int setting = services_.options != nullptr ? services_.options->windowTransparency : 0;
    const bool small = size == 12 || size == 14;
    const float d = small ? 1.0f : 2.0f;
    // Every copy is placed from the one that lies right under the character, which matters for the last bit of a fraction.
    const float underX = (p.x + d) + (origin.task ? origin.x : 0.0f), underY = (p.y + d) + (origin.task ? origin.y : 0.0f);
    const auto shade = [&](uint32_t color, float dx, float dy) { quadAt({color, color, color, color}, underX + dx, underY + dy); };
    if (style == kShadow || style == 4) {
        const int dim = l.ownShadow >= 0 ? l.ownShadow : std::min(setting, 0x60);
        int k = 0;
        uint32_t s = 0;
        // The exe works the shadow's alpha out in the line's own field and leaves it there.
        const auto keepAlpha = [&](int value) { l.styleColour = withAlpha(l.styleColour, static_cast<uint8_t>(value)); };
        if (l.ownShadow == -2) {
            s = dimmed(l.styleColour, strength);
        } else {
            k = glyphAlpha == 0xff ? p.strength : static_cast<int>(curves().soft[glyphAlpha * strength / 0xff] * 255.0f * 0.25f);
            keepAlpha(static_cast<int>(static_cast<float>(k) / 1.65f * static_cast<float>(0xff - dim) / 111.0f));
            s = l.styleColour;
        }
        if (hasTint) s = tinted(s, l.tint);
        const uint32_t weak = withAlpha(s, static_cast<uint32_t>(static_cast<int64_t>(static_cast<float>(s >> 24) / 2.9f)));
        if (!select()) return;
        const bool dash = g.ch == 0x2015;
        shade(weak, 1, 1), shade(s, 0, 1), shade(s, -1, 0);
        shade(weak, 2, 0), shade(weak, 0, 2), shade(weak, 2, 2);
        if (!p.vertical) shade(s, 0, -2);
        if (p.vertical || !(dash || (store.rules().emDashJoins && g.ch == 0x2014))) shade(s, small ? -1 : -3, 0), shade(s, small ? -2 : -4, 0);
        if (!p.vertical || !dash) shade(s, -2, -3);
        if (p.vertical && !dash) shade(s, 0, -2);
        if (l.ownShadow != -2) keepAlpha(5 - static_cast<uint8_t>(static_cast<int>(static_cast<float>(0xff - dim) * (static_cast<float>(k) * -0.5f) / 105.0f)));
        shade(p.vertical ? l.styleColour : dimmed(l.styleColour, alpha), 0, 0);
        quad(own, 0, 0);
        return;
    }
    if (style == kSoftShadow && !(p.lively && (services_.motion.hurrying || ask(store.skips) || ask(store.logMoves) || ask(store.choiceMoves)))) {
        int k = p.strength;
        if (glyphAlpha != 0xff)
            k = static_cast<int>(static_cast<float>(glyphAlpha * strength / 0xff) / 2.5f * static_cast<float>(0xff - setting) / 111.0f);
        l.styleColour = withAlpha(l.styleColour, static_cast<uint8_t>(static_cast<int>(static_cast<float>(0xff - setting) * (static_cast<float>(k) / 2.5f) / 111.0f)));
        const uint32_t s = hasTint ? tinted(l.styleColour, l.tint) : l.styleColour;
        if (!select()) return;
        shade(s, -1, 0), shade(s, 1, 0), shade(s, 0, -1), shade(s, 0, 1), shade(s, 0, 0);
        quad(own, 0, 0);
        return;
    }

    const auto single = [&](const std::array<uint32_t, 4>& colors, float dx, float dy) {
        canvas.glyph(f.sheet, kModeNormal, colors, p.x + dx, p.y + dy, p.width, p.height, p.u, p.v, p.sourceWidth, p.sourceHeight, &slant);
    };
    if (style == kGlow) {
        const uint32_t glow = withAlpha(c, c >> 28);  // (the line's own alpha is not in it)
        const auto one = [&](uint32_t color, float dx, float dy) { single({color, color, color, color}, dx, dy); };
        const auto ring = [&](float r) {
            for (float dy : {-r, 0.0f, r})
                for (float dx : {-r, 0.0f, r})
                    if (dx != 0.0f || dy != 0.0f) one(glow, dx, dy);
        };
        if (size > 0x1f && !ask(store.logMoves)) {
            ring(2);
            one(glow, -2, -1), one(glow, 2, -1), one(glow, -2, 1), one(glow, 2, 1);
            one(glow, -1, -2), one(glow, 1, -2), one(glow, -1, 2), one(glow, 1, 2);
        }
        ring(1);
        one(withAlpha(c, std::min((c >> 24) * alpha / 0xff >> 3, 0xffu)), 0, 0);
        return;
    }
    single(own, 0, 0);
}

// A picture in the text: $I. The exes draw it with an image object of its own (K 0x140119f30), which adds nothing here.
void Text::paintIcon(const Pen& p) {
    Canvas& canvas = *services_.canvas;
    TextLine& l = p.line;
    const TextGlyph& g = p.glyph();
    if (g.source > static_cast<int>(l.icons.size())) return;
    const TextIcons& icons = l.icons[static_cast<size_t>(g.source - 1)];
    if (icons.picture == nullptr || icons.width == 0 || icons.picture->width < icons.width) return;
    canvas.flushGlyphs();

    const int columns = icons.picture->width / icons.width;
    const float u = static_cast<float>(g.ch % columns * icons.width), v = static_cast<float>(g.ch / columns * icons.height);
    const float sw = static_cast<float>(icons.width), sh = static_cast<float>(icons.height);
    const float w = static_cast<float>(g.width), h = static_cast<float>(g.height);
    const Canvas::Origin& origin = canvas.origin();
    const float originX = origin.task ? origin.x : 0.0f, originY = origin.task ? origin.y : 0.0f;
    // Along the line and across it. The copies behind the picture stand at whole pixels along the line, the picture where the
    // task's place puts it.
    const float along = static_cast<float>(p.vertical ? g.x + p.top : g.x + l.x) + (p.vertical ? originY : originX);
    const int whole = static_cast<int>(along);
    const float across =
        p.vertical ? static_cast<float>(l.above - g.height - l.y + l.x + l.height) + originX
                   : static_cast<float>((services_.fonts->rules().iconsBelowSpace ? l.above : 0) - g.height + l.height + l.y + p.top) + originY;

    DrawParams params;
    params.texture = icons.picture;
    params.linear = w != sw || h != sh || (g.style & TextGlyph::kItalic) != 0;
    params.depthMode = -1;
    // White is not handed to the picture, and its alpha is lost with it.
    const uint32_t given = icons.coloured != 0 ? colourOf(l, g) : 0xffffffff;
    const uint32_t color = (given & 0xffffff) == 0xffffff ? 0xffffffff : given;
    const uint32_t strength = static_cast<uint32_t>(p.strength);
    const auto copy = [&](uint32_t alpha, float cx, float cy) {
        const uint32_t c = alpha << 24;
        // (CARTAGRA.exe 0x140023a40: the copies in vertical text have width and height swapped, on the screen and in the picture.)
        if (p.vertical)
            canvas.batchRect(params, c, c, c, c, cx, cy, h, w, v, u, sh, sw);
        else
            canvas.batchRect(params, c, c, c, c, cx, cy, w, h, u, v, sw, sh);
    };
    // `d` along the line, `e` across it.
    const auto put = [&](uint32_t alpha, int a, int d, float c, float e) {
        if (p.vertical)
            copy(alpha, c + e, static_cast<float>(a + d));
        else
            copy(alpha, static_cast<float>(a + d), c + e);
    };
    if (icons.outlined != 0 && l.style == kOutline) {
        const uint32_t own = l.styleColour >> 24, its = given >> 24;
        const uint32_t a = its == 0xff ? own * strength / 0xff : own * its * strength / 0xfe01;
        canvas.beginBatch(params, icons.picture, 12);
        if (p.vertical) {
            for (int d : {-1, 0, 1})
                for (float e : {-1.0f, 0.0f, 1.0f})
                    if (d != 0 || e != 0.0f) put(a, whole, d, across, e);
        } else {
            for (float e : {-1.0f, 0.0f, 1.0f})
                for (int d : {-1, 0, 1})
                    if (d != 0 || e != 0.0f) put(a, whole, d, across, e);
        }
        put(a, whole, 0, across, 0.0f);
        canvas.endBatch(params);
    } else if (icons.outlined != 0 && (l.style == kShadow || l.style == 4)) {
        const int setting = services_.options != nullptr ? services_.options->windowTransparency : 0;
        const float rest = static_cast<float>(0xff - (l.ownShadow >= 0 ? l.ownShadow : std::min(setting, 0xc0)));
        const uint32_t ga = g.colour >> 24;
        const int k = ga == 0xff ? p.strength : static_cast<int>(static_cast<float>(ga * strength / 0xff) / 2.5f * rest / 111.0f);
        const float down = static_cast<float>(static_cast<int>(across + 2.0f));
        const uint32_t near = static_cast<uint32_t>(static_cast<int>(static_cast<float>(k) * 0.5f * rest / 111.0f));
        const uint32_t far = static_cast<uint32_t>(5 - static_cast<int>(static_cast<float>(k) / -2.7f * rest / 105.0f));
        struct Copy {
            bool near;
            int along, across;
        };
        static constexpr Copy kBeside[] = {{true, 3, 1}, {true, 2, 1}, {true, 1, 0}, {false, 4, 0}, {false, 2, 2},
                                           {false, 4, 2}, {false, -1, 0}, {false, -2, 0}, {false, 0, -3}, {false, 2, 0}};
        static constexpr Copy kBelow[] = {{true, 3, 1}, {true, 3, 0}, {true, 2, -1}, {false, 2, 2}, {false, 4, 0},
                                          {false, 4, 2}, {false, 2, -3}, {false, 2, -4}, {false, -1, -2}, {false, 2, 0}};
        canvas.beginBatch(params, icons.picture, 12);
        for (const Copy& c : p.vertical ? kBelow : kBeside) put(c.near ? near : far, whole, c.along, down, static_cast<float>(c.across));
        canvas.endBatch(params);
    }
    const uint32_t c = dimmed(color, (g.colour >> 24) * static_cast<uint32_t>(p.alpha) / 0xff);
    // (The image object: whole pixels when nothing is smoothed, Kanon.exe 0x140110af0.)
    const auto placed = [&](float at) { return params.linear ? at : static_cast<float>(static_cast<int>(at)); };
    canvas.drawRect(params, placed(p.vertical ? across : along), placed(p.vertical ? along : across), w, h, u, v, sw, sh, {c, c, c, c});
}

// The lines of $L.
void Text::underline(TextLine& l, int alpha, int top, bool vertical) {
    Canvas& canvas = *services_.canvas;
    const TextGlyph* g = glyphs(l);
    const int n = l.glyphs, down = services_.fonts->defaults.underlineOffset;
    for (int i = 0; i < n; ++i) {
        if (g[i].colour >> 24 == 0 || g[i].source != 0 || g[i].underline == 0 || g[i].ruby != 0) continue;
        const uint32_t c = colourOf(l, g[i]);
        const uint32_t color = withAlpha(c, std::min(std::min((c >> 24) * (c >> 24) / 0xff, 0xffu) * static_cast<uint32_t>(alpha) / 0xff, 0xffu));
        const bool ends = (l.style == kShadow || l.style == kSoftShadow) && (i == n - 1 || g[i + 1].underline == 0);
        float w = static_cast<float>(g[i].width - g[i].kern);
        if (!ends && i + 1 < n) w = static_cast<float>(g[i + 1].x - g[i].x);
        for (int k = 0; k < g[i].underline; ++k) {
            if (vertical) {
                const float x = static_cast<float>(k) + (static_cast<float>(l.height + 1 + l.x + down + l.underlineOffset - l.y) - 1.0f);
                const float from = static_cast<float>(g[i].x + top);
                canvas.lineAtTask(x, from, x, ends ? w + from - 1.0f : w + from, color);
            } else {
                const float from = static_cast<float>(g[i].x + l.x);
                const float at = static_cast<float>(k) + (static_cast<float>(top + 1 + l.underlineOffset + l.height + l.y + down) - 1.0f);
                canvas.lineAtTask(from, at, ends ? w + from - 1.0f : w + from, at, color);
            }
        }
    }
}

// ---- Three languages ----

int languageWithText(const std::array<std::u16string, 3>& texts, int language) {
    const auto there = [&](int l) { return !texts[static_cast<size_t>(l)].empty(); };
    if (language >= 0 && language < 3 && there(language)) return language;
    if (language != kTextJapanese && there(kTextEnglish)) return kTextEnglish;
    for (int l = 0; l < 3; ++l)
        if (there(l)) return l;
    return kTextJapanese;
}

void drawTexts(FontStore& fonts, float x, float y, float size, uint32_t color, const std::array<std::u16string, 3>& texts) {
    const int language = languageWithText(texts, fonts.fonts().language);
    const TextFont* const font = fonts.find(static_cast<int>(size), language);
    if (font) fonts.draw(*font, x, y, size, color, texts[static_cast<size_t>(language)]);
}

void drawTextsCentred(FontStore& fonts, float x, float y, float size, uint32_t color, const std::array<std::u16string, 3>& texts) {
    const int language = languageWithText(texts, fonts.fonts().language);
    const TextFont* const font = fonts.find(static_cast<int>(size), language);
    if (font) fonts.drawCentred(*font, x, y, size, color, texts[static_cast<size_t>(language)]);
}

void drawTexts(FontStore& fonts, float x, float y, const StringLook& look, const std::array<std::u16string, 3>& texts,
               int fontLanguage) {
    const int current = fonts.fonts().language;
    const TextFont* const font =
        fonts.find(static_cast<int>(look.height), languageWithText(texts, fontLanguage == kTextDefaultLanguage ? current : fontLanguage));
    if (font) fonts.draw(*font, x, y, look, texts[static_cast<size_t>(languageWithText(texts, current))]);
}

LanguageTexts::LanguageTexts(Services& services) : services_(services) {
    for (auto& t : texts_) t = std::make_unique<Text>(services);
}

Text& LanguageTexts::current() { return *texts_[static_cast<size_t>(services_.language)]; }

void LanguageTexts::setTexts(const std::array<std::u16string, 3>& texts) {
    for (int l = 0; l < 3; ++l) {
        const int from = languageWithText(texts, l);
        (*this)[l].language = from;
        (*this)[l].setRawText(texts[static_cast<size_t>(from)], -1);
    }
}

void LanguageTexts::draw(int alpha) { current().draw(alpha); }

void LanguageTexts::setShadow(uint8_t red, uint8_t green, uint8_t blue) {
    for (auto& t : texts_) t->setShadow(red, green, blue);
}

void LanguageTexts::setTitleStyle(uint32_t colour) {
    for (auto& t : texts_) t->setStyle(Text::kWideOutline, colour);
}

}  // namespace nyan::luca
