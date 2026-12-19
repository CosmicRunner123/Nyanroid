// Script.dll's backlog screen (step 6; the backlog agent's file): state 0xe. Private notes
// innocentgrey-trace/screen-backlog.md (and draw-text-layout.md 10.1); the shared interfaces in step6-interfaces.md.
//
// Addresses are Hiver's (sh) first, then Printemps (sp), Ete (se) and Automne (sa) where they differ. The four
// games run the same code: the object (sh FUN_10001030, size 0x268; sp/se FUN_10001000, sa FUN_10001030, size
// 0x270), its frame function (sh FUN_10001320, switch on obj+0x154; sp/se FUN_10001280, sa FUN_100012b0) and its
// draw (sh FUN_100013a0; sp/se FUN_10001300, sa FUN_10001330). The older games differ only where the localiser
// edited them in place (the wrap and row step, Ete's name pen, the choice line's marker, the ruby face) and where
// Hiver's own code differs (its skip/auto stash, the slot-10 clear in its destructor, no system-SE stop at the
// pulse's end). Hiver is run as installed, as ops_text.cpp does: the fan patch's memory_patcher sets the text start
// and the row step to 0x20 and its AppendTextA detour zeroes the page's column (appendText), so Hiver's backlog
// never wraps on its own.

#include "nyan/ig/screen_backlog.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "nyan/common/error.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/screens.hpp"

namespace nyan::ig {

namespace {

struct Rect {
    int32_t l, t, r, b;
};

// The button rectangles the constructor SetRects (sh 1000106a..10001141; the same constants in sp/se/sa), 1-based
// as +0x160 counts them: page up, line up, line down, page down, EXIT.
constexpr Rect kButtons[5] = {{0x4ba, 0x1ca, 0x4d5, 0x1e5},
                              {0x4ba, 0x1f2, 0x4d5, 0x20d},
                              {0x4ba, 0x21a, 0x4d5, 0x235},
                              {0x4ba, 0x242, 0x4d5, 0x25d},
                              {0x4b5, 0x289, 0x4da, 0x2ac}};
// Their lit sprites in the parts sheet (+0x22c / +0x230 + 8 (i - 1); sh 100010ae..10001156): x 0 and y 0, 0x1b,
// 0x36, 0x51 for the arrows, (0x1e, 0x3c) for EXIT.
constexpr int32_t kSourceX[5] = {0, 0, 0, 0, 0x1e};
constexpr int32_t kSourceY[5] = {0, 0x1b, 0x36, 0x51, 0x3c};
// The voice icons' rectangles (+0x190 + 16k): SetRect(0xd8, y, 0xf6, y + 0x1e), y = 0x37 + 0xbb k (100011d1..
// 10001207).
constexpr Rect kVoices[3] = {{0xd8, 0x37, 0xf6, 0x55}, {0xd8, 0xf2, 0xf6, 0x110}, {0xd8, 0x1ad, 0xf6, 0x1cb}};

// The page: three 800 x 188 text layers drawn at (0x118, 0x2d + 0xbb k), 0xbb rows of each.
constexpr int32_t kRowX = 0x118, kRowY = 0x2d, kRowPitch = 0xbb;

struct Consts {
    // Wide strings in the player's Script.dll: the base picture and the parts sheet (sub-state 0, sh 10001674 /
    // 1000172a).
    uint32_t basePath, partsPath;
    int32_t rowWidth;           // the text layers' draw width: sh 0x2d0 (1000146a / 1000146f), sp/se/sa 0x384
                                // (sp/se 100013cb / 100013d9, sa 100013fb / 10001409)
    int32_t namePenX, namePenY;  // sh (0x10, 8) (100028d6 / 100028e0), sp/sa the same (10002816 / 10002820), se
                                 // (0, 6) (the localiser's edit there)
    int32_t textPenY;           // sh 0x2a (100029b1), 0x20 as installed (memory_patcher Script.dll+0x29B1); sp/se/sa
                                // 0x2a (100028f1). The text starts at x 0x38 in all four (sh 100029a7, sp 100028e7).
    int32_t rowStep;            // sh 0x2a (10002b2b), 0x20 as installed (memory_patcher Script.dll+0x2B2B); sp/se/sa
                                // 0x1a (10002a6b, the localiser's edit)
    int32_t wrap;               // the column limit: sh 0x2a (10002a94; dead as installed: the detour zeroes the
                                // column), sp/se/sa 0x38 (100029d4)
    uint8_t marker0, marker1;   // the choice line's first two bytes: sh 81 a6 (1000276e / 10002783), sp/se/sa
                                // 2a 20 (100026ae / 100026c3)
    bool kinsokuQuotes;         // the kinsoku test also holds 0x8168 / 0x8174 back: sh FUN_10028a30, sa FUN_10024730
                                // (not sp FUN_10023b90, se FUN_10023fa0)
};

const Consts& K(const Game& g) {
    static const Consts sh{0x1006e2b4, 0x1006e2e4, 0x2d0, 0x10, 8, 0x20, 0x20, 0x2a, 0x81, 0xa6, true};
    static const Consts sp{0x100632dc, 0x1006330c, 0x384, 0x10, 8, 0x2a, 0x1a, 0x38, 0x2a, 0x20, false};
    static const Consts se{0x100672ac, 0x100672dc, 0x384, 0, 6, 0x2a, 0x1a, 0x38, 0x2a, 0x20, false};
    static const Consts sa{0x10068234, 0x10068264, 0x384, 0x10, 8, 0x2a, 0x1a, 0x38, 0x2a, 0x20, true};
    switch (g.volume()) {
    case Volume::Printemps: return sp;
    case Volume::Ete: return se;
    case Volume::Automne: return sa;
    case Volume::Hiver: break;
    }
    return sh;
}

// The config byte the fades and the pulse end on (sh 0x1007b088, sp 0x1006fe28, se 0x10073e88, sa 0x10074f08): the
// config page's "visual effects" toggle, 1 = off.
constexpr size_t kNoEffects = 0xd0;

// Win32 PtInRect: the right and bottom edges are outside.
bool inRect(const Rect& r, int x, int y) { return x >= r.l && x < r.r && y >= r.t && y < r.b; }

// (now - t0) * k / d as the phases compute it: IMUL ECX,ECX,k on the 32-bit difference (wrapping), then the signed
// magic division (0x10624dd3, SAR 6 for 1000 or SAR 5 for 500, plus the sign bit), which truncates toward zero.
int32_t scaled(uint32_t elapsed, uint32_t k, int32_t d) { return static_cast<int32_t>(elapsed * k) / d; }

// The 32-bit ADD / SUB / INC / DEC the page's entry arithmetic uses (count - 4, top +- 1 or 3, top + k): they wrap,
// and the count is any int32 a script's variable store (Game::writeVar on the backlog block) or a save puts there.
int32_t add32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }

// --- The entries as the page reads them ---------------------------------------------------------------------

// The three columns lie one after the other in S (text S+0x192c, name S+0x1192c, voice S+0x2192c; sp S+0x18d8..,
// se S+0x18e4..), 256 slots of 0x100 bytes each, so a read past a slot's end reads the next slot (the text loop's
// tests after a line's last unit reach up to 3 bytes past it), and the voice column runs on into G's name block (the
// background name, the slot names, the variables, the tables). The page reads byte i of entry e's slot at S + column
// + (e SHL 8) + i (sh 10002725, 1000275c..10002783: 32-bit address arithmetic, no bound on e), so any entry the count
// gives, negative or past 255, reads where the PC does: G's name block's view of the same bytes (nameByte, 0x30000
// below the background name for the text column), which keeps the backlog block (its count and three columns) and
// the name block as the DLL's bytes, exact; past them S's other fields (stateByte: exact, or B for an unsettled
// byte) and past S the heap's memory (B, thrown).
enum class Column : uint8_t { Text, Name, Voice };

uint8_t columnByte(const Game& g, Column column, int32_t entry, int64_t i) {
    const uint32_t at = uint32_t{static_cast<uint8_t>(column)} * 0x10000u + (static_cast<uint32_t>(entry) << 8) +
                        static_cast<uint32_t>(i) - 0x30000u;
    return nameByte(g, at);
}

int32_t columnStrlen(const Game& g, Column column, int32_t entry, int32_t from) {
    int32_t n = 0;
    while (columnByte(g, column, entry, from + n) != 0) ++n;
    return n;
}

// The two bytes AppendTextA gets (a zeroed 4-byte buffer with bytes i and i + 1, a C string to it).
std::string unitAt(const Game& g, Column column, int32_t entry, int32_t i) {
    return std::string{static_cast<char>(columnByte(g, column, entry, i)),
                       static_cast<char>(columnByte(g, column, entry, int64_t{i} + 1))};
}

// The big-endian pair the '＄' test and the kinsoku test read (`MOVZX word`, then swapped).
uint32_t pairAt(const Game& g, int32_t entry, int32_t i) {
    return (uint32_t{columnByte(g, Column::Text, entry, i)} << 8) | columnByte(g, Column::Text, entry, int64_t{i} + 1);
}

// The kinsoku test the text loop shares (sh FUN_10028a30, sp FUN_10023b90, se FUN_10023fa0, sa FUN_10024730; EAX =
// &text[index]): the SJIS codes that may not start a row (the same list as ops_text.cpp's).
bool kinsoku(const Consts& c, uint32_t code) {
    static constexpr uint16_t kCodes[] = {0x8141, 0x8142, 0x8149, 0x816a, 0x8176, 0x8178, 0x8199, 0x81f4, 0x8148,
                                          0x829f, 0x82a1, 0x82a3, 0x82a5, 0x82a7, 0x82e1, 0x82e3, 0x82e5, 0x82c1,
                                          0x8340, 0x8342, 0x8344, 0x8346, 0x8348, 0x8383, 0x8385, 0x8387, 0x8362};
    for (uint16_t k : kCodes)
        if (code == k) return true;
    return c.kinsokuQuotes && (code == 0x8168 || code == 0x8174);
}

// --- The rubies ---------------------------------------------------------------------------------------------

// The ruby reset (sh FUN_100026a0, sp/se/sa FUN_100025e0): DestroyLayer the 20 ruby layers, their positions
// zeroed, +0 / +2 / +4 / +5 = 0 (+6 stays).
void rubyReset(BacklogScreen& b) {
    for (BacklogRuby& r : b.rubies) r = BacklogRuby{};
    b.rubyAnchorX = b.rubyAnchorY = 0;
    b.rubyState = 0;
    b.rubyCount = 0;
}

// The ruby builder (sh FUN_10002430, sp/se/sa FUN_10002370; ECX = &text[at], the argument (u8)at; ESI = obj). Its
// locals lie one after the other in the 0x198-byte frame: the ruby (0x80 bytes at +0x10), the copy (0x100 bytes at
// +0x90), 4 spare bytes and the stack cookie (+0x194); both buffers are zeroed (1000245b..10002485). The text from
// `at` is copied whole (strlen bytes, 1000248c..1000249b), then the ruby byte by byte up to the first '>' with a
// byte counter (1000249e..100024d0) and the counter once more for the '>' (100024d2). Returns the index after '>'
// as a byte.
int32_t buildRuby(Game& g, BacklogScreen& b, int32_t entry, int32_t at) {
    std::array<uint8_t, 0x184> buf{};  // [0, 0x80) the ruby, [0x80, 0x180) the copy, [0x180, 0x184) the spare bytes
    const int32_t n = columnStrlen(g, Column::Text, entry, at);
    // (A copy of more than 0x104 bytes runs on over the stack cookie: the check at the end, where the DLL makes it.)
    for (int32_t i = 0; i < std::min<int32_t>(n, 0x104); ++i)
        buf[0x80 + static_cast<size_t>(i)] = columnByte(g, Column::Text, entry, at + i);
    uint8_t counter = 0;
    size_t w = 0;
    if (buf[0x80] != '>') {
        do {
            buf[w++] = buf[0x80 + counter];
            counter = static_cast<uint8_t>(counter + 1);
            // No '>' in the copy: the counter wraps and the ruby pointer (ECX) runs on up the stack (the copy's own
            // bytes never become a '>') until it reaches memory it cannot write: an access violation at the byte
            // store (sh 0x100024b6, sp/se/sa 0x100023f6) in the frame thread, which nothing catches. A: the
            // process ends for every such ruby.
            if (counter == 0)
                g.crash("a backlog ruby has no '>': the builder's byte store (sh 0x100024b6) runs off the stack, an "
                        "access violation: the game ends");
        } while (buf[0x80 + counter] != '>');
    }
    counter = static_cast<uint8_t>(counter + 1);
    // strlen of the ruby (100024d6..100024ee): a ruby of 0x80 bytes or more runs on into the copy, as in the DLL.
    size_t rlen = 0;
    while (rlen < buf.size() && buf[rlen] != 0) ++rlen;
    const int32_t len = static_cast<int32_t>(rlen);
    // x = (((s16)+6 - (s16)+0) >> 1) - 6 * (len / 2) + +0, the low word (100024e7..10002514): centred on the base
    // for 12 px per two bytes; y = (s16)+2.
    const int32_t half = (static_cast<int32_t>(static_cast<int16_t>(b.rubyBaseEnd)) -
                          static_cast<int32_t>(static_cast<int16_t>(b.rubyAnchorX))) >> 1;
    const int16_t x = static_cast<int16_t>(static_cast<uint16_t>(half - (len / 2) * 6 + b.rubyAnchorX));
    const uint8_t slot = b.rubyCount;
    // +5 has no bound (20 slots at +0x64): a 21st ruby on one page takes the first ruby's x (+0xb4, stored as a
    // sign-extended dword at 10002538) for its layer and DestroyLayers it (1000250b..1000251c): a pointer below
    // 0x8000 or in the top 64 KB, a fault. A first ruby at x 0 (a ruby of about 90 bytes) gets past that: the 21st's
    // x and y go to the sub-state +0x154 and t0 +0x158, its layer to +0xb4. But the same frame's draw then runs slot
    // 21 (k <= +5, 100014ea..1000156a), whose layer is +0xb8, the first ruby's y: at least the first row's pen y
    // (0x20 / 0x2a, rows only move down), and its +0x34 read (1000150b) faults. A: either way an access violation
    // in the frame thread, which nothing catches, ends the process (DestroyLayer, Himorogi 0x100085b6, reads
    // [layer + 4] for any non-null layer); the draw's comes with the next frame's draw, here at once.
    if (slot >= b.rubies.size())
        g.crash("a 21st ruby on one backlog page writes past the DLL's 20 slots: DestroyLayer (sh 0x1000251c) or the "
                "next draw (0x1000150b) reads through a ruby position taken as a layer, an access violation: the "
                "game ends");
    BacklogRuby& r = b.rubies[slot];
    r.layer.reset();  // DestroyLayer of the slot's layer when there is one (1000250b..10002529)
    r.x = x;                                         // +0xb4 + 8 slot (10002538)
    r.y = static_cast<int16_t>(b.rubyAnchorY);       // +0xb8 + 8 slot (1000254f)
    // CreateLayer(L"D3D9Font", 0, 0, len * 12, 12) when len * 12 > 0 (10002547..1000259c; L"Utaki" in buffering
    // modes 1..2), FillRectLayer(slot, NULL, 0) (100025b3: Himorogi's FillRectLayer returns at once for a null layer,
    // H:0x1000634f), +0x24(0, 0), +0x3c(1) and "SetFont"(obj+8) on a layer (100025c4..10002607). obj+8 is the -12
    // LOGFONT whose face the constructor copies from sh 0x1006e2a8 (sp/se .add 0x104b5000 / 0x10a54000, sa
    // 0x10a55000): the interpreter's RubyH face and height.
    if (len * 12 > 0) {
        // obj+8, the constructor's copy (BacklogScreen::rubyFont).
        r.layer = makeTextLayer(g, len * 12, 12, b.rubyFont);
    }
    // Two bytes per AppendTextA from pen (0, 0) in colour 0 (1000260c..10002664).
    int32_t px = 0, py = 0;
    for (int32_t i = 0; i < len; i += 2) {
        const size_t u = static_cast<size_t>(i);
        const std::string unit{static_cast<char>(buf[u]), static_cast<char>(u + 1 < buf.size() ? buf[u + 1] : 0)};
        appendText(g, r.layer, 0, px, py, unit);
    }
    b.rubyCount = static_cast<uint8_t>(b.rubyCount + 1);  // 10002673
    b.rubyState = 0;                                       // 10002683
    // The cookie check at the return (sh CALL 0x100513ff at 0x10002687, sp/se/sa 0x100025c7): a copy longer than
    // 0x104 bytes reaches the cookie, and a mismatch is __report_gsfailure (TerminateProcess 0xc0000409). No shipped
    // line reaches it.
    if (n >= 0x108) {
        // A: the whole cookie replaced by text bytes, equal to the random cookie only by a 2^-32 chance.
        g.crash("the backlog's ruby copy of " + std::to_string(n) +
                " bytes overwrites its stack cookie: __report_gsfailure (sh 0x10002687) ends the game");
    }
    if (n > 0x104) {
        // B: a stack value. 0x105..0x107 bytes replace only the cookie's low 1..3 bytes; the DLL runs on when they
        // happen to equal the random cookie's, and ends otherwise. Nyanroid cannot know.
        fail(g.where() + ": the backlog's ruby copy of " + std::to_string(n) +
             " bytes overwrites part of its stack cookie (B: the outcome depends on the cookie's random bytes)");
    }
    return static_cast<uint8_t>(static_cast<uint8_t>(at) + counter);  // 10002666..10002676
}

// --- The page renderer (sh FUN_10002700, sp/se/sa FUN_10002640; EAX = obj, the top entry pushed) -------------

// AppendTextA on row k's layer at the page's pen, in its colour (the pen takes the result).
void drawUnit(Game& g, BacklogScreen& b, int k, Column column, int32_t entry, int32_t at) {
    appendText(g, b.rows[static_cast<size_t>(k)], b.colour, b.penX, b.penY, unitAt(g, column, entry, at));
}

// The choice line (sh 1000276e..100028b0; sp/se/sa 100026ae..): colour 0xff00f0, centred by its byte count for 24 px
// a 4-byte pair of full-width characters, at y 0x40, every unit in one go, no wrap, '＄' or ruby; no name.
void drawChoiceLine(Game& g, BacklogScreen& b, int k, int32_t entry) {
    b.column = 0;
    b.index = 0;
    b.colour = 0xff00f0;
    const int32_t len = columnStrlen(g, Column::Text, entry, 0);
    b.length = len;
    // 0x15e - 24 * (len / 4) when len % 4 == 0, else 0x152 - 24 * (len / 4) (signed divisions; 100027b9..1000280f).
    b.penX = (len % 4 == 0 ? 0x15e : 0x152) - (len / 4) * 24;
    b.penY = 0x40;
    do {  // 10002820..100028aa: while index <= len, so the unit at or past the NUL is passed too (it draws nothing)
        drawUnit(g, b, k, Column::Text, entry, b.index);
        b.column += 2;
        b.index += 2;
    } while (b.index <= b.length);
}

// The entry's name (sh 100028b5..1000298c), when its first byte is not 0: from the name pen in colour 0.
void drawName(Game& g, BacklogScreen& b, int k, int32_t entry) {
    const Consts& c = K(g);
    b.column = 0;
    b.index = 0;
    b.penX = c.namePenX;
    b.penY = c.namePenY;
    b.colour = 0;
    b.length = columnStrlen(g, Column::Name, entry, 0);
    do {
        drawUnit(g, b, k, Column::Name, entry, b.index);
        b.column += 2;
        b.index += 2;
    } while (b.index <= b.length);
}

// The entry's text (sh 10002994..10002b52; sp/se/sa 100028d4..).
void drawText(Game& g, BacklogScreen& b, int k, int32_t entry) {
    const Consts& c = K(g);
    b.column = 0;
    b.index = 0;
    b.penX = 0x38;
    b.penY = c.textPenY;
    b.colour = 0;
    b.length = columnStrlen(g, Column::Text, entry, 0);
    b.rubyState = 0;  // 100029d3 (CL, the strlen loop's NUL)
    do {
        // A '<' at the start of a unit (100029df): the first one sets the ruby anchor, (0x118 + x, 0xbb k + y +
        // 0x21) in 16 bits (100029f0..10002a14); each one is stepped over and counted.
        if (columnByte(g, Column::Text, entry, b.index) == '<') {
            if (b.rubyState == 0) {
                b.rubyAnchorX = static_cast<uint16_t>(0x118 + static_cast<uint16_t>(b.penX));
                b.rubyAnchorY = static_cast<uint16_t>(static_cast<uint16_t>(k * 0xbb) + static_cast<uint16_t>(b.penY) +
                                                      0x21);
            }
            ++b.index;
            b.rubyState = static_cast<uint8_t>(b.rubyState + 1);
        }
        bool rowBreak = false;
        if (b.rubyState <= 1) {
            // 10002b83..10002c06: the unit, then a '＄' (81 90) after it breaks the row.
            drawUnit(g, b, k, Column::Text, entry, b.index);
            b.index += 2;
            b.column += 2;
            if (pairAt(g, entry, b.index) == 0x8190) {
                b.index += 2;
                rowBreak = true;
            }
        } else if (b.rubyState == 2) {
            // 10002a64..10002a90: +6 = 0x118 + x, the ruby builder from the byte after the second '<'.
            b.rubyBaseEnd = static_cast<uint16_t>(0x118 + static_cast<uint16_t>(b.penX));
            b.index = buildRuby(g, b, entry, b.index);
            b.rubyState = 0;
        }
        // (The state is 0 or 1 at the top of every pass: a second '<' makes it 2 and the builder resets it.)
        if (!rowBreak && b.column > c.wrap) {
            // 10002a94..10002b21: past the wrap column a held-back character is drawn on the row first (the column
            // is not counted for it).
            if (kinsoku(c, pairAt(g, entry, b.index))) {
                drawUnit(g, b, k, Column::Text, entry, b.index);
                b.index += 2;
            }
            rowBreak = true;
        }
        if (rowBreak) {
            // 10002b2b..10002b3c (sp/se/sa 10002a6b..): y += the row step, x = 0x38, column 0.
            b.penY += c.rowStep;
            b.penX = 0x38;
            b.column = 0;
        }
    } while (b.index <= b.length);  // 10002b46..10002b52
}

void renderPage(Game& g, BacklogScreen& b, int32_t top) {
    const Consts& c = K(g);
    rubyReset(b);  // 1000270e
    for (int k = 0; k < 3; ++k) {
        const int32_t entry = add32(top, k);
        // "TextClear" (layer +0x60 with L"TextClear"; 10002732..10002743): every texel the text colour at alpha 0.
        if (b.rows[static_cast<size_t>(k)]) b.rows[static_cast<size_t>(k)]->clear();
        // The voice icon's flag: the entry's voice name is not empty (10002750..10002766).
        b.voiceShown[static_cast<size_t>(k)] = columnByte(g, Column::Voice, entry, 0) != 0 ? 1 : 0;
        if (columnByte(g, Column::Text, entry, 0) == c.marker0 && columnByte(g, Column::Text, entry, 1) == c.marker1) {
            drawChoiceLine(g, b, k, entry);
            continue;
        }
        if (columnByte(g, Column::Name, entry, 0) != 0) drawName(g, b, k, entry);
        drawText(g, b, k, entry);
    }
}

// --- The frame function's sub-states --------------------------------------------------------------------------

void playSe(Game& g, SystemSe which) { g.sound.playSystemSe(g, systemSeName(g, which)); }

// Sub-state 1 (sh FUN_10001890, sp/se/sa FUN_10001820): the fade in over 1000 ms, A = dt * 255 / 1000; ended by its
// end, L, Ctrl or config + 0xd0 (100018ce..10001918), with the input cleared.
void fadeIn(Game& g, BacklogScreen& b) {
    b.fade = scaled(g.now() - b.start, 0xff, 1000);  // +0x170 (100018bb)
    g.overlays[10].alpha = b.fade;                   // S+0x145c (100018c1)
    if (b.fade >= 0xff || g.input().left || g.input().ctrl || g.configByte(kNoEffects) != 0) {
        g.clearInput();
        b.fade = 0xff;
        g.overlays[10].alpha = 0xff;
        b.sub = 2;
    }
}

// Sub-state 0 (sh FUN_10001620, sp/se FUN_10001580, sa FUN_100015b0); the frame function runs sub-state 1 after it in
// the same frame (1000133d -> 10001342).
void setUp(Game& g, BacklogScreen& b) {
    const Consts& c = K(g);
    // Slot 10 (FUN_1000bcc0 with ESI = 10, 10001624), then a 32 x 32 layer by the buffering mode (L"D3D9Layer" in mode
    // 3) given the base picture (10001634..1000167f).
    g.clearOverlay(10);
    Layer base;
    createLayer(base, 0x20, 0x20);
    const std::string basePath = g.dllWideString(c.basePath);
    loadImageLayer(g, base, basePath);
    Overlay& o = g.overlays[10];
    o.present = true;
    o.visible = true;
    o.image = basePath;
    o.fill = 0;
    o.missing = !base.loaded;
    o.width = base.width;
    o.height = base.height;
    // dst w / src w = the layer's +0x34, dst h / src h = its +0x38, the alpha 0 (10001681..100016da); +0x3c(1)
    // (100016e9). The dst and src x / y are not written (zero after a clear; every writer of slot 10 writes zeros).
    o.dstW = o.srcW = base.width;
    o.dstH = o.srcH = base.height;
    o.alpha = 0;
    // The parts sheet into obj+0x254 the same way (100016f4..10001736; no +0x3c).
    createLayer(b.parts, 0x20, 0x20);
    loadImageLayer(g, b.parts, g.dllWideString(c.partsPath));
    // The three text layers (10001747..100017de): CreateLayer(L"D3D9Font", 0, 0, 0x320, 0xbc) (L"Utaki" in modes
    // 1..2), FillRectLayer(L, NULL, 0), +0x24(L, 2, 0xbc k) (a position the XYWH draws ignore), "SetFont" with the
    // message LOGFONT I+0x27c0 (sp I+0x2918, se +0x2798, sa +0x27b8); no +0x3c (a layer is visible when made).
    for (auto& row : b.rows) row = makeTextLayer(g, 0x320, 0xbc, LogFont::Text);
    // The voice stopped and freed (100017e4..10001831): the current line's voice ends.
    g.sound.stopVoice(g);
    // top = count - 4, at least 0 (1000183c..10001853), and the page (10001862). From 4 entries on, the newest (count
    // - 1, the line still on screen) is never shown: every clamp keeps top <= count - 4.
    b.top = add32(g.text.backlogCount, -4);  // ADD EAX,-0x4 (10001846)
    if (b.top < 0) b.top = 0;
    renderPage(g, b, b.top);
    b.start = g.now();  // 10001867
    b.byte155 = 0;      // 10001874
    b.sub = 1;          // 1000187a
}

// Sub-state 2 (sh FUN_10001930, sp/se/sa FUN_100018d0): the hover, the page and line moves, the voice replay and
// EXIT. Each action that fires clears the input, so at most one fires in a frame; the tests still follow one another
// (each falls through to the next after its re-render).
void interact(Game& g, BacklogScreen& b) {
    b.hovered = b.hoveredBefore;            // 10001946
    b.hoveredVoice = b.hoveredVoiceBefore;  // 1000194c
    // PtInRect of the latched cursor (sh 0x10b2b544 / 548) in each button, then each voice icon: the first hit,
    // else 0 (10001954..100019ca).
    b.hovered = 0;
    for (int i = 0; i < 5; ++i) {
        if (inRect(kButtons[i], g.input().x, g.input().y)) {
            b.hovered = i + 1;
            break;
        }
    }
    b.hoveredVoice = 0;
    for (int i = 0; i < 3; ++i) {
        if (inRect(kVoices[i], g.input().x, g.input().y)) {
            b.hoveredVoice = i + 1;
            break;
        }
    }
    // With 4 entries or fewer the arrows neither light nor act; EXIT still does (100019d5..100019e7).
    if (g.text.backlogCount <= 4 && b.hovered < 5) b.hovered = 0;
    if (g.text.backlogCount > 3) {  // 100019ed (signed)
        // Page up (10001a07..10001bdd): the first bump at the top sounds, the others do not.
        if (b.hovered == 1 && g.input().left) {
            g.clearInput();
            b.top = add32(b.top, -3);
            b.bottomBumped = 0;
            if (b.top < 0) {
                b.top = 0;
                if (b.topBumped == 0) playSe(g, SystemSe::Ok);  // 10001a5c..10001b0f
                b.topBumped = 1;
            } else {
                playSe(g, SystemSe::Ok);  // 10001b1e..10001bd1
            }
            renderPage(g, b, b.top);
        }
        // Page down (10001be2..10001ddc).
        if (b.hovered == 4 && g.input().left) {
            g.clearInput();
            b.top = add32(b.top, 3);
            b.topBumped = 0;
            if (b.top > add32(g.text.backlogCount, -4)) {
                b.top = add32(g.text.backlogCount, -4);
                if (b.bottomBumped == 0) playSe(g, SystemSe::Ok);  // 10001c5b..10001d0e
                b.bottomBumped = 1;
            } else {
                playSe(g, SystemSe::Ok);  // 10001d1d..10001dd0
            }
            renderPage(g, b, b.top);
        }
        // Line up: the latched wheel up (any amount) or button 2 (10001de1..10001eff). +0x189 is zeroed before the
        // clamp (10001e2d); a clamped move plays nothing.
        if (g.input().wheel > 0 || (b.hovered == 2 && g.input().left)) {
            g.clearInput();
            b.top = add32(b.top, -1);
            b.bottomBumped = 0;
            if (b.top < 0) b.top = 0;
            else playSe(g, SystemSe::Ok);  // 10001e40..10001eef
            renderPage(g, b, b.top);
        }
        // Line down: the wheel down or button 3 (10001f04..10002038); +0x188 zeroed before the clamp (10001f5b).
        if (g.input().wheel < 0 || (b.hovered == 3 && g.input().left)) {
            g.clearInput();
            b.top = add32(b.top, 1);  // INC (10001f4f)
            b.topBumped = 0;
            if (b.top > add32(g.text.backlogCount, -4)) b.top = add32(g.text.backlogCount, -4);  // 10001f61..10001f6e
            else playSe(g, SystemSe::Ok);  // 10001f79..1000202c
            renderPage(g, b, b.top);
        }
    }
    // A voice icon (1000203d..10002095): the click is eaten even when the row has no voice.
    if (b.hoveredVoice != 0 && g.input().left) {
        g.clearInput();
        const int32_t entry = add32(b.top, b.hoveredVoice - 1);
        if (columnByte(g, Column::Voice, entry, 0) != 0) {
            // FUN_10002c10 (EAX = entry; sp/se/sa FUN_10002b50): the sound part's playBacklogVoice with the entry's
            // voice name.
            std::string name;
            for (int32_t i = 0; columnByte(g, Column::Voice, entry, i) != 0; ++i)
                name += static_cast<char>(columnByte(g, Column::Voice, entry, i));
            g.sound.playBacklogVoice(g, name);
        }
    }
    if (b.hovered == 5 && g.input().left) {
        // EXIT (1000209a..10002316): the input cleared, the cancel sound, the voice stopped and freed, the pulse.
        g.clearInput();
        playSe(g, SystemSe::Cancel);  // 10002149
        g.sound.stopVoice(g);         // 1000218d..1000230a
        b.start = g.now();
        b.sub = 5;
    } else if (g.input().right) {
        // A right click (100021d7..10002316): the cancel sound, the input cleared, the voice stopped, the same pulse.
        playSe(g, SystemSe::Cancel);  // 10002255
        g.clearInput();               // 1000229e..100022bc
        g.sound.stopVoice(g);
        b.start = g.now();
        b.sub = 5;
    }
    // Any other click is neither used nor cleared; the wheel's amount is never read; there are no keys.
}

// Sub-state 5 (sh FUN_10002d80; sp/se/sa FUN_10002ca0): the pressed EXIT's pulse over 500 ms.
void pulse(Game& g, BacklogScreen& b) {
    // p = dt * 180 / 500 (SAR 5), at most 180 (10002d8b..10002dbd; sp 10002cae..10002cde).
    int32_t p = scaled(g.now() - b.start, 0xb4, 500);
    if (p >= 0xb4) p = 0xb4;
    // +0x178 = sin(p * pi / 180) * 255 (FILD, FMUL the double pi at 0x1006e268, FDIV 180.0 at 0x10070bf0, the CRT
    // sine 0x10066450, FMUL 255.0 at 0x10070bf8; sp 0x10063290 / 0x100654a0 / 0x100654a8, sine 0x1005bd00), stored by
    // FISTP qword with the rounding control set to chop (OR 0xc00): truncated; the low dword kept (10002dc1..
    // 10002dfa; sp 10002ce2..10002d23). std::sin stands in for the CRT's x87 sine: of the 181 values p takes, 0 and
    // 90 give exactly 0 and 255, 180 gives +-3e-14 (or -2e-5 at single precision) and truncates to 0, and every other
    // product lies at least 0.0011 from an integer (p 15 and 165: 65.9989), so neither the CRT's sine nor the x87
    // precision D3D9 leaves set (no FPU_PRESERVE, draw-himorogi.md 6.1) can change a result.
    const double v = std::sin(static_cast<double>(p) * 3.141592653589793 / 180.0) * 255.0;
    b.pressAlpha = static_cast<int32_t>(static_cast<int64_t>(std::trunc(v)));
    if (p >= 0xb4 || g.input().left || g.input().ctrl || g.configByte(kNoEffects) != 0) {
        g.clearInput();  // 10002e26..10002e3f
        if (g.volume() == Volume::Hiver) {
            b.fade = 0;  // 10002e44 (P/E/A leave their +0x178; sub-state 3 overwrites it before reading it)
        } else {
            // P/E/A stop and free the system SE object (sp 10002d47..10002d94, FUN_100017f0), which cuts
            // the cancel sound short; Hiver leaves it playing.
            g.sound.stopSystemSe(g);
        }
        b.start = g.now();  // 10002e4c
        b.sub = 3;          // 10002e52
    }
}

// Hiver's skip and auto back from the shared stash (I+0x27bb / +0x27bc).
void restoreSkipAuto(Game& g) {
    Interpreter& in = g.interp();
    in.skip = in.stashedSkip;
    in.autoMode = in.stashedAuto;
}

// Sub-state 3 (sh FUN_10002330, sp/se/sa FUN_100022d0): the fade out over 1000 ms, A = 255 - dt * 255 / 1000.
void fadeOut(Game& g, BacklogScreen& b) {
    // Hiver only, while +0x170 is 0 (the first frame, and any frame with p == 0): skip and auto back from the stash
    // when the backlog came from the choice (7) or the search (0x25) (10002333..10002384). From the next frame a click
    // in the rest of the fade only turns them off (the per-frame draw's rule, Game::drawFrame).
    if (g.volume() == Volume::Hiver && b.fade == 0) {
        if (g.returnState() == states::Choice) restoreSkipAuto(g);                                // 10002347..10002362
        if (g.returnState() == stateFor(Volume::Hiver, StateKind::Search)) restoreSkipAuto(g);  // 10002368..10002384
    }
    b.fade = scaled(g.now() - b.start, 0xff, 1000);  // 100023bc
    g.overlays[10].alpha = 0xff - b.fade;            // 100023c2
    if (b.fade >= 0xff || g.input().left || g.input().ctrl || g.configByte(kNoEffects) != 0) {
        g.clearInput();
        b.fade = 0;
        g.overlays[10].alpha = 0;
        b.sub = 4;
    }
}

// The frame function (sh FUN_10001320, table 0x10001388; sp/se FUN_10001280 0x100012e8, sa FUN_100012b0
// 0x10001318), called by the state switch only while the object exists (sh 1000af20; the enter pass has made it).
void backlogFrame(Game& g) {
    BacklogScreen& b = g.backlogScreen;
    if (!b.exists) return;
    switch (b.sub) {  // MOVSX, CMP 5, JA: any other value does nothing (10001333)
    case 0:
        setUp(g, b);
        fadeIn(g, b);
        break;
    case 1: fadeIn(g, b); break;
    case 2: interact(g, b); break;
    case 3: fadeOut(g, b); break;
    case 4:
        // S+0x418 = S+0x419 (1000136f): back to where the backlog was opened from; the exit pass then destroys the
        // object in the same frame (1000af33).
        g.setState(g.returnState());
        break;
    case 5: pulse(g, b); break;
    default: break;
    }
}

// The draw (sh FUN_100013a0, sp/se FUN_10001300, sa FUN_10001330), from the per-frame draw's switch while the object
// exists (sh 1000b301..1000b30d; sp 1000aa37, se 1000ad3d, sa 1000af3d), after the 16 overlays (slot 10 is the base
// picture at A), only once the parts sheet exists (100013a8..100013b0). Every element is drawn at A (S+0x145c) but
// the pressed EXIT. All are DrawLayerXYWHAlpha(frame, layer, dst x, y, w, h, src x, y, w, h, alpha).
void drawBacklog(Game& g) {
    BacklogScreen& b = g.backlogScreen;
    if (!b.parts.exists) return;
    const Consts& c = K(g);
    const int32_t a = g.overlays[10].alpha;
    // The lit button (100013b6..10001433): in sub-states up to 2, when +0x160 differs from +0x164 (0) and is set.
    if (static_cast<int8_t>(b.sub) <= 2 && b.hovered != b.hoveredBefore && b.hovered >= 1 && b.hovered <= 5) {
        const Rect& r = kButtons[b.hovered - 1];
        const int32_t w = r.r - r.l, h = r.b - r.t;
        drawLayerXYWHAlpha(g, b.parts, r.l, r.t, w, h, kSourceX[b.hovered - 1], kSourceY[b.hovered - 1], w, h, a);
    }
    // The three rows (10001440..100014e4): the text layer at (0x118, 0x2d + 0xbb k), the draw width wide and 0xbb
    // high from (0, 0); then the row's voice icon from (0x1e, 0) when its entry has a voice.
    for (size_t k = 0; k < 3; ++k) {
        const int32_t y = kRowY + kRowPitch * static_cast<int32_t>(k);
        if (const auto& row = b.rows[k])
            g.drawLayer(row->source(), kRowX, y, c.rowWidth, kRowPitch, 0, 0, c.rowWidth, kRowPitch,
                        static_cast<uint8_t>(a));
        if (b.voiceShown[k] != 0)
            drawLayerXYWHAlpha(g, b.parts, kVoices[k].l, kVoices[k].t, 0x1e, 0x1e, 0x1e, 0, 0x1e, 0x1e, a);
    }
    // The ruby layers, slots 0 to +5 inclusive, each at its position and size (100014ea..1000156a). Slot +5 is empty
    // after the builder; with 20 rubies the loop reads slot 20, which is the first ruby's x (+0xb4) taken as a layer.
    for (int i = 0; i < int{b.rubyCount} + 1; ++i) {
        if (i >= static_cast<int>(b.rubies.size())) {
            // A: the x (a sign-extended word: 1..0x7fff or the top 32 KB) is no layer; its +0x34 read (sh
            // 0x1000150b) is an access violation in the frame thread, which nothing catches. An x of 0 is a null
            // layer, which the loop skips.
            if (b.rubies[0].x != 0)
                g.crash("the backlog's ruby draw takes the first ruby's x for a layer (20 rubies) and reads its +0x34 "
                        "(sh 0x1000150b), an access violation: the game ends");
            continue;
        }
        const BacklogRuby& r = b.rubies[static_cast<size_t>(i)];
        if (!r.layer) continue;
        const int32_t w = r.layer->width(), h = r.layer->height();  // +0x34 / +0x38
        g.drawLayer(r.layer->source(), r.x, r.y, w, h, 0, 0, w, h, static_cast<uint8_t>(a));
    }
    // The hovered voice icon from (0x1e, 0x1e) when its row has a voice (10001575..100015c7); no sub-state test, so
    // it stays through the pulse and the fade out.
    if (b.hoveredVoice >= 1 && b.hoveredVoice <= 3 && b.voiceShown[static_cast<size_t>(b.hoveredVoice - 1)] != 0) {
        const Rect& r = kVoices[b.hoveredVoice - 1];
        drawLayerXYWHAlpha(g, b.parts, r.l, r.t, 0x1e, 0x1e, 0x1e, 0x1e, 0x1e, 0x1e, a);
    }
    // The pressed EXIT in sub-state 5 (100015ca..1000160a): from (0x1e, +0x250 + 0x24) at the pulse's alpha.
    if (b.sub == 5) {
        const Rect& r = kButtons[4];
        drawLayerXYWHAlpha(g, b.parts, r.l, r.t, 0x25, 0x23, 0x1e, kSourceY[4] + 0x24, 0x25, 0x23, b.pressAlpha);
    }
}

// The constructor (sh FUN_10001030, sp/se FUN_10001000, sa FUN_10001030), from the enter pass (sh 1000b639..
// 1000b666; sp 1000ad2b.., se 1000b01a.., sa 1000b22b..). The rectangles and the ruby LOGFONT it sets are the
// constants above; the fields it zeroes start at 0 here.
void createBacklog(Game& g) {
    BacklogScreen& b = g.backlogScreen;
    b = BacklogScreen{};
    // obj+8: the -12 LOGFONT, its face by wsprintfW from the DLL's string as the run has left it (sh 10001146
    // 0x1006e2a8; sp / se 10001114 0x104b5000 / 0x10a54000, sa 10001144 0x10a55000: the older games' writable .add).
    b.rubyFont = liveLogFont(g, LogFont::RubyH);
    if (g.volume() == Volume::Hiver) {
        // Hiver: opened from the search (0x25) or the choice (7), skip and auto go to the shared stash and off
        // (1000123e..10001294; 0x25 tested first). The older games have no such code.
        Interpreter& in = g.interp();
        for (uint8_t from : {stateFor(Volume::Hiver, StateKind::Search), states::Choice}) {
            if (g.returnState() != from) continue;
            in.stashedSkip = in.skip;
            in.stashedAuto = in.autoMode;
            in.skip = 0;
            in.autoMode = 0;
        }
    }
    b.exists = true;  // the global stored after the constructor (sh 1000b666)
}

// The destructor and delete (sh FUN_100012a0, sp/se FUN_10001210, sa FUN_10001240), from the exit pass (sh 1000ba4c,
// sp 1000b13e, se 1000b42b, sa 1000b5fb).
void destroyBacklog(Game& g) {
    BacklogScreen& b = g.backlogScreen;
    // Hiver clears slot 10 first (FUN_1000bcc0 with ESI = 10, 100012a4..100012a9). The older games do not: the base
    // picture stays in slot 10 at alpha 0 (sub-state 3 left it there), drawn invisibly by the per-frame draw until
    // the next screen that uses the slot clears it.
    if (g.volume() == Volume::Hiver) g.clearOverlay(10);
    // DestroyLayer of the parts sheet, the three text layers and the 20 ruby layers; +4 = +5 = 0 (100012ae..10001310).
    b = BacklogScreen{};
}

}  // namespace

void registerScreenBacklog(Registry& r, Volume v) {
    (void)v;
    r.state(states::Backlog, backlogFrame);
    r.object(states::Backlog, ScreenObject{[](const Game& g) { return g.backlogScreen.exists; }, createBacklog,
                                           destroyBacklog});
    // The per-frame draw's case 0xe (sh 1000b301; sp 1000aa2d.., se 1000ad25.., sa 1000af25..): only while the
    // object exists.
    r.screen([](Game& g) {
        if (g.state() == states::Backlog && g.backlogScreen.exists) drawBacklog(g);
    });
}

}  // namespace nyan::ig
