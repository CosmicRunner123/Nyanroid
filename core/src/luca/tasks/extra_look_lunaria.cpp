// LUNARiA.exe's half of ExtraLook: other pictures than in the other games.
#include "nyan/luca/tasks/extra_look.hpp"

namespace nyan::luca {

namespace {

constexpr int kBackground = 60014, kParts = 60011, kTitles = 60049;
constexpr int kTitleWidth = 440, kTitleHeight = 100;
constexpr int kSign = 64001, kSignWide = 64007;  // on a screen 1280 wide, or not

}  // namespace

// LUNARiA.exe 0x14007b6a0, without 0x14007b9e2 to 0x14007bd9e and 0x14007bee2 to 0x14007bfd6 (ExtraBase::openSeenPictures) and
// the hints (open()). (It opens the picture of the parts twice; nothing asks for the first one, +0x6260, and `parts` is
// +0x6340. The sign, +0x64c8, isn't asked for either.)
void ExtraLook::openLunaria(ImageList& front, int number) {
    const auto opened = [&](int id) {
        Image* const made = front.open(id);
        return made ? front.track(*made) : PicturePointer<Image>();
    };
    if (number > 0) {
        background = opened(kBackground);
        if (background) background->show();
        parts = opened(kParts);
        bigTitle = opened(kTitles);
        bigTitleBelow = opened(kTitles);
        const auto cut = [&](PicturePointer<Image>& title, int y) {
            if (title) title->setPart(0.0f, static_cast<float>(y), 0.0f, static_cast<float>(number * kTitleHeight), kTitleWidth, kTitleHeight);
        };
        cut(bigTitle, 0);
        cut(bigTitleBelow, services_.height);
        if (bigTitle) bigTitle->show();
    }
    sign = opened(services_.width == 1280 ? kSign : kSignWide);
    if (sign) sign->params.color.fill(0xffc8c8c8);
}

}  // namespace nyan::luca
