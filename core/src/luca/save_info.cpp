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
        case LucaGame::Cartagra: return SaveInfoFormat::cartagra();
        case LucaGame::SummerPocketsRB: return SaveInfoFormat::summerPockets();
        case LucaGame::Air: return SaveInfoFormat::air();
        case LucaGame::Lunaria: return SaveInfoFormat::lunaria();
        case LucaGame::Loopers: return SaveInfoFormat::loopers();
        case LucaGame::Kanon:
        case LucaGame::LittleBusters:  // still to come: the values of LITBUS_WIN32.exe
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
    SaveWriter out;
    out.u64(0);
    out.u32(0xe10);  // the size of the menu's record in the exe's memory; nothing reads it
    out.u16(SaveInfo::kLanguages);
    writeField(out, info.title, SaveInfo::kTitleSize);
    for (const SaveInfo::Page& page : info.pages) {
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
        if (i < static_cast<int>(SaveInfo::kLanguages)) {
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

bool saveInfoFits(const SaveInfo& info, std::string_view gameTitle, int thisYear) {
    const SaveDate& d = info.date;
    if (d.year < 1970 || d.year > thisYear || d.month > 12 || d.hour > 23 || d.minute > 59 || d.second > 59) return false;
    return std::equal(info.title.begin(), info.title.end(), gameTitle.begin(), gameTitle.end(),
                      [](char a, char b) { return lower(a) == lower(b); });
}

}  // namespace nyan::luca
