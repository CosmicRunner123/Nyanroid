// The rows of the options screens of the games that came with HarmoniaFHD.exe, planetarian_SnowGlobe.exe and KOUSAI_TOSHI.exe: what each
// page's function gives to the makers of rows. Written down by running those functions (private/tools).
#include "options_rows_data.hpp"

namespace nyan::luca {

namespace {

using M = OptionRow::Maker;

// The places are this exe's own, not those of the build another game's addresses are counted in.
std::vector<OptionsTabRows> ownWords(std::vector<OptionsTabRows> tabs) {
    const auto mark = [](OptionWords& words) {
        for (uint32_t& at : words.at) {
            if (at != 0) at |= OptionWords::kOwn;
        }
    };
    for (OptionsTabRows& tab : tabs) {
        mark(tab.name);
        for (OptionRow& row : tab.rows) {
            mark(row.name), mark(row.help);
            for (OptionWords& choice : row.choices) mark(choice);
        }
    }
    return tabs;
}

}  // namespace

// clang-format off

// ---- HarmoniaFHD.exe
constexpr OptionsPage::TextLooks kHarmoniaLook0{{{nullptr, 44, 1.0f, -1, 0, 0}, {nullptr, 44, 1.0f, -1, 0, 0}, {nullptr, 44, 1.0f, -1, 0, 0}}};  // 0x140558f40
constexpr OptionsPage::TextLooks kHarmoniaLook1{{{nullptr, 40, 1.0f, 0, 0, 0}, {nullptr, 40, 1.0f, 0, 0, 0}, {nullptr, 40, 1.0f, 0, 0, 0}}};  // 0x140558fa0
constexpr OptionsPage::TextLooks kHarmoniaLook2{{{nullptr, 40, 1.0f, 10, 0, 0}, {nullptr, 40, 1.0f, 5, 0, 0}, {nullptr, 40, 1.0f, 10, 0, 0}}};  // 0x140559060
constexpr OptionsPage::TextLooks kHarmoniaLook3{{{nullptr, 44, 1.0f, -1, 0, 0}, {nullptr, 40, 1.0f, -1, 0, 0}, {nullptr, 44, 1.0f, -1, 0, 0}}};  // 0x140559120
constexpr OptionsPage::TextLooks kHarmoniaLook4{{{nullptr, 37, 1.0f, 0, 0, 0}, {nullptr, 37, 1.0f, 0, 0, 0}, {nullptr, 37, 1.0f, 0, 0, 0}}};  // 0x140559000
constexpr OptionsPage::TextLooks kHarmoniaLook5{{{nullptr, 35, 1.0f, -5, 0, 0}, {nullptr, 35, 1.0f, -5, 0, 0}, {nullptr, 35, 1.0f, -5, 0, 0}}};  // 0x1405592a0

std::vector<OptionsTabRows> harmoniaTabs() {
    return ownWords({
        // 0x1402eb300
        {OptionsTab::Basic, {{0x4813d8, 0x481420, 0x481410}}, {
             {M::Choices, &Options::skipAll, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x481488, 0x481480, 0x4814d0}}, {},
                            {{{0x481440, 0x481428, 0x481460}}, {{0x481450, 0x48147c, 0x481474}}}},
             {M::Choices, &Options::keepVoice, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x472e20, 0x481548, 0x472e40}}, {},
                            {{{0x4814a8, 0x4814f8, 0x4814d8}}, {{0x481528, 0x481510, 0x481550}}}},
             {M::Choices, &Options::firstCursor, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x4813e0, 0x481618, 0x481600}}, {},
                            {{{0x481588, 0x481570, 0x4815c8}}, {{0x4815a8, 0x4815e8, 0x4815d8}}}},
             {M::Choices, &Options::rumble, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 4, 1, true, false, false, {{0x481398, 0x481658, 0x481750}}, {},
                            {{{0x480760, 0x481638, 0x481630}}, {{0x481644, 0x481640, 0x481644}}, {{0x48164c, 0x481648,
               0x48164c}}, {{0x481654, 0x481650, 0x481674}}}},
        }},
        // 0x1402ed8d0
        {OptionsTab::Text1, {{0x482688, 0x48267c, 0x4826a0}}, {
             {M::Choices, &Options::language, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook2}, 3, 1, true, false, false, {{0x482698, 0x4826b0, 0x4826a8}}, {},
                            {{{0x4715d8, 0, 0}}, {{0, 0x4715e8, 0}}, {{0, 0, 0x4715f0}}}},
             {M::ChoicesByWidth, &Options::font, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 5, 1, true, false, false, {{0x482750, 0x482744, 0x482768}}, {},
                            {{{0x4826c8, 0x4826c0, 0}}, {{0x4826e0, 0x4826d8, 0}}, {{0x482700, 0x4826f8, 0}}, {{0x482720,
               0x482718, 0}}, {{0x482738, 0x48272c, 0}}}},
             {M::Choices, &Options::secondFont, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 3, 1, true, false, false, {{0x482750, 0x482744, 0x482768}}, {},
                            {{{0x4826c8, 0x4826c0, 0x482760}}, {{0x4826e0, 0x4826d8, 0x482778}}, {{0x482720, 0x482718,
               0x482770}}}},
             {M::Steps, &Options::windowTransparency, -1, {.all = &kHarmoniaLook3}, {.all = &kHarmoniaLook4}, -256, 16, false, false, false, {{0x4827c8, 0x4827b0, 0x4827f8}}, {},
                            {{{0x482790, 0x482784, 0x482790}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {{0x4827a4, 0x48279c, 0x4827a4}}}},
             {M::Choices, &Options::readTexts, -1, {.all = &kHarmoniaLook3}, {.all = &kHarmoniaLook1}, -2, 1, true, false, false, {{0x482828, 0x482878, 0x482858}}, {{0, 0x482840, 0}},
                            {{{0x4827e8, 0x480778, 0x482818}}, {{0x482808, 0x482820, 0x48281c}}}},
             {M::Steps, &Options::readColour, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook4}, 20, 1, false, true, false, {{0x4828b8, 0x4828d8, 0x4828c8}}, {},
                            {{{0x482678, 0x482670, 0x482678}}, {}, {}, {}, {{0x48288c, 0x482884, 0x482894}}, {}, {}, {},
               {{0x482890, 0x48289c, 0x482898}}, {}, {}, {}, {{0x4828ac, 0x4828a4, 0x4828ac}}, {}, {}, {}, {{0x4828b4,
               0x4828b0, 0x4828c4}}, {}, {}, {}, {{0x482678, 0x482670, 0x482678}}}},
        }},
        // 0x1402ef430
        {OptionsTab::Text2, {{0x482c68, 0x482c98, 0x482c90}}, {
             {M::Steps, &Options::textSpeed, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook4}, -17, 1, false, false, false, {{0x482cd8, 0x482cc8, 0x482d00}}, {},
                            {{{0x482ca8, 0x482ca0, 0x482cb8}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {{0x482cb0, 0x482cc0, 0x482cbc}}}},
             {M::Steps, &Options::characterWait, -1, {.all = &kHarmoniaLook3}, {.all = &kHarmoniaLook4}, 15, 1, false, false, false, {{0x482c78, 0x482d50, 0x482d80}}, {},
                            {{{0x482cf0, 0x482d20, 0x482d10}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {{0x482d40, 0x482d30, 0x482d68}}}},
             {M::Steps, &Options::baseWait, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook4}, 12, 1, false, false, false, {{0x482dc0, 0x482df8, 0x482de0}}, {},
                            {{{0x482d74, 0x482d98, 0x482d74}}, {}, {}, {}, {{0x482d90, 0x482da8, 0x482d90}}, {}, {}, {},
               {{0x482da0, 0x482db8, 0x482da0}}, {}, {}, {}, {{0x482db0, 0x482dd4, 0x482db0}}}},
        }},
        // 0x1402f0680
        {OptionsTab::Sound, {{0x482e10, 0x482e08, 0x482e34}}, {
             {M::Slider, &Options::masterVolume, -1, {.all = &kHarmoniaLook0}, {}, 32768, 2048, false, false, false, {{0x482e20, 0x482e50, 0x482e40}}, {},
                            {}},
             {M::Slider, &Options::voiceVolume, -1, {.all = &kHarmoniaLook0}, {}, 32768, 2048, false, false, false, {{0x482e68, 0x481548, 0x482e60}}, {},
                            {}},
             {M::Slider, &Options::musicVolume, -1, {.all = &kHarmoniaLook0}, {}, 16384, 1024, false, false, false, {{0x476728, 0x476728, 0x482e84}}, {},
                            {}},
             {M::Slider, &Options::effectVolume, -1, {.all = &kHarmoniaLook0}, {}, 32768, 2048, false, false, false, {{0x482e78, 0x482e9c, 0x482e90}}, {},
                            {}},
             {M::Slider, &Options::systemVolume, -1, {.all = &kHarmoniaLook0}, {}, 16384, 1024, false, false, false, {{0x482eb0, 0x482ea0, 0x482ed0}}, {},
                            {}},
        }},
        // 0x1402f0be0
        {OptionsTab::Voice, {{0x482e68, 0x481548, 0x482e60}}, {
        }},
        // 0x1402f12a0
        {OptionsTab::Keyboard, {{0x482ee0, 0x482f18, 0x482f0c}}, {
             {M::Choices, &Options::skipKeyToggles, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x482fa0, 0x482f90, 0x482fd0}}, {},
                            {{{0x482f38, 0x482f28, 0x482f60}}, {{0x482f50, 0x482f80, 0x482f70}}}},
             {M::Choices, &Options::rewindKeyToggles, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x482fb8, 0x482ff0, 0x482fe0}}, {},
                            {{{0x482f38, 0x482f28, 0x482f60}}, {{0x482f50, 0x482f80, 0x482f70}}}},
             {M::Choices, &Options::saveKey, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x483068, 0x483064, 0x483088}}, {},
                            {{{0x483010, 0x483000, 0x483038}}, {{0x483020, 0x483058, 0x483048}}}},
             {M::Choices, &Options::loadKey, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 3, 1, true, false, false, {{0x4830d8, 0x4830f8, 0x4830f0}}, {},
                            {{{0x483010, 0x483000, 0x483038}}, {{0x483070, 0x4830a0, 0x483090}}, {{0x4830c0, 0x4830b0,
               0x4830e0}}}},
             {M::Choices, &Options::upKey, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, -2, 1, true, false, false, {{0x483128, 0x483118, 0x483158}}, {},
                            {{{0x483110, 0x481638, 0x481630}}, {{0x472ef8, 0x472f10, 0x483100}}}},
        }},
        // 0x1402f1dc0
        {OptionsTab::Mouse, {{0x483168, 0x48319c, 0x483194}}, {
             {M::Choices, &Options::rightClick, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x483238, 0x483228, 0x48325c}}, {},
                            {{{0x4831b8, 0x4831a8, 0x4831f8}}, {{0x4831d8, 0x483218, 0x483208}}}},
             {M::Choices, &Options::bothButtons, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x483178, 0x483248, 0x483280}}, {},
                            {{{0x483110, 0x481638, 0x481630}}, {{0x4830c0, 0x4830b0, 0x4830e0}}}},
             {M::Choices, &Options::wheelButton, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 3, 1, true, false, false, {{0x483268, 0x4832a0, 0x483290}}, {},
                            {{{0x483110, 0x481638, 0x481630}}, {{0x4831d8, 0x483218, 0x483208}}, {{0x4831b8, 0x4831a8,
               0x4831f8}}}},
             {M::Choices, &Options::wheelUp, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 3, 1, true, false, false, {{0x4832d8, 0x483318, 0x483300}}, {},
                            {{{0x483110, 0x481638, 0x481630}}, {{0x472ef8, 0x472f10, 0x483100}}, {{0x4832c8, 0x4832b8,
               0x4832f0}}}},
             {M::Choices, &Options::wheelDown, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 3, 1, true, false, false, {{0x483348, 0x483388, 0x483370}}, {},
                            {{{0x483110, 0x481638, 0x481630}}, {{0x4831d8, 0x483218, 0x483208}}, {{0x483338, 0x483328,
               0x483360}}}},
             {M::Choices, &Options::sideButtons, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x4833d8, 0x483428, 0x483410}}, {},
                            {{{0x483110, 0x481638, 0x481630}}, {{0x4833b0, 0x483398, 0x4833f8}}}},
             {M::Choices, &Options::gestures, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x483138, 0x483450, 0x483480}}, {},
                            {{{0x480760, 0x481638, 0x481630}}, {{0x483448, 0x483440, 0x48345c}}}},
             {M::Choices, &Options::snapPointer, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x4834f0, 0x4834e0, 0x4835c0}}, {},
                            {{{0x483468, 0x483000, 0x4834a8}}, {{0x483490, 0x4834d0, 0x4834c0}}}},
        }},
        // 0x1402ec8d0
        {OptionsTab::Touch, {{0x481b80, 0x481b78, 0x481b90}}, {
             {M::Choices, &Options::dragReversed, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, false, false, false, {{0x481b98, 0x481480, 0x4814d0}}, {},
                            {{{0x481b8c, 0, 0}}, {{0x481ba4, 0, 0}}}},
             {M::Choices, &Options::dragReversed, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, -2, 1, true, false, false, {{0x481bb0, 0x481ba8, 0x481bdc}}, {},
                            {{{0x481b8c, 0, 0}}, {{0x481ba4, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, false, false, false, {{0x481bc0, 0x481c00, 0x481be8}}, {},
                            {{{0x481b8c, 0, 0}}, {{0x481ba4, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, -2, 1, true, false, false, {{0x481c20, 0x481c10, 0x481cc8}}, {},
                            {{{0x481b8c, 0, 0}}, {{0x481ba4, 0, 0}}}},
        }},
        // 0x1402f35c0
        {OptionsTab::System, {{0x4838a8, 0x4838c8, 0x4838c0}}, {
             {M::Choices, &Options::fullScreen, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook1}, 2, 1, true, false, false, {{0x4837e8, 0x483940, 0x483930}}, {},
                            {{{0x4838d8, 0x4838d0, 0x483900}}, {{0x4838e8, 0x483920, 0x483910}}}},
             {M::Steps, &Options::windowSize, -1, {.all = &kHarmoniaLook0}, {.all = &kHarmoniaLook5}, 16, 1, false, false, false, {{0x483888, 0x483998, 0x483af8}}, {},
                            {{{0x483954, 0x48394c, 0x483960}}, {}, {{0x48395c, 0, 0}}, {}, {{0x483970, 0, 0}}, {}, {{0x483968,
               0, 0}}, {}, {{0x48397c, 0, 0}}, {}, {{0x483974, 0, 0}}, {}, {{0x48398c, 0, 0}}, {}, {{0x483984, 0, 0}}, {},
               {{0x4839a4, 0, 0}}}},
        }},
    });
}

// ---- planetarian_SnowGlobe.exe
constexpr OptionsPage::TextLooks kSnowGlobeLook0{{{nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}}};  // 0x140583d70
constexpr OptionsPage::TextLooks kSnowGlobeLook1{{{nullptr, 27, 1.0f, 0, 0, 0}, {nullptr, 27, 1.0f, 0, 0, 0}, {nullptr, 27, 0.95f, 0, 0, 0}, {nullptr, 27, 1.0f, 0, 0, 0}, {nullptr, 27, 1.0f, 0, 0, 0}}};  // 0x140583eb0
constexpr OptionsPage::TextLooks kSnowGlobeLook2{{{nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 28, 1.0f, 0, 0, -1}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}}};  // 0x140583e10
constexpr OptionsPage::TextLooks kSnowGlobeLook3{{{nullptr, 22, 1.0f, 0, 0, 0}, {nullptr, 22, 1.0f, 0, 0, 0}, {nullptr, 22, 1.0f, 0, 0, 0}, {nullptr, 22, 1.0f, 0, 0, 0}, {nullptr, 22, 1.0f, 0, 0, 0}}};  // 0x140583f50
constexpr OptionsPage::TextLooks kSnowGlobeLook4{{{nullptr, 27, 1.0f, 0, 0, 0}, {nullptr, 27, 1.0f, 0, 0, 0}, {nullptr, 27, 1.0f, 0, 0, 0}, {nullptr, 27, 1.0f, 0, 0, 0}, {nullptr, 27, 1.0f, 0, 0, 0}}};  // 0x140583ff0
constexpr OptionsPage::TextLooks kSnowGlobeLook5{{{nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 0.95f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}}};  // 0x140584130
constexpr OptionsPage::TextLooks kSnowGlobeLook6{{{nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 28, 1.0f, -1, 0, 0}, {nullptr, 28, 1.0f, -1, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}}};  // 0x1405841d0
constexpr OptionsPage::TextLooks kSnowGlobeLook7{{{nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 28, 0.85f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}}};  // 0x140584270

std::vector<OptionsTabRows> snowGlobeTabs() {
    return ownWords({
        // 0x1403116a0
        {OptionsTab::Basic, {{0x4a70c0, 0x4a70b8, 0x4a70d8, 0x4a70c8, 0x4a70f8}}, {
             {M::Choices, &Options::skipAll, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4a7190, 0x4a7184, 0x4a71b8, 0x4a71ac, 0x4a71d0}}, {},
                            {{{0x4a70e8, 0x4a7120, 0x4a7108, 0x4a7150, 0x4a7138}}, {{0x4a7168, 0x4a7164, 0x4a717c, 0x4a7174,
               0x4a7174}}}},
             {M::Steps, &Options::skipSpeed, -1, {.all = &kSnowGlobeLook2}, {.all = &kSnowGlobeLook3}, 8, 1, false, false, false, {{0x4a7098, 0x4a7240, 0x4a7220, 0x4a7270, 0x4a7258}}, {{0, 0, 0x4a7208, 0, 0}},
                            {{{0x4a71c8, 0x4a71e0, 0x4a71d8, 0x4a71f0, 0x4a71f0}}, {}, {}, {}, {}, {}, {}, {}, {{0x4a71e8,
               0x4a71fc, 0x4a71f4, 0x4a7218, 0x4a7218}}}},
             {M::ChoicesByWidth, &Options::keepVoice, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x495750, 0x4a73ac, 0x4a7398, 0x495780, 0x495798}}, {},
                            {{{0x4a72a0, 0x4a7288, 0x4a72e8, 0x4a72c8, 0x4a7330}}, {{0x4a7308, 0x4a7350, 0x4a7340, 0x4a7378,
               0x4a7368}}}},
             {M::Choices, &Options::firstCursor, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4a7068, 0x4a74a8, 0x4a7488, 0x4a74d8, 0x4a74c0}}, {},
                            {{{0x4a73d0, 0x4a73b8, 0x4a7400, 0x4a73f0, 0x4a7430}}, {{0x4a7410, 0x4a7450, 0x4a7440, 0x4a7478,
               0x4a7468}}}},
             {M::Choices, &Options::rumble, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 4, 1, true, false, false, {{0x4a7048, 0x4a7578, 0x4a7550, 0x4a75b0, 0x4a7598}}, {},
                            {{{0x4a59b8, 0x4a74f8, 0x4a74ec, 0x4a7508, 0x4a7500}}, {{0x4a7514, 0x4a7510, 0x4a7520, 0x4a7514,
               0x4a7514}}, {{0x4a7518, 0x4a7534, 0x4a7528, 0x4a7518, 0x4a7518}}, {{0x4a753c, 0x4a7538, 0x4a7544, 0x4a7540,
               0x4a753c}}}},
        }},
        // 0x140314640
        {OptionsTab::Text1, {{0x4a92f8, 0x4a92f0, 0x4a9310, 0x4a9308, 0x4a9308}}, {
             {M::Choices, &Options::language, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook4}, 5, 1, true, false, true, {{0x4a9324, 0x4a9318, 0x4a9334, 0x4a932c, 0x4a9350}}, {},
                            {}},
             {M::ChoicesByWidth, &Options::font, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 5, 1, true, false, false, {{0x4a9400, 0x4a9430, 0x4a9418, 0x4a9440, 0x4a9438}}, {},
                            {{{0x4a9340, 0x4a9368, 0x4a9358, 0, 0}}, {{0x4a9378, 0x4a9370, 0x4a93a8, 0, 0}}, {{0x4a9390,
               0x4a93c8, 0x4a93b8, 0, 0}}, {{0x4a93d8, 0x4a93d0, 0x4a93d0, 0, 0}}, {{0x4a93f0, 0x4a93e4, 0x4a9410, 0, 0}}}},
             {M::Choices, &Options::secondFont, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 3, 1, true, false, false, {{0x4a9400, 0x4a9430, 0x4a9418, 0x4a9440, 0x4a9438}}, {},
                            {{{0x4a9340, 0x4a9368, 0x4a9358, 0x4a9450, 0x4a9448}}, {{0x4a9378, 0x4a9370, 0x4a93a8, 0x4a9468,
               0x4a9458}}, {{0x4a93d8, 0x4a93d0, 0x4a93d0, 0x4a947c, 0x4a9474}}}},
             {M::Steps, &Options::windowTransparency, -1, {.all = &kSnowGlobeLook5}, {.all = &kSnowGlobeLook3}, -256, 16, false, false, false, {{0x4a94d8, 0x4a94c0, 0x4a9508, 0x4a94f8, 0x4a9530}}, {},
                            {{{0x4a9490, 0x4a9484, 0x4a94a4, 0x4a9490, 0x4a9490}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {}, {}, {}, {}, {{0x4a949c, 0x4a94b4, 0x4a94ac, 0x4a949c, 0x4a949c}}}},
             {M::Choices, &Options::readTexts, -1, {.all = &kSnowGlobeLook6}, {.all = &kSnowGlobeLook1}, -2, 1, true, false, false, {{0x4a9580, 0x4a95c0, 0x4a95a8, 0x4a95f0, 0x4a95d0}}, {{0, 0x4a9560, 0x4a9598, 0, 0}},
                            {{{0x4a9520, 0x4a59c8, 0x4a59c8, 0x4a9550, 0x4a7500}}, {{0x4a9540, 0x4a9558, 0x4a9558, 0x4a9554,
               0x4a9578}}}},
             {M::Steps, &Options::readColour, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook3}, 20, 1, false, true, false, {{0x4a9680, 0x4a9670, 0x4a96a0, 0x4a9690, 0x4a97a0}}, {},
                            {{{0x4a92e0, 0x4a92d8, 0x4a92e8, 0x4a92e0, 0x4a92e4}}, {}, {}, {}, {{0x4a9614, 0x4a960c, 0x4a961c,
               0x4a9618, 0x4a9628}}, {}, {}, {}, {{0x4a9624, 0x4a9634, 0x4a962c, 0x4a9640, 0x4a963c}}, {}, {}, {}, {{0x4a964c,
               0x4a9644, 0x4a9654, 0x4a964c, 0x4a964c}}, {}, {}, {}, {{0x4a9650, 0x4a9664, 0x4a965c, 0x4a966c, 0x4a9668}}, {},
               {}, {}, {{0x4a92e0, 0x4a92d8, 0x4a92e8, 0x4a92e0, 0x4a92e4}}}},
        }},
        // 0x140316420
        {OptionsTab::Text2, {{0x4a9cd8, 0x4a9ccc, 0x4a9cf0, 0x4a9ce8, 0x4a9ce8}}, {
             {M::Steps, &Options::textSpeed, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook3}, -17, 1, false, false, false, {{0x4a9d08, 0x4a9cf8, 0x4a9d30, 0x4a9d20, 0x4a9d20}}, {},
                            {{{0x4a71c8, 0x4a71e0, 0x4a71d8, 0x4a71f0, 0x4a71f0}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {}, {}, {}, {}, {}, {{0x4a71e8, 0x4a71fc, 0x4a71f4, 0x4a7218, 0x4a7218}}}},
             {M::Steps, &Options::characterWait, -1, {.all = &kSnowGlobeLook7}, {.all = &kSnowGlobeLook3}, 15, 1, false, false, false, {{0x4a9c50, 0x4a9df0, 0x4a9e30, 0x4a9e20, 0x4a9e58}}, {{0, 0, 0x4a9e08, 0, 0}},
                            {{{0x4a9d60, 0x4a9d50, 0x4a9d80, 0x4a9d70, 0x4a9d70}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {}, {}, {}, {{0x4a9db0, 0x4a9da0, 0x4a9dd0, 0x4a9dc0, 0x4a9dc0}}}},
             {M::Steps, &Options::baseWait, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook3}, 12, 1, false, false, false, {{0x4a9ed8, 0x4a9f18, 0x4a9f00, 0x4a9f38, 0x4a9ed8}}, {},
                            {{{0x4a9e4c, 0x4a9e7c, 0x4a9e70, 0x4a9e4c, 0x4a9e4c}}, {}, {}, {}, {{0x4a9e8c, 0x4a9e84, 0x4a9ea0,
               0x4a9e8c, 0x4a9e8c}}, {}, {}, {}, {{0x4a9e94, 0x4a9ebc, 0x4a9eb0, 0x4a9e94, 0x4a9e94}}, {}, {}, {}, {{0x4a9ecc,
               0x4a9ec4, 0x4a9ef0, 0x4a9ecc, 0x4a9ecc}}}},
        }},
        // 0x140317710
        {OptionsTab::Sound, {{0x4a9f28, 0x4a9f50, 0x4a9f4c, 0x4a9f68, 0x4a9f68}}, {
             {M::Choices, nullptr, 3, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4aa008, 0x4aa038, 0x4aa028, 0x4aa058, 0x4aa048}}, {},
                            {{{0x4a9f58, 0x4a9f80, 0x4a9f70, 0x4a9fa8, 0x4a9f90}}, {{0x4a9fd0, 0x4a9fc0, 0x4a9ff8, 0x4a9fe8,
               0x4aa018}}}},
             {M::Slider, &Options::masterVolume, -1, {.all = &kSnowGlobeLook0}, {}, 32768, 2048, false, false, false, {{0x4aa078, 0x4aa068, 0x4aa0a0, 0x4aa090, 0x4aa0b8}}, {},
                            {}},
             {M::Slider, &Options::voiceVolume, -1, {.all = &kSnowGlobeLook0}, {}, 32768, 2048, false, false, false, {{0x4aa0a8, 0x4a73ac, 0x4aa0d0, 0x4aa0c8, 0x4aa0e8}}, {},
                            {}},
             {M::Slider, &Options::musicVolume, -1, {.all = &kSnowGlobeLook0}, {}, 16384, 1024, false, false, false, {{0x4999e8, 0x4999e8, 0x4aa0d8, 0x4999e8, 0x4999e8}}, {},
                            {}},
             {M::Slider, &Options::effectVolume, -1, {.all = &kSnowGlobeLook0}, {}, 32768, 2048, false, false, false, {{0x4aa100, 0x4aa0f8, 0x4aa120, 0x4aa110, 0x4aa110}}, {},
                            {}},
             {M::Slider, &Options::systemVolume, -1, {.all = &kSnowGlobeLook0}, {}, 16384, 1024, false, false, false, {{0x4aa140, 0x4aa130, 0x4aa160, 0x4aa150, 0x4aa180}}, {},
                            {}},
        }},
        // 0x140317e10
        {OptionsTab::Voice, {{0x4aa0a8, 0x4a73ac, 0x4aa0d0, 0x4aa0c8, 0x4aa174}}, {
        }},
        // 0x140318560
        {OptionsTab::Keyboard, {{0x4aa1d0, 0x4aa1c0, 0x4aa1e8, 0x4aa1e0, 0x4aa204}}, {
             {M::Choices, &Options::skipKeyToggles, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4aa298, 0x4aa2d8, 0x4aa2c0, 0x4aa300, 0x4aa2e8}}, {},
                            {{{0x4aa1f0, 0x4aa220, 0x4aa210, 0x4aa240, 0x4aa230}}, {{0x4aa260, 0x4aa250, 0x4aa280, 0x4aa270,
               0x4aa2b0}}}},
             {M::Choices, &Options::rewindKeyToggles, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4aa320, 0x4aa310, 0x4aa348, 0x4aa338, 0x4aa370}}, {},
                            {{{0x4aa1f0, 0x4aa220, 0x4aa210, 0x4aa240, 0x4aa230}}, {{0x4aa260, 0x4aa250, 0x4aa280, 0x4aa270,
               0x4aa2b0}}}},
             {M::Choices, &Options::saveKey, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4aa3f8, 0x4aa3f4, 0x4aa3f4, 0x4aa408, 0x4aa400}}, {},
                            {{{0x4aa360, 0x4aa398, 0x4a74ec, 0x4aa388, 0x4a7500}}, {{0x4aa3b8, 0x4aa3a8, 0x4aa3e0, 0x4aa3d0,
               0x4aa3d0}}}},
             {M::ChoicesByWidth, &Options::loadKey, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 3, 1, true, false, false, {{0x4aa528, 0x4aa520, 0x4aa520, 0x4aa538, 0x4aa530}}, {},
                            {{{0x4aa420, 0x4aa398, 0x4aa410, 0x4aa448, 0x4aa438}}, {{0x4aa468, 0x4aa458, 0x4aa490, 0x4aa480,
               0x4aa4c0}}, {{0x4aa4a8, 0x4aa4f0, 0x4aa4d0, 0x4aa510, 0x4aa500}}}},
             {M::Choices, &Options::upKey, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, -2, 1, true, false, false, {{0x4aa590, 0x4aa580, 0x4aa5b0, 0x4aa5a0, 0x4aa5f0}}, {},
                            {{{0x4aa558, 0x4a74f8, 0x4a74ec, 0x4a7508, 0x4a7500}}, {{0x495858, 0x495870, 0x4aa540, 0x4aa570,
               0x4aa560}}}},
        }},
        // 0x1403193d0
        {OptionsTab::Mouse, {{0x4aa600, 0x4aa634, 0x4aa62c, 0x4aa644, 0x4aa63c}}, {
             {M::Choices, &Options::rightClick, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, -2, 1, true, false, false, {{0x4aa730, 0x4aa720, 0x4aa748, 0x4aa740, 0x4aa770}}, {},
                            {{{0x4aa660, 0x4aa650, 0x4aa690, 0x4aa680, 0x4aa6c8}}, {{0x4aa6a8, 0x4aa6f0, 0x4aa6d8, 0x4aa710,
               0x4aa700}}}},
             {M::Choices, &Options::bothButtons, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4aa610, 0x4aa798, 0x4aa778, 0x4aa7c0, 0x4aa7b0}}, {},
                            {{{0x4aa558, 0x4a74f8, 0x4a74ec, 0x4a7508, 0x4a7500}}, {{0x4aa4a8, 0x4aa4f0, 0x4aa758, 0x4aa510,
               0x4aa500}}}},
             {M::ChoicesByWidth, &Options::wheelButton, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 3, 1, true, false, false, {{0x4aa880, 0x4aa868, 0x4aa8a8, 0x4aa898, 0x4aa8d8}}, {},
                            {{{0x4aa7e0, 0x4aa7d0, 0x4aa410, 0x4aa808, 0x4aa7f8}}, {{0x4aa660, 0x4aa830, 0x4aa818, 0x4aa680,
               0x4aa6c8}}, {{0x4aa6a8, 0x4aa858, 0x4aa840, 0x4aa710, 0x4aa700}}}},
             {M::ChoicesByWidth, &Options::wheelUp, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 3, 1, true, false, false, {{0x4aa968, 0x4aa9b8, 0x4aa990, 0x4aa9e0, 0x4aa9c8}}, {},
                            {{{0x4aa8c0, 0x4aa7d0, 0x4aa908, 0x4aa808, 0x4aa7f8}}, {{0x495858, 0x495870, 0x4aa8e8, 0x4aa570,
               0x4aa560}}, {{0x4aa928, 0x4aa918, 0x4aa950, 0x4aa940, 0x4aa980}}}},
             {M::ChoicesByWidth, &Options::wheelDown, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 3, 1, true, false, false, {{0x4aaa78, 0x4aaa68, 0x4aaaa8, 0x4aaa90, 0x4aaaf8}}, {},
                            {{{0x4aa8c0, 0x4aa7d0, 0x4aaa18, 0x4aa808, 0x4aa7f8}}, {{0x4aa660, 0x4aa650, 0x4aa690, 0x4aa680,
               0x4aa6c8}}, {{0x4aa9f8, 0x4aaa38, 0x4aaa28, 0x4aaa58, 0x4aaa48}}}},
             {M::ChoicesByWidth, &Options::sideButtons, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4aabf8, 0x4aac50, 0x4aac30, 0x4aac80, 0x4aac68}}, {},
                            {{{0x4aaad0, 0x4aab30, 0x4aab10, 0x4aab68, 0x4aab50}}, {{0x4aab98, 0x4aab80, 0x4aabd8, 0x4aabc0,
               0x4aac18}}}},
             {M::Choices, &Options::gestures, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4aa5d0, 0x4aacc0, 0x4aacb4, 0x4aace0, 0x4aacd0}}, {},
                            {{{0x4a59b8, 0x4a74f8, 0x4a74ec, 0x4a7508, 0x4a7500}}, {{0x4aac9c, 0x4aac94, 0x4aacac, 0x4aaca4,
               0x4aaca4}}}},
             {M::ChoicesByWidth, &Options::snapPointer, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4aadc8, 0x4aadb8, 0x4aae00, 0x4aade8, 0x4aaed0}}, {},
                            {{{0x4aad00, 0x4aacf0, 0x4aad28, 0x4aad18, 0x4aad58}}, {{0x4aad40, 0x4aad88, 0x4aad68, 0x4aada8,
               0x4aad98}}}},
        }},
        // 0x1403135b0
        {OptionsTab::Touch, {{0x4a80f8, 0x4a80ec, 0x4a8110, 0x4a8104, 0x4a811c}}, {
             {M::Choices, &Options::dragReversed, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, false, false, false, {{0x4a8128, 0x4a7184, 0x4a71b8, 0x4a71ac, 0x4a71d0}}, {},
                            {{{0x4a8118, 0, 0, 0, 0}}, {{0x4a8134, 0, 0, 0, 0}}}},
             {M::Choices, &Options::dragReversed, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, -2, 1, true, false, false, {{0x4a8140, 0x4a8138, 0x4a8158, 0x4a814c, 0x4a8184}}, {},
                            {{{0x4a8118, 0, 0, 0, 0}}, {{0x4a8134, 0, 0, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, false, false, false, {{0x4a8168, 0x4a81a0, 0x4a8190, 0x4a81c8, 0x4a81b0}}, {},
                            {{{0x4a8118, 0, 0, 0, 0}}, {{0x4a8134, 0, 0, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, -2, 1, true, false, false, {{0x4a81f0, 0x4a81e0, 0x4a8228, 0x4a8210, 0x4a82c8}}, {},
                            {{{0x4a8118, 0, 0, 0, 0}}, {{0x4a8134, 0, 0, 0, 0}}}},
        }},
        // 0x14031b060
        {OptionsTab::System, {{0x4ab420, 0x4ab44c, 0x4ab440, 0x4ab45c, 0x4ab454}}, {
             {M::Choices, &Options::fullScreen, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook1}, 2, 1, true, false, false, {{0x4ab350, 0x4ab520, 0x4ab508, 0x4ab540, 0x4ab530}}, {},
                            {{{0x4ab470, 0x4ab464, 0x4ab490, 0x4ab480, 0x4ab4b8}}, {{0x4ab4a0, 0x4ab4d8, 0x4ab4c8, 0x4ab4f8,
               0x4ab4e8}}}},
             {M::Steps, &Options::windowSize, -1, {.all = &kSnowGlobeLook0}, {.all = &kSnowGlobeLook3}, 16, 1, false, false, false, {{0x4ab400, 0x4ab598, 0x4ab5c0, 0x4ab5b0, 0x4ab728}}, {},
                            {{{0x4ab558, 0x4ab550, 0x4ab550, 0x4ab564, 0x4ab558}}, {}, {{0x4ab560, 0, 0, 0, 0}}, {},
               {{0x4ab574, 0, 0, 0, 0}}, {}, {{0x4ab56c, 0, 0, 0, 0}}, {}, {{0x4ab580, 0, 0, 0, 0}}, {}, {{0x4ab578, 0, 0, 0,
               0}}, {}, {{0x4ab590, 0, 0, 0, 0}}, {}, {{0x4ab588, 0, 0, 0, 0}}, {}, {{0x4ab5a4, 0, 0, 0, 0}}}},
        }},
    });
}

// ---- KOUSAI_TOSHI.exe
constexpr OptionsPage::TextLooks kKousaiLook0{{{nullptr, 44, 1.0f, 0, 0, 0}, {nullptr, 44, 1.0f, 0, 0, 0}, {nullptr, 44, 1.0f, 0, 0, 0}}};  // 0x14059ec10
constexpr OptionsPage::TextLooks kKousaiLook1{{{nullptr, 40, 1.0f, 0, 0, 0}, {nullptr, 40, 1.0f, 0, 0, 0}, {nullptr, 40, 1.0f, 0, 0, 0}}};  // 0x14059ec70
constexpr OptionsPage::TextLooks kKousaiLook2{{{nullptr, 35, 1.0f, 0, 0, 0}, {nullptr, 35, 1.0f, 0, 0, 0}, {nullptr, 35, 1.0f, 0, 0, 0}}};  // 0x14059ecd0
constexpr OptionsPage::TextLooks kKousaiLook3{{{nullptr, 44, 1.0f, 0, 0, 0}, {nullptr, 44, 0.95f, 0, 0, 0}, {nullptr, 44, 1.0f, 0, 0, 0}}};  // 0x14059edf0
constexpr OptionsPage::TextLooks kKousaiLook4{{{nullptr, 44, 1.0f, 0, 0, 0}, {nullptr, 44, 1.0f, -4, 0, 0}, {nullptr, 44, 1.0f, 0, 0, 0}}};  // 0x14059ee50
constexpr OptionsPage::TextLooks kKousaiLook5{{{nullptr, 44, 1.0f, 0, 0, 0}, {nullptr, 44, 0.9f, 0, 0, 0}, {nullptr, 44, 1.0f, 0, 0, 0}}};  // 0x14059eeb0

std::vector<OptionsTabRows> kousaiTabs() {
    return ownWords({
        // 0x140356c70
        {OptionsTab::Basic, {{0x5091d8, 0x509220, 0x509210}}, {
             {M::Choices, &Options::skipAll, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x509278, 0x5092a4, 0x50929c}}, {},
                            {{{0x509240, 0x509228, 0x509260}}, {{0x509250, 0x4edfe0, 0x509294}}}},
             {M::Steps, &Options::skipSpeed, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook2}, 8, 1, false, false, false, {{0x509198, 0x5092f0, 0x5092d8}}, {},
                            {{{0x5092b4, 0x5092ac, 0x5092c4}}, {}, {}, {}, {}, {}, {}, {}, {{0x5092bc, 0x5092cc, 0x5092c8}}}},
             {M::Choices, &Options::keepVoice, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x4f4728, 0x5093dc, 0x4f4748}}, {},
                            {{{0x509320, 0x509308, 0x509368}}, {{0x509348, 0x5093a8, 0x509388}}}},
             {M::Choices, &Options::firstCursor, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x509448, 0x5094a0, 0x509488}}, {},
                            {{{0x5093c0, 0x5093f8, 0x5093e8}}, {{0x509428, 0x509410, 0x509478}}}},
             {M::Choices, &Options::rumble, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 4, 1, true, false, false, {{0x509158, 0x5094e0, 0x5095d0}}, {},
                            {{{0x5070c8, 0x5094c0, 0x5094b8}}, {{0x5094cc, 0x5094c8, 0x5094cc}}, {{0x5094d4, 0x5094d0,
               0x5094d4}}, {{0x5094dc, 0x5094d8, 0x5094fc}}}},
        }},
        // 0x140359870
        {OptionsTab::Text1, {{0x50a6a0, 0x50a6c0, 0x50a6b8}}, {
             {M::Choices, &Options::language, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook0}, 3, 1, true, false, true, {{0x50a6d4, 0x50a6c8, 0x50a6f0}}, {},
                            {}},
             {M::ChoicesByWidth, &Options::font, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 3, 1, true, false, false, {{0x50a730, 0x4edfb8, 0x50a750}}, {},
                            {{{0x50a6e0, 0x50a710, 0}}, {{0x50a6f8, 0x50a728, 0}}, {{0x50a718, 0x50a740, 0}}}},
             {M::Choices, &Options::secondFont, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50a730, 0x4edfb8, 0x50a750}}, {},
                            {{{0x50a6e0, 0x50a710, 0x50a748}}, {{0x50a718, 0x50a740, 0x50a764}}}},
             {M::Steps, &Options::windowTransparency, -1, {.all = &kKousaiLook3}, {.all = &kKousaiLook2}, -256, 16, false, false, false, {{0x50a798, 0x50a780, 0x50a7c8}}, {},
                            {{{0x50a758, 0x50a774, 0x50a758}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {{0x50a76c, 0x4edfc8, 0x50a76c}}}},
             {M::Choices, &Options::readTexts, -1, {.all = &kKousaiLook4}, {.all = &kKousaiLook1}, -2, 1, true, false, false, {{0x50a7f8, 0x50a848, 0x50a828}}, {{0, 0x50a810, 0}},
                            {{{0x50a7b8, 0x5070e0, 0x50a7e8}}, {{0x50a7d8, 0x50a7f0, 0x50a7ec}}}},
             {M::Steps, &Options::readColour, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook2}, 20, 1, false, true, false, {{0x50a888, 0x50a8a8, 0x50a898}}, {},
                            {{{0x50a690, 0x50a6b0, 0x50a690}}, {}, {}, {}, {{0x50a85c, 0x50a854, 0x50a864}}, {}, {}, {},
               {{0x50a860, 0x50a86c, 0x50a868}}, {}, {}, {}, {{0x50a87c, 0x50a874, 0x50a87c}}, {}, {}, {}, {{0x50a884,
               0x50a880, 0x50a894}}, {}, {}, {}, {{0x50a690, 0x50a6b0, 0x50a690}}}},
        }},
        // 0x14035b320
        {OptionsTab::Text2, {{0x50ac38, 0x50ac68, 0x50ac60}}, {
             {M::Steps, &Options::textSpeed, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook2}, -17, 1, false, false, false, {{0x50ac80, 0x50ac70, 0x50aca8}}, {},
                            {{{0x5092b4, 0x5092ac, 0x5092c4}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {{0x5092bc, 0x5092cc, 0x5092c8}}}},
             {M::Steps, &Options::characterWait, -1, {.all = &kKousaiLook5}, {.all = &kKousaiLook2}, 15, 1, false, false, false, {{0x50ac48, 0x50acf8, 0x50ad28}}, {},
                            {{{0x50ac98, 0x50acc8, 0x50acb8}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
               {{0x50ace8, 0x50acd8, 0x50ad10}}}},
             {M::Steps, &Options::baseWait, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook2}, 12, 1, false, false, false, {{0x50ad68, 0x50ada0, 0x50ad88}}, {},
                            {{{0x50ad1c, 0x50ad40, 0x50ad1c}}, {}, {}, {}, {{0x50ad38, 0x50ad50, 0x50ad38}}, {}, {}, {},
               {{0x50ad48, 0x50ad60, 0x50ad48}}, {}, {}, {}, {{0x50ad58, 0x50ad7c, 0x50ad58}}}},
        }},
        // 0x14035c5d0
        {OptionsTab::Sound, {{0x50adb8, 0x50adb0, 0x50addc}}, {
             {M::Slider, &Options::masterVolume, -1, {.all = &kKousaiLook0}, {}, 32768, 2048, false, false, false, {{0x50adc8, 0x50adf8, 0x50ade8}}, {},
                            {}},
             {M::Slider, &Options::voiceVolume, -1, {.all = &kKousaiLook0}, {}, 32768, 2048, false, false, false, {{0x50ae10, 0x5093dc, 0x50ae08}}, {},
                            {}},
             {M::Slider, &Options::videoVolume, -1, {.all = &kKousaiLook0}, {}, 32768, 2048, false, false, false, {{0x50ae28, 0x50ae1c, 0x50ae40}}, {},
                            {}},
             {M::Slider, &Options::musicVolume, -1, {.all = &kKousaiLook0}, {}, 16384, 1024, false, false, false, {{0x4fa100, 0x4fa100, 0x50ae38}}, {},
                            {}},
             {M::Slider, &Options::effectVolume, -1, {.all = &kKousaiLook0}, {}, 32768, 2048, false, false, false, {{0x50ae50, 0x50ae48, 0x50ae70}}, {},
                            {}},
             {M::Slider, &Options::systemVolume, -1, {.all = &kKousaiLook0}, {}, 16384, 1024, false, false, false, {{0x50ae60, 0x50ae90, 0x50ae80}}, {},
                            {}},
        }},
        // 0x14035cc50
        {OptionsTab::Voice, {{0x50ae10, 0x5093dc, 0x50ae08}}, {
        }},
        // 0x14035dc70
        {OptionsTab::Keyboard, {{0x50af60, 0x4edfa8, 0x50afa4}}, {
             {M::Choices, &Options::skipKeyToggles, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50aff0, 0x50b028, 0x50b018}}, {},
                            {{{0x50af90, 0x50afc0, 0x50afb0}}, {{0x50afe0, 0x50afd0, 0x50b008}}}},
             {M::Choices, &Options::rewindKeyToggles, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50b048, 0x50b038, 0x50b070}}, {},
                            {{{0x50af90, 0x50afc0, 0x50afb0}}, {{0x50afe0, 0x50afd0, 0x50b008}}}},
             {M::Choices, &Options::saveKey, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50b0c8, 0x4edb28, 0x50b0f8}}, {},
                            {{{0x50b060, 0x50b090, 0x50b080}}, {{0x50b0b0, 0x50b0a0, 0x50b0d0}}}},
             {M::Choices, &Options::loadKey, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 3, 1, true, false, false, {{0x50b148, 0x4edb0c, 0x50b168}}, {},
                            {{{0x50b060, 0x50b090, 0x50b080}}, {{0x50b0e0, 0x50b110, 0x50b100}}, {{0x50b130, 0x50b120,
               0x50b150}}}},
             {M::Choices, &Options::upKey, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, -2, 1, true, false, false, {{0x50b170, 0x50b1a0, 0x50b190}}, {},
                            {{{0x50b160, 0x5094c0, 0x5094b8}}, {{0x4f47d8, 0x4f47f0, 0x50b180}}}},
        }},
        // 0x14035e8e0
        {OptionsTab::Mouse, {{0x50b1f8, 0x4edf9c, 0x50b1ec}}, {
             {M::Choices, &Options::rightClick, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, -2, 1, true, false, false, {{0x50b298, 0x50b288, 0x50b2bc}}, {},
                            {{{0x50b218, 0x50b208, 0x50b258}}, {{0x50b238, 0x50b278, 0x50b268}}}},
             {M::Choices, &Options::bothButtons, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50b1b0, 0x50b2a8, 0x50b2e0}}, {},
                            {{{0x50b160, 0x5094c0, 0x5094b8}}, {{0x50b130, 0x50b120, 0x50b150}}}},
             {M::Choices, &Options::wheelButton, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 3, 1, true, false, false, {{0x50b2c8, 0x50b300, 0x50b2f0}}, {},
                            {{{0x50b160, 0x5094c0, 0x5094b8}}, {{0x50b218, 0x50b208, 0x50b258}}, {{0x50b238, 0x50b278,
               0x50b268}}}},
             {M::Choices, &Options::wheelUp, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 3, 1, true, false, false, {{0x50b338, 0x50b378, 0x50b360}}, {},
                            {{{0x50b160, 0x5094c0, 0x5094b8}}, {{0x4f47d8, 0x4f47f0, 0x50b180}}, {{0x50b328, 0x50b318,
               0x50b350}}}},
             {M::Choices, &Options::wheelDown, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 3, 1, true, false, false, {{0x50b3a8, 0x50b3e8, 0x50b3d0}}, {},
                            {{{0x50b160, 0x5094c0, 0x5094b8}}, {{0x50b218, 0x50b208, 0x50b258}}, {{0x50b398, 0x50b388,
               0x50b3c0}}}},
             {M::Choices, &Options::sideButtons, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50b438, 0x50b488, 0x50b470}}, {},
                            {{{0x50b160, 0x5094c0, 0x5094b8}}, {{0x50b410, 0x50b3f8, 0x50b458}}}},
             {M::Choices, &Options::gestures, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50b1d0, 0x50b4b0, 0x50b4e0}}, {},
                            {{{0x5070c8, 0x5094c0, 0x5094b8}}, {{0x50b4a8, 0x50b4a0, 0x50b4bc}}}},
             {M::Choices, &Options::snapPointer, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50b550, 0x50b540, 0x50b620}}, {},
                            {{{0x50b4c8, 0x50b090, 0x50b508}}, {{0x50b4f0, 0x50b530, 0x50b520}}}},
        }},
        // 0x140358900
        {OptionsTab::Touch, {{0x509b30, 0x509bc4, 0x509bbc}}, {
             {M::Choices, &Options::dragReversed, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, false, false, false, {{0x509be8, 0x5092a4, 0x50929c}}, {},
                            {{{0x509bd0, 0, 0}}, {{0x509bcc, 0, 0}}}},
             {M::Choices, &Options::dragReversed, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, -2, 1, true, false, false, {{0x509bd8, 0x509bfc, 0x509bf4}}, {},
                            {{{0x509bd0, 0, 0}}, {{0x509bcc, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, false, false, false, {{0x509c18, 0x509c08, 0x509c58}}, {},
                            {{{0x509bd0, 0, 0}}, {{0x509bcc, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, -2, 1, true, false, false, {{0x509c38, 0x509c88, 0x509c70}}, {},
                            {{{0x509bd0, 0, 0}}, {{0x509bcc, 0, 0}}}},
        }},
        // 0x1403601b0
        {OptionsTab::System, {{0x50b908, 0x50b92c, 0x50b924}}, {
             {M::Choices, &Options::fullScreen, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook1}, 2, 1, true, false, false, {{0x50b848, 0x50b980, 0x50b9a8}}, {},
                            {{{0x50b948, 0x4ed9a0, 0x50b938}}, {{0x50b968, 0x50b958, 0x50b990}}}},
             {M::Steps, &Options::windowSize, -1, {.all = &kKousaiLook0}, {.all = &kKousaiLook2}, 16, 1, false, false, false, {{0x50b8e8, 0x50ba10, 0x50ba00}}, {},
                            {{{0x50b9a0, 0x50b9c0, 0x50b9b8}}, {}, {{0x50b9cc, 0, 0}}, {}, {{0x50b9c8, 0, 0}}, {}, {{0x50b9d8,
               0, 0}}, {}, {{0x50b9d0, 0, 0}}, {}, {{0x50b9e8, 0, 0}}, {}, {{0x50b9e0, 0, 0}}, {}, {{0x50b9f8, 0, 0}}, {},
               {{0x50b9f0, 0, 0}}}},
        }},
    });
}

// clang-format on

}  // namespace nyan::luca
