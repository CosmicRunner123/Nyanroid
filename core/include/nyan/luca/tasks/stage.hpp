#pragma once

// What the engine gives the tasks that ask it instead of each other (core/src/luca/stage.cpp): SceneStage and LogVoiceStage
// for the pages of the title, BackToTitle and LogVoice, and OptionsPage::Host for every page of settings.

#include <memory>

#include "nyan/luca/options_page.hpp"
#include "nyan/luca/tasks/log_voice.hpp"

namespace nyan::luca {

class Engine;

// CARTAGRA.exe 0x14021b0f0: ms until the next step of skipping or rewinding at a set speed (Options::skipSpeed, 0 to 8), when
// the key has been held for `heldMs`. The three numbers beside the speed are fields of the exe's options that no file keeps
// and no page sets (0x1405929b0, b4, b8 = 300, 150, 250): the first wait, the slowest step, and the time in which it gets
// faster. The same lines stand in cMessageWin's slot 22 (0x1402308f0) without the first wait.
struct SkipCurve {
    int firstWait = 300, slowest = 150, quickerFor = 250;
};
double skipStepMs(double heldMs, int speed, const SkipCurve& curve = {});

// One for the engine: Engine::stage().
std::unique_ptr<LogVoiceStage> makeStage(Engine& engine);
// One for each task with pages of settings (OptionsMenu keeps it in host_).
std::unique_ptr<OptionsPage::Host> makeOptionsHost(Engine& engine);

}  // namespace nyan::luca
