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
        if (!p.valid) return 0;
        HSQUIRRELVM current = h_.current;
        SQInteger top = sq_gettop(t_);
        SQInteger result = 0;
        sq_pushobject(t_, p.obj);
        sq_pushstring(t_, method, -1);
        if (SQ_SUCCEEDED(sq_get(t_, -2))) {
            sq_pushobject(t_, p.obj);
            (push(args), ...);
            if (SQ_SUCCEEDED(sq_call(t_, 1 + static_cast<SQInteger>(sizeof...(args)), SQTrue, SQFalse))) {
                if (sq_gettype(t_, -1) == OT_INTEGER) sq_getinteger(t_, -1, &result);
                else if (sq_gettype(t_, -1) == OT_BOOL) {
                    SQBool b = SQFalse;
                    sq_getbool(t_, -1, &b);
                    result = b ? 1 : 0;
                }
            }
            if (h_.countNatives) {
                auto it = h_.nativeCalls.find(p.cls + "." + method);
                if (it != h_.nativeCalls.end() && --it->second == 0) h_.nativeCalls.erase(it);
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

// A backlog line's card (operator new(0x1a4), constructor 0x5047f0).
struct Entry {
    int32_t active = 0;      // +0x00: the line exists (its index >= 0)
    int32_t wasActive = 0;   // +0x04
    int32_t dirty = 1;       // +0x08: its render targets are drawn again
    std::string fw8;         // +0x44: the line's item 8 (the message window's face, if any)
    std::string face;        // +0x5c: item 6 (the backlog's face picture)
    int32_t index = 0;       // +0x148: the line it stands for (a far jump relabels it)
    int32_t real = 0;        // +0x14c: the line it shows
    int32_t remove = 0;      // +0x150: past an end, dropped after the update
    std::string voice;       // +0x154: item 3 between the exe's voice folder and extension ("null": none)
    int32_t hasVoice = 0;    // +0x164
    float weight = 1.0f;     // +0x16c: 1, or 0.3 for cards a far jump adds
    float time = 0.0f;       // +0x170
    int32_t over = 0, overWas = 0;      // +0x174 / +0x178: the box under the pointer
    int32_t fwOver = 0, fwOverWas = 0;  // +0x17c / +0x180: the face window under the pointer
    int32_t tipsOver = 0;               // +0x18c
    Piece box, boxImage, boxOver, text;  // +0xcc (target), +0xa8, +200, +0xac
    Piece fw, frame, mask, faceSprite;   // +0xd0 (target), +0x24, +0x40, +0x8c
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

    static ExeNames read(const ScriptHost::Impl& h) {
        ExeNames n;
        if (h.exe != NativeExe::TokyoNecro) return n;
        const ExeInfo& x = h.game.exe;
        n.textFont = x.asciiAt(0x5b0224), n.rubyFont = x.asciiAt(0x5b0230);
        n.box = x.asciiAt(0x5b0250), n.boxOver = x.asciiAt(0x5b0260), n.face = x.asciiAt(0x5b0274);
        n.frame = x.asciiAt(0x5b0288), n.frameMask = x.asciiAt(0x5b0294), n.shadeShape = x.asciiAt(0x5b023c);
        n.voiceDir = x.asciiAt(0x5b0214), n.voiceExt = x.asciiAt(0x5b021c);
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
    std::string clickedTips;             // +0x648
    int32_t tipsClicked = 0;             // +0x658
    Tween firstColor{3, 1.0f, 1.0f, 1.0f};  // +0x660
    V3 firstColorTo{1.0f, 1.0f, 1.0f};
    int32_t firstColorRuns = 0;          // +0x6ac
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
        for (Piece* q : {&e.text, &e.boxOver, &e.boxImage, &e.faceSprite, &e.mask, &e.frame, &e.box, &e.fw}) p().release(*q);
        orderDirty = true;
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
        e.wasActive = 1, e.dirty = 1;
        // The old pieces go (all but the targets and the text).
        for (Piece* q : {&e.boxImage, &e.boxOver, &e.faceSprite, &e.mask, &e.frame}) p().release(*q);
        p().release(e.fw);
        e.face.clear(), e.fw8.clear();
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
            e.mask = atlasPiece("SQSpriteMask", fill(names.frameMask, boxType));
            if (e.mask.valid) {
                p().call(e.faceSprite, "setMask", e.mask.name);  // +0xb0
                p().call(e.mask, "setSurface", e.fw.name);
                p().call(e.mask, "move", faceX - fwX, faceY - fwY, 0, 0);
            }
        }
        // The voice (item 3; "null": none).
        std::string voice;
        item(i, 3, &voice, nullptr);
        e.voice.clear();
        if (!voice.empty() && voice != "null") e.voice = names.voiceDir + voice + names.voiceExt;
        e.hasVoice = e.voice.empty() ? 0 : 1;
        orderDirty = true;
    }

    // +0x94 on the hover picture: shown or not (Fitted: read as the sprite's erase flag).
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

    bool fwMatchesOwn(const Entry& e) const {
        // Fitted: the comparison 0x4093e0 makes (a find of the own face window's name) read on the
        // line's item 8.
        return !ownFw.empty() && e.fw8.find(ownFw) != std::string::npos;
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
            add(e.fw), add(e.frame), add(e.mask), add(e.faceSprite);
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
    if (stop) return;  // +0x730
    if (!pieces) return;
    if (moving == 0.0f && !anyMoving()) scrollStep();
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
    // Hover and click on the cards (newest first): the first box under the pointer shows its hover
    // picture and the hand; a click there is the clicked line (+0x624).
    if (moving == 0.0f && !anyMoving()) {
        bool taken = false;
        for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
            Entry& e = *it;
            if (!e.box.valid) continue;
            e.overWas = e.over, e.over = 0;
            if (!taken && p().call(e.box, "isOver", 0)) {
                taken = true;
                h.cursor = 7;
                if (p().call(e.box, "isDown", 1) && pointerFree) clickedIndex = e.index;
                if (e.boxOver.valid) shown(e.boxOver, true);
                if (eco == 1) p().call(e.text, "setFontColor", -1, 0.0f, 0.0f, 0.0f, 0, 0);
                e.over = 1;
            } else {
                if (e.boxOver.valid) shown(e.boxOver, false);
                if (eco == 1) p().call(e.text, "setFontColor", -1, 1.0f, 1.0f, 1.0f, 0, 0);
            }
        }
    }
    // The newest line's text takes the first text colour while the entrance runs (+0x6ac, +0x684).
    if (firstColorRuns) {
        firstColor.step(h.clock);
        for (auto& e : entries) {
            if (e.real == count - 1 && e.text.valid && anyMoving())
                p().call(e.text, "setFontColor", -1, firstColor.now[0], firstColor.now[1], firstColor.now[2], 0, 0);
        }
    }
    // Slot 16's end (0x513f20): cards past an end go.
    for (auto it = entries.begin(); it != entries.end();) {
        if (it->remove) {
            releaseEntry(*it);
            it = entries.erase(it);
        } else {
            ++it;
        }
    }
    if (orderDirty) reorder();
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
// setFirstTextColor(r, g, b) (0x506ae0): the tween +0x660 to the colour from white over 1000 ms,
// curve 0 (stepped only while the entrance runs).
SQInteger setFirstTextColor(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->firstColorTo = {argFloat(v, 2), argFloat(v, 3), argFloat(v, 4)};
    o->firstColor.set({1.0f, 1.0f, 1.0f}, o->firstColorTo, 1000, 0);
    // Fitted: the colour the newest line starts in is the first text colour (the tween's end).
    o->firstColor.setTimer(1000.0f);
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
SQInteger isClickedTips(HSQUIRRELVM v) { BACKLOG_SELF return pushBool(v, o->tipsClicked != 0); }
SQInteger getClickedTips(HSQUIRRELVM v) {
    BACKLOG_SELF
    sq_pushstring(v, o->clickedTips.c_str(), static_cast<SQInteger>(o->clickedTips.size()));
    return 1;
}
SQInteger clearClickedTips(HSQUIRRELVM v) {
    BACKLOG_SELF
    o->clickedTips.clear();
    o->tipsClicked = 0;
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
            if (e.fw.valid) p.call(e.fw, "fade", o->fwMatchesOwn(e) ? o->textFade : 0.0f, 0, 0);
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
            if (o->fwMatchesOwn(e)) p.call(e.fw, "fade", o->textFade, ms, 1);
        }
        if (o->shadeShape.valid) p.call(o->shadeShape, "move3D", o->maskOffX + kBoxBase[0], o->maskOffY + o->boxY, 0.0f, ms, curve);
    }
    // The first text colour goes back to white over the time.
    o->firstColor.set(o->firstColorTo, {1.0f, 1.0f, 1.0f}, ms, 0);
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
    for (auto it = o->entries.rbegin(); it != o->entries.rend(); ++it) {
        Entry& e = *it;
        if (e.boxOver.valid) o->shown(e.boxOver, false);
        if (o->eco == 1) p.call(e.text, "setFontColor", -1, 1.0f, 1.0f, 1.0f, 0, 0);
        e.over = e.overWas = e.fwOver = e.fwOverWas = e.tipsOver = 0;
        e.dirty = 1;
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
            if (e.fw.valid && !o->fwMatchesOwn(e)) p.call(e.fw, "fade", 0.0f, ms, 1);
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
    if (e.text.valid) o->firstColor.set(o->firstColor.now, {1.0f, 1.0f, 1.0f}, ms, 0);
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
        e.dirty = 1;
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
