#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "nyan/render/session.hpp"

namespace nyan::luca {
class Engine;
}

namespace nyan::render {

// The Session of Prototype's Luca System games, for a folder detectEngine() calls Luca (createSession() asks for it here).
// Throws nyan::Error if the game can't be started.
std::unique_ptr<Session> createLucaSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer, Session::Options options);

// The engine of such a session (session->engine() == Engine::Luca), for development options.
luca::Engine& lucaEngine(Session& session);

// The display's rate in Hz, as exactly as the platform knows it: Android's Display.getRefreshRate(), SDL's display mode.
// With Session::setSmoothMotion() the engine runs one frame per picture of the display, as the exe does; without it a
// display of more than 75 Hz gets 60 frames a second. 60 until somebody says so.
void lucaSetRefreshRate(Session& session, double hertz);

// What the pointer events of the session come from. The engine tells fingers and mouse apart: a finger taps, flicks and
// pinches and points at nothing while it is up. Android starts with Finger, everything else with Mouse; an app has to
// change it when a real mouse is used or a cursor of its own is on.
enum class LucaPointer { Mouse, Finger };
void lucaSetPointer(Session& session, LucaPointer pointer);

// How strongly the game wants a pad or the device to vibrate now, 0 to 1.
float lucaVibration(Session& session);

// Where the game has put the mouse cursor since the last call, in pixels of the last picture; the program moves its cursor
// there. And whether the cursor is to be seen: the engine hides it when the mouse isn't used.
std::optional<std::pair<int, int>> lucaTakePointerWarp(Session& session);
bool lucaCursorHidden(Session& session);

// For logs: what the engine holds in memory (textures and files, by size), and how long the last frame's work took in
// milliseconds, without the wait for the display: by the clock, and of the processor's time for its thread.
std::string lucaMemory(Session& session);
std::pair<double, double> lucaFrameTime(Session& session);
// For development: told of every sound that starts and stops.
void lucaOnSound(Session& session, std::function<void(const std::string&)> told);

// For tests and captures: once the title is open this script runs from the command at `place` on (Engine::playScript()). False if
// the game has no script of that name.
bool lucaStartScript(Session& session, const std::string& name, int place);
// And a variable of the scripts that it is to find when it begins.
void lucaSetVariable(Session& session, int variable, int value);

}  // namespace nyan::render
