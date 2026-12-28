// The pass before the layout of LITBUS_WIN32.exe (0x474d30): names, texts and values take the place of their marks.
#include <array>
#include <string>

#include "nyan/luca/text_tags.hpp"

namespace nyan::luca {

namespace {

constexpr std::u16string_view kGreyOpen = u"$C[a0a0a0]\u3010$C[]", kGreyClose = u"$C[a0a0a0]\u3011$C[]";

int digitValue(char16_t c) { return c >= u'0' && c <= u'9' ? c - u'0' : -1; }

std::u16string wide(std::string_view s) { return {s.begin(), s.end()}; }

// "$C[rrggbb]" (0x794658)
std::u16string colourTag(uint32_t colour) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::u16string s = u"$C[";
    for (int shift = 20; shift >= 0; shift -= 4) s += static_cast<char16_t>(kHex[colour >> shift & 15]);
    return s + u"]";
}

struct Pass {
    const TextFill& fill;
    TextReader in;
    std::u16string_view text;
    std::u16string out;
    size_t kept = 0;  // nothing from here on has been copied yet

    Pass(std::u16string_view t, const TextFill& f) : fill(f), in(t), text(t) {}

    void copy() {  // 0x47e850
        const size_t end = std::min(in.pos(), text.size());
        if (end > kept) out += text.substr(kept, end - kept);
        kept = end;
    }
    void put(std::u16string_view s) {  // the mark before is gone
        kept = in.pos();
        out += s;
    }
    void colour() {
        if (fill.nameColour != 0) out += colourTag(fill.nameColour);
    }
    std::u16string named(int number) const { return fill.name ? fill.name(number) : std::u16string(); }
    std::u16string variable(int number, int language) const {  // 0x490c70: eight of them, in two languages
        return number >= 0 && number < 8 && fill.variable ? fill.variable(number, language) : std::u16string();
    }
    // 0x4348b0: with a sign; `without` when there is no digit.
    int number(int without) {
        int sign = 1;
        if (in.at() == u'-' || in.at() == u'+') {
            if (in.at() == u'-') sign = -1;
            in.skip();
        }
        if (digitValue(in.at()) < 0) return without;
        uint32_t n = 0;
        while (digitValue(in.at()) >= 0) n = n * 10 + static_cast<uint32_t>(digitValue(in.next()));
        return sign * static_cast<int>(n);
    }
    int digits() {
        uint32_t n = 0;
        while (digitValue(in.at()) >= 0) n = n * 10 + static_cast<uint32_t>(digitValue(in.next()));
        return static_cast<int>(n);
    }
    int value() {
        if (in.at() != u'(') {
            const int which = number(0);
            return fill.variableValue ? fill.variableValue(which) : 0;
        }
        in.skip();
        const size_t from = in.pos();
        for (int depth = 1; in.at() != 0; in.skip()) {
            if (in.at() == u'(') ++depth;
            if (in.at() == u')' && --depth == 0) break;
        }
        const std::u16string_view expression = text.substr(from, in.pos() - from);
        in.skip();
        return fill.value ? fill.value(expression) : 0;
    }
};

// "`name@", "`5name@" and "`5@": a name, or name 5 of the table. True: "@" is still to come.
bool nameStart(Pass& p) {
    constexpr int kNone = -0x33333334;
    const bool brackets = p.fill.nameInBrackets;
    const int number = p.number(kNone);
    if (number == kNone) {
        if (p.in.at() == u'`') p.in.skip();
        p.put(!brackets ? u"$t" : p.fill.nameBeside ? u"$t$C[a0a0a0]\u3010$C[]" : u"\u3010");
        if (!brackets) p.colour();
        return true;
    }
    p.put(u"$t");
    if (!brackets)
        p.colour();
    else
        p.out += p.fill.nameBeside ? kGreyOpen : std::u16string_view(u"\u3010");
    if (number > 0) p.out += p.named(number);
    while (p.in.at() != 0 && p.in.at() != u'@') p.in.skip();
    p.in.skip();
    if (brackets) {
        p.put(kGreyClose);
        p.out += u"$d";
    } else {
        p.copy();  // the word behind the number and its "@"
        if (p.fill.nameColour != 0) p.out += u"$C[]";
    }
    return false;
}

}  // namespace

std::u16string fillTextEarly(std::u16string_view text, const TextFill& fill) {
    Pass p(text.substr(0, text.find(u'\0')), fill);
    TextReader& in = p.in;
    bool inName = false;
    while (in.at() != 0) {
        const char16_t c = in.at();
        if (c == u'~') {  // and a character behind the space: that name of the table
            in.skip();
            p.copy();
            const char16_t which = in.next();
            p.kept = in.pos();
            if (which > u' ') {
                p.out.pop_back();
                p.out += p.named(which - u' ');
            }
        } else if (c == u'`') {
            p.copy();
            in.skip();
            if (nameStart(p)) inName = true;
        } else if (c == u'@' && inName) {
            p.copy();
            in.skip();
            p.put(fill.nameInBrackets ? kGreyClose : std::u16string_view());
            p.out += u'@';
            if (fill.nameColour != 0) p.out += u"$C[]";
            inName = false;
        } else if (c == u'$') {
            p.copy();
            in.skip();
            const char16_t tag = in.next();
            if (tag == u'(') {
                // $(n) and $(n,l). Something else behind the bracket stays as it is.
                if (digitValue(in.at()) < 0) {
                    in.skip();
                    continue;
                }
                const int number = p.digits();
                int language = 0;
                if (in.at() == u',') {
                    in.skip();
                    language = std::max(digitValue(in.next()), 0);
                }
                in.find(u')');
                in.skip();
                p.put(p.variable(number, language));
            } else if (digitValue(tag) >= 0) {
                in.seek(in.pos() - 1);
                const int number = p.digits();
                p.put(p.variable(number, 0));
            } else if (tag == u'd') {
                p.put(inName && fill.nameInBrackets ? kGreyClose : std::u16string_view());
                p.out += u"$d";
                inName = false;
            } else if (tag == u't') {
                const int number = p.number(0);
                if (number > 0) p.put(u"$t" + p.named(number));
            } else if (tag == u'v') {
                const int value = p.value();
                p.put(wide(std::to_string(value)));
            } else if (tag == u'V') {
                std::string s = std::to_string(p.value());
                p.put(u"");
                for (char d : s) p.out += d == '-' ? u'\uff0d' : static_cast<char16_t>(d - '0' + 0xff10);
            }
        } else if (c == 0x8196) {
            // The Shift-JIS codes of a full-width asterisk and of A and B, left over: no UTF-16 text means them.
            const int number = in.at(1) - 0x825f;
            const bool means = number == 1 || number == 2;
            if (means) p.copy();
            in.skip();
            in.skip();
            if (means) p.put(p.variable(number, 0));
        } else {
            in.skip();
        }
    }
    p.copy();
    return p.out;
}

}  // namespace nyan::luca
