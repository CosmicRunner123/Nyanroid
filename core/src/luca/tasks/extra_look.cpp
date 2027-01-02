#include "nyan/luca/tasks/extra_look.hpp"

#include "nyan/luca/exe_image.hpp"

namespace nyan::luca {

ExtraLookRules extraLookRulesFor(LucaGame game) {
    switch (game) {
        // 0x14007be70
        case LucaGame::Kanon: return {true, 60008, 60009, 60004, {0, 88, 0, 0, 1280, 50}, {64120, 64120}};
        // 0x14007c5b0, the strip at 0x14007cbe2
        case LucaGame::Air: return {true, 60011, 60012, 0, {445, 76, 0, 720, 390, 60}, {64001, 64007}};
        // guess: LOOPERS.exe as LUNARiA.exe, SummerPocketsRB.exe with a title on its background. Data: the pictures. Not checked in either.
        case LucaGame::Loopers: {
            ExtraLookRules rules;
            rules.simple = {60029, 60033, 60036};
            rules.titleWidth = 504, rules.titleHeight = 128;
            return rules;
        }
        case LucaGame::SummerPocketsRB: {
            ExtraLookRules rules;
            rules.simple = {60051, 0, 64060};
            rules.titleWidth = 632, rules.titleHeight = 114;
            rules.titleY = -12;  // guess: above the background's line
            return rules;
        }
        default: return {};  // CARTAGRA.exe, LUNARiA.exe and the three in extra_look_newer.cpp have theirs in their own functions
    }
}

ExtraLook::ExtraLook(Services& services)
    : hints{GuideButtons(services), GuideButtons(services), GuideButtons(services), GuideButtons(services)},
      services_(services),
      rules_(extraLookRulesFor(services.game)), written_(services), writtenBelow_(services) {}

void ExtraLook::placeTitle(PicturePointer<ImageRef>& which, int number, int y) {
    if (which) which->setPart(0.0f, static_cast<float>(y), 0.0f, static_cast<float>(number * 120), 421, 120);
}

void ExtraLook::showTitleBelow(int number) {
    if (services_.game == LucaGame::Harmonia) {  // 0x14007abe0
        showsBelow_ = true;
        return;
    }
    if (!rules_.known && services_.game != LucaGame::SummerPocketsRB) return;
    placeTitle(titleBelow, number, services_.height);
    if (titleBelow) titleBelow->show();
    if (services_.game == LucaGame::SummerPocketsRB && bigTitleBelow) bigTitleBelow->show();
}

void ExtraLook::open(ImageList& front, int number) {
    const auto opened = [&](int id) {
        Image* const made = front.open(id);
        return made ? front.track(*made) : PicturePointer<Image>();
    };
    const auto cellOf = [&](const PicturePointer<Image>& sheet) {
        return sheet ? front.track(front.add(*sheet)) : PicturePointer<ImageRef>();
    };
    if (rules_.known) {
        if (number >= 0) {
            frame = opened(rules_.frame);
            parts = opened(rules_.parts);
            if (rules_.strip != 0) stripPicture = opened(rules_.strip);
            title = cellOf(parts);
            titleBelow = cellOf(parts);
            for (PicturePointer<ImageRef>& cell : cells) cell = cellOf(parts);
            if (number == 0) {
                strip = cellOf(rules_.strip != 0 ? stripPicture : parts);
                const std::array<int, 6>& s = rules_.stripPart;
                if (strip) {
                    strip->setPart(static_cast<float>(s[0]), static_cast<float>(s[1]), static_cast<float>(s[2]), static_cast<float>(s[3]),
                                   s[4], s[5]);
                    strip->show();
                }
            }
            placeTitle(title, number, 0);
            placeTitle(titleBelow, number, services_.height);
            if (title) title->show();
        }
        sign = opened(rules_.sign[services_.width == 1280 ? 0 : 1]);
    } else if (services_.game == LucaGame::Cartagra) {
        openCartagra(front, number);
    } else if (services_.game == LucaGame::SummerPocketsRB) {
        background = opened(rules_.simple[0]);
        if (background) background->show();
        if (number >= 0) {
            const auto titleAt = [&](int y) {
                PicturePointer<Image> made = opened(rules_.simple[2]);
                if (made) made->setPart(0.0f, static_cast<float>(y + rules_.titleY), 0.0f, static_cast<float>(number * rules_.titleHeight), rules_.titleWidth, rules_.titleHeight);
                return made;
            };
            bigTitle = titleAt(0);
            bigTitleBelow = titleAt(services_.height);
            if (bigTitle) bigTitle->show();
        }
        sign = opened(64012);
    } else if (services_.game == LucaGame::Lunaria || services_.game == LucaGame::Loopers) {
        openLunaria(front, number);
    } else if (services_.game == LucaGame::Harmonia) {
        openHarmonia(front, number);
    } else if (services_.game == LucaGame::SnowGlobe) {
        openSnowGlobe(front, number);
    } else if (services_.game == LucaGame::KousaiToshi) {
        openKousai(front, number);
    }
    hints[kLeft].setUp(GuideButtons::kLeft);
    hints[kRight].setUp(GuideButtons::kRight);
    for (const auto& [row, side] : {std::pair{kLeftBelow, GuideButtons::kLeft}, std::pair{kRightBelow, GuideButtons::kRight}}) {
        GuideButtons& below = hints[row];
        below.setUp(side);
        // (The exe reads the fader's start value; setUp() has just put it.)
        below.place.y.put(static_cast<float>(services_.height) + below.place.y.value());
    }
    if (services_.game == LucaGame::SnowGlobe) {  // 0x14007fee0, its end
        for (GuideButtons& row : hints) {
            row.setColours(0xffffd269, 0xffaa7300);
            row.setTextColours({0xffffffff, 0xffffffff, 0}, std::array<uint32_t, 3>{0x50ffffff, 0x50ffffff, 0});
        }
    }
}

}  // namespace nyan::luca
