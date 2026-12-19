#include "nyan/ig/host.hpp"

#include <algorithm>

#include "nyan/ig/game.hpp"
#include "nyan/ig/pe_image.hpp"
#include "nyan/ig/screens.hpp"

namespace nyan::ig {

namespace {

bool isHiver(const Game& g) { return g.volume() == Volume::Hiver; }

// The text state reaches FUN_10025600 (sh 10028de5 / the page loop's): the ADV or page loop runs (sp: any window
// type but 0 is the page loop; the others only types 0 and 1), not its fast-forward branch.
bool textLoopRuns(const Game& g) {
    if (g.interp().fastForward) return false;
    return g.volume() == Volume::Printemps || g.text.windowType == 0 || g.text.windowType == 1;
}

// Hiver's click wait with buttons (FUN_10026dc0 10026e4f..10026e5e): waiting (sub-state 1) in op 54's mode 2.
bool clickWaitButtons(const Game& g) {
    return isHiver(g) && !g.interp().fastForward && g.interp().waitSub == 1 && g.text.clickWaitMode == 2;
}

// Hiver's search at its pointer step (FUN_1002fde0 sub-states 0 and 2 call FUN_10025c00). In the older games the
// search's state has no case (nothing runs).
bool searchButtons(const Game& g) {
    const SearchState& s = g.misc.search;
    return isHiver(g) && !s.maskFault && (s.sub == 0 || s.sub == 2);
}

// The UTF-16LE string at `va` in the exe, as UTF-8 ("" outside the file).
std::string wideAt(const PeImage& pe, uint32_t va) {
    std::string out;
    const std::optional<size_t> at = pe.offsetOf(va);
    if (!at) return out;
    const Bytes& b = pe.bytes();
    for (size_t o = *at; o + 1 < b.size(); o += 2) {
        uint32_t u = readLE16(&b[o]);
        if (u == 0) break;
        if (u >= 0xd800 && u < 0xdc00 && o + 3 < b.size()) {
            const uint32_t lo = readLE16(&b[o + 2]);
            if (lo >= 0xdc00 && lo < 0xe000) {
                u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
                o += 2;
            }
        }
        if (u < 0x80) {
            out += static_cast<char>(u);
        } else if (u < 0x800) {
            out += static_cast<char>(0xc0 | (u >> 6));
            out += static_cast<char>(0x80 | (u & 0x3f));
        } else if (u < 0x10000) {
            out += static_cast<char>(0xe0 | (u >> 12));
            out += static_cast<char>(0x80 | ((u >> 6) & 0x3f));
            out += static_cast<char>(0x80 | (u & 0x3f));
        } else {
            out += static_cast<char>(0xf0 | (u >> 18));
            out += static_cast<char>(0x80 | ((u >> 12) & 0x3f));
            out += static_cast<char>(0x80 | ((u >> 6) & 0x3f));
            out += static_cast<char>(0x80 | (u & 0x3f));
        }
    }
    return out;
}

// The first place in `code` where `pattern` matches (-1 in the pattern: any byte), from `from`; npos if none.
size_t findPattern(const Bytes& code, size_t from, std::initializer_list<int> pattern) {
    const size_t n = pattern.size();
    for (size_t i = from; i + n <= code.size(); ++i) {
        size_t k = 0;
        for (int p : pattern) {
            if (p >= 0 && code[i + k] != static_cast<uint8_t>(p)) break;
            ++k;
        }
        if (k == n) return i;
    }
    return std::string::npos;
}

}  // namespace

bool storyRuns(const Game& game) {
    if (!game.running() || game.crashed() || game.hung()) return false;
    const Volume v = game.volume();
    const uint8_t s = game.state();
    switch (s) {
    case states::Run:
    case states::Text:
    case states::SceneChange:
    case states::Wait:
    case states::Choice:
    case states::SeWait:
    case states::ClickWait:
    case states::LayerTween:
    case states::Movie:
    case states::Flash: return true;
    default: break;
    }
    return s == stateFor(v, StateKind::Search) || s == stateFor(v, StateKind::Op62) ||
           s == stateFor(v, StateKind::Op63) || s == stateFor(v, StateKind::WindowFade);
}

bool windowButtonsRun(Game& game) {
    // The quit dialog: UpdateFrame runs no state switch while the exit is requested (vm.md 2.1).
    if (!game.running() || game.crashed() || game.frozen() || game.exitRequested()) return false;
    const Interpreter& in = game.interp();
    switch (game.state()) {
    case states::Text:
        // The right button hides a shown window (`CMP AL,1`), a hidden one (0) waits for a click: either way the
        // buttons do not run; any other value runs them (sh 10028d53..10028de5).
        return textLoopRuns(game) && in.windowShown != 0;
    case states::Choice:
        return game.choice.subState == 2 && in.windowShown != 0 && game.choice.buttonsCalled(game);
    case states::ClickWait: return clickWaitButtons(game);
    default: break;
    }
    return game.state() == stateFor(game.volume(), StateKind::Search) && searchButtons(game);
}

bool pressWindowButton(Game& game, HostButton button, bool waits) {
    if (!storyRuns(game)) return false;
    if (!waits && !windowButtonsRun(game)) return false;
    TextState& t = game.text;
    t.hostButton = static_cast<uint8_t>(button);
    t.hostButtonWaits = waits;
    t.hostTitlePick = false;
    return true;
}

void afterHostFrame(Game& game) {
    TextState& t = game.text;
    if (t.hostButton == 0 || (t.hostButtonWaits && storyRuns(game))) return;
    t.hostButton = 0;
    t.hostButtonWaits = false;
    t.hostTitlePick = false;
}

bool hostReturnToTitle(Game& game) {
    if (!pressWindowButton(game, HostButton::ExitMenu, false)) return false;
    game.text.hostTitlePick = true;
    return true;
}

bool placeSaveable(Game& game) {
    if (!game.running() || game.crashed() || game.frozen() || game.exitRequested()) return false;
    // An ending replay: buttons 8..11 (sp 7..10), the saves and loads, are off (FUN_10025600's rules).
    if (game.interp().replay != 0) return false;
    switch (game.state()) {
    case states::Text: return textLoopRuns(game);
    case states::Choice: return game.choice.subState == 2 && game.choice.buttonsCalled(game);
    case states::ClickWait: return clickWaitButtons(game);
    default: break;
    }
    return game.state() == stateFor(game.volume(), StateKind::Search) && searchButtons(game);
}

std::optional<Bytes> keepPlace(Game& game) {
    if (!placeSaveable(game)) return std::nullopt;
    // The save screen's YES (sh 10018c31..10018d21) as window button 10 would have led to it: S+0x419 = the state
    // (the blob's byte 4), the writer, the date. The writer fills the live blob (.bss) and the date stamps it: both
    // put back, so the game sees nothing of it.
    Bytes live = game.saveData.liveBlob;
    const size_t errors = game.diagnostics().errors.size();
    std::optional<Bytes> blob;
    try {
        Bytes b = serializeState(game);
        if (b.size() > 4) b[4] = game.state();
        stampSaveDate(game, b);
        blob = std::move(b);
    } catch (const Error&) {
        blob.reset();
    }
    game.saveData.liveBlob = std::move(live);
    // A field the writer refused (Nyanroid's check, an error) is the save's own: not this kept place's.
    if (game.diagnostics().errors.size() != errors) {
        game.diagnostics().errors.resize(errors);
        return std::nullopt;
    }
    if (!blob) return std::nullopt;
    return saveFileBytes(nullptr, *blob);
}

bool resumePlace(Game& game, const Bytes& file) {
    const std::optional<Bytes> blob = saveFileBlob(game, file);
    if (!blob) return false;
    // The boot's window mode (state 0's constructor), which the logos would have applied.
    applyBootWindowMode(game);
    // The load screen's YES (sh 1000dcd4..1000dd67): the file into the live blob, the restore with the redraw for
    // the saved state, then (after its fade) the saved script entered with its state (FUN_1000ef00).
    game.saveData.liveBlob = *blob;
    restoreSave(game, *blob, LoadPath::Screen);
    enterSavedScript(game, *blob, LoadPath::Screen);
    return true;
}

std::optional<ExeStartup> readExeStartup(const PeImage& exe) {
    const PeImage::Section* text = exe.section(".text");
    if (!text) return std::nullopt;
    const Bytes& b = exe.bytes();
    const size_t begin = text->fileOffset, end = std::min<size_t>(b.size(), size_t{text->fileOffset} + text->fileSize);
    if (begin >= end) return std::nullopt;
    const Bytes code(b.begin() + static_cast<std::ptrdiff_t>(begin), b.begin() + static_cast<std::ptrdiff_t>(end));
    ExeStartup s;
    // CreateMutexW(NULL, TRUE, name) (0x4019cf..0x4019dd): PUSH name; PUSH 1; PUSH 0.
    for (size_t at = 0; (at = findPattern(code, at, {0x68, -1, -1, -1, -1, 0x6a, 0x01, 0x6a, 0x00})) != std::string::npos;
         ++at) {
        const std::string name = wideAt(exe, readLE32(&code[at + 1]));
        if (!name.empty()) {
            s.mutexName = name;
            break;
        }
    }
    // CreateWindowExW(0, class, title, 0x10ca0000, ...) (0x401ff6..0x402007): PUSH 0x10ca0000; PUSH title;
    // PUSH class; PUSH 0; CALL [CreateWindowExW].
    const size_t create = findPattern(code, 0, {0x68, 0x00, 0x00, 0xca, 0x10, 0x68, -1, -1, -1, -1, 0x68, -1, -1, -1,
                                                -1, 0x6a, 0x00, 0xff, 0x15});
    if (create == std::string::npos || s.mutexName.empty()) return std::nullopt;
    s.windowTitle = wideAt(exe, readLE32(&code[create + 6]));
    // The client size the window function reads first (0x401f83 / 0x401f88: MOV EAX,[0x433d78]; MOV ECX,[0x433d7c]),
    // before AdjustWindowRectEx's style push.
    const size_t adjust = findPattern(code, 0, {0x68, 0x00, 0x00, 0xca, 0x10});
    const size_t from = adjust >= 0x40 ? adjust - 0x40 : 0;
    const size_t size = findPattern(code, from, {0xa1, -1, -1, -1, -1, 0x8b, 0x0d, -1, -1, -1, -1});
    if (size != std::string::npos && size < adjust) {
        const std::optional<uint32_t> w = exe.read32(readLE32(&code[size + 1]));
        const std::optional<uint32_t> h = exe.read32(readLE32(&code[size + 7]));
        if (w && h) {
            s.clientWidth = static_cast<int32_t>(*w);
            s.clientHeight = static_cast<int32_t>(*h);
        }
    }
    // The small-display MessageBoxW (0x401b40..0x401b4e): PUSH 0x30; PUSH caption; PUSH text; PUSH 0; CALL EDI.
    const size_t box = findPattern(code, 0, {0x6a, 0x30, 0x68, -1, -1, -1, -1, 0x68, -1, -1, -1, -1, 0x6a, 0x00, 0xff,
                                             0xd7});
    if (box != std::string::npos) {
        s.warningCaption = wideAt(exe, readLE32(&code[box + 3]));
        s.warningText = wideAt(exe, readLE32(&code[box + 8]));
    }
    return s;
}

bool shrinkForDisplay(ExeStartup& s, int width, int height) {
    // GetSystemMetrics(SM_CXSCREEN) against the client width (0x401b38, signed JGE).
    if (width < s.clientWidth) {
        s.clientWidth = width;
        // (w + (w >> 31 & 15)) >> 4, then * 9 (0x401b50..0x401b5b).
        s.clientHeight = (width / 16) * 9;
        return true;
    }
    // GetSystemMetrics(SM_CYSCREEN) against 0x2d0 (0x401b6f): 1024 x 576 (0x401b86 / 0x401b90).
    if (height < 0x2d0) {
        s.clientWidth = 0x400;
        s.clientHeight = 0x240;
        return true;
    }
    return false;
}

}  // namespace nyan::ig
