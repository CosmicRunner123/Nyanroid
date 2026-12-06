#include "nyan/cs2/text_ids.hpp"

namespace nyan::cs2 {

TextIdTable TextIdTable::parse(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    // The text's lines (0x753670: a line ends at CR, LF or CRLF).
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find_first_of("\r\n", at);
        if (end == std::string_view::npos) end = text.size();
        lines.emplace_back(text.substr(at, end - at));
        at = end + (text.compare(end, 2, "\r\n") == 0 ? 2 : 1);
    }
    // Comments (0x753bb0): `//` cuts the line; `/*` cuts it too and runs to the next `*/`, which
    // may be lines later (the lines between become empty).
    bool block = false;
    for (std::string& line : lines) {
        size_t from = 0;  // where the open comment started on this line
        for (size_t i = 0; i < line.size(); ++i) {
            if (block) {
                if (line.compare(i, 2, "*/") == 0) {
                    line.erase(from, i + 2 - from);
                    i = from == 0 ? static_cast<size_t>(-1) : from - 1;
                    block = false;
                }
            } else if (line.compare(i, 2, "/*") == 0) {
                block = true;
                from = i;
                ++i;
            } else if (line.compare(i, 2, "//") == 0) {
                line.resize(i);
                break;
            }
        }
        if (block) line.resize(from);
    }
    // Tabs to spaces, one space off each end, empty and blank lines dropped (0x56db00).
    std::vector<std::string> kept;
    for (std::string& line : lines) {
        for (char& c : line) {
            if (c == '\t') c = ' ';
        }
        if (!line.empty() && line.front() == ' ') line.erase(0, 1);
        if (!line.empty() && line.back() == ' ') line.pop_back();
        if (line.find_first_not_of(' ') != std::string::npos) kept.push_back(std::move(line));
    }
    TextIdTable table;
    for (size_t i = 0; i + 1 < kept.size(); i += 2) {
        if (kept[i + 1] == "$nr$") continue;
        table.entries_.emplace(kept[i], kept[i + 1] == "$empty$" ? std::string() : kept[i + 1]);
    }
    return table;
}

const std::string* TextIdTable::find(std::string_view id) const {
    auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second;
}

std::string resolveTextId(std::string_view text, const std::vector<const TextIdTable*>& tables) {
    if (text.empty() || (text[0] != '$' && text[0] != '#')) return std::string(text);
    const size_t close = text.find(text[0], 1);
    if (close == std::string_view::npos) return std::string(text);
    const std::string_view id = text.substr(0, close + 1);
    for (const TextIdTable* t : tables) {
        if (!t) continue;
        if (const std::string* v = t->find(id)) return *v;
    }
    return std::string(text.substr(close + 1));
}

}  // namespace nyan::cs2
