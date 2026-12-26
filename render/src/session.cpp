#include "nyan/render/session.hpp"

#include "nyan/common/error.hpp"
#include "nyan/common/phase_times.hpp"
#include "nyan/cs2/game.hpp"
#include "nyan/ig/fonts_wanted.hpp"
#include "nyan/render/diesel_session.hpp"
#include "nyan/render/game_session.hpp"
#include "nyan/render/ig_session.hpp"
#include "nyan/render/luca_session.hpp"
#include "nyan/render/wa2_session.hpp"

namespace nyan::render {

std::unique_ptr<Session> createSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer,
                                       Session::Options options) {
    PhaseTimes::startBegins();
    std::optional<Engine> engine = detectEngine(*folder);
    if (!engine) fail("No supported game found in " + folder->displayName());
    PhaseTimes::startPart("engine");
    switch (*engine) {
    case Engine::CatSystem2: return std::make_unique<GameSession>(std::move(folder), mixer, std::move(options));
    case Engine::WA2: return createWa2Session(std::move(folder), mixer, std::move(options));
    case Engine::Diesel: return createDieselSession(std::move(folder), mixer, std::move(options));
    case Engine::InnocentGrey: return createIgSession(std::move(folder), mixer, std::move(options));
    case Engine::Luca: return createLucaSession(std::move(folder), mixer, std::move(options));
    }
    fail(std::string("No session for ") + engineName(*engine));
}

std::vector<std::string> missingFonts(const GameFolder& folder, const std::vector<std::string>& fontDirectories) {
    const std::optional<Engine> engine = detectEngine(folder);
    if (engine == Engine::InnocentGrey) return ig::missingFonts(folder, fontDirectories);
    if (engine != Engine::CatSystem2) return {};
    return cs2::Game::missingFonts(folder, fontDirectories);
}

}  // namespace nyan::render
