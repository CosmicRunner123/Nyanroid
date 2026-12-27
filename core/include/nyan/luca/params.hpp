#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/game_files.hpp"

namespace nyan::luca {

// The tables in PARAM.PAK. Each is a file of the scripts' manager and found by its name:
//   _cggallery (LOOPERS: _cgmode), _voice_param, _char_volume and _se_used in every game,
//   _se_adjust and _movie_adjust in every one but AIR, _music_adjust in Kanon, AIR, LUNARiA and LOOPERS,
//   _samplevoice_volume in Cartagra and LUNARiA.
// Every exe has all the names; which tables there are is up to the game.
// The functions here take a table's bytes and say what is in it. They throw nyan::Error only for counts that can't be
// right.

// Reads a table as the exe does: little endian, and a number that no longer fits in what is left is 0 and leaves the
// position where it is. So a table that ends early reads as if zeros followed.
class TableReader {
public:
    explicit TableReader(ByteSpan data) : data_(data) {}

    size_t remaining() const { return data_.size() - pos_; }
    int8_t i8() { return static_cast<int8_t>(number(1, 0)); }
    int16_t i16() { return static_cast<int16_t>(number(2, 0)); }
    int32_t i32(int32_t missing = 0) { return static_cast<int32_t>(number(4, static_cast<uint32_t>(missing))); }
    // Up to the next 0 or the end.
    std::string string();
    std::string wideString();  // UTF-16, given as UTF-8
    // Empty, without moving, if there are fewer or `length` is not above 0.
    ByteSpan bytes(int32_t length);

private:
    uint32_t number(size_t size, uint32_t missing);

    ByteSpan data_;
    size_t pos_ = 0;
};

// ---- _cggallery (Kanon.exe 0x14001ea90, CARTAGRA.exe 0x140022970, the same in LUNARiA.exe 0x140020d00 and AIR.exe
// 0x14001eb60; LOOPERS' _cgmode has the same layout, not checked in LOOPERS.exe) ----

struct CgGallery {
    struct Page {
        // One per slot: a picture, 0 for an empty slot, or below 0 for set number ~n: several pictures in one slot.
        std::vector<int16_t> slots;
        std::vector<std::string> names;  // as many; the exe reads them and never uses them
    };
    // Which CG numbers the pictures from `firstId` on have.
    struct Numbers {
        int firstId = 0;
        std::vector<int16_t> numbers;
    };
    std::vector<Page> pages;
    int countedPages = 0;  // how many of them count for the total: all where the table doesn't say
    std::vector<std::vector<int16_t>> sets;
    std::vector<Numbers> numbers;
};
// `plain`: FileRules::plainGalleryTable, the table _cgmode of LITBUS_WIN32.exe (0x436d60), which has neither the number of
// counted pages nor names.
CgGallery readCgGallery(TableReader& table, bool plain = false);

// Stores the CG numbers with the pictures (image_value::kCgNumber).
void applyCgGallery(const CgGallery& gallery, GameFiles& files);

// The picture a slot shows, or -1 (Kanon.exe 0x14001f020). `number` counts the pictures of a set; below 0 asks for the
// first one that has been seen. A slot with one picture has only number 0 and gives its picture whether it has been
// seen or not.
int galleryPicture(const CgGallery& gallery, int page, int slot, int number,
                   const std::function<bool(int picture)>& seen);

// ---- _voice_param (Kanon.exe 0x14009b690, CARTAGRA.exe 0x1400f4f30, LUNARiA.exe 0x14009b650,
// AIR.exe 0x14009b9e0)

struct VoiceTable {
    struct Character {
        std::vector<std::string> names;  // one per language, empty ones left out
    };
    // For the sounds from `firstId` on; empty where the table has nothing.
    struct Run {
        int firstId = 0;
        ByteSpan quarterDb;    // sound_value::kQuarterDb, i8
        ByteSpan characters;   // kCharacters, as many bits as there are characters, rounded up
        ByteSpan extraWaits;   // kExtraWait, i16
    };
    std::vector<Character> characters;
    // The character that another one is a version of, -1 for none. A version is called "parent\name".
    std::vector<int> parents;
    // By the first name, in lower case; a version by its name alone too.
    std::unordered_map<std::string, int> numbers;
    std::vector<Run> runs;  // point into the table's data
    // The files have room for the values already (FileRules::voiceCharacters).
    bool roomMade = false;
};
// `languageCount`: FileRules::voiceLanguageCount.
VoiceTable readVoiceTable(TableReader& table, bool languageCount = true);

// _voice_param of LITBUS_WIN32.exe (0x5075ba to 0x5076b3): only the runs, without extra waits. The number of characters is a
// constant (FileRules::voiceCharacters); they have no names and none is a version of another.
VoiceTable readVoiceRuns(TableReader& table, int characters);

// Stores the values with the voices and sound effects.
void applyVoiceTable(const VoiceTable& table, GameFiles& files);

// ---- _char_volume (Kanon.exe in 0x1401f60c0, CARTAGRA.exe in 0x14025ac70) ----

// The volume of each character's voice in quarters of a decibel: several rows, of which scripts pick one. The first
// counts at the start.
std::vector<std::vector<int8_t>> readCharacterVolumes(TableReader& table, int characters);

// ---- The tables for single sounds and movies ----

// _music_adjust and _se_adjust (Kanon.exe 0x14008cf40, CARTAGRA.exe 0x1400e3d40, LUNARiA.exe 0x14008c3f0, AIR.exe
// 0x14008d070).
struct SoundVolume {
    int id = 0;
    int8_t quarterDb = 0;
};
std::vector<SoundVolume> readSoundVolumes(TableReader& table);

// _movie_adjust (the same functions). CARTAGRA.exe's rows have two names (FileRules::movieAliases): one for the
// developers' menu and the movie's own; the first stands for both where the second is empty.
struct MovieVolume {
    std::string alias;  // "" without FileRules::movieAliases
    std::string name;
    int8_t quarterDb = 0;
};
std::vector<MovieVolume> readMovieVolumes(TableReader& table, bool aliases);

// _se_used: the sound effects each script plays, for the developers' volume menu (Kanon.exe 0x140319850).
struct ScriptEffects {
    std::string script;
    std::vector<int32_t> ids;
};
std::vector<ScriptEffects> readScriptEffects(TableReader& table);

// _samplevoice_volume: one number per character, for the developers' menu (CARTAGRA.exe 0x1403735f0).
std::vector<int32_t> readSampleVoiceVolumes(TableReader& table, int characters);

}  // namespace nyan::luca
