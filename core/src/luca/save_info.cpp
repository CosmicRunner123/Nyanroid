#include "nyan/luca/save_info.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>

#include "nyan/luca/save_stream.hpp"

namespace nyan::luca {

namespace {

// Where the checked part begins: after the check value, the u32 and the number of languages.
constexpr size_t kChecked = 14;

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; }

void writeField(SaveWriter& out, std::string_view text, size_t size) {
    const std::string_view cut = cutSaveText(text, size);
    out.u16(static_cast<uint32_t>(size));
    out.bytes({reinterpret_cast<const uint8_t*>(cut.data()), cut.size()});
    out.bytes(Bytes(size - cut.size()));
}

// A field as the exe keeps it: at most `size` bytes, up to the first 0.
std::string readField(SaveReader& in, size_t size) {
    const int16_t length = in.i16();
    ByteSpan bytes = in.bytes(length > 0 ? static_cast<size_t>(length) : 0);
    bytes = bytes.first(std::min(bytes.size(), size));
    return {bytes.begin(), std::find(bytes.begin(), bytes.end(), uint8_t{0})};
}

}  // namespace

SaveInfoFormat saveInfoFormatFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi:  // 0x1402c6640
        case LucaGame::Cartagra: return SaveInfoFormat::cartagra();
        case LucaGame::SummerPocketsRB: return SaveInfoFormat::summerPockets();
        case LucaGame::SnowGlobe: return SaveInfoFormat::snowGlobe();
        case LucaGame::Air: return SaveInfoFormat::air();
        case LucaGame::Lunaria: return SaveInfoFormat::lunaria();
        case LucaGame::Loopers: return SaveInfoFormat::loopers();
        case LucaGame::LittleBusters: return SaveInfoFormat::littleBusters();
        case LucaGame::Harmonia:  // 0x140279010
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return SaveInfoFormat::kanon();
}

SaveDate SaveDate::now() {
    const auto time = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &seconds);
#else
    localtime_r(&seconds, &t);
#endif
    SaveDate date;
    date.year = static_cast<uint16_t>(t.tm_year + 1900);
    date.month = static_cast<uint16_t>(t.tm_mon + 1);
    date.day = static_cast<uint16_t>(t.tm_mday);
    date.hour = static_cast<uint16_t>(t.tm_hour);
    date.minute = static_cast<uint16_t>(t.tm_min);
    date.second = static_cast<uint16_t>(std::min(t.tm_sec, 59));  // a leap second would make the save invalid
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
    date.millisecond = static_cast<uint32_t>(ms % 1000);
    return date;
}

std::string_view cutSaveText(std::string_view utf8, size_t room) {
    size_t end = 0;
    while (end < utf8.size()) {
        const uint8_t c = static_cast<uint8_t>(utf8[end]);
        const size_t length = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        if (length > utf8.size() - end || end + length > room) break;
        end += length;
    }
    return utf8.substr(0, end);
}

Bytes writeSaveInfo(const SaveInfo& info, const SaveInfoFormat& format) {
    if (format.plainRecord) {
        Bytes record;
        putSaveInfoRecord(info, record);
        return saveInfoRecordFile(record);
    }
    SaveWriter out;
    out.u64(0);
    out.u32(format.recordSize);
    out.u16(static_cast<uint32_t>(format.languages));
    writeField(out, info.title, SaveInfo::kTitleSize);
    for (const SaveInfo::Page& page : std::span(info.pages).first(static_cast<size_t>(format.languages))) {
        writeField(out, page.chapter, SaveInfo::kChapterSize);
        writeField(out, page.text, SaveInfo::kTextSize);
    }
    const SaveDate& d = info.date;
    for (uint16_t v : {d.year, d.month, d.day, d.hour, d.minute, d.second}) out.u16(v);
    out.u32(d.millisecond);
    if (format.comment) {
        out.u16(static_cast<uint16_t>(info.mark));
        const std::u16string_view comment = std::u16string_view(info.comment).substr(0, SaveInfo::kCommentLength);
        out.u16(static_cast<uint32_t>(comment.size()));
        for (char16_t c : comment) out.u16(c);
    }
    out.patch64(0, saveHash(ByteSpan(out.data()).subspan(kChecked)));
    return out.take();
}

std::optional<SaveInfo> readSaveInfo(ByteSpan file, const SaveInfoFormat& format) {
    if (format.plainRecord) {
        Bytes record;
        return readSaveInfoRecord(file, record);
    }
    SaveReader in(file);
    const uint64_t check = in.u64();
    in.skip(4);
    const int languages = in.i16();
    if (check != saveHash(file.subspan(in.pos()))) return std::nullopt;

    SaveInfo info;
    info.title = readField(in, SaveInfo::kTitleSize);
    for (int i = 0; i < languages; ++i) {
        std::string chapter = readField(in, SaveInfo::kChapterSize);
        std::string text = readField(in, SaveInfo::kTextSize);
        if (i < format.languages) {
            info.pages[static_cast<size_t>(i)] = {std::move(chapter), std::move(text)};
        }
    }
    if (in.remaining() >= 16) {
        SaveDate& d = info.date;
        for (uint16_t* v : {&d.year, &d.month, &d.day, &d.hour, &d.minute, &d.second}) *v = in.u16();
        d.millisecond = in.u32();
    }
    if (format.comment) {
        info.mark = in.i16();
        const size_t length = in.u16();
        info.comment = in.sub(length * 2).string16();
        if (info.comment.size() > SaveInfo::kCommentLength) info.comment.resize(SaveInfo::kCommentLength);
    }
    return info;
}

// ---- The plain record ----

namespace {

constexpr size_t kPlainTitle = 0x40, kPlainChapter = 0x80, kPlainText = 0x200;
constexpr size_t kPlainLanguages = 2, kPlainFirst = 0x44, kPlainStride = kPlainChapter + kPlainText;
constexpr size_t kPlainDate = 0x58c;

// LITBUS_WIN32.exe 0x4f3860 and 0x4f38c0: up to the 0, or as many bytes as there is room for. Then one more 0 is written:
// over the last byte of a text that fills the room, behind the 0 of any other. So a text one byte shorter than the room
// takes the first letter of what comes next.
void putPlain(Bytes& record, size_t at, size_t room, std::string_view text) {
    text = text.substr(0, text.find('\0'));
    size_t n = 0;
    while (n < room && n < text.size()) {
        record[at + n] = static_cast<uint8_t>(text[n]);
        ++n;
    }
    if (n == room) {
        record[at + n - 1] = 0;
    } else {
        record[at + n] = 0;
        record[at + n + 1] = 0;
    }
}

std::string plainText(const Bytes& record, size_t at, size_t room) {
    const auto begin = record.begin() + static_cast<ptrdiff_t>(at);
    return {begin, std::find(begin, begin + static_cast<ptrdiff_t>(room), uint8_t{0})};
}

}  // namespace

void putSaveInfoRecord(const SaveInfo& info, Bytes& record, bool texts) {
    record.resize(SaveInfo::kRecordSize);
    // The chapters of both languages come first, then the texts (0x4b06c0); the title and the date when the files are written.
    for (size_t i = 0; i < kPlainLanguages; ++i) putPlain(record, kPlainFirst + i * kPlainStride, kPlainChapter, info.pages[i].chapter);
    for (size_t i = 0; texts && i < kPlainLanguages; ++i) {
        putPlain(record, kPlainFirst + i * kPlainStride + kPlainChapter, kPlainText, info.pages[i].text);
    }
    writeLE32(record.data(), 0);
    // The exe doesn't look at the room of the title; its own has 31 letters.
    const std::string_view title = std::string_view(info.title).substr(0, kPlainTitle - 1);
    std::copy(title.begin(), title.end(), record.begin() + 4);
    record[4 + title.size()] = 0;
    uint8_t* date = &record[kPlainDate];
    const SaveDate& d = info.date;
    for (uint16_t v : {d.year, d.month, d.day, d.hour, d.minute, d.second}) {
        *date++ = static_cast<uint8_t>(v);
        *date++ = static_cast<uint8_t>(v >> 8);
    }
    writeLE32(date, d.millisecond);
}

Bytes saveInfoRecordFile(ByteSpan record) {
    Bytes file(4);
    writeLE32(file.data(), static_cast<uint32_t>(SaveInfo::kRecordSize));
    file.insert(file.end(), record.begin(), record.end());
    return file;
}

std::optional<SaveInfo> readSaveInfoRecord(ByteSpan file, Bytes& record) {
    if (file.size() < 4 + SaveInfo::kRecordSize || readLE32(file.data()) != SaveInfo::kRecordSize) return std::nullopt;
    file = file.subspan(4);
    record.assign(file.begin(), file.begin() + static_cast<ptrdiff_t>(SaveInfo::kRecordSize));
    // Every text ends in its room: the exe puts a 0 at the last byte of each.
    record[4 + kPlainTitle - 1] = 0;
    SaveInfo info;
    info.title = plainText(record, 4, kPlainTitle);
    for (size_t i = 0; i < kPlainLanguages; ++i) {
        const size_t at = kPlainFirst + i * kPlainStride;
        record[at + kPlainChapter - 1] = 0;
        record[at + kPlainStride - 1] = 0;
        info.pages[i] = {plainText(record, at, kPlainChapter), plainText(record, at + kPlainChapter, kPlainText)};
    }
    const uint8_t* date = &record[kPlainDate];
    SaveDate& d = info.date;
    for (uint16_t* v : {&d.year, &d.month, &d.day, &d.hour, &d.minute, &d.second}) {
        *v = readLE16(date);
        date += 2;
    }
    d.millisecond = readLE32(date);
    return info;
}

bool saveInfoFits(const SaveInfo& info, std::string_view gameTitle, int thisYear, const SaveInfoFormat& format) {
    const SaveDate& d = info.date;
    if (d.year < 1970 || d.year > thisYear || d.month > 12 || d.hour > 23 || d.minute > 59 || d.second > 59) return false;
    if (format.plainRecord) return info.title == gameTitle;
    return std::equal(info.title.begin(), info.title.end(), gameTitle.begin(), gameTitle.end(),
                      [](char a, char b) { return lower(a) == lower(b); });
}

}  // namespace nyan::luca
