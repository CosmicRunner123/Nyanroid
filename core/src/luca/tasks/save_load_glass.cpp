// The page to save and load as LITBUS_WIN32.exe draws it (SaveLoadRules::Look::LittleBusters): the head 0x534dc0, the strips
// 0x535260, the frame 0x535320 and the row of marks 0x5355e0. The page itself is 0x4a76e0, 0x4a7bd0; what opens it 0x4a3150.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"

namespace nyan::luca {

namespace {

constexpr int kHead = 0x84;
constexpr int kTextX = 0xd0;
constexpr uint64_t kDots = 0x79f5f8, kQuickJapanese = 0x79f67c, kQuickEnglish = 0x79f694;
constexpr uint64_t kJapaneseDate = 0x79f6a0;
constexpr uint64_t kMonths = 0x79f70c;  // twelve addresses

// The four colours of the head, for loading and for saving.
struct Colours {
    uint32_t box, light, outline;
};
constexpr Colours kLoadColours = {0xffff5a28, 0xffffc88c, 0xffffa078}, kSaveColours = {0xff1e82ff, 0xff8cd7ff, 0xff64b4ff};

float real(int value) { return static_cast<float>(value); }

uint32_t part(int alpha, int most, uint32_t colour) { return static_cast<uint32_t>(std::min(alpha * most / 0xff, 0xff)) << 24 | colour; }

}  // namespace

// 0x534dc0, `number` from 1 on.
void SaveLoad::drawInfoEarly(int number, bool known) {
    const Colours& colours = mode() == kSave ? kSaveColours : kLoadColours;
    FontStore& fonts = *engine_.fonts;
    const bool english = engine_.language == Language::English;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, real(width), real(kHead), colours.box, kModeNormal);
    if (Image* cells = lightBox_.get(); cells && cells->texture) {
        const int wide = width * 0x2eb / 960;
        engine_.parts->smallGlass(*cells->texture, 206, 6, wide, 0x77, 0, 0x64ffffff);
        engine_.parts->smallGlass(*cells->texture, 206, 6, wide, 0x77, 1, colours.light);
    }
    const auto draw = [&](int x, int y, int size, uint32_t colour, const std::u16string& text) {
        if (const TextFont* font = fonts.find(size)) fonts.draw(*font, real(x), real(y), real(size), colour, text);
    };
    const auto drawOutlined = [&](int x, int y, int size, const std::u16string& text) {
        const TextFont* const font = fonts.find(size);
        if (!font) return;
        fonts.drawOutline(*font, real(x), real(y), StringLook::plain(real(size), colours.outline), text, 2);
        fonts.draw(*font, real(x), real(y), real(size), 0xffffffff, text);
    };
    char line[64];
    draw(kTextX, 0x1a, 0x18, colours.outline, utf8ToUtf16(exeText(kDots)));
    if (number < rules_.quick()) {
        std::snprintf(line, sizeof line, "No.%3d", number);
        drawOutlined(8, 8, 0x20, utf8ToUtf16(line));
    } else if (english) {
        drawOutlined(8, 0xc, 0x1c, utf8ToUtf16(exeText(kQuickEnglish)));
    } else {
        drawOutlined(0xc, 0xc, 0x18, utf8ToUtf16(exeText(kQuickJapanese)));
    }

    if (!known || !written(number)) {
        wordsOf_ = -1;
        return;
    }
    const Image* const picture = pictures_[static_cast<size_t>(number)].get();
    if (!picture || picture->stateNow() == -1) return;
    const SaveInfo& info = save(number).info();
    const SaveDate& date = info.date;
    if (english) {
        const int month = date.month - 1 < 0 || date.month - 1 > 11 ? 0 : date.month - 1;
        const std::string name = exeText(engine_.exe->u32(kMonths + 4 * static_cast<uint64_t>(month)));
        std::snprintf(line, sizeof line, "%s %d, %04d", name.c_str(), date.day, date.year);
        draw(8, 0x38, 0x18, 0xffffffff, utf8ToUtf16(line));
    } else {
        // "%04d...%2d...%2d...": the words between are the exe's.
        std::string text = exeText(kJapaneseDate);
        const auto put = [&text](const char* mark, const char* format, int value) {
            char digits[16];
            std::snprintf(digits, sizeof digits, format, value);
            if (const size_t at = text.find(mark); at != std::string::npos) text.replace(at, std::string_view(mark).size(), digits);
        };
        put("%04d", "%04d", date.year);
        put("%2d", "%2d", date.month);
        put("%2d", "%2d", date.day);
        draw(8, 0x38, 0x18, 0xffffffff, utf8ToUtf16(text));
    }
    std::snprintf(line, sizeof line, "%2d:%02d:%02d", date.hour, date.minute, date.second);
    draw(0x50, 0x58, 0x18, 0xffffffff, utf8ToUtf16(line));

    const int language = english ? 1 : 0;
    const SaveInfo::Page& page = info.pages[static_cast<size_t>(language)];
    draw(kTextX, 8, 0x18, 0xff000000, utf8ToUtf16(page.chapter));
    words_.baseSize = 0x18;
    words_.lineSpacing = 4;
    words_.baseColour = 0xff000000;
    if (number != wordsOf_ || language != wordsLanguage_) {
        words_.clear();
        words_.language = language;
        words_.setText(utf8ToUtf16(page.text), 1);
        wordsLanguage_ = language;
        words_.x = kTextX;
        words_.y = 0x2c;
    }
    words_.draw(0xff);
    wordsOf_ = number;
}

// 0x535260: white at both sides of a page, which fades to the outside. (The exe draws them for every page that is in the picture
// and moves them with it; here they stay.)
void SaveLoad::drawStripsEarly(int x) {
    constexpr uint32_t kFrom = 0xffffff, kTo = 0xc8ffffff;
    engine_.canvas->fillRectAtTask(real(x - 0x1e), real(kHead), 20.0f, real(height - 0xa0), std::array<uint32_t, 4>{kFrom, kTo, kFrom, kTo}, kModeNormal);
    engine_.canvas->fillRectAtTask(real(x + 0x4a1), real(kHead), 20.0f, real(height - 0x9c), std::array<uint32_t, 4>{kTo, kFrom, kTo, kFrom}, kModeNormal);
}

// 0x535320: three lines around the place, and a light over it.
void SaveLoad::drawFrameEarly(int x, int y, int alpha) {
    const int wide = engine_.style->thumbnailWidth, high = engine_.style->thumbnailHeight;
    const bool still = !hasFocus() || asking();
    const uint32_t line = (still ? 0xff000000 : 0xa0000000) | (mode() == kSave ? 0xf0dcff : 0xfff0dc);
    for (int i = 1; i <= 3; ++i) {
        const float left = real(x - i), top = real(y - i), w = real(wide + 2 * i), h = real(high + 2 * i);
        engine_.canvas->fillRectAtTask(left, top, w, 1.0f, line, kModeNormal);
        engine_.canvas->fillRectAtTask(left, top + h - 1.0f, w, 1.0f, line, kModeNormal);
        engine_.canvas->fillRectAtTask(left, top + 1.0f, 1.0f, h - 2.0f, line, kModeNormal);
        engine_.canvas->fillRectAtTask(left + w - 1.0f, top + 1.0f, 1.0f, h - 2.0f, line, kModeNormal);
    }
    if (still) return;
    engine_.canvas->fillRectAtTask(real(x - 3), real(y - 3), real(wide + 6), real(high + 6), part(alpha, 0x78, 0xa0c8c8), kModeAdd);
}

// In 0x4a76e0: the arrows pulse together, a second for each time, and are away while something else has the input.
void SaveLoad::drawTurnButtonEarly(ItemSelect::Item& item) {
    const double now = engine_.clock->counter();
    if (!hasFocus() || asking() || arrowsSince_ < 0.0) arrowsSince_ = now;
    if (!hasFocus() || asking() || !item.normal) return;
    constexpr double kPi = 3.1415927410125732;
    item.normal->drawPlain(static_cast<int>(std::cos((now - arrowsSince_ + 30.0) * kPi / 30.0) * 127.0 + 128.0));
}

// 0x5355e0. `at`: where the mark of the page is, also while it is drawn along.
void SaveLoad::drawMarksEarly(int count, int x, int w, float at) {
    early_.marksX = x;
    early_.marksWidth = w;
    if (count <= 0) return;
    if (early_.dragMark >= 0)  // 0x53568b
        at = static_cast<float>(list_.slideX.now(engine_)) * real(w) / real(width * count) + real(x);
    const int top = height - 0x18, step = w / count;
    const uint32_t colour = mode() == kSave ? kSaveColours.box : kLoadColours.box;
    engine_.canvas->fillRectAtTask(real(x), real(top), real(w), 20.0f, std::array<uint32_t, 4>{0xc8ffffff, 0xc8ffffff, 0xffffff, 0xffffff}, kModeNormal);
    const int place = static_cast<int>(at);
    if (mode() != kQuickLoad) {
        if (Image* cells = lightBox_.get(); cells && cells->texture) {
            engine_.parts->smallGlass(*cells->texture, place + 3, top + 4, step - 6, 0x11, 1, colour);
            engine_.parts->smallGlass(*cells->texture, place + 3, top + 4, step - 6, 0x11, 2, 0xb4ffffff);
        }
    }
    Image* const numbers = numbers_.get();
    if (!numbers || step == 0) return;
    const int now = static_cast<int>(real(place - x) / real(step) + 0.5f);
    for (int i = 0; i < count; ++i) {
        const int left = x - 0x10 + static_cast<int>(real(i * w / count) + real(step) * 0.5f);
        numbers->setPart(real(left), real(top), 0.0f, real((i + 1) * 0x18), 0x20, 0x18);
        const uint32_t ink = i == now ? 0xffffffff : colour;
        numbers->color = {ink, ink, ink, ink};
        numbers->drawRect();
    }
}

}  // namespace nyan::luca
