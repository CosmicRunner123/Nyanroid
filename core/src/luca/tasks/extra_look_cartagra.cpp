// CARTAGRA.exe's half of ExtraLook: other pictures than in the other games.
#include "nyan/luca/tasks/extra_look.hpp"

namespace nyan::luca {

namespace {

constexpr int kBackground = 60003, kTitles = 60019, kArrows = 60016, kList = 60021;
constexpr int kTitleWidth = 400, kTitleHeight = 112;
constexpr int kMovies = 2;  // the only title that is another one in English and Chinese: the fifth row of the sheet

}  // namespace

// CARTAGRA.exe 0x1400d2560, without 0x1400d2964 to 0x1400d2d8e and 0x1400d30c4 to 0x1400d3286 (ExtraBase::openSeenPictures)
// and the hints (open()).
void ExtraLook::openCartagra(ImageList& front, int number) {
    const auto opened = [&](int id) {
        Image* const made = front.open(id);
        return made ? front.track(*made) : PicturePointer<Image>();
    };
    background = opened(kBackground);
    if (background) background->show();
    if (number >= 0) {
        for (PicturePointer<Image>& one : languageTitles) one = opened(kTitles);
        bigTitleBelow = opened(kTitles);
        for (size_t i = 0; i < languageTitles.size(); ++i) {
            Image* const one = languageTitles[i].get();
            if (!one) continue;
            const int row = number == kMovies && i != 0 ? 4 : number;
            one->setPart(0.0f, 0.0f, 0.0f, static_cast<float>(row * kTitleHeight), kTitleWidth, kTitleHeight);
            one->onlyLanguage = static_cast<int8_t>(i);
            one->show();
        }
        if (bigTitleBelow) {
            bigTitleBelow->setPart(0.0f, static_cast<float>(services_.height), 0.0f, static_cast<float>(number * kTitleHeight), kTitleWidth,
                                   kTitleHeight);
        }
    }
    sign = opened(kArrows);
    list = opened(kList);
}

}  // namespace nyan::luca
