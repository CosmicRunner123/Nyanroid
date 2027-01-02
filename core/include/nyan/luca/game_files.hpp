#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/pak_archive.hpp"

namespace nyan::luca {

// The exe's file managers. A file is known by its kind and its id; each kind has a fixed range of ids.
enum class FileKind {
    Scripts,       // SCRIPT.PAK and the tables of PARAM.PAK: 0 to 999
    Images,        // files/image: 0 to 65535
    Voices,        // files/voice: 0 to 65535
    Music,         // files/music: 100000 to 100999
    Effects,       // files/se: 200000 to 209999
    SystemSounds,  // SYSSE.PAK: 0 to 99
    Fonts,         // glyph pictures and the tables that go with them: 0 to 4095
};
inline constexpr int kFileKinds = 7;

// Values kept per picture, by the number of the archives' extension.
namespace image_value {
inline constexpr int kSeenAs = 0;    // the picture to mark as seen instead of this one, 0 = itself; nothing sets it
inline constexpr int kBase = 1;      // the picture this one is drawn on top of, 0 = none
inline constexpr int kCgNumber = 2;  // number in the CG gallery + 1, 0 = not in it; from the gallery table
inline constexpr int kLanguages = 3;  // see GameFiles::pictureInLanguage()
inline constexpr int kStartY = 4;     // where a picture taller than the window starts (FileRules::pictureStartY)
inline constexpr int kExtraX = 5;     // words 4 and 5 of PakPictureInfo
inline constexpr int kExtraY = 6;
inline constexpr int kWidth = 7;  // words 0 and 1 of PakPictureInfo; 0 for archives without it
inline constexpr int kHeight = 8;
}  // namespace image_value

// Values kept per sound.
namespace sound_value {
inline constexpr int kCharacters = 0;  // voices: bit n = character n speaks; from the voice table
inline constexpr int kLevel = 1;       // 32767 = as loud as the file is, and so is 0
inline constexpr int kQuarterDb = 2;   // added to the level, in quarters of a decibel
inline constexpr int kFadeTail = 3;    // not 0 for every voice, 0 for everything else
inline constexpr int kLengthMs = 4;    // voices; the exe doesn't use it
inline constexpr int kExtraWait = 6;   // voices: how many ms auto mode waits longer; from the voice table
inline constexpr int kChannel = 7;     // system sounds: 1 = the second channel (CARTAGRA.exe; nothing sets it)
}  // namespace sound_value

// A picture that is a row of files with ids one after another, shown in turns.
struct PictureRow {
    int count = 0;           // 0: an ordinary picture
    float framesEach = 1.0f;
    bool loop = true;        // else it stops at the last one
};

// One archive an exe opens by name instead of listing folders.
struct FixedArchive {
    FileKind kind = FileKind::Scripts;
    std::string_view name;    // in files/
    bool whole = false;       // GameFiles::Archive::whole
    bool findable = false;    // its files are found by name
    int firstId = -1;         // instead of the archive's own
    std::string_view prefix;  // in front of the names its files are found by
    std::string_view missing;  // the error without it; "" = the game starts all the same
};

// A stretch of pictures that has other numbers in a newer release of a game: what the port's tables call `first` is `first + shift` there.
struct PictureMove {
    int first = 0, last = 0;  // last not included
    int shift = 0;
};

// What the exes do differently with their files. The defaults are Kanon.exe's.
struct FileRules {
    int baseWidth = 1280;  // the width the game is made for, which the font folders have in their names
    // The pictures of the menus whose numbers moved (GameFiles::renumberPictures). Only archives that no script takes pictures from.
    std::span<const PictureMove> pictureMoves{};
    bool secondEdition = false;  // LucaExe::secondEdition; set from the exe. Its pictures come later in the folder and take the first ones' place

    // CARTAGRA.exe, SummerPocketsRB.exe: files/image/resident, whose archives stay in memory as the PARTS archive does.
    bool residentImages = false;
    // CARTAGRA.exe: a number of languages below 0 means "only shown in language ~n". Others read it as 128 to 255.
    // How each exe declares the pictures' tables: Kanon.exe 0x140085a50, CARTAGRA.exe 0x1400dd350, LUNARiA.exe 0x140085bf0, AIR.exe
    // 0x140086280.
    bool signedLanguages = false;
    // Kanon.exe, AIR.exe: pictures have kStartY. CARTAGRA.exe and LUNARiA.exe don't declare that table (same functions).
    bool pictureStartY = true;
    // CARTAGRA.exe: a second folder of fonts for vertical text, and the archives SYSFONT.PAK and SYSFONT_ZC.PAK (0x1403388b0).
    bool verticalFonts = false;
    bool systemFonts = false;
    // planetarian_SnowGlobe.exe 0x1400efd10: a folder of fonts for Traditional Chinese.
    bool traditionalFonts = false;
    // CARTAGRA.exe: the English movie also plays where there is no plain one, and the movies are numbered with it
    // (0x14030ce60; Kanon.exe 0x1402a8400).
    bool englishMovieFallback = false;
    // planetarian_SnowGlobe.exe 0x1402b1670: every language but Japanese has the English movie. A movie has a second form,
    // "_bn", for the second form of the music.
    bool englishMovieForOthers = false;
    bool secondFilms = false;
    // KOUSAI_TOSHI.exe 0x1402e4e60: in Chinese, too, the movie is the English one; a small one is still the Chinese one.
    bool chineseMovieIsEnglish = false;
    // Kanon.exe, AIR.exe, CARTAGRA.exe: a movie may have a Chinese version ("_zc"). LUNARiA.exe 0x140297670 never asks
    // for one, and its text and LOOPERS.exe's have no name for it; the list leaves such files out in every exe.
    bool chineseMovies = true;
    // CARTAGRA.exe: the movie volume table has a second name per row (readMovieVolumes() in params.hpp).
    bool movieAliases = false;
    // The levels the exe gives some of its system sounds: id, level. The others have none.
    std::vector<std::pair<int, int>> systemSoundLevels = {{3, 13106}, {6, 18021}, {7, 18021}};
    // LUNARiA.exe gives some of them quarters of a decibel instead: id, number (0x1402b6d50).
    std::vector<std::pair<int, int>> systemSoundQuarterDb;
    // CARTAGRA.exe: the system sounds have the table sound_value::kChannel, a byte each (private notes, files.md 5 and 8;
    // read by 0x1401284f0 with 7). No archive of the game brings it, so every value is 0.
    bool systemSoundChannels = false;
    // KOUSAI_TOSHI.exe 0x140310190 sets it: id, channel.
    std::vector<std::pair<int, int>> systemSoundOnChannel;
    // LOOPERS: all fonts are in files/FONT.PAK and files/FONT_ZC.PAK (Data); the others have folders for them.
    bool fontsInOneArchive = false;
    // How many save slots have a picture, from GameFiles::kFirstSavePicture on. CARTAGRA.exe (0x140141650) has one
    // more than Kanon.exe (0x1400ea470), LUNARiA.exe (0x1400e5610) and AIR.exe (0x1400e87e0).
    int savePictures = 202;
    // The CG gallery's table in PARAM.PAK. LOOPERS has "_cgmode", which is laid out in the same way (Data).
    std::string galleryTable = "_cggallery";
    // The pictures that are rows, by the first one's id. LUNARiA.exe puts two functions of its own into the exes' places for that
    // (0x1402e0be0: how many, below 0 for one that runs once; 0x1402e0ad0: frames each); in Kanon.exe, CARTAGRA.exe and AIR.exe the
    // functions there answer 0 for every picture. Not checked in SummerPocketsRB.exe and LOOPERS.exe, whose code can't be read.
    std::vector<std::pair<int, PictureRow>> pictureRows;
    // The voice table says how many languages its characters' names are in. LOOPERS' doesn't: they are three (Data).
    bool voiceLanguageCount = true;

    // LITBUS_WIN32.exe has no folders for its archives: it opens these, in this order, and nothing else (no patches either).
    // Empty: the folders.
    std::span<const FixedArchive> fixedArchives;
    // How many ids the kinds have whose number differs.
    int scriptIds = 1000, musicIds = 1000, effectIds = 10000, systemSoundIds = 100, fontIds = 4096;
    // LITBUS_WIN32.exe 0x506de0 has fewer values per file: a picture's words of PakPictureInfo and a voice's length are not
    // kept, only voices have quarters of a decibel, and those are 0 to 255.
    bool pictureInfoValues = true;
    bool voiceLengths = true;
    bool quarterDbForVoicesOnly = false;
    // LITBUS_WIN32.exe 0x4441a0: only the first four of an archive's tables count, of one or two bytes per file, and they are
    // copied for empty files too; which widths fit which value is in GameFiles::copyNarrowTable(). It also reads single bits
    // from their right place (0x43df30; see GameFiles::value()).
    bool narrowTables = false;
    // LITBUS_WIN32.exe has a fixed number of voiced characters and room for them from the start, for voices and for effects,
    // whose archive says whose each one is; its voice table has only the runs (readVoiceRuns() in params.hpp). 0: the voice table says.
    int voiceCharacters = 0;
    // LITBUS_WIN32.exe 0x443590, 0x44e600: the picture under a picture has none under it, a picture comes in four languages at
    // most, and the forms of one that has both languages and a row are counted one after the other.
    int pictureBases = 2;
    int mostLanguages = 6;
    bool languagesTimesRow = true;
    // The gallery's table has no number of counted pages and no names (LITBUS_WIN32.exe 0x436d60; readCgMode() in params.hpp).
    bool plainGalleryTable = false;
    // There is a system.cnf (system_cnf.hpp), which also says how large the game's picture is: LITBUS_WIN32.exe.
    bool systemCnf = false;
    // Sets of sound files are chosen from as LITBUS_WIN32.exe does (OggRules).
    bool earlySounds = false;
    // The pictures are read as LITBUS_WIN32.exe does (CzRules).
    bool earlyPictures = false;
    // LITBUS_WIN32.exe 0x444da0: the font tables are the files from the archive's first on, as long as their names begin with
    // "info", in the archive's order; there is no archive for Chinese.
    bool fontsInOrder = false;

    // Not a difference between the exes but between machines: the archive with the Steam Deck's manual pictures is
    // opened instead of the one for a keyboard and mouse.
    bool steamDeck = false;
};

// The rules of a game's exe; Kanon's for an unknown one.
//
// SummerPocketsRB.exe's code is encrypted, so its rules come from what can be read: its texts name the resident folder,
// as CARTAGRA.exe's do, but no vertical fonts and no SYSFONT.PAK; its movie volume table has one name per row, as
// Kanon's; and where the two exes differ otherwise, its files give the same result by either rule. One thing is
// missing: it gives two levels (13106 and 18021) to some of its system sounds, but which ones is not in its data, so
// none has a level here.
FileRules fileRulesFor(LucaGame game);

// True if the folder holds a Luca System game: files/SCRIPT.PAK, an archive as PakArchive reads it, beside
// files/PARAM.PAK, or, for the oldest version of the engine, beside files/PARTS.PAK and system.cnf.
bool isGameFolder(const GameFolder& folder);

// The files of a Luca System game, opened and looked up as the exe does at its start (Kanon.exe 0x140085a50 and
// 0x1400ec570, CARTAGRA.exe 0x1400dd350 and 0x140143900).
//
// Every archive says which ids its files have. One that is opened later takes over the ids it has files for, and
// X_patch.PAK beside X.PAK is opened right after it: that is how a patch replaces single files.
//
// Reading files is safe from several threads at once. The functions that change something belong to one thread, and no
// other thread may look up values meanwhile.
class GameFiles {
public:
    struct Archive {
        FileKind kind = FileKind::Scripts;
        std::string path;  // in the game's folder: "files/image/BGCG.PAK"; "#135" for the one inside the exe
        std::shared_ptr<const PakArchive> pak;
        uint32_t firstId = 0;  // the archive's own, or what the exe or the file's name says instead
        bool whole = false;    // the exe keeps it in memory: its files are there without waiting
    };

    // `exe` may be null; then an archive that is only inside the exe is missing. Throws nyan::Error if something the
    // exe doesn't start without is missing: SCRIPT.PAK, the PARTS archive or the font tables.
    GameFiles(std::shared_ptr<const GameFolder> folder, std::shared_ptr<const ExeImage> exe, FileRules rules);

    const FileRules& rules() const { return rules_; }
    const GameFolder& folder() const { return *folder_; }
    // In the order they were opened.
    const std::vector<Archive>& archives() const { return archives_; }

    // ---- Files ----

    bool has(FileKind kind, int id) const;
    // The picture lies in the first archive whose file's name begins with `prefix`, in any case (the exe's groups of archives:
    // 1 "BGCG.*", 5 "EVENTCG.*", 6 "GENCG.*", made in Kanon.exe 0x1402d5510), and isn't empty. Kanon.exe 0x1400cea60.
    bool inFirstArchive(std::string_view prefix, int id) const;
    // The id of the file with this name, compared without regard to ASCII case. Voices and sound effects can't be found
    // by name. Small parts are found as "PARTS/name".
    std::optional<int> find(FileKind kind, std::string_view name) const;
    std::string name(FileKind kind, int id) const;  // "" if there is none
    uint32_t length(FileKind kind, int id) const;   // 0 if there is no such file
    bool inMemory(FileKind kind, int id) const;     // see Archive::whole
    // Throws nyan::Error if there is no such file.
    Bytes read(FileKind kind, int id) const;
    std::shared_ptr<RandomAccessFile> open(FileKind kind, int id) const;
    // The kind a sound id belongs to: effects, music or voices (Kanon.exe 0x140154e90); none for 0 and unknown ids.
    std::optional<FileKind> soundKind(int id) const;

    // The save slots' pictures are the pictures from 64798 on (FileRules::savePictures), read from the save folder's
    // data000.thm, data001.thm, ... (Kanon.exe 0x1402b6a40). Null takes the picture away.
    static constexpr int kFirstSavePicture = 64798;
    void setSavePicture(int slot, std::shared_ptr<RandomAccessFile> file);

    // The files of the archives whose name begins with `prefix` (small letters), by ascending id: the exe's groups of
    // archives, "MANUAL.*" and its like, and how its loops go over one. Two things as the exe has them: the first id with
    // a file is always given, even if the file is empty or, when there is no such archive, somebody else's; after it only
    // files that are not empty. Kanon.exe 0x1400ceac0 (first), 0x140032340 (next), 0x1400cecf0 (end), the groups 0x1400ce900.
    std::vector<int> filesOfGroup(FileKind kind, std::string_view prefix) const;

    // ---- Values per file ----

    // 0 for unknown files and for values the kind doesn't have (Kanon.exe 0x1400cf9c0).
    int64_t value(FileKind kind, int number, int id) const;
    void setValue(FileKind kind, int number, int id, int64_t value);  // Kanon.exe 0x1400cff40
    // Makes room for a value: `bits` is rounded up to 1, 8, 16, 32, 64, 128 or 256 and negative for signed ones of up
    // to 32 bits; every byte is set to `fill` (Kanon.exe 0x1400d02b0).
    void defineValues(FileKind kind, int number, int bits, uint8_t fill = 0);
    // Sets the values from `firstId` on; `data` holds them as they are stored (Kanon.exe 0x1400d04f0).
    void setValues(FileKind kind, int number, int firstId, ByteSpan data);
    // All bytes of a value wider than 64 bits (the characters of a voice).
    Bytes valueBytes(FileKind kind, int number, int id) const;

    // ---- Pictures ----

    // Pictures with text come in up to three versions, one after another: plain (Japanese), English, Chinese. The
    // first one's kLanguages says how many. This gives the one to show: the last there is if the language has none of
    // its own, and always the picture itself if it lies on another one (Kanon.exe 0x140121f30).
    int pictureInLanguage(int id, Language language) const;
    // Whether the picture is drawn at all in this language (kLanguages below 0, FileRules::signedLanguages).
    bool pictureShown(int id, Language language) const;
    // All pictures a task waits for before it shows this one, in the exe's order (cFileList, Kanon.exe 0x1400e85f0):
    // the picture, the one under it, the one under that, and every language's version. Empty if there is no such
    // picture.
    std::vector<int> pictureFiles(int id) const;
    // FileRules::pictureRows; count 0 for every other picture.
    PictureRow pictureRow(int id) const;

    // ---- Movies ----

    // The movies' names by number. The exe keeps each movie's volume under its number; no save file has them.
    const std::vector<std::string>& movies() const { return movies_; }
    std::optional<int> findMovie(std::string_view name) const;
    // files/movie/<name>.webm is there, by exactly this name: Kanon.exe 0x14008bf50, CARTAGRA.exe 0x1400e2e10 | Movies.
    bool movieFileThere(std::string_view name) const;
    // The same, but a new name gets the next free number: for the names in the movie volume table.
    int movieNumber(std::string_view name);
    // The file to play, in the game's folder (Kanon.exe 0x1402a8400, CARTAGRA.exe 0x14030ce60). `small` asks for the
    // versions in files/movie/low, if there are any. The plain file is given even if it doesn't exist.
    std::string moviePath(std::string_view name, Language language, bool small, bool second = false) const;

    // ---- Fonts ----

    struct FontFile {
        int id = 0;    // of the table with the glyphs' measures
        int size = 0;  // in pixels
    };
    // Largest size first, as the exe sorts them.
    struct FontLists {
        std::vector<FontFile> japanese, japanesePatch;
        std::vector<FontFile> vertical, verticalPatch;  // FileRules::verticalFonts
        std::vector<FontFile> chinese, chinesePatch;
        std::vector<FontFile> traditional, traditionalPatch;  // FileRules::traditionalFonts
    };
    const FontLists& fonts() const { return fonts_; }
    // The glyph picture that goes with a table: each face's archive starts 100 ids after the one before it. `face`
    // counts Gothic 1, Gothic 2, Gothic 3, Mincho, Modern (Chinese: Gothic 1, Gothic 2, Mincho). LOOPERS has them in
    // the tables' own archive, one face's sizes after the other's: FontStore::pictureOf().
    static int glyphPicture(int tableId, int face) { return tableId + (face + 1) * 100; }
    // The face the exe uses for a setting: it limits it by the number of SIZES in the list, not of faces.
    static int usedFace(int face, size_t sizes);

private:
    struct Record {
        int32_t archive = -1;  // in archives_; -1 = no file
        uint32_t index = 0;    // in the archive
    };
    struct Values {
        int bits = 0;  // 0 = not defined
        Bytes data;
    };
    struct Manager {
        int first = 0;
        bool byName = false;
        std::vector<Record> records;
        std::vector<Record> names;  // where each id's name is stored: not always in the archive that has the file
        std::unordered_map<std::string, int> ids;
        std::array<Values, 16> values;
    };

    Manager& manager(FileKind kind) { return managers_[static_cast<size_t>(kind)]; }
    const Manager& manager(FileKind kind) const { return managers_[static_cast<size_t>(kind)]; }
    const Record* record(FileKind kind, int id) const;
    std::shared_ptr<RandomAccessFile> savePicture(int id) const;

    bool openArchive(FileKind kind, const std::string& path, bool whole, int firstId);
    void addArchive(FileKind kind, std::string path, std::shared_ptr<RandomAccessFile> file, bool whole, int firstId);
    void addNames(size_t archive, std::string_view prefix);
    std::vector<std::string> listArchives(const std::string& folder) const;
    void openFixedArchives();
    void copyNarrowTable(Manager& m, const PakExtension& table, size_t base);
    void openFolder(FileKind kind, const std::string& folder, bool resident);
    void renumberPictures();
    void openFonts();
    void listMovies();
    std::vector<FontFile> fontTables(std::string_view group, std::string_view prefix) const;

    std::shared_ptr<const GameFolder> folder_;
    FileRules rules_;
    std::vector<Archive> archives_;
    std::array<Manager, kFileKinds> managers_;
    std::vector<std::string> movies_;
    std::unordered_map<std::string, int> movieNumbers_;
    std::unordered_set<std::string> movieFiles_, smallMovieFiles_;  // lower case
    FontLists fonts_;
    mutable std::mutex savePictureLock_;
    std::vector<std::shared_ptr<RandomAccessFile>> savePictures_;  // FileRules::savePictures
};

}  // namespace nyan::luca
