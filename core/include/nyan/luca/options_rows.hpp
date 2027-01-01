#pragma once

// The rows of the options screen as data: for each of its nine pages which settings are on it, in which order, how they are
// shown and what their words are. The exes build them with a function per page (Kanon.exe 0x140304340 to 0x14030ce70, the
// addresses stand with the tables in options_rows.cpp); each table is what that function hands to the makers of rows, taken
// down while it ran in an interpreter. What a page has beyond rows - notes below them, hints, what a tap does - is the
// options screen's own (tasks/options_menu.hpp).

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/params.hpp"

namespace nyan::luca {

enum class OptionsTab : uint8_t { Basic, Text1, Text2, Sound, Voice, Keyboard, Mouse, Touch, System };  // as they are made
constexpr int kOptionsTabs = 9;

// A text in Japanese, English and Chinese (planetarian_SnowGlobe.exe: in five languages): where the exe has its UTF-8 strings, less
// 0x140000000; 0 = there is none (the drawing takes another language's then).
struct OptionWords {
    static constexpr uint32_t kOwn = 0x80000000;  // with it: a place of this very exe (ExeImage::kHere)
    std::array<uint32_t, kMostLanguages> at{};
    bool empty() const { return std::all_of(at.begin(), at.end(), [](uint32_t a) { return a == 0; }); }
};

struct OptionRow {
    enum class Maker : uint8_t {
        Choices,         // OptionsPage::addChoices(), Kanon.exe 0x14004d600
        ChoicesByWidth,  // addChoicesByWidth(), 0x14004e870
        Steps,           // addSteps(), 0x14004f590
        Slider,          // addSlider(), 0x140051020
    };
    // The letters of a text. The exes have tables of three languages, which differ in the English one only.
    struct Letters {
        int size = 0;
        int englishSize = 0;
        float englishStretch = 1.0f;
        int englishDown = 0;
        const OptionsPage::TextLooks* all = nullptr;  // each language's own, instead
    };

    Maker maker = Maker::Choices;
    int Options::*setting = nullptr;  // nullptr: Options::own[ownIndex]
    int ownIndex = -1;
    Letters nameLetters, choiceLetters;  // the second not for a Slider
    // Choices: how many; below 0 the first stands for the highest value. Steps and Slider: the highest value; below 0 it is
    // at the left.
    int count = 0;
    int step = 1;
    bool lineBelow = false;           // Choices
    bool wraps = false;               // Steps: goes on at the other end
    bool languageNames = false;       // its choices are the languages the game offers (CARTAGRA.exe 0x140362850)
    OptionWords name, help;
    std::vector<OptionWords> choices;
};

struct OptionsTabRows {
    OptionsTab tab = OptionsTab::Basic;
    OptionWords name;
    std::vector<OptionRow> rows;  // of Voice: none, its rows are the characters of _voice_param
};

// All nine in the order of the screen's tabs. Those of LOOPERS.exe and SummerPocketsRB.exe are put
// together from their plain data: options_rows_data.cpp.
const std::vector<OptionsTabRows>& optionsTabsFor(LucaGame game);
const OptionsTabRows& optionsTabRows(LucaGame game, OptionsTab tab);

// ---- the page Voice

// Its rows are sliders for the characters of _voice_param that aren't versions of another one ("parent\\name"): 0x8000 in steps
// of 0x800, the setting Options::characterVolume of the character's number, the letters as `voiceLetters` says. Some have
// other words than the table, and some stay away until the player has got far enough; a variable of the main script context
// tells. Kanon.exe 0x14030a0c0, CARTAGRA.exe 0x14036d410, LUNARiA.exe 0x140307c60, AIR.exe 0x140309850.
struct VoiceRow {
    int character = 0;
    OptionsPage::Texts name, help;
};
constexpr int kVoiceHighest = 0x8000, kVoiceStep = 0x800;
OptionRow::Letters voiceLetters(LucaGame game);
// `variable`: a value of the main context. Throws as optionsTabsFor() and optionWords() do.
std::vector<VoiceRow> voiceRows(LucaGame game, const ExeImage& exe, const VoiceTable& table, const std::function<int(int)>& variable);

// ---- putting them on a page

// The words, out of the player's exe. Only for the build that was read (LucaExe::knownBuild); throws nyan::Error otherwise.
OptionsPage::Texts optionWords(const ExeImage& exe, const OptionWords& words);

// The setting a row stands for.
int* settingOf(const OptionRow& row, Options& options);

OptionsPage::TextLooks textLooks(const OptionRow::Letters& letters);

// Puts a tab's rows on its page. `languages`: the words for a row with languageNames.
void addOptionRows(OptionsPage& page, const OptionsTabRows& tab, const ExeImage& exe, Options& options,
                   const std::vector<OptionsPage::Texts>& languages);

}  // namespace nyan::luca
