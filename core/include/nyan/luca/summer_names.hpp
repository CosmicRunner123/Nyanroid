#pragma once

// The names SummerPocketsRB.exe has for its records, titles and baits. Its code can't be read, its plain texts can: each list
// stands there in the order of its numbers, in three languages.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

class ExeImage;

class SummerNames {
public:
    using Texts = std::array<std::u16string, 3>;  // Japanese, English, Chinese

    static constexpr int kRecords = 251;           // from 0 on
    static constexpr int kTitles = 57;             // from 2 on
    static constexpr int kFirstBait = 4, kBaits = 17;

    // Empty for another build of the exe, and for a number that isn't there.
    explicit SummerNames(const ExeImage& exe);

    const Texts& record(int number) const { return at(records_, number); }
    const Texts& title(int number) const { return at(titles_, number); }
    const Texts& bait(int number) const { return at(baits_, number - kFirstBait); }
    // What is said when one is got: a sentence with the name in it.
    Texts titleWon(int number) const;
    Texts baitWon(int number) const;
    Texts mayPlace(int count) const;  // so many baits
    const Texts& recordWon() const { return recordWon_; }

    // Texts with NULs between them.
    static std::vector<std::u16string> textsIn(ByteSpan data);
    // The compiler's order: two names each are English, Japanese, Japanese, Chinese, Chinese, English.
    static std::vector<Texts> inPairs(const std::vector<std::u16string>& texts, size_t first, size_t count);
    // `format` with `text` for its %s or %d.
    static std::u16string filled(std::u16string_view format, std::u16string_view text);

private:
    static const Texts& at(const std::vector<Texts>& all, int number);
    static Texts filled(const Texts& formats, const Texts& names);

    std::vector<Texts> records_, titles_, baits_;
    Texts recordWon_, titleWon_, baitWon_, mayPlace_;
};

}  // namespace nyan::luca
