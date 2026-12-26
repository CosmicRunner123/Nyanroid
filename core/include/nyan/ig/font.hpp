#pragma once

// D3D9Font.dll's text layer (InstantiationLayer 0x10001030, the same code in all four builds apart
// from the localiser's edits), with GDI's GetGlyphOutlineW (GGO_GRAY8) emulated on the TrueType font:
// private notes innocentgrey-trace/draw-font.md and draw-text-layout.md.

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/ig/draw.hpp"
#include "nyan/ig/game_files.hpp"

namespace nyan::ig {

// A TrueType face Nyanroid draws with, and the GDI metrics it gives at a pixel height.
class FontFace {
public:
    // Parses a .ttf / .ttc (the face at `index`); throws nyan::Error if it is not one.
    FontFace(Bytes data, int index = 0);
    ~FontFace();
    FontFace(const FontFace&) = delete;
    FontFace& operator=(const FontFace&) = delete;
    const std::string& family() const { return family_; }
    // Implementation (stb_truetype); public so font.cpp's helpers can reach it.
    struct Impl;
    Impl& impl() const { return *impl_; }

private:
    friend class FontLibrary;
    // The face at `index` of a file the faces of a collection share.
    FontFace(std::shared_ptr<const Bytes> data, int index);
    std::unique_ptr<Impl> impl_;
    std::string family_;
};

// The fonts a game's text layers may ask for, by face name: the faces the front end supplies (Nyanroid's
// fonts folder, the user's system fonts) and the game's own font/ folder.
class FontLibrary {
public:
    // Adds every face of a font file.
    void add(Bytes data);
    // The face GDI would pick for a LOGFONT face name and charset; nullptr if none is known.
    const FontFace* find(const std::string& faceUtf8, uint8_t charset) const;
    bool empty() const { return faces_.empty(); }

private:
    std::vector<std::shared_ptr<const FontFace>> faces_;
};

// The LOGFONT fields D3D9Font's SetFont (0x10001810) uses: CreateFontW(lfHeight, 0, 0, 0, 0, italic,
// 0, 0, charset, OUT_TT_PRECIS, 0, PROOF_QUALITY, FIXED_PITCH | FF_MODERN, face). Weight is ignored.
struct FontRequest {
    int32_t height = 0;     // lfHeight (negative: the em height in pixels)
    bool italic = false;
    uint8_t charset = 0;    // 0x80 in Hiver's original build, 0 in the localiser's (P, E, A: 0x10001876)
    std::string face;       // UTF-8; a leading '@' sets the vertical flag (Font+0x58)
};

// What the English releases change in a text layer: the localiser's edits in D3D9Font (P, E, A) and
// Hiver's fan patch (font spoof, character substitution, the vertical flag cleared by its AppendTextA
// detour).
struct FontPatches {
    // The localiser's space advance across a line (11 in P, E, A; 0: the original tmHeight / 2). Down a
    // vertical line the space stays tmHeight / 2 in P and E, whose cave patches only the horizontal branch
    // (0x10001fcc -> .add 0x10017000: ADD EDI,0xB); Automne's in-place edit (0x10001fb6: MOV EAX,0xB before
    // the direction test at 0x10001fbe) gives fixedSpace down a line too (fixedSpaceVertical). Automne has no
    // '@' face, so no shipped path draws its text vertically.
    int fixedSpace = 0;
    bool fixedSpaceVertical = false;
    // P and E: the cave's 5-byte JMP at 0x10001fcc covers 0x10001fce, the join where the horizontal U+3000
    // (0x10001fb4) and the vertical CR / LF (0x10001e54) jump; there the CPU runs the JMP's displacement bytes
    // as PUSH EAX; ADD [EAX],EAX with EAX 0x3000, 0xd or 0, a store into the never-mapped first 64 KB: the
    // game ends. AddText throws nyan::Error there (a diagnosed fault).
    bool caveCoversJoin = false;
    // The fan patch's font_manager.spoof_creation (Hiver): every CreateFont gets this face and charset.
    bool spoof = false;
    std::string spoofFace;
    uint8_t spoofCharset = 0;
    // The fan patch's character_substitution: a UTF-16 unit drawn (glyph and advance) as another.
    std::unordered_map<char16_t, char16_t> substitute;
    bool clearVertical = false;  // the fan patch's AppendTextA detour clears Font+0x58
};

// One D3D9Font layer: its texture (the smallest power of two at or above w x h, A8R8G8B8, filled with 0
// when made), its font, its pen and colour.
class TextLayer {
public:
    TextLayer(int width, int height, const FontLibrary* fonts, const FontPatches* patches);
    int width() const { return width_; }
    int height() const { return height_; }

    // The methods Script.dll calls by name (layer + 0x60 = the command function 0x100012c0, the same bytes in all
    // four builds): Script.dll names only these seven, each with a constant string, always on a D3D9Font layer and
    // only after its null test, and reads no result but GetTextPos's two outputs; so each is a direct call here.
    // A name the command function does not know goes to D3D9Layer's (0x10001654), which does nothing for a name it
    // does not know either and returns 0 (L:0x1000247c); no Script.dll sends one.
    void setFont(const FontRequest& request);       // "SetFont" (0x10001545)
    void setTextPos(int x, int y);                  // "SetTextPos" (0x1000144f)
    void textPos(int& x, int& y) const;             // "GetTextPos" (0x10001481)
    void setTextColor(uint32_t argb);               // "SetTextColor" (0x100014b7)
    void setShadowColor(uint32_t argb);             // "SetShadowColor" (0x100014fe): stored only (nothing draws it)
    void addText(const std::u16string& units);      // "AddText" (0x1000138a): Render 0x10001670, DrawString 0x10001de0
    void clear();                                   // "TextClear" (0x10001622): every texel = colour RGB, alpha 0
    // "GetText" (0x10001367): ext+0x0c, the text AddText has added since the last TextClear (no Script.dll asks).
    const std::u16string& text() const;
    // FillRectLayer(layer, NULL, argb): every texel this colour (the layer is made with 0).
    void fill(uint32_t argb);

    // While one lives, no text layer changes on this thread: every call above that would does nothing. Smooth
    // motion's look at the next frame (smooth.hpp) runs on a copy of the Game that shares the game's own text layers.
    class Frozen {
    public:
        Frozen();
        ~Frozen();
        Frozen(const Frozen&) = delete;
        Frozen& operator=(const Frozen&) = delete;
    };

    // The pixels now, for a draw (shares them until the next change).
    std::shared_ptr<const TextBitmap> bitmap() const;
    // The draw list's source for this layer.
    LayerSource source() const;

private:
    struct State;
    int width_, height_;
    const FontLibrary* fonts_;
    const FontPatches* patches_;
    std::shared_ptr<State> state_;
};

// AppendTextA's conversion of its narrow string (strlen bytes) to the wide string AddText gets: the C++ library's
// codecvt<wchar_t, char> under the "japanese" locale (code page 932), font.cpp appendTextWide. Most strings convert
// (Converted); a few make the DLL throw "codecvt error" with nothing to catch it (Terminate: class A, the process
// ends) or read bytes the binaries do not settle (Unsettled: class B). `why` says which path the DLL takes.
struct WideText {
    enum class End { Converted, Terminate, Unsettled };
    End end = End::Converted;
    std::u16string text;  // Converted: the wide string
    std::string why;      // Terminate / Unsettled
};
WideText appendTextWide(std::string_view bytes);

}  // namespace nyan::ig
