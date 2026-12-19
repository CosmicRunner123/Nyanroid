#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "nyan/ig/host.hpp"
#include "nyan/render/session.hpp"

namespace nyan::ig {
class Game;
}

namespace nyan::render {

// Innocent Grey's Session (the Flowers games), for a folder detectEngine() calls InnocentGrey
// (createSession() asks for it here). Throws nyan::Error if the game cannot be started.
std::unique_ptr<Session> createIgSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer,
                                         Session::Options options);

// The engine of an Innocent Grey session (session->engine() == Engine::InnocentGrey), for the desktop's
// development options.
ig::Game& igGame(Session& session);

// --- FLOWERS.exe's window, for the desktop host (Android's view is always the whole screen) ---
// WinMain's start-up facts (host.hpp: the title, the mutex, the client size, the small-display warning), read from
// the game's FLOWERS.exe; nullopt without it.
std::optional<ig::ExeStartup> igExeStartup(Session& session);
// The window's close button (WM_CLOSE -> Exit -> OnExit: the game's quit dialog). True when the host should close the
// window itself: the game has ended, or hangs (a window that does not answer, which Windows ends).
bool igCloseWindow(Session& session);
// Alt+Enter: ChangeWindowMode(GetWindowMode() == 0), for a host key standing for it (the desktop's F11).
void igToggleWindowMode(Session& session);
// The game's window mode is full screen (GetWindowMode() == 1): the host's window follows it.
bool igFullScreen(Session& session);
// Where MoveMouseCursor last put the pointer (SetCursorPos), in framebuffer pixels of the last frame drawn, once:
// the host warps its own pointer there.
std::optional<std::pair<int, int>> igTakePointerWarp(Session& session);
// FLOWERS.exe's second-instance check (CreateMutexW with the class's name): true for the first process of the user's
// session that asks with this name (it keeps the lock until it ends), false when another holds it (the PC's second
// FLOWERS.exe brings the first window forward and returns at once).
bool igFirstInstance(const std::string& mutexName);

}  // namespace nyan::render
