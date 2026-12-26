// What makes the rows of a page of options: Kanon.exe 0x14004d2d0 to 0x140051dd0. The exe's functions give nothing back; whoever
// adds a row then goes on with the last one of the list, which is what these return.

#include "nyan/luca/options_page.hpp"

#include <string_view>

#include "nyan/common/error.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {

float number(int value) { return static_cast<float>(value); }

// Areas reach over the row by this much at the top and at the bottom where a finger pulls something.
constexpr int kOverRow = 12;
constexpr int kMostChoices = 256;  // there is room for the widths of so many
constexpr float kLeastFree = 45.0f;

// "[120]text": the width, and the text without it. False: there is none. The exe reads an expression between the brackets
// (0x1400c0340); no text that an exe holds has brackets, so only a plain number is read here.
// TODO: 0x1400c0340, the expressions of texts, if a label with one turns up.
bool takeWidth(std::u16string& text, int& width) {
    const size_t open = text.find(u'[');
    if (open == std::u16string::npos) return false;
    size_t at = open + 1;
    const bool minus = at < text.size() && text[at] == u'-';
    if (minus) ++at;
    int value = 0;
    for (; at < text.size() && text[at] != u']'; ++at) {
        if (text[at] < u'0' || text[at] > u'9') fail("a choice of an options page has something else than a number as its width");
        value = value * 10 + (text[at] - u'0');
    }
    width = minus ? -value : value;
    text = text.substr(0, open) + (at < text.size() ? text.substr(at + 1) : std::u16string());
    return true;
}

// The looks of the texts, as every maker puts them into its row.
void setNameLook(OptionsPage::Row& row, const OptionsPage::TextLooks& look) {
    row.nameFont = look[0].font;
    for (size_t i = 0; i < look.size(); ++i) {
        row.nameSize[i] = look[i].size;
        row.nameStretch[i] = look[i].stretch;
        row.spacing[i] = look[i].spacing;
        row.lineSpacing[i] = look[i].lineSpacing;
        row.down[i] = look[i].down + 1;  // the 1 lies in the row, too (+0x70), and is always that
    }
}

void setChoiceLook(OptionsPage::Row& row, const OptionsPage::TextLooks& look) {
    row.choiceFont = look[0].font;
    for (size_t i = 0; i < look.size(); ++i) {
        row.choiceSize[i] = look[i].size;
        row.choiceStretch[i] = look[i].stretch;
    }
}

void setValue(OptionsPage::Row& row, int* value) {
    if (value == nullptr) fail("a row of options without a value");
    row.value = value;
    row.before = *value;
    row.mark = OptionsPage::kNoMark;
}

int countOf(int count, const std::vector<OptionsPage::Texts>& texts) {
    if (count < 0 || count > kMostChoices || (!texts.empty() && texts.size() < static_cast<size_t>(count)))
        fail("a row of options with an impossible number of choices");
    return count;
}

}  // namespace

// What all of them end with: the row's place, and that it can be used. Kanon.exe 0x14004d2d0, CARTAGRA.exe 0x140057d10,
// LUNARiA.exe 0x14004dc10, AIR.exe 0x14004d560.
OptionsPage::Row& OptionsPage::placeRow(Row& row) {
    row.y = nextY;
    row.height = rowHeight;
    row.fixed = row.grey = row.greyBox = row.joined = false;
    row.usable.fill(true);
    row.hidden = [] { return false; };
    row.onAction = nullptr;
    row.onTap = nullptr;
    row.actionSound = row.tapSound = 0;
    nextY += rowGap + rowHeight;
    return row;
}

// Where the choices begin, as every maker below works it out for itself.
int OptionsPage::namesEnd() const { return nameWidth + layout.columnGap + layout.viewLeft; }

// Kanon.exe 0x14004d600, CARTAGRA.exe 0x140058030, LUNARiA.exe 0x14004df20, AIR.exe 0x14004d880.
OptionsPage::Row& OptionsPage::addChoices(const TextLooks& nameLook, const TextLooks& choiceLook, const Texts& name, const Texts& help, int count,
                                          int* value, const std::vector<Texts>& choices, bool lineBelow) {
    Row& row = addRow();
    row.kind = Kind::Choices;
    row.name = name;
    row.help = help;
    setNameLook(row, nameLook);
    setChoiceLook(row, choiceLook);
    row.reversed = count < 0;
    row.places = countOf(count < 0 ? -count : count, choices);
    setValue(row, value);
    row.step = 1;
    row.lowest = 0;
    row.span = (row.places - 1) * row.step;
    row.lineBelow = lineBelow;

    const int width = choicesWidth - insetRight;
    std::array<int, 3> x;
    x.fill(namesEnd());
    for (int i = 0; i < row.places; ++i) {
        const size_t place = static_cast<size_t>(i);
        Texts texts;
        bool given = false;
        for (size_t language = 0; language < 3; ++language) {
            int& own = row.widths[language][place];
            own = ((i + 1) * width) / row.places - (i * width) / row.places;
            if (!choices.empty()) {
                texts[language] = choices[place][static_cast<size_t>(languageWithText(choices[place], static_cast<int>(language)))];
                if (takeWidth(texts[language], own)) given = true;
            }
            row.areas[language].add(i, {number(x[language]), number(nextY), number(own), number(rowHeight)});
            x[language] += own;
        }
        if (!choices.empty()) row.choices.push_back(given ? texts : choices[place]);
    }
    return placeRow(row);
}

// Kanon.exe 0x14004e870, CARTAGRA.exe 0x140059310, LUNARiA.exe 0x14004f120, AIR.exe 0x14004eb70.
OptionsPage::Row& OptionsPage::addChoicesByWidth(const TextLooks& nameLook, const TextLooks& choiceLook, const Texts& name, const Texts& help,
                                                 int count, int* value, const std::vector<Texts>& choices) {
    Row& row = addRow();
    row.kind = Kind::Choices;
    row.name = name;
    row.help = help;
    setNameLook(row, nameLook);
    setChoiceLook(row, choiceLook);
    row.reversed = false;
    row.wraps = false;
    row.places = countOf(count, choices);
    setValue(row, value);
    row.step = 1;
    row.lowest = 0;
    row.span = (count - 1) * row.step;
    row.lineBelow = true;

    const int width = choicesWidth - insetRight;
    std::array<int, 3> all{};
    for (int i = 0; i < count && !choices.empty(); ++i) {
        const Texts& texts = choices[static_cast<size_t>(i)];
        row.choices.push_back(texts);
        for (int language = 0; language < 3; ++language) {
            const size_t l = static_cast<size_t>(language);
            const TextFont* font = services_.fonts->find(choiceLook[l].size, language);
            if (font == nullptr) fail("no font for the choices of an options page");
            const std::u16string& text = texts[static_cast<size_t>(languageWithText(texts, language))];
            const int wide = services_.fonts->width(*font, number(choiceLook[l].size) * choiceLook[l].stretch, text);
            row.widths[l][static_cast<size_t>(i)] = wide;
            all[l] += wide;
        }
    }
    for (size_t l = 0; l < 3 && count > 0; ++l) {
        // Each begins where its text would if they were all written side by side, stretched over the width.
        std::vector<int> from(static_cast<size_t>(count) + 1, 0);
        for (size_t i = 1; i < static_cast<size_t>(count); ++i) from[i] = row.widths[l][i - 1] + from[i - 1];
        from[static_cast<size_t>(count)] = all[l];
        int x = namesEnd();
        for (int i = 0; i < count; ++i) {
            const size_t place = static_cast<size_t>(i);
            int& own = row.widths[l][place];
            if (all[l] != 0) own = (from[place + 1] * width) / all[l] - (from[place] * width) / all[l];
            row.areas[l].add(i, {number(x), number(nextY), number(own), number(rowHeight)});
            x += own;
        }
    }
    return placeRow(row);
}

// Kanon.exe 0x14004f590, CARTAGRA.exe 0x140059ec0, LUNARiA.exe 0x14004fd20, AIR.exe 0x14004f830.
OptionsPage::Row& OptionsPage::addSteps(const TextLooks& nameLook, const TextLooks& labelLook, const Texts& name, const Texts& help, int highest,
                                        int step, int* value, bool wraps, const std::vector<Texts>& labels) {
    Row& row = addRow();
    row.kind = Kind::Steps1;
    row.name = name;
    row.help = help;
    setNameLook(row, nameLook);
    setChoiceLook(row, labelLook);
    row.reversed = highest < 0;
    if (highest < 0) highest = -highest;
    if (step == 0) fail("steps of 0 on an options page");
    row.wraps = wraps;
    row.places = countOf(highest / step + 1, labels);
    setValue(row, value);
    row.step = step;
    row.lowest = 0;
    row.span = highest;
    row.lineBelow = true;

    // Half a place stays free at each side; it grows or shrinks towards 45 pixels.
    const float width = number(choicesWidth - insetRight), places = number(row.places);
    const float least = number(static_cast<int>((kLeastFree - (width - number(row.places - 1) * (width / places)) * 0.5f) + 0.0f));
    row.stepWidth = (width - (least + least)) / places;
    row.stepsFrom = static_cast<int>((width - number(row.places - 1) * row.stepWidth) * 0.5f);

    const float y = number(nextY - kOverRow), height = number(rowHeight + 2 * kOverRow), one = row.stepWidth;
    for (int i = 0; i < row.places; ++i) {
        TouchAreas::Box box;
        if (i == 0) {
            box = {number(namesEnd()) - one * 0.5f, y, number(row.stepsFrom) + one, height};
        } else {
            const float x = (number(row.stepsFrom + namesEnd()) + number(i) * one) - one * 0.5f;
            box = {x, y, i == row.places - 1 ? one * 0.5f + one : one, height};
        }
        for (TouchAreas& areas : row.areas) areas.add(i, box);
        row.choices.push_back(labels.empty() ? Texts{} : labels[static_cast<size_t>(i)]);
    }
    return placeRow(row);
}

// Kanon.exe 0x1400501e0, CARTAGRA.exe 0x14005a9b0, LUNARiA.exe 0x140050820, AIR.exe 0x1400503c0.
OptionsPage::Row& OptionsPage::addLevels(const TextLooks& nameLook, const TextLooks& labelLook, const Texts& name, const Texts& help, int lowest,
                                         int span, float shownAs, int* value, const std::vector<Texts>& labels, const std::u16string& format) {
    Row& row = addRow();
    row.kind = Kind::Steps2;
    row.name = name;
    row.help = help;
    setNameLook(row, nameLook);
    setChoiceLook(row, labelLook);
    row.reversed = false;
    row.wraps = false;
    row.places = countOf(span + 1, labels);
    row.shownAs = shownAs;
    setValue(row, value);
    row.step = 1;
    row.lowest = lowest;
    row.span = (row.places - 1) * row.step;
    // The number takes the room of two characters at the left.
    row.stepWidth = number((choicesWidth - insetRight) - (labelLook[0].size * 2 + 0x48)) / number(span);
    row.stepsFrom = labelLook[0].size * 2 + 0x24;
    row.lineBelow = false;
    row.numberFormat = format;

    const float y = number(nextY - kOverRow), height = number(rowHeight + 2 * kOverRow), one = row.stepWidth;
    const float left = number(row.stepsFrom + namesEnd());
    for (int i = 0; i < row.places; ++i) {
        TouchAreas::Box box;
        if (i == 0)
            box = {(left - one) - one * 0.5f, y, one + one, height};
        else
            box = {(left + number(i) * one) - one * 0.5f, y, i == row.places - 1 ? one + one : one, height};
        for (TouchAreas& areas : row.areas) areas.add(i, box);
        row.choices.push_back(labels.empty() ? Texts{} : labels[static_cast<size_t>(i)]);
    }
    return placeRow(row);
}

// Kanon.exe 0x140051020, CARTAGRA.exe 0x14005b480, LUNARiA.exe 0x1400512e0, AIR.exe 0x140050f10.
OptionsPage::Row& OptionsPage::addSlider(const TextLooks& nameLook, const Texts& name, const Texts& help, int highest, int step, int* value) {
    if (step == 0 || highest / step == 0) fail("a slider without places on an options page");
    int left = namesEnd(), width = choicesWidth - insetRight;
    // The knob's middle goes from the first place to the last. It is the steps' knob that is asked here.
    const OptionsDrawing& look = layout.look;
    if (const int knob = !look.knobOfSteps.empty() ? look.knobOfSteps.w : look.knobW; knob != 0) {
        left += knob / 2;
        width -= knob;
    }
    Row& row = addRow();
    row.kind = Kind::Slider;
    row.name = name;
    row.help = help;
    setNameLook(row, nameLook);
    row.reversed = false;
    row.wraps = false;
    const int last = highest / step;
    row.places = last + 1;
    setValue(row, value);
    row.step = step;
    row.lowest = 0;
    row.span = highest;
    row.stepsFrom = 0;
    row.stepWidth = (number(width) - 0.0f) / number(row.places);
    row.lineBelow = rules.lineBelowSlider;

    const float one = number(width / last), half = one * 0.5f;
    const float y = number(nextY - kOverRow), height = number(rowHeight + 2 * kOverRow);
    for (int i = 0; i < row.places; ++i) {
        const TouchAreas::Box box{number(i) * one + (number(left) - half), y, i == last ? one + one : one, height};
        for (TouchAreas& areas : row.areas) areas.add(i, box);
    }
    return placeRow(row);
}

// Kanon.exe 0x140051c00, CARTAGRA.exe 0x14005bf80, LUNARiA.exe 0x140051ce0, AIR.exe 0x140051a80.
void OptionsPage::addHint(int hint, uint64_t keys, const Texts& texts, int sound, const std::array<int, 3>& widths) {
    if (sound == 0)
        for (const std::unique_ptr<Row>& row : rows_) {
            if (hint == kRowAction && row->onAction) sound = row->actionSound;
            if (hint == kRowHelp && row->onHelp) sound = row->helpSound;
            if (hint == kRowExtra1 && row->onExtra1) sound = row->extra1Sound;
        }
    hints.add(hint, keys, texts, sound, -1, widths);
}

}  // namespace nyan::luca
