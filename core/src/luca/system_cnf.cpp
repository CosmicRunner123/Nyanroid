#include "nyan/luca/system_cnf.hpp"

#include <algorithm>
#include <string_view>

namespace nyan::luca {

namespace {

// The exe's reader of one line. Its table of characters (0x801a10) takes everything up to the space for a gap.
class Line {
public:
    explicit Line(std::u16string_view text) : rest_(text) {}

    void skipGap() {
        while (!rest_.empty() && rest_.front() <= u' ') rest_.remove_prefix(1);
    }
    std::u16string_view word() {
        size_t n = 0;
        while (n < rest_.size() && rest_[n] > u' ') ++n;
        const std::u16string_view out = rest_.substr(0, n);
        rest_.remove_prefix(n);
        return out;
    }
    bool startsWith(std::u16string_view text) const { return rest_.starts_with(text); }
    // In quotes, or all that is left.
    std::u16string_view text() const {
        if (!rest_.starts_with(u'"')) return rest_;
        const std::u16string_view inside = rest_.substr(1);
        return inside.substr(0, inside.find(u'"'));
    }
    // 0x4348b0
    int number(int missing) {
        uint32_t sign = 1, value = 0;
        if (rest_.starts_with(u'-') || rest_.starts_with(u'+')) {
            if (rest_.front() == u'-') sign = ~0u;
            rest_.remove_prefix(1);
        }
        const auto digit = [&] { return !rest_.empty() && rest_.front() >= u'0' && rest_.front() <= u'9'; };
        if (!digit()) return missing;
        for (; digit(); rest_.remove_prefix(1)) value = value * 10 + static_cast<uint32_t>(rest_.front() - u'0');
        return static_cast<int>(value * sign);
    }
    bool take(char16_t c) {
        if (!rest_.starts_with(c)) return false;
        rest_.remove_prefix(1);
        return true;
    }

private:
    std::u16string_view rest_;
};

// 0x4f6df0
std::u16string decoded(ByteSpan text) {
    std::u16string out;
    if (text.size() >= 2 && text[0] == 0xFF && text[1] == 0xFE) {
        for (size_t i = 2; i + 1 < text.size(); i += 2) out += static_cast<char16_t>(readLE16(&text[i]));
        return out;
    }
    const bool utf8 = text.size() >= 3 && text[0] == 0xEF && text[1] == 0xBB && text[2] == 0xBF;
    for (size_t i = utf8 ? 3 : 0; i < text.size();) {
        const uint8_t c = text[i++];
        const auto more = [&] { return i < text.size() ? static_cast<uint32_t>(text[i++] & 0x3F) : 0u; };
        if (c < 0x80) {
            out += static_cast<char16_t>(c);
        } else if (!utf8) {
            out += u'?';
        } else if ((c & 0xE0) == 0xC0) {
            out += static_cast<char16_t>((c & 0x3Fu) << 6 | more());
        } else {
            const uint32_t second = more();
            out += static_cast<char16_t>((uint32_t{c} << 6 | second) << 6 | more());
        }
    }
    return out;
}

void readLine(std::u16string_view text, SystemCnf& cnf) {
    if (text.starts_with(u"//")) return;
    Line line(text);
    const std::u16string_view key = line.word();
    line.skipGap();
    if (key == u"TARGET_PLATFORM") {
        if (line.startsWith(u"WIN32")) cnf.platform = SystemCnf::Platform::Windows;
        else if (line.startsWith(u"PSVITA")) cnf.platform = SystemCnf::Platform::Vita;
        else if (line.startsWith(u"PS4")) cnf.platform = SystemCnf::Platform::Ps4;
    } else if (key == u"COMPANY") {
        cnf.company = utf16ToUtf8(line.text().substr(0, 255));
    } else if (key == u"GAMENAME") {
        cnf.gameName = utf16ToUtf8(line.text().substr(0, 255));
    } else if (key == u"MSG_FONT_SIZE") {
        for (int& size : cnf.messageFontSize) {
            size = line.number(size);
            line.skipGap();
            if (!line.take(u',')) break;
            line.skipGap();
        }
    } else if (key == u"SELECT_FIRST_NUMBER") {
        cnf.selectFirstNumber = line.number(cnf.selectFirstNumber);
    } else if (key == u"LANG") {
        if (line.startsWith(u"EN")) cnf.language = 1;
        if (line.startsWith(u"JP")) cnf.language = 0;
    } else if (key == u"MASK_REV") {
        cnf.maskReverse = line.number(0);
    } else if (key == u"SCREEN_WIDTH") {
        cnf.screenWidth = line.number(cnf.screenWidth);
    } else if (key == u"SCREEN_HEIGHT") {
        cnf.screenHeight = line.number(cnf.screenHeight);
    } else if (key == u"SAVEDATA_PATH") {
        if (toLowerAscii(utf16ToUtf8(line.word())) == "steam_cloud") cnf.steamCloud = true;
    } else if (key == u"STEAM_DEBUG") {
        cnf.steamDebug = line.number(0) != 0;
    }
}

}  // namespace

SystemCnf readSystemCnf(ByteSpan text) {
    SystemCnf cnf;
    const std::u16string all = decoded(text);
    for (size_t at = 0; at < all.size();) {
        const size_t end = std::min(all.find_first_of(u"\r\n", at), all.size());
        readLine(std::u16string_view(all).substr(at, end - at), cnf);
        at = end + 1;
    }
    return cnf;
}

SystemCnf readSystemCnf(const GameFolder& folder) {
    const std::shared_ptr<RandomAccessFile> file = folder.open("system.cnf");
    return file ? readSystemCnf(ByteSpan(file->readAll())) : SystemCnf{};
}

}  // namespace nyan::luca
