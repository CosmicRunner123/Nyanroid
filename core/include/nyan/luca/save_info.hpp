#pragma once

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/language.hpp"

namespace nyan::luca {

// When a save was made, as the local time was then (the first six and the last field of Windows' SYSTEMTIME).
struct SaveDate {
    uint16_t year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    uint32_t millisecond = 0;

    // The order the newest save is found by (Kanon.exe 0x1401e55f0). Of two with the same date the exe takes the one
    // with the higher number.
    auto operator<=>(const SaveDate&) const = default;

    static SaveDate now();
};

// What a save's page in the menu says: the file dataNNN.info.
//   u64 check value of everything from byte 14 on; u32 0xe10; u16 3 (languages);
//   u16 0x80, title; 3 x {u16 0x80, chapter; u16 0x400, text}; date
// The texts are UTF-8 and fill their fields up with zeros.
struct SaveInfo {
    static constexpr size_t kLanguages = kMostLanguages;
    static constexpr size_t kTitleSize = 0x80;
    static constexpr size_t kChapterSize = 0x80;
    static constexpr size_t kTextSize = 0x400;
    static constexpr size_t kCommentLength = 0x80;  // UTF-16 units
    static constexpr size_t kRecordSize = 0x5cc;    // SaveInfoFormat::plainRecord

    struct Page {
        std::string chapter;
        std::string text;  // what was on show when the save was made
    };

    std::string title;  // the game's own; a save of another game is not taken
    std::array<Page, kLanguages> pages;
    SaveDate date;

    // CARTAGRA.exe only (SaveInfoFormat::comment): what the player wrote to the save, and a number that nothing sets.
    int16_t mark = 0;
    std::u16string comment;
};

struct SaveInfoFormat {
    // CARTAGRA.exe 0x1402ed120 writes {i16 mark; u16 n; n UTF-16 units of comment} after the date. Kanon.exe 0x140289ce0,
    // LUNARiA.exe 0x1402799c0, AIR.exe 0x14028a470 and SummerPocketsRB.exe (Data: its files) end with the date.
    bool comment = false;
    // LITBUS_WIN32.exe has an older form: u32 0x5cc and its record in memory as it is, two languages, shorter fields,
    // no lengths of its own and no check value (writer 0x4f29c0, reader 0x4f1ef0). SaveInfo::kRecordSize and the functions below.
    bool plainRecord = false;

    // The number of languages in the file and the size of the menu's record in the exe's memory, which nothing reads:
    // planetarian_SnowGlobe.exe 0x140293430 has five.
    int languages = 3;
    uint32_t recordSize = 0xe10;

    static SaveInfoFormat snowGlobe() { return {false, false, 5, 0x1710}; }
    static SaveInfoFormat littleBusters() { return {false, true}; }
    static SaveInfoFormat kanon() { return {}; }
    static SaveInfoFormat cartagra() { return {true, false}; }
    static SaveInfoFormat summerPockets() { return {}; }
    static SaveInfoFormat air() { return {}; }
    static SaveInfoFormat lunaria() { return {}; }
    // guess: as LUNARiA.exe, the nearest in age (not checked in LOOPERS.exe, no file of it at hand).
    static SaveInfoFormat loopers() { return {}; }
};
SaveInfoFormat saveInfoFormatFor(LucaGame game);  // Kanon's for an unknown one

// The bytes of the file. Texts that are too long are cut. Where the exe saves over a longer text of the same slot, the
// end of the old one stays behind the new one's 0; here there are always zeros.
Bytes writeSaveInfo(const SaveInfo& info, const SaveInfoFormat& format = {});

// Kanon.exe in 0x1402884e0, CARTAGRA.exe in 0x1402eb610, LUNARiA.exe in 0x140278080, AIR.exe in 0x140288d00. Nothing if the check value is wrong.
std::optional<SaveInfo> readSaveInfo(ByteSpan file, const SaveInfoFormat& format = {});

// The plain record (SaveInfoFormat::plainRecord). LITBUS_WIN32.exe keeps it from the start of the game on and only writes over
// it, so behind the 0 of a text stands what was there before, and some of it (0x544 to 0x58b, 0x59c to the end) is never
// written: `record` is what the place had. In file order: u32 0; title, 0x40 bytes; two languages of {chapter 0x80 bytes, text 0x200
// bytes}; 0x48 bytes; the date. A text that is too long is cut by bytes, so half a letter can be left at its end.
// texts: false for the system data, which only gets its chapters (0x4f3800).
void putSaveInfoRecord(const SaveInfo& info, Bytes& record, bool texts = true);
// The file: the record's length in front of it (0x4f29c0 with 0x434660). The reader takes no other number there (0x4f1ef0 with
// 0x434550); behind the record it doesn't look. Nothing if the file is another or shorter. `record` becomes what the exe keeps.
Bytes saveInfoRecordFile(ByteSpan record);
std::optional<SaveInfo> readSaveInfoRecord(ByteSpan file, Bytes& record);

// The second half of the same functions: whether the date makes sense and the save is this game's. The day is not
// looked at, and the title is compared without regard to ASCII case (LITBUS_WIN32.exe: byte by byte).
bool saveInfoFits(const SaveInfo& info, std::string_view gameTitle, int thisYear, const SaveInfoFormat& format = {});

// The start of a text that fits into `room` bytes, cut between characters (Kanon.exe 0x140056430).
std::string_view cutSaveText(std::string_view utf8, size_t room);

}  // namespace nyan::luca
