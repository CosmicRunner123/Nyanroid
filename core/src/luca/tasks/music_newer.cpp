// What the music rooms of HarmoniaFHD.exe, planetarian_SnowGlobe.exe and KOUSAI_TOSHI.exe have of their own.
#include <algorithm>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_list.hpp"
#include "nyan/luca/tasks/music.hpp"
#include "nyan/luca/title_text.hpp"

namespace nyan::luca {

namespace {

PicturePointer<Image> opened(ImageList& list, int id) {
    Image* const made = list.open(id);
    return made ? list.track(*made) : PicturePointer<Image>();
}

void drawAt(const PicturePointer<Image>& picture, int x, int y, int alpha = 255) {
    if (!picture) return;
    picture->setPlace(x, y);
    picture->draw(alpha);
}

bool under(const ItemSelect::Item& item, const ItemSelect::Cursor& cursor) { return item.index == cursor.item; }

constexpr int kHint = 0;                    // the hint that closes the page
constexpr int kTitleBoxWidth = 0x2a7;       // planetarian_SnowGlobe.exe
constexpr uint32_t kGold = 0xffc39128, kGoldShadow = 0xff87641e;
constexpr uint32_t kSlate = 0xff32506e;     // HarmoniaFHD.exe

}  // namespace

const std::u16string& Music::inLanguage(const std::array<std::u16string, kMostLanguages>& texts) const {
    return texts[static_cast<size_t>(languageWithText(texts, static_cast<int>(engine_.language)))];
}

// ---- HarmoniaFHD.exe

void Music::openSheet() {
    if (const PicturePointer<Image> background = opened(pictures_, 60032)) background->show();
    const auto cut = [this](float v, float w, float h) {
        PicturePointer<Image> piece = opened(pictures_, 60033);
        if (piece) piece->setSource(0.0f, v, w, h);
        return piece;
    };
    unheardRow_ = cut(934.0f, 558.0f, 80.0f);
    if (unheardRow_) unheardRow_->color.fill(0x80ffffff);
    row_ = cut(934.0f, 558.0f, 80.0f);
    playingRow_ = cut(1094.0f, 558.0f, 80.0f);
    light_ = cut(1014.0f, 558.0f, 80.0f);
    sign_ = cut(1174.0f, 54.0f, 54.0f);
    panel_ = cut(474.0f, 774.0f, 460.0f);
    panelPlaying_ = cut(14.0f, 774.0f, 460.0f);
    rule_ = cut(0.0f, 1039.0f, 7.0f);  // (two of them there, cut alike: one for the first fifteen pieces)
    title_.create(width, 1, 0, 0);
    title_.baseSize = 52;
    title_.baseColour = kSlate;
    credits_[0].create(width, 4, 0, 0);
    credits_[0].baseSize = 40;
    credits_[0].lineSpacing = 12;
    credits_[0].baseColour = kSlate;
}

// 0x140082d50.
void Music::drawOfSheet(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const bool open = !item.hidden && item.usable, plays = open && item.choice.value2 == playing_;
    drawAt(plays ? playingRow_ : open ? row_ : unheardRow_, left, top);
    if (under(item, cursor)) drawAt(light_, left, top, list_.glow(cursor));
    if (plays) drawAt(sign_, left + 18, top + 13);
    list_.drawItemText(item);
}

// 0x140082fe0: the panel, and what plays under it.
void Music::drawWritten() {
    const bool sounds = engine_.sound->music().busy();
    if (const PicturePointer<Image>& panel = sounds ? panelPlaying_ : panel_) {
        panel->setPlace(1096, 551);
        panel->drawRect();
    }
    const auto found = std::find_if(pieces_.begin(), pieces_.end(), [this](const MusicTrack& one) { return one.number != 0 && one.number == playing_; });
    if (!sounds || found == pieces_.end()) return;
    drawAt(rule_, 155, 629);
    drawAt(rule_, 155, 940);
    const auto write = [](Text& text, const std::u16string& words, int y) {
        text.clear();
        text.setRawText(words, -1);
        text.x = 169;
        text.y = y;
        text.draw(255);
    };
    write(title_, inLanguage(shownTitles(*found, static_cast<int>(TitleUse::Marked))), 564);
    write(credits_[0], inLanguage(found->credits[0]), 675);
}

// ---- planetarian_SnowGlobe.exe

void Music::openTitleBox() {
    if (Image* const background = look_.background.get()) background->open(60005);
    plate_ = opened(pictures_, 60002);
    if (plate_) {
        plate_->setPlace(width - static_cast<int>(plate_->width), 0x1f7);
        plate_->show();
    }
    title_.create(kTitleBoxWidth, 1, 300, 0);
    title_.centred = true;
    credits_[0].create(kTitleBoxWidth, 4, 300, 0);
    for (Text* text : {&title_, &credits_[0]}) {
        text->baseColour = 0xffffffff;
        text->setStyle(1, kGoldShadow);
    }
}

// 0x140089430.
void Music::drawOnLine(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const bool open = !item.hidden && item.usable;
    ItemSelect::Caption& caption = open ? item.caption : item.caption2;
    const uint32_t colour = open ? musicRules_.textColour : musicRules_.unheardColour;
    caption.colour = colour;
    if (open && item.choice.value2 == playing_ && engine_.exe) {
        const int size = item.caption.size[0];
        const float x = item.x + static_cast<float>((32 - size) / 2 - 1);
        const float y = item.y + (item.height - 32.0f) / 2.0f + static_cast<float>((32 - size) / 2);
        if (const TextFont* const font = services_.fonts->find(size, 0)) {
            services_.fonts->draw(*font, x, y, static_cast<float>(size), kGold, utf8ToUtf16(engine_.exe->string(musicRules_.noteSign)));
        }
    }
    if (under(item, cursor)) {
        const uint32_t glow = static_cast<uint32_t>(std::min(list_.glow(cursor), 255));
        caption.colour = LanguageList::over(colour, glow << 24 | (kGold & 0xffffff));
        const int size = caption.size[static_cast<size_t>(engine_.language)];
        const int shift = caption.shiftX == kUnset ? 0 : caption.shiftX;
        engine_.canvas->fillRectAtTask(static_cast<float>(static_cast<int>(item.x) + caption.left + shift),
                                       static_cast<float>(static_cast<int>(item.y) + (static_cast<int>(item.height) - size) / 2 + size + 2),
                                       static_cast<float>(static_cast<int>(item.width) - caption.right - caption.left), 2.0f, kGold, kModeNormal);
    }
    list_.drawItemText(item);
}

// In 0x140088b70: the piece that plays, on the picture beside the list.
void Music::drawTitleBox() {
    if (playing_ <= 0 || !plate_ || !engine_.exe) return;
    const auto found = std::find_if(pieces_.begin(), pieces_.end(), [this](const MusicTrack& one) { return one.number == playing_; });
    if (found == pieces_.end()) return;
    constexpr std::array<int, kMostLanguages> kTitleSizes{27, 25, 25, 25, 25}, kCreditSizes{25, 22, 22, 25, 25}, kCreditSpacing{6, 9, 9, 6, 6};
    const size_t language = static_cast<size_t>(engine_.language);
    const int left = static_cast<int>(plate_->left()), top = static_cast<int>(plate_->top());

    std::u16string title = inLanguage(shownTitles(*found, static_cast<int>(TitleUse::Marked)));
    for (const auto& [what, with] : musicRules_.replaced) {  // the sizes written into the titles fit the list, not this box
        const std::u16string from = utf8ToUtf16(engine_.exe->string(what)), to = utf8ToUtf16(engine_.exe->string(with));
        for (size_t at = 0; !from.empty() && (at = title.find(from, at)) != std::u16string::npos; at += to.size()) title.replace(at, from.size(), to);
    }
    title_.clear();
    title_.baseSize = kTitleSizes[language];
    title_.spaceWidth = language == 0 ? 0 : 6;
    title_.setRawText(title, -1);
    title_.x = left;
    title_.y = top + (56 - title_.textHeight()) / 2;
    title_.draw(255);

    Text& credits = credits_[0];
    credits.clear();
    credits.baseSize = kCreditSizes[language];
    credits.lineSpacing = kCreditSpacing[language];
    credits.setRawText(inLanguage(found->credits[0]), -1);
    credits.x = left + (kTitleBoxWidth - credits.widest) / 2;
    credits.y = top + 56 + (112 - credits.textHeight()) / 2;
    credits.draw(255);
}

// ---- KOUSAI_TOSHI.exe

void Music::openBars() {
    plate_ = opened(basePictures_, 60229);  // drawn by draw(), not with the others
    constexpr int kBars[4][3] = {{60218, 60217, 60219}, {60224, 60223, 60225}, {60221, 60220, 60222}, {60227, 60226, 60228}};
    for (size_t kind = 0; kind < bars_.size(); ++kind) {
        for (size_t length = 0; length < 3; ++length) bars_[kind][length] = opened(pictures_, kBars[kind][length]);
    }
    opened(pictures_, 60255);  // (+0x9c58: nothing that was read draws it)
}

// 0x1400b9bc0.
void Music::drawWhole(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const bool english = engine_.language == Language::English;
    const size_t length = item.choice.value < 24 ? 0 : english ? 2 : 1;
    item.width = item.choice.value + 1 > 24 ? english ? 1270.0f : 1024.0f : 808.0f;
    const bool plays = !item.hidden && item.usable && item.choice.value2 == playing_;
    drawAt(bars_[plays ? 1 : 0][length], left, top);
    if (under(item, cursor)) drawAt(bars_[plays ? 3 : 2][length], left, top, list_.glow(cursor));
    item.caption.colour = plays ? 0xffffffff : 0xff000000;
    item.caption.style = 0;
    list_.drawItemText(item);
}

// The titles have sizes in them that fit the list: "\$S\(.*\)" (0x1404f1ed8), from the first to the last bracket.
std::u16string Music::withoutTags(std::u16string title) {
    const size_t from = title.find(u"$S("), to = title.rfind(u')');
    if (from != std::u16string::npos && to != std::u16string::npos && to > from) title.erase(from, to - from + 1);
    return title;
}

// ---- all three

void Music::addNewerHint() {
    GuideButtons& row = look_.hints[ExtraLook::kRight];
    if (musicRules_.rows == MusicRules::Rows::Sheet) {
        row.setColours(0xff65728a, 0xff64738c);
        // As wide in every language as in the one that needs most.
        const auto& texts = fixedText(*engine_.exe, FixedText::HintClose);
        int widest = 0;
        for (int language = 0; language < languageCount(engine_.game); ++language) {
            const int size = services_.style->guide.size[static_cast<size_t>(language)];
            const TextFont* const font = services_.fonts->find(size, language);
            if (font) widest = std::max(widest, size + services_.fonts->width(*font, static_cast<float>(size), texts[static_cast<size_t>(language)], language));
        }
        std::array<int, kMostLanguages> widths;
        widths.fill(widest);
        row.setWidths(kHint, widths);
    } else if (musicRules_.rows == MusicRules::Rows::Whole) {
        row.setTextColours({0xff000000, 0xff000000, 0}, std::array<uint32_t, 3>{0x3c000000, 0x3c000000, 0});
    }
}

}  // namespace nyan::luca
