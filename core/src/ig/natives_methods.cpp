// The layer methods Script.dll calls by name (D3D9Font.dll's and Movie.dll's): Nyanroid's status for each.
//
// The dispatch. A layer's slot +0x60 is its command function, fn(layer, name, a, b), the name a UTF-16 string
// compared with wcsncmp (limit 0x104). D3D9Font's (0x100012c0) and Movie.dll's (M:0x100038e0) know their own
// names and pass any other to the template's command they saved at creation (ext+8: D3D9Font 0x10001654, Movie.dll
// M:0x10003c5e); D3D9Layer's (L:0x100020c0) does nothing for a name it does not know and
// returns 0 (L:0x1000247c..0x10002482). Every Script.dll call through +0x60 (P, E, A 50 sites, H 59) passes one of
// the 13 names below as a constant, on the layer that has it (the font layers are CreateLayer(L"D3D9Font"), the
// movie layer CreateLayer(L"Movie"): Himorogi's GetBufferingMode is always 3), and only after testing the layer
// for null: a missing plugin makes CreateLayer return null (H:0x10008340) and the calls are skipped (GetDuration
// and GetPosition then store 0). So no unknown name and no layer without the module is ever reached, and Nyanroid
// makes each method a direct call. Script.dll reads only GetTextPos's two outputs, GetDuration's and GetPosition's
// numbers (stored, never read) and IsComplete's (compared with 1); every other result is dropped.
//
// Addresses are D3D9Font.dll's (the same code in all four builds; the localiser's edits are at 0x10001875 and in
// DrawString's tail) or Movie.dll's (M:, the same in all four).
#include "nyan/ig/natives.hpp"

namespace nyan::ig {

namespace {

struct MethodRow {
    std::string_view name;
    NativeEntry entry;
};

constexpr const char* kDone = "Done (EXE)";
constexpr const char* kNotCalled = "Not called";

// The where strings stay under 90 characters (the catalogue's column).
constexpr MethodRow kMethods[] = {
    // D3D9Font.dll (the AppendTextA helper, ops_text.cpp appendText, makes the five text calls; makeTextLayer and
    // the window code SetFont and TextClear).
    {"AddText", {kDone, "font.cpp TextLayer::addText (0x1000138a; GDI's grey levels fitted)"}},
    {"GetTextPos", {kDone, "font.cpp TextLayer::textPos (0x10001481)"}},
    {"SetFont", {kDone, "font.cpp TextLayer::setFont (0x10001545, Font::SetFont 0x10001810)"}},
    {"SetShadowColor", {kDone, "font.cpp TextLayer::setShadowColor (0x100014fe; nothing draws it)"}},
    {"SetTextColor", {kDone, "font.cpp TextLayer::setTextColor (0x100014b7)"}},
    {"SetTextPos", {kDone, "font.cpp TextLayer::setTextPos (0x1000144f)"}},
    {"TextClear", {kDone, "font.cpp TextLayer::clear (0x10001622)"}},
    // D3D9Font.dll's other names: no module sends them (in all four games the strings are only in D3D9Font.dll,
    // and every Script.dll call names one of the 13).
    {"SetText", {kNotCalled, "no caller in any module (D3D9Font 0x100012ed)"}},
    {"GetText", {kNotCalled, "no caller; the text is kept: font.cpp TextLayer::text (0x10001367)"}},
    {"GetTextColor", {kNotCalled, "no caller in any module (D3D9Font 0x100014df)"}},
    {"GetShadowColor", {kNotCalled, "no caller in any module (D3D9Font 0x10001526)"}},
    {"GetFont", {kNotCalled, "no caller in any module (D3D9Font 0x10001596)"}},
    {"SetMargin", {kNotCalled, "no caller in any module (D3D9Font 0x100015b5)"}},
    {"GetMarginX", {kNotCalled, "no caller in any module (D3D9Font 0x100015e4)"}},
    {"GetMarginY", {kNotCalled, "no caller in any module (D3D9Font 0x10001603)"}},
    // Movie.dll: op b2's sub-states 1 and 2 (ops_misc.cpp movieFrame) and Hiver's movie view's 0xb and 0xc
    // (screen_views.cpp); the graph is the front end's (render/src/ig/movie_out.cpp MovieOut).
    {"Play", {kDone, "ops_misc.cpp movieFrame, screen_views.cpp; MovieOut::play (M:0x10003955)"}},
    {"SetPosition", {kDone, "ops_misc.cpp movieFrame (position 0); MovieOut::play (M:0x10003bcb)"}},
    {"GetDuration", {kDone, "movieFrame / view 0xb store; MovieOut::open, value inferred (M:0x10003b09)"}},
    {"GetPosition", {kDone, "MovieOut::beforeFrame, quartz's clock inferred (M:0x10003b6a)"}},
    {"IsComplete", {kDone, "movieFrame / view 0xc; MovieOut::beforeFrame -> movieFinished (M:0x10003260)"}},
    {"Stop", {kDone, "ops_misc.cpp movieFrame, screen_views.cpp; MovieOut::halt (M:0x1000398a)"}},
    // Movie.dll's other names: no module sends them (the strings are only in Movie.dll). ClearFlag is the only
    // writer of IsComplete's latch besides the EC_COMPLETE event, so the latch starts as the heap left it.
    {"Pause", {kNotCalled, "no caller in any module (M:0x100039bf)"}},
    {"Resume", {kNotCalled, "no caller in any module (M:0x100039f4)"}},
    {"GetSpeed", {kNotCalled, "no caller in any module (M:0x10003a29)"}},
    {"SetSpeed", {kNotCalled, "no caller in any module (M:0x10003a70)"}},
    {"GetStopTime", {kNotCalled, "no caller in any module (M:0x10003aae)"}},
    {"ClearFlag", {kNotCalled, "no caller in any module (M:0x10003c16: latch +0x14 = 0)"}},
};

}  // namespace

NativeEntry layerMethodStatus(std::string_view method) {
    for (const MethodRow& row : kMethods)
        if (row.name == method) return row.entry;
    return {};
}

}  // namespace nyan::ig
