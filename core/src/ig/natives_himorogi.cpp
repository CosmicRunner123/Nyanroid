// Himorogi.dll's exports: Nyanroid's status for each (nyan-cli natives, the catalogue).
//
// The same Himorogi.dll ships with all four games. Its callers: FLOWERS.exe's delay imports (23 names, the same code
// in all four exes: WinMain's start-up and exit, the window procedure 0x401cc0), Script.dll's delay imports (26;
// Hiver's 27 add SetMouseCursor), D3D9Font's imports (GetTemplateLayer, GetTemplateLayerSize), D3D9Layer's,
// Movie.dll's and Sound.dll's (streams, templates, ThrowErrorMessage), Hiver's fan-patch d3d9.dll (GetProcAddress
// "DrawLayerXYWHAlpha"; its hook on DrawLayerXY is a patch row), and Himorogi's own calls (the frame thread
// FUN_10009570, the input exports, LoadImageLayer, the transitions). "Not called": no import or delay import in
// any module of the four installs, no GetProcAddress name string, and no call or address reference inside
// Himorogi (its plugin look-ups ask only for the plugins' own names: Initialize, OnMouseDown, InitTemplate...).

#include <array>
#include <string_view>

#include "nyan/ig/natives.hpp"

namespace nyan::ig {

namespace {

struct Row {
    std::string_view name;
    NativeEntry entry;
};

constexpr const char* kDone = "Done (EXE)";
constexpr const char* kNotCalled = "Not called";
constexpr const char* kHost = "Partial (host)";
constexpr const char* kNoCaller = "no caller: no import, GetProcAddress name or call in Himorogi";

constexpr std::array<Row, 85> kRows{{
    {"BeginDrawFrameBuffer", {kNotCalled, kNoCaller}},
    {"BeginTransition", {kDone, "game.cpp Game::beginTransition, transitionFrameEnd"}},
    {"ChangeWindowMode", {kDone, "game.hpp changeWindowMode; ig_session.cpp Alt+Enter, igToggleWindowMode (F11)"}},
    {"ClipMouseCursor", {kNotCalled, kNoCaller}},
    {"CloseStream", {kDone, "game_files.cpp / save_data.cpp: the stream object let go"}},
    {"CreateFrameBuffer", {kDone, "ig_session.cpp IgSession::renderer (back buffer); game.hpp HostRequests"}},
    {"CreateLayer", {kDone, "ops_scene.cpp createLayer; the parts' layer objects"}},
    {"CreateSound", {kDone, "ops_sound.cpp createSound (Sound.dll CreateSoundInstance)"}},
    {"DestroyLayer", {kDone, "ops_scene.cpp destroyLayer; the parts' layer resets"}},
    {"DestroySound", {kDone, "ops_sound.cpp destroySound (Sound.dll DestroySoundInstance)"}},
    {"DrawLayer", {kDone, "ops_scene.cpp drawLayer -> Game::drawLayer; renderer.cpp draw"}},
    {"DrawLayerAlpha", {kNotCalled, kNoCaller}},
    {"DrawLayerXY", {kDone, "ops_scene.cpp drawLayerXY -> Game::drawLayer; renderer.cpp draw"}},
    {"DrawLayerXYAlpha", {kNotCalled, kNoCaller}},
    {"DrawLayerXYWH", {kDone, "ops_scene.cpp drawLayerXYWH -> Game::drawLayer; renderer.cpp draw"}},
    {"DrawLayerXYWHAlpha", {kDone, "ops_scene.cpp drawLayerXYWHAlpha -> Game::drawLayer; renderer.cpp draw"}},
    {"EndDrawFrameBuffer", {kDone, "renderer.cpp execute, present (black around the mapped rect)"}},
    {"EndTransition", {kDone, "game.cpp Game::endTransition"}},
    {"Exit", {kDone, "ig_session.cpp Alt+F4, igCloseWindow (window close) -> Game::requestExit"}},
    {"FillRectLayer", {kDone, "ops_scene.cpp fillLayer; renderer.cpp Fill draw"}},
    {"GetBufferingMode", {kDone, "always 3: the D3D9Layer / D3D9Font branches of the parts"}},
    {"GetDebugInfoFlag", {kNotCalled, kNoCaller}},
    {"GetEnlargeMode", {kNotCalled, kNoCaller}},
    {"GetErrorCatcher", {kNotCalled, kNoCaller}},
    {"GetFrameImage", {kDone, "game.cpp Game::getFrameImage; renderer.cpp execute (captures)"}},
    {"GetFrameSize", {kDone, "screen_boot.cpp quitInit (1280 x 720 centres the quit dialog)"}},
    {"GetLastErrorMessage", {kNotCalled, kNoCaller}},
    {"GetLayerModule", {kNotCalled, kNoCaller}},
    {"GetMappedFrameRect", {kDone, "renderer_saves.cpp Renderer::thumbnail (the frame's rect)"}},
    {"GetMaxFPS", {kNotCalled, kNoCaller}},
    {"GetPluginPath", {kNotCalled, kNoCaller}},
    {"GetPosFrameBuffer", {kDone, "ig_session.cpp toFrame, fromClient"}},
    {"GetRootLayerLock", {kNotCalled, kNoCaller}},
    {"GetScripterModule", {kNotCalled, kNoCaller}},
    {"GetSoundModule", {kNotCalled, kNoCaller}},
    {"GetTemplateLayer", {kDone, "D3D9Font / Movie layers inherit D3D9Layer's: renderer.cpp draw"}},
    {"GetTemplateLayerSize", {kDone, "D3D9Font / Movie layers inherit D3D9Layer's: renderer.cpp draw"}},
    {"GetTransitionPhase", {kNotCalled, kNoCaller}},
    {"GetWindowMode", {kDone, "game.hpp Game::windowMode"}},
    {"HideMouseCursor", {kNotCalled, kNoCaller}},
    {"InitializeDesplay", {kDone, "game.hpp HostRequests (window 0, enlarge 1, buffering 3)"}},
    {"InitializeScripter", {kDone, "ig_session.cpp IgSession ctor -> Game::initialize"}},
    {"InitializeSound", {kDone, "ig_session.cpp IgSession sound_ (igr::SoundOut)"}},
    {"InitializeStream", {kDone, "game_files.cpp GameFiles ctor (the *.iga mounts)"}},
    {"KeyDown", {kDone, "ig_session.cpp key, sendWord -> Game::keyDown, mouseButtons"}},
    {"KeyUp", {kDone, "ig_session.cpp key, sendWord -> Game::keyUp, mouseButtons"}},
    {"LoadImageLayer", {kDone, "ops_scene.cpp loadImageLayer (no '.': the CRT's invalid-parameter end)"}},
    {"LoadImageLayerFromStream", {kDone, "save_data.cpp decodeThumbnail; screen_saveload.cpp loadSlots"}},
    {"MouseDown", {kDone, "ig_session.cpp mouseButton, sendWord -> Game::mouseButtons"}},
    {"MouseMove", {kDone, "ig_session.cpp pointerMove -> Game::mouseMove"}},
    {"MouseUp", {kDone, "ig_session.cpp step, sendWord -> Game::mouseButtons"}},
    {"MouseWheel", {kDone, "ig_session.cpp wheel -> Game::mouseWheel"}},
    {"MoveMouseCursor",
     {kHost, "game.cpp moveMouseCursor; ig_session.cpp igTakePointerWarp (desktop); Android: app"}},
    {"NotifyFrameBuffer", {kDone, "game.hpp notifyFrameBuffer; ig_session.cpp igFullScreen (the desktop window)"}},
    {"OpenStream", {kDone, "game_files.cpp GameFiles::open (mode 1); save_data.cpp SaveStore (mode 2)"}},
    {"ReleaseFrameBuffer", {kNotCalled, kNoCaller}},
    {"RenewDrawFrameBuffer", {kNotCalled, kNoCaller}},
    {"SaveImageLayer", {kNotCalled, kNoCaller}},
    {"SaveImageLayerToStream", {kDone, "save_data.cpp writeSaveFile"}},
    {"SetBufferingMode", {kNotCalled, kNoCaller}},
    {"SetDebugInfoColor", {kNotCalled, kNoCaller}},
    {"SetDebugInfoFlag", {kNotCalled, kNoCaller}},
    {"SetDebugInfoLocation", {kNotCalled, kNoCaller}},
    {"SetDebugInfoSize", {kNotCalled, kNoCaller}},
    {"SetEnlargeMode", {kDone, "game.hpp setEnlargeMode; ig_session.cpp shownEnlargeMode -> mappedRect"}},
    {"SetErrorCatcher", {kNotCalled, kNoCaller}},
    {"SetFrameSize", {kDone, "renderer.hpp kFrameW, kFrameH (1280 x 720)"}},
    {"SetLayerModule", {kNotCalled, kNoCaller}},
    {"SetMaxFPS", {kDone, "ig_session.cpp kPeriodMs, frame; game.hpp FrameClock (55 fps)"}},
    {"SetMouseCursor",
     {kDone, "game.hpp setMouseCursor; ig_session.cpp cursor() (desktop pointer, Android cursor)"}},
    {"SetPluginPath", {kNotCalled, kNoCaller}},
    {"SetScripterModule", {kDone, "game_files.cpp GameFiles (plugin/Script.dll)"}},
    {"SetSoundModule", {kDone, "ops_sound.cpp (Sound.dll's exports)"}},
    {"SetTransitionType", {kDone, "game.cpp Game::setTransitionType (Script.dll sets only type 0)"}},
    {"SetWindowMode", {kDone, "game.hpp setWindowMode, updateFrameBuffer"}},
    {"ShowMouseCursor", {kNotCalled, kNoCaller}},
    {"TerminateDesplay", {kDone, "IgSession's end: nothing the player sees"}},
    {"TerminateScripter", {kDone, "ig_session.cpp step (UpdateFrame 0: quit_)"}},
    {"TerminateSound", {kNotCalled, "no caller (the frame thread's end runs its body inline, 0x100099b9..)"}},
    {"TerminateStream", {kDone, "GameFiles' end: nothing the player sees"}},
    {"ThrowErrorMessage", {kDone, "the default catcher writes to the debugger only: nothing to show"}},
    {"ToneCorrectionLayer", {kNotCalled, kNoCaller}},
    {"UnclipMouseCursor", {kNotCalled, kNoCaller}},
    {"UpdateFrameBuffer", {kDone, "game.hpp Game::updateFrameBuffer; ig_session.cpp renderFrame"}},
    {"WaitTransition", {kDone, "game.hpp Game::transitionDone"}},
}};

}  // namespace

NativeEntry himorogiExportStatus(std::string_view name) {
    for (const Row& r : kRows) {
        if (r.name == name) return r.entry;
    }
    return {};
}

}  // namespace nyan::ig
