// The base's own pictures on the pages behind the title's "extras": how much has been seen, and the number of the page.
#include "nyan/luca/tasks/extra_base.hpp"

namespace nyan::luca {

// Part of Kanon.exe 0x14007be70 (at 0x14007c3a0 to 0x14007c9a0); the numbers of AIR.exe 0x14007c5b0 are the same. In the exe
// a page of kind -1 has only the digits; no page that calls drawSeen() is one.
void ExtraBase::openSeenPictures(ImageList& pictures, ImageList& front) {
    using Look = ExtraRules::SeenLook;
    if (rules_.seenLook == Look::Unknown) return;
    if (!stage) fail("Luca System: a page without a stage");
    const auto open = [](ImageList& list, int id) {
        Image* const made = list.open(id);
        return made ? list.track(*made) : PicturePointer<Image>();
    };
    const auto cut = [](const PicturePointer<Image>& picture, float u, float v, float w, float h) {
        if (picture) picture->setSource(u, v, w, h);
    };
    captionOfAll_ = open(pictures, rules_.captionPicture);
    // The digits are missing while the system menu is open (0x14168f8d0 in Kanon.exe).
    digits_.reset();
    hundred_.reset();
    const bool withDigits = !stage->systemMenu().startedWithParents();
    // (Where the exes take references to a picture they have open already, here it is opened again: it looks the same.)
    switch (rules_.seenLook) {
        case Look::Unknown: break;
        case Look::TwoCaptions:
            captionOfGroup_ = open(pictures, rules_.captionPicture);
            pageDigits_ = open(front, rules_.digitPicture);
            cut(pageDigits_, 0.0f, 84.0f, 32.0f, 40.0f);
            cut(captionOfAll_, 0.0f, 840.0f, 464.0f, 60.0f);
            cut(captionOfGroup_, 0.0f, 780.0f, 464.0f, 60.0f);
            if (captionOfAll_) captionOfAll_->show();
            if (captionOfGroup_) captionOfGroup_->show();
            if (withDigits) digits_ = open(front, rules_.digitPicture);
            cut(digits_, 0.0f, 0.0f, 30.0f, 32.0f);
            break;
        case Look::LanguageCaption:  // LUNARiA.exe 0x14007b6a0, only the captions of a page with a number above 0
            for (int i = 0; i < 3; ++i) {
                PicturePointer<Image>& one = languageCaptions_[static_cast<size_t>(i)];
                one = open(pictures, rules_.digitPicture + i);
                cut(one, 0.0f, 0.0f, 830.0f, 100.0f);
            }
            if (withDigits) digits_ = open(front, rules_.digitPicture);
            cut(digits_, 868.0f, 0.0f, 42.0f, 100.0f);
            break;
        case Look::LanguageRows:
            for (int i = 0; i < 3; ++i) languageCaptions_[static_cast<size_t>(i)] = open(pictures, rules_.captionPicture + i);
            pageDigits_ = open(front, rules_.digitPicture);
            cut(pageDigits_, 0.0f, 572.0f, 40.0f, 56.0f);
            if (withDigits) digits_ = open(front, rules_.digitPicture);
            cut(digits_, 0.0f, 466.0f, 34.0f, 56.0f);
            break;
        case Look::TopRight:  // CARTAGRA.exe 0x1400d2560: seven rows; 0, 2, 4 are the captions here, 6 the digits
            for (int i = 0; i < 3; ++i) {
                PicturePointer<Image>& one = languageCaptions_[static_cast<size_t>(i)];
                one = open(pictures, rules_.captionPicture);
                if (!one) continue;
                const int row = one->canvasHeight() / 7;
                cut(one, 0.0f, static_cast<float>(row * i * 2), static_cast<float>(one->canvasWidth()), static_cast<float>(row));
                one->show();
            }
            if (withDigits) {
                hundred_ = open(front, rules_.digitPicture);
                digits_ = open(front, rules_.digitPicture);
            }
            cut(hundred_, 0.0f, 672.0f, 32.0f, 112.0f);
            cut(digits_, 32.0f, 672.0f, 44.0f, 112.0f);
            break;
    }
}

void ExtraBase::drawCell(Image* picture, int x, int y, int width, int index) {
    if (!picture) return;
    const float u = picture->sourceX, v = picture->sourceY;
    picture->setSource(static_cast<float>(width * index) + u, v, static_cast<float>(width),
                       static_cast<float>(static_cast<int>(picture->height)));
    picture->setPlace(x, y);
    picture->drawRect();
    picture->sourceX = u;
    picture->sourceY = v;
}

void ExtraBase::drawSeen(int x, int y, int group) {
    using Look = ExtraRules::SeenLook;
    if (rules_.seenLook == Look::Unknown) return;
    Image* const ofLanguage = languageCaptions_[static_cast<size_t>(services_.language)].get();
    if (rules_.seenLook == Look::LanguageCaption) {  // LUNARiA.exe 0x14007cb70
        const int percent = percentSeen(group < 0 ? -1 : group);
        if (Image* const caption = group == -1 && rules_.captionPicture != rules_.digitPicture ? captionOfAll_.get() : ofLanguage) {
            caption->setPlace(1090, y + rules_.seenY);
            caption->drawRect();
        }
        const int step = services_.width == 1280 ? 30 : 42;
        const int last = rules_.lastDigitX >= 0 ? rules_.lastDigitX : services_.width * 1223 / 1280 - step - 52;
        y += rules_.seenY;
        drawCell(digits_.get(), last, y, 42, percent % 10);
        if (percent > 9) drawCell(digits_.get(), last - step, y, 42, percent / 10 % 10);
        if (percent > 99) drawCell(digits_.get(), last - 2 * step, y, 42, percent / 100 % 10);
        return;
    }
    if (rules_.seenLook == Look::LanguageRows) {
        // guess: as far from the right edge as the page's title is from the left one, on its line (extra_look.cpp)
        constexpr int kMargin = 32;
        const int percent = percentSeen(group < 0 ? -1 : group);
        if (ofLanguage) {
            const int row = ofLanguage->canvasHeight() / 2, w = ofLanguage->canvasWidth();
            ofLanguage->setSource(0.0f, static_cast<float>(group == -1 ? 0 : row), static_cast<float>(w), static_cast<float>(row));
            ofLanguage->setPlace(services_.width - w - kMargin, y + 36);
            ofLanguage->drawRect();
        }
        const int last = services_.width - 77 - kMargin;
        drawCell(digits_.get(), last, y + 35, 34, percent % 10);
        if (percent > 9) drawCell(digits_.get(), last - 34, y + 35, 34, percent / 10 % 10);
        if (percent > 99) drawCell(digits_.get(), last - 68, y + 35, 34, percent / 100 % 10);
        return;
    }
    if (rules_.seenLook == Look::TopRight) {  // CARTAGRA.exe 0x1400d3b00
        const int percent = percentSeen(-1);
        if (ofLanguage) {
            ofLanguage->setPlace(services_.width - ofLanguage->canvasWidth(), 0);
            ofLanguage->draw(255);
        }
        // (Then it moves the third language's caption to 0, 1, where nobody sees it.)
        if (!digits_) return;
        drawCell(digits_.get(), 1786, 0, 44, percent % 10);
        if (percent > 9) drawCell(digits_.get(), 1742, 0, 44, percent / 10 % 10);
        if (percent > 99) drawCell(hundred_.get(), 1710, 0, 32, 0);
        return;
    }
    const int percent = percentSeen(group < 0 ? -1 : group);
    Image* const caption = (group == -1 ? captionOfAll_ : captionOfGroup_).get();
    if (caption) {
        const bool english = rules_.englishCaption && services_.language == Language::English;
        if (rules_.englishCaption) {
            caption->setSource(0.0f, group == -1 ? 840.0f : 780.0f, english ? 520.0f : 464.0f, 60.0f);
        }
        caption->setPlace(english ? 740 : 796, y + 28);
        caption->draw(255);
    }
    if (!digits_) return;
    if (!rules_.digitsMove) x = 0;
    // Three cells of 30, the last at 1190.
    drawCell(digits_.get(), x + 1190, y + 38, 30, percent % 10);
    if (percent > 9) drawCell(digits_.get(), x + 1160, y + 38, 30, percent / 10 % 10);
    if (percent > 99) drawCell(digits_.get(), x + 1130, y + 38, 30, percent / 100 % 10);
}

void ExtraBase::drawPageNumber(int y, int page, int pages) {
    if (pages <= 1) return;
    if (rules_.seenLook == ExtraRules::SeenLook::LanguageRows) {  // guess: the same place on a screen half as large again
        drawCell(pageDigits_.get(), 898, y + 1012, 40, page + 1);
        drawCell(pageDigits_.get(), 940, y + 1012, 40, 10);
        drawCell(pageDigits_.get(), 982, y + 1012, 40, pages);
        return;
    }
    y += 675;
    drawCell(pageDigits_.get(), 596, y, 32, page + 1);
    drawCell(pageDigits_.get(), 624, y, 32, 10);
    drawCell(pageDigits_.get(), 652, y, 32, pages);
}

}  // namespace nyan::luca
