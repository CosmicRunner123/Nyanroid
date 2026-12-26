#include "nyan/ig/game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>

#include "nyan/common/error.hpp"
#include "nyan/ig/fault.hpp"
#include "nyan/ig/interp_bytes.hpp"
#include "nyan/ig/smooth.hpp"

namespace nyan::ig {

FrameClock::FrameClock(uint32_t fps, uint32_t start) : period_(0x3E80000u / (fps ? fps : 55)), now_(start) {}

void FrameClock::tick() {
    // Himorogi 0x1000d620: acc = (u16)acc + period; the frame's milliseconds are acc >> 16.
    const uint32_t acc = (fraction_ & 0xffff) + period_;
    fraction_ = acc;
    now_ += acc >> 16;
}

double FrameClock::even(uint32_t ms) const {
    const double frames = std::round(ms / period()) * period();
    return std::fabs(frames - ms) < 1.0 ? frames : ms;
}

uint8_t stateFor(Volume v, StateKind kind) {
    const bool h = v == Volume::Hiver;
    switch (kind) {
    case StateKind::Search: return h ? 0x25 : 0x24;
    case StateKind::Op62: return h ? 0x26 : 0x25;
    case StateKind::Op63: return h ? 0x27 : 0x26;
    case StateKind::CreditsA: return h ? 0x28 : 0x27;
    case StateKind::CreditsB: return h ? 0x2a : 0x29;
    case StateKind::WindowFade: return h ? 0x29 : 0x28;
    case StateKind::EndingView: return 0x23;
    case StateKind::SecondBoot: return h ? 0x2c : 0x2b;
    case StateKind::SecondBootGf: return h ? 0x2d : kNoState;
    case StateKind::Comic: return h ? 0x24 : 0x22;
    case StateKind::MovieView: return h ? 0x22 : kNoState;
    case StateKind::ReplayDead: return h ? 0x2b : 0x2a;  // sh 1000a141; se 10009c21, sa 10009e01, sp op 01 0x1001c425
    }
    return 0;
}

namespace {

// The config defaults (Hiver FUN_10008780, Automne FUN_10008520, Ete FUN_10008340, Printemps
// FUN_10008470): exactly the bytes they write. Hiver keeps its tables one byte later from +0xd4 and
// clears five ending-flag dwords where the older games clear three.
void configDefaults(Bytes& c, Volume v) {
    const bool h = v == Volume::Hiver;
    auto dw = [&](size_t off, uint32_t value) { writeLE32(&c[off], value); };
    auto zero = [&](size_t off, size_t n) { std::fill(c.begin() + off, c.begin() + off + n, 0); };
    c[0] = c[1] = c[2] = c[3] = 0;
    dw(0x04, 50);
    dw(0x08, 50);
    dw(0x0c, 30);  // the BGM volume
    dw(0x10, 50);
    dw(0x14, 50);
    dw(0xc8, 60);
    c[0xcc] = 0;
    for (size_t i = 0; i < 0x2c; ++i) dw(0x18 + 4 * i, 50);
    c[0xcd] = 1;
    c[0xd0] = c[0xd1] = c[0xcf] = c[0xd2] = 0;
    if (h) {
        c[0xd3] = 0;
        zero(0xd4, 0x78);
        for (size_t i = 0; i < 5; ++i) dw(0x14c + 4 * i, 0);  // the ending flags
        zero(0x160, 0x500);                                   // CG seen
        zero(0x660, 0x400);                                   // choices made
        zero(0xa60, 0x10000);                                 // read flags
        zero(0x10a60, 0x40);
    } else {
        zero(0xd3, 0x78);
        for (size_t i = 0; i < 3; ++i) dw(0x14b + 4 * i, 0);
        zero(0x15f, 0x500);
        zero(0x65f, 0x400);
        zero(0xa5f, 0x10000);
        zero(0x10a5f, 0x40);
    }
    dw(0x10aa0, 0);
    dw(0x10aa4, 0);
    zero(0x10aa8, 0x2c);  // the system table (op 36)
}

// The screen objects of the state switch, in the order its passes test them. The enter pass (Hiver FUN_1000b4f0,
// sp FUN_1000ac10, se FUN_1000af10, sa FUN_1000b110) makes the object of the state that holds its value when its
// pointer is null, re-reading the state before every test (so a constructor that changes the state has the new
// state's object made in the same pass); the exit pass (Hiver FUN_1000b990, sp FUN_1000b090, se FUN_1000b390, sa
// FUN_1000b560) destroys the object of every other state. The switch runs the enter pass first and the exit pass
// at the end of every case and of its default (Hiver 1000b0a2, sp 1000a7e4, se 1000aade, sa 1000acbe), so both
// run every frame the state machine runs.
// Hiver tests (enter / exit): 0 1000b51d / 1000b999, 0x2c b557 / b9b9, 0x2d b596 / b9da, 1 b5d5 / b9fb, 0xc b607 /
// ba19, 0xe b639 / ba37, 9 b66b / ba60, 0xa b6ad / ba89, 0xb b6df / bab1, 0xd b711 / bae1, 0x1a b743 / bb0b,
// 0x1e b776 / bb29, 0x1f b7a6 / bb47, 0x20 b7d6 / bb70, 0x21 b806 / bbb1, 0x22 b851 / bbd9, 0x23 b881 / bc06,
// 0x24 b8d5 / bc41, 0x28 b905 / bc5f, 0x2a b935 / bc8c.
// Printemps: 0 1000ac3a / 1000b09a, 0x2b ac88 / b0ba, 1 acc7 / b0db, 0xc acf9 / b10b, 0xe ad2b / b129, 9 ad5d /
// b152, 0xa ad9f / b17b, 0xb add1 / b1a3, 0xd ae03 / b1cb, 0x1a ae35 / b1f4, 0x1e ae68 / b212, 0x1f ae98 / b230,
// 0x20 aec8 / b259, 0x21 aef8 / b29a, 0x22 af43 / b2c2, 0x23 af9d / b2e0, 0x27 affa / b31b, 0x29 b03c / b339.
// Ete: 1000af3d / 1000b399, af77 / b3b9, afb6 / b3da, afe8 / b3f8, b01a / b416, b04c / b43f, b08e / b468, b0c0 /
// b490, b0f2 / b4b8, b124 / b4e2, b157 / b500, b187 / b51e, b1b7 / b547, b1e7 / b588, b232 / b5b0, b28c / b5ce,
// b2e0 / b609, b32e / b627 (the same states in Printemps' order).
// Automne: 1000b13a / 1000b569, b188 / b589, b1c7 / b5aa, b1f9 / b5c8, b22b / b5e6, b25d / b60f, b29f / b638,
// b2d1 / b660, b303 / b688, b335 / b6b2, b368 / b6d0, b398 / b6ee, b3c8 / b717, b3f8 / b758, b443 / b780, b473 /
// b79e, b4c7 / b7d9, b509 / b7f7.
const std::vector<uint8_t>& objectOrder(Volume v) {
    static const std::vector<uint8_t> hiver = {0, 0x2c, 0x2d, 1, 0xc, 0xe, 9, 0xa, 0xb, 0xd,
                                               0x1a, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x28, 0x2a};
    static const std::vector<uint8_t> older = {0, 0x2b, 1, 0xc, 0xe, 9, 0xa, 0xb, 0xd,
                                               0x1a, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x27, 0x29};
    return v == Volume::Hiver ? hiver : older;
}

// The state values the DLL's state switch has a case for (Hiver FUN_1000acf0 1000ad04..1000ad0d, its jump table
// 0x1000b0ac; Printemps, Ete and Automne the same function's cases: script_sp.c / se / sa, `switch (S + state)`). A
// value with no case runs only the exit pass (`default`); one with a case runs that state's frame function.
bool dllHasStateCase(Volume v, uint8_t state) {
    static const std::vector<uint8_t> hiver = {0,    1,    2,    3,    4,    5,    7,    9,    0xa,  0xb,  0xc,
                                               0xd,  0xe,  0x11, 0x12, 0x19, 0x1a, 0x1c, 0x1d, 0x1e, 0x1f, 0x20,
                                               0x21, 0x22, 0x23, 0x24, 0x25, 0x28, 0x29, 0x2a, 0x2c, 0x2d};
    static const std::vector<uint8_t> older = {0,    1,    2,    3,    4,    5,    7,    9,    0xa,  0xb,
                                               0xc,  0xd,  0xe,  0x11, 0x12, 0x19, 0x1a, 0x1c, 0x1d, 0x1e,
                                               0x1f, 0x20, 0x21, 0x22, 0x23, 0x27, 0x28, 0x29, 0x2b};
    const std::vector<uint8_t>& cases = v == Volume::Hiver ? hiver : older;
    return std::find(cases.begin(), cases.end(), state) != cases.end();
}

std::string hex(uint32_t v, int digits) {
    char b[16];
    std::snprintf(b, sizeof b, "%0*x", digits, v);
    return b;
}

// One UTF-16 unit of a DLL string as UTF-8 (the faces hold no surrogates).
void appendWideUnit(std::string& out, uint32_t u) {
    if (u < 0x80) {
        out += static_cast<char>(u);
    } else if (u < 0x800) {
        out += static_cast<char>(0xc0 | (u >> 6));
        out += static_cast<char>(0x80 | (u & 0x3f));
    } else {
        out += static_cast<char>(0xe0 | (u >> 12));
        out += static_cast<char>(0x80 | ((u >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (u & 0x3f));
    }
}

// The step function's read of the opcode byte, [buffer + pc] (the fast-forward loop's copy second).
std::string stepReadAddresses(Volume v) {
    switch (v) {
    case Volume::Printemps: return "sp 0x1001a579 / 0x1001a5a6";
    case Volume::Ete: return "se 0x1001a119 / 0x1001a146";
    case Volume::Automne: return "sa 0x1001a529 / 0x1001a556";
    case Volume::Hiver: break;
    }
    return "sh 0x1001d899 / 0x1001d8c6";
}

// The step function's fast-forward loop: its first flag test (the entry) and the loop to its flag test and JNZ.
std::string stepLoopAddresses(Volume v) {
    switch (v) {
    case Volume::Printemps: return "sp 0x1001a56a, 0x1001a5a0..0x1001a5c5";
    case Volume::Ete: return "se 0x1001a10a, 0x1001a140..0x1001a166";
    case Volume::Automne: return "sa 0x1001a51a, 0x1001a550..0x1001a576";
    case Volume::Hiver: break;
    }
    return "sh 0x1001d88a, 0x1001d8c0..0x1001d8e6";
}

// Nyanroid's slice of a long frame: the instructions one updateFrame runs of the step function's fast-forward loop
// before it leaves the frame open (Game::frameOpen). Not the PC's (its loop has no bound): it only decides how much of
// the same frame each host step runs, so that a host keeps drawing and answering while it runs.
constexpr size_t kStepSlice = 1000000;
// Game::step's loop watch starts after this many fast-forward instructions in one frame (Nyanroid's: it decides only
// when an endless loop is reported, not what runs; no shipped script runs a tenth of it in a frame).
constexpr uint64_t kWatchAfter = 0x10000;
// A long frame the watch cannot prove endless (a loop with other ops in it) says so once, after this many fast-forward
// instructions in it (Diagnostics::warnings only: the frame runs on as before; Nyanroid's, a hundred slices).
constexpr uint64_t kWarnAfter = 100 * kStepSlice;

// The instructions whose handlers write only the pc and the 256 variables (vars_), so that a repeat of the pc and
// vars_ proves an endless loop: 04 SetVar and 05 AddVar on an index under 256 (from 256 their u16 index stores onto
// the name block's tables and the bytes past them, Game::writeVar, which the watch does not compare: not pure), the
// compares 06..0b (reads only: whatever they read past the 256 stays as it is while only pure instructions run), 0d
// Jump (ops_flow.cpp). Each also sets state 2 and copies its header to its global, which none of them reads.
bool pureInstruction(const Bytes& script, uint32_t at) {
    if (at >= script.size()) return false;
    const uint8_t op = script[at];
    if (op == 0x04 || op == 0x05)
        return size_t{at} + 3 < script.size() && script[at + 3] == 0;  // the u16 index's high byte: index < 256
    return (op >= 0x06 && op <= 0x0b) || op == 0x0d;
}

}  // namespace

Game::Game(std::shared_ptr<GameFiles> files) : files_(std::move(files)), config_(kConfigSize, 0) {
    // C: Nyanroid's checks of its own setup (an unknown Script.dll, the parts' registrations), before any game runs;
    // they throw to the host, which reports them.
    if (!files_->volume()) fail("plugin/Script.dll is not one of the four Flowers builds");
    volume_ = *files_->volume();
    globals = DllGlobals(volume_);
    globals.loadAdd(*files_, volume_);
    registerFlow(registry_, volume_);
    registerText(registry_, volume_);
    registerChoice(registry_, volume_);
    registerScene(registry_, volume_);
    registerAnim(registry_, volume_);
    registerSound(registry_, volume_);
    registerMisc(registry_, volume_);
    registerScreenBoot(registry_, volume_);
    registerScreenSaveLoad(registry_, volume_);
    registerSaveData(registry_, volume_);
    registerScreenConfig(registry_, volume_);
    registerScreenBacklog(registry_, volume_);
    registerScreenExtras(registry_, volume_);
    registerScreenViews(registry_, volume_);
    if (!registry_.twice_.empty()) fail("registered twice: " + registry_.twice_.front());
    // Every screen object belongs to a state the game's switch has one for.
    const std::vector<uint8_t>& order = objectOrder(volume_);
    for (const auto& [value, object] : registry_.objects_) {
        if (std::find(order.begin(), order.end(), value) == order.end())
            fail("a screen object for state " + hex(value, 2) + ", which has none in this game's state switch");
        if (!object.exists || !object.create || !object.destroy)
            fail("the screen object for state " + hex(value, 2) + " lacks one of its three functions");
    }
    // Initialize's operator new and S's constructor (sh FUN_1000a370): S's bytes (SceneState::constructState).
    scene.constructState(volume_);
    fanPatch_ = readFanPatch(*files_, volume_);
    // No d3d9.dll or another one, or the fan patch's text features not run as installed: the text handling stays the
    // installed fan patch's (fault.hpp FanPatch::notes). A warning, no stop.
    for (const std::string& note : fanPatch_.notes) diag_.warnings.push_back(note);
    setUpFonts();
    saves_ = std::make_shared<MemorySaveStore>();
    // Initialize's config and state (initialize() runs all of it again with the store the front end sets).
    configDefaults(config_, volume_);
    state_ = states::Logos;
}

void Game::initialize() {
    // Hiver's fan patch ran at injection, before Himorogi and the game (fault.hpp FanPatch). A: a throw or a fault
    // there ends the start: Himorogi.dll's delay-load fails and FLOWERS.exe shows no frame (nothing in d3d9.dll
    // catches it), so Initialize never runs.
    if (!fanPatch_.ends.empty()) {
        recordCrash(ProcessEnd("the fan patch at injection (d3d9.dll's DllMain, before the first frame): " +
                               fanPatch_.ends + ": the game does not start"));
        return;
    }
    // Hiver 0x1000bf50 (sp 0x1000b5c0, se 0x1000b870, sa 0x1000baa0). Its first stores (0x1000bf55..0x1000bf73: a
    // folder path asked of the shell into 0x1008bbd0) have no reader in Nyanroid. The defaults (FUN_10008780,
    // 0x1000bf79; sp 1000b5e9, se 1000b899, sa 1000bac9), then OpenStream(L"save/config.dat", 1) and, when it
    // opens, Read(0x10ad4) over them and CloseStream (0x1000bf7e..0x1000bfab; sp 1000b5ee..).
    configDefaults(config_, volume_);
    if (std::optional<Bytes> saved = saves_->read("save/config.dat")) setConfig(*saved);
    // The frame layer (0x10b2b4a4 = the argument) and the run flag = 1 (0x1000bfb7 / 0x1000bfbd); the state object
    // made (FUN_1000a370, 0x1000bfe4) and its state = 0 (0x1000c013).
    running_ = true;
    boolBytesStored(*this, BoolBytes::Run);
    state_ = states::Logos;
    // B / C at injection (FanPatch::unsettled, each naming its class): the error and state 6 before the first frame.
    // Recorded before Initialize's parts, as the injection came before them on the PC: what they end in later (a
    // crash, a hang) does not hide it.
    const bool unsettled = !fanPatch_.unsettled.empty();
    if (unsettled) {
        for (const std::string& why : fanPatch_.unsettled) diag_.errors.push_back("the fan patch at injection: " + why);
        state_ = states::Halt;
    }
    // The quit dialog's rectangles, layers and bytes (0x1000bff5..0x1000c145): the parts' init work.
    try {
        for (auto& fn : registry_.init_) fn(*this);
    } catch (const ProcessEnd& e) {
        recordCrash(e);
    } catch (const FrameHang& e) {
        recordHang(e);
    }
    if (unsettled) state_ = states::Halt;
}

void Game::mouseButtons(uint32_t mk, int x, int y) {
    // OnMouseDown = OnMouseUp (Hiver 0x1000c930): the word, x and y as they come.
    rawButtons_ = mk;
    rawX_ = x;
    rawY_ = y;
}

void Game::mouseMove(int x, int y) {
    rawX_ = x;
    rawY_ = y;
}

void Game::mouseWheel(int delta) { rawWheel_ = delta; }

void Game::keyDown(uint32_t vk) {
    // OnKeyDown (Hiver 0x1000c980): Enter presses the left button once per key press; Space the right
    // button, in the text state (and in Hiver the choice state).
    if (vk == 0x0d) {
        if (enterLatch_ == 0) {  // CMP byte [S+0x423b3], 0
            rawButtons_ |= 1;
            enterLatch_ = 1;
        }
    } else if (vk == 0x20) {
        if (state_ == states::Text || (volume_ == Volume::Hiver && state_ == states::Choice)) rawButtons_ |= 2;
    }
}

void Game::keyUp(uint32_t vk) {
    // OnKeyUp (Hiver 0x1000c9e0): Enter only.
    if (vk == 0x0d) {
        rawButtons_ &= ~1u;
        enterLatch_ = 0;
    }
}

void Game::latchInput() {
    // Hiver FUN_10011870: L, R, M, Shift and Ctrl from bits 0, 1, 4, 2 and 3; wheel and position copied.
    input_.left = rawButtons_ & 1;
    input_.right = rawButtons_ & 2;
    input_.middle = rawButtons_ & 0x10;
    input_.shift = rawButtons_ & 4;
    input_.ctrl = rawButtons_ & 8;
    input_.x = rawX_;
    input_.y = rawY_;
    input_.wheel = rawWheel_;
    boolBytesStored(*this, BoolBytes::Latch);  // the five bytes rewritten with 0 / 1
}

void Game::setExitRequested(bool value) {
    exitRequested_ = value;
    boolBytesStored(*this, BoolBytes::Exit);
}

void Game::quit() {
    running_ = false;
    boolBytesStored(*this, BoolBytes::Run);
}

void Game::clearInput() {
    // Hiver FUN_100118e0.
    input_.left = input_.right = input_.middle = false;
    rawButtons_ = 0;
    rawWheel_ = 0;
    input_.wheel = 0;
}

void Game::guarded(const std::function<void()>& fn) {
    // A nyan::Error a part throws (a fault whose outcome the binaries do not settle, B, or a Nyanroid check, C, each
    // labelled where it is thrown) is recorded as dispatch records a handler's: the error and state 6; the rest of
    // the frame goes on. A proven process end (A: ProcessEnd) and a hang (FrameHang) pass through to updateFrame.
    try {
        fn();
    } catch (const ProcessEnd&) {
        throw;  // the process ends: updateFrame's catch
    } catch (const FrameHang&) {
        throw;  // the frame never ends: updateFrame's catch
    } catch (const Error& e) {
        // The same stop again in a later frame (a draw that runs every frame after state 6 and meets the same
        // unsettled read, e.g. the choice menu's rows over a rectangle no store reached): recorded once. The error is
        // Nyanroid's stop, not something the PC does each frame.
        if (state_ != states::Halt || std::find(diag_.errors.begin(), diag_.errors.end(), e.what()) == diag_.errors.end())
            diag_.errors.push_back(std::string(e.what()));
        state_ = states::Halt;
    }
}

void Game::crash(const std::string& what) const { throw ProcessEnd(where() + ": " + what); }

void Game::hang(const std::string& what) const { throw FrameHang(where() + ": " + what); }

void Game::recordHang(const FrameHang& e) {
    // The PC's frame thread spins inside this UpdateFrame: nothing more of the frame runs, no frame is presented
    // after the last finished one (frame() keeps it), and UpdateFrame never returns. The process stays: the host
    // shows the last picture and can close the window.
    frameFreezes();
    diag_.errors.push_back(std::string(e.what()));
    diag_.hang = e.what();
}

void Game::recordCrash(const ProcessEnd& e) {
    // The PC's process is gone: nothing more of the frame runs, UpdateFrame returns no more. The host closes the game.
    diag_.errors.push_back(std::string(e.what()));
    diag_.crash = e.what();
    running_ = false;
}

bool Game::screenObjectExists(uint8_t state) const {
    const auto it = registry_.objects_.find(state);
    return it != registry_.objects_.end() && it->second.exists(*this);
}

void Game::enterPass() {
    // FUN_1000b4f0: `if (state == v && obj_v == 0) obj_v = new + ctor`, the state read again for each test.
    for (uint8_t value : objectOrder(volume_)) {
        if (state_ != value) continue;
        // A pointer a store of the script's made non-null (globals.hpp wildScreen): `obj_v == 0` fails, no object.
        if (wildScreen(*this, value) != 0) continue;
        auto it = registry_.objects_.find(value);
        if (it == registry_.objects_.end()) continue;
        if (!it->second.exists(*this)) guarded([&] { it->second.create(*this); });
    }
}

void Game::exitPass() {
    // FUN_1000b990: `if (state != v && obj_v != 0) dtor + delete, obj_v = 0`, in the same order.
    for (uint8_t value : objectOrder(volume_)) {
        if (state_ == value) continue;
        // A pointer a store of the script's made non-null: the destructor's first read through it (A / B).
        if (wildScreen(*this, value) != 0) {
            guarded([&] { wildScreenUse(*this, value, ScreenPointerUse::Exit); });
            continue;
        }
        auto it = registry_.objects_.find(value);
        if (it == registry_.objects_.end()) continue;
        if (it->second.exists(*this)) guarded([&] { it->second.destroy(*this); });
    }
}

bool Game::updateFrame() {
    if (crashed()) return false;
    // The frame thread has not left an earlier UpdateFrame (a hang, or the message box it waits in): no new frame.
    if (hung() || boxOpen_) return true;
    try {
        if (frameOpen_) {
            // A long frame: the step function's loop runs on in the same frame (frameOpen()); when it leaves, the frame
            // ends as any frame whose switch ran does.
            step();
            if (boxOpen_ || frameOpen_) return true;
            return finishFrame(true);
        }
        // UpdateFrame (Hiver 0x1000c1b0, sp 0x1000b820, se 0x1000bad0, sa 0x1000bd00; the same order in all four,
        // vm.md 2.1).
        // The frame that ended reloaded the frame layer when a GetFrameImage asked for it (frameLayerCapture).
        if (frame_.captureFrame) frameLayerCapture_ = frame_.captureId;
        lastFrame_ = std::move(frame_);
        frame_ = Frame();
        host.cursorMoved = false;  // (Nyanroid's: HostRequests::cursorMoved means a move made during this frame)
        latchInput();  // FUN_10011870 (1000c1bd)
        // The quit dialog's logic while the exit is requested (1000c1c4..1000c784; its I != 0 test at 1000c206 always
        // holds here). Not requested, the DLL hides the dialog's layer (0x10b2b4a8; 1000c774..1000c782), which only
        // the dialog's draw shows, after its logic has shown it again (1000c761..1000c770).
        if (exitRequested_ && registry_.quitLogic_) guarded([&] { registry_.quitLogic_(*this); });
        // Its end, or in its place: the dialog's layer's SetVisible (1000c761 / 1000c774), through a pointer a store of
        // the script's changed (globals.hpp layerPointerUse); then the frame draw's first DrawLayer through the frame
        // layer's.
        guarded([&] { layerPointerUse(*this, LayerPointerUse::Visible); });
        guarded([&] { layerPointerUse(*this, LayerPointerUse::FrameDraw); });
        drawFrame();  // FUN_1000b170 (1000c787)
        const bool switchRan = !exitRequested_;
        if (switchRan) {
            // The state switch FUN_1000acf0 (1000c7a1): the enter pass, the state's function, the exit pass.
            enterPass();
            // The state's object pointer a store made non-null, for a state the frame draw has no case for: the
            // switch's case runs the frame function, whose first read is through it.
            if (wildScreen(*this, state_) != 0 && !screenDrawCase(volume_, state_))
                guarded([&] { wildScreenUse(*this, state_, ScreenPointerUse::Frame); });
            auto it = registry_.states_.find(state_);
            if (state_ == states::Run) {
                step();
                // The dispatcher's message box is up (messageBox): the frame thread waits in MessageBoxW; the rest
                // of the frame runs when the player answers it (closeMessageBox). A long frame: the rest runs when the
                // step's loop leaves (frameOpen).
                if (boxOpen_ || frameOpen_) return true;
            } else if (it != registry_.states_.end()) {
                guarded([&] { it->second(*this); });
            } else if (dllHasStateCase(volume_, state_)) {
                // C: a state whose case Nyanroid does not model (e.g. Hiver's 9, the notebook, which a store through
                // S's byte view can put in the state byte: the PC's enter pass makes its object (sh FUN_10011c90
                // into 0x10b2b4cc, sp FUN_1000f8b0, se / sa the same) and its case runs it). Nyanroid stops here,
                // before the frame the PC would run for it.
                guarded([&] {
                    fail(where() + ": state 0x" + hex(state_, 2) +
                         " has a case in Script.dll's state switch, which Nyanroid does not model (C: Nyanroid's "
                         "own stop; the PC runs that state)");
                });
            } else {
                ++diag_.unhandledStates[state_];  // no case: the switch's default, the exit pass only (exact)
            }
        }
        return finishFrame(switchRan);
    } catch (const ProcessEnd& e) {
        recordCrash(e);
        return false;
    } catch (const FrameHang& e) {
        recordHang(e);
        return true;
    }
}

bool Game::finishFrame(bool switchRan) {
    if (switchRan) exitPass();  // the switch's exit pass, at the end of every case (Hiver 1000b0a2)
    // The dialog's draw: its layer and the highlighted button (1000c7b3..1000c878), also when the request came
    // during the switch (1000c7a6).
    // A layer pointer a store of the script's changed is read through by that draw first (globals.hpp
    // layerPointerUse).
    if (exitRequested_ && registry_.quitDraw_) guarded([&] {
        layerPointerUse(*this, LayerPointerUse::QuitDraw);
        registry_.quitDraw_(*this);
    });
    // The sound updates (1000c881..1000c92e).
    for (auto& fn : registry_.afterFrame_) fn(*this);
    transitionFrameEnd();
    // The frame thread leaves the frame lock (Himorogi 0x1000996d / 0x10009972): a window thread waiting for it in
    // NotifyFrameBuffer (beginNotify) takes it now and applies the window mode when its compare found them different
    // (FUN_10004050 at 0x10003a71, then the request read again into the mode, 0x10003a76..0x10003a7f).
    if (windowWaiting_) {
        if (windowDiffers_) host.windowMode = host.windowModeRequest;
        windowWaiting_ = windowDiffers_ = false;
    }
    updateFrameBuffer();  // Himorogi's frame loop after the frame lock and the limiter (10009982)
    // `MOVZX EAX, byte [0x10b2b4a0]`; Himorogi's TEST EAX,EAX (10009689..1000968d). 0: its loop ends and Terminate runs.
    if (!running_ && !tornDown_) teardown();
    return running_;
}

void Game::previewFrame() {
    // updateFrame's drawing alone, at the clock the next one will read: everything a frame draws comes before its state
    // switch, so the next frame's list is settled now but for the player's input and what the frame clears for it. No
    // script step, no state function, no sound. The exit menu is the one state that draws moving things in its state
    // function (exitMenuFrame), so that one runs.
    frame_ = Frame();
    input_.left = input_.right = input_.middle = false;  // the clicks and the wheel were the last frame's
    input_.wheel = 0;
    if (exitRequested_ && registry_.quitLogic_) guarded([&] { registry_.quitLogic_(*this); });
    drawFrame();
    if (state_ == states::ExitMenu && !exitRequested_ && screenObjectExists(state_)) {
        const auto it = registry_.states_.find(state_);
        if (it != registry_.states_.end()) guarded([&] { it->second(*this); });
    }
    if (exitRequested_ && registry_.quitDraw_) guarded([&] { registry_.quitDraw_(*this); });
    transitionFrameEnd();
}

void Game::teardown() {
    tornDown_ = true;
    // Terminate (Hiver 0x1000c160, sp 0x1000b7d0, se 0x1000ba80, sa 0x1000bcb0): DestroyLayer of the two quit layers
    // (a pointer a store of the script's changed: layerPointerUse), then, S being there, the S
    // teardown (sh FUN_1000a870, sp FUN_1000a090, se FUN_1000a330, sa FUN_1000a510) and free(S). The teardown: the
    // interpreter (a heap pointer), the screen objects in its own order through their destructors (or free), the 16
    // overlay slots' DestroyLayer (sp 1000a2f1..1000a30b; sh, se, sa the same loop), Printemps' FUN_1000b540
    // (1000a311). Nyanroid's own objects need nothing; a pointer a store left there is read through as the PC does:
    // A ends the game (the process ends in the fault, not at its exit), B is recorded (the error); the game has ended
    // either way.
    static const std::vector<uint8_t> hiver = {0,    0x2c, 1,    0xc,  0xe,  0xa,  0xb,  0xd,  0x1a, 9,
                                               0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x28, 0x2a};
    static const std::vector<uint8_t> older = {0,    0x2b, 1,    0xc,  0xe,  0xa,  0xb,  0xd,  0x1a,
                                               9,    0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x27, 0x29};
    try {
        layerPointerUse(*this, LayerPointerUse::Teardown);
        for (uint8_t v : volume_ == Volume::Hiver ? hiver : older) wildScreenUse(*this, v, ScreenPointerUse::Teardown);
        for (size_t i = 0; i < overlays.size(); ++i)
            if (!overlays[i].present && overlays[i].wild != 0) wildOverlay(i, 4, "the teardown's DestroyLayer");
        printempsFreeObjects(*this);
    } catch (const ProcessEnd& e) {
        recordCrash(e);
    } catch (const Error& e) {
        diag_.errors.push_back(std::string(e.what()));
    }
}

bool Game::closeMessageBox() {
    if (crashed()) return false;
    if (!boxOpen_) return true;
    if (hung()) {
        // Under a fast-forward the step's loop dispatches the same opcode again in the same frame: the next box.
        ++diag_.messageBoxes;
        return true;
    }
    // MessageBoxW returns IDOK; the default case returns the pc it was given (sh 0x1001e21b..), the step function
    // stores it and returns (no fast-forward), and the frame runs on to its end.
    boxOpen_ = false;
    diag_.messageBox.clear();
    diag_.messageBoxCaption.clear();
    try {
        return finishFrame(true);
    } catch (const ProcessEnd& e) {
        recordCrash(e);
        return false;
    } catch (const FrameHang& e) {
        recordHang(e);
        return true;
    }
}

void Game::transitionFrameEnd() {
    // Himorogi's thread loop after UpdateFrame (FUN_10009570): while active and started, progress =
    // ((now - start) << 8) / duration, unsigned; once now > start + duration, done and progress 0x100
    // (100096b3..100096e2). The snapshot is drawn over the frame by the type's function (10009730; type 0,
    // 0x1000eae0: alpha clamp(256 - progress, 0, 255); types 1..8 no Script.dll selects, the initial 0x100
    // none). When done, active and started clear and the snapshot goes (1000974c..1000975f; done stays set for
    // WaitTransition). Then a transition begun this frame captures the finished back buffer and starts:
    // started, start = now (10009900..1000994f).
    Transition& t = transition;
    if (t.active && t.started) {
        uint32_t progress = ((now() - t.start) << 8) / t.duration;
        if (t.duration + t.start < now()) {
            t.done = true;
            progress = 0x100;
        }
        if (t.type == 0) {
            const int64_t a = 256 - static_cast<int64_t>(progress);
            frame_.transition = true;
            frame_.transitionAlpha = static_cast<uint8_t>(a < 0 ? 0 : a > 255 ? 255 : a);
            frame_.transitionFine =
                256.0f - static_cast<float>(256.0 * clock_.even(now() - t.start) / static_cast<double>(t.duration));
        }
        if (t.done) {
            t.active = t.started = false;
            frame_.dropSnapshot = true;
        }
    }
    if (t.active && !t.started) {
        t.started = true;
        t.start = now();
        frame_.captureSnapshot = true;
    }
}

void Game::drawLayer(const LayerSource& source, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx, int32_t sy,
                     int32_t sw, int32_t sh, uint8_t alpha) {
    frame_.ops.push_back(DrawOp{source, dx, dy, dw, dh, sx, sy, sw, sh, alpha});
}

namespace {

// What an overlay slot or the black fade layer shows: its picture, else its FillRectLayer colour (every
// writer of those layers fills or loads them; the overlays are made by the boot logos and the menus, not
// yet written).
LayerSource overlaySource(const Overlay& o) {
    LayerSource src;
    src.width = o.width;
    src.height = o.height;
    if (o.missing) return src;  // Kind::None: an empty texture
    if (!o.image.empty()) {
        src.kind = LayerSource::Kind::Image;
        src.path = o.image;
    } else {
        src.kind = LayerSource::Kind::Fill;
        src.fill = o.fill;
    }
    return src;
}

// UTF-8 to UTF-16 units (BMP only, as the fan patch's character lists are).
std::u16string utf8To16(const std::string& s) {
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t u = c;
        size_t n = 1;
        if (c >= 0xe0 && i + 2 < s.size()) {
            u = ((c & 0x0f) << 12) | ((s[i + 1] & 0x3f) << 6) | (s[i + 2] & 0x3f);
            n = 3;
        } else if (c >= 0xc0 && i + 1 < s.size()) {
            u = ((c & 0x1f) << 6) | (s[i + 1] & 0x3f);
            n = 2;
        }
        out += static_cast<char16_t>(u);
        i += n;
    }
    return out;
}

}  // namespace

void Game::setUpFonts() {
    // The game's own font files (font/): Hiver's fan patch loads its Overlock Mod file from font/ privately
    // (font_manager.resource_files); the older games' font/ holds only the font's installer.
    for (const auto& name : files_->folder().listDir("font")) {
        const std::string lower = toLowerAscii(name);
        if (!(lower.ends_with(".ttf") || lower.ends_with(".otf") || lower.ends_with(".ttc"))) continue;
        if (auto f = files_->folder().open("font/" + name)) {
            try {
                fonts_.add(f->readAll());
            } catch (const Error&) {
                diag_.warnings.push_back("font/" + name + " is not a font Nyanroid can read");
            }
        }
    }
    // Printemps, Ete, Automne: the localiser's D3D9Font edits make the space advance 11 px (P, E: the cave
    // at 0x10017000 jumped to from 0x10001fcc, across only; A: 0x10001fb6 edited in place, both directions).
    if (volume_ != Volume::Hiver) fontPatches_.fixedSpace = 11;
    fontPatches_.fixedSpaceVertical = volume_ == Volume::Automne;
    fontPatches_.caveCoversJoin = volume_ == Volume::Printemps || volume_ == Volume::Ete;
    // Hiver: the fan patch's features as the injector made them (fault.hpp FanPatch: only with its d3d9.dll, and only
    // when "/injector/enable" let it make them): font_manager's spoof_creation (FUN_10021630), character_substitution
    // (FUN_10005ef0: the two strings paired up to the shorter, a later pair of the same source winning as its
    // operator[] does), flowers_engine_fixes (the AppendTextA detour's vertical clear). Only these fonts follow the
    // d3d9.dll found; the text handling is keyed to Hiver's Script.dll (fault.hpp FanPatch).
    if (!fanPatch_.injected) return;
    if (fanPatch_.spoofCreation) {
        fontPatches_.spoof = true;
        fontPatches_.spoofFace = fanPatch_.overrideFace.value_or("");
        fontPatches_.spoofCharset = fanPatch_.overrideCharset.value_or(0);
    }
    if (fanPatch_.substitution) {
        const std::u16string from = utf8To16(fanPatch_.sourceCharacters);
        const std::u16string to = utf8To16(fanPatch_.targetCharacters);
        for (size_t i = 0; i < from.size() && i < to.size(); ++i) fontPatches_.substitute[from[i]] = to[i];
    }
    fontPatches_.clearVertical = fanPatch_.engineFixes;
}

void Game::drawFrame() {
    // Hiver FUN_1000b170 (Printemps FUN_1000a8a0, Ete FUN_1000aba0, Automne FUN_1000ada0): a click turns
    // skip and auto off. In states 6, search, op 63's and 7 only a right click does (the input cleared inline,
    // Hiver 0x1000b20c..0x1000b22a, Printemps 0x1000a936..: the same set as FUN_100118e0); elsewhere a left or
    // right click, through FUN_100118e0.
    const bool rightOnly = state_ == states::Halt || state_ == stateFor(volume_, StateKind::Search) ||
                           state_ == stateFor(volume_, StateKind::Op63) || state_ == states::Choice;
    // Each byte is tested against 0 (CMP with BL just zeroed: sh 1000b1a5 / 1000b1c8, 1000b1fc / 1000b236; sp
    // 1000a8cf / 1000a8f2, 1000a926 / 1000a960; se 1000abd5 / 1000abf8, 1000ac2c / 1000ac66; sa 1000add5 / 1000adf8,
    // 1000ae2c / 1000ae66) and stored 0.
    for (uint8_t* mode : {&interp_.skip, &interp_.autoMode}) {
        if (*mode == 0) continue;
        if (rightOnly ? input_.right : (input_.left || input_.right)) {
            clearInput();
            *mode = 0;
        }
    }
    // The scene draw FUN_10023d80 (1000b270; the scene part's draw hook, after the text and choice parts'
    // first-frame layer set-up).
    // Each part's draw is guarded as a state function is (a nyan::Error: the error and state 6).
    for (auto& fn : registry_.draw_) guarded([&] { fn(*this); });
    // The 16 overlay slots (1000b2cf; sp 1000a9f9, se 1000acff, sa 1000aeff): DrawLayerXYWHAlpha(frame, slot,
    // dst (S+0x434, +0x634, +0x834, +0xa34) src (S+0xc34, +0xe34, +0x1034, +0x1234), S+0x1434), + 4 * slot.
    for (size_t i = 0; i < overlays.size(); ++i) {
        const Overlay& o = overlays[i];
        // A null pointer a store made non-null (Overlay::wild): DrawLayerXYWHAlpha reads its +0x40 (H:0x10005cf2).
        if (!o.present && o.wild != 0) guarded([&] { wildOverlay(i, 0x40, "the draw's DrawLayerXYWHAlpha"); });
        if (!o.present || !o.visible) continue;  // a null layer; a hidden one (DrawLayerXYWHAlpha's +0x40 test)
        const size_t n = opCount();
        drawLayer(overlaySource(o), o.dstX, o.dstY, o.dstW, o.dstH, o.srcX, o.srcY, o.srcW, o.srcH,
                  static_cast<uint8_t>(o.alpha));
        track(n, {.key = trackKey(TrackedThing::Overlay, i), .guarded = true});
    }
    // The screen switch on the state (1000b2f5..1000b45b): the parts' screen draws. The state's object pointer a
    // store of the script's made non-null: the case's draw reads through it (globals.hpp wildScreenUse).
    if (wildScreen(*this, state_) != 0 && screenDrawCase(volume_, state_))
        guarded([&] { wildScreenUse(*this, state_, ScreenPointerUse::Draw); });
    for (auto& fn : registry_.screen_) guarded([&] { fn(*this); });
    // The black fade layer (1000b46d; se S+0x3c8 / +0x3cc 1000ae8b, sa 1000b08b): DrawLayerXYWHAlpha(frame,
    // S+0x410, (0, 0, 0x500, 0x2d0) both, S+0x414). Printemps has none (its switch cases return).
    // A number a script stored over the pointer: the export's first read of it (wildFadeLayerUse: A, or B guarded as
    // the parts' draws are).
    if (fadePointerWild()) {
        const char* site = volume_ == Volume::Ete ? "the per-frame draw's DrawLayerXYWHAlpha of S+0x3c8"
                                                  : "the per-frame draw's DrawLayerXYWHAlpha of S+0x410";
        guarded([&] { wildFadeLayerUse(*this, true, site); });
    }
    if (volume_ != Volume::Printemps && fadeLayer.present && fadeLayer.visible) {
        const size_t n = opCount();
        drawLayer(overlaySource(fadeLayer), 0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0, static_cast<uint8_t>(fadeLayer.alpha));
        track(n, {.key = trackKey(TrackedThing::FadeLayer), .guarded = true});
    }
}

int Game::getFrameImage() {
    // GetFrameImage (Himorogi 0x1000a040..0x1000a050) only sets the flag 0x1004f16b, which the frame's end reads
    // once (0x100097d8..0x100098f9: the back buffer into the frame layer, then the flag cleared): a second call in
    // the same frame asks for the same capture, so it gets the same id.
    if (frame_.captureFrame) return frame_.captureId;
    frame_.captureFrame = true;
    frame_.captureId = ++captures_;
    return captures_;
}

void Game::loadScript(const std::string& name) {
    // Hiver FUN_1001d660 (Printemps FUN_1001a340, Ete FUN_10019ee0, Automne FUN_1001a2f0). The name (the
    // caller's C string, `name` up to its NUL) into G's script name buffer: memset(G+0x31eac, 0, 0x80), then
    // memcpy of strlen(name) bytes with no bound (Hiver 0x1001d6bb..0x1001d6e1, Printemps 0x1001a39b..0x1001a3c1,
    // Ete 0x10019f3b..0x10019f61, Automne 0x1001a34b..0x1001a371): a name of 0x80 bytes or more runs on into the
    // extra name and the variables (storeName), as on the PC.
    interp_.scriptName = name;
    storeName(*this, nameBlock(volume_).script, 0x80, name, "the script loader's name");
    Bytes data;
    if (auto f = files_->open("script/" + name)) {
        data = decodeScript(f->readAll());
    } else {
        noteMissing("script/" + name);
    }
    data.push_back(0);  // malloc(size + 1), zero-filled
    interp_.script = std::move(data);
    interp_.bufferNull = false;  // the new buffer's pointer (sh 1001d7d6), the old one freed unless NULL (1001d694)
    interp_.pc = interp_.resume = 0;
    trace("load script " + name);
}

void Game::startScript(const std::string& name) {
    loadScript(name);
    state_ = states::Run;
}

void Game::applyConfigDefaults() { configDefaults(config_, volume_); }

void Game::setConfig(const Bytes& block) {
    // Read(stream, config, 0x10ad4) (Hiver 0x1000bfa2): as many bytes as the file has, up to the block's size.
    std::copy_n(block.begin(), std::min(block.size(), kConfigSize), config_.begin());
}

int32_t Game::configDword(size_t offset) const {
    // C: Nyanroid's check. Every caller passes a fixed offset inside the block (the DLLs' dword globals there).
    if (offset > kConfigSize || kConfigSize - offset < 4) fail(where() + ": config dword past the block");
    return static_cast<int32_t>(readLE32(&config_[offset]));
}

void Game::setConfigDword(size_t offset, int32_t value) {
    // C: Nyanroid's check, as configDword's.
    if (offset > kConfigSize || kConfigSize - offset < 4) fail(where() + ": config dword past the block");
    writeLE32(&config_[offset], static_cast<uint32_t>(value));
}

void Game::setSaveStore(std::shared_ptr<SaveStore> store) {
    if (store) saves_ = std::move(store);
}

namespace {

bool isSaveName(const std::string& path) { return path.compare(0, 5, "save/") == 0; }

// A save file opened as a stream (Nyanroid's: the store's bytes behind OpenStream's interface).
class SaveFile final : public RandomAccessFile {
public:
    explicit SaveFile(Bytes data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        // C: Nyanroid's check of RandomAccessFile's contract. Every reader of an opened file asks for at most its
        // size (readAll, or a header clamped to the size), as the DLL's Read(stream, buffer, GetSize()) does.
        if (offset > data_.size() || length > data_.size() - offset) fail("a read past the end of a save file");
        std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(offset), length, static_cast<uint8_t*>(dst));
    }

private:
    Bytes data_;
};

void checkSlot(size_t slot) {
    // C: Nyanroid's check. Every caller passes a fixed slot or one of the screens' own (0..15), as the DLL's code
    // indexes the overlay arrays S+0x434.. with its own constants.
    if (slot >= 16) fail("overlay slot " + std::to_string(slot) + " is not one of the 16");
}

}  // namespace

void Game::clearOverlay(size_t slot) {
    checkSlot(slot);
    // FUN_1000bcc0: DestroyLayer through a non-null pointer, then 0. A null one a store made non-null (Overlay::wild):
    // DestroyLayer reads [p + 4] (Himorogi 0x100085b6).
    if (!overlays[slot].present && overlays[slot].wild != 0) wildOverlay(slot, 4, "FUN_1000bcc0's DestroyLayer");
    if (overlays[slot].present) overlays[slot] = Overlay{};
}

bool Game::overlayHeld(size_t slot, uint32_t offset, const std::string& use) {
    checkSlot(slot);
    if (!overlays[slot].present && overlays[slot].wild != 0) wildOverlay(slot, offset, use);
    return overlays[slot].present;
}

void Game::wildOverlay(size_t slot, uint32_t offset, const std::string& use) {
    const uint32_t p = overlays[slot].wild;
    const std::string what = "overlay slot " + std::to_string(slot) + "'s layer pointer, 0x" + hex(p, 8) +
                             " since a store of the script's (globals.cpp writeDataByte), read through by " + use;
    // A: the dword [p + offset] (mod 2^32) is no-access for every placement: the first 64 KiB or from 0x7fff0000 up
    // (fault.hpp: FLOWERS.exe is not large-address aware).
    const uint64_t at = uint64_t{p} + offset;
    if (at < kUserLow || at + 4 > kUserEnd) crash(what + ": an access violation: the game ends");
    // B: an address some placement of the modules and blocks may map.
    fail(where() + ": " + what + " (B: what lies at 0x" + hex(static_cast<uint32_t>(at), 8) + " is not settled)");
}

void Game::loadOverlay(size_t slot, const std::string& path, int32_t x, int32_t y, int32_t alpha) {
    // Hiver 10007263..10007336 (slot 3): FUN_1000bcc0, CreateLayer(32 x 32) by the buffering mode, LoadImageLayer,
    // then S+0x434 / +0x634 = x / y, +0x834 / +0x1034 = GetWidth (vtbl+0x34), +0xa34 / +0x1234 = GetHeight
    // (vtbl+0x38), the alpha. The source x / y (+0xc34 / +0xe34) are not written: zero after a clear, kept when
    // the slot had no layer.
    clearOverlay(slot);
    Layer layer;
    createLayer(layer, 0x20, 0x20);
    loadImageLayer(*this, layer, path);
    Overlay& o = overlays[slot];
    o.present = true;  // a new layer: its own fields start afresh
    o.visible = true;
    o.image = path;
    o.fill = 0;
    o.missing = !layer.loaded;
    o.width = layer.width;
    o.height = layer.height;
    o.dstX = x;
    o.dstY = y;
    o.dstW = o.srcW = layer.width;
    o.dstH = o.srcH = layer.height;
    o.alpha = alpha;
}

void Game::fillOverlay(size_t slot, int32_t width, int32_t height, uint32_t argb, int32_t alpha) {
    // Hiver 1000fcf5..1000fd86 (slot 2): FUN_1000bcc0, FUN_1003e240(w, h), FillRectLayer, then S+0x83c / +0x103c =
    // GetWidth, +0xa3c / +0x123c = GetHeight, the alpha; no x / y store (also 100105ca.., 10010eb5.., 1003089e..).
    clearOverlay(slot);
    Overlay& o = overlays[slot];
    o.present = true;
    o.visible = true;
    o.image.clear();
    o.missing = false;
    o.fill = argb;
    o.width = o.dstW = o.srcW = width;
    o.height = o.dstH = o.srcH = height;
    o.alpha = alpha;
}

void Game::clearFadeLayer() {
    // FUN_1000bd30's DestroyLayer when the pointer is not zero: a number a script stored there is passed to it.
    if (fadePointerWild()) wildFadeLayerUse(*this, false, "the fade layer's clear (FUN_1000bd30)");
    fadeLayer = Overlay{};
}

void Game::makeFadeLayer() {
    clearFadeLayer();
    fadeLayer.present = true;
    fadeLayer.width = 0x500;
    fadeLayer.height = 0x2d0;
    fadeLayer.fill = 0xff000000u;
}

void Game::setTransitionType(int type) {
    if (!transition.started) transition.type = type;  // Himorogi 10009f90
}

void Game::endTransition() {
    if (transition.active && transition.started) transition.done = true;  // Himorogi 1000a010
}

void Game::moveMouseCursor(int x, int y) {
    host.cursorMoved = true;
    host.cursorX = x;
    host.cursorY = y;
    mouseMove(x, y);
}

uint32_t Game::rand() {
    holdrand_ = holdrand_ * 0x343fdu + 0x269ec3u;
    return (holdrand_ >> 16) & 0x7fffu;
}

void Game::resetInterpreter() {
    // Hiver FUN_1001d470: FUN_1001cf00 (the parts' layers and sounds), FUN_1000bd70 (variables, S+0x404,
    // the backlog), then the interpreter's bytes (1001d47d..). Automne FUN_1001a160 and Ete FUN_10019d60 store
    // their bytes first and then call the other two (sa 1001a2e1 / 1001a2e6, se 10019ec9 / 10019ece);
    // Printemps FUN_10019db0 stores its bytes, does FUN_1001cf00's work inline and calls FUN_1000b3e0 last
    // (1001a326). All three store constants and where two store the same byte (the window type S+0x423b0)
    // they store the same value, so every order leaves the same result; the sounds are freed in FUN_1001cf00's
    // order (SoundState::clearScene).
    for (auto& fn : registry_.reset_) fn(*this);
    // FUN_1000bd70's stores on S's other fields (its tables, the dwords and words no part keeps, the layer S+0x400).
    resetStateFields(*this);
    // FUN_1000bd70's core fields (Hiver 1000bd70; sp FUN_1000b3e0, se FUN_1000b700, sa FUN_1000b8d0): the
    // view flags S+0x423b1 / +0x423b2 (1000bd88 / 1000bd8e), S+0x18ca (1000bde4), S+0x404 (1000bebb), the
    // Enter latch S+0x423b3 (1000bf1d) and the 256 variables (1000bf23..1000bf30). (Its other stores are the
    // parts' or S's memory, resetStateFields: S+0..0x40c, S+0x41a..0x425; S+0x323ac is the name block's tables.)
    viewFlag1 = viewFlag2 = 0;
    logosAfterEnding = 0;
    effectFlag = 0;
    enterLatch_ = 0;
    vars_.fill(0);
    Interpreter& in = interp_;
    in.skip = in.autoMode = 0;   // +0x27b9, +0x27ba
    in.stashedSkip = in.stashedAuto = 0;  // +0x27bb, +0x27bc (1001d493 / 1001d499; Hiver's bytes)
    in.openedInGame = 0;         // +0x27b8
    in.fastForward = false;          // +0x2130
    in.choiceDepth = 0;              // +0x509
    in.windowShown = 1;              // +0x2245 = 1 (1001d53b)
    in.waitSub = 0;                  // +0x223d
    in.waitDuration = 0;             // +0x21fc
    in.replay = 0;                   // +0x1b0
    in.byteB8 = 0;                   // +0x1e6
    in.byte59 = 1;                   // +0x1e7
    in.creditsEnding = 0;            // +0x4f8
    resetInterpBytes(*this);         // its constants an overrun reached: +0x2208, +0x25be, +0x50a (interp_bytes.cpp)
}

uint32_t Game::dispatch(uint32_t pc) {
    const ByteSpan s = script();
    // The buffer ends with the loader's NUL (malloc(size + 1), zeroed: Hiver 0x1001d7c3..0x1001d7dc). At the NUL the
    // DLL dispatches op 00, whose header and text lie past the buffer; past it the step function reads its opcode
    // byte from past the buffer.
    if (pc >= s.size() - 1) {
        // A: past the buffer, at an address no placement of the heap block makes readable: the step function's
        // opcode read faults (an access violation; nothing catches it).
        if (pc >= s.size() && noAccessWherever(static_cast<uint32_t>(s.size()), pc)) {
            crash("pc " + hex(pc, 8) + " is past the script's buffer at memory that is no-access wherever the heap "
                  "puts it: the step function's opcode read [buffer + pc] (" + stepReadAddresses(volume_) +
                  ") is an access violation: the game ends");
        }
        // B: heap contents. What lies past the buffer (another heap block, its header, free space or an unmapped
        // page) is the heap's, which the binaries do not settle: the PC may run on or fault.
        diag_.errors.push_back(where() + ": ran past the end of the script (B: the bytes past the loader's buffer "
                                         "are heap contents)");
        state_ = states::Halt;
        return pc;
    }
    // D: an opcode the dispatcher has no case for (above its bound, sh 0x1001d919 `CMP EAX,0xc1; JA`, sp 0xba, se
    // 0xbe; or a table entry with no case): the default case's message box. It copies no header and reads nothing
    // past the opcode byte, and returns the pc it was given.
    if (!opcodeInfo(volume_, s[pc])) {
        messageBox(s[pc], pc);
        return pc;
    }
    Instruction ins;
    try {
        // The decoder's errors carry their own class (script.cpp): B for bytes read past the buffer, C for a length
        // byte under 4.
        ins = decodeInstruction(volume_, s.first(s.size() - 1), pc);
    } catch (const Error& e) {
        diag_.errors.push_back(where() + ": " + e.what());
        state_ = states::Halt;
        return pc;
    }
    if (tracing()) {
        std::string head;
        for (size_t i = 0; i < ins.length && pc + i < s.size(); ++i) head += hex(s[pc + i], 2) + " ";
        trace(hex(pc, 6) + " " + ins.info->name + " " + head);
    }
    // The handler's (or the dispatcher case's) first act: its header copied to its global (globals.hpp).
    globals.copyHeader(ins.op, s, pc);
    const OpHandler& handler = registry_.ops_[ins.op];
    if (handler) {
        try {
            return handler(*this, ins);
        } catch (const ProcessEnd&) {
            throw;  // A: the process ends (updateFrame's catch)
        } catch (const FrameHang&) {
            throw;  // the frame never ends (updateFrame's catch)
        } catch (const Error& e) {
            // B or C, labelled where it was thrown: the error and state 6.
            diag_.errors.push_back(std::string(e.what()));
            state_ = states::Halt;
            return pc;
        }
    }
    {
        // No handler in Nyanroid yet: count it and step over it. (C: Nyanroid's; every opcode of the four
        // dispatchers has a handler now, the eleven empty cases included, so neither path is reached.)
        ++diag_.unhandledOps[ins.op];
        if (ins.info->flow == Flow::Stall) {
            diag_.errors.push_back(where() + ": empty case " + hex(ins.op, 2) + " stalls the script");
            state_ = states::Halt;
            return pc;
        }
        return static_cast<uint32_t>(ins.next);
    }
}

namespace {

// The default case's swprintf (sh FUN_100334d0: _vswprintf_s into a 0x104-unit stack buffer) over the DLL's format,
// for the conversions it uses: flags '#' and '0', a width, 'd' and 'x'.
std::string formatBox(const std::string& format, std::initializer_list<uint32_t> args) {
    std::string out;
    auto arg = args.begin();
    for (size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%' || i + 1 >= format.size()) {
            out += format[i];
            continue;
        }
        bool alt = false, zero = false;
        size_t j = i + 1;
        for (; j < format.size() && (format[j] == '#' || format[j] == '0'); ++j) (format[j] == '#' ? alt : zero) = true;
        size_t width = 0;
        for (; j < format.size() && format[j] >= '0' && format[j] <= '9'; ++j) width = width * 10 + (format[j] - '0');
        if (j >= format.size()) break;
        const char conv = format[j];
        i = j;
        if (conv == '%') {
            out += '%';
            continue;
        }
        const uint32_t v = arg != args.end() ? *arg++ : 0;
        char digits[16];
        std::snprintf(digits, sizeof digits, conv == 'x' ? "%x" : "%d", conv == 'x' ? v : static_cast<int32_t>(v));
        std::string body = digits;
        const std::string prefix = conv == 'x' && alt && v != 0 ? "0x" : "";  // '#': 0x before a non-zero value
        const size_t used = prefix.size() + body.size();
        if (used < width) {
            if (zero) body.insert(0, width - used, '0');
            else out.append(width - used, ' ');
        }
        out += prefix + body;
    }
    return out;
}

}  // namespace

void Game::messageBox(uint8_t op, uint32_t pc) {
    // sh 0x1001e1ee..0x1001e215 (sp 1001ae23..1001ae4a, se 1001aa0c..1001aa33, sa 1001ae68..1001ae8f): swprintf of the
    // format (sh 0x10070310, sp 0x10064e34, se 0x10068e3c, sa 0x10069dac) with the opcode byte (zero-extended) and
    // the pc field (I+0x21e8, sp +0x1ffc, se +0x21e0, sa +0x21e4), then MessageBoxW(NULL, text, caption, MB_OK) with
    // the caption at sh 0x1007034c, sp 0x10064e70, se 0x10068e78, sa 0x10069de8. The pc field is the instruction's
    // address (the step function reads [pc], 0x1001d899): the script buffer's heap address plus the offset, which the
    // binaries do not settle (B); Nyanroid shows the offset in its place. The strings are read from the player's
    // Script.dll. The box has no owner window, so the game's window stays enabled and its input still reaches the
    // exports (latched when a frame next runs).
    uint32_t format = 0x10070310, caption = 0x1007034c;
    switch (volume_) {
    case Volume::Printemps: format = 0x10064e34, caption = 0x10064e70; break;
    case Volume::Ete: format = 0x10068e3c, caption = 0x10068e78; break;
    case Volume::Automne: format = 0x10069dac, caption = 0x10069de8; break;
    case Volume::Hiver: break;
    }
    boxOpen_ = true;
    frameFreezes();
    diag_.messageBox = formatBox(dllWideString(format), {op, pc});
    diag_.messageBoxCaption = dllWideString(caption);
    ++diag_.messageBoxes;
    diag_.errors.push_back(where() + ": opcode " + hex(op, 2) + " has no case in the dispatcher: its message box "
                           "(D: the frame waits in MessageBoxW until the player answers it)");
}

void Game::step() {
    // Hiver FUN_1001d880 (sp, se, sa the same): with the fast-forward flag clear at its entry (sh 0x1001d88a) one
    // instruction; with it set, a loop that dispatches until the flag is clear (sh 0x1001d8c0..0x1001d8e6: it tests
    // only the flag; the wait opcodes check it themselves). An error (Nyanroid's B / C stop) ends the loop here.
    // The PC's loop has no bound: a long run of it is one long frame. Nyanroid runs kStepSlice instructions of it per
    // call and leaves the frame open (frameOpen_) for the next updateFrame to run on, which calls this again.
    const size_t errors = diag_.errors.size();
    const bool continuing = frameOpen_;
    frameOpen_ = false;
    if (!continuing) loop_ = LoopWatch{};
    const bool loop = continuing || interp_.fastForward;
    for (size_t count = 0;;) {
        const uint32_t at = interp_.pc;
        const bool pure = pureInstruction(interp_.script, at);
        interp_.pc = dispatch(interp_.pc);
        if (boxOpen_) {
            // The default case's message box: without a fast-forward the step returns after it (the frame goes on
            // when the box closes). With one, the loop dispatches the same opcode again in the same frame, so the box
            // comes back at every OK and the frame never ends (sh 0x1001d8b6..0x1001d8e4).
            if (loop)
                hang("the dispatcher's message box under a fast-forward: the step function's loop dispatches the same "
                     "opcode again after every OK, inside the same frame (" + stepReadAddresses(volume_) + ")");
            return;
        }
        if (!loop || diag_.errors.size() != errors || !interp_.fastForward) return;
        if (++loop_.run > kWatchAfter) watchLoop(pure);
        if (loop_.run == kWarnAfter && !loop_.warned) {
            loop_.warned = true;
            diag_.warnings.push_back(where() + ": a fast-forward has run " + std::to_string(kWarnAfter) +
                                     " instructions in one frame and goes on: the step function's loop (" +
                                     stepLoopAddresses(volume_) + ") leaves the frame only when the flag clears, "
                                     "which may be never (not reported as a hang: no state of the pure ops came back)");
        }
        if (++count == kStepSlice) {
            // A long frame: the PC's loop runs on in this frame (frameOpen()).
            frameOpen_ = true;
            if (!continuing) frameFreezes();
            return;
        }
    }
}

void Game::watchLoop(bool pure) {
    // Under a fast-forward the loop sees nothing from outside the frame (the input is not latched, the clock is read
    // only by ops other than the pure ones), so once only pure ops run, the pc and the variables decide every later
    // instruction: a state that comes back proves the loop never ends (the PC's frame never ends: a hang). Brent's
    // search: the state is kept at steps 1, 2, 4, 8 ... after the last keep and compared with each later one; any other
    // op starts it again. A run that comes back to no state (a loop that counts to its end) is never called a hang:
    // it runs on, slice by slice, as the PC's long frame does. A long loop with other ops in it is not reported (it
    // runs on, the same behaviour); after kWarnAfter instructions a long frame gives one warning.
    if (!pure) {
        loop_.valid = false;
        return;
    }
    if (loop_.valid && interp_.pc == loop_.pc && vars_ == loop_.vars) {
        hang("an endless loop under a fast-forward: ops 04 / 05 / 06..0b / 0d alone brought the pc (" +
             hex(interp_.pc, 6) + ") and the 256 variables back to a state they had, so the step function's loop (" +
             stepLoopAddresses(volume_) + ") never leaves the frame");
    }
    if (!loop_.valid || ++loop_.steps == loop_.limit) {
        loop_.limit = loop_.valid ? loop_.limit * 2 : 1;
        loop_.valid = true;
        loop_.steps = 0;
        loop_.pc = interp_.pc;
        loop_.vars = vars_;
    }
}

uint32_t Game::varPlace(uint32_t index) {
    // The DLLs index S + vars + 4 * index with no bound (ops 04 / 05 by the u16 at +2: Hiver 0x1001d9af,
    // 0x1001e505; ops 06..0b by the u32 at +4: the compares, Hiver 0x1001e553..0x1001e733). 4 * index wraps at
    // 2^32, so an index that differs by a multiple of 2^30 is the same variable (a u32 index of ops 06..0b).
    const DllLayout& d = dllLayout(volume_);
    const uint32_t offset = d.vars + 4 * index;  // the DLL's 32-bit address arithmetic
    // Inside the state block S the dword is S's, as nameByte's view of it holds it (state_scene.hpp): G's name block
    // (the variables lie at S + d.vars = the block + names.vars in all four: Hiver S+0x31fac = 0x3192c + 0x680, Ete
    // 0x31f64, Printemps 0x32558 = 0x318d8 + 0xc80), the dword and the two 0x8000-byte tables after the variables
    // (indices 256..0x4100: the dword G+0x323ac and on, sp G+0x32958), the name buffers before them (an index that
    // wraps: 0x3fffffff is the extra name's last four bytes), the backlog block before the background name (its
    // count and its text, name and voice columns, 0x30004 bytes: Hiver indices 0x3fff3e5f..0x3ffffe5f wrap onto
    // S+0x1928..0x3192b), S's fields below the backlog's count (S+0..0x1927: the overlays' values, the state bytes,
    // the rectangles, the animated sprites ...) and those from G's window type on (S+0x423b0, the index 0x4101 and
    // up: the view flags, the Enter latch and the choice-snapshot stack to S's end), each read and stored as the PC
    // does (stateByte). S's size and the variables' base are multiples of 4, so no dword straddles S's ends.
    const NameBlock& names = nameBlock(volume_);
    if (offset <= d.stateSize - 4) return offset - (d.vars - names.vars);
    const std::string what = "variable " + std::to_string(index) + " (S + 0x" + hex(offset, 1) + ")";
    // A: no-access wherever the heap puts S (only a u32 index of ops 06..0b reaches it).
    if (noAccessWherever(d.stateSize, offset)) {
        crash(what + " is no-access wherever the heap puts the state block: ops 06..0b's compare (" +
              hex(d.compareFirst, 8) + ".." + hex(d.compareLast, 8) + ") is an access violation: the game ends");
    }
    // B: past S, in memory the heap's layout decides (another block, free space or an unmapped page).
    fail(where() + ": " + what + " is past the state block (B: heap memory the binaries do not settle)");
}

int32_t Game::readVar(uint32_t index) {
    const uint32_t alias = index & 0x3fffffffu;
    if (alias < vars_.size()) return vars_[alias];
    // The dword as the DLL's MOV reads it (little endian, nameDword).
    return static_cast<int32_t>(nameDword(*this, varPlace(index)));
}

void Game::writeVar(uint32_t index, int32_t value) {
    const uint32_t alias = index & 0x3fffffffu;
    if (alias < vars_.size()) {
        vars_[alias] = value;
        return;
    }
    // One MOV: the dword's four bytes at once (nameDword: a pointer field of S is replaced as a whole).
    setNameDword(*this, varPlace(index), static_cast<uint32_t>(value));
}

namespace {

// "config + 0x10b60 (Script.dll + 0x8bb18)", or "config - 0x5a0 (...)" for an offset that wrapped below the block.
std::string configWhat(uint32_t offset32, uint32_t rva) {
    const int64_t signedOffset = static_cast<int32_t>(offset32);
    return "config " + std::string(signedOffset < 0 ? "- 0x" : "+ 0x") +
           hex(static_cast<uint32_t>(signedOffset < 0 ? -signedOffset : signedOffset), 1) + " (Script.dll + 0x" +
           hex(rva, 1) + ")";
}

}  // namespace

ByteRead Game::readDllByte(uint32_t rva, const std::string& what, const std::string& access) const {
    const DllLayout& d = dllLayout(volume_);
    ByteRead r;
    if (rva >= d.dataBegin && rva < d.dataEnd) {
        // .data: another global of Script.dll. The read cannot fault (read / write pages); its byte is the global's as
        // the run left it, read from Nyanroid's field for it (globals.hpp's layout: exact); a value the binaries do
        // not settle (a heap address, the shell's folder path) is B; the static CRT's data and the module's constant
        // tables Nyanroid does not keep as the DLL's bytes (C: the PC reads them and runs on).
        const DataRead b = readDataByte(*this, 0x10000000u + rva);
        if (b.value) {
            r.value = *b.value;
            return r;
        }
        r.kind = ByteRead::Unknown;
        r.why = what + " is on Script.dll's .data: " + b.why;
        return r;
    }
    if (globals.inAdd(rva)) {
        // The older games' .add (read / write): its bytes as the run left them (DllGlobals::loadAdd, writeDllByte).
        r.value = globals.addByte(rva);
        return r;
    }
    if (rva < d.imageSize) {
        // The image's other parts: the read cannot fault (every page is readable); the module's byte, the same
        // wherever it is loaded, except the loader's and the fan patch's.
        const ImagePlace place = placeInImage(*files_, volume_, rva, fanPatch_.image);
        if (place.value) {
            r.value = *place.value;
            return r;
        }
        r.kind = ByteRead::Unknown;
        r.why = what + " lies in Script.dll's " + place.section + ", on " + place.unsettled +
                " (B: a byte the binaries do not settle)";
        return r;
    }
    // A: past the image, at an address no placement of the DLL makes accessible.
    if (noAccessWherever(d.imageSize, rva)) {
        crash(what + " is no-access wherever Script.dll is loaded: " + access +
              " there is an access violation: the game ends");
    }
    // B: past the image, in memory whose mapping depends on where the DLL and the other modules and blocks sit.
    r.kind = ByteRead::MayFault;
    r.why = what + " is past Script.dll's image (B: memory the binaries do not settle; " + access + " may fault)";
    return r;
}

ByteRead Game::readDllByteAsLoaded(uint32_t rva, const std::string& what, const std::string& access) const {
    // The older games' .add as the loader mapped it (the file's bytes; placeInImage), for a copy made at Initialize
    // before any script ran: the interpreter constructor's LOGFONT faces.
    if (globals.inAdd(rva)) {
        ByteRead r;
        if (const std::optional<uint8_t> b = placeInImage(*files_, volume_, rva, fanPatch_.image).value) {
            r.value = *b;
        } else {
            r.kind = ByteRead::Unknown;
            r.why = what + " lies in Script.dll's .add, past the file's bytes (C: Nyanroid's check)";
        }
        return r;
    }
    return readDllByte(rva, what, access);
}

std::string Game::liveFace(uint32_t va) const {
    // A constructor's wsprintfW(lfFaceName, string) (sh load / save screens 1000caff / 10017cfc, backlog 10001146;
    // sp 1000c08a / 100152ac / 10001114, se 1000c39a / 100149ac / 10001114, sa 1000c5ca / 10014d9c / 10001144): the
    // DLL's string as the run has left it. Hiver's lie in .rdata: the file's (logFont's rule).
    const uint32_t rva = va - 0x10000000u;
    if (!globals.inAdd(rva)) return dllWideString(va);
    // The older games' .add is writable (DllGlobals): WCHAR by WCHAR to its NUL (the strings sit at +0 and +0x30 of
    // its 0x1000 bytes, so the 32 units read before the stop below stay inside it).
    std::string out;
    for (uint32_t j = 0;; ++j) {
        const uint32_t o = rva + 2 * j;
        const uint32_t u = globals.addByte(o) | uint32_t{globals.addByte(o + 1)} << 8;
        if (u == 0) break;
        // B: a '%' (a store put it there; the installed strings have none) is a directive to wsprintfW, user32's
        // (the OS's) formatter, which takes it with the arguments past the format the caller never pushed (its stack's
        // bytes); a name of 32 WCHARs or more leaves lfFaceName without a NUL (wsprintfW's copy and its NUL run into
        // the object's next fields), which the font's creation then takes as the OS's font mapper does.
        if (u == '%' || j >= 31)
            fail(where() + ": the face name's string at 0x" + hex(va, 8) +
                 (u == '%' ? " holds a '%': wsprintfW (user32) formats it with arguments the caller did not pass"
                           : " is 32 WCHARs or longer: wsprintfW runs past lfFaceName, and the font is made from a "
                             "face name with no NUL") +
                 " (B: the OS's formatter and font mapper, and the caller's stack, are not settled by the binaries)");
        appendWideUnit(out, u);
    }
    return out;
}

void Game::writeDllByte(uint32_t rva, uint8_t value, const std::string& what, const std::string& access) {
    const DllLayout& d = dllLayout(volume_);
    if (rva >= d.dataBegin && rva < d.dataEnd) {
        // .data: the store lands and the PC runs on. Where Nyanroid keeps the global (globals.hpp's layout) its field
        // changes as the PC's byte does and the game runs on (exact); a heap pointer changed is B; the static CRT's
        // data and the module's constant tables are C.
        const DataStore s = writeDataByte(*this, 0x10000000u + rva, value);
        if (s.done) return;
        fail(where() + ": " + what + " is on Script.dll's .data: " + s.why);
    }
    if (globals.inAdd(rva)) {
        // The older games' .add (writable): the byte changes and the game runs on. Its readers are the constructors'
        // wsprintfW of the two face strings (liveFace), which read the changed bytes from here.
        globals.setAddByte(rva, value);
        return;
    }
    if (rva < d.imageSize) {
        const ImagePlace place = placeInImage(*files_, volume_, rva, fanPatch_.image);
        // A: a read-only page (the headers, .text, .rdata, .rsrc, .reloc, the older games' .patch): their protection
        // is the section's for the whole run (fault.hpp DllLayout), so the store is an access violation wherever the
        // DLL is loaded.
        if (place.kind == ImagePlace::ReadOnly) {
            crash(what + " lies in Script.dll's read-only " + place.section + ": " + access +
                  " there is an access violation: the game ends");
        }
        // C: Nyanroid's check: .data and .add are the image's only writable parts (handled above).
        fail(where() + ": " + what + " lies in Script.dll's writable " + place.section +
             ", which Nyanroid does not keep (C: Nyanroid's check)");
    }
    // A: past the image, at an address no placement of the DLL makes accessible.
    if (noAccessWherever(d.imageSize, rva)) {
        crash(what + " is no-access wherever Script.dll is loaded: " + access +
              " there is an access violation: the game ends");
    }
    // B: past the image, in memory whose mapping depends on where the DLL and the other modules and blocks sit.
    fail(where() + ": " + what + " is past Script.dll's image (B: memory the binaries do not settle; " + access +
         " may fault or change another module's or block's byte)");
}

ByteRead Game::readConfig(size_t offset, const std::string& access, const std::string& name) const {
    // The block is a .data global of Script.dll, indexed with no bound; the offset taken mod 2^32 as the DLL's
    // address arithmetic does (a caller's negative index wraps the same way, and a 32-bit index that wraps lands
    // back in the block: read flag 0xffffffff is the byte before the flags).
    const uint32_t offset32 = static_cast<uint32_t>(offset);
    if (offset32 < config_.size()) {
        ByteRead r;
        r.value = config_[offset32];
        return r;
    }
    const uint32_t rva = dllLayout(volume_).config + offset32;
    return readDllByte(rva, name + configWhat(offset32, rva), access);
}

uint8_t Game::configByte(size_t offset) const {
    const ByteRead r = readConfig(offset);
    // B or C, as readDllByte says: the error and state 6.
    if (r.kind != ByteRead::Known) fail(where() + ": " + r.why);
    return r.value;
}

void Game::setConfigByte(size_t offset, uint8_t value, const std::string& access, const std::string& name) {
    const uint32_t offset32 = static_cast<uint32_t>(offset);
    if (offset32 < config_.size()) {
        config_[offset32] = value;
        return;
    }
    const uint32_t rva = dllLayout(volume_).config + offset32;
    writeDllByte(rva, value, name + configWhat(offset32, rva), access);
}

namespace {

// The read-flag table: 0x10000 bytes at Hiver 0x1007ba18 (config + 0xa60); Printemps, Ete, Automne config + 0xa5f
// (sp 0x100707b7, se 0x10074817, sa 0x10075897). Global: config.dat holds them, never a save. The DLLs index it with
// the 32-bit message id and no bound at every site (sh FUN_1001e4a0, op 00, op 0c, op 27, the buttons, Ctrl, both
// loops: `[reg + 0x1007ba18]`, sixteen in Hiver; the fan patch's d3d9 0x1001dc31); the shipped ids stay under 0x4000.
// An id past the 0x10ad4-byte block is Script.dll's byte there by the shared rule (readDllByte / writeDllByte).
constexpr const char* kReadFlagRead = "the read-flag access [id + flags] (sh 0x1001e4ca, the skip test, and the others)";
constexpr const char* kReadFlagStore = "the read-flag store [id + flags] = 1 (op 0c and the others)";

std::string readFlagName(uint32_t id) { return "read flag 0x" + hex(id, 8) + " at "; }

}  // namespace

uint8_t Game::readFlag(uint32_t id) const {
    const uint32_t offset = static_cast<uint32_t>(configOffset(0xa60, 0xa5f)) + id;  // mod 2^32, as the DLL's
    const ByteRead r = readConfig(offset, kReadFlagRead, readFlagName(id));
    if (r.kind != ByteRead::Known) fail(where() + ": " + r.why);
    return r.value;
}

void Game::setReadFlag(uint32_t id, uint8_t value) {
    const uint32_t offset = static_cast<uint32_t>(configOffset(0xa60, 0xa5f)) + id;
    setConfigByte(offset, value, kReadFlagStore, readFlagName(id));
}

bool Game::skipping() {
    // Hiver FUN_1001e4a0: config + 3 is 0x1007afbb.
    const uint8_t unread = config_[3];
    // The skip byte against 1 (`CMP [I+0x27b9],AL` with AL = 1 both times: sh 1001e4af / 1001e4bc, sp 1001b0bf /
    // 1001b0cc, se 1001acbf / 1001accc, sa 1001b12f / 1001b13c; the voice op's inline copy the same: sh 10021bf5 /
    // 10021c06, sp 1001e30d / 1001e31e, se 1001e16d / 1001e17e, sa 1001e7fd / 1001e80e).
    if (unread == 1) return interp_.skip == 1;
    if (unread == 0 && interp_.skip == 1) return readFlag(interp_.messageId) != 0;
    return false;
}

void Game::beginTransition(uint32_t ms) {
    // Himorogi 10009fd0: nothing while one is active; else active, done 0, the duration (0 becomes 1),
    // not started (the thread loop starts it after this frame's UpdateFrame).
    if (transition.active) return;
    transition.active = true;
    transition.started = false;
    transition.done = false;
    transition.duration = ms ? ms : 1;
}

std::shared_ptr<RandomAccessFile> Game::open(const std::string& path) {
    if (isSaveName(path)) {
        std::optional<Bytes> data = saves_->read(path);
        return data ? std::make_shared<SaveFile>(std::move(*data)) : nullptr;
    }
    auto f = files_->open(path);
    if (!f) noteMissing(path);
    return f;
}

bool Game::exists(const std::string& path) const {
    if (isSaveName(path)) return saves_->exists(path);
    return files_->open(path) != nullptr;
}

void Game::writeConfig() {
    // Hiver FUN_10008890 (sp FUN_10008570, se FUN_10008440, sa FUN_10008620): config + 0 = (GetWindowMode() == 1)
    // (10008891..100088a4), OpenStream(L"save/config.dat", 2) (100088a9), Write(config, 0x10ad4) when it opened
    // (100088c6), CloseStream (100088cc).
    config_[0] = windowMode() == 1;
    configDirty_ = true;
    // A stream that does not open writes nothing and the caller goes on (100088b4).
    if (!saves_->write("save/config.dat", config_)) diag_.warnings.push_back("save/config.dat could not be written");
}

std::string Game::dllString(uint32_t va) const {
    // The bytes as the DLL's code reads them now (globals.hpp liveImageByte: .data's and .add's as the run left them,
    // a store of the script's into one of the game's tables included; elsewhere the file's), to the NUL.
    std::string out;
    for (uint32_t a = va;; ++a) {
        const std::optional<uint8_t> b = liveImageByte(*this, a);
        if (!b || *b == 0) break;
        out.push_back(static_cast<char>(*b));
    }
    return out;
}

std::string Game::dllWideString(uint32_t va) const {
    // .data's bytes as the run left them (liveImageByte); the older games' .add as loaded (its two faces, which the
    // interpreter's constructor copied at Initialize, before any script ran: logFont; a constructor that runs later
    // reads the live ones, liveFace); elsewhere the file's.
    std::string out;
    const auto& dll = files_->scriptDll();
    auto byteAt = [&](uint32_t a) -> std::optional<uint8_t> {
        if (globals.inAdd(a - 0x10000000u)) return dll ? dll->read8(a) : std::nullopt;
        return liveImageByte(*this, a);
    };
    for (uint32_t a = va;; a += 2) {
        auto lo = byteAt(a), hi = byteAt(a + 1);
        if (!lo || !hi) break;
        const uint32_t u = *lo | (uint32_t{*hi} << 8);
        if (u == 0) break;
        appendWideUnit(out, u);
    }
    return out;
}

const char* Game::opcodeStatus(uint8_t op) const {
    return registry_.ops_[op] ? registry_.status_[op] : "Missing";
}

void Game::trace(const std::string& line) {
    if (traceSink_) traceSink_(line);
}

std::string Game::where() const { return interp_.scriptName + "@" + hex(interp_.pc, 6); }

uint8_t Game::u8(const Instruction& ins, size_t k) const {
    const size_t at = ins.offset + k;
    // B: heap contents. The field lies a few bytes past the loader's buffer, in the heap block after it (or its
    // header, or free space): the PC reads whatever is there and may run on or fault.
    if (at >= interp_.script.size()) fail(where() + ": field past the end of the script (B: heap contents)");
    return interp_.script[at];
}

uint16_t Game::u16(const Instruction& ins, size_t k) const {
    return static_cast<uint16_t>(u8(ins, k) | (u8(ins, k + 1) << 8));
}

uint32_t Game::u32(const Instruction& ins, size_t k) const {
    return uint32_t{u8(ins, k)} | (uint32_t{u8(ins, k + 1)} << 8) | (uint32_t{u8(ins, k + 2)} << 16) |
           (uint32_t{u8(ins, k + 3)} << 24);
}

std::string Game::stringOf(const Instruction& ins) const {
    // B: heap contents, as u8's (the string is copied from past the loader's buffer).
    if (ins.stringOffset + ins.stringLength > interp_.script.size())
        fail(where() + ": string past the end of the script (B: heap contents)");
    return std::string(reinterpret_cast<const char*>(&interp_.script[ins.stringOffset]), ins.stringLength);
}

std::string Game::textOf(const Instruction& ins) const {
    std::string s = stringOf(ins);
    const size_t nul = s.find('\0');
    if (nul != std::string::npos) s.resize(nul);
    return s;
}

std::vector<std::string> Game::upcomingFiles(size_t maxInstructions) const {
    std::vector<std::string> out;
    const ByteSpan code = script();
    auto add = [&](std::string path) {
        if (std::find(out.begin(), out.end(), path) != out.end() || !files_->locate(path)) return;
        out.push_back(std::move(path));
    };
    size_t pc = interp_.pc;
    for (size_t n = 0; n < maxInstructions && pc < code.size(); ++n) {
        Instruction ins;
        try {
            ins = decodeInstruction(volume_, code, pc);
        } catch (const std::exception&) {
            break;
        }
        if (!ins.info || ins.info->flow == Flow::LoadScript || ins.info->flow == Flow::Stall) break;
        if (ins.stringLength && ins.stringOffset + ins.stringLength <= code.size()) {
            std::string name(reinterpret_cast<const char*>(&code[ins.stringOffset]), ins.stringLength);
            const size_t nul = name.find('\0');
            if (nul != std::string::npos) name.resize(nul);
            if (!name.empty()) {
                switch (ins.op) {
                case 0x0f:
                case 0x10:
                case 0xae: add("bgimage/" + name); break;
                case 0x12:
                case 0xb4: add("fgimage/" + name); break;
                case 0x9c:
                    add("bgimage/" + name);
                    add("fgimage/" + name);
                    break;
                case 0x22: add("bgm/" + name + ".ogg"); break;
                case 0x28: add("se/" + name + ".ogg"); break;
                default: break;
                }
            }
        }
        if (ins.info->flow == Flow::Jump) {
            const std::vector<uint32_t> to = jumpTargets(ins, code);
            if (to.size() != 1 || to[0] >= code.size()) break;
            pc = to[0];
            continue;
        }
        if (ins.next <= pc) break;
        pc = ins.next;
    }
    return out;
}

}  // namespace nyan::ig
