// Second half of the options screen: the pages Text 2, Sound, Voice, Keyboard, Mouse and System, and what the settings of
// keys, mouse and touch make of the input. Kanon.exe 0x140308900 to 0x14030f3a0. The rows themselves are in options_rows.cpp.
//
// Left out in all of them: what the exes do on a Steam Deck (they grey the rows of keys, mouse and window, and show Proton's
// version). They ask Steam (Kanon.exe 0x1400a00f0), and for us the answer is no.

#include <algorithm>
#include <optional>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_list.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {

constexpr uint64_t kBase = 0x140000000;
constexpr int kPlainPicture = 65000;  // of one colour, made by the engine
constexpr uint32_t kNoFace = 0xff423c3a;

// What the exe's formatter (Kanon.exe 0x1400775a0) makes of the notes: "%d" twice, "%%" is one "%", any other "%" stays.
std::string withNumbers(const std::string& format, int first, int second) {
    std::string out;
    int numbers = 0;
    for (size_t i = 0; i < format.size(); ++i) {
        const char next = i + 1 < format.size() ? format[i + 1] : '\0';
        if (format[i] == '%' && next == 'd') {
            out += std::to_string(numbers++ == 0 ? first : second);
            ++i;
        } else {
            out += format[i];
            if (format[i] == '%' && next == '%') ++i;
        }
    }
    return out;
}

// The row that changes a setting; the number of rows if there is none. (The exes look for its Japanese name.)
int rowOf(const OptionsPage& page, const int* setting) {
    int i = 0;
    for (const auto& row : page.rows()) {
        if (row->value == setting) break;
        ++i;
    }
    return i;
}

}  // namespace

OptionsPagesRules optionsPagesRulesFor(LucaGame game) {
    OptionsPagesRules r;
    switch (game) {
        case LucaGame::Harmonia: optionsPagesRulesOfHarmonia(r); break;
        case LucaGame::SnowGlobe: optionsPagesRulesOfSnowGlobe(r); break;
        case LucaGame::KousaiToshi: optionsPagesRulesOfKousai(r); break;
        case LucaGame::Cartagra:
            // CARTAGRA.exe 0x14036c920, 0x14036fd20, 0x140370e10
            r.englishHigher = true;
            r.systemNote.englishDown = 5;
            r.systemNote.taller = 1;  // 13 below the text, not notePadX_ (12)
            r.systemNoteNarrower = 0x2a;
            r.noteColour = 0xff303030;
            // 0x14036d410
            r.facePicture = 0x50b6d0;
            r.facesMayStand = true;
            r.englishVoiceNarrower = 30;
            r.sampleUp = 22;
            r.languageRows = false;
            r.mouseNotes = {exeTexts(0x50bda0, 0x50bd40, 0x50bf10), exeTexts(0x50be50, 0x50bff0, 0x50bf80)};
            r.windowSizeNote = exeTexts(0x50c300, 0x50c1e0, 0x50c4e0);
            r.versionWords = 0x50c0d8;
            r.versionColour = 0xffffffff;
            break;
        case LucaGame::Lunaria:
        case LucaGame::Loopers:
            // LUNARiA.exe 0x140307120, 0x14030b6e0, 0x14030c7d0
            r.text2Note = {16, 0, 2, 0};
            r.mouseNote = {5, -0x13, -6, 0};
            r.englishHigher = true;
            r.systemNote.englishDown = 5;
            r.systemNote.taller = -3;  // 13 below the text, not notePadX_ (16)
            r.systemNoteNarrower = 0x2a;
            r.noteColour = 0xffffe1dc;
            r.facesAcross = 4;
            r.closerLines = true;
            r.trackDown = 3;
            r.versionColour = 0xff000000;
            if (game == LucaGame::Loopers) {
                // guess: LUNARiA.exe's looks. Not checked in LOOPERS.exe, whose options are of an older class (cConfig). Data: the
                // words, and the faces, ten in a row.
                r.noteColour = 0xffffffff;  // guess: 0x14042ea6c, white and black together before the turn buttons' cells, as the others' notes
                r.facePicture = 0x441020;
                r.faceSize = 96;
                r.facesAcross = 10;
                r.mouseNotes = {exeTexts(0x441720, 0x4416c0, 0x441890), exeTexts(0x4417d0, 0x441970, 0x441900)};
                r.windowSizeNote = exeTexts(0x4425a0, 0x442820, 0x442700);
                r.versionWords = 0x440060;
                r.versionColour = 0xffffffff;  // guess: its page is dark, and black can't be read there
                break;
            }
            // 0x140307c60
            r.faces = {{0x499670, 0, -1}, {0x4996cc, 12014, 4}, {0x49973c, 0, -1}, {0x499788, 12015, 5}};
            r.otherFace = 6;
            r.facePicture = 0x497a10;
            r.voiceNameWidth = 600;
            r.voiceChoicesWidth = 1104;
            r.mouseNotes = {exeTexts(0x499e80, 0x499fc0, 0x499f50), exeTexts(0x49a0a0, 0x49a020, 0x49a170)};
            r.windowSizeNote = exeTexts(0x49a330, 0x49a5b0, 0x49a490);
            r.versionWords = 0x49a228;
            break;
        case LucaGame::Air:
            r.noteColour = 0xfffaf0e1;
            r.systemNoteNarrower = 0x12;
            r.versionColour = 0xff000000;
            // AIR.exe 0x140309850
            r.facePicture = 0x493db0;
            r.faceSize = 74;
            r.mouseNotes = {exeTexts(0x494420, 0x494560, 0x4944f0), exeTexts(0x494640, 0x4945c0, 0x494710)};
            r.windowSizeNote = exeTexts(0x4948d0, 0x494b50, 0x494a30);
            r.versionWords = 0x4947c8;
            break;
        case LucaGame::Kanon:
        case LucaGame::SummerPocketsRB:
        case LucaGame::LittleBusters:  // not used: it has its own page, early_config_win.hpp
        case LucaGame::Unknown:
            r.noteColour = 0xfff5f0eb;
            r.systemNoteNarrower = 0x12;
            r.versionColour = 0xff000000;
            r.faceSize = 74;
            if (game == LucaGame::SummerPocketsRB) {
                // The words: Data. The rest is a guess, Kanon.exe's; not checked in SummerPocketsRB.exe
                r.noteColour = 0xa0f5f5aa;  // Data: 0x1406dd2a8 for LUNARiA.exe's 0x1404802b8 and Kanon.exe's 0x140483aa8
                r.mouseNotes = {exeTexts(0x6fb370, 0x6fb310, 0x6fb4e0), exeTexts(0x6fb420, 0x6fb5c0, 0x6fb550)};
                r.windowSizeNote = exeTexts(0x6fb8c0, 0x6fb7a0, 0x6fba10);
                r.versionWords = 0x6fb668;
                r.facePicture = 0x6f3208;  // eighteen in a row, 111 high
                r.faceSize = 111;
                break;
            }
            // Kanon.exe 0x14030a0c0
            r.facePicture = 0x49b988;
            r.faceOfRow = {0, 1, 2, 3, 4, 6, 8, 5, 7, 9, 10, 11, 12, 14, 13};  // 0x14049cd90
            r.mouseNotes = {exeTexts(0x49c050, 0x49bff0, 0x49c1c0), exeTexts(0x49c100, 0x49c2a0, 0x49c230)};
            r.windowSizeNote = exeTexts(0x49c5a0, 0x49c480, 0x49c6f0);
            r.versionWords = 0x49c348;
            break;
    }
    return r;
}

// ---- what the pages share ---------------------------------------------------------------------------------------------

// CARTAGRA.exe 0x14036a0c0: the names (0x1410e6150, got through 0x1401dcdc0) of the languages the game offers (0x140592a0c, 0x140592a10).
// 0x140362850 makes each a text in that language alone, so its letters are that language's whatever the game's is now.
std::vector<OptionsPage::Texts> OptionsMenu::languageWords() const {
    const LanguageStrings names = fixedText(*engine_.exe, FixedText::LanguageName);
    std::vector<OptionsPage::Texts> all;
    for (const Language offered : engine_.languages()) {
        const auto language = static_cast<size_t>(offered);
        all.emplace_back()[language] = names[static_cast<size_t>(languageWithText(names, static_cast<int>(offered)))];
    }
    return all;
}

OptionsPage& OptionsMenu::makePage(OptionsTab tab, const std::function<void(OptionsPage&)>& prepare,
                                   const std::function<void(OptionsPage&, size_t row)>& afterRow) {
    const OptionsTabRows& rows = optionsTabRows(engine_.game, tab);
    OptionsPage& page = list_.addOptionsPage(optionWords(*engine_.exe, rows.name));
    if (pagesRules.pageNameWidth != 0 && tab != OptionsTab::Voice) {
        page.nameWidth = pagesRules.pageNameWidth;
        page.moreLeft += pagesRules.pageMoreLeft;
        page.columnGap += pagesRules.pageMoreGap;
    }
    const std::array<int, 2>& back = tab == OptionsTab::Voice ? pagesRules.voiceBack : pagesRules.pageBack;
    page.backX = back[0], page.backY = back[1];
    if (prepare) prepare(page);
    if (!afterRow) {
        addOptionRows(page, rows, *engine_.exe, options(), languageWords());
        return page;
    }
    // Row by row, for a maker that does something between two rows.
    for (size_t i = 0; i < rows.rows.size(); ++i) {
        OptionsTabRows one;
        one.tab = rows.tab;
        one.rows.push_back(rows.rows[i]);
        addOptionRows(page, one, *engine_.exe, options(), languageWords());
        afterRow(page, i);
    }
    return page;
}

void OptionsMenu::markStartValues(OptionsPage& page, OptionsTab tab) {
    const std::vector<OptionRow>& rows = optionsTabRows(engine_.game, tab).rows;
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].setting != nullptr) page.row(static_cast<int>(i)).mark = pageHost().startValues().*rows[i].setting;
}

// The rows L of Keyboard and left + right button of Mouse. Kanon.exe: onAction 0x14030e790, onTap 0x14030e820 and 0x14030e6d0,
// onDefaults 0x14030f060, onPrepareDraw 0x14030f0b0 and 0x14030ef50.
void OptionsMenu::openLanguages(OptionsPage& page, const int* setting, int languages) {
    OptionsPage::Row& row = page.row(rowOf(page, setting));
    // OptionsPage calls this only while the hint can be used.
    row.onAction = [this](OptionsPage::Row&) {
        LanguageList& list = engine_.languageList();
        list.start();
        while (list.startedWithParents()) Fiber::yield();
    };
    row.actionSound = 4;
    row.onTap = [this, &page, setting, languages](OptionsPage::Row&) {
        if (*setting != languages) return;
        engine_.sound->system().play({.id = 4});
        page.hints.press(OptionsPage::kRowAction);
    };
    row.tapSound = 0;
    page.onDefaults = [this] { options().languageShown = pageHost().startValues().languageShown; };
    page.addHint(OptionsPage::kRowAction, bit(Key::Decide), engine_.dialog().fixedText(FixedText::HintLanguages));
    const int index = row.index;
    page.onPrepareDraw = [&page, setting, languages, index] {
        const bool now = page.selected == index && *setting == languages;
        page.hints.setState(OptionsPage::kRowAction, now ? GuideButtons::kUsable : GuideButtons::kHidden);
    };
}

// Kanon.exe 0x14030f2c0, CARTAGRA.exe 0x140372b50, LUNARiA.exe 0x14030e160, AIR.exe 0x14030ea40: the same in all four. The row is
// asked for by its number, 4 (the exes' page +0x2f5c), not by its setting.
void OptionsMenu::prepareTouchHints(OptionsPage& page) {
    const bool now = page.selected == 4 && options().twoFingers == 1;
    page.hints.setState(OptionsPage::kRowAction, now ? GuideButtons::kUsable : GuideButtons::kHidden);
}

// Not ported, since they only ask Steam for a Steam Deck (see the top of the file): 0x14030ee80 (onPrepareDraw of System: its
// hint kDefaults greyed), 0x14030f180 (of Keyboard: every row's +0xdbb), and the second halves of 0x14030f0b0 and 0x14030ef50.
// CARTAGRA.exe has the four at 0x140372780, 0x140372a30, 0x140372960 and 0x140372850; the first halves of the last two set the
// state of a hint kRowAction that its pages Keyboard and Mouse never add.

// The box of a note, and the note in its middle. `height`: of the text; `textWidth`: what is put into the middle.
void OptionsMenu::drawNoteBox(OptionsPage& page, Text& text, int height, int textWidth, const OptionsPagesRules::NoteBox& how) {
    const NoteFrame frame{layout_.viewWidth, noteWidth_, noteGap_, notePadX_, width, page.nextY, page.extraWidth};
    const NotePlace at = notePlace(pagesRules, how, frame, height, textWidth, engine_.language == Language::English);
    engine_.parts->frame(noteRadius_, static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(noteWidth_),
                         static_cast<float>(at.height), 1, pagesRules.noteColour);
    text.x = at.textX;
    text.y = at.textY;
    text.draw(0xff);
}

OptionsMenu::NotePlace OptionsMenu::notePlace(const OptionsPagesRules& rules, const OptionsPagesRules::NoteBox& how, const NoteFrame& frame,
                                              int height, int textWidth, bool english) {
    NotePlace at;
    at.x = (frame.viewWidth - frame.noteWidth) / 2 + frame.left;
    at.y = frame.gap + frame.nextY - how.up;
    at.height = height + frame.padding * 2 + how.taller;
    at.textX = how.atPage ? frame.left : (frame.noteWidth - textWidth) / 2 + at.x;
    at.textY = frame.padding + at.y + how.textDown;
    if (english) {
        at.textY += how.englishDown;
        if (rules.englishHigher) at.textY += frame.screenWidth * -2 / 1280;
    }
    return at;
}

// ---- Text 2 -------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140308900, CARTAGRA.exe 0x14036bb60, LUNARiA.exe 0x140306110, AIR.exe 0x140308080
void OptionsMenu::makeText2Page() {
    OptionsPage& page = makePage(OptionsTab::Text2);
    markStartValues(page, OptionsTab::Text2);
    list_.pages.back()->afterDraw = [this](ItemSelect::Page& p) {
        drawText2Notes(*p.options);
        drawSample(p, -1);
    };
}

// Kanon.exe 0x1403096c0, CARTAGRA.exe 0x14036c920, LUNARiA.exe 0x140307120, AIR.exe 0x140308e40, without the sample at their
// ends (drawSample).
void OptionsMenu::drawText2Notes(OptionsPage& page) {
    // The notes belong to the wait for each character and to the row below it, the wait for each message.
    const int first = rowOf(page, &options().characterWait);
    if (page.selected < first || page.selected > first + 1) return;
    // With the mouse they would cover what is seen while the page is pulled away.
    if (slide_.state != SlideScreen::Resting && engine_.input->device == Device::Mouse) return;
    Text& text = text1Notes_[static_cast<size_t>(page.selected - first)].current();
    // Both notes stand as the first one's Japanese text would, in every language (exe).
    drawNoteBox(page, text, text.textHeight(), text1Notes_[0][0].widest, pagesRules.text2Note);
}

void OptionsMenu::drawSample(ItemSelect::Page& page, int neighbour) {
    // Kanon.exe 0x1400269f0, LUNARiA.exe 0x140028940: the page that comes, once it can be seen. 0x140301b30: the one it takes the place of.
    const bool slides = list_.target != kUnset;
    const int beside = page.index + neighbour;
    if (slides && list_.page == beside) return;  // that one draws it
    const bool seen = slides && (list_.slideX.elapsed != 0.0f || list_.slideNeighbour.elapsed != 0.0f);
    int x = page.options->extraWidth;
    if (seen && list_.target == beside && list_.page == page.index) x = layout_.viewLeft + page.options->moreLeft;
    const int y = layout_.viewHeight - sample_.height() + layout_.viewTop - pagesRules.sampleUp;
    // KOUSAI_TOSHI.exe 0x140361dc0: in the middle of the screen, its rows begin at 152 there.
    const int from = pagesRules.pageNameWidth != 0 ? width - 152 * 2 : layout_.viewWidth;
    sample_.draw(x + (from - sample_.width()) / 2, y);
}

// ---- Sound --------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140309b60, CARTAGRA.exe 0x14036cdc0, LUNARiA.exe 0x1403075b0, AIR.exe 0x1403092f0
void OptionsMenu::makeSoundPage() {
    OptionsPage& page = makePage(OptionsTab::Sound);
    page.noBar = true;
    markStartValues(page, OptionsTab::Sound);
    for (const auto& row : page.rows()) row->trackDown = pagesRules.trackDown;
}

// ---- Voice --------------------------------------------------------------------------------------------------------------

// The second half of the four functions below.
std::vector<OptionsDrawing::Cut> optionsVoiceFaces(const OptionsPagesRules& r, const ExeImage& exe, const VoiceTable& table,
                                                   const std::vector<VoiceRow>& voices, const std::function<int(int)>& variable,
                                                   bool pictureStands, int width, int height) {
    std::vector<OptionsDrawing::Cut> cuts(table.characters.size());
    for (size_t row = 0; row < voices.size(); ++row) {
        const auto character = static_cast<size_t>(voices[row].character);
        const std::vector<std::string>& names = table.characters[character].names;
        const auto special = std::find_if(r.faces.begin(), r.faces.end(), [&](const OptionsPagesRules::Face& f) {
            return !names.empty() && toLowerAscii(names[0]) == toLowerAscii(exeString(exe, f.tableName));
        });
        int column = voices[row].character, line = 0;
        if (special == r.faces.end()) {
            if (r.otherFace >= 0) column = r.otherFace;
        } else if (special->variable != 0 && variable(special->variable) == 0) {
            column = special->unknown;
        }
        if (row < r.faceOfRow.size()) column = r.faceOfRow[row];
        if (character + 1 == table.characters.size()) column += r.lastVoiceFace;
        if (r.facesMayStand && pictureStands) {
            std::swap(column, line);
        } else if (r.facesAcross != 0 && column >= r.facesAcross) {
            column -= r.facesAcross;
            line = 1;
        }
        cuts[character] = {static_cast<int16_t>(column * width), static_cast<int16_t>(line * height), static_cast<int16_t>(width),
                           static_cast<int16_t>(height)};
    }
    return cuts;
}

// Kanon.exe 0x14030a0c0, CARTAGRA.exe 0x14036d410, LUNARiA.exe 0x140307c60, AIR.exe 0x140309850
void OptionsMenu::makeVoicePage() {
    const OptionsPagesRules& r = pagesRules;
    OptionsPage& page = makePage(OptionsTab::Voice, [this, &r](OptionsPage& p) {
        p.insetRight = value264dc_;
        if (r.voiceNameWidth != 0) p.nameWidth = r.voiceNameWidth;
        if (r.voiceChoicesWidth != 0) p.choicesWidth = r.voiceChoicesWidth;
        if (r.voiceRowHeight != 0) p.rowHeight = r.voiceRowHeight;
        if (r.voiceRowGap >= 0) p.rowGap = r.voiceRowGap;
        p.nameNarrower[1] = r.englishVoiceNarrower;
    });
    const OptionsPage::TextLooks look = textLooks(voiceLetters(engine_.game));
    std::vector<int>& volumes = options().characterVolume;
    const std::vector<int>& startVolumes = pageHost().startValues().characterVolume;
    const VoiceTable& table = engine_.app().voices();

    const auto variable = [this](int number) { return engine_.script().variable(number); };
    const std::vector<VoiceRow> voices = voiceRows(engine_.game, *engine_.exe, table, variable);
    for (const VoiceRow& voice : voices) {
        const auto character = static_cast<size_t>(voice.character);
        if (character >= volumes.size()) fail("Luca System: a character without a volume among the settings");
        OptionsPage::Row& row = page.addSlider(look, voice.name, voice.help, kVoiceHighest, kVoiceStep, &volumes[character]);
        if (character < startVolumes.size()) row.mark = startVolumes[character];
        row.trackDown = r.trackDown;
        if (r.closerLines && !voice.help[0].empty()) {
            // LUNARiA.exe 0x14030821e: two lines of letters are higher than a row of this page.
            row.down[0] -= 2;
            row.lineSpacing[0] += 4;
            row.down[1] -= 7;
            row.lineSpacing[1] += 9;
            row.down[2] -= 2;
            row.lineSpacing[2] += 4;
        }
    }

    page.addHint(OptionsPage::kDecide);
    // Not ported: a hint kRowExtra1 with key 8 (Kanon.exe 0x14049b968) and, behind it on every row, the window in which the
    // volume of the sample voices is set, task::cOptionsSampleVoiceAdjust (0x14030e900 starts it, CARTAGRA.exe 0x140372040;
    // tasks/voice_adjust.hpp has the task's numbers and lists the window's functions). The page hides the hint in every frame unless the developers' switch 0x140583b0c is on (0x14030f260,
    // LUNARiA.exe 0x14030e100, AIR.exe 0x14030e9e0), and OptionsPage takes neither key nor tap for a hidden hint. Only words
    // on the command line set the switch (0x1402b7310).
    if (r.facePicture == 0) return;

    Image& picture = page.icons;
    if (const std::optional<int> id = engine_.files->find(FileKind::Images, exeString(*engine_.exe, r.facePicture))) picture.open(*id);
    if (picture.stateNow() == -1) {
        picture.open(kPlainPicture);
        picture.color.fill(kNoFace);
    }
    page.iconCuts = optionsVoiceFaces(r, *engine_.exe, table, voices, variable, static_cast<int>(picture.width) < static_cast<int>(picture.height),
                                      r.faceSize != 0 ? r.faceSize : value264cc_, r.faceSize != 0 ? r.faceSize : value264d0_);
    page.iconX = value264d4_;
    page.iconY = value264d8_;
}

// ---- Keyboard -----------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14030a9a0, CARTAGRA.exe 0x14036df20, LUNARiA.exe 0x140309320, AIR.exe 0x14030a010. (CARTAGRA.exe also names the
// pictures of its help here, 0x14005c1d0: the manual's task has them.)
void OptionsMenu::makeKeyboardPage() {
    OptionsPage& page = makePage(OptionsTab::Keyboard);
    page.addHint(OptionsPage::kHelp);
    page.addHint(OptionsPage::kDefaults);
    if (pagesRules.languageRows) openLanguages(page, &options().loadKey, 2);
    page.helpPage[0] = 0;
}

// ---- Mouse --------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14030b5b0, CARTAGRA.exe 0x14036eaa0, LUNARiA.exe 0x14030a070, AIR.exe 0x14030ac30
void OptionsMenu::makeMousePage() {
    OptionsPage& page = makePage(OptionsTab::Mouse, [this](OptionsPage& p) {
        p.rowHeight = smallRowHeight_;
        if (pagesRules.mouseBoxHeight != 0) p.boxHeight = pagesRules.mouseBoxHeight, p.boxRadius = pagesRules.mouseBoxRadius;
    });
    page.addHint(OptionsPage::kHelp);
    page.addHint(OptionsPage::kDefaults);
    if (pagesRules.languageRows) openLanguages(page, &options().bothButtons, 1);
    page.helpPage[0] = 1;

    for (size_t i = 0; i < mouseNotes_.size(); ++i) {
        setUpNote(mouseNotes_[i], 2);
        mouseNotes_[i].setTexts(words(pagesRules.mouseNotes[i]));
    }
    page.onDraw = [this](OptionsPage& p) { drawMouseNotes(p); };
}

// Kanon.exe 0x14030c940, CARTAGRA.exe 0x14036fd20, LUNARiA.exe 0x14030b6e0, AIR.exe 0x14030c090
void OptionsMenu::drawMouseNotes(OptionsPage& page) {
    LanguageTexts* note = nullptr;
    if (page.selected == rowOf(page, &options().gestures)) note = &mouseNotes_[0];
    else if (page.selected == rowOf(page, &options().bothButtons)) note = &mouseNotes_[1];
    if (note == nullptr || page.empty()) return;
    // In the middle stands the widest of all languages; and the box has always the height of the first note.
    int widest = 0;
    for (int l = 0; l < languageCount(engine_.game); ++l) widest = std::max(widest, (*note)[l].widest);
    drawNoteBox(page, note->current(), mouseNotes_[0].current().textHeight(), widest, pagesRules.mouseNote);
}

// ---- System -------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14030ce70, CARTAGRA.exe 0x140370260, LUNARiA.exe 0x14030bc30, AIR.exe 0x14030c5d0. (CARTAGRA.exe makes a second
// note, about the quality of movies, for a row that it doesn't make.)
void OptionsMenu::makeSystemPage() {
    OptionsPage& page = makePage(OptionsTab::System);
    setUpNote(systemNote_, 5);
    for (int l = 0; l < languageCount(engine_.game); ++l) {
        const int lines = 5;
        systemNote_[l].create(noteWidth_ - pagesRules.systemNoteNarrower, lines, engine_.style->keptLines * lines, lines);
    }
    LanguageStrings texts;
    const auto& at = pagesRules.windowSizeNote.at;
    for (size_t l = 0; l < at.size(); ++l)
        if (at[l] != 0) texts[l] = utf8ToUtf16(withNumbers(exeString(*engine_.exe, at[l]), engine_.width, engine_.height));
    systemNote_.setTexts(texts);
    page.onDraw = [this](OptionsPage& p) { drawSystemNotes(p); };
}

// Kanon.exe 0x14030d9e0, CARTAGRA.exe 0x140370e10, LUNARiA.exe 0x14030c7d0, AIR.exe 0x14030d170
void OptionsMenu::drawSystemNotes(OptionsPage& page) {
    const int windowSize = rowOf(page, &options().windowSize);
    if (windowSize < static_cast<int>(page.rows().size())) page.row(windowSize).grey = options().fullScreen == 1;
    if (page.selected == windowSize) {
        Text& text = systemNote_.current();
        drawNoteBox(page, text, text.textHeight(), systemNote_[0].widest, pagesRules.systemNote);  // the Japanese one's, too
    }
    // The version of the game: the one of its exe (0x1416401a8).
    const std::string version = engine_.exe->version().fileText();
    if (version.empty() || pagesRules.versionWords == 0) return;
    const std::u16string line = utf8ToUtf16(exeString(*engine_.exe, pagesRules.versionWords) + version);
    const int size = engine_.style->guide.size[0];
    StringLook look = StringLook::plain(static_cast<float>(size), pagesRules.versionColour);
    look.spaceWidth = 12;
    drawTexts(*engine_.fonts, static_cast<float>((layout_.viewWidth - noteWidth_) / 2 + page.extraWidth),
              static_cast<float>(layout_.viewHeight - size + layout_.viewTop), look, {line, line, line, line, line});
}

// ---- the input ----------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14030e140, CARTAGRA.exe 0x1403717f0, LUNARiA.exe 0x14030cf70, AIR.exe 0x14030d8d0: which key does what
// (Keys::applyOptions(), where the four differ). The rest of the function follows the window's size, which a player changes by
// pulling at its frame: nothing of that is there on our side.
// The function also reads five settings that no page changes and no file holds: the exes' constructors (Kanon.exe 0x14008fb90,
// 0x140060a10; CARTAGRA.exe 0x1400e8260, 0x1400b31c0; LUNARiA.exe 0x14008fc90, 0x14005eaf0; AIR.exe 0x140090370, 0x140061210) give
// them their only values. +0x54 and +0x58 are 0 = nothing for the controller's two triggers (Kanon.exe's table entries
// 0x1405216f0 and 0x1405216ec, Key::None in the port's list); InputOptions::down is 0, select 1 and stick 0, as they begin there.
void OptionsMenu::frameStartSecond() {
    // planetarian_SnowGlobe.exe 0x14031c9ca: the rows for the volumes have settings of their own, and the ones that count follow. Nothing
    // reads the one of the system sounds (0x140532554), so its row changes nothing there.
    if (engine_.game == LucaGame::SnowGlobe && options().own.size() > 3) {
        Options& all = options();
        all.musicVolume = all.own[1] * 6 / 8;
        all.effectVolume = all.own[0] * 7 / 5;
        engine_.sound->hearSecondMusic(all.own[3] != 0);
    }
    const Options& o = options();
    InputOptions input;
    input.r1 = o.skipKeyToggles;
    input.l1 = o.rewindKeyToggles;
    input.right = o.rightKey;
    input.left = o.leftKey;
    input.up = o.upKey;
    input.pageUp = o.pageUpKey;
    input.start = o.saveKey;
    input.l = o.loadKey;
    input.wheelUp = o.wheelUp;
    input.wheelDown = o.wheelDown;
    input.skipSpeed = o.skipSpeed;
    // Not in the function: the input's own code reads these from the settings.
    input.mouseGestures = o.gestures != 0;
    input.swipeSkips = o.skipAll;
    input.swipeDirection = o.dragReversed;
    // LITBUS_WIN32.exe 0x4feeb0 and the like: a setting of its own, which is off.
    input.wheelTurnsPages = o.wheelTurnsPages != 0;
    engine_.input->setOptions(input);
}

}  // namespace nyan::luca
