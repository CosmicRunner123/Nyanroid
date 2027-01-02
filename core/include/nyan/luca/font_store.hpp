#pragma once

// The fonts of a running game: one face each for Japanese with English and for Chinese, chosen by the player, and what
// draws and measures plain strings with a font. Text with tags is a Text (text_object.hpp).

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/text_layout.hpp"
#include "nyan/luca/text_tags.hpp"

namespace nyan::luca {

// Where the exes differ in drawing text.
struct TextDrawRules {
    // The picture of a glyph is taken one pixel further inside its cell (CARTAGRA.exe 0x1401d57b0, 0x140149ad0, AIR.exe
    // 0x140176840, 0x1400f0320).
    bool innerCell = false;
    // KOUSAI_TOSHI.exe: the numbers of its fonts are sixteenths of a pixel, and its pictures are as high as their cells
    // (0x140121f20, 0x1401b5970).
    bool sixteenths = false;
    // Each character's font is looked for with the character in every language, else only in Chinese texts.
    bool fontByCharacter = false;
    // U+2014 is a dash that joins the one before it, as U+2015 is everywhere: TextRules has the same for the layout.
    bool emDashJoins = false;
    // Plain strings: kerned as the font is and then scaled, not as a font of the drawn size would be (CARTAGRA.exe 0x14014a610
    // and the others, except the outline of 4).
    bool kernsByFont = false;
    // Plain strings take a character from the patch font of the size if that has it, as texts do everywhere (CARTAGRA.exe, font
    // +0x50140).
    bool patchInStrings = false;
    // U+00A0 is as wide as a space (CARTAGRA.exe 0x140153a80, LUNARiA.exe 0x1400f5c30, AIR.exe 0x1400f9620).
    bool noBreakSpace = false;
    // The scroll bar of a text lies behind its lines, not over them (CARTAGRA.exe 0x1401cf150, LUNARiA.exe 0x14016c910, AIR.exe
    // 0x140171870).
    bool barBehindText = false;
    // An empty line is 0 wide where lines are centred, whatever width was set for it (CARTAGRA.exe 0x1401cf150).
    bool emptyLineHasNoWidth = false;
    // The pictures in a line move down by what the line keeps free above it, as its characters do (not in CARTAGRA.exe
    // 0x1401d57b0).
    bool iconsBelowSpace = true;
    // A ruby font of its own, vertical text, and fonts for it.
    bool vertical = false;
    // The fonts of SYSFONT.PAK and SYSFONT_ZC.PAK.
    bool systemFonts = false;
    // The pictures of all faces lie behind the tables in the same archive, not in archives with ids 100 apart: LOOPERS.
    bool facesInArchive = false;
    // LITBUS_WIN32.exe: the tables have no columns, and lines of text are drawn by early_text_draw.cpp.
    bool early = false;
};
TextDrawRules textDrawRulesFor(LucaGame game);
// What a text box begins with, and which rules (text_tags.hpp) its layout follows.
TextDefaults textDefaultsFor(LucaGame game);

// How a plain string is drawn.
struct StringLook {
    // Of a full-width character. The same value for both keeps the font's proportions.
    float width = 0.0f, height = 0.0f;
    // Of each character: top left, top right, bottom left, bottom right.
    std::array<uint32_t, 4> colors{0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};
    // The exes have functions of their own for four colours. They cut a character that is not as wide as high out of the
    // picture one column narrower, and know no `spaceWidth`.
    bool gradient = false;
    int spacing = 0;     // after every character, in pixels of the height
    int spaceWidth = 0;  // of U+0020, in pixels of the font's size; 0 = as the language has it
    // Outline of 2: the copy one pixel to the right is drawn three times (CARTAGRA.exe 0x14014cc10, the button guide's texts).
    bool heavyRight = false;
    int language = kTextDefaultLanguage;  // -1 = the current one (CARTAGRA.exe's outlines and `spaceWidth` can have another)

    static StringLook plain(float size, uint32_t color) { return {size, size, {color, color, color, color}}; }
    static StringLook plain(float width, float height, uint32_t color) { return {width, height, {color, color, color, color}}; }
    static StringLook four(float size, const std::array<uint32_t, 4>& colors) { return {size, size, colors, true}; }
};

// How the keywords in a text ($K) look in LITBUS_WIN32.exe; every text box shares it.
struct KeywordLook {
    bool marked = false;        // 0x88e5a8, a setting: they are underlined
    int chosen = 0;             // 0x9be2c4: the one the player has selected, which glows; 0 = none
    int glow = 0;               // 0x9be2c0: how strongly, to 255
    uint32_t colour = 0xffffffff;      // of the glow: that of texts already read (slot 0 of cDefine)
    uint32_t textColour = 0xffffffff;  // of the selected keyword itself (0xf5e934)
};

class FontStore {
public:
    explicit FontStore(Services& services);
    ~FontStore();
    FontStore(const FontStore&) = delete;
    FontStore& operator=(const FontStore&) = delete;

    // Reads the tables of all sizes and the pictures of the faces in Services::options. Kanon.exe 0x1400ec570, CARTAGRA.exe
    // 0x140143900 and, for the system fonts, 0x1403388b0.
    void load();
    // Fonts from elsewhere instead: for tests.
    void use(TextFonts fonts) { fonts_ = std::move(fonts); }
    // Asks the loader for the glyph pictures of a face; ready() tells when they are there, and is to be asked every frame: it
    // keeps those that have come until setFace() has used them, for all of them are more than the loader holds by itself (the
    // exe's cache has room for them). Kanon.exe 0x1400f11b0, 0x1400f12f0.
    void requestFace(int face, bool chinese = false);
    bool ready();
    // Takes that face; what is missing is read now. The widths are those of every face, so no text needs a new layout.
    // Kanon.exe 0x1400f0e70 (Japanese and English), 0x1400f0ab0 (Chinese).
    void setFace(int face, bool chinese = false);
    int face(bool chinese = false) const { return faces_[chinese ? 1 : 0]; }

    // Once a frame: the glyph pictures of the sizes that texts have asked for since are read ahead of their drawing. (The exes
    // have all of them from the start.)
    void frame();

    // The language of the texts, which "-1" stands for: also sets Services::language. Kanon.exe 0x140514d64.
    void setLanguage(int language);

    const TextFonts& fonts() const { return fonts_; }
    // Kanon.exe 0x1400f0ca0. `language` -1 = the current one; ch < 0: any character
    // (0x140056790 is that, for a size in the current language).
    const TextFont* find(int size, int language = kTextDefaultLanguage, int ch = -1, int family = 0) const;
    // CARTAGRA.exe's fonts for its own screens, by size (18, 20, 40, 42, 44; Chinese 42, 44): 0x1417c1c38 and on; nullptr if
    // the game has none of the size.
    const TextFont* systemFont(int size, bool chinese = false) const;
    // The one for vertical text (0x1417c1cb0). The exe asks for a table that none of its archives has and goes on with a
    // font of nothing but zeros; so does this. nullptr without system fonts.
    const TextFont* verticalSystemFont() const { return rules_.systemFonts ? &emptyFont_ : nullptr; }

    const TextDrawRules& rules() const { return rules_; }
    // What every new text box begins with, from the game's settings (cDefine).
    TextDefaults defaults;
    // Where texts take names and values from: the script's variables. The engine sets it.
    TextFill fill;

    // ---- what a text asks while it is drawn; the engine sets them. No function: no.

    // Two outlines are left out while the game hurries (Text::kSoftShadow, kGlow): skipping, or rewinding that goes on (`skips`,
    // Script::rewindGoesOn(), Kanon.exe 0x140095700); the system menu stands on the screen (`logMoves`, SystemMenu::atRest(),
    // 0x1401758f0, CARTAGRA.exe 0x140023980); the message log does (`choiceMoves`, MessageLog::atRest(), in 0x140175b90,
    // CARTAGRA.exe 0x1400239e0).
    std::function<bool()> skips, logMoves, choiceMoves;
    KeywordLook keywords;
    // How much lower lines of text are drawn while the scene is moved as a whole: Kanon.exe 0x140b9d67c, CARTAGRA.exe
    // 0x140be08a0, LUNARiA.exe 0x140ba2cc8, AIR.exe 0x140ba8088, which is ImageWorld::shiftY (image_layer.hpp).
    const float* sceneShift = nullptr;

    // ---- one character

    // Kanon.exe 0x1400fac80: from the pen to the next character, in pixels of the font's size.
    int advance(const TextFont& font, char32_t ch, int language = kTextDefaultLanguage, int spaceWidth = 0) const;
    // One character: the whole glyph (sourceWidth 0) or a part of it, from sourceX on. Returns where the next one goes.
    // Kanon.exe 0x1400f1aa0 (one colour), 0x1400f1da0 (four), CARTAGRA.exe 0x140149ad0, 0x140149dc0.
    float character(const TextFont& font, char32_t ch, int language, const StringLook& look, float x, float y, float sourceX = 0.0f,
                    float sourceWidth = 0.0f);

    // ---- strings. An opening bracket at the beginning stands half a character further to the left.

    // One size, one colour, dashes not joined. Kanon.exe 0x1400f2520.
    void draw(const TextFont& font, float x, float y, float size, uint32_t color, std::u16string_view text);
    // Any look. Kanon.exe 0x1400f27d0 (a gradient over each character), 0x1400f2b90 (another width), 0x1400f2f60 (spaces),
    // 0x1400f3330 and 0x1400f3740 (spacing).
    void draw(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text);
    // An outline `reach` pixels wide (2, 3 or 4) without the text itself, which the caller draws over it. The one of 3 is
    // kerned without what is special to a language ("!" in English, marks in Chinese): it doesn't lie quite below its text.
    // Kanon.exe 0x1400f3b50, 0x1400f4570, 0x1400f4fb0 (2), 0x1400f5a00, 0x1400f66b0, 0x1400f7370 (3), 0x1400f8150,
    // 0x1400f9070 (4).
    void drawOutline(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text, int reach);
    // The same three around x. Kanon.exe 0x1400faa00; 0x1400faab0 and 0x1400fab90; 0x1400f8050.
    void drawCentred(const TextFont& font, float x, float y, float size, uint32_t color, std::u16string_view text);
    void drawCentred(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text);
    void drawOutlineCentred(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text, int reach);

    // How wide a string becomes. An opening bracket at the beginning and a closing one or a comma at the end count half.
    // Kanon.exe 0x1400f9fa0; with a space width 0x1400fa310; with spacing 0x1400fa680.
    int width(const TextFont& font, float size, std::u16string_view text, int language = kTextDefaultLanguage) const;
    int width(const TextFont& font, float size, std::u16string_view text, int spacing, int spaceWidth) const;

private:
    struct Sheets;

    int languageOr(int language) const { return language == kTextDefaultLanguage ? fonts_.language : language; }
    int pictureOf(TextFonts::List list, const TextFont& font, int face) const;
    const Texture* openSheet(int id, bool now = false);  // now: it is on the screen
    void loadSystemFonts();
    float startOf(float x, const StringLook& look, std::u16string_view text) const;
    float kerned(const TextFont& font, float x, const StringLook& look, char32_t left, char32_t right, int language, bool byFont) const;
    const TextFont& fontWith(const TextFont& font, char32_t ch) const;
    void drawString(const TextFont& font, float x, float y, const StringLook& look, std::u16string_view text, bool joinDashes);
    int measured(const TextFont& font, float size, std::u16string_view text, int language, int spacing, int spaceWidth) const;

    Services& services_;
    TextDrawRules rules_;
    TextFonts fonts_;
    std::array<int, 2> faces_{-1, -1};
    struct Wanted {  // a picture asked for
        int id = 0;
        bool kept = false;
    };
    void letGo();
    std::vector<Wanted> wanted_;
    std::vector<TextFont> system_, systemChinese_;
    TextFont emptyFont_;
    std::set<const Texture*> expected_;  // the pictures frame() has seen to
    std::unique_ptr<Sheets> sheets_;  // the glyph pictures, held as long as they are used
};

}  // namespace nyan::luca
