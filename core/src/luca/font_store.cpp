#include "nyan/luca/font_store.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

namespace {

constexpr char32_t kSpace = 0x20, kWideSpace = 0x3000, kNoBreakSpace = 0xa0, kDash = 0x2015;

// The characters that are drawn with the whole cell when nothing narrower was asked for: digits, letters, full-width
// digits, hiragana but the first small one to katakana. (Kanon.exe 0x1400f1aa0.)
bool fillsCell(char32_t c) {
    return (c >= U'0' && c <= U'9') || (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || (c >= 0xff10 && c <= 0xff19) ||
           (c >= 0x3042 && c <= 0x30f6);
}

bool opens(char32_t c) { return charClass(c) == kCharOpen && !isHalfWidth(c); }
bool closes(char32_t c) {
    const int k = charClass(c);
    return (k == kCharClose || k == kCharStop) && !isHalfWidth(c);
}

uint32_t faded(uint32_t color, int shift, uint32_t mask) { return (color >> shift & mask) | (color & 0xffffff); }

StringLook inOneColour(StringLook look, uint32_t color) {
    look.colors = {color, color, color, color};
    look.gradient = false;
    return look;
}

TextFonts::List mainList(bool chinese) { return chinese ? TextFonts::kChinese : TextFonts::kMain; }
// The lists that change their typeface together. (planetarian_SnowGlobe.exe 0x1400414b0: the Chinese ones have one setting.)
std::vector<TextFonts::List> listsOf(bool chinese) {
    if (chinese) return {TextFonts::kChinese, TextFonts::kChinesePatch, TextFonts::kTraditional, TextFonts::kTraditionalPatch};
    return {TextFonts::kMain, TextFonts::kPatch};
}

}  // namespace

// ---- The games ----

TextDrawRules textDrawRulesFor(LucaGame game) {
    TextDrawRules r;
    switch (game) {
        case LucaGame::KousaiToshi:
            r.sixteenths = true;
            r.innerCell = r.fontByCharacter = r.emDashJoins = r.kernsByFont = r.patchInStrings = r.noBreakSpace = true;
            r.barBehindText = r.emptyLineHasNoWidth = true;
            r.iconsBelowSpace = false;
            break;
        case LucaGame::Cartagra:
            r.innerCell = r.fontByCharacter = r.emDashJoins = r.kernsByFont = r.patchInStrings = r.noBreakSpace = true;
            r.vertical = r.systemFonts = r.barBehindText = r.emptyLineHasNoWidth = true;
            r.iconsBelowSpace = false;
            break;
        // planetarian_SnowGlobe.exe 0x1400f5eb0, 0x1400fe830, 0x1401803d0, 0x14017ac90: as AIR.exe, but for these two.
        case LucaGame::SnowGlobe: r.emDashJoins = r.emptyLineHasNoWidth = true; [[fallthrough]];
        case LucaGame::Air: r.innerCell = r.noBreakSpace = r.barBehindText = true; break;
        case LucaGame::Lunaria: r.noBreakSpace = r.barBehindText = true; break;
        // Not checked in SummerPocketsRB.exe: it has neither vertical nor system fonts (files.md) and Kanon's character
        // tables with the no-break space, so it is taken to draw as LUNARiA.exe does (guess).
        // Its strings may use the patch font: it is the one game that has one for Japanese, and without it two characters
        // would stay blank (guess).
        // fitted: PC screenshots: the characters lie one pixel within their cells, as CARTAGRA.exe and AIR.exe read them.
        case LucaGame::SummerPocketsRB: r.innerCell = r.noBreakSpace = r.patchInStrings = r.barBehindText = true; break;
        // Not checked in LOOPERS.exe: its drawing is taken from LUNARiA.exe (guess); where the pictures lie is data.
        case LucaGame::Loopers: r.noBreakSpace = r.barBehindText = r.facesInArchive = true; break;
        // LITBUS_WIN32.exe 0x444da0: 11 tables, 4 times 11 pictures, and one size of the first face once more.
        case LucaGame::LittleBusters: r.facesInArchive = r.early = true; break;
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x1400ede20, 0x1400f6550, 0x140171ba0, 0x14016cea0
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return r;
}

// cDefine's constructors and what the games put into them: Kanon.exe, CARTAGRA.exe, LUNARiA.exe 0x1402de920, AIR.exe
// 0x1402f1e50.
TextDefaults textDefaultsFor(LucaGame game) {
    TextDefaults d;
    d.rules = textRulesFor(game);
    switch (game) {
        case LucaGame::KousaiToshi:
        case LucaGame::Cartagra:
            d.commaKeep = 50;
            [[fallthrough]];
        // As every game made for 1920 x 1080 (guess, not checked in SummerPocketsRB.exe and LOOPERS.exe).
        case LucaGame::SummerPocketsRB:
        case LucaGame::Loopers:
        case LucaGame::Lunaria:
            d.rubySize = d.rubyHeight = 20;
            d.rubyPitch = 22;
            break;
        case LucaGame::LittleBusters:  // fixed numbers in 0x475630 and 0x484160
            d.rubySize = d.rubyPitch = d.rubyHeight = 14;
            break;
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x1402d4380
            d.rubySize = d.rubyHeight = 20;
            d.rubyPitch = 21;
            d.closeKeep = d.commaKeep = 66;
            break;
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x1402faa00
            d.rubySize = d.rubyHeight = 15;
            d.rubyPitch = 17;
            break;
        case LucaGame::Kanon:
        case LucaGame::Air:
        case LucaGame::Unknown: break;
    }
    return d;
}

// ---- Loading ----

struct FontStore::Sheets {
    std::map<int, TextureRef> held;  // by the picture's id
};

FontStore::FontStore(Services& services)
    : defaults(textDefaultsFor(services.game)), services_(services), rules_(textDrawRulesFor(services.game)), sheets_(std::make_unique<Sheets>()) {
    fonts_.kern.wide = services.width == 1920;  // Kanon.exe 0x1400efa90
    fonts_.kern.rules = defaults.rules;
    fonts_.language = static_cast<int>(services.language);
    emptyFont_.glyphs.assign(0x10000, 0);
}

FontStore::~FontStore() { letGo(); }

void FontStore::setLanguage(int language) {
    services_.language = static_cast<Language>(language);
    fonts_.language = language;
}

int FontStore::pictureOf(TextFonts::List list, const TextFont& font, int face) const {
    if (rules_.facesInArchive) return font.id + (face + 1) * static_cast<int>(fonts_.list(list).size());
    return GameFiles::glyphPicture(font.id, face);
}

void FontStore::load() {
    const auto read = [&](TextFonts::List list, std::vector<GameFiles::FontFile> files) {
        // LITBUS_WIN32.exe keeps the archive's order: a size that is missing is drawn with the first table.
        if (rules_.early) std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
        std::vector<TextFont>& fonts = fonts_.list(list);
        fonts.clear();
        for (const GameFiles::FontFile& f : files) {
            const auto file = services_.loader->read(FileKind::Fonts, f.id);
            if (file == nullptr) fail("A font table can't be read: " + std::to_string(f.id));
            TextFont font = TextFont::read(file->data, f.id, rules_.early ? FontInfo::Form::Early : rules_.sixteenths ? FontInfo::Form::Sixteenths : FontInfo::Form::Plain);
            font.vertical = list == TextFonts::kVertical;
            // LOOPERS' archive ends with one of its tables and pictures once more.
            if (rules_.facesInArchive && std::any_of(fonts.begin(), fonts.end(), [&](const TextFont& o) { return o.size == font.size; })) continue;
            fonts.push_back(std::move(font));
        }
    };
    const GameFiles::FontLists& files = services_.files->fonts();
    sheets_->held.clear();
    expected_.clear();
    faces_ = {-1, -1};
    read(TextFonts::kMain, files.japanese);
    read(TextFonts::kPatch, files.japanesePatch);
    read(TextFonts::kVertical, files.vertical);
    read(TextFonts::kChinese, files.chinese);
    read(TextFonts::kChinesePatch, files.chinesePatch);
    read(TextFonts::kTraditional, files.traditional);
    read(TextFonts::kTraditionalPatch, files.traditionalPatch);
    if (fonts_.list(TextFonts::kMain).empty()) fail("The game has no fonts");

    const int face = services_.options != nullptr ? services_.options->font : 0;
    const int chineseFace = services_.options != nullptr ? services_.options->secondFont : 0;
    setFace(face, false);
    if (!fonts_.list(TextFonts::kChinese).empty()) setFace(chineseFace, true);
    if (rules_.systemFonts) loadSystemFonts();
}

void FontStore::requestFace(int face, bool chinese) {
    letGo();
    face = GameFiles::usedFace(face, fonts_.list(mainList(chinese)).size());
    for (TextFonts::List list : listsOf(chinese))
        for (const TextFont& f : fonts_.list(list))
            if (!services_.host || !services_.host->preparesPictures() || f.wanted) wanted_.push_back({pictureOf(list, f, face)});
    for (const Wanted& w : wanted_) services_.loader->request(FileKind::Fonts, w.id);
}

bool FontStore::ready() {
    bool all = true;
    for (Wanted& w : wanted_) {
        if (w.kept) continue;
        if (services_.loader->loaded(FileKind::Fonts, w.id)) {
            services_.loader->keep(FileKind::Fonts, w.id);
            w.kept = true;
        } else {
            all = false;
            services_.loader->request(FileKind::Fonts, w.id);  // it may have come and gone
        }
    }
    return all;
}

void FontStore::letGo() {
    for (const Wanted& w : std::exchange(wanted_, {}))
        if (w.kept) services_.loader->release(FileKind::Fonts, w.id);
}

void FontStore::setFace(int face, bool chinese) {
    // At its end the exe takes what is held as used, whether the face is a new one or not: a finger put down while the box asked
    // to wait does nothing to the page. (Kanon.exe 0x1400f0e70, CARTAGRA.exe 0x140148870, LUNARiA.exe 0x1400ebe70, AIR.exe
    // 0x1400ef350.)
    if (Input* input = services_.input) {
        input->keys.use(input->keys.held);
        input->pointers.use(0);
    }
    // The exe limits the face by the number of sizes. (The Chinese one here, the other one when the game starts.)
    face = GameFiles::usedFace(face, fonts_.list(mainList(chinese)).size());
    int& now = faces_[chinese ? 1 : 0];
    if (now == face) return letGo();
    std::vector<TextFonts::List> lists = listsOf(chinese);
    if (!chinese) lists.push_back(TextFonts::kVertical);  // CARTAGRA.exe 0x140148870
    for (TextFonts::List list : lists) {
        for (TextFont& f : fonts_.list(list)) {
            // A picture that can't be read leaves the font without one: its characters take their room and are not seen.
            if (now >= 0) sheets_->held.erase(pictureOf(list, f, now)), expected_.erase(f.sheet);
            f.sheet = openSheet(pictureOf(list, f, face), f.wanted);
            if (f.early && f.sheet != nullptr && f.cell != 0) f.columns = f.sheet->width / f.cell;  // LITBUS_WIN32.exe 0x4456a0
        }
    }
    now = face;
    letGo();
}

const Texture* FontStore::openSheet(int id, bool now) {
    TextureRef ref;
    if (now || !services_.textures->promiseGlyphs(ref, id)) {
        if (services_.loader->read(FileKind::Fonts, id) == nullptr) return nullptr;
        if (!services_.textures->openGlyphs(ref, id) || !ref) return nullptr;
    }
    const Texture* texture = ref.texture();
    sheets_->held[id] = std::move(ref);
    return texture;
}

// CARTAGRA.exe 0x1403388b0. It finds the pictures by names; they lie behind the archive's tables, in their order.
void FontStore::loadSystemFonts() {
    const GameFiles& files = *services_.files;
    const auto read = [&](std::vector<TextFont>& to, const std::string& prefix) {
        to.clear();
        std::vector<int> ids;
        for (int size : {18, 20, 40, 42, 44})
            if (const std::optional<int> id = files.find(FileKind::Fonts, prefix + "infosys" + std::to_string(size))) ids.push_back(*id);
        if (ids.empty()) return;
        const int first = *std::min_element(ids.begin(), ids.end());
        int tables = 0;
        while (files.name(FileKind::Fonts, first + tables).starts_with(prefix + "info")) ++tables;
        for (int id : ids) {
            const auto file = services_.loader->read(FileKind::Fonts, id);
            if (file == nullptr) continue;
            to.push_back(TextFont::read(file->data, id));
            to.back().sheet = openSheet(id + tables);
        }
    };
    read(system_, "");
    read(systemChinese_, "zc_");
}

void FontStore::frame() {
    const auto expect = [&](std::vector<TextFont>& fonts) {
        for (const TextFont& f : fonts) {
            if (!f.wanted || !f.sheet || expected_.contains(f.sheet)) continue;
            expected_.insert(f.sheet);
            for (const auto& [id, ref] : sheets_->held)
                if (ref.texture() == f.sheet) services_.textures->expectGlyphs(id);
        }
    };
    for (int i = 0; i < TextFonts::kLists; ++i) expect(fonts_.list(static_cast<TextFonts::List>(i)));
    expect(system_), expect(systemChinese_);
}

const TextFont* FontStore::systemFont(int size, bool chinese) const {
    for (const TextFont& f : chinese ? systemChinese_ : system_) {
        if (f.size != size) continue;
        f.wanted = true;
        return &f;
    }
    return nullptr;
}

const TextFont* FontStore::find(int size, int language, int ch, int family) const {
    return fonts_.find(family, size, ch, languageOr(language));
}

// ---- One character ----

int FontStore::advance(const TextFont& font, char32_t ch, int language, int spaceWidth) const {
    if (ch == kNoBreakSpace && rules_.noBreakSpace) ch = kSpace;
    return font.advanceOf(ch, defaults.rules.asOfThree(languageOr(language)), spaceWidth);
}

float FontStore::character(const TextFont& font, char32_t ch, int language, const StringLook& look, float x, float y, float sourceX,
                           float sourceWidth) {
    const float size = static_cast<float>(font.size);
    const float h = look.height == 0.0f ? size : look.height, w = look.width == 0.0f ? h : look.width;
    const float wide = static_cast<float>(advance(font, ch, language, look.gradient ? 0 : look.spaceWidth));
    const float next = x + wide * w / size;
    if (ch == kSpace || font.sheet == nullptr) return next;

    float from = sourceWidth == 0.0f ? wide : sourceWidth, shown = wide;
    if (!rules_.sixteenths && fillsCell(ch) && from == wide) from = shown = size;
    const size_t glyph = ch < font.glyphs.size() ? font.glyphs[ch] : 0;
    const int border = rules_.innerCell ? 1 : 0, columns = font.columns, at = static_cast<int>(glyph);
    float u = static_cast<float>((columns != 0 ? at % columns * font.cell : 0) + border) + sourceX;
    const float v = static_cast<float>((columns != 0 ? at / columns * font.cell : 0) + border);
    const int shift = glyph < font.shift.size() ? font.shift[glyph] : 0;
    float top = y + static_cast<float>(shift) * h / size, left = x, tall = size;
    float broad = shown * w / size;
    if (rules_.sixteenths) {  // KOUSAI_TOSHI.exe 0x140121f20
        const int bearing = glyph < font.bearing.size() ? font.bearing[glyph] : 0;
        top = y + static_cast<float>(shift) * h / size * 0.0625f;
        left = x + static_cast<float>(bearing) * w / size * 0.0625f;
        tall = static_cast<float>(font.cell - 1);
    }
    if (w != h) {  // one column more on the left, which such a character would lack
        left -= w / h;
        broad += w / h;
        u -= 1.0f;
        if (!look.gradient) from += 1.0f;
    }
    services_.canvas->glyph(font.sheet, kModeNormal, look.colors, left, top, broad, tall * h / size, u, v, from, tall);
    return next;
}

// ---- Strings ----

const TextFont& FontStore::fontWith(const TextFont& font, char32_t ch) const {
    if (!rules_.patchInStrings || ch == kSpace || ch >= 0x10000) return font;
    using Lists = TextFonts;
    for (const auto& [mainOnes, patches] : {std::pair{Lists::kMain, Lists::kPatch}, {Lists::kChinese, Lists::kChinesePatch},
                                            {Lists::kTraditional, Lists::kTraditionalPatch}}) {
        const std::vector<TextFont>& main = fonts_.list(mainOnes);
        if (&font < main.data() || &font >= main.data() + main.size()) continue;
        for (const TextFont& p : fonts_.list(patches))
            if (p.size == font.size && p.glyphs[ch] != 0) {
                p.wanted = true;
                return p;
            }
    }
    return font;
}

void FontStore::draw(const TextFont& font, float x, float y, float size, uint32_t color, std::u16string_view text) {
    drawString(font, x, y, StringLook::plain(size, color), text, false);
}

void FontStore::draw(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text) {
    drawString(font, x, y, look, text, true);
}

float FontStore::startOf(float x, const StringLook& look, std::u16string_view text) const {
    if (!opens(text.front())) return x;
    const float half = look.width * 0.5f;
    return x - (look.width == look.height ? static_cast<float>(static_cast<int>(half)) : half);
}

float FontStore::kerned(const TextFont& font, float x, const StringLook& look, char32_t left, char32_t right, int language,
                        bool byFont) const {
    if (byFont)
        return x - static_cast<float>(fonts_.kern(left, right, font.size, language)) * look.width / static_cast<float>(font.size);
    return x - static_cast<float>(fonts_.kern(left, right, static_cast<int>(look.height), language)) * look.width / look.height;
}

void FontStore::drawString(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text, bool joinDashes) {
    text = text.substr(0, text.find(u'\0'));
    if (text.empty()) return;
    const float cut = static_cast<int>(look.height) >= 0x24 ? 2.0f : 1.0f;
    float pen = startOf(x, look, text);
    int dashes = 0;  // of the run so far
    for (size_t i = 0; i < text.size(); ++i) {
        const char32_t c = text[i], next = i + 1 < text.size() ? text[i + 1] : 0;
        // Dashes that make one line have soft ends in their pictures; those are left out where another one follows.
        const TextFont& from = fontWith(font, c);
        if (joinDashes && c == kDash && next == kDash)
            pen = character(from, c, look.language, look, pen + (dashes != 0 ? cut : 0.0f), y, cut, look.height - (cut + cut));
        else if (joinDashes && c == kDash && dashes != 0)
            pen = character(from, c, look.language, look, pen, y, cut, look.height - cut);
        else
            pen = character(from, c, look.language, look, pen, y);
        dashes = c == kDash ? dashes + 1 : 0;
        if (next != 0) pen = kerned(font, pen, look, c, next, languageOr(look.language), rules_.kernsByFont);
        if (look.spacing != 0) pen += static_cast<float>(look.spacing) * look.width / look.height;
    }
    services_.canvas->flushGlyphs();
}

void FontStore::drawOutline(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text, int reach) {
    text = text.substr(0, text.find(u'\0'));
    if (text.empty()) return;
    const uint32_t color = look.colors[0];
    const StringLook near = inOneColour(look, color), far = inOneColour(look, faded(color, 2, 0x3f000000)),
                     farthest = inOneColour(look, faded(color, 3, 0x1f000000));
    float pen = startOf(x, look, text);
    for (size_t i = 0; i < text.size(); ++i) {
        const char32_t c = text[i], next = i + 1 < text.size() ? text[i + 1] : 0;
        const TextFont& from = fontWith(font, c);
        if (c != kSpace && c != kWideSpace) {
            const auto copy = [&](const StringLook& as, float dx, float dy) { character(from, c, look.language, as, pen + dx, y + dy); };
            const auto ring = [&](const StringLook& as, float d) {
                copy(as, -d, -d), copy(as, 0, -d), copy(as, d, -d), copy(as, -d, 0);
                copy(as, d, 0), copy(as, -d, d), copy(as, 0, d), copy(as, d, d);
            };
            if (reach >= 4) ring(farthest, 4);
            if (reach >= 3) ring(far, 3);
            if (reach >= 2) {
                ring(far, 2);
                copy(far, -2, -1), copy(far, 2, -1), copy(far, -2, 1), copy(far, 2, 1);
                copy(far, -1, -2), copy(far, 1, -2), copy(far, -1, 2), copy(far, 1, 2);
            }
            copy(near, -1, -1), copy(near, 0, -1), copy(near, 1, -1), copy(near, -1, 0);
            for (int k = look.heavyRight ? 3 : 1; k > 0; --k) copy(near, 1, 0);
            copy(near, -1, 1), copy(near, 0, 1), copy(near, 1, 1);
        }
        pen += static_cast<float>(advance(from, c, look.language, look.spaceWidth)) * look.width / static_cast<float>(font.size);
        if (next != 0) pen = kerned(font, pen, look, c, next, reach == 3 ? look.language : languageOr(look.language), rules_.kernsByFont && reach < 4);
        if (look.spacing != 0) pen += static_cast<float>(look.spacing) * look.width / look.height;
    }
    services_.canvas->flushGlyphs();
}

// ---- Around a point ----

namespace {
float centred(float x, int width) { return x - static_cast<float>(static_cast<int>(static_cast<float>(width) * 0.5f)); }
}  // namespace

void FontStore::drawCentred(const TextFont& font, float x, float y, float size, uint32_t color, std::u16string_view text) {
    if (!text.empty()) draw(font, centred(x, width(font, size, text)), y, size, color, text);
}

void FontStore::drawCentred(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text) {
    if (text.empty()) return;
    // The exe measures with the width as the size, and with four colours it forgets the spacing.
    const int wide = width(font, look.width, text, look.gradient ? 0 : look.spacing, look.gradient ? 0 : look.spaceWidth);
    draw(font, centred(x, wide), y, look, text);
}

void FontStore::drawOutlineCentred(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text, int reach) {
    if (!text.empty()) drawOutline(font, centred(x, width(font, look.height, text)), y, look, text, reach);
}

int FontStore::width(const TextFont& font, float size, std::u16string_view text, int language) const {
    return measured(font, size, text, languageOr(language), 0, 0);
}

int FontStore::width(const TextFont& font, float size, std::u16string_view text, int spacing, int spaceWidth) const {
    return measured(font, size, text, fonts_.language, spacing, spaceWidth);
}

int FontStore::measured(const TextFont& font, float size, std::u16string_view text, int language, int spacing, int spaceWidth) const {
    text = text.substr(0, text.find(u'\0'));
    const float full = static_cast<float>(font.size), s = size == 0.0f ? full : size;
    const float half = static_cast<float>(static_cast<int>(size * 0.5f));
    float sum = 0.0f;
    for (size_t i = 0; i < text.size(); ++i) {
        const char32_t c = text[i];
        sum += static_cast<float>(advance(fontWith(font, c), c, language, spaceWidth) + spacing) * s / full;
        if (i == 0 && opens(c)) sum -= half;
        if (i + 1 == text.size() && closes(c)) sum -= half;
        if (i + 1 < text.size()) sum -= static_cast<float>(fonts_.kern(c, text[i + 1], font.size, language)) * s / full;
    }
    return static_cast<int>(sum);
}

}  // namespace nyan::luca
