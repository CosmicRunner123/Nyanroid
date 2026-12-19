// The interpreter object I as the DLL's bytes (interp_bytes.hpp). Read from the four Script.dlls: the constructors
// (sh FUN_1001b840, sa FUN_10018630, se FUN_10018240, sp FUN_10018760) store by store, the resets (sh FUN_1001d470 /
// FUN_1001cf00, sa FUN_1001a160, se FUN_10019d60, sp FUN_10019db0) and every instruction naming an offset of I in
// the DLL's code (`[reg + disp]` with I in reg; vm.md 3.1).

#include "nyan/ig/interp_bytes.hpp"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <type_traits>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/ig/game.hpp"

namespace nyan::ig {

namespace {

std::string hexOf(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}
std::string at(uint32_t off) { return "I+0x" + hexOf(off); }

// --- The members Nyanroid keeps, as the DLL's bytes ---

enum class F : uint8_t {
    None,
    // The ruby anchors and counters (I+0..7) and the fields from the replay byte to the name buffers (I+0x1b0..).
    RubyAnchor0, RubyAnchor2, RubyOpen, RubyCount, RubyAnchor6, Replay, MovieNumber, Byte1b8, Byte1b9, Pair,
    PairPending, BgmPercent, BgmRampStart, BgmRampTarget, BgmRampMode, SePercent, SeRampStart, SeRampTarget,
    SeRampMode, BgmLoop, ByteB8, Byte59, ClickWaitMode, ColourKind, BgColour, Byte1f0, WindowVisible,
    WindowVisiblePending, PlainBg, PlainBgPending,
    // The low fields after the map flags.
    CreditsEnding, LilyFrame, IconVariant, IconAlpha, IconPhase, ChoiceDepth, PageLines,
    // The fields between the menu and the window (R3).
    MessageId, Transition, WaitDuration, Sub, Column, Length, Index, PenX, PenY, Colour, CursorFrame, WaitSub, Phase,
    FlashColour, WindowShown, QuickSavePhase, QuickSaveCard, QuickLoadPhase, QuickLoadCard, Hovered, HoveredBefore,
    Instant, PanByte3, PanWord, PanX0, PanY0, PanX1, PanY1, PanDword, PanElapsed, CgShown, Anim,
    // The gap's fast-forward byte (Hiver).
    FastForward,
    // The window's.
    BgmOn, SeOn, BgmFade, SeFade, WaitSlot, ShakeActive, ShakeRepeat, ShakePeriod, ShakeAmplitude, ShakeType,
    ShakeCounter, FlashAlpha, FlashOn, CreditsVariant, QuickLoadFlag, QuickLoadStep, QuickLoadDialog, QuickLoadHover,
    QuickLoadRect, QuickLoadA, QuickLoadA2, GlideTargetX, GlideTargetY, GlideStartX, GlideStartY,
    ModeIndicator, OpenedInGame, Skip, Auto, StashedSkip, StashedAuto,
    // The name's pen the ADV loop and the redraw store (nothing reads them).
    NamePenX0, NamePenY0, NameZero,
    // The timeGetTime fields (late.hpp Stamp).
    IconStart, QuickSaveStart, QuickLoadStart, PanStart, WaitStart, UnitStart, LineEndStart, AutoStart, ShakeStart,
    QuickLoadB, GlideTime, ModeIndicatorStart, BgmRampTime, SeRampTime,
    // From the page's line count to the option texts: op 4d's fade, op b7's byte, Printemps' save-only byte, the
    // choice's sub-state, shown flag and id.
    FadeDuration, FadeSub, FadeAlpha, FadeFull, FadeDirection, FadeActive, ByteB7, Byte813, ChoiceSubState,
    ChoiceShown, ChoiceId,
};

// A member's bytes: its value at the DLL's width, whether a store has reached it (-1: Nyanroid keeps it from the constructor on; 0 / 1: a late member, Late<T>), and its store.
struct Acc {
    uint8_t width = 0;
    int stored = -1;
    uint32_t stores = 0;  // a late member's store count (Late::stores)
    uint32_t value = 0;
    std::function<void(uint32_t)> set;
};
template <class T>
Acc plain(T& m) {
    using U = std::make_unsigned_t<T>;
    Acc a;
    a.width = sizeof(T);
    a.value = static_cast<U>(m);
    a.set = [&m](uint32_t v) { m = static_cast<T>(static_cast<U>(v)); };
    return a;
}
template <class T>
Acc late(Late<T>& m) {
    using U = std::make_unsigned_t<T>;
    Acc a;
    a.width = sizeof(T);
    a.stored = m.stored() ? 1 : 0;
    a.stores = m.stores();
    a.value = static_cast<U>(m.get());
    a.set = [&m](uint32_t v) { m = static_cast<T>(static_cast<U>(v)); };
    return a;
}

// A member kept as a plain value whose first store a flag of its part records (the card's and the rectangles').
template <class T>
Acc flagged(T& m, bool& set) {
    Acc a = plain(m);
    a.stored = set ? 1 : 0;
    a.set = [&m, &set](uint32_t v) {
        using U = std::make_unsigned_t<T>;
        m = static_cast<T>(static_cast<U>(v));
        set = true;
    };
    return a;
}

Acc fieldAcc(Game& g, F f, uint32_t i) {
    Interpreter& in = g.interp();
    TextState& t = g.text;
    SceneState& s = g.scene;
    SoundState& so = g.sound;
    MiscState& m = g.misc;
    switch (f) {
    case F::RubyAnchor0: return plain(t.rubyAnchor0);
    case F::RubyAnchor2: return plain(t.rubyAnchor2);
    case F::RubyOpen: return plain(t.rubyOpen);
    case F::RubyCount: return plain(t.rubyCount);
    case F::RubyAnchor6: return late(t.rubyAnchor6);
    case F::Replay: return plain(in.replay);
    case F::MovieNumber: return plain(m.movie.number);
    case F::Byte1b8: return plain(s.byte1b8);
    case F::Byte1b9: return plain(s.byte1b9);
    case F::Pair: return late(s.pair[i]);
    case F::PairPending: return late(s.pairPending[i]);
    case F::BgmPercent: return plain(so.bgmPercent);
    case F::BgmRampStart: return plain(so.bgmRampStart);
    case F::BgmRampTarget: return plain(so.bgmRampTarget);
    case F::BgmRampMode: return plain(so.bgmRampMode);
    case F::SePercent: return plain(so.sePercent);
    case F::SeRampStart: return plain(so.seRampStart);
    case F::SeRampTarget: return plain(so.seRampTarget);
    case F::SeRampMode: return plain(so.seRampMode);
    case F::BgmLoop: return plain(so.bgmLoop);
    case F::ByteB8: return plain(in.byteB8);
    case F::Byte59: return plain(in.byte59);
    case F::ClickWaitMode: return plain(t.clickWaitMode);
    case F::ColourKind: return plain(s.colourKind);
    case F::BgColour: return plain(s.colour);
    case F::Byte1f0: return plain(t.byte1f0);
    case F::WindowVisible: return plain(t.windowVisible);
    case F::WindowVisiblePending: return plain(t.windowVisiblePending);
    case F::PlainBg: return plain(t.plainBg);
    case F::PlainBgPending: return plain(t.plainBgPending);
    case F::CreditsEnding: return plain(in.creditsEnding);
    case F::LilyFrame: return plain(t.lilyFrame);
    case F::IconVariant: return plain(t.iconVariant);
    case F::IconAlpha: return plain(t.iconAlpha);
    case F::IconPhase: return plain(t.iconPhase);
    case F::ChoiceDepth: return plain(in.choiceDepth);
    case F::PageLines: return plain(t.pageLines);
    case F::MessageId: return plain(in.messageId);
    case F::Transition: return late(s.transitionDuration);
    case F::WaitDuration: return plain(in.waitDuration);
    case F::Sub: return plain(t.sub);
    case F::Column: return late(t.column);
    case F::Length: return late(t.length);
    case F::Index: return late(t.index);
    case F::PenX: return late(t.penX);
    case F::PenY: return late(t.penY);
    case F::Colour: return late(t.colour);
    case F::CursorFrame: return late(t.cursorFrame);
    case F::WaitSub: return plain(in.waitSub);
    case F::Phase: return plain(s.phase);
    case F::FlashColour: return plain(s.flashColour);
    case F::WindowShown: return plain(in.windowShown);
    case F::QuickSavePhase: return plain(t.quickSavePhase);
    case F::QuickSaveCard: return i == 0 ? plain(t.quickSaveCard[0]) : flagged(t.quickSaveCard[i], t.quickSaveCardSet);
    case F::QuickLoadPhase: return plain(t.quickLoadPhase);
    case F::QuickLoadCard: return i == 0 ? plain(t.quickLoadCard[0]) : flagged(t.quickLoadCard[i], t.quickLoadCardSet);
    case F::Hovered: return plain(t.hovered);
    case F::HoveredBefore: return plain(t.hoveredBefore);
    case F::Instant: return late(t.instant);
    case F::PanByte3: return plain(s.panByte3);
    case F::PanWord: return late(s.panWords[i]);
    case F::PanX0: return late(s.panX0);
    case F::PanY0: return late(s.panY0);
    case F::PanX1: return late(s.panX1);
    case F::PanY1: return late(s.panY1);
    case F::PanDword: return late(s.panDword);
    case F::PanElapsed: return late(s.panElapsed);
    case F::CgShown: return plain(s.cgShown);
    case F::Anim: {
        AnimatedSprite& a = g.anim.sprite[i % 10];
        int16_t* w[6] = {&a.centreX, &a.centreY, &a.x2, &a.y2, &a.w2, &a.h2};
        return plain(*w[i / 10]);
    }
    case F::FastForward: return plain(in.fastForward);
    case F::BgmOn: return late(so.bgmOn);
    case F::SeOn: return late(so.seOn);
    case F::BgmFade: return late(so.bgmFadeTime);
    case F::SeFade: return late(so.seFadeTime);
    case F::WaitSlot: return late(so.waitSlot);
    case F::ShakeActive: return plain(s.shakeActive);
    case F::ShakeRepeat: return plain(s.shakeRepeat);
    case F::ShakePeriod: return plain(s.shakePeriod);
    case F::ShakeAmplitude: return plain(s.shakeAmplitude);
    case F::ShakeType: return plain(s.shakeType);
    case F::ShakeCounter: return plain(s.shakeCounter);
    case F::FlashAlpha: return plain(s.flashAlpha);
    case F::FlashOn: return plain(s.flashOn);
    case F::CreditsVariant: return late(m.credits.variant);
    case F::QuickLoadFlag: return plain(t.quickLoadFlag);
    case F::QuickLoadStep: return plain(t.quickLoadStep);
    case F::QuickLoadDialog: return late(g.boot.quickLoadGlideReturn);
    case F::QuickLoadHover: return late(t.quickLoadHover);
    case F::QuickLoadRect: return flagged(t.quickLoadRects[i / 4][i % 4], t.quickLoadRectsSet);
    case F::QuickLoadA: return late(t.quickLoadA);
    case F::QuickLoadA2: return late(t.quickLoadA2);
    case F::GlideTargetX: return late(m.glideTargetX);
    case F::GlideTargetY: return late(m.glideTargetY);
    case F::GlideStartX: return late(m.glideStartX);
    case F::GlideStartY: return late(m.glideStartY);
    case F::ModeIndicator: return late(t.modeIndicator);
    case F::OpenedInGame: return plain(in.openedInGame);
    case F::Skip: return plain(in.skip);
    case F::Auto: return plain(in.autoMode);
    case F::StashedSkip: return plain(in.stashedSkip);
    case F::StashedAuto: return plain(in.stashedAuto);
    case F::NamePenX0: return late(t.namePenX0);
    case F::NamePenY0: return late(t.namePenY0);
    case F::NameZero: return late(t.nameZero);
    case F::FadeDuration: return late(t.fadeDuration);
    case F::FadeSub: return late(t.fadeSub);
    case F::FadeAlpha: return late(t.fadeAlpha);
    case F::FadeFull: return late(t.fadeFull);
    case F::FadeDirection: return plain(t.fadeDirection);
    case F::FadeActive: return plain(t.fadeActive);
    case F::ByteB7: return plain(in.byteB7);
    case F::Byte813: return plain(g.saveData.byte813);
    case F::ChoiceSubState: return plain(g.choice.subState);
    case F::ChoiceShown: return plain(g.choice.shown);
    case F::ChoiceId: return plain(g.choice.id);
    default: break;
    }
    return Acc{};
}

// The timeGetTime fields' members.
Stamp* stampOf(Game& g, F f) {
    switch (f) {
    case F::IconStart: return &g.text.iconStart;
    case F::QuickSaveStart: return &g.text.quickSaveStart;
    case F::QuickLoadStart: return &g.text.quickLoadStart;
    case F::PanStart: return &g.scene.panStart;
    case F::WaitStart: return &g.interp().waitStart;
    case F::UnitStart: return &g.text.unitStart;
    case F::LineEndStart: return &g.text.lineEndStart;
    case F::AutoStart: return &g.text.autoStart;
    case F::ShakeStart: return &g.scene.shakeStart;
    case F::QuickLoadB: return &g.text.quickLoadB;
    case F::GlideTime: return &g.boot.quit.glideTime;
    case F::ModeIndicatorStart: return &g.text.modeIndicatorStart;
    case F::BgmRampTime: return &g.sound.bgmRampTime;
    case F::SeRampTime: return &g.sound.seRampTime;
    default: break;
    }
    return nullptr;
}

// --- The layout ---

enum class K : uint8_t {
    Field,      // a member Nyanroid keeps from the constructor on (or a Late member: Acc::stored)
    Const,      // the constructor's (or the reset's) bytes and no other store
    Heap,       // no code stores it
    Freed,      // a dword the constructor zeroes and every reset (and the destructor) frees unless zero, then zeroes
    Time,       // a timeGetTime value (late.hpp Stamp)
    TextPtr,    // the line's heap copy (TextState::hasText / line)
    NamePtr,    // the speaker name's heap copy (TextState::name)
    Face,       // a LOGFONT's face name, wsprintfW'd by the constructor
    RubyWord,   // the ruby slot arrays I+0xc0..0x1af (TextState::rubyWords: a number or a ruby layer's pointer)
    Line,       // the current line's buffer (TextState::lineBuffer)
    Names,      // SoundState::names (the BGM, voice and SE names; Hiver's loop flags)
    MapFlags,   // MiscState::notebook.mapFlags
    Run,        // the layer run's pointers (op 9c / op 48: layerOfRun)
    ScriptPtr,  // the script buffer, base, pc and resume pointers
    Menu,       // the menu's fields (choiceMenuByte)
    Window,     // the option window's run (optionWindowByte)
    Notebook,   // MiscState::notebook's bytes, people tab to the diary's counter (notebookByte)
    Search,     // ops 5f / 61 / 64's reach, the search and op 62..64 fields (ops_misc.cpp searchReachByte)
};

// Const flags.
constexpr uint8_t kRead = 1;       // code reads it after the constructor (a heap address stored over it reaches a read)
constexpr uint8_t kViaView = 2;    // ... and every such reader reads it through this view (ops_text.cpp's bar records)
constexpr uint8_t kReset = 4;      // the reset stores it again
constexpr uint8_t kUnread = 8;     // Field: no code reads it (only stores: a heap address op 9c stores over it is harmless)

struct Span {
    uint32_t at = 0, len = 0;
    K kind = K::Heap;
    F field = F::None;
    uint32_t index = 0;  // the member's index (cards, pan words, anim words, rectangles)
    uint8_t flags = 0;
    std::string what;
    std::vector<uint8_t> bytes;  // Const
    uint8_t face = 0;            // Face: LogFont's order (0 the text LOGFONT's, 1 the page's, 2 the horizontal
                                 // ruby's, 3 the vertical ruby's, 4 op 62's)
};

std::vector<uint8_t> fromHex(const char* s) {
    std::vector<uint8_t> v;
    auto nib = [](char c) { return static_cast<uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10); };
    for (; s[0] && s[1]; s += 2) v.push_back(static_cast<uint8_t>((nib(s[0]) << 4) | nib(s[1])));
    return v;
}
std::vector<uint8_t> dwords(std::initializer_list<int32_t> l) {
    std::vector<uint8_t> v;
    for (int32_t x : l) {
        for (int k = 0; k < 4; ++k) v.push_back(static_cast<uint8_t>(static_cast<uint32_t>(x) >> (8 * k)));
    }
    return v;
}

// The constructor's word and byte tables (sh I+0x2604, sa 0x2600, se 0x25e0, sp 0x2760: the same in all four; no code
// reads them), its LOGFONT headers and the rectangle after the faces.
const char* kTables =
    "0102010202020202030204020502050206020702070207020702070206020602050204020302020201020002ff01fe01"
    "fd01fc01fb01fb01fb01fb01fb01fb01fb01fc01fd01fe01ff0100020102bd01bc01bb01ba01b901b901b901b901ba01"
    "bb01bc01bd01be01bf01c001c001c101c101c101c101c101c101c101c001bf01bf01be01bd01bc01bb01ba01b901b801"
    "b701b601b501b401b401b301c301c301c301c301c301c301c301c301c201c101c001c001c101c201c301c401c501c601"
    "c701c701c601c501c401c301c301c301c301c301c301c301c301c301c301c30100204080c4ffffffffffffffffffffff"
    "ffffffffffffffffffffffffffffffffffe0c4a0624020000020406080c4e0ffffffffffffffffffffffffffffffffe0"
    "c68060402000000000000000000000";
const char* kTextLogFont = "e6ffffff000000000000000000000000900100000000008004000000";
const char* kPageLogFont = "e8ffffff000000000000000000000000900100000000008004000000";
const char* kRubyLogFont = "f4ffffff000000000000000000000000900100000000008004000000";
const char* kPanelLogFont = "eeffffff000000000000000000000000900100000000008004000000";
const char* kAfterRect = "fc030000bd02000000050000d0020000";

// The bar's records (interp_bytes.hpp InterpBar): the source cells (SetRect x, y, w, h), the destinations (SetRect
// left, 0x2bd, 0, 0) and the hit rectangles, per button; Printemps 12 buttons, the others 13 (sh 1001bd3e..1001bfb4
// cells / hits, 1001bfc2.. destinations; sa 10018b2e.., se 1001872c.., sp 10018c31..).
struct BarTables {
    std::vector<std::array<int32_t, 4>> cells, hits;
};
const BarTables& barTables(Volume v) {
    static const BarTables b13{{{0, 20, 15, 18},   {27, 20, 45, 18},  {84, 20, 68, 18},  {164, 20, 30, 18},
                                {206, 20, 40, 18}, {258, 20, 38, 18}, {308, 20, 34, 18}, {354, 20, 28, 18},
                                {394, 20, 28, 18}, {434, 20, 36, 18}, {482, 20, 40, 18}, {534, 20, 54, 18},
                                {600, 20, 33, 18}},
                               {{562, 701, 577, 719},   {589, 701, 634, 719},   {646, 701, 714, 719},
                                {726, 701, 756, 719},   {768, 701, 808, 719},   {820, 701, 858, 719},
                                {870, 701, 904, 719},   {916, 701, 944, 719},   {956, 701, 984, 719},
                                {996, 701, 1032, 719},  {1044, 701, 1084, 719}, {1096, 701, 1150, 719},
                                {1162, 701, 1195, 719}}};
    static const BarTables b12{{{8, 20, 15, 15},   {35, 20, 45, 16},  {92, 20, 68, 16},  {172, 20, 30, 16},
                                {214, 20, 40, 16}, {266, 20, 38, 16}, {316, 20, 28, 16}, {356, 20, 28, 16},
                                {396, 20, 36, 16}, {444, 20, 40, 16}, {496, 20, 54, 16}, {562, 20, 33, 16}},
                               {{608, 701, 624, 716},   {635, 701, 680, 717},   {692, 701, 760, 717},
                                {772, 701, 802, 717},   {814, 701, 854, 717},   {866, 701, 904, 717},
                                {916, 701, 952, 717},   {956, 701, 996, 717},   {996, 701, 1032, 717},
                                {1044, 701, 1084, 717}, {1096, 701, 1150, 717}, {1162, 701, 1195, 717}}};
    return v == Volume::Printemps ? b12 : b13;
}

struct Layout {
    uint32_t size = 0;
    uint32_t gap = 0, menu = 0, run = 0;  // the gap after the option window, the menu's lengths, the layer run (A - 8)
    uint32_t windowEnd = 0;               // the option window's run end (OptionWindow::end)
    uint32_t lineAt = 0;                  // the current line's buffer (sh / sa 0x524, se 0x520, sp 0x6f8)
    uint32_t logFont[5] = {};             // the LOGFONTs in LogFont's order: text, page, rubies H / V, op 62's
    std::vector<Span> spans;              // sorted, not overlapping
};

class Builder {
public:
    explicit Builder(std::vector<Span>& s) : s_(s) {}
    void add(uint32_t at, uint32_t len, K kind, F field = F::None, uint32_t index = 0, uint8_t flags = 0,
             std::string what = {}, std::vector<uint8_t> bytes = {}) {
        Span sp;
        sp.at = at;
        sp.len = len;
        sp.kind = kind;
        sp.field = field;
        sp.index = index;
        sp.flags = flags;
        sp.what = std::move(what);
        sp.bytes = std::move(bytes);
        s_.push_back(std::move(sp));
    }
    void field(uint32_t at, uint32_t len, F f, uint32_t index = 0, uint8_t flags = 0) {
        add(at, len, K::Field, f, index, flags);
    }
    void heap(uint32_t at, uint32_t len) { add(at, len, K::Heap); }
    void zero(uint32_t at, uint32_t len, const char* what, uint8_t flags = 0) {
        add(at, len, K::Const, F::None, 0, flags, what, std::vector<uint8_t>(len, 0));
    }
    void time(uint32_t at, F f, const char* what, uint8_t flags = 0) { add(at, 4, K::Time, f, 0, flags, what); }

private:
    std::vector<Span>& s_;
};

// The interpreter's bytes per game. Offsets in the comments are Hiver's unless named; Automne's are Hiver's from the
// menu on less 4 (from the run on: its own), Ete's from the window's fields on less 0x24 (no quick-load card block),
// Printemps' its own throughout.
Layout makeLayout(Volume v) {
    const bool sh = v == Volume::Hiver, sa = v == Volume::Automne, se = v == Volume::Ete, sp = v == Volume::Printemps;
    Layout L;
    std::vector<Span>& S = L.spans;
    Builder b(S);
    L.size = sp ? 0x2a00 : se ? 0x2880 : sa ? 0x28a0 : 0x28a8;

    // [0, names): the ruby builder's anchors and counters, the two ruby LOGFONTs, the ruby slot arrays, then the
    // sound, scene and window bytes (read in the four DLLs: the constructors' stores, sh 1001b969..1001ba6e and
    // 1001c2e9..1001c390, sa 10018759..1001885e / 100190d9..10019180, se 10018369..1001845c / 10018cd7..10018d80, sp
    // 1001886e..10018925 / 10019193..10019240; the resets; and every instruction naming an offset there with I in its
    // register: the ruby code, the save writers and restores, state 4's commit, ops 22 / 23 / 27 / 33 / 59 / b2 / b8 /
    // bb..be, the ramps, the line ends, the window draw and buttons, op 16 and the extras' ending view).
    const uint32_t names = sp ? 0x1cf : 0x1f7;
    const uint32_t namesLen = sp ? 0x400 : sh ? 0x202 : 0x200;
    // I+0 / +2: the pen anchors at the first '<' (words; the constructor zeroes both, sh 1001c384 / 1001c389), I+4 the
    // '<' count, I+5 the ruby count (bytes; the constructor and the ruby reset zero them), I+6 the pen at the second
    // '<' (a word only that '<' stores, sh 100292db, before the builder reads it).
    b.field(0, 2, F::RubyAnchor0);
    b.field(2, 2, F::RubyAnchor2);
    b.field(4, 1, F::RubyOpen);
    b.field(5, 1, F::RubyCount);
    b.field(6, 2, F::RubyAnchor6);
    // The ruby LOGFONTs (-12; sh 1001c2e9..1001c357): I+8 the horizontal rubies' (window type 0), I+0x64 the vertical
    // rubies'; their faces the constructor's wsprintfW of the DLL's string (ops_text.cpp Consts::faces RubyH /
    // RubyV). The ruby builder hands them to the new layer's font command (sh 10023b9e / 10023c80).
    b.add(8, 0x1c, K::Const, F::None, 0, kRead, "the horizontal ruby LOGFONT", fromHex(kRubyLogFont));
    b.add(0x24, 0x40, K::Face, F::None, 0, kRead, "the horizontal ruby LOGFONT's face name");
    S.back().face = 2;
    b.add(0x64, 0x1c, K::Const, F::None, 0, kRead, "the vertical ruby LOGFONT", fromHex(kRubyLogFont));
    b.add(0x80, 0x40, K::Face, F::None, 0, kRead, "the vertical ruby LOGFONT's face name");
    S.back().face = 3;
    // The ruby slot arrays: 20 layer dwords from I+0xc0, then 20 (x, y) pairs from I+0x110 (sh 1001c35f..1001c380).
    b.add(0xc0, 0xf0, K::RubyWord, F::None, 0, 0, "the ruby slot arrays");
    // The replay byte (Interpreter::replay: the extras' ending view stores 1, sh 10037fb3; every reader tests the
    // byte), three bytes no code names, op b2's movie number (a dword; the reset zeroes it, sh 1001d4a5).
    b.field(0x1b0, 1, F::Replay);
    b.heap(0x1b1, 3);
    b.field(0x1b4, 4, F::MovieNumber);
    // State 4's byte pair (I+0x1b8 = I+0x1b9, sh 10026b4b..10026b7d), which the constructor, the reset and the restore
    // store and only the save writer reads; two bytes Printemps' pairs use and the others do not name.
    b.field(0x1b8, 1, F::Byte1b8);
    b.field(0x1b9, 1, F::Byte1b9);
    if (sp) {
        // Printemps (no BGM / SE percentages or ramps): the pairs, op b8's and op 59's bytes, op 54's mode, op 16's
        // kind and colour, the line ends' byte, the window bytes.
        b.field(0x1ba, 1, F::Pair, 0);
        b.field(0x1bb, 1, F::Pair, 1);
        b.field(0x1bc, 1, F::PairPending, 0);
        b.field(0x1bd, 1, F::PairPending, 1);
        b.field(0x1be, 1, F::ByteB8);
        b.field(0x1bf, 1, F::Byte59);
        b.field(0x1c0, 1, F::ClickWaitMode);
        b.field(0x1c1, 1, F::ColourKind);
        b.heap(0x1c2, 2);
        b.field(0x1c4, 4, F::BgColour);
        b.field(0x1c8, 1, F::Byte1f0, 0, kUnread);
        b.field(0x1c9, 1, F::WindowVisible);
        b.field(0x1ca, 1, F::WindowVisiblePending);
        b.field(0x1cb, 1, F::PlainBg);
        b.field(0x1cc, 1, F::PlainBgPending);
        b.heap(0x1cd, 2);
    } else {
        b.heap(0x1ba, 2);
        // Ops 22 / 23 / 29 and bb..be: the BGM and SE percentages, the ramps (start, target, start time, mode), the BGM
        // loop flag (sh 1001b9f3..1001ba24, the reset 1001d521..1001d5fb, the ramps FUN_10033290..FUN_10033440).
        b.field(0x1bc, 4, F::BgmPercent);
        b.field(0x1c0, 4, F::BgmRampStart);
        b.field(0x1c4, 4, F::BgmRampTarget);
        b.time(0x1c8, F::BgmRampTime, "the BGM ramp's start time (ops bb / bc store timeGetTime)");
        b.field(0x1cc, 1, F::BgmRampMode);
        b.heap(0x1cd, 3);
        b.field(0x1d0, 4, F::SePercent);
        b.field(0x1d4, 4, F::SeRampStart);
        b.field(0x1d8, 4, F::SeRampTarget);
        b.time(0x1dc, F::SeRampTime, "the SE ramp's start time (ops bd / be store timeGetTime)");
        b.field(0x1e0, 1, F::SeRampMode);
        b.field(0x1e1, 1, F::BgmLoop);
        b.field(0x1e2, 1, F::Pair, 0);
        b.field(0x1e3, 1, F::Pair, 1);
        b.field(0x1e4, 1, F::PairPending, 0);
        b.field(0x1e5, 1, F::PairPending, 1);
        b.field(0x1e6, 1, F::ByteB8);
        b.field(0x1e7, 1, F::Byte59);
        b.zero(0x1e8, 1, "a byte only the constructor and the reset zero", kReset);  // sh 1001b98d / 1001d54d
        b.field(0x1e9, 1, F::ClickWaitMode);
        b.field(0x1ea, 1, F::ColourKind);
        b.heap(0x1eb, 1);
        b.field(0x1ec, 4, F::BgColour);
        b.field(0x1f0, 1, F::Byte1f0, 0, kUnread);
        b.field(0x1f1, 1, F::WindowVisible);
        b.field(0x1f2, 1, F::WindowVisiblePending);
        b.field(0x1f3, 1, F::PlainBg);
        b.field(0x1f4, 1, F::PlainBgPending);
        b.heap(0x1f5, 2);
    }
    // The name buffers: BGM, voice, the SE slots (Hiver's two loop flags after them): SoundState::names.
    b.add(names, namesLen, K::Names, F::None, 0, 0, "the sound names");
    // Op 5b's map flags (256 bytes; Hiver's last, I+0x4f8, is also op 3a's byte, Interpreter::creditsEnding).
    const uint32_t map = names + namesLen;
    b.add(map, sh ? 0xff : 0x100, K::MapFlags, F::None, 0, 0, "the map flags");
    // After the map flags (sh 1001ba2a..1001ba3d / 1001b945..1001b94b / 1001c4af..1001c4cd, the reset 1001d5f4..):
    // the gauge's lily frame (word), op 35's icon (variant byte, start time, alpha, phase), the choice depth (not
    // Printemps), a byte the constructor and the reset zero and nothing reads, six dwords the constructor zeroes that
    // only the destructor reads (two of them: its DestroyLayer at exit), the current line, the speaker name's copy and
    // the page's line count.
    uint32_t o = 0;
    if (sh) {
        b.field(0x4f8, 1, F::CreditsEnding);
        b.heap(0x4f9, 1);
        o = 0x4fa;
    } else if (sa) {
        b.heap(0x4f7, 1);
        b.field(0x4f8, 1, F::CreditsEnding);
        b.heap(0x4f9, 1);
        o = 0x4fa;
    } else if (se) {
        b.heap(0x4f7, 1);
        o = 0x4f8;
    } else {
        b.heap(0x6cf, 1);
        o = 0x6d0;
    }
    b.field(o, 2, F::LilyFrame);
    b.field(o + 2, 1, F::IconVariant);
    // sh / sa: three bytes no code names before the start time; se / sp: one.
    const uint32_t start = sh || sa ? o + 6 : o + 4;
    b.heap(o + 3, start - (o + 3));
    b.time(start, F::IconStart, "op 35's icon start time (only op 35 stores it, timeGetTime)");
    b.field(start + 4, 4, F::IconAlpha);
    b.field(start + 8, 1, F::IconPhase);
    uint32_t dw = 0;
    if (sp) {
        b.heap(start + 9, 3);
        dw = start + 12;
    } else {
        b.field(start + 9, 1, F::ChoiceDepth);
        b.zero(start + 10, 1, "a byte only the constructor and the reset zero", kReset);
        b.heap(start + 11, 1);
        dw = start + 12;
    }
    b.zero(dw, 0x18, "six dwords the constructor zeroes (only the destructor reads them, at exit)");
    const uint32_t line = dw + 0x18;  // sh 0x524, se 0x520, sp 0x6f8
    L.lineAt = line;
    b.add(line, 0x100, K::Line, F::None, 0, 0, "the current line");
    b.add(line + 0x100, 4, K::NamePtr, F::None, 0, 0, "the speaker name's pointer");
    b.field(line + 0x104, 4, F::PageLines);

    // From the page's line count to the option texts (sh / sa I+0x62c..0x1b2e; se 4 lower, sp 0x1d4 higher: the same
    // layout in all four, R(x) below being Hiver's x in this game), read in the four DLLs: the constructors' stores
    // (sh 1001b951, 1001b9e1, 1001c393..1001c4a3; sa 10018741, 100187d1, 10019183..10019293; se 10018351, 100183e1,
    // 10018d83..10018e93; sp 10018856, 100188e1, 10019243..10019353), the resets (sh 1001d4d5..1001d64a and
    // FUN_1001cf00's 1001d034..1001d059; sa 1001a2d5 / 1001a2db and 10019e24..10019e49; se 10019ebd / 10019ec3 and
    // 10019a24..10019a49; sp 1001a025 / 1001a02b and 10019ffa..1001a01f), the destructors (sh FUN_1001cad0, sa
    // 10019aa5.., se 100196a5.., sp 10019b65..) and every instruction naming an offset there with I in its register
    // (a tracker seeded with I from the dispatcher, the handlers, the states, the constructor and the resets; and a
    // grep of every displacement there, whose other hits are S's, G's and the screens' fields).
    const uint32_t R0 = line + 0x108;  // sh 0x62c
    auto R = [&](uint32_t hiver) { return hiver - 0x62cu + R0; };
    // Op 4d's fade (state_text.hpp; only op 4d and the fade state store the first four, the reset the last two, sh
    // 1001d644 / 1001d64a), op b7's byte (the constructor's zero, sh 1001b951, and op b7, 1001e133; only Printemps'
    // save writer reads it, sp 10017b05), then a byte no code names but Printemps' save writer and restore (sp I+0x813,
    // SaveData::byte813: Guess 0, as there).
    b.field(R(0x62c), 4, F::FadeDuration);
    b.field(R(0x630), 1, F::FadeSub);
    b.heap(R(0x631), 3);
    b.field(R(0x634), 4, F::FadeAlpha);
    b.field(R(0x638), 4, F::FadeFull, 0, kUnread);  // only the fade state stores it (sh 1003076c / 100307ed)
    b.field(R(0x63c), 1, F::FadeDirection);
    b.field(R(0x63d), 1, F::FadeActive);
    b.field(R(0x63e), 1, F::ByteB7, 0, sp ? 0 : kUnread);
    if (sp) {
        b.field(R(0x63f), 1, F::Byte813);
    } else {
        b.heap(R(0x63f), 1);
    }
    // The notebook's data, people tab to the diary's counter (NotebookState: I+0x640..0x150c, sp +0x814..0x16e0, se
    // +0x63c..0x1508; its ops 66..6b, 6e, 78, 79, 7b..7d, b9 and its screen read and store them; Printemps' save writer
    // and restore copy them). Nothing initialises them (NotebookState's Guess: 0, which its ops share).
    b.add(R(0x640), 0xecd, K::Notebook, F::None, 0, kRead, "the notebook's data");
    // Bytes no code names but op b9's stores past the counter reach (ops_misc.cpp).
    b.heap(R(0x150d), 0x1b);
    // Op 62's LOGFONT (-18; sh 1001c393..1001c3ed, sa 10019183.., se 10018d83.., sp 10019243..), its face the
    // constructor's wsprintfW (ops_text.cpp Consts::faces Panel): op 62's SetFont reads it (interpLogFont).
    L.logFont[4] = R(0x1528);
    b.add(R(0x1528), 0x1c, K::Const, F::None, 0, kRead, "op 62's LOGFONT", fromHex(kPanelLogFont));
    b.add(R(0x1544), 0x40, K::Face, F::None, 0, kRead, "op 62's LOGFONT's face name");
    S.back().face = 4;
    // No code names I+0x1584..0x170a (op b9's T reaches to 0x15a7).
    b.heap(R(0x1584), 0x170b - 0x1584);
    // Ops 5f / 61 / 64's reach, I+0x170b..0x188a: the search fields (Hiver's state 0x25, ops 5d..61, 8b), op 62's
    // layer pointer and ops 62..64's bytes (ops_misc.cpp, which reads and stores them for the view too).
    b.add(R(0x170b), 0x180, K::Search, F::None, 0, kRead, "the search fields");
    // No code names I+0x188b..0x1af3 (the backlog copy of option 0, the hovered option's text when the hover byte
    // is 0, starts at I+0x1aaf: ops_choice.cpp appendBacklogLine).
    b.heap(R(0x188b), 0x1af4 - 0x188b);
    // Fourteen dwords the constructor zeroes (sh 1001c455..1001c4a3, sa 10019245..10019293, se 10018e45..10018e93, sp
    // 10019305..10019353), which only the destructor reads (sh 1001ccda..1001cd34: DestroyLayer on each non-zero one,
    // at exit; Nyanroid does not model the exit, as for the six dwords after op 35's icon).
    b.zero(R(0x1af4), 0x38, "fourteen layer pointers the constructor zeroes (only the destructor reads them, at exit)");
    // The menu's sub-state (the scene reset stores it, sh 1001d053; ops 1b / 1d, the menu, the restore), the shown
    // byte (the constructor, sh 1001b9e1; the scene reset; the restore; the scene draw reads it) and op 1b's id (the
    // scene reset, sh 1001d034; op 1b 1001eb5c; the restore; the save writer and the draw read it).
    b.field(R(0x1b2c), 1, F::ChoiceSubState);
    b.field(R(0x1b2d), 1, F::ChoiceShown);
    b.field(R(0x1b2e), 1, F::ChoiceId);

    // The option window (state_choice.hpp OptionWindow): its run from the option texts.
    const OptionWindow& w = optionWindow(v);
    if (R(0x1b2f) != w.texts) throw Error("interp_bytes.cpp: the region before the option texts is mis-laid");
    L.windowEnd = w.end;
    L.gap = sp ? 0x1f48 : se ? 0x212c : 0x2130;
    L.menu = sp ? 0x1f58 : se ? 0x213c : sa ? 0x2140 : 0x2144;
    b.add(w.texts, L.gap - w.texts, K::Window);  // (Printemps: to its scale bytes' end, I+0x1f48)
    // The gap: four dwords (heap blocks' pointers) the constructor zeroes (sh 1001b855..1001b867, sa 10018645.., se
    // 10018255.., sp 10018775..) and every reset frees unless zero and zeroes again (sh 1001cfd9..1001cffb, sa
    // 10019dc9.., se 100199c9.., sp 10019fa0..; the destructor likewise, sh 1001cad3): nothing else names them. In
    // Hiver the fast-forward byte and three bytes no code names before them.
    uint32_t gap = L.gap;
    if (sh) {
        b.field(0x2130, 1, F::FastForward);
        b.heap(0x2131, 3);
        gap = 0x2134;
    }
    for (uint32_t k = 0; k < 4; ++k) {
        b.add(gap + 4 * k, 4, K::Freed, F::None, 0, kRead, "a heap block's pointer every reset frees unless zero");
    }
    b.add(L.menu, 0x9c, K::Menu);
    b.add(L.menu + 0x9c, 0x10, K::ScriptPtr);
    // R3: from the line's heap copy to the window (sh I+0x21f0..0x2543).
    const uint32_t p = L.menu + 0xac;
    b.add(p, 4, K::TextPtr, F::None, 0, 0, "the line's heap copy");
    b.field(p + 4, 4, F::MessageId);
    b.field(p + 8, 4, F::Transition);
    b.field(p + 0xc, 4, F::WaitDuration);
    b.heap(p + 0x10, 8);
    b.zero(p + 0x18, 1, "a byte only the reset zeroes and nothing reads", kReset);  // sh 1001d5d1 (CL = 0)
    b.heap(p + 0x19, 0xb);
    b.field(p + 0x24, 1, F::Sub);
    b.heap(p + 0x25, 3);
    b.field(p + 0x28, 4, F::Column);
    b.field(p + 0x2c, 4, F::Length);
    b.field(p + 0x30, 4, F::Index);
    b.field(p + 0x34, 4, F::PenX);
    b.field(p + 0x38, 4, F::PenY);
    // sh 0x222c / 0x2230 / 0x2238: stored by the ADV loop and its redraw (FUN_10028b90, FUN_1002eef0), read by nothing.
    b.field(p + 0x3c, 4, F::NamePenX0, 0, kUnread);
    b.field(p + 0x40, 4, F::NamePenY0, 0, kUnread);
    b.field(p + 0x44, 4, F::Colour);
    b.field(p + 0x48, 4, F::NameZero, 0, kUnread);
    b.field(p + 0x4c, 1, F::CursorFrame);
    b.field(p + 0x4d, 1, F::WaitSub);
    b.field(p + 0x4e, 1, F::Phase);
    b.heap(p + 0x4f, 5);
    b.field(p + 0x54, 1, F::FlashColour);
    b.field(p + 0x55, 1, F::WindowShown);
    b.field(p + 0x56, 1, F::QuickSavePhase);
    b.heap(p + 0x57, 1);
    b.time(p + 0x58, F::QuickSaveStart, "the quick save card's start time");
    for (uint32_t k = 0; k < 5; ++k) b.field(p + 0x5c + 4 * k, 4, F::QuickSaveCard, k);
    uint32_t h = p + 0x70;  // the hovered button
    if (sh || sa) {
        b.field(p + 0x70, 1, F::QuickLoadPhase);
        b.heap(p + 0x71, 3);
        b.time(p + 0x74, F::QuickLoadStart, "the quick load card's start time");
        for (uint32_t k = 0; k < 5; ++k) b.field(p + 0x78 + 4 * k, 4, F::QuickLoadCard, k);
        h = p + 0x8c;
    }
    b.field(h, 1, F::Hovered);
    b.field(h + 1, 1, F::HoveredBefore);
    b.field(h + 2, 1, F::Instant);
    b.field(h + 3, 1, F::PanByte3);
    b.field(h + 4, 2, F::PanWord, 0);
    b.field(h + 6, 2, F::PanWord, 1);
    b.field(h + 8, 2, F::PanX0);
    b.field(h + 0xa, 2, F::PanY0);
    b.field(h + 0xc, 2, F::PanWord, 2);
    b.field(h + 0xe, 2, F::PanWord, 3);
    b.field(h + 0x10, 2, F::PanX1);
    b.field(h + 0x12, 2, F::PanY1);
    b.field(h + 0x14, 4, F::PanDword);
    b.time(h + 0x18, F::PanStart, "the pan's start time");
    b.field(h + 0x1c, 4, F::PanElapsed);
    b.field(h + 0x20, 1, F::CgShown);
    b.heap(h + 0x21, 3);
    b.time(h + 0x24, F::WaitStart, "state 5's start time");
    b.time(h + 0x28, F::UnitStart, "the text loop's unit time");
    b.time(h + 0x2c, F::LineEndStart, "the line end's time");
    b.time(h + 0x30, F::AutoStart, "the auto mode's start time");
    uint32_t anim = h + 0x34;
    if (sp) {
        b.add(h + 0x34, w.end - (h + 0x34), K::Window);  // Printemps' tween block, I+0x20a8..0x243b
        anim = w.end;
    }
    for (uint32_t k = 0; k < 6; ++k) {
        for (uint32_t i = 0; i < 10; ++i) b.field(anim + 0x14 * k + 2 * i, 2, F::Anim, 10 * k + i);
    }
    const uint32_t cells = anim + 0x78;
    const BarTables& bt = barTables(v);
    const uint32_t n = static_cast<uint32_t>(bt.cells.size());
    for (uint32_t i = 0; i < n; ++i) {
        const auto& c = bt.cells[i];
        b.add(cells + 16 * i, 16, K::Const, F::None, 0, kRead | kViaView, "the bar's source cell",
              dwords({c[0], c[1], c[2], c[3]}));
    }
    for (uint32_t i = 0; i < n; ++i) {
        b.add(cells + 16 * (n + i), 16, K::Const, F::None, 0, kRead | kViaView, "the bar's destination",
              dwords({bt.hits[i][0], bt.hits[i][1], 0, 0}));
    }
    for (uint32_t i = 0; i < n; ++i) {
        const auto& r = bt.hits[i];
        b.add(cells + 16 * (2 * n + i), 16, K::Const, F::None, 0, kRead | kViaView, "the bar's hit rectangle",
              dwords({r[0], r[1], r[2], r[3]}));
    }
    // The window's fields (vm.md 3.1; sh I+0x2598..0x273b).
    const uint32_t W = cells + 48 * n;  // sh 0x2598, sa 0x2594, se 0x2574, sp 0x26f4
    // The BGM-on and SE-on bytes and op b3's byte: only ever stored (state_sound.hpp, state_misc.hpp).
    b.field(W, 1, F::BgmOn, 0, kUnread);
    b.field(W + 1, 1, F::SeOn, 0, kUnread);
    b.heap(W + 2, 2);
    b.field(W + 4, 4, F::BgmFade);
    b.field(W + 8, 4, F::SeFade);
    b.field(W + 0xc, 1, F::WaitSlot);
    b.field(W + 0xd, 1, F::ShakeActive);
    b.field(W + 0xe, 1, F::ShakeRepeat);
    b.heap(W + 0xf, 1);
    // The shake's start: the constructor and the reset zero it, op 50 and the shake's redraw store timeGetTime (sh
    // 1002190f / 1002faca).
    b.time(W + 0x10, F::ShakeStart, "the shake's start time");
    b.field(W + 0x14, 4, F::ShakePeriod);
    b.field(W + 0x18, 2, F::ShakeAmplitude);
    b.field(W + 0x1a, 1, F::ShakeType);
    b.heap(W + 0x1b, 1);
    b.field(W + 0x1c, 4, F::ShakeCounter);
    b.field(W + 0x20, 4, F::FlashAlpha);
    b.field(W + 0x24, 1, F::FlashOn);
    b.field(W + 0x25, 1, F::CreditsVariant, 0, kUnread);
    uint32_t q = W + 0x26;
    if (sh || sa) {
        b.zero(q, 1, "a byte only the constructor and the reset zero", kReset);
        b.field(q + 1, 1, F::QuickLoadStep);
        b.heap(q + 2, 0x24);
        // sh 0x25e4: state 0x1c's alpha; Automne's 0x25e0 / 0x25e8 only button 9's zeros, read by nothing.
        b.field(q + 0x26, 4, F::QuickLoadA, 0, sa ? kUnread : 0);
        b.heap(q + 0x2a, 4);
        // sh 0x25ec: the quick load's start time; Automne's 0x25e8 only button 9's zero (10021dd2), read by nothing.
        b.time(q + 0x2e, F::QuickLoadB, "the quick load's start time", sa ? kUnread : 0);
        q += 0x32;
    } else {
        // Printemps / Ete: the quick-load dialog (sp 1002aea0..; draw-scene.md 8.6).
        b.field(q, 1, F::QuickLoadFlag);
        b.field(q + 1, 1, F::QuickLoadStep);
        b.field(q + 2, 1, F::QuickLoadDialog);  // sp 0x271c: the sub-state after its glide
        b.field(q + 3, 1, F::QuickLoadHover);
        b.heap(q + 4, 2);
        for (uint32_t k = 0; k < 8; ++k) b.field(q + 6 + 4 * k, 4, F::QuickLoadRect, k);  // sp 1002aee0 / 1002af0f
        b.field(q + 0x26, 4, F::QuickLoadA);
        b.field(q + 0x2a, 4, F::QuickLoadA2);
        b.time(q + 0x2e, F::QuickLoadB, "the quick-load dialog's start time");
        q += 0x32;
    }
    // The cursor glide (MiscState::glideTarget / glideStart) and the quit dialog's glide time (UpdateFrame: Hiver
    // 1000bd94-style store, sa 1000bd94 / 1000c1a4).
    b.field(q, 4, F::GlideTargetX);
    b.field(q + 4, 4, F::GlideTargetY);
    b.field(q + 8, 4, F::GlideStartX);
    b.field(q + 0xc, 4, F::GlideStartY);
    b.time(q + 0x10, F::GlideTime, "the quit dialog's glide time");
    b.add(q + 0x14, 0x12f, K::Const, F::None, 0, 0, "the constructor's word and byte tables (no code reads them)",
          fromHex(kTables));
    b.heap(q + 0x143, 1);
    // Only buttons 4 / 5 store it (timeGetTime); no code reads it.
    b.time(q + 0x144, F::ModeIndicatorStart, "the mode indicator's start time", kUnread);
    b.field(q + 0x148, 1, F::ModeIndicator, 0, kUnread);  // (as its start time: no code reads them)
    b.heap(q + 0x149, 3);
    L.run = q + 0x14c;  // sh 0x273c, sa 0x2738, se 0x2718, sp 0x2898
    b.add(L.run, 0x7c, K::Run);
    uint32_t r = L.run + 0x7c;  // sh 0x27b8
    b.field(r, 1, F::OpenedInGame);
    b.field(r + 1, 1, F::Skip);
    b.field(r + 2, 1, F::Auto);
    if (sh) {
        b.field(r + 3, 1, F::StashedSkip);
        b.field(r + 4, 1, F::StashedAuto);
        b.heap(r + 5, 3);
        r += 8;
    } else {
        b.heap(r + 3, 1);
        r += 4;
    }
    L.logFont[0] = r;
    L.logFont[1] = r + 0x5c;
    L.logFont[2] = 8;
    L.logFont[3] = 0x64;
    b.add(r, 0x1c, K::Const, F::None, 0, kRead, "the text LOGFONT", fromHex(kTextLogFont));
    b.add(r + 0x1c, 0x40, K::Face, F::None, 0, kRead, "the text LOGFONT's face name");
    S.back().face = 0;
    b.add(r + 0x5c, 0x1c, K::Const, F::None, 0, kRead, "the page LOGFONT", fromHex(kPageLogFont));
    b.add(r + 0x78, 0x40, K::Face, F::None, 0, kRead, "the page LOGFONT's face name");
    S.back().face = 1;
    b.zero(r + 0xb8, 3, "three bytes the constructor zeroes (no code reads them)");
    b.heap(r + 0xbb, 1);
    b.add(r + 0xbc, 0x10, K::Const, F::None, 0, 0, "a rectangle the constructor sets (no code reads it)",
          fromHex(kAfterRect));
    b.heap(r + 0xcc, 0x10);
    b.zero(r + 0xdc, 5, "a dword and a byte the constructor zeroes (no code reads them)");
    b.heap(r + 0xe1, 3);
    b.zero(r + 0xe4, 4, "a layer pointer only the destructor reads (its DestroyLayer at exit)");
    // (sh r + 0xe8 = 0x28a8: the end.)
    std::sort(S.begin(), S.end(), [](const Span& a, const Span& c) { return a.at < c.at; });
    return L;
}

const Layout& layout(Volume v) {
    static const Layout sh = makeLayout(Volume::Hiver), sa = makeLayout(Volume::Automne),
                        se = makeLayout(Volume::Ete), sp = makeLayout(Volume::Printemps);
    switch (v) {
    case Volume::Printemps: return sp;
    case Volume::Ete: return se;
    case Volume::Automne: return sa;
    case Volume::Hiver: break;
    }
    return sh;
}

const Span* spanAt(const Layout& L, uint32_t off) {
    auto it = std::upper_bound(L.spans.begin(), L.spans.end(), off,
                               [](uint32_t o, const Span& s) { return o < s.at; });
    if (it == L.spans.begin()) return nullptr;
    --it;
    return off < it->at + it->len ? &*it : nullptr;
}

std::string name(const Span& s) {
    if (!s.what.empty()) return s.what;
    switch (s.kind) {
    case K::Heap: return "a byte no code stores";
    case K::Names: return "the sound names";
    case K::MapFlags: return "the map flags";
    default: break;
    }
    return "an interpreter field";
}

const char* kHeapB = "(B: the heap's byte, the interpreter being a `new` with no memset)";
// Nyanroid's own check where an offset of the block has no span: unreachable, as every byte of each game's block lies
// in one (makeLayout; testStop3_port checks the four games' layouts offset by offset).
const char* kNoSpanWhy = " lies outside the byte view's map of the interpreter (C: Nyanroid's own check; unreachable: "
                         "the map covers every byte of the block)";

// The notebook's byte i from I+0x640 (sp +0x814, se +0x63c) in the DLL's order (state_misc.hpp NotebookState): the
// seven people arrays, the count, the new flags, the proof variants and list, the proof count, the proof arrays, the
// two chart numbers, the diary's days, titles and counter.
uint8_t& notebookByte(NotebookState& nb, uint32_t i) {
    std::array<uint8_t, 256>* people[7] = {&nb.name,     &nb.portrait, &nb.sex, &nb.job,
                                           &nb.relation, &nb.variant,  &nb.list};
    if (i < 0x700) return (*people[i / 0x100])[i % 0x100];
    if (i == 0x700) return nb.count;
    if (i < 0x801) return nb.isNew[i - 0x701];
    if (i < 0x901) return nb.proofVariant[i - 0x801];
    if (i < 0xa01) return nb.proofList[i - 0x901];
    if (i == 0xa01) return nb.proofCount;
    std::array<uint8_t, 256>* proofs[4] = {&nb.proof2, &nb.acquisition, &nb.category, &nb.proofNew};
    if (i < 0xe02) return (*proofs[(i - 0xa02) / 0x100])[(i - 0xa02) % 0x100];
    if (i == 0xe02) return nb.correlation;
    if (i == 0xe03) return nb.relationship;
    return nb.diary[i - 0xe04];  // .. 0xecc, the counter (the span's length bounds i)
}

// The store count of what lies at span s's byte i (Interpreter::strayStores): a late member's, a timeGetTime field's,
// the resets' for the constants they store again; 0 for what no code stores after the constructor.
uint32_t storeCount(Game& g, const Span& s) {
    switch (s.kind) {
    case K::Field: return fieldAcc(g, s.field, s.index).stores;
    case K::Time: return stampOf(g, s.field)->stores();
    case K::Const: return (s.flags & kReset) ? g.interp().resets : 0u;
    default: break;
    }
    return 0;
}

uint8_t overwritten(Game& g, uint32_t o) {
    auto it = g.interp().strayStores.find(o);
    if (it == g.interp().strayStores.end()) return 0;
    const Layout& L = layout(g.volume());
    uint8_t m = 0;
    for (uint32_t k = 0; k < 4; ++k) {
        const Span* s = spanAt(L, o + k);
        if (s && storeCount(g, *s) != it->second[k]) m = static_cast<uint8_t>(m | (1u << k));
    }
    return m;
}

// A stray layer's pointer (op 9c's, SceneState::strayLayers) under I + off: the dword's I offset, or none (no stray
// there, or the DLL's own code has stored over that byte since: it holds the code's byte).
const uint32_t* strayAt(Game& g, uint32_t off) {
    auto& m = g.scene.strayLayers;
    auto it = m.upper_bound(off);
    if (it == m.begin()) return nullptr;
    --it;
    if (off >= it->first + 4) return nullptr;
    if (overwritten(g, it->first) & (1u << (off - it->first))) return nullptr;
    return &it->first;
}

// A delegate's byte (they throw their own class).
InterpByte delegated(const std::function<uint8_t()>& read) {
    InterpByte r;
    try {
        r.value = read();
        r.known = true;
    } catch (const Error& e) {
        r.why = e.what();
        r.cls = r.why.find("(C:") != std::string::npos ? 'C' : 'B';
    }
    return r;
}

// The face name's byte i (the constructor's wsprintfW(face, string), no arguments: sh 1001c137 / 1001c2e7).
InterpByte faceByte(Game& g, const Span& s, uint32_t i) {
    InterpByte r;
    r.read = true;
    r.name = s.what;
    // The text, page, horizontal and vertical ruby faces and op 62's (sh 1001c125 / 1001c2d5 / 1001c313 / 1001c34e /
    // 1001c3e1, sa 100191d1, se 10018dd1, sp 10019291; Printemps' vertical ruby face is the .rdata string its localiser
    // left, sp 100191f8).
    static const uint32_t kFaces[4][5] = {{0x104b5000, 0x104b5030, 0x104b5000, 0x10064e1c, 0x104b5000},
                                          {0x10a54000, 0x10a54030, 0x10a54000, 0x10a54030, 0x10a54000},
                                          {0x10a55000, 0x10a55000, 0x10a55000, 0x10a55000, 0x10a55000},
                                          {0x1006e2a8, 0x100702f8, 0x1006e2a8, 0x100702f8, 0x1006e2a8}};
    const Volume v = g.volume();
    const int gi = v == Volume::Printemps ? 0 : v == Volume::Ete ? 1 : v == Volume::Automne ? 2 : 3;
    const uint32_t va = kFaces[gi][s.face];
    const std::string where = at(s.at + i) + " is " + s.what;
    for (uint32_t j = 0; j < 32; ++j) {
        uint32_t c = 0;
        for (uint32_t k = 0; k < 2; ++k) {
            // The constructor ran at Initialize, before any store: the string as loaded (the older games' .add is
            // writable since, Game::readDllByteAsLoaded).
            const ByteRead br = g.readDllByteAsLoaded(va - 0x10000000u + 2 * j + k, "the face name's string",
                                                      "the constructor's wsprintfW");
            if (br.kind != ByteRead::Known) {
                r.cls = br.why.find("(C:") != std::string::npos ? 'C' : 'B';
                r.why = where + ": " + br.why;
                return r;
            }
            c |= uint32_t{br.value} << (8 * k);
        }
        if (c == '%') {
            // A directive: wsprintfW takes its argument from the caller's stack (none pushed: whatever lies there),
            // and what user32 makes of "%%" or a bad directive is the system's, not the binaries'.
            r.why = where + ", whose format holds a '%' directive (B: wsprintfW's argument is whatever the caller's "
                            "stack holds, and user32's handling of the directive is not in the binaries)";
            return r;
        }
        if (j == i / 2) {
            r.known = true;
            r.value = static_cast<uint8_t>(c >> (8 * (i % 2)));
            return r;
        }
        if (c == 0) {
            r.why = at(s.at + i) + " lies past " + s.what + "'s NUL, a byte no code stores " + kHeapB;
            return r;
        }
    }
    // No NUL in the 32 WCHARs: wsprintfW writes on past lfFaceName (up to its 1024-WCHAR limit, user32's), over the
    // fields after it, and GDI is handed a face name with no NUL in it.
    r.why = where + ", of 32 WCHARs or more (B: wsprintfW runs on past the face name, and what GDI then makes of an "
                    "unterminated face name is the system's)";
    return r;
}

}  // namespace

uint32_t interpSize(Volume volume) { return layout(volume).size; }

InterpBar interpBar(Volume volume) {
    const Layout& L = layout(volume);
    InterpBar b;
    b.count = static_cast<int>(barTables(volume).cells.size());
    for (const Span& s : L.spans) {
        if (s.kind == K::Const && (s.flags & kViaView)) {
            b.cells = s.at;
            break;
        }
    }
    b.dest = b.cells + 16u * static_cast<uint32_t>(b.count);
    b.hit = b.dest + 16u * static_cast<uint32_t>(b.count);
    return b;
}

InterpByte interpByte(Game& g, uint32_t off) {
    const Layout& L = layout(g.volume());
    InterpByte r;
    if (off >= L.size) {
        r.why = at(off) + " lies past the interpreter's block (B: the heap's memory after it)";
        return r;
    }
    if (strayAt(g, off)) {
        r.name = "a stray layer's pointer";
        r.why = at(off) + " holds the heap address of a layer op 9c made there (B: a heap address the binaries do not "
                          "settle)";
        return r;
    }
    const Span* s = spanAt(L, off);
    if (!s) {
        r.cls = 'C';
        r.why = at(off) + kNoSpanWhy;
        return r;
    }
    const uint32_t i = off - s->at;
    r.name = name(*s);
    r.read = (s->flags & kRead) != 0;
    switch (s->kind) {
    case K::Field: {
        r.read = !(s->flags & kUnread);
        r.stored = true;
        const Acc a = fieldAcc(g, s->field, s->index);
        if (a.stored == 0) {
            r.why = at(off) + " is a field only code after the constructor and the reset stores, which none has "
                              "stored yet " + std::string(kHeapB);
            return r;
        }
        r.known = true;
        r.value = static_cast<uint8_t>(a.value >> (8 * i));
        return r;
    }
    case K::Const: {
        r.stored = (s->flags & kReset) != 0;  // the reset stores it again
        auto it = g.interp().bytes.find(off);
        r.known = true;
        r.value = it != g.interp().bytes.end() ? it->second : s->bytes[i];
        return r;
    }
    case K::Freed:
        // Zero: a store of anything else stops (plan), so the dword holds the constructor's or the reset's zero.
        r.stored = true;
        r.known = true;
        return r;
    case K::Heap: {
        auto it = g.interp().bytes.find(off);
        if (it == g.interp().bytes.end()) {
            r.why = at(off) + " is a byte no code stores " + std::string(kHeapB);
            return r;
        }
        r.known = true;
        r.value = it->second;
        return r;
    }
    case K::Time: {
        r.read = !(s->flags & kUnread);
        r.stored = true;
        const Stamp& st = *stampOf(g, s->field);
        if (st.overrunMask() & (1u << i)) {
            r.known = true;
            r.value = st.overrunByte(static_cast<int>(i));
            return r;
        }
        if (st.kind() == Stamp::Kind::Zero) {
            r.known = true;
            return r;
        }
        r.why = at(off) + " is " + s->what + (st.kind() == Stamp::Kind::Time
                                                  ? ", a timeGetTime value (B: the PC's clock, which the binaries do "
                                                    "not settle; Nyanroid's is its own)"
                                                  : ", which no store has reached yet " + std::string(kHeapB));
        return r;
    }
    case K::TextPtr:
        r.read = true;
        if (!g.text.hasText) {
            r.known = true;  // the constructor's zero (sh 1001b8xx), until op 00's new, or an overrun's zeros
            return r;
        }
        r.why = at(off) + " is the line's heap copy's address (B: a heap address the binaries do not settle)";
        return r;
    case K::NamePtr:
        r.read = true;
        if (!g.text.name) {
            r.known = true;  // the constructor's zero (sh 1001b933), or the frees' zero
            return r;
        }
        r.why = at(off) + " is the speaker name's heap address (B: a heap address the binaries do not settle)";
        return r;
    case K::Face: {
        auto it = g.interp().bytes.find(off);  // an overrun's store (interpLogFont)
        if (it != g.interp().bytes.end()) {
            r.read = true;
            r.name = s->what;
            r.known = true;
            r.value = it->second;
            return r;
        }
        return faceByte(g, *s, i);
    }
    case K::RubyWord: {
        // A ruby slot dword: the builder, the window draw and the ruby reset read and store them (ops_text.cpp).
        r.read = true;
        r.stored = true;
        const TextState::RubyWord& w = g.text.rubyWords[i / 4];
        if (w.layer) {
            r.why = at(off) + " holds a ruby layer's heap address (B: a heap address the binaries do not settle)";
            return r;
        }
        r.known = true;
        r.value = static_cast<uint8_t>(static_cast<uint32_t>(w.value) >> (8 * (i % 4)));
        return r;
    }
    case K::Line: {
        r.read = true;
        if (!g.text.lineKnown) {
            r.why = at(off) + " is the current line's buffer, which no line, restore or snapshot has filled yet " +
                    std::string(kHeapB);
            return r;
        }
        r.known = true;
        r.value = g.text.lineBuffer()[i];
        return r;
    }
    case K::Names:
        r.read = true;
        r.known = true;
        r.value = g.sound.names[i];
        return r;
    case K::MapFlags:
        r.read = true;
        r.known = true;
        r.value = g.misc.notebook.mapFlags[i];
        return r;
    case K::Run: {
        // A - 8 + 4 j: slot j - 2 of the run (ops_scene.cpp layerOfRun). NULL while the slot holds no layer, else the
        // layer's heap address.
        r.read = true;
        const int k = static_cast<int>(i / 4) - 2;
        if (!runSlotHolds(g, k)) {
            r.known = true;
            return r;
        }
        r.why = at(off) + " is slot " + std::to_string(k) + "'s layer pointer in the layer run (B: a heap address the "
                          "binaries do not settle)";
        return r;
    }
    case K::ScriptPtr:
        r.read = true;
        if (i < 4 && g.interp().bufferNull) {
            r.known = true;  // the buffer's pointer, zeroed by an overrun (plan)
            return r;
        }
        r.why = at(off) + " is the script buffer's, base, pc or resume pointer (B: a heap address, which the binaries "
                          "do not settle)";
        return r;
    case K::Menu: {
        InterpByte d = delegated([&] { return choiceMenuByte(g, off); });
        d.name = "the menu's fields";
        d.read = true;
        return d;
    }
    case K::Window: {
        if (!optionWindowHolds(g, off)) {
            r.cls = 'C';
            r.why = at(off) + " lies outside the option window's run (C: Nyanroid's own check; no caller reaches it)";
            return r;
        }
        InterpByte d = delegated([&] { return optionWindowByte(g, off); });
        d.name = "the option window's fields";
        d.read = true;
        return d;
    }
    case K::Notebook:
        // NotebookState's byte (its Guess: 0 before a store, as its ops read it).
        r.read = true;
        r.known = true;
        r.value = notebookByte(g.misc.notebook, i);
        return r;
    case K::Search: {
        // Ops 5f / 64 read every byte of the reach (op 61 stores them); the fields are the search's and ops 62..64's.
        const SearchReachByte b = searchReachByte(g, static_cast<int>(i) + 0x170b);
        r.read = true;
        r.known = b.known;
        r.value = b.value;
        r.cls = b.cls;
        if (!b.known) r.why = at(off) + ": " + b.why;
        return r;
    }
    }
    r.cls = 'C';
    r.why = at(off) + kNoSpanWhy;
    return r;
}

namespace {

// One store's plan: every byte placed (or the first stop), then the actions.
struct Plan {
    std::string stop;
    std::vector<std::function<void()>> actions;
};

Plan plan(Game& g, const std::vector<std::pair<uint32_t, uint8_t>>& bytes, InterpStore how) {
    const Layout& L = layout(g.volume());
    Plan pl;
    auto stop = [&](const std::string& why) {
        if (pl.stop.empty()) pl.stop = why;
    };
    // Bytes of one member (or one stray pointer) are taken together: (span or stray offset) -> (byte i, value).
    std::map<const Span*, std::vector<std::pair<uint32_t, uint8_t>>> members;
    std::map<uint32_t, std::vector<std::pair<uint32_t, uint8_t>>> strays;
    std::vector<std::pair<uint32_t, uint8_t>> lineStores;  // the current line's bytes (index, value)
    std::map<uint32_t, std::vector<std::pair<uint32_t, uint8_t>>> rubyWords;  // ruby slot dword -> (byte, value)
    for (const auto& [off, v] : bytes) {
        if (!pl.stop.empty()) break;
        if (off >= L.size) {
            stop(at(off) + " lies past the interpreter's block (B: the heap's memory after it, which the binaries do "
                           "not settle)");
            break;
        }
        if (const uint32_t* st = strayAt(g, off)) {
            strays[*st].emplace_back(off - *st, v);
            continue;
        }
        const Span* s = spanAt(L, off);
        if (!s) {
            stop(at(off) + kNoSpanWhy);
            break;
        }
        const uint32_t i = off - s->at;
        switch (s->kind) {
        case K::Field:
        case K::TextPtr:
        case K::NamePtr:
        case K::Run: members[s].emplace_back(i, v); break;
        case K::RubyWord: rubyWords[i / 4].emplace_back(i % 4, v); break;
        case K::Const:
            // Kept (the LOGFONTs' readers take them through interpLogFont, the bar's through this view; the others are
            // read by nothing).
            pl.actions.push_back([&g, off, v] { g.interp().bytes[off] = v; });
            break;
        case K::Heap: pl.actions.push_back([&g, off, v] { g.interp().bytes[off] = v; }); break;
        case K::Freed:
            // A zero leaves the dword zero. Anything else is freed by the next reset (or the destructor at exit) as a
            // heap block: HeapFree of an address no allocation made (the CRT's free, sh 0x10052592).
            if (v != 0) {
                stop(at(off) + " is " + s->what + ", which then holds a non-zero value the next reset (or the exit) "
                               "passes to free (B: what HeapFree does with an address no allocation made is the "
                               "heap's, which the binaries do not settle)");
            }
            break;
        case K::Time: {
            // Exact: the bytes are kept (Stamp::storeOverrun) until the code's next store, and a reader that subtracts
            // the field from timeGetTime stops then (stampTime: B).
            Stamp* st = stampOf(g, s->field);
            pl.actions.push_back([st, i, v] { st->storeOverrun(static_cast<int>(i), v); });
            break;
        }
        case K::Face:
            // Kept: the face is read when a font is made from the LOGFONT (interpLogFont).
            pl.actions.push_back([&g, off, v] { g.interp().bytes[off] = v; });
            break;
        case K::Line: {
            // The buffer's byte: exact once a line, a restore or a snapshot has filled the buffer (TextState::
            // lineBuffer: currentLine is then its bytes to the first NUL, and the bytes after it are kept; the save
            // writers and the snapshot copy all 0x100). A zero in the line ends it there; a byte over its NUL joins
            // it to the bytes after. Before the buffer is filled, its other bytes are the heap's.
            if (!g.text.lineKnown) {
                stop(at(off) + " is the current line's buffer, whose other bytes are still the heap's " +
                     std::string(kHeapB));
                break;
            }
            lineStores.emplace_back(i, v);
            break;
        }
        case K::Names: pl.actions.push_back([&g, i, v] { g.sound.names[i] = v; }); break;
        case K::MapFlags: pl.actions.push_back([&g, i, v] { g.misc.notebook.mapFlags[i] = v; }); break;
        case K::ScriptPtr: {
            // The buffer, base, pc and resume dwords (menu + 0x9c..0xab: sh I+0x21e0..0x21ef, sa 0x21dc.., se
            // 0x21d8.., sp 0x1ff4..). The pc dword (menu + 0xa4: sh I+0x21e8, sa 0x21e4, se 0x21e0, sp 0x1ffc) is not
            // read by an opcode that stores into it (op 48 takes the pc on the stack, sh 100213f0, and returns pc +
            // length in EAX), and the step loop stores that return over it at once (sh 1001d8ac / 1001d8d9, sa
            // 1001a53c / 1001a569, se 1001a12c / 1001a159, sp 1001a58b / 1001a5b8): such a store leaves no trace. A
            // store over the buffer, base or resume pointer is read later by the step, a jump (base + target) or the
            // loader's free, each per the script that runs on: not traced (B).
            // The buffer's dword (menu + 0x9c: sh I+0x21e0, sa 0x21dc, se 0x21d8, sp 0x1ff4) is read only by the
            // loader, which frees it unless zero (sh 1001d694..1001d6af, sa 1001a324, se 10019f14, sp 1001a374) and
            // stores the new buffer, and by the destructor's free at exit (sh 1001caf9, sp 100199a9): zeros over all
            // four bytes leak the buffer and change nothing else (Interpreter::bufferNull).
            const uint32_t pc = L.menu + 0xa4;
            if (how == InterpStore::ByOpcode && off >= pc && off < pc + 4) break;  // the step loop's store follows
            if (i < 4) {
                members[s].emplace_back(i, v);
                break;
            }
            stop(at(off) + " is the script's base, pc or resume pointer (B: what the step, a jump or the menu then "
                           "does with it is not traced)");
            break;
        }
        case K::Menu: pl.actions.push_back([&g, off, v] { setChoiceMenuByte(g, off, v); }); break;
        case K::Window:
            if (optionWindowHolds(g, off)) {
                pl.actions.push_back([&g, off, v] { setOptionWindowByte(g, off, v); });
                break;
            }
            stop(at(off) + " lies outside the option window's run (C: Nyanroid's own check; no caller reaches it)");
            break;
        case K::Notebook:
            pl.actions.push_back([&g, i, v] { notebookByte(g.misc.notebook, i) = v; });
            break;
        case K::Search:
            // Op 61's store (ops_misc.cpp writeWindow): a field's byte, a layer pointer's (no longer the layer: its
            // next use faults or is B, pointerUsable), or a byte only op 61 stores (kept).
            pl.actions.push_back([&g, i, v] { setSearchReachByte(g, static_cast<int>(i) + 0x170b, v); });
            break;
        }
    }
    if (!pl.stop.empty()) return pl;
    if (!lineStores.empty()) {
        std::array<uint8_t, 0x100> b = g.text.lineBuffer();
        for (const auto& [i, v] : lineStores) b[i] = v;
        // No NUL left in the 0x100 bytes: every strlen of the line (the redraws, the snapshot's readers, the backlog
        // name's) runs on into the speaker name's pointer after the buffer (line + 0x100): its zero bytes end it while
        // it is null, the line then 0x100 bytes long, as currentLine holds it; a set pointer's bytes are a heap
        // address (B). (Every later store of the name comes with a new line: op 00, the restore, the snapshot's.)
        if (std::find(b.begin(), b.end(), uint8_t{0}) == b.end() && g.text.name) {
            pl.stop = at(layout(g.volume()).lineAt) +
                      " is the current line's buffer, which the store leaves with no NUL "
                      "while the speaker name's pointer after it is set (B: its strlen runs on into that heap address, "
                      "which the binaries do not settle)";
            return pl;
        }
        pl.actions.push_back([&g, b] { g.text.setLineBuffer(b); });
    }
    for (const auto& [s, list] : members) {
        if (s->kind == K::Run) {
            // A run pointer's bytes, slot by slot: zeros over a NULL slot change nothing; zeros over all four bytes of
            // a live one leave the layer allocated and unreferenced, and every reader then meets NULL, as after op 48's
            // DestroyLayer and zero (ops_scene.cpp clearRunSlot); anything else makes another address (B).
            std::map<int, std::vector<uint8_t>> slots;
            for (const auto& [i, v] : list) slots[static_cast<int>(i / 4) - 2].push_back(v);
            for (const auto& [k, vs] : slots) {
                bool zero = true;
                for (uint8_t v : vs) zero = zero && v == 0;
                const bool holds = runSlotHolds(g, k);
                if (zero && !holds) continue;
                if (zero && vs.size() == 4) {
                    pl.actions.push_back([&g, k] { clearRunSlot(g, k); });
                    continue;
                }
                stop(at(s->at + 4u * static_cast<uint32_t>(k + 2)) + " is slot " + std::to_string(k) + "'s layer "
                     "pointer in the layer run, which the store turns into another address (B: what its readers then "
                     "do with it is not settled by the binaries)");
                return pl;
            }
            continue;
        }
        if (s->kind == K::TextPtr || s->kind == K::NamePtr || s->kind == K::ScriptPtr) {
            // A pointer: the PC's next use frees or reads it. Zeros over a null pointer change nothing. Zeros over all
            // four bytes leak the block and make the pointer null: the speaker name's frees and readers test for null
            // (sh 1001a571 / 1001f1d5 / 1001f665), the same as Nyanroid's empty member; the line's copy is freed
            // unless null by op 00 / op 3f before their new copy, and passed on as it stands by the state-3 loops (sh
            // 1000ad48 / 1000ad66), which read it with no null test but the ADV loop's fast-forward branch in Hiver and
            // Automne (sh 10028bd3): ops_text.cpp lineRead, an access violation at address 0 (A); the script buffer's
            // (above). Any other store makes another address (B).
            bool zero = true;
            for (const auto& [i, v] : list) zero = zero && v == 0;
            const bool null = s->kind == K::TextPtr    ? !g.text.hasText
                              : s->kind == K::NamePtr ? !g.text.name.has_value()
                                                      : g.interp().bufferNull;
            if (zero && null) continue;
            if (zero && list.size() == 4) {
                if (s->kind == K::NamePtr) {
                    pl.actions.push_back([&g] { g.text.name.reset(); });
                } else if (s->kind == K::TextPtr) {
                    pl.actions.push_back([&g] {
                        g.text.hasText = false;
                        g.text.line.clear();
                    });
                } else {
                    pl.actions.push_back([&g] { g.interp().bufferNull = true; });
                }
                continue;
            }
            stop(at(s->at) + " is " + (s->kind == K::ScriptPtr ? std::string("the script buffer's pointer") : s->what) +
                 ", which the store turns into another address (B: what its next free or read then does is not "
                 "settled by the binaries)");
            return pl;
        }
        const Acc a = fieldAcc(g, s->field, s->index);
        uint32_t value = a.value;
        for (const auto& [i, v] : list) value = (value & ~(0xffu << (8 * i))) | (uint32_t{v} << (8 * i));
        const bool whole = list.size() >= a.width;
        if (!whole && a.stored == 0) {
            stop(at(s->at) + " is a field no code has stored yet: the store leaves its other bytes the heap's " +
                 std::string(kHeapB));
            return pl;
        }
        auto set = a.set;
        pl.actions.push_back([set, value] { set(value); });
    }
    for (const auto& [k, list] : rubyWords) {
        // A ruby slot dword: a number takes the store's bytes (exact). A layer's pointer zeroed whole is no layer (the
        // PC's layer leaks; the window draw skips a zero dword, the next builder in the slot finds zero); any other
        // store makes another address (B).
        TextState::RubyWord& w = g.text.rubyWords[k];
        if (w.layer) {
            bool zero = list.size() == 4;
            for (const auto& [i, v] : list) zero = zero && v == 0;
            if (!zero) {
                stop(at(0xc0 + 4 * k) + " holds a ruby layer's heap address, which the store changes (B: a heap "
                                        "address the binaries do not settle)");
                return pl;
            }
            pl.actions.push_back([&w] { w = TextState::RubyWord{}; });
            continue;
        }
        uint32_t value = static_cast<uint32_t>(w.value);
        for (const auto& [i, v] : list) value = (value & ~(0xffu << (8 * i))) | (uint32_t{v} << (8 * i));
        pl.actions.push_back([&w, value] { w.value = static_cast<int32_t>(value); });
    }
    for (const auto& [o, list] : strays) {
        bool zero = list.size() == 4;
        for (const auto& [i, v] : list) zero = zero && v == 0;
        if (!zero) {
            stop(at(o) + " holds the heap address of a layer op 9c made there, which the store changes (B: a heap "
                         "address the binaries do not settle)");
            return pl;
        }
        // The pointer zeroed: the layer leaks (nothing draws a stray layer, state_scene.hpp), and op 9c finds zero.
        // Op 9c made it only over known zero bytes no code reads (ops_scene.cpp spriteCgLayer): constants or bytes
        // an earlier store reached, which now hold the store's zeros.
        pl.actions.push_back([&g, o] {
            g.scene.strayLayers.erase(o);
            g.interp().strayStores.erase(o);
            for (uint32_t k = 0; k < 4; ++k) g.interp().bytes[o + k] = 0;
        });
    }
    return pl;
}

}  // namespace

std::string interpStoreStop(Game& g, uint32_t off, uint8_t value, InterpStore how) {
    return plan(g, {{off, value}}, how).stop;
}

void setInterpByte(Game& g, uint32_t off, uint8_t value, InterpStore how) {
    storeInterpBytes(g, {{off, value}}, "a store", how);
}

uint8_t readInterpByte(Game& g, uint32_t off, const std::string& what) {
    const InterpByte b = interpByte(g, off);
    if (!b.known) fail(g.where() + ": " + what + " reads " + b.why);
    return b.value;
}

uint32_t readInterpDword(Game& g, uint32_t off, const std::string& what) {
    uint32_t v = 0;
    for (uint32_t k = 0; k < 4; ++k) v |= uint32_t{readInterpByte(g, off + k, what)} << (8 * k);
    return v;
}

void storeInterpBytes(Game& g, const std::vector<std::pair<uint32_t, uint8_t>>& bytes, const std::string& what,
                      InterpStore how) {
    Plan pl = plan(g, bytes, how);
    if (!pl.stop.empty()) fail(g.where() + ": " + what + " stores into " + pl.stop);
    for (auto& a : pl.actions) a();
}

void storeInterpBytes(Game& g, uint32_t off, const std::vector<uint8_t>& bytes, const std::string& what,
                      InterpStore how) {
    std::vector<std::pair<uint32_t, uint8_t>> list;
    list.reserve(bytes.size());
    for (size_t k = 0; k < bytes.size(); ++k) list.emplace_back(off + static_cast<uint32_t>(k), bytes[k]);
    storeInterpBytes(g, list, what, how);
}

void recordStray(Game& g, uint32_t off) {
    const Layout& L = layout(g.volume());
    std::array<uint32_t, 4> c{};
    for (uint32_t k = 0; k < 4; ++k) {
        const Span* s = spanAt(L, off + k);
        c[k] = s ? storeCount(g, *s) : 0u;
    }
    g.interp().strayStores[off] = c;
}

uint8_t strayOverwritten(Game& g, uint32_t off) { return overwritten(g, off); }

uint32_t stampTime(Game& g, const Stamp& s, const std::string& what) {
    if (s.timed()) return s.value();
    const char* holds = s.overrunMask() != 0          ? "bytes an overrun stored there"
                        : s.kind() == Stamp::Kind::Zero ? "a zero (the constructor's, the reset's or the code's)"
                                                        : "the heap's bytes (no store has reached it)";
    fail(g.where() + ": " + what + " subtracts its start from timeGetTime while the field holds " + holds +
         " (B: the difference is the PC's own timeGetTime, which the binaries do not settle)");
}

FontRequest interpLogFont(Game& g, int which, FontRequest base) {
    const Layout& L = layout(g.volume());
    const uint32_t lf = L.logFont[which];
    const auto& kept = g.interp().bytes;
    auto it = kept.lower_bound(lf);
    if (it == kept.end() || it->first >= lf + 0x5c) return base;  // the constructor's bytes, as `base` has them
    static const char* kNames[5] = {"text", "page", "horizontal ruby", "vertical ruby", "op 62's"};
    const std::string what = std::string("SetFont of the ") + kNames[which] + " LOGFONT " + at(lf);
    // lfHeight (+0), lfItalic (+0x14), lfFaceName (+0x1c, 32 WCHARs); the other fields are not read.
    base.height = static_cast<int32_t>(readInterpDword(g, lf, what));
    if (readInterpByte(g, lf + 0x14, what) != 0) {
        fail(g.where() + ": " + what + " has a non-zero lfItalic, which an overrun stored there (B: CreateFontW's "
             "synthesized italic is GDI's, not in the binaries)");
    }
    std::string face;
    for (uint32_t j = 0;; ++j) {
        if (j == 32) {
            fail(g.where() + ": " + what + "'s face name holds no NUL in its 32 WCHARs (B: CreateFontW reads on past "
                 "the LOGFONT copy into D3D9Font's next fields, and what GDI makes of the longer name is the "
                 "system's)");
        }
        const uint32_t u = readInterpByte(g, lf + 0x1c + 2 * j, what) |
                           uint32_t{readInterpByte(g, lf + 0x1d + 2 * j, what)} << 8;
        if (u == 0) break;
        if (u < 0x80) {
            face += static_cast<char>(u);
        } else if (u < 0x800) {
            face += static_cast<char>(0xc0 | (u >> 6));
            face += static_cast<char>(0x80 | (u & 0x3f));
        } else {
            face += static_cast<char>(0xe0 | (u >> 12));
            face += static_cast<char>(0x80 | ((u >> 6) & 0x3f));
            face += static_cast<char>(0x80 | (u & 0x3f));
        }
    }
    base.face = face;
    return base;
}

std::string interpPointerStop(Game& g, uint32_t off) {
    const Layout& L = layout(g.volume());
    // B as soon as one byte lies past the block or is one the PC's code reads later (it then reads part of the heap
    // address), or holds a stray layer's pointer (op 9c's or op 48's DestroyLayer reads it); else C.
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t o = off + k;
        if (o >= L.size) return at(o) + " lies past the interpreter's block (B: the heap's memory after it)";
        if (strayAt(g, o)) {
            return at(o) + " (a stray layer's pointer), which op 9c's or op 48's DestroyLayer reads later (B: it then "
                           "reads a heap address the binaries do not settle)";
        }
        const InterpByte b = interpByte(g, o);
        if (b.read) {
            return at(o) + " (" + b.name + "), which its code reads later (B: it then reads a heap address the "
                           "binaries do not settle)";
        }
    }
    return at(off) + ", whose bytes no code reads later (C: Nyanroid keeps no layer's pointer there; no store reaches "
                     "such a dword: every dword a ruby layer reaches, I+0x1b0..0x4bf, holds a byte code reads)";
}

void resetInterpBytes(Game& g) {
    const Layout& L = layout(g.volume());
    ++g.interp().resets;  // (a stray layer's pointer over one of these bytes is overwritten by the zero)
    auto& m = g.interp().bytes;
    for (const Span& s : L.spans) {
        if (s.kind != K::Const || !(s.flags & kReset)) continue;
        for (uint32_t k = 0; k < s.len; ++k) m.erase(s.at + k);
    }
}

}  // namespace nyan::ig
