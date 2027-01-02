#include "nyan/luca/game_files.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

// Each kind's ids and whether its files are found by name (Kanon.exe 0x140085a50, CARTAGRA.exe 0x1400dd350).
struct KindInfo {
    int first, count;
    bool byName;
};
constexpr KindInfo kKinds[kFileKinds] = {
    {0, 1000, true},         // scripts
    {0, 0x10000, true},      // images
    {0, 0x10000, false},     // voices
    {100000, 1000, true},    // music
    {200000, 10000, false},  // effects
    {0, 100, true},          // system sounds
    {0, 0x1000, true},       // fonts
};

constexpr std::string_view kPartsStem = "parts";
constexpr std::string_view kPartsInExe = "#135";

bool startsWithNoCase(std::string_view text, std::string_view lowerPrefix) {
    return toLowerAscii(std::string(text.substr(0, lowerPrefix.size()))) == lowerPrefix;
}

// The pieces of a path: Kanon.exe 0x1400e2bf0 (the name with its ending), 0x1400e3390 and 0x1400ac200
// (without), 0x1400e3030 (the ending).
std::string_view fileName(std::string_view path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string_view stemOf(std::string_view name) {
    return name.substr(0, name.find_last_of('.'));
}

// A decimal number with an optional sign at the start of the text; 0 if there is none (Kanon.exe 0x1400c2610).
int leadingNumber(std::string_view text) {
    size_t at = 0;
    int sign = 1;
    if (!text.empty() && (text[0] == '-' || text[0] == '+')) {
        if (text[0] == '-') sign = -1;
        at = 1;
    }
    uint32_t n = 0;
    for (; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at)
        n = n * 10 + static_cast<uint32_t>(text[at] - '0');
    return static_cast<int>(n) * sign;
}

// Folders are listed in the order Windows gives, which counts for the ids of archives and the numbers of movies: by
// name in capitals, so "_" comes after the letters and "." before the digits.
void sortAsWindowsLists(std::vector<std::string>& names) {
    auto key = [](const std::string& name) {
        std::string out = name;
        for (char& c : out)
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        return out;
    };
    std::sort(names.begin(), names.end(), [&](const std::string& a, const std::string& b) { return key(a) < key(b); });
    // The exe's listing leaves these out (Kanon.exe 0x14024aaf0, its comparison 0x14024b460).
    std::erase_if(names, [](const std::string& n) { return n.starts_with('.') || toLowerAscii(n) == "thumbs.db"; });
}

// The engine's patterns for the archives of one kind of font: "FONT_.*" and "FONT[0-9]_.*".
bool isFontArchive(std::string_view file, std::string_view lowerGroup) {
    if (!startsWithNoCase(file, lowerGroup)) return false;
    size_t at = lowerGroup.size();
    if (at < file.size() && file[at] >= '0' && file[at] <= '9') ++at;
    return at < file.size() && file[at] == '_';
}

// LITBUS_WIN32.exe 0x506de0, 0x444da0 and 0x50f2d0. The fonts are opened between SCRIPT.PAK and the pictures.
constexpr FixedArchive kLittleBustersArchives[] = {
    {FileKind::Images, "PARTS.PAK", true, true, -1, "PARTS/", "PARTS.PAK not found"},  // the names' prefix: 0x444570
    {FileKind::SystemSounds, "SYSSE.PAK", true, true, -1, "", ""},
    {FileKind::Scripts, "SCRIPT.PAK", true, true, 1, "", "SCRIPT.PAK not found"},
    {FileKind::Fonts, "FONT.PAK", false, false, 0, "", "FONT.PAK not found."},
    {FileKind::Images, "BGCG.PAK", false, false, -1, "", ""},
    {FileKind::Images, "EVENTCG.PAK", false, false, -1, "", ""},
    {FileKind::Images, "CHARCG.PAK", false, false, -1, "", ""},
    {FileKind::Images, "FACECG.PAK", false, false, -1, "", ""},
    {FileKind::Images, "GENCG.PAK", false, false, -1, "", ""},
    {FileKind::Images, "OTHCG.PAK", false, false, -1, "", ""},
    {FileKind::Images, "SYSCG.PAK", false, false, -1, "", ""},
    {FileKind::Images, "SYSCG2.PAK", false, false, -1, "", ""},
    {FileKind::Images, "PT.PAK", false, false, -1, "", ""},
    {FileKind::Images, "GM.PAK", false, false, -1, "", ""},
    {FileKind::Effects, "SE.PAK", false, false, -1, "", ""},
    {FileKind::Music, "MUSIC.PAK", false, false, -1, "", ""},
    {FileKind::Voices, "VOICE0.PAK", false, false, -1, "", ""},
    {FileKind::Voices, "VOICE2.PAK", false, false, -1, "", ""},
    {FileKind::Images, "BATTLE.PAK", false, false, -1, "", ""},
};

uint64_t loadLE(const uint8_t* p, size_t bytes) {
    uint64_t v = 0;
    for (size_t i = std::min<size_t>(bytes, 8); i-- > 0;) v = v << 8 | p[i];
    return v;
}

}  // namespace

bool isGameFolder(const GameFolder& folder) {
    bool script = false, param = false, parts = false;
    for (const std::string& name : folder.listDir("files")) {
        const std::string lower = toLowerAscii(name);
        if (lower == "script.pak") script = true;
        if (lower == "param.pak") param = true;
        if (lower == "parts.pak") parts = true;
    }
    if (!script) return false;
    if (!param) {
        const std::vector<std::string> names = folder.list();
        const auto settings = [](const std::string& name) { return toLowerAscii(name) == "system.cnf"; };
        if (!parts || std::none_of(names.begin(), names.end(), settings)) return false;
    }
    try {
        std::shared_ptr<RandomAccessFile> file = folder.open("files/SCRIPT.PAK");
        return file && PakArchive(file, "SCRIPT.PAK").count() > 0;
    } catch (const Error&) {
        return false;
    }
}

// Summer Pockets REFLECTION BLUE 1.4.2.1, 1.4.2.2 and 2.4.2.3. Data: the archives of the menus' pictures got new ones in between, and
// these are where the first release's pictures stand now, by their names.
constexpr int kLastPartsNumber = 64499;  // the manual's pictures begin behind it
constexpr PictureMove kSummerPocketsMoves[] = {
    {60067, 60097, 4}, {63105, 63117, 1}, {64000, 64051, 4}, {64051, 64094, 5},
    {64094, 64103, 8}, {64103, 64247, 9}, {64247, 64426, 10},
};

FileRules fileRulesFor(LucaGame game) {
    FileRules rules;
    switch (game) {
        case LucaGame::Cartagra:
            rules.baseWidth = 1920;
            rules.residentImages = true;
            rules.signedLanguages = true;
            rules.pictureStartY = false;
            rules.verticalFonts = true;
            rules.systemFonts = true;
            rules.englishMovieFallback = true;
            rules.movieAliases = true;
            rules.savePictures = 203;
            rules.systemSoundLevels = {{3, 16383}, {6, 16383}, {12, 36043}};
            rules.systemSoundChannels = true;
            break;
        case LucaGame::Harmonia:
            // HarmoniaFHD.exe 0x140085460, 0x1400e8940; the levels 0x1402b6b00; the films 0x140297350, as LUNARiA.exe's.
            rules.baseWidth = 1920;
            rules.chineseMovies = false;
            rules.systemSoundLevels = {{5, 11199}, {6, 11199}, {7, 11199}};
            // 0x1402d6230, 0x1402d60d0
            rules.pictureRows = {{25007, {2, 4.0f, true}},   {25142, {30, 2.0f, true}},  {25172, {30, 2.0f, true}},
                                 {25203, {15, 2.0f, false}}, {25218, {15, 2.0f, false}}, {25233, {15, 2.0f, false}}};
            break;
        case LucaGame::SnowGlobe:
            // planetarian_SnowGlobe.exe 0x14008b590, 0x1400efd10; the levels 0x1402dcc20, as Kanon.exe's; the films 0x1402b1670.
            rules.pictureStartY = false;
            rules.chineseMovies = false;
            rules.musicIds = 2000;
            rules.traditionalFonts = true;
            rules.englishMovieForOthers = true;
            rules.secondFilms = true;
            break;
        case LucaGame::KousaiToshi:
            // KOUSAI_TOSHI.exe 0x1400bbcb0, 0x14011cbf0 (no folder for vertical text and no SYSFONT.PAK); the levels 0x140310190.
            rules.baseWidth = 1920;
            rules.residentImages = true;
            rules.signedLanguages = true;
            rules.pictureStartY = false;
            rules.englishMovieFallback = true;  // 0x1402e4e60
            rules.chineseMovieIsEnglish = true;
            rules.savePictures = 203;     // 0x14011a900
            rules.scriptIds = 2000;
            rules.systemSoundLevels = {{14, 45873}, {4, 20979}, {2, 28839}, {5, 28839}, {1, 27526}};
            rules.systemSoundChannels = true;
            rules.systemSoundOnChannel = {{2, 1}};
            // 0x1403332f0, 0x1403331f0
            rules.pictureRows = {{60008, {5, 1.0f, true}},  {60013, {5, 1.0f, true}},  {60018, {30, 2.0f, true}},
                                 {60048, {30, 2.0f, true}}, {60078, {5, 2.0f, true}},  {60083, {5, 2.0f, true}},
                                 {60088, {5, 2.0f, true}},  {60093, {60, 2.0f, true}}, {60152, {60, 2.0f, true}}};
            break;
        case LucaGame::SummerPocketsRB:
            rules.baseWidth = 1920;
            rules.residentImages = true;
            // guess: Kanon.exe's levels, one month older, for the cursor, the toggle and the page. Data: the three are Kanon.exe's
            // recordings, made as loud as they go; with these levels the cursor is as loud as the title's own one.
            rules.systemSoundLevels = {{26, 13106}, {41, 18021}, {32, 18021}};
            break;
        case LucaGame::Lunaria:
            // LUNARiA.exe 0x140085bf0, 0x1402b6d50, 0x140297670
            rules.baseWidth = 1920;
            rules.pictureStartY = false;
            rules.chineseMovies = false;
            rules.systemSoundLevels.clear();
            rules.systemSoundQuarterDb = {{3, 60}, {4, 40}, {2, 40}};
            // 0x1402e0be0, 0x1402e0ad0
            rules.pictureRows = {
                {12000, {9, 2.0f, false}}, {12009, {5, 1.0f, true}},  {12014, {5, 1.0f, true}},  {12019, {30, 2.0f, true}},
                {12049, {30, 2.0f, true}}, {12079, {5, 2.0f, true}},  {12084, {5, 2.0f, true}},  {12089, {5, 2.0f, true}},
                {12094, {60, 2.0f, true}}, {12154, {60, 2.0f, true}},
            };
            break;
        case LucaGame::Loopers:
            // From its files; where they don't tell, as LUNARiA.exe, the nearest in age (guess: not checked in
            // LOOPERS.exe, whose code is encrypted). The constants for its system sounds are not in its data, so none
            // has a level here. Its texts have "files/movie/%s_en.webm" but no such name for Chinese.
            rules.baseWidth = 1920;
            rules.pictureStartY = false;
            rules.chineseMovies = false;
            rules.galleryTable = "_cgmode";
            rules.voiceLanguageCount = false;
            rules.systemSoundLevels.clear();
            rules.fontsInOneArchive = true;
            break;
        case LucaGame::Air:  // AIR.exe 0x140086280, 0x1402d4830, 0x1402a86a0: as Kanon.exe
        case LucaGame::Kanon:
        case LucaGame::Unknown:
            break;
        case LucaGame::LittleBusters:
            rules.fixedArchives = kLittleBustersArchives;
            rules.effectIds = 20000;
            rules.systemSoundIds = 16;
            rules.fontIds = 100;
            rules.pictureInfoValues = false;
            rules.voiceLengths = false;
            rules.quarterDbForVoicesOnly = true;
            rules.narrowTables = true;
            rules.voiceCharacters = 15;  // 0xf5e8f8, set by 0x513c40
            rules.pictureBases = 1;
            rules.mostLanguages = 4;
            rules.languagesTimesRow = false;
            rules.earlyPictures = true;
            rules.earlySounds = true;
            rules.systemCnf = true;
            rules.chineseMovies = false;  // 0x503270
            rules.galleryTable = "_cgmode";
            rules.plainGalleryTable = true;
            rules.fontsInOneArchive = true;
            rules.fontsInOrder = true;
            rules.systemSoundLevels = {{3, 17038}, {6, 18021}, {4, 29490}};  // 0x50f2d0
            rules.pictureRows = {{25915, {30, 2.5f, true}}};                 // 0x513b20, 0x513b90
            break;
    }
    return rules;
}

// ---- Opening ----

GameFiles::GameFiles(std::shared_ptr<const GameFolder> folder, std::shared_ptr<const ExeImage> exe, FileRules rules)
    : folder_(std::move(folder)), rules_(std::move(rules)) {
    if (exe) {
        const LucaExe build = identifyExe(*exe);
        if (build.secondEdition) rules_.secondEdition = true;
        if (build.newerPictures) rules_.pictureMoves = kSummerPocketsMoves;
    }
    savePictures_.resize(static_cast<size_t>(rules_.savePictures));
    for (int k = 0; k < kFileKinds; ++k) {
        Manager& m = managers_[static_cast<size_t>(k)];
        m.first = kKinds[k].first;
        m.byName = kKinds[k].byName;
        int count = kKinds[k].count;
        if (k == static_cast<int>(FileKind::Scripts)) count = rules_.scriptIds;
        if (k == static_cast<int>(FileKind::Music)) count = rules_.musicIds;
        if (k == static_cast<int>(FileKind::Effects)) count = rules_.effectIds;
        if (k == static_cast<int>(FileKind::SystemSounds)) count = rules_.systemSoundIds;
        if (k == static_cast<int>(FileKind::Fonts)) count = rules_.fontIds;
        m.records.resize(static_cast<size_t>(count));
        m.names.resize(static_cast<size_t>(count));
    }
    // An archive's table counts only if its number is defined here, and then with the width it is given here.
    defineValues(FileKind::Images, image_value::kSeenAs, 16);
    defineValues(FileKind::Images, image_value::kBase, 16);
    defineValues(FileKind::Images, image_value::kCgNumber, 16);
    defineValues(FileKind::Images, image_value::kLanguages, rules_.signedLanguages ? -8 : 8);
    if (rules_.pictureStartY) defineValues(FileKind::Images, image_value::kStartY, 16);
    if (rules_.pictureInfoValues)
        for (int n : {image_value::kExtraX, image_value::kExtraY, image_value::kWidth, image_value::kHeight})
            defineValues(FileKind::Images, n, 16);
    for (FileKind kind : {FileKind::Voices, FileKind::Music, FileKind::Effects, FileKind::SystemSounds}) {
        defineValues(kind, sound_value::kLevel, 16);
        if (!rules_.quarterDbForVoicesOnly) defineValues(kind, sound_value::kQuarterDb, -8);
    }
    if (rules_.quarterDbForVoicesOnly) defineValues(FileKind::Voices, sound_value::kQuarterDb, 8);
    if (rules_.voiceCharacters > 0)
        for (FileKind kind : {FileKind::Voices, FileKind::Effects})
            defineValues(kind, sound_value::kCharacters, rules_.voiceCharacters);
    if (rules_.systemSoundChannels) defineValues(FileKind::SystemSounds, sound_value::kChannel, 8);
    defineValues(FileKind::Voices, sound_value::kFadeTail, 1, 0xFF);
    if (rules_.voiceLengths) defineValues(FileKind::Voices, sound_value::kLengthMs, 16);

    if (!rules_.fixedArchives.empty()) {
        openFixedArchives();
        listMovies();
        return;
    }
    // The exe opens SCRIPT.PAK twice, which changes nothing, and doesn't check that PARAM.PAK is there.
    const std::string edition = rules_.secondEdition ? "2" : "";
    if (!openArchive(FileKind::Scripts, "files/SCRIPT" + edition + ".PAK", true, 1)) fail("SCRIPT" + edition + ".PAK not found");
    openArchive(FileKind::Scripts, "files/PARAM" + edition + ".PAK", true, -1);
    openFolder(FileKind::Images, "files/image", false);
    if (rules_.residentImages) openFolder(FileKind::Images, "files/image/resident", true);
    openFolder(FileKind::Music, "files/music", false);
    openFolder(FileKind::Effects, "files/se", false);
    openFolder(FileKind::Voices, "files/voice", false);

    // Kanon.exe 0x1402b6a40: without a PARTS.PAK the one inside the exe is used.
    const bool parts = std::any_of(archives_.begin(), archives_.end(), [](const Archive& a) {
        return toLowerAscii(std::string(fileName(a.path))) == "parts.pak";
    });
    if (!parts) {
        const ExeResource* inExe = exe ? exe->resource("PAK", kPartsInExe) : nullptr;
        if (!inExe) fail("PARTS.PAK not found");
        addArchive(FileKind::Images, std::string(kPartsInExe), exe->open(*inExe), true, -1);
    }
    renumberPictures();
    listMovies();
    // Its absence is only a line in the exe's log.
    openArchive(FileKind::SystemSounds, "files/SYSSE.PAK", true, -1);
    for (const auto& [id, quarters] : rules_.systemSoundQuarterDb)
        setValue(FileKind::SystemSounds, sound_value::kQuarterDb, id, quarters);
    for (const auto& [id, level] : rules_.systemSoundLevels)
        setValue(FileKind::SystemSounds, sound_value::kLevel, id, level);
    for (const auto& [id, channel] : rules_.systemSoundOnChannel)
        setValue(FileKind::SystemSounds, sound_value::kChannel, id, channel);
    openFonts();
}

void GameFiles::renumberPictures() {
    if (rules_.pictureMoves.empty()) return;
    Manager& m = manager(FileKind::Images);
    const Manager from = m;
    const auto take = [&](int id, int other) {
        const auto to = static_cast<size_t>(id - m.first), at = static_cast<size_t>(other - m.first);
        m.records[to] = from.records[at];
        m.names[to] = from.names[at];
        for (size_t v = 0; v < m.values.size(); ++v) {
            const size_t bytes = static_cast<size_t>(std::abs(m.values[v].bits)) / 8;
            if (bytes != 0) std::memcpy(&m.values[v].data[to * bytes], &from.values[v].data[at * bytes], bytes);
        }
    };
    std::unordered_map<int, int> known;  // the number in the archive -> the port's
    for (const PictureMove& move : rules_.pictureMoves) {
        for (int id = move.first; id < move.last; ++id) {
            known[id + move.shift] = id;
            take(id, id + move.shift);
        }
    }
    // What is new there has no number here, but it is found by its name: it gets one that nothing uses.
    int unused = kLastPartsNumber;
    for (auto& [name, id] : m.ids) {
        if (const auto moved = known.find(id); moved != known.end()) {
            id = moved->second;
            continue;
        }
        const bool taken = std::any_of(rules_.pictureMoves.begin(), rules_.pictureMoves.end(),
                                       [&](const PictureMove& move) { return id >= move.first && id < move.last; });
        if (!taken) continue;
        while (from.records[static_cast<size_t>(unused - m.first)].archive >= 0) --unused;
        take(unused, id);
        id = unused--;
    }
}

void GameFiles::openFixedArchives() {
    for (const FixedArchive& fixed : rules_.fixedArchives) {
        const size_t number = archives_.size();
        if (!openArchive(fixed.kind, "files/" + std::string(fixed.name), fixed.whole, fixed.firstId)) {
            if (!fixed.missing.empty()) fail(std::string(fixed.missing));
            continue;
        }
        if (fixed.findable) addNames(number, fixed.prefix);
        if (fixed.kind == FileKind::Fonts) {
            for (int id = static_cast<int>(archives_[number].firstId); id < rules_.fontIds; ++id) {
                const std::string file = name(FileKind::Fonts, id);
                if (!file.starts_with("info")) break;
                fonts_.japanese.push_back({id, leadingNumber(std::string_view(file).substr(4))});
            }
        }
    }
    for (const auto& [id, level] : rules_.systemSoundLevels) setValue(FileKind::SystemSounds, sound_value::kLevel, id, level);
}

bool GameFiles::openArchive(FileKind kind, const std::string& path, bool whole, int firstId) {
    std::shared_ptr<RandomAccessFile> file = folder_->open(path);
    if (!file) return false;
    addArchive(kind, path, std::move(file), whole, firstId);
    return true;
}

void GameFiles::addArchive(FileKind kind, std::string path, std::shared_ptr<RandomAccessFile> file, bool whole,
                           int firstId) {
    // Kanon.exe 0x1400e92e0 and 0x1400e9d40 with 0x1400ea2f0, then the openers 0x1400cbbb0 and 0x1400cc3a0.
    const size_t number = archives_.size();
    Archive a;
    a.kind = kind;
    a.pak = std::make_shared<PakArchive>(std::move(file), std::string(fileName(path)));
    a.path = std::move(path);
    a.firstId = firstId >= 0 ? static_cast<uint32_t>(firstId) : a.pak->firstId();
    a.whole = whole;
    archives_.push_back(a);

    Manager& m = manager(kind);
    const PakArchive& pak = *a.pak;
    // The exe doesn't check that an archive's ids fit in its kind's range; every archive so far does.
    const int64_t first = static_cast<int64_t>(a.firstId) - m.first;
    if (first < 0 || first + static_cast<int64_t>(pak.count()) > static_cast<int64_t>(m.records.size()))
        fail(pak.name() + ": its ids are outside the range for its folder");
    const size_t base = static_cast<size_t>(first);

    const std::vector<PakEntry>& entries = pak.entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        const Record r{static_cast<int32_t>(number), static_cast<uint32_t>(i)};
        // Names are taken over for empty slots too, files are not.
        if (pak.hasNames()) m.names[base + i] = r;
        if (entries[i].length) m.records[base + i] = r;
    }
    if (rules_.narrowTables) {
        for (size_t t = 0; t < std::min<size_t>(pak.extensions().size(), 4); ++t) copyNarrowTable(m, pak.extensions()[t], base);
        return;
    }
    // Kanon.exe 0x1400d06a0: the archive's table is read as a list of values as wide as the kind's own.
    for (const PakExtension& e : pak.extensions()) {
        if (e.id < 0 || e.id >= static_cast<int>(m.values.size())) continue;
        Values& v = m.values[static_cast<size_t>(e.id)];
        const size_t bytes = static_cast<size_t>(std::abs(v.bits)) / 8;
        // Not defined, or single bits, which no archive has (and where the exe looks at the wrong files' lengths).
        if (bytes == 0) continue;
        const size_t n = std::min({e.data.size() / bytes, m.records.size() - base, entries.size()});
        for (size_t i = 0; i < n; ++i)
            if (entries[i].length) std::memcpy(&v.data[(base + i) * bytes], &e.data[i * bytes], bytes);
    }
    // The size and its neighbours are set for empty slots too.
    const int id = static_cast<int>(a.firstId);
    for (size_t i = 0; i < pak.pictureInfo().size(); ++i) {
        const PakPictureInfo& info = pak.pictureInfo()[i];
        setValue(kind, image_value::kExtraX, id + static_cast<int>(i), info[4]);
        setValue(kind, image_value::kExtraY, id + static_cast<int>(i), info[5]);
        setValue(kind, image_value::kWidth, id + static_cast<int>(i), info[0]);
        setValue(kind, image_value::kHeight, id + static_cast<int>(i), info[1]);
    }

    // The patch comes with the same first id, if one was given. Its names go into the list before this archive's, but
    // this archive's take the patch's place where both have the id, because names are kept per id.
    if (a.path.find_last_of('.') != std::string::npos) {
        const size_t dot = a.path.find_last_of('.');
        openArchive(kind, a.path.substr(0, dot) + "_patch" + a.path.substr(dot), whole, firstId);
    }
    addNames(number, {});
}

void GameFiles::copyNarrowTable(Manager& m, const PakExtension& table, size_t base) {
    // LITBUS_WIN32.exe 0x4441a0, 0x43e250 (one byte per file) and 0x43e430 (two).
    if (table.id < 0 || table.id >= 8 || (table.bytes != 1 && table.bytes != 2)) return;
    Values& v = m.values[static_cast<size_t>(table.id)];
    const bool wide = table.bytes == 2;
    const Bytes& from = table.data;
    const size_t room = m.records.size() - base;
    // The first counts bytes and the second twice the files, which each kind of value then divides by its own width.
    const size_t length = from.size();
    if (v.bits == 1) {
        for (size_t i = 0; i < std::min({length, room, length * 8}); ++i) {
            const uint8_t mask = static_cast<uint8_t>(1 << ((base + i) & 7));
            uint8_t& byte = v.data[(base + i) / 8];
            byte = static_cast<uint8_t>(from[i / 8] >> (i & 7) & 1 ? byte | mask : byte & ~mask);
        }
    } else if (v.bits == -8 || (v.bits == 8 && !wide)) {
        // Of two bytes the lower one; past the table's end the exe takes what follows it, which counts for no file.
        const size_t each = wide ? 2 : 1;
        for (size_t i = 0; i < std::min(length / each, room); ++i) v.data[base + i] = from[i * each];
    } else if (std::abs(v.bits) == 16) {
        std::memcpy(v.data.data() + base * 2, from.data(), std::min(length / 2, room) * 2);
    } else if (std::abs(v.bits) == 32) {
        for (size_t i = 0; i < std::min(length / 4, room); ++i) {
            uint8_t* to = &v.data[(base + i) * 4];
            if (wide) {
                to[0] = from[i * 2], to[1] = from[i * 2 + 1], to[2] = to[3] = 0;
            } else {
                std::memcpy(to, &from[i * 4], 4);
            }
        }
    }
}

void GameFiles::addNames(size_t archive, std::string_view prefix) {
    // Kanon.exe 0x1400ea710, 0x1400ea840: a name that is there already gets the new id.
    const Archive a = archives_[archive];
    Manager& m = manager(a.kind);
    if (!m.byName) return;
    for (size_t i = 0; i < a.pak->count(); ++i) {
        const int id = static_cast<int>(a.firstId + i);
        const Record& r = m.names[static_cast<size_t>(id - m.first)];
        if (r.archive < 0) continue;
        const std::string& name = archives_[static_cast<size_t>(r.archive)].pak->entries()[r.index].name;
        const std::string key = toLowerAscii(std::string(prefix) + (a.whole ? a.pak->namePrefix() + name : name));
        if (!key.empty()) m.ids[key] = id;  // the exe never finds an empty name
    }
}

std::vector<std::string> GameFiles::listArchives(const std::string& folder) const {
    std::vector<std::string> names = folder_->listDir(folder);
    std::erase_if(names, [](const std::string& n) { return !toLowerAscii(n).ends_with(".pak"); });
    sortAsWindowsLists(names);
    return names;
}

void GameFiles::openFolder(FileKind kind, const std::string& folder, bool resident) {
    for (const std::string& name : listArchives(folder)) {
        const std::string stem = toLowerAscii(std::string(stemOf(name)));
        const std::string path = folder + "/" + name;
        if (resident || stem.starts_with(kPartsStem)) {
            openArchive(kind, path, true, -1);
            continue;
        }
        if (stem == (rules_.steamDeck ? "manual" : "manual_deck")) continue;
        // "NAME#123.PAK" says which id its first file gets.
        const size_t hash = stem.find('#');
        openArchive(kind, path, false,
                    hash == std::string::npos ? -1 : leadingNumber(std::string_view(stem).substr(hash + 1)));
    }
}

void GameFiles::listMovies() {
    // Kanon.exe 0x14008cf40, CARTAGRA.exe 0x1400e3d40.
    std::vector<std::string> names = folder_->listDir("files/movie");
    sortAsWindowsLists(names);
    for (const std::string& n : names) movieFiles_.insert(toLowerAscii(n));
    for (const std::string& n : folder_->listDir("files/movie/low")) smallMovieFiles_.insert(toLowerAscii(n));
    for (const std::string& n : names) {
        const std::string stem(stemOf(n));
        const std::string lower = toLowerAscii(stem);
        if (lower.ends_with("_zc")) continue;
        if (!lower.ends_with("_en")) {
            movieNumber(stem);
        } else if (rules_.englishMovieFallback) {
            // A movie that is only there in English is numbered under its plain name. (One that is there both ways gets
            // a second number under the whole name.)
            const std::string plain = stem.substr(0, stem.size() - 3);
            movieNumber(movieFiles_.contains(toLowerAscii(plain) + ".webm") ? stem : plain);
        }
    }
}

void GameFiles::openFonts() {
    // Kanon.exe 0x1400ec570, CARTAGRA.exe 0x140143900.
    if (rules_.fontsInOneArchive) {
        if (!openArchive(FileKind::Fonts, "files/FONT.PAK", false, -1)) fail("FONT.PAK not found.");
        if (!openArchive(FileKind::Fonts, "files/FONT_ZC.PAK", false, -1)) fail("FONT_ZC.PAK not found.");
        fonts_.japanese = fontTables("font", "info");
        fonts_.chinese = fontTables("font_zc", "zc_info");
        return;
    }
    const std::string width = std::to_string(rules_.baseWidth);
    auto openFontFolder = [&](const std::string& folder) {
        bool tables = false;
        for (const std::string& name : listArchives(folder)) {
            openArchive(FileKind::Fonts, folder + "/" + name, false, -1);
            tables = tables || toLowerAscii(name).find("info") != std::string::npos;
        }
        return tables;
    };
    if (!openFontFolder("files/font_win32_" + width)) fail("FONT__INFO.PAK not found.");
    fonts_.japanese = fontTables("font", "info");
    fonts_.japanesePatch = fontTables("font", "patch_info");
    if (rules_.verticalFonts) {
        openFontFolder("files/font_win32_" + width + "_v");
        fonts_.vertical = fontTables("fontv", "info");
        fonts_.verticalPatch = fontTables("fontv", "patch_info");
    }
    if (!openFontFolder("files/fontzc_win32_" + width)) fail("FONTZC__INFO.PAK not found.");
    fonts_.chinese = fontTables("fontzc", "zc_info");
    fonts_.chinesePatch = fontTables("fontzc", "zcpatch_info");
    if (rules_.traditionalFonts) {
        if (!openFontFolder("files/fontzt_win32_" + width)) fail("FONTZT__INFO.PAK not found.");
        fonts_.traditional = fontTables("fontzt", "zt_info");
        fonts_.traditionalPatch = fontTables("fontzt", "ztpatch_info");
    }
    if (rules_.systemFonts) {
        // CARTAGRA.exe 0x1403388b0 opens them once the other fonts are ready.
        openArchive(FileKind::Fonts, "files/SYSFONT.PAK", false, -1);
        openArchive(FileKind::Fonts, "files/SYSFONT_ZC.PAK", false, -1);
    }
}

std::vector<GameFiles::FontFile> GameFiles::fontTables(std::string_view group, std::string_view prefix) const {
    std::vector<FontFile> list;
    const Manager& m = manager(FileKind::Fonts);
    for (size_t i = 0; i < m.records.size(); ++i) {
        const Record& r = m.records[i];
        if (r.archive < 0) continue;
        const std::string_view file = fileName(archives_[static_cast<size_t>(r.archive)].path);
        const bool belongs = rules_.fontsInOneArchive ? toLowerAscii(std::string(stemOf(file))) == group
                                                      : isFontArchive(file, group);
        if (!belongs) continue;
        const int id = m.first + static_cast<int>(i);
        const std::string name = this->name(FileKind::Fonts, id);
        if (startsWithNoCase(name, prefix))
            list.push_back({id, leadingNumber(std::string_view(name).substr(prefix.size()))});
    }
    // Kanon.exe 0x140103470
    std::stable_sort(list.begin(), list.end(), [](const FontFile& a, const FontFile& b) { return a.size > b.size; });
    return list;
}

int GameFiles::usedFace(int face, size_t sizes) {
    // Kanon.exe 0x1400ec570
    if (face < 0) face = 0;
    return face < static_cast<int>(sizes) ? face : static_cast<int>(sizes) - 1;
}

// ---- Files ----

const GameFiles::Record* GameFiles::record(FileKind kind, int id) const {
    const Manager& m = manager(kind);
    const int64_t i = static_cast<int64_t>(id) - m.first;
    if (i < 0 || i >= static_cast<int64_t>(m.records.size())) return nullptr;
    const Record& r = m.records[static_cast<size_t>(i)];
    return r.archive < 0 ? nullptr : &r;
}

std::shared_ptr<RandomAccessFile> GameFiles::savePicture(int id) const {
    if (id < kFirstSavePicture || id >= kFirstSavePicture + rules_.savePictures) return nullptr;
    std::lock_guard<std::mutex> hold(savePictureLock_);
    return savePictures_[static_cast<size_t>(id - kFirstSavePicture)];
}

void GameFiles::setSavePicture(int slot, std::shared_ptr<RandomAccessFile> file) {
    if (slot < 0 || slot >= rules_.savePictures) fail("There is no save slot " + std::to_string(slot));
    if (file && file->size() == 0) file = nullptr;  // Kanon.exe 0x1400eacd0 leaves empty files out
    std::lock_guard<std::mutex> hold(savePictureLock_);
    savePictures_[static_cast<size_t>(slot)] = std::move(file);
}

// Kanon.exe 0x1400ceac0, 0x140032340, 0x1400cecf0; CARTAGRA.exe 0x140127600, 0x140127830; LUNARiA.exe 0x1400cb070,
// 0x1400cb2a0; AIR.exe 0x1400cd680, 0x1400cd8c0.
std::vector<int> GameFiles::filesOfGroup(FileKind kind, std::string_view prefix) const {
    struct Range {
        int64_t from, to;
    };
    std::vector<Range> group;
    const Manager& m = manager(kind);
    int64_t first = -1, end = -1;
    for (const Archive& archive : archives_) {
        if (archive.kind != kind || !archive.pak || !startsWithNoCase(fileName(archive.path), prefix)) continue;
        const int64_t from = archive.firstId, to = from + static_cast<int64_t>(archive.pak->count());
        group.push_back({from, to});
        if (first == -1 || from < first) first = from;
        end = std::max(end, to);
    }
    if (first == -1) first = m.first;
    if (end == -1) end = m.first + static_cast<int64_t>(m.records.size());

    std::vector<int> ids;
    for (int64_t id = first; id < end; ++id) {
        const int number = static_cast<int>(id);
        if (!record(kind, number)) continue;
        // Only the first one is taken without a look at its archive and its length.
        const bool belongs = std::any_of(group.begin(), group.end(), [&](const Range& r) { return id >= r.from && id < r.to; });
        if (ids.empty() || (belongs && length(kind, number) != 0)) ids.push_back(number);
    }
    return ids;
}

bool GameFiles::has(FileKind kind, int id) const {
    return record(kind, id) || (kind == FileKind::Images && savePicture(id));
}

bool GameFiles::inFirstArchive(std::string_view prefix, int id) const {
    for (const Archive& archive : archives_) {
        if (archive.kind != FileKind::Images) continue;
        const size_t slash = archive.path.find_last_of('/');
        const std::string name = archive.path.substr(slash == std::string::npos ? 0 : slash + 1);
        if (toLowerAscii(name.substr(0, prefix.size())) != toLowerAscii(std::string(prefix))) continue;
        // CARTAGRA.exe 0x1401275a0 (Kanon.exe 0x1400cea60): 0 <= id - first id (pak +8) < count (pak +4), and the archive has
        // such a file (0x140126e80, Kanon.exe 0x1400ce1a0: its length isn't 0).
        const int64_t n = static_cast<int64_t>(id) - static_cast<int64_t>(archive.firstId);
        return n >= 0 && archive.pak && n < static_cast<int64_t>(archive.pak->count()) && length(FileKind::Images, id) != 0;
    }
    return false;
}

std::optional<int> GameFiles::find(FileKind kind, std::string_view name) const {
    const Manager& m = manager(kind);
    auto it = m.ids.find(toLowerAscii(std::string(name)));
    if (it == m.ids.end()) return std::nullopt;
    return it->second;
}

std::string GameFiles::name(FileKind kind, int id) const {
    const Manager& m = manager(kind);
    const int64_t i = static_cast<int64_t>(id) - m.first;
    if (i < 0 || i >= static_cast<int64_t>(m.names.size())) return {};
    const Record& r = m.names[static_cast<size_t>(i)];
    return r.archive < 0 ? std::string() : archives_[static_cast<size_t>(r.archive)].pak->entries()[r.index].name;
}

uint32_t GameFiles::length(FileKind kind, int id) const {
    if (kind == FileKind::Images)
        if (auto file = savePicture(id)) return static_cast<uint32_t>(file->size());
    const Record* r = record(kind, id);
    return r ? archives_[static_cast<size_t>(r->archive)].pak->entries()[r->index].length : 0;
}

bool GameFiles::inMemory(FileKind kind, int id) const {
    const Record* r = record(kind, id);
    return r && archives_[static_cast<size_t>(r->archive)].whole && !(kind == FileKind::Images && savePicture(id));
}

Bytes GameFiles::read(FileKind kind, int id) const {
    return open(kind, id)->readAll();
}

std::shared_ptr<RandomAccessFile> GameFiles::open(FileKind kind, int id) const {
    // The save pictures get their ids last, so they would win over an archive's.
    if (kind == FileKind::Images)
        if (auto file = savePicture(id)) return file;
    if (const Record* r = record(kind, id)) return archives_[static_cast<size_t>(r->archive)].pak->open(r->index);
    fail("The game has no file with the id " + std::to_string(id));
}

std::optional<FileKind> GameFiles::soundKind(int id) const {
    if (id == 0) return std::nullopt;
    for (FileKind kind : {FileKind::Effects, FileKind::Music, FileKind::Voices})
        if (record(kind, id)) return kind;
    return std::nullopt;
}

// ---- Values per file ----

void GameFiles::defineValues(FileKind kind, int number, int bits, uint8_t fill) {
    Manager& m = manager(kind);
    if (number < 0 || number >= static_cast<int>(m.values.size())) fail("No such value: " + std::to_string(number));
    Values& v = m.values[static_cast<size_t>(number)];
    const int wide = std::abs(bits);
    const int width = wide == 1 && bits > 0 ? 1
                      : wide <= 8           ? 8
                      : wide <= 16          ? 16
                      : wide <= 32          ? 32
                      : wide <= 64          ? 64
                      : wide <= 128         ? 128
                                            : 256;
    if (wide == 0 || wide > 256) fail("A value can't be " + std::to_string(bits) + " bits wide");
    v.bits = bits < 0 && width <= 32 ? -width : width;
    // The exe rounds the bytes for single bits down, which cuts off the last ids of a range that is no multiple of 8.
    v.data.assign(m.records.size() * static_cast<size_t>(width) / 8, fill);
}

int64_t GameFiles::value(FileKind kind, int number, int id) const {
    const Manager& m = manager(kind);
    if (number < 0 || number >= static_cast<int>(m.values.size()) || !record(kind, id)) return 0;
    const Values& v = m.values[static_cast<size_t>(number)];
    const size_t i = static_cast<size_t>(id - m.first);
    if (v.bits == 0) return 0;
    if (v.bits == 1) {
        // Kanon.exe 0x1400cfa3b tests bit i & 1 of the byte, not i & 7. The one value of this kind is 1 for every file.
        return i / 8 < v.data.size() ? v.data[i / 8] >> (i & (rules_.narrowTables ? 7 : 1)) & 1 : 0;
    }
    const size_t bytes = static_cast<size_t>(std::abs(v.bits)) / 8;
    const uint64_t raw = loadLE(&v.data[i * bytes], bytes);
    switch (v.bits) {
        case -8: return static_cast<int8_t>(raw);
        case -16: return static_cast<int16_t>(raw);
        case -32: return static_cast<int32_t>(raw);
        default: return static_cast<int64_t>(raw);  // the first 64 bits of the two widest
    }
}

Bytes GameFiles::valueBytes(FileKind kind, int number, int id) const {
    const Manager& m = manager(kind);
    if (number < 0 || number >= static_cast<int>(m.values.size()) || !record(kind, id)) return {};
    const Values& v = m.values[static_cast<size_t>(number)];
    const size_t bytes = static_cast<size_t>(std::abs(v.bits)) / 8;
    const size_t at = static_cast<size_t>(id - m.first) * bytes;
    return Bytes(v.data.begin() + static_cast<ptrdiff_t>(at), v.data.begin() + static_cast<ptrdiff_t>(at + bytes));
}

void GameFiles::setValue(FileKind kind, int number, int id, int64_t value) {
    Manager& m = manager(kind);
    const int64_t i = static_cast<int64_t>(id) - m.first;
    if (number < 0 || number >= static_cast<int>(m.values.size())) return;
    if (i < 0 || i >= static_cast<int64_t>(m.records.size())) return;
    Values& v = m.values[static_cast<size_t>(number)];
    if (v.bits == 0) return;
    if (v.bits == 1) {
        const size_t at = static_cast<size_t>(i) / 8;
        if (at >= v.data.size()) return;
        const uint8_t mask = static_cast<uint8_t>(1 << (i & 7));
        v.data[at] = static_cast<uint8_t>(value ? v.data[at] | mask : v.data[at] & ~mask);
        return;
    }
    const size_t bytes = static_cast<size_t>(std::abs(v.bits)) / 8;
    uint8_t* p = &v.data[static_cast<size_t>(i) * bytes];
    for (size_t b = 0; b < bytes; ++b) p[b] = b < 8 ? static_cast<uint8_t>(static_cast<uint64_t>(value) >> (8 * b)) : 0;
}

void GameFiles::setValues(FileKind kind, int number, int firstId, ByteSpan data) {
    Manager& m = manager(kind);
    const int64_t i = static_cast<int64_t>(firstId) - m.first;
    if (number < 0 || number >= static_cast<int>(m.values.size()) || i < 0) return;
    Values& v = m.values[static_cast<size_t>(number)];
    if (v.bits == 0) return;
    if (v.bits == 1) {
        // A game with one voiced character. The exe takes the number of bytes for the number of values, so only the
        // first eighth of them is set.
        const size_t first = static_cast<size_t>(i);
        for (size_t k = 0; k < data.size() && (first + k) / 8 < v.data.size(); ++k) {
            const uint8_t mask = static_cast<uint8_t>(1 << ((first + k) & 7));
            uint8_t& byte = v.data[(first + k) / 8];
            byte = static_cast<uint8_t>(data[k / 8] >> (k & 7) & 1 ? byte | mask : byte & ~mask);
        }
        return;
    }
    // The exe starts at the beginning if the first id lies past the end, and leaves everything as it is unless the data
    // is shorter than what follows (as long is too long).
    const size_t at = static_cast<size_t>(i) * (static_cast<size_t>(std::abs(v.bits)) / 8);
    const size_t start = at <= v.data.size() ? at : 0;
    if (!data.empty() && data.size() < v.data.size() - start) std::memcpy(&v.data[start], data.data(), data.size());
}

// ---- Pictures ----

int GameFiles::pictureInLanguage(int id, Language language) const {
    const int versions = static_cast<int>(value(FileKind::Images, image_value::kLanguages, id));
    if (versions <= 1 || value(FileKind::Images, image_value::kBase, id) != 0) return id;
    return id + std::min(static_cast<int>(language), std::min(versions, rules_.mostLanguages) - 1);
}

bool GameFiles::pictureShown(int id, Language language) const {
    const int versions = static_cast<int>(value(FileKind::Images, image_value::kLanguages, id));
    return versions >= 0 || static_cast<int>(language) == ~versions;
}

std::vector<int> GameFiles::pictureFiles(int id) const {
    std::vector<int> files;
    if (!has(FileKind::Images, id)) return files;
    files.push_back(id);
    if (const int base = static_cast<int>(value(FileKind::Images, image_value::kBase, id))) {
        files.push_back(base);
        const int second = rules_.pictureBases > 1 ? static_cast<int>(value(FileKind::Images, image_value::kBase, base)) : 0;
        if (second) files.push_back(second);
    }
    // The forms in the other languages, and the others of a row (LUNARiA.exe 0x140107560, 0x1401076e0, 0x1400e3790).
    const int row = std::max(pictureRow(id).count, 1);
    const int versions = std::max(static_cast<int>(value(FileKind::Images, image_value::kLanguages, id)), 1);
    if (rules_.languagesTimesRow) {
        for (int n = 1; n < versions * row; ++n) files.push_back(id + n);
    } else {
        for (int n = 1; n < versions; ++n) files.push_back(id + n);
        for (int n = 1; n < row; ++n) files.push_back(id + n);
    }
    return files;
}

PictureRow GameFiles::pictureRow(int id) const {
    for (const auto& [first, row] : rules_.pictureRows) {
        if (first == id) return row;
    }
    return {};
}

// ---- Movies ----

std::optional<int> GameFiles::findMovie(std::string_view name) const {
    auto it = movieNumbers_.find(toLowerAscii(std::string(name)));
    if (it == movieNumbers_.end()) return std::nullopt;
    return it->second;
}

bool GameFiles::movieFileThere(std::string_view name) const { return movieFiles_.contains(toLowerAscii(std::string(name)) + ".webm"); }

int GameFiles::movieNumber(std::string_view name) {
    // Kanon.exe 0x1400a1820
    const auto [it, added] =
        movieNumbers_.try_emplace(toLowerAscii(std::string(name)), static_cast<int>(movies_.size()));
    if (added) movies_.emplace_back(name);
    return it->second;
}

std::string GameFiles::moviePath(std::string_view given, Language language, bool small, bool second) const {
    std::string name(given);
    if (second && rules_.secondFilms) name += "_bn";  // planetarian_SnowGlobe.exe 0x1402b1670
    const std::string plain = name + ".webm";
    const std::string english = name + "_en.webm";
    const std::string chinese = name + "_zc.webm";
    auto in = [](const std::unordered_set<std::string>& files, const std::string& file) {
        return files.contains(toLowerAscii(file));
    };
    std::string path = "files/movie/" + plain;
    const bool wantEnglish = language == Language::English || (rules_.englishMovieForOthers && language != Language::Japanese) ||
                             (rules_.englishMovieFallback && !in(movieFiles_, plain));
    if (wantEnglish && in(movieFiles_, english)) path = "files/movie/" + english;
    const bool wantChinese = language == Language::Chinese && rules_.chineseMovies;
    const std::string& inChinese = rules_.chineseMovieIsEnglish ? english : chinese;
    if (wantChinese && in(movieFiles_, inChinese)) path = "files/movie/" + inChinese;
    if (small) {
        // A small plain movie comes before the language's normal one.
        if (in(smallMovieFiles_, plain)) path = "files/movie/low/" + plain;
        if (language == Language::English && in(smallMovieFiles_, english)) path = "files/movie/low/" + english;
        if (wantChinese && in(smallMovieFiles_, chinese)) path = "files/movie/low/" + chinese;
    }
    if (rules_.secondEdition && path.find("/low/") == std::string::npos) {
        // Data: the exe has the three names with "movie2", too. guess: a film that is there comes before the same one of the first
        // edition (not checked in SummerPocketsRB.exe).
        const std::string other = "files/movie2/" + path.substr(path.rfind('/') + 1);
        if (folder_->open(other)) path = other;
    }
    return path;
}

}  // namespace nyan::luca
