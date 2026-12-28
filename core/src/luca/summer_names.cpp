#include "nyan/luca/summer_names.hpp"

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/script_file.hpp"

namespace nyan::luca {

std::vector<std::u16string> SummerNames::textsIn(ByteSpan data) {
    std::vector<std::u16string> texts;
    for (size_t at = 0; at < data.size();) {
        size_t end = at;
        while (end < data.size() && data[end] != 0) ++end;
        if (end > at) texts.push_back(utf8ToUtf16({reinterpret_cast<const char*>(data.data()) + at, end - at}));
        at = end + 1;
    }
    return texts;
}

std::vector<SummerNames::Texts> SummerNames::inPairs(const std::vector<std::u16string>& texts, size_t first, size_t count) {
    std::vector<Texts> names;
    for (size_t i = first; names.size() < count && i + 6 <= texts.size(); i += 6) {
        names.push_back({texts[i + 1], texts[i], texts[i + 3]});
        if (names.size() < count) names.push_back({texts[i + 2], texts[i + 5], texts[i + 4]});
    }
    return names;
}

std::u16string SummerNames::filled(std::u16string_view format, std::u16string_view text) {
    std::u16string out(format);
    for (const std::u16string_view mark : {std::u16string_view(u"%s"), std::u16string_view(u"%d")}) {
        if (const size_t at = out.find(mark); at != std::u16string::npos) return out.replace(at, mark.size(), text);
    }
    return out;
}

SummerNames::Texts SummerNames::filled(const Texts& formats, const Texts& names) {
    Texts out;
    for (size_t i = 0; i < out.size(); ++i)
        if (!names[i].empty()) out[i] = filled(formats[i], names[i]);
    return out;
}

const SummerNames::Texts& SummerNames::at(const std::vector<Texts>& all, int number) {
    static const Texts none;
    return number >= 0 && static_cast<size_t>(number) < all.size() ? all[static_cast<size_t>(number)] : none;
}

SummerNames::Texts SummerNames::titleWon(int number) const { return filled(titleWon_, title(number)); }
SummerNames::Texts SummerNames::baitWon(int number) const { return filled(baitWon_, bait(number)); }
SummerNames::Texts SummerNames::mayPlace(int count) const {
    const std::u16string number = utf8ToUtf16(std::to_string(count));
    return {std::u16string(), filled(mayPlace_[1], number), std::u16string()};  // the other two also name the number before
}

SummerNames::SummerNames(const ExeImage& exe) {
    const LucaExe which = identifyExe(exe);
    if (which.game != LucaGame::SummerPocketsRB || !which.knownBuild) return;
    const auto between = [&exe](uint64_t from, uint64_t to) { return textsIn(exe.read(from, static_cast<size_t>(to - from))); };
    const auto append = [](std::vector<Texts>& to, const std::vector<Texts>& more) { to.insert(to.end(), more.begin(), more.end()); };

    // One Chinese name is missing in both lists, and the pairs begin anew behind it.
    const auto text = between(0x140717af0, 0x140721000);
    records_ = inPairs(text, 0, 26);
    if (text.size() > 86) {
        records_.push_back({text[79], text[78], text[81]});
        records_.push_back({text[80], text[83], {}});
        records_.push_back({text[82], text[85], text[84]});
    }
    append(records_, inPairs(text, 86, kRecords - 29));

    titles_.resize(2);
    if (const auto title = between(0x1407167c0, 0x140717ab8); title.size() == 158) {
        titles_.push_back({utf8ToUtf16(exe.string(0x140716798)), title[1], title[0]});
        append(titles_, inPairs(title, 2, 22));
        titles_.push_back({title[69], title[68], {}});
        append(titles_, inPairs(title, 70, 26));
        titles_.push_back({title[149], title[148], title[151]});
        titles_.push_back({utf8ToUtf16(exe.string(0x1407149e0)), utf8ToUtf16(exe.string(0x1407149c8)), title[150]});
        titles_.push_back({utf8ToUtf16(exe.string(0x140711ccc)), utf8ToUtf16(exe.string(0x140711d18)), utf8ToUtf16(exe.string(0x140711d10))});
        titles_.push_back({title[153], title[152], title[155]});
        titles_.push_back({title[154], title[157], title[156]});
    }

    // A bait has its name and what is said of it.
    const auto bait = between(0x140712028, 0x1407130c0);
    for (size_t i = 0; i + 6 <= bait.size() && baits_.size() < kBaits; i += 6) baits_.push_back({bait[i + 1], bait[i], bait[i + 3]});

    const auto one = [&exe](uint64_t address) { return utf8ToUtf16(exe.string(address)); };
    recordWon_ = {one(0x140705b50), one(0x140705b90), one(0x140705b78)};
    titleWon_ = {one(0x14074f298), one(0x14074f2f0), one(0x14074f308)};
    baitWon_ = {one(0x14074f2b8), one(0x14074f2d8), one(0x14074f388)};
    mayPlace_ = {one(0x14074f350), one(0x14074f328), {}};
}

}  // namespace nyan::luca
