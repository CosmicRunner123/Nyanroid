#pragma once

// What the engine gives the tasks that ask it instead of each other (core/src/luca/stage.cpp): SceneStage and LogVoiceStage
// for the pages of the title, BackToTitle and LogVoice, and OptionsPage::Host for every page of settings.

#include <memory>

#include "nyan/luca/options_page.hpp"
#include "nyan/luca/tasks/log_voice.hpp"

namespace nyan::luca {

class Engine;

// One for the engine: Engine::stage().
std::unique_ptr<LogVoiceStage> makeStage(Engine& engine);
// One for each task with pages of settings (OptionsMenu keeps it in host_).
std::unique_ptr<OptionsPage::Host> makeOptionsHost(Engine& engine);

}  // namespace nyan::luca
