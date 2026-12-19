#include "nyan/ig/fault.hpp"

#include <algorithm>
#include <cerrno>
#include <clocale>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::ig {

bool noAccessWherever(uint32_t size, uint32_t offset) {
    const uint64_t lowest = kUserLow + offset, highest = kUserEnd - size + offset;
    return lowest >= kUserEnd && highest < (uint64_t{1} << 32) + kUserLow;
}

const DllLayout& dllLayout(Volume v) {
    // S: sh PUSH 0xc87bb4 at 0x1000bfd2, sa 0x1000bb22, se 0x1000b8f2, sp PUSH 0x42960 at 0x1000b642. The config
    // block: Initialize's Read(config, 0x10ad4) (sh 0x1007afb8, sa 0x10074e38, se 0x10073db8, sp 0x1006fd58). The
    // sections: each Script.dll's section table (VirtualAddress, VirtualSize rounded up to the 0x1000 section
    // alignment, IMAGE_SCN_MEM_WRITE, IMAGE_SCN_MEM_EXECUTE): sp .text 0x60000020, .rdata 0x40000040, .data
    // 0xc0000040, .rsrc 0x40000040, .reloc 0x42000040, .patch 0x60000020, .add 0xc0000040; se and sa the same; sh
    // without .patch and .add. The headers' page is read-only.
    static const DllLayout hiver{0xb3d000, 0x77000, 0xb2d000, 0x7afb8, 0xc87bb4, 0x31fac, 0x1001e553, 0x1001e733,
                                 {{"headers", 0, 0x1000, false, false},
                                  {".text", 0x1000, 0x6b000, false, true},
                                  {".rdata", 0x6b000, 0x77000, false, false},
                                  {".data", 0x77000, 0xb2d000, true, false},
                                  {".rsrc", 0xb2d000, 0xb2e000, false, false},
                                  {".reloc", 0xb2e000, 0xb3d000, false, false}}};
    static const DllLayout automne{0xa56000, 0x71000, 0xa45000, 0x74e38, 0xc87b34, 0x31fac, 0x1001b1d3, 0x1001b3b3,
                                   {{"headers", 0, 0x1000, false, false},
                                    {".text", 0x1000, 0x65000, false, true},
                                    {".rdata", 0x65000, 0x71000, false, false},
                                    {".data", 0x71000, 0xa45000, true, false},
                                    {".rsrc", 0xa45000, 0xa46000, false, false},
                                    {".reloc", 0xa46000, 0xa54000, false, false},
                                    {".patch", 0xa54000, 0xa55000, false, true},
                                    {".add", 0xa55000, 0xa56000, true, false}}};
    static const DllLayout ete{0xa55000, 0x70000, 0xa44000, 0x73db8, 0xc87aec, 0x31f64, 0x1001ad63, 0x1001af43,
                               {{"headers", 0, 0x1000, false, false},
                                {".text", 0x1000, 0x64000, false, true},
                                {".rdata", 0x64000, 0x70000, false, false},
                                {".data", 0x70000, 0xa44000, true, false},
                                {".rsrc", 0xa44000, 0xa45000, false, false},
                                {".reloc", 0xa45000, 0xa53000, false, false},
                                {".patch", 0xa53000, 0xa54000, false, true},
                                {".add", 0xa54000, 0xa55000, true, false}}};
    static const DllLayout printemps{0x4b6000, 0x6c000, 0x4a9000, 0x6fd58, 0x42960, 0x32558, 0x1001b163, 0x1001b343,
                                     {{"headers", 0, 0x1000, false, false},
                                      {".text", 0x1000, 0x60000, false, true},
                                      {".rdata", 0x60000, 0x6c000, false, false},
                                      {".data", 0x6c000, 0x4a9000, true, false},
                                      {".rsrc", 0x4a9000, 0x4aa000, false, false},
                                      {".reloc", 0x4aa000, 0x4b4000, false, false},
                                      {".patch", 0x4b4000, 0x4b5000, false, true},
                                      {".add", 0x4b5000, 0x4b6000, true, false}}};
    switch (v) {
    case Volume::Printemps: return printemps;
    case Volume::Ete: return ete;
    case Volume::Automne: return automne;
    case Volume::Hiver: break;
    }
    return hiver;
}

namespace {

// The loader's own bytes in the image: the ImageBase field of the optional header (the load address), each dword a
// base relocation (IMAGE_REL_BASED_HIGHLOW) changes with the load address, and the import address table (the imported
// functions' addresses; Hiver's fan patch also hooks entries there). Read from the player's Script.dll.
std::string loaderOwned(const PeImage& dll, uint32_t rva) {
    const Bytes& b = dll.bytes();
    auto u16 = [&](size_t at) { return at + 2 <= b.size() ? readLE16(&b[at]) : uint16_t{0}; };
    auto u32 = [&](size_t at) { return at + 4 <= b.size() ? readLE32(&b[at]) : 0u; };
    const size_t opt = size_t{u32(0x3c)} + 24;
    if (rva - (opt + 28) < 4) return "the ImageBase field, which the loader sets to the load address";
    const uint32_t iat = u32(opt + 96 + 8 * 12), iatSize = u32(opt + 96 + 8 * 12 + 4);
    if (rva >= iat && rva - iat < iatSize) return "the import address table, which the loader fills";
    const uint32_t relocRva = u32(opt + 96 + 8 * 5), relocSize = u32(opt + 96 + 8 * 5 + 4);
    const std::optional<size_t> start = relocSize ? dll.offsetOf(dll.imageBase() + relocRva) : std::nullopt;
    if (!start) return {};
    for (size_t at = *start; at + 8 <= *start + relocSize && at + 8 <= b.size();) {
        const uint32_t page = u32(at), size = u32(at + 4);
        if (size < 8) break;
        for (size_t e = at + 8; e + 2 <= at + size; e += 2) {
            const uint16_t entry = u16(e);
            if (entry >> 12 == 3 && rva - (page + (entry & 0xfffu)) < 4)
                return "a relocated dword, whose bytes follow the load address";
        }
        at += size;
    }
    return {};
}

// The file's byte at `rva` as the loader maps it: the headers' first SizeOfHeaders bytes; each section's raw data up
// to min(SizeOfRawData, VirtualSize rounded up to the page), zeros after it up to the page. nullopt where the file has
// no section there.
// The bytes between VirtualSize and that end are the file's, not zeros: the NT image loader maps a section's raw data
// in whole sectors up to its page-rounded virtual end (inferred: the operating system's loader, not game code, so no
// binary of the games shows it; Wine's map_image_into_view and ReactOS's loader both copy min(SizeOfRawData,
// page-rounded VirtualSize) bytes, and the PE format zero-fills only past SizeOfRawData). Ete's and Hiver's .rsrc have
// such bytes (VirtualSize 0x1b4, SizeOfRawData 0x200: the linker's padding text).
// The header page past SizeOfHeaders reads as zeros: a separate loader assumption (inferred: Wine's
// map_image_into_view and ReactOS's image section map only SizeOfHeaders bytes of the file into the first page and
// zero the rest; Windows' own loader is unverified).
std::optional<uint8_t> fileByte(const PeImage& dll, uint32_t rva, bool headers) {
    const Bytes& b = dll.bytes();
    if (headers) {
        const size_t opt = (b.size() >= 0x40 ? size_t{readLE32(&b[0x3c])} : 0) + 24;
        const uint32_t sizeOfHeaders = opt + 64 <= b.size() ? readLE32(&b[opt + 60]) : 0;
        return rva < sizeOfHeaders && rva < b.size() ? b[rva] : uint8_t{0};
    }
    for (const PeImage::Section& s : dll.sections()) {
        const uint32_t span = ((s.virtualSize ? s.virtualSize : s.fileSize) + 0xfffu) & ~0xfffu;
        if (rva < s.virtualAddress || rva - s.virtualAddress >= span) continue;
        const uint32_t off = rva - s.virtualAddress;
        if (off < s.fileSize) return size_t{s.fileOffset} + off < b.size() ? b[s.fileOffset + off] : uint8_t{0};
        return uint8_t{0};  // the loader's zero fill
    }
    return std::nullopt;
}

// --- config.json as d3d9.dll's nlohmann::json (3.9+) reads it (fault.hpp FanPatch, step 1) ---------------------

// A parsed document: every value a node of one pool, so that no depth needs recursion (nlohmann's parser keeps an
// explicit stack: any depth parses).
struct JsonDoc {
    enum Type { Null, Object, Array, String, Boolean, Integer, Unsigned, Float };
    struct Node {
        Type type = Null;
        bool boolean = false;
        int64_t integer = 0;
        uint64_t unsignedValue = 0;
        double real = 0;
        std::string text;
        // An object's members, sorted by key as its std::map keeps them, one per key (a repeated key's last value:
        // json_sax_dom_parser::key assigns through operator[]).
        std::vector<std::pair<std::string, size_t>> members;
        std::vector<size_t> items;
    };
    std::vector<Node> nodes;  // nodes[0]: the root

    const Node* member(const Node& object, const std::string& key) const {
        if (object.type != Object) return nullptr;
        const auto it = std::lower_bound(object.members.begin(), object.members.end(), key,
                                         [](const auto& m, const std::string& k) { return m.first < k; });
        return it != object.members.end() && it->first == key ? &nodes[it->second] : nullptr;
    }
    // A new node for `key` in object `parent` (replacing an earlier value of the key).
    size_t newMember(size_t parent, const std::string& key) {
        nodes.emplace_back();
        const size_t n = nodes.size() - 1;
        auto& ms = nodes[parent].members;
        const auto it = std::lower_bound(ms.begin(), ms.end(), key,
                                         [](const auto& m, const std::string& k) { return m.first < k; });
        if (it != ms.end() && it->first == key) it->second = n;
        else ms.insert(it, {key, n});
        return n;
    }
    size_t newItem(size_t parent) {
        nodes.emplace_back();
        nodes[parent].items.push_back(nodes.size() - 1);
        return nodes.size() - 1;
    }
};

// nlohmann::json's lexer and parser (detail::lexer::scan, parser::sax_parse_internal) as operator>> runs them: not
// strict, so nothing after the first complete value is read; comments not skipped (a '/' is an invalid literal).
class JsonReader {
public:
    explicit JsonReader(const std::string& text) : t_(text) {}
    // False with error() where nlohmann throws (parse_error, or out_of_range 406 for a number past double).
    bool parse(JsonDoc& doc) {
        doc.nodes.assign(1, JsonDoc::Node{});
        struct Frame {
            size_t node;
            bool object;
        };
        std::vector<Frame> stack;
        Token tok = scan();
        size_t target = 0;
        for (;;) {
            // `tok` starts the value stored in `target`.
            bool open = false;
            switch (tok.kind) {
            case Kind::BeginObject:
                doc.nodes[target].type = JsonDoc::Object;
                tok = scan();
                if (tok.kind == Kind::EndObject) break;
                stack.push_back({target, true});
                if (!memberStart(tok, doc, target, target)) return false;
                open = true;
                break;
            case Kind::BeginArray:
                doc.nodes[target].type = JsonDoc::Array;
                tok = scan();
                if (tok.kind == Kind::EndArray) break;
                stack.push_back({target, false});
                target = doc.newItem(target);
                open = true;
                break;
            case Kind::String:
                doc.nodes[target].type = JsonDoc::String;
                doc.nodes[target].text = std::move(tok.text);
                break;
            case Kind::True:
                doc.nodes[target].type = JsonDoc::Boolean;
                doc.nodes[target].boolean = true;
                break;
            case Kind::False: doc.nodes[target].type = JsonDoc::Boolean; break;
            case Kind::Null: break;
            case Kind::Integer:
                doc.nodes[target].type = JsonDoc::Integer;
                doc.nodes[target].integer = tok.integer;
                break;
            case Kind::Unsigned:
                doc.nodes[target].type = JsonDoc::Unsigned;
                doc.nodes[target].unsignedValue = tok.unsignedValue;
                break;
            case Kind::Float:
                // parser::sax_parse_internal: a float that is not finite is out_of_range 406.
                if (!std::isfinite(tok.real)) return fail("out_of_range 406: number overflow parsing '" + tok.text + "'");
                doc.nodes[target].type = JsonDoc::Float;
                doc.nodes[target].real = tok.real;
                break;
            case Kind::Error: return fail(tok.text);
            default: return fail("syntax error at byte " + std::to_string(tokenAt_) + ": unexpected token");
            }
            if (open) continue;
            // A complete value: the rest of its containers.
            for (;;) {
                if (stack.empty()) return true;  // not strict: the rest of the text is never read
                const Frame f = stack.back();
                tok = scan();
                if (tok.kind == Kind::ValueSeparator) {
                    tok = scan();
                    if (f.object) {
                        if (!memberStart(tok, doc, f.node, target)) return false;
                    } else {
                        target = doc.newItem(f.node);
                    }
                    break;
                }
                if (tok.kind == (f.object ? Kind::EndObject : Kind::EndArray)) {
                    stack.pop_back();
                    continue;
                }
                if (tok.kind == Kind::Error) return fail(tok.text);
                return fail("syntax error at byte " + std::to_string(tokenAt_) + ": expected ',' or the end of the " +
                            (f.object ? "object" : "array"));
            }
        }
    }
    const std::string& error() const { return error_; }

private:
    enum class Kind {
        BeginObject, EndObject, BeginArray, EndArray, NameSeparator, ValueSeparator, True, False, Null, String,
        Integer, Unsigned, Float, End, Error
    };
    struct Token {
        Kind kind = Kind::Error;
        std::string text;  // a string's value; a number's text; an error's message
        int64_t integer = 0;
        uint64_t unsignedValue = 0;
        double real = 0;
    };

    bool fail(const std::string& why) {
        error_ = why;
        return false;
    }
    // A member's key, the ':' and the first token of its value (in `tok`); `target` its new node.
    bool memberStart(Token& tok, JsonDoc& doc, size_t object, size_t& target) {
        if (tok.kind == Kind::Error) return fail(tok.text);
        if (tok.kind != Kind::String) return fail("syntax error at byte " + std::to_string(tokenAt_) + ": expected a key");
        const std::string key = std::move(tok.text);
        tok = scan();
        if (tok.kind == Kind::Error) return fail(tok.text);
        if (tok.kind != Kind::NameSeparator)
            return fail("syntax error at byte " + std::to_string(tokenAt_) + ": expected ':'");
        tok = scan();
        target = doc.newMember(object, key);
        return true;
    }

    int at(size_t k) const { return k < t_.size() ? static_cast<uint8_t>(t_[k]) : -1; }
    static Token error(const std::string& why) {
        Token t;
        t.text = why;
        return t;
    }
    static Token simple(Kind k) {
        Token t;
        t.kind = k;
        return t;
    }

    Token scan() {
        // lexer::scan: the BOM once, at the first character (skip_bom: EF must be followed by BB BF).
        if (i_ == 0 && !bomDone_) {
            bomDone_ = true;
            if (at(0) == 0xef) {
                if (at(1) != 0xbb || at(2) != 0xbf) return error("invalid BOM; must be 0xEF 0xBB 0xBF if given");
                i_ = 3;
            }
        }
        while (at(i_) == ' ' || at(i_) == '\t' || at(i_) == '\n' || at(i_) == '\r') ++i_;
        tokenAt_ = i_;
        const int c = at(i_);
        switch (c) {
        case '[': ++i_; return simple(Kind::BeginArray);
        case ']': ++i_; return simple(Kind::EndArray);
        case '{': ++i_; return simple(Kind::BeginObject);
        case '}': ++i_; return simple(Kind::EndObject);
        case ':': ++i_; return simple(Kind::NameSeparator);
        case ',': ++i_; return simple(Kind::ValueSeparator);
        case 't': return literal("true", Kind::True);
        case 'f': return literal("false", Kind::False);
        case 'n': return literal("null", Kind::Null);
        case '"': return string();
        case '\0':
        case -1: return simple(Kind::End);  // the end of input (a NUL byte too)
        default:
            if (c == '-' || (c >= '0' && c <= '9')) return number();
            return error("invalid literal at byte " + std::to_string(i_));
        }
    }

    Token literal(const char* word, Kind kind) {
        for (const char* p = word; *p; ++p, ++i_)
            if (at(i_) != static_cast<uint8_t>(*p)) return error("invalid literal at byte " + std::to_string(i_));
        return simple(kind);
    }

    // \u's four hex digits (get_codepoint), or -1.
    int32_t hex4() {
        int32_t v = 0;
        for (int k = 0; k < 4; ++k, ++i_) {
            const int c = at(i_);
            int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else return -1;
            v = v << 4 | d;
        }
        return v;
    }

    Token string() {
        Token t;
        t.kind = Kind::String;
        const auto bad = [&](const std::string& why) {
            return error("invalid string at byte " + std::to_string(i_) + ": " + why);
        };
        // The bytes a lead byte needs after it, and the first one's range (lexer::scan_string's UTF-8 table).
        for (++i_;;) {
            const int c = at(i_++);
            if (c == -1) return bad("missing closing quote");
            if (c == '"') return t;
            if (c < 0x20) return bad("control character must be escaped");
            if (c == '\\') {
                const int e = at(i_++);
                switch (e) {
                case '"': t.text += '"'; break;
                case '\\': t.text += '\\'; break;
                case '/': t.text += '/'; break;
                case 'b': t.text += '\b'; break;
                case 'f': t.text += '\f'; break;
                case 'n': t.text += '\n'; break;
                case 'r': t.text += '\r'; break;
                case 't': t.text += '\t'; break;
                case 'u': {
                    int32_t cp = hex4();
                    if (cp < 0) return bad("'\\u' must be followed by 4 hex digits");
                    if (cp >= 0xd800 && cp <= 0xdbff) {
                        if (at(i_) != '\\' || at(i_ + 1) != 'u')
                            return bad("surrogate U+D800..U+DBFF must be followed by U+DC00..U+DFFF");
                        i_ += 2;
                        const int32_t lo = hex4();
                        if (lo < 0) return bad("'\\u' must be followed by 4 hex digits");
                        if (lo < 0xdc00 || lo > 0xdfff)
                            return bad("surrogate U+D800..U+DBFF must be followed by U+DC00..U+DFFF");
                        cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                    } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                        return bad("surrogate U+DC00..U+DFFF must follow U+D800..U+DBFF");
                    }
                    if (cp < 0x80) {
                        t.text += static_cast<char>(cp);
                    } else if (cp < 0x800) {
                        t.text += static_cast<char>(0xc0 | (cp >> 6));
                        t.text += static_cast<char>(0x80 | (cp & 0x3f));
                    } else if (cp < 0x10000) {
                        t.text += static_cast<char>(0xe0 | (cp >> 12));
                        t.text += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
                        t.text += static_cast<char>(0x80 | (cp & 0x3f));
                    } else {
                        t.text += static_cast<char>(0xf0 | (cp >> 18));
                        t.text += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
                        t.text += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
                        t.text += static_cast<char>(0x80 | (cp & 0x3f));
                    }
                    break;
                }
                default: return bad("forbidden character after backslash");
                }
                continue;
            }
            if (c < 0x80) {
                t.text += static_cast<char>(c);
                continue;
            }
            // UTF-8 (RFC 3629, as the lexer's ranges): the continuation bytes and the first one's range.
            int more = 0, lo = 0x80, hi = 0xbf;
            if (c >= 0xc2 && c <= 0xdf) more = 1;
            else if (c == 0xe0) more = 2, lo = 0xa0;
            else if ((c >= 0xe1 && c <= 0xec) || c == 0xee || c == 0xef) more = 2;
            else if (c == 0xed) more = 2, hi = 0x9f;
            else if (c == 0xf0) more = 3, lo = 0x90;
            else if (c >= 0xf1 && c <= 0xf3) more = 3;
            else if (c == 0xf4) more = 3, hi = 0x8f;
            else return bad("ill-formed UTF-8 byte");
            t.text += static_cast<char>(c);
            for (int k = 0; k < more; ++k) {
                const int b = at(i_++);
                if (b < (k == 0 ? lo : 0x80) || b > (k == 0 ? hi : 0xbf)) return bad("ill-formed UTF-8 byte");
                t.text += static_cast<char>(b);
            }
        }
    }

    // lexer::scan_number: -? (0 | [1-9][0-9]*) (. [0-9]+)? ([eE] [+-]? [0-9]+)?, the first character after it left
    // for the next token. An integer goes through strtoll / strtoull, a float (or an integer past them) strtod.
    Token number() {
        const size_t start = i_;
        const auto digit = [&](size_t k) { return at(k) >= '0' && at(k) <= '9'; };
        bool isFloat = false;
        if (at(i_) == '-') {
            ++i_;
            if (!digit(i_)) return error("invalid number; expected digit after '-'");
        }
        if (at(i_) == '0') {
            ++i_;
        } else {
            while (digit(i_)) ++i_;
        }
        if (at(i_) == '.') {
            isFloat = true;
            ++i_;
            if (!digit(i_)) return error("invalid number; expected digit after '.'");
            while (digit(i_)) ++i_;
        }
        if (at(i_) == 'e' || at(i_) == 'E') {
            isFloat = true;
            ++i_;
            if (at(i_) == '+' || at(i_) == '-') {
                ++i_;
                if (!digit(i_)) return error("invalid number; expected digit after exponent sign");
            } else if (!digit(i_)) {
                return error("invalid number; expected '+', '-', or digit after exponent");
            }
            while (digit(i_)) ++i_;
        }
        Token t;
        t.text = t_.substr(start, i_ - start);
        if (!isFloat) {
            errno = 0;
            if (t.text[0] == '-') {
                const long long v = std::strtoll(t.text.c_str(), nullptr, 10);
                if (errno == 0) {
                    t.kind = Kind::Integer;
                    t.integer = v;
                    return t;
                }
            } else {
                const unsigned long long v = std::strtoull(t.text.c_str(), nullptr, 10);
                if (errno == 0) {
                    t.kind = Kind::Unsigned;
                    t.unsignedValue = v;
                    return t;
                }
            }
        }
        // strtod with the locale's decimal point, as the lexer puts it in.
        std::string s = t.text;
        if (const char* dp = std::localeconv()->decimal_point; dp && *dp && *dp != '.')
            std::replace(s.begin(), s.end(), '.', *dp);
        t.kind = Kind::Float;
        t.real = std::strtod(s.c_str(), nullptr);
        return t;
    }

    const std::string& t_;
    size_t i_ = 0, tokenAt_ = 0;
    bool bomDone_ = false;
    std::string error_;
};

std::string hex32(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%08x", v);
    return b;
}

// What nlohmann throws at injection, uncaught: the start ends (A).
struct InjectionEnds {
    std::string why;
};

// json::value(json_pointer, bool) (FUN_10022c70) over word tokens (none of them an array index): a root that is no
// object is type_error 306; along the path, an object without the key or a value that is no container is
// out_of_range 403 / 404, the only exception value() catches (EH 0x1003c154: nlohmann out_of_range): the default;
// an array is parse_error 109 (array_index: "is not a number"), not caught; the value found must be a boolean
// (type_error 302).
bool pointerBool(const JsonDoc& doc, const JsonDoc::Node& from, const std::vector<std::string>& tokens, bool fallback,
                 const std::string& what) {
    if (from.type != JsonDoc::Object) throw InjectionEnds{what + ": type_error 306, value() on a JSON value that is no object"};
    const JsonDoc::Node* n = &from;
    for (const std::string& token : tokens) {
        if (n->type == JsonDoc::Array)
            throw InjectionEnds{what + ": parse_error 109, array index '" + token + "' is not a number"};
        n = doc.member(*n, token);
        if (!n) return fallback;
    }
    if (n->type != JsonDoc::Boolean) throw InjectionEnds{what + ": type_error 302, type must be boolean"};
    return n->boolean;
}

// json::value(key, default) on an object (FUN_100166c0 for a boolean, FUN_10006440 for a string): the default when the
// key is absent, else the value, which must be of the default's type (type_error 302).
bool memberBool(const JsonDoc& doc, const JsonDoc::Node& object, const std::string& key, const std::string& what) {
    const JsonDoc::Node* n = doc.member(object, key);
    if (!n) return false;
    if (n->type != JsonDoc::Boolean) throw InjectionEnds{what + ": type_error 302, \"" + key + "\" must be boolean"};
    return n->boolean;
}
std::string memberString(const JsonDoc& doc, const JsonDoc::Node& object, const std::string& key, const std::string& what) {
    const JsonDoc::Node* n = doc.member(object, key);
    if (!n) return {};
    if (n->type != JsonDoc::String) throw InjectionEnds{what + ": type_error 302, \"" + key + "\" must be a string"};
    return n->text;
}

// json_pointer::contains then at() over word tokens: the node, or nullptr (an array or a value that is no container
// on the path, or a missing key: contains is false).
const JsonDoc::Node* pointerAt(const JsonDoc& doc, const JsonDoc::Node& from, const std::vector<std::string>& tokens) {
    const JsonDoc::Node* n = &from;
    for (const std::string& token : tokens) {
        n = doc.member(*n, token);
        if (!n) return nullptr;
    }
    return n;
}

// A C string's text (the Windows calls get c_str(): it ends at the first NUL).
std::string cString(const std::string& s) { return s.substr(0, s.find('\0')); }

// strtoul as the UCRT's parse_integer runs it for a 32-bit unsigned long (inferred: the UCRT's source; the old CRT's
// strtoxl the same): white space, a sign, for base 16 a "0x" / "0X" prefix, the digits of the base; no digit: nothing
// read; past 0xffffffff: ERANGE; '-' negates mod 2^32. d3d9.dll imports it from api-ms-win-crt-convert-l1-1-0.dll,
// the player's system ucrtbase, which Windows Update services: the source read is one version. The one form whose
// reading rests on how parse_integer treats the prefix, "0x" with no hex digit after it (that source: nothing read;
// a C library that takes the '0' as the number reads 0), is `prefixOnly` (B for the caller).
struct Strtoul {
    bool read = false, range = false, prefixOnly = false;
    uint32_t value = 0;
};
Strtoul ucrtStrtoul(const std::string& text, int base) {
    const std::string s = cString(text);
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || (s[i] >= '\t' && s[i] <= '\r'))) ++i;
    bool negative = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) negative = s[i++] == '-';
    Strtoul r;
    if (base == 16 && i + 1 < s.size() && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
        i += 2;
        r.prefixOnly = true;  // until a digit follows
    }
    uint64_t v = 0;
    for (; i < s.size(); ++i) {
        const char c = s[i];
        int d = 99;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
        if (d >= base) break;
        r.read = true;
        r.prefixOnly = false;
        v = v * base + d;
        if (v > 0xffffffffu) r.range = true, v = 0xffffffffu;
    }
    if (!r.read) return r;
    r.value = r.range ? 0xffffffffu : static_cast<uint32_t>(negative ? 0u - v : v);
    return r;
}

// A memory_patcher key as FUN_1002a280 reads it: the number first (std::stoul's checks: nothing read is
// invalid_argument, ERANGE out_of_range, neither caught: InjectionEnds), then the module before the last '+'.
struct PatchKey {
    uint32_t number = 0;
    bool module = false;     // a '+': `name` + number; else number is the address
    std::string name;        // the module name as GetModuleHandleA gets it
    std::string unsettled;   // B: the number's reading is the system ucrtbase's (Strtoul::prefixOnly)
};
PatchKey patchKey(const std::string& key) {
    const bool hex = !key.empty() && (key.back() == 'h' || key.back() == 'H');
    const size_t plus = key.rfind('+');
    const size_t start = plus == std::string::npos ? 0 : plus + 1;
    const std::string number = key.substr(start, key.size() - (hex ? 1 : 0) - start);
    const Strtoul n = ucrtStrtoul(number, hex ? 16 : 10);
    const std::string what = "memory_patcher's key \"" + key + "\" (FUN_1002a280)";
    if (n.prefixOnly) {
        PatchKey k;
        k.unsettled = what + " is \"0x\" with no hex digit after it (B: the UCRT source read finds no number, "
                      "std::stoul's invalid_argument, uncaught; whether the player's ucrtbase does the same, or reads "
                      "the '0', is that system's)";
        return k;
    }
    if (!n.read) throw InjectionEnds{what + ": std::stoul finds no number (invalid_argument, 0x1002a3b8)"};
    if (n.range) throw InjectionEnds{what + ": the number is past 0xffffffff (strtoul's ERANGE: out_of_range, 0x1002a3cb)"};
    PatchKey k;
    k.number = n.value;
    if (plus != std::string::npos) {
        k.module = true;
        k.name = cString(key.substr(0, plus));
    }
    return k;
}

// A patch value's bytes as FUN_1001e500 reads them (0x1001e7c0..0x1001e8a6), when its length % 3 == 2; nullopt when a
// pair or a separator is malformed.
std::optional<Bytes> patchBytes(const std::string& text) {
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    Bytes out;
    for (size_t k = 0; k < text.size(); k += 3) {
        const char sep = k + 2 < text.size() ? text[k + 2] : '\0';
        const int hi = nibble(text[k]), lo = nibble(text[k + 1]);
        if ((sep != '\0' && sep != ' ') || hi < 0 || lo < 0) return std::nullopt;
        out.push_back(static_cast<uint8_t>(hi << 4 | lo));
    }
    return out;
}

bool asciiOnly(const std::string& s) {
    return std::all_of(s.begin(), s.end(), [](char c) { return static_cast<uint8_t>(c) < 0x80; });
}

// Whether the player's d3d9.dll is the GOG release's injector build (fault.hpp FanPatch), read from the file itself:
// its size (278528 bytes), a PE32 at 0x10000000 with TimeDateStamp 0x6295523b, and its own strings at their
// addresses ("[injector]" 0x10037b68, the log prefix pushed at 0x10023bb6; "Universal Injector" 0x10037c80, the
// message boxes' caption pushed by FUN_100247a0). Empty when it is; else what the file is, for the note.
std::string notTheInjector(const Bytes& b) {
    constexpr size_t kSize = 278528;
    constexpr uint32_t kStamp = 0x6295523b;
    const std::string_view name = "Universal Injector";
    const bool named = std::search(b.begin(), b.end(), name.begin(), name.end()) != b.end();
    const std::optional<PeImage> pe = PeImage::parse(b);
    if (pe && b.size() == kSize && pe->timestamp() == kStamp && pe->imageBase() == 0x10000000u &&
        pe->asciiAt(0x10037b68) == "[injector]" && pe->asciiAt(0x10037c80) == name)
        return {};
    char what[96];
    if (pe) std::snprintf(what, sizeof what, "%zu bytes, TimeDateStamp 0x%08x", b.size(), pe->timestamp());
    else std::snprintf(what, sizeof what, "%zu bytes, no PE32 file", b.size());
    return std::string(what) + (named ? ", another build of the Universal Injector" : "");
}

// The note for a Hiver whose PC does not run the fan patch's text features (fault.hpp FanPatch::notes): Nyanroid
// keys that text handling to Hiver's Script.dll (the game as installed, by the brief's choice), while the fonts and
// the memory patches in Script.dll's image follow the d3d9.dll found.
std::string textHandlingNote(const std::string& why) {
    return why + ": Nyanroid still runs the installed fan patch's text handling, keyed to Hiver's Script.dll (op 00's "
                 "length from the TextCommand detour, the AppendTextA and page spinner detours, the DrawLayerXY detour "
                 "(Himorogi 0x10005bd0 -> d3d9 FUN_1001dcf0: the message and name layers' positions), and the text "
                 "values the installed memory_patcher writes, such as the ADV loop's line step 0x20), which the PC runs "
                 "only through the fan patch's flowers_engine_fixes and memory_patcher; only the fonts (font_manager, "
                 "character_substitution) and the memory patches in Script.dll's image follow the d3d9.dll found (the "
                 "game as installed: not the PC's text handling here, a note, no stop)";
}

// The page protections of Script.dll's image as memory_patcher leaves them (fault.hpp DllLayout::sections).
struct PageProtection {
    bool write = false, exec = false;
    std::string by;  // the patch whose restore set it ("": the section's own)
};

}  // namespace

FanPatch readFanPatch(const GameFiles& files, Volume v) {
    FanPatch fp;
    if (v != Volume::Hiver) return fp;
    auto injector = files.folder().open("d3d9.dll");
    if (!injector) {
        // The system's d3d9.dll: nothing injected (exact). The text handling stays the installed fan patch's
        // (textHandlingNote). A note, no stop.
        fp.notes.push_back(textHandlingNote("the game's folder has no d3d9.dll, so the system's loads and nothing is "
                                            "injected: none of the fan patch's features is made"));
        return fp;
    }
    if (const std::string other = notTheInjector(injector->readAll()); !other.empty()) {
        // Not the build every address here is read from: the PC loads it as the game's Direct3D 9 library, whose own
        // behaviour is the DLL's (D). Nyanroid applies none of the fan patch's fonts or memory patches for it, but its
        // text handling stays the installed fan patch's (textHandlingNote). A note, no stop.
        fp.notes.push_back(textHandlingNote("the game's d3d9.dll is not the GOG release's fan patch (" + other +
                                            "; the fan patch is 278528 bytes, TimeDateStamp 0x6295523b), so none of "
                                            "its fonts or memory patches are applied, and what this DLL does itself "
                                            "is not modelled (D)"));
        return fp;
    }
    fp.present = true;
    auto cfg = files.folder().open("config.json");
    if (!cfg) {
        fp.unsettled.push_back("the fan patch's d3d9.dll finds no config.json in its own folder, the game's "
                               "(FUN_1002a6c0); it looks in each folder above it too (FUN_1000dae0) and ends the "
                               "process when none has one (\"Failed to open config file\", FUN_1002a7a0) (B: folders "
                               "outside the game's)");
        return fp;
    }
    const Bytes raw = cfg->readAll();
    std::string text(raw.begin(), raw.end());
    // The ifstream is opened in text mode (_Fiopen mode 1: in, not binary): the CRT ends the text at a Ctrl+Z.
    if (const size_t z = text.find('\x1a'); z != std::string::npos) text.resize(z);
    const DllLayout& d = dllLayout(v);
    try {
        JsonDoc doc;
        JsonReader reader(text);
        if (!reader.parse(doc))
            throw InjectionEnds{"config.json is not JSON as the fan patch's nlohmann::json reads it (" + reader.error() +
                                "): \"Failed to parse config file\" (0x1000e1de) or an uncaught throw"};
        const JsonDoc::Node& root = doc.nodes[0];
        // 4. The original library (FUN_100247a0): "/real_library_location" (contains, then at(); only a string is
        // taken), else the system folder's d3d9.dll, which loads (exact). The player's path: B.
        auto originalLibrary = [&] {
            const JsonDoc::Node* r = doc.member(root, "real_library_location");
            if (r && r->type == JsonDoc::String && !r->text.empty())
                fp.unsettled.push_back("config.json's \"real_library_location\" names the library the fan patch "
                                       "loads as the original d3d9.dll (FUN_100247a0: LoadLibraryA; NULL: \"Unable to "
                                       "locate original library\" and ExitProcess(1)) (B: whether it loads, and what "
                                       "it is, are the player's system's)");
        };
        // 2. "/injector/enable", default true; false: only the original library (0x10023b79).
        if (!pointerBool(doc, root, {"injector", "enable"}, true, "\"/injector/enable\" (0x10023b59)")) {
            fp.enableFalse = true;
            originalLibrary();
            fp.notes.push_back(textHandlingNote("config.json's \"/injector/enable\" is false, so the fan patch makes "
                                                "no feature (0x10023b79): none of its fonts or memory patches are "
                                                "applied"));
            return fp;
        }
        fp.injected = true;
        // 3. allocate_console: a boolean, or an object's "enable" (0x10003210); a console only.
        if (const JsonDoc::Node* ac = doc.member(root, "allocate_console"); ac && ac->type == JsonDoc::Object)
            memberBool(doc, *ac, "enable", "allocate_console (0x10003210)");
        // load_modules: whether plugin/Script.dll is in memory for GetModuleHandleA. LoadLibraryA with a relative path
        // looks in the exe's folder first (inferred: LoadLibrary's search order); another spelling naming a Script is
        // the OS's to resolve.
        enum class Loaded { No, Yes, Unsettled } script = Loaded::No;
        if (const JsonDoc::Node* lm = pointerAt(doc, root, {"injector", "load_modules"}); lm && lm->type == JsonDoc::Array) {
            for (size_t item : lm->items) {
                const JsonDoc::Node& e = doc.nodes[item];
                if (e.type != JsonDoc::String) continue;
                std::string name = toLowerAscii(cString(e.text));
                std::replace(name.begin(), name.end(), '/', '\\');
                if (name == "plugin\\script.dll" || name == "plugin\\script") script = Loaded::Yes;
                else if (name.find("script") != std::string::npos && script == Loaded::No) script = Loaded::Unsettled;
            }
        }
        const std::string unsettledLoad =
            "whether a load_modules entry naming a Script loads the game's plugin/Script.dll is the OS loader's";
        // 4. The original library (0x1002401a), after the modules.
        originalLibrary();
        // 5. The features, in the injector's order.
        auto made = [&](const char* name) -> const JsonDoc::Node* {
            const JsonDoc::Node* f = doc.member(root, name);
            if (!f || f->type != JsonDoc::Object) return nullptr;
            if (!memberBool(doc, *f, "enable", std::string(name) + "'s \"enable\" (FUN_1002a7c0)")) return nullptr;
            fp.features.push_back(name);
            return f;
        };
        auto notModelled = [&](const char* name) {
            fp.unsettled.push_back(std::string("the fan patch's ") + name + " is made (C: Nyanroid does not model it)");
        };
        if (made("start_suspended")) notModelled("start_suspended");
        if (const JsonDoc::Node* f = made("character_substitution")) {
            fp.substitution = true;
            fp.sourceCharacters = memberString(doc, *f, "source_characters", "character_substitution (FUN_10005ef0)");
            fp.targetCharacters = memberString(doc, *f, "target_characters", "character_substitution (FUN_10005ef0)");
        }
        if (made("flowers_engine_fixes")) {
            fp.engineFixes = true;
            if (script == Loaded::No)
                throw InjectionEnds{"flowers_engine_fixes hooks Script.dll, which no load_modules entry loaded: "
                                    "GetModuleHandleA gives NULL (0x1001dda6) and Detours reads NULL + 0x88f0, an "
                                    "access violation"};
            if (script == Loaded::Unsettled)
                fp.unsettled.push_back("flowers_engine_fixes hooks Script.dll (B: " + unsettledLoad + ")");
            // The three Detours sites in Script.dll (RVAs) and the end of the instructions each trampoline took (each
            // in one page, whose protection Detours' commit puts back). The fourth, Himorogi's DrawLayerXY
            // (0x10005bd0), is not in Script.dll's image: Nyanroid holds no Himorogi memory (drawTextXY).
            static constexpr struct {
                uint32_t site, end;
                const char* name;
            } hooks[] = {{0x88f0, 0x88f7, "AppendTextA"},
                         {0x252e0, 0x252e7, "the page spinner"},
                         {0x1efd0, 0x1efd5, "TextCommand"}};
            for (const auto& h : hooks) {
                const std::string by = std::string("the fan patch's Detours jump on ") + h.name + " (flowers_engine_fixes)";
                fp.image.bytes[h.site] = {uint8_t{0xe9}, by};
                for (uint32_t k = 1; k < 5; ++k) fp.image.bytes[h.site + k] = {std::nullopt, by + ", its rel32 to d3d9.dll"};
                for (uint32_t at = h.site + 5; at < h.end; ++at) fp.image.bytes[at] = {uint8_t{0xcc}, by + ", its INT3 fill"};
            }
        }
        if (made("tunnel_decoder")) notModelled("tunnel_decoder");
        if (made("file_monitor")) notModelled("file_monitor");
        if (const JsonDoc::Node* f = made("font_manager")) {
            // FUN_10021630: resource_files (AddFontResourceExA, no throw), then the two switches (default false).
            const std::string what = "font_manager (FUN_10021630)";
            pointerBool(doc, *f, {"spoof_enumeration", "enable"}, false, what + "'s \"/spoof_enumeration/enable\"");
            // (EnumFontFamiliesEx hooks: no other module of the game calls it.)
            if (pointerBool(doc, *f, {"spoof_creation", "enable"}, false, what + "'s \"/spoof_creation/enable\"")) {
                fp.spoofCreation = true;
                // A number (integer, unsigned or float) as get<int>, then a byte; a string.
                if (const JsonDoc::Node* cs = pointerAt(doc, *f, {"spoof_creation", "override_charset"})) {
                    if (cs->type == JsonDoc::Integer) fp.overrideCharset = static_cast<uint8_t>(cs->integer);
                    else if (cs->type == JsonDoc::Unsigned) fp.overrideCharset = static_cast<uint8_t>(cs->unsignedValue);
                    else if (cs->type == JsonDoc::Float)
                        fp.overrideCharset = static_cast<uint8_t>(  // CVTTSD2SI: 0x80000000 out of range
                            cs->real > -2147483649.0 && cs->real < 2147483648.0 ? static_cast<int32_t>(cs->real) : INT32_MIN);
                }
                if (const JsonDoc::Node* face = pointerAt(doc, *f, {"spoof_creation", "override_face"});
                    face && face->type == JsonDoc::String)
                    fp.overrideFace = face->text;
            }
        }
        bool patcherMade = false;
        if (const JsonDoc::Node* f = made("memory_patcher")) {
            patcherMade = true;
            const JsonDoc::Node* patches = doc.member(*f, "patches");
            // No "patches": a warning; not an object: "expected object". Nothing written either way.
            struct Pending {
                std::string key;
                PatchKey where;
                Bytes bytes;
            };
            std::vector<Pending> pending;
            if (patches && patches->type == JsonDoc::Object) {
                for (const auto& [key, item] : patches->members) {
                    const PatchKey k = patchKey(key);
                    if (!k.unsettled.empty()) {
                        // B, and not followed further: under the source read the start ends here (an A later ends
                        // it either way, so one still wins).
                        fp.unsettled.push_back(k.unsettled);
                        continue;
                    }
                    // The module (GetModuleHandleA, 0x1002a424): Script.dll by its name or without ".dll", without
                    // case; NULL when nothing loaded it: the key skipped.
                    if (k.module) {
                        const std::string m = toLowerAscii(k.name);
                        if ((m == "script.dll" || m == "script") && script == Loaded::No) continue;
                    } else if (k.number == 0) {
                        continue;  // an address of 0 (0x1001e6e4)
                    }
                    const JsonDoc::Node& val = doc.nodes[item];
                    if (val.type != JsonDoc::String) continue;          // "expected string"
                    if (val.text.empty() || val.text.size() % 3 != 2) continue;  // "empty patch", "malformed patch bytes"
                    std::optional<Bytes> bytes = patchBytes(val.text);
                    if (!bytes) {
                        fp.unsettled.push_back("memory_patcher's patch \"" + key + "\" is malformed: its block and the "
                                               "block + " + std::to_string((val.text.size() + 1) / 3) + " are freed "
                                               "(0x1001e8db..0x1001e8ec), the second an interior pointer (B: heap "
                                               "corruption, which Windows may end the process for)");
                        continue;
                    }
                    pending.push_back({key, k, std::move(*bytes)});
                }
            }
            // Script.dll's pages as the loader protects them (DllLayout::sections), then as the patches leave them.
            std::vector<PageProtection> pages(d.imageSize >> 12);
            auto sectionAt = [&](uint32_t rva) -> const DllSection& {
                return *std::find_if(d.sections.begin(), d.sections.end(),
                                     [&](const DllSection& s) { return rva >= s.start && rva < s.end; });
            };
            for (const DllSection& s : d.sections)
                for (uint32_t pg = s.start >> 12; pg < s.end >> 12; ++pg) pages[pg] = {s.writable, s.executable, ""};
            // The writes, in order (0x1001e9df..0x1001ea13: VirtualProtect(PAGE_READWRITE), memcpy of the old bytes
            // out, then the new in, VirtualProtect(old)).
            for (const Pending& p : pending) {
                const std::string what = "memory_patcher's patch \"" + p.key + "\"";
                const uint32_t n = static_cast<uint32_t>(p.bytes.size());
                if (!p.where.module) {
                    // An absolute address: the user space is 0x10000..0x7ffeffff (fault.hpp kUserLow / kUserEnd).
                    for (uint32_t i = 0; i < n; ++i) {
                        const uint32_t a = p.where.number + i;
                        if (a < kUserLow || a >= kUserEnd)
                            throw InjectionEnds{what + " copies at " + hex32(a) + ", never mapped: an access violation"};
                    }
                    fp.unsettled.push_back(what + " writes at the absolute address " + hex32(p.where.number) +
                                           " (B: what lies there depends on the process's layout)");
                    continue;
                }
                const std::string m = toLowerAscii(p.where.name);
                if (m != "script.dll" && m != "script") {
                    // Another module: FLOWERS.exe and Himorogi.dll are in memory at injection (C: Nyanroid holds no
                    // module's memory but Script.dll's); any other name is the OS's to resolve (B).
                    if (asciiOnly(m) && (m == "flowers.exe" || m == "himorogi.dll" || m == "himorogi"))
                        fp.unsettled.push_back(what + " writes into " + p.where.name + " (C: Nyanroid does not hold "
                                               "that module's memory)");
                    else
                        fp.unsettled.push_back(what + " names the module \"" + p.where.name + "\" (B: whether the OS "
                                               "has such a module in memory, and what lies at its offset, are not "
                                               "settled)");
                    continue;
                }
                if (script == Loaded::Unsettled) {
                    fp.unsettled.push_back(what + " writes into Script.dll (B: " + unsettledLoad + ")");
                    continue;
                }
                // Script.dll + offset, mod 2^32 (the module base is ASLR's: DllCharacteristics 0x140).
                const uint32_t off = p.where.number;
                // The address is 0 for a base of -offset: the key is skipped there (0x1001e6e4), so no placement
                // proves a fault.
                const uint32_t zeroBase = 0u - off;
                const bool zeroSkip =
                    off != 0 && (zeroBase & 0xffffu) == 0 && zeroBase >= kUserLow && zeroBase <= kUserEnd - d.imageSize;
                bool inside = false, outside = false, data = false;
                std::optional<uint32_t> noAccess, readOnly;  // the first such byte
                for (uint32_t i = 0; i < n; ++i) {
                    const uint32_t rva = off + i;
                    if (rva < d.imageSize) {
                        inside = true;
                        if (rva >= d.dataBegin && rva < d.dataEnd) data = true;
                        if (!pages[rva >> 12].write && !readOnly) readOnly = rva;
                    } else {
                        outside = true;
                        if (!noAccess && noAccessWherever(d.imageSize, rva)) noAccess = rva;
                    }
                }
                if (!zeroSkip && noAccess)
                    throw InjectionEnds{what + " copies at Script.dll + " + hex32(*noAccess) + ", no-access wherever "
                                        "Script.dll is loaded: an access violation"};
                // Across an edge of the image VirtualProtect fails (its range must lie in one allocation: inferred, the
                // documentation; Wine's find_view the same), so the copy meets the image's protections as they are.
                // The edge: its end, or its start when the first byte lies outside (the offset wraps through 2^32).
                if (!zeroSkip && inside && outside && readOnly)
                    throw InjectionEnds{what + " crosses the " + (off >= d.imageSize ? "start" : "end") +
                                        " of Script.dll's image, so VirtualProtect fails "
                                        "(0x1001e9df) and the copy writes Script.dll + " + hex32(*readOnly) + " (" +
                                        sectionAt(*readOnly).name + "), which is read-only: an access violation"};
                if (outside || zeroSkip) {
                    fp.unsettled.push_back(what + " reaches past Script.dll's image (B: memory the binaries do not "
                                           "settle; the copy may fault)");
                    continue;
                }
                // Inside the image: written, and every page after the first takes the first one's protection.
                const PageProtection first = pages[off >> 12];
                for (uint32_t pg = (off >> 12) + 1; pg <= (off + n - 1) >> 12; ++pg) pages[pg] = {first.write, first.exec, p.key};
                if (data) {
                    fp.unsettled.push_back(what + " writes into Script.dll's .data (C: Nyanroid keeps the globals "
                                           "apart, not as memory)");
                    continue;
                }
                for (uint32_t i = 0; i < n; ++i)
                    fp.image.bytes[off + i] = {p.bytes[i], "the fan patch's memory patch \"" + p.key + "\""};
            }
            // The pages left without what their section needs: code no longer executable (FLOWERS.exe is NX_COMPAT,
            // DllCharacteristics 0x8140: DEP, unless the player's system turns it off), globals no longer writable.
            // The first call or store there faults; when the game makes it is not modelled (B).
            for (uint32_t pg = 0; pg < pages.size();) {
                const DllSection& s = sectionAt(pg << 12);
                const bool lostExec = s.executable && !pages[pg].exec, lostWrite = s.writable && !pages[pg].write;
                if (!lostExec && !lostWrite) {
                    ++pg;
                    continue;
                }
                uint32_t end = pg + 1;
                while (end < pages.size() && end << 12 < s.end && pages[end].exec == pages[pg].exec &&
                       pages[end].write == pages[pg].write && pages[end].by == pages[pg].by)
                    ++end;
                const char* now = pages[pg].exec ? (pages[pg].write ? "execute-read-write" : "execute-read")
                                                 : (pages[pg].write ? "read-write" : "read-only");
                fp.unsettled.push_back(
                    "memory_patcher's patch \"" + pages[pg].by + "\" leaves Script.dll + " + hex32(pg << 12) + ".." +
                    hex32((end << 12) - 1) + " (" + s.name + ") " + now + ", its first page's protection " +
                    "(VirtualProtect's restore, 0x1001ea13): " +
                    (lostExec ? "the PC's first call there faults (B: when the game first runs that code, and the "
                                "system's DEP policy, are not settled)"
                              : "the PC's first store there faults (B: whether and when the game stores there is "
                                "not modelled)"));
                pg = end;
            }
        }
        if (made("play_timer")) notModelled("play_timer");
        // The text features the installed config makes, when this one does not (textHandlingNote).
        if (!fp.engineFixes)
            fp.notes.push_back(textHandlingNote("the fan patch's flowers_engine_fixes is not made (FUN_1001dd70 "
                                                "never runs): its AppendTextA, page spinner and TextCommand detours "
                                                "are not in the PC's Script.dll, nor its DrawLayerXY detour in "
                                                "Himorogi.dll"));
        // The installed text values: keyed to whether their bytes are in the PC's Script.dll after the writes (the
        // fan patch's byte where it wrote one, else the file's as the loader maps it), not to whether
        // memory_patcher is made.
        std::string missing;
        for (const InstalledPatch& p : installedTextPatches()) {
            bool lands = true;
            for (uint32_t i = 0; i < p.bytes.size() && lands; ++i)
                lands = placeInImage(files, v, p.rva + i, fp.image).value == std::optional<uint8_t>(p.bytes[i]);
            if (!lands) missing += (missing.empty() ? "" : ", ") + hex32(p.rva);
        }
        // A start that is not settled (B at injection) gets no such note: whether those bytes land is then not
        // settled either, and the error and state 6 come before the first frame.
        if (!missing.empty() && fp.unsettled.empty())
            fp.notes.push_back(textHandlingNote(
                std::string(patcherMade ? "the fan patch's memory_patcher does not leave"
                                        : "the fan patch's memory_patcher is not made (FUN_1001e500 never runs), so "
                                          "the PC's Script.dll does not hold") +
                " the installed memory patches' bytes at Script.dll + " + missing +
                " (the file's, or other bytes, there instead)"));
    } catch (const InjectionEnds& e) {
        FanPatch ends;
        ends.present = true;
        ends.ends = e.why;
        return ends;
    }
    return fp;
}

const std::vector<InstalledPatch>& installedTextPatches() {
    // Data: the GOG release's config.json "memory_patcher" (natives_fanpatch.cpp's rows).
    static const std::vector<InstalledPatch> patches = {
        {0x29085, {0xbe, 0x20, 0x00, 0x00, 0x00}},  // MOV ESI,0x20: the ADV loop's draw-all pass
        {0x29121, {0xbe, 0x20, 0x00, 0x00, 0x00}},  // ... after a ruby
        {0x292c3, {0xbe, 0x20, 0x00, 0x00, 0x00}},  // the per-step pass
        {0x292f4, {0xbe, 0x20, 0x00, 0x00, 0x00}},  // ... after a ruby
        {0x29b1, {0xc7, 0x86, 0xd4, 0x01, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00}},  // the backlog's text start y
        {0x2b2b, {0x83, 0x86, 0xd4, 0x01, 0x00, 0x00, 0x20}},                    // the backlog's row step
        {0x1c1f6, {0x6a, 0x30}},  // the name layer's height
        {0x279e6, {0x6a, 0x20}},  // the option layers' height
        {0x2ea34, {0x6a, 0x20}},  // ... FUN_1002e950's rebuild of them
    };
    return patches;
}

namespace {
ImagePlace placeIn(const GameFiles& files, Volume v, uint32_t rva, const FanPatchImage& patch, bool data) {
    ImagePlace place;
    const DllLayout& d = dllLayout(v);
    if (rva >= d.imageSize) return place;
    const auto it = std::find_if(d.sections.begin(), d.sections.end(),
                                 [&](const DllSection& s) { return rva >= s.start && rva < s.end; });
    if (it == d.sections.end()) return place;
    place.section = it->name;
    place.kind = it->writable ? ImagePlace::Writable : ImagePlace::ReadOnly;
    // .data's bytes are globals the run changes: the caller's (Game::readDllByte reads the ones Nyanroid keeps).
    if (place.section == ".data" && !data) return place;
    const std::optional<PeImage>& dll = files.scriptDll();
    if (!dll) {
        place.unsettled = "Script.dll could not be read";
        return place;
    }
    // Hiver's fan patch writes after the loader (at injection, fault.hpp FanPatch): its byte where it wrote one (C, exact:
    // read from the player's config.json), unsettled where it follows the load addresses (the hooks' rel32: B).
    if (const auto it = patch.bytes.find(rva); it != patch.bytes.end()) {
        if (it->second.value) place.value = it->second.value;
        else place.unsettled = it->second.by + ", which follows the load addresses";
        return place;
    }
    if (std::string loader = loaderOwned(*dll, rva); !loader.empty()) {
        place.unsettled = std::move(loader);
        return place;
    }
    place.value = fileByte(*dll, rva, place.section == "headers");
    if (!place.value) place.unsettled = "a part of the image the file's sections do not cover";
    return place;
}
}  // namespace

ImagePlace placeInImage(const GameFiles& files, Volume v, uint32_t rva, const FanPatchImage& patch) {
    return placeIn(files, v, rva, patch, false);
}

ImagePlace placeInData(const GameFiles& files, Volume v, uint32_t rva, const FanPatchImage& patch) {
    return placeIn(files, v, rva, patch, true);
}

}  // namespace nyan::ig
