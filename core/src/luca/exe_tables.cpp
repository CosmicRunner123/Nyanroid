#include "nyan/luca/exe_tables.hpp"

#include <bit>

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

size_t fieldBytes(char field, int pointerSize) {
    switch (field) {
        case 'i': case 'f': return 4;
        case 'h': return 2;
        case 'b': return 1;
        case 's': case 'w': return static_cast<size_t>(pointerSize);
        default: fail("luca: a table of the exe with a field of an unknown kind");
    }
}

std::string wideText(const ExeImage& exe, uint64_t address) {
    std::u16string text;
    for (;; address += 2) {
        const Bytes two = exe.read(address, 2);
        const char16_t c = static_cast<char16_t>(readLE16(two.data()));
        if (c == 0) return utf16ToUtf8(text);
        text += c;
    }
}

}  // namespace

size_t rowBytes(const ExeTable& table, int pointerSize) {
    size_t bytes = 0;
    for (const char* f = table.row; *f; ++f) bytes += fieldBytes(*f, pointerSize);
    return bytes;
}

std::vector<ExeRow> readExeTable(const ExeImage& exe, const ExeTable& table) {
    const int pointers = static_cast<int>(exe.pointerSize());
    const Bytes data = exe.read(table.address, rowBytes(table, pointers) * static_cast<size_t>(table.rows));
    std::vector<ExeRow> out(static_cast<size_t>(table.rows));
    size_t at = 0;
    for (ExeRow& row : out) {
        for (const char* f = table.row; *f; ++f) {
            const uint8_t* p = data.data() + at;
            ExeField field;
            switch (*f) {
                case 'i': field.number = static_cast<int32_t>(readLE32(p)); break;
                case 'h': field.number = static_cast<int16_t>(readLE16(p)); break;
                case 'b': field.number = *p; break;
                case 'f':
                    field.number = static_cast<int32_t>(readLE32(p));
                    field.real = std::bit_cast<float>(field.number);
                    break;
                default: {
                    const uint64_t address = exe.here(pointers == 4 ? readLE32(p) : readLE32(p) | uint64_t{readLE32(p + 4)} << 32);
                    if (address != 0) field.text = *f == 'w' ? wideText(exe, address) : exe.string(address);
                }
            }
            at += fieldBytes(*f, pointers);
            row.push_back(std::move(field));
        }
    }
    return out;
}

std::vector<int32_t> readExeNumbers(const ExeImage& exe, const ExeTable& table) {
    std::vector<int32_t> out;
    for (const ExeRow& row : readExeTable(exe, table))
        for (const ExeField& field : row) out.push_back(field.number);
    return out;
}

namespace little_busters {

const std::vector<NamedExeTable>& allTables() {
    static const std::vector<NamedExeTable> kAll = {
        {"Songs", kSongs},
        {"SongComments", kSongComments},
        {"BootNotice", kBootNotice},
        {"GalleryThumbs", kGalleryThumbs},
        {"Questions", kQuestions},
        {"SystemMenu", kSystemMenu},
        {"TitleButtonsLit", kTitleButtonsLit},
        {"TitleButtonsLit2", kTitleButtonsLit2},
        {"TitleButtonsLit3", kTitleButtonsLit3},
        {"TitleSubButtonsLit", kTitleSubButtonsLit},
        {"TitleButtons", kTitleButtons},
        {"TitleButtons2", kTitleButtons2},
        {"TitleButtons3", kTitleButtons3},
        {"TitleSubButtons", kTitleSubButtons},
        {"PersonNames", kPersonNames},
        {"ItemNames", kItemNames},
        {"PersonIsGirl", kPersonIsGirl},
        {"CatPictures", kCatPictures},
        {"AttackerPictures", kAttackerPictures},
        {"AttackerPictures2", kAttackerPictures2},
        {"Poses", kPoses},
        {"VictimPictures", kVictimPictures},
        {"VictimPictures2", kVictimPictures2},
        {"BattlePortraits", kBattlePortraits},
        {"StatusPortraits", kStatusPortraits},
        {"StatusOrder", kStatusOrder},
        {"StatusBadges", kStatusBadges},
        {"StatusTitles", kStatusTitles},
        {"StatusTabs", kStatusTabs},
        {"ThrownThings", kThrownThings},
        {"ThrownChances", kThrownChances},
        {"ThrownChancesByGirls", kThrownChancesByGirls},
        {"PracticePlates", kPracticePlates},
        {"PracticeOrder", kPracticeOrder},
        {"MatchNames", kMatchNames},
        {"MatchCuts", kMatchCuts},
        {"MatchRunners", kMatchRunners},
        {"MatchCurves", kMatchCurves},
        {"FieldNeighbours", kFieldNeighbours},
        {"LineUpCuts", kLineUpCuts},
        {"FieldPlaces", kFieldPlaces},
        {"FieldPlacesHome", kFieldPlacesHome},
        {"FieldPlacesAway", kFieldPlacesAway},
        {"FieldCells", kFieldCells},
        {"SculptureParts", kSculptureParts},
        {"SculptureRoom", kSculptureRoom},
        {"SculptureCuts", kSculptureCuts},
        {"SculptureChances", kSculptureChances},
        {"ResultHeights", kResultHeights},
        {"MazeGrounds", kMazeGrounds},
        {"MazeOrder", kMazeOrder},
        {"MazeCells", kMazeCells},
        {"MazeWalls", kMazeWalls},
        {"MazeBumpVoices", kMazeBumpVoices},
        {"MazeBumpVoicesDeep", kMazeBumpVoicesDeep},
        {"MazePictures", kMazePictures},
        {"MazeParts", kMazeParts},
        {"CreditWaits", kCreditWaits},
        {"CreditStays", kCreditStays},
        {"ShadowAlphas", kShadowAlphas},
        {"ShadowDelays", kShadowDelays},
        {"ShadowAlphas2", kShadowAlphas2},
        {"ShadowDelays2", kShadowDelays2},
        {"ShadowCells", kShadowCells},
    };
    return kAll;
}

}  // namespace little_busters

}  // namespace nyan::luca
