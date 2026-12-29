// The misc part: the search screen (ops 5d..61 and 8b, Hiver's state 0x25), the notebook's data (ops 5b, 66..6b,
// 6e, 78, 79, 7b..7d, b9), the removed ops 62..64, the movie (op b2, state 0x1a) and the staff credits
// (op b3 and its two states). Traced in all four Script.dlls (private notes innocentgrey-trace/op_XX.md,
// vm.md) and settled against the disassembly; addresses are Hiver's unless a game is named. Its draws (the
// search bar, the movie layer, the credits) go into the frame's draw list.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <type_traits>

#include "nyan/ig/interp_bytes.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/ig/globals.hpp"

namespace nyan::ig {

namespace {

using states::Run;

// --- Arithmetic as the DLLs do it ---------------------------------------------------------------

// (int)((a - b) * k) / d: a 32-bit product of the unsigned difference, then a signed division (IMUL by
// the magic constant, SAR, add the sign bit: truncation toward zero).
int32_t scaled(uint32_t a, uint32_t b, uint32_t k, int32_t d) { return static_cast<int32_t>((a - b) * k) / d; }
// A rising alpha: (now - t0) * 255 / d.
int32_t rise(const Game& g, uint32_t t0, int32_t d) { return scaled(g.now(), t0, 0xff, d); }
// A falling alpha: (t0 - now) * 255 / d + 255.
int32_t fall(const Game& g, uint32_t t0, int32_t d) { return scaled(t0, g.now(), 0xff, d) + 0xff; }

// wsprintfW with integer arguments, for the DLLs' "%02d" / "%03d" formats.
std::string format(const std::string& fmt, std::initializer_list<int> args) {
    std::string out;
    auto arg = args.begin();
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%') {
            out += fmt[i];
            continue;
        }
        size_t j = i + 1;
        const bool zero = j < fmt.size() && fmt[j] == '0';
        if (zero) ++j;
        int width = 0;
        while (j < fmt.size() && fmt[j] >= '0' && fmt[j] <= '9') width = width * 10 + (fmt[j++] - '0');
        if (j < fmt.size() && fmt[j] == 'd' && arg != args.end()) {
            char b[32];
            std::snprintf(b, sizeof b, zero ? "%0*d" : "%*d", width, *arg++);
            out += b;
            i = j;
        } else {
            out += fmt[i];
        }
    }
    return out;
}

void diagnose(Game& g, const std::string& what) { g.diagnostics().errors.push_back(g.where() + ": " + what); }

std::string hex8(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%08x", v);
    return b;
}

// --- What the PC's address space settles ---------------------------------------------------------------------

// FLOWERS.exe is not LARGE_ADDRESS_AWARE (Characteristics 0x102 in all four): its user space is 0x00010000..
// 0x7ffeffff. The first 64 KiB are never mapped and 0x7fff0000 up is the guard and the kernel's, so a dword read at
// `a` is an access violation for certain when one of its bytes lies there (a < 0x10000 or a + 3 > 0x7ffeffff);
// anywhere else it depends on what the process has mapped (heap blocks, and the modules, which are DYNAMIC_BASE:
// DllCharacteristics 0x140, so where Windows puts them is its choice). Nothing catches the fault (fault.hpp).
// `known` / `mask`: the pointer's bytes that are settled (mask 0xff per byte); the others may be anything. True
// when every such pointer p has its dword at p + off in the faulting range.
bool someInRange(uint32_t known, uint32_t mask, uint64_t lo, uint64_t hi, int byte, uint64_t prefix) {
    const uint64_t span = uint64_t{1} << (8 * (byte + 1));
    if (prefix > hi || prefix + span - 1 < lo) return false;
    if (prefix >= lo && prefix + span - 1 <= hi) return true;  // (a single value is one or the other)
    const int shift = 8 * byte;
    const bool fixed = (mask >> shift & 0xffu) != 0;
    const uint32_t first = fixed ? (known >> shift & 0xffu) : 0u, last = fixed ? first : 0xffu;
    for (uint32_t v = first; v <= last; ++v)
        if (someInRange(known, mask, lo, hi, byte - 1, prefix + (uint64_t{v} << shift))) return true;
    return false;
}
bool dwordReadFaults(uint32_t known, uint32_t mask, uint32_t off) {
    // p + off with its four bytes inside 0x10000..0x7ffeffff: p in [0x10000 - off, 0x7ffefffc - off], no wrap.
    return !someInRange(known, mask, 0x10000u - off, 0x7ffefffcu - off, 3, 0);
}
// The pointer for a message: settled bytes in hex, the others "??".
std::string pointerText(uint32_t known, uint32_t mask) {
    std::string s = "0x";
    for (int k = 3; k >= 0; --k) {
        if ((mask >> (8 * k) & 0xffu) == 0) {
            s += "??";
            continue;
        }
        char b[4];
        std::snprintf(b, sizeof b, "%02x", static_cast<unsigned>(known >> (8 * k) & 0xffu));
        s += b;
    }
    return s;
}

// --- Layers (Himorogi's exports on the scene part's Layer: state_scene.hpp) ----------------------

// FUN_1003e240 (and its twins) then LoadImageLayer: a 32 x 32 layer that takes the picture.
void imageLayer(Game& g, MiscLayer& layer, const std::string& path) {
    createLayer(layer, 0x20, 0x20);
    loadImageLayer(g, layer, path);
}

constexpr int kFrameW = 0x500, kFrameH = 0x2d0;

// --- Things the DLLs read from the config block ----------------------------------------------------

// The ending flags: Hiver config + 0x14c + n, the older games config + 0x14b + n (op 21).
bool endingFlag(Game& g, int n) { return g.configByte(g.configOffset(0x14c, 0x14b) + n) != 0; }
// config + 0xd0 (Hiver 0x1007b088): ends waits, fades and the credits like a click.
bool skipByte(Game& g) { return g.configByte(0xd0) != 0; }
// The movie-seen flags: Hiver config + 0x10a60 + n (byte [n + 0x1008ba18], sh 10021a52, 10011b97, 10011c82), the
// older games config + 0x10a5f + n (sp [n + 0x100807b7] 1000f64d / 1000f712, se 0x10084817 1000f81d / 1000f8e2,
// sa 0x10085897 1000fa5d / 1000fb22), n the dword I+0x1b4 with no bound. The address is 32-bit, so it wraps: a
// number from 2^32 - 0x10a60 (older 0x10a5f) up lands back inside config.dat's block, at config + (0x10a60 + n)
// mod 2^32. Every other n leaves the block (Hiver's end 0x1008ba8c, sp 0x1008082c, se 0x1008488c, sa 0x1008590c;
// n from 0x74, older 0x75): the flag is then Script.dll's byte there by the shared rule (Game::readConfig /
// setConfigByte, fault.hpp). The displacement is relocated with the module, so the byte is the module's own while it
// stays in the image: in .data another global (Hiver's overlay slots at 0x1008bb90, seen[0x178], and on), read as
// Nyanroid keeps it or not settled, the store C; in a read-only part (the headers, .text, .rdata, .rsrc, .reloc, the
// older games' .patch) the module's byte, and the store of 1 an access violation (A); past the image A where the
// address is no-access for every load address, else B. No shipped script uses a number but 1 and 2.
struct SeenFlag {
    uint32_t n = 0;
    uint32_t at = 0;  // the config offset, mod 2^32
};
SeenFlag movieSeen(const Game& g, uint32_t n) {
    return {n, static_cast<uint32_t>(g.configOffset(0x10a60, 0x10a5f)) + n};  // wraps as the address does
}
std::string seenName(const SeenFlag& s) { return "movie " + std::to_string(s.n) + "'s seen flag at "; }
// The DLL's read of the flag at `site`: the game ends here where the read faults for every load address (A).
ByteRead readSeen(const Game& g, const SeenFlag& s, const std::string& site) {
    return g.readConfig(s.at, "the seen flag's read (" + site + ")", seenName(s));
}
// A read whose result decides the path and is not settled (B) or not kept (C): the error and state 6, as ops 28 / 29
// do for their unbounded slots.
void seenUnsettled(Game& g, const ByteRead& r) {
    diagnose(g, r.why);
    g.setState(states::Halt);
}
// The DLL's store of 1 (sh 10021a88 / 10011c82, sp 1000f712, se 1000f8e2, sa 1000fb22): setConfigByte's rule (a
// read-only part of the image or memory no-access for every load address ends the game, A; another global C; past the
// image B: those two throw, the error and state 6).
void writeSeen(Game& g, const SeenFlag& s, const std::string& site) {
    g.setConfigByte(s.at, 1, "the store of 1 (" + site + ")", seenName(s));
}

// --- Per-game addresses of the names the DLLs hard-code (read from the player's DLL at run time) ---

struct Names {
    // Movies (wide), FUN_100119e0 / sp FUN_1000f510 / se FUN_1000f6e0 / sa FUN_1000f920.
    uint32_t movie1 = 0;          // n == 1
    uint32_t movie1After4 = 0;    // Hiver: n == 1 once ending flag 4 is set
    uint32_t movie2 = 0;          // n == 2
    // Printemps' movie end in replay mode (FUN_1000f720), ASCII BGM names: ending flag 10 set (1000f78f),
    // else config + 0xd2 set (1000f835) or clear (1000f842).
    uint32_t spReplayBgm10 = 0, spReplayBgmD2 = 0, spReplayBgm = 0;
    // Hiver's search (FUN_1002fde0).
    uint32_t searchCursor = 0;    // the cursor picture, wide (1002fe3d; op 8b 1002352f; sp/se/sa: op 8b's second)
    // Printemps', Ete's and Automne's op 8b: the pictures it loads into +0x17f0 and +0x17f4 (wide).
    uint32_t search17f0 = 0, search17f4 = 0;
    uint32_t searchMask = 0;      // the mask name format, wide, %02d (1002fe81)
    uint32_t seHotspot = 0;       // ASCII SE name (10030049)
    uint32_t seYes = 0;           // ASCII SE name (10030313)
    uint32_t seNo = 0;            // ASCII SE name (100303f3)
    uint32_t scriptsHit = 0;      // char* table base (100300d1): the hotspot scripts, 1-based
    uint32_t scriptsExit = 0;     // char* table base (100305aa): the dialog's "yes" scripts
    // Hiver's rolling credits (state 0x28): FUN_10016600, FUN_100168a0, FUN_10016ad0.
    std::array<uint32_t, 6> hiverBases{};
    std::array<uint32_t, 4> hiverRolls{};
    uint32_t hiverBgm = 0;
    uint32_t hiverEnd = 0;
    // Printemps' rolling credits (state 0x29): FUN_10014af0, FUN_10014fc0.
    uint32_t spBase = 0;
    std::array<uint32_t, 5> spRolls{};
    uint32_t spBgm = 0;
    uint32_t spEnd = 0;
};

Names namesFor(Volume v) {
    Names n;
    switch (v) {
    case Volume::Printemps:
        n.movie1 = 0x10063d2c;  // 1000f576
        n.movie2 = 0x10063d48;  // 1000f56f
        n.spReplayBgm10 = 0x10063d6c;  // 1000f78f
        n.spReplayBgmD2 = 0x10063380;  // 1000f835
        n.spReplayBgm = 0x100633a8;    // 1000f842
        n.spBase = 0x1006450c;  // 10014b4b
        n.spRolls = {0x1006453c, 0x10064574, 0x100645ac, 0x100645e4, 0x1006461c};  // 10014ba3..10014d03
        n.spBgm = 0x10064654;   // 10014d5e
        n.spEnd = 0x10064660;   // 10015063
        n.search17f0 = 0x10064e94;    // op 8b 1001f366
        n.searchCursor = 0x10064ec4;  // 1001f3c7
        n.search17f4 = 0x10064eec;    // 1001f428
        break;
    case Volume::Ete:
        n.movie1 = 0x10067e9c;  // 1000f746
        n.movie2 = 0x10067eb8;  // 1000f73f
        n.search17f0 = 0x10068e9c;    // op 8b 1001f486
        n.searchCursor = 0x10068ecc;  // 1001f4e7
        n.search17f4 = 0x10068ef4;    // 1001f548
        break;
    case Volume::Automne:
        n.movie1 = 0x10068e10;  // 1000f986
        n.movie2 = 0x10068e2c;  // 1000f97f
        n.search17f0 = 0x10069e0c;    // op 8b 1001fb26
        n.searchCursor = 0x10069e3c;  // 1001fb87
        n.search17f4 = 0x10069e64;    // 1001fbe8
        break;
    case Volume::Hiver:
        n.movie1 = 0x1006f1b0;       // 10011a56
        n.movie1After4 = 0x1006f194; // 10011a4f
        n.movie2 = 0x1006f1cc;       // 10011a3f
        n.searchCursor = 0x10070370;
        n.searchMask = 0x100703ec;
        n.seHotspot = 0x1006e908;
        n.seYes = 0x1006dd44;
        n.seNo = 0x1006dd4c;
        n.scriptsHit = 0x100790f4;
        n.scriptsExit = 0x1007911c;
        n.hiverBases = {0x1006f91c, 0x1006f94c, 0x1006f97c, 0x1006f9ac, 0x1006f9dc, 0x1006fa0c};  // 100166c8..10016880
        n.hiverRolls = {0x1006fa3c, 0x1006fa6c, 0x1006fa9c, 0x1006facc};  // 10016907..10016a0f
        n.hiverBgm = 0x1006fafc;  // 10016a6a
        n.hiverEnd = 0x1006fb00;  // 10017047
        break;
    }
    return n;
}

// The paged credits, one routine shape in six states that differ only in these constants.
enum class CreditsSkip { EndingFlag1, ByCreditsEnding };
struct PagesParams {
    int8_t base;            // the constructor's byte 4
    uint32_t ctorT0;        // the constructor's +0xc (overwritten before any use)
    uint32_t bgmCtor;       // the BGM the constructor starts (ASCII name VA), 0 none
    uint32_t bgmAtBase1;    // the BGM started when background 1 loads (Ete 0x27), 0 none
    uint32_t baseFormat;    // the background name format (wide, %02d of byte 4), 0 if fixed
    uint32_t baseFixed;     // Hiver 0x2a's one background
    uint32_t pageFormat;    // the page name format (wide, %02d of byte 3 + 1)
    int32_t whiteOut;       // phase 1: the veil fades out over this
    int32_t pageIn;         // page phase 1
    int8_t lastPage;        // page phase 1 holds while (s8)byte 3 < this, else the pages end
    int32_t hold;           // page phase 2
    int32_t pageOut;        // page phase 3
    std::array<int8_t, 3> baseChange;  // after these pages the next background comes (0: none)
    int32_t whiteIn;        // phase 3: the veil comes back over this
    int32_t bgmFadeAtEnd;   // Automne 0x29: a BGM fade when the pages end, 0 none
    int32_t sub3Wait;       // sub-state 3
    bool twoPhaseEnd;       // sub-state 4: fade then wait (Automne, Hiver) or a fade only
    int32_t sub4Fade, sub4Wait;
    CreditsSkip skip;
};

// sp 0x27: ctor FUN_10013ba0; frame FUN_10013d00; pages FUN_10013e50; 3 FUN_10014120; 4 FUN_10014160.
const PagesParams kPrintemps27{1, 0x132a, 0x100644a8, 0, 0x100644ac, 0, 0x100644e0, 0x9c4, 0x4b0, 0xf, 6000,
                               0x4b0, {5, 10, 0}, 2000, 0, 10000, false, 5000, 0, CreditsSkip::EndingFlag1};
// se 0x27: ctor inline 1000b2ff..1000b31e; frame FUN_10013ce0; pages FUN_10013db0 (BGM at 10013e8b);
// 3 FUN_100140f0; 4 FUN_10014130.
const PagesParams kEte27{1, 0xdee, 0, 0x10068644, 0x10068610, 0, 0x1006864c, 0x5dc, 1000, 0xe, 4000, 1000,
                         {4, 8, 12}, 1000, 0, 6000, false, 5000, 0, CreditsSkip::EndingFlag1};
// se 0x29: ctor FUN_100141a0; frame FUN_10014300; pages FUN_10014450; 3 FUN_10014700; 4 FUN_10014130.
const PagesParams kEte29{5, 0xdee, 0x10068678, 0, 0x10068610, 0, 0x10068680, 2000, 1000, 0xe, 0x11f8, 1000,
                         {0, 0, 0}, 0x5dc, 0, 7000, false, 5000, 0, CreditsSkip::EndingFlag1};
// sa 0x27: ctor FUN_10013e40; frame FUN_10013fb0; pages FUN_10014080; 3 FUN_10014350; 4 FUN_10014390.
const PagesParams kAutomne27{1, 0x1686, 0x10069584, 0, 0x10069588, 0, 0x100695bc, 2000, 0x5dc, 0xe, 0x1996,
                             0x5dc, {4, 8, 12}, 2000, 0, 10000, true, 5000, 1000, CreditsSkip::EndingFlag1};
// sa 0x29: ctor FUN_10014610; frame FUN_10014770; pages FUN_100148e0 (fade 10014a9e); 3 FUN_10014bb0;
// 4 FUN_10014bf0.
const PagesParams kAutomne29{5, 0x1686, 0x100695e8, 0, 0x10069588, 0, 0x100695f0, 2000, 0x5dc, 0xe, 0x1964,
                             0x5dc, {0, 0, 0}, 2000, 0x251c, 10000, true, 0x1194, 1000,
                             CreditsSkip::ByCreditsEnding};
// sh 0x2a: ctor FUN_10017410; frame FUN_10017570; pages FUN_100176e0; 3 FUN_10017970; 4 FUN_100179b0.
const PagesParams kHiver2a{5, 0x1803, 0x1006fb30, 0, 0, 0x1006fb38, 0x1006fb74, 2000, 3000, 0x10, 0x184c,
                           0x9c4, {0, 0, 0}, 2000, 0, 5000, true, 0x9c4, 0x5dc, CreditsSkip::ByCreditsEnding};

const PagesParams* pagesParams(Volume v, StateKind kind) {
    const bool a = kind == StateKind::CreditsA;
    switch (v) {
    case Volume::Printemps: return a ? &kPrintemps27 : nullptr;  // sp 0x29 is the rolling one
    case Volume::Ete: return a ? &kEte27 : &kEte29;
    case Volume::Automne: return a ? &kAutomne27 : &kAutomne29;
    case Volume::Hiver: return a ? nullptr : &kHiver2a;  // sh 0x28 is the rolling one
    }
    return nullptr;
}

// --- Sound (the sound part's objects) ---

// The credits' BGM (e.g. Hiver 10016a1a..10016aab, FUN_10017410; sp FUN_10013ba0, se 10013e4b..10013ea5,
// sa FUN_10013e40): if the BGM object DAT_10b2b4d0 exists, handle+8 and FUN_10001000; a new object;
// "bgm/" + name + ".ogg" (FUN_10015970); Play(0), once; +0x10 = SetVolume = the config BGM volume
// (config + 0xc, e.g. DAT_1007afc4). The script's BGM name, loop byte and percentage are not touched:
// SoundState::playBgm is this sequence.
void startCreditsBgm(Game& g, uint32_t nameVa) { g.sound.playBgm(g, g.dllString(nameVa), false); }
// The ends (sh FUN_100171d0 / FUN_10017a90, sp FUN_100141d0 / FUN_10015170, se FUN_10014740, sa
// FUN_10014470): if the object exists, handle+8, FUN_10001000, DAT_10b2b4d0 = 0; SoundState::stopBgm.
void freeCreditsBgm(Game& g) { g.sound.stopBgm(g); }

// The search's sounds on the system SE object DAT_10b2b4d4 (10030007..1003006f, 100302c5..10030354,
// 100303ab..10030434): if it exists, handle+8 and FUN_10001000; new(0x1c); FUN_10015bd0 ("se/" + name +
// ".ogg"); Play(0); +0x10 = SetVolume = config + 0x10 (DAT_1007afc8): SoundState::playSystemSe.
void playSystemSe(Game& g, uint32_t nameVa) { g.sound.playSystemSe(g, g.dllString(nameVa)); }

// I+0x1f2 then I+0x1f1 (sp +0x1ca / +0x1c9), the message window's pending draw switch and the switch
// itself. Nyanroid keeps the I+0x1f1..0x1f4 bytes once, in TextState (state_scene.hpp says so); the text
// part's draw reads windowVisible.
void setWindowBytes(Game& g, uint8_t value) {
    g.text.windowVisiblePending = value;
    g.text.windowVisible = value;
}

// Himorogi's SetMouseCursor / MoveMouseCursor (0x10003b60): the core's host requests (a move also reaches
// OnMouseMove, as WM_MOUSEMOVE would).
void setMouseCursor(Game& g, int32_t id) { g.setMouseCursor(id); }
void moveMouseCursor(Game& g, int32_t x, int32_t y) { g.moveMouseCursor(x, y); }

// --- The interpreter bytes ops 5f, 61 and 64 reach ---------------------------------------------------

// The three ops index interpreter bytes with no bound: 5f reads +0x178b + (s8)b2 (+0x170b..+0x180a; Hiver
// 10023087, sp 1001f187, se 1001f2a7, sa 1001f947), 61 writes +0x178b + (u8)b2 (+0x178b..+0x188a; 100230f6, sp
// 1001f1f6, se 1001f316, sa 1001f9b6) and 64 reads +0x1807 + (s8)b2 (+0x1787..+0x1886; 10022cc7, sp 1001f0c7, se
// 1001f1e7, sa 1001f887). Offsets here are Hiver's and Automne's; Ete's are 4 lower and Printemps' 0x1d4 higher
// across the whole reach +0x170b..+0x188a, which has the same layout in all four DLLs (every interpreter access
// in it read; the other hits on these offsets are the state block's, S): the search bytes +0x1788..+0x17a4,
// dwords +0x17a8 / +0x17ac, the dialog button +0x17b0, the three rectangles +0x17b4..+0x17e3, the dialog's alpha
// and slide +0x17e4 / +0x17e8, layer pointers +0x1784 (op 62's), +0x17ec, +0x17f0, +0x17f4, a byte +0x17f8 the
// constructor zeroes (Hiver 1001c425, sp 100192d5, se 10018e15, sa 10019215), op 62's dwords +0x17fc / +0x1800,
// the bytes +0x1804..+0x180b and +0x181b of ops 62..64, and bytes no code but op 61 writes: +0x170b..+0x1783, the
// padding +0x17a5..+0x17a7, +0x17b1..+0x17b3 and +0x17f9..+0x17fb, and +0x180c..+0x181a, +0x181c..+0x188a.
// Printemps' blob writer saves four of those (+0x17f8, +0x180c..+0x180e, +0x181c: sp +0x19cc, +0x19e0..+0x19e2,
// +0x19f0; FUN_100176e0 10017d83..10017e00), so they live in SaveData; the rest in SearchState::loose.
constexpr int kWindowLo = 0x170b, kWindowHi = 0x188a;

// The byte fields of the reach (nullptr for a dword, a pointer or a loose byte).
uint8_t* windowByte(Game& g, int off) {
    SearchState& s = g.misc.search;
    PanelState& p = g.misc.panel;
    SaveData& sd = g.saveData;
    if (off >= 0x178b && off < 0x178b + 20) return &s.flags[static_cast<size_t>(off - 0x178b)];
    if (off >= 0x1807 && off < 0x180c) return &p.results[static_cast<size_t>(off - 0x1807)];
    if (off >= 0x180c && off < 0x180f) return &sd.panel19e0[static_cast<size_t>(off - 0x180c)];
    switch (off) {
    case 0x1788: return &s.number;
    case 0x1789: return &s.selected;
    case 0x178a: return &s.byte178a;
    case 0x179f: return &s.hover;
    case 0x17a0: return &s.byte17a0;
    case 0x17a1: return &s.sub;
    case 0x17a2: return &s.cursorShown;
    case 0x17a3: return &s.active;
    case 0x17a4: return &s.byte17a4;
    case 0x17b0: return &s.dialogButton;
    case 0x17f8: return &sd.panel19cc;
    case 0x1804: return &p.count;
    case 0x1805: return &p.value;
    case 0x1806: return &p.byte1806;
    case 0x181b: return &p.byte181b;
    case 0x181c: return &sd.panel19f0;
    default: return nullptr;
    }
}

// The dword fields (all 4-aligned): the dword holding `off`, its byte `k` (little-endian).
int32_t* windowDword(MiscState& m, int off, int& k) {
    SearchState& s = m.search;
    const int at = off & ~3;
    k = off - at;
    if (at >= 0x17b4 && at < 0x17e4) {
        MiscRect& r = s.rects[static_cast<size_t>((at - 0x17b4) / 16)];
        int32_t* side[4] = {&r.left, &r.top, &r.right, &r.bottom};
        return side[(at - 0x17b4) % 16 / 4];
    }
    switch (at) {
    case 0x17a8: return &s.dword17a8;
    case 0x17ac: return &s.dword17ac;
    case 0x17e4: return &s.dialogAlpha;
    case 0x17e8: return &s.dialogSlide;
    case 0x17fc: return &m.panel.dword17fc;
    case 0x1800: return &m.panel.dword1800;
    default: return nullptr;
    }
}

// The four layer-pointer dwords (the constructor zeroes all four: Hiver 1001c3f5..1001c41f, sp 100192a5..100192cf,
// se 10018de5..10018e0f, sa 100191e5..1001920f): their SearchState::wild index, or -1.
enum PointerSlot { kPanelLayer = 0, kCursorLayer = 1, kLayer17f0 = 2, kLayer17f4 = 3 };
int pointerSlot(int off) {
    switch (off & ~3) {
    case 0x1784: return kPanelLayer;
    case 0x17ec: return kCursorLayer;
    case 0x17f0: return kLayer17f0;
    case 0x17f4: return kLayer17f4;
    default: return -1;
    }
}
constexpr int kPointerOffset[4] = {0x1784, 0x17ec, 0x17f0, 0x17f4};

bool layerLive(const MiscState& m, int slot) {
    switch (slot) {
    case kPanelLayer: return m.panel.layer != nullptr;
    case kCursorLayer: return m.search.cursor.exists;
    case kLayer17f0: return m.search.layer17f0.exists;
    default: return m.search.layer17f4.exists;
    }
}

char hexDigit(int v) { return "0123456789abcdef"[v & 0xf]; }
std::string hexOffset(int off) {
    std::string s;
    for (int sh = 12; sh >= 0; sh -= 4) s += hexDigit(off >> sh);
    return "+0x" + s;
}

// The two Himorogi exports the DLL calls with these pointers, and the dword each reads through it first:
// DestroyLayer (0x10005ae0 -> 0x100085a0, `CMP [p + 4], 0` at 0x100085b6, when p != 0) and DrawLayerXYWHAlpha
// (`MOV EAX, [p + 0x40]` at 0x10005cf2, then CALL EAX).
struct LayerUse {
    const char* name;
    uint32_t off;
    const char* site;
};
constexpr LayerUse kDestroyLayer{"DestroyLayer", 4, "Himorogi 0x100085b6"};
constexpr LayerUse kDrawLayer{"DrawLayerXYWHAlpha", 0x40, "Himorogi 0x10005cf2"};

// Before the DLL uses one of the four pointers (DestroyLayer when non-zero, a draw): false when op 61 has made it an
// address that is no layer (a non-zero value it stored; the slot is cleared whenever the pointer becomes zero
// again). Its bytes are op 61's, and the others 0 for a pointer that was zero or the live layer's heap address
// (not settled). A: when every pointer those bytes allow has its first dword read in the never-mapped first 64 KiB
// or above 0x7ffeffff (dwordReadFaults), the process ends. B otherwise: the read may find mapped memory and run on
// (DestroyLayer returns on a 0 there; the draw calls whatever it read): the error and state 6.
bool pointerUsable(Game& g, int slot, const LayerUse& use) {
    const SearchState::WildPointer& w = g.misc.search.wild[static_cast<size_t>(slot)];
    if (w.written == 0) return true;
    uint32_t mask = 0xffffffffu;
    if (layerLive(g.misc, slot)) {
        mask = 0;
        for (int k = 0; k < 4; ++k)
            if (w.written >> k & 1) mask |= 0xffu << (8 * k);
    }
    const std::string what = std::string(use.name) + " on the layer pointer at interpreter " +
                             hexOffset(kPointerOffset[slot]) + ", which op 61 changed to " + pointerText(w.value, mask);
    if (dwordReadFaults(w.value, mask, use.off))
        g.crash(what + ": its read of [p + " + std::to_string(use.off) + "] (" + use.site +
                ") is an access violation (never-mapped memory)");
    diagnose(g, what + ": its read of [p + " + std::to_string(use.off) + "] (" + use.site +
                    ") depends on what the process has mapped there (not settled by the binaries: B)");
    g.setState(states::Halt);
    return false;
}

// The DLL stores a new value (a new layer or zero) into the pointer: op 61's bytes are gone.
void pointerAssigned(Game& g, int slot) { g.misc.search.wild[static_cast<size_t>(slot)] = {}; }

}  // namespace

// The reach's byte at Hiver offset `off` (the byte view's too, interp_bytes.cpp K::Search). A field: as Nyanroid
// keeps it. A layer pointer: op 61's bytes where it stored them, 0 for a zero pointer's, else a live layer's heap
// address (B). A byte no code but op 61 stores (SearchState::loose): op 61's (or an overrun's) value once one has
// stored it, else the heap's (B: the interpreter is a `new` with no memset).
SearchReachByte searchReachByte(Game& g, int off) {
    SearchReachByte r;
    if (off < kWindowLo || off > kWindowHi) {
        // C, Nyanroid's own check: the ops' u8 / s8 indices cannot make such an offset, and the byte view hands
        // only offsets of the reach here, so no input reaches it.
        r.why = "interpreter " + hexOffset(off) + " is outside the search fields' reach (C: Nyanroid's own check)";
        r.cls = 'C';
        return r;
    }
    r.known = true;
    if (const uint8_t* b = windowByte(g, off)) {
        r.value = *b;
        return r;
    }
    int k = 0;
    if (const int32_t* d = windowDword(g.misc, off, k)) {
        r.value = static_cast<uint8_t>(static_cast<uint32_t>(*d) >> (8 * k));
        return r;
    }
    if (const int slot = pointerSlot(off); slot >= 0) {
        const SearchState::WildPointer& w = g.misc.search.wild[static_cast<size_t>(slot)];
        if (w.written >> k & 1) {
            r.value = static_cast<uint8_t>(w.value >> (8 * k));
            return r;
        }
        if (!layerLive(g.misc, slot)) return r;  // a zero pointer's byte
        r.known = false;
        r.why = "interpreter " + hexOffset(off) + " is a byte of the layer pointer at " +
                hexOffset(kPointerOffset[slot]) + " (B: a live layer's heap address, which the binaries do not settle)";
        return r;
    }
    const size_t i = static_cast<size_t>(off - kWindowLo);
    if (g.misc.search.looseStored[i]) {
        r.value = g.misc.search.loose[i];
        return r;
    }
    r.known = false;
    r.why = "interpreter " + hexOffset(off) + " is a byte no code but op 61 stores, which no store has reached yet (B: "
            "the heap's byte, the interpreter being a `new` with no memset)";
    return r;
}

namespace {

// Ops 5f's and 64's read: the byte, or the error and state 6 with its class (searchReachByte).
uint8_t readWindow(Game& g, int off) {
    const SearchReachByte b = searchReachByte(g, off);
    if (!b.known) fail(g.where() + ": the search op's read of " + b.why);
    return b.value;
}

// Op 61's store (and an overrun's through the byte view, setSearchReachByte). An offset outside the reach is C,
// Nyanroid's own check: neither op 61's u8 index nor the byte view (which hands only the reach's offsets) makes one.
void writeWindow(Game& g, int off, uint8_t value) {
    if (off < kWindowLo || off > kWindowHi)
        fail("interpreter " + hexOffset(off) + " is outside the ops' reach (C: Nyanroid's own check)");
    if (uint8_t* b = windowByte(g, off)) {
        *b = value;
        return;
    }
    int k = 0;
    if (int32_t* d = windowDword(g.misc, off, k)) {
        const uint32_t mask = 0xffu << (8 * k);
        *d = static_cast<int32_t>((static_cast<uint32_t>(*d) & ~mask) | (uint32_t{value} << (8 * k)));
        return;
    }
    if (const int slot = pointerSlot(off); slot >= 0) {
        // A byte of a layer pointer. The pointer is zero again only when every byte is: a zero pointer's other
        // bytes are 0; a live layer's are its heap address (Guess: not all zero, and not equal to what op 61 stores,
        // so the pointer stays non-zero until all four bytes are written 0). Zero: the DLL no longer has the layer
        // (never drawn or destroyed again: Nyanroid drops it). Otherwise the pointer is no layer (`wild`).
        SearchState::WildPointer& w = g.misc.search.wild[static_cast<size_t>(slot)];
        w.value = (w.value & ~(0xffu << (8 * k))) | (uint32_t{value} << (8 * k));
        w.written = static_cast<uint8_t>(w.written | 1u << k);
        const bool live = layerLive(g.misc, slot);
        if (w.value == 0 && (!live || w.written == 0xf)) {
            w = {};
            if (live) {
                switch (slot) {
                case kPanelLayer: g.misc.panel.layer.reset(); break;
                case kCursorLayer: g.misc.search.cursor.reset(); break;
                case kLayer17f0: g.misc.search.layer17f0.reset(); break;
                default: g.misc.search.layer17f4.reset(); break;
                }
            }
        }
        return;
    }
    g.misc.search.loose[static_cast<size_t>(off - kWindowLo)] = value;
    g.misc.search.looseStored[static_cast<size_t>(off - kWindowLo)] = true;
}

}  // namespace

void setSearchReachByte(Game& g, int off, uint8_t value) { writeWindow(g, off, value); }

namespace {

// --- The search (Hiver state 0x25, FUN_1002fde0) -------------------------------------------------

constexpr size_t kMaskSize = 0xe1000;  // 1280 x 720 (memset 1002fe5a)

// The .bss after the mask buffer (0x10a49fb8 + 0xe1000 = 0x10b2afb8), which a larger mask file overwrites. Read
// for every global there (each reference in the asm): up to 0x10b2b48f, the header copies the ops make as they run
// (globals.hpp: op 3f's at 0x10b2afb8, .., op 60's own at 0x10b2b150, .., op 04's at 0x10b2b488), which the next
// run of their op overwrites and which op 25 (op 22's byte 3), ops bf / c0 and op 60 also read past their own; the
// choice particles (ChoiceParticle: size 0x10b2afe0, phase 0x10b2b080, step 0x10b2b1b8, x 0x10b2b230, y 0x10b2b2f0,
// kind 0x10b2b3f8, 48 words each) and their clock 0x10b2b22c (ChoiceState::particleTime): writeDataByte. From
// 0x10b2b490 on lie the engine's globals (globals.hpp): first the backlog's, the settings' and the exit menu's
// object pointers (states 0xe, 0xc, 0xd), 0 while their screens are closed, as they are in the search and at its
// load restore: a byte equal to the one there changes nothing; any other makes the same frame's exit pass
// (FUN_1000b990, `state != v && pointer != 0`) destroy an object through it (0x10b2b494 first, FUN_1000ab80
// reading [p + 0x8b4]; then 0x10b2b490, FUN_1000bcc0 and FUN_100012a0's [p + 0x254]; 0x10b2b498 later). Then the
// state block's pointer 0x10b2b49c, which every frame uses (a heap address; Guess: the bytes differ from it), and
// the run flag, the input and the other objects after it. B: the frame goes on with its engine's globals
// overwritten; which of them it uses first (the window buttons of the same frame can change the state the exit
// pass tests), and a partly overwritten heap pointer, are not settled by the binaries here: Nyanroid stops at once
// with the error and state 6. The .data section ends at 0x10b2d000 (VirtualSize 0xab56d8 from 0x10077000, rounded
// to its page); .rsrc after it is read-only (Characteristics 0x40000040).
constexpr uint32_t kMaskEnd = 0x10b2afb8;
constexpr uint32_t kDataEnd = 0x10b2d000;

// Sub-state 0's and the load restore's mask load (1002fe4f..1002febf; FUN_1002ed00 1002ed89..1002eded): memset the
// buffer DAT_10a49fb8 (0xe1000 bytes), wsprintfW(the mask format, u8 number), OpenStream(name, 1), then, if it
// opened, the stream's size (fn+0x14) and its read (fn+0xc) of that many bytes into the buffer, and CloseStream
// (NULL-safe, Himorogi 0x1000b750). A missing file leaves the zeros. The read has no bound: past 0xe1000 bytes it
// goes on over the globals after the buffer (writeDataByte). False when that is a stop. The one
// mask the game ships is exactly 0xe1000 bytes.
// A member of an .iga archive is read by IGAFileSystem's open (Himorogi FUN_1001c4b0, vtable 0x1004427c + 0x20)
// into a heap block and decoded there, and given as a memory stream (FUN_1001ac80, vtable 0x100442a4) whose read
// (0x1001a6d0) is one memcpy (0x1001a747 -> 0x100277f0) into the buffer. A member longer than the buffer up to
// .data's end (0xe1000 + 0x2048 bytes) has the memcpy write into .rsrc: an access violation inside the read (A: the
// process ends before the frame goes on). A loose file goes through the CRT's file read (not traced here): the
// overrun of the engine's globals below.
bool loadMask(Game& g, const Names& n) {
    SearchState& s = g.misc.search;
    s.mask.assign(kMaskSize, 0);
    const std::string name = format(g.dllWideString(n.searchMask), {s.number});
    auto f = g.open(name);
    if (!f) return true;
    const Bytes bytes = f->readAll();
    if (bytes.size() > kMaskSize + (kDataEnd - kMaskEnd) && g.files().locate(name))
        g.crash(name + " is " + std::to_string(bytes.size()) + " bytes: the archive stream's memcpy (Himorogi " +
                "0x1001a747) into the 0xe1000-byte mask buffer writes past .data into Script.dll's read-only .rsrc (" +
                hex8(kDataEnd) + "): an access violation");
    std::copy_n(bytes.begin(), std::min(bytes.size(), kMaskSize), s.mask.begin());
    for (size_t i = kMaskSize; i < bytes.size(); ++i) {
        const uint32_t at = kMaskEnd + static_cast<uint32_t>(i - kMaskSize);
        // The engine's globals as Nyanroid keeps them (globals.hpp writeDataByte): a byte equal to a pointer's, or
        // one onto a scalar, lands; one that changes an object pointer stops (B, as above), as does a value a bool
        // field cannot hold (C).
        const DataStore st = writeDataByte(g, at, bytes[i]);
        if (st.done) continue;
        diagnose(g, name + " is " + std::to_string(bytes.size()) +
                        " bytes: the read past the 0xe1000-byte mask buffer goes on over the engine's globals: " +
                        st.why);
        s.maskFault = true;
        g.setState(states::Halt);
        return false;
    }
    return true;
}

void searchRects(SearchState& s) {
    s.rects[0] = {0x456, 0x28, 0x4ec, 0x46};    // +0x17b4 (1002ff15)
    s.rects[1] = {0x212, 0x182, 0x26d, 0x1a2};  // +0x17c4: the dialog's "yes"
    s.rects[2] = {0x294, 0x182, 0x2ef, 0x1a2};  // +0x17d4: "no"
}

// FUN_1001d660 on the char* at base + 4 * index (100300d1 / 100305aa; the tables 0x100790f4 and 0x1007911c, 256
// entries each in .data, which no code writes). The loader's first act is strlen on the name (1001d6d0): a
// NULL entry (79 of the hit table's, 86 of the exit table's) or a small integer (18 in each; all under 0x10000,
// the never-mapped null region) is an access violation. The others point at .rdata
// names (none empty); one that is not a script is missing (Game::loadScript) as in the DLL.
// A NULL or small entry: the strlen's first read (sh 1001d6d5, `MOV DL, [EAX]`) is an access violation (A: the
// process ends; neither is relocated, so it is that value wherever the DLL lies). An entry the file does not hold, or
// one pointing outside the file's sections, is C: Nyanroid's check (the installed DLLs have none), the error and
// state 6.
bool loadTableScript(Game& g, uint32_t base, uint8_t index) {
    const auto& dll = g.files().scriptDll();
    // The entry as the run has left it (globals.hpp liveTablePointer: B for one a store made a pointer elsewhere).
    const auto ptr = dll ? liveTablePointer(g, base + 4u * index) : std::nullopt;
    if (ptr && *ptr < 0x10000)
        g.crash("search " + std::to_string(index) + "'s script entry at " + hex8(base + 4u * index) + " is " +
                hex8(*ptr) + ": the loader's strlen (1001d6d5) reads it, an access violation");
    if (!ptr || !dll->read8(*ptr)) {
        diagnose(g, "search " + std::to_string(index) + "'s script entry at " + hex8(base + 4u * index) +
                        " is not in plugin/Script.dll's sections (Nyanroid's check: C)");
        g.setState(states::Halt);
        return false;
    }
    g.loadScript(g.dllString(*ptr));
    return true;
}

MiscLayer& searchLayer(SearchState& s, int slot) {
    return slot == kCursorLayer ? s.cursor : slot == kLayer17f0 ? s.layer17f0 : s.layer17f4;
}

// DestroyLayer on +0x17f0, +0x17ec and +0x17f4 when non-zero, each then zeroed (10030074..100300b6,
// 10030515..10030559). False at a pointer op 61 changed (pointerUsable: the process ends, or B).
bool destroySearchLayers(Game& g) {
    for (const int slot : {kLayer17f0, kCursorLayer, kLayer17f4}) {
        if (!pointerUsable(g, slot, kDestroyLayer)) return false;
        searchLayer(g.misc.search, slot).reset();
        pointerAssigned(g, slot);
    }
    return true;
}

// The search layers' re-creation (sub-state 0 1002fe17..1002fe49, op 8b, the load restore 1002ed1c..1002ed83):
// DestroyLayer when non-zero, the pointer zeroed, FUN_1003e240 (CreateLayer 32 x 32 by buffering mode) into it,
// LoadImageLayer. False at a pointer op 61 changed (pointerUsable: the process ends, or B).
bool remakeSearchLayer(Game& g, int slot, uint32_t nameVa) {
    if (!pointerUsable(g, slot, kDestroyLayer)) return false;
    imageLayer(g, searchLayer(g.misc.search, slot), g.dllWideString(nameVa));
    pointerAssigned(g, slot);
    return true;
}

// --- Op 5d's fast-forward stop (Hiver 10022d2d..10023013) ------------------------------------------

// FUN_1002ddc0 (the scene rebuild, 10022d2e), then op 1b's catch-up block, which op 5d repeats instruction
// for instruction (op_5d.md Verification): every named slot's rectangle from its reloaded layer (the scale
// byte I+0x1d94 + i, the placement I+0x1d44 / 0x1d6c, fn+0x34 / fn+0x38 or 0 without a layer; 10022d9f..
// 10022f59), then the background (I+0x1ea set or a background name staged), every named slot and the
// extra picture shown with fn+0x3c(1) (10022f76..10023008). Both are the scene part's declared calls.
// Last I+0x2130 = 0 (10023013).
void stopFastForwardForSearch(Game& g) {
    g.scene.rebuild(g);
    g.scene.placeAfterRebuild(g);
    g.interp().fastForward = false;
}

// Win32 PtInRect: right and bottom are outside.
bool inRect(const MiscRect& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

void searchFrame(Game& g, const Names& n) {
    SearchState& s = g.misc.search;
    MiscState& m = g.misc;
    Interpreter& in = g.interp();
    if (s.maskFault) {  // loadMask's error (B): the DLL has overwritten its engine's globals
        g.setState(states::Halt);
        return;
    }
    switch (s.sub) {
    case 0:  // 1002fe17
        if (!remakeSearchLayer(g, kCursorLayer, n.searchCursor)) return;  // 1002fe17..1002fe49
        if (!loadMask(g, n)) return;
        in.waitStart = g.now();  // I+0x22a0 (1002fedd)
        s.dword17ac = 0;
        s.active = 1;
        s.byte17a4 = 0;
        s.sub = 2;
        s.byte17a0 = 0;
        s.dialogButton = 0;
        searchRects(s);
        setWindowBytes(g, 0);  // I+0x1f2 = I+0x1f1 = 0 (1002ff51 / 1002ff57)
        [[fallthrough]];
    case 2: {  // 1002ff5d
        g.text.searchWindowButtons(g);  // FUN_10025c00
        const int x = g.input().x, y = g.input().y;
        const bool inside = static_cast<uint32_t>(y) - 0x10u <= 0x2acu;  // 16 <= y <= 700, unsigned (1002ff71)
        if (inside) {
            if (s.cursorShown == 0) {
                s.cursorShown = 1;
                setMouseCursor(g, 0x66);
                moveMouseCursor(g, x + 1, y + 1);
            }
        } else if (s.cursorShown == 1) {
            s.cursorShown = 0;
            setMouseCursor(g, 0);
        }
        if (!inside) break;  // 1002ffcc: the rest only with the pointer in the band
        // The byte at 0x10a49fb8 + y * 0x500 + x (1002ffd2..1002ffe4): y is held to 16..700 above, x is not
        // checked, so an x outside 0..1279 reads a byte of a neighbouring row; only x < -20480 or x >= 25600 would
        // leave the buffer, for the DLL's other globals (Guess: 0 there). The PC cannot deliver such an x: it is
        // the client-area position (WM_MOUSEMOVE; no SetCapture anywhere) through Himorogi's GetPosFrameBuffer
        // (0x10003ae0: (x - dest left) * 1280 / dest width + frame left), and the window has no sizing border
        // (Hiver's FLOWERS.exe creates it 0x10ca0000 at 0x402007; Himorogi's FUN_10004110 / FUN_10004720 set it
        // 0xca0000 windowed or WS_POPUP full-screen, and size it themselves), so the frame is letterboxed by at
        // most the display's own margin (a 32:9 display: x -640..1919). (A host view of an extreme shape could.)
        // An empty mask (op 8b before any load in this session) is the .bss buffer's zeros.
        const int64_t at = int64_t{y} * 0x500 + x;
        s.hover = at >= 0 && at < static_cast<int64_t>(s.mask.size()) ? s.mask[static_cast<size_t>(at)] : 0;
        if (!g.input().left) break;  // 1002ffea
        g.clearInput();               // 1002fff6
        if (s.hover == 0) break;      // 1002fffb
        playSystemSe(g, n.seHotspot); // 10030007..1003006f
        if (!destroySearchLayers(g)) return;  // 10030074..100300b6
        s.selected = static_cast<uint8_t>(s.hover - 1);  // 100300cb
        if (!loadTableScript(g, n.scriptsHit, s.number)) break;  // 100300d1..100300da
        setWindowBytes(g, 1);  // I+0x1f2 = I+0x1f1 = 1 (100300e6 / 100300ed)
        if (s.cursorShown == 1) {
            s.cursorShown = 0;
            setMouseCursor(g, 0);
        }
        s.active = 0;
        s.byte17a4 = 0;
        g.setState(Run);  // 10030114
        break;
    }
    // Sub-states 3..10: the exit dialog. No code writes 3 to +0x17a1 (writes: 1002303d, 1002355e, 1002ee8e,
    // 1002ff02 and the dialog's own); op 61's unchecked index 22 can, but the state is entered only through op 5d
    // (0), op 8b (2), the load restore (2) or a screen left back to it (unchanged, and no script runs in between),
    // so nothing reaches them; kept as the DLL has them.
    case 3: {  // 10030120: the dialog fades in over 500 ms
        const uint32_t start = stampTime(g, in.waitStart, "the search dialog's fade in (I+0x22a0)");
        const int32_t e = static_cast<int32_t>(g.now() - start);
        const int32_t a = static_cast<int32_t>(static_cast<uint32_t>(e) * 0xffu) / 500;
        s.dialogAlpha = a;
        s.dialogSlide = static_cast<int32_t>(static_cast<uint32_t>(e) * 0x40u) / 500;
        if (a > 0xfe || g.input().left || g.input().ctrl || skipByte(g)) {
            g.clearInput();
            s.dialogAlpha = 0xff;
            s.dialogSlide = 0x40;
            s.dialogButton = 0;
            if (g.configByte(0xce) == 0) {  // config + 0xce (0x1007b086): glide the cursor
                s.sub = 4;
            } else {
                m.glideTargetX = ((s.rects[1].right - s.rects[1].left) >> 1) + s.rects[1].left;
                m.glideTargetY = ((s.rects[1].bottom - s.rects[1].top) >> 1) + s.rects[1].top;
                m.glideStartX = g.input().x;
                m.glideStartY = g.input().y;
                in.waitStart = g.now();
                s.sub = 10;
            }
        }
        break;
    }
    case 4: {  // 1003023c: hover and choose
        s.dialogButton = 0;
        for (int i = 0; i < 2; ++i) {
            if (inRect(s.rects[1 + i], g.input().x, g.input().y)) {
                s.dialogButton = static_cast<uint8_t>(i + 1);
                break;
            }
            s.dialogButton = 0;
        }
        if (g.input().left) {
            g.clearInput();
            if (s.dialogButton == 0) break;
            playSystemSe(g, n.seYes);  // 10030313
        } else {
            if (!g.input().right) break;
            g.clearInput();
            playSystemSe(g, n.seNo);  // 100303f3
            s.dialogButton = 2;
        }
        s.sub = 5;
        s.dialogSlide = 0;
        in.waitStart = g.now();
        break;
    }
    case 5: {  // 10030443: the dialog fades out over 500 ms
        const uint32_t e = g.now() - stampTime(g, in.waitStart, "the search dialog's fade out (I+0x22a0)");
        s.dialogAlpha = 0xff - static_cast<int32_t>(e * 0xffu) / 500;
        const int32_t slide = static_cast<int32_t>(e * 0x40u) / 500;
        s.dialogSlide = slide;
        if (slide > 0x3f || g.input().left || g.input().ctrl || skipByte(g)) {
            g.clearInput();
            s.dialogAlpha = 0;
            s.dialogSlide = 0x40;
            s.byte17a4 = 0;
            if (s.dialogButton == 1) {
                s.sub = 6;
            } else {
                s.dialogButton = 0;
                s.sub = 2;
            }
        }
        break;
    }
    case 6:  // 10030515: leave through the table at 0x1007911c
        if (!destroySearchLayers(g)) return;  // 10030515..10030559
        s.sub = 0;
        s.active = 0;
        s.byte17a4 = 0;
        s.byte178a = 0;
        s.dialogAlpha = 0;
        s.dialogSlide = 0;
        s.byte17a0 = 0;
        s.hover = 0;
        s.dialogButton = 0;
        setWindowBytes(g, 1);  // 1003059c / 100305a3
        if (!loadTableScript(g, n.scriptsExit, s.number)) break;  // 100305aa
        g.setState(Run);  // 100305be
        break;
    case 10: {  // 100305ca: glide the cursor to "yes" over 200 ms
        const uint32_t start = stampTime(g, in.waitStart, "the search dialog's cursor glide (I+0x22a0)");
        const uint16_t t = static_cast<uint16_t>(((g.now() - start) * 0x5au) / 200u);  // MUL: unsigned
        if (t < 0x5a) {
            // FILD, FMUL pi, FDIV 180 in the x87 unit; the CRT sine 0x10066450 (its SSE2 path when SSE2 is there
            // and all exceptions are masked, else FSIN); FMUL by the distance; the CRT's truncation 0x10066360
            // (CVTTSD2SI on the stored double), the low word kept (MOVSX / CWDE). Guess: the x87 precision control
            // is 53 or 64 bits. Over t 0..89 and distances -1500..1500, double arithmetic gives the same pixels
            // as both; at single precision (what D3D9's CreateDevice sets without FPU_PRESERVE, if it reaches
            // this thread: draw-himorogi.md leaves that open) t 60 with an even distance d gives d / 2, where
            // double's d * 0.49999999999999994 truncates one pixel short of it. std::sin stands in for the
            // CRT's SSE2 sine (the same rounding assumed). Unreachable (sub-state 3 above).
            const double sn = std::sin((t + 0x5a) * 3.141592653589793 / 180.0);  // 0x1006e268, 0x10070bf0
            const int16_t dy = static_cast<int16_t>(static_cast<int32_t>((m.glideStartY - m.glideTargetY) * sn));
            const int16_t dx = static_cast<int16_t>(static_cast<int32_t>((m.glideStartX - m.glideTargetX) * sn));
            moveMouseCursor(g, dx + m.glideTargetX, dy + m.glideTargetY);
        } else {
            moveMouseCursor(g, m.glideTargetX, m.glideTargetY);
            s.sub = 4;
        }
        break;
    }
    default: break;  // 10030677
    }
}

// --- The movie (state 0x1a) -----------------------------------------------------------------------

// The seen flag the movie state tests and sets: seen[number], or in Hiver seen[4] when ending flag 4 has
// swapped movie 1 for the second opening (10011b14, 10011c56).
SeenFlag movieSeenFlag(Game& g, Volume v) {
    const MovieState& mv = g.misc.movie;
    if (v == Volume::Hiver && endingFlag(g, 4) && mv.number == 1) return movieSeen(g, 4);
    return movieSeen(g, static_cast<uint32_t>(mv.number));
}

// The movie's screen object (DAT_10b2b4c8; sp DAT_104a7184, se DAT_10a42628, sa DAT_10a436cc). The enter pass
// makes it inline (1000b743..1000b771; sp 1000ae35.., se 1000b124.., sa 1000b335..): new(0x10), byte 0 and +4 /
// +8 / +0xc zeroed. The exit pass destroys it with FUN_1000abd0 (1000bb0b): "Stop", DestroyLayer, delete. The
// movie number is the interpreter's (I+0x1b4): neither touches it.
void createMovie(Game& g) {
    MovieState& mv = g.misc.movie;
    const int32_t number = mv.number;
    mv = MovieState();
    mv.number = number;
    mv.exists = true;
}

void destroyMovie(Game& g) {
    MovieState& mv = g.misc.movie;
    const int32_t number = mv.number;
    mv = MovieState();
    mv.number = number;
}

void movieFrame(Game& g, Volume v, const Names& n) {
    MovieState& mv = g.misc.movie;
    switch (mv.sub) {
    case 0: {  // FUN_100119e0 (sp FUN_1000f510, se FUN_1000f6e0, sa FUN_1000f920)
        // CreateLayer(L"Movie", 0, 0, 32, 32) (L"Sakaki" in buffering modes 1..2, which Himorogi never reports):
        // Movie.dll's InstantiationLayer (M:0x100036e0) makes the movie object with it. Guess: its "complete"
        // latch (+0x14) starts 0: operator new does not clear the block and nothing writes the byte before
        // IsComplete (M:0x1000372b..0x1000375a), so it is whatever the heap held; any value but 1 reads as "not
        // complete" (Script.dll compares the zero-extended byte with 1, sh 10011c04).
        createLayer(mv.layer, 0x20, 0x20);
        mv.complete = false;
        mv.graphDuration = 0;  // no graph yet: GetDuration's 0.0 (M:0x10003b0c)
        uint32_t name = 0;
        if (mv.number == 1) name = v == Volume::Hiver && endingFlag(g, 4) ? n.movie1After4 : n.movie1;
        else if (mv.number == 2) name = n.movie2;
        // LoadImageLayer passes the .mpg to Movie.dll's "SetImage" (loadMovieLayer: the layer takes the
        // picture's size when the graph connects; the front end builds the graph and gives graphDuration); other
        // numbers load nothing and the layer stays 32 x 32.
        if (name) {
            loadMovieLayer(g, mv.layer, g.dllWideString(name));
        } else {
            // No SetImage, so no graph: IsComplete takes no event and returns the latch for ever (M:0x1000326a), and
            // only the seen-flag skip of sub-state 2 ends the state on the PC (movie.md 10.2). No shipped script
            // asks for such a number; the front end ends the movie at once (its choice, logged).
            g.diagnostics().warnings.push_back(g.where() + ": movie " + std::to_string(mv.number) +
                                               " has no file: on the PC it never completes, only a seen movie's skip ends it");
        }
        fillLayer(mv.layer, 0);
        mv.shown = false;  // layer fn+0x3c(0)
        mv.sub = 1;
        break;
    }
    case 1:  // FUN_10011a90 (sp FUN_1000f5b0, se FUN_1000f780, sa FUN_1000f9c0), each call only on a non-null layer
        // "Play" (M:0x10003955): IMediaControl::Run; "SetPosition" with 0 (M:0x10003bcb): put_CurrentPosition(0.0),
        // a seek to stream time 0 on the running graph. The front end starts the graph's clock at this frame.
        mv.playing = true;
        mv.position = 0;
        // "GetDuration" (M:0x10003b09): IMediaPosition::get_Duration chopped to whole seconds (FISTP with RC
        // 0xc00, M:0x10003b2a..0x10003b40), 0.0 without a graph; into +4 (sh 10011adb, sp 1000f5fb), which nothing
        // reads (movie.md 7.5).
        mv.duration = mv.layer.exists ? mv.graphDuration : 0;
        mv.shown = true;   // fn+0x3c(1)
        mv.sub = 2;
        break;
    case 2: {  // FUN_10011b00 (sp FUN_1000f620, se FUN_1000f7f0, sa FUN_1000fa30)
        // "GetPosition" (M:0x10003b6a: get_CurrentPosition chopped to whole seconds, 0.0 without a graph) into +8
        // (sh 10011b1e, sp 1000f644), which nothing reads: the front end writes `position` for each frame of this
        // sub-state from the graph's clock.
        // The flag is read first, every frame (sh 10011b97, then the right button and Ctrl; sp 1000f64d, se
        // 1000f81d, sa 1000fa5d): where that read faults for every load address the game ends here (A); past the image
        // otherwise the read itself may fault (B at once). A read in the image cannot fault, and its byte decides only
        // with a right click or Ctrl down.
        const ByteRead seen = readSeen(g, movieSeenFlag(g, v),
                                       v == Volume::Hiver ? "10011b97" : v == Volume::Printemps ? "sp 1000f64d"
                                       : v == Volume::Ete ? "se 1000f81d" : "sa 1000fa5d");
        if (seen.kind == ByteRead::MayFault) {
            seenUnsettled(g, seen);
            break;
        }
        if (g.input().right || g.input().ctrl) {
            if (seen.kind != ByteRead::Known) {
                seenUnsettled(g, seen);
                break;
            }
            if (seen.value) {  // a left click does not skip
                g.clearInput();
                mv.playing = false;  // "Stop" (M:0x1000398a): IMediaControl::Stop; the texture keeps the last picture
                mv.sub = 3;
            }
        }
        // "IsComplete" (M:0x10003c3f -> FUN_10003260), asked after a skip too: one graph event taken (GetEvent with
        // timeout 0), EC_COMPLETE latching +0x14 to 1; the zero-extended latch compared with 1 (sh 10011c04). The
        // front end sets `complete` (movieFinished) when the graph would report the end; a second "Stop" then.
        if (mv.complete) {
            mv.playing = false;
            mv.sub = 3;
        }
        break;
    }
    case 3: {  // FUN_10011c30
        // SetTransitionType(0), BeginTransition(0x7d0) (10011c32 / 10011c3d): Himorogi's, through the core.
        g.setTransitionType(0);
        g.beginTransition(2000);
        // DestroyLayer, +0xc = 0: the movie layer's Release (M:0x100037a0) stops the graph again and tears it down.
        mv.layer.reset();
        mv.shown = false;
        mv.playing = false;
        writeSeen(g, movieSeenFlag(g, v),
                  v == Volume::Hiver ? "10011c82" : v == Volume::Printemps ? "sp 1000f712"
                  : v == Volume::Ete ? "se 1000f8e2" : "sa 1000fb22");
        if (g.state() == states::Halt) break;
        mv.sub = 4;
        break;
    }
    case 4:  // inline 100119bf (sp 1000f4ca, se 1000f6aa, sa 1000f8ea)
        if (v == Volume::Printemps && g.interp().replay != 0) {
            // sp 1000f4cf..1000f4d8: FUN_1000f720. I+0x1b0 = 0 (1000f729), I+0x1b4 = 0 (1000f72f); the BGM
            // object replaced (stop, free, new, FUN_100135a0) with the replay BGM, Play(1) (looping,
            // 1000f7ae / 1000f85b), volume = the config BGM volume (DAT_1006fd64); state 0x22 (1000f7dc /
            // 1000f888 / 1000f89c), the extras' four-panel comic (StateKind::Comic, screen_extras.cpp). Op b2
            // clears I+0x1b0 before every movie (1001e1b9) and Printemps never stores a non-zero I+0x1b0 (vm.md
            // 2.4), so no script reaches this.
            g.interp().replay = 0;
            mv.number = 0;
            uint32_t bgm = n.spReplayBgm;
            if (endingFlag(g, 10)) bgm = n.spReplayBgm10;           // 0x1006fead (1000f73c)
            else if (g.configByte(0xd2) != 0) bgm = n.spReplayBgmD2;  // config + 0xd2, 0x1006fe2a (1000f83a)
            g.sound.playBgm(g, g.dllString(bgm), true);
            g.setState(0x22);
            break;
        }
        if (v != Volume::Hiver) g.interp().replay = 0;  // se 1000f6b5, sa 1000f8f5, sp 1000f4e1
        g.setState(Run);
        break;
    default: break;
    }
}

// --- The credits ------------------------------------------------------------------------------------

void destroyCredits(CreditsState& c) {
    // The state-exit pass (sh 1000bc5f..1000bca5): DestroyLayer on every layer, delete. Nothing else.
    const Late<uint8_t> variant = c.variant;  // an interpreter byte (I+0x25bd), with whether op b3 has stored it
    c = CreditsState();
    c.variant = variant;
}

// The state-enter pass: the object and its constructor (sh 1000b905..1000b96b; sp 1000b00b / 1000b04d).
void createCredits(Game& g, Volume v, StateKind kind, uint8_t state) {
    CreditsState& c = g.misc.credits;
    destroyCredits(c);
    c.stateValue = state;
    if (const PagesParams* p = pagesParams(v, kind)) {
        c.kind = CreditsKind::Pages;
        CreditsPages& o = c.pages;
        o.sub = 0;
        o.page = 0;
        o.base = p->base;
        o.t0 = p->ctorT0;
        o.whiteAlpha = 0xff;
        o.pageAlpha = 0;
        if (p->bgmCtor) startCreditsBgm(g, p->bgmCtor);
    } else if (v == Volume::Hiver) {
        c.kind = CreditsKind::HiverRoll;  // FUN_10015fd0: byte 4 = 1, +0x10 = 0xff, the rest 0
        c.hiver = CreditsHiverRoll();
    } else {
        c.kind = CreditsKind::PrintempsRoll;  // FUN_10014370: byte 2 = I+0x2719, the rest 0
        c.printemps = CreditsPrintempsRoll();
        c.printemps.variant = static_cast<int8_t>(c.variant);
    }
}

// The end every credits state shares except Printemps 0x29 (sh FUN_100171d0 / FUN_10017a90, sp
// FUN_100141d0, se FUN_10014740, sa FUN_10014470).
void creditsEnd(Game& g) {
    freeCreditsBgm(g);  // sh 10017a96..10017ac0
    // The overlay slots 0..9 (0x1008bb90..0x1008bbb8; sp 0x10080930.., se 0x10084990.., sa 0x10085a10..):
    // each layer that exists is destroyed and its nine S arrays (S+0x434.. + 4 * slot) zeroed
    // (10017aca..10017bc4); a slot without a layer keeps its arrays: clearOverlay's rule.
    for (size_t i = 0; i < 10; ++i) g.clearOverlay(i);
    CreditsState& c = g.misc.credits;
    for (MiscLayer* l : {&c.pages.baseLayer, &c.pages.pageLayer, &c.pages.white, &c.hiver.endPicture, &c.hiver.white})
        l->reset();
    for (auto& l : c.hiver.bases) l.reset();
    for (auto& l : c.hiver.rolls) l.reset();
    g.viewFlag1 = 0;         // S+0x423b1 (10017c11; sp S+0x4295d, se S+0x42369)
    g.logosAfterEnding = 1;  // S+0x18ca (10017c17; sp +0x1876, se +0x1882)
    g.setState(Run);         // 10017c1d
}

bool creditsSkipInput(Game& g) { return g.input().left || g.input().right || g.input().ctrl || skipByte(g); }

void pagesFrame(Game& g, const PagesParams& p) {
    CreditsPages& o = g.misc.credits.pages;
    bool allowed = false;
    if (p.skip == CreditsSkip::EndingFlag1) {
        allowed = endingFlag(g, 1);
    } else {  // by op 3a's byte I+0x4f8 (sh 10017582, sa 10014782)
        const uint8_t e = g.interp().creditsEnding;
        allowed = (e == 2 && endingFlag(g, 2)) || (e == 3 && endingFlag(g, 3)) || (e == 4 && endingFlag(g, 4));
    }
    if (allowed && creditsSkipInput(g)) {
        g.clearInput();
        o.sub = 5;
    }
    switch (o.sub) {
    case 0:  // sh FUN_10017660: the white veil
        createLayer(o.white, 0x500, 0x2d0);
        fillLayer(o.white, 0xffffffff);
        o.sub = 1;
        break;
    case 1:
        o.sub = 2;
        o.phase = o.pagePhase = o.page = 0;
        o.t0 = g.now();
        break;
    case 2:
        switch (o.phase) {
        case 0:
            if (p.baseFixed) imageLayer(g, o.baseLayer, g.dllWideString(p.baseFixed));
            else imageLayer(g, o.baseLayer, format(g.dllWideString(p.baseFormat), {o.base}));
            if (p.bgmAtBase1 && o.base == 1) startCreditsBgm(g, p.bgmAtBase1);  // se 10013e44..10013ea5
            o.t0 = g.now();
            o.phase = 1;
            [[fallthrough]];
        case 1: {
            const int32_t a = fall(g, o.t0, p.whiteOut);
            o.whiteAlpha = a;
            if (a < 1) {
                o.whiteAlpha = 0;
                o.t0 = g.now();
                o.phase = 2;
            }
            break;
        }
        case 2:
            switch (o.pagePhase) {
            case 0:
                imageLayer(g, o.pageLayer, format(g.dllWideString(p.pageFormat), {o.page + 1}));
                o.pagePhase = 1;
                o.t0 = g.now();
                break;
            case 1: {
                const int32_t a = rise(g, o.t0, p.pageIn);
                o.pageAlpha = a;
                if (a > 0xfe) {
                    o.pageAlpha = 0xff;
                    o.t0 = g.now();
                    if (o.page < p.lastPage) {
                        o.pagePhase = 2;
                    } else {
                        o.sub = 3;
                        o.phase = 0;
                        o.pagePhase = 0;
                        // sa 10014a92..10014aa8: if the BGM object exists, FUN_10013990(0x251c) with EAX =
                        // the config BGM volume (DAT_10074e44, config + 0xc): the sound part's fadeOutBgm.
                        if (p.bgmFadeAtEnd && g.sound.bgm().exists)
                            g.sound.fadeOutBgm(g, g.configDword(0xc),
                                               static_cast<uint32_t>(p.bgmFadeAtEnd));
                    }
                }
                break;
            }
            case 2:
                if (rise(g, o.t0, p.hold) >= 0xff) {
                    o.pagePhase = 3;
                    o.t0 = g.now();
                }
                break;
            case 3: {
                const int32_t a = fall(g, o.t0, p.pageOut);
                o.pageAlpha = a;
                if (a < 1) {
                    o.pageAlpha = 0;
                    o.t0 = g.now();
                    o.page = static_cast<int8_t>(o.page + 1);
                    for (int8_t b : p.baseChange) {
                        if (b != 0 && o.page == b) {
                            o.base = static_cast<int8_t>(o.base + 1);
                            o.phase = 3;
                        }
                    }
                    o.pagePhase = 0;
                }
                break;
            }
            default: break;
            }
            break;
        case 3: {
            const int32_t a = rise(g, o.t0, p.whiteIn);
            o.whiteAlpha = a;
            if (a >= 0xff) {
                o.whiteAlpha = 0xff;
                o.t0 = g.now();
                o.phase = 0;
            }
            break;
        }
        default: break;
        }
        break;
    case 3:
        if (rise(g, o.t0, p.sub3Wait) > 0xfe) {
            o.t0 = g.now();
            o.sub = 4;
            o.phase = 0;  // Automne / Hiver write it; it is 0 already in the others
        }
        break;
    case 4:
        if (!p.twoPhaseEnd) {
            const int32_t a = rise(g, o.t0, p.sub4Fade);
            o.whiteAlpha = a;
            if (a > 0xfe) {
                g.clearInput();
                o.whiteAlpha = 0xff;
                o.t0 = g.now();
                o.sub = 5;
            }
        } else if (o.phase == 0) {
            const int32_t a = rise(g, o.t0, p.sub4Fade);
            o.whiteAlpha = a;
            if (a > 0xfe) {
                g.clearInput();
                o.whiteAlpha = 0xff;
                o.t0 = g.now();
                o.phase = 1;
            }
        } else if (o.phase == 1) {
            if (rise(g, o.t0, p.sub4Wait) > 0xfe) {
                g.clearInput();
                o.phase = 0;
                o.sub = 5;
            }
        }
        break;
    case 5: creditsEnd(g); break;
    default: break;
    }
}

// Hiver 0x28's timeline (FUN_10016ad0), by step: veil out, hold, veil in (the next background), ...
void hiverTimeline(Game& g, CreditsHiverRoll& o, const Names& n) {
    const uint32_t now = g.now();
    if (o.rolling != 0) {
        auto scroll = [&](size_t i, uint32_t start) {
            o.rollPos[i] = scaled(now, start, 0xad0, 39000);
            o.rollAt[i] = static_cast<float>(g.clock().even(now - start) * 0xad0 / 39000);
        };
        if (o.roll < 2) scroll(0, o.rollStart[0]);
        if (o.roll > 0 && o.roll < 3) scroll(1, o.rollStart[1]);
        if (o.roll > 1 && o.roll < 4) scroll(2, o.rollStart[2]);
        if (o.roll == 3) scroll(3, o.rollStart[3]);
    }
    // A veil-out step pair (stamp, then fade): returns true when the veil is gone.
    auto veilOut = [&](int32_t d) {
        const int32_t a = fall(g, o.t0, d);
        o.whiteAlpha = a;
        if (a >= 1) return false;
        o.whiteAlpha = 0;
        o.t0 = now;
        return true;
    };
    auto hold = [&](int32_t d, int8_t next) {
        if (rise(g, o.t0, d) > 0xfe) {
            o.t0 = now;
            o.step = next;
        }
    };
    auto veilIn = [&](int8_t next) {  // 2000 ms, then the next background
        const int32_t a = rise(g, o.t0, 2000);
        o.whiteAlpha = a;
        if (a > 0xfe) {
            o.base = static_cast<int8_t>(o.base + 1);
            o.whiteAlpha = 0xff;
            o.t0 = now;
            o.step = next;
        }
    };
    switch (o.step) {
    case 0:
        o.t0 = now;
        o.step = 1;
        [[fallthrough]];
    case 1:
        if (veilOut(5000)) {
            o.rollStart[0] = now;  // +0x40
            o.step = 2;
            o.rolling = 1;
        }
        break;
    case 2: hold(18000, 3); break;
    case 3: veilIn(4); break;
    case 4:
        o.t0 = now;
        o.step = 5;
        [[fallthrough]];
    case 5:
        if (veilOut(2000)) o.step = 6;
        break;
    case 6: hold(35000, 7); break;
    case 7: veilIn(8); break;
    case 8:
        o.t0 = now;
        o.step = 9;
        [[fallthrough]];
    case 9:
        if (veilOut(2000)) o.step = 10;
        break;
    case 10: hold(15000, 11); break;
    case 11: veilIn(12); break;
    case 12:
        o.t0 = now;
        o.step = 13;
        [[fallthrough]];
    case 13:
        if (veilOut(2000)) o.step = 14;
        break;
    case 14: hold(13000, 15); break;
    case 15: veilIn(16); break;
    case 16:
        o.t0 = now;
        o.step = 17;
        [[fallthrough]];
    case 17:
        if (veilOut(2000)) o.step = 18;
        break;
    case 18: hold(14000, 19); break;
    case 19: veilIn(20); break;
    case 20:
        o.t0 = now;
        o.step = 21;
        [[fallthrough]];
    case 21:
        if (veilOut(5000)) o.step = 22;
        break;
    case 22:
        if (rise(g, o.t0, 0x251c) > 0xfe) {
            imageLayer(g, o.endPicture, g.dllWideString(n.hiverEnd));  // 10017047
            o.t0 = now;
            o.step = 23;
        }
        break;
    case 23: {
        const int32_t a = rise(g, o.t0, 0x9c4);
        o.endAlpha = a;
        if (a > 0xfe) {
            o.endAlpha = 0xff;
            o.t0 = now;
            o.step = 24;
        }
        break;
    }
    case 24:
        if (rise(g, o.t0, 3000) > 0xfe) {
            o.step = 0;
            o.sub = 3;
            o.t0 = now;
        }
        break;
    default: break;
    }
}

void hiverRollFrame(Game& g, const Names& n) {
    CreditsHiverRoll& o = g.misc.credits.hiver;
    if (endingFlag(g, 1) && creditsSkipInput(g)) {  // 1001653b..10016581: 0x1007b105 = ending flag 1
        g.clearInput();
        o.sub = 5;
    }
    switch (o.sub) {
    case 0:  // FUN_10016600
        createLayer(o.white, 0x500, 0x2d0);
        fillLayer(o.white, 0xffffffff);
        for (size_t i = 0; i < o.bases.size(); ++i) imageLayer(g, o.bases[i], g.dllWideString(n.hiverBases[i]));
        o.sub = 1;
        break;
    case 1:  // FUN_100168a0
        o.sub = 2;
        o.step = o.byte2 = o.roll = 0;
        for (size_t i = 0; i < o.rolls.size(); ++i) imageLayer(g, o.rolls[i], g.dllWideString(n.hiverRolls[i]));
        startCreditsBgm(g, n.hiverBgm);
        o.t0 = g.now();
        o.stamp20 = g.now();
        o.dword24 = 0;
        break;
    case 2: hiverTimeline(g, o, n); break;
    case 3: {  // FUN_10017150: the veil over 6000 ms (not clamped)
        const int32_t a = rise(g, o.t0, 6000);
        o.whiteAlpha = a;
        if (a > 0xfe) {
            o.t0 = g.now();
            o.sub = 4;
        }
        break;
    }
    case 4:  // FUN_10017190
        if (rise(g, o.t0, 3000) > 0xfe) {
            o.t0 = g.now();
            o.sub = 5;
        }
        break;
    case 5: creditsEnd(g); break;
    default: break;
    }
}

// Smooth motion's note of a roll's draw (Game::track): the same window with the fraction of a pixel `at` has over `pos`,
// taken where the scroll is (the top edge while the roll comes in, the source's row after it).
Track rollTrack(int index, int32_t pos, float at, int32_t x, int32_t top, int32_t w, int32_t h, int32_t sy) {
    const auto f = [](int32_t v) { return static_cast<float>(v); };
    const float more = at - f(pos);
    Track note{.key = trackKey(TrackedThing::Roll, index)};
    // (A little under or over: `at` is by the frames' own time, `pos` by the clock's whole milliseconds.)
    if (!(more > -0.5f && more < 1.5f)) return note;
    if (pos < 0x2d0) note.pose = Pose{f(x), f(top) - more, f(w), f(h) + more, 0, 0, f(w), f(h) + more, 255};
    else if (h == 0x2d0) note.pose = Pose{f(x), 0, f(w), f(h), 0, f(sy) + more, f(w), f(h), 255};
    else note.pose = Pose{f(x), 0, f(w), f(h) - more, 0, f(sy) + more, f(w), f(h) - more, 255};
    return note;
}

// One roll of the rolling credits (sh FUN_10016120, sp FUN_10014470): `pos` pixels scrolled up from the
// bottom. Below 0x2d0 its top part at the bottom of the screen, up to `pivot` (0x801; sp's last roll 0x515)
// a 0x2d0-high window of it, past that its bottom part shrinking from the top, (0xad0 - pos) high (sp's last
// roll keeps 0x2d0); DrawLayerXYWHAlpha(frame, roll, dst (x, top, w, h) src (0, sy, w, h), 0xff). Returns
// true when it is past the pivot (the caller then starts the next roll). `index` and `at` (`pos` with its fraction) are
// smooth motion's (Game::track).
bool drawRoll(Game& g, MiscLayer& roll, int32_t pos, int32_t x, int32_t w, int32_t pivot, bool lastKeepsHeight, int index,
              float at) {
    int32_t top = 0, sy = 0, h = 0x2d0;
    bool past = false;
    if (pos < 0x2d0) {
        top = 0x2d0 - pos;
        h = pos;
    } else if (pos < pivot) {
        sy = pos - 0x2d0;
    } else {
        past = true;
        sy = pos - 0x2d0;
        h = lastKeepsHeight ? 0x2d0 : 0xad0 - pos;
    }
    const size_t n = g.opCount();
    drawLayerXYWHAlpha(g, roll, x, top, w, h, 0, sy, w, h, 0xff);
    g.track(n, rollTrack(index, pos, at, x, top, w, h, sy));
    return past;
}

// Hiver 0x28's draw (FUN_10016120, from the per-frame draw's case 0x28 while the object exists): the
// background by byte 4 (DrawLayer, 1..6), the end picture and the white veil at their alphas, then while the
// rolls run (+8) and byte 3 is not 4 each roll on screen; a roll past 0x800 starts the next one (byte 3 + 1,
// its start time). The fourth roll has no pivot: from 0x2d0 on it shows a 0x2d0-high window.
void hiverRollDraw(Game& g) {
    CreditsHiverRoll& o = g.misc.credits.hiver;
    if (o.base >= 1 && o.base <= 6) drawLayer(g, o.bases[static_cast<size_t>(o.base - 1)]);  // 10016132..10016183
    drawLayerXYWHAlpha(g, o.endPicture, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, o.endAlpha);  // +0x7c, +0x1c
    drawLayerXYWHAlpha(g, o.white, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, o.whiteAlpha);     // +0x80, +0x10
    if (o.rolling == 0 || o.roll == 4) return;
    for (int i = 0; i < 3; ++i) {
        // Roll i is on screen while i <= byte 3 <= i + 1 (re-read after the roll before it moved it on).
        const int32_t pos = o.rollPos[static_cast<size_t>(i)];
        if (pos >= 0xad0 || o.roll < i || o.roll > i + 1) continue;
        if (drawRoll(g, o.rolls[static_cast<size_t>(i)], pos, 0x44, 0x23c, 0x801, false, i,
                     o.rollAt[static_cast<size_t>(i)]) &&
            o.roll == i) {
            o.roll = static_cast<int8_t>(i + 1);
            o.rollStart[static_cast<size_t>(i + 1)] = g.now();  // +0x44 / +0x48 / +0x4c
        }
    }
    const int32_t pos = o.rollPos[3];
    if (pos < 0xad0 && o.roll > 2 && o.roll < 5) {
        const bool in = pos < 0x2d0;
        const size_t n = g.opCount();
        if (in)
            drawLayerXYWHAlpha(g, o.rolls[3], 0x44, 0x2d0 - pos, 0x23c, pos, 0, 0, 0x23c, pos, 0xff);
        else
            drawLayerXYWHAlpha(g, o.rolls[3], 0x44, 0, 0x23c, 0x2d0, 0, pos - 0x2d0, 0x23c, 0x2d0, 0xff);
        g.track(n, rollTrack(3, pos, o.rollAt[3], 0x44, in ? 0x2d0 - pos : 0, 0x23c, in ? pos : 0x2d0, in ? 0 : pos - 0x2d0));
    }
}

// The paged credits' draw (sh FUN_100174e0 for 0x2a; sp FUN_10013c70, se FUN_10013c50 / FUN_10014270, sa
// FUN_10013f10 / FUN_100146e0, the same three calls): DrawLayer(the background), then the page and the white
// veil over the whole screen at their alphas.
void pagesDraw(Game& g) {
    CreditsPages& o = g.misc.credits.pages;
    drawLayer(g, o.baseLayer);
    drawLayerXYWHAlpha(g, o.pageLayer, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, o.pageAlpha);
    drawLayerXYWHAlpha(g, o.white, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, o.whiteAlpha);
}

void printempsRollFrame(Game& g, const Names& n) {
    CreditsPrintempsRoll& o = g.misc.credits.printemps;
    // 100149c0: only once the load is done, ending flag 10 (0x1006fead), and no left button here.
    if (o.sub > 0 && endingFlag(g, 10) && (g.input().right || g.input().ctrl || skipByte(g))) {
        g.clearInput();
        o.sub = 0xf;
    }
    switch (o.sub) {
    case 0:  // FUN_10014af0
        imageLayer(g, o.baseLayer, g.dllWideString(n.spBase));
        for (size_t i = 0; i < o.rolls.size(); ++i) imageLayer(g, o.rolls[i], g.dllWideString(n.spRolls[i]));
        startCreditsBgm(g, n.spBgm);
        o.t0 = g.now();
        o.sub = 1;
        [[fallthrough]];
    case 1: {  // FUN_10014dc0
        const int32_t a = rise(g, o.t0, 0x9c4);
        o.baseAlpha = a;
        if (a > 0xfe) {
            o.baseAlpha = 0xff;
            o.t0 = g.now();
            o.sub = 2;
        }
        break;
    }
    case 2: {  // FUN_10014e10
        auto scroll = [&](size_t i, uint32_t start) {
            o.rollPos[i] = scaled(g.now(), start, 0xad0, 0xe06a);
            o.rollAt[i] = static_cast<float>(g.clock().even(g.now() - start) * 0xad0 / 0xe06a);
        };
        if (o.roll < 2) scroll(0, o.t0);
        if (o.roll > 0 && o.roll < 3) scroll(1, o.rollStart[0]);
        if (o.roll > 1 && o.roll < 4) scroll(2, o.rollStart[1]);
        if (o.roll > 2 && o.roll < 5) scroll(3, o.rollStart[2]);
        if (o.roll == 4) scroll(4, o.rollStart[3]);
        break;
    }
    case 10:  // FUN_10014f00
        if (rise(g, o.t0, 10000) < 0xff) break;
        createLayer(o.white, 0x500, 0x2d0);
        fillLayer(o.white, 0xffffffff);
        o.t0 = g.now();
        o.sub = 0xb;
        break;
    case 11: {  // FUN_10014fc0
        const int32_t a = rise(g, o.t0, 6000);
        o.whiteAlpha = a;
        if (a < 0xff) break;
        o.whiteAlpha = 0xff;
        o.baseAlpha = 0;
        o.endAlpha = 0;
        imageLayer(g, o.endPicture, g.dllWideString(n.spEnd));
        o.t0 = g.now();
        o.sub = 0xc;
        break;
    }
    case 12: {  // FUN_10015090
        const int32_t a = rise(g, o.t0, 5000);
        o.endAlpha = a;
        if (a > 0xfe) {
            o.whiteAlpha = 0xff;
            o.baseAlpha = 0;
            o.endAlpha = 0xff;
            o.t0 = g.now();
            o.sub = 0xd;
        }
        break;
    }
    case 13:  // FUN_100150e0
        if (rise(g, o.t0, 10000) > 0xfe) {
            o.t0 = g.now();
            o.sub = 0xe;
        }
        break;
    case 14: {  // FUN_10015120
        const int32_t a = rise(g, o.t0, 5000);
        o.endAlpha = 0xff - a;
        if (a > 0xfe) {
            o.whiteAlpha = 0xff;
            o.baseAlpha = 0;
            o.endAlpha = 0;
            o.sub = 0xf;
        }
        break;
    }
    case 15:  // inline 100149c0 case 0xf / FUN_10015170: free the BGM (if any), no other clean-up
        freeCreditsBgm(g);
        g.logosAfterEnding = 1;  // S+0x1876
        g.setState(Run);
        break;
    default: break;
    }
}

// Printemps 0x29's draw (FUN_10014470): the background at +0x20's alpha; once byte 1 is 5, the fifth roll's
// last window (source y 0x244) at that alpha and the white veil (+0x48, if made) at its own; before that each
// roll on screen (0x118 wide at x 0xfa), a roll past 0x800 starting the next one, the fifth past 0x514
// starting the ending (byte 0 = 10); last, from byte 0 > 11 on, the end picture at its alpha.
void printempsRollDraw(Game& g) {
    CreditsPrintempsRoll& o = g.misc.credits.printemps;
    drawLayerXYWHAlpha(g, o.baseLayer, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, o.baseAlpha);  // +0x40
    if (o.roll == 5) {
        drawLayerXYWHAlpha(g, o.rolls[4], 0xfa, 0, 0x118, 0x2d0, 0, 0x244, 0x118, 0x2d0, o.baseAlpha);
        drawLayerXYWHAlpha(g, o.white, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, o.whiteAlpha);
    } else {
        for (int i = 0; i < 5; ++i) {
            const int32_t pos = o.rollPos[static_cast<size_t>(i)];
            if (pos >= 0xad0 || o.roll < i || o.roll > i + 1) continue;  // i <= byte 1 <= i + 1
            const bool last = i == 4;
            if (drawRoll(g, o.rolls[static_cast<size_t>(i)], pos, 0xfa, 0x118, last ? 0x515 : 0x801, last, i,
                         o.rollAt[static_cast<size_t>(i)]) &&
                o.roll == i) {
                o.roll = static_cast<int8_t>(i + 1);
                if (!last) {
                    o.rollStart[static_cast<size_t>(i)] = g.now();  // +0xc..+0x18
                } else {
                    o.t0 = g.now();  // +8
                    o.sub = 10;
                }
            }
        }
    }
    if (o.sub > 11)
        drawLayerXYWHAlpha(g, o.endPicture, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, o.endAlpha);  // +0x44
}

// --- Notebook helpers -----------------------------------------------------------------------------

// Ops 66 and 6e's list insert: list[0] when empty; otherwise a scan of entries 0..count inclusive (one
// past the last, a stale byte), then list[count] = id; count += 1 as a byte. Found: nothing more.
void listInsert(std::array<uint8_t, 256>& list, uint8_t& count, uint8_t id) {
    if (count != 0) {
        for (int i = 0; i < count + 1; ++i)
            if (list[static_cast<size_t>(i)] == id) return;
        list[count] = id;
    } else {
        list[0] = id;
    }
    count = static_cast<uint8_t>(count + 1);
}

// An op that stores byte 3 at array[byte 2] (and marks the entry new when `isNew` is given).
OpHandler storeByte3(std::array<uint8_t, 256> NotebookState::*array, std::array<uint8_t, 256> NotebookState::*isNew) {
    return [array, isNew](Game& g, const Instruction& ins) -> uint32_t {
        NotebookState& nb = g.misc.notebook;
        const uint8_t id = g.u8(ins, 2);
        (nb.*array)[id] = g.u8(ins, 3);
        if (isNew) (nb.*isNew)[id] = 1;
        g.setState(Run);
        return Game::next(ins);
    };
}

}  // namespace

void registerMisc(Registry& r, Volume v) {
    const Names names = namesFor(v);
    const bool hiver = v == Volume::Hiver;

    // ---- The search ----

    // 5d Search (Hiver FUN_10022d00; sp FUN_1001f100, se FUN_1001f220, sa FUN_1001f8c0).
    r.op(0x5d, [v](Game& g, const Instruction& ins) -> uint32_t {
        Interpreter& in = g.interp();
        SearchState& s = g.misc.search;
        if (v == Volume::Hiver) {
            if (in.fastForward) stopFastForwardForSearch(g);  // 10022d1c..10023013
            g.choice.snapshot(g);  // FUN_10031050 (10023022)
            s.number = g.u8(ins, 2);  // 1002302c
            s.selected = 0;           // 10023036
            s.sub = 0;                // 1002303d
        } else {
            in.fastForward = false;   // sp 1001f117, se 1001f237, sa 1001f8d7
            s.selected = 0;           // sp 1001f12e, se 1001f24e, sa 1001f8ee
            s.sub = 0;                // sp 1001f134, se 1001f254, sa 1001f8f4
            s.number = g.u8(ins, 2);  // sp 1001f13a, se 1001f25a, sa 1001f8fa
        }
        g.setState(stateFor(v, StateKind::Search));  // 0x25 (10023046) / 0x24 (sp 1001f148, se 1001f268, sa 1001f908)
        return Game::next(ins);
    }, "Done (EXE)");  // the handlers as read in all four (Hiver 10022d00..10023052); Hiver's state 0x25
                       // (FUN_1002fde0, sub-states 0, 2..6, 10) in searchFrame, its bar and cursor in drawSearchBar
                       // (100248c9..10024ae5), the window buttons FUN_10025c00, the load restore FUN_1002ed00. The
                       // mask read (1002fea6..1002febb) has no bound: a larger file goes on over the globals after the
                       // buffer as the DLL's does, B from the engine's pointers on, an archive member past .data the
                       // end of the game (loadMask, writeGlobalByte); the hit test's index y * 1280 + x stays in the
                       // buffer for every x the PC can deliver (Guess: 0 beyond, searchFrame); the script tables'
                       // NULL / small entries fault in the loader's strlen, which ends the game (loadTableScript).
                       // The older games' 0x24 is their switch's default: nothing runs.

    // 8b SearchResume (Hiver FUN_100231d0; sp FUN_1001f2e0, se FUN_1001f400, sa FUN_1001faa0; op_8b.md):
    // back to the search screen at sub-state 2 after a hotspot branch, keeping the number, the mask, the
    // flags, the timer and the rectangles. Next pc = pc + byte 1 on its only path (the state is no longer 2).
    r.op(0x8b, [v, names](Game& g, const Instruction& ins) -> uint32_t {
        Interpreter& in = g.interp();
        SearchState& s = g.misc.search;
        if (v == Volume::Hiver) {
            // 100231e7..100234c7: under fast-forward op 5d's stop (the rebuild, the catch-up placement, the flag
            // cleared), with no snapshot.
            if (in.fastForward) stopFastForwardForSearch(g);
            // 100234ce..1002353b: the cursor layer +0x17ec destroyed, made again 32 x 32 and loaded.
            if (!remakeSearchLayer(g, kCursorLayer, names.searchCursor)) return static_cast<uint32_t>(ins.offset);
            s.active = 1;          // +0x17a3 (10023550)
            s.byte17a4 = 0;        // 10023557
            s.sub = 2;             // +0x17a1 (1002355e)
            s.hover = 0;           // +0x179f (10023565)
            setWindowBytes(g, 0);  // I+0x1f2 = I+0x1f1 = 0 (1002356c / 10023573)
        } else {
            // The run-on flag cleared (sa 1001fabc..1001fac4; sp +0x1ff2 1001f2fc, se +0x21d6 1001f41c), then
            // three layers destroyed, made 32 x 32 and loaded: +0x17f0, +0x17ec, +0x17f4 (sa 1001faca..1001fbf4;
            // sp +0x19c4 / +0x19c0 / +0x19c8, se +0x17ec / +0x17e8 / +0x17f0). No script of these games uses
            // the op and nothing draws the layers (their state 0x24 is the switch's default).
            in.fastForward = false;
            for (const auto& [slot, name] : {std::pair{kLayer17f0, names.search17f0}, std::pair{kCursorLayer, names.searchCursor},
                                             std::pair{kLayer17f4, names.search17f4}}) {
                if (!remakeSearchLayer(g, slot, name)) return static_cast<uint32_t>(ins.offset);
            }
            s.byte17a4 = 0;        // sa 1001fc04 (sp +0x1978, se +0x17a0)
            s.hover = 0;           // +0x179f
            setWindowBytes(g, 0);  // I+0x1f2, I+0x1f1 (sp +0x1ca / +0x1c9)
            s.active = 1;          // +0x17a3
            s.sub = 2;             // +0x17a1
        }
        g.setState(stateFor(v, StateKind::Search));  // 0x25 (1002357a) / 0x24 (sp 1001f46b, se 1001f58b, sa 1001fc2b)
        return Game::next(ins);
    }, "Done (EXE)");  // as read in all four (Hiver 100231d0..10023585, sa 1001faa0..1001fc33). Hiver: the search
                       // screen as op 5d's. The older games' 0x24 is their state switch's default (sp 1000a7e4, se
                       // 1000aade, sa 1000acbe): the exit pass only, as the registered empty state; the per-frame
                       // draw counts 0x24 among its right-click-only states (sp 1000a8bb, se 1000abc1, sa 1000adc1)
                       // and the scene draw has no search bar. The three layers live until op 8b runs again or the
                       // interpreter's destructor (sp FUN_10019980, reached only from the terminate path 1000a0a2)

    // 5e SearchReset (Hiver FUN_10023160, sp FUN_1001f260, se FUN_1001f380, sa FUN_1001fa20): zero writes
    // (+0x1788, +0x178a, dword +0x17a8, dword +0x17e4, the 20 flags, +0x17a0, +0x179f, Hiver 10023175..
    // 100231b1); the older games also end a fast-forward (sp 1001f276, se 1001f396, sa 1001fa36).
    r.op(0x5e, [v](Game& g, const Instruction& ins) -> uint32_t {
        SearchState& s = g.misc.search;
        if (v != Volume::Hiver) g.interp().fastForward = false;
        s.number = 0;
        s.byte178a = 0;
        s.dword17a8 = 0;
        s.dialogAlpha = 0;  // +0x17e4
        s.flags.fill(0);
        s.byte17a0 = 0;
        s.hover = 0;
        g.setState(Run);
        return Game::next(ins);
    });

    // 5f JumpIfSearchFlag (Hiver FUN_10023060, sp FUN_1001f160, se FUN_1001f280, sa FUN_1001f920): flag[(s8)b2]
    // (zero-extended) == (s8)b3 jumps to base + u32 at +4. A b3 of 0x80.. never matches; the index is not bounded.
    r.op(0x5f, [](Game& g, const Instruction& ins) -> uint32_t {
        const int32_t flag = readWindow(g, 0x178b + g.s8(ins, 2));  // MOVZX (10023087)
        const bool taken = flag == g.s8(ins, 3);                      // MOVSX, CMP (1002308f..10023092)
        g.setState(Run);                                              // 100230a4 / 100230b3
        return taken ? g.u32(ins, 4) : Game::next(ins);
    }, "Done (EXE)");  // as read in all four (Hiver 10023060..100230bb); its whole reach +0x170b..+0x180a read on the
                       // fields it is (readWindow). A byte no store has reached (only op 61 stores it) and a live
                       // layer pointer's byte are B (the heap's), the error and state 6 (searchReachByte)

    // 60 SearchJump (Hiver FUN_10023110, sp FUN_1001f210, se FUN_1001f330, sa FUN_1001f9d0): ends a fast-forward
    // and jumps to base + table[selected]. The DLL copies 0x15 dwords from the instruction's start to its global
    // (sh 0x10b2b150, sp 0x104a6e28, se 0x10a422c8, sa 0x10a43358: Game::dispatch, globals.hpp) whatever its length
    // byte says, and reads the dword at copy + 4 + 4 * selected with no bound (10023139..10023146): entries 0..19
    // are the 20 dwords at +4 (past the length byte if the instruction is shorter); 20..255 the globals after the
    // copy, each read where it is (readGlobalDword): the other ops' header copies as their last run left them (sh
    // op 4d's at index 20, ..), the choice particles and their clock (ChoiceState), and from sh and sa index 207, se
    // 202, sp 199 on the engine's globals: the screen and sound objects' pointers (0 while closed), the run flag,
    // exit request and quit dialog's bytes, the cursor stamp, the exports' raw input and the latch's copies, and the
    // static CRT's. A dword the PC holds a heap value in (a live object's pointer, the state block, the frame and
    // quit layers, the interpreter, the facet cache; a copy's bytes from past the script's end) is B, the error and
    // state 6 with the pc kept: the DLL jumps to base + that address (the script buffer's heap address plus another
    // heap value) and reads whatever it finds there, which may be mapped or not.
    r.op(0x60, [](Game& g, const Instruction& ins) -> uint32_t {
        g.interp().fastForward = false;
        const uint8_t idx = g.misc.search.selected;  // MOVZX (10023132)
        g.setState(Run);                             // 1002314c
        const uint32_t at = g.globals.copyAddress(0x60) + 4 + 4u * idx;
        const GlobalDword entry = readGlobalDword(g, at);  // base + table[idx] (10023139..10023146)
        if (entry.known) return entry.value;
        char where[16];
        std::snprintf(where, sizeof where, "0x%08x", at);
        diagnose(g, "op 60 index " + std::to_string(idx) + " reads the dword at " + where + ", " + entry.what +
                        ": the jump's target is not settled by the binaries (B)");
        g.setState(states::Halt);
        return static_cast<uint32_t>(ins.offset);
    }, "Done (EXE)");  // every index read where the DLL reads it (globals.hpp); a heap value is B (the error);
                       // Guess: the static CRT's SSE2 flag (se index 251, sp index 250) is 1. Only a mask value
                       // above 20 (Hiver's one mask holds 0..11) or a save's byte (Hiver, Printemps) gives an index
                       // past 19

    // 61 SetSearchFlag (Hiver FUN_100230c0, sp FUN_1001f1c0, se FUN_1001f2e0, sa FUN_1001f980): ends a
    // fast-forward (100230d5..100230de); flag[u8 b2] = b3 with no bound (100230f6).
    r.op(0x61, [](Game& g, const Instruction& ins) -> uint32_t {
        g.interp().fastForward = false;
        writeWindow(g, 0x178b + g.u8(ins, 2), g.u8(ins, 3));
        g.setState(Run);  // 10023105
        return Game::next(ins);
    }, "Done (EXE)");  // as read in all four (Hiver 100230c0..1002310d); its whole reach +0x178b..+0x188a written to
                       // the fields it is (writeWindow); a byte into a layer pointer makes it no layer: where the
                       // DLL next uses it the game ends when its bytes settle a never-mapped address, else B
                       // (pointerUsable)

    if (hiver) {
        r.state(stateFor(v, StateKind::Search), [names](Game& g) { searchFrame(g, names); });
    } else {
        // The older games' 0x24: the switch default (sp 1000a7e4, se 1000aade, sa 1000acbe): nothing runs.
        r.state(stateFor(v, StateKind::Search), [](Game&) {});
    }

    // ---- Ops 62..64 (a removed feature) ----

    // 62 Op62Panel (Hiver FUN_10022b20): a 438 x 208 text layer; then a state with no case.
    r.op(0x62, [v](Game& g, const Instruction& ins) -> uint32_t {
        PanelState& p = g.misc.panel;
        g.interp().fastForward = false;  // 10022b3a
        p.count = g.u8(ins, 2);
        p.byte1806 = 0;
        p.dword17fc = 0;
        p.dword1800 = 0;
        p.byte181b = 0;
        // DestroyLayer, CreateLayer(L"D3D9Font" (mode 3) / L"Utaki" (1..2), 0, 0, 0x1b6, 0xd0),
        // FillRectLayer(layer, NULL, 0), fn+0x24(0, 0), fn+0x3c(1), "SetFont"(I+0x1528). Nothing draws it.
        p.layer = makeTextLayer(g, 0x1b6, 0xd0, LogFont::Panel);
        p.layerShown = true;
        g.setState(stateFor(v, StateKind::Op62));  // 0x26 (10022c37) / 0x25
        return Game::next(ins);
    });
    r.state(stateFor(v, StateKind::Op62), [](Game&) {});  // no case in any game's switch

    // 63 Op63Wait (Hiver FUN_10022c60): a byte, the save point, and a state no code leaves.
    r.op(0x63, [v](Game& g, const Instruction& ins) -> uint32_t {
        PanelState& p = g.misc.panel;
        p.value = g.u8(ins, 2);     // 10022c78
        p.byte1806 = 0;             // 10022c7e
        g.interp().resume = Game::next(ins);  // I+0x21ec (10022c85)
        g.setState(stateFor(v, StateKind::Op63));  // 0x27 (10022c91) / 0x26
        return Game::next(ins);
    });
    r.state(stateFor(v, StateKind::Op63), [](Game&) {});  // no case; a save there reloads into it

    // 64 JumpIfResult (Hiver FUN_10022ca0, sp FUN_1001f0a0, se FUN_1001f1c0, sa FUN_1001f860): results[(s8)b2] ==
    // b3 (a byte compare, 10022cc7) jumps to base + u32 at +4. Only the constructor writes the array (zeros);
    // indices -3..-1 reach ops 62's and 63's bytes, the rest of +0x1787..+0x1886 the fields readWindow names.
    r.op(0x64, [](Game& g, const Instruction& ins) -> uint32_t {
        const bool taken = readWindow(g, 0x1807 + g.s8(ins, 2)) == g.u8(ins, 3);  // MOVSX index, byte CMP
        g.setState(Run);  // 10022cde / 10022ced
        return taken ? g.u32(ins, 4) : Game::next(ins);
    }, "Done (EXE)");  // as read in all four (Hiver 10022ca0..10022cf5); its whole reach +0x1787..+0x1886 read on the
                       // fields it is (readWindow). A byte no store has reached (only op 61 stores it) and a live
                       // layer pointer's byte are B (the heap's), the error and state 6 (searchReachByte)

    // ---- The notebook's data ----
    // Done (EXE), all of them (re-read in the four Script.dlls, 2026-12-17): each stores what its handler
    // stores (index byte 2, a u8 with no bound, into 256-byte arrays laid end to end, so only 5b and b9 reach
    // past their own; value byte 3, 78 / 79 byte 2; the "new" flags of 66, 67, 69, 6a, 6b and 6e; the list
    // insert; b9's counter, read once and incremented as a byte), and nothing else. Two readers in the DLLs:
    // - The notebook screen, state 9 (sh FUN_10012000, sp FUN_1000fc20, se FUN_1000fc60, sa FUN_1000fea0), is
    //   dead code: no code in any of the four DLLs writes 9 to the state byte (sp S+0x3c5, se +0x3d0, sa / sh
    //   +0x418) or to the return byte after it. Every store there is an immediate (never 8, 9, 0xf, 0x10,
    //   0x13..0x18 or 0x1b), a copy between the two bytes (the return byte's own immediates are 2, 3, 7, 0x12 and
    //   0x25), the load path's mapping (sh 1000efb3..1000f032 keeps 0x25, 7, 0x27, 6, 3 and 0x12; sp
    //   1000e182..1000e1fa, se 1000e52c..1000e5af, sa 1000e75c..1000e7df keep 0x24, 7, 0x26, 6 and 3; anything else
    //   becomes 2), op b3's 0x27 / 0x28 + 2 * (b3 == 3) (sp 1001a8e8, se 1001a492, sa 1001a8a2, sh 1001dc14), 1 or
    //   2 loaded just before, or 0 from a zeroed register (Initialize sp 1000b683, se 1000b933, sa 1000bb63, sh
    //   1000c013; sh op 01 1001f922). The only pointer to the byte is the per-frame draw's (sp 1000a8ab, se
    //   1000abad, sa 1000adad, sh 1000b17d), which only reads through it.
    // - Printemps' save file (writer FUN_100176e0 10017a42, 10017b22..10017d27; loader FUN_10017ed0 10018206 /
    //   10018212, 10018391..1001858f; save_data.cpp's Printemps map): the people arrays, list, count and new
    //   flags whole, the proof arrays without entry 255, the diary's D, T and counter, 5b's entries 0..20, 78 and
    //   79. The other three neither save nor restore any of it: it lives in the interpreter for the session,
    //   through new games and loads (NotebookState).
    // b9 from n = 100 on writes past T, over the counter and, from n = 0xe4 (D) / 0x80 (T), the LOGFONT op 62's
    // SetFont reads (sh I+0x1528, sp +0x16fc, se +0x1524, sa +0x1528), through the byte view: op 62's layer takes
    // the bytes as they then are (interpLogFont), though nothing draws it. No shipped script uses any of these ops.

    // 5b MapFlag (inline, Hiver 1001dba3): flags[b2] = b3 at I+0x3f9 (sp +0x5cf, se/sa +0x3f7).
    r.op(0x5b, [v](Game& g, const Instruction& ins) -> uint32_t {
        const uint8_t idx = g.u8(ins, 2), value = g.u8(ins, 3);
        if (v == Volume::Hiver && idx == 0xff) {
            g.interp().creditsEnding = value;  // +0x3f9 + 0xff = +0x4f8, op 3a's byte
        } else {
            g.misc.notebook.mapFlags[idx] = value;
        }
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");

    // 66 NoteAdd (Hiver FUN_1001e810): name[id] = b3, new[id] = 1, then the list insert.
    r.op(0x66, [](Game& g, const Instruction& ins) -> uint32_t {
        NotebookState& nb = g.misc.notebook;
        const uint8_t id = g.u8(ins, 2);
        nb.name[id] = g.u8(ins, 3);
        nb.isNew[id] = 1;
        listInsert(nb.list, nb.count, id);
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");
    r.op(0x67, storeByte3(&NotebookState::portrait, &NotebookState::isNew), "Done (EXE)");  // FUN_1001e8d0
    r.op(0x68, storeByte3(&NotebookState::sex, nullptr), "Done (EXE)");            // inline 1001df09: no new flag
    r.op(0x69, storeByte3(&NotebookState::job, &NotebookState::isNew), "Done (EXE)");       // FUN_1001e920
    r.op(0x6a, storeByte3(&NotebookState::relation, &NotebookState::isNew), "Done (EXE)");  // FUN_1001e970
    r.op(0x6b, storeByte3(&NotebookState::variant, &NotebookState::isNew), "Done (EXE)");   // FUN_1001e9c0

    // 6e ProofAdd (Hiver FUN_1001ea10): variant[id] = b3, new[id] = 1, then the list insert.
    r.op(0x6e, [](Game& g, const Instruction& ins) -> uint32_t {
        NotebookState& nb = g.misc.notebook;
        const uint8_t id = g.u8(ins, 2);
        nb.proofVariant[id] = g.u8(ins, 3);
        nb.proofNew[id] = 1;
        listInsert(nb.proofList, nb.proofCount, id);
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");
    r.op(0x7b, storeByte3(&NotebookState::proof2, nullptr), "Done (EXE)");       // inline 1001df7b
    r.op(0x7c, storeByte3(&NotebookState::acquisition, nullptr), "Done (EXE)");  // inline 1001dfb3
    r.op(0x7d, storeByte3(&NotebookState::category, nullptr), "Done (EXE)");     // inline 1001dfeb

    // 78 CorrelationChart / 79 RelationshipChart (inline 1001e033 / 1001e063): byte 2, not byte 3.
    r.op(0x78, [](Game& g, const Instruction& ins) -> uint32_t {
        g.misc.notebook.correlation = g.u8(ins, 2);
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");
    r.op(0x79, [](Game& g, const Instruction& ins) -> uint32_t {
        g.misc.notebook.relationship = g.u8(ins, 2);
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");

    // b9 Diary (Hiver FUN_1001ead0, sp FUN_1001b6e0, se FUN_1001b2e0, sa FUN_1001b750): D[counter] = b2 (MOVZX of the
    // counter, 1001eae5 / 1001eaef), T[counter] = b3 with the counter read again (1001eaf6 / 1001eb06: so after
    // D[200], which is the counter, T takes the new one), then INC of the counter (1001eb0d). The counter is a byte
    // with no bound: D[n] reaches I+0x1444 + 255, T[n] I+0x14a8 + 255 (sp +0x1d4, se -4): from n = 100 D runs into T
    // and T into the counter, then the heap bytes after it, op 62's LOGFONT (I+0x1528..0x1583) and the heap bytes
    // after that (to I+0x15a7). Every store goes through the byte view (interp_bytes.hpp), so it lands on what lies
    // there: the notebook's bytes, a heap byte kept, the LOGFONT's bytes, which op 62's SetFont then reads
    // (interpLogFont). No byte there stops a store.
    r.op(0xb9, [v](Game& g, const Instruction& ins) -> uint32_t {
        const uint32_t d = v == Volume::Printemps ? 0x1618u : v == Volume::Ete ? 0x1440u : 0x1444u;
        auto& diary = g.misc.notebook.diary;
        storeInterpBytes(g, d + diary[200], {g.u8(ins, 2)}, "op b9's day byte", InterpStore::ByOpcode);
        storeInterpBytes(g, d + 100u + diary[200], {g.u8(ins, 3)}, "op b9's title byte", InterpStore::ByOpcode);
        diary[200] = static_cast<uint8_t>(diary[200] + 1);
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");

    // ---- The movie ----

    // b2 Movie (Hiver FUN_10021a30; sp FUN_1001e160, se FUN_1001dfc0, sa FUN_1001e650).
    r.op(0xb2, [v](Game& g, const Instruction& ins) -> uint32_t {
        Interpreter& in = g.interp();
        const uint32_t n = g.u32(ins, 4) + 1;
        if (v == Volume::Hiver) {
            g.misc.movie.number = static_cast<int32_t>(n);  // I+0x1b4 on every path (10021a4c)
            const SeenFlag seen = movieSeen(g, n);
            // The byte [n + 0x1008ba18] read (10021a52): the game ends here where that faults for every load address
            // (A). It decides only under a fast-forward (10021a59..10021a62): without one, a byte Nyanroid does not
            // hold changes nothing on the way to the store below or to the movie state (each meets its own access).
            // Past the image the read itself may fault (B at once).
            const ByteRead b = readSeen(g, seen, "10021a52");
            if (b.kind == ByteRead::MayFault || (b.kind != ByteRead::Known && in.fastForward)) {
                seenUnsettled(g, b);
                return static_cast<uint32_t>(ins.offset);
            }
            const bool wasSeen = b.kind == ByteRead::Known && b.value != 0;
            if (wasSeen && in.fastForward) {  // a seen movie is passed over in a fast-forward
                g.setState(Run);
                return Game::next(ins);
            }
            if (!wasSeen) in.fastForward = false;  // 10021a72
            if (g.configByte(0xcf) != 0) {         // config + 0xcf: no movies; marked seen (10021a88)
                writeSeen(g, seen, "10021a88");
                if (g.state() == states::Halt) return static_cast<uint32_t>(ins.offset);
                g.setState(Run);
                return Game::next(ins);
            }
        } else {
            // The older games test the fixed seen[1] whatever the number (sp 1001e17f).
            const bool wasSeen = g.configByte(movieSeen(g, 1).at) != 0;
            if (wasSeen && in.fastForward) {
                g.setState(Run);
                return Game::next(ins);
            }
            if (!wasSeen) in.fastForward = false;
            if (g.configByte(0xcf) != 0) {  // nothing marked, I+0x1b4 left alone
                g.setState(Run);
                return Game::next(ins);
            }
            in.replay = 0;                                  // I+0x1b0 (sp 1001e1b9)
            g.misc.movie.number = static_cast<int32_t>(n);  // sp 1001e1c6
        }
        g.setState(states::Movie);  // 10021a9d
        return Game::next(ins);
    }, "Done (EXE)");
    // Done (EXE): the handler (sh FUN_10021a30, sp FUN_1001e160, se FUN_1001dfc0, sa FUN_1001e650), the object
    // (enter 1000b743..1000b771, exit FUN_1000abd0), sub-states 0..4 (sh FUN_100119e0, FUN_10011a90, FUN_10011b00,
    // FUN_10011c30, inline 100119bf), the seen flags and the draw (sh 1000b3a5) re-read in the four games. The
    // seen flag's index wraps as the DLL's 32-bit address does; past config.dat's block (movieSeen) the shared rule
    // (fault.hpp): the store of 1 into a read-only part of Script.dll's image, and a read or store no-access for every
    // load address, end the game (A); another global is C, past the image otherwise B (the error and state 6).
    // The layer's size is SetImage's (loadMovieLayer): the picture's, from SetMediaType (M:0x100035e0) and the
    // decoder's rounding (Q:0x101063c1), or CreateLayer's 32 x 32 without a graph. Movie.dll's decoding and
    // timing (IsComplete, GetPosition, GetDuration's number) are the front end's (render/src/ig/movie_out.cpp):
    // codec data. Without a graph IsComplete returns Movie.dll's uninitialised latch (movie.md 2.1, 10.2); the front
    // end ends such a movie at once and logs why (its choice; on the PC an unseen one would wait while the latch
    // reads 0). The layer methods' own code (Movie.dll M:0x100038e0) is natives_methods.cpp's catalogue.
    r.state(states::Movie, [v, names](Game& g) { movieFrame(g, v, names); });
    r.object(states::Movie, ScreenObject{[](const Game& g) { return g.misc.movie.exists; }, createMovie, destroyMovie});

    // ---- The credits ----

    // b3 Credits (inline, Hiver 1001dbea): I+0x25bd = b3; state 0x28 + 2 * (b3 == 3) (others 0x27 + ...).
    r.op(0xb3, [v](Game& g, const Instruction& ins) -> uint32_t {
        const uint8_t b3 = g.u8(ins, 3);
        g.misc.credits.variant = b3;
        g.setState(stateFor(v, b3 == 3 ? StateKind::CreditsB : StateKind::CreditsA));
        return Game::next(ins);
    }, "Done (EXE)");
    // Done (EXE): the case blocks (sp 1001a8bd..1001a8f2, se 1001a468..1001a49c, sa 1001a878..1001a8ac, sh
    // 1001dbea..1001dc1e); the byte-3 field (sp I+0x2719, se +0x2599, sa +0x25b9, sh +0x25bd) is read only by
    // Printemps 0x29's constructor (FUN_10014370 10014380), into an object byte nothing reads. The eight credits
    // states re-read in full, 2026-12-17: constructors, frames, page and roll timelines, skips, draws and ends
    // (sp 0x27 FUN_10013ba0 / FUN_10013d00 / FUN_10013dd0 / FUN_10013e50 / FUN_10014120 / FUN_10014160 /
    // FUN_10013c70 / FUN_100141d0; sp 0x29 FUN_10014370 / FUN_100149c0 / FUN_10014470 / FUN_10015170; se 0x27
    // 1000b2ff..1000b31e / FUN_10013ce0 / FUN_10013db0 (its BGM 10013e45..10013ea5) / FUN_100140f0 /
    // FUN_10014130 / FUN_10014740; se 0x29 FUN_100141a0 / FUN_10014300 / FUN_10014450 / FUN_10014700; sa 0x27
    // FUN_10013e40 / FUN_10013fb0 / FUN_10014080 / FUN_10014350 / FUN_10014390 / FUN_10014470; sa 0x29
    // FUN_10014610 / FUN_10014770 / FUN_100148e0 / FUN_10014bb0 / FUN_10014bf0; sh 0x28 FUN_10015fd0 /
    // FUN_10016530 / FUN_10016600 / FUN_100168a0 / FUN_10016ad0 / FUN_10017150 / FUN_10017190 / FUN_10016120 /
    // FUN_100171d0; sh 0x2a FUN_10017410 / FUN_10017570 / FUN_10017660 / FUN_100176e0 / FUN_10017970 /
    // FUN_100179b0 / FUN_100174e0 / FUN_10017a90). The BGM (startCreditsBgm, freeCreditsBgm) is the sound
    // part's object sequence; the end's two S bytes (viewFlag1, logosAfterEnding) are read by the title and
    // logo screens (screen_boot.cpp).

    for (StateKind kind : {StateKind::CreditsA, StateKind::CreditsB}) {
        const uint8_t state = stateFor(v, kind);
        const PagesParams* pages = pagesParams(v, kind);
        r.state(state, [v, pages, names](Game& g) {
            if (pages) pagesFrame(g, *pages);
            else if (v == Volume::Hiver) hiverRollFrame(g, names);
            else printempsRollFrame(g, names);
        });
        // The credits' screen objects (sh 0x28 DAT_10b2b4e8 / 0x2a DAT_10b2b4ec, 1000b905 / 1000b935; sp 0x27
        // DAT_104a71a4 / 0x29 DAT_104a71a8, se 0x10a42648 / 0x10a4264c, sa 0x10a436ec / 0x10a436f0), made by the
        // enter pass (createCredits) and destroyed by the exit pass (destroyCredits). The two share CreditsState,
        // which holds one at a time.
        r.object(state, ScreenObject{
                            [state](const Game& g) {
                                const CreditsState& c = g.misc.credits;
                                return c.kind != CreditsKind::None && c.stateValue == state;
                            },
                            [v, kind, state](Game& g) { createCredits(g, v, kind, state); },
                            [](Game& g) { destroyCredits(g.misc.credits); }});
    }

    // The per-frame draw's screen switch (sh 1000b2f5..1000b45b; sp 1000aa2d.., se 1000ad25.., sa
    // 1000af25..): the movie layer in state 0x1a (sh 1000b3a5, sp 1000aae1, se 1000add5, sa 1000afd5) and the
    // credits' draws in their states, each only while its object exists (the menus' draws are a later step).
    r.screen([v](Game& g) {
        const MovieState& mv = g.misc.movie;
        if (g.state() == states::Movie && mv.exists && mv.layer.exists && mv.shown) {
            // DrawLayer(frame, obj+0xc) (sh 1000b3a5): a plain DrawLayer, the layer's position (0, 0) and size
            // over its image's (0, 0, w, h), its stored alpha (0xff). The size is what SetImage left
            // (loadMovieLayer): the picture's, 1280 x 720 for every shipped movie, or 32 x 32 with no graph
            // (transparent: the front end draws nothing without a graph).
            const int32_t w = mv.layer.width, h = mv.layer.height;
            LayerSource src;
            src.kind = LayerSource::Kind::Movie;
            src.movie = mv.number;
            src.width = w;
            src.height = h;
            g.drawLayer(src, mv.layer.x, mv.layer.y, w, h, 0, 0, w, h, mv.layer.alpha);
        }
        CreditsState& c = g.misc.credits;
        if (c.kind == CreditsKind::None || c.stateValue != g.state()) return;
        if (c.kind == CreditsKind::Pages) pagesDraw(g);
        else if (v == Volume::Hiver && c.kind == CreditsKind::HiverRoll) hiverRollDraw(g);
        else if (v == Volume::Printemps && c.kind == CreditsKind::PrintempsRoll) printempsRollDraw(g);
    });

    // The misc part's share of the interpreter reset (Game::resetInterpreter).
    r.reset([](Game& g) { g.misc.reset(g); });

}

void MiscState::restoreSearch(Game& g) {
    // Hiver FUN_1002ed00 (the load path's saved 0x25, 1000dde2).
    if (g.volume() != Volume::Hiver) return;
    const Names n = namesFor(g.volume());
    if (!remakeSearchLayer(g, kCursorLayer, n.searchCursor)) return;  // 1002ed1c..1002ed83
    if (!loadMask(g, n)) return;                                      // 1002ed89..1002eded
    search.byte17a0 = 0;
    search.dialogButton = 0;
    searchRects(search);
    setWindowBytes(g, 0);  // 1002ee61 / 1002ee67
    search.hover = 0;
    search.dword17ac = 0x500;
    search.dword17a8 = 0xff;
    search.active = 1;
    search.sub = 2;
}

void MiscState::reset(Game& g) {
    // The interpreter reset's stores into this part's fields. All four: I+0x1b4 = 0, the movie number
    // (sh 1001d4a5, sa 1001a18d, se 10019d8d, sp 10019ddf). Hiver also clears the search fields (ECX = EAX =
    // 0 from 1001d47d / 1001d47f): +0x17a2 (1001d4d5), +0x17a3 (1001d4db), +0x1788 (1001d4e1), +0x1789
    // (1001d4e7), dword +0x17a8 (1001d4ed), the 20 flags as 5 dwords (1001d4f3..1001d50b), +0x17a0
    // (1001d52f), +0x179f (1001d535). The older resets store nothing in their search block. The I+0x1b0 and
    // I+0x4f8 stores of the same function are the core's (Interpreter::replay, creditsEnding).
    movie.number = 0;
    if (g.volume() != Volume::Hiver) return;
    search.cursorShown = 0;
    search.active = 0;
    search.number = 0;
    search.selected = 0;
    search.dword17a8 = 0;
    search.flags.fill(0);
    search.byte17a0 = 0;
    search.hover = 0;
}

void MiscState::drawSearchBar(Game& g) {
    // Hiver 100248c9..10024ae5, while +0x17a3 is set: the 13 bar sprites (100249dc, as FUN_100254b0), the skip
    // and auto indicators (10024a42 / 10024a90), then, if the layer pointer +0x17ec is non-zero and the search
    // cursor is up (+0x17a2) (10024a99..10024aaa), the cursor: frame 1 (source x 0x46) over a hotspot (+0x179f), at
    // the latched pointer - (10, 0x32) (0x10b2b544 / 0x10b2b548), 0x46 x 0x38, alpha 0xff (10024ae5). Drawing with
    // a pointer op 61 changed is a fault (pointerUsable). The older games have no search bar in their scene draw.
    if (g.volume() != Volume::Hiver || search.active == 0) return;
    g.text.drawBarSprites(g);
    g.text.drawIndicators(g);
    const bool wildCursor = search.wild[kCursorLayer].written != 0;
    if (!(search.cursor.exists || wildCursor) || search.cursorShown == 0) return;
    if (!pointerUsable(g, kCursorLayer, kDrawLayer)) return;
    drawLayerXYWHAlpha(g, search.cursor, g.input().x - 10, g.input().y - 0x32, 0x46, 0x38, search.hover != 0 ? 0x46 : 0,
                       0, 0x46, 0x38, 0xff);
}

bool MiscState::moviePlaying() const {
    const MovieState& m = liveMovie();
    return m.exists && m.playing;
}

void MiscState::movieFinished(Game&) {
    MovieState& m = liveMovie();
    if (m.exists && m.playing) m.complete = true;
}

bool mpegSequenceSize(const RandomAccessFile& file, int& width, int& height) {
    // The first sequence header code (00 00 01 B3) in the stream's first 64 KiB, then its 12-bit
    // horizontal_size and 12-bit vertical_size (ISO 11172-2 2.4.2.3). The system stream's packets are not
    // parsed: the header comes at the start of the first video packet's payload in every Flowers movie.
    const size_t n = static_cast<size_t>(std::min<uint64_t>(file.size(), 0x10000));
    if (n < 7) return false;
    std::vector<uint8_t> b(n);
    try {
        file.readAt(0, b.data(), n);
    } catch (const std::exception&) {
        return false;
    }
    for (size_t i = 0; i + 6 < n; ++i) {
        if (b[i] != 0 || b[i + 1] != 0 || b[i + 2] != 1 || b[i + 3] != 0xb3) continue;
        width = (b[i + 4] << 4) | (b[i + 5] >> 4);
        height = ((b[i + 5] & 0xf) << 8) | b[i + 6];
        return width > 0 && height > 0;
    }
    return false;
}

void loadMovieLayer(Game& g, MiscLayer& layer, const std::string& path) {
    // Himorogi's LoadImageLayer with a .mpg (H:0x10005e99..0x10005ea5): Movie.dll's SetImage(path, 1)
    // (M:FUN_10002aa0): OpenStream(path, 1) (M:0x10002bf1; a missing file is recorded), then the graph. When the
    // picture path connects, the TextureRenderer's SetMediaType (M:0x100035e0) gives the layer the decoder's
    // picture size, SetSize(biWidth, |biHeight|) (M:0x1000362c): (width + 15) & ~15 x (height + 3) & ~3 of the
    // sequence header (Q:0x10104d8b..0x10104dae, Q:0x101063c1), 1280 x 720 for every Flowers movie; then
    // SetSurfaceType 5 (an X8R8G8B8 texture, opaque black once filled 0). With no graph (no file, a name that is
    // not .mpg, a stream that does not open, movie.md 3, 10.2) the layer keeps CreateLayer's 32 x 32 A8R8G8B8
    // texture, which FillRectLayer 0 makes transparent.
    // inferred: the graph connects when the stream holds an MPEG-1 sequence header (the quartz MPEG-1 splitter
    // and decoder take every shipped movie); the front end's player (MovieOut::open) makes the same choice.
    const int createdW = layer.width, createdH = layer.height;
    loadImageLayer(g, layer, path);
    if (!layer.exists) return;  // LoadImageLayer on a null layer returns at once
    std::shared_ptr<RandomAccessFile> file = g.open(path);
    const size_t dot = path.rfind('.');
    std::string ext = dot == std::string::npos ? std::string() : path.substr(dot);
    for (char& c : ext) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (ext == ".mpg" || ext == ".avi") {
        // Movie.dll's SetImage, not D3D9Layer's (whose 0 x 0 loadImageLayer gives these names): the layer keeps
        // CreateLayer's size unless the graph sets it.
        layer.width = createdW;
        layer.height = createdH;
    }
    int w = 0, h = 0;
    if (ext == ".mpg" && file && mpegSequenceSize(*file, w, h)) {
        layer.width = (w + 15) & ~15;
        layer.height = (h + 3) & ~3;
    }
    if (g.tracing())
        g.trace("  layer <- " + path + " " + std::to_string(layer.width) + "x" + std::to_string(layer.height));
}

}  // namespace nyan::ig
