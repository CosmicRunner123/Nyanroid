#include "nyan/luca/options_rows.hpp"

#include <algorithm>

#include "nyan/common/error.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/luca/script_file.hpp"
#include "options_rows_data.hpp"

namespace nyan::luca {

namespace {

using M = OptionRow::Maker;

// The tables: what each page's function gives to the makers of rows, in its order. A row is: maker, setting, place in
// Options::own, letters of the name, letters of the choices, count, step, line below, wraps, language names, name, help,
// choices. The page Voice has a row for each character instead (Slider, 0x8000 in steps of 0x800, the setting
// Options::characterVolume), which the options screen makes from _voice_param.
// clang-format off

// ---- Kanon.exe
std::vector<OptionsTabRows> kanonTabs() {
    return {
        // 0x140304340
        {OptionsTab::Basic, {{0x499d0c, 0x499d04, 0x499d28}}, {
             {M::Choices, &Options::shortcutMenu, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x499d60, 0x499da0,
               0x499d90}}, {},
              {{{0x499d18, 0x499d44, 0x499d38}}, {{0x499d58, 0x499d50, 0x499d84}}}},
             {M::Choices, &Options::skipAll, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x499e10, 0x499e08,
               0x499e20}}, {},
              {{{0x499dc8, 0x499db0, 0x499de8}}, {{0x499dd8, 0x499e04, 0x499dfc}}}},
             {M::Choices, &Options::choicePlace, -1, {30, 30}, {27, 27}, -2, 1, true, false, false, {{0x499e60, 0x499e48,
               0x499ea0}}, {},
              {{{0x499e1c, 0x499e30, 0x499e28}}, {{0x499e40, 0x499e38, 0x499e40}}}},
             {M::Choices, &Options::keepVoice, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x489890, 0x499f20,
               0x4898b0}}, {},
              {{{0x499e78, 0x499ed0, 0x499eb0}}, {{0x499f00, 0x499ee8, 0x499f28}}}},
             {M::Choices, nullptr, 0, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x499f70, 0x499f98, 0x499f88}}, {},
              {{{0x499f48, 0x4993e8, 0x499f44}}, {{0x499f60, 0x499f58, 0x499f80}}}},
             {M::Choices, &Options::firstCursor, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x499cb8, 0x49a050,
               0x49a038}}, {},
              {{{0x499fc0, 0x499fa8, 0x49a000}}, {{0x499fe0, 0x49a020, 0x49a010}}}},
             {M::Choices, &Options::rumble, -1, {30, 30}, {27, 27}, 4, 1, true, false, false, {{0x499ce8, 0x49a090,
               0x49a180}}, {},
              {{{0x4993d0, 0x49a070, 0x49a068}}, {{0x49a07c, 0x49a078, 0x49a07c}}, {{0x49a084, 0x49a080, 0x49a084}},
               {{0x49a08c, 0x49a088, 0x49a0ac}}}},
         }},
        // 0x140306d20
        {OptionsTab::Text1, {{0x49b0b0, 0x49b0d0, 0x49b0c8}}, {
             {M::Choices, &Options::language, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x49b0e4, 0x49b0d8,
               0x49b100}}, {},
              {{{0x488048, 0, 0}}, {{0, 0x488058, 0}}, {{0, 0, 0x488060}}}},
             {M::ChoicesByWidth, &Options::font, -1, {30, 30}, {27, 27}, 5, 1, true, false, false, {{0x49b178, 0x49b198,
               0x49b190}}, {},
              {{{0x49b0f0, 0x49b120, 0}}, {{0x49b108, 0x49b140, 0}}, {{0x49b128, 0x49b158, 0}}, {{0x49b148, 0x49b16c, 0}},
               {{0x49b160, 0x49b188, 0}}}},
             {M::Choices, &Options::secondFont, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x49b178, 0x49b198,
               0x49b190}}, {},
              {{{0x49b0f0, 0x49b120, 0x49b1ac}}, {{0x49b108, 0x49b140, 0x49b1a0}}, {{0x49b148, 0x49b16c, 0x49b1c4}}}},
             {M::Steps, &Options::windowTransparency, -1, {30, 30, 0.95f}, {22, 22}, -256, 16, false, false, false,
               {{0x49b1e0, 0x49b218, 0x49b208}}, {},
              {{{0x49b1b8, 0x49b1d4, 0x49b1b8}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x49b1cc,
               0x49b1fc, 0x49b1cc}}}},
             {M::Choices, &Options::readTexts, -1, {30, 28, 1.0f, -1}, {27, 27}, 3, 1, true, false, false, {{0x49b298,
               0x49b288, 0x49b2b0}}, {{0, 0x49b258, 0}},
              {{{0x499f48, 0x4993e8, 0x499f44}}, {{0x49b240, 0x49b230, 0x49b270}}, {{0x499f60, 0x499f58, 0x499f80}}}},
             {M::Steps, &Options::readColour, -1, {30, 30}, {22, 22}, 20, 1, false, true, false, {{0x49b310, 0x49b300,
               0x49b400}}, {},
              {{{0x49b0a0, 0x49b0c0, 0x49b0a0}}, {}, {}, {}, {{0x49b2ac, 0x49b2d0, 0x49b2cc}}, {}, {}, {}, {{0x49b2e0,
               0x49b2d8, 0x49b2e8}}, {}, {}, {}, {{0x49b2e4, 0x49b2f0, 0x49b2e4}}, {}, {}, {}, {{0x49b2ec, 0x49b2fc,
               0x49b2f8}}, {}, {}, {}, {{0x49b0a0, 0x49b0c0, 0x49b0a0}}}},
         }},
        // 0x140308900
        {OptionsTab::Text2, {{0x49b6c8, 0x49b6bc, 0x49b6e0}}, {
             {M::Steps, &Options::textSpeed, -1, {30, 30}, {22, 22}, -17, 1, false, false, false, {{0x49b708, 0x49b730,
               0x49b720}}, {},
              {{{0x49b6d8, 0x49b6ec, 0x49b6e8}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x49b6fc,
               0x49b6f4, 0x49b71c}}}},
             {M::Steps, &Options::characterWait, -1, {30, 30}, {22, 22}, 15, 1, false, false, false, {{0x49b638, 0x49b7b0,
               0x49b7a0}}, {},
              {{{0x49b750, 0x49b740, 0x49b770}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x49b760, 0x49b790,
               0x49b780}}}},
             {M::Steps, &Options::baseWait, -1, {30, 30}, {22, 22}, 12, 1, false, false, false, {{0x49b818, 0x49b808,
               0x49b840}}, {},
              {{{0x49b7d0, 0x49b7c8, 0x49b7d0}}, {}, {}, {}, {{0x49b7e0, 0x49b7d8, 0x49b7e0}}, {}, {}, {}, {{0x49b7f0,
               0x49b7e8, 0x49b7f0}}, {}, {}, {}, {{0x49b800, 0x49b7f8, 0x49b800}}}},
         }},
        // 0x140309b60
        {OptionsTab::Sound, {{0x49b830, 0x49b85c, 0x49b854}}, {
             {M::Slider, &Options::masterVolume, -1, {30, 30}, {}, 32768, 2048, false, false, false, {{0x49b878, 0x49b868,
               0x49b8a0}}, {},
              {}},
             {M::Slider, &Options::voiceVolume, -1, {30, 30}, {}, 30432, 1902, false, false, false, {{0x49b890, 0x499f20,
               0x49b8b8}}, {},
              {}},
             {M::Slider, &Options::musicVolume, -1, {30, 30}, {}, 14560, 910, false, false, false, {{0x48d5b8, 0x48d5b8,
               0x49b8b0}}, {},
              {}},
             {M::Slider, &Options::effectVolume, -1, {30, 30}, {}, 32768, 2048, false, false, false, {{0x49b8c8, 0x49b8c0,
               0x49b8e8}}, {},
              {}},
             {M::Slider, &Options::systemVolume, -1, {30, 30}, {}, 16384, 1024, false, false, false, {{0x49b8d8, 0x49b908,
               0x49b8f8}}, {},
              {}},
         }},
        // 0x14030a0c0
        {OptionsTab::Voice, {{0x49b890, 0x499f20, 0x49b8b8}}, {
         }},
        // 0x14030a9a0
        {OptionsTab::Keyboard, {{0x49b9b0, 0x49b9a0, 0x49b9d4}}, {
             {M::Choices, &Options::skipKeyToggles, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49ba20, 0x49ba58,
               0x49ba48}}, {},
              {{{0x49b9c0, 0x49b9f0, 0x49b9e0}}, {{0x49ba10, 0x49ba00, 0x49ba38}}}},
             {M::Choices, &Options::rewindKeyToggles, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49ba78, 0x49ba68,
               0x49baa0}}, {},
              {{{0x49b9c0, 0x49b9f0, 0x49b9e0}}, {{0x49ba10, 0x49ba00, 0x49ba38}}}},
             {M::Choices, &Options::saveKey, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49baf8, 0x49bb18,
               0x49bb10}}, {},
              {{{0x49ba90, 0x49bac0, 0x49bab0}}, {{0x49bae0, 0x49bad0, 0x49bb00}}}},
             {M::ChoicesByWidth, &Options::loadKey, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x49bb98, 0x49bb90,
               0x49bba8}}, {},
              {{{0x49ba90, 0x49bac0, 0x49bab0}}, {{0x49bb30, 0x49bb20, 0x49bb60}}, {{0x49bb48, 0x49bb80, 0x49bb70}}}},
             {M::Choices, &Options::upKey, -1, {30, 30}, {27, 27}, -2, 1, true, false, false, {{0x49bbb0, 0x49bbe0,
               0x49bbd0}}, {},
              {{{0x49bba0, 0x49a070, 0x49a068}}, {{0x489968, 0x489980, 0x49bbc0}}}},
         }},
        // 0x14030b5b0
        {OptionsTab::Mouse, {{0x49bc38, 0x49bc2c, 0x49bc64}}, {
             {M::Choices, &Options::rightClick, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49bcc0, 0x49bce8,
               0x49bce0}}, {},
              {{{0x49bc48, 0x49bc80, 0x49bc70}}, {{0x49bca0, 0x49bc90, 0x49bcd0}}}},
             {M::Choices, &Options::bothButtons, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49bbf0, 0x49bd08,
               0x49bcf8}}, {},
              {{{0x49bba0, 0x49a070, 0x49a068}}, {{0x49bb48, 0x49bb80, 0x49bb70}}}},
             {M::Choices, &Options::wheelButton, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x49bd38, 0x49bd20,
               0x49bd60}}, {},
              {{{0x49bba0, 0x49a070, 0x49a068}}, {{0x49bca0, 0x49bc90, 0x49bcd0}}, {{0x49bc48, 0x49bc80, 0x49bc70}}}},
             {M::Choices, &Options::wheelUp, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x49bda0, 0x49bd90,
               0x49bdc8}}, {},
              {{{0x49bba0, 0x49a070, 0x49a068}}, {{0x489968, 0x489980, 0x49bbc0}}, {{0x49bd50, 0x49bd80, 0x49bd70}}}},
             {M::Choices, &Options::wheelDown, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x49be10, 0x49be00,
               0x49be50}}, {},
              {{{0x49bba0, 0x49a070, 0x49a068}}, {{0x49bca0, 0x49bc90, 0x49bcd0}}, {{0x49bdb8, 0x49bdf0, 0x49bde0}}}},
             {M::Choices, &Options::sideButtons, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49beb0, 0x49be98,
               0x49bed8}}, {},
              {{{0x49bba0, 0x49a070, 0x49a068}}, {{0x49be28, 0x49be80, 0x49be68}}}},
             {M::Choices, &Options::gestures, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49bc10, 0x49bf10,
               0x49bf00}}, {},
              {{{0x4993d0, 0x49a070, 0x49a068}}, {{0x49becc, 0x49bef4, 0x49beec}}}},
             {M::Choices, &Options::snapPointer, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49bf88, 0x49bfd8,
               0x49bfc0}}, {},
              {{{0x49bf38, 0x49bac0, 0x49bf20}}, {{0x49bf68, 0x49bf50, 0x49bfa8}}}},
         }},
        // 0x140305d50
        {OptionsTab::Touch, {{0x49a5c0, 0x49a5b8, 0x49a5d0}}, {
             {M::Choices, &Options::dragReversed, -1, {30, 30}, {27, 27}, 2, 1, false, false, false, {{0x499e10, 0x499e08,
               0x499e20}}, {},
              {{{0x49a5cc, 0, 0}}, {{0x49a5e4, 0, 0}}}},
             {M::Choices, &Options::dragReversed, -1, {30, 30}, {27, 27}, -2, 1, true, false, false, {{0x49a5d8, 0x49a5f0,
               0x49a5e8}}, {},
              {{{0x49a5cc, 0, 0}}, {{0x49a5e4, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {30, 30}, {27, 27}, 2, 1, false, false, false, {{0x49a608, 0x49a5f8,
               0x49a648}}, {},
              {{{0x49a5cc, 0, 0}}, {{0x49a5e4, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {30, 30}, {27, 27}, -2, 1, true, false, false, {{0x49a628, 0x49a678,
               0x49a660}}, {},
              {{{0x49a5cc, 0, 0}}, {{0x49a5e4, 0, 0}}}},
         }},
        // 0x14030ce70
        {OptionsTab::System, {{0x49c378, 0x49c36c, 0x49c398}}, {
             {M::Choices, &Options::fullScreen, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x49c338, 0x49c3e0,
               0x49c408}}, {},
              {{{0x49c388, 0x49c3b0, 0x49c3a0}}, {{0x49c3c8, 0x49c3b8, 0x49c3f0}}}},
             {M::Steps, &Options::windowSize, -1, {30, 30}, {22, 22}, 16, 1, false, false, false, {{0x49c318, 0x49c470,
               0x49c460}}, {},
              {{{0x49c400, 0x49c420, 0x49c418}}, {}, {{0x49c42c, 0, 0}}, {}, {{0x49c428, 0, 0}}, {}, {{0x49c438, 0, 0}}, {},
               {{0x49c430, 0, 0}}, {}, {{0x49c448, 0, 0}}, {}, {{0x49c440, 0, 0}}, {}, {{0x49c458, 0, 0}}, {}, {{0x49c450, 0,
               0}}}},
         }},
    };
}

// ---- CARTAGRA.exe
std::vector<OptionsTabRows> cartagraTabs() {
    return {
        // 0x140366d40
        {OptionsTab::Basic, {{0x509858, 0x5098a0, 0x509890}}, {
             {M::Choices, &Options::shortcutMenu, -1, {42, 40}, {42, 40}, 3, 1, true, false, false, {{0x509920, 0x509968,
               0x509958}}, {},
              {{{0x5098b0, 0x5098a8, 0x5098e0}}, {{0x5098c0, 0x5098f8, 0x5098ec}}, {{0x509910, 0x509908, 0x509948}}}},
             {M::Choices, &Options::skipAll, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x5099c8, 0x5099e4,
               0x5099dc}}, {},
              {{{0x509990, 0x509978, 0x5099b0}}, {{0x5099a0, 0x4f16b0, 0x5099d4}}}},
             {M::Steps, &Options::skipSpeed, -1, {42, 40}, {35, 35}, 8, 1, false, false, false, {{0x509818, 0x509a30,
               0x509a18}}, {},
              {{{0x5099f4, 0x5099ec, 0x509a04}}, {}, {}, {}, {}, {}, {}, {}, {{0x5099fc, 0x509a0c, 0x509a08}}}},
             {M::Choices, &Options::choicePlace, -1, {42, 40}, {42, 40}, -2, 1, true, false, false, {{0x509a60, 0x509a90,
               0x509a80}}, {},
              {{{0x509a4c, 0x509a44, 0x509a58}}, {{0x509a50, 0x509a74, 0x509a50}}}},
             {M::Choices, &Options::keepVoice, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x4f93b8, 0x509b7c,
               0x4f93d8}}, {},
              {{{0x509ac0, 0x509aa8, 0x509b08}}, {{0x509ae8, 0x509b48, 0x509b28}}}},
             {M::Choices, &Options::firstCursor, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x509860, 0x509be8,
               0x509c18}}, {},
              {{{0x509b60, 0x509b98, 0x509b88}}, {{0x509bc8, 0x509bb0, 0x509c00}}}},
             {M::Choices, &Options::rumble, -1, {42, 40}, {42, 40}, 4, 1, true, false, false, {{0x5097d8, 0x509c68,
               0x509c50}}, {},
              {{{0x508d38, 0x509c10, 0x509c30}}, {{0x509c2c, 0x509c3c, 0x509c2c}}, {{0x509c38, 0x509c44, 0x509c38}},
               {{0x509c40, 0x509c4c, 0x509c48}}}},
         }},
        // 0x14036a0c0
        {OptionsTab::Text1, {{0x50ae10, 0x50ae30, 0x50ae28}}, {
             {M::Choices, &Options::languageIndex, -1, {42, 40}, {42, 42}, 2, 1, true, false, true, {{0x50ae44, 0x50ae38,
               0x50ae60}}, {},
              {}},
             {M::ChoicesByWidth, &Options::font, -1, {42, 40}, {42, 40}, 5, 1, true, false, false, {{0x50aed8, 0x4f1654,
               0x50aef8}}, {},
              {{{0x50ae50, 0x50ae80, 0}}, {{0x50ae68, 0x50aea0, 0}}, {{0x50ae88, 0x50aeb8, 0}}, {{0x50aea8, 0x50aed0, 0}},
               {{0x50aec0, 0x50aee8, 0}}}},
             {M::Choices, &Options::secondFont, -1, {42, 40}, {42, 40}, 3, 1, true, false, false, {{0x50aed8, 0x4f1654,
               0x50aef8}}, {},
              {{{0x50ae50, 0x50ae80, 0x50aef0}}, {{0x50ae68, 0x50aea0, 0x50af10}}, {{0x50af00, 0x50aed0, 0x50af2c}}}},
             {M::Steps, &Options::windowTransparency, -1, {42, 40}, {35, 35}, -256, 16, false, false, false, {{0x50af60,
               0x50af48, 0x50af90}}, {},
              {{{0x50af20, 0x50af3c, 0x50af20}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x50af34,
               0x4f1678, 0x50af34}}}},
             {M::Choices, &Options::readTexts, -1, {42, 40, 1.0f, -3}, {42, 40}, 3, 1, true, false, false, {{0x50b030,
               0x50b020, 0x50b048}}, {{0, 0x50b000, 0}},
              {{{0x50af80, 0x508d64, 0x50afb8}}, {{0x50afa0, 0x50afd8, 0x50afc0}}, {{0x50aff0, 0x50afe8, 0x50b018}}}},
             {M::Steps, &Options::readColour, -1, {42, 40}, {35, 35}, 20, 1, false, true, false, {{0x50b0a8, 0x50b098,
               0x50b1a0}}, {},
              {{{0x50ae00, 0x50ae20, 0x50ae00}}, {}, {}, {}, {{0x50b044, 0x50b068, 0x50b064}}, {}, {}, {}, {{0x50b078,
               0x50b070, 0x50b080}}, {}, {}, {}, {{0x50b07c, 0x50b088, 0x50b07c}}, {}, {}, {}, {{0x50b084, 0x50b094,
               0x50b090}}, {}, {}, {}, {{0x50ae00, 0x50ae20, 0x50ae00}}}},
         }},
        // 0x14036bb60
        {OptionsTab::Text2, {{0x50b468, 0x50b45c, 0x50b490}}, {
             {M::Steps, &Options::textSpeed, -1, {42, 40}, {35, 35}, -17, 1, false, false, false, {{0x50b478, 0x50b4a8,
               0x50b498}}, {},
              {{{0x5099f4, 0x5099ec, 0x509a04}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x5099fc,
               0x509a0c, 0x509a08}}}},
             {M::Steps, &Options::characterWait, -1, {42, 40}, {35, 35}, 15, 1, false, false, false, {{0x50b3d8, 0x50b528,
               0x50b518}}, {},
              {{{0x50b4c8, 0x50b4b8, 0x50b4e8}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x50b4d8, 0x50b508,
               0x50b4f8}}}},
             {M::Steps, &Options::baseWait, -1, {42, 40}, {35, 35}, 12, 1, false, false, false, {{0x50b590, 0x50b580,
               0x50b5b8}}, {},
              {{{0x50b548, 0x50b540, 0x50b548}}, {}, {}, {}, {{0x50b558, 0x50b550, 0x50b558}}, {}, {}, {}, {{0x50b568,
               0x50b560, 0x50b568}}, {}, {}, {}, {{0x50b578, 0x50b570, 0x50b578}}}},
         }},
        // 0x14036cdc0
        {OptionsTab::Sound, {{0x50b5a8, 0x50b5d4, 0x50b5cc}}, {
             {M::Slider, &Options::masterVolume, -1, {42, 40}, {}, 32768, 2048, false, false, false, {{0x50b5f0, 0x50b5e0,
               0x50b618}}, {},
              {}},
             {M::Slider, &Options::voiceVolume, -1, {42, 40}, {}, 32768, 2048, false, false, false, {{0x50b608, 0x509b7c,
               0x50b638}}, {},
              {}},
             {M::Slider, &Options::videoVolume, -1, {42, 40}, {}, 32768, 2048, false, false, false, {{0x50b628, 0x50b648,
               0x50b640}}, {},
              {}},
             {M::Slider, &Options::musicVolume, -1, {42, 40}, {}, 16384, 1024, false, false, false, {{0x4fd3d8, 0x4fd3d8,
               0x50b65c}}, {},
              {}},
             {M::Slider, &Options::effectVolume, -1, {42, 40}, {}, 32768, 2048, false, false, false, {{0x50b650, 0x50b674,
               0x50b668}}, {},
              {}},
             {M::Slider, &Options::systemVolume, -1, {42, 40}, {}, 16384, 1024, false, false, false, {{0x50b688, 0x50b678,
               0x50b6a0}}, {},
              {}},
         }},
        // 0x14036d410
        {OptionsTab::Voice, {{0x50b608, 0x509b7c, 0x50b638}}, {
         }},
        // 0x14036df20
        {OptionsTab::Keyboard, {{0x50b6f0, 0x50b728, 0x50b71c}}, {
             {M::Choices, &Options::skipKeyToggles, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x50b7b0, 0x50b7a0,
               0x50b7e0}}, {},
              {{{0x50b748, 0x50b738, 0x50b770}}, {{0x50b760, 0x50b790, 0x50b780}}}},
             {M::Choices, &Options::rewindKeyToggles, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x50b7c8, 0x50b800,
               0x50b7f0}}, {},
              {{{0x50b748, 0x50b738, 0x50b770}}, {{0x50b760, 0x50b790, 0x50b780}}}},
             {M::Choices, &Options::saveKey, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x50b880, 0x4f0468,
               0x50b874}}, {},
              {{{0x50b820, 0x50b810, 0x50b848}}, {{0x50b830, 0x50b868, 0x50b858}}}},
             {M::Choices, &Options::loadKey, -1, {42, 40}, {42, 40}, 3, 1, true, false, false, {{0x50b900, 0x4f044c,
               0x50b8f8}}, {},
              {{{0x50b820, 0x50b810, 0x50b848}}, {{0x50b898, 0x50b888, 0x50b8c8}}, {{0x50b8b0, 0x50b8e8, 0x50b8d8}}}},
             {M::Choices, &Options::upKey, -1, {42, 40}, {42, 40}, -2, 1, true, false, false, {{0x50b930, 0x50b920,
               0x50b960}}, {},
              {{{0x50b918, 0x509c10, 0x509c30}}, {{0x4f9468, 0x4f9480, 0x50b908}}}},
         }},
        // 0x14036eaa0
        {OptionsTab::Mouse, {{0x50b970, 0x4f0a60, 0x50b9bc}}, {
             {M::Choices, &Options::rightClick, -1, {42, 40}, {42, 40}, -2, 1, true, false, false, {{0x50ba18, 0x50ba40,
               0x50ba38}}, {},
              {{{0x50b9a0, 0x50b9d8, 0x50b9c8}}, {{0x50b9f8, 0x50b9e8, 0x50ba28}}}},
             {M::Choices, &Options::bothButtons, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x50b980, 0x50ba60,
               0x50ba50}}, {},
              {{{0x50b918, 0x509c10, 0x509c30}}, {{0x50b8b0, 0x50b8e8, 0x50b8d8}}}},
             {M::Choices, &Options::wheelButton, -1, {42, 40}, {42, 40}, 3, 1, true, false, false, {{0x50ba90, 0x50ba78,
               0x50bab8}}, {},
              {{{0x50b918, 0x509c10, 0x509c30}}, {{0x50b9a0, 0x50b9d8, 0x50b9c8}}, {{0x50b9f8, 0x50b9e8, 0x50ba28}}}},
             {M::Choices, &Options::wheelUp, -1, {42, 40}, {42, 40}, 3, 1, true, false, false, {{0x50baf8, 0x50bae8,
               0x50bb20}}, {},
              {{{0x50b918, 0x509c10, 0x509c30}}, {{0x4f9468, 0x4f9480, 0x50b908}}, {{0x50baa8, 0x50bad8, 0x50bac8}}}},
             {M::Choices, &Options::wheelDown, -1, {42, 40}, {42, 40}, 3, 1, true, false, false, {{0x50bb68, 0x50bb58,
               0x50bba8}}, {},
              {{{0x50b918, 0x509c10, 0x509c30}}, {{0x50b9a0, 0x50b9d8, 0x50b9c8}}, {{0x50bb10, 0x50bb48, 0x50bb38}}}},
             {M::Choices, &Options::sideButtons, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x50bc08, 0x50bbf0,
               0x50bc30}}, {},
              {{{0x50b918, 0x509c10, 0x509c30}}, {{0x50bb80, 0x50bbd8, 0x50bbc0}}}},
             {M::Choices, &Options::gestures, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x50b940, 0x50bc68,
               0x50bc58}}, {},
              {{{0x508d38, 0x509c10, 0x509c30}}, {{0x50bc24, 0x50bc4c, 0x50bc44}}}},
             {M::Choices, &Options::snapPointer, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x50bce0, 0x50bd30,
               0x50bd18}}, {},
              {{{0x50bc90, 0x50b810, 0x50bc78}}, {{0x50bcc0, 0x50bca8, 0x50bd00}}}},
         }},
        // 0x140369030
        {OptionsTab::Touch, {{0x50a330, 0x50a358, 0x5098ec}}, {
             {M::Choices, &Options::dragReversed, -1, {42, 40}, {42, 40}, 2, 1, false, false, false, {{0x5099c8, 0x5099e4,
               0x5099dc}}, {},
              {{{0x50a354, 0, 0}}, {{0x50a36c, 0, 0}}}},
             {M::Choices, &Options::dragReversed, -1, {42, 40}, {42, 40}, -2, 1, true, false, false, {{0x50a360, 0x50a378,
               0x50a370}}, {},
              {{{0x50a354, 0, 0}}, {{0x50a36c, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {42, 40}, {42, 40}, 2, 1, false, false, false, {{0x50a390, 0x50a380,
               0x50a3d0}}, {},
              {{{0x50a354, 0, 0}}, {{0x50a36c, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {42, 40}, {42, 40}, -2, 1, true, false, false, {{0x50a3b0, 0x50a400,
               0x50a3e8}}, {},
              {{{0x50a354, 0, 0}}, {{0x50a36c, 0, 0}}}},
         }},
        // 0x140370260
        {OptionsTab::System, {{0x50c0c8, 0x50c0ec, 0x50c0e4}}, {
             {M::Choices, &Options::fullScreen, -1, {42, 40}, {42, 40}, 2, 1, true, false, false, {{0x50c088, 0x50c140,
               0x50c168}}, {},
              {{{0x50c108, 0x4effd0, 0x50c0f8}}, {{0x50c128, 0x50c118, 0x50c150}}}},
             {M::Steps, &Options::windowSize, -1, {42, 40}, {35, 35}, 16, 1, false, false, false, {{0x50c068, 0x50c1d0,
               0x50c1c0}}, {},
              {{{0x50c160, 0x50c180, 0x50c178}}, {}, {{0x50c18c, 0, 0}}, {}, {{0x50c188, 0, 0}}, {}, {{0x50c198, 0, 0}}, {},
               {{0x50c190, 0, 0}}, {}, {{0x50c1a8, 0, 0}}, {}, {{0x50c1a0, 0, 0}}, {}, {{0x50c1b8, 0, 0}}, {}, {{0x50c1b0, 0,
               0}}}},
         }},
    };
}

// ---- LUNARiA.exe
std::vector<OptionsTabRows> lunariaTabs() {
    return {
        // 0x140301560
        {OptionsTab::Basic, {{0x497b28, 0x497b20, 0x497b40}}, {
             {M::Choices, &Options::skipAll, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x497b98, 0x497bc4,
               0x497bbc}}, {},
              {{{0x497b30, 0x497b68, 0x497b50}}, {{0x497b88, 0x497b80, 0x497bb4}}}},
             {M::Choices, &Options::keepVoice, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x4868b0, 0x497ca4,
               0x4868d0}}, {},
              {{{0x497be8, 0x497bd0, 0x497c30}}, {{0x497c10, 0x497c70, 0x497c50}}}},
             {M::Choices, &Options::firstCursor, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x497ad0, 0x497d10,
               0x497d40}}, {},
              {{{0x497c88, 0x497cc0, 0x497cb0}}, {{0x497cf0, 0x497cd8, 0x497d28}}}},
             {M::Choices, &Options::rumble, -1, {44, 44}, {40, 40}, 4, 1, true, false, false, {{0x497a90, 0x497d90,
               0x497d78}}, {},
              {{{0x496610, 0x497d38, 0x497d58}}, {{0x497d54, 0x497d64, 0x497d54}}, {{0x497d60, 0x497d6c, 0x497d60}},
               {{0x497d68, 0x497d74, 0x497d70}}}},
         }},
        // 0x140304200
        {OptionsTab::Text1, {{0x498e38, 0x498e2c, 0x498e50}}, {
             {M::Choices, &Options::language, -1, {44, 44}, {40, 40}, 3, 1, true, false, false, {{0x498e48, 0x498e60,
               0x498e58}}, {},
              {{{0x485068, 0, 0}}, {{0, 0x485078, 0}}, {{0, 0, 0x485080}}}},
             {M::ChoicesByWidth, &Options::font, -1, {44, 44}, {40, 40}, 5, 1, true, false, false, {{0x498f00, 0x498ef4,
               0x498f18}}, {},
              {{{0x498e78, 0x498e70, 0}}, {{0x498e90, 0x498e88, 0}}, {{0x498eb0, 0x498ea8, 0}}, {{0x498ed0, 0x498ec8, 0}},
               {{0x498ee8, 0x498edc, 0}}}},
             {M::Choices, &Options::secondFont, -1, {44, 44}, {40, 40}, 3, 1, true, false, false, {{0x498f00, 0x498ef4,
               0x498f18}}, {},
              {{{0x498e78, 0x498e70, 0x498f10}}, {{0x498e90, 0x498e88, 0x498f28}}, {{0x498ed0, 0x498ec8, 0x498f20}}}},
             {M::Steps, &Options::windowTransparency, -1, {44, 44}, {35, 35}, -256, 16, false, false, false, {{0x498f78,
               0x498f60, 0x498fa8}}, {},
              {{{0x498f40, 0x498f34, 0x498f40}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x498f54,
               0x498f4c, 0x498f54}}}},
             {M::Choices, &Options::readTexts, -1, {44, 42, 1.0f, -3}, {40, 40}, -2, 1, true, false, false, {{0x498fd8,
               0x499028, 0x499008}}, {{0, 0x498ff0, 0}},
              {{{0x498f98, 0x496628, 0x498fc8}}, {{0x498fb8, 0x498fd0, 0x498fcc}}}},
             {M::Steps, &Options::readColour, -1, {44, 44}, {35, 35}, 20, 1, false, true, false, {{0x499070, 0x499090,
               0x499080}}, {},
              {{{0x498e28, 0x498e20, 0x498e28}}, {}, {}, {}, {{0x499044, 0x49903c, 0x49904c}}, {}, {}, {}, {{0x499048,
               0x499054, 0x499050}}, {}, {}, {}, {{0x499064, 0x49905c, 0x499064}}, {}, {}, {}, {{0x49906c, 0x499068,
               0x49907c}}, {}, {}, {}, {{0x498e28, 0x498e20, 0x498e28}}}},
         }},
        // 0x140306110
        {OptionsTab::Text2, {{0x499418, 0x499448, 0x499440}}, {
             {M::Steps, &Options::textSpeed, -1, {44, 44}, {35, 35}, -17, 1, false, false, false, {{0x499488, 0x499478,
               0x4994b0}}, {},
              {{{0x499458, 0x499450, 0x499468}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x499460,
               0x499470, 0x49946c}}}},
             {M::Steps, &Options::characterWait, -1, {44, 44}, {35, 35}, 15, 1, false, false, false, {{0x499428, 0x499500,
               0x499530}}, {},
              {{{0x4994a0, 0x4994d0, 0x4994c0}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x4994f0, 0x4994e0,
               0x499518}}}},
             {M::Steps, &Options::baseWait, -1, {44, 44}, {35, 35}, 12, 1, false, false, false, {{0x499570, 0x4995a8,
               0x499590}}, {},
              {{{0x499524, 0x499548, 0x499524}}, {}, {}, {}, {{0x499540, 0x499558, 0x499540}}, {}, {}, {}, {{0x499550,
               0x499568, 0x499550}}, {}, {}, {}, {{0x499560, 0x499584, 0x499560}}}},
         }},
        // 0x1403075b0
        {OptionsTab::Sound, {{0x4995c0, 0x4995b8, 0x4995e4}}, {
             {M::Slider, &Options::masterVolume, -1, {44, 44}, {}, 32768, 2048, false, false, false, {{0x4995d0, 0x499600,
               0x4995f0}}, {},
              {}},
             {M::Slider, &Options::voiceVolume, -1, {44, 44}, {}, 32768, 2048, false, false, false, {{0x499618, 0x497ca4,
               0x499610}}, {},
              {}},
             {M::Slider, &Options::musicVolume, -1, {44, 44}, {}, 16384, 1024, false, false, false, {{0x48a5d8, 0x48a5d8,
               0x499634}}, {},
              {}},
             {M::Slider, &Options::effectVolume, -1, {44, 44}, {}, 32768, 2048, false, false, false, {{0x499628, 0x49964c,
               0x499640}}, {},
              {}},
             {M::Slider, &Options::systemVolume, -1, {44, 44}, {}, 16384, 1024, false, false, false, {{0x499660, 0x499650,
               0x499678}}, {},
              {}},
         }},
        // 0x140307c60
        {OptionsTab::Voice, {{0x499618, 0x497ca4, 0x499610}}, {
         }},
        // 0x140309320
        {OptionsTab::Keyboard, {{0x499848, 0x499880, 0x499874}}, {
             {M::Choices, &Options::skipKeyToggles, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x499908, 0x4998f8,
               0x499938}}, {},
              {{{0x4998a0, 0x499890, 0x4998c8}}, {{0x4998b8, 0x4998e8, 0x4998d8}}}},
             {M::Choices, &Options::rewindKeyToggles, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x499920, 0x499958,
               0x499948}}, {},
              {{{0x4998a0, 0x499890, 0x4998c8}}, {{0x4998b8, 0x4998e8, 0x4998d8}}}},
             {M::Choices, &Options::saveKey, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x4999d0, 0x4999cc,
               0x4999f0}}, {},
              {{{0x499978, 0x499968, 0x4999a0}}, {{0x499988, 0x4999c0, 0x4999b0}}}},
             {M::Choices, &Options::loadKey, -1, {44, 44}, {40, 40}, 3, 1, true, false, false, {{0x499a40, 0x499a60,
               0x499a58}}, {},
              {{{0x499978, 0x499968, 0x4999a0}}, {{0x4999d8, 0x499a08, 0x4999f8}}, {{0x499a28, 0x499a18, 0x499a48}}}},
             {M::Choices, &Options::upKey, -1, {44, 44}, {40, 40}, -2, 1, true, false, false, {{0x499a90, 0x499a80,
               0x499ac0}}, {},
              {{{0x499a78, 0x497d38, 0x497d58}}, {{0x486988, 0x4869a0, 0x499a68}}}},
         }},
        // 0x14030a070
        {OptionsTab::Mouse, {{0x499ad0, 0x499b04, 0x499afc}}, {
             {M::Choices, &Options::rightClick, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x499ba0, 0x499b90,
               0x499bc4}}, {},
              {{{0x499b20, 0x499b10, 0x499b60}}, {{0x499b40, 0x499b80, 0x499b70}}}},
             {M::Choices, &Options::bothButtons, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x499ae0, 0x499bb0,
               0x499be8}}, {},
              {{{0x499a78, 0x497d38, 0x497d58}}, {{0x499a28, 0x499a18, 0x499a48}}}},
             {M::Choices, &Options::wheelButton, -1, {44, 44}, {40, 40}, 3, 1, true, false, false, {{0x499bd0, 0x499c08,
               0x499bf8}}, {},
              {{{0x499a78, 0x497d38, 0x497d58}}, {{0x499b40, 0x499b80, 0x499b70}}, {{0x499b20, 0x499b10, 0x499b60}}}},
             {M::Choices, &Options::wheelUp, -1, {44, 44}, {40, 40}, 3, 1, true, false, false, {{0x499c40, 0x499c80,
               0x499c68}}, {},
              {{{0x499a78, 0x497d38, 0x497d58}}, {{0x486988, 0x4869a0, 0x499a68}}, {{0x499c30, 0x499c20, 0x499c58}}}},
             {M::Choices, &Options::wheelDown, -1, {44, 44}, {40, 40}, 3, 1, true, false, false, {{0x499cb0, 0x499cf0,
               0x499cd8}}, {},
              {{{0x499a78, 0x497d38, 0x497d58}}, {{0x499b40, 0x499b80, 0x499b70}}, {{0x499ca0, 0x499c90, 0x499cc8}}}},
             {M::Choices, &Options::sideButtons, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x499d40, 0x499d90,
               0x499d78}}, {},
              {{{0x499a78, 0x497d38, 0x497d58}}, {{0x499d18, 0x499d00, 0x499d60}}}},
             {M::Choices, &Options::gestures, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x499aa0, 0x499db8,
               0x499de8}}, {},
              {{{0x496610, 0x497d38, 0x497d58}}, {{0x499db0, 0x499da8, 0x499dc4}}}},
             {M::Choices, &Options::snapPointer, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x499e58, 0x499e48,
               0x499f30}}, {},
              {{{0x499dd0, 0x499968, 0x499e10}}, {{0x499df8, 0x499e38, 0x499e28}}}},
         }},
        // 0x1403030f0
        {OptionsTab::Touch, {{0x498330, 0x498328, 0x498340}}, {
             {M::Choices, &Options::dragReversed, -1, {44, 44}, {40, 40}, 2, 1, false, false, false, {{0x498348, 0x497bc4,
               0x497bbc}}, {},
              {{{0x49833c, 0, 0}}, {{0x498354, 0, 0}}}},
             {M::Choices, &Options::dragReversed, -1, {44, 44}, {40, 40}, -2, 1, true, false, false, {{0x498360, 0x498358,
               0x49838c}}, {},
              {{{0x49833c, 0, 0}}, {{0x498354, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {44, 44}, {40, 40}, 2, 1, false, false, false, {{0x498370, 0x4983b0,
               0x498398}}, {},
              {{{0x49833c, 0, 0}}, {{0x498354, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {44, 44}, {40, 40}, -2, 1, true, false, false, {{0x4983d0, 0x4983c0,
               0x498478}}, {},
              {{{0x49833c, 0, 0}}, {{0x498354, 0, 0}}}},
         }},
        // 0x14030bc30
        {OptionsTab::System, {{0x49a218, 0x49a23c, 0x49a234}}, {
             {M::Choices, &Options::fullScreen, -1, {44, 44}, {40, 40}, 2, 1, true, false, false, {{0x49a158, 0x49a2b8,
               0x49a2a8}}, {},
              {{{0x49a250, 0x49a244, 0x49a278}}, {{0x49a260, 0x49a298, 0x49a288}}}},
             {M::Steps, &Options::windowSize, -1, {44, 44}, {35, 35}, 16, 1, false, false, false, {{0x49a1f8, 0x49a310,
               0x49a478}}, {},
              {{{0x49a2cc, 0x49a2c4, 0x49a2d8}}, {}, {{0x49a2d4, 0, 0}}, {}, {{0x49a2e8, 0, 0}}, {}, {{0x49a2e0, 0, 0}}, {},
               {{0x49a2f4, 0, 0}}, {}, {{0x49a2ec, 0, 0}}, {}, {{0x49a304, 0, 0}}, {}, {{0x49a2fc, 0, 0}}, {}, {{0x49a31c, 0,
               0}}}},
         }},
    };
}

// ---- AIR.exe
std::vector<OptionsTabRows> airTabs() {
    return {
        // 0x140303620
        {OptionsTab::Basic, {{0x49218c, 0x4921d8, 0x4921c8}}, {
             {M::Choices, &Options::shortcutMenu, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x492230, 0x492220,
               0x492268}}, {},
              {{{0x4921e8, 0x4921e0, 0x492200}}, {{0x4921f4, 0x492218, 0x49220c}}}},
             {M::Choices, &Options::skipAll, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x4922c0, 0x4922dc,
               0x4922d4}}, {},
              {{{0x492258, 0x492290, 0x492278}}, {{0x4922b0, 0x4922a8, 0x4922cc}}}},
             {M::Choices, &Options::choicePlace, -1, {30, 30}, {27, 27}, -2, 1, true, false, false, {{0x492300, 0x492330,
               0x492320}}, {},
              {{{0x4922ec, 0x4922e4, 0x4922f8}}, {{0x4922f0, 0x492314, 0x4922f0}}}},
             {M::Choices, &Options::keepVoice, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x481a20, 0x492410,
               0x481a40}}, {},
              {{{0x492360, 0x492348, 0x4923a8}}, {{0x492388, 0x4923e8, 0x4923c8}}}},
             {M::Choices, nullptr, 0, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x492448, 0x492438, 0x492478}}, {},
              {{{0x492400, 0x4917c0, 0x492428}}, {{0x492418, 0x492430, 0x49242c}}}},
             {M::Choices, &Options::firstCursor, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x492198, 0x4924e8,
               0x492518}}, {},
              {{{0x492458, 0x492498, 0x492488}}, {{0x4924c8, 0x4924b0, 0x492500}}}},
             {M::Choices, &Options::rumble, -1, {30, 30}, {27, 27}, 4, 1, true, false, false, {{0x492170, 0x492568,
               0x492550}}, {},
              {{{0x4917a8, 0x492510, 0x492530}}, {{0x49252c, 0x49253c, 0x49252c}}, {{0x492538, 0x492544, 0x492538}},
               {{0x492540, 0x49254c, 0x492548}}}},
         }},
        // 0x140306340
        {OptionsTab::Text1, {{0x493568, 0x49355c, 0x493580}}, {
             {M::Choices, &Options::language, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x493578, 0x493590,
               0x493588}}, {},
              {{{0x4801d8, 0, 0}}, {{0, 0x4801e8, 0}}, {{0, 0, 0x4801f0}}}},
             {M::ChoicesByWidth, &Options::font, -1, {30, 30}, {27, 27}, 5, 1, true, false, false, {{0x493630, 0x493624,
               0x493648}}, {},
              {{{0x4935a8, 0x4935a0, 0}}, {{0x4935c0, 0x4935b8, 0}}, {{0x4935e0, 0x4935d8, 0}}, {{0x493600, 0x4935f8, 0}},
               {{0x493618, 0x49360c, 0}}}},
             {M::Choices, &Options::secondFont, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x493630, 0x493624,
               0x493648}}, {},
              {{{0x4935a8, 0x4935a0, 0x493640}}, {{0x4935c0, 0x4935b8, 0x493658}}, {{0x493600, 0x4935f8, 0x493650}}}},
             {M::Steps, &Options::windowTransparency, -1, {30, 30, 0.95f}, {22, 22}, -256, 16, false, false, false,
               {{0x4936a8, 0x493690, 0x4936e0}}, {},
              {{{0x493670, 0x493664, 0x493670}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x493684,
               0x49367c, 0x493684}}}},
             {M::Choices, &Options::readTexts, -1, {30, 28, 1.0f, -1}, {27, 27}, 3, 1, true, false, false, {{0x493718,
               0x493768, 0x493748}}, {{0, 0x493730, 0}},
              {{{0x492400, 0x4917c0, 0x492428}}, {{0x4936c8, 0x493708, 0x4936f0}}, {{0x492418, 0x492430, 0x49242c}}}},
             {M::Steps, &Options::readColour, -1, {30, 30}, {22, 22}, 20, 1, false, true, false, {{0x4937a8, 0x4937c8,
               0x4937b8}}, {},
              {{{0x493558, 0x493550, 0x493558}}, {}, {}, {}, {{0x49377c, 0x493774, 0x493784}}, {}, {}, {}, {{0x493780,
               0x49378c, 0x493788}}, {}, {}, {}, {{0x49379c, 0x493794, 0x49379c}}, {}, {}, {}, {{0x4937a4, 0x4937a0,
               0x4937b4}}, {}, {}, {}, {{0x493558, 0x493550, 0x493558}}}},
         }},
        // 0x140308080
        {OptionsTab::Text2, {{0x493b58, 0x493b88, 0x493b80}}, {
             {M::Steps, &Options::textSpeed, -1, {30, 30}, {22, 22}, -17, 1, false, false, false, {{0x493bc8, 0x493bb8,
               0x493bf0}}, {},
              {{{0x493b98, 0x493b90, 0x493ba8}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x493ba0,
               0x493bb0, 0x493bac}}}},
             {M::Steps, &Options::characterWait, -1, {30, 30}, {22, 22}, 15, 1, false, false, false, {{0x493b68, 0x493c40,
               0x493c70}}, {},
              {{{0x493be0, 0x493c10, 0x493c00}}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {{0x493c30, 0x493c20,
               0x493c58}}}},
             {M::Steps, &Options::baseWait, -1, {30, 30}, {22, 22}, 12, 1, false, false, false, {{0x493cb0, 0x493ce8,
               0x493cd0}}, {},
              {{{0x493c64, 0x493c88, 0x493c64}}, {}, {}, {}, {{0x493c80, 0x493c98, 0x493c80}}, {}, {}, {}, {{0x493c90,
               0x493ca8, 0x493c90}}, {}, {}, {}, {{0x493ca0, 0x493cc4, 0x493ca0}}}},
         }},
        // 0x1403092f0
        {OptionsTab::Sound, {{0x493d00, 0x493cf8, 0x493d24}}, {
             {M::Slider, &Options::masterVolume, -1, {30, 30}, {}, 32768, 2048, false, false, false, {{0x493d10, 0x493d40,
               0x493d30}}, {},
              {}},
             {M::Slider, &Options::voiceVolume, -1, {30, 30}, {}, 30432, 1902, false, false, false, {{0x493d58, 0x492410,
               0x493d50}}, {},
              {}},
             {M::Slider, &Options::musicVolume, -1, {30, 30}, {}, 14560, 910, false, false, false, {{0x4858b8, 0x4858b8,
               0x493d74}}, {},
              {}},
             {M::Slider, &Options::effectVolume, -1, {30, 30}, {}, 32768, 2048, false, false, false, {{0x493d68, 0x493d8c,
               0x493d80}}, {},
              {}},
             {M::Slider, &Options::systemVolume, -1, {30, 30}, {}, 16384, 1024, false, false, false, {{0x493da0, 0x493d90,
               0x493dc8}}, {},
              {}},
         }},
        // 0x140309850
        {OptionsTab::Voice, {{0x493d58, 0x492410, 0x493d50}}, {
         }},
        // 0x14030a010
        {OptionsTab::Keyboard, {{0x493dd8, 0x493e10, 0x493e04}}, {
             {M::Choices, &Options::skipKeyToggles, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x493e98, 0x493e88,
               0x493ec8}}, {},
              {{{0x493e30, 0x493e20, 0x493e58}}, {{0x493e48, 0x493e78, 0x493e68}}}},
             {M::Choices, &Options::rewindKeyToggles, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x493eb0, 0x493ee8,
               0x493ed8}}, {},
              {{{0x493e30, 0x493e20, 0x493e58}}, {{0x493e48, 0x493e78, 0x493e68}}}},
             {M::Choices, &Options::saveKey, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x493f60, 0x493f5c,
               0x493f80}}, {},
              {{{0x493f08, 0x493ef8, 0x493f30}}, {{0x493f18, 0x493f50, 0x493f40}}}},
             {M::ChoicesByWidth, &Options::loadKey, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x493fd0, 0x493ff0,
               0x493fe8}}, {},
              {{{0x493f08, 0x493ef8, 0x493f30}}, {{0x493f68, 0x493f98, 0x493f88}}, {{0x493fb8, 0x493fa8, 0x493fd8}}}},
             {M::Choices, &Options::upKey, -1, {30, 30}, {27, 27}, -2, 1, true, false, false, {{0x494020, 0x494010,
               0x494050}}, {},
              {{{0x494008, 0x492510, 0x492530}}, {{0x481af8, 0x481b10, 0x493ff8}}}},
         }},
        // 0x14030ac30
        {OptionsTab::Mouse, {{0x494060, 0x494094, 0x49408c}}, {
             {M::Choices, &Options::rightClick, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x494130, 0x494120,
               0x494154}}, {},
              {{{0x4940b0, 0x4940a0, 0x4940f0}}, {{0x4940d0, 0x494110, 0x494100}}}},
             {M::Choices, &Options::bothButtons, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x494070, 0x494140,
               0x494178}}, {},
              {{{0x494008, 0x492510, 0x492530}}, {{0x493fb8, 0x493fa8, 0x493fd8}}}},
             {M::Choices, &Options::wheelButton, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x494160, 0x494198,
               0x494188}}, {},
              {{{0x494008, 0x492510, 0x492530}}, {{0x4940d0, 0x494110, 0x494100}}, {{0x4940b0, 0x4940a0, 0x4940f0}}}},
             {M::Choices, &Options::wheelUp, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x4941d0, 0x494210,
               0x4941f8}}, {},
              {{{0x494008, 0x492510, 0x492530}}, {{0x481af8, 0x481b10, 0x493ff8}}, {{0x4941c0, 0x4941b0, 0x4941e8}}}},
             {M::Choices, &Options::wheelDown, -1, {30, 30}, {27, 27}, 3, 1, true, false, false, {{0x494240, 0x494280,
               0x494268}}, {},
              {{{0x494008, 0x492510, 0x492530}}, {{0x4940d0, 0x494110, 0x494100}}, {{0x494230, 0x494220, 0x494258}}}},
             {M::Choices, &Options::sideButtons, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x4942d0, 0x494320,
               0x494308}}, {},
              {{{0x494008, 0x492510, 0x492530}}, {{0x4942a8, 0x494290, 0x4942f0}}}},
             {M::Choices, &Options::gestures, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x494030, 0x494348,
               0x494378}}, {},
              {{{0x4917a8, 0x492510, 0x492530}}, {{0x494340, 0x494338, 0x494354}}}},
             {M::Choices, &Options::snapPointer, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x494400, 0x4943f0,
               0x4944d0}}, {},
              {{{0x494360, 0x493ef8, 0x4943a8}}, {{0x494388, 0x4943d8, 0x4943c0}}}},
         }},
        // 0x1403053d0
        {OptionsTab::Touch, {{0x492a18, 0x492a90, 0x492a88}}, {
             {M::Choices, &Options::dragReversed, -1, {30, 30}, {27, 27}, 2, 1, false, false, false, {{0x4922c0, 0x4922dc,
               0x4922d4}}, {},
              {{{0x492a9c, 0, 0}}, {{0x492a98, 0, 0}}}},
             {M::Choices, &Options::dragReversed, -1, {30, 30}, {27, 27}, -2, 1, true, false, false, {{0x492aa8, 0x492aa0,
               0x492ad4}}, {},
              {{{0x492a9c, 0, 0}}, {{0x492a98, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {30, 30}, {27, 27}, 2, 1, false, false, false, {{0x492ab8, 0x492af8,
               0x492ae0}}, {},
              {{{0x492a9c, 0, 0}}, {{0x492a98, 0, 0}}}},
             {M::Choices, &Options::swipeReversed, -1, {30, 30}, {27, 27}, -2, 1, true, false, false, {{0x492b18, 0x492b08,
               0x492bc8}}, {},
              {{{0x492a9c, 0, 0}}, {{0x492a98, 0, 0}}}},
         }},
        // 0x14030c5d0
        {OptionsTab::System, {{0x4947b8, 0x4947dc, 0x4947d4}}, {
             {M::Choices, &Options::fullScreen, -1, {30, 30}, {27, 27}, 2, 1, true, false, false, {{0x4946f8, 0x494858,
               0x494848}}, {},
              {{{0x4947f0, 0x4947e4, 0x494818}}, {{0x494800, 0x494838, 0x494828}}}},
             {M::Steps, &Options::windowSize, -1, {30, 30}, {22, 22}, 16, 1, false, false, false, {{0x494798, 0x4948b0,
               0x494a18}}, {},
              {{{0x49486c, 0x494864, 0x494878}}, {}, {{0x494874, 0, 0}}, {}, {{0x494888, 0, 0}}, {}, {{0x494880, 0, 0}}, {},
               {{0x494894, 0, 0}}, {}, {{0x49488c, 0, 0}}, {}, {{0x4948a4, 0, 0}}, {}, {{0x49489c, 0, 0}}, {}, {{0x4948bc, 0,
               0}}}},
         }},
    };
}
// clang-format on

// What a character's row has instead of its name in the table. The first rule that is met counts.
struct VoiceRule {
    int first = -1, last = -1;  // the characters with these numbers, or
    uint32_t named = 0;         // the one whose Japanese name is this text of the exe
    int variable = 0;           // only if this one is set (not 0), or with `unset` if it isn't; 0 = always
    bool unset = false;
    bool away = false;          // it has no row
    OptionWords name, help;
};
struct VoiceRules {
    OptionRow::Letters letters;
    std::vector<VoiceRule> rules;
};

const VoiceRules& voiceRulesFor(LucaGame game) {
    static const VoiceRules kanon{
        {30, 30},
        {{11, 11, 0, 0, false, false, {{0x49b918, 0x49b958, 0x49b940}}, {{0, 0x49b930, 0}}}}};
    static const VoiceRules cartagra{
        {42, 40},
        {{-1, -1, 0x50b698, 0x2f12, false, false, {{0x50b6c0, 0x50b6b0, 0x50b6c0}}, {}},
         {-1, -1, 0x50b698, 0x2f12, true, false, {{0x50b6e0, 0, 0}}, {}}}};
    static const VoiceRules lunaria{
        {44, 44},
        {{-1, -1, 0x499670, 0, false, false, {{0x4996b0, 0x499698, 0x4996b0}}, {{0x499690, 0x499688, 0x499690}}},
         {-1, -1, 0x4996cc, 0x2eee, false, false, {{0x4996d8, 0x499708, 0x4996f8}}, {{0x4996c0, 0x4996e8, 0x4996c0}}},
         {-1, -1, 0x4996cc, 0x2eee, true, false, {{0x499720, 0x499718, 0x499720}}, {}},
         {-1, -1, 0x49973c, 0, false, false, {{0x499778, 0x499768, 0x499798}}, {{0x499728, 0x499758, 0x499748}}},
         {-1, -1, 0x499788, 0x2eef, false, false, {{0x499788, 0x4997d4, 0x499818}}, {{0x4997b8, 0x4997a8, 0x4997e0}}},
         {-1, -1, 0x499788, 0x2eef, true, false, {{0x4997f8, 0x499838, 0x499828}}, {}}}};
    static const VoiceRules air{{30, 30}, {{8, 10, 0, 0x2f2f, true, true, {}, {}}}};
    // HarmoniaFHD.exe 0x1402f0be0 (letters 0x140559240), planetarian_SnowGlobe.exe 0x140317e10 (0x140584310): everyone with the table's name.
    static constexpr OptionsPage::TextLooks kHarmonia{{{nullptr, 44, 1.0f, -1, 0, 0}, {nullptr, 44, 1.0f, -1, 0, 0}, {nullptr, 44, 1.0f, -1, 0, 0}}};
    static constexpr OptionsPage::TextLooks kSnowGlobe{
        {{nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}, {nullptr, 30, 1.0f, 0, 0, 0}}};
    static const VoiceRules harmonia{{.all = &kHarmonia}, {}};
    static const VoiceRules snowGlobe{{.all = &kSnowGlobe}, {}};
    // KOUSAI_TOSHI.exe 0x14035cc50 (0x14059ef10): one character, known by either of two names, has both, one above the other.
    constexpr uint32_t kOwn = OptionWords::kOwn;
    static const OptionWords kFirst{{0x50aea0 | kOwn, 0x50af18 | kOwn, 0x50af48 | kOwn}}, kSecond{{0x50aef8 | kOwn, 0x50aee8 | kOwn, 0x50af28 | kOwn}};
    static const VoiceRules kousai{
        {44, 40},
        {{-1, -1, 0x50aeb8 | kOwn, 0, false, false, kFirst, kSecond}, {-1, -1, 0x50aea0 | kOwn, 0, false, false, kFirst, kSecond}}};
    switch (game) {
        case LucaGame::Harmonia: return harmonia;
        case LucaGame::KousaiToshi: return kousai;
        case LucaGame::SnowGlobe: return snowGlobe;
        case LucaGame::Kanon: return kanon;
        case LucaGame::Cartagra: return cartagra;
        case LucaGame::Lunaria: return lunaria;
        case LucaGame::Air: return air;
        case LucaGame::SummerPocketsRB: {  // guess: every character with the name in _voice_param; not checked in SummerPocketsRB.exe
            static const VoiceRules summerPockets{{44, 44}, {}};
            return summerPockets;
        }
        case LucaGame::Loopers: {  // guess: the same; not checked in LOOPERS.exe
            static const VoiceRules loopers{{44, 44}, {}};
            return loopers;
        }
        case LucaGame::LittleBusters:  // not used: it has its own page, early_config_win.hpp
        case LucaGame::Unknown: break;
    }
    fail("Luca System: the voices on this game's options screen are not known");
}

OptionsPage::Texts read(const ExeImage& exe, const OptionWords& words) {
    OptionsPage::Texts texts;
    for (size_t i = 0; i < texts.size(); ++i) {
        if (words.at[i] == 0) continue;
        const uint64_t at = exe.base() + (words.at[i] & ~OptionWords::kOwn);
        texts[i] = utf8ToUtf16(exe.string((words.at[i] & OptionWords::kOwn) != 0 ? at | ExeImage::kHere : at));
        // LOOPERS.exe writes a number in front of some words, "[398]...": guess, their width; it isn't shown. No other exe has it.
        if (const size_t end = texts[i].find(u']'); texts[i].starts_with(u'[') && end != std::u16string::npos &&
                                                    texts[i].find_first_not_of(u"0123456789", 1) == end)
            texts[i].erase(0, end + 1);
    }
    return texts;
}

}  // namespace

const std::vector<OptionsTabRows>& optionsTabsFor(LucaGame game) {
    switch (game) {
        case LucaGame::Kanon: {
            static const std::vector<OptionsTabRows> tabs = kanonTabs();
            return tabs;
        }
        case LucaGame::Harmonia: {
            static const std::vector<OptionsTabRows> tabs = harmoniaTabs();
            return tabs;
        }
        case LucaGame::KousaiToshi: {
            static const std::vector<OptionsTabRows> tabs = kousaiTabs();
            return tabs;
        }
        case LucaGame::SnowGlobe: {
            static const std::vector<OptionsTabRows> tabs = snowGlobeTabs();
            return tabs;
        }
        case LucaGame::Cartagra: {
            static const std::vector<OptionsTabRows> tabs = cartagraTabs();
            return tabs;
        }
        case LucaGame::Lunaria: {
            static const std::vector<OptionsTabRows> tabs = lunariaTabs();
            return tabs;
        }
        case LucaGame::Air: {
            static const std::vector<OptionsTabRows> tabs = airTabs();
            return tabs;
        }
        case LucaGame::SummerPocketsRB: {
            static const std::vector<OptionsTabRows> tabs = summerPocketsTabs();
            return tabs;
        }
        case LucaGame::Loopers: {
            static const std::vector<OptionsTabRows> tabs = loopersTabs();
            return tabs;
        }
        case LucaGame::LittleBusters:  // not used: it has its own page, early_config_win.hpp
        case LucaGame::Unknown: break;
    }
    fail("Luca System: the rows of this game's options screen are not known");
}

const OptionsTabRows& optionsTabRows(LucaGame game, OptionsTab tab) {
    return optionsTabsFor(game)[static_cast<size_t>(tab)];
}

OptionsPage::Texts optionWords(const ExeImage& exe, const OptionWords& words) {
    if (!identifyExe(exe).knownBuild) fail("Luca System: another build of this exe, its words can't be found");
    return read(exe, words);
}

OptionRow::Letters voiceLetters(LucaGame game) { return voiceRulesFor(game).letters; }

std::vector<VoiceRow> voiceRows(LucaGame game, const ExeImage& exe, const VoiceTable& table, const std::function<int(int)>& variable) {
    if (!identifyExe(exe).knownBuild) fail("Luca System: another build of this exe, its words can't be found");
    const VoiceRules& rules = voiceRulesFor(game);
    std::vector<VoiceRow> rows;
    for (int c = 0; c < static_cast<int>(table.characters.size()); ++c) {
        const std::vector<std::string>& names = table.characters[static_cast<size_t>(c)].names;
        const std::string first = names.empty() ? std::string() : names[0];
        if (first.find('\\') != std::string::npos) continue;
        const auto met = [&](const VoiceRule& r) {
            const bool his = r.named != 0 ? toLowerAscii(exe.string(exe.base() + (r.named & ~OptionWords::kOwn) + (r.named & OptionWords::kOwn ? ExeImage::kHere : 0))) == toLowerAscii(first) : c >= r.first && c <= r.last;
            return his && (r.variable == 0 || (variable(r.variable) == 0) == r.unset);
        };
        const auto rule = std::find_if(rules.rules.begin(), rules.rules.end(), met);
        if (rule == rules.rules.end()) {
            VoiceRow row;
            row.character = c;
            for (size_t l = 0; l < std::min(names.size(), row.name.size()); ++l) row.name[l] = utf8ToUtf16(names[l]);
            rows.push_back(std::move(row));
        } else if (!rule->away) {
            rows.push_back({c, read(exe, rule->name), read(exe, rule->help)});
        }
    }
    return rows;
}

int* settingOf(const OptionRow& row, Options& options) {
    if (row.setting) return &(options.*row.setting);
    if (row.ownIndex < 0 || static_cast<size_t>(row.ownIndex) >= options.own.size()) {
        fail("Luca System: a row of the options for a setting that isn't there");
    }
    return &options.own[static_cast<size_t>(row.ownIndex)];
}

OptionsPage::TextLooks textLooks(const OptionRow::Letters& letters) {
    if (letters.all) return *letters.all;
    OptionsPage::TextLooks looks;
    for (OptionsPage::TextLook& look : looks) look.size = letters.size;
    looks[1].size = letters.englishSize;
    looks[1].stretch = letters.englishStretch;
    looks[1].down = letters.englishDown;
    return looks;
}

void addOptionRows(OptionsPage& page, const OptionsTabRows& tab, const ExeImage& exe, Options& options,
                   const std::vector<OptionsPage::Texts>& languages) {
    if (!identifyExe(exe).knownBuild) fail("Luca System: another build of this exe, its words can't be found");
    for (const OptionRow& row : tab.rows) {
        const OptionsPage::TextLooks nameLook = textLooks(row.nameLetters), choiceLook = textLooks(row.choiceLetters);
        const OptionsPage::Texts name = read(exe, row.name), help = read(exe, row.help);
        std::vector<OptionsPage::Texts> choices;
        if (row.languageNames) {
            choices = languages;
        } else {
            choices.reserve(row.choices.size());
            for (const OptionWords& words : row.choices) choices.push_back(read(exe, words));
        }
        int* const value = settingOf(row, options);
        switch (row.maker) {
            case M::Choices:
                page.addChoices(nameLook, choiceLook, name, help, row.count, value, choices, row.lineBelow);
                break;
            case M::ChoicesByWidth:
                page.addChoicesByWidth(nameLook, choiceLook, name, help, row.count, value, choices);
                break;
            case M::Steps:
                page.addSteps(nameLook, choiceLook, name, help, row.count, row.step, value, row.wraps, choices);
                break;
            case M::Slider: page.addSlider(nameLook, name, help, row.count, row.step, value); break;
        }
    }
}

}  // namespace nyan::luca
