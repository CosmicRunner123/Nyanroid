// Hiver's fan patch (the GOG release's d3d9.dll, AtomCrafty's Universal Injector Framework, with its config.json)
// and Hiver's own D3D9Font.dll sites: Nyanroid's status for each row nyan-cli's patch list prints (ig_commands.cpp
// printPatches). Read in d3d9.dll (Ghidra project ig_hiverpatch): the injector FUN_10023ae0 runs first (load_modules
// by LoadLibraryA, hook_modules by GetModuleHandleA; every IAT hook patches the main module's and those modules'
// imports by name, FUN_10025cc0 with Detours' import enumeration), then makes one object per feature, each on only
// when its config.json object has "enable": true (FUN_1002a7c0; allocate_console a plain boolean, FUN_10003210). The
// installed config.json turns on font_manager (FUN_10021630), character_substitution (FUN_10005ef0),
// flowers_engine_fixes (FUN_1001dd70) and memory_patcher (FUN_1001e500); start_suspended, tunnel_decoder,
// play_timer (no object), file_monitor ("enable": false), allocate_console (false) and font_manager's
// spoof_enumeration (no object) stay off. Every d3d9 export (ordinals 16..38, 0x1001f130..0x1001f290) is a bare
// `JMP [ptr]` to the system d3d9.dll's, the pointers from GetProcAddress (0x1001f34e..0x1001f4d6): the device is the
// system's, unchanged.
#include "nyan/ig/natives.hpp"

namespace nyan::ig {

namespace {

constexpr const char* kDone = "Done (EXE)";
constexpr const char* kNotCalled = "Not called";
constexpr const char* kNoImporter = "no caller: no module imports it or names it (import tables, strings)";

}  // namespace

NativeEntry fanPatchStatus(std::string_view kind, std::string_view module, uint32_t site, std::string_view what) {
    // Hiver's D3D9Font.dll is the 2013 original (the localiser's edits are in the other three).
    if (kind == "site" && module == "D3D9Font.dll") {
        // SetFont's CreateFontW (0x10001891) with charset 0x80 (PUSH at 0x10001875); the fan patch's CreateFontW
        // hook then puts the config's charset (0) in, the one FontLibrary::find meets.
        if (site == 0x10001876)
            return {kDone, "ops_text.cpp logFont (0x80); font.cpp TextLayer::setFont (spoofed to 0)"};
        // DrawString's space: pen += tmHeight / 2 (0x10001fb6..0x10001fbc, CDQ; SUB; SAR: toward zero).
        if (site == 0x10001fb6) return {kDone, "font.cpp TextLayer::addText: tmHeight / 2 (FontPatches::fixedSpace 0)"};
        return {};
    }
    // config.json memory_patcher (FUN_1001e500: "Module+offseth" from the module's base, the bytes written with
    // VirtualProtect at injection, before the first frame, the original bytes not checked). Each site's patched
    // value is the constant Nyanroid uses for Hiver.
    if (kind == "memory" && module == "Script.dll") {
        switch (site) {
        case 0x10029085:  // the ADV loop's draw-all pass, MOV ESI,0x2a -> 0x20 (its wrap limit and line step)
        case 0x10029121:  // ... after a ruby
        case 0x100292c3:  // the per-step pass
        case 0x100292f4:  // ... after a ruby
            return {kDone, "ops_text.cpp consts(Hiver): advWrap, advPitch* 0x20 (advInstant, advType)"};
        case 0x100029b1:  // the backlog entry's text start y
            return {kDone, "screen_backlog.cpp Consts sh textPenY 0x20 (drawText)"};
        case 0x10002b2b:  // the backlog's row step
            return {kDone, "screen_backlog.cpp Consts sh rowStep 0x20 (drawText)"};
        case 0x1001c1f6:  // the name layer's height, CreateLayer(L"D3D9Font", .., 0xfa, 0x24 -> 0x30)
            return {kDone, "ops_text.cpp consts(Hiver) nameHeight 0x30 (loadInterface)"};
        case 0x100279e6:  // the choice option layers, 0x38c x 0x1a -> 0x20
        case 0x1002ea34:  // ... and FUN_1002e950's rebuild of them
            return {kDone, "ops_choice.cpp optionLayerHeight 0x20 (buildOptionLayers)"};
        case 0x1001c20f:  // the same three in the L"Utaki" branches, taken only when GetBufferingMode() is 1 or 2;
        case 0x100279fd:  // every FLOWERS.exe calls InitializeDesplay(hwnd, 3) and no module imports
        case 0x1002ea4b:  // SetBufferingMode or names it
            return {kNotCalled, "no caller: Utaki branch; buffering mode 3 always (SetBufferingMode imported by none)"};
        default:
            return {};
        }
    }
    if (kind == "hook" && module == "Script.dll") {
        // flowers_engine_fixes (FUN_1001dd70): Detours on Script.dll's functions at fixed RVAs.
        // TextCommand (op 00's handler, called only from the dispatcher 1001d935) replaced by 0x1001d900.
        if (site == 0x1001efd0)
            return {kDone, "ops_text.cpp op 00 (c.fanPatch); script.cpp decodeInstruction (Hiver)"};
        // AppendTextA through the detour 0x1001d780 (thunk 0x1001e460).
        if (site == 0x100088f0)
            return {kDone, "ops_text.cpp appendText (fan-patch branch); font.cpp TextLayer::addText"};
        // The page spinner FUN_100252e0 (one caller, 10029f8d) replaced by 0x1001d870 (thunk 0x1001e4a0).
        if (site == 0x100252e0) return {kDone, "ops_text.cpp waitCursor (Spinner: TextState::fanPenX / fanPenY)"};
        return {};
    }
    if (kind == "hook" && module == "Himorogi.dll") {
        // DrawLayerXY (called only by Script.dll, from the scene draw) through 0x1001dcf0.
        if (site == 0x10005bd0) return {kDone, "ops_text.cpp drawTextXY (fanPatch: the message and name layers)"};
        return {};
    }
    if (kind == "hook" && module == "gdi32") {
        // character_substitution (FUN_10005ef0): the UTF-8 lists (codecvt ".UTF-8") paired into a map, IAT hooks
        // on four imports. D3D9Font.dll (load_modules) is the only hooked module importing any of them, and only
        // GetGlyphOutlineW: its glyph function 0x10002150 (0x100021d1, 0x100021ee) and the unreachable
        // FUN_100020a0 (0x10002129).
        if (what == "GetGlyphOutlineW")
            return {kDone, "font.cpp TextLayer::addText (FontPatches::substitute; game.cpp setUpFonts)"};
        if (what == "TextOutA" || what == "TextOutW" || what == "GetGlyphOutlineA") return {kNotCalled, kNoImporter};
        // font_manager.spoof_creation (FUN_10021630): six IAT hooks, each putting the configured charset and face
        // in. D3D9Font.dll's CreateFontW (0x10001891, every text layer's SetFont) is the only call that runs.
        if (what == "CreateFontW")
            return {kDone, "font.cpp TextLayer::setFont (FontPatches::spoof; game.cpp setUpFonts)"};
        // Himorogi.dll imports it for its debug overlay (FUN_1000da70), drawn only after SetDebugInfoFlag(0, 1),
        // which no module imports or names.
        if (what == "CreateFontIndirectW")
            return {kNotCalled, "no caller: Himorogi's debug overlay only (SetDebugInfoFlag imported by none)"};
        // font_manager.spoof_enumeration (off as installed: no object) would hook these two (0x10021130,
        // 0x10021250).
        if (what == "CreateFontA" || what == "CreateFontIndirectA" || what == "CreateFontIndirectExA" ||
            what == "CreateFontIndirectExW" || what == "EnumFontFamiliesExA" || what == "EnumFontFamiliesExW")
            return {kNotCalled, kNoImporter};
        return {};
    }
    // font_manager.resource_files: AddFontResourceExA(file, FR_PRIVATE, 0) (0x1002184b) for each, the font for this
    // process only, at injection.
    if (kind == "call" && module == "gdi32" && what == "AddFontResourceExA")
        return {kDone, "game.cpp setUpFonts: font/ files into the FontLibrary"};
    return {};
}

}  // namespace nyan::ig
