#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace nyan::cs2 {

// A table of text ids as the engine reads one (Love's Sweet Garnish's KoiniKanmiwoSoete.exe
// 0x56d870 -> parser 0x56db00; the same in Amakano 2's, Cyanotype's, Happiness 2's, Yukikoi's and
// Nekopara's cs2.exe): the language's `language_<ui>.txt` (`$dddd-dddd$` ids, table 0) and the
// table startup.xml `language/OPTTABLE` names (`config.int/gamelangtbl_%LANG_M%.txt`, `#dddd-dddd#`
// ids, table 1).
class TextIdTable {
public:
    // The file's text (UTF-8, a byte-order mark skipped): lines split at CR / LF; `//` to the line's
    // end and `/* ... */` removed (0x753bb0); tabs become spaces; one space off each end; empty and
    // blank lines dropped (0x56db00). The lines that remain pair up, an id and then its text: `$nr$`
    // adds no entry (the text after the id stays), `$empty$` an empty text; an id's first entry
    // counts. A last line without a partner is left out.
    static TextIdTable parse(std::string_view text);
    // The id's text (the id with its marks, `#1234-0001#`), null if absent.
    const std::string* find(std::string_view id) const;
    bool empty() const { return entries_.empty(); }
    size_t size() const { return entries_.size(); }

private:
    std::map<std::string, std::string, std::less<>> entries_;
};

// The engine's lookup of a text that starts with an id (KoiniKanmiwoSoete.exe 0x56e440; Amakano 2
// cs2.exe 0x5084d0, Cyanotype 0x47d710, Happiness 2 0x47dab0, Yukikoi 0x4ce110): a text starting
// with `$` or `#` has the id up to the next such mark (0x56ede0 / 0x56eee0); the first table (in
// order) holding the id gives the whole result; when none does, the text after the id is the
// result. A text without an id (or whose mark is not closed) comes back as it is.
std::string resolveTextId(std::string_view text, const std::vector<const TextIdTable*>& tables);

}  // namespace nyan::cs2
