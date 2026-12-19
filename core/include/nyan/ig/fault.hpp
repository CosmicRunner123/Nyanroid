#pragma once
// A fault the binaries show ends the PC game's process: an access violation, an INT3, a divide fault (#DE) or the
// CRT's invalid-parameter end, with no handler to catch it (the status doc, section 3a). Thrown where Nyanroid
// meets one (Game::crash, or directly by a part without the game, e.g. D3D9Font's cave); Game::updateFrame and
// Game::initialize catch it, record it (Diagnostics::crash), clear the run flag and return at once, so the host
// closes the game as the PC's window disappears. Not caught by the parts' guards (Game::guarded, the dispatcher),
// which turn every other nyan::Error into the error and state 6.
//
// The classes every fault site's comment names:
//   A  the binaries prove the process ends (ProcessEnd, Game::crash);
//   B  the outcome depends on memory the binaries do not settle (heap, stack, the load addresses): the error and
//      state 6;
//   C  Nyanroid's own check where the PC does not fault (the PC's result is modelled exactly where it can be read);
//   D  the DLL's own behaviour (op 5a's halt; the dispatcher's message box, Game::messageBox).
// A hang (FrameHang, Game::hang) is none of them: the PC does not fault, it never leaves the frame.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "nyan/common/error.hpp"
#include "nyan/ig/game_files.hpp"

namespace nyan::ig {

class ProcessEnd : public Error {
public:
    explicit ProcessEnd(const std::string& message) : Error(message) {}
};

// A loop the binaries show never ends inside one UpdateFrame: Himorogi's frame thread (FUN_10009570) spins in
// Script.dll with the frame lock 0x1004f5d0 held and no fault. The frame's Present comes after UpdateFrame (the
// thread's EndDrawFrameBuffer call 0x100097d3, then UpdateFrameBuffer 0x10009982 -> FrameBufferDirect3D vtbl+0x1c =
// 0x10004de0, IDirect3DDevice9::Present), so the window keeps the last frame presented before the hung one; the
// exe's window thread still pumps messages (the input goes to raw globals nothing latches any more) until something
// makes it wait on the frame lock (NotifyFrameBuffer 0x10003990, Alt+Enter's SendMessageW(WM_USER)): then Windows
// marks the window not responding. Nothing ends the process; the player kills it. Thrown where Nyanroid meets one
// (Game::hang, or directly by a part without the game: the save screen's ruby skip); Game::updateFrame catches it
// and records it (Diagnostics::hang): from then on UpdateFrame does nothing and returns true, Game::frame() is the
// last finished frame, and the host can still close the window. Not caught by the parts' guards.
class FrameHang : public Error {
public:
    explicit FrameHang(const std::string& message) : Error(message) {}
};

// --- Where a DLL access lands once it leaves what Nyanroid models (the A / B split) -------------------------------

// FLOWERS.exe has no IMAGE_FILE_LARGE_ADDRESS_AWARE flag in any of the four games (characteristics 0x102), so the
// process's user space is 0x10000..0x7ffeffff: the first 64 KiB and everything from 0x7fff0000 up are never mapped,
// and a read or write there is an access violation, which nothing catches on Himorogi's frame thread (the status
// doc, section 3a). Script.dll is DYNAMIC_BASE (DllCharacteristics 0x140: ASLR places it; Hiver's fan patch finds
// its globals through a pointer table, d3d9 0x1001dc23) and the heap blocks may sit anywhere in the user space, so
// only an address that is no-access for every placement is a proven fault.
constexpr uint64_t kUserLow = 0x10000, kUserEnd = 0x7fff0000;

// True when block + offset (mod 2^32, as the DLL's 32-bit address arithmetic wraps) is no-access wherever a block of
// `size` bytes sits in the user space (block in [kUserLow, kUserEnd - size]).
bool noAccessWherever(uint32_t size, uint32_t offset);

// One part of Script.dll's image as Windows maps it: [start, end) from the image base, page-rounded, with its
// section's IMAGE_SCN_MEM_WRITE and IMAGE_SCN_MEM_EXECUTE bits (the headers' page: read-only).
struct DllSection {
    const char* name;
    uint32_t start, end;
    bool writable;
    bool executable;
};

// The layout facts the fault classes need, per Script.dll (read from the PE headers and the code).
struct DllLayout {
    uint32_t imageSize;           // SizeOfImage
    uint32_t dataBegin, dataEnd;  // .data's pages (read / write, .bss included), from the image base
    uint32_t config;              // the config block (0x10ad4 bytes), from the image base
    uint32_t stateSize;           // the state block S: Initialize's operator new
    uint32_t vars;                // the 256 script variables: S + vars
    uint32_t compareFirst, compareLast;  // ops 06..0b's compares of a variable (the only u32 variable index)
    // The headers' page and every section, in order (they tile the image). The protections stay the sections' for
    // the whole run: the localiser patched the files of Printemps, Ete and Automne (its .patch and .add are
    // sections). Hiver's fan patch changes them only through memory_patcher: its IAT hooks (FUN_100256b0, one
    // 4-byte entry) and Detours' commit and abort (FUN_1002cd70 / FUN_1002caa0; the three Script.dll sites' bytes
    // each lie in one page) put back each page's old protection, but memory_patcher (d3d9 FUN_1001e500, 0x1001e9df..
    // 0x1001ea13: VirtualProtect(PAGE_READWRITE), memcpy, VirtualProtect(old)) gives every page of a patch the
    // FIRST page's protection (lpflOldProtect returns that one; EXE, and the VirtualProtect documentation), and a
    // patch that leaves the image fails both calls (one allocation per call: inferred, the documentation and
    // Wine's find_view). readFanPatch follows the pages' protections through the patches (an executable or
    // writable page left without it: B, its first call or store faults).
    std::vector<DllSection> sections;
};
const DllLayout& dllLayout(Volume v);

// Hiver's fan patch (the GOG release's d3d9.dll, AtomCrafty's Universal Injector, with the player's config.json) at
// injection: FLOWERS.exe delay-loads plugin/Himorogi.dll, which imports d3d9.dll, so the game folder's d3d9.dll runs
// its DllMain (entry 0x1002f687 -> 0x100239c0, then the injector FUN_10023ae0 at DLL_PROCESS_ATTACH) before Himorogi
// and the game run. readFanPatch follows it from the player's files (EXE: d3d9.dll; Data: config.json; the steps
// below), for Hiver with that d3d9.dll in the game's folder. Every address here is that one build's, so the file is
// taken for it only when it is that build (read from the player's file: 278528 bytes, a PE32 whose TimeDateStamp is
// 0x6295523b, its own strings "[injector]" at 0x10037b68 and "Universal Injector" at 0x10037c80). Without a
// d3d9.dll the system's loads and nothing is injected (exact for the injection). Any other d3d9.dll (ReShade, DXVK,
// another build) is not the fan patch: none of the fan patch's fonts or memory patches are applied for it (what it
// does itself is the DLL's, D).
// Hiver's text handling is NOT among what follows the d3d9.dll found: Nyanroid keys it to Hiver's Script.dll, the
// game as installed (the brief's choice): op 00's length (the TextCommand detour, d3d9 0x1001d900, script.cpp), the
// AppendTextA and page spinner detours (ops_text.cpp's `fanPatch`), the DrawLayerXY detour (Himorogi 0x10005bd0 ->
// d3d9 FUN_1001dcf0: the message and name layers' positions, ops_text.cpp drawTextXY), and the text values the
// installed memory_patcher writes (installedTextPatches: the ADV loop's line step 0x20 for the file's 0x2a, and the
// others ops_text.cpp's, screen_backlog.cpp's and ops_choice.cpp's Hiver constants hold). The PC runs them only
// through the fan patch's flowers_engine_fixes and memory_patcher, so wherever they do not run Nyanroid's text is the
// installed fan patch's and the PC's is not. FanPatch::notes says so in each such case (a warning, no stop): no
// d3d9.dll at all; another d3d9.dll; "/injector/enable" false; flowers_engine_fixes not made; any of
// installedTextPatches' bytes not in the PC's Script.dll after the injection (memory_patcher not made, no such
// patch, or other bytes there). Only the fonts (font_manager, character_substitution, flowers_engine_fixes'
// vertical clear) and the memory patches' bytes in Script.dll's image (FanPatch::image) follow the d3d9.dll found;
// whatever patches config.json lists, the text values stay the installed ones (the note says when they differ).
//   1. config.json (FUN_1000dae0): looked for in d3d9.dll's own folder (FUN_1002a6c0: GetModuleHandleExW(6, itself)
//      and GetModuleFileNameW; FUN_1000da00 its parent; exact: the game's folder) and then each folder above it
//      until FUN_1000dab0 fails; none: MessageBoxA "Failed to open config file" and ExitProcess (FUN_1002a7a0).
//      Nyanroid sees only the game's folder: without one there the start is not settled (B). Read through an
//      ifstream in text mode (MSVC: Ctrl+Z ends the text, inferred from the CRT's text mode) by nlohmann::json's
//      operator>> (3.9+: its messages in .rdata; not strict: the text after the first value is never read; no
//      comments; a UTF-8 BOM skipped, a broken one an error; strings checked as UTF-8; a duplicate key's last
//      value; the object sorted by key). A parse_error is caught (EH 0x1003a8f0 -> 0x1000e1de: "Failed to parse
//      config file", ExitProcess); out_of_range 406 (a number beyond double) is not caught.
//   2. "/injector/enable" (0x10023b26..0x10023b77: value(json_pointer, true); only nlohmann's out_of_range is caught,
//      EH 0x1003c154): absent, or "injector" not an object or array: true; "injector" an array: parse_error 109
//      (not caught); "enable" not a boolean: type_error 302; a root that is no object: type_error 306. false: only
//      the original library is loaded (0x10023b79, step 4), no modules loaded and no feature made (a note: the text
//      handling stays the installed fan patch's, above).
//   3. allocate_console (FUN_10024c50 -> 0x10003210), "/injector/load_modules" (each string LoadLibraryA'd, so
//      Script.dll is in memory at injection only through it; "plugin/Script.dll" in the installed file), hook_modules.
//   4. The original library (0x1002401a; on the false path 0x10023b79: FUN_10025480 -> FUN_1001f2a0 ->
//      FUN_100247a0): "/real_library_location" when it is a non-empty string, else GetSystemDirectoryA + "\d3d9.dll";
//      LoadLibraryA; NULL: MessageBoxA "Unable to locate original library" and ExitProcess(1). The system's: exact
//      (it loads); a path of the player's: B (whether it loads is the player's system).
//   5. The features, in this order: start_suspended, character_substitution, flowers_engine_fixes, tunnel_decoder,
//      file_monitor, font_manager (FUN_10024f90), memory_patcher, play_timer (FUN_10025100). Each is made when its
//      member is an object whose "enable" is true (FUN_1002a7c0: value("enable", false); a non-boolean "enable" is
//      type_error 302) and runs its set-up at once (vtable + 8).
//      - flowers_engine_fixes (FUN_1001dd70): GetModuleHandleA("Script.dll") (0x1001dda6; NULL when no load_modules
//        entry loaded it: Detours then reads NULL + 0x88f0, an access violation) and GetModuleHandleA("Himorogi.dll")
//        (0x1001ddaf: in memory, its imports being resolved), then Detours on four functions, in this order:
//        AppendTextA 0x100088f0, the page spinner 0x100252e0 and TextCommand 0x1001efd0 in Script.dll, and
//        DrawLayerXY in Himorogi.dll (0x10005bd0, Himorogi + 0x16f4 * 4, through FUN_1001dcf0; 0x1001e0d3). The
//        commit (FUN_1002cd70) writes at each target E9 and the rel32 to the detour in d3d9.dll (FUN_1002b5d0:
//        target - (site + 5)), whose four bytes follow both modules' load addresses (B), then INT3 (0xcc,
//        FUN_1002b570) up to the end of the instructions Detours moved into its trampoline: the first instruction
//        boundary at or past site + 5 (0x100088f7, 0x100252e7, 0x1001efd5, and Himorogi's 0x10005bd5: no INT3;
//        from the disassembly). The three Script.dll sites are written in FanPatch::image; Himorogi's is not
//        (Nyanroid holds no Himorogi memory: its DrawLayerXY is drawTextXY, the detour keyed to Script.dll above).
//      - memory_patcher (FUN_1001e500): each "patches" member in key order. The key (FUN_1002a280): the offset after
//        the last '+' (the whole key without one: an absolute address), hex with an 'h' / 'H' suffix, else decimal,
//        read by strtoul FIRST (0x1002a3a2: std::stoul's checks, invalid_argument 0x1002a3b8, out_of_range on
//        ERANGE 0x1002a3cb, neither caught; strtoul is the system's ucrtbase, imported through
//        api-ms-win-crt-convert-l1-1-0.dll: a hex "0x" with no digit after it is B, the one form its versions
//        could read apart), then the module before the '+' (GetModuleHandleA 0x1002a424; NULL: "unable to resolve
//        module", the key skipped). An address of 0 is skipped (0x1001e6e4). The value: a string (else "expected
//        string"), not empty, length % 3 == 2, hex byte pairs one ' ' apart; a malformed one frees its block and the
//        block + n (0x1001e8db..0x1001e8ec: an interior pointer, heap corruption: B). The kept patches are then
//        written in order (0x1001e9df..0x1001ea13): VirtualProtect(addr, n, PAGE_READWRITE) (result not read),
//        memcpy of the old bytes out, memcpy of the new in, VirtualProtect(addr, n, old). Inside Script.dll's image
//        both calls succeed and every page of the patch ends with the first page's protection (DllLayout::sections);
//        across an edge of the image (its end, or its start for an offset that wraps through 2^32) both fail, so
//        the copy writes the protections as they are: a read-only byte of the image there is an access violation
//        (A), as is a byte no placement maps.
//      - character_substitution (FUN_10005ef0) and font_manager (FUN_10021630): the strings and switches setUpFonts
//        reads (value() with a default: a wrong type is type_error 302).
//      - start_suspended, tunnel_decoder, file_monitor, play_timer: not modelled (their set-up waits for input, maps
//        text, hooks file access, writes a timer file): a config that makes one is Nyanroid's own stop (C).
// Nothing in d3d9.dll catches a C++ exception or a fault at injection, so either ends the start: the delay-load of
// Himorogi.dll fails and FLOWERS.exe never shows a frame. Nyanroid reports that at Game::initialize (A: no game). An
// A after a B still ends the start whichever way the B went (ExitProcess or a fault there, or the A later).
struct FanPatchImage {
    struct Byte {
        std::optional<uint8_t> value;  // nullopt: the hooks' rel32 (B)
        std::string by;                // what wrote it, for messages
    };
    std::map<uint32_t, Byte> bytes;
};
struct FanPatch {
    bool present = false;   // the injector's build as d3d9.dll in Hiver's folder: it runs
    bool injected = false;  // ... and made its features ("/injector/enable")
    bool enableFalse = false;  // ... and config.json's "/injector/enable" was false (0x10023b79)
    // A: the process ends at injection (no game), why. Empty: the game starts.
    std::string ends;
    // B / C at injection (each message names its class): the error and state 6 before the first frame.
    std::vector<std::string> unsettled;
    // Warnings, no stop: no d3d9.dll, a d3d9.dll that is not the injector's build, "/injector/enable" false,
    // flowers_engine_fixes not made, installedTextPatches not all in the PC's Script.dll; each says that the text
    // handling stays the installed fan patch's (above).
    std::vector<std::string> notes;
    // The features made, in the injector's order (step 5; nyan-cli's info lists them).
    std::vector<std::string> features;
    FanPatchImage image;  // what the injection wrote into Script.dll's image, by RVA
    // The features setUpFonts follows (made, and their values as their set-up read them).
    bool engineFixes = false;             // flowers_engine_fixes
    bool substitution = false;            // character_substitution
    std::string sourceCharacters, targetCharacters;
    bool spoofCreation = false;           // font_manager's "/spoof_creation/enable"
    std::optional<std::string> overrideFace;
    std::optional<uint8_t> overrideCharset;
};
FanPatch readFanPatch(const GameFiles& files, Volume v);

// The installed config.json's memory_patcher writes whose values Nyanroid's Hiver text handling holds as constants
// (natives_fanpatch.cpp: the ADV loop's four MOV ESI,0x20, the backlog's text start and row step 0x20, the name
// layer's height 0x30, the option layers' height 0x20; the three L"Utaki" branch pushes are never run), by RVA in
// Script.dll, with the bytes the installed file writes there (Data: config.json).
struct InstalledPatch {
    uint32_t rva;
    std::vector<uint8_t> bytes;
};
const std::vector<InstalledPatch>& installedTextPatches();

// Where Script.dll + rva lies and what a read finds there.
struct ImagePlace {
    enum Kind { Outside, Writable, ReadOnly } kind = Outside;
    std::string section;           // "headers" or the section's name
    // The byte a read finds where the binaries settle it: the module's file byte as the loader maps it (or its zero
    // fill), or the fan patch's byte, in a read-only part and in the older games' .add as loaded (no code of the DLL
    // writes it; a script's store through an unbounded index can: DllGlobals keeps its live bytes). nullopt in .data,
    // past the image, and where the byte follows the load address (`unsettled` says why).
    std::optional<uint8_t> value;
    std::string unsettled;
};
ImagePlace placeInImage(const GameFiles& files, Volume v, uint32_t rva, const FanPatchImage& patch = {});
// The same for a byte of .data as the loader left it (the file's byte or its zero fill; a relocated dword or the IAT:
// `unsettled`), for the globals no code of the DLL writes (globals.cpp's outer ranges).
ImagePlace placeInData(const GameFiles& files, Volume v, uint32_t rva, const FanPatchImage& patch = {});

// What the DLL's read of a byte Nyanroid does not hold as one of its fields finds (Game::readDllByte). A read that
// faults for every load address never returns one: it ends the game (A).
struct ByteRead {
    enum Kind {
        Known,     // the PC's byte: `value`
        Unknown,   // the read cannot fault, but its byte is not settled (B) or not kept by Nyanroid (C): `why`
        MayFault,  // past the image: the read itself may fault or not (B): `why`
    } kind = Known;
    uint8_t value = 0;
    std::string why;  // the message for the error and state 6 (with the class)
};

}  // namespace nyan::ig
