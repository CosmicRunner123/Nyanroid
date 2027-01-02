// How a page of settings is drawn: the boxes behind the rows, their names, and the choices, steps and sliders at the right.
// The part of class cOptionsPage at Kanon.exe 0x140046800 and 0x14004ac70 to 0x14004d2d0.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {

using Row = OptionsPage::Row;
using Kind = OptionsPage::Kind;
using Colours = OptionsDrawing::Colours;
using Cut = OptionsDrawing::Cut;

constexpr int kFull = 0xff;
constexpr int kGrey = 0x50;      // of 0xff: what can't be changed now
constexpr int kDimmed = 0xa0;    // the chosen one, when it can't be chosen
constexpr float kDigit = 0.65f;  // 0x1404a5378: how wide a digit is, of its height
// The box around a choice: its picture's middle is stretched to this height (+0x2f54, which nothing changes).
constexpr int kBoxHeight = 48;
constexpr int kBoxOverlap = 10;  // the ends of the box lie so far over its middle
constexpr int kLeastBox = 280;
constexpr int kChoiceDown = 1;   // row +0x70 to +0x78: every row maker writes 1

float number(int value) { return static_cast<float>(value); }
int whole(float value) { return value >= -2147483648.0f && value < 2147483648.0f ? static_cast<int>(value) : std::numeric_limits<int>::min(); }

// A colour with `units` of 255 of its alpha. Below 0 the exe's division without a sign makes it all of it.
uint32_t faded(uint32_t colour, int units) {
    const uint32_t alpha = std::min((colour >> 24) * static_cast<uint32_t>(units) / 0xff, 0xffu);
    return alpha << 24 | (colour & 0xffffff);
}
Colours faded(const Colours& c, int units) { return {faded(c[0], units), faded(c[1], units), faded(c[2], units), faded(c[3], units)}; }

bool visible(const Colours& c) {
    return std::any_of(c.begin(), c.end(), [](uint32_t colour) { return colour >> 24 != 0; });
}

const std::u16string& inLanguage(const OptionsPage::Texts& texts, int language) {
    return texts[static_cast<size_t>(languageWithText(texts, language))];
}

size_t slot(int index) { return static_cast<size_t>(index); }

// ---- the number beside steps: Kanon.exe 0x140055570 with one number

// As cvttss2si has it: what doesn't fit is the lowest number.
int64_t wholeOf(float value) {
    if (!(value >= -9223372036854775808.0f && value < 9223372036854775808.0f)) return std::numeric_limits<int64_t>::min();
    return static_cast<int64_t>(value);
}

// The C library's printf with one whole number. `spec` ends with its letter; `wide`: 64 bits, else the lower 32 ("l" on Windows).
std::string printed(const std::string& spec, int64_t value, bool wide) {
    std::string format = spec.substr(0, spec.size() - 1);
    while (!format.empty() && format.back() == 'l') format.pop_back();
    if (wide) format += "ll";
    format += spec.back();
    char digits[0x100];
    if (wide) std::snprintf(digits, sizeof digits, format.c_str(), static_cast<long long>(value));
    else std::snprintf(digits, sizeof digits, format.c_str(), static_cast<int>(value));
    return digits;
}
std::string printed(const std::string& spec, float value) {
    char digits[0x100];
    std::snprintf(digits, sizeof digits, spec.c_str(), static_cast<double>(value));
    std::string text = digits;
    // Of a plain "%f" the zeros at the end go, and a point without any behind it.
    if (spec == "%f") {
        text.erase(text.find_last_not_of('0') + 1);
        if (!text.empty() && text.back() == '.') text.pop_back();
    }
    return text;
}

// The wide letters of Japanese (0x140054830, 0x140054b20); `point`: the point stays narrow.
void addWide(std::u16string& out, const std::string& text, bool point) {
    for (const char c : text) {
        const int letter = c;
        if (letter == ' ') out += u'\u3000';
        else if (letter > ' ' && letter < 0x7f && !(point && letter == '.')) out += static_cast<char16_t>(letter + 0xfee0);
        else out += static_cast<char16_t>(letter);
    }
}

// The digits as Japanese writes them (0x140054e80).
void addKanji(std::u16string& out, const std::string& text) {
    static constexpr char16_t kDigits[] = {0x3007, 0x4e00, 0x4e8c, 0x4e09, 0x56db, 0x4e94, 0x516d, 0x4e03, 0x516b, 0x4e5d};
    for (const char c : text) out += c >= '0' && c <= '9' ? kDigits[c - '0'] : static_cast<char16_t>(c);
}

// Up to 9999 with the words for thousand, hundred and ten: 0x140030970. A 1 before them isn't written, nor is a 0 at the end.
void addKanjiGroup(std::u16string& out, const std::string& spec, int value) {
    static constexpr std::array<std::pair<int, char16_t>, 3> kWords{{{1000, 0x5343}, {100, 0x767e}, {10, 0x5341}}};
    for (const auto& [unit, word] : kWords) {
        if (value < unit) continue;
        if (value >= unit * 2) addKanji(out, printed(spec, value / unit, false));
        out += word;
        value %= unit;
    }
    if (value != 0) addKanji(out, std::to_string(value));  // 0x1400318e0 with a format of its own
}

// 0x1400551c0: the same with the words for each four digits more. A 0 is nothing. The first step takes numbers from 10^15 on
// but divides by 10^16 (exe).
void addKanjiNumber(std::u16string& out, const std::string& spec, int64_t value) {
    struct Step {
        int64_t from, unit, rest;
        char16_t word;
    };
    static constexpr std::array<Step, 4> kSteps{{{1000000000000000, 10000000000000000, 1000000000000000, 0x4eac},
                                                 {1000000000000, 1000000000000, 1000000000000, 0x5146},
                                                 {100000000, 100000000, 100000000, 0x5104},
                                                 {10000, 10000, 10000, 0x4e07}}};
    for (const Step& step : kSteps) {
        if (value < step.from) continue;
        addKanjiGroup(out, spec, static_cast<int>(value / step.unit));
        out += step.word;
        value %= step.rest;
    }
    if (value != 0) addKanjiGroup(out, spec, static_cast<int>(value));
}

// Kanon.exe 0x140055570: the first letter after "%" that is a kind of number ends it; capitals write in wide letters. What
// follows the number is taken as it is. (The options of the exes that can be read ask for "%f" only.)
std::u16string numberText(std::u16string_view format, float value) {
    std::u16string out;
    size_t at = 0;
    while (true) {
        const size_t percent = format.find(u'%', at);
        out += format.substr(at, percent == std::u16string_view::npos ? percent : percent - at);
        if (percent == std::u16string_view::npos) return out;
        std::string spec = "%";
        size_t i = percent + 1;
        bool again = false;
        for (; i < format.size(); ++i) {
            const char16_t letter = format[i];
            if (letter == u'%') {
                out += u'%';
                again = true;
                break;
            }
            const char small = static_cast<char>(letter >= u'A' && letter <= u'Z' ? letter + 0x20 : letter);
            if (std::u16string_view(u"duxDUXeEfFgGkKps").find(letter) == std::u16string_view::npos) {
                spec += small;
                continue;
            }
            const std::string number = spec + small, whole = spec + 'd';  // for the kinds k and K
            const int64_t v = wholeOf(value);
            switch (letter) {
                case u'd': case u'u': case u'x':  // 0x140054220
                    // It adds "ll", but nothing to an "l" that is there: that one means 32 bits.
                    for (const char c : printed(number, v, spec.back() != 'l')) out += static_cast<char16_t>(c);
                    break;
                case u'D': case u'U': case u'X': addWide(out, printed(number, v, false), false); break;  // 0x140054830
                case u'e': case u'f': case u'g':  // 0x1400544f0
                    for (const char c : printed(number, value)) out += static_cast<char16_t>(c);
                    break;
                case u'E': case u'F': case u'G': addWide(out, printed(number, value), true); break;  // 0x140054b20
                case u'k': addKanji(out, printed(whole, v, false)); break;                           // 0x140054e80
                case u'K': addKanjiNumber(out, whole, v); break;                                     // 0x1400551c0
                default: break;  // a text where a number is given: nothing
            }
            out += format.substr(i + 1);
            return out;
        }
        if (!again) return out;
        at = i + 1;
    }
}

}  // namespace

bool OptionsPage::inFront() const {
    const FiberTask* task = services_.tasks != nullptr ? services_.tasks->current() : nullptr;
    return task == nullptr || task->hasFocus();
}

int OptionsPage::valuesLeft() const { return nameWidth + columnGap + extraWidth; }

bool OptionsPage::draw(int left) {
    if (contentBottom < 0) {
        contentBottom = insetTop;
        for (const auto& row : rows_)
            if (!row->hidden()) contentBottom = rowHeight + row->y;
        if (contentBottom <= (layout.outerHeight - insetBottom) + layout.viewTop) scroll.put(0.0f);
    }
    left += layout.viewLeft + moreLeft;
    extraWidth = left;
    if (layout.outerWidth + left < 1 || services_.width <= left || !opened_) return false;
    // While something else has the input, the light over the selected row stays at its beginning.
    if (!inFront()) selectedSince = services_.motion.time - rules.lightBehind;

    track = knob = {};
    if (!noBar && (layout.viewTop - insetBottom) + layout.outerHeight < contentBottom) drawScrollBar();
    Canvas& canvas = *services_.canvas;
    canvas.clipRect(0, (insetTop - layout.scrollExtra) + layout.viewTop, services_.width,
                    ((layout.scrollExtra * 2 - insetTop) - insetBottom) + layout.viewHeight);

    const auto shown = [&](const Row& row, int y) {
        return layout.viewTop <= row.height + y && y < (layout.viewTop - insetBottom) + layout.outerHeight;
    };
    if (rules.backsFirst) drawBacks();
    for (const auto& each : rows_) {
        Row& row = *each;
        if (row.hidden()) continue;
        const int y = rowY(row);
        if (!shown(row, y)) continue;
        const int value = row.reversed ? row.span - *row.value : *row.value;
        switch (row.kind) {
            case Kind::Choices: drawChoices(row, y, value); break;
            case Kind::Steps1:
            case Kind::Steps2:
            case Kind::Steps4: drawSteps(row, y, value); break;
            case Kind::Slider:
            case Kind::Slider6: drawSlider(row, y, value); break;
            case Kind::Wrapping: drawParts(row, y, value); break;
            default: {
                // What the exe shows for a number it has nothing for; no row maker leaves one.
                const float x = number(extraWidth + (4 + nameWidth)), w = number(choicesWidth - insetRight);
                canvas.fillRectAtTask(x, number(y), w, number(row.height), 0xb4805040, kModeNormal);
                canvas.fillRectAtTask(x, number(y), w, 8.0f, Colours{0x40ffffff, 0x40ffffff, 0x00ffffff, 0x00ffffff}, kModeNormal);
                canvas.fillRectAtTask(x, number((row.height - 8) + y), w, 8.0f, Colours{0, 0, 0x40000000, 0x40000000}, kModeNormal);
            }
        }
    }
    if (!rules.backsFirst) drawBacks();
    if (const auto& line = layout.look.drawRowLine; line && !rows_.empty()) {
        // CARTAGRA.exe 0x140053aca and 0x140053b53. The first one is there even if its row is hidden.
        line(*this, extraWidth, rowY(*rows_.front()));
        for (const auto& row : rows_)
            if (row->lineBelow && !row->hidden()) line(*this, extraWidth, whole(number(row->height + row->y) - scrolled()));
    }
    drawIcons();
    for (const auto& each : rows_) {
        Row& row = *each;
        if (row.hidden()) continue;
        const int y = rowY(row);
        if (!shown(row, y)) continue;
        if (!inLanguage(row.name, language()).empty()) drawName(row, y);
        if (row.onDraw) row.onDraw(row, extraWidth, y);
    }
    if (canvas.depth() != 1) canvas.setDepth(1);
    if (onDraw) onDraw(*this);
    return true;
}

void OptionsPage::drawScrollBar() {
    services_.canvas->setDepth(1);
    const OptionsDrawing& look = layout.look;
    const int width = look.barWidth, screen = services_.width;
    const int height = ((layout.viewHeight - look.barMargin * 2) - insetBottom) - insetTop;
    const Row& last = *rows_.back();
    const float scrolledBy = scrolled();
    // How far the rows can go: by the last row or, in the oldest exe, by the end of what shows (LUNARiA.exe 0x1400473c0).
    const int reach = rules.fixedBarEnds ? ((insetBottom - layout.viewTop) - layout.outerHeight) + contentBottom
                                         : ((((rowGap + last.y + last.height) - layout.scrollExtra) - layout.viewHeight) - layout.viewTop) + insetBottom;
    int thumb = whole((number(height) / number((contentBottom - layout.viewTop) + insetTop)) * number(height));
    thumb = std::max(std::min(thumb, height), 20);
    if (rules.fixedBarEnds ? reach == 0 : reach <= 0) return;
    const int x = ((extraWidth - width / 2) + look.barX) + layout.viewWidth;
    const int y = layout.viewTop + insetTop + look.barY + look.barMargin;
    const float way = number(height - thumb), along = (way * scrolledBy) / number(reach);
    const float at = along <= way ? along : way;
    drawBar(x, y, width, height, at, thumb);
    if (rules.fixedBarEnds) {
        // What a finger can take hold of is as high as the bar itself here.
        track = {number(x - 4), number(y), number(width + 0x24), number(height)};
        knob = {number(x - 4), number(y) + at, number(width + 0x24), number(thumb)};
        return;
    }
    track = {number(x - 4), number(y - screen * 0x18 / 0x500), number(screen * 0x24 / 0x500 + width), number(screen * 0x30 / 0x500 + height)};
    knob = {number(x - screen * 4 / 0x500), number(y) + at, number(screen * 0x24 / 0x500 + width), number(thumb)};
}

// ---- choices side by side

// Where Kanon.exe 0x140046edb and 0x140047049 have a picture instead of "→" and "←" (0x1400566b0 compares the text).
void OptionsPage::drawArrow(Row& row, Image& arrow, int x, int y, int lineY, int width, bool chosen) {
    if (row.lineBelow) drawLine((lineY - layout.look.edgeWidth) + row.height);
    if (chosen)
        drawChoiceBox((width / 4 - row.boxWider) + x, y, (row.boxWider * 2 - width / 2) + width, row.height, row.grey ? kGrey : kFull);
    const int down = (row.height - whole(arrow.height)) / 2 + y;
    arrow.setPlace((width - whole(arrow.width)) / 2 + x, down);
    arrow.setColor(!chosen ? 0x40 : row.grey ? kGrey : kFull, 0xff, 0xff, 0xff);
    arrow.drawRect();
}

std::array<int, 2> OptionsPage::choiceBox(const Row& row, int i, int x) const {
    const size_t l = slot(language());
    const int width = row.widths[l][slot(i)], screen = services_.width;
    if (!layout.look.boxFitsText) return {x - row.boxWider, width + row.boxWider * 2};
    const int room = (row.boxWider * 2 - screen * 16 / 0x500) + width;
    std::u16string measured = inLanguage(row.choices[slot(i)], language());
    std::erase(measured, u'\u3000');
    const float height = number(row.choiceSize[l]), wide = height * row.choiceStretch[l];
    const TextFont* font = services_.fonts->find(row.choiceSize[l]);
    const float needed = number(font != nullptr ? services_.fonts->width(*font, wide, measured, language()) : 0) + (height + height);
    const int least = std::min(row.boxLeast != 0 ? row.boxLeast : kLeastBox, room);
    const int w = std::min(std::max(whole(needed), least), room);
    return {screen * 8 / 0x500 + x + ((room - w) / 2 - row.boxWider), w};
}

// CARTAGRA.exe 0x140050fa4, 0x140051204 and 0x14005127e: for all choices of a row, before any of them is drawn.
void OptionsPage::drawBehindChoices(Row& row, int y, int value) {
    const OptionsDrawing& look = layout.look;
    const size_t l = slot(language());
    int x = valuesLeft();
    for (int i = 0; i < row.places && slot(i) < row.choices.size(); ++i) {
        const auto [boxX, boxW] = choiceBox(row, i, x);
        look.drawBehindChoice(*this, boxX, kChoiceDown + look.choiceDown + y, boxW, row.height, row.greyBox || row.grey ? kGrey : kFull, i,
                              i + row.lowest == value);
        x += row.widths[l][slot(i)];
    }
}

void OptionsPage::drawChoices(Row& row, int y, int value) {
    const OptionsDrawing& look = layout.look;
    FontStore& fonts = *services_.fonts;
    const size_t l = slot(language());
    const int lineY = y, size = row.choiceSize[l];
    int x = valuesLeft();
    y = kChoiceDown + look.choiceDown + y;
    for (int i = 0; i < row.places && slot(i) < row.choices.size(); ++i) {
        const Texts& texts = row.choices[slot(i)];
        const std::u16string& text = inLanguage(texts, language());
        const int width = row.widths[l][slot(i)];
        const bool chosen = i + row.lowest == value;
        if (arrowRight.stateNow() != -1 && text == u"\u2192") {
            drawArrow(row, arrowRight, x, y, lineY, width, chosen);
            x += width;
            continue;
        }
        if (arrowLeft.stateNow() != -1 && text == u"\u2190") {
            drawArrow(row, arrowLeft, x, y, lineY, width, chosen);
            x += width;
            continue;
        }
        if (row.lineBelow) drawLine((lineY - layout.look.edgeWidth) + row.height);
        const float height = number(size), wide = height * row.choiceStretch[l];
        if (chosen) {
            const int alpha = row.greyBox || row.grey ? kGrey : kFull;
            const auto [boxX, boxW] = choiceBox(row, i, x);
            drawChoiceBox(boxX, y, boxW, row.height, alpha);
        }
        const bool twoLines = text.find(u'\n') != std::u16string::npos;
        if (twoLines) y -= size / 2;
        const TextFont* font = row.choiceFont != nullptr ? row.choiceFont : fonts.find(size, languageWithText(texts, language()));
        Colours colours = chosen ? look.chosen : look.choice;
        if (!row.usable[slot(i)] || row.grey) colours = faded(colours, chosen ? kDimmed : kGrey);
        if (font != nullptr) {
            const float middle = number(width / 2 + x), down = number((row.height - size) / 2 + y);
            uint32_t outline = chosen ? look.chosenOutline : look.choiceOutline;
            if (outline >> 24 != 0) {
                if (chosen && row.grey) outline = faded(outline, 8);
                StringLook around = StringLook::plain(wide, height, outline);
                around.spacing = row.spacing[l];
                fonts.drawOutlineCentred(*font, middle, down, around, text, 3);
            }
            fonts.drawCentred(*font, middle, down, StringLook{wide, height, colours, true, row.spacing[l]}, text);
        }
        x += width;
    }
}

// ---- steps

void OptionsPage::drawSteps(Row& row, int y, int value) {
    const OptionsDrawing& look = layout.look;
    const size_t l = slot(language());
    const int room = choicesWidth - insetRight, size = row.choiceSize[l];
    if (row.lineBelow) drawLine(row.height + -look.edgeWidth + y);
    // The label's place in the row, and the track's below it.
    int labelY = ((row.height - look.knobH) - size) / 2;
    int trackY = look.knobH / 2 + labelY + size + y;
    if (!look.knobOfSteps.empty()) {
        labelY = services_.width * 2 / 0x500 + ((row.height - size) - look.knobOfSteps.h) / 2;
        trackY = look.knobOfSteps.h / 2 + labelY + size + y;
    }
    if (row.kind == Kind::Steps2) trackY -= 4;
    Colours colours = visible(look.label) ? look.label : look.choice;
    if (row.grey) colours = faded(colours, kGrey);

    int left = valuesLeft();
    const auto placeOf = [&](int i) { return number(row.stepsFrom + left) + number(i) * row.stepWidth; };
    {
        Parts::Rectangles ticks(*services_.canvas, row.places + 4);
        const int tickY = look.trackShift + trackY + look.trackDown;
        if (row.kind == Kind::Steps2) {
            // Both ends and the middle.
            int x = row.stepsFrom + left;
            drawTick(ticks, x, tickY, 1, row.grey);
            for (int i = 0; i < 2; ++i) {
                x = whole(number(row.places - 1) * 0.5f * row.stepWidth + number(x));
                if (i == 0 && rules.middleTickNeedsMinus && row.lowest >= 0) continue;
                drawTick(ticks, x, tickY, 1, row.grey);
            }
        } else {
            size_t text = 0;
            for (int i = 0; i < row.places; ++i) {
                if (i == 0 && row.kind == Kind::Steps4) continue;
                bool marked = text < row.choices.size() && !inLanguage(row.choices[text], language()).empty();
                if (row.mark != kNoMark && row.span != 0) {
                    const int mark = row.reversed ? row.span - row.mark : row.mark;
                    if ((mark - row.lowest) * (row.places - 1) / row.span == i) marked = true;
                }
                drawTick(ticks, whole(placeOf(i)), tickY, marked ? 1 : 0, row.grey);
                ++text;
            }
        }
    }
    if (row.kind == Kind::Steps4) {
        // The first of its places is a text at the left, and the track begins behind that.
        drawTrack(whole(number(row.stepsFrom + left) + row.stepWidth), trackY, whole(number(row.places - 2) * row.stepWidth), 0.0f, row.grey);
        drawFirstChoice(row, y, value);
        left += row.widths[l][0];
    } else {
        drawTrack(left, look.trackDown + trackY, room, 0.0f, row.grey);
        if (row.kind == Kind::Steps2) drawNumber(row, trackY, value);
    }
    drawLabels(row, labelY + y, colours);

    // The knob.
    const int from = value - row.lowest;
    int place = row.step != 0 ? from / row.step : 0;
    if (row.kind == Kind::Steps4) {
        if (from <= 0) return;
        --place;
    }
    const float x = number(place) * row.stepWidth + number(row.stepsFrom + left);
    if (look.drawKnobOfSteps) {
        look.drawKnobOfSteps(*this, whole(x + number(look.knobX)), (look.knobY + trackY + look.trackDown) - 4, row.grey);
        return;
    }
    if (row.grey) return;
    if (const Cut& cut = look.knobOfSteps; !cut.empty()) {
        if (look.sheet == nullptr) return;
        look.sheet->setSource(cut.x, cut.y, cut.w, cut.h);
        look.sheet->setPlace(whole((x - number(cut.w / 2)) + number(look.knobX)), (look.trackDown - 4) + ((trackY - cut.h / 2) + look.knobY));
        look.sheet->drawPlain(kFull);
        return;
    }
    drawKnobBox(whole((x - number(look.knobW / 2)) + number(look.knobX)), (look.trackDown - 4) + (trackY - look.knobH / 2) + look.knobY);
}

void OptionsPage::drawKnobBox(int x, int y) {
    const OptionsDrawing& look = layout.look;
    const auto frame = [&](int style, const Colours& colours) {
        services_.parts->frame(look.knobRadius, number(x), number(y), number(look.knobW), number(look.knobH), style, colours);
    };
    frame(1, look.knob);
    if (visible(look.knob5)) frame(5, look.knob5);
    if (visible(look.knob2)) frame(2, look.knob2);
    if (visible(look.knob3)) frame(3, look.knob3);
}

// Kind::Steps4, Kanon.exe 0x140047dcb. No row maker of the exes that can be read makes one.
void OptionsPage::drawFirstChoice(Row& row, int y, int value) {
    if (row.choices.empty()) return;
    const OptionsDrawing& look = layout.look;
    FontStore& fonts = *services_.fonts;
    const size_t l = slot(language());
    const Texts& texts = row.choices[0];
    const std::u16string& text = inLanguage(texts, language());
    const int size = row.choiceSize[l], x = extraWidth + 4 + (nameWidth + columnGap);
    const bool chosen = value == row.lowest;
    if (chosen) drawChoiceBox(x - row.boxWider, y - (0x50 - row.height) / 2, whole(number(row.boxWider * 2) + row.stepWidth), row.height, kFull);
    if (text.find(u'\n') != std::u16string::npos) y -= size / 2;
    Colours colours = chosen ? look.chosen : look.choice;
    if (!row.usable[0] || row.grey) colours = faded(colours, kGrey);
    const float height = number(size), wide = height * row.choiceStretch[l];
    const float middle = row.stepWidth * 0.5f + number(x), down = number((row.height - size) / 2 + y);
    if (const uint32_t outline = chosen ? look.chosenOutline : look.choiceOutline; outline >> 24 != 0) {
        StringLook around = StringLook::plain(wide, height, outline);
        around.spacing = row.spacing[l];
        if (const TextFont* font = row.choiceFont != nullptr ? row.choiceFont : fonts.find(size)) fonts.drawOutlineCentred(*font, middle, down, around, text, 3);
    }
    if (const TextFont* font = fonts.find(size, languageWithText(texts, language())))
        fonts.drawCentred(*font, middle, down, StringLook{wide, height, colours, true, row.spacing[l]}, text);
}

// The value of steps in figures, at the left above the track. Kanon.exe 0x140048286.
void OptionsPage::drawNumber(const Row& row, int trackY, int value) {
    const OptionsDrawing& look = layout.look;
    const int size = row.choiceSize[0], screen = services_.width;
    const TextFont* font = services_.fonts->find(size);
    if (font == nullptr) return;
    const auto put = [&](int x, int y, std::u16string_view text) {
        services_.fonts->draw(*font, number(x), number(y), StringLook::four(number(size), look.label), text);
    };
    int x = extraWidth + nameWidth;
    if (!std::isnan(row.shownAs)) {
        // Nothing is always written like this, whatever the format.
        const std::u16string format = value == 0 ? u"%f" : row.numberFormat;
        put(look.numberX + (x + (columnGap + 12)), ((trackY - screen * 10 / 0x500) - size) + look.numberY,
            numberText(format, number(value) * row.shownAs));
        return;
    }
    // Digit by digit from the right, two at the most, and the sign.
    const float digit = number(size) * kDigit;
    x = whole(number(whole(number(columnGap + 12 + (x - screen * 3 / 0x500)) + digit)) + digit);
    const int down = screen * 8 / 0x500, y = ((trackY - size) - down) + look.numberY;
    const int digits = std::abs(value);
    const auto figure = [](int n) { return std::u16string(1, static_cast<char16_t>(u'0' + n)); };
    put(look.numberX + down + x, y, figure(digits % 10));
    x = whole(number(x) - digit);
    if (const int tens = digits / 10 % 10; tens > 0) {
        put(look.numberX + down + x, y, figure(tens));
        x = whole(number(x) - digit);
    }
    if (value == 0) return;
    const int closer = value >= 1 && value <= 9 ? -(screen * 4) / 0x500 : 0;
    put(look.numberX + closer + down + x, y, value < 0 ? u"-" : u"+");
}

// The texts below the steps, each in the middle of its place but within the row. Kanon.exe 0x1400480d8.
void OptionsPage::drawLabels(const Row& row, int y, const std::array<uint32_t, 4>& colours) {
    const OptionsDrawing& look = layout.look;
    FontStore& fonts = *services_.fonts;
    const size_t l = slot(language());
    const TextFont* font = row.choiceFont != nullptr ? row.choiceFont : fonts.find(row.choiceSize[l]);
    if (font == nullptr) return;
    const int left = valuesLeft(), right = left + choicesWidth - insetRight;
    const float height = number(row.choiceSize[l]), wide = height * row.choiceStretch[l];
    const StringLook string{wide, height, colours, true, row.spacing[l]};
    size_t next = 0;
    for (int i = row.kind == Kind::Steps4 ? 1 : 0; i < row.places && next < row.choices.size(); ++i, ++next) {
        const std::u16string& text = inLanguage(row.choices[next], language());
        int x = whole(number(row.stepsFrom + left) + number(i) * row.stepWidth);
        const int half = fonts.width(*font, wide, text, 0, whole(height)) / 2;
        if (right < half + x) x = right - half;
        if (x - half < left)
            fonts.draw(*font, number(look.numberX + left), number(look.numberY + y), string, text);
        else
            fonts.drawCentred(*font, number(look.numberX + x), number(look.numberY + y), string, text);
    }
}

// ---- sliders

void OptionsPage::drawSlider(Row& row, int y, int value) {
    const OptionsDrawing& look = layout.look;
    if (row.lineBelow) drawLine(row.height + -look.edgeWidth + y);
    int width = (choicesWidth - insetRight) - row.stepsFrom, left = row.stepsFrom + valuesLeft();
    if (const int knobWidth = look.knobOfSteps.empty() ? look.knobW : look.knobOfSteps.w; knobWidth != 0) {
        left += knobWidth / 2;
        width -= knobWidth;
    }
    // Row::trackDown: only LUNARiA.exe has it (0x140049ee7).
    const int middle = row.height / 2 + row.trackDown + 2 + y;
    // The exe divides by the row's span as it is; without one there is nowhere to go.
    const auto along = [&](int part, int parts) { return parts != 0 ? part * width / parts : 0; };
    const int now = along(value - row.lowest, row.span);
    {
        Parts::Rectangles ticks(*services_.canvas, row.places + 4);
        const int last = row.step != 0 ? row.span / row.step : -1;
        for (int i = 0; i < row.places; ++i) {
            const int x = along(i, row.places - 1) + left - (i == last ? 1 : 0);
            int kind = 0;
            if (row.mark == kNoMark) {
                if (x <= now + left && look.tickOver >> 24 != 0) kind = services_.width != 0x500 ? 2 : 1;
            } else if (row.span != 0) {
                const int mark = row.reversed ? row.span - row.mark : row.mark;
                kind = (mark - row.lowest) * (row.places - 1) / row.span == i ? 1 : 0;
            }
            drawTick(ticks, x, look.trackShift + middle + look.trackDown, kind, row.grey);
        }
    }
    drawTrack(left, look.trackDown + middle, width, number(value - row.lowest) / number(row.span), row.grey, true);
    if (look.drawKnobOfSlider) {
        look.drawKnobOfSlider(*this, now + left + look.knobX, look.knobY + middle + (look.trackDown - 4), row.grey);
    } else if (!look.knobOfSteps.empty()) {
        // Its place goes by the height of the other knob (exe).
        const Cut& cut = look.knobOfSlider;
        if (look.sheet == nullptr) return;
        look.sheet->setSource(cut.x, cut.y, cut.w, cut.h);
        look.sheet->setPlace(left + (now - cut.w / 2) + look.knobX, (look.trackDown - 4) + (middle - look.knobOfSteps.h / 2) + look.knobY);
        look.sheet->drawRect();
    } else {
        drawKnobBox((now - look.knobW / 2) + left + look.knobX, (look.trackDown - 4) + (middle - look.knobH / 2) + look.knobY);
    }
}

// Kind::Wrapping, Kanon.exe 0x1400493aa: the choices are pictures, the chosen one the cell below, drawn once more at the end.
void OptionsPage::drawParts(Row& row, int y, int value) {
    if (row.picture == nullptr || row.places == 0) return;
    Image& picture = *row.picture;
    const auto put = [&](int i, int down) {
        const Cut& cut = row.cuts[i];
        picture.setSource(cut.x, cut.y, cut.w, cut.h);
        if (row.lowest + i == value) picture.sourceY = picture.sourceHeight + picture.sourceY;
        picture.setPlace(choicesWidth / row.places * i + row.stepsFrom + valuesLeft(), down);
        picture.drawRect();
    };
    for (int i = 0; i < row.places; ++i) put(i, whole(number(row.height) - picture.height) / 2 + y);
    put(value - row.lowest, whole((number(row.height) - picture.height) * 0.5f + number(y)));
}

// ---- behind the rows, and the names

// How bright the light over a row is: it goes up and down, and fades out for a moment when the mouse has left it.
// Kanon.exe 0x140049e0d.
int OptionsPage::lightOf(const Row& row) const {
    if (selected != row.index) return 0;
    const double now = services_.motion.time;
    int light = kFull;
    if (blink != 0) {
        light = whole(number(static_cast<int>(blink & 8)) * 0.125f * 127.0f + 128.0f);
    } else if (0.0 <= now - selectedSince) {
        constexpr double kPi = 3.1415927410125732;  // 0x1404a54c0
        light = 0x80 - whole(std::cos(static_cast<float>((now - selectedSince) * kPi / rules.lightHalf)) * -127.0f);
    }
    if (const double left = now - hoverSince_; hoverGlow_ == row.index && left < 0.0 && -6.0 <= left) light = static_cast<int>(-left * 255.0 / 6.0);
    return light;
}

void OptionsPage::drawBacks() {
    std::optional<Parts::Rectangles> plain;
    if (layout.look.radius == 0) plain.emplace(*services_.canvas, static_cast<int>(rows_.size()) * 4);
    Parts::Rectangles* batch = plain ? &*plain : nullptr;
    for (const auto& each : rows_) {
        Row& row = *each;
        if (row.hidden()) continue;
        const int y = rowY(row);
        if (row.kind == Kind::Choices && layout.look.drawBehindChoice)
            drawBehindChoices(row, y, row.reversed ? row.span - *row.value : *row.value);
        if (inLanguage(row.name, language()).empty()) continue;
        const int light = lightOf(row);
        // One box behind all the rows that go under this name.
        int height = row.height;
        for (size_t i = slot(row.index + 1); i < rows_.size() && rows_[i]->joined && !row.grey; ++i) height += rows_[i]->y - rows_[i - 1]->y;
        if (!row.joined && height != row.height && slot(row.index + 1) < rows_.size())
            drawBack(batch, extraWidth, y, nameWidth, height, 0, rows_[slot(row.index + 1)]->grey, false);
        drawBack(batch, extraWidth, y, nameWidth, row.height, rules.lightNeedsFront && !inFront() ? -1 : light, row.grey, row.joined);
    }
}

void OptionsPage::drawIcons() {
    for (const auto& each : rows_) {
        const Row& row = *each;
        if (row.hidden()) continue;
        const int y = rowY(row);
        const int voice = icons.stateNow() != -1 ? voiceIndex(row.value) : -1;
        if (voice < 0 || slot(voice) >= iconCuts.size()) continue;
        const Cut& cut = iconCuts[slot(voice)];
        icons.setSource(cut.x, cut.y, cut.w, cut.h);
        icons.setPlace(iconX + extraWidth, iconY + y);
        const auto colour = icons.color;
        const uint32_t mix = icons.params.color2;
        if (row.grey) {
            icons.color.fill(iconGrey);
            if (iconGreyMix >> 24 != 0) icons.params.color2 = iconGreyMix;
        }
        icons.drawRect();
        icons.color = colour;
        icons.params.color2 = mix;
    }
}

void OptionsPage::drawName(Row& row, int y) {
    FontStore& fonts = *services_.fonts;
    const size_t l = slot(language());
    int middle = nameWidth / 2 + extraWidth, room = nameWidth;
    if (const int voice = icons.stateNow() != -1 ? voiceIndex(row.value) : -1; voice >= 0 && slot(voice) < iconCuts.size()) {
        const int taken = iconCuts[slot(voice)].w + iconX;
        middle = (nameWidth - taken) / 2 + iconNameX + taken + extraWidth;
        // CARTAGRA.exe 0x140053e2d.
        if (rules.iconNarrowsName) room -= nameNarrower[l] + taken;
    }
    const int size = row.nameSize[l], spacing = row.spacing[l];
    const float height = number(size);
    float width = height * row.nameStretch[l];
    uint32_t colour = layout.look.name[row.joined ? 1 : 0];
    // The second line is there in English alone: the exes give an empty text for the others (Kanon.exe 0x1404843fc,
    // CARTAGRA.exe 0x1404ef51c, LUNARiA.exe 0x140480bbc, AIR.exe 0x14047b20c), which counts as one (0x14017d190).
    const std::u16string &name = inLanguage(row.name, language()), &help = row.help[l];
    int down = (row.height - size) / 2 + row.down[l] + y;
    // With a second line both stand in the middle; the exe takes the space between characters for the one between lines.
    const auto downOfTwo = [&] { return ((row.height - (size + spacing) * 2) + spacing) / 2 + row.down[l] + y; };

    const auto hasSize = [](const std::u16string& text) { return text.find(u"$S") != std::u16string::npos || text.find(u"$s") != std::u16string::npos; };
    if (hasSize(name) || hasSize(help)) {
        std::u16string text = u"$A(1)" + name;
        if (!help.empty()) {
            text += u"\n$A(1)" + help;
            if (row.grey) colour = faded(colour, kGrey);
            down = downOfTwo();
        }
        Text both(services_);
        both.create(room, 2, 100, 0);
        both.baseSize = both.size = size;
        both.baseSpacing = spacing;
        both.lineSpacing = row.lineSpacing[l];
        both.baseColour = colour;
        both.setRawText(text, -1);
        both.x = middle - room / 2;
        both.y = down;
        both.draw(kFull);
        return;
    }
    const TextFont* font = row.nameFont != nullptr ? row.nameFont : fonts.find(size);
    if (font == nullptr) return;
    const auto put = [&](int lineY, const std::u16string& text) {
        StringLook look = StringLook::plain(width, height, colour);
        look.spacing = spacing;
        fonts.drawCentred(*font, number(middle), number(lineY), look, text);
    };
    if (!help.empty()) {
        // These two stay as they are in a grey row (exe).
        down = downOfTwo();
        put(down, name);
        put(down + row.lineSpacing[l] + size, help);
        return;
    }
    const int measured = fonts.width(*font, width, name, spacing, 0);
    if (row.grey) colour = faded(colour, kGrey);
    if (const int screen = services_.width; room - screen * 6 / 0x780 < measured)
        width = (number(room - screen * 12 / 0x780) * width) / number(measured);
    put(down, name);
}

// ---- the five the exe keeps in std::functions

// Kanon.exe 0x14004ac70, CARTAGRA.exe 0x1400552a0, LUNARiA.exe 0x14004b3c0, AIR.exe 0x14004aec0: the line below a row, under
// its name and its values; round boxes are left out of it. It is as thick as the boxes' edges (2 in the code of these two,
// OptionsDrawing::edgeWidth in LUNARiA.exe and CARTAGRA.exe).
void OptionsPage::drawLine(int y) {
    int x = extraWidth, w = (choicesWidth - insetRight) + nameWidth + columnGap;
    if (const int radius = layout.look.radius; radius != 0) {
        const int in = radius * 3 / 8;
        x += in;
        w -= in;
    }
    services_.canvas->fillRectAtTask(number(x + 2), number(y), number(w - 2), number(layout.look.edgeWidth), layout.look.line, kModeNormal);
}

// The box behind a row's name, and the light over it: 0 none, below 0 as bright as it gets. With round corners the box's edge is
// a box of its own that lies over the inner one, both filled. Kanon.exe 0x14004b670, CARTAGRA.exe 0x140055c90, AIR.exe
// 0x14004b8b0, LUNARiA.exe 0x14004bb90.
void OptionsPage::drawBack(Parts::Rectangles* plain, int x, int y, int w, int h, int light, bool grey, bool joined) {
    const OptionsDrawing& look = layout.look;
    if (look.drawBack) {
        look.drawBack(*this, plain, x, y, w, h, light, grey, joined);
        return;
    }
    Parts& parts = *services_.parts;
    x += look.insetX;
    y += look.insetY;
    w -= look.insetX * 2;
    h -= look.insetY * 2;
    const size_t which = joined ? 1 : 0;
    const int in = look.edgeWidth;
    const int alpha = grey ? 0x46 : kFull;
    const Colours back = faded(look.back[which], alpha);
    const float left = number(x), top = number(y), width = number(w), height = number(h);
    const bool edged = visible(look.edge[which]);

    if (look.radius != 0) {
        if (edged) {
            parts.frame(look.radius, number(x + in), number(y + in), number(w - in * 2), number(h - in * 2), 1, back);
            parts.frame(look.radius, left, top, width, height, 1, faded(look.edge[which], alpha));
        } else {
            parts.frame(look.radius, left, top, width, height, 1, back);
        }
        if (light != 0) parts.frame(look.radius, left, top, width, height, 1, faded(look.light[which], look.steadyLight ? kFull : light));
        return;
    }
    const float inX = number(x + in), inY = number(y + in), inW = number(w - in * 2), inH = number(h - in * 2);
    if (!edged) {
        // Without an edge it keeps its whole width.
        if (plain != nullptr) plain->add(left, inY, width, inH, back);
        if (light != 0 && plain != nullptr) plain->add(left, inY, width, inH, faded(look.light[which], look.steadyLight ? alpha : light));
        return;
    }
    const Colours edge = faded(look.edge[which], alpha);
    for (int i = 0; i < in; ++i) parts.outline(number(x + i), number(y + i), number(w - i * 2), number(h - i * 2), edge);
    services_.canvas->fillRectAtTask(inX, inY, inW, inH, back, kModeNormal);
    if (light == 0) return;
    if (light < 0)
        light = 0;
    else if (look.steadyLight)
        light = alpha;
    services_.canvas->fillRectAtTask(inX, inY, inW, inH, faded(look.light[which], light), kModeNormal);
    if (visible(look.lightEdge[which])) parts.frame(0, left, top, width, height, 9, faded(look.lightEdge[which], light), kModeAdd);
}

// The box around the chosen one, from three parts of a picture or, in the two exes that have none, drawn. Kanon.exe
// 0x14004c6a0, AIR.exe 0x14004c8e0, LUNARiA.exe 0x14004ccb0, CARTAGRA.exe 0x140056d80.
void OptionsPage::drawChoiceBox(int x, int y, int w, int h, int alpha) {
    const OptionsDrawing& look = layout.look;
    if (look.noChoiceBox) return;
    if (look.drawChoiceBox) return look.drawChoiceBox(*this, x, y, w, h, alpha);
    if (rules.drawnChoiceBox) {
        // LUNARiA.exe 0x14004ccb0, CARTAGRA.exe 0x140056d80. A box that is lower than its corners need stands lower by half
        // of what is missing; the two boxes over the first one go down with the texts.
        const int high = boxHeight, radius = boxRadius;
        const int lower = high < radius * 2 ? (high + radius * -2) / 2 : 0;
        const float left = number((look.boxX - look.boxCloser) + x), width = number(w + look.boxCloser * 2);
        const int top = (h - high) / 2 + lower + y;
        services_.parts->frame(radius, left, number(top), width, number(high), 1, faded(look.boxColours, alpha));
        if (visible(look.boxOver)) services_.parts->frame(radius, left, number(top + look.choiceDown), width, number(high), 9, faded(look.boxOver, alpha));
        if (visible(look.boxRing)) services_.parts->frame(radius, left, number(top + look.choiceDown), width, number(high), 3, faded(look.boxRing, alpha));
        return;
    }
    if (look.sheet == nullptr) return;
    Image& sheet = *look.sheet;
    Canvas& canvas = *services_.canvas;
    const int middle = std::max(w + 0x14 + (look.boxCloser - look.box[0].w) * 2, 0);
    sheet.prepare();
    canvas.beginBatch(sheet.params, sheet.params.texture, 12);
    sheet.setPlace(0, 0);
    const float top = (sheet.drawY() + number((h - kBoxHeight) / 2 + y + 1)) - 1.0f;
    float left = sheet.drawX() + number(((look.boxX - look.boxCloser) + x));
    const uint32_t colour = static_cast<uint32_t>(std::min(alpha, kFull)) << 24 | 0xffffff;
    for (size_t i = 0; i < look.box.size(); ++i) {
        const Cut& cut = look.box[i];
        const float width = number(i == 1 ? middle : cut.w - kBoxOverlap);
        canvas.batchRect(sheet.params, colour, colour, colour, colour, left, top, width, number(kBoxHeight + 2), cut.x, cut.y, cut.w, cut.h);
        left += width;
    }
    canvas.endBatch(sheet.params);
}

// The scroll bar: a line and a knob, for the two sizes there are. Kanon.exe 0x14004c950, CARTAGRA.exe 0x140057340, AIR.exe
// 0x14004cb90, LUNARiA.exe 0x14004d240.
void OptionsPage::drawBar(int x, int y, int w, int h, float at, int thumb) {
    const OptionsDrawing& look = layout.look;
    if (look.drawBar) return look.drawBar(*this, x, y, w, h, at, thumb);
    const bool small = services_.width == 0x500;
    if (!small && services_.width != 0x780) return;
    const int edge = small ? 2 : 3;
    services_.canvas->fillRectAtTask(number(x - edge + w / 2), number(y + edge), number(edge * 2), number(h - edge * 2), look.barLine, kModeNormal);
    const float left = number(look.barKnobX + x), top = (number(look.barKnobY + y) + at) + number(edge);
    const float width = number(w), height = number(thumb - edge * 2);
    const bool ring = !rules.drawnChoiceBox && small && look.barKnobRing >> 24 != 0;
    services_.parts->frame(look.barKnobRadius, left, top, width, height, 1, look.barKnob);
    services_.parts->frame(look.barKnobRadius, left, top, width, height, 3, ring ? look.barKnobRing : look.barLine);
}

// A tick above a track: 0 a thin one, 1 one with a text or the start value, 2 one that the slider has passed. Kanon.exe
// 0x14004cc80, CARTAGRA.exe 0x140057690, AIR.exe 0x14004cee0, LUNARiA.exe 0x14004d570.
void OptionsPage::drawTick(Parts::Rectangles& plain, int x, int y, int kind, bool grey) {
    const OptionsDrawing& look = layout.look;
    if (look.drawTick) return look.drawTick(*this, plain, x, y, kind, grey);
    const int alpha = grey ? kGrey : kFull, screen = services_.width;
    int length = look.tickLength, markLength = look.tickMarkLength;
    if (screen == 0x500 || screen == 0x780) {
        if (length == 0) length = screen == 0x500 ? 10 : 15;
        if (markLength == 0) markLength = screen == 0x500 ? 12 : 18;
    }
    const int track = screen * 4 / 0x500;
    if (kind == 0) plain.add(number(x), number(y - length), 1.0f, number(length - track), faded(look.tick, alpha));
    if (kind == 1) plain.add(number(x - 2), number(y - markLength), 3.0f, number(markLength - track), faded(look.tickMark, alpha));
    if (kind == 2) plain.add(number(x - 2), number(y - length), 3.0f, number(markLength - track), faded(look.tickOver, alpha));
}

// The groove of steps and sliders, `part` of it filled. Kanon.exe 0x14004ce00, CARTAGRA.exe 0x140057840, AIR.exe 0x14004d090,
// LUNARiA.exe 0x14004d710.
void OptionsPage::drawTrack(int x, int y, int w, float part, bool grey, bool slider) {
    const OptionsDrawing& look = layout.look;
    // A slider without a groove of its own has that of steps.
    if (const auto& own = slider && look.drawTrackOfSlider ? look.drawTrackOfSlider : look.drawTrackOfSteps) {
        own(*this, x, y, w, part, grey);
        return;
    }
    const int alpha = grey ? kGrey : kFull, half = services_.width * 4 / 0x500;
    const auto shade = [&](uint32_t colour) { return faded(colour, alpha); };
    const auto down = [&](uint32_t top, uint32_t bottom) { return Colours{shade(top), shade(top), shade(bottom), shade(bottom)}; };
    y += look.grooveDown;
    const float top = number(y - half), middle = number(y), height = number(half);
    Parts::Rectangles plain(*services_.canvas, 6);
    plain.add(number(x + 1), top, number(w - 2), height, down(look.groove[0], look.groove[1]));
    plain.add(number(x + 1), middle, number(w - 2), height, down(look.groove[1], look.groove[2]));
    if (look.groove[0] == look.groove[2]) {
        plain.add(number(x), top, 1.0f, number(half + half), shade(look.groove[0]));
        plain.add(number((w - 1) + x), top, 1.0f, number(half + half), shade(look.groove[0]));
    }
    if (part != 0.0f) {
        plain.add(number(x), top, number(w) * part, height, down(look.filled[0], look.filled[1]));
        plain.add(number(x), middle, number(w) * part, height, down(look.filled[1], look.filled[2]));
    }
}

}  // namespace nyan::luca
