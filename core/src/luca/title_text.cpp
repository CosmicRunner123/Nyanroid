#include "nyan/luca/title_text.hpp"

namespace nyan::luca {

namespace {

// Where `what` stands in the text, from `from` on. The exe's comparisons take a small ASCII letter for its capital and the
// other way round ("$D" is "$d"; Kanon.exe 0x1400ad5d0, 0x1400ad7b0).
size_t find(std::u16string_view text, std::u16string_view what, size_t from) {
    const auto small = [](char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 0x20) : c; };
    for (size_t at = from; at + what.size() <= text.size(); ++at) {
        size_t same = 0;
        while (same < what.size() && small(text[at + same]) == small(what[same])) ++same;
        if (same == what.size()) return at;
    }
    return std::u16string_view::npos;
}

// Kanon.exe 0x140056540: every `what` becomes `with`.
std::u16string replaced(std::u16string_view text, std::u16string_view what, std::u16string_view with) {
    std::u16string out;
    size_t at = 0;
    for (;;) {
        const size_t found = find(text, what, at);
        if (found == std::u16string_view::npos) break;
        out.append(text, at, found - at);
        out.append(with);
        at = found + what.size();
    }
    out.append(text, at);
    return out;
}

// Kanon.exe 0x1402fe970 with the exe's patterns of the kind "opening, anything, closing" and nothing in their place. The
// engine's own matcher (0x1400bb7f0) is content with the shortest piece: from an opening to the first closing behind it,
// and then on from there.
std::u16string cut(std::u16string_view text, std::u16string_view opening, char16_t closing) {
    std::u16string out;
    size_t at = 0;
    for (;;) {
        const size_t first = find(text, opening, at);
        if (first == std::u16string_view::npos) break;
        const size_t last = text.find(closing, first + opening.size());
        if (last == std::u16string_view::npos) break;
        out.append(text, at, first - at);
        at = last + 1;
    }
    out.append(text, at);
    return out;
}

}  // namespace

std::u16string shownTitle(std::u16string_view text, int use) {
    std::u16string out(text);
    switch (use) {
        case static_cast<int>(TitleUse::Marked):
            out = replaced(out, u"[", u"");
            out = replaced(out, u"]", u"");
            return cut(out, u"{", u'}');
        case static_cast<int>(TitleUse::Plain):
        case static_cast<int>(TitleUse::Small):
            out = replaced(out, u"$d", u" ");
            out = cut(out, u"$C(", u')');
            out = cut(out, u"$A(", u')');
            if (use == static_cast<int>(TitleUse::Small)) out = cut(out, u"$S(", u')');
            out = cut(out, u"[", u']');
            out = replaced(out, u"{", u"");
            return replaced(out, u"}", u"");
        default: return out;
    }
}

}  // namespace nyan::luca
