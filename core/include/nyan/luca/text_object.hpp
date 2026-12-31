#pragma once

// A box of text on the screen (class cText, Kanon.exe vtable 0x14048d100): the layout of text_layout.hpp and its drawing.
// Everything a text may be told is a plain member, here and in TextLayout, with its offset in Kanon.exe's object.

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/font_store.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_layout.hpp"

namespace nyan::luca {

class ScriptVm;  // script_vm.hpp

class Text : public ObjectLink, public TextLayout {
public:
    // What a line draws behind its characters (TextLine::style). Any other number: nothing.
    enum LineStyle : int8_t {
        kPlain = 0,
        kOutline = 1,
        kShadow = 2,       // the message window's; 4 is the same
        kSoftShadow = 3,
        kGlow = 5,
        kWideOutline = 10,
        kWiderOutline = 11,
    };

    // The bar that shows how far the text is scrolled (T +0x2ac to +0x2de). Drawn while the text is higher than `height`.
    struct ScrollBar {
        int shown = 0;                    // +0x2c8: 0 none, 1 a flat groove, 2 a rounded one, 3 as if all maxLines were there
        int inverted = 1;                 // +0x2ac: 0 the groove's sides are the other way round
        uint32_t groove = 0x50000000;     // +0x2b0
        uint32_t thumb = 0xffffffff;      // +0x2b4
        uint32_t edge = 0;                // +0x2b8: a line around the thumb, 0 = none
        int height = 0;                   // +0x2bc: 0 = the box's
        int x = 0x16, y = 0;              // +0x2c0, +0x2c4: from the box's right top corner
        int firstLine = -1;               // +0x2cc: the line that stands at the top at the end; -1 = as many as fit
        int width = 0;                    // +0x2d0: 0 = a 64th of the screen
        int radius = 0;                   // +0x2d4: of the thumb's corners, 0 = 4 (8 on larger screens)
        int shine = 0x80;                 // +0x2d8; LITBUS_WIN32.exe always 0xb4
        bool keepDepth = false;           // +0x2dc
        bool atScreenEdge = false;        // +0x2de
        float touchX = 16.0f, touchY = 32.0f;  // +0x3cc, +0x3d0: how much larger the place to touch is, at 1280 pixels
    };

    explicit Text(Services& services);
    ~Text() override;

    // Makes the box, and links the text to the running task, which takes it along when it ends. `capacity` 0: no limit.
    // Kanon.exe 0x140162440, CARTAGRA.exe 0x1401bfb30.
    void create(int boxWidth, int lines, int capacity, int visibleLines = 0);
    // Forgets the text, and where it was scrolled to. Kanon.exe 0x140162c90.
    void clear();
    // Gives everything back (slot 4, Kanon.exe 0x140162fa0).
    void unlink() override;

    // Lays out a text after its names and values have been filled in, and returns the number of lines; an empty one changes
    // nothing. `more` as in TextLayout::layout. Kanon.exe 0x1401634b0, CARTAGRA.exe 0x1401c12f0.
    int setText(std::u16string_view text, int more = 0);
    // The same without the filling in. Kanon.exe 0x140163270; CARTAGRA.exe 0x1401c0b60 fills in "{name}".
    int setRawText(std::u16string_view text, int more = 0);
    // +0x2e8: whose variables the text is filled with. nullptr: the main context's (FontStore::fill), as every text begins. The
    // message log puts the state of each of its entries here.
    ScriptVm* values = nullptr;
    // With `queued` (+0x3f0) texts only wait; they are laid out by the next draw(). Kanon.exe 0x140171b10.
    bool queued = false;
    void layoutQueued();

    // ---- where and how

    int height = 0;       // +0x44: of the box, 0 = its lines
    // +0x64, +0x68: its left top corner; vertical text: the right one. (TextLayout::x is the pen of its layout.)
    int x = 0, y = 0;
    int shiftX = 0, shiftY = 0;  // +0x94, +0x98: of the lines in the box
    Fader<float> scroll;  // +0xa0: the line at the top, counted from the oldest, with its fraction
    bool centred = false;  // +0x37f: every line, however wide
    std::array<int16_t, 4> clip{};  // +0x4c0: x, y, width, height, at first the screen: lines above it are not drawn, and
                                    // what pictures stand in the text are cut to it
    ScrollBar bar;
    // Before the lines are drawn: the scroll as a whole number, the box's height, its lines (+0x500).
    std::function<void(Text&, int scroll, int height, int lines)> onScroll;
    // Draws the bar's groove in place of the one here; may change its alpha and width (+0x540).
    std::function<void(Text&, int& alpha, float& width)> drawBar;

    // Every line, and the name's: a shadow of this colour (Kanon.exe 0x1401707f0), or another style (0x140172270). A shadow
    // with ownShadow -2 is as strong as the colour's alpha (CARTAGRA.exe 0x1401cee40, written out in Kanon.exe 0x1401b94a0).
    void setShadow(uint8_t red, uint8_t green, uint8_t blue);
    void setStyle(int8_t style, uint32_t colour, int16_t ownShadow = -1);
    // Palette entry for all characters of a line. Kanon.exe 0x140170070.
    void setLinePalette(int line, int entry);
    // Kanon.exe 0x14017b190.
    void setLineAlpha(int line, uint8_t alpha);

    // ---- questions. Lines are counted from the oldest.

    int lineTop(int line) const;     // on the screen, scrolled; Kanon.exe 0x14016fff0
    int lineEnd(int line) const;     // right edge of its last character; 0x140170160
    int lineWidth(int line) const;   // 0x1401701d0
    int lineHeightOf(int line) const;  // 0x140170380
    int lineUser(int line, int n) const;  // 0x140170110
    int textHeight() const;          // of the lines the box shows; 0x140170220
    int bottom() const;              // of the last line; 0x140170320
    int visibleGlyphs(const TextLine& line) const;  // without ruby and spaces; 0x14017b1e0
    std::u16string lineText(const TextLine& line) const;  // without ruby; 0x14017b380
    float scrollPixels() const;      // 0x1401703d0
    float lineAt(float y) const;     // the line at this height with its fraction, -1 = none; 0x140170670
    // The first line from which on all the rest fits into the box less `extra`; 0 = everything fits. 0x1401719a0.
    int firstLineToFit(int extra = 0) const;

    // The number of the keyword ($K) at a place on the screen, 0 = none. Only LITBUS_WIN32.exe, 0x47d050.
    int keywordAt(float x, float y) const;

    // Scrolls at once until height y of the text stands at the top. Kanon.exe 0x140170480.
    void scrollTo(float y);

    // ---- wanted by others
    // There is text, laid out or waiting. Kanon.exe 0x14003dfb0 (wanted by MessageLog).
    bool hasText() const { return glyphTotal > 0 || (queued && !queue_.empty()); }

    // ---- drawing

    // Kanon.exe 0x1401709d0, CARTAGRA.exe 0x1401cf080: lays out what waits, moves the scrolling and draws the box.
    void draw(int alpha);
    // `lively` = false: a style may leave something out while the game hurries. Kanon.exe 0x140170a30, CARTAGRA.exe
    // 0x1401cf150 and, for vertical text, 0x14002a960.
    void drawBox(int alpha, bool lively = true);
    // One line where TextLine::x and ::top say (the message window draws its name line like this). Below 0 the alpha is
    // another curve for the outline. Kanon.exe 0x140175b90, CARTAGRA.exe 0x1401d57b0, vertical 0x140023a40.
    void drawLine(TextLine& line, int alpha, bool lively = true);

    // On the screen, from the last drawing; all 0 before it. For TouchAreas.
    TouchAreas::Box box() const { return box_; }            // +0x3ac
    TouchAreas::Box barTouch() const { return barTouch_; }  // +0x3bc: around the scroll bar
    TouchAreas::Box thumb() const { return thumb_; }        // +0x3d4
    // Kanon.exe 0x140170a30 writes +0x130: the scroll at the last drawing; -1 since the text was cleared.
    float drawnScroll() const { return drawnScroll_; }

private:
    std::u16string filled(std::u16string_view text) const;
    struct Pen;
    struct Queued {
        std::u16string text;
        bool raw = false;
    };

    void scrollToTop();
    void drawHorizontal(int alpha, bool lively);
    void drawVertical(int alpha, bool lively);
    void drawScrollBar(int alpha, int boxHeight, int boxTop);
    void drawLineOf(TextLine& line, int alpha, bool lively, bool vertical);
    void placeUpright(Pen& pen);
    void placeBelow(Pen& pen);
    void paint(const Pen& pen);
    // early_text_draw.cpp, for LITBUS_WIN32.exe
    void drawLineEarly(TextLine& line, int alpha, bool lively);
    void placeEarly(Pen& pen);
    void paintEarly(const Pen& pen);
    void paintIcon(const Pen& pen);
    void underline(TextLine& line, int alpha, int top, bool vertical);

    Services& services_;
    std::vector<Queued> queue_;
    TouchAreas::Box box_, barTouch_, thumb_;
    float drawnScroll_ = -1.0f;
};

// Which of three texts stands for a language when its own is missing: English for Chinese, then Japanese, then any.
// Kanon.exe 0x14017d3a0, 0x14017d190, 0x14017d2a0.
int languageWithText(const std::array<std::u16string, kMostLanguages>& texts, int language);

// A plain string in the current language, or in the one that stands for it, with the font for that one. Kanon.exe
// 0x14009a000, LUNARiA.exe 0x140099fe0, AIR.exe 0x14009a480; around x: Kanon.exe 0x14009a170.
void drawTexts(FontStore& fonts, float x, float y, float size, uint32_t color, const std::array<std::u16string, kMostLanguages>& texts);
void drawTextsCentred(FontStore& fonts, float x, float y, float size, uint32_t color, const std::array<std::u16string, kMostLanguages>& texts);
// In any look; the font may be the one for another language than the text's (-1 = the current one). Kanon.exe 0x14009a0a0.
void drawTexts(FontStore& fonts, float x, float y, const StringLook& look, const std::array<std::u16string, kMostLanguages>& texts,
               int fontLanguage = kTextDefaultLanguage);

// The same text in the three languages, of which the current one is drawn: a change of language needs no new layout.
struct LanguageTexts {
    explicit LanguageTexts(Services& services);

    Text& operator[](int language) { return *texts_[static_cast<size_t>(language)]; }
    Text& current();
    // Each behind what its box holds already. Kanon.exe 0x140171ec0, CARTAGRA.exe 0x1401d0740.
    void setTexts(const std::array<std::u16string, kMostLanguages>& texts);
    void draw(int alpha);                                       // 0x140171ff0
    void setShadow(uint8_t red, uint8_t green, uint8_t blue);   // 0x140172060
    void setTitleStyle(uint32_t colour);                        // 0x140172270: a wide outline

private:
    Services& services_;
    std::array<std::unique_ptr<Text>, kMostLanguages> texts_;
};

}  // namespace nyan::luca
