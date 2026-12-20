// SQBackLog (TokyoNecro_en.exe: natives registered at 0x504c20, the task object's vtable slot 9 update
// 0x508ba0, slot 15 draw 0x50c3c0, slot 16 0x50bcf0): Tokyo Necro's backlog, a stack of cards in 3D.
// Each backlog line is a card: a render target of 864 x 174 (0x513680, sizes 0x5da3e0) holding the
// box picture, its hover picture and the line's text, and beside it a face window, a render target of
// 174 x 174 (0x513570) holding the frame, the mask and the face. Both are drawn through the backlog's
// own camera (eye (0, 0, -200), looking at the origin, fov pi / 2, near 1, far 2000: init 0x506d80)
// with setCamera's depth 200 and fov 90. Cards sit on three timed splines (box position, face window
// position, alpha) keyed by a card's time: 9000 is the front of the stack, each older line 1000 less;
// 0 and 10000 are the ends, where cards fade out. Scrolling moves every card's time (the per-frame
// step 0x50a730) and adds or drops cards at the ends (0x50efe0 newer, 0x50fab0 older).
//
// Nyanroid makes the cards' pieces as the engine's own objects (SQSprite, SQSpriteRenderTarget,
// SQSpriteMask, SQText, SQCamera, SQShadeMask instances made and driven through their natives on a
// thread of the VM), as the exe calls the same CSprite / CText methods (vtable slots in the comments);
// they draw at the backlog's priority, in the exe's order. Their calls are not counted with the
// scripts' (NYAN_DIESEL_COUNT_NATIVES).

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <memory>

#include "natives.hpp"
#include "nyan/diesel/spline.hpp"

namespace nyan::diesel {

namespace {

using V3 = std::array<float, 3>;

// The constants the exe reads (TokyoNecro_en.exe .rdata).
constexpr float kFront = 9000.0f;     // 0x5b2df0
constexpr float kEnd = 10000.0f;      // 0x5b2df4
constexpr float kStep = 1000.0f;      // 0x5b2dec
constexpr float kSpeedScale = 150.0f; // 0x5b2dc4 (and -150 at 0x5b2e20)
constexpr float kFrameMs = 16.6667f;  // 0x5b2d90
constexpr float kBounce = 800.0f;     // 0x5b2de8 / 0x5b2e24
constexpr V3 kBoxBase{298.0f, 473.0f, 0.0f};  // 0x5e00e0 (set by 0x401450)
constexpr V3 kFwBase{128.0f, 473.0f, 0.0f};   // 0x5e00ec (set by 0x401490)
constexpr int kBoxW = 864, kBoxH = 174;       // 0x5da3e0 / 0x5da3e4
constexpr int kFwSize = 174;                  // 0x5da3e8 / 0x5da3ec

SQInteger pushInt(HSQUIRRELVM v, SQInteger i) {
    sq_pushinteger(v, i);
    return 1;
}
SQInteger pushBool(HSQUIRRELVM v, bool b) { return pushInt(v, b ? 1 : 0); }
int argI(HSQUIRRELVM v, SQInteger i) { return static_cast<int>(argInt(v, i)); }

// 0x426990: ((c - d) / c)^2 (a - b) + b.
float easeIn(float a, float b, float c, float d) {
    float t = (c - d) / c;
    return t * t * (a - b) + b;
}

// One of the internal objects: a script instance of an engine class, held by the backlog.
struct Piece {
    HSQOBJECT obj{};
    bool valid = false;
    std::string cls, name;
};

// Calls into the engine classes' natives on a thread of the VM (the scripts' VM may be suspended
// when the backlog updates).
class Pieces {
public:
    explicit Pieces(ScriptHost::Impl& h) : h_(h) {
        t_ = sq_newthread(h.vm, 256);
        sq_resetobject(&thread_);
        sq_getstackobj(h.vm, -1, &thread_);
        sq_addref(h.vm, &thread_);
        sq_pop(h.vm, 1);
        sq_setforeignptr(t_, &h);
    }
    ~Pieces() { sq_release(h_.vm, &thread_); }

    Piece make(const char* cls, const std::string& name) {
        Piece p;
        p.cls = cls, p.name = name;
        auto it = h_.classes.find(cls);
        if (it == h_.classes.end()) return p;
        HSQUIRRELVM current = h_.current;
        SQInteger top = sq_gettop(t_);
        sq_pushobject(t_, it->second.object);
        sq_pushroottable(t_);
        sq_pushstring(t_, name.c_str(), static_cast<SQInteger>(name.size()));
        if (SQ_SUCCEEDED(sq_call(t_, 2, SQTrue, SQFalse))) {
            sq_getstackobj(t_, -1, &p.obj);
            sq_addref(t_, &p.obj);
            p.valid = true;
        }
        sq_settop(t_, top);
        h_.current = current;
        return p;
    }
    void release(Piece& p) {
        if (!p.valid) return;
        sq_release(t_, &p.obj);
        p.valid = false;
    }
    // The native object behind a piece.
    template <typename T>
    T* native(const Piece& p) {
        if (!p.valid) return nullptr;
        SQUserPointer up = nullptr;
        sq_pushobject(t_, p.obj);
        bool ok = SQ_SUCCEEDED(sq_getinstanceup(t_, -1, &up, nullptr));
        sq_pop(t_, 1);
        return ok && up ? dynamic_cast<T*>(static_cast<NativeObject*>(up)) : nullptr;
    }
    // method(args...) on the piece; its answer as an int (0 if none).
    template <typename... A>
    SQInteger call(const Piece& p, const char* method, A... args) {
        return static_cast<SQInteger>(callAny(p, method, args...));
    }
    // The same, answering a float.
    template <typename... A>
    float callF(const Piece& p, const char* method, A... args) {
        return static_cast<float>(callAny(p, method, args...));
    }
    // A method answering through SQMATH_RET_1..4 (getCharacterRect): its four values. The exe calls
    // the C++ method, which leaves the scripts' SQMATH_RET_* alone; so are they here.
    template <typename... A>
    std::array<float, 4> call4(const Piece& p, const char* method, A... args) {
        constexpr int k = ScriptHost::Impl::kMathRet;
        std::array<float, ScriptHost::Impl::kMathVars> saved{};
        std::copy(std::begin(h_.mathVars), std::end(h_.mathVars), saved.begin());
        callAny(p, method, args...);
        std::array<float, 4> r{h_.mathVars[k], h_.mathVars[k + 1], h_.mathVars[k + 2], h_.mathVars[k + 3]};
        std::copy(saved.begin(), saved.end(), std::begin(h_.mathVars));
        return r;
    }

    // The call. A method the piece's own class does not register (SQSpriteRenderTarget's and
    // SQSpriteMask's classes bind no isOver, isDown or setClickable: script_host.cpp) is SQSprite's:
    // the exe calls the CSprite's vtable (+0x84, +0x88, +0x168), whose code SQSprite's natives run.
    template <typename... A>
    double callAny(const Piece& p, const char* method, A... args) {
        if (!p.valid) return 0.0;
        HSQUIRRELVM current = h_.current;
        SQInteger top = sq_gettop(t_);
        double result = 0.0;
        sq_pushobject(t_, p.obj);
        sq_pushstring(t_, method, -1);
        bool found = SQ_SUCCEEDED(sq_get(t_, -2));
        if (!found && p.cls != "SQSprite") {
            auto it = h_.classes.find("SQSprite");
            if (it != h_.classes.end()) {
                sq_settop(t_, top);
                sq_pushobject(t_, it->second.object);
                sq_pushstring(t_, method, -1);
                found = SQ_SUCCEEDED(sq_get(t_, -2));
            }
        }
        if (found) {
            sq_pushobject(t_, p.obj);
            (push(args), ...);
            if (SQ_SUCCEEDED(sq_call(t_, 1 + static_cast<SQInteger>(sizeof...(args)), SQTrue, SQFalse))) {
                if (sq_gettype(t_, -1) == OT_INTEGER) {
                    SQInteger i = 0;
                    sq_getinteger(t_, -1, &i);
                    result = static_cast<double>(i);
                } else if (sq_gettype(t_, -1) == OT_FLOAT) {
                    SQFloat f = 0;
                    sq_getfloat(t_, -1, &f);
                    result = f;
                } else if (sq_gettype(t_, -1) == OT_BOOL) {
                    SQBool b = SQFalse;
                    sq_getbool(t_, -1, &b);
                    result = b ? 1.0 : 0.0;
                }
            }
            if (h_.countNatives) {
                for (const std::string& name : {p.cls + "." + method, std::string("SQSprite.") + method}) {
                    auto it = h_.nativeCalls.find(name);
                    if (it != h_.nativeCalls.end()) {
                        if (--it->second == 0) h_.nativeCalls.erase(it);
                        break;
                    }
                }
            }
        }
        sq_settop(t_, top);
        h_.current = current;
        return result;
    }
    HSQUIRRELVM vm() const { return t_; }

private:
    void push(int i) { sq_pushinteger(t_, i); }
    void push(float f) { sq_pushfloat(t_, f); }
    void push(double f) { sq_pushfloat(t_, static_cast<SQFloat>(f)); }
    void push(const char* s) { sq_pushstring(t_, s, -1); }
    void push(const std::string& s) { sq_pushstring(t_, s.c_str(), static_cast<SQInteger>(s.size())); }
    ScriptHost::Impl& h_;
    HSQUIRRELVM t_ = nullptr;
    HSQOBJECT thread_{};
};

// A tip of a card (0x5c bytes, copied in by 0x51b720): one of the words of the line's item 5 found
// in its text, the rectangles its characters cover (one a row) and the characters.
struct Tip {
    int32_t over = 0, overWas = 0;              // +0x00 / +0x04
    std::string name;                           // +0x08: the word (getClickedTips)
    std::vector<std::array<float, 4>> rects;    // +0x20: x, y, w, h in the text's own place
    std::vector<int32_t> chars;                 // +0x34: the characters' indices
};

// A backlog line's card (operator new(0x1a4), constructor 0x5047f0).
struct Entry {
    int32_t active = 0;      // +0x00: the line exists (its index >= 0)
    int32_t wasActive = 0;   // +0x04
    int32_t dirty = 1;       // +0x08: its render targets are drawn again
    std::string fw8;         // +0x44: the line's item 8 (the message window's face, if any)
    std::string face;        // +0x5c: item 6 (the backlog's face picture)
    std::string facePath;    // +0x74: the face picture's path, set when it loads (its sprite +0x8c)
    int32_t index = 0;       // +0x148: the line it stands for (a far jump relabels it)
    int32_t real = 0;        // +0x14c: the line it shows
    int32_t remove = 0;      // +0x150: past an end, dropped after the update
    std::string voice;       // +0x154: item 3 between the exe's voice folder and extension ("null": none)
    int32_t hasVoice = 0;    // +0x164
    float weight = 1.0f;     // +0x16c: 1, or 0.3 for cards a far jump adds
    float time = 0.0f;       // +0x170
    int32_t over = 0, overWas = 0;      // +0x174 / +0x178: the box under the pointer
    int32_t fwOver = 0, fwOverWas = 0;  // +0x17c / +0x180: the face window under the pointer
    int32_t voiceOn = 0, voiceOnWas = 0;  // +0x184 / +0x188: its voice is the one playing
    int32_t tipsOver = 0;               // +0x18c: a tip's hover changed this frame
    std::vector<Tip> tips;              // +0x190
    Piece box, boxImage, boxOver, text;  // +0xcc (target), +0xa8, +200, +0xac
    Piece fw, frame, mask, faceSprite;   // +0xd0 (target), +0x24, +0x40, +0x8c
    // With a voice: the face window's veils (174 x 174 colour sprites, white and black, shown at
    // half alpha) and the play / stop icons (+0xf0, +0x10c, +0x128, +0x144).
    Piece white, black, play, stop;
};

// The names the exe builds its cards' pictures, voices and fonts from: strings in TokyoNecro_en.exe's
// .rdata, at the addresses its code pushes. Nyanroid reads them out of the exe (none are written
// here); "" when the exe is another or the address holds nothing.
struct ExeNames {
    std::string textFont;    // 0x5b0224 (init 0x5074bb, 0x50f4a3 / 0x50ff89 / 0x51067a): CText +0x88
    std::string rubyFont;    // 0x5b0230 (0x50752d, 0x50f524 / 0x50fffb / 0x5106c7): +0x8c
    std::string box;         // 0x5b0250 (0x5114f1): the box's atlas part, "%d%s" (type, eco)
    std::string boxOver;     // 0x5b0260 (0x511590): its hover part, the same
    std::string face;        // 0x5b0274 (0x511798): the face picture's path, "%s" (item 6)
    std::string frame;       // 0x5b0288 (0x5118c8): the face window's frame part, "%d" (type)
    std::string frameMask;   // 0x5b0294 (0x51193c): its mask part, the same
    std::string shadeShape;  // 0x5b023c (init 0x507d16): the shade mask's shape part, the same
    std::string voiceDir;    // 0x5b0214 (0x5072b7, ...): before item 3
    std::string voiceExt;    // 0x5b021c (0x507343, ...): after it
    std::string play;        // 0x5b02c8 (0x511cb9): the play icon's atlas part
    std::string stop;        // 0x5b02d4 (0x511d83): the stop icon's

    static ExeNames read(const ScriptHost::Impl& h) {
        ExeNames n;
        if (h.exe != NativeExe::TokyoNecro) return n;
        const ExeInfo& x = h.game.exe;
        n.textFont = x.asciiAt(0x5b0224), n.rubyFont = x.asciiAt(0x5b0230);
        n.box = x.asciiAt(0x5b0250), n.boxOver = x.asciiAt(0x5b0260), n.face = x.asciiAt(0x5b0274);
        n.frame = x.asciiAt(0x5b0288), n.frameMask = x.asciiAt(0x5b0294), n.shadeShape = x.asciiAt(0x5b023c);
        n.voiceDir = x.asciiAt(0x5b0214), n.voiceExt = x.asciiAt(0x5b021c);
        n.play = x.asciiAt(0x5b02c8), n.stop = x.asciiAt(0x5b02d4);
        return n;
    }
};

// One of the exe's sprintf formats filled in: each %d takes `d`, each %s `s` (the formats above hold
// only those; anything else after a '%' is kept as written). "" for an empty format.
std::string fill(const std::string& fmt, int d, const std::string& s = {}) {
    std::string out;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == '%' && i + 1 < fmt.size()) {
            const char c = fmt[i + 1];
            if (c == 'd') { out += std::to_string(d); ++i; continue; }
            if (c == 's') { out += s; ++i; continue; }
            if (c == '%') { out += '%'; ++i; continue; }
        }
        out += fmt[i];
    }
    return out;
}

// The text of a card as the build (0x510f50) reads it to find its tips: the characters the text
// lays out, each byte with the index of the character it starts (-1 for a UTF-8 sequence's later
// bytes and for spaces, which count as characters but take no colour). Not kept: CR, LF and tab,
// tags (<...>), and in a ruby (#...#) the '#'s, the braces and the ruby text between them. A byte
// whose top bits say it leads a sequence takes that many bytes with it (0xfe / 0xff lead none).
struct PlainText {
    std::string text;
    std::vector<int32_t> index;
};
PlainText plainText(const std::string& s) {
    PlainText out;
    int32_t count = 0;   // local_1e8
    int pending = 0;     // local_200: the sequence's bytes still to come
    bool inRuby = false, inBraces = false;  // local_1fc, local_1ec
    auto keep = [&](char c, int32_t idx) {
        out.text += c;
        out.index.push_back(idx);
    };
    for (size_t i = 0; i < s.size(); ++i) {
        const uint8_t b = static_cast<uint8_t>(s[i]);
        if (pending > 0) {
            --pending;
            if (!inBraces) keep(s[i], -1);
            continue;
        }
        const uint8_t n = static_cast<uint8_t>(~b);
        int len = 0;
        if ((n & 0xc0) == 0) {
            len = (n & 0x20) ? 2 : (n & 0x10) ? 3 : (n & 0x08) ? 4 : (n & 0x04) ? 5 : (n & 0x02) ? 6 : 0;
        }
        if (len > 0) {
            pending = len - 1;
            if (!inBraces) keep(s[i], count++);
            continue;
        }
        if (b == '\r' || b == '\n' || b == '\t') continue;
        if (b == ' ') {
            ++count;
            keep(s[i], -1);
            continue;
        }
        if (b == '#') {
            inRuby = !inRuby;  // the exe pushes and pops it on a stack, throwing on a mismatch
            if (!inRuby) inBraces = false;
            continue;
        }
        if (!inRuby) {
            if (b == '<') {
                while (++i < s.size() && s[i] != '>') {}
                continue;
            }
        } else if (b == '{') {
            inBraces = true;
            continue;
        } else if (b == '}') {
            inBraces = false;
            continue;
        }
        if (!inBraces) keep(s[i], count++);
    }
    return out;
}

struct AtlasPart {
    std::string path;  // the atlas picture, beside the CSV
    int x = 0, y = 0, w = 0, h = 0;
};

struct BackLogObject final : NativeObject, FrameTask {
    ScriptHost::Impl* host;
    ExeNames names;
    std::unique_ptr<Pieces> pieces;
    uint32_t serial = 0;
    // Task flags (vtable thunks 0x51f918 ..).
    int32_t priority = 0, erase = 0, lock = 0, disused = 0, hidable = 0;
    // The setters (0x5068b0 ..).
    int32_t typingType = 0;              // +0x370
    std::deque<Entry> entries;           // +0x374 (front: the oldest card)
    HSQOBJECT backlog{};                 // +0x408: init's array of lines
    bool hasBacklog = false;
    int32_t count = 0;                   // +0x410: its length
    int32_t textW = 0, textH = 0;        // +0x414 / +0x418
    int32_t pitchFull = 0, pitchHalf = 0;  // +0x41c / +0x420
    int32_t rowSpace = 0, rubyOffset = 0;  // +0x424 / +0x428
    float boxX = 0.0f, boxY = 0.0f;      // +0x42c / +0x430
    float textX = 0.0f, textY = 0.0f;    // +0x438 / +0x43c
    float maskX = 0.0f, maskY = 0.0f;    // +0x444 / +0x448
    float maskOffX = 0.0f, maskOffY = 0.0f;  // +0x450 / +0x454: mask base - box base (init)
    float faceX = 0.0f, faceY = 0.0f;    // +0x45c / +0x460
    float fwX = 0.0f, fwY = 0.0f;        // +0x468 / +0x46c
    Piece camera;                        // +0x480
    float speed = 0.0f;                  // +0x494: the scroll's speed (its distance / 150, clamped)
    int32_t scrollTime = 0, scrollCurve = 0;  // +0x498 / +0x49c
    TimedSpline boxLine, fwLine, alphaLine;   // +0x4a0, +0x500, +0x560 (points +0x4e8, +0x548, +0x5a8)
    int32_t direction = 0;               // +0x5b8: seek went against the running scroll
    int32_t target = 0;                  // +0x5bc: the line the stack scrolls to
    float distance = 0.0f;               // +0x5c0: the time left to scroll
    float moving = 1.0f;                 // +0x5c4: an entrance or exit runs (no scrolling)
    float clearing = 0.0f;               // +0x5c8: clearToOld / clearToNew ran
    int32_t voiceLayer = 0;              // +0x5cc
    float voicePower = 0.0f;             // +0x5d0
    int32_t farJump = 0;                 // +0x5d4: frames a far jump's cards are added faint
    std::deque<int32_t> visible;         // +0x5dc: the lines in view (back: the target)
    Piece shade, shadeShape;             // +0x5f0 (CSpriteShadeMask), +0x5f4 (its mask's shape)
    std::string ownFw;                   // +0x5f8
    float textFade = 0.0f;               // +0x610
    float typingTimer = 0.0f, typingSpeed = 0.0f;  // +0x614 / +0x618
    float minTyping = 0.0f, maxTyping = 0.0f;      // +0x61c / +0x620 (ms in, seconds kept)
    int32_t clickedIndex = -1;           // +0x624
    V3 tipsColor{}, tipsColorOver{};     // +0x628 / +0x638
    std::string clickedTips;             // +0x648 (isClickedTips asks its length, +0x658)
    // The first text colour (+0x660, a three-part tween: from +0x66c, to +0x678, now +0x684,
    // running +0x6a0): stepped once startMoveFirst ran (+0x6ac), the step's answer kept (+0x6b0).
    Tween firstColor{3, 1.0f, 1.0f, 1.0f};
    int32_t firstColorRuns = 0;          // +0x6ac
    int32_t firstColorStepped = 0;       // +0x6b0
    // The voice a face-window click plays (+0x3fc), the one it replaced, fading out (+0x400), the
    // line it belongs to (+0x3f8; -1 none) and its progress, 0 to 1 over its length (+0x3cc).
    Piece voice, voiceOld;
    int32_t playing = -1;
    Tween voiceProgress{1, 0.0f};
    int32_t scrolledNum = 0;             // +0x6b4
    int32_t pointerFree = 0;             // +0x6b8: the pointer is in the backlog's area
    float overshoot = 0.0f;              // +0x6d0: added to every card's time (the bounce at the ends)
    float bounce = 0.0f, bounceSpeed = 0.0f;  // +0x6d4 / +0x6d8
    int32_t scrollBar = 0;               // +0x6f0
    std::map<std::string, AtlasPart> atlas;  // loadAtlasTextureCSV's map
    std::string surface;                 // +0x72c
    int32_t stop = 0;                    // +0x730
    int32_t eco = 0;                     // +0x734
    std::string firstText;               // +0x748
    int32_t firstDiffers = 0;            // +0x750
    std::vector<std::array<int, 4>> ignoreRects;
    bool orderDirty = true;

    BackLogObject(ScriptHost::Impl* h, std::string name) : host(h), names(ExeNames::read(*h)) {
        taskName = std::move(name);
        created = h->clock.milliTime;
        host->addTask(this);
        sq_resetobject(&backlog);
    }
    ~BackLogObject() override {
        host->removeTask(this);
        if (pieces) {
            for (auto& e : entries) releaseEntry(e);
            pieces->release(voice);
            pieces->release(voiceOld);
            pieces->release(shadeShape);
            pieces->release(shade);
            pieces->release(camera);
        }
        if (hasBacklog) sq_release(host->vm, &backlog);
    }

    Pieces& p() {
        if (!pieces) pieces = std::make_unique<Pieces>(*host);
        return *pieces;
    }
    std::string pieceName(const char* what) { return taskName + "#" + what + std::to_string(++serial); }

    void update(ScriptHost::Impl& h) override;

    // --- The lines -------------------------------------------------------------------------------
    // Item k of line i (a string; "" otherwise) and its int.
    bool item(int32_t i, int k, std::string* s, int* n) {
        if (!hasBacklog) return false;
        HSQUIRRELVM t = p().vm();
        SQInteger top = sq_gettop(t);
        bool ok = false;
        sq_pushobject(t, backlog);
        sq_pushinteger(t, i);
        if (SQ_SUCCEEDED(sq_get(t, -2))) {
            sq_pushinteger(t, k);
            if (SQ_SUCCEEDED(sq_get(t, -2))) {
                ok = true;
                SQObjectType ty = sq_gettype(t, -1);
                if (s) {
                    const SQChar* str = nullptr;
                    *s = ty == OT_STRING && SQ_SUCCEEDED(sq_getstring(t, -1, &str)) && str ? str : "";
                    if (ty != OT_STRING) ok = false;
                }
                if (n) {
                    SQInteger iv = 0;
                    SQFloat fv = 0;
                    if (ty == OT_INTEGER) sq_getinteger(t, -1, &iv);
                    else if (ty == OT_FLOAT) sq_getfloat(t, -1, &fv), iv = static_cast<SQInteger>(fv);
                    *n = static_cast<int>(iv);
                }
            }
        }
        sq_settop(t, top);
        return ok;
    }
    SQInteger itemSize(int32_t i) {
        if (!hasBacklog) return 0;
        HSQUIRRELVM t = p().vm();
        SQInteger top = sq_gettop(t), n = 0;
        sq_pushobject(t, backlog);
        sq_pushinteger(t, i);
        if (SQ_SUCCEEDED(sq_get(t, -2))) n = sq_getsize(t, -1);
        sq_settop(t, top);
        return n;
    }

    // An atlas part as a sprite (0x512f80: the CSV's picture, the part's rectangle) or a mask
    // (0x5131c0: a CSpriteMask of it); invalid if the name is not in the CSV.
    Piece atlasPiece(const char* cls, const std::string& name) {
        auto it = atlas.find(name);
        if (it == atlas.end()) return {};
        Piece s = p().make(cls, pieceName("a"));
        const AtlasPart& a = it->second;
        p().call(s, "create", a.path, a.x, a.y, a.w, a.h);
        return s;
    }

    void releaseEntry(Entry& e) {
        for (Piece* q : {&e.text, &e.boxOver, &e.boxImage, &e.faceSprite, &e.mask, &e.frame, &e.white, &e.black, &e.play,
                         &e.stop, &e.box, &e.fw})
            p().release(*q);
        orderDirty = true;
    }
    // Something on the card changed: its targets are drawn again (+0x08; Nyanroid: their capture).
    void markDirty(Entry& e) {
        e.dirty = 1;
        for (Piece* q : {&e.box, &e.fw}) p().call(*q, "setCapture", 1);
    }

    // The card's text (0x43c2a0: CTextEnglish for type 1, CTextVertical for 2, else CText) and its
    // settings, as init / 0x50efe0 / 0x50fab0 / 0x510540 make it.
    void makeText(Entry& e) {
        e.text = p().make("SQText", pieceName("t"));
        p().call(e.text, "initialize", typingType);
        p().call(e.text, "setFont", names.textFont);      // +0x88
        p().call(e.text, "setRubyFont", names.rubyFont);  // +0x8c
        p().call(e.text, "setRubyOffset", rubyOffset);  // +0x84
        p().call(e.text, "setRowSpace", rowSpace);      // +0x80
        p().call(e.text, "setPitchSpace", pitchFull, pitchHalf);  // +0x7c
        p().call(e.text, "setField", textW, textH, 0);  // +0x78
        p().call(e.text, "setSurface", e.box.name);     // +0x30: into the card
        p().call(e.text, "setShadow", 0, 0, 0.0f, 1.0f);  // +0x90
        p().call(e.text, "setTextureFiltering", 1);     // +0x15c
    }

    // A card's box target with the backlog's camera (depth 200, fov 90).
    Piece makeTarget(int w, int h) {
        Piece t = p().make("SQSpriteRenderTarget", pieceName("rt"));
        p().call(t, "create", w, h, 0);
        p().call(t, "setBlendMode", 1);  // +0xa8
        p().call(t, "setCamera", camera.name, 200.0f, 90.0f);  // +0x1dc
        p().call(t, "setClickable", 1, 0);  // +0x168 (slot 16 sets it on drawing)
        if (!surface.empty()) p().call(t, "setSurface", surface);
        return t;
    }

    // Fills a card from its line (0x510f50).
    void build(Entry& e) {
        int32_t i = e.real;
        // The text: placed at the text base within the box, typing settings, then the line.
        p().call(e.text, "move", textX - boxX, textY - boxY, 0, 0);  // +0xcc
        p().call(e.text, "setMinTypingTime", minTyping);  // +0x98
        p().call(e.text, "setMaxTypingTime", maxTyping);  // +0x9c
        p().call(e.text, "setTypingSpeed", typingSpeed);  // +0x94
        std::string line;
        item(i, 0, &line, nullptr);
        p().call(e.text, "create", line);  // +0x5c
        if (e.real == count - 1) p().call(e.text, "setTypingTimer", typingTimer);  // +500
        else p().call(e.text, "pushAll");  // +0x74
        e.wasActive = 1;
        markDirty(e);
        // The old pieces go (all but the targets and the text).
        for (Piece* q : {&e.boxImage, &e.boxOver, &e.faceSprite, &e.mask, &e.frame, &e.white, &e.black, &e.play, &e.stop})
            p().release(*q);
        p().release(e.fw);
        e.face.clear(), e.fw8.clear(), e.facePath.clear(), e.tips.clear();
        // The voice (item 3; "null": none), which the face window's icons need.
        std::string voice;
        item(i, 3, &voice, nullptr);
        e.voice.clear();
        if (!voice.empty() && voice != "null") e.voice = names.voiceDir + voice + names.voiceExt;
        e.hasVoice = e.voice.empty() ? 0 : 1;
        int boxType = 0;
        item(i, 7, nullptr, &boxType);
        const char* suffix = eco ? "_eco" : "";
        e.boxImage = atlasPiece("SQSprite", fill(names.box, boxType, suffix));
        if (e.boxImage.valid) {
            p().call(e.boxImage, "setSurface", e.box.name);  // +0x30
            p().call(e.boxImage, "setBlendMode", 0);
        }
        e.boxOver = atlasPiece("SQSprite", fill(names.boxOver, boxType, suffix));
        if (e.boxOver.valid) {
            p().call(e.boxOver, "setSurface", e.box.name);
            p().call(e.boxOver, "setBlendMode", 0);
            if (!eco) p().call(e.boxOver, "move", maskOffX, maskOffY, 0, 0);
            shown(e.boxOver, false);  // +0x94(0)
        }
        if (itemSize(i) > 8) item(i, 8, &e.fw8, nullptr);
        item(i, 6, &e.face, nullptr);
        // The face window, if the face picture loads (0x513400).
        std::string facePath = fill(names.face, 0, e.face);
        int tw = 0, th = 0;
        if (!e.face.empty() && host->textureSize(facePath, tw, th)) {
            e.fw = makeTarget(kFwSize, kFwSize);
            e.faceSprite = p().make("SQSprite", pieceName("f"));
            p().call(e.faceSprite, "create", facePath, -1, -1, -1, -1);
            p().call(e.faceSprite, "move", faceX - fwX, faceY - fwY, 0, 0);  // +0xd8
            p().call(e.faceSprite, "setSurface", e.fw.name);
            p().call(e.faceSprite, "setBlendMode", 1);
            e.frame = atlasPiece("SQSprite", fill(names.frame, boxType));
            if (e.frame.valid) {
                p().call(e.frame, "setBlendMode", 1);
                p().call(e.frame, "setSurface", e.fw.name);
            }
            e.facePath = facePath;
            e.mask = atlasPiece("SQSpriteMask", fill(names.frameMask, boxType));
            if (e.mask.valid) {
                p().call(e.faceSprite, "setMask", e.mask.name);  // +0xb0
                p().call(e.mask, "setSurface", e.fw.name);
                p().call(e.mask, "move", faceX - fwX, faceY - fwY, 0, 0);
            }
            if (e.hasVoice) {
                // The veils (0x43be00: a colour sprite of the face window's size, white 0xffffffff
                // and black 0xff000000), in the window, blend 1, masked as the face, at the face's
                // place, unseen; the play and stop icons (atlas parts) centred in the window.
                for (auto [q, c] : {std::pair{&e.white, 1.0f}, std::pair{&e.black, 0.0f}}) {
                    *q = p().make("SQSprite", pieceName("v"));
                    p().call(*q, "createColor", kFwSize, kFwSize, c, c, c);
                    p().call(*q, "setSurface", e.fw.name);  // +0x30
                    p().call(*q, "setBlendMode", 1);        // +0xa8
                    if (e.mask.valid) p().call(*q, "setMask", e.mask.name);  // +0xb0
                    p().call(*q, "move", faceX - fwX, faceY - fwY, 0, 0);  // +0xd8
                    p().call(*q, "fade", 0.0f, 0, 0);       // +0xd0
                }
                for (auto [q, name] : {std::pair{&e.play, &names.play}, std::pair{&e.stop, &names.stop}}) {
                    *q = atlasPiece("SQSprite", *name);  // 0x512f80
                    if (!q->valid) continue;
                    p().call(*q, "setSurface", e.fw.name);
                    p().call(*q, "setBlendMode", 1);
                    p().call(*q, "fade", 0.0f, 0, 0);
                    auto size = p().call4(*q, "getSize");  // +0x16c: ints
                    int w = static_cast<int>(size[0]), hh = static_cast<int>(size[1]);
                    p().call(*q, "move", static_cast<float>((kFwSize - w) / 2), static_cast<float>((kFwSize - hh) / 2), 0, 0);
                }
            }
        }
        buildTips(e);
        orderDirty = true;
    }

    // The card's tips (the end of 0x510f50): item 5 split at '|' (a last empty piece dropped), each
    // word found in the text's characters (the first place), its characters coloured in the tips
    // colour (setCharacterColor, +0x128) and the rectangles they cover (getCharacterRect, +0xb4)
    // joined a row at a time (a character on the row before's y widens it; another y starts one).
    void buildTips(Entry& e) {
        std::string list;
        if (!item(e.real, 5, &list, nullptr) || list.empty()) return;
        std::vector<std::string> words;
        size_t from = 0;
        for (size_t k = 0; k < list.size(); ++k) {
            if (list[k] == '|') words.push_back(list.substr(from, k - from)), from = k + 1;
        }
        if (from != list.size()) words.push_back(list.substr(from));
        std::string created;
        {
            // The text the card was created with (+0xac: CText +0x7c).
            item(e.real, 0, &created, nullptr);
        }
        PlainText plain = plainText(created);
        for (const auto& w : words) {
            Tip tip;
            tip.name = w;
            std::array<float, 4> cur{};  // x, y, w, h
            bool first = true;
            size_t at = plain.text.find(w);
            if (at != std::string::npos) {
                for (size_t b = at; b < at + w.size() && b < plain.index.size(); ++b) {
                    int32_t ch = plain.index[b];
                    if (ch < 0) continue;
                    p().call(e.text, "setCharacterColor", ch, -1, tipsColor[0], tipsColor[1], tipsColor[2], 0, 0);
                    tip.chars.push_back(ch);
                    auto r = p().call4(e.text, "getCharacterRect", ch);
                    if (first) {
                        cur = r;
                    } else if (r[1] == cur[1]) {
                        float right = std::max(cur[0] + cur[2], r[0] + r[2]);
                        float bottom = std::max(cur[1] + cur[3], r[1] + r[3]);
                        cur[0] = std::min(cur[0], r[0]), cur[1] = std::min(cur[1], r[1]);
                        cur[2] = right - cur[0], cur[3] = bottom - cur[1];
                    } else {
                        tip.rects.push_back(cur);
                        cur = r;
                    }
                    first = false;
                }
            }
            tip.rects.push_back(cur);  // the last row (a word not found: an empty one)
            e.tips.push_back(std::move(tip));
        }
    }

    // +0x94 on the hover picture: CSprite's 0x420f00 sets +0xa8, which the draw (0x41f630) and the
    // hit test (0x41fdb0) skip it for when 0 (constructors set 1): the erase flag here.
    void shown(const Piece& s, bool on) { p().call(s, "setErase", on ? 0 : 1); }

    // A new card for line i: at the back (newer, 0x50efe0) or the front (older, 0x50fab0).
    void addEntry(int32_t i, bool faint, bool newer) {
        float t = 0.0f;
        if (!entries.empty()) t = newer ? entries.back().time + kStep : entries.front().time - kStep;
        else if (newer) t = kEnd;
        Entry fresh;
        if (newer) entries.push_back(std::move(fresh));
        else entries.push_front(std::move(fresh));
        Entry& e = newer ? entries.back() : entries.front();
        e.index = e.real = i;
        e.active = i >= 0 ? 1 : 0;
        e.time = t;
        e.weight = faint ? 0.3f : 1.0f;  // 0x5b2cd8 / 0x5b2d18
        if (i >= 0 && i < count) {
            e.box = makeTarget(kBoxW, kBoxH);
            makeText(e);
            build(e);
        }
        orderDirty = true;
    }

    // The message window shows this face itself (init 0x507f9d, startMoveFirst 0x50ce4f,
    // endMoveFirst 0x50deeb): the face picture's path holds the own face window's name (a find,
    // 0x4093e0; an empty name is found at 0) or the line's item 8 differs from its face (item 6).
    bool fwHidden(const Entry& e) const {
        return e.facePath.find(ownFw) != std::string::npos || e.fw8 != e.face;
    }

    // --- Drawing order ---------------------------------------------------------------------------
    // The pieces at the backlog's priority in the exe's draw order (0x50c3c0): the shade mask and its
    // shape, then each card from the oldest: the box target and what it holds, the face window and
    // what it holds.
    std::vector<Drawable*> drawOrder() {
        std::vector<Drawable*> out;
        auto add = [&](const Piece& q) {
            if (auto* d = p().native<Drawable>(q)) out.push_back(d);
        };
        add(shade), add(shadeShape);
        for (auto& e : entries) {
            add(e.box), add(e.boxImage), add(e.boxOver), add(e.text);
            add(e.fw), add(e.frame), add(e.mask), add(e.faceSprite), add(e.white), add(e.black), add(e.play), add(e.stop);
        }
        return out;
    }
    void reorder() {
        if (!pieces) return;
        auto order = drawOrder();
        for (Drawable* d : order) host->removeDrawable(d);
        for (Drawable* d : order) host->addDrawable(d, priority, created);
        for (auto& e : entries) {
            for (Piece* q : {&e.box, &e.fw}) {
                if (auto* d = p().native<Drawable>(*q)) d->erase = erase;
            }
        }
        if (auto* d = p().native<Drawable>(shade)) d->erase = erase;
        orderDirty = false;
    }

    // --- The natives' work -----------------------------------------------------------------------
    // isMoving (0x510920): a card's box moving, or its face window moving or fading.
    bool anyMoving() {
        for (auto& e : entries) {
            if (!e.active) continue;
            if (e.box.valid && p().call(e.box, "isMoving")) return true;
            if (e.fw.valid && (p().call(e.fw, "isMoving") || p().call(e.fw, "isFading"))) return true;
        }
        return false;
    }

    // scroll(n) (0x50cad0): the lines in view move by -n, kept within the backlog; what is cut off
    // becomes the bounce (+0x6d4, 1000 a line).
    void scroll(int32_t n) {
        if (n == 0 || visible.empty()) return;
        int32_t d = -n;
        int32_t back = visible.back();
        if (d < 1) {
            if (back + d < 0) {
                bounce = static_cast<float>(back + n) * -kStep;  // 0x5b2e28
                d = -back;
            }
        } else if (count - 1 < back + d) {
            bounce = static_cast<float>((back - count) + d + 1) * kStep;
            d = (count - back) - 1;
        }
        for (auto& v : visible) v += d;
        target = visible.back();
    }

    // The entry closest to the front (|time - 9000| least, searched from the newest).
    int closest() const {
        int best = -1;
        float bestDist = std::numeric_limits<float>::max();  // 0x5b2e00
        for (int k = static_cast<int>(entries.size()) - 1; k >= 0; --k) {
            float d = std::fabs(entries[static_cast<size_t>(k)].time - kFront);
            if (bestDist <= d) break;
            bestDist = d, best = k;
        }
        return best;
    }

    // Moves a card's pieces to where the splines put its time (immediately or over `ms`).
    void place(Entry& e, int32_t ms, int32_t curve, float alphaScale, int32_t fadeCurve) {
        float at = e.time + overshoot;
        boxLine.setTimer(at), fwLine.setTimer(at), alphaLine.setTimer(at);
        float a = alphaScale * alphaLine.point[0];
        if (!e.active) return;
        if (e.box.valid) {
            p().call(e.box, "move3D", boxLine.point[0], boxLine.point[1], boxLine.point[2], ms, curve);
            p().call(e.box, "fade", a, ms, fadeCurve);
        }
        if (e.fw.valid) {
            p().call(e.fw, "move3D", fwLine.point[0], fwLine.point[1], fwLine.point[2], ms, curve);
            p().call(e.fw, "fade", a, ms, fadeCurve);
        }
    }

    // The per-frame scroll (0x50a730) without Mware's touch devices (none on a PC: the drag and its
    // inertia are touch-only).
    void scrollStep();
    // The update's hover, tips and voice parts (0x508ba0), and slot 16 (0x50bcf0).
    void hover(ScriptHost::Impl& h);
    void tipsOf(ScriptHost::Impl& h, Entry& e, bool active, bool& click);
    void faceWindows(ScriptHost::Impl& h, int32_t& hovered, bool& click);
    void entryStates(int32_t hovered);
    void redraw();
    // The voice playing and the one fading out, to silence over `ms` (endReady, hide: 100 ms).
    void quietVoices(int32_t ms) {
        for (Piece* q : {&voice, &voiceOld}) {
            if (q->valid) p().call(*q, "setVolume", 0.0f, ms, 0);  // +0x54
        }
    }
    bool taken = false;  // local_58: a card under the pointer this frame
};

#define BACKLOG_SELF                                   \
    auto* o = self<BackLogObject>(v);                  \
    if (!o) return sq_throwerror(v, "not an SQBackLog");

NativeObject* makeBackLog(HSQUIRRELVM v) { return new BackLogObject(&host(v), argString(v, 2)); }

void BackLogObject::scrollStep() {
    if (entries.empty()) return;
    // The target relative to the card at the front.
    int c = closest();
    if (c >= 0) {
        Entry& front = entries[static_cast<size_t>(c)];
        int32_t diff = target - front.real;
        if (std::abs(diff) < 19) {
            distance = static_cast<float>(front.index - target) * kStep;
            if (target == front.index) distance += kFront - front.time;
        } else {
            // A far jump: the cards from the front one back are relabelled 18 lines from the target
            // and the scroll runs 18 lines (+0x5d4: the next 5 cards added are faint).
            farJump = 5;
            if (target < front.index) {
                int32_t label = target + 18;
                for (int k = c; k >= 0; --k) entries[static_cast<size_t>(k)].index = label--;
                distance = 18000.0f;
            } else {
                int32_t label = target - 18;
                if (c + 1 < static_cast<int>(entries.size())) entries[static_cast<size_t>(c + 1)].index = label + 1;
                for (int k = c; k >= 0; --k) entries[static_cast<size_t>(k)].index = label--;
                distance = -18000.0f;
            }
        }
    }
    // The step: frame length x the speed (the distance / 150, within +-150) x 16.6667 ms; the rest
    // of the distance if that is within 1.
    const float frame = host->clock.frameSpeed;
    float step = 0.0f;
    speed = 0.0f;
    if (distance != 0.0f) {
        speed = std::clamp(distance / kSpeedScale, -kSpeedScale, kSpeedScale);
        step = frame * speed * kFrameMs;
        if (std::fabs(std::fabs(distance) - std::fabs(step)) < 1.0f) step = distance;
    }
    // The bounce at the ends (0x50aefa).
    float b = std::clamp(bounce, -kBounce, kBounce);
    float bs = std::clamp(b / kSpeedScale + bounceSpeed, -kSpeedScale, kSpeedScale);
    bounce = frame != 0.0f ? (0.5f / frame) * b : 0.0f;
    bounceSpeed = frame != 0.0f ? (0.5f / frame) * bs : 0.0f;
    float back = frame * bounceSpeed * kFrameMs;
    if (std::fabs(speed) < kSpeedScale) {
        // A relabelled card shows its own line again once the scroll is slow (0x510540).
        for (auto& e : entries) {
            if (e.index != e.real) {
                e.real = e.index;
                releaseEntry(e);
                e.active = e.real >= 0 ? 1 : 0;
                if (e.real >= 0 && e.real < count) {
                    e.box = makeTarget(kBoxW, kBoxH);
                    makeText(e);
                    build(e);
                }
                break;
            }
        }
    }
    distance -= step;
    overshoot = std::clamp((overshoot - back) * 0.9f, -kBounce, kBounce);  // 0x5b2d00
    // Cards added at the ends while the stack runs short of them.
    if (clearing == 0.0f) {
        bool again = true;
        while (again) {
            again = false;
            bool faint = farJump > 0;
            if (farJump > 0) --farJump;
            if (speed < 0.0f && !entries.empty()) {
                Entry& newest = entries.back();
                if (newest.time + step <= kFront && newest.index != count - 1) {
                    bool have = false;
                    for (auto& e : entries) have = have || (e.remove == 0 && e.index == count - 1);
                    if (!have) {
                        addEntry(newest.index + 1, faint, true);
                        place(entries.back(), 0, 0, 1.0f, 0);
                    }
                }
            }
            if (speed > 0.0f && !entries.empty()) {
                Entry& oldest = entries.front();
                if (kStep <= oldest.time + step && oldest.index != 0) {
                    if (oldest.index > 0) again = true;
                    addEntry(oldest.index - 1, faint, false);
                    place(entries.front(), 0, 0, 1.0f, 0);
                }
            }
        }
    }
    // Every card moves by the step to where the splines put it, faded more the faster it goes.
    const float fast = easeIn(1.0f, 0.3f, kSpeedScale, std::min(std::fabs(speed), kSpeedScale));
    for (auto& e : entries) {
        e.time += step;
        place(e, 0, 0, fast, 0);
        if (speed < 0.0f) {
            if (e.time <= 0.0f && clearing == 0.0f && e.index != count - 1 && entries.size() != 1) e.remove = 1;
        } else if (speed > 0.0f) {
            if (kEnd <= e.time && clearing == 0.0f && e.index != 0 && entries.size() != 1) e.remove = 1;
        }
    }
}

void BackLogObject::update(ScriptHost::Impl& h) {
    if (!pieces) return;
    // The cards drawn into their targets in the draw just made (0x50c3c0) keep their pictures.
    for (auto& e : entries) {
        for (Piece* q : {&e.box, &e.fw}) p().call(*q, "setCapture", 0);
    }
    if (!stop) {  // +0x730
        if (moving == 0.0f && !anyMoving()) scrollStep();
        hover(h);
    }
    redraw();
    if (orderDirty) reorder();
}

// 0x508ba0 after the scroll: where the pointer is, the cards' boxes and tips, the face windows and
// their voices, then each card's state.
void BackLogObject::hover(ScriptHost::Impl& h) {
    // The pointer is in the backlog's area unless in an ignored rectangle or the scroll bar's.
    pointerFree = 1;
    const int px = h.input.mouse.x(), py = h.input.mouse.y();
    for (const auto& r : ignoreRects) {
        if (r[0] < px && px < r[0] + r[2] && r[1] < py && py < r[1] + r[3]) {
            pointerFree = 0;
            break;
        }
    }
    if (scrollBar) pointerFree = 0;
    int32_t hovered = -1;  // local_60: the line whose face window is under the pointer
    bool click = false;    // local_5c: this frame's click, not yet a tip's
    taken = false;
    if (moving == 0.0f && !anyMoving()) {
        // The boxes, newest first: the first under the pointer shows its hover picture and the
        // hand; pressed there (isDown(1), the pointer anywhere) it is the clicked line (+0x624).
        // Mware's touch devices (0x506530 / 0x506450, none on a PC) also click it inside the area.
        for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
            Entry& e = *it;
            if (!e.box.valid) continue;
            e.overWas = e.over, e.over = 0;
            if (!taken && p().call(e.box, "isOver", 0)) {
                taken = true;
                h.cursor = 7;
                if (p().call(e.box, "isDown", 1)) {
                    click = true;
                    clickedIndex = e.index;
                }
                if (e.boxOver.valid) shown(e.boxOver, true);
                if (eco == 1) p().call(e.text, "setFontColor", -1, 0.0f, 0.0f, 0.0f, 0, 0);
                e.over = 1;
            } else {
                if (e.boxOver.valid) shown(e.boxOver, false);
                if (eco == 1) p().call(e.text, "setFontColor", -1, 1.0f, 1.0f, 1.0f, 0, 0);
            }
            tipsOf(h, e, pointerFree && taken, click);
        }
        faceWindows(h, hovered, click);
        // A click consumed Mware's touch device (+0x4c(0) -> +0x28): none on a PC.
    }
    // The voice's progress; done, no line plays.
    if (playing >= 0 && !voiceProgress.step(h.clock)) playing = -1;
    if (firstColorRuns) firstColorStepped = firstColor.step(h.clock) ? 1 : 0;
    entryStates(hovered);
}

// A card's tips (0x5092xx): its screen rectangle from its box's four corners (+0x228), the scale
// from the box's size (864 x 174), the pointer from the rectangle's corner. While active (the
// pointer free and a card hovered this frame), the first tip with a rectangle around the pointer
// (bounds excluded, its rectangle made ints and scaled) is over: a click this frame is the tip's,
// not the line's (+0x624 -1, +0x648 its word), its characters take the over colour. The others take
// the tips colour; a tip whose over changed marks the card (+0x18c).
void BackLogObject::tipsOf(ScriptHost::Impl& h, Entry& e, bool active, bool& click) {
    e.tipsOver = 0;
    if (e.tips.empty()) return;
    float minX = std::numeric_limits<float>::max(), minY = minX;
    float maxX = -std::numeric_limits<float>::max(), maxY = maxX;
    const SpriteImage* im = nullptr;
    if (auto* d = p().native<Drawable>(e.box)) im = d->image();
    if (im && im->drawnQuad) {
        for (const auto& c : im->drawnQuad->corner) {
            minX = std::min(minX, c[0]), minY = std::min(minY, c[1]);
            maxX = std::max(maxX, c[0]), maxY = std::max(maxY, c[1]);
        }
    } else {
        minX = minY = maxX = maxY = 0.0f;  // not drawn: Mware's corners are zero
    }
    const float sx = (maxX - minX) / static_cast<float>(kBoxW), sy = (maxY - minY) / static_cast<float>(kBoxH);
    const float px = static_cast<float>(h.input.mouse.x()) - minX, py = static_cast<float>(h.input.mouse.y()) - minY;
    bool hit = false;  // local_38
    for (auto& tip : e.tips) {
        tip.overWas = tip.over, tip.over = 0;
        if (active && !hit) {
            for (const auto& r : tip.rects) {
                int x = static_cast<int>(static_cast<float>(static_cast<int>(r[0])) * sx);
                int y = static_cast<int>(static_cast<float>(static_cast<int>(r[1])) * sy);
                int w = static_cast<int>(static_cast<float>(static_cast<int>(r[2])) * sx);
                int hh = static_cast<int>(static_cast<float>(static_cast<int>(r[3])) * sy);
                if (px <= static_cast<float>(x) || static_cast<float>(x + w) <= px || py <= static_cast<float>(y) ||
                    static_cast<float>(y + hh) <= py)
                    continue;
                if (click) {
                    click = false;
                    clickedIndex = -1;
                    clickedTips = tip.name;
                }
                hit = true;
                tip.over = 1;
                break;
            }
        }
        const V3& c = tip.over ? tipsColorOver : tipsColor;
        for (int32_t ch : tip.chars) p().call(e.text, "setCharacterColor", ch, -1, c[0], c[1], c[2], 0, 0);
        if (tip.over != tip.overWas) e.tipsOver = 1;
    }
}

// The face windows, newest first (0x509900 ..): the first under the pointer (no box taken first)
// is hovered and shows the hand; pressed (isDown(1), the pointer free and no click taken this
// frame) it plays its line's voice, or stops it if it is the one playing. The voice is a CSound
// opened on the voice layer (0x43c410: +0x2c(layer, 1, name)), type 1 (+0x64), the voice power
// (+0x8c), played (+0x40); the one before fades out over 200 ms (+0x54(0, 200, 0)) and the one
// before that stops (+0x48) and goes (+0x14). The progress runs 0 to 1 over the voice's length
// (+0x84; 0x423940, curve 0).
void BackLogObject::faceWindows(ScriptHost::Impl& h, int32_t& hovered, bool& click) {
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        Entry& e = *it;
        if (!e.fw.valid) continue;
        e.fwOverWas = e.fwOver, e.fwOver = 0;
        if (taken || !p().call(e.fw, "isOver", 0)) continue;
        taken = true;
        e.fwOver = 1;
        hovered = e.index;
        h.cursor = 7;
        if (!pointerFree || click || !p().call(e.fw, "isDown", 1)) continue;  // (touch: none)
        click = true;
        if (!e.hasVoice) continue;
        if (voiceOld.valid) p().call(voiceOld, "stop");
        p().release(voiceOld);
        voiceOld = voice;
        voice = {};
        if (voiceOld.valid) p().call(voiceOld, "setVolume", 0.0f, 200, 0);
        if (e.index == playing) {
            playing = -1;
            voiceProgress.set({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0, 0);
            continue;
        }
        // Fitted: Nyanroid's sounds take a voice of their own; the exe opens this one on the voice
        // layer's (+0x5cc), which stops what else played on it.
        voice = p().make("SQSound", pieceName("snd"));
        if (p().call(voice, "create", e.voice) < 0) {
            p().release(voice);
        } else {
            int32_t length = static_cast<int32_t>(p().call(voice, "getTotalTime"));
            voiceProgress.set({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, length, 0);
            p().call(voice, "setType", 1);
            p().call(voice, "setVolumePower", voicePower);
            p().call(voice, "play");
        }
        playing = e.index;
    }
}

// Each card, oldest first (0x509c50 ..): its voice state and icons (the veils at half alpha, the
// black one's x following the progress, the play icon over a hovered window, the stop icon over
// the playing one), the first text colour, a fading first text marking it, and the removal of a
// card past an end once its box is unseen (alpha below 0.001) and more than one card stays, or a
// clear runs (0x513790).
void BackLogObject::entryStates(int32_t hovered) {
    const bool movingNow = anyMoving();
    for (auto it = entries.begin(); it != entries.end();) {
        Entry& e = *it;
        e.voiceOnWas = e.voiceOn;
        e.voiceOn = 0;
        const bool here = hovered == e.index;
        if (e.index == playing) {
            e.voiceOn = 1;
            if (e.white.valid) p().call(e.white, "fade", here ? 0.0f : 0.5f, 0, 0);
            if (e.black.valid) {
                p().call(e.black, "fade", 0.5f, 0, 0);
                p().call(e.black, "move", (voiceProgress.now[0] - 1.0f) * static_cast<float>(kFwSize), 0.0f, 0, 0);
            }
            if (e.stop.valid) p().call(e.stop, "fade", here ? 1.0f : 0.0f, 0, 0);
            if (e.play.valid) p().call(e.play, "fade", 0.0f, 0, 0);
        } else {
            if (e.white.valid) p().call(e.white, "fade", here ? 0.5f : 0.0f, 0, 0);
            if (e.black.valid) p().call(e.black, "fade", 0.0f, 0, 0);
            if (e.play.valid) p().call(e.play, "fade", here ? 1.0f : 0.0f, 0, 0);
            if (e.stop.valid) p().call(e.stop, "fade", 0.0f, 0, 0);
        }
        if (e.real == count - 1 && e.text.valid) {
            if (movingNow) p().call(e.text, "setFontColor", -1, firstColor.now[0], firstColor.now[1], firstColor.now[2], 0, 0);
            if (firstDiffers && p().call(e.text, "isFading")) e.dirty = 1;
        }
        if (e.remove) {
            bool seen = e.box.valid && p().callF(e.box, "getFade") >= 0.001f;  // +0x104, 0x5b2ca0
            if (!seen && (clearing != 0.0f || entries.size() >= 2)) {
                releaseEntry(e);
                it = entries.erase(it);
                continue;
            }
        }
        ++it;
    }
}

// Slot 16 (0x50bcf0): a card whose hover, face-window hover, voice or tips changed, that plays, or
// the newest while the first colour runs, is drawn into its targets again (the box target's and
// the face window's children, the newest's text with the typing timer); the others keep their
// pictures. (Mware's lost box texture, +0x54 -> +0x38, never happens here.)
void BackLogObject::redraw() {
    for (auto& e : entries) {
        if (!e.active) continue;
        if (e.over != e.overWas || e.fwOver != e.fwOverWas || e.voiceOn || e.voiceOn != e.voiceOnWas || e.tipsOver ||
            (e.index == count - 1 && (firstColorStepped || firstColor.active)))
            e.dirty = 1;
        if (e.dirty) {
            if (e.real == count - 1) p().call(e.text, "setTypingTimer", typingTimer);  // +500
            markDirty(e);
            e.dirty = 0;  // the draw (0x50c3c0) clears it once drawn
        }
        p().call(e.fw, "setClickable", 1, 0);  // +0x168
    }
}

// --- Natives -------------------------------------------------------------------------------------

SQInteger setPriority(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->priority = argI(v, 2);
    o->orderDirty = true;
    o->reorder();
    return 0;
}
SQInteger getPriority(HSQUIRRELVM v) {
    BACKLOG_SELF
    return pushInt(v, o->priority);
}
SQInteger setErase(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->erase = argI(v, 2);
    o->reorder();
    return 0;
}
SQInteger getErase(HSQUIRRELVM v) {
    BACKLOG_SELF
    return pushInt(v, o->erase);
}
#define FLAG_PAIR(set, get, field)  \
    SQInteger set(HSQUIRRELVM v) {  \
        BACKLOG_SELF                \
        o->field = argI(v, 2);      \
        return 0;                   \
    }                               \
    SQInteger get(HSQUIRRELVM v) {  \
        BACKLOG_SELF                \
        return pushInt(v, o->field); \
    }
FLAG_PAIR(setLock, getLock, lock)
FLAG_PAIR(setDisused, getDisused, disused)
FLAG_PAIR(setHidable, getHidable, hidable)
#undef FLAG_PAIR

// The plain setters (0x5068b0 .. 0x506ae0, 0x506c20, 0x510800 ..).
SQInteger setTextTypingType(HSQUIRRELVM v) { BACKLOG_SELF o->typingType = argI(v, 2); return 0; }
SQInteger setTextRect(HSQUIRRELVM v) { BACKLOG_SELF o->textW = argI(v, 2), o->textH = argI(v, 3); return 0; }
SQInteger setTextPitchSpace(HSQUIRRELVM v) { BACKLOG_SELF o->pitchFull = argI(v, 2), o->pitchHalf = argI(v, 3); return 0; }
SQInteger setTextRowSpace(HSQUIRRELVM v) { BACKLOG_SELF o->rowSpace = argI(v, 2); return 0; }
SQInteger setTextRubyOffset(HSQUIRRELVM v) { BACKLOG_SELF o->rubyOffset = argI(v, 2); return 0; }
// The positions are ints made floats (0x506920 ..).
SQInteger setBoxBasePos(HSQUIRRELVM v) { BACKLOG_SELF o->boxX = static_cast<float>(argI(v, 2)), o->boxY = static_cast<float>(argI(v, 3)); return 0; }
SQInteger setTextBasePos(HSQUIRRELVM v) { BACKLOG_SELF o->textX = static_cast<float>(argI(v, 2)), o->textY = static_cast<float>(argI(v, 3)); return 0; }
SQInteger setBoxMaskBasePos(HSQUIRRELVM v) { BACKLOG_SELF o->maskX = static_cast<float>(argI(v, 2)), o->maskY = static_cast<float>(argI(v, 3)); return 0; }
SQInteger setFaceBasePos(HSQUIRRELVM v) { BACKLOG_SELF o->faceX = static_cast<float>(argI(v, 2)), o->faceY = static_cast<float>(argI(v, 3)); return 0; }
SQInteger setFaceWindowBasePos(HSQUIRRELVM v) { BACKLOG_SELF o->fwX = static_cast<float>(argI(v, 2)), o->fwY = static_cast<float>(argI(v, 3)); return 0; }
SQInteger setTextFade(HSQUIRRELVM v) { BACKLOG_SELF o->textFade = argFloat(v, 2); return 0; }
// setTextTypingTimer(speed, timer, min, max) (0x506a30): min and max from ms to seconds (x 0.001).
SQInteger setTextTypingTimer(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->typingSpeed = argFloat(v, 2);
    o->typingTimer = argFloat(v, 3);
    o->minTyping = argFloat(v, 4) * 0.001f;  // 0x5b2ca0
    o->maxTyping = argFloat(v, 5) * 0.001f;
    return 0;
}
SQInteger setTipsColor(HSQUIRRELVM v) { BACKLOG_SELF o->tipsColor = {argFloat(v, 2), argFloat(v, 3), argFloat(v, 4)}; return 0; }
SQInteger setTipsColorOver(HSQUIRRELVM v) { BACKLOG_SELF o->tipsColorOver = {argFloat(v, 2), argFloat(v, 3), argFloat(v, 4)}; return 0; }
// setFirstTextColor(r, g, b) (0x506ae0): the tween +0x660 from the colour to white over 1000 ms,
// curve 0: its now the colour until startMoveFirst runs it.
SQInteger setFirstTextColor(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->firstColor.set({argFloat(v, 2), argFloat(v, 3), argFloat(v, 4)}, {1.0f, 1.0f, 1.0f}, 1000, 0);
    return 0;
}
// addIgnoreRect(x, y, w, h) (0x506be0): a rectangle where the pointer is not the backlog's.
SQInteger addIgnoreRect(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->ignoreRects.push_back({argI(v, 2), argI(v, 3), argI(v, 4), argI(v, 5)});
    return 0;
}
SQInteger setScrollBarEnable(HSQUIRRELVM v) { BACKLOG_SELF o->scrollBar = argI(v, 2); return 0; }
// setSurface(name) (0x506c30): the surface the cards draw into (+0x72c; the draw 0x50c3c0 renders
// the boxes and face windows into it).
SQInteger setSurface(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->surface = argString(v, 2);
    if (o->pieces) {
        for (auto& e : o->entries) {
            for (Piece* q : {&e.box, &e.fw}) o->p().call(*q, "setSurface", o->surface);
        }
    }
    return 0;
}
SQInteger setStop(HSQUIRRELVM v) { BACKLOG_SELF o->stop = argI(v, 2); return 0; }
SQInteger setEcoMode(HSQUIRRELVM v) { BACKLOG_SELF o->eco = argI(v, 2); return 0; }
SQInteger setFirstText(HSQUIRRELVM v) { BACKLOG_SELF o->firstText = argString(v, 2); return 0; }
SQInteger setScrollTime(HSQUIRRELVM v) { BACKLOG_SELF o->scrollTime = argI(v, 2), o->scrollCurve = argI(v, 3); return 0; }
SQInteger setVoiceLayer(HSQUIRRELVM v) { BACKLOG_SELF o->voiceLayer = argI(v, 2); return 0; }
SQInteger setVoiceVolumePower(HSQUIRRELVM v) { BACKLOG_SELF o->voicePower = argFloat(v, 2); return 0; }
SQInteger setOwnFwName(HSQUIRRELVM v) { BACKLOG_SELF o->ownFw = argString(v, 2); return 0; }
SQInteger getClickedIndex(HSQUIRRELVM v) { BACKLOG_SELF return pushInt(v, o->clickedIndex); }
SQInteger clearClickedIndex(HSQUIRRELVM v) { BACKLOG_SELF o->clickedIndex = -1; return 0; }
SQInteger getScrolledNum(HSQUIRRELVM v) { BACKLOG_SELF return pushInt(v, o->scrolledNum); }
SQInteger clearScrolledNum(HSQUIRRELVM v) { BACKLOG_SELF o->scrolledNum = 0; return 0; }
// isClickedTips (0x5108c0): the clicked tip's word is not empty (+0x658, its length).
SQInteger isClickedTips(HSQUIRRELVM v) { BACKLOG_SELF return pushBool(v, !o->clickedTips.empty()); }
SQInteger getClickedTips(HSQUIRRELVM v) {
    BACKLOG_SELF
    sq_pushstring(v, o->clickedTips.c_str(), static_cast<SQInteger>(o->clickedTips.size()));
    return 1;
}
SQInteger clearClickedTips(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->clickedTips.clear();
    return 0;
}
SQInteger isMoving(HSQUIRRELVM v) {
    BACKLOG_SELF
    return pushBool(v, o->pieces && o->anyMoving());
}
// isScrolling (0x510a60): the distance left or the bounce offset above 50.
SQInteger isScrolling(HSQUIRRELVM v) {
    BACKLOG_SELF
    return pushBool(v, std::fabs(o->distance) > 50.0f || std::fabs(o->overshoot) > 50.0f);  // 0x5b2da8
}
SQInteger endShow(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->moving = 0.0f;
    return 0;
}

// loadAtlasTextureCSV(path) (0x510ab0): a CSV of six columns (name, width, height, x, y, atlas
// picture), a header row, read into the map of parts; the pictures are beside the CSV.
SQInteger loadAtlasTextureCSV(HSQUIRRELVM v) {
    BACKLOG_SELF
    auto& h = host(v);
    std::string path = argString(v, 2);
    auto data = h.readFile(path);
    if (!data) return 0;
    std::string dir = path.substr(0, path.find_last_of('/') + 1);
    std::string text(data->begin(), data->end());
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string cell;
    for (size_t i = 0; i <= text.size(); ++i) {
        char c = i < text.size() ? text[i] : '\n';
        if (c == ',') {
            row.push_back(cell), cell.clear();
        } else if (c == '\n' || c == '\r') {
            if (!cell.empty() || !row.empty()) row.push_back(cell), rows.push_back(row);
            row.clear(), cell.clear();
        } else {
            cell += c;
        }
    }
    if (rows.size() < 2 || rows[0].size() != 6) return 0;
    for (size_t r = 1; r < rows.size(); ++r) {
        const auto& f = rows[r];
        if (f.size() < 6 || f[0].empty()) continue;
        AtlasPart a;
        a.w = std::atoi(f[1].c_str()), a.h = std::atoi(f[2].c_str());
        a.x = std::atoi(f[3].c_str()), a.y = std::atoi(f[4].c_str());
        a.path = dir + f[5];
        o->atlas[f[0]] = a;
    }
    return 0;
}

// init(lines) (0x506d80): the camera, the shade mask (eco mode off), up to nine cards for the newest
// lines, the splines, then a first update.
SQInteger init(HSQUIRRELVM v) {
    BACKLOG_SELF
    auto& h = host(v);
    if (sq_gettype(v, 2) != OT_ARRAY) return 0;
    if (o->hasBacklog) sq_release(h.vm, &o->backlog);
    sq_getstackobj(v, 2, &o->backlog);
    sq_addref(h.vm, &o->backlog);
    o->hasBacklog = true;
    o->count = static_cast<int32_t>(sq_getsize(v, 2));
    Pieces& p = o->p();
    // Offsets of the mask and (unused here) the face from the box base.
    o->maskOffX = o->maskX - o->boxX, o->maskOffY = o->maskY - o->boxY;
    // The camera: eye (0, 0, -200) to the origin, fov pi / 2, the screen's aspect, near 1, far 2000.
    if (!o->camera.valid) {
        o->camera = p.make("SQCamera", o->pieceName("cam"));
        p.call(o->camera, "create", 90.0f, static_cast<float>(h.screenWidth()) / static_cast<float>(h.screenHeight()), 1.0f, 2000.0f);
        p.call(o->camera, "move3D", 0.0f, 0.0f, -200.0f, 0, 0);
    }
    o->target = o->count - 1;  // +0x5bc
    o->distance = 0.0f, o->moving = 1.0f, o->farJump = 0, o->firstDiffers = 0;
    // The shade mask behind the front card (CSpriteShadeMask 0x4f5aa0; shading 4, 0.3, power 1).
    if (o->eco == 0 && !o->shade.valid) {
        o->shade = p.make("SQShadeMask", o->pieceName("sm"));
        p.call(o->shade, "create");
        p.call(o->shade, "setShadingParameter", 4, 0.3f);
        p.call(o->shade, "setShadingPower", 1.0f, 0, 0);
    }
    for (auto& e : o->entries) o->releaseEntry(e);
    o->entries.clear();
    int32_t n = std::min<int32_t>(o->count, 9);
    float t = kFront;
    for (int32_t k = 0; k < n; ++k) {
        int32_t i = o->count - k - 1;
        o->entries.emplace_front();
        Entry& e = o->entries.front();
        e.index = e.real = i;
        e.weight = 1.0f;
        e.active = 1;
        e.time = t;
        e.box = o->makeTarget(kBoxW, kBoxH);
        o->makeText(e);
        o->build(e);
        // At the message window's place.
        p.call(e.box, "move3D", o->boxX, o->boxY, 0.0f, 0, 0);
        if (e.fw.valid) p.call(e.fw, "move3D", o->fwX, o->fwY, 0.0f, 0, 0);
        if (o->entries.size() < 2) {
            // The newest: the shade mask's shape at the mask base, the text in the first colour,
            // shown as the message window shows it.
            int boxType = 0;
            o->item(i, 7, nullptr, &boxType);
            p.release(o->shadeShape);
            if (o->shade.valid) {
                o->shadeShape = o->atlasPiece("SQSprite", fill(o->names.shadeShape, boxType));
                if (o->shadeShape.valid) {
                    p.call(o->shadeShape, "setSurface", o->shade.name);  // +0x30
                    p.call(o->shadeShape, "setBlendMode", 1);
                    p.call(o->shadeShape, "move", o->maskOffX + o->boxX, o->maskOffY + o->boxY, 0, 0);
                    p.call(o->shadeShape, "setCamera", o->camera.name, 200.0f, 90.0f);
                    p.call(o->shadeShape, "fade", o->textFade, 0, 0);
                }
            }
            p.call(e.text, "setFontColor", -1, o->firstColor.now[0], o->firstColor.now[1], o->firstColor.now[2], 0, 0);
            std::string line;
            o->item(i, 0, &line, nullptr);
            o->firstDiffers = !o->firstText.empty() && o->firstText != line ? 1 : 0;
            if (e.fw.valid) p.call(e.fw, "fade", o->fwHidden(e) ? 0.0f : o->textFade, 0, 0);
            p.call(e.box, "fade", o->textFade, 0, 0);
            if (o->firstDiffers) p.call(e.text, "fade", 0.0f, 0, 0);
        } else {
            // The others wait at the stack's front, unseen.
            if (e.fw.valid) p.call(e.fw, "move3D", kFwBase[0], kFwBase[1], 0.0f, 0, 0);
            p.call(e.box, "move3D", kBoxBase[0], kBoxBase[1], 0.0f, 0, 0);
            p.call(e.box, "fade", 0.0f, 0, 0);
            if (e.fw.valid) p.call(e.fw, "fade", 0.0f, 0, 0);
        }
        t -= kStep;
    }
    // The lines in view (+0x5dc).
    o->visible.clear();
    for (int u = 0; u < 9; ++u) o->visible.push_front(o->count - u - 1);
    // The splines: nine places from the front back (each step 0.85 + 0.05 x (t - 1) / 9 of the last
    // in y, 1 / 0.85 deeper), the far end (alpha 0) at time 0 and the near end above the front
    // (y - 522, z -40, alpha 0) at 10000.
    struct Place {
        V3 box, fw;
        float alpha;
    };
    std::array<Place, 9> places{};
    float drop = 652.5f;  // 0x5b2de4
    float depth = 200.0f; // 0x5b2dcc
    float step = 0.0f;
    for (int k = 8; k >= 0; --k) {
        float s = 0.85f + 0.05f * (std::max(step - 1.0f, 0.0f) / 9.0f);  // 0x423c90
        float u = step / 9.0f;
        float alpha = 1.0f - u * u;  // 0x426950
        float z = depth - 200.0f;
        float y = (kBoxBase[1] - drop) + 652.5f;
        places[static_cast<size_t>(k)] = {{kBoxBase[0], y, z}, {kFwBase[0], (kFwBase[1] - drop) + 652.5f, z}, alpha};
        depth /= 0.85f;
        drop /= s;
        step += 1.0f;
    }
    float farZ = depth - 200.0f;
    V3 farBox{kBoxBase[0], (kBoxBase[1] - drop) + 652.5f, farZ}, farFw{kFwBase[0], (kFwBase[1] - drop) + 652.5f, farZ};
    V3 nearBox{kBoxBase[0], (kBoxBase[1] - 522.0f) + 652.5f, -40.0f};  // 0x5b2de0
    V3 nearFw{kFwBase[0], (kFwBase[1] - 522.0f) + 652.5f, -40.0f};
    o->boxLine.reset(), o->fwLine.reset(), o->alphaLine.reset();
    o->fwLine.add(farFw, 0.0f, 1.0f);
    o->boxLine.add(farBox, 0.0f, 1.0f);
    o->alphaLine.add({0.0f, 0.0f, 0.0f}, 0.0f, 1.0f);
    float time = kStep;
    for (const auto& pl : places) {
        o->fwLine.add(pl.fw, time, 1.0f);
        o->boxLine.add(pl.box, time, 1.0f);
        o->alphaLine.add({pl.alpha, 0.0f, 0.0f}, time, 1.0f);
        time += kStep;
    }
    o->fwLine.add(nearFw, time, 1.0f);
    o->boxLine.add(nearBox, time, 1.0f);
    o->alphaLine.add({0.0f, 0.0f, 0.0f}, time, 1.0f);
    o->boxLine.begin(static_cast<int32_t>(time), 0);
    o->fwLine.begin(static_cast<int32_t>(time), 0);
    o->alphaLine.begin(static_cast<int32_t>(time), 0);
    o->orderDirty = true;
    o->update(h);
    return 0;
}

SQInteger scroll(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->scroll(argI(v, 2));
    return 0;
}
// seek(i) (0x50ccc0): scroll to line i; +0x5b8 says it turned the running scroll round.
SQInteger seek(HSQUIRRELVM v) {
    BACKLOG_SELF
    int32_t d = o->target - argI(v, 2);
    o->scroll(d);
    o->direction = 0;
    if (d != 0) {
        if (o->distance >= 0.0f) {
            if (o->distance > 0.0f && d < 0) o->direction = 1;
        } else if (d > 0) {
            o->direction = 1;
        }
    }
    return 0;
}

// startMoveFirst(time, curve) (0x50cd30): the newest card from the message window to the stack's
// front (x 298 / 128, the box base's y); its face window shows if it is the message window's.
SQInteger startMoveFirst(HSQUIRRELVM v) {
    BACKLOG_SELF
    int32_t ms = argI(v, 2), curve = argCurve(v, 3);
    if (o->count == 0 || o->entries.empty() || !o->pieces) return 0;
    Pieces& p = o->p();
    Entry& e = o->entries.back();
    if (e.active) {
        p.call(e.box, "move3D", kBoxBase[0], o->boxY, 0.0f, ms, curve);
        if (e.fw.valid) {
            p.call(e.fw, "move3D", kFwBase[0], o->boxY, 0.0f, ms, curve);
            if (o->fwHidden(e)) p.call(e.fw, "fade", o->textFade, ms, 1);
        }
        if (o->shadeShape.valid) p.call(o->shadeShape, "move3D", o->maskOffX + kBoxBase[0], o->maskOffY + o->boxY, 0.0f, ms, curve);
    }
    // The first text colour runs from its colour to white over the time (+0x66c to +0x678).
    o->firstColor.set(o->firstColor.src, o->firstColor.dst, ms, 0);
    o->firstColorRuns = 1;
    return 0;
}

// startMoveSecond(base, each, curve) (0x50cfa0): every card to its place on the splines, the older
// ones later (time (count - k - 1) x each + base); the newest's text fades in; the entrance ends.
SQInteger startMoveSecond(HSQUIRRELVM v) {
    BACKLOG_SELF
    int32_t base = argI(v, 2), each = argI(v, 3), curve = argCurve(v, 4);
    if (o->entries.empty() || !o->pieces) return 0;
    Pieces& p = o->p();
    int k = 0;
    const int n = static_cast<int>(o->entries.size());
    for (auto& e : o->entries) {
        int32_t ms = (n - k - 1) * each + base;
        o->place(e, ms, curve, 1.0f, 1);
        if (e.active && e.real == o->count - 1) {
            if (o->shadeShape.valid) {
                p.call(o->shadeShape, "move3D", o->maskOffX + o->boxLine.point[0], o->maskOffY + o->boxLine.point[1], o->boxLine.point[2], ms, curve);
                p.call(o->shadeShape, "fade", 0.0f, ms, 1);
            }
            if (o->firstDiffers) p.call(e.text, "fade", o->textFade, ms, 0);
        }
        ++k;
    }
    o->moving = 0.0f;
    return 0;
}

// endReady() (0x50d440): back to the newest line, voices stopped, highlights off.
SQInteger endReady(HSQUIRRELVM v) {
    BACKLOG_SELF
    if (!o->pieces) return 0;
    Pieces& p = o->p();
    if (o->target != o->count - 1) o->addEntry(o->count - 1, false, true);
    // The voice's progress to 0 and its voices out over 100 ms (+0x54(0, 100, 0)).
    o->voiceProgress.set({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0, 0);
    o->quietVoices(100);
    for (auto it = o->entries.rbegin(); it != o->entries.rend(); ++it) {
        Entry& e = *it;
        if (e.boxOver.valid) o->shown(e.boxOver, false);
        if (o->eco == 1) p.call(e.text, "setFontColor", -1, 1.0f, 1.0f, 1.0f, 0, 0);
        e.over = e.overWas = e.fwOver = e.fwOverWas = e.tipsOver = 0;
        o->markDirty(e);
    }
    return 0;
}

// endMoveFirst(base, each, curve) (0x50da80): every card back to the stack's front, fading to the
// text fade (the newest; the others to 0); the newest's face window to 0 unless it is the message
// window's.
SQInteger endMoveFirst(HSQUIRRELVM v) {
    BACKLOG_SELF
    int32_t base = argI(v, 2), each = argI(v, 3), curve = argCurve(v, 4);
    o->moving = 1.0f;
    if (o->entries.empty() || !o->pieces) return 0;
    Pieces& p = o->p();
    int k = 0;
    for (auto it = o->entries.rbegin(); it != o->entries.rend(); ++it, ++k) {
        Entry& e = *it;
        float a = e.real == o->count - 1 ? o->textFade : 0.0f;
        int32_t ms = k * each + base;
        if (!e.active) continue;
        if (e.box.valid) {
            p.call(e.box, "move3D", kBoxBase[0], o->boxY, 0.0f, ms, curve);
            p.call(e.box, "fade", a, ms, 1);
        }
        if (e.fw.valid) {
            p.call(e.fw, "move3D", kFwBase[0], o->boxY, 0.0f, ms, curve);
            p.call(e.fw, "fade", a, ms, 1);
        }
        if (e.real == o->count - 1) {
            if (o->shadeShape.valid) {
                p.call(o->shadeShape, "move3D", o->maskOffX + kBoxBase[0], o->maskOffY + o->boxY, 0.0f, ms, curve);
                p.call(o->shadeShape, "fade", a, ms, 1);
            }
            if (e.fw.valid && o->fwHidden(e)) p.call(e.fw, "fade", 0.0f, ms, 1);
        }
    }
    return 0;
}

// endMoveSecond(time, curve) (0x50dff0): the newest card to the message window's place; its text
// fades out if it differs from the first text, and its colour goes to white.
SQInteger endMoveSecond(HSQUIRRELVM v) {
    BACKLOG_SELF
    int32_t ms = argI(v, 2), curve = argCurve(v, 3);
    if (o->entries.empty() || !o->pieces) return 0;
    Pieces& p = o->p();
    Entry& e = o->entries.back();
    if (e.box.valid) p.call(e.box, "move3D", o->boxX, o->boxY, 0.0f, ms, curve);
    if (e.fw.valid) p.call(e.fw, "move3D", o->fwX, o->fwY, 0.0f, ms, curve);
    if (e.text.valid && o->firstDiffers) p.call(e.text, "fade", 0.0f, ms, 0);
    if (o->shadeShape.valid) p.call(o->shadeShape, "move3D", o->maskOffX + o->boxX, o->maskOffY + o->boxY, 0.0f, ms, curve);
    // The first colour from white back to its colour (+0x66c).
    if (e.text.valid) {
        const std::array<float, 3> back = o->firstColor.src;
        o->firstColor.set({1.0f, 1.0f, 1.0f}, back, ms, 0);
    }
    return 0;
}

// hide(base, each, curve) (0x50e320): every card to the stack's front at alpha 0 (newest first,
// later by each); voices stop; highlights off.
SQInteger hide(HSQUIRRELVM v) {
    BACKLOG_SELF
    int32_t base = argI(v, 2), each = argI(v, 3), curve = argCurve(v, 4);
    o->moving = 1.0f;
    if (o->entries.empty() || !o->pieces) return 0;
    Pieces& p = o->p();
    o->voiceProgress.set({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0, 0);
    o->quietVoices(100);
    int k = 0;
    for (auto it = o->entries.rbegin(); it != o->entries.rend(); ++it, ++k) {
        Entry& e = *it;
        int32_t ms = k * each + base;
        if (e.active) {
            if (e.box.valid) {
                p.call(e.box, "move3D", kBoxBase[0], o->boxY, 0.0f, ms, curve);
                p.call(e.box, "fade", 0.0f, ms, 1);
            }
            if (e.fw.valid) {
                p.call(e.fw, "move3D", kFwBase[0], o->boxY, 0.0f, ms, curve);
                p.call(e.fw, "fade", 0.0f, ms, 1);
            }
        }
        if (e.boxOver.valid) o->shown(e.boxOver, false);
        if (o->eco == 1) p.call(e.text, "setFontColor", -1, 1.0f, 1.0f, 1.0f, 0, 0);
        e.over = e.overWas = e.fwOver = e.fwOverWas = e.tipsOver = 0;
        o->markDirty(e);
    }
    return 0;
}

// show(base, each, curve) (0x50eb40): every card back to its place on the splines.
SQInteger show(HSQUIRRELVM v) {
    BACKLOG_SELF
    int32_t base = argI(v, 2), each = argI(v, 3), curve = argCurve(v, 4);
    if (o->entries.empty() || !o->pieces) return 0;
    const float fast = easeIn(1.0f, 0.3f, kSpeedScale, std::min(std::fabs(o->speed), kSpeedScale));
    int k = 0;
    for (auto& e : o->entries) {
        o->place(e, k * each + base, curve, fast, curve);
        ++k;
    }
    return 0;
}

// clearToOld / clearToNew (0x50ef00 / 0x50ef70): once, every card scrolls off (past the oldest:
// count + 1 lines; past the newest: max(count, 9) + 1).
SQInteger clearToOld(HSQUIRRELVM v) {
    BACKLOG_SELF
    if (o->clearing == 0.0f && !o->entries.empty()) {
        o->clearing = 1.0f;
        int32_t n = static_cast<int32_t>(o->entries.size()) + 1;
        o->target += n;
        o->distance += static_cast<float>(n) * kStep;
    }
    return 0;
}
SQInteger clearToNew(HSQUIRRELVM v) {
    BACKLOG_SELF
    if (o->clearing == 0.0f && !o->entries.empty()) {
        o->clearing = 1.0f;
        int32_t n = std::max<int32_t>(9, static_cast<int32_t>(o->entries.size()));
        o->target += -1 - n;
        o->distance -= static_cast<float>(n + 1) * kStep;
    }
    return 0;
}

}  // namespace

ClassNatives backLogNatives() {
    ClassNatives c;
    c.make = makeBackLog;
    c.methods = {
        {"setPriority", setPriority}, {"getPriority", getPriority}, {"setErase", setErase}, {"getErase", getErase},
        {"setLock", setLock}, {"getLock", getLock}, {"setDisused", setDisused}, {"getDisused", getDisused},
        {"setHidable", setHidable}, {"getHidable", getHidable},
        {"setTextTypingType", setTextTypingType}, {"setTextRect", setTextRect},
        {"setTextPitchSpace", setTextPitchSpace}, {"setTextRowSpace", setTextRowSpace},
        {"setTextRubyOffset", setTextRubyOffset}, {"setBoxBasePos", setBoxBasePos},
        {"setTextBasePos", setTextBasePos}, {"setBoxMaskBasePos", setBoxMaskBasePos},
        {"setFaceBasePos", setFaceBasePos}, {"setFaceWindowBasePos", setFaceWindowBasePos},
        {"setTextFade", setTextFade}, {"setTextTypingTimer", setTextTypingTimer},
        {"setTipsColor", setTipsColor}, {"setTipsColorOver", setTipsColorOver},
        {"setFirstTextColor", setFirstTextColor}, {"addIgnoreRect", addIgnoreRect},
        {"setScrollBarEnable", setScrollBarEnable}, {"setSurface", setSurface}, {"setStop", setStop},
        {"setEcoMode", setEcoMode}, {"setFirstText", setFirstText}, {"init", init},
        {"loadAtlasTextureCSV", loadAtlasTextureCSV}, {"scroll", scroll}, {"setScrollTime", setScrollTime},
        {"seek", seek}, {"startMoveFirst", startMoveFirst}, {"startMoveSecond", startMoveSecond},
        {"endReady", endReady}, {"endMoveFirst", endMoveFirst}, {"endMoveSecond", endMoveSecond},
        {"show", show}, {"endShow", endShow}, {"hide", hide}, {"clearToOld", clearToOld},
        {"clearToNew", clearToNew}, {"setVoiceLayer", setVoiceLayer},
        {"setVoiceVolumePower", setVoiceVolumePower}, {"setOwnFwName", setOwnFwName},
        {"getClickedIndex", getClickedIndex}, {"clearClickedIndex", clearClickedIndex},
        {"isClickedTips", isClickedTips}, {"getClickedTips", getClickedTips},
        {"clearClickedTips", clearClickedTips}, {"isMoving", isMoving}, {"isScrolling", isScrolling},
        {"getScrolledNum", getScrolledNum}, {"clearScrolledNum", clearScrolledNum},
    };
    return c;
}

}  // namespace nyan::diesel
