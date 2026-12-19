// The localiser's patches in Printemps, Ete and Automne (Script.dll's and D3D9Font.dll's code caves, data pushes and
// in-place sites, FLOWERS.exe's string pushes): Nyanroid's status for each row nyan-cli natives lists. Re-read
// 2026-12-17 in the four games' Script.dll, D3D9Font.dll and FLOWERS.exe against Nyanroid's code.
//
// What the rows are (addresses in the named game's module):
// - Script.dll .patch: 5-byte JMPs from .text into short caves that jump back. Every one changes the message
//   text's pen: the ADV loop's line step (y += 0x1a), the page loop's moves (x = 0xa in Printemps, x = 0x1a,
//   y += 0x1a / 0x30 in Ete and Automne, Automne's two conditional caves break only while strlen > index), the
//   message and load redraws' line step (0x1a) and Ete's page redraw. Each cave's code is all Nyanroid has to
//   do: ops_text.cpp's Consts (advPitch*, redrawAdvPitch), pageBreak and redrawBreak hold it. No branch in any
//   of the three DLLs lands inside the bytes a cave's JMP replaced (every branch target checked). Ete's .patch
//   also holds, at 10a53000, a byte copy of Printemps' first cave (its JMP displacement copied too, so it would
//   jump to 105c34b5) that nothing jumps to.
// - Script.dll .add: L"Overlock Mod" twice (+0 and +0x30), pushed as the wsprintfW source of every LOGFONT
//   face but Printemps' vertical ruby face. Nyanroid reads the face from the DLL at the pushed address
//   (ops_text.cpp logFont, Consts::faces): the interpreter's five (sp 10018760, se 10018240, sa 10018630, each
//   push checked against its LEA of the LOGFONT's lfFaceName), the backlog ctor's ruby font (the same string
//   as the interpreter's RubyH), the load and save screens' slot font. The notebook ctor's push (sp 1000f8b0, se
//   1000f8f0, sa 1000fb30) runs only when the state is 9, which no DLL ever stores (ops_misc.cpp).
// - D3D9Font.dll: the charset 0x80 -> 0 at 0x10001876 (CreateFontW then finds Overlock Mod by its name; with
//   SHIFTJIS_CHARSET GDI's mapper would weigh the charset first, inferred: draw-font.md 4.2); the space: P and
//   E's cave (0x10001fcc -> .add 0x10017000, ADD EDI,0xB across a line only) and its overlap of 0x10001fce, A's
//   MOV EAX,0xB at 0x10001fb6 (both directions; A's .add holds the same cave, unreferenced). font.cpp
//   TextLayer::addText (FontPatches).
// - FLOWERS.exe (P .add, E .patch): WinMain's message boxes in English (RegisterClassExW failure, the small-display
//   warning shown before the window is made smaller, CreateWindowExW failure) and, in Ete, the window title for
//   FindWindowW (second instance) and CreateWindowExW. Read from the exe (host.cpp readExeStartup): the session's
//   title() is CreateWindowExW's; the desktop app shows the small-display box and the smaller window
//   (shrinkForDisplay) and keeps one instance (ig_session.cpp igFirstInstance). Android shows its view over the whole
//   screen and runs one game activity: none of them applies there. The two failure boxes have no counterpart: no
//   Win32 class or window is made (the desktop's own window failure is its error).
#include "nyan/ig/natives.hpp"

namespace nyan::ig {

namespace {

struct PatchRow {
    Volume volume;
    const char* module;
    const char* kind;  // ".patch", ".add", "cave", "data", "site"
    uint32_t site;
    NativeEntry entry;
};

constexpr const char* kDone = "Done (EXE)";
constexpr const char* kPartial = "Partial";
constexpr const char* kNotCalled = "Not called";

// The rows the three volumes share, by kind of effect.
constexpr NativeEntry kFaceSection = {kDone,
    "two face strings, read from the DLL: ops_text.cpp logFont (Consts::faces)"};
constexpr NativeEntry kBacklogFace = {kDone, "backlog ruby font: screen_backlog.cpp, LogFont::RubyH (the same string)"};
constexpr NativeEntry kLoadFace = {kDone, "load screen slot font: screen_saveload.cpp, LogFont::SaveSlot"};
constexpr NativeEntry kSaveFace = {kDone, "save screen slot font: screen_saveload.cpp, LogFont::SaveSlot"};
// (No DLL code stores state 9; a script's store of 9 through S's byte view stops in that frame: C, Game::updateFrame.)
constexpr NativeEntry kNotebookFace = {kNotCalled, "no caller: state 9's ctor (a store of 9 stops: Game::updateFrame)"};
constexpr NativeEntry kTextFace = {kDone, "ops_text.cpp logFont(Text): message, name and option layers"};
constexpr NativeEntry kPageFace = {kDone, "ops_text.cpp logFont(Page): the page window's text layer"};
constexpr NativeEntry kRubyHFace = {kDone, "ops_text.cpp logFont(RubyH): the rubies of window type 0"};
constexpr NativeEntry kRubyVFace = {kDone, "ops_text.cpp logFont(RubyV): the rubies of window type 1"};
constexpr NativeEntry kPanelFace = {kDone, "ops_text.cpp logFont(Panel): op 62's layer (ops_misc.cpp)"};
constexpr NativeEntry kMessageRedraw = {kDone,
    "ops_text.cpp redrawMessage -> layOutAdv: line step 26 (redrawAdvPitch)"};
constexpr NativeEntry kLoadRedraw = {kDone, "ops_text.cpp redrawLine -> layOutAdv: load redraw line step 26"};
constexpr NativeEntry kSpaceCaveSection = {kDone, "the space cave (cave row): font.cpp TextLayer::addText"};
constexpr NativeEntry kSpaceCave = {kDone, "font.cpp addText: space 11 across; U+3000 across, CR/LF down: fault"};
constexpr NativeEntry kCharset = {kDone, "ops_text.cpp logFont charset 0; font.cpp FontLibrary::find by name"};
constexpr NativeEntry kSpaceOriginal = {kDone, "font.cpp addText: tmHeight / 2 down a line (code unchanged here)"};
constexpr NativeEntry kExeSection = {kDone, "WinMain's English boxes (data rows): host.cpp readExeStartup"};
constexpr NativeEntry kClassFailed = {kNotCalled, "RegisterClassExW's failure box: no Win32 class is registered"};
constexpr NativeEntry kSmallWidth = {kDone,
    "small display (width): host.cpp shrinkForDisplay, the desktop's box; Android: n/a"};
constexpr NativeEntry kSmallHeight = {kDone,
    "small display (height): host.cpp shrinkForDisplay, the desktop's box; Android: n/a"};
constexpr NativeEntry kWindowFailed = {kNotCalled, "CreateWindowExW's failure box: no Win32 window is made"};

constexpr Volume P = Volume::Printemps, E = Volume::Ete, A = Volume::Automne;
constexpr const char* kScript = "Script.dll";
constexpr const char* kFont = "D3D9Font.dll";
constexpr const char* kExe = "FLOWERS.exe";

constexpr PatchRow kRows[] = {
    // ---- Printemps ----
    {P, kScript, ".patch", 0x104b4000,
     {kDone, "7 caves (cave rows): ops_text.cpp Consts::advPitch*, pageBreak, layOutAdv"}},
    {P, kScript, ".add", 0x104b5000, kFaceSection},
    {P, kScript, "data", 0x10001114, kBacklogFace},
    {P, kScript, "data", 0x1000c08a, kLoadFace},
    {P, kScript, "data", 0x1000fa34, kNotebookFace},
    {P, kScript, "data", 0x100152ac, kSaveFace},
    {P, kScript, "data", 0x10018f80, kTextFace},
    {P, kScript, "data", 0x1001917f, kPageFace},
    {P, kScript, "data", 0x100191bd, kRubyHFace},
    {P, kScript, "data", 0x10019291, kPanelFace},
    // 100244af: ADD [y],ESI -> cave 104b4000 ADD [y],0x1a (the column zeroed twice), back to 100244b5.
    {P, kScript, "cave", 0x100244af, {kDone, "ops_text.cpp advType: ADV per-step wrap y += 26 (advPitchStepWrap)"}},
    // 10024d39 / 10024fb6: after y += ESI (0x1a in place), cave 104b4039 / 104b402a x = 0xa.
    {P, kScript, "cave", 0x10024d39, {kDone, "ops_text.cpp pageBreak: page draw-all wrap and dollar, x = 10"}},
    {P, kScript, "cave", 0x10024fb6, {kDone, "ops_text.cpp pageBreak: page per-step wrap, x = 10"}},
    // 100250f8 / 100251f8: after y += 0x22 (in place), cave 104b4048 / 104b4057 x = 0xa.
    {P, kScript, "cave", 0x100250f8, {kDone, "ops_text.cpp pageBreak: page line end (auto, voice done), x = 10"}},
    {P, kScript, "cave", 0x100251f8, {kDone, "ops_text.cpp pageBreak: page line end, x = 10"}},
    // 1002a0c9 (FUN_10029e20) / 1002a8db (FUN_1002a650): wrap and dollar, cave y += 0x1a.
    {P, kScript, "cave", 0x1002a0c9, kMessageRedraw},
    {P, kScript, "cave", 0x1002a8db, kLoadRedraw},
    {P, kFont, ".add", 0x10017000, kSpaceCaveSection},
    {P, kFont, "cave", 0x10001fcc, kSpaceCave},
    {P, kExe, ".add", 0x0043d000, kExeSection},
    {P, kExe, "data", 0x00401afd, kClassFailed},
    {P, kExe, "data", 0x00401b42, kSmallWidth},
    {P, kExe, "data", 0x00401b47, kSmallWidth},
    {P, kExe, "data", 0x00401b78, kSmallHeight},
    {P, kExe, "data", 0x00401b7d, kSmallHeight},
    {P, kExe, "data", 0x00401bab, kWindowFailed},
    {P, kFont, "site", 0x10001876, kCharset},
    {P, kFont, "site", 0x10001fb6, kSpaceOriginal},

    // ---- Ete ----
    {E, kScript, ".patch", 0x10a53000,
     {kDone, "10 caves (cave rows), a dead copy at +0: ops_text.cpp pageBreak, redrawBreak"}},
    {E, kScript, ".add", 0x10a54000, kFaceSection},
    {E, kScript, "data", 0x10001114, kBacklogFace},
    {E, kScript, "data", 0x1000c39a, kLoadFace},
    {E, kScript, "data", 0x1000fa74, kNotebookFace},
    {E, kScript, "data", 0x100149ac, kSaveFace},
    {E, kScript, "data", 0x10018b13, kTextFace},
    {E, kScript, "data", 0x10018cc3, kPageFace},
    {E, kScript, "data", 0x10018d01, kRubyHFace},
    {E, kScript, "data", 0x10018d3c, kRubyVFace},
    {E, kScript, "data", 0x10018dd1, kPanelFace},
    // 100246f4 (wrap; the dollar jumps here too) / 1002494e: caves 10a53012 / 10a5301e y += 0x1a.
    {E, kScript, "cave", 0x100246f4, {kDone, "ops_text.cpp advInstant: ADV draw-all wrap and dollar y += 26"}},
    {E, kScript, "cave", 0x1002494e, {kDone, "ops_text.cpp advType: ADV per-step wrap y += 26 (advPitchStepWrap)"}},
    // 10025093 / 1002526c / 10025312: caves 10a53058 / 10a530b0 / 10a53042 x = 0x1a, y += 0x1a.
    {E, kScript, "cave", 0x10025093, {kDone, "ops_text.cpp pageBreak: page draw-all wrap and dollar, x = 26, y += 26"}},
    {E, kScript, "cave", 0x1002526c, {kDone, "ops_text.cpp pageBreak: page per-step dollar, x = 26, y += 26"}},
    {E, kScript, "cave", 0x10025312, {kDone, "ops_text.cpp pageBreak: page per-step wrap, x = 26, y += 26"}},
    // 1002554e: cave 10a5306e x = 0x1a, y += 0x30 (the click and timer paths; the voice path keeps x -= 0x2a).
    {E, kScript, "cave", 0x1002554e, {kDone, "ops_text.cpp pageBreak: page line end, x = 26, y += 48"}},
    {E, kScript, "cave", 0x1002a4a9, kMessageRedraw},
    // FUN_1002a560: caves 10a53084 (wrap and dollar) / 10a5309a (between lines).
    {E, kScript, "cave", 0x1002a873, {kDone, "ops_text.cpp redrawBreak: page redraw wrap and dollar, x = 26, y += 26"}},
    {E, kScript, "cave", 0x1002a8ab, {kDone, "ops_text.cpp redrawBreak: page redraw line end, x = 26, y += 48"}},
    {E, kScript, "cave", 0x1002acbb, kLoadRedraw},
    {E, kFont, ".add", 0x10017000, kSpaceCaveSection},
    {E, kFont, "cave", 0x10001fcc, kSpaceCave},
    {E, kExe, ".patch", 0x00455000,
     {kDone, "Ete's window title and WinMain's boxes: host.cpp readExeStartup"}},
    {E, kExe, "data", 0x00401a04,
     {kDone, "second instance: ig_session.cpp igFirstInstance (desktop); Android: one activity"}},
    {E, kExe, "data", 0x00401afd, kClassFailed},
    {E, kExe, "data", 0x00401b42, kSmallWidth},
    {E, kExe, "data", 0x00401b47, kSmallWidth},
    {E, kExe, "data", 0x00401b78, kSmallHeight},
    {E, kExe, "data", 0x00401b7d, kSmallHeight},
    {E, kExe, "data", 0x00401bab, kWindowFailed},
    {E, kExe, "data", 0x00401ffb, {kDone, "the window's title: ig_session.cpp title() (host.cpp readExeStartup)"}},
    {E, kFont, "site", 0x10001876, kCharset},
    {E, kFont, "site", 0x10001fb6, kSpaceOriginal},

    // ---- Automne ----
    {A, kScript, ".patch", 0x10a54000, {kDone, "8 caves (cave rows; two conditional): ops_text.cpp Consts, pageBreak"}},
    {A, kScript, ".add", 0x10a55000, kFaceSection},
    {A, kScript, "data", 0x10001144, kBacklogFace},
    {A, kScript, "data", 0x1000c5ca, kLoadFace},
    {A, kScript, "data", 0x1000fcb4, kNotebookFace},
    {A, kScript, "data", 0x10014d9c, kSaveFace},
    {A, kScript, "data", 0x10018f15, kTextFace},
    {A, kScript, "data", 0x100190c5, kPageFace},
    {A, kScript, "data", 0x10019103, kRubyHFace},
    {A, kScript, "data", 0x1001913e, kRubyVFace},
    {A, kScript, "data", 0x100191d1, kPanelFace},
    // 10024ea8 (wrap; the dollar jumps here too) / 1002506c (dollar) / 10025106 (wrap): y += 0x1a.
    {A, kScript, "cave", 0x10024ea8, {kDone, "ops_text.cpp advInstant: ADV draw-all wrap and dollar y += 26"}},
    {A, kScript, "cave", 0x1002506c, {kDone, "ops_text.cpp advType: ADV per-step dollar y += 26 (advPitchStepDollar)"}},
    {A, kScript, "cave", 0x10025106, {kDone, "ops_text.cpp advType: ADV per-step wrap y += 26 (advPitchStepWrap)"}},
    // 10025853 / 10025ad2: caves 10a54084 / 10a54094, x = 0x1a, y += 0x1a only if strlen > index (JG).
    {A, kScript, "cave", 0x10025853,
     {kDone, "ops_text.cpp pageBreak: page draw-all wrap and dollar, only if text remains"}},
    {A, kScript, "cave", 0x10025a2c, {kDone, "ops_text.cpp pageBreak: page per-step dollar, x = 26, y += 26"}},
    {A, kScript, "cave", 0x10025ad2, {kDone, "ops_text.cpp pageBreak: page per-step wrap, only if text remains"}},
    {A, kScript, "cave", 0x1002ac39, kMessageRedraw},
    {A, kScript, "cave", 0x1002b44b, kLoadRedraw},
    {A, kFont, ".add", 0x10017000,
     {kNotCalled, "no caller: no jmp, call, jcc, push or pointer into it (every section scanned)"}},
    {A, kFont, "site", 0x10001876, kCharset},
    {A, kFont, "site", 0x10001fb6,
     {kDone, "font.cpp addText: space 11 across and down (FontPatches::fixedSpaceVertical)"}},
};

}  // namespace

NativeEntry localiserPatchStatus(Volume volume, std::string_view kind, std::string_view module, uint32_t site,
                                 std::string_view what) {
    (void)what;
    for (const PatchRow& r : kRows) {
        if (r.volume == volume && r.site == site && module == r.module && kind == r.kind) return r.entry;
    }
    return {};
}

}  // namespace nyan::ig
