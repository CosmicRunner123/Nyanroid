// D3D9Font.dll's text layer (InstantiationLayer 0x10001030; the same code in all four builds apart from the
// localiser's edits) and the GDI calls it makes (CreateFontW, GetTextMetricsW, GetGlyphOutlineW with
// GGO_GRAY8_BITMAP), emulated on the TrueType face: stb_truetype reads the tables, and a scan converter of
// Nyanroid's own makes the glyph bitmaps. Private notes innocentgrey-trace/draw-font.md and
// draw-text-layout.md. Addresses are D3D9Font.dll's (the same in all four builds) unless a module is named.
//
// GDI's rasteriser lives in win32k / fontdrvhost, which Nyanroid has not read, so its side is inferred
// from the font and labelled: the metrics and advances follow TrueType's 26.6 arithmetic exactly (inferred
// rules, values exact), the black box and the grey levels are fitted.

#include "nyan/ig/font.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/common/sjis.hpp"
#include "nyan/ig/fault.hpp"

// stb_truetype, private to this file (the renderer and the Diesel core link their own copies).
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#pragma GCC diagnostic pop

namespace nyan::ig {

struct FontFace::Impl {
    // What one GetGlyphOutlineW(GGO_GRAY8_BITMAP) gives for a character: GLYPHMETRICS, the return value
    // and the bitmap it writes.
    struct Glyph {
        int boxX = 1, boxY = 1;          // gmBlackBoxX / gmBlackBoxY
        int originX = 0, originY = 0;    // gmptGlyphOrigin (y up, from the baseline)
        int cellIncX = 0, cellIncY = 0;  // gmCellIncX / gmCellIncY
        uint32_t size = 0;               // the return value: pitch * boxY, 0 for an empty glyph
        std::vector<uint8_t> bits;       // `size` bytes: levels 0..64, rows top-down, each DWORD-aligned
    };
    // TEXTMETRICW's fields D3D9Font reads (Font+0x10 / +0x14 / +0x18).
    struct Metrics {
        int height = 0, ascent = 0, descent = 0;
    };

    std::shared_ptr<const Bytes> data;
    stbtt_fontinfo info{};
    int unitsPerEm = 0;
    int winAscent = 0, winDescent = 0;
    bool glyf = false;                // TrueType outlines (else CFF, through stb)
    std::vector<std::u32string> keys; // the names GDI may be asked for, case-folded
    std::mutex mutex;
    std::unordered_map<uint64_t, std::shared_ptr<const Glyph>> glyphs;  // (ppem, vertical, glyph index)

    int ppemFor(int32_t lfHeight) const;
    Metrics metrics(int ppem) const;
    std::shared_ptr<const Glyph> glyph(int ppem, bool vertical, char16_t unit);
};

namespace {

uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
int16_t s16(const uint8_t* p) { return static_cast<int16_t>(be16(p)); }
uint32_t be32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3];
}
double f2dot14(const uint8_t* p) { return s16(p) / 16384.0; }

int64_t floorDiv(int64_t a, int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

// ---- names ----

void appendUtf8(std::string& out, uint32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xc0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xe0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (c & 0x3f));
    } else {
        out += static_cast<char>(0xf0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (c & 0x3f));
    }
}

std::u32string utf8To32(std::string_view s) {
    std::u32string out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<uint8_t>(s[i]);
        uint32_t u = c;
        size_t n = 1;
        if (c >= 0xf0 && i + 3 < s.size()) {
            u = (c & 0x07u) << 18 | (s[i + 1] & 0x3fu) << 12 | (s[i + 2] & 0x3fu) << 6 | (s[i + 3] & 0x3fu);
            n = 4;
        } else if (c >= 0xe0 && i + 2 < s.size()) {
            u = (c & 0x0fu) << 12 | (s[i + 1] & 0x3fu) << 6 | (s[i + 2] & 0x3fu);
            n = 3;
        } else if (c >= 0xc0 && i + 1 < s.size()) {
            u = (c & 0x1fu) << 6 | (s[i + 1] & 0x3fu);
            n = 2;
        }
        out += static_cast<char32_t>(u);
        i += n;
    }
    return out;
}

// A face name compared as GDI compares them, without regard to case (inferred: ASCII, Latin-1 and the
// full-width Latin letters, the scripts these games' face names use).
std::u32string foldName(std::string_view utf8) {
    std::u32string s = utf8To32(utf8);
    for (char32_t& c : s) {
        if ((c >= U'A' && c <= U'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7) || (c >= 0xff21 && c <= 0xff3a)) c += 0x20;
    }
    return s;
}

struct NameRecord {
    uint16_t platform, language, id;
    std::string text;
};

// The name table's family (ID 1) and full (ID 4) names: UTF-16BE on the Unicode and Windows platforms,
// Macintosh Roman read as Latin-1.
std::vector<NameRecord> readNames(const stbtt_fontinfo& info, size_t size) {
    std::vector<NameRecord> out;
    const uint32_t table = stbtt__find_table(info.data, static_cast<stbtt_uint32>(info.fontstart), "name");
    if (!table || table + 6 > size) return out;
    const uint8_t* t = info.data + table;
    const uint16_t count = be16(t + 2), strings = be16(t + 4);
    for (uint16_t i = 0; i < count; ++i) {
        const size_t rec = table + 6 + static_cast<size_t>(i) * 12;
        if (rec + 12 > size) break;
        const uint8_t* r = info.data + rec;
        const uint16_t platform = be16(r), encoding = be16(r + 2), language = be16(r + 4), id = be16(r + 6);
        const uint16_t length = be16(r + 8), off = be16(r + 10);
        if (id != 1 && id != 4) continue;
        const size_t at = table + strings + off;
        if (at + length > size) continue;
        const uint8_t* s = info.data + at;
        std::string text;
        if (platform == 0 || (platform == 3 && (encoding == 0 || encoding == 1 || encoding == 10))) {
            for (size_t k = 0; k + 1 < length; k += 2) {
                uint32_t c = be16(s + k);
                if (c >= 0xd800 && c < 0xdc00 && k + 3 < length) {
                    const uint32_t lo = be16(s + k + 2);
                    c = 0x10000 + ((c - 0xd800) << 10) + (lo - 0xdc00);
                    k += 2;
                }
                appendUtf8(text, c);
            }
        } else if (platform == 1 && encoding == 0) {
            for (size_t k = 0; k < length; ++k) appendUtf8(text, s[k]);
        } else {
            continue;
        }
        if (!text.empty()) out.push_back({platform, language, id, std::move(text)});
    }
    return out;
}

// The family name to show: Windows English, else any Windows, Macintosh or Unicode family name.
std::string familyName(const std::vector<NameRecord>& names) {
    auto pick = [&](auto pred) -> const NameRecord* {
        for (const auto& n : names) {
            if (n.id == 1 && pred(n)) return &n;
        }
        return nullptr;
    };
    const NameRecord* n = pick([](const NameRecord& r) { return r.platform == 3 && r.language == 0x409; });
    if (!n) n = pick([](const NameRecord& r) { return r.platform == 3; });
    if (!n) n = pick([](const NameRecord& r) { return r.platform == 1; });
    if (!n) n = pick([](const NameRecord&) { return true; });
    return n ? n->text : std::string();
}

// ---- outlines ----

struct Pt {
    double x, y;
    bool on;
};
using Contour = std::vector<Pt>;

// A TrueType glyph's contours in font units (glyf), composites resolved. ROUND_XY_TO_GRID is not applied
// (partial: Overlock Mod has no composite glyphs).
void loadGlyf(const FontFace::Impl& f, int glyph, int depth, std::vector<Contour>& out) {
    if (depth > 8) return;
    const int off = stbtt__GetGlyfOffset(&f.info, glyph);
    if (off < 0) return;
    const uint8_t* d = f.info.data;
    const size_t size = f.data->size();
    auto need = [&](size_t end) { return end <= size; };
    size_t at = static_cast<size_t>(off);
    if (!need(at + 10)) return;
    const int contours = s16(d + at);
    if (contours > 0) {
        const size_t ends = at + 10;
        if (!need(ends + 2 * static_cast<size_t>(contours) + 2)) return;
        std::vector<int> endPts(static_cast<size_t>(contours));
        for (int i = 0; i < contours; ++i) {
            endPts[static_cast<size_t>(i)] = be16(d + ends + 2 * static_cast<size_t>(i));
            if (i > 0 && endPts[static_cast<size_t>(i)] <= endPts[static_cast<size_t>(i) - 1]) return;
        }
        const size_t count = static_cast<size_t>(endPts.back()) + 1;
        size_t p = ends + 2 * static_cast<size_t>(contours);
        p += 2 + be16(d + p);
        std::vector<uint8_t> flags(count);
        for (size_t i = 0; i < count;) {
            if (!need(p + 1)) return;
            const uint8_t fl = d[p++];
            flags[i++] = fl;
            if (fl & 8) {
                if (!need(p + 1)) return;
                for (int r = d[p++]; r > 0 && i < count; --r) flags[i++] = fl;
            }
        }
        std::vector<int> xs(count), ys(count);
        int v = 0;
        for (size_t i = 0; i < count; ++i) {
            const uint8_t fl = flags[i];
            if (fl & 2) {
                if (!need(p + 1)) return;
                v += (fl & 16) ? d[p] : -d[p];
                ++p;
            } else if (!(fl & 16)) {
                if (!need(p + 2)) return;
                v += s16(d + p);
                p += 2;
            }
            xs[i] = v;
        }
        v = 0;
        for (size_t i = 0; i < count; ++i) {
            const uint8_t fl = flags[i];
            if (fl & 4) {
                if (!need(p + 1)) return;
                v += (fl & 32) ? d[p] : -d[p];
                ++p;
            } else if (!(fl & 32)) {
                if (!need(p + 2)) return;
                v += s16(d + p);
                p += 2;
            }
            ys[i] = v;
        }
        size_t start = 0;
        for (int e : endPts) {
            Contour c;
            for (size_t i = start; i <= static_cast<size_t>(e); ++i) c.push_back({double(xs[i]), double(ys[i]), (flags[i] & 1) != 0});
            out.push_back(std::move(c));
            start = static_cast<size_t>(e) + 1;
        }
    } else if (contours < 0) {
        size_t p = at + 10;
        for (;;) {
            if (!need(p + 4)) return;
            const uint16_t flags = be16(d + p), child = be16(d + p + 2);
            p += 4;
            int arg1 = 0, arg2 = 0;
            if (flags & 1) {
                if (!need(p + 4)) return;
                arg1 = (flags & 2) ? s16(d + p) : be16(d + p);
                arg2 = (flags & 2) ? s16(d + p + 2) : be16(d + p + 2);
                p += 4;
            } else {
                if (!need(p + 2)) return;
                arg1 = (flags & 2) ? static_cast<int8_t>(d[p]) : d[p];
                arg2 = (flags & 2) ? static_cast<int8_t>(d[p + 1]) : d[p + 1];
                p += 2;
            }
            double a = 1, b = 0, c = 0, e = 1;  // x' = a x + c y, y' = b x + e y
            if (flags & 8) {
                if (!need(p + 2)) return;
                a = e = f2dot14(d + p);
                p += 2;
            } else if (flags & 0x40) {
                if (!need(p + 4)) return;
                a = f2dot14(d + p);
                e = f2dot14(d + p + 2);
                p += 4;
            } else if (flags & 0x80) {
                if (!need(p + 8)) return;
                a = f2dot14(d + p);
                b = f2dot14(d + p + 2);
                c = f2dot14(d + p + 4);
                e = f2dot14(d + p + 6);
                p += 8;
            }
            std::vector<Contour> part;
            loadGlyf(f, child, depth + 1, part);
            for (auto& ct : part) {
                for (auto& pt : ct) pt = {a * pt.x + c * pt.y, b * pt.x + e * pt.y, pt.on};
            }
            double dx = 0, dy = 0;
            if (flags & 2) {
                dx = arg1;
                dy = arg2;
                if (flags & 0x800) {  // SCALED_COMPONENT_OFFSET
                    dx = a * arg1 + c * arg2;
                    dy = b * arg1 + e * arg2;
                }
            } else {
                // Point matching: the parent's point arg1 meets the component's point arg2.
                auto nth = [](const std::vector<Contour>& cs, int n) -> const Pt* {
                    for (const auto& ct : cs) {
                        if (n < static_cast<int>(ct.size())) return &ct[static_cast<size_t>(n)];
                        n -= static_cast<int>(ct.size());
                    }
                    return nullptr;
                };
                const Pt* pp = nth(out, arg1);
                const Pt* cp = nth(part, arg2);
                if (pp && cp) dx = pp->x - cp->x, dy = pp->y - cp->y;
            }
            for (auto& ct : part) {
                for (auto& pt : ct) pt.x += dx, pt.y += dy;
                out.push_back(std::move(ct));
            }
            if (!(flags & 0x20)) break;
        }
    }
}

// A glyph's outline in 26.6 units (1/64 px, y up), as line, quadratic and cubic segments, with the
// control box of every point (on and off the curve).
struct Outline {
    struct Seg {
        int kind;  // 1 line, 2 quadratic, 3 cubic
        Pt p[4];
    };
    std::vector<Seg> segs;
    bool any = false;
    double minX = 0, maxX = 0, minY = 0, maxY = 0;

    void bound(const Pt& q) {
        if (!any) {
            minX = maxX = q.x;
            minY = maxY = q.y;
            any = true;
        }
        minX = std::min(minX, q.x), maxX = std::max(maxX, q.x);
        minY = std::min(minY, q.y), maxY = std::max(maxY, q.y);
    }
};

// GDI's scaling of a font-unit coordinate to 26.6 (inferred: the TrueType scaler rounds each point to
// 1/64 px at the em size; draw-font.md 10.3/10.4).
double to26Dot6(double v, int ppem, int upem) {
    const double r = std::nearbyint(v);
    if (r == v && std::fabs(v) < 1e9) {
        const auto iv = static_cast<int64_t>(r);
        return static_cast<double>(floorDiv(2 * iv * ppem * 64 + upem, 2 * static_cast<int64_t>(upem)));
    }
    return std::floor(v * ppem * 64 / upem + 0.5);
}

// The outline GetGlyphOutlineW scan-converts: scaled to 26.6, turned by D3D9Font's vertical MAT2
// {0, -1, 1, 0} (x' = y, y' = -x) when the layer is vertical.
Outline loadOutline(const FontFace::Impl& f, int glyph, int ppem, bool vertical) {
    Outline o;
    auto map = [&](double x, double y, bool on) {
        Pt q{to26Dot6(x, ppem, f.unitsPerEm), to26Dot6(y, ppem, f.unitsPerEm), on};
        if (vertical) q = {q.y, -q.x, on};
        return q;
    };
    auto mid = [](const Pt& a, const Pt& b) { return Pt{(a.x + b.x) / 2, (a.y + b.y) / 2, true}; };
    if (f.glyf) {
        std::vector<Contour> contours;
        loadGlyf(f, glyph, 0, contours);
        for (auto& c : contours) {
            for (auto& q : c) {
                q = map(q.x, q.y, q.on);
                o.bound(q);
            }
            const size_t m = c.size();
            if (m < 2) continue;
            // Start on a point on the curve, else at the midpoint of the last and first (TrueType's implied
            // points, here computed from the 26.6 points).
            size_t first = m;
            for (size_t i = 0; i < m; ++i) {
                if (c[i].on) {
                    first = i;
                    break;
                }
            }
            const Pt start = first < m ? c[first] : mid(c[m - 1], c[0]);
            Pt cur = start, ctrl{};
            bool hasCtrl = false;
            auto to = [&](const Pt& q) {
                if (hasCtrl) o.segs.push_back({2, {cur, ctrl, q, {}}});
                else o.segs.push_back({1, {cur, q, {}, {}}});
                cur = q;
                hasCtrl = false;
            };
            const size_t from = first < m ? 1 : 0;
            for (size_t i = from; i < m; ++i) {
                const Pt& q = c[(first < m ? first + i : i) % m];
                if (q.on) {
                    to(q);
                } else if (hasCtrl) {
                    const Pt md = mid(ctrl, q);
                    o.segs.push_back({2, {cur, ctrl, md, {}}});
                    cur = md;
                    ctrl = q;
                } else {
                    ctrl = q;
                    hasCtrl = true;
                }
            }
            to(start);
        }
    } else {
        // CFF outlines (not used by the Flowers fonts): stb's path, cubic segments.
        stbtt_vertex* v = nullptr;
        const int n = stbtt_GetGlyphShape(&f.info, glyph, &v);
        Pt cur{}, start{};
        bool open = false;
        for (int i = 0; i < n; ++i) {
            const stbtt_vertex& e = v[i];
            const Pt q = map(e.x, e.y, true);
            o.bound(q);
            if (e.type == STBTT_vmove) {
                if (open) o.segs.push_back({1, {cur, start, {}, {}}});
                start = cur = q;
                open = true;
            } else if (e.type == STBTT_vline) {
                o.segs.push_back({1, {cur, q, {}, {}}});
                cur = q;
            } else if (e.type == STBTT_vcurve) {
                const Pt c1 = map(e.cx, e.cy, false);
                o.bound(c1);
                o.segs.push_back({2, {cur, c1, q, {}}});
                cur = q;
            } else if (e.type == STBTT_vcubic) {
                const Pt c1 = map(e.cx, e.cy, false), c2 = map(e.cx1, e.cy1, false);
                o.bound(c1);
                o.bound(c2);
                o.segs.push_back({3, {cur, c1, c2, q}});
                cur = q;
            }
        }
        if (open) o.segs.push_back({1, {cur, start, {}, {}}});
        stbtt_FreeShape(&f.info, v);
    }
    return o;
}

// GGO_GRAY8_BITMAP's levels for the box (x0, y1) .. (x0 + w, y1 - h) in pixels. Fitted (draw-font.md
// 10.4): each pixel counts the 8 x 8 sub-pixel sample points (at sub-pixel centres) the outline covers,
// 0..64, under the non-zero winding rule; a sample on the outline counts as covered (the TrueType scan
// converter's rule 2). GDI's own sample positions, curve flattening and dropout control on the
// oversampled grid are not known: Windows output would settle them.
std::vector<uint8_t> scanConvert(const Outline& o, int x0, int y1, int w, int h, int pitch) {
    struct Edge {
        Pt a, c, b;  // y-monotone line (c unused) or quadratic, from a to b
        bool quad;
    };
    struct Flat {
        double y, xa, xb;
    };
    std::vector<Edge> edges;
    std::vector<Flat> flats;
    auto lerp = [](const Pt& a, const Pt& b, double t) { return Pt{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, true}; };
    auto line = [&](const Pt& a, const Pt& b) {
        if (a.y == b.y) flats.push_back({a.y, std::min(a.x, b.x), std::max(a.x, b.x)});
        else edges.push_back({a, {}, b, false});
    };
    auto monoQuad = [&](const Pt& a, const Pt& c, const Pt& b) {
        if (a.y == b.y) {
            double lo = std::min(a.x, b.x), hi = std::max(a.x, b.x);
            const double den = a.x - 2 * c.x + b.x;
            if (den != 0) {
                const double t = (a.x - c.x) / den;
                if (t > 0 && t < 1) {
                    const double x = (1 - t) * (1 - t) * a.x + 2 * t * (1 - t) * c.x + t * t * b.x;
                    lo = std::min(lo, x), hi = std::max(hi, x);
                }
            }
            flats.push_back({a.y, lo, hi});
        } else {
            edges.push_back({a, c, b, true});
        }
    };
    for (const auto& s : o.segs) {
        if (s.kind == 1) {
            line(s.p[0], s.p[1]);
        } else if (s.kind == 2) {
            const Pt &p0 = s.p[0], &p1 = s.p[1], &p2 = s.p[2];
            const double d0 = p1.y - p0.y, d1 = p2.y - p1.y;
            if (d0 * d1 < 0) {  // split at the y extremum
                const double t = d0 / (d0 - d1);
                Pt q0 = lerp(p0, p1, t), q1 = lerp(p1, p2, t);
                const Pt m = lerp(q0, q1, t);
                q0.y = q1.y = m.y;
                monoQuad(p0, q0, m);
                monoQuad(m, q1, p2);
            } else {
                monoQuad(p0, p1, p2);
            }
        } else {
            // Cubics (CFF faces only) as 16 lines (partial).
            Pt prev = s.p[0];
            for (int k = 1; k <= 16; ++k) {
                const double t = k / 16.0, u = 1 - t;
                const Pt q{u * u * u * s.p[0].x + 3 * u * u * t * s.p[1].x + 3 * u * t * t * s.p[2].x + t * t * t * s.p[3].x,
                           u * u * u * s.p[0].y + 3 * u * u * t * s.p[1].y + 3 * u * t * t * s.p[2].y + t * t * t * s.p[3].y, true};
                line(prev, q);
                prev = q;
            }
        }
    }
    // The x where a y-monotone quadratic crosses y.
    auto quadX = [](const Edge& e, double y) {
        const double a = e.a.y - 2 * e.c.y + e.b.y, b = 2 * (e.c.y - e.a.y), c = e.a.y - y;
        double t;
        if (std::fabs(a) < 1e-12) {
            t = b != 0 ? -c / b : 0;
        } else {
            const double sq = std::sqrt(std::max(0.0, b * b - 4 * a * c));
            const double q = -0.5 * (b + (b >= 0 ? sq : -sq));
            const double t1 = q / a, t2 = q != 0 ? c / q : t1;
            t = (t1 >= -1e-9 && t1 <= 1 + 1e-9) ? t1 : t2;
        }
        t = std::clamp(t, 0.0, 1.0);
        return (1 - t) * (1 - t) * e.a.x + 2 * t * (1 - t) * e.c.x + t * t * e.b.x;
    };

    std::vector<uint8_t> bits(static_cast<size_t>(pitch) * static_cast<size_t>(h), 0);
    const int samplesX = 8 * w;
    const double base = 64.0 * x0 + 4;  // the first sample column's x
    std::vector<uint8_t> on(static_cast<size_t>(samplesX));
    std::vector<std::pair<double, int>> xs;
    auto mark = [&](double s0, double s1) {
        const auto k0 = static_cast<int64_t>(std::ceil((s0 - base) / 8));
        const auto k1 = static_cast<int64_t>(std::floor((s1 - base) / 8));
        for (int64_t k = std::max<int64_t>(k0, 0); k <= std::min<int64_t>(k1, samplesX - 1); ++k) on[static_cast<size_t>(k)] = 1;
    };
    for (int r = 0; r < 8 * h; ++r) {
        const double y = 64.0 * y1 - 8 * r - 4;  // the sample row's y
        std::fill(on.begin(), on.end(), 0);
        xs.clear();
        for (const auto& e : edges) {
            const double ya = e.a.y, yb = e.b.y;
            if ((ya <= y && y < yb) || (yb <= y && y < ya)) {
                const double x = e.quad ? quadX(e, y) : e.a.x + (y - ya) * (e.b.x - e.a.x) / (yb - ya);
                xs.push_back({x, yb > ya ? 1 : -1});
            }
            if (ya == y) mark(e.a.x, e.a.x);
            if (yb == y) mark(e.b.x, e.b.x);
        }
        std::sort(xs.begin(), xs.end());
        int wind = 0;
        double from = 0;
        for (const auto& [x, dir] : xs) {
            if (wind == 0) from = x;
            wind += dir;
            if (wind == 0) mark(from, x);
        }
        for (const auto& f : flats) {
            if (f.y == y) mark(f.xa, f.xb);
        }
        uint8_t* row = bits.data() + static_cast<size_t>(r / 8) * static_cast<size_t>(pitch);
        for (int k = 0; k < samplesX; ++k) row[k / 8] = static_cast<uint8_t>(row[k / 8] + on[static_cast<size_t>(k)]);
    }
    return bits;
}

// GDI's 26.6 rounding of a font-unit length to whole pixels: (round(v * ppem * 64 / upem) + 32) >> 6
// (inferred, draw-font.md 10.3: it differs from rounding the exact value for 'n' at 26 ppem, 14 not 13).
int roundPixels(int units, int ppem, int upem) {
    const auto v = static_cast<int64_t>(to26Dot6(units, ppem, upem));
    return static_cast<int>(floorDiv(v + 32, 64));
}

}  // namespace

int FontFace::Impl::ppemFor(int32_t lfHeight) const {
    // A negative lfHeight asks for that em height; a positive one for that cell height, ascent + descent
    // (guess: rounded to a whole ppem, as head.flags bit 3 asks). Script.dll passes only negative heights.
    if (lfHeight < 0) return -lfHeight;
    if (lfHeight == 0 || winAscent + winDescent <= 0) return 0;  // guess: GDI's default height is not emulated
    return static_cast<int>(floorDiv(2 * int64_t(lfHeight) * unitsPerEm + winAscent + winDescent,
                                     2 * int64_t(winAscent + winDescent)));
}

FontFace::Impl::Metrics FontFace::Impl::metrics(int ppem) const {
    // GetTextMetricsW (Begin 0x10002000): tmAscent and tmDescent from OS/2 usWinAscent / usWinDescent,
    // each rounded through 26.6 (inferred: Wine's (MulFix(win, scale) + 32) >> 6; Overlock Mod has no
    // VDMX, so GDI takes the scaled values), tmHeight their sum: 15 / 19 / 22 / 29 / 32 at 12 / 16 / 18 /
    // 24 / 26 ppem (draw-font.md 10.3).
    Metrics m;
    if (ppem <= 0) return m;
    m.ascent = roundPixels(winAscent, ppem, unitsPerEm);
    m.descent = roundPixels(winDescent, ppem, unitsPerEm);
    m.height = m.ascent + m.descent;
    return m;
}

std::shared_ptr<const FontFace::Impl::Glyph> FontFace::Impl::glyph(int ppem, bool vertical, char16_t unit) {
    // A character the font lacks is glyph 0 (.notdef; inferred: GetGlyphOutlineW links no other font).
    const int index = stbtt_FindGlyphIndex(&info, unit);
    const uint64_t key = static_cast<uint64_t>(ppem) << 40 | static_cast<uint64_t>(vertical) << 32 | static_cast<uint32_t>(index);
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto it = glyphs.find(key);
        if (it != glyphs.end()) return it->second;
    }
    auto g = std::make_shared<Glyph>();
    int advance = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(&info, index, &advance, &lsb);
    // gmCellIncX: the advance through 26.6 (identity MAT2). Under the vertical MAT2 the advance vector
    // (a, 0) turns to (0, -a), which GDI gives in device space as gmCellIncY = +a (guess: the sign is not
    // traced; draw-font.md open question 6).
    const int inc = roundPixels(advance, ppem, unitsPerEm);
    g->cellIncX = vertical ? 0 : inc;
    g->cellIncY = vertical ? inc : 0;
    const Outline o = loadOutline(*this, index, ppem, vertical);
    if (o.any && !o.segs.empty()) {
        // The black box: the control box of the 26.6 points, floored and ceiled to whole pixels (fitted:
        // Wine's rule; the ink box would differ for v, w, e and '.' at 26 ppem, draw-font.md 10.4).
        const int x0 = static_cast<int>(std::floor(o.minX / 64)), x1 = static_cast<int>(std::ceil(o.maxX / 64));
        const int y0 = static_cast<int>(std::floor(o.minY / 64)), y1 = static_cast<int>(std::ceil(o.maxY / 64));
        g->boxX = std::max(1, x1 - x0);
        g->boxY = std::max(1, y1 - y0);
        g->originX = x0;
        g->originY = y1;
        const int pitch = (g->boxX + 3) & ~3;
        g->bits = scanConvert(o, x0, y1, g->boxX, g->boxY, pitch);
        g->size = static_cast<uint32_t>(g->bits.size());
    } else {
        // An empty glyph (space, .notdef): 0 bytes and a 1 x 1 box (inferred from Wine's tests; Hiver
        // does not fault on the DIV by gmBlackBoxY at 0x10001eca), origin (0, 0) (guess: draw-font.md
        // open question 3).
        g->boxX = g->boxY = 1;
        g->originX = g->originY = 0;
        g->size = 0;
    }
    std::lock_guard<std::mutex> lock(mutex);
    return glyphs.emplace(key, std::move(g)).first->second;
}

// ---- FontFace ----

FontFace::FontFace(Bytes data, int index) : FontFace(std::make_shared<const Bytes>(std::move(data)), index) {}

FontFace::FontFace(std::shared_ptr<const Bytes> data, int index) : impl_(std::make_unique<Impl>()) {
    Impl& f = *impl_;
    f.data = std::move(data);
    const uint8_t* p = f.data->data();
    const size_t size = f.data->size();
    // C: Nyanroid's own font reader (the PC hands the files to GDI); the installed fonts all parse.
    auto bad = [] { fail("not a TrueType or OpenType font"); };
    if (size < 12) bad();
    // The headers stb_truetype trusts, checked against the size first.
    if (std::memcmp(p, "ttcf", 4) == 0) {
        const uint32_t n = be32(p + 8);
        if (n == 0 || n > 0x10000 || 12 + 4 * static_cast<size_t>(n) > size) bad();
    }
    const int count = stbtt_GetNumberOfFonts(p);
    if (count <= 0 || index < 0 || index >= count) bad();
    const int offset = stbtt_GetFontOffsetForIndex(p, index);
    if (offset < 0 || static_cast<size_t>(offset) + 12 > size) bad();
    const size_t tables = be16(p + offset + 4);
    if (static_cast<size_t>(offset) + 12 + 16 * tables > size) bad();
    for (size_t i = 0; i < tables; ++i) {
        const uint8_t* rec = p + offset + 12 + 16 * i;
        if (static_cast<uint64_t>(be32(rec + 8)) + be32(rec + 12) > size) bad();
    }
    if (!stbtt_InitFont(&f.info, p, offset)) bad();
    const auto start = static_cast<stbtt_uint32>(offset);
    const uint32_t head = stbtt__find_table(f.info.data, start, "head");
    if (!head || head + 54 > size) bad();
    f.unitsPerEm = be16(p + head + 18);
    if (f.unitsPerEm == 0) bad();
    f.glyf = f.info.glyf != 0;
    const uint32_t os2 = stbtt__find_table(f.info.data, start, "OS/2");
    if (os2 && os2 + 78 <= size) {
        f.winAscent = be16(p + os2 + 74);
        f.winDescent = be16(p + os2 + 76);
    } else {
        int a = 0, d = 0, g = 0;
        stbtt_GetFontVMetrics(&f.info, &a, &d, &g);
        f.winAscent = a;
        f.winDescent = -d;
    }
    const auto names = readNames(f.info, size);
    family_ = familyName(names);
    for (const auto& n : names) {
        auto key = foldName(n.text);
        if (std::find(f.keys.begin(), f.keys.end(), key) == f.keys.end()) f.keys.push_back(std::move(key));
    }
}

FontFace::~FontFace() = default;

// ---- FontLibrary ----

void FontLibrary::add(Bytes data) {
    auto shared = std::make_shared<const Bytes>(std::move(data));
    const int count = shared->size() >= 12 ? stbtt_GetNumberOfFonts(shared->data()) : 0;
    if (count <= 0) fail("not a TrueType or OpenType font");  // C: Nyanroid's reader (FontFace)
    std::vector<std::shared_ptr<const FontFace>> faces;
    for (int i = 0; i < count; ++i) faces.push_back(std::shared_ptr<const FontFace>(new FontFace(shared, i)));
    for (auto& f : faces) faces_.push_back(std::move(f));
}

const FontFace* FontLibrary::find(const std::string& faceUtf8, uint8_t charset) const {
    // GDI's mapper as these fonts meet it (inferred, draw-font.md 4.2 / 10.4): the face whose family (name
    // ID 1) or full name (ID 4), in any language, equals lfFaceName without regard to case; a leading '@'
    // (a vertical face) names the same family. Not settled: the charset is not weighed (GDI's heaviest
    // penalty: with SHIFTJIS_CHARSET it would prefer a Japanese face to Overlock Mod, whose code pages are
    // Latin 1 and Macintosh; no English release asks for that), nor FIXED_PITCH | FF_MODERN against a
    // proportional face (assumed to lose to the name, as the releases work), and a name nobody has gets
    // no stand-in (GDI would pick some installed face): nullptr.
    (void)charset;
    std::string_view want = faceUtf8;
    if (!want.empty() && want.front() == '@') want.remove_prefix(1);
    if (want.empty()) return nullptr;
    const std::u32string key = foldName(want);
    // Two faces with one name: the first added (the game's own font/ folder comes first).
    for (const auto& f : faces_) {
        for (const auto& k : f->impl().keys) {
            if (k == key) return f.get();
        }
    }
    return nullptr;
}

// ---- TextLayer ----

namespace {

// The grey blit's alpha table (0x1000fc40, 65 bytes, the same in all four builds): 0, then 4g - 1.
constexpr uint8_t alphaOf(int level) { return level <= 0 ? 0 : static_cast<uint8_t>(4 * std::min(level, 64) - 1); }

uint64_t nextVersion() {
    static std::atomic<uint64_t> counter{0};
    return ++counter;
}

// TextBitmap::rows' number of a row that is one colour from end to end.
constexpr uint64_t filledRow(uint32_t argb) { return uint64_t{1} << 63 | argb; }

// The bitmaps text layers gave up for a changed one while a draw still held them, newest last: free again once the draws
// have moved on, a frame or two later. (A layer's own come back to it: the one with the fewest rows to bring up.)
thread_local std::vector<std::shared_ptr<TextBitmap>> spareBitmaps;
constexpr size_t kSpares = 4;

void leaveSpare(std::shared_ptr<TextBitmap> bitmap) {
    if (spareBitmaps.size() >= kSpares) spareBitmaps.erase(spareBitmaps.begin());
    spareBitmaps.push_back(std::move(bitmap));
}

std::shared_ptr<TextBitmap> takeSpare(const TextBitmap& like) {
    size_t best = spareBitmaps.size(), fewest = SIZE_MAX;
    for (size_t i = 0; i < spareBitmaps.size(); ++i) {
        const TextBitmap& b = *spareBitmaps[i];
        if (spareBitmaps[i].use_count() != 1 || b.textureWidth != like.textureWidth || b.rows.size() != like.rows.size()) continue;
        size_t apart = 0;
        for (size_t y = 0; y < b.rows.size(); ++y) apart += b.rows[y] != like.rows[y];
        if (apart < fewest) best = i, fewest = apart;
    }
    if (best == spareBitmaps.size()) return nullptr;
    std::shared_ptr<TextBitmap> b = std::move(spareBitmaps[best]);
    spareBitmaps.erase(spareBitmaps.begin() + static_cast<ptrdiff_t>(best));
    return b;
}

// D3D9Layer's texture size (0x100027b0): the smallest power of two at or above the size (at least 1).
int powerOfTwo(int v) {
    int p = 1;
    while (p < v && p < (1 << 30)) p <<= 1;
    return p;
}

struct Rect {
    int l, t, r, b;
};

}  // namespace

namespace {
thread_local int frozenLayers = 0;  // TextLayer::Frozen objects alive on this thread
}
TextLayer::Frozen::Frozen() { ++frozenLayers; }
TextLayer::Frozen::~Frozen() { --frozenLayers; }

struct TextLayer::State {
    std::shared_ptr<TextBitmap> bitmap;
    std::u16string text;             // ext+0x0c: every AddText's string, appended (freed by TextClear)
    int penX = 0, penY = 0;          // ext+0x7c / +0x80
    uint32_t colour = 0xffffffff;    // ext+0x10 (SetTextColor)
    uint32_t shadow = 0xff000000;    // ext+0x14 (SetShadowColor): read by nothing that draws
    // The Font object (ext+0x84).
    const FontFace* face = nullptr;  // the HFONT's face; nullptr: nothing Nyanroid can draw with
    int ppem = 0;
    FontFace::Impl::Metrics tm;      // Font+0x10..: refreshed by every Begin, the same each time
    bool vertical = false;           // Font+0x58
    std::vector<uint8_t> glyphBuffer;  // Font+0x50: lfHeight^2 * 4 bytes, shared by every glyph

    // The pixels, in a bitmap no draw holds. A layer's is megabytes and typed text changes it many times a second, a few
    // rows at a time: one that draws have let go of (spareBitmaps) is brought up to date by the rows it differs in.
    TextBitmap& writable() {
        if (bitmap.use_count() > 1) {
            std::shared_ptr<TextBitmap> next = takeSpare(*bitmap);
            if (next) {
                const size_t w = static_cast<size_t>(bitmap->textureWidth);
                for (size_t y = 0; y < bitmap->rows.size(); ++y) {
                    if (next->rows[y] == bitmap->rows[y]) continue;
                    std::copy_n(bitmap->argb.data() + y * w, w, next->argb.data() + y * w);
                    next->rows[y] = bitmap->rows[y];
                }
                next->version = bitmap->version;
            } else {
                next = std::make_shared<TextBitmap>(*bitmap);
            }
            leaveSpare(std::move(bitmap));
            bitmap = std::move(next);
        }
        return *bitmap;
    }
};

TextLayer::TextLayer(int width, int height, const FontLibrary* fonts, const FontPatches* patches)
    : width_(width), height_(height), fonts_(fonts), patches_(patches), state_(std::make_shared<State>()) {
    // SetSize (D3D9Layer 0x10001390) makes the A8R8G8B8 texture; Script.dll's FillRectLayer(layer, NULL, 0)
    // after every CreateLayer leaves it 0.
    auto bm = std::make_shared<TextBitmap>();
    bm->textureWidth = powerOfTwo(width);
    bm->textureHeight = powerOfTwo(height);
    bm->argb.assign(static_cast<size_t>(bm->textureWidth) * static_cast<size_t>(bm->textureHeight), 0);
    bm->rows.assign(static_cast<size_t>(bm->textureHeight), filledRow(0));
    bm->version = nextVersion();
    state_->bitmap = std::move(bm);
    // InstantiationLayer's SetFont with the default LOGFONT (lfHeight -32, the DLL's default face): every
    // Script.dll site sets its own font before any text (draw-font.md 4.3), so the default face is never
    // looked up and a layer draws nothing until its SetFont.
    state_->glyphBuffer.assign(32 * 32 * 4, 0);
}

void TextLayer::setFont(const FontRequest& request) {
    if (frozenLayers) return;
    // The "SetFont" command (0x10001545): the LOGFONTW (0x17 dwords) copied to ext+0x18, then Font::SetFont
    // (0x10001810, vtable slot 0) with (lfFaceName ext+0x34, lfHeight, lfItalic != 0, 0, 1); its result (1, or 0
    // when operator new fails) is returned and read by no caller. Only lfHeight, lfItalic and lfFaceName are used.
    // lfItalic is not emulated: all nine LOGFONTs each Script.dll builds store BL there with EBX zeroed (sh
    // 1001c0f3 for 1001c0cd's; sp 10018faf), and Script.dll is the only caller.
    State& s = *state_;
    // The glyph buffer is made again, lfHeight^2 * 4 bytes from operator new, not cleared (guess: zero,
    // so the first empty glyph after a SetFont draws alpha 0; draw-font.md open question 9).
    const auto h = static_cast<size_t>(request.height < 0 ? -int64_t(request.height) : int64_t(request.height));
    s.glyphBuffer.assign(std::min<size_t>(h * h * 4, size_t(1) << 26), 0);
    // CreateFontW(lfHeight, 0, 0, 0, 0, italic, 0, 0, charset, OUT_TT_PRECIS, 0, PROOF_QUALITY,
    // FIXED_PITCH | FF_MODERN, face) (0x10001891). Hiver's fan patch hooks it (UIF 0x100213a0) and puts its
    // own face and charset in.
    std::string face = request.face;
    uint8_t charset = request.charset;
    if (patches_ && patches_->spoof) {
        face = patches_->spoofFace;
        charset = patches_->spoofCharset;
    }
    s.face = fonts_ ? fonts_->find(face, charset) : nullptr;
    s.ppem = s.face ? s.face->impl().ppemFor(request.height) : 0;
    s.tm = s.face ? s.face->impl().metrics(s.ppem) : FontFace::Impl::Metrics{};
    // The vertical flag: the face D3D9Font was given starts with '@' (wcsncmp(face, L"@", 1),
    // 0x100018a0..0x100018bb), whatever face the hook substituted. Font+0x4c (lfHeight) and Font+0x56 (the 1) are
    // read by nothing.
    s.vertical = !request.face.empty() && request.face.front() == '@';
}

void TextLayer::setTextPos(int x, int y) {
    if (frozenLayers) return;
    // "SetTextPos" (0x1000144f): ext+0x7c = a, ext+0x80 = b; returns 1.
    state_->penX = x;
    state_->penY = y;
}

void TextLayer::textPos(int& x, int& y) const {
    // "GetTextPos" (0x10001481): *a = ext+0x7c, *b = ext+0x80; returns 1.
    x = state_->penX;
    y = state_->penY;
}

// "SetTextColor" (0x100014b7): ext+0x10 = a, all 32 bits (the glyph blit takes its RGB); returns 1.
void TextLayer::setTextColor(uint32_t argb) {
    if (!frozenLayers) state_->colour = argb;
}

// "SetShadowColor" (0x100014fe): ext+0x14 = a; returns 1. Only "GetShadowColor" (0x10001526, no caller) reads it.
void TextLayer::setShadowColor(uint32_t argb) {
    if (!frozenLayers) state_->shadow = argb;
}

const std::u16string& TextLayer::text() const { return state_->text; }

void TextLayer::addText(const std::u16string& units) {
    if (frozenLayers) return;
    State& s = *state_;
    // Hiver's fan patch: the AppendTextA detour (UIF 0x1001d7ce..0x1001d7d4) clears Font+0x58 before every
    // call, and AppendTextA is Script.dll's only way to AddText.
    if (patches_ && patches_->clearVertical) s.vertical = false;
    // AddText (0x1000138a): a new block of wcslen(old) + wcslen(text) + 2 units holding the old text then the new
    // (wcsncpy_s, wcscat_s: 0x100013f5, 0x10001404) replaces ext+0x0c; then Render (0x10001670), whose result (1
    // once drawn, 0 for an empty string) is returned and read by no caller. Render: an empty string draws nothing
    // (0x10001697); DrawString (0x10001de0) takes wcslen units. Not modelled, as the PC never meets them: Render's
    // GetDC or "Lock" failing (0x100016ca, 0x100016f4: nothing drawn, the pen kept) and a texture other than
    // A8R8G8B8 (0x10001f64: no glyph stored), which Himorogi's format chooser gives whenever the device has it.
    size_t n = units.find(u'\0');
    if (n == std::u16string::npos) n = units.size();
    s.text.append(units, 0, n);
    if (n == 0) return;
    const int tmHeight = s.tm.height;
    const int fixedSpace = patches_ ? patches_->fixedSpace : 0;
    const bool fixedDown = patches_ && patches_->fixedSpaceVertical;
    const int x0 = s.penX, y0 = s.penY;
    int x = x0, y = y0;
    TextBitmap* bm = nullptr;  // made writable at the first blit
    uint64_t rowsNow = 0;      // the number of the rows this call changes (TextBitmap::rows)
    // Printemps and Ete: the two branches to 0x10001fce run into the localiser's cave JMP (FontPatches::
    // caveCoversJoin; E9 2F 50 01 00 at 0x10001fcc): the CPU runs PUSH EAX, then ADD [EAX],EAX at 0x10001fcf with
    // EAX the unit's code as the loop left it (0xd for CR, 0 for LF, 0x3000), an address in the first 64 KB,
    // which Windows never maps: an access violation. AddText runs in Script.dll's frame (its layer + 0x60 call),
    // and neither D3D9Font's AddText / Render / DrawString nor the frame thread sets a handler. A: the process
    // ends. What was drawn before stays drawn; the pen is not stored. TextLayer has no Game, so ProcessEnd is
    // thrown here (Game::updateFrame catches it).
    auto caveFault = [&](const char* what, uint32_t eax) {
        if (bm) bm->version = nextVersion();
        throw ProcessEnd(std::string("D3D9Font: ") + what + " jumps to 0x10001fce inside the localiser's cave JMP "
                         "(0x10001fcc): ADD [EAX],EAX at 0x10001fcf with EAX " + std::to_string(eax) +
                         ", an access violation: the game ends");
    };
    for (size_t i = 0; i < n; ++i) {
        const char16_t c = units[i];
        if (c == 0x0d || c == 0x0a) {
            // 0x10001e41: a new line from this call's start. Vertical (0x10001e47..0x10001e54): x -= tmHeight,
            // y = the call's y, then JMP 0x10001fce, the store of x; across (0x10001e81..0x10001e92) to 0x10001fd2.
            if (s.vertical) {
                if (patches_ && patches_->caveCoversJoin)
                    caveFault(c == 0x0d ? "a CR down a line" : "an LF down a line", c == 0x0d ? 0xd : 0);
                x -= tmHeight;
                y = y0;
            } else {
                x = x0;
                y += tmHeight;
            }
        } else if (c == 0x09) {
            (s.vertical ? y : x) += 4 * tmHeight;  // 0x10001e59
        } else if (c == 0x20) {
            // 0x10001fb6: tmHeight / 2, rounded toward zero, then the direction test (0x10001fbe). Printemps and
            // Ete: across, the cave at 0x10017000 (ADD EDI,0xB; MOV [ESP+0x14],EDI; JMP 0x10001fd2) in place of
            // ADD EDI,EAX at 0x10001fcc; down, the original. Automne: 0x10001fb6 is MOV EAX,0xB (NOP x 3), so
            // both directions get 11.
            if (s.vertical) y += fixedSpace && fixedDown ? fixedSpace : tmHeight / 2;
            else x += fixedSpace ? fixedSpace : tmHeight / 2;
        } else if (c == 0x3000) {
            // 0x10001fa2: tmHeight. Down (0x10001fa8) to 0x10001fd2; across (0x10001fb1) x += tmHeight and
            // JMP 0x10001fce, the store of x, which the cave's JMP covers in Printemps and Ete.
            if (!s.vertical && patches_ && patches_->caveCoversJoin) caveFault("U+3000 across a line", 0x3000);
            (s.vertical ? y : x) += tmHeight;
        } else {
            // The glyph path (0x10001eab..0x10001fa0). Hiver's GetGlyphOutlineW hook (UIF 0x10005c90) draws
            // some units as others: glyph, box and advance are the target's; the tests above saw the unit.
            char16_t unit = c;
            if (patches_) {
                auto it = patches_->substitute.find(c);
                if (it != patches_->substitute.end()) unit = it->second;
            }
            if (!s.face || s.ppem <= 0) continue;  // no face: nothing drawn, no advance
            const auto g = s.face->impl().glyph(s.ppem, s.vertical, unit);
            // GetGlyph (0x10002150): the second GetGlyphOutlineW writes the bitmap over the start of the shared
            // buffer; an empty glyph writes nothing and leaves the last glyph's bytes there.
            if (g->size) {
                if (s.glyphBuffer.size() < g->size) s.glyphBuffer.resize(g->size, 0);
                std::memcpy(s.glyphBuffer.data(), g->bits.data(), g->size);
            }
            const auto pitch = static_cast<size_t>((g->size / static_cast<uint32_t>(g->boxY)) & ~3u);  // 0x10001eca
            Rect src{0, 0, g->boxX, g->boxY};
            Rect dst{x + g->originX + (s.vertical ? s.tm.descent : 0), y + s.tm.ascent - g->originY, 0, 0};
            dst.r = dst.l + g->boxX;
            dst.b = dst.t + g->boxY;
            // Clip (0x10002200) to the locked size: the power-of-two texture.
            const int w = s.bitmap->textureWidth, h = s.bitmap->textureHeight;
            if (dst.l < 0) src.l -= dst.l, dst.l = 0;
            if (dst.r > w) src.r += w - dst.r, dst.r = w;
            if (dst.t < 0) src.t -= dst.t, dst.t = 0;
            if (dst.b > h) src.b += h - dst.b, dst.b = h;
            if (dst.r >= dst.l && dst.b >= dst.t && src.r > src.l && src.b > src.t) {
                // The grey blit (0x10002310): every texel of the box is stored, not blended, as
                // table[level] << 24 | colour's RGB. The source row starts at row * pitch + src.l and the column
                // index starts at src.l too (0x10002348, 0x10002364), so a glyph clipped at the left edge reads
                // 2 * src.l onwards, past its row at the end (the padding, the next row, or older bytes).
                if (!bm) {
                    bm = &s.writable();
                    rowsNow = nextVersion();
                }
                const uint32_t rgb = s.colour & 0xffffff;
                const std::vector<uint8_t>& buf = s.glyphBuffer;
                for (int row = src.t, dy = dst.t; row < src.b; ++row, ++dy) {
                    bm->rows[static_cast<size_t>(dy)] = rowsNow;
                    const size_t from = static_cast<size_t>(row) * pitch + static_cast<size_t>(src.l);
                    uint32_t* out = bm->argb.data() + static_cast<size_t>(dy) * static_cast<size_t>(w) + static_cast<size_t>(dst.l);
                    for (int col = src.l; col < src.r; ++col) {
                        const size_t at = from + static_cast<size_t>(col);
                        const int level = at < buf.size() ? buf[at] : 0;  // guess: past the buffer reads 0
                        *out++ = static_cast<uint32_t>(alphaOf(level)) << 24 | rgb;
                    }
                }
            }
            // 0x10001f82: the advance, whether or not anything was drawn.
            x += static_cast<int16_t>(g->cellIncX);
            y += static_cast<int16_t>(g->cellIncY);
        }
    }
    if (bm) bm->version = nextVersion();
    // Render: pen += the returned delta (0x10001768..0x10001773).
    s.penX += x - x0;
    s.penY += y - y0;
}

void TextLayer::clear() {
    if (frozenLayers) return;
    // TextClear (0x10001622): the text (ext+0x0c) is freed, the pen goes to (0, 0), and the layer's own command
    // gets "FillRect" with the text colour's RGB (0x100017c0), which falls to D3D9Layer's FillRect: every texel is
    // that colour at alpha 0. Its result (FillRect's != 0) is read by no caller.
    state_->text.clear();
    state_->penX = state_->penY = 0;
    fill(state_->colour & 0xffffff);
}

void TextLayer::fill(uint32_t argb) {
    if (frozenLayers) return;
    // D3D9Layer FillRect (0x100021b6 -> 0x10003066): every texel of the whole texture, the rectangle ignored.
    TextBitmap& bm = state_->writable();
    const size_t w = static_cast<size_t>(bm.textureWidth);
    for (size_t y = 0; y < bm.rows.size(); ++y) {
        if (bm.rows[y] == filledRow(argb)) continue;
        std::fill_n(bm.argb.begin() + static_cast<ptrdiff_t>(y * w), w, argb);
        bm.rows[y] = filledRow(argb);
    }
    bm.version = nextVersion();
}

std::shared_ptr<const TextBitmap> TextLayer::bitmap() const { return state_->bitmap; }

LayerSource TextLayer::source() const {
    LayerSource s;
    s.kind = LayerSource::Kind::Text;
    s.text = bitmap();
    s.width = width_;
    s.height = height_;
    return s;
}

// ---- Shift-JIS ----

namespace {

// MultiByteToWideChar(932, MB_PRECOMPOSED | MB_ERR_INVALID_CHARS) on one byte or one pair: the unit, or 0 where it
// fails. Inferred (Windows' code page 932 table is outside the binaries): Nyanroid's CP932 table (common/sjis), which
// maps every byte that is not a lead byte (0x80 to U+0080, 0xa0 and 0xfd..0xff to U+F8F0..U+F8F3) and leaves the
// pairs no code is assigned to (e.g. rows 0x85, 0x86, 0xeb, 0xec, 0xef, a trail byte under 0x40 or 0x7f) unmapped.
char16_t cp932Unit(std::string_view bytes) {
    const std::u32string c = utf8To32(sjisToUtf8(bytes));
    return c.size() == 1 && c[0] != 0xfffd && c[0] < 0x10000 ? static_cast<char16_t>(c[0]) : char16_t{0};
}

// The C runtime's lead bytes for code page 932 (its mbctype, _M1): 0x81..0x9f and 0xe0..0xfc.
bool cp932Lead(uint8_t b) { return (b >= 0x81 && b <= 0x9f) || (b >= 0xe0 && b <= 0xfc); }

}  // namespace

WideText appendTextWide(std::string_view bytes) {
    // FUN_10004070 -> FUN_10004000 -> FUN_10004c50: std::locale("japanese") (the name at sh 0x1006e7c8, LC_ALL;
    // FUN_100035b0), its codecvt<wchar_t, char, mbstate_t> facet (vtable sh 0x1006b428; _Cvtvec LCID 0x411, page
    // 932), then the loop FUN_10004fc0 (sh; sp FUN_10004f10, se FUN_10004ee0, sa FUN_10004f10, the same code). The
    // C++ library and the C runtime are Visual Studio 2008's, linked into Script.dll; the four builds' loop, do_in
    // (sh 0x10003bc0) and _Mbrtowc (sh 0x1004202f, sp 0x10037827, se 0x1003b093, sa 0x1003c2a1) are the same code.
    //
    // The loop (10004ffa..10005142): state = 0, a 0x100-unit buffer on the stack (ESP+0x6c, not cleared); do_in(state,
    // from = the string, end = from + size, &from_next, buffer, buffer + 0x100, &to_next); the units made appended to
    // the result; 0 (ok) ends; 2 (error) throws (10005131: runtime_error "codecvt error", _CxxThrowException); any
    // other result calls do_in again with the same state but from the string's start again ([ESP+0x18], set once at
    // 10005065), not from_next.
    // do_in (10003bc0..10003c6c): result = partial if there are bytes, else ok; while to_next != buffer end:
    // n = _Mbrtowc(to_next, from_next, end - from_next, state): -2: from_next = end, return result; -1: return error;
    // 0 at a NUL: n = strlen + 1; else from_next += n, to_next += 1, result = ok, return ok at the end. A full buffer
    // returns ok (0x100 units; the rest is dropped).
    // _Mbrtowc (1004202f..1004219e): n = 0 or a NUL: 0. With no lead byte stored (state 0): a byte the C runtime's
    // CP932 table says is no lead byte -> MultiByteToWideChar(932, 9, s, 1): 1, or -1 where it fails; a lead byte with
    // fewer than 2 bytes left -> the lead stored in the state, -2; else MultiByteToWideChar(s, 2) -> 2, and where it
    // fails 2 all the same when s[1] is not NUL (the unit left as the buffer held it), -1 when it is. With a lead
    // stored: the byte after it -> MultiByteToWideChar(state, 2) -> 2 (not 1), or the state cleared and -1.
    //
    // Nothing up the chain catches the throw: FuncInfo 0x10075a98 (the loop), 0x10075bf0 (10004c50), 0x10075c1c
    // (10004000), 0x10075c48 (10004070) and 0x10075d68 (AppendTextA 100088f0) have no try blocks, Script.dll's only
    // try blocks are in the C++ library's own code (locale and string helpers that rethrow), and Himorogi's frame
    // thread FUN_10009570 has none (status doc 11b). An unhandled C++ exception ends the process (terminate ->
    // abort, or the system's unhandled-exception end): class A.
    WideText out;
    const size_t n = bytes.size();
    size_t i = 0;
    while (i < n && out.text.size() < 0x100) {
        const auto b = static_cast<uint8_t>(bytes[i]);
        if (!cp932Lead(b)) {
            // Every byte that is no lead byte maps (the code page's single-byte table is full).
            out.text += cp932Unit(bytes.substr(i, 1));
            ++i;
            continue;
        }
        if (i + 1 == n) {
            if (i > 0) break;  // -2 after a unit: do_in returns ok, the lead byte dropped
            // A string that is only a lead byte: do_in returns partial (nothing made), the lead kept in the state.
            // The second do_in starts at the string again: the lead pairs with itself.
            if (cp932Unit(std::string{static_cast<char>(b), static_cast<char>(b)}) == 0) {
                out.end = WideText::End::Terminate;
                out.why = "AppendTextA's codecvt fails on a lone lead byte paired with itself (the second do_in "
                          "starts at the string again): \"codecvt error\" is thrown (sh 0x10005142) and nothing "
                          "catches it";
                return out;
            }
            // The pair converts and _Mbrtowc returns 2: from_next is one byte past the end, so do_in walks on
            // over the std::string's buffer past its NUL (stack bytes the binaries do not settle) until 0x100 units
            // are made or a pair fails.
            out.end = WideText::End::Unsettled;
            out.why = "AppendTextA's codecvt walks past a lone lead byte paired with itself into the stack bytes "
                      "after the string";
            return out;
        }
        const char16_t u = cp932Unit(bytes.substr(i, 2));
        if (u == 0) {
            // A pair code page 932 has no code for: _Mbrtowc returns 2 all the same (the trail byte is not NUL) and
            // the unit is whatever the stack buffer held (MultiByteToWideChar failed).
            out.end = WideText::End::Unsettled;
            out.why = "AppendTextA's codecvt meets a Shift-JIS pair code page 932 has no code for: the unit is the "
                      "stack buffer's old contents";
            return out;
        }
        out.text += u;
        i += 2;
    }
    return out;
}

}  // namespace nyan::ig
